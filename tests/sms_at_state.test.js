const fs = require('node:fs');
const path = require('node:path');
const assert = require('node:assert/strict');
const { extractFunction, runCpp } = require('./host_cpp');
const root = path.join(__dirname, '../sms_forwarder_esp32s3_sim7670g/src');
const source = fs.readFileSync(path.join(root, 'sim7670g_manager.cpp'), 'utf8');
const handler = fs.readFileSync(path.join(root, 'sms_handler.cpp'), 'utf8');
const configLogs = source.split('\n').filter(line => line.includes('"net_cfg_cmd_'));
assert.equal(configLogs.length, 5);
for (const line of configLogs) assert.ok(line.includes('redactPdpCredentials(command.c_str())'), line);

// Run the actual READY scheduler, UART parser, synchronous URC demux and inbox module.
runCpp(String.raw`
#include <cassert>
#include <deque>
#include <iostream>
#include "${path.join(root, 'sms_inbox.h')}"
#include "${path.join(root, 'pdp_auth.h')}"
#define SIM7670G_MANAGER_H
#define CONFIG_MANAGER_H
#define LOG_MANAGER_H
#define LOGI(...) ((void)0)
#define LOGD(...) ((void)0)
#define LOGW(...) ((void)0)
#define LOGE(...) ((void)0)
enum {LOG_DEBUG, LOG_WARN};
enum {SIM_STATE_IDLE, SIM_STATE_POWER_ON, SIM_STATE_WAIT_BOOT, SIM_STATE_WAIT_AT_OK,
      SIM_STATE_INIT_CMDS, SIM_STATE_CONFIG_APN, SIM_STATE_READY};
enum {DATA_POLICY_ALWAYS_OFF};
struct { void addLog(int, const char*, const String&) {} } logManager;
struct { void println(const String&) {} } Serial;
struct { void updateStatus() {} } systemStatus;
struct { void initNetwork() {} } networkManager;
struct { void feedWatchdog() {} } watchdogManager;
struct { struct { bool atCommandEcho = false; } debug; struct { int dataPolicy = 0; } network; } config;
struct {
  std::string input, afterSend;
  std::deque<String> commands;
  int available() { return input.size(); }
  char read() { char c = input[0]; input.erase(0, 1); return c; }
  void println(const String& command) { commands.push_back(command); input += afterSend; afterSend.clear(); }
  void flush() {}
} sim7670g;
uint32_t tick = 0, stateStartMs = 0, cmdSendMs = 0;
uint32_t millis() { return tick; }
void delay(uint32_t duration) { tick += duration; }
int simState = SIM_STATE_READY, atRetryCount = 0, cmdRetryCount = 0, initCmdIndex = 0;
const char* initCmds[] = {"AT+CMGF=0", "AT+CNMI=2,1,0,0,0"};
const int INIT_CMD_COUNT = 2, MAX_SMS_BUFFER_SIZE = 10240;
bool waitingForResponse = false, manualATInProgress = false, smsSending = false, simResetRequested = false;
bool modemAsyncWorkerActive = false, pdpApnConfigured = false, pdpAuthConfigured = false;
enum {MODEM_ASYNC_JOB_NONE, MODEM_ASYNC_JOB_AT};
int modemAsyncWorkerJobType = MODEM_ASYNC_JOB_NONE;
String rxBuffer;
bool rxLineComplete = false;
void changeState(int state) { simState = state; }
void initSIM7670G() { rxLineComplete = false; rxBuffer = ""; sim7670g.input.clear(); resetSmsInbox(); simState = SIM_STATE_WAIT_BOOT; }
void sendNetworkConfig() { simState = SIM_STATE_READY; }
void resetNetworkConfigQueue() {}
String netCmd;
int nextNet=0, retriedNet=0;
String currentNetworkConfigCommand() { return netCmd; }
bool sendNextNetworkConfigCommand() { ++nextNet; return false; }
bool resendCurrentNetworkConfigCommand() { ++retriedNet; return true; }
bool isModemAvailableForMaintenance();
const String pdu = "000005912143F50000000000000000000AE3B0B9002AD00BA03F";
constexpr SmsBank sm = SmsBank::SM, me = SmsBank::ME;
std::vector<SmsSlot> accepted;
int direct = 0, scansFinished = 0;
bool admissionReady = true;
void handleStoredPdu(const String& data, SmsSlot slot) {
  assert(data == pdu && slot.valid());
  if (admissionReady) { accepted.push_back(slot); queueSMSDelete(slot); }
  else requestSMSFullScan();
}
void finishMultipartScan() { scansFinished++; }
void forgetMultipartSlot(SmsSlot) {}
void forgetMultipartSlots() {}
void storePendingCMTSMS(const String& data) { assert(data == pdu); ++direct; }
void processPendingCMTSMS() {}
${extractFunction(handler, 'bool validatePduLength(')}
#include "${path.join(root, 'sms_inbox.cpp')}"
${source.slice(source.indexOf('enum class UartFrame'), source.indexOf('void handleUartRx()'))}
${['static bool hasActiveModemTransaction()', 'static bool isModemBusyForStatus()', 'bool isModemAvailableForMaintenance()',
  'void sendAT(const char *cmd)', 'static void processLine(const String& line)', 'void handleUartRx()', 'void simTask()',
  'static bool waitForSmsExpected(const char* expected, unsigned long timeoutMs, String& responseOut) {',
  'String sendATCommand(const String& command) {']
  .map(sig => extractFunction(source, sig)).join('\n')}

void expect(const char* cmd) {
  if (sim7670g.commands.empty() || sim7670g.commands.front() != cmd) {
    std::cerr << "Expected " << cmd << " got " << (sim7670g.commands.empty() ? "<none>" : sim7670g.commands.front().c_str()) << std::endl;
    std::abort();
  }
  sim7670g.commands.pop_front();
}
void step(const char* cmd) { simTask(); expect(cmd); assert(sim7670g.commands.empty()); }
void quiet() { simTask(); assert(sim7670g.commands.empty()); }
void counts(int n) { processLine("+CPMS: " + String(n) + ",10,0,10,0,10"); processLine("OK"); }
void goodCnmi() { processLine("+CNMI: 2, 1, 0, 0, 0"); processLine("OK"); assert(smsReceptionConfirmed()); }
void message() { processLine("+CMGR: 0,,25"); processLine(pdu); processLine("OK"); }
void notify(const char* bank, int i) { processLine(String("+CMTI: \"") + bank + "\"," + String(i)); }
void bootScan() {
  step("AT+CPMS=\"SM\"");
  counts(0); expect("AT+CPMS=\"ME\""); counts(0);
  assert(!smsInboxBusy());
}
int main() {
  simState=SIM_STATE_CONFIG_APN; netCmd="AT+CNMP=2"; waitingForResponse=true;
  processLine("ERROR");
  assert(nextNet==1 && !retriedNet && simState==SIM_STATE_READY && !cmdRetryCount);
  simState=SIM_STATE_CONFIG_APN; netCmd="AT+CGAUTH=1,0"; waitingForResponse=true;
  processLine("+CME ERROR: Last PDN disconnection not allowed"); // not a CGACT write: do not swallow
  assert(nextNet==1 && retriedNet==1 && !pdpAuthConfigured && simState==SIM_STATE_CONFIG_APN);
  processLine("OK"); // the fake retry did not issue an actual write and must not set the flag
  assert(!pdpAuthConfigured); simState=SIM_STATE_READY; cmdRetryCount=0;
  for (bool* owner : {&waitingForResponse, &manualATInProgress, &smsSending, &simResetRequested, &modemAsyncWorkerActive}) {
    *owner = true;
    assert(!isModemAvailableForMaintenance() && !checkAllSMS());
    *owner = false;
  }
  simState = SIM_STATE_INIT_CMDS;
  step("AT+CMGF=0"); processLine("OK");
  for (int i = 0; i < 4; ++i) { step("AT+CNMI=2,1,0,0,0"); processLine("ERROR"); }
  quiet(); // init retries exhausted; registration/READY independent of SMS setup
  assert(simState == SIM_STATE_READY && !smsReceptionConfirmed());
  step("AT+CNMI?"); processLine("+CNMI: 2,0,0,0,0"); processLine("OK"); expect("AT+CNMI=2,1,0,0,0");
  assert(!checkAllSMS()); processLine("ERROR");
  bootScan(); quiet();
  tick = 30000;
  smsSending = true; quiet(); smsSending = false; // BUSY does not consume interval
  step("AT+CNMI?"); processLine("ERROR"); expect("AT+CNMI=2,1,0,0,0"); processLine("OK"); expect("AT+CNMI?");
  processLine("+CNMI: 2,0,0,0,0"); processLine("OK"); quiet(); // no immediate repair loop
  tick += 30000;
  step("AT+CNMI?"); processLine("OK"); expect("AT+CNMI=2,1,0,0,0"); processLine("ERROR");
  bootScan(); // catch-up despite no +CMTI
  tick += 30000; step("AT+CNMI?"); processLine("+CNMI: 0,0,0,0,0"); processLine("OK");
  expect("AT+CNMI=2,1,0,0,0"); processLine("OK"); expect("AT+CNMI?"); goodCnmi();

  // Same index in two physical banks: never use the other bank's current CPMS setting.
  notify("SM", 0); notify("SM", 0); notify("ME", 0); tick += 5000;
  step("AT+CPMS=\"SM\""); processLine("OK"); step("AT+CMGR=0");
  processLine("+CMT: ,25"); processLine(pdu); assert(direct == 1); message();
  assert((accepted == std::vector<SmsSlot>{{sm,0}}));
  step("AT+CMGD=0"); processLine("+CMS ERROR: 321");
  notify("SM", 0); tick += 8000;
  step("AT+CPMS=\"ME\""); processLine("OK"); step("AT+CMGR=0"); message();
  step("AT+CMGD=0"); processLine("+CME ERROR: 10"); // ambiguous: rescan, never a naked retry
  tick += 5000; step("AT+CPMS=\"SM\""); processLine("OK"); step("AT+CMGR=0"); message();
  assert((accepted == std::vector<SmsSlot>{{sm,0},{me,0},{sm,0}}));
  notify("SM", 0); // invalidate already queued delete
  quiet(); tick += 5000; step("AT+CMGR=0");
  processLine("+CMGR: 0,,25"); processLine(pdu); notify("SM",0); processLine("OK");
  assert(accepted.size() == 3); tick += 5000; step("AT+CMGR=0"); message();
  step("AT+CMGD=0"); notify("SM", 0); processLine("+CMS ERROR: invalid memory index");
  tick += 5000; step("AT+CNMI?"); goodCnmi(); step("AT+CMGR=0"); admissionReady = false; message(); admissionReady = true;
  assert(accepted.size() == 4); // no CMGD for unreadmitted data

  // Sparse scans use 0..capacity; only an acknowledged, bank-qualified CPMS can start CMGR.
  assert(checkAllSMS()); expect("AT+CPMS=\"SM\""); assert(!checkAllSMS());
  processLine("OK"); expect("AT+CPMS?"); // modem returned bare OK; query must confirm name
  processLine("+CPMS: \"ME\",1,10,\"SM\",0,10,\"SM\",0,10"); processLine("OK");
  expect("AT+CPMS=\"ME\""); counts(1);
  for (int i = 0; i <= 10; ++i) {
    expect(("AT+CMGR=" + String(i)).c_str());
    if (i < 10) processLine("+CMS ERROR: 321"); else message();
  }
  assert(!smsInboxBusy() && (accepted.back() == SmsSlot{me,10}));
  // Unknown aggregate memory cannot authorize a physical delete.
  notify("MT", 10); quiet();
  for (const char* bad : {"+CMTI:", "+CMTI: \"SM\",", "+CMTI: \"SM\",bad", "+CMTI: \"SM\",-1", "+CMTI: \"SM\",2147483648"}) processLine(bad);
  processLine("+CMGL: 0,0,,25"); quiet(); // unsolicited list never steals the UART
  queueSMSDelete({sm,4}); step("AT+CPMS=\"SM\"");
  sim7670g.input = "OK\r\n+CMTI: \"SM\",4\r\n"; handleUartRx(); tick += 5000;
  // A periodic CNMI query may be due; it is serialized too.
  simTask(); if (!sim7670g.commands.empty() && sim7670g.commands.front() == "AT+CNMI?") { expect("AT+CNMI?"); goodCnmi(); simTask(); }
  expect("AT+CMGR=4"); processLine("+CMS ERROR: 321");
  notify("ME",4); tick += 5000; step("AT+CPMS=\"ME\""); processLine("ERROR"); quiet();

  // Without a fresh indication an ambiguous delete must also go through admission again.
  resetSmsInbox(); noteSmsInitCommand(initCmds[0]); step("AT+CNMI?"); goodCnmi(); bootScan();
  notify("ME",4); tick += 5000; step("AT+CMGR=4"); message();
  step("AT+CMGD=4"); processLine("+CMS ERROR: 500"); tick += 10000; quiet();
  tick += 45000; step("AT+CNMI?"); goodCnmi(); step("AT+CPMS=\"SM\""); counts(1);
  expect("AT+CMGR=0"); processLine("+CMGR: 2,,25"); processLine(pdu); processLine("OK"); // outgoing, not ours
  expect("AT+CPMS=\"ME\""); counts(1);
  for (int i = 0; i < 4; ++i) { expect(("AT+CMGR=" + String(i)).c_str()); processLine("+CMS ERROR: 321"); }
  expect("AT+CMGR=4"); const auto before = accepted.size(); message(); assert(accepted.size() == before + 1);
  step("AT+CMGD=4"); processLine("OK"); quiet();

  String response;
  const std::string indication = "+CMTI: \"SM\",0";
  for (size_t split = 0; split <= indication.size(); ++split) {
    resetSmsInbox(); scanRequested = false;
    sim7670g.input = indication.substr(0, split);
    sim7670g.afterSend = indication.substr(split) + "\r\n+CSQ: 20,99\r\nOK\r\n";
    assert(sendATCommand("AT+CSQ") == "+CSQ: 20,99\nOK\n"); expect("AT+CSQ");
    assert(reads.count == 1 && (reads.slots[0] == SmsSlot{sm,0}) && !scanRequested);
  }
  sim7670g.input = "+CM"; sim7670g.afterSend = "T: ,25\r\n" + pdu + "\r\nOK\r\n";
  assert(sendATCommand("AT") == "OK\n" && direct == 2); expect("AT");
  sim7670g.input = "O"; sim7670g.afterSend = "K\r\nERROR\r\n";
  assert(sendATCommand("AT") == "ERROR\n"); expect("AT"); // stale partial terminal is not this command's OK
  // An entire direct header read by the idle owner claims the UART until its PDU arrives.
  sim7670g.input = "+CMT: ,25\r\n" + pdu.substring(0, 9);
  assert(sendATCommand("AT").startsWith("BUSY:") && sim7670g.commands.empty());
  sim7670g.input = pdu.substring(9) + "\r\n"; handleUartRx(); assert(direct == 3);
  sim7670g.input = "\r\n+CMTI: \"SM\",22\r\n+CMGS: 7\r\nOK\r\n";
  assert(waitForSmsExpected("+CMGS:",50,response) && response.indexOf("CMTI") < 0 && response.indexOf("+CMGS") >= 0);
  sim7670g.input = "+CMS ERROR: 500\r\n"; assert(!waitForSmsExpected("OK",50,response));
  sim7670g.input = "> "; assert(waitForSmsExpected(">",50,response));
  sim7670g.input = std::string(1025, 'x') + "+CMTI: \"SM\",5\r\nOK\r\n";
  assert(!waitForSmsExpected("OK",50,response) && simResetRequested && scanRequested);
  handleUartRx(); assert(reads.count == 0); quiet(); simState = SIM_STATE_READY;
  sim7670g.input = std::string(1025, 'x') + "OK\r\n+CMTI: \"SM\",5\r\n";
  assert(sendATCommand("AT").startsWith("BUSY:") && simResetRequested && sim7670g.commands.empty());
  handleUartRx(); assert(reads.count == 0); quiet(); simState = SIM_STATE_READY;
  tick = UINT32_MAX-10; sim7670g.input.clear(); assert(!waitForSmsExpected("OK",50,response) && simResetRequested);
  quiet(); assert(!smsReceptionConfirmed() && simState == SIM_STATE_WAIT_BOOT);
  simState = SIM_STATE_READY; step("AT+CMGF=0"); processLine("OK"); expect("AT+CNMI?");
  assert(!checkAllSMS()); tick += 10001; quiet(); assert(simState == SIM_STATE_WAIT_BOOT);
  std::cout << "SMS bank ownership, slot reuse, CNMI repair, scans and UART arbitration passed.\n";
}
`);
