#include "sms_inbox.h"
#include "sim7670g_manager.h"
#include "at_response.h"
#include "config_manager.h"
#include "input_validation.h"
#include "log_manager.h"
#include "millis_utils.h"
#include <algorithm>

namespace {
enum class Op { Idle, Select, ScanSelect, ScanCount, Read, Delete, PduMode, QueryCnmi, SetCnmi, VerifyCnmi };
Op op = Op::Idle;
uint32_t started = 0;
SmsBank selected = SmsBank::None, scanBank = SmsBank::None;
SmsSlot active;
int used = -1, capacity = 0, found = 0;
int readStatus = -1, readLength = 0, cmtLength = 0;
String readPdu;
bool superseded = false;
bool pduMode = false, cnmiConfirmed = false, sawDesiredCnmi = false;
bool checked = false, scanned = false, scanRequested = true, merging = false;
uint32_t lastCheck = 0, lastScan = 0, firstArrival = 0, cmtStarted = 0;
constexpr uint32_t checkInterval = 30000, scanInterval = 60000;
constexpr char cnmiCommand[] = "AT+CNMI=2,1,0,0,0";

template <size_t N> struct SlotQueue {
  SmsSlot slots[N];
  size_t count = 0;
  bool add(SmsSlot slot) {
    if (std::find(slots, slots + count, slot) != slots + count) return true;
    if (count == N) return false;
    slots[count++] = slot;
    return true;
  }
  void remove(SmsSlot slot) { count = std::remove(slots, slots + count, slot) - slots; }
  void forgetBank(SmsBank bank) {
    count = std::remove_if(slots, slots + count, [bank](SmsSlot s) { return s.bank == bank; }) - slots;
  }
};
SlotQueue<10> reads;
SlotQueue<256> deletes;

void send(Op next, const String& command) {
  op = next;
  started = millis();
  if (config.debug.atCommandEcho) logManager.addLog(LOG_DEBUG, "AT_TX", command);
  sim7670g.println(command);
  sim7670g.flush();
}

void selectBank(Op next, SmsBank bank) {
  active = {bank, -1};
  selected = SmsBank::None;  // A failed command is not evidence that the old bank is still selected.
  used = -1;
  send(next, bank == SmsBank::SM ? "AT+CPMS=\"SM\"" : "AT+CPMS=\"ME\""); // mem1 only
}

const char* bankName(SmsBank bank) { return bank == SmsBank::SM ? "SM" : "ME"; }

void readSlot(SmsSlot slot) {
  reads.remove(slot); // A scan may satisfy an outstanding +CMTI.
  deletes.remove(slot); // No earlier admission may authorize deletion after this reread.
  active = slot;
  readStatus = -1;
  readLength = 0;
  readPdu = "";
  superseded = false;
  send(Op::Read, "AT+CMGR=" + String(slot.index));
}

void nextScanBank() {
  if (scanBank == SmsBank::SM) {
    scanBank = SmsBank::ME;
    selectBank(Op::ScanSelect, scanBank);
  } else {
    scanBank = SmsBank::None;
    finishMultipartScan(); // check for conflicts across the entire scan, not just one bank
  }
}

void beginScanReads() {
  found = 0;
  if (used > 0) readSlot({scanBank, 0});
  else nextScanBank();
}

bool decimal(String field, int& value) {
  field.trim();
  return parseNonNegativeIntInput(field.c_str(), field.length(), value);
}

int tpduLength(const String& header) {
  int comma = header.lastIndexOf(','), n;
  return comma >= 0 && decimal(header.substring(comma + 1), n) && n <= 176 ? n : 0;
}

SmsBank parseBank(String field) {
  field.trim();
  if (field == "\"SM\"") return SmsBank::SM;
  if (field == "\"ME\"") return SmsBank::ME;
  return SmsBank::None; // Including aggregate/unknown banks: never reinterpret their indices.
}

void parseCounts(const String& line) {
  // CPMS= returns numeric counts; CPMS? names each bank. Only mem1 is relevant.
  int start = 6, comma = line.indexOf(',', start);
  used = -1;
  if (comma < 0) return;
  if (op == Op::ScanCount) {
    if (parseBank(line.substring(start, comma)) != scanBank) return;
    start = comma + 1;
    comma = line.indexOf(',', start);
    if (comma < 0) return;
  }
  int n, cap, end = line.indexOf(',', comma + 1);
  if (decimal(line.substring(start, comma), n) &&
      decimal(line.substring(comma + 1, end < 0 ? line.length() : end), cap) && n <= cap && cap <= 4096) {
    used = n;
    capacity = cap;
  }
}

void startMergeWindow() {
  if (!merging) { merging = true; firstArrival = millis(); }
}

void revoke(SmsSlot slot) {
  deletes.remove(slot);
  if (op == Op::Read && active == slot) superseded = true;
  forgetMultipartSlot(slot);
}

bool missingIndex(const String& line) {
  if (!line.startsWith("+CMS ERROR:")) return false;
  String reason = line.substring(11);
  reason.trim();
  return reason == "321" || reason.equalsIgnoreCase("invalid memory index");
}
} // namespace

bool isLikelyPduPayloadLine(const String& line) {
  if (line.length() < 2 || line.length() % 2) return false;
  for (size_t i = 0; i < line.length(); ++i) if (!isxdigit(static_cast<unsigned char>(line.charAt(i)))) return false;
  return true;
}

bool processSmsUrc(const String& line) {
  if (line.startsWith("+CMTI:")) {
    int comma = line.indexOf(',');
    int index;
    SmsBank bank = comma < 0 ? SmsBank::None : parseBank(line.substring(6, comma));
    if (comma < 0 || !decimal(line.substring(comma + 1), index)) {
      deletes.count = 0;
      superseded = true;
      forgetMultipartSlots();
      requestSMSFullScan();
    } else if (bank == SmsBank::None) {
      for (SmsBank physical : {SmsBank::SM, SmsBank::ME}) revoke({physical, index});
      requestSMSFullScan();
    } else {
      SmsSlot slot{bank, index};
      revoke(slot); // before deduplicating, even when a delete or CMGR is in flight
      if (!reads.add(slot)) requestSMSFullScan();
      startMergeWindow();
    }
    return true;
  }
  if (line.startsWith("+CMT:")) {
    cmtLength = tpduLength(line);
    cmtStarted = millis();
    return true;
  }
  if (cmtLength) {
    int length = cmtLength;
    cmtLength = 0;
    if (isLikelyPduPayloadLine(line)) {
      if (validatePduLength(line, length)) { storePendingCMTSMS(line); startMergeWindow(); }
      else requestSMSFullScan();
      return true;
    }
    requestSMSFullScan(); // do not swallow the other transaction's header or terminal
  }
  return false;
}

bool processSmsInboxResponse(const String& line) {
  if (op == Op::Idle) return false;
  AtResult terminal = classifyAtResult(line.c_str());
  if (terminal == AtResult::Pending) {
    if ((op == Op::ScanSelect || op == Op::ScanCount) && line.startsWith("+CPMS:")) parseCounts(line);
    if (op == Op::Read) {
      if (line.startsWith("+CMGR:")) {
        int comma = line.indexOf(',');
        readLength = tpduLength(line);
        if (comma < 0 || !decimal(line.substring(6, comma), readStatus)) readStatus = -1;
      }
      else if (readLength && isLikelyPduPayloadLine(line) && validatePduLength(line, readLength)) readPdu = line;
    }
    if ((op == Op::QueryCnmi || op == Op::VerifyCnmi) && line.startsWith("+CNMI:")) {
      String fields = line.substring(6);
      fields.replace(" ", "");
      fields.replace("\t", "");
      sawDesiredCnmi = fields == "2,1,0,0,0";
    }
    return true;
  }

  Op completed = op;
  op = Op::Idle;
  bool ok = terminal == AtResult::Ok;
  switch (completed) {
    case Op::Select:
      if (ok) selected = active.bank; // scheduler rechecks the queues after all buffered URCs
      else {
        reads.forgetBank(active.bank);
        deletes.forgetBank(active.bank);
        requestSMSFullScan();
      }
      break;
    case Op::ScanSelect:
    case Op::ScanCount:
      if (ok && used >= 0) { selected = scanBank; beginScanReads(); }
      else if (ok && completed == Op::ScanSelect) send(Op::ScanCount, "AT+CPMS?");
      else { selected = SmsBank::None; requestSMSFullScan(); nextScanBank(); }
      break;
    case Op::Read:
      if (ok && readStatus >= 0 && readStatus <= 3 && readLength) {
        ++found;
        // A scan can discover slot reuse even when an indication was lost.
        forgetMultipartSlot(active);
        if (readStatus <= 1) { // STO SENT / STO UNSENT are not received messages.
          if (!superseded && !readPdu.isEmpty()) {
            LOGI("SMS_READ", "sms_read_slot", bankName(active.bank), String(active.index).c_str());
            handleStoredPdu(readPdu, active);
          } else requestSMSFullScan();
        }
      } else if (missingIndex(line)) {
        forgetMultipartSlot(active);
      } else if (!ok || !smsScanInProgress() || readStatus >= 0) requestSMSFullScan();
      if (smsScanInProgress()) {
        // Include both ends to support zero- and one-based stores.
        if (found < used && active.index < capacity) readSlot({scanBank, active.index + 1});
        else nextScanBank();
      }
      break;
    case Op::Delete:
      // 321/already gone is final. Any ambiguous error needs a new CMGR + durable admission.
      if (!ok && !missingIndex(line)) {
        LOGW("SMS_DEL", "sms_delete_uncertain", bankName(active.bank), String(active.index).c_str());
        requestSMSFullScan();
      }
      break;
    case Op::PduMode:
      pduMode = ok;
      if (ok) { sawDesiredCnmi = false; send(Op::QueryCnmi, "AT+CNMI?"); }
      break;
    case Op::QueryCnmi:
    case Op::VerifyCnmi:
      if (cnmiConfirmed && !(ok && sawDesiredCnmi)) {
        // There was an indication gap; a cached index alone cannot establish identity.
        deletes.count = 0;
        forgetMultipartSlots();
      }
      cnmiConfirmed = ok && sawDesiredCnmi;
      if (!cnmiConfirmed) {
        requestSMSFullScan();
        if (completed == Op::QueryCnmi) {
          LOGW("SMS_CFG", "sms_cnmi_repair");
          send(Op::SetCnmi, cnmiCommand);
        }
      }
      break;
    case Op::SetCnmi:
      if (ok) { sawDesiredCnmi = false; send(Op::VerifyCnmi, "AT+CNMI?"); }
      break;
    default: break;
  }
  return true;
}

void noteSmsInitCommand(const char* acknowledged) {
  if (strcmp(acknowledged, "AT+CMGF=0") == 0) pduMode = true;
  // CNMI is confirmed by readback, not by generic modem READY.
}

bool smsScanInProgress() { return scanBank != SmsBank::None; }
bool smsInboxBusy() { return op != Op::Idle || cmtLength || smsScanInProgress(); }
bool smsReceptionConfirmed() { return pduMode && cnmiConfirmed; }
void requestSMSFullScan() { scanRequested = true; }

void invalidateSmsInboxContext() {
  selected = SmsBank::None;
  deletes.count = 0;
  checked = cnmiConfirmed = pduMode = false;
  scanRequested = true;
  forgetMultipartSlots();
}

void resetSmsInbox() {
  op = Op::Idle;
  scanBank = SmsBank::None;
  reads.count = 0;
  scanned = false;
  cmtLength = 0;
  invalidateSmsInboxContext();
  // Direct PDUs already in RAM still have their merge window; do not discard them.
}

bool smsInboxTimedOut() {
  uint32_t now = millis();
  if (cmtLength && millisElapsed(now, cmtStarted, 5000)) { cmtLength = 0; requestSMSFullScan(); }
  if (op == Op::Idle || !millisElapsed(now, started, 10000)) return false;
  resetSmsInbox(); // Never attribute a late terminal to another command before modem reset.
  return true;
}

void queueSMSDelete(SmsSlot slot) {
  if (slot.valid() && !deletes.add(slot)) requestSMSFullScan();
}

bool checkAllSMS() {
  if (!isModemAvailableForMaintenance() || !pduMode || deletes.count) return false;
  // Rebuild physical ownership from the current scan. Empty or unavailable banks
  // must not contribute stale fragment slots; direct-only copies survive.
  forgetMultipartSlots();
  scanRequested = false;
  scanned = true;
  lastScan = millis();
  scanBank = SmsBank::SM;
  selectBank(Op::ScanSelect, scanBank);
  return true;
}

void serviceSmsInbox() {
  uint32_t now = millis();
  if (merging && millisElapsed(now, firstArrival, 5000)) {
    merging = false;
    processPendingCMTSMS();
  }
  if (!isModemAvailableForMaintenance()) return;
  if (!checked || millisElapsed(now, lastCheck, checkInterval)) {
    checked = true;
    lastCheck = now;
    sawDesiredCnmi = false;
    if (pduMode) send(Op::QueryCnmi, "AT+CNMI?");
    else send(Op::PduMode, "AT+CMGF=0");
    return;
  }
  if (!pduMode) return;
  // Never send a CMGD after possibly selecting a different bank in a manual AT job.
  if (deletes.count) {
    SmsSlot slot = deletes.slots[0];
    if (selected != slot.bank) selectBank(Op::Select, slot.bank);
    else {
      deletes.remove(slot);
      active = slot;
      send(Op::Delete, "AT+CMGD=" + String(slot.index));
    }
  } else if (reads.count && !merging) {
    SmsSlot slot = reads.slots[0];
    if (selected != slot.bank) selectBank(Op::Select, slot.bank);
    else readSlot(slot);
  } else if ((scanRequested || !cnmiConfirmed) && (!scanned || millisElapsed(now, lastScan, scanInterval))) {
    checkAllSMS();
  }
}
