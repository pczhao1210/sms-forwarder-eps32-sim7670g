const fs = require('node:fs');
const path = require('node:path');
const { extractFunction, runCpp } = require('./host_cpp');
const root = path.join(__dirname, '../sms_forwarder_esp32s3_sim7670g/src');
const source = fs.readFileSync(path.join(root, 'notification_manager.cpp'), 'utf8');
const structures = source.slice(source.indexOf('struct NotificationJob'), source.indexOf('std::deque<NotificationJob>'));
runCpp(`
#include "${path.join(root, 'config_manager.h')}"
#include "${path.join(root, 'notification_types.h')}"
#include <cassert>
#include <memory>
#include <deque>
#include <functional>
#include <iostream>
#define LOGI(...) (void)0
#define LOGE(...) (void)0
${structures}
Config config{};
String usedKey;
uint16_t usedHandshakeSeconds = 0;
int notificationQueueMutex = 0;
bool notificationWorkerBusy = false;
std::deque<NotificationJob> pendingNotificationJobs;
std::deque<NotificationResult> completedNotificationJobs;
size_t reservedRetrySlots = 0;
const size_t kMaxPendingNotificationJobs = 2;
int notificationQueueSignal = 0;
#define pdMS_TO_TICKS(t) (t)
constexpr int portMAX_DELAY = 0;
constexpr int pdTRUE = 1;
bool lockFails = false;
bool locked = false;
int xSemaphoreTake(int, int) {
  if (lockFails) return 0;
  assert(!locked);
  locked = true;
  return pdTRUE;
}
void xSemaphoreGive(int) { assert(locked); locked = false; }
namespace SMSStatus { const char* const RETRYING = "retrying"; }
String getTimestampMsString() { return "123"; }
struct {
  int writes = 0;
  bool persist = true;
  std::function<void()> duringWrite;
  bool updateSMSStatus(int id, const String& status, const String&, const String&, unsigned attempt) {
    assert(!locked && id == 23 && status == SMSStatus::RETRYING && attempt == 2);
    ++writes;
    if (duringWrite) duringWrite();
    return persist;
  }
} smsStorage;
int feeds = 0, cancelAfter = -1;
struct { void feedWatchdog() { ++feeds; } } watchdogManager;
std::vector<int> calls;
bool isNotificationJobCanceled(int) { return static_cast<int>(calls.size()) == cancelAfter; }
bool attempt(int channel) { calls.push_back(channel); return channel % 2 == 0; }
struct NotificationManager {
  static bool hasPendingWork();
  static bool sendToBark(const String&, const String&, const NotificationSettings& settings) {
    usedKey = settings.bark.key;
    usedHandshakeSeconds = settings.tls.handshakeTimeoutSeconds;
    return attempt(0);
  }
  ${['ServerChan','Telegram','DingTalk','Feishu','Custom'].map((name, i) => `static bool sendTo${name}(const String&, const String&, const NotificationSettings&) { return attempt(${i+1}); }`).join('\n')}
};
#define NOTIFICATION_MANAGER_H
#include "${path.join(root, 'notification_channels.cpp')}"
${extractFunction(source, 'static bool enqueueNotificationJob(')}
${extractFunction(source, 'static NotificationResult executeNotificationJob(const NotificationJob& job) {')}
${extractFunction(source, 'bool NotificationManager::hasPendingWork()')}
int main() {
  config.bark.enabled = true;
  config.bark.key = "old-key";
  config.tls.handshakeTimeoutSeconds = 20;
  NotificationJob job;
  job.title = "title";
  job.settings = std::make_shared<const NotificationSettings>(config);
  config.bark.enabled = false;
  config.bark.key = "new-key";
  config.tls.handshakeTimeoutSeconds = 1;
  config.telegram.enabled = true;
  auto result = executeNotificationJob(job);
  assert(usedKey == "old-key");
  assert(usedHandshakeSeconds == 20);
  assert(result.totalCount == 1 && result.successCount == 1 && result.success);
  assert(result.enabledMask == 1 && result.successMask == 1);
  config.bark.enabled = config.serverChan.enabled = config.telegram.enabled = config.dingtalk.enabled = config.feishu.enabled = config.custom.enabled = true;
  NotificationJob all;
  all.settings = std::make_shared<const NotificationSettings>(config);
  calls.clear(); feeds = 0;
  auto test = executeNotificationJob(all);
  assert((calls == std::vector<int>{0,1,2,3,4,5}) && feeds >= 6);
  assert(test.totalCount == 6 && test.enabledMask == 63 && test.successCount == 3 && test.successMask == 21);
  for (cancelAfter = 0; cancelAfter < 6; cancelAfter++) {
    calls.clear();
    auto canceled = executeNotificationJob(all);
    assert(canceled.canceled && canceled.totalCount == cancelAfter && canceled.enabledMask == (1 << cancelAfter) - 1);
  }
  cancelAfter = -1;
  assert(!NotificationManager::hasPendingWork());
  notificationQueueMutex = 1;
  assert(!NotificationManager::hasPendingWork());
  pendingNotificationJobs.push_back(job);
  assert(NotificationManager::hasPendingWork());
  pendingNotificationJobs.clear();
  notificationWorkerBusy = true;
  assert(NotificationManager::hasPendingWork());
  notificationWorkerBusy = false;
  assert(!NotificationManager::hasPendingWork());
  lockFails = true;
  assert(NotificationManager::hasPendingWork());
  lockFails = false;
  completedNotificationJobs.push_back(result);
  assert(NotificationManager::hasPendingWork());
  completedNotificationJobs.clear();

  NotificationJob retry;
  retry.smsId = 23;
  retry.retryAttempt = 2;
  assert(enqueueNotificationJob(job) && enqueueNotificationJob(job));
  assert(!enqueueNotificationJob(retry) && !enqueueNotificationJob(retry) && smsStorage.writes == 0);
  pendingNotificationJobs.pop_back();
  smsStorage.duringWrite = [&] {
    assert(pendingNotificationJobs.size() == 1 && pendingNotificationJobs.front().smsId != retry.smsId);
    assert(!enqueueNotificationJob(job));
  };
  smsStorage.persist = false;
  assert(!enqueueNotificationJob(retry) && pendingNotificationJobs.size() == 1);
  smsStorage.persist = true;
  assert(enqueueNotificationJob(retry) && pendingNotificationJobs.back().smsId == 23);
  assert(smsStorage.writes == 2);
  std::cout << "Notification configuration snapshot test passed.\\n";
}
`);
