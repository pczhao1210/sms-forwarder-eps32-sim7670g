#include "spiffs_stat.h"
#include <iostream>
#define LOG_MANAGER_H
#define LOGI(...) ((void)0)
#define LOGW(...) ((void)0)
#define LOGE(...) ((void)0)
static uint64_t elapsedMs = 0;
uint32_t millis() { return static_cast<uint32_t>(elapsedMs); }
int64_t esp_timer_get_time() { return elapsedMs * 1000; }
String getTimestampMsString() { return "after-boot"; }
#include "../sms_forwarder_esp32s3_sim7670g/src/statistics_manager.cpp"

static void put(const char* path, const std::string& data) {
  SPIFFS.files[path] = std::make_shared<std::string>(data);
}

int main() {
  const std::string original = R"({"totalSMSReceived":42,"totalPushSuccess":3000000000,"uptime":100,"lastSender":"old","lastSMSTime":"before-boot","lastDailyReportDate":20261201,"lastWeeklyReportDate":20261130})";
  for (int fault = 0; fault < 3; ++fault) {
    SPIFFS.files.clear();
    put(STATS_FILE_PATH, original);
    put(STATS_BACKUP_FILE_PATH, R"({"totalSMSReceived":10})");
    const auto files = SPIFFS.files;
    if (fault == 0) failSpiffsStat = true;
    if (fault == 1) FakeFS::failOpen = true;
    if (fault == 2) { FakeFS::readFailureFile = files.at(STATS_FILE_PATH).get(); FakeFS::readRemaining = 20; }
    elapsedMs = UINT32_MAX - 1000;
    statisticsManager.loadStatistics();
    statisticsManager.incrementSMSReceived();
    statisticsManager.incrementPushSuccess();
    statisticsManager.updateLastSMS("new");
    elapsedMs += 30000;
    statisticsManager.processPersistence();
    assert(!statisticsManager.isReady() && !statisticsManager.saveStatistics() && !statisticsManager.resetStatistics());
    assert(!statisticsManager.markDailyReportSent(20261202) && !statisticsManager.markWeeklyReportSent(20261207));
    assert(SPIFFS.files == files);
    failSpiffsStat = FakeFS::failOpen = false;
    FakeFS::readFailureFile = nullptr;
    elapsedMs += 29999;
    statisticsManager.processPersistence();
    assert(!statisticsManager.isReady() && SPIFFS.files == files);
    ++elapsedMs;
    FakeFS::writeRemaining = 0; // recovering the baseline succeeds, first flush fails
    statisticsManager.processPersistence();
    assert(statisticsManager.isReady() && SPIFFS.files == files);
    auto stats = statisticsManager.getStatistics();
    assert(stats.totalSMSReceived == 43 && stats.totalPushSuccess == 3000000001U && stats.uptime == 160);
    assert(stats.lastSender == "new" && stats.lastSMSTime == "after-boot");
    assert(statisticsManager.wasDailyReportSent(20261201) && statisticsManager.wasWeeklyReportSent(20261130));
    FakeFS::writeRemaining = SIZE_MAX;
    elapsedMs += 30000;
    statisticsManager.processPersistence();
    assert(*SPIFFS.files.at(STATS_BACKUP_FILE_PATH) == original);
    statisticsManager.loadStatistics(); // reboot after successful retry: no double merge
    stats = statisticsManager.getStatistics();
    assert(stats.totalSMSReceived == 43 && stats.totalPushSuccess == 3000000001U && stats.uptime == 190);
    assert(stats.lastSender == "new" && stats.lastWeeklyReportDate == 20261130);
  }
  for (const char* path : {STATS_BACKUP_FILE_PATH, STATS_TMP_FILE_PATH, STATS_CORRUPT_FILE_PATH}) {
    SPIFFS.files.clear();
    put(STATS_FILE_PATH, R"({"totalSMSReceived":"oops"})");
    put(path, original);
    FakeFS::failRenameTo = STATS_FILE_PATH;
    statisticsManager.loadStatistics();
    assert(!statisticsManager.isReady() && *SPIFFS.files.at(path) == original);
    FakeFS::failRenameTo.clear();
    elapsedMs += 30000;
    statisticsManager.processPersistence();
    assert(statisticsManager.isReady() && *SPIFFS.files.at(STATS_FILE_PATH) == original);
    assert(statisticsManager.getStatistics().lastSender == "old");
  }
  SPIFFS.files.clear();
  put(STATS_FILE_PATH, "{\"lastSender\":\"" + std::string(4096, 'a') + "\",\"totalSMSReceived\":42}");
  put(STATS_BACKUP_FILE_PATH, original);
  const auto oversized = SPIFFS.files;
  statisticsManager.loadStatistics();
  assert(!statisticsManager.isReady() && SPIFFS.files == oversized); // parser OOM isn't corruption
  SPIFFS.files.clear();
  put(STATS_CORRUPT_FILE_PATH, "broken");
  statisticsManager.loadStatistics();
  for (int i = 0; i < 3; i++) { elapsedMs += 3600000; statisticsManager.processPersistence(); }
  assert(!statisticsManager.isReady() && !SPIFFS.exists(STATS_FILE_PATH));
  put(STATS_CORRUPT_FILE_PATH, original);
  elapsedMs += 3600000; statisticsManager.processPersistence();
  assert(!statisticsManager.isReady()); // retries capped; reboot after repair
  SPIFFS.files.clear();
  statisticsManager.loadStatistics();
  assert(statisticsManager.isReady() && !statisticsManager.wasDailyReportSent(20261202));
  statisticsManager.incrementSMSReceived(); elapsedMs += 30000; statisticsManager.processPersistence();
  statisticsManager.loadStatistics(); assert(statisticsManager.getStatistics().totalSMSReceived == 1);
  for (bool weekly : {false, true}) {
    auto sent = weekly ? StatisticsManager::wasWeeklyReportSent : StatisticsManager::wasDailyReportSent;
    auto mark = weekly ? StatisticsManager::markWeeklyReportSent : StatisticsManager::markDailyReportSent;
    FakeFS::failOpen = true;
    assert(!mark(20261123) && !sent(20261123));
    FakeFS::failOpen = false;
    assert(mark(20261123) && sent(20261116) && !sent(20261130));
    FakeFS::failOpen = true; // an older or equal marker needs no additional save
    assert(mark(20261123) && mark(20261116)); FakeFS::failOpen = false;
    assert(statisticsManager.resetStatistics());
    statisticsManager.loadStatistics(); assert(sent(20261123));
  }
  std::cout << "Statistics recovery, bounded retries, delta merge, uptime and report markers passed.\n";
}
