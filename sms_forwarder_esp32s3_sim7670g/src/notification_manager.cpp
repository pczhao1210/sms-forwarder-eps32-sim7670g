#include "notification_manager.h"
#include <ArduinoJson.h>
#include <deque>
#include <memory>
#include "millis_utils.h"
#include "network_manager.h"
#include "http_policy.h"
#include "http_limits.h"
#include "tls_client.h"

#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#include "config_manager.h"
#include "log_manager.h"
#include "led_controller.h"
#include "statistics_manager.h"
#include "retry_manager.h"
#include "watchdog_manager.h"
#include "battery_manager.h"
#include "i18n.h"
#include "sms_storage.h"
#include "time_manager.h"

NotificationManager notificationManager;

namespace {
struct NotificationJob {
  String sender;
  String content;
  String title;
  std::shared_ptr<const NotificationSettings> settings;
  unsigned retryAttempt = 0;
  int smsId = 0;
  bool manual = false;
  NotificationKind kind = NotificationKind::Sms;
  int32_t reportDate = 0;
  uint32_t testId = 0;
  unsigned int systemAttempts = 0;
  uint32_t notBefore = 0;
  bool delayed = false;
};

struct NotificationResult {
  NotificationJob job;
  int successCount = 0;
  int totalCount = 0;
  float successRate = 0.0f;
  bool success = false;
  bool canceled = false;
  uint32_t finalizeAfter = 0;
  bool persistenceDeferred = false;
  uint8_t enabledMask = 0;
  uint8_t successMask = 0;
};

std::deque<NotificationJob> pendingNotificationJobs;
std::deque<NotificationResult> completedNotificationJobs;
SemaphoreHandle_t notificationQueueMutex = nullptr;
SemaphoreHandle_t notificationQueueSignal = nullptr;
TaskHandle_t notificationWorkerTaskHandle = nullptr;
bool notificationWorkerBusy = false;
bool notificationWorkerStarted = false;
int notificationWorkerSmsId = 0;
int canceledInFlightSmsId = 0;
NotificationKind notificationWorkerKind = NotificationKind::System;
int32_t notificationWorkerReportDate = 0;
NotificationTestResult latestNotificationTest;
const size_t kMaxPendingNotificationJobs = 12;
size_t reservedRetrySlots = 0;

static bool isSystemNotificationActive(NotificationKind kind, int32_t reportDate) {
  if (!notificationQueueMutex) return false;
  xSemaphoreTake(notificationQueueMutex, portMAX_DELAY);
  bool active = notificationWorkerBusy && notificationWorkerKind == kind && notificationWorkerReportDate == reportDate;
  for (const auto& job : pendingNotificationJobs) active = active || (job.kind == kind && job.reportDate == reportDate);
  for (const auto& result : completedNotificationJobs) active = active || (result.job.kind == kind && result.job.reportDate == reportDate);
  xSemaphoreGive(notificationQueueMutex);
  return active;
}

static String redactUrlForLog(const String& url) {
  HttpEndpoint endpoint;
  if (!parseHttpEndpoint(url.c_str(), endpoint)) return "[invalid-url]";
  return String(endpoint.tls ? "https://" : "http://") + endpoint.host.c_str() + "/...";
}

static String summarizeContentForLog(const String& content) {
  String summary = "len=";
  summary += String(content.length());
  return summary;
}

static String normalizedBaseUrl(const String& configuredUrl, const char* fallbackUrl) {
  String baseUrl = configuredUrl;
  baseUrl.trim();
  if (baseUrl.isEmpty()) {
    baseUrl = fallbackUrl;
  }
  while (baseUrl.endsWith("/")) {
    baseUrl.remove(baseUrl.length() - 1);
  }
  return baseUrl;
}

static bool enqueueNotificationJob(const NotificationJob& job) {
  if (!notificationQueueMutex) return false;
  if (xSemaphoreTake(notificationQueueMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
    return false;
  }

  bool accepted = pendingNotificationJobs.size() + reservedRetrySlots < kMaxPendingNotificationJobs;
  if (accepted && job.retryAttempt > 0) {
    // Reserve capacity but keep the job invisible to the worker during the flash commit.
    ++reservedRetrySlots;
    xSemaphoreGive(notificationQueueMutex);
    accepted = smsStorage.updateSMSStatus(job.smsId, SMSStatus::RETRYING, getTimestampMsString(), "", job.retryAttempt);
    if (!accepted) LOGE("RETRY", "retry_commit_failed", String(job.smsId).c_str());
    xSemaphoreTake(notificationQueueMutex, portMAX_DELAY);
    --reservedRetrySlots;
  }
  if (accepted) {
    pendingNotificationJobs.push_back(job);
  }
  xSemaphoreGive(notificationQueueMutex);

  if (accepted && notificationQueueSignal) {
    xSemaphoreGive(notificationQueueSignal);
  }
  return accepted;
}

static bool isNotificationJobCanceled(int smsId) {
  if (smsId <= 0 || !notificationQueueMutex) return false;
  if (xSemaphoreTake(notificationQueueMutex, pdMS_TO_TICKS(20)) != pdTRUE) return false;
  bool canceled = canceledInFlightSmsId == smsId;
  xSemaphoreGive(notificationQueueMutex);
  return canceled;
}

static NotificationResult executeNotificationJob(const NotificationJob& job) {
  NotificationResult result;
  result.job = job;
  const NotificationSettings& config = *job.settings;

  auto stopIfCanceled = [&]() {
    result.canceled = isNotificationJobCanceled(job.smsId);
    return result.canceled;
  };

  if (stopIfCanceled()) return result;

  watchdogManager.feedWatchdog();

  if (job.retryAttempt > 0) {
    LOGI("SMS", "sms_forward_prepare_retry", job.sender.c_str());
  } else {
    LOGI("SMS", "sms_forward_prepare", job.sender.c_str());
  }

  const String& title = job.title;

  if (config.bark.enabled) {
    result.totalCount++;
    result.enabledMask |= 1U << 0;
    watchdogManager.feedWatchdog();
    if (NotificationManager::sendToBark(title, job.content, config)) { result.successCount++; result.successMask |= 1U << 0; }
  }
  if (stopIfCanceled()) return result;

  if (config.serverChan.enabled) {
    result.totalCount++;
    result.enabledMask |= 1U << 1;
    watchdogManager.feedWatchdog();
    if (NotificationManager::sendToServerChan(title, job.content, config)) { result.successCount++; result.successMask |= 1U << 1; }
  }
  if (stopIfCanceled()) return result;

  if (config.telegram.enabled) {
    result.totalCount++;
    result.enabledMask |= 1U << 2;
    watchdogManager.feedWatchdog();
    if (NotificationManager::sendToTelegram(title, job.content, config)) { result.successCount++; result.successMask |= 1U << 2; }
  }
  if (stopIfCanceled()) return result;

  if (config.dingtalk.enabled) {
    result.totalCount++;
    result.enabledMask |= 1U << 3;
    watchdogManager.feedWatchdog();
    if (NotificationManager::sendToDingTalk(title, job.content, config)) { result.successCount++; result.successMask |= 1U << 3; }
  }
  if (stopIfCanceled()) return result;

  if (config.feishu.enabled) {
    result.totalCount++;
    result.enabledMask |= 1U << 4;
    watchdogManager.feedWatchdog();
    if (NotificationManager::sendToFeishu(title, job.content, config)) { result.successCount++; result.successMask |= 1U << 4; }
  }
  if (stopIfCanceled()) return result;

  if (config.custom.enabled) {
    result.totalCount++;
    result.enabledMask |= 1U << 5;
    watchdogManager.feedWatchdog();
    if (NotificationManager::sendToCustom(title, job.content, config)) { result.successCount++; result.successMask |= 1U << 5; }
  }

  watchdogManager.feedWatchdog();
  result.successRate = result.totalCount > 0 ? (float)result.successCount / result.totalCount * 100.0f : 0.0f;
  result.success = result.successCount > 0;
  return result;
}

static void notificationWorkerTask(void* parameter) {
  (void)parameter;
  watchdogManager.registerTask(xTaskGetCurrentTaskHandle());

  for (;;) {
    NotificationJob job;
    bool hasJob = false;

    if (notificationQueueMutex && xSemaphoreTake(notificationQueueMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      auto ready = pendingNotificationJobs.begin();
      while (ready != pendingNotificationJobs.end() && ready->delayed &&
             !millisDeadlineReached(millis(), ready->notBefore)) ++ready;
      if (ready != pendingNotificationJobs.end() && completedNotificationJobs.size() < kMaxPendingNotificationJobs) {
        job = *ready;
        pendingNotificationJobs.erase(ready);
        notificationWorkerBusy = true;
        notificationWorkerSmsId = job.smsId;
        notificationWorkerKind = job.kind;
        notificationWorkerReportDate = job.reportDate;
        hasJob = true;
      } else {
        notificationWorkerBusy = false;
        notificationWorkerSmsId = 0;
      }
      xSemaphoreGive(notificationQueueMutex);
    }

    if (!hasJob) {
      watchdogManager.feedWatchdog();
      if (notificationQueueSignal) {
        xSemaphoreTake(notificationQueueSignal, pdMS_TO_TICKS(250));
      } else {
        vTaskDelay(pdMS_TO_TICKS(250));
      }
      continue;
    }

    NotificationResult result = executeNotificationJob(job);

    if (notificationQueueMutex && xSemaphoreTake(notificationQueueMutex, portMAX_DELAY) == pdTRUE) {
      if (job.smsId > 0 && canceledInFlightSmsId == job.smsId) {
        result.canceled = true;
        canceledInFlightSmsId = 0;
      }
      completedNotificationJobs.push_back(result);
      notificationWorkerBusy = false;
      notificationWorkerSmsId = 0;
      xSemaphoreGive(notificationQueueMutex);
    }
    watchdogManager.feedWatchdog();
  }
}

static bool finalizeNotificationResult(const NotificationResult& result) {
  if (result.canceled) return true;
  if (result.job.kind == NotificationKind::Test) {
    latestNotificationTest = {result.job.testId, true, result.enabledMask, result.successMask};
    return true;
  }
  if (result.job.smsId == 0) {
    if (!result.success && result.job.systemAttempts < 3) {
      NotificationJob retry = result.job;
      retry.systemAttempts++;
      retry.delayed = true;
      retry.notBefore = millisDeadlineAfter(millis(), 60000UL * retry.systemAttempts);
      if (!enqueueNotificationJob(retry)) return false;
    } else if (result.success) {
      if (result.job.kind == NotificationKind::DailyReport &&
          !statisticsManager.markDailyReportSent(result.job.reportDate)) return false;
      if (result.job.kind == NotificationKind::WeeklyReport &&
          !statisticsManager.markWeeklyReportSent(result.job.reportDate)) return false;
        if (result.job.kind == NotificationKind::RoamingAlert) networkManager.noteRoamingAlertDelivered();
    }
  }
  if (result.job.smsId > 0 && smsStorage.getSMSById(result.job.smsId).id == 0) return true;
  if (result.job.retryAttempt > 0) {
    if (!retryManager.handleRetryResult(result.job.smsId, result.job.sender, result.job.content, result.success)) return false;
  } else if (result.success) {
    if (result.job.smsId > 0) {
      const char* status = result.job.manual ? SMSStatus::MANUAL_FORWARD_SUCCESS : SMSStatus::FORWARD_SUCCESS;
      if (!smsStorage.updateSMSStatus(result.job.smsId, status, getTimestampMsString(), "", -1)) return false;
      retryManager.cancelRetry(result.job.smsId);
      statisticsManager.incrementSMSForwarded();
    }
  } else if (result.job.smsId > 0) {
    if (!smsStorage.updateSMSStatus(result.job.smsId, SMSStatus::RETRY_SCHEDULED, getTimestampMsString(), "push_all_failed", -1)) return false;
    retryManager.scheduleRetry(result.job.smsId, result.job.sender, result.job.content);
  } else if (result.job.systemAttempts >= 3) {
    logManager.addLog(LOG_WARN, "PUSH", "System notification retries exhausted");
  }
  if (result.success) {
    statisticsManager.incrementPushSuccess();
  } else {
    statisticsManager.incrementPushFailed();
  }
  return true;
}
}

void NotificationManager::init() {
  ensureWorkerReady();
}

bool NotificationManager::isSMSActive(int smsId) {
  if (smsId <= 0 || !notificationQueueMutex) return false;
  if (xSemaphoreTake(notificationQueueMutex, portMAX_DELAY) != pdTRUE) return true;
  bool active = notificationWorkerBusy && notificationWorkerSmsId == smsId;
  for (const auto& job : pendingNotificationJobs) active = active || job.smsId == smsId;
  for (const auto& result : completedNotificationJobs) active = active || result.job.smsId == smsId;
  xSemaphoreGive(notificationQueueMutex);
  return active;
}

bool NotificationManager::startTest(const String& message, uint32_t& jobId) {
  if (latestNotificationTest.id != 0 && !latestNotificationTest.complete) return false;
  uint32_t nextId = latestNotificationTest.id + 1;
  if (nextId == 0) nextId = 1;
  latestNotificationTest = {nextId, false, 0, 0};
  if (!forwardSMS(i18nGet("web_test_title"), message, 0, 0, false, NotificationKind::Test)) {
    latestNotificationTest.complete = true;
    return false;
  }
  jobId = nextId;
  return true;
}

bool NotificationManager::getTestResult(uint32_t jobId, NotificationTestResult& result) {
  if (jobId == 0 || jobId != latestNotificationTest.id) return false;
  result = latestNotificationTest;
  return true;
}

bool NotificationManager::hasPendingWork() {
  if (!notificationQueueMutex) return false;
  if (xSemaphoreTake(notificationQueueMutex, portMAX_DELAY) != pdTRUE) return true;
  const bool pending = notificationWorkerBusy || reservedRetrySlots != 0 ||
                       !pendingNotificationJobs.empty() || !completedNotificationJobs.empty();
  xSemaphoreGive(notificationQueueMutex);
  return pending;
}

void NotificationManager::cancelSMS(int smsId) {
  if (smsId <= 0 || !notificationQueueMutex) return;
  if (xSemaphoreTake(notificationQueueMutex, pdMS_TO_TICKS(100)) != pdTRUE) return;

  for (auto it = pendingNotificationJobs.begin(); it != pendingNotificationJobs.end();) {
    if (it->smsId == smsId) {
      it = pendingNotificationJobs.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = completedNotificationJobs.begin(); it != completedNotificationJobs.end();) {
    if (it->job.smsId == smsId) {
      it = completedNotificationJobs.erase(it);
    } else {
      ++it;
    }
  }
  if (notificationWorkerBusy && notificationWorkerSmsId == smsId) {
    canceledInFlightSmsId = smsId;
  }
  xSemaphoreGive(notificationQueueMutex);
}

void NotificationManager::cancelAllSMS() {
  if (!notificationQueueMutex) return;
  if (xSemaphoreTake(notificationQueueMutex, pdMS_TO_TICKS(100)) != pdTRUE) return;

  for (auto it = pendingNotificationJobs.begin(); it != pendingNotificationJobs.end();) {
    if (it->smsId > 0) {
      it = pendingNotificationJobs.erase(it);
    } else {
      ++it;
    }
  }
  for (auto it = completedNotificationJobs.begin(); it != completedNotificationJobs.end();) {
    if (it->job.smsId > 0) {
      it = completedNotificationJobs.erase(it);
    } else {
      ++it;
    }
  }
  if (notificationWorkerBusy && notificationWorkerSmsId > 0) {
    canceledInFlightSmsId = notificationWorkerSmsId;
  }
  xSemaphoreGive(notificationQueueMutex);
}

bool NotificationManager::ensureWorkerReady() {
  if (notificationWorkerStarted) return true;

  if (!notificationQueueMutex) {
    notificationQueueMutex = xSemaphoreCreateMutex();
  }
  if (!notificationQueueSignal) {
    notificationQueueSignal = xSemaphoreCreateBinary();
  }
  if (!notificationQueueMutex || !notificationQueueSignal) {
    return false;
  }

  BaseType_t created = xTaskCreatePinnedToCore(
    notificationWorkerTask,
    "notify_worker",
    12288,
    nullptr,
    1,
    &notificationWorkerTaskHandle,
    1
  );

  notificationWorkerStarted = (created == pdPASS);
  return notificationWorkerStarted;
}

void NotificationManager::processQueue() {
  if (!ensureWorkerReady()) return;

  std::deque<NotificationResult> completed;
  bool hasActiveWork = false;
  if (notificationQueueMutex && xSemaphoreTake(notificationQueueMutex, pdMS_TO_TICKS(20)) == pdTRUE) {
    completed.swap(completedNotificationJobs);
    hasActiveWork = notificationWorkerBusy || !pendingNotificationJobs.empty();
    xSemaphoreGive(notificationQueueMutex);
  }

  for (auto& result : completed) {
    if ((result.persistenceDeferred && !millisDeadlineReached(millis(), result.finalizeAfter)) ||
        !finalizeNotificationResult(result)) {
      if (!result.persistenceDeferred || millisDeadlineReached(millis(), result.finalizeAfter)) {
        result.persistenceDeferred = true;
        result.finalizeAfter = millisDeadlineAfter(millis(), 5000UL);
      }
      xSemaphoreTake(notificationQueueMutex, portMAX_DELAY);
      completedNotificationJobs.push_back(result);
      xSemaphoreGive(notificationQueueMutex);
    }
  }

  if (hasActiveWork) {
    setLedOverlay("working", 1500UL);
  }
}

bool NotificationManager::sendToBark(const String& title, const String& content, const NotificationSettings& config) {
  if (!config.bark.enabled || config.bark.key.isEmpty()) return false;
  
  String url = config.bark.url + "/" + config.bark.key + "/" + urlEncode(title) + "/" + urlEncode(content);
  String redactedUrl = redactUrlForLog(url);
  String contentSummary = summarizeContentForLog(content);
  LOGI("BARK", "notify_url", redactedUrl.c_str());
  LOGI("BARK", "notify_content", contentSummary.c_str());
  
  bool success = sendHTTPRequest(url, "", "application/x-www-form-urlencoded", NotificationProvider::Bark, config);
  if (success) {
    LOGI("BARK", "notify_send_success");
  } else {
    LOGE("BARK", "notify_send_fail");
  }
  return success;
}

bool NotificationManager::sendToServerChan(const String& title, const String& content, const NotificationSettings& config) {
  if (!config.serverChan.enabled || config.serverChan.key.isEmpty()) return false;
  
  String url = config.serverChan.url + "/" + config.serverChan.key + ".send";
  String payload = "title=" + urlEncode(title) + "&desp=" + urlEncode(content);
  String redactedUrl = redactUrlForLog(url);
  String contentSummary = summarizeContentForLog(content);
  LOGI("SERVERCHAN", "notify_url", redactedUrl.c_str());
  LOGI("SERVERCHAN", "notify_content", contentSummary.c_str());
  
  bool success = sendHTTPRequest(url, payload, "application/x-www-form-urlencoded", NotificationProvider::ServerChan, config);
  if (success) {
    LOGI("SERVERCHAN", "notify_send_success");
  } else {
    LOGE("SERVERCHAN", "notify_send_fail");
  }
  return success;
}

bool NotificationManager::sendToTelegram(const String& title, const String& content, const NotificationSettings& config) {
  if (!config.telegram.enabled || config.telegram.token.isEmpty() || config.telegram.chatId.isEmpty()) return false;
  
  String url = normalizedBaseUrl(config.telegram.url, "https://api.telegram.org") + "/bot" + config.telegram.token + "/sendMessage";
  String message = title + "\n" + content;
  String payload = "chat_id=" + urlEncode(config.telegram.chatId) + "&text=" + urlEncode(message);
  return sendHTTPRequest(url, payload, "application/x-www-form-urlencoded", NotificationProvider::Telegram, config);
}

bool NotificationManager::sendToDingTalk(const String& title, const String& content, const NotificationSettings& config) {
  if (!config.dingtalk.enabled || config.dingtalk.webhook.isEmpty()) return false;
  
  String payload = createJsonPayload(title, content, NotificationProvider::DingTalk);
  return !payload.isEmpty() && sendHTTPRequest(config.dingtalk.webhook, payload, "application/json", NotificationProvider::DingTalk, config);
}

bool NotificationManager::sendToFeishu(const String& title, const String& content, const NotificationSettings& config) {
  if (!config.feishu.enabled || config.feishu.webhook.isEmpty()) return false;
  
  String payload = createJsonPayload(title, content);
  return !payload.isEmpty() && sendHTTPRequest(config.feishu.webhook, payload, "application/json", NotificationProvider::Feishu, config);
}

bool NotificationManager::sendToCustom(const String& title, const String& content, const NotificationSettings& config) {
  if (!config.custom.enabled || config.custom.url.isEmpty()) return false;
  
  String payload = "title=" + urlEncode(title) + "&content=" + urlEncode(content);
  if (!config.custom.key.isEmpty()) {
    payload += "&key=" + urlEncode(config.custom.key);
  }
  return sendHTTPRequest(config.custom.url, payload, "application/x-www-form-urlencoded", NotificationProvider::Custom, config);
}

bool NotificationManager::forwardSMS(const String& sender, const String& content, unsigned retryAttempt, int smsId, bool manual,
                                     NotificationKind kind, int32_t reportDate) {
  return submitForward(sender, content, retryAttempt, smsId, manual, kind, reportDate) == ForwardAdmission::Queued;
}

ForwardAdmission NotificationManager::submitForward(const String& sender, const String& content, unsigned retryAttempt, int smsId, bool manual,
                                                     NotificationKind kind, int32_t reportDate) {
  sleepManager.updateActivity();
  if (smsId > 0 && isSMSActive(smsId)) return ForwardAdmission::Rejected;
  if (manual) {
    // A new manual attempt starts a new retry budget, including after a reboot.
    if (!smsStorage.updateSMSStatus(smsId, SMSStatus::PENDING_FORWARD, getTimestampMsString(), "", 0))
      return ForwardAdmission::StorageError;
    retryManager.cancelRetry(smsId);
  }
  if (smsId == 0 && kind == NotificationKind::Sms) kind = NotificationKind::System;
  if (kind != NotificationKind::Sms && kind != NotificationKind::System && kind != NotificationKind::Test &&
      isSystemNotificationActive(kind, reportDate)) return ForwardAdmission::Queued;
  const bool ready = ensureWorkerReady();

  if (ready) {
    NotificationJob job;
    job.sender = sender;
    job.content = content;
    job.title = i18nFormat("sms_forward_title", sender.c_str());
    job.settings = std::make_shared<const NotificationSettings>(config);
    job.retryAttempt = retryAttempt;
    job.smsId = smsId;
    job.manual = manual;
    job.kind = kind;
    job.reportDate = reportDate;
    if (kind == NotificationKind::Test) job.testId = latestNotificationTest.id;

    if (enqueueNotificationJob(job)) {
      setLedOverlay("working", 1500UL);
      return ForwardAdmission::Queued;
    }
  }

  if (!retryAttempt && smsId > 0) {
    // If this second commit fails, the already durable pending_forward also restores on boot.
    smsStorage.updateSMSStatus(smsId, SMSStatus::RETRY_SCHEDULED, getTimestampMsString(), ready ? "queue_full" : "worker_offline", -1);
    retryManager.scheduleRetry(smsId, sender, content);
    return ForwardAdmission::Deferred;
  } else if (!retryAttempt) {
    LOGW("PUSH", "notify_queue_full_drop");
  }

  return ForwardAdmission::Rejected;
}

static const char* notificationProviderName(NotificationProvider provider) {
  switch (provider) {
    case NotificationProvider::Bark: return "bark";
    case NotificationProvider::ServerChan: return "serverchan";
    case NotificationProvider::Telegram: return "telegram";
    case NotificationProvider::DingTalk: return "dingtalk";
    case NotificationProvider::Feishu: return "feishu";
    case NotificationProvider::Custom: return "custom";
  }
  return "unknown";
}

static void appendNotificationProviderStatus(String& details, JsonVariantConst body) {
  // Only schema status fields, never provider messages or other response content.
  for (const char* field : {"code", "errno", "ok", "error_code", "errcode", "StatusCode"}) {
    JsonVariantConst value = body[field];
    if (value.isNull()) continue;
    details += " ";
    details += field;
    details += "=";
    if (value.is<bool>()) details += value.as<bool>() ? "true" : "false";
    else if (value.is<int>()) details += String(value.as<int>());
    else if (value.is<const char*>() && strcmp(value.as<const char*>(), "0") == 0) details += "0";
    else details += "non_numeric";
  }
}

bool NotificationManager::sendHTTPRequest(const String& url, const String& payload, const String& contentType, NotificationProvider provider, const NotificationSettings& config) {
  const uint32_t startedAt = millis();
  HttpEndpoint endpoint;
  int httpCode = 0;
  auto logFailure = [&](const char* reason, const char* phase, const String& extra = String()) {
    const char* providerName = notificationProviderName(provider);
    String details = String("provider=") + providerName + " phase=" + phase +
                     " transport=" + (endpoint.tls ? "https" : "http") +
                     " elapsed_ms=" + String(static_cast<uint32_t>(millis() - startedAt));
    LOGE("HTTP", "http_error", String(httpCode).c_str(), reason, details.c_str());
    String diagnostic = extra;
    if (httpCode < 0 && httpCode != HTTPC_ERROR_CONNECTION_REFUSED) {
      diagnostic += " http_error=" + HTTPClient::errorToString(httpCode);
    }
    // Web logs cap each message at 200 bytes, including the translated prefix.
    for (size_t offset = 0; offset < diagnostic.length();) {
      if (diagnostic.charAt(offset) == ' ') {
        ++offset;
        continue;
      }
      size_t end = std::min(offset + 160, static_cast<size_t>(diagnostic.length()));
      if (end < diagnostic.length()) {
        const size_t limit = end;
        while (end > offset && diagnostic.charAt(end) != ' ') --end;
        if (end == offset) end = limit;
      }
      LOGE("HTTP", "http_error_detail", providerName, diagnostic.substring(offset, end).c_str());
      offset = end;
    }
  };
  if (!parseHttpEndpoint(url.c_str(), endpoint)) {
    logFailure("invalid_url", "setup");
    return false;
  }
  auto feed = []() { watchdogManager.feedWatchdog(); };
  BoundedHttpClient<NetworkClient> plainClient(feed);
  const uint32_t tlsBudgetMs = tlsRequestTimeoutMs(config.tls.handshakeTimeoutSeconds);
  BoundedHttpClient<WiFiClientSecure> secureClient(feed, tlsBudgetMs);
  HTTPClient http;
  const char* tlsSetupFailure = nullptr;
  if (endpoint.tls && !configureTlsClient(secureClient, endpoint.host.c_str(), config, &tlsSetupFailure)) {
    logFailure(tlsSetupFailure, "tls_setup");
    return false;
  }
  bool started = endpoint.tls ? http.begin(secureClient, url) : http.begin(plainClient, url);
  if (!started) {
    logFailure("http_begin_failed", "setup");
    return false;
  }
  http.addHeader("Content-Type", contentType);
  http.setConnectTimeout(kHttpConnectTimeoutMs);
  http.setTimeout(kHttpReadTimeoutMs);
  http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
  
  feed();
  if (payload.isEmpty()) {
    httpCode = http.GET();
  } else {
    httpCode = http.POST(payload);
  }
  feed();
  
  // The core maps DNS, TCP and TLS connect failures to HTTP -1. A negative
  // lastError provides TLS detail; -1 itself is still generic (also handshake timeout).
  char tlsError[160] = {};
  int tlsCode = endpoint.tls ? secureClient.lastError(tlsError, sizeof(tlsError)) : 0;
  String transportDetails;
  if (tlsCode < 0) {
    transportDetails = " tls_code=" + String(tlsCode) + " tls_error=" +
                       (tlsCode == -1 ? "connect_or_handshake_failed" : tlsError);
  }
  auto limitFailure = [&]() -> const char* {
    if (plainClient.deadlineExceeded() || secureClient.deadlineExceeded()) return "request_deadline_exceeded";
    if (plainClient.receiveLimitExceeded() || secureClient.receiveLimitExceeded()) return "response_receive_limit";
    return nullptr;
  };
  auto readDetails = [&]() {
    String details = " received_bytes=" + String(endpoint.tls ? secureClient.receivedBytes() : plainClient.receivedBytes());
    if (plainClient.readTimedOut() || secureClient.readTimedOut()) details += " read_idle_timeout=1";
    return details;
  };
  if (httpCode <= 0) {
    const char* reason = "transport_failed";
    const char* phase = "request";
    if (httpCode == HTTPC_ERROR_CONNECTION_REFUSED) {
      reason = tlsCode < -1 ? "tls_connect_failed" : "connect_failed";
      phase = "connect";
      transportDetails += " connect_timeout_ms=" + String(kHttpConnectTimeoutMs);
      if (endpoint.tls) {
        transportDetails += " handshake_timeout_ms=" + String(config.tls.handshakeTimeoutSeconds * 1000UL) +
                            " request_timeout_ms=" + String(tlsBudgetMs);
      }
    } else if (httpCode == HTTPC_ERROR_SEND_HEADER_FAILED || httpCode == HTTPC_ERROR_SEND_PAYLOAD_FAILED) {
      reason = "request_write_failed";
    } else if (httpCode == HTTPC_ERROR_READ_TIMEOUT) {
      reason = "response_header_timeout";
      phase = "response_headers";
    } else if (httpCode == HTTPC_ERROR_CONNECTION_LOST || httpCode == HTTPC_ERROR_NO_HTTP_SERVER) {
      reason = "response_header_failed";
      phase = "response_headers";
    }
    if (const char* limit = limitFailure()) reason = limit;
    logFailure(reason, phase, transportDetails + readDetails());
    http.end();
    return false;
  }

  const int declaredSize = http.getSize();
  BoundedHttpResponse response;
  const bool readAttempted = declaredSize <= 4096;
  const int readCode = readAttempted ? http.writeToStream(&response) : 0;
  String responseDetails = transportDetails + readDetails() +
                           " declared_bytes=" + String(declaredSize) + " body_bytes=" + String(response.body().size());
  if (readAttempted) {
    responseDetails += " read_code=" + String(readCode);
    if (readCode < 0) responseDetails += " read_error=" + HTTPClient::errorToString(readCode);
  } else {
    responseDetails += " read=not_attempted";
  }
  const char* responseFailure = nullptr;
  if (!readAttempted || !response.complete()) responseFailure = "response_body_too_large";
  else if (const char* limit = limitFailure()) responseFailure = limit;
  else if (readCode < 0) {
    responseFailure = readCode == HTTPC_ERROR_READ_TIMEOUT || plainClient.readTimedOut() || secureClient.readTimedOut()
                        ? "response_read_timeout" : "response_read_failed";
  } else if (http.getSize() >= 0 && response.body().size() != static_cast<size_t>(http.getSize())) {
    responseFailure = "response_incomplete";
  }
  if (responseFailure) {
    logFailure(responseFailure, "response_body", responseDetails);
    http.end();
    return false;
  }
  DynamicJsonDocument document(4096);
  DeserializationError error = deserializeJson(document, response.body());
  bool success = (provider == NotificationProvider::Custom || !error) &&
                 notificationResponseSucceeded(provider, httpCode, document.as<JsonVariantConst>());
  if (!success) {
    const bool rejected = httpCode < 200 || httpCode >= 300;
    const char* reason = rejected ? "http_rejected" : (error ? "invalid_json" : "provider_rejected");
    if (error) responseDetails += " json_error=" + String(error.c_str());
    else appendNotificationProviderStatus(responseDetails, document.as<JsonVariantConst>());
    logFailure(reason, "response_status", responseDetails);
  }
  http.end();
  
  return success;
}

String NotificationManager::urlEncode(const String& str) {
  String encoded = "";
  for (int i = 0; i < str.length(); i++) {
    unsigned char uc = static_cast<unsigned char>(str.charAt(i));
    
    if (isalnum(uc) || uc == '-' || uc == '_' || uc == '.' || uc == '~') {
      encoded += static_cast<char>(uc);
    } else {
      encoded += "%";
      if (uc < 16) encoded += "0";
      String hex = String(uc, HEX);
      hex.toUpperCase();
      encoded += hex;
    }
  }
  return encoded;
}

String NotificationManager::createJsonPayload(const String& title, const String& content, NotificationProvider provider) {
  DynamicJsonDocument doc(1024 + title.length() + content.length() * 2);
  populateTextNotificationPayload(doc, provider, title, content);
  if (doc.overflowed()) return "";
  String payload;
  serializeJson(doc, payload);
  return payload;
}
