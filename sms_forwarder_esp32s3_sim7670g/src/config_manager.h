#ifndef CONFIG_MANAGER_H
#define CONFIG_MANAGER_H

#include <SPIFFS.h>
#include <Arduino.h>
#include "network_policy.h"
#include "http_policy.h"

struct NotificationSettings {
  struct {
    bool enabled;
    String key;
    String url;
  } bark;
  
  struct {
    bool enabled;
    String key;
    String url;
  } serverChan;
  
  struct {
    bool enabled;
    String token;
    String chatId;
    String url;
  } telegram;
  
  struct {
    bool enabled;
    String webhook;
  } dingtalk;
  
  struct {
    bool enabled;
    String webhook;
  } feishu;
  
  struct {
    bool enabled;
    String url;
    String key;
  } custom;

  struct {
    String privateCaHost;
    uint16_t handshakeTimeoutSeconds = kDefaultTlsHandshakeTimeoutSeconds;
  } tls;

  struct {
    int timeout;
  } watchdog;
};

struct Config : NotificationSettings {
  String lang;

  struct {
    int timezoneOffsetMinutes;
  } time;

  struct {
    String ssid;
    String password;
    bool useCustomDns;
    bool forceStaticDns;
    String staticIp;
    String staticGateway;
    String staticSubnet;
    String dns1;
    String dns2;
  } wifi;
  
  struct {
    int lowThreshold;
    int criticalThreshold;
    bool alertEnabled;
    bool chargingAlertEnabled;
    bool lowBatteryAlertEnabled;
    bool fullChargeAlertEnabled;
  } battery;
  
  struct {
    bool enabled;
    int timeout;
    int mode;
  } sleep;

  struct {
    bool enabled;
    int brightness;
    bool quietHoursEnabled;
    int quietStartMinutes;
    int quietEndMinutes;
  } led;
  
  struct {
    bool roamingAlertEnabled;
    bool autoDisableDataRoaming;
    bool allowSmsDataRoaming;
    int signalCheckInterval;
    int operatorMode;    // 运营商模式: 0=自动, 1=移动, 2=联通, 3=电信
    int radioMode;       // 网络制式: 2=自动, 38=LTE only
    String apn;          // APN设置
    String apnUser;      // APN用户名
    String apnPass;      // APN密码
    int dataPolicy;      // 移动数据策略: 0=始终禁用, 1=仅非漫游启用, 2=始终启用
  } network;
  
  struct {
    bool whitelistEnabled;
    bool keywordFilterEnabled;
    String whitelist;
    String blockedKeywords;
  } smsFilter;
  
  struct {
    bool dailyReportEnabled;
    bool weeklyReportEnabled;
    int reportHour;
  } reporting;
  
  struct {
    bool atCommandEcho;
  } debug;

  struct {
    bool enabled;
    String username;
    String password;
  } webAuth;
};

extern Config config;

bool initConfig();
bool saveConfig();
bool saveConfig(Config& candidate);
bool loadConfig();
void setDefaultConfig();
String exportConfigAsJson(bool includeSecrets = false, bool includeWebAuthPassword = false);

#endif
