/*
 * SMS转发器 - ESP32-S3 + SIM7670G
 * 基于微雪ESP32-S3-SIM7670G-4G模组
 */

#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>
#include <time.h>

#include "src/config_manager.h"
#include "src/bootstrap_credentials.h"
#include "src/sim7670g_manager.h"
#include "src/battery_manager.h"
#include "src/led_controller.h"
#include "src/wifi_manager.h"
#include "src/web_server.h"
#include "src/log_manager.h"

#include "src/notification_manager.h"

#include "src/retry_manager.h"
#include "src/sms_filter.h"
#include "src/memory_manager.h"
#include "src/sms_storage.h"
#include "src/network_manager.h"
#include "src/watchdog_manager.h"
#include "src/statistics_manager.h"
#include "src/time_manager.h"

extern WebServer server;


// SMS处理函数声明
bool sendDailyReport(int32_t reportDate);
bool sendWeeklyReport(int32_t reportDate);

static int32_t getReportDateKey(const struct tm& timeinfo) {
  return (timeinfo.tm_year + 1900) * 10000 +
         (timeinfo.tm_mon + 1) * 100 +
         timeinfo.tm_mday;
}

static void scheduleReports() {
  if (!statisticsManager.isReady() || !(config.reporting.dailyReportEnabled || config.reporting.weeklyReportEnabled)) return;
  struct tm local = {};
  if (!getConfiguredLocalTime(local) || local.tm_hour < config.reporting.reportHour) return;
  const int32_t date = getReportDateKey(local);
  if (config.reporting.dailyReportEnabled && !statisticsManager.wasDailyReportSent(date)) sendDailyReport(date);
  if (config.reporting.weeklyReportEnabled && local.tm_wday == 1 && !statisticsManager.wasWeeklyReportSent(date)) {
    sendWeeklyReport(date);
  }
}

static bool startupReady = false;

void setup() {
  Serial.begin(115200);
  delay(1000);
  
  Serial.println("SMS转发器启动中...");
  Serial.println("[INIT] 开始初始化各模块...");
  
  Serial.print("[INIT] 配置管理器: ");
  if (!initConfig()) return;
  Serial.println("✓ 完成");
  initLED();
  setStatusLED("init");
  sleepManager.configure(config.sleep.enabled, config.sleep.timeout, config.sleep.mode);
  sleepManager.updateActivity();
  
  Serial.print("[INIT] 电池管理器: ");
  bool batteryOk = initBatteryMonitor();
  Serial.println(batteryOk ? "✓ 完成" : "✗ 失败");
  
  Serial.print("[INIT] SMS存储: ");
  if (!smsStorage.init()) {
    Serial.println("短信存储不可用，保留文件；请检查存储并重启");
    return;
  }
  Serial.println("✓ 完成");
  
  Serial.print("[INIT] SIM7670G模组: ");
  initSIM7670G();
  Serial.println("✓ 完成");
  logManager.addLog(LOG_INFO, "SIM7670G", "SIM7670G初始化完成");
  
  Serial.print("[INIT] 网络管理器: ");
  networkManager.initNetwork();
  Serial.println("✓ 完成");
  
  Serial.print("[INIT] WiFi连接: ");
  setStatusLED("working");
  initWiFi();
  Serial.println("✓ 完成");

  Serial.print("[INIT] 时间同步: ");
  bool timeOk = initTimeSync();
  Serial.println(timeOk ? "✓ 完成" : "✗ 失败");
  
  Serial.print("[INIT] Web服务器: ");
  initWebServer();
  Serial.println("✓ 完成");
  

  
  Serial.print("[INIT] 统计管理器: ");
  statisticsManager.loadStatistics();
  Serial.println(statisticsManager.isReady() ? "✓ 完成" : "统计文件待恢复；短信服务继续运行");

  Serial.print("[INIT] 看门狗: ");
  watchdogManager.initWatchdog();
  Serial.println("✓ 完成");

  Serial.print("[INIT] 通知队列: ");
  notificationManager.init();
  Serial.println("✓ 完成");

  Serial.print("[INIT] 重试队列恢复: ");
  retryManager.restoreRetriesFromStorage();
  Serial.println("✓ 完成");
  
  Serial.print("[INIT] 系统状态: ");
  systemStatus.initStatus();
  Serial.println("✓ 完成");
  
  logManager.addLog(LOG_INFO, "SYSTEM", "SMS转发器启动完成");
  logManager.addLog(LOG_INFO, "WIFI", "WiFi状态: " + String(WiFi.status()));
  logManager.addLog(LOG_INFO, "WEB", "Web服务器已启动");
  
  setStatusLED("ready");
  startupReady = true;
  Serial.println("SMS转发器启动完成");
}

void loop() {
  if (!startupReady) {
    delay(1000);
    return;
  }
  // 立即喂狗避免超时
  static bool firstRun = true;
  if (firstRun) {
    watchdogManager.feedWatchdog();
    firstRun = false;
  }

  unsigned long now = millis();
  
  // 主循环处理
  pollBootstrapRecovery();
  server.handleClient();
  processModemAsyncJobs();
  bool modemAsyncJobRunning = isModemAsyncJobRunning();
  if (!modemAsyncJobRunning) {
    handleUartRx();  // 处理SIM7670G串口数据
    simTask();       // SIM7670G状态机
  }
  checkBatteryStatus();

  if (!modemAsyncJobRunning) {
    // 将状态查询节流到1秒，避免在高频loop中反复进入状态更新逻辑
    static unsigned long lastStatusUpdateTick = 0;
    if (now - lastStatusUpdateTick >= 1000UL) {
      systemStatus.updateStatus(); // 更新系统状态缓存
      lastStatusUpdateTick = now;
    }
    networkManager.detectRoaming(); // 漫游状态变更触发告警
    networkManager.checkNetworkStatus(); // 低频维护网络与数据策略
  }
  
  // 定期任务
  static unsigned long lastCheck = 0;
  static bool reportsChecked = false;
  static unsigned long lastWatchdog = 0;
  
  // 每5秒喂一次看门狗
  if (now - lastWatchdog > 5000) {
    watchdogManager.feedWatchdog();
    lastWatchdog = now;
  }
  
  if (!reportsChecked || now - lastCheck > 60000) {
    reportsChecked = true;
    if (!modemAsyncJobRunning) cleanupLongSMSBuffers();
    memoryManager.optimizeMemory();
    
    scheduleReports();
    
    lastCheck = now;
  }
  
  // 重试处理
  notificationManager.processQueue();
  statisticsManager.processPersistence();
  updateSystemLED();
  retryManager.processRetries();
  pollWiFiReconnect();
  if (!modemAsyncJobRunning) {
    const SystemStatus status = systemStatus.getStatus();
    pollTimeSyncRecovery(status.csRegistered || status.epsRegistered);
  }
  sleepManager.checkSleepCondition();
  
  delay(10);
}

bool sendDailyReport(int32_t reportDate) {
  Statistics stats = statisticsManager.getStatistics();
  
  String message = "每日统计报告\n";
  message += "收到短信: " + String(stats.totalSMSReceived) + "\n";
  message += "转发成功: " + String(stats.totalSMSForwarded) + "\n";
  message += "推送成功: " + String(stats.totalPushSuccess) + "\n";
  message += "推送失败: " + String(stats.totalPushFailed) + "\n";
  message += "运行时间: " + String(stats.uptime / 3600) + "小时";
  
  bool queued = notificationManager.forwardSMS("系统报告", message, 0, 0, false,
                                               NotificationKind::DailyReport, reportDate);
  if (queued) {
    logManager.addLog(LOG_INFO, "REPORT", "发送每日报告");
  }
  return queued;
}

bool sendWeeklyReport(int32_t reportDate) {
  Statistics stats = statisticsManager.getStatistics();
  
  String message = "每周统计报告\n";
  message += "收到短信: " + String(stats.totalSMSReceived) + "\n";
  message += "转发成功: " + String(stats.totalSMSForwarded) + "\n";
  message += "过滤短信: " + String(stats.totalSMSFiltered) + "\n";
  message += "推送成功: " + String(stats.totalPushSuccess) + "\n";
  message += "推送失败: " + String(stats.totalPushFailed) + "\n";
  message += "运行天数: " + String(stats.uptime / 86400.0, 1);
  
  bool queued = notificationManager.forwardSMS("系统周报", message, 0, 0, false,
                                               NotificationKind::WeeklyReport, reportDate);
  if (queued) {
    logManager.addLog(LOG_INFO, "REPORT", "发送每周报告");
  }
  return queued;
}
