const fs = require('node:fs');
const path = require('node:path');
const { extractFunction, runCpp } = require('./host_cpp');
const root = path.join(__dirname, '../sms_forwarder_esp32s3_sim7670g/src');
const timeSource = fs.readFileSync(path.join(root, 'time_manager.cpp'), 'utf8');
const web = fs.readFileSync(path.join(root, 'web_server.cpp'), 'utf8');

runCpp(String.raw`
#include <cassert>
#include <ctime>
#include <sys/time.h>
#include <iostream>
#include <ArduinoJson.h>
#include "${path.join(root, 'time_manager.h')}"
#include "${path.join(root, 'input_validation.h')}"
unsigned long nowMs = 1000, lastFeed = 0;
time_t epoch = 1700000000;
unsigned long millis() { return nowMs; }
void delay(unsigned long ms) { nowMs += ms; assert(nowMs - lastFeed <= 100); }
time_t fakeTime(time_t*) { return epoch; }
int fakeSettimeofday(const timeval* tv, void*) { epoch = tv->tv_sec; return 0; }
const int WL_CONNECTED = 1, SIM_STATE_READY = 1;
int simState = SIM_STATE_READY, ntpStarts = 0, modemQueries = 0;
struct { int connection = WL_CONNECTED; int status() { return connection; } } WiFi;
struct { void feedWatchdog() { lastFeed = nowMs; } } watchdogManager;
void (*sntpCallback)(timeval*) = nullptr;
void sntp_set_time_sync_notification_cb(void (*cb)(timeval*)) { sntpCallback = cb; }
void configTime(int, int, const char*, const char*, const char*) { ++ntpStarts; }
String modemReply = "+CCLK: \"26/11/23,00:00:00+00\"";
String sendATCommand(const char* cmd) { assert(String(cmd) == "AT+CCLK?"); ++modemQueries; return modemReply; }
#define LOGI(...) (void)0
#define LOGW(...) (void)0
#define time fakeTime
#define settimeofday fakeSettimeofday
${timeSource.slice(timeSource.indexOf('static bool timeFallbackWarned'), timeSource.indexOf('uint64_t getEpochMillis()'))}
#undef time
#undef settimeofday
${extractFunction(timeSource, 'const char* getTimeSyncSource()')}

bool modemBusy = false;
bool hasActiveModemAsyncJob() { return modemBusy; }
void touchActivity() {}
struct {
  int status = 0;
  String id, async;
  DynamicJsonDocument body{512};
  String arg(const char* key) { return String(key) == "id" ? id : async; }
  void send(int code, const char*, const String& text) {
    status = code;
    assert(!deserializeJson(body, text));
  }
  void sendHeader(const char*, const char*) {}
} server;
void sendJsonDocument(int code, DynamicJsonDocument& doc) {
  assert(!doc.overflowed());
  server.status = code;
  server.body = doc;
}
${['static void sendRangeError(', 'static bool readRequiredId(', 'void handleDebugTimeSync()', 'void handleDebugTimeSyncStatus()']
    .map(name => extractFunction(web, name)).join('\n')}
int submit() {
  server.async = "1";
  unsigned long before = nowMs;
  int queriesBefore = modemQueries;
  handleDebugTimeSync();
  assert(nowMs == before && queriesBefore == modemQueries && server.status == 202);
  assert(server.body["complete"] == false && !server.body.containsKey("success"));
  int id = server.body["id"];
  assert(id > 0);
  return id;
}
void checkResult(int id, bool complete, const char* source = nullptr) {
  server.id = String(id);
  handleDebugTimeSyncStatus();
  assert(server.status == 200 && server.body["id"] == id && server.body["complete"] == complete);
  if (complete) {
    assert(server.body["source"] == source && server.body["success"] == (String(source) != "none"));
  } else {
    assert(!server.body.containsKey("source") && !server.body.containsKey("success"));
  }
}
int main() {
  modemBusy = true;
  handleDebugTimeSync();
  assert(server.status == 409 && server.body["error"] == "modem_job_busy");
  modemBusy = false;
  pollTimeSyncRecovery(false); // Wi-Fi connected: join the background attempt.
  int first = submit();
  assert(ntpStarts == 1);
  handleDebugTimeSync();
  assert(server.status == 409 && server.body["error"] == "time_sync_busy");
  nowMs += 9999;
  pollTimeSyncRecovery(true);
  checkResult(first, false); // A valid clock without a fresh SNTP callback is not success.
  sntpCallback(nullptr);
  pollTimeSyncRecovery(true);
  checkResult(first, true, "ntp");
  assert(modemQueries == 0);

  int second = submit();
  assert(second != first && ntpStarts == 2);
  server.id = String(first);
  handleDebugTimeSyncStatus();
  assert(server.status == 404);
  server.id = "-1";
  handleDebugTimeSyncStatus();
  assert(server.status == 400);
  nowMs += 10000;
  pollTimeSyncRecovery(false);
  checkResult(second, true, "modem");
  assert(modemQueries == 1);

  modemReply = "ERROR";
  int third = submit();
  WiFi.connection = 0;
  pollTimeSyncRecovery(true);
  checkResult(third, true, "none");
  assert(modemQueries == 2);
  epoch = 0;
  pollTimeSyncRecovery(true);
  assert(modemQueries == 2);
  int offline = submit();
  pollTimeSyncRecovery(true);
  checkResult(offline, true, "none");
  assert(modemQueries == 3);

  epoch = 1700000000;
  modemReply = "+CCLK: \"00/01/01,00:00:00+00\"";
  int unsetModem = submit();
  pollTimeSyncRecovery(true);
  checkResult(unsetModem, true, "none");
  assert(epoch == 1700000000);

  server.async = "";
  WiFi.connection = WL_CONNECTED;
  for (bool ok : {false, true}) {
    modemReply = ok ? "+CCLK: \"26/11/23,00:00:00+00\"" : "ERROR";
    unsigned long before = nowMs;
    int queriesBefore = modemQueries;
    handleDebugTimeSync();
    assert(nowMs - before == 10000 && modemQueries == queriesBefore + 1);
    assert(server.status == 200 && server.body["success"] == ok);
    assert(server.body["source"] == (ok ? "modem" : "none"));
  }
  std::cout << "Manual time sync: NTP, single modem fallback, request isolation and watchdog passed.\n";
}
`, ['-DARDUINOJSON_HEADER="' + process.env.ARDUINOJSON_HEADER + '"']);
