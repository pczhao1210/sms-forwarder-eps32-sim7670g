#include "sim7670g_manager.h"
#include "millis_utils.h"
#include "at_response.h"
#include "input_validation.h"
#include "pdp_auth.h"
#include "network_manager.h"
#include "log_manager.h"
#include "config_manager.h"
#include "watchdog_manager.h"
#include "i18n.h"
#include "operator_db.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
// 短信处理函数在sms_handler.cpp中定义

static bool manualATInProgress = false;
static bool simResetRequested = false;
static const int MAX_SMS_BUFFER_SIZE = 10240;

// 系统状态管理
SystemStatusManager systemStatus;
SystemStatus SystemStatusManager::status;
// 状态查询使用较短超时，避免阻塞主循环导致Web UI卡顿
static const unsigned long STATUS_QUERY_TIMEOUT_MS = 250;

HardwareSerial sim7670g(1);

// 状态机变量
SimState simState = SIM_STATE_IDLE;
unsigned long stateStartMs = 0;
unsigned long cmdSendMs = 0;
int initCmdIndex = 0;
int atRetryCount = 0;
int cmdRetryCount = 0;
bool waitingForResponse = false;
static String rxBuffer;
static bool rxLineComplete = false;
static bool smsSending = false;
static const int MAX_NETWORK_CONFIG_CMDS = 6;
static String networkConfigCmds[MAX_NETWORK_CONFIG_CMDS];
static int networkConfigCmdCount = 0;
static int networkConfigCmdIndex = 0;
static bool networkConfigActive = false;

struct AsyncATJobState {
  bool active = false;
  bool running = false;
  bool complete = false;
  uint32_t id = 0;
  String command;
  String response;
};

struct AsyncSMSJobState {
  bool active = false;
  bool running = false;
  bool complete = false;
  bool success = false;
  uint32_t id = 0;
  String phoneNumber;
  String message;
  String error;
};

enum ModemAsyncJobType {
  MODEM_ASYNC_JOB_NONE,
  MODEM_ASYNC_JOB_AT,
  MODEM_ASYNC_JOB_SMS
};

static AsyncATJobState asyncATJob;
static AsyncSMSJobState asyncSMSJob;
static uint32_t nextModemAsyncJobId = 1;
static SemaphoreHandle_t modemAsyncJobMutex = nullptr;
static TaskHandle_t modemAsyncWorkerTaskHandle = nullptr;
static volatile bool modemAsyncWorkerActive = false;
static bool modemAsyncRecoveryScanPending = false;
static ModemAsyncJobType modemAsyncWorkerJobType = MODEM_ASYNC_JOB_NONE;

static void resetNetworkConfigQueue();
static void enqueueNetworkConfigCommand(const String& command);
static bool sendNextNetworkConfigCommand();
static bool resendCurrentNetworkConfigCommand();
static String hexByte(uint8_t value);
static bool appendUtf16BeHexFromUtf8(const String& text, String& outputHex);
static String encodeSmsAddressSemiOctets(const String& phoneNumber, String& digitsOut, bool& internationalOut);
static bool buildSmsSubmitPdu(const String& phoneNumber, const String& message, String& pduOut, int& tpduLengthOut);
static bool waitForSmsResponse(const char* command, const char* expected, unsigned long timeoutMs, String& responseOut);
static bool waitForSmsPrompt(unsigned long timeoutMs, String& responseOut);
static bool querySmsRegistrationForSend(String& detailOut);
static void modemAsyncWorkerTask(void* parameter);

static bool lockModemAsyncJobs(TickType_t waitTicks = pdMS_TO_TICKS(100)) {
  if (!modemAsyncJobMutex) {
    modemAsyncJobMutex = xSemaphoreCreateMutex();
  }
  return modemAsyncJobMutex && xSemaphoreTake(modemAsyncJobMutex, waitTicks) == pdTRUE;
}

static void unlockModemAsyncJobs() {
  xSemaphoreGive(modemAsyncJobMutex);
}

static uint32_t allocateModemAsyncJobId() {
  uint32_t id = nextModemAsyncJobId++;
  if (nextModemAsyncJobId == 0) nextModemAsyncJobId = 1;
  return id;
}

static bool hasActiveModemTransaction() {
  return waitingForResponse || manualATInProgress || smsSending || smsInboxBusy();
}

static bool isModemBusyForStatus() {
  return simResetRequested || hasActiveModemTransaction();
}

bool isModemAvailableForMaintenance() {
  return simState == SIM_STATE_READY && !modemAsyncWorkerActive && !isModemBusyForStatus();
}

static bool waitForSmsExpected(const char* expected, unsigned long timeoutMs, String& responseOut);
static bool pdpApnConfigured = false;
static bool pdpAuthConfigured = false;

bool isPdpConfigurationReady() {
  return pdpApnConfigured && pdpAuthConfigured;
}

const char *initCmds[] = {
  "AT",                        // 模块响应
  "ATE0",                      // 关闭回显
  "AT+CMEE=2",                 // 启用详细错误报告
  "AT+CFUN=1",                 // 全功能模式，射频开启
  "AT+CPIN?",                  // 确认SIM卡READY
  "AT+CREG=2",                 // 启用CS域注册状态URC
  "AT+CGREG=2",                // 启用GPRS注册状态URC
  "AT+CEREG=2",                // 启用LTE注册状态URC
  "AT+CSQ",                    // 信号检查
  "AT+CREG?",                  // 查询CS域注册状态
  "AT+CGREG?",                 // 查询GPRS注册状态
  "AT+CEREG?",                 // 查询LTE注册状态
  "AT+CMGF=0",                 // 短信PDU模式
  "AT+CNMI=2,1,0,0,0"          // 新短信存入SIM并通过+CMTI提示
};
const int INIT_CMD_COUNT = sizeof(initCmds) / sizeof(initCmds[0]);

static bool parseRegStatFromResponse(const String& response, const String& prefix, int& statOut) {
  int idx = response.indexOf(prefix);
  if (idx < 0) return false;
  int colon = response.indexOf(':', idx);
  if (colon < 0) return false;
  int lineEnd = response.indexOf('\n', colon);
  String fields = response.substring(colon + 1, lineEnd < 0 ? response.length() : lineEnd);
  fields.trim();
  int comma = fields.indexOf(',');
  if (comma < 0) return false;
  String statStr = fields.substring(comma + 1);
  int nextComma = statStr.indexOf(',');
  if (nextComma >= 0) statStr = statStr.substring(0, nextComma);
  statStr.trim();
  if (statStr.isEmpty()) return false;
  for (int i = 0; i < statStr.length(); i++) {
    char c = statStr.charAt(i);
    if (c < '0' || c > '9') return false;
  }
  statOut = statStr.toInt();
  return true;
}

static String mapOperatorName(const String& op) {
  return getOperatorNameByCode(op, getCurrentLangCode());
}

static String extractDigits(const String& input) {
  String out = "";
  for (int i = 0; i < input.length(); i++) {
    char c = input.charAt(i);
    if (c >= '0' && c <= '9') out += c;
  }
  return out;
}

static String extractImsiFromResponse(const String& response) {
  String best = "";
  int start = 0;
  while (start < response.length()) {
    int end = response.indexOf('\n', start);
    if (end < 0) end = response.length();
    String line = response.substring(start, end);
    line.trim();
    String digits = extractDigits(line);
    if (digits.length() >= 10) {
      if (digits.length() > best.length()) {
        best = digits;
      }
    }
    start = end + 1;
  }
  return best;
}

static String extractHomeOperatorCodeFromImsi(const String& imsiDigits) {
  if (imsiDigits.length() < 10) return "Unknown";
  if (imsiDigits.startsWith("23410")) return "23410"; // giffgaff
  if (imsiDigits.startsWith("460") && imsiDigits.length() >= 5) {
    return imsiDigits.substring(0, 5);
  }
  if (imsiDigits.length() >= 6) {
    return imsiDigits.substring(0, 6);
  }
  return imsiDigits;
}

void changeState(SimState newState) {
  String stateNames[] = {"IDLE", "POWER_ON", "WAIT_BOOT", "WAIT_AT_OK", "INIT_CMDS", "CONFIG_APN", "READY"};
  LOGD("STATE", "sim_state_change", stateNames[simState].c_str(), stateNames[newState].c_str());
  if (newState == SIM_STATE_READY && simState != SIM_STATE_READY) {
    requestSMSFullScan();
  }
  simState = newState;
  stateStartMs = millis();
}

void powerPulsePwrKey() {
  digitalWrite(SIM7670G_RESET_PIN, LOW);
  delay(100);
  digitalWrite(SIM7670G_RESET_PIN, HIGH);
  delay(500);
  
  digitalWrite(SIM7670G_PWR_PIN, HIGH);
  delay(100);
  digitalWrite(SIM7670G_PWR_PIN, LOW);
  delay(1000);
  digitalWrite(SIM7670G_PWR_PIN, HIGH);
  
  watchdogManager.feedWatchdog(); // 只在结束时喂一次狗
  LOGI("SIM7670G", "sim_power_pulse_done");
}

void sendAT(const char *cmd) {
  if (config.debug.atCommandEcho) {
    logManager.addLog(LOG_DEBUG, "AT_TX", redactPdpCredentials(cmd).c_str());
  }
  
  sim7670g.println(cmd);
  sim7670g.flush();
  
  cmdSendMs = millis();
  waitingForResponse = true;
}

static void resetNetworkConfigQueue() {
  for (int cmdIndex = 0; cmdIndex < MAX_NETWORK_CONFIG_CMDS; cmdIndex++) {
    networkConfigCmds[cmdIndex] = "";
  }
  networkConfigCmdCount = 0;
  networkConfigCmdIndex = 0;
  networkConfigActive = false;
}

static void enqueueNetworkConfigCommand(const String& command) {
  if (networkConfigCmdCount >= MAX_NETWORK_CONFIG_CMDS || command.isEmpty()) return;
  networkConfigCmds[networkConfigCmdCount++] = command;
}

static bool sendNextNetworkConfigCommand() {
  if (networkConfigCmdIndex >= networkConfigCmdCount) {
    networkConfigActive = false;
    return false;
  }

  networkConfigActive = true;
  String command = networkConfigCmds[networkConfigCmdIndex++];
  sendAT(command.c_str());
  return true;
}

static bool resendCurrentNetworkConfigCommand() {
  if (!networkConfigActive || networkConfigCmdIndex <= 0 || networkConfigCmdIndex > networkConfigCmdCount) {
    return false;
  }

  String command = networkConfigCmds[networkConfigCmdIndex - 1];
  sendAT(command.c_str());
  return true;
}

static String currentNetworkConfigCommand() {
  if (!networkConfigActive || networkConfigCmdIndex <= 0 || networkConfigCmdIndex > networkConfigCmdCount) {
    return "";
  }
  return networkConfigCmds[networkConfigCmdIndex - 1];
}

static void processLine(const String& line) {
  // 输出串口返回消息，PDU载荷只记录长度，避免短信正文进入日志
  String lineForLog;
  if (isLikelyPduPayloadLine(line)) {
    lineForLog = "[pdu len=";
    lineForLog += String(line.length());
    lineForLog += "]";
  } else {
    lineForLog = redactPdpCredentials(line.c_str()).c_str();
  }
  logManager.addLog(LOG_DEBUG, "AT_RX", lineForLog);
  if (processSmsUrc(line) || processSmsInboxResponse(line)) return;

  // 处理OK响应
  if (line == "OK") {
    if (!waitingForResponse) return;
    if (config.debug.atCommandEcho) {
      Serial.println("[OK_RESPONSE] State=" + String(simState) + ", waitingForResponse=" + String(waitingForResponse));
    }
    waitingForResponse = false;
    cmdRetryCount = 0;
    
    if (simState == SIM_STATE_WAIT_AT_OK) {
      atRetryCount = 0;
      if (config.debug.atCommandEcho) {
        Serial.println("[STATE_CHANGE] WAIT_AT_OK -> INIT_CMDS");
      }
      changeState(SIM_STATE_INIT_CMDS);
    } else if (simState == SIM_STATE_INIT_CMDS) {
      noteSmsInitCommand(initCmds[initCmdIndex]);
      LOGD("INIT_OK", "init_cmd_ok", initCmds[initCmdIndex]);
      initCmdIndex++;
      if (config.debug.atCommandEcho) {
        Serial.println("[INIT_CMD] Completed cmd " + String(initCmdIndex-1) + ", next: " + String(initCmdIndex));
      }
      if (initCmdIndex >= INIT_CMD_COUNT) {
        LOGI("SIM7670G", "sim_init_done");
        changeState(SIM_STATE_CONFIG_APN);
        sendNetworkConfig();
      }
    } else if (simState == SIM_STATE_CONFIG_APN) {
      String completedCommand = currentNetworkConfigCommand();
      if (completedCommand.startsWith("AT+CGDCONT=1,")) pdpApnConfigured = true;
      if (completedCommand.startsWith("AT+CGAUTH=1,")) pdpAuthConfigured = true;
      if (!sendNextNetworkConfigCommand()) {
        LOGI("SIM7670G", "sim_network_ready");
        changeState(SIM_STATE_READY);
      }
    }
    return;
  }
  
  // 处理ERROR响应
  if (line == "ERROR" || line.startsWith("+CME ERROR") || line.startsWith("+CMS ERROR")) {
    if (line.indexOf("Last PDN disconnection not allowed") >= 0 &&
        config.network.dataPolicy == DATA_POLICY_ALWAYS_OFF) {
      LOGW("NET_CFG", "net_cfg_ignore_cgact", line.c_str());
      waitingForResponse = false;
      cmdRetryCount = 0;
      if (simState == SIM_STATE_CONFIG_APN) {
        if (!sendNextNetworkConfigCommand()) {
          changeState(SIM_STATE_READY);
        }
      }
      return;
    }

    waitingForResponse = false;
    if (simState != SIM_STATE_CONFIG_APN) {
      LOGW("AT_ERROR", "at_error", line.c_str());
    }
    
    if (simState == SIM_STATE_WAIT_AT_OK) {
      // AT测试失败，增加重试计数
      atRetryCount++;
      LOGD("AT_ERROR", "at_test_retry", String(atRetryCount).c_str());
    } else if (simState == SIM_STATE_INIT_CMDS) {
      // 初始化指令失败，重试当前指令
      LOGW("INIT_ERROR", "init_cmd_fail", initCmds[initCmdIndex], line.c_str());
      cmdRetryCount++;
      if (cmdRetryCount > 3) {
        LOGE("INIT", "init_cmd_skip", initCmds[initCmdIndex]);
        initCmdIndex++;
        cmdRetryCount = 0;
      }
    } else if (simState == SIM_STATE_CONFIG_APN) {
      String command = currentNetworkConfigCommand();
      if (command.startsWith("AT+CNMP=")) {
        LOGW("NET_CFG", "net_cfg_cmd_skip", redactPdpCredentials(command.c_str()).c_str(), line.c_str());
        cmdRetryCount = 0;
        if (!sendNextNetworkConfigCommand()) {
          changeState(SIM_STATE_READY);
        }
        return;
      }
      cmdRetryCount++;
      if (cmdRetryCount > 3) {
        LOGW("NET_CFG", "net_cfg_cmd_skip", redactPdpCredentials(command.c_str()).c_str(), line.c_str());
        cmdRetryCount = 0;
        if (!sendNextNetworkConfigCommand()) {
          changeState(SIM_STATE_READY);
        }
      } else {
        LOGW("NET_CFG", "net_cfg_cmd_retry", redactPdpCredentials(command.c_str()).c_str(), line.c_str());
        if (!resendCurrentNetworkConfigCommand()) {
          changeState(SIM_STATE_READY);
        }
      }
    }
    return;
  }
  
  if (line.indexOf("READY") >= 0 && simState == SIM_STATE_INIT_CMDS) {
    LOGI("SIM", "sim_ready");
  }
  
  // 状态解析已移动到系统状态管理器
  // 只保留IP地址和PING响应的日志
  if (line.indexOf("+CGPADDR:") >= 0) {
    LOGI("IP", "ip_address", line.c_str());
  }
  
  if (line.indexOf("+CPING:") >= 0) {
    if (line.indexOf(",3,") >= 0) {
      LOGI("PING", "ping_done");
    } else {
      LOGD("PING", "ping_line", line.c_str());
    }
  }
}

enum class UartFrame { Pending, Line, Prompt, Overflow };

// Both UART owners finish the same partial line; switching to a synchronous AT
// command must not detach the suffix of a +CMTI/+CMT from its prefix.
static UartFrame nextUartFrame(bool allowPrompt) {
  // The completed line is borrowed until this call, so its storage can be
  // reused for the next PDU instead of growing a String byte-by-byte again.
  if (rxLineComplete) { rxBuffer = ""; rxLineComplete = false; }
  while (sim7670g.available()) {
    int byte = sim7670g.read();
    if (byte < 0) break;
    char c = static_cast<char>(byte);
    if (allowPrompt && c == '>' && rxBuffer.isEmpty()) return UartFrame::Prompt;
    if (c == '\n' || c == '\r') {
      if (rxBuffer.isEmpty()) continue;
      rxBuffer.trim();
      rxLineComplete = true;
      return UartFrame::Line;
    }
    if (rxBuffer.length() >= 1024 || !rxBuffer.concat(c)) return UartFrame::Overflow;
  }
  return UartFrame::Pending;
}

static void abandonUartTransaction() {
  // Ignore the rest of this stream until reinitialization drains the UART.
  // In particular, a suffix must never acknowledge a CMGR/CMGD or a new AT.
  waitingForResponse = false;
  simResetRequested = true;
  resetSmsInbox(); // revokes slot ownership and requests a fresh scan
}

void handleUartRx() {
  if (simResetRequested && !hasActiveModemTransaction()) return;
  for (;;) {
    UartFrame frame = nextUartFrame(false);
    if (frame == UartFrame::Overflow) abandonUartTransaction();
    if (frame != UartFrame::Line) return;
    if (!rxBuffer.isEmpty()) processLine(rxBuffer);
  }
}

void initSIM7670G() {
  pinMode(SIM7670G_PWR_PIN, OUTPUT);
  pinMode(SIM7670G_RESET_PIN, OUTPUT);

  rxBuffer = "";
  rxLineComplete = false;
  resetSmsInbox();
  
  sim7670g.begin(115200, SERIAL_8N1, SIM7670G_RX_PIN, SIM7670G_TX_PIN);
  sim7670g.setTimeout(120);
  
  while (sim7670g.available()) {
    sim7670g.read();
  }
  
  if (config.debug.atCommandEcho) {
    Serial.println("[INIT] 串口初始化完成: RX=" + String(SIM7670G_RX_PIN) + ", TX=" + String(SIM7670G_TX_PIN));
  }
  
  LOGI("SIM7670G", "sim_power_on_start");
  powerPulsePwrKey();
  changeState(SIM_STATE_WAIT_BOOT);
}

void simTask() {
  unsigned long tick = millis();
  bool commandExpired = simState == SIM_STATE_READY && waitingForResponse &&
                        millisElapsed(tick, cmdSendMs, 10000UL);
  if (smsInboxTimedOut() || commandExpired) {
    logManager.addLog(LOG_WARN, "SMS", "Modem transaction timed out; reinitializing");
    waitingForResponse = false;
    simResetRequested = true;
  }
  if (simResetRequested && !hasActiveModemTransaction()) {
    simResetRequested = false;
    initCmdIndex = 0;
    cmdRetryCount = 0;
    atRetryCount = 0;
    resetNetworkConfigQueue();
    networkManager.initNetwork();
    requestSMSFullScan();
    initSIM7670G();
    return;
  }
  switch (simState) {
    case SIM_STATE_IDLE:
      // 空闲状态，等待初始化
      break;
      
    case SIM_STATE_WAIT_BOOT:
      if (millisElapsed(millis(), stateStartMs, 20000UL)) {  // 20秒启动时间
        LOGI("SIM7670G", "sim_at_test_start");
        // 清空串口缓冲区
        rxBuffer = "";
        while (sim7670g.available()) {
          sim7670g.read();
        }
        changeState(SIM_STATE_WAIT_AT_OK);
        atRetryCount = 0;
        sendAT("AT");
      }
      break;
      
    case SIM_STATE_WAIT_AT_OK:
      // 检查超时或错误重试
      if ((!waitingForResponse && atRetryCount > 0) ||
          (waitingForResponse && millisElapsed(millis(), cmdSendMs, 3000UL))) {
        atRetryCount++;
        if (atRetryCount > 15) {
          LOGE("SIM7670G", "sim_at_test_fail_restart");
          atRetryCount = 0;
          changeState(SIM_STATE_IDLE);
          delay(2000);
          initSIM7670G();
          return;
        }
        LOGD("AT_RETRY", "sim_at_retry", String(atRetryCount).c_str());
        // 清空串口缓冲区
        rxBuffer = "";
        while (sim7670g.available()) {
          sim7670g.read();
        }
        delay(500);  // 稍微等待
        sendAT("AT");
      }
      break;
      
    case SIM_STATE_INIT_CMDS:
      if (initCmdIndex < INIT_CMD_COUNT) {
        if (!waitingForResponse) {
          // 发送下一条指令
          sendAT(initCmds[initCmdIndex]);
        } else if (millisElapsed(millis(), cmdSendMs, 3000UL)) {
          // 指令超时
          cmdRetryCount++;
          if (cmdRetryCount > 3) {
            LOGE("INIT", "init_cmd_timeout_skip", initCmds[initCmdIndex]);
            initCmdIndex++;
            cmdRetryCount = 0;
            waitingForResponse = false;
          } else {
            LOGW("INIT", "init_cmd_timeout_retry", initCmds[initCmdIndex]);
            sendAT(initCmds[initCmdIndex]);
          }
        }
      } else {
        // 所有初始化指令完成
        LOGI("SIM7670G", "sim_init_done");
        changeState(SIM_STATE_CONFIG_APN);
        sendNetworkConfig();
      }
      break;
      
    case SIM_STATE_CONFIG_APN:
      if (waitingForResponse && millisElapsed(millis(), cmdSendMs, 5000UL)) {
        String command = currentNetworkConfigCommand();
        cmdRetryCount++;
        if (cmdRetryCount > 3) {
          LOGW("NET_CFG", "net_cfg_cmd_timeout_skip", redactPdpCredentials(command.c_str()).c_str());
          waitingForResponse = false;
          cmdRetryCount = 0;
          if (!sendNextNetworkConfigCommand()) {
            changeState(SIM_STATE_READY);
          }
        } else {
          LOGW("NET_CFG", "net_cfg_cmd_timeout_retry", redactPdpCredentials(command.c_str()).c_str());
          waitingForResponse = false;
          if (!resendCurrentNetworkConfigCommand()) {
            changeState(SIM_STATE_READY);
          }
        }
      }
      break;
      
    case SIM_STATE_READY:
      // 模块就绪，更新系统状态
      {
        static unsigned long lastStatusUpdate = 0;
        uint32_t now = millis();
        
        if (millisElapsed(now, lastStatusUpdate, 30000UL)) { // 30秒更新一次
          systemStatus.updateStatus();
          lastStatusUpdate = now;
        }
        
        serviceSmsInbox();
      }
      break;
      
    default:
      LOGE("STATE", "sim_state_unknown", String(simState).c_str());
      changeState(SIM_STATE_IDLE);
      break;
  }
  
  // 定期输出状态信息用于调试
  static unsigned long lastDebugOutput = 0;
  uint32_t debugNow = millis();
  if (millisElapsed(debugNow, lastDebugOutput, 10000UL)) { // 每10秒输出一次
    String stateNames[] = {"IDLE", "POWER_ON", "WAIT_BOOT", "WAIT_AT_OK", "INIT_CMDS", "CONFIG_APN", "READY"};
    LOGI("SIM_STATUS", "sim_status",
         stateNames[simState].c_str(),
         (simState == SIM_STATE_READY) ? i18nGet("bool_yes") : i18nGet("bool_no"));
    lastDebugOutput = debugNow;
  }
}

void powerOnSIM7670G() {
  digitalWrite(SIM7670G_PWR_PIN, LOW);
  delay(1000);
  digitalWrite(SIM7670G_PWR_PIN, HIGH);
  delay(2000);
  Serial.println("SIM7670G电源控制完成");
}

String sendATCommand(const String& command) {
  if (manualATInProgress) {
    return "BUSY: AT in progress";
  }
  if (simState != SIM_STATE_READY) {
    return "ERROR: SIM not ready";
  }
  if (isModemBusyForStatus()) {
    return "BUSY: modem busy";
  }

  handleUartRx();
  if (isModemBusyForStatus()) return "BUSY: modem busy";
  manualATInProgress = true;
  LOGI("WEB_AT", "web_at_send", redactPdpCredentials(command.c_str()).c_str());
  
  sim7670g.println(command);
  sim7670g.flush();
  
  String response = "";
  waitForSmsExpected("OK", 3000UL, response);
  manualATInProgress = false;
  if (simResetRequested) return "ERROR: transaction timeout or overflow";
  return response;
}

String getATCommandDescription(const String& command) {
  if (command == "AT") return "基础连接测试";
  if (command == "AT+CPIN?") return "检查SIM卡状态";
  if (command == "AT+CMGF=0") return "设置短信PDU模式";
  if (command == "AT+CMGF=1") return "设置短信文本模式（不推荐）";
  if (command == "AT+CFUN=0") return "关闭射频";
  if (command == "AT+CFUN=1") return "打开全功能";
  if (command == "AT+CFUN=1,1") return "开启全功能并重启";
  if (command.startsWith("AT+QCFG=\"nwscanmode\"")) return "设置网络扫描模式";
  if (command.startsWith("AT+QCFG=\"nwscanseq\"")) return "设置扫描顺序";
  if (command.startsWith("AT+QCFG=\"iotopmode\"")) return "设置IoT操作模式";
  if (command == "AT+COPS=0") return "自动选择运营商";
  if (command == "AT+CNMI=2,1,0,0,0") return "新短信到达立即通知";
  if (command == "AT+CSCS=\"GSM\"") return "字符集";
  if (command == "AT+CMEE=2") return "启用详细错误报告";
  if (command == "AT+CREG=2") return "启用CS域注册状态URC";
  if (command == "AT+CGREG=2") return "启用GPRS注册状态URC";
  if (command == "AT+CEREG=2") return "启用LTE注册状态URC";
  if (command == "AT+CGREG?") return "查询GPRS注册状态";
  if (command == "AT+CEREG?") return "查询4G注册状态";
  if (command.startsWith("AT+CNMP=")) return "设置网络模式";
  if (command.startsWith("AT+CGDCONT=")) return "定义PDP上下文";
  if (command == "AT+CGACT=1,1") return "激活PDP上下文";
  if (command == "AT+CREG?") return "查询网络注册状态";
  if (command == "AT+CSQ") return "获取信号强度";
  if (command == "AT+COPS?") return "查询运营商信息";
  if (command == "AT+CGMI") return "获取制造商信息";
  if (command == "AT+CGMM") return "获取模块型号";
  if (command == "AT+CGMR") return "获取固件版本";
  if (command == "AT+CGSN") return "获取IMEI号码";
  if (command == "AT+CCID") return "获取SIM卡ICCID";
  if (command == "AT+CIMI") return "获取IMSI号码";
  if (command.startsWith("AT+CMGS=")) return "发送短信";
  if (command.startsWith("AT+CMGR=")) return "读取短信";
  if (command == "AT+CMGL=4") return "列出所有短信";
  if (command.startsWith("AT+CMGD=")) return "删除短信";
  if (command == "AT+CPMS?") return "查询短信存储状态";
  if (command == "AT+CGATT?") return "查询GPRS附着状态";
  if (command == "AT+CGACT?") return "查询PDP上下文状态";
  return "执行AT指令";
}



// 状态查询函数已移动到系统状态管理器
void resetSIMCheck() {
  LOGI("SIM", "sim_reset_check");
  simResetRequested = true;
}

ModemAsyncSubmitStatus queueAsyncATCommand(const String& command, uint32_t& jobIdOut) {
  jobIdOut = 0;
  if (!lockModemAsyncJobs()) return MODEM_ASYNC_SUBMIT_UNAVAILABLE;

  bool busy = modemAsyncWorkerActive ||
              (asyncATJob.active && !asyncATJob.complete) ||
              (asyncSMSJob.active && !asyncSMSJob.complete);
  if (busy) {
    unlockModemAsyncJobs();
    return MODEM_ASYNC_SUBMIT_BUSY;
  }

  asyncATJob.active = true;
  asyncATJob.running = false;
  asyncATJob.complete = false;
  asyncATJob.id = allocateModemAsyncJobId();
  asyncATJob.command = command;
  asyncATJob.response = "";
  jobIdOut = asyncATJob.id;
  unlockModemAsyncJobs();
  return MODEM_ASYNC_SUBMIT_ACCEPTED;
}

ModemAsyncSubmitStatus queueAsyncSMS(const String& phoneNumber, const String& message, uint32_t& jobIdOut) {
  jobIdOut = 0;
  if (!lockModemAsyncJobs()) return MODEM_ASYNC_SUBMIT_UNAVAILABLE;

  bool busy = modemAsyncWorkerActive ||
              (asyncATJob.active && !asyncATJob.complete) ||
              (asyncSMSJob.active && !asyncSMSJob.complete);
  if (busy) {
    unlockModemAsyncJobs();
    return MODEM_ASYNC_SUBMIT_BUSY;
  }

  asyncSMSJob.active = true;
  asyncSMSJob.running = false;
  asyncSMSJob.complete = false;
  asyncSMSJob.success = false;
  asyncSMSJob.id = allocateModemAsyncJobId();
  asyncSMSJob.phoneNumber = phoneNumber;
  asyncSMSJob.message = message;
  asyncSMSJob.error = "";
  jobIdOut = asyncSMSJob.id;
  unlockModemAsyncJobs();
  return MODEM_ASYNC_SUBMIT_ACCEPTED;
}

bool getAsyncATJobResult(uint32_t jobId, ModemAsyncJobResult& resultOut) {
  if (!lockModemAsyncJobs()) return false;
  uint32_t requestedId = jobId == 0 ? asyncATJob.id : jobId;
  if (!asyncATJob.active || asyncATJob.id != requestedId) {
    unlockModemAsyncJobs();
    return false;
  }

  resultOut.id = asyncATJob.id;
  resultOut.queued = !asyncATJob.running && !asyncATJob.complete;
  resultOut.running = asyncATJob.running;
  resultOut.complete = asyncATJob.complete;
  resultOut.success = asyncATJob.complete && !asyncATJob.response.startsWith("ERROR:");
  resultOut.response = asyncATJob.response;
  resultOut.error = "";
  unlockModemAsyncJobs();
  return true;
}

bool getAsyncSMSJobResult(uint32_t jobId, ModemAsyncJobResult& resultOut) {
  if (!lockModemAsyncJobs()) return false;
  uint32_t requestedId = jobId == 0 ? asyncSMSJob.id : jobId;
  if (!asyncSMSJob.active || asyncSMSJob.id != requestedId) {
    unlockModemAsyncJobs();
    return false;
  }

  resultOut.id = asyncSMSJob.id;
  resultOut.queued = !asyncSMSJob.running && !asyncSMSJob.complete;
  resultOut.running = asyncSMSJob.running;
  resultOut.complete = asyncSMSJob.complete;
  resultOut.success = asyncSMSJob.success;
  resultOut.response = "";
  resultOut.error = asyncSMSJob.error;
  unlockModemAsyncJobs();
  return true;
}

bool hasActiveModemAsyncJob() {
  if (!lockModemAsyncJobs()) return true;
  bool active = modemAsyncWorkerActive ||
                (asyncATJob.active && !asyncATJob.complete) ||
                (asyncSMSJob.active && !asyncSMSJob.complete);
  unlockModemAsyncJobs();
  return active;
}

bool isModemAsyncJobRunning() {
  return modemAsyncWorkerActive;
}

static void modemAsyncWorkerTask(void* parameter) {
  (void)parameter;
  watchdogManager.registerTask(xTaskGetCurrentTaskHandle());
  ModemAsyncJobType jobType = modemAsyncWorkerJobType;

  if (jobType == MODEM_ASYNC_JOB_AT) {
    String command;
    uint32_t jobId = 0;
    if (lockModemAsyncJobs(portMAX_DELAY)) {
      command = asyncATJob.command;
      jobId = asyncATJob.id;
      unlockModemAsyncJobs();
    }
    String response = sendATCommand(command);
    if (lockModemAsyncJobs(portMAX_DELAY)) {
      if (asyncATJob.id == jobId) {
        asyncATJob.response = response;
        asyncATJob.complete = true;
        asyncATJob.running = false;
      }
      unlockModemAsyncJobs();
    }
  } else if (jobType == MODEM_ASYNC_JOB_SMS) {
    String phoneNumber;
    String message;
    uint32_t jobId = 0;
    if (lockModemAsyncJobs(portMAX_DELAY)) {
      phoneNumber = asyncSMSJob.phoneNumber;
      message = asyncSMSJob.message;
      jobId = asyncSMSJob.id;
      unlockModemAsyncJobs();
    }
    bool success = simState == SIM_STATE_READY && sendSMS(phoneNumber, message);
    if (lockModemAsyncJobs(portMAX_DELAY)) {
      if (asyncSMSJob.id == jobId) {
        asyncSMSJob.success = success;
        asyncSMSJob.error = success ? "" : i18nGet(simState == SIM_STATE_READY ? "web_sms_send_fail" : "web_sim_not_ready");
        asyncSMSJob.complete = true;
        asyncSMSJob.running = false;
      }
      unlockModemAsyncJobs();
    }
  }

  if (lockModemAsyncJobs(portMAX_DELAY)) {
    modemAsyncRecoveryScanPending = true;
    modemAsyncWorkerJobType = MODEM_ASYNC_JOB_NONE;
    modemAsyncWorkerActive = false;
    modemAsyncWorkerTaskHandle = nullptr;
    unlockModemAsyncJobs();
  }
  watchdogManager.unregisterTask(xTaskGetCurrentTaskHandle());
  vTaskDelete(nullptr);
}

void processModemAsyncJobs() {
  if (!lockModemAsyncJobs(0)) return;
  if (modemAsyncWorkerActive) {
    unlockModemAsyncJobs();
    return;
  }
  if (modemAsyncRecoveryScanPending) {
    modemAsyncRecoveryScanPending = false;
    unlockModemAsyncJobs();
    requestSMSFullScan();
    return;
  }
  if (isModemBusyForStatus() || simResetRequested) {
    unlockModemAsyncJobs();
    return;
  }

  ModemAsyncJobType jobType = MODEM_ASYNC_JOB_NONE;
  if (asyncATJob.active && !asyncATJob.running && !asyncATJob.complete) {
    asyncATJob.running = true;
    jobType = MODEM_ASYNC_JOB_AT;
  } else if (asyncSMSJob.active && !asyncSMSJob.running && !asyncSMSJob.complete) {
    asyncSMSJob.running = true;
    jobType = MODEM_ASYNC_JOB_SMS;
  }

  if (jobType == MODEM_ASYNC_JOB_NONE) {
    unlockModemAsyncJobs();
    return;
  }

  // An arbitrary console command can change CPMS, overwrite slots or disable indications.
  if (jobType == MODEM_ASYNC_JOB_AT) invalidateSmsInboxContext();
  modemAsyncWorkerJobType = jobType;
  modemAsyncWorkerActive = true;
  unlockModemAsyncJobs();

  BaseType_t created = xTaskCreatePinnedToCore(
    modemAsyncWorkerTask,
    "sim_async",
    12288,
    nullptr,
    1,
    &modemAsyncWorkerTaskHandle,
    1
  );
  if (created != pdPASS) {
    if (lockModemAsyncJobs(portMAX_DELAY)) {
      if (jobType == MODEM_ASYNC_JOB_AT) {
        asyncATJob.response = "ERROR: worker_start_failed";
        asyncATJob.complete = true;
        asyncATJob.running = false;
      } else {
        asyncSMSJob.success = false;
        asyncSMSJob.error = "worker_start_failed";
        asyncSMSJob.complete = true;
        asyncSMSJob.running = false;
      }
      unlockModemAsyncJobs();
    }
    modemAsyncWorkerJobType = MODEM_ASYNC_JOB_NONE;
    modemAsyncWorkerActive = false;
    modemAsyncWorkerTaskHandle = nullptr;
  }
}

// 网络配置指令
void sendNetworkConfig() {
  pdpApnConfigured = false;
  pdpAuthConfigured = false;
  resetNetworkConfigQueue();

  // 设置运营商选择
  String operatorCmd;
  String defaultApn = "CMNET";
  int radioMode = config.network.radioMode;

  if (radioMode > 0) {
    String modeCmd = "AT+CNMP=" + String(radioMode);
    LOGI("NET_CFG", "net_cfg_set_radio", modeCmd.c_str());
    enqueueNetworkConfigCommand(modeCmd);
  }
  switch (config.network.operatorMode) {
    case 0: // 自动选网
      operatorCmd = "AT+COPS=0";
      LOGI("NET_CFG", "net_cfg_operator_auto");
      break;
    case 1: // 中国移动
      operatorCmd = "AT+COPS=1,2,\"46000\",7";
      LOGI("NET_CFG", "net_cfg_operator_cmcc");
      break;
    case 2: // 中国联通
      operatorCmd = "AT+COPS=1,2,\"46001\",7";
      LOGI("NET_CFG", "net_cfg_operator_cu");
      defaultApn = "3gnet";
      break;
    case 3: // 中国电信
      operatorCmd = "AT+COPS=1,2,\"46003\",7";
      LOGI("NET_CFG", "net_cfg_operator_ct");
      defaultApn = "ctnet";
      break;
    case 4: // 英国 giffgaff (O2)
      operatorCmd = "AT+COPS=0";
      LOGI("NET_CFG", "net_cfg_operator_giffgaff");
      defaultApn = "giffgaff.com";
      break;
    default:
      operatorCmd = "AT+COPS=0";
      break;
  }
  
  enqueueNetworkConfigCommand(operatorCmd);
  
  String apn = config.network.apn.isEmpty() ? defaultApn : config.network.apn;
  LOGI("NET_CFG", "net_cfg_apply", operatorCmd.c_str(), apn.c_str());

  if (isSafeAtField(apn.c_str(), apn.length())) {
    String apnCmd = "AT+CGDCONT=1,\"IP\",\"" + apn + "\"";
    enqueueNetworkConfigCommand(apnCmd);
  }
  std::string authCommand;
  if (buildPdpAuthCommand(config.network.apnUser.c_str(), config.network.apnPass.c_str(), authCommand)) {
    enqueueNetworkConfigCommand(authCommand.c_str());
  }

  cmdRetryCount = 0;
  waitingForResponse = false;
  if (!sendNextNetworkConfigCommand()) {
    LOGI("SIM7670G", "sim_network_ready");
    changeState(SIM_STATE_READY);
  }
}

// 网络测试已移动到系统状态管理器

static String hexByte(uint8_t value) {
  char buffer[3];
  snprintf(buffer, sizeof(buffer), "%02X", value);
  return String(buffer);
}

static void appendUtf16CodeUnitHex(String& outputHex, uint16_t codeUnit) {
  outputHex += hexByte((codeUnit >> 8) & 0xFF);
  outputHex += hexByte(codeUnit & 0xFF);
}

static bool appendUtf16BeHexFromUtf8(const String& text, String& outputHex) {
  outputHex = "";
  size_t charIndex = 0;
  while (charIndex < text.length()) {
    uint32_t codePoint = 0;
    if (!nextUtf8CodePoint(text.c_str(), text.length(), charIndex, codePoint)) return false;

    if (codePoint <= 0xFFFF) {
      appendUtf16CodeUnitHex(outputHex, static_cast<uint16_t>(codePoint));
    } else if (codePoint <= 0x10FFFF) {
      uint32_t adjusted = codePoint - 0x10000;
      uint16_t highSurrogate = 0xD800 | ((adjusted >> 10) & 0x3FF);
      uint16_t lowSurrogate = 0xDC00 | (adjusted & 0x3FF);
      appendUtf16CodeUnitHex(outputHex, highSurrogate);
      appendUtf16CodeUnitHex(outputHex, lowSurrogate);
    } else {
      appendUtf16CodeUnitHex(outputHex, 0xFFFD);
    }

  }
  return true;
}

static String encodeSmsAddressSemiOctets(const String& phoneNumber, String& digitsOut, bool& internationalOut) {
  digitsOut = "";
  internationalOut = phoneNumber.startsWith("+");
  for (int charIndex = 0; charIndex < phoneNumber.length(); charIndex++) {
    char value = phoneNumber.charAt(charIndex);
    if (value >= '0' && value <= '9') {
      digitsOut += value;
    }
  }

  String paddedDigits = digitsOut;
  if ((paddedDigits.length() % 2) != 0) {
    paddedDigits += "F";
  }

  String encoded = "";
  for (int digitIndex = 0; digitIndex < paddedDigits.length(); digitIndex += 2) {
    encoded += paddedDigits.charAt(digitIndex + 1);
    encoded += paddedDigits.charAt(digitIndex);
  }
  return encoded;
}

static bool buildSmsSubmitPdu(const String& phoneNumber, const String& message, String& pduOut, int& tpduLengthOut) {
  if (validateSmsInput(phoneNumber.c_str(), phoneNumber.length(), message.c_str(), message.length())) return false;
  String userDataHex;
  if (!appendUtf16BeHexFromUtf8(message, userDataHex)) return false;
  int userDataBytes = userDataHex.length() / 2;
  if (userDataBytes <= 0 || userDataBytes > 140) return false;

  String digits;
  bool international = false;
  String encodedAddress = encodeSmsAddressSemiOctets(phoneNumber, digits, international);
  if (digits.isEmpty()) return false;

  pduOut = "00";                         // SMSC: use modem default
  pduOut += "01";                        // SMS-SUBMIT, no validity period
  pduOut += "00";                        // TP-MR
  pduOut += hexByte(digits.length());     // TP-DA length in digits
  pduOut += international ? "91" : "81"; // TP-DA type
  pduOut += encodedAddress;
  pduOut += "00";                        // TP-PID
  pduOut += "08";                        // TP-DCS UCS2
  pduOut += hexByte(userDataBytes);       // TP-UDL in octets for UCS2
  pduOut += userDataHex;

  tpduLengthOut = (pduOut.length() / 2) - 1;
  return tpduLengthOut > 0;
}

static String compactAtResponse(String response) {
  response.replace('\r', ' ');
  response.replace('\n', ' ');
  while (response.indexOf("  ") >= 0) {
    response.replace("  ", " ");
  }
  response.trim();
  return response;
}

static bool collectSmsAtResponse(const char* command, unsigned long timeoutMs, String& responseOut) {
  responseOut = "";
  if (simResetRequested) return false;
  handleUartRx();
  if (isModemBusyForStatus()) return false;
  if (config.debug.atCommandEcho) {
    logManager.addLog(LOG_DEBUG, "AT_TX", command);
  }
  sim7670g.println(command);
  sim7670g.flush();

  return waitForSmsExpected("OK", timeoutMs, responseOut);
}

static String regStatForLog(bool gotStat, int stat) {
  return gotStat ? String(stat) : String("unknown");
}

static bool isRegisteredStat(int stat) {
  return stat == 1 || stat == 5;
}

static bool querySmsRegistrationForSend(String& detailOut) {
  String ceregResp;
  String cregResp;
  int epsStat = -1;
  int csStat = -1;
  bool gotEps = false;
  bool gotCs = false;

  if (collectSmsAtResponse("AT+CEREG?", 3000, ceregResp)) {
    gotEps = parseRegStatFromResponse(ceregResp, "+CEREG:", epsStat);
  }
  if (collectSmsAtResponse("AT+CREG?", 3000, cregResp)) {
    gotCs = parseRegStatFromResponse(cregResp, "+CREG:", csStat);
  }
  if (simResetRequested) return false;

  bool epsRegistered = gotEps && isRegisteredStat(epsStat);
  bool csRegistered = gotCs && isRegisteredStat(csStat);
  bool gotLiveStatus = gotEps || gotCs;
  SystemStatus cachedStatus = systemStatus.getStatus();
  bool cachedRegistered = cachedStatus.csRegistered || cachedStatus.epsRegistered;
  detailOut = "CEREG=";
  detailOut += regStatForLog(gotEps, epsStat);
  detailOut += ", CREG=";
  detailOut += regStatForLog(gotCs, csStat);
  if (!gotLiveStatus) {
    detailOut += ", cache=";
    detailOut += cachedRegistered ? "registered" : "not_registered";
    detailOut += ", CEREG_RESP=";
    detailOut += compactAtResponse(ceregResp);
    detailOut += ", CREG_RESP=";
    detailOut += compactAtResponse(cregResp);
    return cachedRegistered;
  }
  return epsRegistered || csRegistered;
}

static bool waitForSmsExpected(const char* expected, unsigned long timeoutMs, String& responseOut) {
  responseOut = "";
  unsigned long startTime = millis();
  bool sawExpected = strcmp(expected, "OK") == 0;
  bool waitingPrompt = strcmp(expected, ">") == 0;
  bool predatesCommand = !rxLineComplete && !rxBuffer.isEmpty();
  while (!millisElapsed(millis(), startTime, timeoutMs)) {
    UartFrame frame = nextUartFrame(waitingPrompt);
    if (frame == UartFrame::Overflow) break;
    if (frame == UartFrame::Prompt) {
      responseOut += '>';
      return true;
    }
    if (frame == UartFrame::Line) {
      const String& line = rxBuffer;
      bool oldLine = predatesCommand;
      predatesCommand = false;
      if (line.isEmpty() || processSmsUrc(line) || oldLine) continue;
      if (responseOut.length() + line.length() + 1 > MAX_SMS_BUFFER_SIZE ||
          !responseOut.concat(line) || !responseOut.concat('\n')) break;
      AtResult result = classifyAtResult(line.c_str());
      if (result == AtResult::Error) return false;
      if (line.startsWith(expected)) sawExpected = true;
      if (result == AtResult::Ok) return sawExpected;
      continue;
    }
    watchdogManager.feedWatchdog();
    delay(10);
  }
  abandonUartTransaction();
  return false;
}

static bool waitForSmsResponse(const char* command, const char* expected, unsigned long timeoutMs, String& responseOut) {
  if (simResetRequested) return false;
  handleUartRx();
  if (simResetRequested) return false;
  if (config.debug.atCommandEcho) {
    logManager.addLog(LOG_DEBUG, "AT_TX", command);
  }
  sim7670g.println(command);
  sim7670g.flush();
  return waitForSmsExpected(expected, timeoutMs, responseOut);
}

static bool waitForSmsPrompt(unsigned long timeoutMs, String& responseOut) {
  return waitForSmsExpected(">", timeoutMs, responseOut);
}

// 发送短信（UCS2 PDU模式）
bool sendSMS(const String& phoneNumber, const String& message) {
  LOGI("SMS_SEND", "sms_send_to", phoneNumber.c_str());
  
  if (simState != SIM_STATE_READY) {
    LOGE("SMS_SEND", "sms_send_sim_not_ready");
    return false;
  }
  if (smsSending || isModemBusyForStatus()) {
    LOGW("SMS_SEND", "sms_send_busy");
    return false;
  }

  String registrationDetail;
  if (!querySmsRegistrationForSend(registrationDetail)) {
    LOGE("SMS_SEND", "sms_send_no_service_detail", registrationDetail.c_str());
    return false;
  }
  LOGD("SMS_SEND", "sms_send_registration", registrationDetail.c_str());
  smsSending = true;

  String pdu;
  int tpduLength = 0;
  if (!buildSmsSubmitPdu(phoneNumber, message, pdu, tpduLength)) {
    LOGE("SMS_SEND", "sms_send_fail", "invalid_or_too_long_message");
    smsSending = false;
    return false;
  }

  String response;
  if (!waitForSmsResponse("AT+CMGF=0", "OK", 3000, response)) {
    String responseLog = compactAtResponse(response);
    LOGE("SMS_SEND", "sms_send_fail", responseLog.c_str());
    smsSending = false;
    return false;
  }

  String cmgsCmd = "AT+CMGS=" + String(tpduLength);
  if (config.debug.atCommandEcho) {
    logManager.addLog(LOG_DEBUG, "AT_TX", cmgsCmd);
  }
  sim7670g.println(cmgsCmd);
  sim7670g.flush();

  if (!waitForSmsPrompt(5000, response)) {
    if (response.isEmpty()) {
      LOGE("SMS_SEND", "sms_send_prompt_timeout");
    } else {
      String responseLog = compactAtResponse(response);
      LOGE("SMS_SEND", "sms_send_cmgs_fail", responseLog.c_str());
    }
    smsSending = false;
    return false;
  }

  if (config.debug.atCommandEcho) {
    String pduLog = "[sms pdu len=";
    pduLog += String(pdu.length());
    pduLog += "]";
    logManager.addLog(LOG_DEBUG, "AT_TX", pduLog);
  }
  sim7670g.print(pdu);
  sim7670g.write(0x1A); // Ctrl+Z
  sim7670g.flush();
  
  // 等待发送结果
  bool success = waitForSmsExpected("+CMGS:", 30000, response);
  if (success) {
    LOGI("SMS_SEND", "sms_send_success");
  } else if (response.isEmpty()) {
    LOGE("SMS_SEND", "sms_send_timeout");
  } else {
    String responseLog = compactAtResponse(response);
    LOGE("SMS_SEND", "sms_send_fail", responseLog.c_str());
  }

  smsSending = false;
  return success;
}

// ========== 系统状态管理功能 ==========

void SystemStatusManager::initStatus() {
  LOGI("STATUS", "status_init_cache");
  
  status.signalStrength = -999;
  status.simReady = false;
  status.clearRegistration();
  status.dataAttachmentKnown = status.dataAttached = false;
  status.operatorName = "Unknown";
  status.operatorCode = "Unknown";
  status.homeOperatorName = "Unknown";
  status.homeOperatorCode = "Unknown";
  status.networkType = "Unknown";
  status.lastUpdate = 0;
  status.initialized = true;
  
  if (simState == SIM_STATE_READY) {
    queryAllStatus();
  }
}

void SystemStatusManager::updateStatus() {
  if (simState != SIM_STATE_READY) {
    status.simReady = false;
    status.clearRegistration();
    status.dataAttachmentKnown = status.dataAttached = false;
    status.signalStrength = -999;
    return;
  }
  
  if (isModemBusyForStatus()) {
    if (config.debug.atCommandEcho) {
      LOGD("STATUS", "status_busy_skip");
    }
    return;
  }

  if (needsUpdate()) {
    queryAllStatus();
    status.lastUpdate = millis();
  }
}

void SystemStatusManager::refreshSignalOnly() {
  if (simState == SIM_STATE_READY && !isModemBusyForStatus()) {
    querySignalStrength();
  }
}

void SystemStatusManager::refreshAllStatus() {
  if (simState == SIM_STATE_READY) {
    if (isModemBusyForStatus()) {
      return;
    }
    queryAllStatus();
  } else {
    status.simReady = false;
    status.clearRegistration();
    status.dataAttachmentKnown = status.dataAttached = false;
    status.signalStrength = -999;
    status.lastUpdate = millis();
  }
}

SystemStatus SystemStatusManager::getStatus() {
  return status;
}

bool SystemStatusManager::needsUpdate() {
  if (!status.initialized) return true;
  
  // 使用配置的信号检查间隔，默认30秒
  unsigned long interval = (config.network.signalCheckInterval > 0) ? 
                          config.network.signalCheckInterval * 1000 : 30000;
  return millisElapsed(millis(), status.lastUpdate, interval);
}

void SystemStatusManager::queryAllStatus() {
  if (simState != SIM_STATE_READY) {
    if (config.debug.atCommandEcho) {
      LOGD("STATUS", "status_sim_not_ready_skip");
    }
    return;
  }
  if (isModemBusyForStatus()) {
    if (config.debug.atCommandEcho) {
      LOGD("STATUS", "status_busy_skip");
    }
    return;
  }
  
  querySignalStrength();
  querySIMStatus();
  queryNetworkStatus();
  queryDataStatus();
  queryOperatorInfo();
  
  status.lastUpdate = millis();
  
  if (config.debug.atCommandEcho) {
    LOGD("STATUS", "status_update",
         String(status.signalStrength).c_str(),
         status.operatorName.c_str(),
         status.networkType.c_str());
  }
}

static bool queryStatusResponse(const char* command, String& response) {
  response = sendATCommand(command);
  response.trim();
  String terminal = response.substring(response.lastIndexOf('\n') + 1);
  terminal.trim();
  return classifyAtResult(terminal.c_str()) == AtResult::Ok;
}

void SystemStatusManager::querySignalStrength() {
  if (simState != SIM_STATE_READY) return;
  String response;
  if (!queryStatusResponse("AT+CSQ", response)) return;
  int prefix = response.indexOf("+CSQ:");
  if (prefix < 0) return;
  int start = prefix + 5;
  int comma = response.indexOf(',', start);
  if (comma > start) {
    int rssi = response.substring(start, comma).toInt();
    if (rssi != 99) {
      status.signalStrength = -113 + (rssi * 2);
    } else if (!status.csRegistered && !status.epsRegistered) {
      status.signalStrength = -999;
    }
  }
}

void SystemStatusManager::querySIMStatus() {
  status.simReady = (simState == SIM_STATE_READY);
  if (status.simReady && (status.homeOperatorCode == "Unknown" || status.homeOperatorCode.isEmpty())) {
    String response;
    if (!queryStatusResponse("AT+CIMI", response)) return;
    String digits = extractImsiFromResponse(response);
    String code = extractHomeOperatorCodeFromImsi(digits);
    if (!code.isEmpty() && code != "Unknown") {
      status.homeOperatorCode = code;
      status.homeOperatorName = mapOperatorName(code);
    }
  }
}

void SystemStatusManager::queryNetworkStatus() {
  if (simState != SIM_STATE_READY) {
    status.clearRegistration();
    return;
  }
  
  int epsStat = -1;
  int csStat = -1;
  bool gotEps = false;
  bool gotCs = false;

  String response;
  if (queryStatusResponse("AT+CEREG?", response)) {
    gotEps = parseRegStatFromResponse(response, "+CEREG:", epsStat);
  }
  if (queryStatusResponse("AT+CREG?", response)) {
    gotCs = parseRegStatFromResponse(response, "+CREG:", csStat);
  }

  if (gotEps) {
    status.epsRegistered = isRegisteredStat(epsStat);
    status.epsRoaming = epsStat == 5;
  }
  if (gotCs) {
    status.csRegistered = isRegisteredStat(csStat);
    status.csRoaming = csStat == 5;
  }
  if (gotEps || gotCs) {
    status.networkConnected = status.epsRegistered || status.csRegistered;
    status.isRoaming = status.epsRoaming || status.csRoaming;
  } else if (config.debug.atCommandEcho) {
    LOGD("STATUS", "status_no_reg_keep");
  }
}

void SystemStatusManager::queryDataStatus() {
  if (simState != SIM_STATE_READY) {
    status.dataAttachmentKnown = status.dataAttached = false;
    return;
  }
  String response;
  if (!queryStatusResponse("AT+CGATT?", response)) return;
  ObservedDataState observation = parseDataObservation(response.c_str(), DataQuery::Attachment);
  if (observation != ObservedDataState::Unknown) {
    status.dataAttached = observation == ObservedDataState::On;
    status.dataAttachmentKnown = true;
  }
}

void SystemStatusManager::queryOperatorInfo() {
  if (simState != SIM_STATE_READY) {
    status.operatorName = "Unknown";
    status.operatorCode = "Unknown";
    status.networkType = "Unknown";
    return;
  }
  String response;
  if (!queryStatusResponse("AT+COPS?", response)) return;
  int lineStart = response.indexOf("+COPS:");
  if (lineStart < 0) return;
  int lineEnd = response.indexOf('\n', lineStart);
  String fields = response.substring(lineStart + 6, lineEnd >= 0 ? lineEnd : response.length());
  fields.trim();
  int firstComma = fields.indexOf(',');
  int secondComma = (firstComma >= 0) ? fields.indexOf(',', firstComma + 1) : -1;
  int thirdComma = (secondComma >= 0) ? fields.indexOf(',', secondComma + 1) : -1;
  String formatStr = (secondComma > firstComma && firstComma >= 0) ? fields.substring(firstComma + 1, secondComma) : "";
  formatStr.trim();
  int format = formatStr.toInt();
  String oper = (secondComma >= 0)
    ? fields.substring(secondComma + 1, thirdComma >= 0 ? thirdComma : fields.length())
    : "";
  oper.trim();
  if (oper.length() >= 2 && oper.charAt(0) == '"' && oper.charAt(oper.length() - 1) == '"') {
    oper = oper.substring(1, oper.length() - 1);
  }
  if (!oper.isEmpty()) {
    status.operatorName = mapOperatorName(oper);
    bool numeric = true;
    for (size_t charIndex = 0; charIndex < oper.length(); charIndex++) {
      char value = oper.charAt(charIndex);
      if (value < '0' || value > '9') {
        numeric = false;
        break;
      }
    }
    if (format == 2 && numeric) {
      status.operatorCode = oper;
      status.operatorName = mapOperatorName(oper);
    } else if (numeric) {
      status.operatorCode = oper;
    }
  }

  if (thirdComma >= 0) {
    String actStr = fields.substring(thirdComma + 1);
    actStr.trim();
    int actVal = actStr.toInt();
    if (actVal == 7) {
      status.networkType = "4G";
    } else if (actVal == 2) {
      status.networkType = "3G";
    } else if (actVal == 0 || actVal == 1) {
      status.networkType = "2G";
    }
  }
}
