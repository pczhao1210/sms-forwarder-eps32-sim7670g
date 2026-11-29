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
bool sendDailyReport();
bool sendWeeklyReport();

static bool getCurrentReportTime(struct tm& timeinfo) {
  return getConfiguredLocalTime(timeinfo);
}

static int32_t getReportDateKey(const struct tm& timeinfo) {
  return (timeinfo.tm_year + 1900) * 10000 +
         (timeinfo.tm_mon + 1) * 100 +
         timeinfo.tm_mday;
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
  Serial.println("✓ 完成");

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
    {
      static bool lastRegistered = false;
      SystemStatus sysStatus = systemStatus.getStatus();
      bool registered = sysStatus.csRegistered || sysStatus.epsRegistered;
      if (registered && !lastRegistered) {
        if (!isTimeSynced()) {
          syncTimeFromModem();
        }
      }
      lastRegistered = registered;
    }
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
    cleanupLongSMSBuffers();
    memoryManager.optimizeMemory();
    
    // 检查日报
    if (config.reporting.dailyReportEnabled) {
      struct tm timeinfo = {};
      int32_t reportDate = 0;
      if (getCurrentReportTime(timeinfo) &&
          timeinfo.tm_hour >= config.reporting.reportHour &&
          (reportDate = getReportDateKey(timeinfo)) > 0 &&
          !statisticsManager.wasDailyReportSent(reportDate)) {
        sendDailyReport();
      }
    }
    
    // 检查周报（设备时区周一同一小时触发一次）
    if (config.reporting.weeklyReportEnabled) {
      struct tm timeinfo = {};
      int32_t reportDate = 0;
      if (getCurrentReportTime(timeinfo) &&
          timeinfo.tm_wday == 1 &&
          timeinfo.tm_hour >= config.reporting.reportHour &&
          (reportDate = getReportDateKey(timeinfo)) > 0 &&
          !statisticsManager.wasWeeklyReportSent(reportDate)) {
        sendWeeklyReport();
      }
    }
    
    lastCheck = now;
  }
  
  // 重试处理
  notificationManager.processQueue();
  statisticsManager.processPersistence();
  updateSystemLED();
  retryManager.processRetries();
  pollWiFiReconnect();
  if (!modemAsyncJobRunning) {
    pollTimeSyncRecovery();
  }
  sleepManager.checkSleepCondition();
  
  delay(10);
}

bool sendDailyReport() {
  struct tm reportTime = {};
  if (!getCurrentReportTime(reportTime)) return false;
  Statistics stats = statisticsManager.getStatistics();
  
  String message = "每日统计报告\n";
  message += "收到短信: " + String(stats.totalSMSReceived) + "\n";
  message += "转发成功: " + String(stats.totalSMSForwarded) + "\n";
  message += "推送成功: " + String(stats.totalPushSuccess) + "\n";
  message += "推送失败: " + String(stats.totalPushFailed) + "\n";
  message += "运行时间: " + String(stats.uptime / 3600) + "小时";
  
  bool queued = notificationManager.forwardSMS("系统报告", message, false, 0, false,
                                               NotificationKind::DailyReport, getReportDateKey(reportTime));
  if (queued) {
    logManager.addLog(LOG_INFO, "REPORT", "发送每日报告");
  }
  return queued;
}

bool sendWeeklyReport() {
  struct tm reportTime = {};
  if (!getCurrentReportTime(reportTime)) return false;
  Statistics stats = statisticsManager.getStatistics();
  
  String message = "每周统计报告\n";
  message += "收到短信: " + String(stats.totalSMSReceived) + "\n";
  message += "转发成功: " + String(stats.totalSMSForwarded) + "\n";
  message += "过滤短信: " + String(stats.totalSMSFiltered) + "\n";
  message += "推送成功: " + String(stats.totalPushSuccess) + "\n";
  message += "推送失败: " + String(stats.totalPushFailed) + "\n";
  message += "运行天数: " + String(stats.uptime / 86400.0, 1);
  
  bool queued = notificationManager.forwardSMS("系统周报", message, false, 0, false,
                                               NotificationKind::WeeklyReport, getReportDateKey(reportTime));
  if (queued) {
    logManager.addLog(LOG_INFO, "REPORT", "发送每周报告");
  }
  return queued;
}
