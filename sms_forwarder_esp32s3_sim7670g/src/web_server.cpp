#include "web_server.h"
#include "input_validation.h"
#include "http_policy.h"
#include "pdp_auth.h"
#include <ArduinoJson.h>

#include "config_manager.h"
#include "public_config_json.h"
#include "battery_manager.h"
#include "log_manager.h"
#include "sim7670g_manager.h"
#include "sd_card_check.h"
#include "web_pages_full.h"
#include "statistics_manager.h"
#include "notification_manager.h"
#include "notification_channels.h"
#include "network_manager.h"
#include "retry_manager.h"
#include "sms_storage.h"
#include "wifi_manager.h"
#include "led_controller.h"
#include "sms_filter.h"
#include "watchdog_manager.h"
#include "i18n.h"
#include "operator_db.h"
#include "time_manager.h"
#include <stdlib.h>
#include <errno.h>
#include <utility>

WebServer server(80);

#define AUTH_WRAP(handler) []() { if (!ensureAuthenticated()) return; handler(); }

inline void touchActivity() {
  sleepManager.updateActivity();
}

template <typename TDoc>
static void sendJsonDocument(int code, const TDoc& doc) {
  String payload;
  server.sendHeader("Cache-Control", "no-store");
  size_t size = measureJson(doc);
  if (doc.overflowed() || !payload.reserve(size) || serializeJson(doc, payload) != size || payload.length() != size) {
    server.send(503, "application/json", "{\"success\":false,\"error\":\"response_unavailable\"}");
    return;
  }
  server.send(code, "application/json", payload);
}

static void appendJsonEscaped(String& out, const String& value) {
  out += '"';
  for (int i = 0; i < value.length(); i++) {
    unsigned char c = static_cast<unsigned char>(value.charAt(i));
    switch (c) {
      case '\\': out += "\\\\"; break;
      case '"': out += "\\\""; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      default:
        if (c < 32) {
          char escaped[7];
          snprintf(escaped, sizeof(escaped), "\\u%04x", c);
          out += escaped;
        } else {
          out += static_cast<char>(c);
        }
        break;
    }
  }
  out += '"';
}

static void appendJsonStringMember(String& out, const char* key, const String& value) {
  out += ",\"";
  out += key;
  out += "\":";
  appendJsonEscaped(out, value);
}

static size_t readSizeArgOrDefault(const char* field, size_t defaultValue, size_t maxValue) {
  if (!server.hasArg(field)) return defaultValue;
  String raw = server.arg(field);
  raw.trim();
  if (raw.isEmpty()) return defaultValue;

  char* endPtr = nullptr;
  unsigned long parsed = strtoul(raw.c_str(), &endPtr, 10);
  if (endPtr == raw.c_str() || *endPtr != '\0') return defaultValue;
  if (parsed > maxValue) return maxValue;
  return static_cast<size_t>(parsed);
}

static bool ensureAuthenticated() {
  server.sendHeader("Cache-Control", "no-store");
  if (!config.webAuth.enabled) return true;
  if (config.webAuth.username.isEmpty() || config.webAuth.password.isEmpty()) {
    server.send(503, "application/json", "{\"success\":false,\"error\":\"credentials_unavailable\"}");
    return false;
  }
  if (server.authenticate(config.webAuth.username.c_str(), config.webAuth.password.c_str())) {
    return true;
  }
  server.requestAuthentication(BASIC_AUTH, "SMS Forwarder");
  return false;
}

static String jsonError(const char* key) {
  DynamicJsonDocument doc(256);
  doc["success"] = false;
  doc["error"] = i18nGet(key);
  String response;
  serializeJson(doc, response);
  return response;
}

static String jsonMessage(const char* key) {
  DynamicJsonDocument doc(256);
  doc["success"] = true;
  doc["message"] = i18nGet(key);
  String response;
  serializeJson(doc, response);
  return response;
}

static bool saveConfigOrSendError(Config& candidate) {
  if (saveConfig(candidate)) {
    config = std::move(candidate);
    return true;
  }
  server.send(500, "application/json", "{\"success\":false,\"error\":\"config_save_failed\"}");
  return false;
}

static String readJsonField(const char* key) {
  String body = server.arg("plain");
  if (body.isEmpty()) return "";
  DynamicJsonDocument doc(1024);
  if (deserializeJson(doc, body) != DeserializationError::Ok) {
    return "";
  }
  JsonVariant value = doc[key];
  return value.isNull() ? "" : value.as<String>();
}

static bool readJsonBoolField(const char* key, bool& valueOut) {
  String body = server.arg("plain");
  if (body.isEmpty()) return false;
  DynamicJsonDocument doc(512);
  if (deserializeJson(doc, body) != DeserializationError::Ok) {
    return false;
  }
  JsonVariantConst value = doc[key];
  if (value.is<bool>()) { valueOut = value.as<bool>(); return true; }
  if (value.is<int>() && (value == 0 || value == 1)) { valueOut = value == 1; return true; }
  JsonString text = value.as<JsonString>();
  return !text.isNull() && text.size() == strlen(text.c_str()) && parseBooleanInput(text.c_str(), valueOut);
}

static void sendRangeError(const char* field, int minValue, int maxValue) {
  DynamicJsonDocument doc(256);
  doc["success"] = false;
  doc["error"] = "invalid_range";
  doc["field"] = field;
  doc["min"] = minValue;
  doc["max"] = maxValue;
  sendJsonDocument(400, doc);
}

static void sendAllowedValueError(const char* field);

static bool parseBoundedIntArg(const char* field, int minValue, int maxValue, int& valueOut) {
  if (!server.hasArg(field)) return true;

  String raw = server.arg(field);
  raw.trim();
  if (raw.isEmpty()) {
    sendRangeError(field, minValue, maxValue);
    return false;
  }

  char* endPtr = nullptr;
  errno = 0;
  long parsed = strtol(raw.c_str(), &endPtr, 10);
  if (errno == ERANGE || endPtr == raw.c_str() || *endPtr != '\0' || parsed < minValue || parsed > maxValue) {
    sendRangeError(field, minValue, maxValue);
    return false;
  }

  valueOut = static_cast<int>(parsed);
  return true;
}

static bool readRequiredId(int& id) {
  String raw = server.arg("id");
  if (parsePositiveIdInput(raw.c_str(), raw.length(), id)) return true;
  sendRangeError("id", 1, INT_MAX);
  return false;
}

static bool isDigitChar(char value) {
  return value >= '0' && value <= '9';
}

static bool parseClockTimeArg(const char* field, int& valueOut) {
  if (!server.hasArg(field)) return true;

  String raw = server.arg(field);
  raw.trim();
  if (raw.length() == 5 && raw.charAt(2) == ':' &&
      isDigitChar(raw.charAt(0)) && isDigitChar(raw.charAt(1)) &&
      isDigitChar(raw.charAt(3)) && isDigitChar(raw.charAt(4))) {
    int hour = raw.substring(0, 2).toInt();
    int minute = raw.substring(3, 5).toInt();
    if (hour >= 0 && hour <= 23 && minute >= 0 && minute <= 59) {
      valueOut = hour * 60 + minute;
      return true;
    }
  }

  char* endPtr = nullptr;
  long parsed = strtol(raw.c_str(), &endPtr, 10);
  if (endPtr != raw.c_str() && *endPtr == '\0' && parsed >= 0 && parsed <= 1439) {
    valueOut = static_cast<int>(parsed);
    return true;
  }

  sendAllowedValueError(field);
  return false;
}

static void sendAllowedValueError(const char* field) {
  DynamicJsonDocument doc(256);
  doc["success"] = false;
  doc["error"] = "invalid_value";
  doc["field"] = field;
  sendJsonDocument(400, doc);
}

static bool readSecretArg(const char* field, const String& current, String& candidate, size_t maxLength) {
  candidate = current;
  String actionField = String(field) + "Action";
  String value = server.arg(field);
  String action = server.hasArg(actionField) ? server.arg(actionField) : value.isEmpty() ? "keep" : "replace";
  if (action == "keep") return true;
  if (action == "clear") {
    candidate = "";
    return true;
  }
  if (action != "replace" || value.isEmpty() || value.length() > maxLength) {
    sendAllowedValueError(field);
    return false;
  }
  candidate = value;
  return true;
}

// Form checkboxes are absent when unchecked. A posted value must be explicit.
static bool readFormToggle(const char* field, bool& value) {
  if (!server.hasArg(field)) { value = false; return true; }
  String raw = server.arg(field);
  if (raw.length() && raw.length() == strlen(raw.c_str()) && parseBooleanInput(raw.c_str(), value)) return true;
  sendAllowedValueError(field);
  return false;
}

static String formatOperatorDisplay(const String& code, const String& fallback) {
  String name = getOperatorNameByCode(code, getCurrentLangCode());
  if (!name.isEmpty() && name != code) {
    return name;
  }
  if (!fallback.isEmpty() && fallback != "Unknown") {
    return fallback;
  }
  if (!code.isEmpty() && code != "Unknown") {
    return code;
  }
  return String(i18nGet("value_unknown"));
}

static String formatMaybeUnknown(const String& value) {
  if (value.isEmpty() || value == "Unknown") {
    return String(i18nGet("value_unknown"));
  }
  return value;
}

void initWebServer() {
  server.on("/", HTTP_GET, []() {
    if (!ensureAuthenticated()) return;
    server.send_P(200, "text/html", INDEX_HTML);
  });
  
  server.on("/api/status", HTTP_GET, AUTH_WRAP(handleGetStatus));
  server.on("/api/config", HTTP_GET, AUTH_WRAP(handleGetConfig));
  server.on("/api/battery", HTTP_GET, AUTH_WRAP(handleGetBattery));
  server.on("/api/system/version", HTTP_GET, AUTH_WRAP(handleGetVersion));
  server.on("/api/system/info", HTTP_GET, AUTH_WRAP(handleGetSystemInfo));
  server.on("/api/system/time", HTTP_GET, AUTH_WRAP(handleGetTimeStatus));
  server.on("/api/logs", HTTP_GET, AUTH_WRAP(handleGetLogs));
  server.on("/api/logs", HTTP_DELETE, AUTH_WRAP(handleClearLogs));
  server.on("/api/statistics", HTTP_GET, AUTH_WRAP(handleGetStatistics));
  server.on("/api/statistics", HTTP_DELETE, AUTH_WRAP(handleResetStatistics));
  server.on("/api/debug/restart", HTTP_POST, AUTH_WRAP(handleDebugRestart));
  server.on("/api/debug/system", HTTP_GET, AUTH_WRAP(handleDebugSystem));
  server.on("/api/debug/sd", HTTP_POST, AUTH_WRAP(handleStartSdCheck));
  server.on("/api/debug/sd", HTTP_GET, AUTH_WRAP(handleGetSdCheck));
  server.on("/api/debug/at", HTTP_POST, AUTH_WRAP(handleDebugAT));
  server.on("/api/debug/at/status", HTTP_GET, AUTH_WRAP(handleDebugATStatus));
  server.on("/api/debug/wifi", HTTP_POST, AUTH_WRAP(handleDebugWiFi));
  server.on("/api/debug/network", HTTP_POST, AUTH_WRAP(handleDebugNetwork));
  server.on("/api/debug/notification", HTTP_POST, AUTH_WRAP(handleDebugNotification));
  server.on("/api/debug/time", HTTP_POST, AUTH_WRAP(handleDebugTimeSync));
  server.on("/api/debug/time", HTTP_GET, AUTH_WRAP(handleDebugTimeSyncStatus));
  server.on("/api/debug/echo", HTTP_POST, AUTH_WRAP(handleDebugEcho));
  server.on("/api/debug/led", HTTP_POST, AUTH_WRAP(handleDebugLED));
  server.on("/api/config/wifi", HTTP_POST, AUTH_WRAP(handleSetConfig));
  server.on("/api/config/lang", HTTP_POST, AUTH_WRAP(handleSetLanguage));
  server.on("/api/config/notification", HTTP_POST, AUTH_WRAP(handleSetNotificationConfig));
  server.on("/api/config/battery", HTTP_POST, AUTH_WRAP(handleSetBatteryConfig));
  server.on("/api/config/led", HTTP_POST, AUTH_WRAP(handleSetLEDConfig));
  server.on("/api/config/network", HTTP_POST, AUTH_WRAP(handleSetNetworkConfig));
  server.on("/api/config/smsfilter", HTTP_POST, AUTH_WRAP(handleSetSMSFilterConfig));
  server.on("/api/config/system", HTTP_POST, AUTH_WRAP(handleSetSystemConfig));
  server.on("/api/test/notification", HTTP_POST, AUTH_WRAP(handleTestNotification));
  server.on("/api/test/notification", HTTP_GET, AUTH_WRAP(handleGetNotificationTest));
  server.on("/api/sim/reset", HTTP_POST, AUTH_WRAP(handleResetSIM));

  server.on("/api/sms", HTTP_GET, AUTH_WRAP(handleGetSMS));
  server.on("/api/sms", HTTP_DELETE, AUTH_WRAP(handleClearSMS));
  server.on("/api/sms/delete", HTTP_POST, AUTH_WRAP(handleDeleteSMS));
  server.on("/api/sms/forward", HTTP_POST, AUTH_WRAP(handleForwardSMS));
  server.on("/api/sms/forward/status", HTTP_GET, AUTH_WRAP(handleSMSForwardStatus));
  server.on("/api/sms/send", HTTP_POST, AUTH_WRAP(handleSendSMS));
  server.on("/api/sms/send/status", HTTP_GET, AUTH_WRAP(handleSendSMSStatus));
  server.on("/api/sms/check", HTTP_POST, AUTH_WRAP(handleCheckSMS));
  server.on("/api/forward-status", HTTP_GET, AUTH_WRAP(handleGetForwardStatus));
  server.on("/api/system/status", HTTP_GET, AUTH_WRAP(handleGetSystemStatus));
  server.on("/api/system/refresh", HTTP_POST, AUTH_WRAP(handleRefreshSystemStatus));
  
  server.begin();
  Serial.println("Web server started");
}

static void addCellularDataStatus(JsonDocument& doc, const SystemStatus& status) {
  doc["dataPolicy"] = config.network.dataPolicy;
  doc["dataActivationAllowed"] = networkManager.activationAllowed(status);
  doc["dataAttached"] = status.dataAttached; // retained for older clients
  doc["dataAttachmentKnown"] = status.dataAttachmentKnown && simState == SIM_STATE_READY;
  ObservedDataState cid = networkManager.cid1State();
  if (cid == ObservedDataState::Unknown) doc["dataContextActive"] = nullptr;
  else doc["dataContextActive"] = cid == ObservedDataState::On;
}

void handleGetStatus() {
  touchActivity();
  SystemStatus sysStatus = systemStatus.getStatus();
  BatteryInfo battery = getBatteryInfo();
  String operatorName = formatOperatorDisplay(sysStatus.operatorCode, sysStatus.operatorName);
  String homeOperatorName = formatOperatorDisplay(sysStatus.homeOperatorCode, sysStatus.homeOperatorName);
  String networkType = formatMaybeUnknown(sysStatus.networkType);

  DynamicJsonDocument doc(2560);
  doc["signal"] = sysStatus.signalStrength;
  doc["network"] = sysStatus.networkConnected ? "Connected" : "Disconnected";
  doc["simStatus"] = sysStatus.simReady ? "Ready" : "Not Ready";
  doc["operator"] = operatorName;
  doc["operatorCode"] = sysStatus.operatorCode;
  doc["homeOperator"] = homeOperatorName;
  doc["homeOperatorCode"] = sysStatus.homeOperatorCode;
  doc["networkType"] = networkType;
  doc["isRoaming"] = sysStatus.isRoaming;
  doc["smsReceptionConfirmed"] = smsReceptionConfirmed();
  doc["smsAvailable"] = sysStatus.networkConnected && smsReceptionConfirmed();
  doc["csRegistered"] = sysStatus.csRegistered;
  doc["epsRegistered"] = sysStatus.epsRegistered;
  addCellularDataStatus(doc, sysStatus);
  doc["wifiConnected"] = (WiFi.status() == WL_CONNECTED);
  doc["wifiRssi"] = WiFi.RSSI();
  doc["wifiIp"] = WiFi.localIP().toString();
  doc["ledStatus"] = getLedStatus();
  doc["ledReason"] = getLedReason();
  doc["ledEnabled"] = config.led.enabled;
  doc["ledBrightness"] = config.led.brightness;
  doc["ledQuietHoursEnabled"] = config.led.quietHoursEnabled;
  doc["ledQuietActive"] = isLedQuietHoursActive();
  doc["battery"] = battery.percentage;
  doc["batteryDisplay"] = battery.displayPercentage;
  doc["batteryAvailable"] = battery.available;
  doc["voltage"] = battery.voltage;
  doc["isCharging"] = battery.isCharging;
  doc["memory"] = ESP.getFreeHeap() / 1024;
  doc["timestamp"] = millis();
  sendJsonDocument(200, doc);
}

void handleGetConfig() {
  touchActivity();
  DynamicJsonDocument doc(16384);
  populatePublicConfig(doc);
  JsonObject wifi = doc["wifi"].as<JsonObject>();
  wifi["dns1Current"] = WiFi.dnsIP(0).toString();
  IPAddress dns2 = WiFi.dnsIP(1);
  wifi["dns2Current"] = (dns2 == IPAddress(0, 0, 0, 0)) ? "" : dns2.toString();
  sendJsonDocument(200, doc);
}

void handleSetConfig() {
  touchActivity();
  String ssid = server.arg("ssid");
  String password;
  if (!readSecretArg("password", config.wifi.password, password, 63)) return;
  if (ssid.length() > 32 || (!password.isEmpty() && password.length() < 8)) {
    sendAllowedValueError("ssid_or_password");
    return;
  }
  
  if (!ssid.isEmpty()) {
    Config candidate = config;
    candidate.wifi.ssid = ssid;
    candidate.wifi.password = password;
    if (!readFormToggle("useCustomDns", candidate.wifi.useCustomDns) ||
        !readFormToggle("forceStaticDns", candidate.wifi.forceStaticDns)) return;
    candidate.wifi.staticIp = server.arg("staticIp");
    candidate.wifi.staticGateway = server.arg("staticGateway");
    candidate.wifi.staticSubnet = server.arg("staticSubnet");
    candidate.wifi.dns1 = server.arg("dns1");
    candidate.wifi.dns2 = server.arg("dns2");
    
    if (!saveConfigOrSendError(candidate)) return;
    
    LOGI("WEB", "web_wifi_updated", ssid.c_str());
    server.send(200, "application/json", "{\"success\":true}");

    connectWiFi();
  } else {
    server.send(400, "application/json", jsonError("web_err_ssid_empty"));
  }
}

void handleGetBattery() {
  touchActivity();
  BatteryInfo battery = getBatteryInfo();
  DynamicJsonDocument doc(512);
  doc["available"] = battery.available;
  doc["voltage"] = battery.voltage;
  doc["percentage"] = battery.percentage;
  doc["displayPercentage"] = battery.displayPercentage;
  doc["isCharging"] = battery.isCharging;
  doc["isLowBattery"] = battery.isLowBattery;
  doc["chargeRate"] = battery.chargeRate;
  doc["timestamp"] = millis();
  sendJsonDocument(200, doc);
}

void handleDebugSystem() {
  touchActivity();
  server.send(200, "application/json", "{\"status\":\"ok\"}");
}

void handleStartSdCheck() {
  touchActivity();
  int id;
  switch (startSdCardCheck(id)) {
    case SdCheckStart::Busy:
      server.send(409, "application/json", jsonError("web_sd_check_busy"));
      return;
    case SdCheckStart::NeedsRestart:
      server.send(503, "application/json", jsonError("web_sd_check_restart"));
      return;
    case SdCheckStart::Unavailable:
      server.send(503, "application/json", jsonError("web_sd_check_unavailable"));
      return;
    case SdCheckStart::Started: break;
  }
  StaticJsonDocument<128> doc;
  doc["id"] = id;
  doc["complete"] = false;
  sendJsonDocument(202, doc);
}

void handleGetSdCheck() {
  touchActivity();
  int id;
  if (!readRequiredId(id)) return;
  SdCardCheck result;
  if (!getSdCardCheck(id, result)) {
    server.send(404, "application/json", jsonError("web_sd_check_not_found"));
    return;
  }
  StaticJsonDocument<256> doc;
  doc["id"] = id;
  doc["complete"] = result.state != SdCheckState::Checking;
  if (result.state == SdCheckState::Ok) {
    doc["status"] = "ok";
    doc["capacityBytes"] = result.capacityBytes;
  } else if (result.state != SdCheckState::Checking) {
    doc["status"] = result.state == SdCheckState::MountFailed ? "mount_failed" : "unmount_failed";
    doc["driverError"] = result.driverError;
    doc["stage"] = result.stage;
    if (result.fatResult >= 0) doc["fatResult"] = result.fatResult;
  }
  sendJsonDocument(200, doc);
}

void handleDebugTimeSync() {
  touchActivity();
  if (hasActiveModemAsyncJob()) {
    server.send(409, "application/json", "{\"success\":false,\"error\":\"modem_job_busy\"}");
    return;
  }
  const auto& previous = getManualTimeSyncResult();
  if (previous.id && !previous.complete) {
    server.send(409, "application/json", "{\"success\":false,\"error\":\"time_sync_busy\"}");
    return;
  }
  LOGI("TIME", "time_sync_manual_start");

  if (server.arg("async") == "1") {
    DynamicJsonDocument doc(128);
    doc["id"] = startManualTimeSync();
    doc["complete"] = false;
    sendJsonDocument(202, doc);
    return;
  }

  bool ok = WiFi.status() == WL_CONNECTED ? initTimeSync() : syncTimeFromModem();
  const char* source = ok ? getTimeSyncSource() : "none";

  if (ok) {
    LOGI("TIME", "time_sync_manual_ok", source);
  } else {
    LOGW("TIME", "time_sync_manual_fail");
  }

  DynamicJsonDocument doc(256);
  doc["success"] = ok;
  doc["source"] = source;
  sendJsonDocument(200, doc);
}

void handleDebugTimeSyncStatus() {
  touchActivity();
  int id = 0;
  if (!readRequiredId(id)) return;
  const auto& result = getManualTimeSyncResult();
  if (result.id != id) {
    server.send(404, "application/json", "{\"success\":false,\"error\":\"job_not_found\"}");
    return;
  }
  DynamicJsonDocument doc(256);
  doc["id"] = id;
  doc["complete"] = result.complete;
  if (result.complete) {
    doc["success"] = result.source != "none";
    doc["source"] = result.source;
  }
  server.sendHeader("Cache-Control", "no-store");
  sendJsonDocument(200, doc);
}

void handleDebugRestart() {
  touchActivity();
  server.send(200, "application/json", "{\"success\":true}");
  delay(1000);
  ESP.restart();
}

void handleDebugAT() {
  touchActivity();
  String command = server.arg("command");
  if (command.isEmpty()) {
    command = readJsonField("command");
  }
  if (command.isEmpty()) {
    server.send(400, "application/json", "{\"error\":\"Missing command\"}");
    return;
  }

  uint32_t jobId = 0;
  ModemAsyncSubmitStatus submitStatus = queueAsyncATCommand(command, jobId);
  if (submitStatus == MODEM_ASYNC_SUBMIT_BUSY) {
    server.send(409, "application/json", "{\"success\":false,\"error\":\"modem_job_busy\"}");
    return;
  }
  if (submitStatus != MODEM_ASYNC_SUBMIT_ACCEPTED) {
    server.send(503, "application/json", "{\"success\":false,\"error\":\"job_lock_failed\"}");
    return;
  }

  DynamicJsonDocument doc(256);
  doc["success"] = true;
  doc["queued"] = true;
  doc["jobId"] = jobId;
  sendJsonDocument(202, doc);
}

void handleDebugATStatus() {
  touchActivity();
  int jobId = 0;
  if (!readRequiredId(jobId)) return;
  ModemAsyncJobResult job;
  if (!getAsyncATJobResult(jobId, job)) {
    server.send(404, "application/json", "{\"success\":false,\"error\":\"job_not_found\"}");
    return;
  }

  DynamicJsonDocument doc(1536);
  doc["success"] = true;
  doc["queued"] = !job.running && !job.complete;
  doc["running"] = job.running;
  doc["complete"] = job.complete;
  doc["jobId"] = job.id;
  if (job.complete) {
    doc["response"] = job.response;
  }
  sendJsonDocument(200, doc);
}

void handleDebugWiFi() {
  touchActivity();
  diagnoseWiFi();
  server.send(200, "application/json", "{\"success\":true}");
}

void handleSetLanguage() {
  touchActivity();
  if (!server.hasArg("lang")) {
    server.send(400, "application/json", "{\"success\":false,\"error\":\"missing_lang\"}");
    return;
  }
  String lang = server.arg("lang");
  lang.trim();
  lang.toLowerCase();
  Config candidate = config;
  if (lang.startsWith("zh")) {
    candidate.lang = "zh";
  } else if (lang.startsWith("en")) {
    candidate.lang = "en";
  } else {
    candidate.lang = "auto";
  }
  if (!saveConfigOrSendError(candidate)) return;
  LOGI("WEB", "web_lang_updated", config.lang.c_str());
  server.send(200, "application/json", "{\"success\":true}");
}

void handleDebugNetwork() {
  touchActivity();
  String url = server.arg("url");
  String method = server.arg("method");
  String payload = server.arg("payload");
  diagnoseNetwork(url, method, payload);
  server.send(200, "application/json", "{\"success\":true}");
}

void handleDebugNotification() {
  touchActivity();
  handleTestNotification();
}

void handleGetVersion() {
  touchActivity();
  DynamicJsonDocument doc(256);
  doc["version"] = "1.0.0";
  doc["buildTime"] = String(__DATE__) + " " + String(__TIME__);
  doc["chipModel"] = ESP.getChipModel();
  sendJsonDocument(200, doc);
}

void handleGetStatistics() {
  touchActivity();
  if (!statisticsManager.isReady()) {
    server.send(503, "application/json", jsonError("web_err_stats_unavailable"));
    return;
  }
  Statistics stats = statisticsManager.getStatistics();
  DynamicJsonDocument doc(256);
  doc["totalSMSReceived"] = stats.totalSMSReceived;
  doc["totalSMSForwarded"] = stats.totalSMSForwarded;
  doc["totalSMSFiltered"] = stats.totalSMSFiltered;
  doc["totalPushSuccess"] = stats.totalPushSuccess;
  doc["totalPushFailed"] = stats.totalPushFailed;
  doc["totalRetries"] = stats.totalRetries;
  doc["uptime"] = stats.uptime;
  sendJsonDocument(200, doc);
}

void handleResetStatistics() {
  touchActivity();
  if (!statisticsManager.isReady()) {
    server.send(503, "application/json", jsonError("web_err_stats_unavailable"));
    return;
  }
  if (!statisticsManager.resetStatistics()) {
    server.send(500, "application/json", "{\"success\":false,\"error\":\"statistics_save_failed\"}");
    return;
  }
  LOGI("WEB", "web_stats_reset");
  server.send(200, "application/json", "{\"success\":true}");
}

void handleGetLogs() {
  touchActivity();
  String minLevel = server.arg("level");
  String filter = server.arg("filter");
  uint8_t level = minLevel.isEmpty() ? 0 : minLevel.toInt();
  size_t offset = 0;
  size_t limit = 100;

  if (server.hasArg("offset")) {
    long parsedOffset = server.arg("offset").toInt();
    if (parsedOffset > 0) {
      offset = static_cast<size_t>(parsedOffset);
    }
  }
  if (server.hasArg("limit")) {
    long parsedLimit = server.arg("limit").toInt();
    if (parsedLimit > 0) {
      limit = static_cast<size_t>(parsedLimit);
    }
  }
  
  String response = logManager.getLogsAsJson(level, filter, offset, limit);
  server.send(200, "application/json", response);
}

void handleClearLogs() {
  touchActivity();
  logManager.clearLogs();
  server.send(200, "application/json", "{\"success\":true}");
}

static bool requireTlsWatchdogBudget(int handshakeSeconds, int watchdogSeconds) {
  if (tlsHandshakeFitsWatchdog(handshakeSeconds, watchdogSeconds)) return true;
  const int minimumWatchdogSeconds = handshakeSeconds + kTlsWatchdogMarginSeconds;
  DynamicJsonDocument doc(512);
  doc["success"] = false;
  doc["error"] = i18nFormat("web_err_tls_watchdog", String(minimumWatchdogSeconds).c_str());
  doc["minimumWatchdogSeconds"] = minimumWatchdogSeconds;
  sendJsonDocument(400, doc);
  return false;
}

void handleSetNotificationConfig() {
  touchActivity();
  LOGI("WEB", "web_notify_update_start");
  Config candidate = config;
  for (const auto& channel : notificationChannels) {
    if (!readFormToggle(channel.formToggle, channel.toggle(candidate))) return;
  }
  int handshakeSeconds = candidate.tls.handshakeTimeoutSeconds;
  if (!parseBoundedIntArg("tlsHandshakeTimeoutSeconds", kMinTlsHandshakeTimeoutSeconds,
                         kMaxTlsHandshakeTimeoutSeconds, handshakeSeconds)) return;
  if (!requireTlsWatchdogBudget(handshakeSeconds, candidate.watchdog.timeout)) return;
  candidate.tls.handshakeTimeoutSeconds = static_cast<uint16_t>(handshakeSeconds);
  if (!readSecretArg("barkKey", config.bark.key, candidate.bark.key, 256) ||
      !readSecretArg("barkUrl", config.bark.url, candidate.bark.url, 2048) ||
      !readSecretArg("serverChanKey", config.serverChan.key, candidate.serverChan.key, 256) ||
      !readSecretArg("serverChanUrl", config.serverChan.url, candidate.serverChan.url, 2048) ||
      !readSecretArg("telegramToken", config.telegram.token, candidate.telegram.token, 256) ||
      !readSecretArg("telegramChatId", config.telegram.chatId, candidate.telegram.chatId, 128) ||
      !readSecretArg("telegramUrl", config.telegram.url, candidate.telegram.url, 2048) ||
      !readSecretArg("dingtalkWebhook", config.dingtalk.webhook, candidate.dingtalk.webhook, 2048) ||
      !readSecretArg("feishuWebhook", config.feishu.webhook, candidate.feishu.webhook, 2048) ||
      !readSecretArg("customUrl", config.custom.url, candidate.custom.url, 2048) ||
      !readSecretArg("customKey", config.custom.key, candidate.custom.key, 512)) return;
  struct Field { const char* name; const String& value; bool required; bool url; };
  const Field fields[] = {
    {"barkUrl", candidate.bark.url, candidate.bark.enabled, true},
    {"barkKey", candidate.bark.key, candidate.bark.enabled, false},
    {"serverChanUrl", candidate.serverChan.url, candidate.serverChan.enabled, true},
    {"serverChanKey", candidate.serverChan.key, candidate.serverChan.enabled, false},
    {"telegramUrl", candidate.telegram.url, false, true}, // documented API default
    {"telegramToken", candidate.telegram.token, candidate.telegram.enabled, false},
    {"telegramChatId", candidate.telegram.chatId, candidate.telegram.enabled, false},
    {"dingtalkWebhook", candidate.dingtalk.webhook, candidate.dingtalk.enabled, true},
    {"feishuWebhook", candidate.feishu.webhook, candidate.feishu.enabled, true},
    {"customUrl", candidate.custom.url, candidate.custom.enabled, true},
  };
  for (const auto& field : fields) {
    HttpEndpoint endpoint;
    if (field.value.isEmpty() ? field.required : (field.url && !parseHttpEndpoint(field.value.c_str(), endpoint))) {
      sendAllowedValueError(field.name);
      return;
    }
  }
  if (server.hasArg("privateCaHost")) candidate.tls.privateCaHost = server.arg("privateCaHost");
  if (!candidate.tls.privateCaHost.isEmpty()) {
    HttpEndpoint endpoint;
    String url = "https://" + candidate.tls.privateCaHost;
    if (!parseHttpEndpoint(url.c_str(), endpoint) || !candidate.tls.privateCaHost.equalsIgnoreCase(endpoint.host.c_str())) {
      sendAllowedValueError("privateCaHost");
      return;
    }
  }
  
  // Save config / 保存配置
  if (!saveConfigOrSendError(candidate)) return;
  
  LOGI("WEB", "web_notify_updated");
  server.send(200, "application/json", "{\"success\":true}");
}

void handleTestNotification() {
  touchActivity();
  String testMessage = server.arg("message");
  if (testMessage.isEmpty()) {
    testMessage = readJsonField("message");
  }
  if (testMessage.isEmpty()) {
    testMessage = i18nFormat("web_test_message", String(millis()).c_str());
  }
  
  uint32_t jobId = 0;
  if (!notificationManager.startTest(testMessage, jobId)) {
    server.send(503, "application/json", "{\"success\":false,\"error\":\"notification_test_busy\"}");
    return;
  }
  DynamicJsonDocument doc(256);
  doc["id"] = jobId;
  doc["complete"] = false;
  sendJsonDocument(202, doc);
}

void handleGetNotificationTest() {
  int jobId = 0;
  if (!readRequiredId(jobId)) return;
  NotificationTestResult result;
  if (!notificationManager.getTestResult(static_cast<uint32_t>(jobId), result)) {
    server.send(404, "application/json", "{\"success\":false,\"error\":\"notification_test_not_found\"}");
    return;
  }
  DynamicJsonDocument doc(768);
  doc["id"] = result.id;
  doc["complete"] = result.complete;
  JsonObject results = doc.createNestedObject("results");
  int total = 0;
  int successCount = 0;
  for (const auto& channel : notificationChannels) {
    if (!(result.enabledMask & channel.mask)) continue;
    bool success = (result.successMask & channel.mask) != 0;
    results[channel.id] = success;
    total++;
    if (success) successCount++;
  }
  doc["total"] = total;
  doc["success"] = successCount;
  sendJsonDocument(200, doc);
}

void handleSetBatteryConfig() {
  touchActivity();
  int lowThreshold = config.battery.lowThreshold;
  int criticalThreshold = config.battery.criticalThreshold;
  if (!parseBoundedIntArg("lowThreshold", 5, 50, lowThreshold)) return;
  if (!parseBoundedIntArg("criticalThreshold", 1, 20, criticalThreshold)) return;
  if (criticalThreshold >= lowThreshold) {
    criticalThreshold = lowThreshold - 1;
    if (criticalThreshold < 1) criticalThreshold = 1;
  }

  Config candidate = config;
  candidate.battery.lowThreshold = lowThreshold;
  candidate.battery.criticalThreshold = criticalThreshold;
  if (!readFormToggle("battery-alert-enabled", candidate.battery.alertEnabled) ||
      !readFormToggle("low-battery-alert-enabled", candidate.battery.lowBatteryAlertEnabled) ||
      !readFormToggle("charging-alert-enabled", candidate.battery.chargingAlertEnabled) ||
      !readFormToggle("full-charge-alert-enabled", candidate.battery.fullChargeAlertEnabled)) return;
  
  if (!saveConfigOrSendError(candidate)) return;
  LOGI("WEB", "web_battery_updated");
  server.send(200, "application/json", "{\"success\":true}");
}

void handleSetLEDConfig() {
  touchActivity();
  int brightness = config.led.brightness;
  int quietStartMinutes = config.led.quietStartMinutes;
  int quietEndMinutes = config.led.quietEndMinutes;

  if (!parseBoundedIntArg("brightness", 1, 100, brightness)) return;
  if (!parseClockTimeArg("quietStart", quietStartMinutes)) return;
  if (!parseClockTimeArg("quietEnd", quietEndMinutes)) return;

  Config candidate = config;
  if (!readFormToggle("led-enabled", candidate.led.enabled) ||
      !readFormToggle("led-quiet-enabled", candidate.led.quietHoursEnabled)) return;
  if (candidate.led.quietHoursEnabled && quietStartMinutes == quietEndMinutes) {
    sendAllowedValueError("quietEnd");
    return;
  }

  candidate.led.brightness = brightness;
  candidate.led.quietStartMinutes = quietStartMinutes;
  candidate.led.quietEndMinutes = quietEndMinutes;

  if (!saveConfigOrSendError(candidate)) return;
  if (isLedOutputSuppressed()) {
    setRGBLED(0, 0, 0);
  } else {
    updateSystemLED();
  }
  LOGI("WEB", "web_led_config_updated");
  server.send(200, "application/json", "{\"success\":true}");
}

void handleSetNetworkConfig() {
  touchActivity();
  String apnUser;
  String apnPass;
  if (!readSecretArg("apnUser", config.network.apnUser, apnUser, 64) ||
      !readSecretArg("apnPass", config.network.apnPass, apnPass, 64)) return;
  std::string authCommand;
  if (!buildPdpAuthCommand(apnUser.c_str(), apnPass.c_str(), authCommand)) {
    sendAllowedValueError("apnUser_or_apnPass");
    return;
  }
  const char* atFields[] = {"apn", "apnUser", "apnPass"};
  for (const char* field : atFields) {
    String value = server.arg(field);
    if (server.hasArg(field) && !isSafeAtField(value.c_str(), value.length())) {
      sendAllowedValueError(field);
      return;
    }
  }
  int signalCheckInterval = config.network.signalCheckInterval;
  int operatorMode = config.network.operatorMode;
  int radioMode = config.network.radioMode;
  int dataPolicy = config.network.dataPolicy;
  if (!parseBoundedIntArg("signalCheckInterval", 10, 300, signalCheckInterval)) return;
  if (!parseBoundedIntArg("operatorMode", 0, 4, operatorMode)) return;
  if (!parseBoundedIntArg("radioMode", 2, 38, radioMode)) return;
  if (server.hasArg("radioMode") && radioMode != 2 && radioMode != 38) {
    sendAllowedValueError("radioMode");
    return;
  }
  if (!parseBoundedIntArg("dataPolicy", DATA_POLICY_ALWAYS_OFF, DATA_POLICY_ALWAYS_ON, dataPolicy)) return;

  Config candidate = config;
  if (!readFormToggle("roaming-alert-enabled", candidate.network.roamingAlertEnabled) ||
      !readFormToggle("auto-disable-data-roaming", candidate.network.autoDisableDataRoaming) ||
      !readFormToggle("allow-sms-data-roaming", candidate.network.allowSmsDataRoaming)) return;
  candidate.network.signalCheckInterval = signalCheckInterval;
  candidate.network.operatorMode = operatorMode;
  candidate.network.radioMode = radioMode;
  candidate.network.dataPolicy = dataPolicy;
  if (server.hasArg("apn")) candidate.network.apn = server.arg("apn");
  candidate.network.apnUser = apnUser;
  candidate.network.apnPass = apnPass;
  
  if (!saveConfigOrSendError(candidate)) return;
  LOGI("WEB", "web_network_updated");
  server.send(200, "application/json", "{\"success\":true,\"restartRequired\":true}");
}

void handleSetSMSFilterConfig() {
  touchActivity();
  Config candidate = config;
  if (!readFormToggle("whitelist-enabled", candidate.smsFilter.whitelistEnabled) ||
      !readFormToggle("keyword-filter-enabled", candidate.smsFilter.keywordFilterEnabled)) return;
  if (server.hasArg("whitelist")) candidate.smsFilter.whitelist = server.arg("whitelist");
  if (server.hasArg("blockedKeywords")) candidate.smsFilter.blockedKeywords = server.arg("blockedKeywords");

  if (!saveConfigOrSendError(candidate)) return;
  smsFilter.loadFromConfigStrings(config.smsFilter.whitelist, config.smsFilter.blockedKeywords);
  LOGI("WEB", "web_smsfilter_updated");
  server.send(200, "application/json", "{\"success\":true}");
}

void handleSetSystemConfig() {
  touchActivity();
  int reportHour = config.reporting.reportHour;
  int sleepTimeout = config.sleep.timeout;
  int sleepMode = config.sleep.mode;
  int watchdogTimeout = config.watchdog.timeout;
  int timezoneOffsetMinutes = config.time.timezoneOffsetMinutes;
  if (!parseBoundedIntArg("reportHour", 0, 23, reportHour)) return;
  if (!parseBoundedIntArg("sleep-timeout", 60, 86400, sleepTimeout)) return;
  if (!parseBoundedIntArg("sleep-mode", 0, 1, sleepMode)) return;
  if (!parseBoundedIntArg("wdt-timeout", 10, 300, watchdogTimeout)) return;
  if (!parseBoundedIntArg("timezoneOffsetMinutes", -720, 840, timezoneOffsetMinutes)) return;
  if (!requireTlsWatchdogBudget(config.tls.handshakeTimeoutSeconds, watchdogTimeout)) return;
  // Queued jobs retain their original TLS settings, even after the form changes.
  if (watchdogTimeout < config.watchdog.timeout && notificationManager.hasPendingWork()) {
    server.send(409, "application/json", jsonError("web_err_watchdog_busy"));
    return;
  }
  
  String webAuthUsername = server.arg("web-auth-username");
  String webAuthPassword = server.arg("web-auth-password");
  webAuthUsername.trim();
  webAuthPassword.trim();
  if (webAuthUsername.length() > 64 || (!webAuthPassword.isEmpty() && (webAuthPassword.length() < 12 || webAuthPassword.length() > 64))) {
    sendAllowedValueError("web-auth-password");
    return;
  }
  bool webAuthEnabled;
  if (!readFormToggle("web-auth-enabled", webAuthEnabled)) return;
  if (webAuthEnabled && webAuthUsername.isEmpty()) {
    server.send(400, "application/json", jsonError("web_err_webauth_username"));
    return;
  }
  if (webAuthEnabled && config.webAuth.password.isEmpty() && webAuthPassword.isEmpty()) {
    server.send(400, "application/json", jsonError("web_err_webauth_password"));
    return;
  }
  Config candidate = config;
  candidate.webAuth.enabled = webAuthEnabled;
  if (!webAuthUsername.isEmpty()) {
    candidate.webAuth.username = webAuthUsername;
  }
  if (!webAuthPassword.isEmpty()) {
    candidate.webAuth.password = webAuthPassword;
  }

  if (!readFormToggle("daily-report-enabled", candidate.reporting.dailyReportEnabled) ||
      !readFormToggle("weekly-report-enabled", candidate.reporting.weeklyReportEnabled) ||
      !readFormToggle("at-command-echo", candidate.debug.atCommandEcho) ||
      !readFormToggle("sleep-enabled", candidate.sleep.enabled)) return;
  candidate.reporting.reportHour = reportHour;
  candidate.time.timezoneOffsetMinutes = timezoneOffsetMinutes;
  candidate.sleep.timeout = sleepTimeout;
  candidate.sleep.mode = sleepMode;
  candidate.watchdog.timeout = watchdogTimeout;

  if (!saveConfigOrSendError(candidate)) return;
  sleepManager.configure(config.sleep.enabled, config.sleep.timeout, config.sleep.mode);
  LOGI("WEB", "web_system_updated");
  watchdogManager.disableWatchdog();
  watchdogManager.initWatchdog();
  server.send(200, "application/json", "{\"success\":true}");
}

void handleGetSystemInfo() {
  touchActivity();
  static String cachedInfo = "";
  
  if (cachedInfo.isEmpty()) {
    DynamicJsonDocument doc(512);
    doc["totalMemory"] = ESP.getHeapSize() / 1024;
    doc["cpuFreq"] = ESP.getCpuFreqMHz();
    doc["flashSize"] = ESP.getFlashChipSize() / (1024 * 1024);
    doc["chipModel"] = ESP.getChipModel();
    doc["chipRevision"] = ESP.getChipRevision();
    doc["chipCores"] = ESP.getChipCores();
    serializeJson(doc, cachedInfo);
  }
  
  server.send(200, "application/json", cachedInfo);
}

void handleGetTimeStatus() {
  touchActivity();
  uint64_t epochMs = getEpochMillis();
  bool synced = isTimeSynced();
  String source = getTimeSyncSource();
  DynamicJsonDocument doc(256);
  doc["synced"] = synced;
  char epochBuf[24];
  snprintf(epochBuf, sizeof(epochBuf), "%llu", static_cast<unsigned long long>(epochMs));
  doc["epochMs"] = serialized(epochBuf);
  doc["source"] = source;
  doc["timezoneOffsetMinutes"] = getConfiguredTimezoneOffsetMinutes();
  sendJsonDocument(200, doc);
}

void handleGetSMS() {
  touchActivity();
  Statistics stats = statisticsManager.getStatistics();
  size_t total = static_cast<size_t>(smsStorage.getSMSCount());
  size_t offset = readSizeArgOrDefault("offset", 0, total);
  size_t limit = readSizeArgOrDefault("limit", total, MAX_SMS_COUNT);
  if (offset > total) offset = total;
  if (limit > MAX_SMS_COUNT) limit = MAX_SMS_COUNT;
  size_t available = total - offset;
  size_t returned = (limit < available) ? limit : available;

  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "application/json", "");

  String header = "{\"stats\":{\"ready\":";
  header += statisticsManager.isReady() ? "true" : "false";
  header += ",\"received\":";
  header += String(stats.totalSMSReceived);
  header += ",\"forwarded\":";
  header += String(stats.totalSMSForwarded);
  header += ",\"filtered\":";
  header += String(stats.totalSMSFiltered);
  header += ",\"stored\":";
  header += String(total);
  header += "},\"pagination\":{\"offset\":";
  header += String(offset);
  header += ",\"limit\":";
  header += String(limit);
  header += ",\"returned\":";
  header += String(returned);
  header += ",\"total\":";
  header += String(total);
  header += "},\"messages\":[";
  server.sendContent(header);

  bool first = true;
  for (size_t index = offset; index < offset + returned; index++) {
    SMSRecord record;
    if (!smsStorage.getSMSAt(index, record)) continue;

    String item;
    item.reserve(record.sender.length() + record.content.length() + record.timestamp.length() +
                 record.status.length() + record.lastAttemptAt.length() + record.lastError.length() + 220);
    if (!first) item += ',';
    item += "{\"id\":";
    item += String(record.id);
    appendJsonStringMember(item, "sender", record.sender);
    appendJsonStringMember(item, "content", record.content);
    appendJsonStringMember(item, "timestamp", record.timestamp);
    appendJsonStringMember(item, "status", record.status);
    item += ",\"forwarded\":";
    item += SMSStorage::isSuccessStatus(record.status) ? "true" : "false";
    item += ",\"retryCount\":";
    item += String(record.retryCount);
    appendJsonStringMember(item, "lastAttemptAt", record.lastAttemptAt);
    appendJsonStringMember(item, "lastError", record.lastError);
    item += ",\"canManualForward\":";
    item += SMSStorage::canManualForward(record.status) ? "true" : "false";
    item += '}';
    server.sendContent(item);
    watchdogManager.feedWatchdog();
    first = false;
  }

  server.sendContent("]}");
  server.sendContent("");
}

void handleClearSMS() {
  touchActivity();
  if (!smsStorage.clearAllSMS()) {
    server.send(500, "application/json", "{\"success\":false,\"error\":\"sms_storage_write_failed\"}");
    return;
  }
  notificationManager.cancelAllSMS();
  retryManager.clearRetries();
  LOGI("WEB", "web_sms_cleared");
  server.send(200, "application/json", "{\"success\":true}");
}

void handleDeleteSMS() {
  touchActivity();
  String id = server.arg("id");
  if (id.isEmpty()) {
    server.send(400, "application/json", "{\"success\":false,\"error\":\"Missing ID\"}");
    return;
  }
  
  int smsId = 0;
  if (!readRequiredId(smsId)) return;

  if (smsStorage.getSMSById(smsId).id == 0) {
    server.send(404, "application/json", jsonError("web_err_sms_not_found"));
    return;
  }
  if (!smsStorage.deleteSMS(smsId)) {
    server.send(500, "application/json", "{\"success\":false,\"error\":\"sms_storage_write_failed\"}");
    return;
  }

  notificationManager.cancelSMS(smsId);
  retryManager.cancelRetry(smsId);
  LOGI("WEB", "web_sms_deleted", id.c_str());
  server.send(200, "application/json", "{\"success\":true}");
}

void handleForwardSMS() {
  touchActivity();
  String id = server.arg("id");
  if (id.isEmpty()) {
    server.send(400, "application/json", jsonError("web_err_missing_id"));
    return;
  }
  
  // Load SMS content / 获取短信内容
  int smsId = 0;
  if (!readRequiredId(smsId)) return;
  SMSRecord sms = smsStorage.getSMSById(smsId);
  if (sms.id == 0) {
    server.send(404, "application/json", jsonError("web_err_sms_not_found"));
    return;
  }
  if (!SMSStorage::canManualForward(sms.status)) {
    server.send(409, "application/json", jsonError("web_sms_forward_conflict"));
    return;
  }
  
  LOGI("WEB", "web_sms_forward_manual", id.c_str(), sms.sender.c_str());
  ForwardAdmission result = notificationManager.submitForward(sms.sender, sms.content, 0, smsId, true);
  if (result == ForwardAdmission::StorageError) {
    server.send(500, "application/json", "{\"success\":false,\"error\":\"sms_storage_write_failed\"}");
    return;
  }
  if (result == ForwardAdmission::Rejected) {
    server.send(409, "application/json", jsonError("web_sms_forward_conflict"));
    return;
  }
  DynamicJsonDocument doc(256);
  doc["success"] = true; // admission only
  doc["id"] = smsId;
  doc["admission"] = result == ForwardAdmission::Queued ? "queued" : "deferred";
  doc["delivered"] = false;
  sendJsonDocument(202, doc);
}

void handleSMSForwardStatus() {
  touchActivity();
  int id = 0;
  if (!readRequiredId(id)) return;
  SMSRecord sms = smsStorage.getSMSById(id);
  if (!sms.id) {
    server.send(404, "application/json", jsonError("web_err_sms_not_found"));
    return;
  }
  DynamicJsonDocument doc(256);
  doc["id"] = sms.id;
  doc["status"] = sms.status;
  doc["delivered"] = SMSStorage::isSuccessStatus(sms.status);
  doc["complete"] = SMSStorage::isTerminalStatus(sms.status);
  sendJsonDocument(200, doc);
}

void handleResetSIM() {
  touchActivity();
  if (hasActiveModemAsyncJob()) {
    server.send(409, "application/json", "{\"success\":false,\"error\":\"modem_job_busy\"}");
    return;
  }
  resetSIMCheck();
  server.send(200, "application/json", jsonMessage("web_sim_reset"));
}

void handleGetForwardStatus() {
  touchActivity();
  Statistics stats = statisticsManager.getStatistics();
  DynamicJsonDocument doc(1024);
  JsonArray platforms = doc.createNestedArray("platforms");

  for (const auto& channel : notificationChannels) {
    if (!channel.enabled(config)) continue;
    JsonObject item = platforms.createNestedObject();
    item["id"] = channel.id;
    item["name"] = i18nGet(channel.nameKey);
    item["enabled"] = true;
  }

  doc["statisticsReady"] = statisticsManager.isReady();
  doc["totalSuccess"] = stats.totalPushSuccess;
  doc["totalFailed"] = stats.totalPushFailed;
  sendJsonDocument(200, doc);
}

void handleGetSystemStatus() {
  touchActivity();
  SystemStatus sysStatus = systemStatus.getStatus();
  BatteryInfo battery = getBatteryInfo();
  String operatorName = formatOperatorDisplay(sysStatus.operatorCode, sysStatus.operatorName);
  String networkType = formatMaybeUnknown(sysStatus.networkType);

  DynamicJsonDocument doc(1024);
  doc["signal"] = sysStatus.signalStrength;
  doc["simReady"] = sysStatus.simReady;
  doc["networkConnected"] = sysStatus.networkConnected;
  doc["csRegistered"] = sysStatus.csRegistered;
  doc["epsRegistered"] = sysStatus.epsRegistered;
  addCellularDataStatus(doc, sysStatus);
  doc["operatorName"] = operatorName;
  doc["networkType"] = networkType;
  doc["isRoaming"] = sysStatus.isRoaming;
  doc["battery"] = battery.percentage;
  doc["batteryDisplay"] = battery.displayPercentage;
  doc["batteryAvailable"] = battery.available;
  doc["voltage"] = battery.voltage;
  doc["isCharging"] = battery.isCharging;
  doc["memory"] = ESP.getFreeHeap() / 1024;
  doc["uptime"] = millis() / 1000;
  doc["lastUpdate"] = sysStatus.lastUpdate;
  sendJsonDocument(200, doc);
}

void handleRefreshSystemStatus() {
  touchActivity();
  if (hasActiveModemAsyncJob()) {
    server.send(409, "application/json", "{\"success\":false,\"error\":\"modem_job_busy\"}");
    return;
  }
  String type = server.arg("type");
  
  if (type == "signal") {
    systemStatus.refreshSignalOnly();
    server.send(200, "application/json", jsonMessage("web_signal_refreshed"));
  } else if (type == "all") {
    systemStatus.refreshAllStatus();
    server.send(200, "application/json", jsonMessage("web_status_refreshed"));
  } else {
    server.send(400, "application/json", jsonError("web_refresh_invalid"));
  }
}

void handleSendSMS() {
  touchActivity();
  String phoneNumber = server.arg("phoneNumber");
  String message = server.arg("message");
  const char* validationError = validateSmsInput(phoneNumber.c_str(), phoneNumber.length(), message.c_str(), message.length());
  if (validationError) {
    DynamicJsonDocument error(256);
    error["success"] = false;
    error["error"] = validationError;
    error["maxUtf16Units"] = 70;
    sendJsonDocument(400, error);
    return;
  }
  
  if (phoneNumber.isEmpty() || message.isEmpty()) {
    server.send(400, "application/json", jsonError("web_sms_send_required"));
    return;
  }
  
  if (simState != SIM_STATE_READY) {
    server.send(400, "application/json", jsonError("web_sim_not_ready"));
    return;
  }

  uint32_t jobId = 0;
  ModemAsyncSubmitStatus submitStatus = queueAsyncSMS(phoneNumber, message, jobId);
  if (submitStatus == MODEM_ASYNC_SUBMIT_BUSY) {
    server.send(409, "application/json", "{\"success\":false,\"error\":\"modem_job_busy\"}");
    return;
  }
  if (submitStatus != MODEM_ASYNC_SUBMIT_ACCEPTED) {
    server.send(503, "application/json", "{\"success\":false,\"error\":\"job_lock_failed\"}");
    return;
  }

  DynamicJsonDocument doc(256);
  doc["success"] = true;
  doc["queued"] = true;
  doc["jobId"] = jobId;
  doc["message"] = i18nGet("web_sms_send_queued");
  sendJsonDocument(202, doc);
}

void handleSendSMSStatus() {
  touchActivity();
  int jobId = 0;
  if (!readRequiredId(jobId)) return;
  ModemAsyncJobResult job;
  if (!getAsyncSMSJobResult(jobId, job)) {
    server.send(404, "application/json", "{\"success\":false,\"error\":\"job_not_found\"}");
    return;
  }

  DynamicJsonDocument doc(512);
  doc["success"] = true;
  doc["queued"] = !job.running && !job.complete;
  doc["running"] = job.running;
  doc["complete"] = job.complete;
  doc["jobId"] = job.id;
  if (job.complete) {
    doc["sent"] = job.success;
    if (!job.success) {
      doc["error"] = job.error;
    }
  }
  sendJsonDocument(200, doc);
}

void handleDebugEcho() {
  touchActivity();
  bool enabled = false;
  if (!readJsonBoolField("enabled", enabled)) {
    server.send(400, "application/json", jsonError("web_missing_enabled"));
    return;
  }
  Config candidate = config;
  candidate.debug.atCommandEcho = enabled;
  if (!saveConfigOrSendError(candidate)) return;

  LOGI("WEB", enabled ? "web_at_echo_on" : "web_at_echo_off");
  server.send(200, "application/json", "{\"success\":true}");
}

void handleDebugLED() {
  touchActivity();
  String test = server.arg("test");
  
  if (test == "hardware") {
    testLEDHardware();
    server.send(200, "application/json", jsonMessage("web_led_hw_done"));
  } else if (test == "states") {
    testAllLEDStates();
    server.send(200, "application/json", jsonMessage("web_led_state_done"));
  } else {
    server.send(400, "application/json", jsonError("web_led_test_invalid"));
  }
}

void handleCheckSMS() {
  touchActivity();
  if (hasActiveModemAsyncJob()) {
    server.send(409, "application/json", jsonError("web_sms_check_unavailable"));
    return;
  }
  if (simState != SIM_STATE_READY) {
    server.send(400, "application/json", jsonError("web_sim_not_ready"));
    return;
  }
  
  LOGI("WEB", "web_sms_check");
  if (!checkAllSMS()) {
    server.send(409, "application/json", jsonError("web_sms_check_unavailable"));
    return;
  }
  server.send(202, "application/json", jsonMessage("web_sms_check_started"));
}
