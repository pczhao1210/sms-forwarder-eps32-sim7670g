const fs = require('node:fs');
const path = require('node:path');
const { extractFunction, runCpp } = require('./host_cpp');
const root = path.join(__dirname, '../sms_forwarder_esp32s3_sim7670g/src');
const read = file => fs.readFileSync(path.join(root, file), 'utf8');
const web = read('web_server.cpp'), notify = read('notification_manager.cpp'), storage = read('sms_storage.cpp');
runCpp(`
#include "${path.join(root, 'config_manager.h')}"
#include "${path.join(root, 'notification_types.h')}"
#include "${path.join(root, 'sms_storage.h')}"
#include "${path.join(root, 'input_validation.h')}"
#include <cassert>
#include <climits>
#include <iostream>
#define LOGI(...) (void)0
#define LOGW(...) (void)0
Config config{};
SMSStorage smsStorage;
SMSRecord record{4,"test","message","",SMSStatus::RETRY_EXHAUSTED,3,"",""};
bool failPending = false, failDeferred = false;
int canceled = 0, scheduled = 0;
SMSRecord SMSStorage::getSMSById(int id) { return id == record.id ? record : SMSRecord{}; }
bool SMSStorage::updateSMSStatus(int id, const String& status, const String&, const String&, int count, bool) {
  assert(id == 4);
  if ((failPending && status == SMSStatus::PENDING_FORWARD) || (failDeferred && status == SMSStatus::RETRY_SCHEDULED)) return false;
  record.status = status;
  if (count >= 0) record.retryCount = count;
  return true;
}
${['isSuccessStatus','isTerminalStatus','canManualForward'].map(n => extractFunction(storage, 'bool SMSStorage::' + n + '(')).join('\n')}
struct { void scheduleRetry(int, const String&, const String&) { ++scheduled; } void cancelRetry(int) { ++canceled; } } retryManager;
struct { void updateActivity() {} } sleepManager;
String getTimestampMsString() { return "123"; }
String i18nFormat(const char*, const char*) { return "title"; }
const char* i18nGet(const char* key) { return key; }
void setLedOverlay(const char*, unsigned long) {}
void touchActivity() {}
bool worker = true, space = true, active = false;
${notify.slice(notify.indexOf('struct NotificationJob {'), notify.indexOf('struct NotificationResult {'))}
NotificationTestResult latestNotificationTest{};
bool enqueueNotificationJob(const NotificationJob& job) { assert(job.manual && job.smsId == 4 && job.settings); return space; }
bool isSystemNotificationActive(NotificationKind, int32_t) { return false; }
struct NotificationManager {
  bool isSMSActive(int) { return active; }
  bool ensureWorkerReady() { return worker; }
  ForwardAdmission submitForward(const String&, const String&, unsigned, int, bool, NotificationKind = NotificationKind::Sms, int32_t = 0);
} notificationManager;
${extractFunction(notify, 'ForwardAdmission NotificationManager::submitForward(')}
struct {
  int status = 0;
  String id = "4";
  DynamicJsonDocument body{512};
  String arg(const char*) { return id; }
  void send(int code, const char*, const String& json) { status = code; assert(!deserializeJson(body,json)); }
} server;
void sendJsonDocument(int code, DynamicJsonDocument& doc) { server.status = code; server.body.set(doc); }
${['static String jsonError(', 'static String jsonMessage(', 'static void sendRangeError(', 'static bool readRequiredId(',
   'void handleForwardSMS()', 'void handleSMSForwardStatus()'].map(s => extractFunction(web,s)).join('\n')}
enum { SIM_STATE_READY, SIM_STATE_IDLE };
int simState = SIM_STATE_READY;
bool job = false, scanAvailable = false;
bool hasActiveModemAsyncJob() { return job; }
bool checkAllSMS() { assert(!job && simState == SIM_STATE_READY); return scanAvailable; }
${extractFunction(web, 'void handleCheckSMS()')}
int main() {
  server.id = "xyz"; handleForwardSMS(); assert(server.status == 400);
  server.id = "5"; handleSMSForwardStatus(); assert(server.status == 404);
  handleForwardSMS(); assert(server.status == 404);
  server.id = "4";
  active = true; handleForwardSMS(); assert(server.status == 409 && record.retryCount == 3 && !canceled);
  active = false; failPending = true; handleForwardSMS(); assert(server.status == 500 && !scheduled && !canceled);
  failPending = false;
  for (int scenario = 0; scenario < 4; ++scenario) {
    worker = scenario != 1; space = scenario == 0; failDeferred = scenario == 3;
    record.status = SMSStatus::RETRY_EXHAUSTED; record.retryCount = 3;
    handleForwardSMS();
    assert(server.status == 202 && server.body["id"] == 4 && server.body["delivered"] == false);
    assert(server.body["admission"] == (scenario ? "deferred" : "queued"));
    assert(record.retryCount == 0 && scheduled == scenario && canceled == scenario + 1);
    handleSMSForwardStatus();
    assert(server.status == 200 && server.body["complete"] == false && server.body["delivered"] == false);
    assert(server.body["status"] == (scenario && !failDeferred ? "retry_scheduled" : "pending_forward"));
  }
  record.status = SMSStatus::MANUAL_FORWARD_SUCCESS;
  handleSMSForwardStatus(); assert(server.body["complete"] == true && server.body["delivered"] == true);
  handleForwardSMS(); assert(server.status == 409);
  job = true; handleCheckSMS(); assert(server.status == 409 && server.body["success"] == false);
  job = false; handleCheckSMS(); assert(server.status == 409 && server.body["success"] == false);
  scanAvailable = true; handleCheckSMS(); assert(server.status == 202 && server.body["success"] == true);
  simState = SIM_STATE_IDLE; handleCheckSMS(); assert(server.status == 400);
  std::cout << "SMS action API distinguishes acceptance, deferral, rejection and durable delivery.\\n";
}
`, ['-DARDUINOJSON_HEADER="' + process.env.ARDUINOJSON_HEADER + '"']);
