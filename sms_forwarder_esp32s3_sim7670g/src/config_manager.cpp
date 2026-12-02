#include "config_manager.h"

#include "public_config_json.h"
#include <SPIFFS.h>
#include <initializer_list>
#include <type_traits>
#include <esp_partition.h>

#include "sms_filter.h"
#include "verified_json.h"
#include "bootstrap_credentials.h"

Config config;
static bool spiffsInitialized = false;
static const char* CONFIG_PATH = "/config.json";
static const char* CONFIG_TMP_PATH = "/config.tmp";
static const char* CONFIG_BACKUP_PATH = "/config.bak";
static const char* CONFIG_CORRUPT_PATH = "/config.corrupt";

template <typename T>
static bool configFieldsHaveType(JsonVariantConst section, std::initializer_list<const char*> keys) {
  for (const char* key : keys) {
    if (section.containsKey(key) && !section[key].is<T>()) return false;
  }
  return true;
}

static bool validConfigDocument(const DynamicJsonDocument& doc) {
  if (!doc.is<JsonObjectConst>()) return false;
  const char* sections[] = {"time", "wifi", "bark", "serverChan", "telegram", "dingtalk", "feishu",
                            "custom", "battery", "sleep", "led", "network", "smsFilter", "reporting",
                            "debug", "watchdog", "webAuth", "tls"};
  for (const char* section : sections) {
    if (doc.containsKey(section) && !doc[section].is<JsonObjectConst>()) return false;
  }
  const bool typesValid = configFieldsHaveType<const char*>(doc.as<JsonVariantConst>(), {"lang"}) &&
      configFieldsHaveType<int>(doc["time"], {"timezoneOffsetMinutes"}) &&
      configFieldsHaveType<const char*>(doc["wifi"], {"ssid", "password", "staticIp", "staticGateway", "staticSubnet", "dns1", "dns2"}) &&
      configFieldsHaveType<bool>(doc["wifi"], {"useCustomDns", "forceStaticDns"}) &&
      configFieldsHaveType<const char*>(doc["bark"], {"key", "url"}) &&
      configFieldsHaveType<bool>(doc["bark"], {"enabled"}) &&
      configFieldsHaveType<const char*>(doc["serverChan"], {"key", "url"}) &&
      configFieldsHaveType<bool>(doc["serverChan"], {"enabled"}) &&
      configFieldsHaveType<const char*>(doc["telegram"], {"token", "chatId", "url"}) &&
      configFieldsHaveType<bool>(doc["telegram"], {"enabled"}) &&
      configFieldsHaveType<const char*>(doc["dingtalk"], {"webhook"}) &&
      configFieldsHaveType<bool>(doc["dingtalk"], {"enabled"}) &&
      configFieldsHaveType<const char*>(doc["feishu"], {"webhook"}) &&
      configFieldsHaveType<bool>(doc["feishu"], {"enabled"}) &&
      configFieldsHaveType<const char*>(doc["custom"], {"key", "url"}) &&
      configFieldsHaveType<bool>(doc["custom"], {"enabled"}) &&
      configFieldsHaveType<const char*>(doc["tls"], {"privateCaHost"}) &&
      configFieldsHaveType<int>(doc["tls"], {"handshakeTimeoutSeconds"}) &&
      configFieldsHaveType<int>(doc["battery"], {"lowThreshold", "criticalThreshold"}) &&
      configFieldsHaveType<bool>(doc["battery"], {"alertEnabled", "chargingAlertEnabled", "lowBatteryAlertEnabled", "fullChargeAlertEnabled"}) &&
      configFieldsHaveType<int>(doc["sleep"], {"timeout", "mode"}) &&
      configFieldsHaveType<bool>(doc["sleep"], {"enabled"}) &&
      configFieldsHaveType<int>(doc["led"], {"brightness", "quietStartMinutes", "quietEndMinutes"}) &&
      configFieldsHaveType<bool>(doc["led"], {"enabled", "quietHoursEnabled"}) &&
      configFieldsHaveType<const char*>(doc["network"], {"apn", "apnUser", "apnPass"}) &&
      configFieldsHaveType<int>(doc["network"], {"signalCheckInterval", "operatorMode", "radioMode", "dataPolicy"}) &&
      configFieldsHaveType<bool>(doc["network"], {"roamingAlertEnabled", "autoDisableDataRoaming", "allowSmsDataRoaming"}) &&
      configFieldsHaveType<const char*>(doc["smsFilter"], {"whitelist", "blockedKeywords"}) &&
      configFieldsHaveType<bool>(doc["smsFilter"], {"whitelistEnabled", "keywordFilterEnabled"}) &&
      configFieldsHaveType<int>(doc["reporting"], {"reportHour"}) &&
      configFieldsHaveType<bool>(doc["reporting"], {"dailyReportEnabled", "weeklyReportEnabled"}) &&
      configFieldsHaveType<bool>(doc["debug"], {"atCommandEcho"}) &&
      configFieldsHaveType<int>(doc["watchdog"], {"timeout"}) &&
      configFieldsHaveType<const char*>(doc["webAuth"], {"username", "password"}) &&
      configFieldsHaveType<bool>(doc["webAuth"], {"enabled"});
  if (!typesValid) return false;
  const int handshakeSeconds = doc["tls"]["handshakeTimeoutSeconds"] | static_cast<int>(kDefaultTlsHandshakeTimeoutSeconds);
  const int savedWatchdogSeconds = doc["watchdog"]["timeout"] | 30;
  const int watchdogSeconds = savedWatchdogSeconds < 10 ? 10 : (savedWatchdogSeconds > 300 ? 300 : savedWatchdogSeconds);
  return tlsHandshakeFitsWatchdog(handshakeSeconds, watchdogSeconds);
}

static void populateConfigDocument(JsonDocument& doc, const Config& config, bool includeSecrets) {
  auto secret = [includeSecrets](JsonObject section, const char* field, const char* flag, const String& value) {
    if (includeSecrets) section[field] = value;
    else section[field] = "";
    section[flag] = !value.isEmpty();
  };
  doc["lang"] = config.lang;

  JsonObject timeConfig = doc["time"].to<JsonObject>();
  timeConfig["timezoneOffsetMinutes"] = config.time.timezoneOffsetMinutes;

  JsonObject wifi = doc["wifi"].to<JsonObject>();
  wifi["ssid"] = config.wifi.ssid;
  secret(wifi, "password", "hasPassword", config.wifi.password);
  wifi["useCustomDns"] = config.wifi.useCustomDns;
  wifi["forceStaticDns"] = config.wifi.forceStaticDns;
  wifi["staticIp"] = config.wifi.staticIp;
  wifi["staticGateway"] = config.wifi.staticGateway;
  wifi["staticSubnet"] = config.wifi.staticSubnet;
  wifi["dns1"] = config.wifi.dns1;
  wifi["dns2"] = config.wifi.dns2;

  JsonObject bark = doc["bark"].to<JsonObject>();
  bark["enabled"] = config.bark.enabled;
  secret(bark, "key", "hasKey", config.bark.key);
  secret(bark, "url", "hasUrl", config.bark.url);

  JsonObject serverChan = doc["serverChan"].to<JsonObject>();
  serverChan["enabled"] = config.serverChan.enabled;
  secret(serverChan, "key", "hasKey", config.serverChan.key);
  secret(serverChan, "url", "hasUrl", config.serverChan.url);

  JsonObject telegram = doc["telegram"].to<JsonObject>();
  telegram["enabled"] = config.telegram.enabled;
  secret(telegram, "token", "hasToken", config.telegram.token);
  secret(telegram, "chatId", "hasChatId", config.telegram.chatId);
  secret(telegram, "url", "hasUrl", config.telegram.url);

  JsonObject dingtalk = doc["dingtalk"].to<JsonObject>();
  dingtalk["enabled"] = config.dingtalk.enabled;
  secret(dingtalk, "webhook", "hasWebhook", config.dingtalk.webhook);

  JsonObject feishu = doc["feishu"].to<JsonObject>();
  feishu["enabled"] = config.feishu.enabled;
  secret(feishu, "webhook", "hasWebhook", config.feishu.webhook);

  JsonObject custom = doc["custom"].to<JsonObject>();
  custom["enabled"] = config.custom.enabled;
  secret(custom, "url", "hasUrl", config.custom.url);
  secret(custom, "key", "hasKey", config.custom.key);

  JsonObject tls = doc["tls"].to<JsonObject>();
  tls["privateCaHost"] = config.tls.privateCaHost;
  tls["handshakeTimeoutSeconds"] = config.tls.handshakeTimeoutSeconds;

  JsonObject battery = doc["battery"].to<JsonObject>();
  battery["lowThreshold"] = config.battery.lowThreshold;
  battery["criticalThreshold"] = config.battery.criticalThreshold;
  battery["alertEnabled"] = config.battery.alertEnabled;
  battery["chargingAlertEnabled"] = config.battery.chargingAlertEnabled;
  battery["lowBatteryAlertEnabled"] = config.battery.lowBatteryAlertEnabled;
  battery["fullChargeAlertEnabled"] = config.battery.fullChargeAlertEnabled;

  JsonObject sleep = doc["sleep"].to<JsonObject>();
  sleep["enabled"] = config.sleep.enabled;
  sleep["timeout"] = config.sleep.timeout;
  sleep["mode"] = config.sleep.mode;

  JsonObject led = doc["led"].to<JsonObject>();
  led["enabled"] = config.led.enabled;
  led["brightness"] = config.led.brightness;
  led["quietHoursEnabled"] = config.led.quietHoursEnabled;
  led["quietStartMinutes"] = config.led.quietStartMinutes;
  led["quietEndMinutes"] = config.led.quietEndMinutes;

  JsonObject network = doc["network"].to<JsonObject>();
  network["roamingAlertEnabled"] = config.network.roamingAlertEnabled;
  network["autoDisableDataRoaming"] = config.network.autoDisableDataRoaming;
  network["allowSmsDataRoaming"] = config.network.allowSmsDataRoaming;
  network["signalCheckInterval"] = config.network.signalCheckInterval;
  network["operatorMode"] = config.network.operatorMode;
  network["radioMode"] = config.network.radioMode;
  network["apn"] = config.network.apn;
  secret(network, "apnUser", "hasApnUser", config.network.apnUser);
  secret(network, "apnPass", "hasApnPass", config.network.apnPass);
  network["dataPolicy"] = config.network.dataPolicy;

  JsonObject smsFilter = doc["smsFilter"].to<JsonObject>();
  smsFilter["whitelistEnabled"] = config.smsFilter.whitelistEnabled;
  smsFilter["keywordFilterEnabled"] = config.smsFilter.keywordFilterEnabled;
  smsFilter["whitelist"] = config.smsFilter.whitelist;
  smsFilter["blockedKeywords"] = config.smsFilter.blockedKeywords;

  JsonObject reporting = doc["reporting"].to<JsonObject>();
  reporting["dailyReportEnabled"] = config.reporting.dailyReportEnabled;
  reporting["weeklyReportEnabled"] = config.reporting.weeklyReportEnabled;
  reporting["reportHour"] = config.reporting.reportHour;

  JsonObject debug = doc["debug"].to<JsonObject>();
  debug["atCommandEcho"] = config.debug.atCommandEcho;

  JsonObject watchdog = doc["watchdog"].to<JsonObject>();
  watchdog["timeout"] = config.watchdog.timeout;

  JsonObject webAuth = doc["webAuth"].to<JsonObject>();
  webAuth["enabled"] = config.webAuth.enabled;
  webAuth["username"] = config.webAuth.username;
  secret(webAuth, "password", "hasPassword", config.webAuth.password);
}

static int clampIntValue(int value, int minValue, int maxValue) {
  if (value < minValue) return minValue;
  if (value > maxValue) return maxValue;
  return value;
}

static void normalizeConfigValues(Config& config) {
  config.time.timezoneOffsetMinutes = clampIntValue(config.time.timezoneOffsetMinutes, -720, 840);

  config.battery.lowThreshold = clampIntValue(config.battery.lowThreshold, 5, 50);
  config.battery.criticalThreshold = clampIntValue(config.battery.criticalThreshold, 1, 20);
  if (config.battery.criticalThreshold >= config.battery.lowThreshold) {
    config.battery.criticalThreshold = config.battery.lowThreshold - 1;
    if (config.battery.criticalThreshold < 1) {
      config.battery.criticalThreshold = 1;
    }
  }

  config.network.signalCheckInterval = clampIntValue(config.network.signalCheckInterval, 10, 300);
  config.network.operatorMode = clampIntValue(config.network.operatorMode, 0, 4);
  if (config.network.radioMode != 2 && config.network.radioMode != 38) {
    config.network.radioMode = 38;
  }
  config.network.dataPolicy = clampIntValue(config.network.dataPolicy, DATA_POLICY_ALWAYS_OFF, DATA_POLICY_ALWAYS_ON);

  config.led.brightness = clampIntValue(config.led.brightness, 1, 100);
  config.led.quietStartMinutes = clampIntValue(config.led.quietStartMinutes, 0, 1439);
  config.led.quietEndMinutes = clampIntValue(config.led.quietEndMinutes, 0, 1439);

  config.reporting.reportHour = clampIntValue(config.reporting.reportHour, 0, 23);
  config.sleep.timeout = clampIntValue(config.sleep.timeout, 60, 86400);
  config.sleep.mode = clampIntValue(config.sleep.mode, 0, 1);
  config.watchdog.timeout = clampIntValue(config.watchdog.timeout, 10, 300);
}

static bool isSpiffsPartitionErased() {
  const esp_partition_t* partition = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, nullptr);
  if (!partition || !partition->size) return false;
  uint8_t bytes[1024];
  for (size_t offset = 0; offset < partition->size; offset += sizeof(bytes)) {
    size_t count = partition->size - offset;
    if (count > sizeof(bytes)) count = sizeof(bytes);
    if (esp_partition_read(partition, offset, bytes, count) != ESP_OK) return false;
    for (size_t i = 0; i < count; ++i) {
      if (bytes[i] != 0xff) return false;
    }
  }
  return true;
}

bool initConfig() {
  if (!initBootstrapCredentials()) {
    setDefaultConfig();
    Serial.println("[SETUP] Credential storage unavailable; network setup is locked.");
    return false;
  }
  Serial.println("初始化SPIFFS...");
  if (!spiffsInitialized) {
    if (!SPIFFS.begin(false)) {
      if (!isSpiffsPartitionErased() || !SPIFFS.begin(true)) {
        Serial.println("SPIFFS挂载失败，未能确认空白分区或初始化失败；请备份检查后重启");
        return false;
      }
      Serial.println("SPIFFS格式化成功");
    } else {
      Serial.println("SPIFFS初始化成功");
    }
    spiffsInitialized = true;
  }

  if (!loadConfig()) {
    Serial.println("配置未能安全加载或恢复；请备份存储、检查后重启。网络服务未启动");
    return false;
  }
  printBootstrapAccess();
  return true;
}

bool loadConfig() {
  if (!spiffsInitialized) return false;
  DynamicJsonDocument doc(16384);
  JsonFileState state = recoverJsonFile(CONFIG_PATH, CONFIG_BACKUP_PATH, CONFIG_TMP_PATH, CONFIG_CORRUPT_PATH,
                                        doc, validConfigDocument);
  if (state == JsonFileState::Invalid || state == JsonFileState::Unavailable) return false;
  setDefaultConfig();
  if (state == JsonFileState::Missing) {
    if (!saveConfig()) return false;
    smsFilter.loadFromConfigStrings(config.smsFilter.whitelist, config.smsFilter.blockedKeywords);
    return true;
  }
  bool fieldsLoaded = true;
  auto assignIfPresent = [&](JsonVariantConst section, const char* key, auto& target) {
    JsonVariantConst value = section[key];
    if (value.isNull() || !fieldsLoaded) return;
    using T = std::decay_t<decltype(target)>;
    if constexpr (std::is_same_v<T, String>) {
      JsonString text = value.as<JsonString>();
      target = text.c_str();
      // An Arduino String allocation can fail after ArduinoJson itself succeeded.
      // In particular, never migrate an unreadable saved password as an empty one.
      fieldsLoaded = target.length() == text.size();
    } else target = value.as<T>();
  };

  assignIfPresent(doc.as<JsonVariantConst>(), "lang", config.lang);

  JsonVariantConst timeConfig = doc["time"];
  assignIfPresent(timeConfig, "timezoneOffsetMinutes", config.time.timezoneOffsetMinutes);

  JsonVariantConst wifi = doc["wifi"];
  assignIfPresent(wifi, "ssid", config.wifi.ssid);
  assignIfPresent(wifi, "password", config.wifi.password);
  assignIfPresent(wifi, "useCustomDns", config.wifi.useCustomDns);
  assignIfPresent(wifi, "forceStaticDns", config.wifi.forceStaticDns);
  assignIfPresent(wifi, "staticIp", config.wifi.staticIp);
  assignIfPresent(wifi, "staticGateway", config.wifi.staticGateway);
  assignIfPresent(wifi, "staticSubnet", config.wifi.staticSubnet);
  assignIfPresent(wifi, "dns1", config.wifi.dns1);
  assignIfPresent(wifi, "dns2", config.wifi.dns2);

  JsonVariantConst bark = doc["bark"];
  assignIfPresent(bark, "enabled", config.bark.enabled);
  assignIfPresent(bark, "key", config.bark.key);
  assignIfPresent(bark, "url", config.bark.url);

  JsonVariantConst serverChan = doc["serverChan"];
  assignIfPresent(serverChan, "enabled", config.serverChan.enabled);
  assignIfPresent(serverChan, "key", config.serverChan.key);
  assignIfPresent(serverChan, "url", config.serverChan.url);

  JsonVariantConst telegram = doc["telegram"];
  assignIfPresent(telegram, "enabled", config.telegram.enabled);
  assignIfPresent(telegram, "token", config.telegram.token);
  assignIfPresent(telegram, "chatId", config.telegram.chatId);
  assignIfPresent(telegram, "url", config.telegram.url);

  JsonVariantConst dingtalk = doc["dingtalk"];
  assignIfPresent(dingtalk, "enabled", config.dingtalk.enabled);
  assignIfPresent(dingtalk, "webhook", config.dingtalk.webhook);

  JsonVariantConst feishu = doc["feishu"];
  assignIfPresent(feishu, "enabled", config.feishu.enabled);
  assignIfPresent(feishu, "webhook", config.feishu.webhook);

  JsonVariantConst custom = doc["custom"];
  assignIfPresent(custom, "enabled", config.custom.enabled);
  assignIfPresent(custom, "url", config.custom.url);
  assignIfPresent(custom, "key", config.custom.key);

  assignIfPresent(doc["tls"], "privateCaHost", config.tls.privateCaHost);
  assignIfPresent(doc["tls"], "handshakeTimeoutSeconds", config.tls.handshakeTimeoutSeconds);

  JsonVariantConst smsFilterSection = doc["smsFilter"];
  assignIfPresent(smsFilterSection, "whitelistEnabled", config.smsFilter.whitelistEnabled);
  assignIfPresent(smsFilterSection, "keywordFilterEnabled", config.smsFilter.keywordFilterEnabled);
  assignIfPresent(smsFilterSection, "whitelist", config.smsFilter.whitelist);
  assignIfPresent(smsFilterSection, "blockedKeywords", config.smsFilter.blockedKeywords);

  JsonVariantConst reporting = doc["reporting"];
  assignIfPresent(reporting, "dailyReportEnabled", config.reporting.dailyReportEnabled);
  assignIfPresent(reporting, "weeklyReportEnabled", config.reporting.weeklyReportEnabled);
  assignIfPresent(reporting, "reportHour", config.reporting.reportHour);

  JsonVariantConst battery = doc["battery"];
  assignIfPresent(battery, "lowThreshold", config.battery.lowThreshold);
  assignIfPresent(battery, "criticalThreshold", config.battery.criticalThreshold);
  assignIfPresent(battery, "alertEnabled", config.battery.alertEnabled);
  assignIfPresent(battery, "lowBatteryAlertEnabled", config.battery.lowBatteryAlertEnabled);
  assignIfPresent(battery, "chargingAlertEnabled", config.battery.chargingAlertEnabled);
  assignIfPresent(battery, "fullChargeAlertEnabled", config.battery.fullChargeAlertEnabled);

  JsonVariantConst sleep = doc["sleep"];
  assignIfPresent(sleep, "enabled", config.sleep.enabled);
  assignIfPresent(sleep, "timeout", config.sleep.timeout);
  assignIfPresent(sleep, "mode", config.sleep.mode);

  JsonVariantConst led = doc["led"];
  assignIfPresent(led, "enabled", config.led.enabled);
  assignIfPresent(led, "brightness", config.led.brightness);
  assignIfPresent(led, "quietHoursEnabled", config.led.quietHoursEnabled);
  assignIfPresent(led, "quietStartMinutes", config.led.quietStartMinutes);
  assignIfPresent(led, "quietEndMinutes", config.led.quietEndMinutes);

  JsonVariantConst network = doc["network"];
  assignIfPresent(network, "roamingAlertEnabled", config.network.roamingAlertEnabled);
  assignIfPresent(network, "autoDisableDataRoaming", config.network.autoDisableDataRoaming);
  assignIfPresent(network, "allowSmsDataRoaming", config.network.allowSmsDataRoaming);
  assignIfPresent(network, "signalCheckInterval", config.network.signalCheckInterval);
  assignIfPresent(network, "operatorMode", config.network.operatorMode);
  assignIfPresent(network, "radioMode", config.network.radioMode);
  assignIfPresent(network, "apn", config.network.apn);
  assignIfPresent(network, "apnUser", config.network.apnUser);
  assignIfPresent(network, "apnPass", config.network.apnPass);
  assignIfPresent(network, "dataPolicy", config.network.dataPolicy);

  JsonVariantConst debug = doc["debug"];
  assignIfPresent(debug, "atCommandEcho", config.debug.atCommandEcho);

  JsonVariantConst watchdog = doc["watchdog"];
  assignIfPresent(watchdog, "timeout", config.watchdog.timeout);

  JsonVariantConst webAuth = doc["webAuth"];
  assignIfPresent(webAuth, "enabled", config.webAuth.enabled);
  assignIfPresent(webAuth, "username", config.webAuth.username);
  assignIfPresent(webAuth, "password", config.webAuth.password);

  if (!fieldsLoaded) return false;
  normalizeConfigValues(config);

  if (needsBootstrapWebAuth(config.webAuth.password) || config.webAuth.username.isEmpty()) {
    if (needsBootstrapWebAuth(config.webAuth.password)) config.webAuth.password = getBootstrapWebPassword();
    if (config.webAuth.username.isEmpty()) config.webAuth.username = "admin";
    config.webAuth.enabled = true;
    if (!saveConfig()) return false;
  }

  SPIFFS.remove(CONFIG_TMP_PATH);
  SPIFFS.remove(CONFIG_BACKUP_PATH);
  Serial.println("配置加载完成");
  smsFilter.loadFromConfigStrings(config.smsFilter.whitelist, config.smsFilter.blockedKeywords);
  return true;
}

bool saveConfig() {
  return saveConfig(config);
}

bool saveConfig(Config& config) {
  if (!spiffsInitialized) {
    Serial.println("SPIFFS未初始化，无法保存配置");
    return false;
  }

  normalizeConfigValues(config);

  if (!tlsHandshakeFitsWatchdog(config.tls.handshakeTimeoutSeconds, config.watchdog.timeout)) {
    Serial.println("TLS握手超时无效或看门狗余量不足，无法保存配置");
    return false;
  }

  DynamicJsonDocument doc(16384);
  populateConfigDocument(doc, config, true);
  if (doc.overflowed()) {
    Serial.println("配置数据过大，无法保存");
    return false;
  }

  SPIFFS.remove(CONFIG_TMP_PATH);
  File file = SPIFFS.open(CONFIG_TMP_PATH, "w");
  if (!file) {
    Serial.println("无法创建配置文件");
    return false;
  }

  VerifiedFileWriter writer(file);
  size_t bytesWritten = serializeJson(doc, writer);
  bool verified = writer.finish(CONFIG_TMP_PATH);
  if (!verified || bytesWritten != measureJson(doc) || readJsonFile(CONFIG_TMP_PATH, doc, validConfigDocument) != JsonFileState::Valid) {
    SPIFFS.remove(CONFIG_TMP_PATH);
    Serial.println("配置写入或回读验证失败");
    return false;
  }

  bool hadExisting;
  size_t ignored;
  if (!probeSpiffsFile(CONFIG_PATH, hadExisting, ignored)) {
    SPIFFS.remove(CONFIG_TMP_PATH);
    return false;
  }
  if (hadExisting) SPIFFS.remove(CONFIG_BACKUP_PATH);
  if (hadExisting && !SPIFFS.rename(CONFIG_PATH, CONFIG_BACKUP_PATH)) {
    SPIFFS.remove(CONFIG_TMP_PATH);
    Serial.println("无法备份当前配置");
    return false;
  }

  if (!SPIFFS.rename(CONFIG_TMP_PATH, CONFIG_PATH)) {
    if (hadExisting) {
      SPIFFS.rename(CONFIG_BACKUP_PATH, CONFIG_PATH);
    }
    SPIFFS.remove(CONFIG_TMP_PATH);
    Serial.println("无法提交新配置");
    return false;
  }

  SPIFFS.remove(CONFIG_BACKUP_PATH);
  Serial.println("配置已保存");
  return true;
}

void populatePublicConfig(JsonDocument& doc) {
  doc.clear();
  populateConfigDocument(doc, config, false);
}

void setDefaultConfig() {
  config.lang = "auto";

  config.time.timezoneOffsetMinutes = 480;

  config.wifi.ssid = "";
  config.wifi.password = "";
  config.wifi.useCustomDns = false;
  config.wifi.forceStaticDns = false;
  config.wifi.staticIp = "";
  config.wifi.staticGateway = "";
  config.wifi.staticSubnet = "";
  config.wifi.dns1 = "";
  config.wifi.dns2 = "";

  config.bark.enabled = false;
  config.bark.key = "";
  config.bark.url = "https://api.day.app";

  config.serverChan.enabled = false;
  config.serverChan.key = "";
  config.serverChan.url = "https://sctapi.ftqq.com";

  config.telegram.enabled = false;
  config.telegram.token = "";
  config.telegram.chatId = "";
  config.telegram.url = "https://api.telegram.org";

  config.dingtalk.enabled = false;
  config.dingtalk.webhook = "";

  config.feishu.enabled = false;
  config.feishu.webhook = "";

  config.custom.enabled = false;
  config.custom.url = "";
  config.custom.key = "";

  config.tls.privateCaHost = "";
  config.tls.handshakeTimeoutSeconds = kDefaultTlsHandshakeTimeoutSeconds;

  config.battery.lowThreshold = 15;
  config.battery.criticalThreshold = 5;
  config.battery.alertEnabled = true;
  config.battery.chargingAlertEnabled = false;
  config.battery.lowBatteryAlertEnabled = true;
  config.battery.fullChargeAlertEnabled = false;

  config.sleep.enabled = false;
  config.sleep.timeout = 1800;
  config.sleep.mode = 1;

  config.led.enabled = true;
  config.led.brightness = 30;
  config.led.quietHoursEnabled = false;
  config.led.quietStartMinutes = 22 * 60;
  config.led.quietEndMinutes = 7 * 60;

  config.network.roamingAlertEnabled = true;
  config.network.autoDisableDataRoaming = true;
  config.network.allowSmsDataRoaming = false;
  config.network.signalCheckInterval = 30;
  config.network.operatorMode = 0;
  config.network.radioMode = 38;
  config.network.apn = "";
  config.network.apnUser = "";
  config.network.apnPass = "";
  config.network.dataPolicy = DATA_POLICY_ALWAYS_OFF;

  config.smsFilter.whitelistEnabled = false;
  config.smsFilter.keywordFilterEnabled = false;
  config.smsFilter.whitelist = "";
  config.smsFilter.blockedKeywords = "";

  config.reporting.dailyReportEnabled = false;
  config.reporting.weeklyReportEnabled = false;
  config.reporting.reportHour = 9;

  config.debug.atCommandEcho = false;
  config.watchdog.timeout = 30;

  config.webAuth.enabled = true;
  config.webAuth.username = "admin";
  config.webAuth.password = getBootstrapWebPassword();
}
