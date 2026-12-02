const fs = require('node:fs');
const path = require('node:path');
const { extractFunction, runCpp } = require('./host_cpp');
const root = path.join(__dirname, '../sms_forwarder_esp32s3_sim7670g/src');
const source = fs.readFileSync(path.join(root, 'web_server.cpp'), 'utf8');
if (!process.env.ARDUINOJSON_HEADER) throw new Error('Set ARDUINOJSON_HEADER to ArduinoJson v6 single-header path');

runCpp(`
#include <cassert>
#include <cerrno>
#include <iostream>
#include <ArduinoJson.h>
#include "${path.join(root, 'config_manager.h')}"
#include "${path.join(root, 'input_validation.h')}"
#include "${path.join(root, 'pdp_auth.h')}"
#include "${path.join(root, 'notification_types.h')}"
#include "${path.join(root, 'statistics_manager.h')}"

struct {
  std::map<std::string, String> params;
  int status = 0;
  String body;
  bool hasArg(const String& key) const { return params.count(key); }
  String arg(const String& key) const {
    auto found = params.find(key);
    return found == params.end() ? String() : found->second;
  }
  void send(int code, const char*, const String& value) { status = code; body = value; }
} server;
template <typename TDoc>
void sendJsonDocument(int status, TDoc& doc) {
  String response;
  serializeJson(doc, response);
  assert(!doc.overflowed());
  server.send(status, "application/json", response);
}
const char* i18nGet(const char* key) { return key; }
String i18nFormat(const char* key, const char* value) { return String(key) + ": " + value; }
void touchActivity() {}
#define LOGI(...) (void)0
#define LOGD(...) (void)0
Config config;
Config persisted;
int saves = 0, watchdogUpdates = 0, sleepUpdates = 0;
bool failSave = false, pendingWork = false;
bool saveConfig(Config& candidate) {
  ++saves;
  if (failSave) return false;
  persisted = candidate;
  return true;
}
struct NotificationManager {
  bool hasPendingWork() { return pendingWork; }
  bool getTestResult(uint32_t id, NotificationTestResult& out) { out = {id, true, 63, 21}; return true; }
  ${['Bark','ServerChan','Telegram','DingTalk','Feishu','Custom'].map(name => `static bool sendTo${name}(const String&, const String&, const NotificationSettings&) { return false; }`).join('\n')}
} notificationManager;
#define NOTIFICATION_MANAGER_H
#include "${path.join(root, 'notification_channels.cpp')}"
StatisticsManager statisticsManager;
Statistics StatisticsManager::getStatistics() { return {}; }
bool StatisticsManager::isReady() { return true; }
void connectWiFi() {}
bool isLedOutputSuppressed() { return !config.led.enabled; }
void setRGBLED(int, int, int) {} void updateSystemLED() {}
struct { void loadFromConfigStrings(const String&,const String&) {} } smsFilter;
struct { void configure(bool, int, int) { ++sleepUpdates; } } sleepManager;
struct {
  void disableWatchdog() { ++watchdogUpdates; }
  void initWatchdog() { ++watchdogUpdates; }
} watchdogManager;

${extractFunction(source, 'static String jsonError(')}
${extractFunction(source, 'static bool saveConfigOrSendError(')}
${extractFunction(source, 'static void sendRangeError(')}
${extractFunction(source, 'static bool parseBoundedIntArg(')}
${extractFunction(source, 'static void sendAllowedValueError(const char* field) {')}
${extractFunction(source, 'static bool readFormToggle(')}
${extractFunction(source, 'static bool readJsonBoolField(')}
${extractFunction(source, 'static bool isDigitChar(')}
${extractFunction(source, 'static bool parseClockTimeArg(')}
${extractFunction(source, 'static bool readRequiredId(')}
${extractFunction(source, 'static bool readSecretArg(')}
${extractFunction(source, 'static bool requireTlsWatchdogBudget(')}
${extractFunction(source, 'void handleSetNotificationConfig()')}
${extractFunction(source, 'void handleSetSystemConfig()')}
${['handleSetConfig','handleSetBatteryConfig','handleSetLEDConfig','handleSetNetworkConfig','handleSetSMSFilterConfig',
  'handleGetForwardStatus','handleGetNotificationTest'].map(name => extractFunction(source, `void ${name}()`)).join('\n')}

void reset() {
  config = {};
  config.watchdog.timeout = 30;
  config.sleep.timeout = 1800;
  config.sleep.mode = 1;
  config.webAuth.enabled = true;
  config.webAuth.username = "admin";
  config.webAuth.password = "saved-management-password";
  config.bark.enabled = true;
  config.bark.key = "saved-key";
  config.bark.url = "https://private.invalid";
  config.led.quietEndMinutes = 420;
  persisted = config;
  server.params.clear();
  server.params["bark-enabled"] = "true";
  server.params["web-auth-enabled"] = "true";
  server.params["web-auth-username"] = "admin";
  server.status = 0;
  server.body.clear();
  saves = watchdogUpdates = sleepUpdates = 0;
  failSave = pendingWork = false;
}
void notificationArgs(const char* seconds) {
  server.params["tlsHandshakeTimeoutSeconds"] = seconds;
  server.params["barkKeyAction"] = "replace";
  server.params["barkKey"] = "replacement-key";
}
void unchanged(int status) {
  assert(server.status == status && saves == 0);
  assert(config.tls.handshakeTimeoutSeconds == persisted.tls.handshakeTimeoutSeconds);
  assert(config.watchdog.timeout == persisted.watchdog.timeout);
  assert(config.bark.key == persisted.bark.key);
  assert(config.webAuth.enabled == persisted.webAuth.enabled);
  assert(watchdogUpdates == 0 && sleepUpdates == 0);
}
int main() {
  bool echo = true;
  for (const char* json : {R"({"enabled":false})", R"({"enabled":"false"})", R"({"enabled":0})", R"({"enabled":"off"})"}) {
    server.params["plain"] = json; assert(readJsonBoolField("enabled",echo) && !echo);
  }
  for (const char* json : {"{}", R"({"enabled":"nope"})", R"({"enabled":3})"}) {
    server.params["plain"] = json; assert(!readJsonBoolField("enabled",echo));
  }
  // Every settings route uses the same checkbox contract. Invalid values do
  // not commit the staged config or trigger post-save side effects.
  struct Toggle { void (*handler)(); const char* field; bool& (*value)(Config&); };
  const Toggle toggles[] = {
    ${[
      ['Config','wifi',{'useCustomDns':'useCustomDns','forceStaticDns':'forceStaticDns'}],
      ['NotificationConfig','bark',{'bark-enabled':'enabled'}],
      ['BatteryConfig','battery',{'battery-alert-enabled':'alertEnabled','low-battery-alert-enabled':'lowBatteryAlertEnabled','charging-alert-enabled':'chargingAlertEnabled','full-charge-alert-enabled':'fullChargeAlertEnabled'}],
      ['LEDConfig','led',{'led-enabled':'enabled','led-quiet-enabled':'quietHoursEnabled'}],
      ['NetworkConfig','network',{'roaming-alert-enabled':'roamingAlertEnabled','auto-disable-data-roaming':'autoDisableDataRoaming','allow-sms-data-roaming':'allowSmsDataRoaming'}],
      ['SMSFilterConfig','smsFilter',{'whitelist-enabled':'whitelistEnabled','keyword-filter-enabled':'keywordFilterEnabled'}],
      ['SystemConfig','reporting',{'daily-report-enabled':'dailyReportEnabled','weekly-report-enabled':'weeklyReportEnabled'}],
      ['SystemConfig','webAuth',{'web-auth-enabled':'enabled'}], ['SystemConfig','debug',{'at-command-echo':'atCommandEcho'}], ['SystemConfig','sleep',{'sleep-enabled':'enabled'}],
    ].flatMap(([handler, section, fields]) => Object.entries(fields).map(([field, member]) => `{handleSet${handler}, "${field}", [](Config& c)->bool& { return c.${section}.${member}; }}`)).join(',\n')}
  };
  for (const auto& t : toggles) {
    for (const char* value : {"true", "1", "on", "false", "0", "off", "absent", "", "bad"}) {
      reset(); server.params["ssid"] = "test";
      bool enabled = !strcmp(value, "true") || !strcmp(value, "1") || !strcmp(value, "on");
      t.value(config) = !enabled; persisted = config;
      if (!strcmp(value, "absent")) server.params.erase(t.field); else server.params[t.field] = value;
      t.handler();
      if (!*value || !strcmp(value, "bad")) {
        unchanged(400); assert(t.value(config) && server.body.find(t.field) != String::npos);
      } else assert(server.status == 200 && saves == 1 && t.value(config) == enabled && t.value(persisted) == enabled);
    }
  }
  for (bool bark : {true, false}) {
    reset(); const char* toggle = bark ? "bark-enabled" : "serverchan-enabled";
    const char* field = bark ? "barkUrl" : "serverChanUrl";
    config.serverChan.key = "private-key"; config.serverChan.url = "https://private.invalid";
    persisted = config;
    server.params[toggle] = "on"; server.params[String(field) + "Action"] = "clear";
    handleSetNotificationConfig(); unchanged(400);
    assert(server.body.find(field) != String::npos && config.bark.url == config.serverChan.url);
    server.params[toggle] = "off"; handleSetNotificationConfig();
    assert(server.status == 200 && (bark ? config.bark.url : config.serverChan.url).isEmpty());
    assert(!(bark ? config.bark.enabled : config.serverChan.enabled));
  }
  reset(); server.params["telegram-enabled"] = "true";
  server.params["telegramToken"] = "token"; server.params["telegramChatId"] = "id";
  handleSetNotificationConfig(); assert(server.status == 200 && config.telegram.enabled && config.telegram.url.isEmpty());
  reset();
  config.bark.enabled = config.serverChan.enabled = config.telegram.enabled = config.dingtalk.enabled = config.feishu.enabled = config.custom.enabled = true;
  DynamicJsonDocument status(2048);
  handleGetForwardStatus(); assert(!deserializeJson(status, server.body));
  const char* ids[] = {"bark", "serverChan", "telegram", "dingtalk", "feishu", "custom"};
  for (int i = 0; i < 6; i++) assert(status["platforms"][i]["id"] == ids[i] && status["platforms"][i]["enabled"] == true);
  config = {}; server.params["id"] = "7"; handleGetNotificationTest(); // live config is no longer the snapshot
  assert(!deserializeJson(status, server.body) && status["total"] == 6 && status["success"] == 3);
  for (int i = 0; i < 6; i++) assert(status["results"][ids[i]] == (i % 2 == 0));

  reset();
  handleSetNotificationConfig();
  assert(server.status == 200 && config.tls.handshakeTimeoutSeconds == 5);
  assert(config.bark.enabled && config.bark.key == "saved-key");
  reset();
  config.tls.handshakeTimeoutSeconds = 20;
  handleSetNotificationConfig();
  assert(server.status == 200 && persisted.tls.handshakeTimeoutSeconds == 20);

  for (const char* invalid : {"", "0", "-1", "61", "65537", "1.5", "abc", "999999999999999999999999"}) {
    reset();
    notificationArgs(invalid);
    handleSetNotificationConfig();
    unchanged(400);
    assert(server.body.find("invalid_range") != std::string::npos);
    assert(server.body.find("tlsHandshakeTimeoutSeconds") != std::string::npos);
  }
  reset();
  notificationArgs("26");
  handleSetNotificationConfig();
  unchanged(400);
  DynamicJsonDocument error(512);
  assert(!deserializeJson(error, server.body));
  assert(error["minimumWatchdogSeconds"].as<int>() == 31);
  assert(server.body.find("web_err_tls_watchdog") != std::string::npos);
  reset();
  notificationArgs("25");
  handleSetNotificationConfig();
  assert(server.status == 200 && config.tls.handshakeTimeoutSeconds == 25);
  assert(config.watchdog.timeout == 30 && watchdogUpdates == 0);

  for (int seconds : {1, 5, 20, 60}) {
    reset();
    config.watchdog.timeout = std::max(10, seconds + 5);
    server.params["tlsHandshakeTimeoutSeconds"] = String(seconds);
    server.params["privateCaHost"] = "EXAMPLE.INVALID";
    handleSetNotificationConfig();
    assert(server.status == 200 && saves == 1);
    assert(persisted.tls.handshakeTimeoutSeconds == seconds);
    assert(persisted.tls.privateCaHost == "EXAMPLE.INVALID");
    assert(config.bark.key == "saved-key");
  }
  reset();
  notificationArgs("60");
  config.watchdog.timeout = 64;
  persisted = config;
  handleSetNotificationConfig();
  unchanged(400);
  assert(!deserializeJson(error, server.body) && error["minimumWatchdogSeconds"].as<int>() == 65);

  reset();
  config.tls.handshakeTimeoutSeconds = 20;
  persisted = config;
  server.params["wdt-timeout"] = "24";
  handleSetSystemConfig();
  unchanged(400);
  assert(!deserializeJson(error, server.body) && error["minimumWatchdogSeconds"].as<int>() == 25);
  reset();
  config.watchdog.timeout = 60;
  persisted = config;
  pendingWork = true;
  server.params["wdt-timeout"] = "10";
  handleSetSystemConfig();
  unchanged(409);
  assert(server.body.find("web_err_watchdog_busy") != std::string::npos);
  server.params["wdt-timeout"] = "65";
  handleSetSystemConfig();
  assert(server.status == 200 && config.watchdog.timeout == 65 && watchdogUpdates == 2);
  reset();
  server.params["wdt-timeout"] = "10";
  handleSetSystemConfig();
  assert(server.status == 200 && config.watchdog.timeout == 10 && watchdogUpdates == 2);

  reset();
  failSave = true;
  notificationArgs("20");
  handleSetNotificationConfig();
  assert(server.status == 500 && config.tls.handshakeTimeoutSeconds == 5);
  assert(config.bark.key == "saved-key" && watchdogUpdates == 0);
  reset();
  failSave = true;
  server.params["wdt-timeout"] = "65";
  handleSetSystemConfig();
  assert(server.status == 500 && config.watchdog.timeout == 30 && watchdogUpdates == 0);
  std::cout << "TLS configuration API, bounds, watchdog conflict and rollback tests passed.\\n";
}
`, ['-DARDUINOJSON_HEADER="' + process.env.ARDUINOJSON_HEADER + '"']);
