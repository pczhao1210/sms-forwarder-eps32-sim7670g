const fs = require('node:fs');
const path = require('node:path');
const { extractFunction, runCpp } = require('./host_cpp');
const root = path.join(__dirname, '../sms_forwarder_esp32s3_sim7670g/src');
const source = fs.readFileSync(path.join(root, 'config_manager.cpp'), 'utf8');
const web = fs.readFileSync(path.join(root, 'web_server.cpp'), 'utf8');
const credentials = fs.readFileSync(path.join(root, 'bootstrap_credentials.cpp'), 'utf8');
if (!process.env.ARDUINOJSON_HEADER) throw new Error('Set ARDUINOJSON_HEADER to ArduinoJson v6 single-header path');
runCpp(`
#include <cassert>
#include <iostream>
#define TEST_STRING_ALLOC_FAILURE
#include <ArduinoJson.h>
#include "${path.join(root, 'config_manager.h')}"
#include "spiffs_stat.h"
#include "${path.join(root, 'verified_json.h')}"
#undef stat
struct { void println(const char*) {} } Serial;
const String& getBootstrapWebPassword() { static String password = "admin1234"; return password; }
String legacyBootstrapWebPassword;
${extractFunction(credentials, 'bool needsBootstrapWebAuth(')}
struct { void loadFromConfigStrings(const String&, const String&) {} } smsFilter;
Config config;
bool spiffsInitialized = true;
const char* CONFIG_PATH = "/config.json";
const char* CONFIG_TMP_PATH = "/config.tmp";
const char* CONFIG_BACKUP_PATH = "/config.bak";
const char* CONFIG_CORRUPT_PATH = "/config.corrupt";
struct esp_partition_t { size_t size; } flash{2500};
std::vector<uint8_t> partitionBytes(flash.size, 0xff);
bool flashReadable = true;
constexpr int ESP_PARTITION_TYPE_DATA = 1, ESP_PARTITION_SUBTYPE_DATA_SPIFFS = 2, ESP_OK = 0;
const esp_partition_t* esp_partition_find_first(int, int, const char*) { return &flash; }
int esp_partition_read(const esp_partition_t*, size_t offset, void* dest, size_t count) {
  if (!flashReadable) return -1;
  assert(offset + count <= flash.size);
  memcpy(dest, partitionBytes.data() + offset, count);
  return ESP_OK;
}
${extractFunction(source, 'static bool isSpiffsPartitionErased()')}
template <typename T>
${extractFunction(source, 'static bool configFieldsHaveType(')}
${extractFunction(source, 'static bool validConfigDocument(')}
${extractFunction(source, 'static void populateConfigDocument(')}
${extractFunction(source, 'static int clampIntValue(')}
${extractFunction(source, 'static void normalizeConfigValues(')}
${extractFunction(source, 'void setDefaultConfig()')}
${extractFunction(source, 'bool saveConfig()')}
${extractFunction(source, 'bool saveConfig(Config&')}
${extractFunction(source, 'bool loadConfig()')}
${extractFunction(source, 'void populatePublicConfig(')}
struct IPAddress {
  int last;
  IPAddress(int, int, int, int d) : last(d) {}
  bool operator==(const IPAddress& other) const { return last == other.last; }
  String toString() const { return last ? "192.0.2.1" : "0.0.0.0"; }
};
struct { IPAddress dnsIP(int i) { return IPAddress(0,0,0,i == 0 ? 1 : 0); } } WiFi;
struct {
  int status = 0;
  String body, cache;
  void sendHeader(const String& name, const String& value) { assert(name == "Cache-Control"); cache = value; }
  void send(int code, const char*, const String& value) { status = code; body = value; }
} server;
void touchActivity() {}
template <typename TDoc>
${extractFunction(web, 'static void sendJsonDocument(')}
${extractFunction(web, 'void handleGetConfig()')}
bool initBootstrapCredentials() { return true; }
void printBootstrapAccess() {}
${extractFunction(source, 'bool initConfig()')}
int main() {
  spiffsInitialized = false;
  SPIFFS.mountable = false;
  partitionBytes.back() = 0;
  assert(!initConfig() && SPIFFS.mountAttempts == std::vector<bool>{false});
  partitionBytes.back() = 0xff;
  flashReadable = false;
  SPIFFS.mountAttempts.clear();
  assert(!initConfig() && SPIFFS.mountAttempts == std::vector<bool>{false});
  flashReadable = true;
  SPIFFS.mountAttempts.clear();
  assert(initConfig() && (SPIFFS.mountAttempts == std::vector<bool>{false, true}));
  const auto saved = SPIFFS.files.at(CONFIG_PATH);
  for (bool withBackup : {false, true}) {
    if (withBackup) SPIFFS.files[CONFIG_BACKUP_PATH] = std::make_shared<std::string>("{}");
    const auto files = SPIFFS.files;
    FakeFS::readFailureFile = saved.get();
    for (size_t cut = 0; cut < saved->size(); ++cut) {
      FakeFS::readRemaining = cut;
      assert(!initConfig() && SPIFFS.files == files);
    }
    FakeFS::readFailureFile = nullptr;
    FakeFS::failOpen = true;
    assert(!initConfig() && SPIFFS.files == files);
    FakeFS::failOpen = false;
    String::failAssign = "https://api.day.app";
    assert(!initConfig() && SPIFFS.files == files);
    String::failAssign = nullptr;
    failSpiffsStat = true;
    assert(!initConfig() && SPIFFS.files == files);
    failSpiffsStat = false;
    SPIFFS.files[CONFIG_PATH] = std::make_shared<std::string>("{\\\"lang\\\":\\\"" + std::string(20000, 'a') + "\\\"}");
    const auto oversized = SPIFFS.files;
    assert(!initConfig() && SPIFFS.files == oversized); // parser OOM is not corruption
    SPIFFS.files[CONFIG_PATH] = saved;
  }
  SPIFFS.files.clear();
  SPIFFS.files[CONFIG_CORRUPT_PATH] = std::make_shared<std::string>("not JSON");
  assert(!initConfig() && !SPIFFS.exists(CONFIG_PATH));
  SPIFFS.files.clear();
  FakeFS::writeRemaining = 0;
  assert(!initConfig() && !SPIFFS.exists(CONFIG_PATH));
  FakeFS::writeRemaining = std::numeric_limits<size_t>::max();
  SPIFFS.files[CONFIG_PATH] = std::make_shared<std::string>("truncated");
  SPIFFS.files[CONFIG_TMP_PATH] = saved;
  FakeFS::readFailureFile = saved.get();
  FakeFS::readRemaining = 8;
  const auto beforeRecovery = SPIFFS.files;
  assert(!initConfig() && SPIFFS.files == beforeRecovery);
  FakeFS::readFailureFile = nullptr;
  assert(initConfig() && SPIFFS.files.at(CONFIG_PATH) == saved && SPIFFS.exists(CONFIG_CORRUPT_PATH));
  for (int failure = 0; failure < 4; failure++) {
    SPIFFS.files.clear();
    FakeFS::writeRemaining = std::numeric_limits<size_t>::max();
    FakeFS::corruptOnFlush = false;
    FakeFS::failRenameTo.clear();
    setDefaultConfig();
    assert(config.tls.handshakeTimeoutSeconds == 5);
    assert(config.webAuth.enabled && config.webAuth.username == "admin" && config.webAuth.password == "admin1234");
    config.wifi.ssid = "old-config";
    assert(saveConfig());
    const auto original = *SPIFFS.files.at(CONFIG_PATH);
    config.wifi.ssid = "new-config";
    if (failure == 0) FakeFS::writeRemaining = 20;
    if (failure == 1) FakeFS::corruptOnFlush = true;
    if (failure == 2) FakeFS::failRenameTo = CONFIG_BACKUP_PATH;
    if (failure == 3) FakeFS::failRenameTo = CONFIG_PATH;
    assert(!saveConfig());
    assert(SPIFFS.exists(CONFIG_PATH) || SPIFFS.exists(CONFIG_BACKUP_PATH));
    DynamicJsonDocument doc(16384);
    const char* recovery = SPIFFS.exists(CONFIG_PATH) ? CONFIG_PATH : CONFIG_BACKUP_PATH;
    assert(*SPIFFS.files.at(recovery) == original);
    assert(readJsonFile(recovery, doc, validConfigDocument) == JsonFileState::Valid);
    assert(doc["wifi"]["ssid"].as<std::string>() == "old-config");
  }
  FakeFS::failRenameTo.clear();
  FakeFS::writeRemaining = std::numeric_limits<size_t>::max();
  FakeFS::corruptOnFlush = false;
  DynamicJsonDocument doc(16384);
  for (const char* invalid : {"[]", "null", "42", "{\\"wifi\\":false}", "{\\"lang\\":7}",
      "{\\"webAuth\\":{\\"enabled\\":\\"false\\"}}", "{\\"webAuth\\":{\\"enabled\\":0}}",
      "{\\"wifi\\":{\\"password\\":null}}", "{\\"telegram\\":{\\"chatId\\":42}}",
      "{\\"battery\\":{\\"lowThreshold\\":20.5}}", "{\\"watchdog\\":{\\"timeout\\":2147483648}}",
      "{\\"reporting\\":{\\"reportHour\\":\\"0\\"}}", "{\\"network\\":{\\"dataPolicy\\":[]}}",
      "{\\"tls\\":{\\"handshakeTimeoutSeconds\\":0}}", "{\\"tls\\":{\\"handshakeTimeoutSeconds\\":-1}}",
      "{\\"tls\\":{\\"handshakeTimeoutSeconds\\":61}}", "{\\"tls\\":{\\"handshakeTimeoutSeconds\\":65537}}",
      "{\\"tls\\":{\\"handshakeTimeoutSeconds\\":5.5}}", "{\\"tls\\":{\\"handshakeTimeoutSeconds\\":\\"5\\"}}",
      "{\\"tls\\":{\\"handshakeTimeoutSeconds\\":null}}", "{\\"tls\\":{\\"handshakeTimeoutSeconds\\":true}}",
      "{\\"tls\\":{\\"handshakeTimeoutSeconds\\":6},\\"watchdog\\":{\\"timeout\\":10}}",
      "{\\"tls\\":{\\"handshakeTimeoutSeconds\\":60},\\"watchdog\\":{\\"timeout\\":64}}"}) {
    SPIFFS.files[CONFIG_PATH] = std::make_shared<std::string>(invalid);
    assert(readJsonFile(CONFIG_PATH, doc, validConfigDocument) == JsonFileState::Invalid);
  }
  SPIFFS.files[CONFIG_PATH] = std::make_shared<std::string>("{\\"wifi\\":{\\"ssid\\":\\"partial\\"},\\"webAuth\\":{\\"enabled\\":false},\\"reporting\\":{\\"reportHour\\":0}}");
  assert(readJsonFile(CONFIG_PATH, doc, validConfigDocument) == JsonFileState::Valid);
  config.wifi.password = "SECRET_WIFI";
  config.bark.key = "SECRET_BARK";
  config.bark.url = "https://host/path?SECRET_URL";
  config.custom.url = "https://host/SECRET_CUSTOM";
  config.network.apnPass = "SECRET_APN";
  config.webAuth.password = "SECRET_AUTH";
  config.telegram.token = config.telegram.chatId = config.telegram.url = "SECRET_TG";
  config.feishu.webhook = config.dingtalk.webhook = "SECRET_WEBHOOK";
  handleGetConfig();
  assert(server.status == 200 && server.cache == "no-store" && server.body.find("SECRET_") == std::string::npos);
  assert(deserializeJson(doc, server.body) == DeserializationError::Ok);
  assert(doc["wifi"]["dns1Current"] == "192.0.2.1" && doc["wifi"]["dns2Current"] == "");
  assert(doc["wifi"]["hasPassword"].as<bool>());
  assert(doc["bark"]["hasKey"].as<bool>() && doc["bark"]["hasUrl"].as<bool>());
  assert(doc["network"]["hasApnPass"].as<bool>());
  assert(doc["telegram"]["hasToken"] && doc["telegram"]["hasChatId"] && doc["feishu"]["hasWebhook"]);
  String::failReserve = true; server.cache.clear(); handleGetConfig(); String::failReserve = false;
  assert(server.status == 503 && server.cache == "no-store" && server.body.find("SECRET_") == String::npos);
  config.smsFilter.whitelist = String(18000, '1'); handleGetConfig();
  assert(server.status == 503 && server.body.find("whitelist") == String::npos);
  SPIFFS.files.clear();
  SPIFFS.files[CONFIG_PATH] = std::make_shared<std::string>(
      "{\\"wifi\\":{\\"ssid\\":\\"legacy-wifi\\"},\\"tls\\":{\\"privateCaHost\\":\\"example.invalid\\"},\\"watchdog\\":{\\"timeout\\":10}}");
  loadConfig();
  assert(config.tls.handshakeTimeoutSeconds == 5 && config.watchdog.timeout == 10);
  assert(config.tls.privateCaHost == "example.invalid" && config.wifi.ssid == "legacy-wifi");
  assert(saveConfig());
  const std::string legacySaved = *SPIFFS.files.at(CONFIG_PATH);
  SPIFFS.files[CONFIG_BACKUP_PATH] = std::make_shared<std::string>(legacySaved);
  SPIFFS.files[CONFIG_PATH] = std::make_shared<std::string>("{\\"tls\\":{\\"handshakeTimeoutSeconds\\":0}}");
  loadConfig();
  assert(config.tls.handshakeTimeoutSeconds == 5 && config.wifi.ssid == "legacy-wifi");
  for (uint16_t seconds : {1, 5, 25, 30, 60}) {
    setDefaultConfig();
    config.tls.handshakeTimeoutSeconds = seconds;
    config.tls.privateCaHost = "private.invalid";
    config.watchdog.timeout = std::max(10, seconds + 5);
    assert(saveConfig());
    loadConfig();
    assert(config.tls.handshakeTimeoutSeconds == seconds && config.tls.privateCaHost == "private.invalid");
    populatePublicConfig(doc);
    assert(doc["tls"]["handshakeTimeoutSeconds"].as<int>() == seconds);
  }
  const std::string validSaved = *SPIFFS.files.at(CONFIG_PATH);
  // Find the boundary for this target's ArduinoJson slot size.
  for (int length = 11000; length <= 17000; length += 128) {
    config.smsFilter.whitelist = String(length, '1');
    const auto previous = *SPIFFS.files.at(CONFIG_PATH);
    if (!saveConfig()) {
      assert(*SPIFFS.files.at(CONFIG_PATH) == previous);
      break;
    }
    loadConfig();
    assert(config.smsFilter.whitelist == String(length, '1') && config.tls.handshakeTimeoutSeconds == 60);
  }
  SPIFFS.files[CONFIG_PATH] = std::make_shared<std::string>(validSaved);
  loadConfig();
  config.tls.handshakeTimeoutSeconds = 0;
  assert(!saveConfig() && *SPIFFS.files.at(CONFIG_PATH) == validSaved);
  config.tls.handshakeTimeoutSeconds = 60;
  config.watchdog.timeout = 64;
  assert(!saveConfig() && *SPIFFS.files.at(CONFIG_PATH) == validSaved);
  legacyBootstrapWebPassword = "00112233445566778899aabbccddeeff";
  for (const char* savedPassword : {"admin1234", "custom-password", "00112233445566778899aabbccddeeff", "ffeeddccbbaa99887766554433221100", ""}) {
    SPIFFS.files.clear();
    SPIFFS.files["/sms.json"] = std::make_shared<std::string>("preserved-sms-history");
    setDefaultConfig();
    config.wifi.ssid = "preserved-wifi";
    config.wifi.password = "preserved-wifi-password";
    config.webAuth.username = "custom-admin";
    config.webAuth.password = savedPassword;
    config.webAuth.enabled = false;
    assert(saveConfig());
    const bool migrate = needsBootstrapWebAuth(savedPassword);
    loadConfig();
    assert(config.webAuth.username == "custom-admin");
    assert(config.webAuth.password == (migrate ? "admin1234" : savedPassword));
    assert(config.webAuth.enabled == migrate);
    assert(config.wifi.ssid == "preserved-wifi" && config.wifi.password == "preserved-wifi-password");
    assert(*SPIFFS.files.at("/sms.json") == "preserved-sms-history");
    assert(readJsonFile(CONFIG_PATH, doc, validConfigDocument) == JsonFileState::Valid);
    assert(doc["webAuth"]["password"].as<String>() == config.webAuth.password);
  }
  std::cout << "Configuration write verification and recovery tests passed.\\n";
}
`, [
  '-DARDUINOJSON_HEADER="' + process.env.ARDUINOJSON_HEADER + '"',
]);
