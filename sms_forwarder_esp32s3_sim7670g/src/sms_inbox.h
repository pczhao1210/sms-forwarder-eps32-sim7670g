#pragma once

#include <Arduino.h>

// TP storage indices are local to a physical memory. None represents direct +CMT.
enum class SmsBank : uint8_t { None, SM, ME };
struct SmsSlot {
  SmsBank bank = SmsBank::None;
  int index = -1;
  bool valid() const { return bank != SmsBank::None && index >= 0; }
  bool operator==(const SmsSlot& other) const { return bank == other.bank && index == other.index; }
};

// The modem owner alone calls these. No inbox command bypasses UART arbitration.
void resetSmsInbox();
void invalidateSmsInboxContext();
void serviceSmsInbox();
bool smsInboxTimedOut();
bool smsInboxBusy();
bool smsScanInProgress();
bool smsReceptionConfirmed();
void noteSmsInitCommand(const char* acknowledged);
bool processSmsUrc(const String& line);
bool processSmsInboxResponse(const String& line);
bool isLikelyPduPayloadLine(const String& line);
bool checkAllSMS();
void requestSMSFullScan();
void queueSMSDelete(SmsSlot slot);

// Decoder/admission boundary (sms_handler.cpp).
void handleStoredPdu(const String& pdu, SmsSlot slot);
void forgetMultipartSlot(SmsSlot slot);
void forgetMultipartSlots();
void finishMultipartScan();
bool validatePduLength(const String& pdu, int tpduLength);
void storePendingCMTSMS(const String& pduHex);
void processPendingCMTSMS();
