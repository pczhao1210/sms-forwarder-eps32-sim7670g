const fs = require('node:fs');
const path = require('node:path');
const { extractFunction, runCpp } = require('./host_cpp');
const root = path.join(__dirname, '../sms_forwarder_esp32s3_sim7670g/src');
const source = fs.readFileSync(path.join(root, 'sms_handler.cpp'), 'utf8');
const functions = [
  'handleStoredPdu', 'smsAlphabet', 'forgetMultipartSlot', 'handleReceivedPDU', 'handleCMTPDU', 'handleCMTSMS', 'parseCMTData',
  'validatePduLength', 'extractRawContent', 'processCMGLResponse', 'processSingleCMGLEntry',
  'parsePDU', 'isHexPayload', 'normalizeSender', 'getAlphaAddressSeptetCount',
  'decode7Bit', 'decode7BitWithOffset', 'decode8Bit', 'decodeWindows1252Byte', 'decodeUCS2BE',
  'decodePduContent', 'appendUtf8CodePoint', 'handleLongSMSFragment', 'admitMultipartGroup', 'finishMultipartScan', 'cleanupLongSMSBuffers',
];
const definitions = functions.map(name => {
  const signature = source.match(new RegExp(`^\\w[^\\n]*?\\b${name}\\([^;\\n]*\\) \\{`, 'm'))[0];
  return extractFunction(source, signature);
});

runCpp(`
#include "${path.join(root, 'sms_inbox.h')}"
#include "${path.join(root, 'sms_filter.h')}"
#include "${path.join(root, 'config_manager.h')}"
#include <cassert>
#include <iostream>
#include "${path.join(root, 'input_validation.h')}"
using std::min;
#define LOGI(...) (void)0
#define LOGW(...) (void)0
#define LOGD(...) (void)0
${source.slice(source.indexOf('struct LongSMSFragment'), source.indexOf('\nstd::map<String'))}
${source.match(/^enum class SmsAlphabet .*;$/m)[0]}
Config config{};
${fs.readFileSync(path.join(root, 'sms_filter.cpp'), 'utf8').split('#include "log_manager.h"')[1]}
std::map<String, std::map<int, std::map<int, LongSMSFragment>>> longSMSBuffer;
bool durable = true;
bool scanning = false;
bool smsScanInProgress() { return scanning; }
constexpr SmsBank sm = SmsBank::SM, me = SmsBank::ME;
int scans = 0;
std::vector<SmsSlot> deleted;
std::vector<String> delivered;
unsigned long nowMs = 1;
unsigned long millis() { return nowMs; }
${source.match(/^static const unsigned long LONG_SMS_FRAGMENT_TIMEOUT_MS .*;$/m)[0]}
void requestSMSFullScan() { scans++; }
void queueSMSDelete(SmsSlot slot) { deleted.push_back(slot); }
bool processSingleSMS(const String& sender, const String& content, SmsSlot slot) {
  if (!durable) return false;
  assert(sender == "+12345" && smsFilter.shouldForwardSMS(sender, content));
  delivered.push_back(content);
  if (slot.valid()) queueSMSDelete(slot);
  return true;
}
bool validatePduLength(const String&, int);
${definitions.join('\n')}
int main() {
  config.smsFilter.whitelistEnabled = true;
  smsFilter.loadFromConfigStrings("+12345", "");
  assert(!smsFilter.shouldForwardSMS("+54321", ""));
  const String shortPdu = "000005912143F50000000000000000000AE3B0B9002AD00BA03F";
  const String base = "004005912143F5000800000000000000080500030702";
  const String first = base + "010041", second = base + "020042";
  auto withDcs = [](String pdu, const char* hex) { pdu.replace(16, 2, hex); return pdu; };
  for (const char* dcs : {"00", "10", "40", "C0", "C8", "D0", "D8", "F1"}) {
    auto info = parsePDU(withDcs(shortPdu, dcs));
    assert(info.valid && info.septetCount == 10 && decodePduContent(info) == "café été à");
    auto aligned = parsePDU(withDcs(base + "0182", dcs));
    assert(aligned.valid && aligned.skipBits == 1 && decodePduContent(aligned) == "A");
  }
  for (const char* dcs : {"08", "18", "48", "E0", "E8"}) {
    auto info = parsePDU(withDcs(first, dcs));
    assert(info.valid && info.septetCount == 0 && decodePduContent(info) == "A");
  }
  for (const char* dcs : {"04", "14", "44", "F4"}) {
    auto info = parsePDU(withDcs(base + "0180", dcs).replace(32, 2, "07"));
    assert(info.valid && decodePduContent(info) == "€");
  }
  assert(!parsePDU(withDcs(shortPdu, "20")).valid); // do not admit compressed bytes as text
  durable = false;
  processCMGLResponse("+CMGL: 12,0,,25\\n" + shortPdu + "\\nOK\\n", sm);
  assert(delivered.empty() && deleted.empty());
  durable = true;
  processCMGLResponse("+CMGL: 12,0,,25\\n" + shortPdu + "\\nOK\\n", sm);
  assert((delivered == std::vector<String>{"café été à"}) && (deleted == std::vector<SmsSlot>{{sm, 12}}));
  handleCMTPDU(shortPdu);
  assert(delivered.size() == 2 && delivered.back() == "café été à" && deleted.size() == 1);
  for (const char* invalid : {"", "-1", "bad", "0x", "2147483648"}) {
    processSingleCMGLEntry(String("+CMGL: ") + invalid + ",0,,25\\n" + shortPdu, me);
  }
  handleStoredPdu(shortPdu.substring(0, shortPdu.length() - 2), {sm, 1});
  assert(scans == 6 && deleted.size() == 1);

  deleted.clear();
  handleCMTPDU(first);
  handleStoredPdu(first, {sm, 0});
  handleStoredPdu(first, {sm, 0});
  assert(deleted.empty() && delivered.size() == 2);
  durable = false;
  handleCMTSMS("+CMT: ,24\\n" + second);
  assert(deleted.empty() && delivered.size() == 2);
  durable = true;
  handleCMTPDU(second);
  assert(delivered.size() == 3 && delivered.back() == "AB" && (deleted == std::vector<SmsSlot>{{sm, 0}}));
  assert(longSMSBuffer.empty());

  deleted.clear();
  processSingleCMGLEntry("+CMGL:12,0,,24\\n" + second, me);
  handleStoredPdu(first, {sm, 3});
  assert(delivered.size() == 4 && delivered.back() == "AB");
  assert((deleted == std::vector<SmsSlot>{{sm, 3}, {me, 12}}));
  scanning = true;
  handleStoredPdu(first, {sm, 3});
  handleCMTPDU(second);
  handleStoredPdu(base + "010043", {sm, 4});
  scanning = false;
  finishMultipartScan();
  assert(delivered.size() == 4 && scans == 7);
  forgetMultipartSlot({sm, 3});
  handleStoredPdu(first, {sm, 3}); // a reread of one slot cannot settle a conflicting copy elsewhere
  assert(delivered.size() == 4);
  longSMSBuffer.clear(); deleted.clear();
  handleStoredPdu(first, {sm, 4});
  handleStoredPdu(first, {me, 4});
  forgetMultipartSlot({sm, 4}); // no deletion of a reused SM slot when ME still owns a copy
  handleCMTPDU(second);
  assert(delivered.back() == "AB" && (deleted == std::vector<SmsSlot>{{me, 4}}));
  handleStoredPdu(first, {me, 0});
  nowMs += LONG_SMS_FRAGMENT_TIMEOUT_MS - 1; cleanupLongSMSBuffers(); assert(!longSMSBuffer.empty());
  const int before = scans; ++nowMs; cleanupLongSMSBuffers();
  assert(longSMSBuffer.empty() && scans == before + 1 && deleted.size() == 1);
  std::cout << "Indexed and direct PDU receive tests passed (production C++).\\n";
}
`);
