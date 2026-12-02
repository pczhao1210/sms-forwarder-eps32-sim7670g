#ifndef NETWORK_MANAGER_H
#define NETWORK_MANAGER_H

#include <Arduino.h>
#include "sim7670g_manager.h"
#include "network_policy.h"

// 前向声明
class SystemStatusManager;
extern SystemStatusManager systemStatus;

struct NetworkInfo {
  String operator_name;
  String operator_code;
  String home_network;
  String home_operator_name;
  int signal_strength;
  String network_type;
  bool is_roaming;
  bool data_enabled;
};

class SMSNetworkManager {
public:
  static void initNetwork();
  static NetworkInfo getNetworkInfo();
  static bool activationAllowed(const SystemStatus& status);
  static ObservedDataState cid1State(); // cache only, never polls the UART
  static void checkNetworkStatus();
  static bool detectRoaming();
  static bool setDataConnection(bool enable);
  static bool sendRoamingAlert(const NetworkInfo& network);
  static void noteRoamingAlertDelivered();
  static void diagnoseNetwork();
  static bool testConnectivity();
  
private:
  static bool last_roaming_status;
  static unsigned long last_check_time;
  static ObservedDataState dataConnectionState;
  static bool data_suspended_for_roaming;
};

extern SMSNetworkManager networkManager;

#endif
