#include "statistics_manager.h"
#include "log_manager.h"
#include "millis_utils.h"
#include "time_manager.h"
#include "verified_json.h"
#include <SPIFFS.h>
#include <esp_timer.h>
#include <utility>

StatisticsManager statisticsManager;
Statistics StatisticsManager::stats{};

static const char* STATS_FILE_PATH = "/statistics.json";
static const char* STATS_TMP_FILE_PATH = "/statistics.tmp";
static const char* STATS_BACKUP_FILE_PATH = "/statistics.bak";
static const char* STATS_CORRUPT_FILE_PATH = "/statistics.corrupt";
static const unsigned long STATS_DIRTY_FLUSH_INTERVAL_MS = 30000UL;
static const unsigned long STATS_UPTIME_CHECKPOINT_INTERVAL_MS = 60UL * 60UL * 1000UL;
static uint64_t persistedUptimeSeconds = 0;
static int64_t bootUptimeStartMicros = 0;
static bool statisticsDirty = false;
static bool baselineKnown = false;
static bool lastSmsUpdated = false;
static unsigned recoveryAttemptsLeft = 0;
static constexpr unsigned kRecoveryRetries = 3;
static unsigned long lastStatisticsSaveMs = 0;

static void refreshUptime(Statistics& stats) {
  int64_t nowMicros = esp_timer_get_time();
  uint64_t elapsedSeconds = nowMicros > bootUptimeStartMicros
                                ? static_cast<uint64_t>(nowMicros - bootUptimeStartMicros) / 1000000ULL
                                : 0;
  uint64_t totalSeconds = persistedUptimeSeconds + elapsedSeconds;
  stats.uptime = totalSeconds > 0xFFFFFFFFULL ? 0xFFFFFFFFUL : static_cast<uint32_t>(totalSeconds);
}

static void markStatisticsDirty() {
  statisticsDirty = true;
}

static void populateStatsDocument(JsonDocument& doc, const Statistics& stats) {
  doc["totalSMSReceived"] = stats.totalSMSReceived;
  doc["totalSMSForwarded"] = stats.totalSMSForwarded;
  doc["totalSMSFiltered"] = stats.totalSMSFiltered;
  doc["totalPushSuccess"] = stats.totalPushSuccess;
  doc["totalPushFailed"] = stats.totalPushFailed;
  doc["totalRetries"] = stats.totalRetries;
  doc["uptime"] = stats.uptime;
  doc["lastDailyReportDate"] = stats.lastDailyReportDate;
  doc["lastWeeklyReportDate"] = stats.lastWeeklyReportDate;
  doc["lastSMSTime"] = stats.lastSMSTime;
  doc["lastSender"] = stats.lastSender;
}

static bool validStatsDocument(const DynamicJsonDocument& doc) {
  // The received counter predates report markers; older optional fields default to zero.
  if (!doc["totalSMSReceived"].is<uint32_t>()) return false;
  for (const char* key : {"totalSMSForwarded", "totalSMSFiltered", "totalPushSuccess", "totalPushFailed", "totalRetries", "uptime"}) {
    if (doc.containsKey(key) && !doc[key].is<uint32_t>()) return false;
  }
  for (const char* key : {"lastDailyReportDate", "lastWeeklyReportDate"}) {
    if (doc.containsKey(key) && (!doc[key].is<int32_t>() || doc[key].as<int32_t>() < 0)) return false;
  }
  for (const char* key : {"lastSMSTime", "lastSender"}) {
    if (doc.containsKey(key) && !doc[key].is<const char*>()) return false;
  }
  return true;
}

void StatisticsManager::incrementSMSReceived() {
  stats.totalSMSReceived++;
  markStatisticsDirty();
}

void StatisticsManager::incrementSMSForwarded() {
  stats.totalSMSForwarded++;
  markStatisticsDirty();
}

void StatisticsManager::incrementSMSFiltered() {
  stats.totalSMSFiltered++;
  markStatisticsDirty();
}

void StatisticsManager::incrementPushSuccess() {
  stats.totalPushSuccess++;
  markStatisticsDirty();
}

void StatisticsManager::incrementPushFailed() {
  stats.totalPushFailed++;
  markStatisticsDirty();
}

void StatisticsManager::incrementRetries() {
  stats.totalRetries++;
  markStatisticsDirty();
}

void StatisticsManager::updateLastSMS(const String& sender) {
  lastSmsUpdated = true;
  stats.lastSender = sender;
  stats.lastSMSTime = getTimestampMsString();
  markStatisticsDirty();
}

Statistics StatisticsManager::getStatistics() {
  refreshUptime(stats);
  return stats;
}

bool StatisticsManager::isReady() { return baselineKnown; }

bool StatisticsManager::wasDailyReportSent(int32_t dateKey) {
  return dateKey > 0 && dateKey <= stats.lastDailyReportDate;
}

bool StatisticsManager::wasWeeklyReportSent(int32_t dateKey) {
  return dateKey > 0 && dateKey <= stats.lastWeeklyReportDate;
}

bool StatisticsManager::markDailyReportSent(int32_t dateKey) {
  return markReportSent(stats.lastDailyReportDate, dateKey);
}

bool StatisticsManager::markWeeklyReportSent(int32_t dateKey) {
  return markReportSent(stats.lastWeeklyReportDate, dateKey);
}

bool StatisticsManager::markReportSent(int32_t& marker, int32_t dateKey) {
  if (!isReady() || dateKey <= 0) return false;
  if (dateKey <= marker) return true;
  int32_t previous = marker;
  marker = dateKey;
  statisticsDirty = true;
  if (saveStatistics()) return true;
  marker = previous;
  return false;
}

bool StatisticsManager::resetStatistics() {
  if (!isReady()) return false;
  Statistics previous = stats;
  uint64_t previousUptime = persistedUptimeSeconds;
  int64_t previousStart = bootUptimeStartMicros;
  int32_t lastDailyReportDate = stats.lastDailyReportDate;
  int32_t lastWeeklyReportDate = stats.lastWeeklyReportDate;
  stats = {};
  stats.lastDailyReportDate = lastDailyReportDate;
  stats.lastWeeklyReportDate = lastWeeklyReportDate;
  persistedUptimeSeconds = 0;
  bootUptimeStartMicros = esp_timer_get_time();
  statisticsDirty = true;
  if (!saveStatistics()) {
    stats = previous;
    persistedUptimeSeconds = previousUptime;
    bootUptimeStartMicros = previousStart;
    return false;
  }
  LOGI("STATS", "stats_reset");
  return true;
}

bool StatisticsManager::saveStatistics() {
  if (!isReady()) return false;
  refreshUptime(stats);
  DynamicJsonDocument doc(2048);
  populateStatsDocument(doc, stats);
  lastStatisticsSaveMs = millis();
  if (doc.overflowed()) return false;

  SPIFFS.remove(STATS_TMP_FILE_PATH);
  File file = SPIFFS.open(STATS_TMP_FILE_PATH, "w");
  if (!file) {
    statisticsDirty = true;
    LOGE("STATS", "stats_save_fail", "open");
    return false;
  }

  VerifiedFileWriter writer(file);
  size_t bytesWritten = serializeJson(doc, writer);
  bool complete = writer.finish(STATS_TMP_FILE_PATH);
  if (!complete || bytesWritten != measureJson(doc) ||
      readJsonFile(STATS_TMP_FILE_PATH, doc, validStatsDocument) != JsonFileState::Valid) {
    SPIFFS.remove(STATS_TMP_FILE_PATH);
    LOGE("STATS", "stats_save_fail", "write");
    statisticsDirty = true;
    return false;
  }

  JsonFileState primary = readJsonFile(STATS_FILE_PATH, doc, validStatsDocument);
  if (primary != JsonFileState::Valid && primary != JsonFileState::Missing) {
    SPIFFS.remove(STATS_TMP_FILE_PATH);
    LOGE("STATS", "stats_save_fail", "primary");
    return false;
  }
  bool hadExisting = primary == JsonFileState::Valid;
  if (hadExisting) SPIFFS.remove(STATS_BACKUP_FILE_PATH);
  if (hadExisting && !SPIFFS.rename(STATS_FILE_PATH, STATS_BACKUP_FILE_PATH)) {
    SPIFFS.remove(STATS_TMP_FILE_PATH);
    LOGE("STATS", "stats_save_fail", "backup");
    statisticsDirty = true;
    return false;
  }

  if (!SPIFFS.rename(STATS_TMP_FILE_PATH, STATS_FILE_PATH)) {
    if (hadExisting) {
      SPIFFS.rename(STATS_BACKUP_FILE_PATH, STATS_FILE_PATH);
    }
    SPIFFS.remove(STATS_TMP_FILE_PATH);
    LOGE("STATS", "stats_save_fail", "rename");
    statisticsDirty = true;
    return false;
  }

  statisticsDirty = false;
  lastStatisticsSaveMs = millis();
  return true;
}

void StatisticsManager::processPersistence() {
  unsigned long now = millis();
  if (!isReady()) {
    if (!recoveryAttemptsLeft || !millisElapsed(now, lastStatisticsSaveMs, STATS_DIRTY_FLUSH_INTERVAL_MS)) return;
    --recoveryAttemptsLeft;
    lastStatisticsSaveMs = now;
    baselineKnown = recoverBaseline();
    if (isReady() && statisticsDirty) saveStatistics();
    return;
  }
  bool dirtyDue = statisticsDirty &&
                  millisElapsed(now, lastStatisticsSaveMs, STATS_DIRTY_FLUSH_INTERVAL_MS);
  bool checkpointDue = millisElapsed(now, lastStatisticsSaveMs, STATS_UPTIME_CHECKPOINT_INTERVAL_MS);
  if (dirtyDue || checkpointDue) {
    saveStatistics();
  }
}

void StatisticsManager::loadStatistics() {
  stats = {};
  persistedUptimeSeconds = 0;
  bootUptimeStartMicros = esp_timer_get_time();
  statisticsDirty = false;
  lastSmsUpdated = false;
  recoveryAttemptsLeft = kRecoveryRetries;
  lastStatisticsSaveMs = millis();
  baselineKnown = recoverBaseline();
}

bool StatisticsManager::recoverBaseline() {
  DynamicJsonDocument doc(2048);
  JsonFileState state = recoverJsonFile(STATS_FILE_PATH, STATS_BACKUP_FILE_PATH, STATS_TMP_FILE_PATH,
                                       STATS_CORRUPT_FILE_PATH, doc, validStatsDocument);
  if (state == JsonFileState::Missing) return true;
  if (state != JsonFileState::Valid) {
    LOGW("STATS", "stats_load_fail", state == JsonFileState::Invalid ? "invalid" : "unavailable");
    return false;
  }

  if (!lastSmsUpdated) {
    const char* timeValue = doc["lastSMSTime"] | "";
    const char* senderValue = doc["lastSender"] | "";
    String time(timeValue), sender(senderValue);
    if (time.length() != strlen(timeValue) || sender.length() != strlen(senderValue)) return false;
    stats.lastSMSTime = std::move(time);
    stats.lastSender = std::move(sender);
  }
  // Until this point stats contains only increments since boot. Merge exactly
  // once, before permitting any save/reset or scheduling deduplicated reports.
  stats.totalSMSReceived += doc["totalSMSReceived"].as<uint32_t>();
  stats.totalSMSForwarded += doc["totalSMSForwarded"].as<uint32_t>();
  stats.totalSMSFiltered += doc["totalSMSFiltered"].as<uint32_t>();
  stats.totalPushSuccess += doc["totalPushSuccess"].as<uint32_t>();
  stats.totalPushFailed += doc["totalPushFailed"].as<uint32_t>();
  stats.totalRetries += doc["totalRetries"].as<uint32_t>();
  persistedUptimeSeconds = doc["uptime"].as<uint32_t>();
  stats.lastDailyReportDate = doc["lastDailyReportDate"] | 0;
  stats.lastWeeklyReportDate = doc["lastWeeklyReportDate"] | 0;
  return true;
}
