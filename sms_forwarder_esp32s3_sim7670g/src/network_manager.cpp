#include "network_manager.h"
#include "config_manager.h"
#include "log_manager.h"
#include "notification_manager.h"
#include "sim7670g_manager.h"
#include "i18n.h"
#include "millis_utils.h"
#include "at_response.h"

SMSNetworkManager networkManager;

// 静态成员变量定义
bool SMSNetworkManager::last_roaming_status = false;
unsigned long SMSNetworkManager::last_check_time = 0;
ObservedDataState SMSNetworkManager::dataConnectionState = ObservedDataState::Unknown;
// A confirmed detach can satisfy an OFF policy without a known CID 1 state.
static ObservedDataState cachedCid1 = ObservedDataState::Unknown;
// Only maintenance writes CGACT. A last-PDN refusal is not an OFF state.
enum class LastPdn { None, AwaitingSnapshot, Backoff };
static LastPdn lastPdn = LastPdn::None;
constexpr uint32_t lastPdnRetryMs = 10 * 60 * 1000UL;
static uint32_t lastPdnRefusedAt = 0;
static bool policyCheckRequested = false;
static bool registeredLastCheck = false;
static unsigned long last_roaming_alert_ms = 0;
static bool pending_roaming_alert = false;
static unsigned long pending_roaming_since_ms = 0;
static bool networkMaintenanceDeferred = false;
static unsigned long networkMaintenanceRetryAt = 0;
static unsigned long lastNetworkCheckMs = 0;
static unsigned long lastDataCheckMs = 0;

static void deferNetworkMaintenance() {
  if (!networkMaintenanceDeferred) LOGD("DATA", "data_modem_busy_deferred");
  networkMaintenanceDeferred = true;
  networkMaintenanceRetryAt = millisDeadlineAfter(millis(), 1000UL);
}

static bool deferIfModemBusy(const String& response) {
  if (!response.startsWith("BUSY:")) return false;
  deferNetworkMaintenance();
  return true;
}

static String terminalAtLine(const String& response) {
  String trimmed = response;
  trimmed.trim();
  String terminal = trimmed.substring(trimmed.lastIndexOf('\n') + 1);
  terminal.trim();
  return terminal;
}

static bool responseHasOk(const String& response) {
  return classifyAtResult(terminalAtLine(response).c_str()) == AtResult::Ok;
}

static bool isLastPdnRefusal(const String& response) {
  String line = terminalAtLine(response);
  if (!line.startsWith("+CME ERROR:")) return false;
  String reason = line.substring(sizeof("+CME ERROR:") - 1);
  reason.trim();
  return reason == "171" || reason == "520" || reason.equalsIgnoreCase("Last PDN disconnection not allowed") ||
         reason.equalsIgnoreCase("Deactivate the last active CID");
}

static bool isCidActiveCounterError(const String& response) {
  return response.indexOf("CID active counter value greater than ZERO") >= 0;
}

static bool queryDataStateSnapshot(ObservedDataState& attached, ObservedDataState& cid1Active, String& snapshot) {
  if (!isModemAvailableForMaintenance()) {
    deferNetworkMaintenance();
    return false;
  }
  String cgattResp = sendATCommand("AT+CGATT?");
  if (deferIfModemBusy(cgattResp)) return false;
  String cgactResp = sendATCommand("AT+CGACT?");
  if (deferIfModemBusy(cgactResp)) return false;

  attached = responseHasOk(cgattResp) ?
      parseDataObservation(cgattResp.c_str(), DataQuery::Attachment) : ObservedDataState::Unknown;
  cid1Active = responseHasOk(cgactResp) ?
      parseDataObservation(cgactResp.c_str(), DataQuery::Cid1) : ObservedDataState::Unknown;
  cachedCid1 = cid1Active;

  snapshot = "CGATT=";
  snapshot += attached == ObservedDataState::Unknown ? "unknown" : attached == ObservedDataState::On ? "1" : "0";
  snapshot += ", CGACT(1)=";
  snapshot += cid1Active == ObservedDataState::Unknown ? "unknown" : cid1Active == ObservedDataState::On ? "1" : "0";
  snapshot += ", CGATT_RESP=";
  snapshot += cgattResp;
  snapshot += ", CGACT_RESP=";
  snapshot += cgactResp;
  return true;
}

static bool hasOperatorInfo(const SystemStatus& status) {
  bool hasCurrent = (!status.operatorCode.isEmpty() && status.operatorCode != "Unknown");
  bool hasHome = (!status.homeOperatorCode.isEmpty() && status.homeOperatorCode != "Unknown");
  return hasCurrent && hasHome;
}

ObservedDataState SMSNetworkManager::cid1State() {
  return simState == SIM_STATE_READY ? cachedCid1 : ObservedDataState::Unknown;
}

bool SMSNetworkManager::activationAllowed(const SystemStatus& status) {
  return simState == SIM_STATE_READY && dataPolicyAllowsActivation(config.network.dataPolicy,
      status.csRegistered || status.epsRegistered, status.isRoaming,
      config.network.autoDisableDataRoaming, config.network.allowSmsDataRoaming);
}

void SMSNetworkManager::initNetwork() {
  LOGI("NETWORK", "network_init");
  last_roaming_status = false;
  last_check_time = 0;
  dataConnectionState = cachedCid1 = ObservedDataState::Unknown;
  lastPdn = LastPdn::None;
  policyCheckRequested = registeredLastCheck = false;
  last_roaming_alert_ms = 0;
  pending_roaming_alert = false;
  pending_roaming_since_ms = 0;
  networkMaintenanceDeferred = false;
  networkMaintenanceRetryAt = 0;
  lastNetworkCheckMs = 0;
  lastDataCheckMs = 0;
}

NetworkInfo SMSNetworkManager::getNetworkInfo() {
  NetworkInfo info;
  
  // 完全使用系统状态管理器的缓存信息，不发送任何AT命令
  SystemStatus sysStatus = systemStatus.getStatus();
  
  info.signal_strength = sysStatus.signalStrength;
  info.operator_name = sysStatus.operatorName;
  info.home_operator_name = sysStatus.homeOperatorName;
  info.network_type = sysStatus.networkType;
  info.is_roaming = sysStatus.isRoaming;
  info.data_enabled = dataConnectionState == ObservedDataState::On;
  
  // 使用默认值，避免AT命令调用
  info.operator_code = sysStatus.operatorCode;
  info.home_network = sysStatus.homeOperatorCode;
  
  return info;
}

bool SMSNetworkManager::detectRoaming() {
  // 使用系统状态管理器的缓存状态，避免重复AT命令
  SystemStatus sysStatus = systemStatus.getStatus();
  bool isRoaming = sysStatus.isRoaming;
  unsigned long now = millis();

  bool registered = simState == SIM_STATE_READY && (sysStatus.csRegistered || sysStatus.epsRegistered);
  if (registered != registeredLastCheck) {
    registeredLastCheck = registered;
    dataConnectionState = cachedCid1 = ObservedDataState::Unknown;
    lastPdn = LastPdn::None;
    policyCheckRequested = true;
  }
  if (!registered) {
    return last_roaming_status;
  }
  
  // 只在漫游状态变化时处理
  if (isRoaming != last_roaming_status) {
    last_roaming_status = isRoaming;
    policyCheckRequested = true;
    lastPdn = LastPdn::None;
    
    if (isRoaming) {
      LOGW("NETWORK", "network_roaming_detected");
      
      pending_roaming_alert = config.network.roamingAlertEnabled;
      pending_roaming_since_ms = now;
    } else {
      LOGI("NETWORK", "network_roaming_end");
      pending_roaming_alert = false;
    }
  }

  if (isRoaming && pending_roaming_alert && config.network.roamingAlertEnabled) {
    const unsigned long minDelayMs = 30000UL;
    bool infoReady = hasOperatorInfo(sysStatus);
    if (infoReady || millisElapsed(now, pending_roaming_since_ms, minDelayMs)) {
      if (last_roaming_alert_ms == 0 || millisElapsed(now, last_roaming_alert_ms, 60000UL)) {
        NetworkInfo info = getNetworkInfo();
        if (!sendRoamingAlert(info)) return isRoaming;
      } else {
        LOGI("ROAM", "roam_alert_recent_skip");
      }
      pending_roaming_alert = false;
    }
  }
  
  return isRoaming;
}

void SMSNetworkManager::noteRoamingAlertDelivered() {
  last_roaming_alert_ms = millis();
}

bool SMSNetworkManager::sendRoamingAlert(const NetworkInfo& network) {
  String message = i18nFormat("roam_alert_title");
  message += "\n";
  if (!network.home_operator_name.isEmpty() && network.home_operator_name != "Unknown" &&
      !network.operator_name.isEmpty() && network.operator_name != "Unknown") {
    message += i18nFormat("roam_alert_line_sim", network.home_operator_name.c_str(), network.operator_name.c_str());
    message += "\n";
  } else if (!network.operator_name.isEmpty() && network.operator_name != "Unknown") {
    message += i18nFormat("roam_alert_line_current", network.operator_name.c_str());
    message += "\n";
  }
  if (!network.operator_code.isEmpty() && network.operator_code != "Unknown") {
    message += i18nFormat("roam_alert_line_operator_code", network.operator_code.c_str());
    message += "\n";
  }
  if (!network.home_network.isEmpty() && network.home_network != "Unknown") {
    message += i18nFormat("roam_alert_line_home_code", network.home_network.c_str());
    message += "\n";
  }
  message += i18nFormat("roam_alert_line_signal", String(network.signal_strength).c_str());
  message += "\n";
  message += i18nFormat("roam_alert_footer");
  
  return notificationManager.forwardSMS(i18nFormat("roam_alert_title"), message, 0, 0, false, NotificationKind::RoamingAlert);
}

bool SMSNetworkManager::setDataConnection(bool enable) {
  if (!isModemAvailableForMaintenance()) {
    deferNetworkMaintenance();
    return false;
  }
  if (enable && !activationAllowed(systemStatus.getStatus())) return false;
  if (enable) lastPdn = LastPdn::None;
  if (lastPdn == LastPdn::Backoff) {
    if (!millisElapsed(millis(), lastPdnRefusedAt, lastPdnRetryMs)) return false;
    lastPdn = LastPdn::None;
  }
  if (enable && !isPdpConfigurationReady()) {
    dataConnectionState = ObservedDataState::Unknown;
    logManager.addLog(LOG_WARN, "DATA", "PDP configuration not acknowledged; activation deferred");
    return false;
  }
  const ObservedDataState desired = enable ? ObservedDataState::On : ObservedDataState::Off;
  if (dataConnectionState == desired) {
    LOGD("DATA", "data_state_no_change", enable ? "ON" : "OFF");
    return true;
  }

  String cmdResult;
  String stateSnapshot;
  if (!enable) {
    if (lastPdn != LastPdn::AwaitingSnapshot) {
      cmdResult = sendATCommand("AT+CGACT=0,1");
      if (deferIfModemBusy(cmdResult)) return false;
      if (isLastPdnRefusal(cmdResult)) {
        lastPdn = LastPdn::AwaitingSnapshot;
        lastPdnRefusedAt = millis();
      }
    }
  } else {
    cmdResult = sendATCommand("AT+CGATT=1");
    if (deferIfModemBusy(cmdResult)) return false;
    if (responseHasOk(cmdResult)) {
      cmdResult = sendATCommand("AT+CGACT=1,1");
      if (deferIfModemBusy(cmdResult)) return false;
    }
  }
  
  bool success = responseHasOk(cmdResult);
  if (success) {
    cachedCid1 = desired; // CGACT for CID 1 acknowledged
  } else {
    ObservedDataState attached = ObservedDataState::Unknown;
    ObservedDataState cid1Active = ObservedDataState::Unknown;
    if (!queryDataStateSnapshot(attached, cid1Active, stateSnapshot)) return false;
    LOGI("DATA", "data_state_snapshot", stateSnapshot.c_str());

    if (!enable) {
      success = dataTransitionConfirmed(false, attached, cid1Active);
      if (lastPdn == LastPdn::AwaitingSnapshot) {
        if (!success) {
          lastPdn = LastPdn::Backoff;
          dataConnectionState = dataTransitionConfirmed(true, attached, cid1Active) ?
              ObservedDataState::On : ObservedDataState::Unknown;
          LOGW("DATA", "data_last_pdn_retained");
          return false;
        }
        lastPdn = LastPdn::None;
      }
      if (!success && isCidActiveCounterError(cmdResult)) {
        LOGW("DATA", "data_disable_still_busy", stateSnapshot.c_str());
      }
    } else {
      success = dataTransitionConfirmed(true, attached, cid1Active);
    }
  }

  if (success) {
    dataConnectionState = desired;
    LOGI("DATA", enable ? "data_enabled" : "data_disabled");
  } else {
    dataConnectionState = ObservedDataState::Unknown;
    LOGE("DATA", "data_switch_fail", cmdResult.c_str());
  }

  return success;
}

void SMSNetworkManager::diagnoseNetwork() {
  LOGI("DIAG", "diag_start");
  
  // 使用系统状态信息进行诊断，不直接发送AT命令
  SystemStatus sysStatus = systemStatus.getStatus();
  
  LOGI("DIAG", "diag_sim_status", sysStatus.simReady ? i18nGet("bool_yes") : i18nGet("bool_no"));
  LOGI("DIAG", "diag_network_connected", sysStatus.networkConnected ? i18nGet("bool_yes") : i18nGet("bool_no"));
  LOGI("DIAG", "diag_signal", String(sysStatus.signalStrength).c_str());
  LOGI("DIAG", "diag_operator", sysStatus.operatorName.c_str());
  LOGI("DIAG", "diag_network_type", sysStatus.networkType.c_str());
  LOGI("DIAG", "diag_roaming", sysStatus.isRoaming ? i18nGet("bool_yes") : i18nGet("bool_no"));
  
  LOGI("DIAG", "diag_done");
}

void SMSNetworkManager::checkNetworkStatus() {
  unsigned long interval = config.network.signalCheckInterval * 1000;
  
  uint32_t now = millis();
  if (networkMaintenanceDeferred) {
    if (!millisDeadlineReached(now, networkMaintenanceRetryAt)) return;
  } else if (!policyCheckRequested && !millisElapsed(now, lastNetworkCheckMs, interval)) {
    return;
  }
  
  // 检查SIM模块状态
  if (simState != SIM_STATE_READY) {
    lastNetworkCheckMs = now;
    policyCheckRequested = false;
    if (networkMaintenanceDeferred) networkMaintenanceRetryAt = millisDeadlineAfter(now, 1000UL);
    LOGD("NETWORK", "network_sim_not_ready", String(simState).c_str());
    return;
  }
  if (!isModemAvailableForMaintenance()) {
    deferNetworkMaintenance();
    return;
  }
  networkMaintenanceDeferred = false;
  lastNetworkCheckMs = now;
  
  // 更新系统状态（这会触发必要的AT命令）
  systemStatus.updateStatus();
  if (!isModemAvailableForMaintenance()) {
    deferNetworkMaintenance();
    return;
  }

  detectRoaming();  // consume registration/roaming changes from this refresh before applying policy
  policyCheckRequested = false;
  SystemStatus sysStatus = systemStatus.getStatus();
  bool shouldEnableData = activationAllowed(sysStatus);
  
  // 检查信号强度
  if (sysStatus.signalStrength == -999) {
    LOGW("NETWORK", "network_signal_unavailable");
  } else if (sysStatus.signalStrength < -100) {
    LOGW("NETWORK", "network_signal_weak", String(sysStatus.signalStrength).c_str());
  }
  
  // 检查网络连接状态
  if (!sysStatus.networkConnected) {
    LOGW("NETWORK", "network_not_connected");
    // 只在必要时发送AT命令
    if (millisElapsed(now, last_check_time, 30000UL)) {
      if (deferIfModemBusy(sendATCommand("AT+COPS=0"))) return;
      last_check_time = now;
    }
  }
  
  if (!shouldEnableData) {
    if (dataConnectionState != ObservedDataState::Off) {
      setDataConnection(false);
    }
  } else {
    lastPdn = LastPdn::None;  // policy now permits activation, even if CID 1 was already on
    if (dataConnectionState != ObservedDataState::On) {
      setDataConnection(true);
    } else {
      // 检查数据连接（减少频率）
      if (millisElapsed(now, lastDataCheckMs, 60000UL)) { // 1分钟检查一次
        ObservedDataState attached;
        ObservedDataState active;
        String snapshot;
        if (!queryDataStateSnapshot(attached, active, snapshot)) return;
        if (!dataTransitionConfirmed(true, attached, active)) {
          dataConnectionState = ObservedDataState::Unknown;
          setDataConnection(true);
        }
        lastDataCheckMs = now;
      }
    }
  }
}

bool SMSNetworkManager::testConnectivity() {
  if (simState != SIM_STATE_READY) {
    LOGE("NET_TEST", "net_test_sim_not_ready");
    return false;
  }
  
  LOGI("NET_TEST", "net_test_start");
  
  // 基于系统状态进行简单的连通性判断
  SystemStatus sysStatus = systemStatus.getStatus();
  
  if (!sysStatus.networkConnected) {
    LOGE("NET_TEST", "net_test_no_network");
    return false;
  }
  
  if (sysStatus.signalStrength < -110) {
    LOGE("NET_TEST", "net_test_signal_weak", String(sysStatus.signalStrength).c_str());
    return false;
  }
  
  LOGI("NET_TEST", "net_test_pass");
  LOGI("NET_TEST", "net_test_operator_signal", sysStatus.operatorName.c_str(), String(sysStatus.signalStrength).c_str());
  
  return true;
}
