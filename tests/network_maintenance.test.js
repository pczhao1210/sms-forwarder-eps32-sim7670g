const fs = require('node:fs');
const path = require('node:path');
const { extractFunction, runCpp } = require('./host_cpp');
const root = path.join(__dirname, '../sms_forwarder_esp32s3_sim7670g/src');
const source = fs.readFileSync(path.join(root, 'network_manager.cpp'), 'utf8');
const header = fs.readFileSync(path.join(root, 'network_manager.h'), 'utf8');
const web = fs.readFileSync(path.join(root, 'web_server.cpp'), 'utf8');
const types = header.slice(header.indexOf('struct NetworkInfo'), header.indexOf('extern SMSNetworkManager'))
  .replace('private:', 'public:');
const globals = source.slice(source.indexOf('bool SMSNetworkManager::last_roaming_status'),
  source.indexOf('static void deferNetworkMaintenance'));
const signatures = [
  'static void deferNetworkMaintenance()',
  'static bool deferIfModemBusy(',
  'static String terminalAtLine(',
  'static bool responseHasOk(',
  'static bool isLastPdnRefusal(',
  'static bool isCidActiveCounterError(',
  'static bool queryDataStateSnapshot(',
  'static bool hasOperatorInfo(',
  'ObservedDataState SMSNetworkManager::cid1State()',
  'bool SMSNetworkManager::activationAllowed(',
  'void SMSNetworkManager::initNetwork()',
  'NetworkInfo SMSNetworkManager::getNetworkInfo()',
  'bool SMSNetworkManager::detectRoaming()',
  'bool SMSNetworkManager::setDataConnection(',
  'void SMSNetworkManager::checkNetworkStatus()',
];
runCpp(`
#include <Arduino.h>
#include <ArduinoJson.h>
#include <cassert>
#include <deque>
#include <iostream>
#include "${path.join(root, 'millis_utils.h')}"
#include "${path.join(root, 'network_policy.h')}"
#include "${path.join(root, 'at_response.h')}"
std::vector<String> errors, info, debug, warnings;
#define LOGE(tag, key, ...) errors.push_back(key)
#define LOGW(tag, key, ...) warnings.push_back(key)
#define LOGI(tag, key, ...) info.push_back(key)
#define LOGD(tag, key, ...) debug.push_back(key)
const int LOG_WARN = 1;
struct { void addLog(int, const char*, const char*) {} } logManager;
uint32_t tick = 60000;
uint32_t millis() { return tick; }
enum { SIM_STATE_READY, SIM_STATE_IDLE };
int simState = SIM_STATE_READY;
bool busy = false, pdpReady = true, busyOnStatus = false;
bool isModemAvailableForMaintenance() { return simState == SIM_STATE_READY && !busy; }
bool isPdpConfigurationReady() { return pdpReady; }
struct {
  struct {
    int signalCheckInterval = 30, dataPolicy = DATA_POLICY_ALWAYS_OFF;
    bool autoDisableDataRoaming = true, allowSmsDataRoaming = false, roamingAlertEnabled = false;
  } network;
} config;
struct SystemStatus {
  String operatorCode = "23410", homeOperatorCode = "23410";
  String operatorName = "carrier", homeOperatorName = "carrier", networkType = "4G";
  int signalStrength = -70;
  bool csRegistered = true, epsRegistered = true, isRoaming = false, networkConnected = true;
  bool dataAttached = true, dataAttachmentKnown = true;
};
struct {
  SystemStatus status;
  int updates = 0;
  void updateStatus() { updates++; if (busyOnStatus) busy = true; }
  SystemStatus getStatus() { return status; }
} systemStatus;
std::deque<String> responses;
std::vector<String> commands;
String sendATCommand(const String& command) {
  assert(!busy);
  assert(!responses.empty());
  commands.push_back(command);
  String response = responses.front();
  responses.pop_front();
  return response;
}
${types}
${globals}
bool SMSNetworkManager::sendRoamingAlert(const NetworkInfo&) { return true; }
${signatures.map(signature => extractFunction(source, signature)).join('\n')}
SMSNetworkManager networkManager;
${extractFunction(web, 'static void addCellularDataStatus(')}
void reset() {
  SMSNetworkManager::initNetwork();
  busy = false;
  busyOnStatus = false;
  pdpReady = true;
  simState = SIM_STATE_READY;
  tick = 60000;
  config.network.dataPolicy = DATA_POLICY_ALWAYS_OFF;
  config.network.autoDisableDataRoaming = true;
  config.network.allowSmsDataRoaming = false;
  systemStatus.status = {};
  SMSNetworkManager::detectRoaming(); // most cases start on an already registered modem
  systemStatus.updates = 0;
  commands.clear();
  responses.clear();
  errors.clear();
  warnings.clear();
  info.clear();
  debug.clear();
}
int main() {
  using State = ObservedDataState;
  reset();
  busy = true;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.empty() && errors.empty() && networkMaintenanceDeferred);
  assert(systemStatus.updates == 0 && lastNetworkCheckMs == 0);
  auto logs = debug.size();
  SMSNetworkManager::checkNetworkStatus();
  assert(debug.size() == logs);
  busy = false;
  responses = {"OK"};
  tick += 999;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.empty());
  tick++;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands == std::vector<String>{"AT+CGACT=0,1"});
  assert(SMSNetworkManager::dataConnectionState == State::Off);
  assert(!networkMaintenanceDeferred && errors.empty());
  tick += 29999;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.size() == 1 && systemStatus.updates == 1);

  reset();
  busy = true;
  SMSNetworkManager::checkNetworkStatus();
  logs = debug.size();
  for (int attempt = 0; attempt < 3; attempt++) {
    tick += 1000;
    SMSNetworkManager::checkNetworkStatus();
    assert(commands.empty() && errors.empty() && debug.size() == logs);
  }
  simState = SIM_STATE_IDLE;
  tick += 1000;
  SMSNetworkManager::checkNetworkStatus();
  logs = debug.size();
  SMSNetworkManager::checkNetworkStatus();
  assert(debug.size() == logs);
  busy = false;
  simState = SIM_STATE_READY;
  responses = {"OK"};
  tick += 1000;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.size() == 1 && !networkMaintenanceDeferred);

  reset();
  SMSNetworkManager::dataConnectionState = State::On;
  busy = true;
  assert(!SMSNetworkManager::setDataConnection(false));
  assert(commands.empty() && SMSNetworkManager::dataConnectionState == State::On);
  busy = false;
  responses = {"BUSY: modem busy"};
  assert(!SMSNetworkManager::setDataConnection(false));
  assert(commands.size() == 1 && errors.empty() && SMSNetworkManager::dataConnectionState != State::Unknown);
  tick += 1000;
  responses = {"OK"};
  SMSNetworkManager::checkNetworkStatus();
  assert(SMSNetworkManager::dataConnectionState == State::Off && !networkMaintenanceDeferred);

  reset();
  config.network.dataPolicy = DATA_POLICY_ALWAYS_ON;
  responses = {"OK", "BUSY: AT in progress"};
  assert(!SMSNetworkManager::setDataConnection(true));
  assert((commands == std::vector<String>{"AT+CGATT=1", "AT+CGACT=1,1"}));
  assert(errors.empty() && SMSNetworkManager::dataConnectionState == State::Unknown && networkMaintenanceDeferred);
  config.network.dataPolicy = DATA_POLICY_ALWAYS_OFF;
  responses = {"OK"};
  tick += 1000;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.back() == "AT+CGACT=0,1" && commands.size() == 3);

  reset();
  config.network.dataPolicy = DATA_POLICY_ALWAYS_ON;
  responses = {"BUSY: modem busy"};
  assert(!SMSNetworkManager::setDataConnection(true));
  assert(commands == std::vector<String>{"AT+CGATT=1"});
  assert(errors.empty() && networkMaintenanceDeferred);
  reset();
  responses = {"ERROR", "BUSY: modem busy"};
  assert(!SMSNetworkManager::setDataConnection(false));
  assert((commands == std::vector<String>{"AT+CGACT=0,1", "AT+CGATT?"}));
  assert(errors.empty() && networkMaintenanceDeferred);
  reset();
  responses = {"ERROR", "+CGATT: 1\\r\\nOK", "BUSY: modem busy"};
  assert(!SMSNetworkManager::setDataConnection(false));
  assert(commands.size() == 3 && errors.empty() && networkMaintenanceDeferred);

  reset();
  config.network.dataPolicy = DATA_POLICY_ALWAYS_ON;
  SMSNetworkManager::dataConnectionState = State::On;
  responses = {"BUSY: modem busy"};
  SMSNetworkManager::checkNetworkStatus();
  assert(commands == std::vector<String>{"AT+CGATT?"});
  assert(errors.empty() && SMSNetworkManager::dataConnectionState != State::Unknown && lastDataCheckMs == 0);
  responses = {"+CGATT: 1\\r\\nOK", "BUSY: modem busy"};
  tick += 1000;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.size() == 3 && networkMaintenanceDeferred && SMSNetworkManager::dataConnectionState != State::Unknown);
  responses = {"+CGATT: 1\\r\\nOK", "+CGACT: 1,1\\r\\nOK"};
  tick += 1000;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.size() == 5 && !networkMaintenanceDeferred && lastDataCheckMs == tick);
  assert(errors.empty());

  reset();
  busyOnStatus = true;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.empty() && networkMaintenanceDeferred && errors.empty());
  busyOnStatus = false;
  busy = false;
  responses = {"OK"};
  tick += 1000;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.size() == 1 && !networkMaintenanceDeferred);

  reset();
  systemStatus.status.networkConnected = false;
  responses = {"BUSY: modem busy"};
  SMSNetworkManager::checkNetworkStatus();
  assert(commands == std::vector<String>{"AT+COPS=0"});
  assert(SMSNetworkManager::last_check_time == 0 && networkMaintenanceDeferred && errors.empty());
  responses = {"OK", "OK"};
  tick += 1000;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.size() == 3 && SMSNetworkManager::last_check_time == tick);

  reset();
  systemStatus.status.isRoaming = true;
  SMSNetworkManager::dataConnectionState = State::On;
  busy = true;
  SMSNetworkManager::detectRoaming();
  assert(commands.empty() && policyCheckRequested); // the observer never writes to the UART
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.empty() && networkMaintenanceDeferred && errors.empty());
  busy = false;
  responses = {"OK"};
  tick += 1000;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands == std::vector<String>{"AT+CGACT=0,1"});

  reset();
  responses = {"+CME ERROR: Last PDN disconnection not allowed", "+CGATT: 1\\r\\nOK", "+CGACT: 1,0\\r\\nOK"};
  assert(SMSNetworkManager::setDataConnection(false));
  assert(SMSNetworkManager::dataConnectionState != State::Unknown && errors.empty());

  const String attached = "+CGATT: 1\\r\\nOK", active = "+CGACT: 1,1\\r\\nOK", inactive = "+CGACT: 1,0\\r\\nOK";
  const String denied = "+CME ERROR: Last PDN disconnection not allowed";
  assert(isLastPdnRefusal(denied) && isLastPdnRefusal("+CME ERROR: 171") && isLastPdnRefusal("+CME ERROR:520"));
  assert(!isLastPdnRefusal("+CMS ERROR: 171") && !isLastPdnRefusal("+CME ERROR: 1710"));
  assert(!isLastPdnRefusal(denied + "\\nERROR\\n") && !isLastPdnRefusal("+CME ERROR: something else"));
  reset();
  tick = UINT32_MAX-50000; registeredLastCheck = false; systemStatus.status.isRoaming = true;
  auto loop = [] { SMSNetworkManager::detectRoaming(); SMSNetworkManager::checkNetworkStatus(); };
  responses = {denied, attached, active}; loop(); loop();
  assert((commands == std::vector<String>{"AT+CGACT=0,1","AT+CGATT?","AT+CGACT?"}));
  assert(warnings==std::vector<String>({"network_roaming_detected","data_last_pdn_retained"}) && errors.empty());
  assert(!SMSNetworkManager::activationAllowed(systemStatus.status) && SMSNetworkManager::cid1State()==State::On);
  for (int i=1; i<20; ++i) { tick+=30000; loop(); }
  assert(commands.size()==3 && warnings.size()==2); // no repeated commands or warnings across millis rollover
  tick+=30000; responses={"OK"}; loop(); assert(commands.size()==4 && SMSNetworkManager::cid1State()==State::Off);

  reset(); // BUSY during readback only defers the observation, not a second CGACT write.
  responses={"+CME ERROR: 171", attached, "BUSY: modem busy"}; loop();
  assert(networkMaintenanceDeferred && errors.empty() && warnings.empty());
  tick+=1000; responses={attached, "ERROR"}; loop();
  assert(commands.size()==5 && commands[3]=="AT+CGATT?" && SMSNetworkManager::cid1State()==State::Unknown);
  assert(warnings==std::vector<String>{"data_last_pdn_retained"} && errors.empty());
  config.network.dataPolicy=DATA_POLICY_ALWAYS_ON;
  tick+=30000; responses={"OK", "OK"}; loop();
  assert(commands.back()=="AT+CGACT=1,1" && SMSNetworkManager::cid1State()==State::On);
  config.network.dataPolicy=DATA_POLICY_ALWAYS_OFF;
  tick+=30000; responses={"+CME ERROR: 520", attached, active}; loop();
  systemStatus.status.csRegistered=systemStatus.status.epsRegistered=false;
  responses={"OK"}; loop(); // registration loss invalidates the session hold
  systemStatus.status.csRegistered=true; responses={denied,attached,inactive}; loop();
  assert(responses.empty() && SMSNetworkManager::cid1State()==State::Off && errors.empty());

  reset(); systemStatus.status.isRoaming=true;
  responses={"+CME ERROR: unrelated",attached,active}; loop(); loop();
  assert(commands.size()==3 && errors==std::vector<String>{"data_switch_fail"});
  tick+=30000; responses={"OK"}; loop(); assert(commands.size()==4); // no special backoff for ordinary failures
  reset();
  config.network.dataPolicy = DATA_POLICY_ALWAYS_ON;
  responses = {"OK", "ERROR", "+CGATT: 1\\r\\nOK", "+CGACT: 1,1\\r\\nERROR"};
  assert(!SMSNetworkManager::setDataConnection(true));
  assert(errors == std::vector<String>{"data_switch_fail"});
  assert(SMSNetworkManager::dataConnectionState == State::Unknown && !networkMaintenanceDeferred);

  // Only cached state goes into the Web response. Attachment, effective
  // roaming permission and CID 1 are independent; querying the API sends no AT.
  reset();
  DynamicJsonDocument status(512);
  config.network.dataPolicy = DATA_POLICY_ROAMING_ONLY;
  systemStatus.status.isRoaming = true;
  addCellularDataStatus(status, systemStatus.status);
  assert(!status["dataActivationAllowed"].as<bool>() && status["dataContextActive"].isNull());
  config.network.allowSmsDataRoaming = true;
  addCellularDataStatus(status, systemStatus.status);
  assert(status["dataPolicy"] == 1 && status["dataActivationAllowed"] == true && commands.empty());
  responses = {"OK", "OK"};
  SMSNetworkManager::checkNetworkStatus();
  assert((commands == std::vector<String>{"AT+CGATT=1", "AT+CGACT=1,1"}));
  addCellularDataStatus(status, systemStatus.status);
  assert(status["dataContextActive"] == true && responses.empty());
  config.network.allowSmsDataRoaming = false;
  addCellularDataStatus(status, systemStatus.status);
  assert(status["dataActivationAllowed"] == false && status["dataContextActive"] == true);
  responses = {"OK"}; assert(SMSNetworkManager::setDataConnection(false));
  addCellularDataStatus(status, systemStatus.status);
  assert(status["dataAttached"] == true && status["dataContextActive"] == false);
  reset();
  responses = {"ERROR", "+CGATT: 0\\r\\nOK", "ERROR"};
  assert(SMSNetworkManager::setDataConnection(false)); // detached, but no CID observation
  addCellularDataStatus(status, systemStatus.status);
  assert(status["dataContextActive"].isNull());

  reset();
  tick = UINT32_MAX - 500;
  busy = true;
  SMSNetworkManager::checkNetworkStatus();
  busy = false;
  responses = {"OK"};
  tick += 999;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.empty());
  tick++;
  SMSNetworkManager::checkNetworkStatus();
  assert(commands.size() == 1 && !networkMaintenanceDeferred);
  std::cout << "Network maintenance BUSY deferral and state preservation tests passed.\\n";
}
`, ['-DARDUINOJSON_HEADER="' + process.env.ARDUINOJSON_HEADER + '"']);
