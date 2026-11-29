const fs = require('node:fs');
const path = require('node:path');
const { extractFunction, runCpp } = require('./host_cpp');
const root = path.join(__dirname, '../sms_forwarder_esp32s3_sim7670g/src');
const source = fs.readFileSync(path.join(root, 'sms_handler.cpp'), 'utf8');
const functions = [
  'handleRawSMSData', 'handleReceivedPDU', 'handleCMTPDU', 'handleCMTSMS', 'parseCMTData',
  'validatePduLength', 'extractRawContent', 'processCMGLResponse', 'processSingleCMGLEntry',
  'parsePDU', 'isHexPayload', 'normalizeSender', 'getAlphaAddressSeptetCount',
  'decode7Bit', 'decode7BitWithOffset', 'decode8Bit', 'decodeWindows1252Byte', 'decodeUCS2BE',
  'decodePduContent', 'appendUtf8CodePoint', 'handleLongSMSFragment', 'admitMultipartGroup', 'finishMultipartScan',
];
const definitions = functions.map(name => {
  const signature = source.match(new RegExp(`^\\w[^\\n]*?\\b${name}\\([^;\\n]*\\) \\{`, 'm'))[0];
  return extractFunction(source, signature);
});

runCpp(`
#include "SPIFFS.h"
#include <cassert>
#include <iostream>
#include "${path.join(root, 'input_validation.h')}"
using std::min;
#define LOGI(...) (void)0
#define LOGW(...) (void)0
#define LOGD(...) (void)0
${source.slice(source.indexOf('struct LongSMSFragment'), source.indexOf('// 全局变量'))}
${source.match(/^static const int NO_SIM_SMS_INDEX = .*;$/m)[0]}
std::map<String, std::map<int, std::map<int, LongSMSFragment>>> longSMSBuffer;
bool durable = true;
bool manualCMGRMode = false;
int scans = 0;
std::vector<int> deleted;
std::vector<String> delivered;
unsigned long millis() { return 1; }
void requestSMSFullScan() { scans++; }
void deleteSMS(int index) { deleted.push_back(index); }
bool processSingleSMS(const String& sender, const String& content, int index) {
  if (!durable) return false;
  assert(sender == "+12345");
  delivered.push_back(content);
  if (index >= 0) deleteSMS(index);
  return true;
}
bool validatePduLength(const String&, int);
${definitions.join('\n')}
int main() {
  const String shortPdu = "000005912143F50000000000000000000AE3B0B9002AD00BA03F";
  const String base = "004005912143F5000800000000000000080500030702";
  const String first = base + "010041", second = base + "020042";
  durable = false;
  processCMGLResponse("+CMGL: 12,0,,25\\n" + shortPdu + "\\nOK\\n");
  assert(delivered.empty() && deleted.empty());
  durable = true;
  processCMGLResponse("+CMGL: 12,0,,25\\n" + shortPdu + "\\nOK\\n");
  assert((delivered == std::vector<String>{"café été à"}) && deleted == std::vector<int>{12});
  handleCMTPDU(shortPdu);
  assert(delivered.size() == 2 && delivered.back() == "café été à" && deleted.size() == 1);
  for (const char* invalid : {"", "-1", "bad", "0x", "2147483648"}) {
    processSingleCMGLEntry(String("+CMGL: ") + invalid + ",0,,25\\n" + shortPdu);
  }
  handleRawSMSData("+CMGR: 0,,25\\n" + shortPdu.substring(0, shortPdu.length() - 2), 1);
  assert(scans == 6 && deleted.size() == 1);

  deleted.clear();
  handleCMTPDU(first);
  handleRawSMSData("+CMGR: 0,,24\\n" + first, 0);
  handleRawSMSData("+CMGR: 0,,24\\n" + first, 0);
  assert(deleted.empty() && delivered.size() == 2);
  durable = false;
  handleCMTSMS("+CMT: ,24\\n" + second);
  assert(deleted.empty() && delivered.size() == 2);
  durable = true;
  handleCMTPDU(second);
  assert(delivered.size() == 3 && delivered.back() == "AB" && deleted == std::vector<int>{0});
  assert(longSMSBuffer.empty());

  deleted.clear();
  processSingleCMGLEntry("+CMGL:12,0,,24\\n" + second);
  handleRawSMSData("+CMGR: 0,,24\\n" + first, 3);
  assert(delivered.size() == 4 && delivered.back() == "AB");
  assert((deleted == std::vector<int>{3, 12}));
  manualCMGRMode = true;
  handleRawSMSData("+CMGR: 0,,24\\n" + first, 3);
  handleCMTPDU(second);
  handleRawSMSData("+CMGR: 0,,24\\n" + base + "010043", 4);
  manualCMGRMode = false;
  finishMultipartScan();
  assert(delivered.size() == 4 && scans == 7);
  std::cout << "Indexed and direct PDU receive tests passed (production C++).\\n";
}
`);
