#include "log_manager.h"
#include "config_manager.h"
#include "sim7670g_manager.h"
#include "sms_storage.h"
#include "notification_manager.h"
#include "sms_filter.h"
#include "battery_manager.h"
#include "statistics_manager.h"
#include "i18n.h"
#include "time_manager.h"
#include "input_validation.h"
#include <map>
#include <vector>
#include <algorithm>
#include <ctype.h>
#include <string.h>

// 数据结构定义
struct LongSMSFragment {
  String content;
  std::vector<SmsSlot> slots;
  bool direct = false;
  int totalParts;
  int dcs;
  bool conflict = false;
  unsigned long timestamp;
};

// 结构体定义
struct PDUInfo {
  String sender;
  int dcs;
  bool hasUDH;
  int ref;
  int total;
  int seq;
  String userData;
  int udl;
  int udhBytes;
  int septetCount;
  int skipBits;
  bool valid = false;
};

struct CMTData {
  int length;
  String pduHex;
};

// 前向声明
String extractRawContent(const String& rawData);
static String decodePduContent(const PDUInfo& info);
static void handleReceivedPDU(const String& pduHex, SmsSlot slot, bool listEntry = false);
String decode7Bit(const String& hexData, int length);
String decode7BitWithOffset(const String& hexData, int septetCount, int skipBits);
String decode8Bit(const String& hexData, int length);
bool isValidSMSContent(const String& content);
bool isLongSMSPDU(const String& pduData);
PDUInfo parsePDU(const String& pduData);
CMTData parseCMTData(const String& cmtData);
void handleCMTPDU(const String& pduHex);
bool processSingleSMS(const String& sender, const String& content, SmsSlot slot);
bool isLongSMS(const String& pduData);
static void handleLongSMSFragment(const PDUInfo& info, SmsSlot slot, bool listEntry);
static bool admitMultipartGroup(const String& sender, const std::map<int, LongSMSFragment>& fragments);
void finishMultipartScan();
void processCMGLResponse(const String& response, SmsBank bank);
void processSingleCMGLEntry(const String& entry, SmsBank bank);
String extractCMTSender(const String& cmtData);
String extractCMTPDU(const String& cmtData);
void handleCMTSMS(const String& cmtData);
void cleanupLongSMSBuffers();
static String normalizeSender(const String& sender);
static bool isHexPayload(const String& data);
static int getAlphaAddressSeptetCount(int oaLenSemiOctets, int addrBytes);
static void appendUtf8CodePoint(String& out, uint32_t codePoint);
static uint32_t decodeWindows1252Byte(uint8_t byteValue);

std::map<String, std::map<int, std::map<int, LongSMSFragment>>> longSMSBuffer;
static const unsigned long LONG_SMS_FRAGMENT_TIMEOUT_MS = 5UL * 60UL * 1000UL;
static const int MAX_CMT_SESSION_PARTS = 12;

void handleStoredPdu(const String& pdu, SmsSlot slot) {
  handleReceivedPDU(pdu, slot);
}

// 判断是否为长短信
bool isLongSMS(const String& pduData) {
  PDUInfo info = parsePDU(pduData);
  return info.valid && info.hasUDH && info.total > 1;
}

// 处理长短信分片
static void handleLongSMSFragment(const PDUInfo& info, SmsSlot slot, bool listEntry) {
  if (info.seq <= 0 || info.seq > info.total) {
    LOGW("LONG_SMS", "long_sms_parse_fail");
    requestSMSFullScan();
    return;
  }
  size_t fragmentCount = 0;
  for (const auto& senderGroup : longSMSBuffer) {
    for (const auto& group : senderGroup.second) fragmentCount += group.second.size();
  }
  if (fragmentCount >= 128) {
    requestSMSFullScan();
    return;
  }
  LongSMSFragment fragment;
  fragment.content = decodePduContent(info);
  fragment.direct = !slot.valid();
  if (slot.valid()) fragment.slots.push_back(slot);
  fragment.totalParts = info.total;
  fragment.dcs = info.dcs;
  fragment.timestamp = millis();

  auto& group = longSMSBuffer[info.sender][info.ref];
  if (!group.empty() && (group.begin()->second.totalParts != info.total ||
      group.begin()->second.dcs != fragment.dcs)) {
    group.begin()->second.conflict = true;
    requestSMSFullScan();
    return;
  }
  auto existing = group.find(info.seq);
  if (existing != group.end()) {
    if (existing->second.content != fragment.content) {
      existing->second.conflict = true;
      requestSMSFullScan();
      return;
    }
    existing->second.direct |= fragment.direct;
    auto& indexes = existing->second.slots;
    if (slot.valid() && std::find(indexes.begin(), indexes.end(), slot) == indexes.end()) {
      indexes.push_back(slot);
    }
  } else {
    group[info.seq] = fragment;
    LOGI("LONG_SMS", "long_sms_store_fragment",
         String(info.seq).c_str(), String(info.total).c_str(), String(info.ref).c_str());
  }
  if (!listEntry && !smsScanInProgress() && admitMultipartGroup(info.sender, group)) {
    auto& groups = longSMSBuffer[info.sender];
    groups.erase(info.ref);
    if (groups.empty()) longSMSBuffer.erase(info.sender);
  }
}

// 拼接并处理完整长短信
static bool admitMultipartGroup(const String& sender, const std::map<int, LongSMSFragment>& fragments) {
  if (fragments.empty()) return false;
  String fullContent = "";
  int totalParts = fragments.begin()->second.totalParts;
  if (fragments.size() != static_cast<size_t>(totalParts)) return false;
  for (int part = 1; part <= totalParts; part++) {
    auto entry = fragments.find(part);
    if (entry == fragments.end() || entry->second.conflict ||
        entry->second.totalParts != totalParts) return false;
    if (!fullContent.concat(entry->second.content)) {
      requestSMSFullScan();
      return false;
    }
  }
  
  if (!processSingleSMS(sender, fullContent, {})) return false;
  for (const auto& fragment : fragments) {
    for (SmsSlot slot : fragment.second.slots) queueSMSDelete(slot);
  }
  return true;
}

void finishMultipartScan() {
  // A later slot in the same scan may conflict with an otherwise complete group.
  for (auto sender = longSMSBuffer.begin(); sender != longSMSBuffer.end();) {
    auto& groups = sender->second;
    for (auto it = groups.begin(); it != groups.end();) {
      if (admitMultipartGroup(sender->first, it->second)) it = groups.erase(it);
      else ++it;
    }
    if (groups.empty()) sender = longSMSBuffer.erase(sender);
    else ++sender;
  }
}

// Slot reuse revokes ownership even if the group hasn't finished assembling.
// A direct copy or a duplicate in a different physical slot remains usable.
void forgetMultipartSlot(SmsSlot slot) {
  for (auto sender = longSMSBuffer.begin(); sender != longSMSBuffer.end();) {
    auto& groups = sender->second;
    for (auto group = groups.begin(); group != groups.end();) {
      auto& parts = group->second;
      for (auto part = parts.begin(); part != parts.end();) {
        auto& slots = part->second.slots;
        if (slot.valid()) slots.erase(std::remove(slots.begin(), slots.end(), slot), slots.end());
        else slots.clear();
        // A conflicting copy may still exist in a different slot. Keep the
        // blocker until normal group expiry; never resolve ambiguity by rereading one slot.
        if (slots.empty() && !part->second.direct && !part->second.conflict) part = parts.erase(part);
        else ++part;
      }
      if (parts.empty()) group = groups.erase(group);
      else ++group;
    }
    if (groups.empty()) sender = longSMSBuffer.erase(sender);
    else ++sender;
  }
}

void forgetMultipartSlots() {
  forgetMultipartSlot({});
}

// 处理AT+CMGL="ALL"响应
void processCMGLResponse(const String& response, SmsBank bank) {
  LOGI("SMS_CMGL", "sms_cmgl_process_start", String(response.length()).c_str());
  
  // 按行分割响应
  int startPos = 0;
  String currentSMS = "";
  int smsCount = 0;
  
  while (startPos < response.length()) {
    int lineEnd = response.indexOf('\n', startPos);
    if (lineEnd < 0) lineEnd = response.length();
    
    String line = response.substring(startPos, lineEnd);
    line.trim();
    
    if (line.startsWith("+CMGL:")) {
      // 处理前一条短信
      if (!currentSMS.isEmpty()) {
        processSingleCMGLEntry(currentSMS, bank);
        smsCount++;
      }
      // 开始新的短信
      currentSMS = line + "\n";
    } else if (!line.isEmpty() && !line.equals("OK")) {
      // 短信内容行
      currentSMS += line + "\n";
    }
    
    startPos = lineEnd + 1;
  }
  
  // 处理最后一条短信
  if (!currentSMS.isEmpty()) {
    processSingleCMGLEntry(currentSMS, bank);
    smsCount++;
  }
  
  LOGI("SMS_CMGL", "sms_cmgl_new_count", String(smsCount).c_str());
  finishMultipartScan();
}

// 处理单条CMGL条目
void processSingleCMGLEntry(const String& entry, SmsBank bank) {
  // 提取索引、发送方和内容
  int commaPos = entry.indexOf(',');
  String indexStr = commaPos >= 6 ? entry.substring(6, commaPos) : String();
  indexStr.trim();
  int smsIndex = -1;
  if (bank == SmsBank::None || !entry.startsWith("+CMGL:") ||
      !parseNonNegativeIntInput(indexStr.c_str(), indexStr.length(), smsIndex)) {
    LOGW("SMS_CMGL", "sms_invalid_index");
    requestSMSFullScan();
    return;
  }
  
  handleReceivedPDU(extractRawContent(entry), {bank, smsIndex}, true);
}

// 检查是否为长短信PDU
bool isLongSMSPDU(const String& pduData) {
  return isLongSMS(pduData);
}

// 解析UDH并提取载荷数据
bool parseUdhAndExtractPayload(const String& hexLine, uint16_t &outRef, uint8_t &outTotal, uint8_t &outSeq, String &payloadHex) {
  PDUInfo info = parsePDU(hexLine);
  
  if (info.hasUDH && info.total > 1) {
    outRef = info.ref;
    outTotal = info.total;
    outSeq = info.seq;
    payloadHex = info.userData;
    
    LOGD("LONG_SMS", "long_sms_parsed", String(outRef).c_str(), String(outTotal).c_str(), String(outSeq).c_str());
    return true;
  }
  
  payloadHex = info.userData.isEmpty() ? hexLine : info.userData;
  return false;
}

// UCS2 BE解码（UTF-16BE 到 UTF-8）
String decodeUCS2BE(const String& hexData) {
  String result = "";
  
  // 转换hex字符串为字节数组
  std::vector<uint8_t> bytes;
  for (int i = 0; i < hexData.length() - 1; i += 2) {
    bytes.push_back(strtol(hexData.substring(i, i + 2).c_str(), NULL, 16));
  }
  
  // 按UTF-16BE解码，兼容代理对（emoji 等补充平面字符）
  for (int i = 0; i + 1 < bytes.size(); i += 2) {
    uint16_t unicode = (uint16_t(bytes[i]) << 8) | uint16_t(bytes[i + 1]);

    if (unicode == 0) continue;

    if (unicode >= 0xD800 && unicode <= 0xDBFF) {
      if (i + 3 < bytes.size()) {
        uint16_t low = (uint16_t(bytes[i + 2]) << 8) | uint16_t(bytes[i + 3]);
        if (low >= 0xDC00 && low <= 0xDFFF) {
          uint32_t codePoint = 0x10000 + (((uint32_t)(unicode - 0xD800) << 10) | (uint32_t)(low - 0xDC00));
          appendUtf8CodePoint(result, codePoint);
          i += 2;
          continue;
        }
      }
      appendUtf8CodePoint(result, 0xFFFD);
      continue;
    }

    if (unicode >= 0xDC00 && unicode <= 0xDFFF) {
      appendUtf8CodePoint(result, 0xFFFD);
      continue;
    }

    appendUtf8CodePoint(result, unicode);
  }
  
  return result;
}

static void appendUtf8CodePoint(String& out, uint32_t codePoint) {
  if (codePoint <= 0x7F) {
    out += char(codePoint);
  } else if (codePoint <= 0x7FF) {
    out += char(0xC0 | ((codePoint >> 6) & 0x1F));
    out += char(0x80 | (codePoint & 0x3F));
  } else if (codePoint <= 0xFFFF) {
    out += char(0xE0 | ((codePoint >> 12) & 0x0F));
    out += char(0x80 | ((codePoint >> 6) & 0x3F));
    out += char(0x80 | (codePoint & 0x3F));
  } else {
    out += char(0xF0 | ((codePoint >> 18) & 0x07));
    out += char(0x80 | ((codePoint >> 12) & 0x3F));
    out += char(0x80 | ((codePoint >> 6) & 0x3F));
    out += char(0x80 | (codePoint & 0x3F));
  }
}

static bool isHexPayload(const String& data) {
  if (data.isEmpty() || (data.length() % 2) != 0) return false;
  for (int i = 0; i < data.length(); i++) {
    char c = data.charAt(i);
    if (!isxdigit((unsigned char)c)) return false;
  }
  return true;
}

static int getAlphaAddressSeptetCount(int oaLenSemiOctets, int addrBytes) {
  if (oaLenSemiOctets <= 0 || addrBytes <= 0) return 0;
  // TP-OA length is in semi-octets. For alphanumeric OA, septet count can be derived from bits.
  int fromSemiOctets = (oaLenSemiOctets * 4) / 7;
  int fromBytes = (addrBytes * 8) / 7;
  if (fromSemiOctets <= 0 || fromSemiOctets > fromBytes) {
    return fromBytes;
  }
  return fromSemiOctets;
}

// 验证短信内容是否有效（非乱码）
bool isValidSMSContent(const String& content) {
  if (content.isEmpty()) {
    LOGD("SMS_VALID", "sms_valid_empty");
    return false;
  }
  
  int validChars = 0;
  int totalChars = content.length();
  int chineseChars = 0;
  
  for (int i = 0; i < totalChars; i++) {
    unsigned char c = content.charAt(i);
    // 检查是否为可打印字符或常见空白字符
    if ((c >= 32 && c <= 126) || c == '\n' || c == '\r' || c == '\t') {
      validChars++;
    } else if (c >= 0x80) {
      // UTF-8中文字符
      validChars++;
      if (c >= 0xE4 && c <= 0xE9) chineseChars++; // 中文字符范围
    }
  }
  
  float validRatio = (float)validChars / totalChars;
  bool isValid = validRatio >= 0.3; // 降低阈值到30%
  
  LOGD("SMS_VALID", "sms_valid_stats",
       String(totalChars).c_str(),
       String(validChars).c_str(),
       String(validRatio * 100, 1).c_str(),
       isValid ? i18nGet("sms_valid_ok") : i18nGet("sms_valid_garbled"));
  
  return isValid;
}

// 处理单条短信
bool processSingleSMS(const String& sender, const String& content, SmsSlot slot) {
  String timestamp = getTimestampMsString();
  String status = SMSStatus::PENDING_FORWARD;
  String storedContent = content;

  if (!isValidSMSContent(content)) {
    status = SMSStatus::INVALID;
    storedContent = i18nFormat("sms_garbled_filtered");
  } else if (!smsFilter.shouldForwardSMS(sender, content)) {
    status = SMSStatus::FILTERED;
  }

  int recordId = smsStorage.saveSMS(sender, storedContent, timestamp, status);
  if (recordId <= 0) {
    logManager.addLog(LOG_ERROR, "SMS", "Storage admission failed; retaining SIM message");
    requestSMSFullScan();
    return false;
  }

  statisticsManager.incrementSMSReceived();
  statisticsManager.updateLastSMS(sender);
  sleepManager.updateActivity();

  if (status == SMSStatus::INVALID) {
    LOGW("SMS", "sms_garbled_skip", sender.c_str());
  } else if (status == SMSStatus::FILTERED) {
    LOGI("SMS", "sms_filtered", sender.c_str());
    statisticsManager.incrementSMSFiltered();
  } else {
    String contentSummary = "len=";
    contentSummary += String(content.length());
    LOGI("SMS", "sms_received_log", timestamp.c_str(), sender.c_str(), contentSummary.c_str());
    notificationManager.forwardSMS(sender, content, 0, recordId, false);
  }

  if (slot.valid()) queueSMSDelete(slot);
  return true;
}

static String normalizeSender(const String& sender) {
  String s = sender;
  s.trim();
  if (s.isEmpty()) return "Unknown";

  bool hasLetter = false;
  bool hasNonAscii = false;
  String digits = "";
  bool keepPlus = s.startsWith("+");

  for (int i = 0; i < s.length(); i++) {
    unsigned char c = (unsigned char)s.charAt(i);
    if ((c >= '0' && c <= '9')) {
      digits += static_cast<char>(c);  // Arduino String appends unsigned char as a decimal number.
    } else if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) {
      hasLetter = true;
    } else if (c >= 0x80) {
      hasNonAscii = true;
    }
  }

  if (hasLetter || hasNonAscii) return s;
  if (digits.length() >= 3) {
    return keepPlus ? ("+" + digits) : digits;
  }
  return "Unknown";
}

// 3GPP TS 23.038 §4: MWI bit 3 indicates activity, not the alphabet.
enum class SmsAlphabet { Gsm7, EightBit, Ucs2, Compressed };

static SmsAlphabet smsAlphabet(int dcs) {
  if (dcs < 0x80) {  // General and automatic-deletion groups
    if (dcs & 0x20) return SmsAlphabet::Compressed; // Not supported; retain the SIM copy.
    if ((dcs & 0x0c) == 0x08) return SmsAlphabet::Ucs2;
    if ((dcs & 0x0c) == 0x04) return SmsAlphabet::EightBit;
  } else if ((dcs >> 4) == 0xe) {
    return SmsAlphabet::Ucs2; // Store MWI, UCS2
  } else if ((dcs >> 4) == 0xf && (dcs & 0x04)) {
    return SmsAlphabet::EightBit; // Class coding: bit 2 selects the alphabet.
  }
  return SmsAlphabet::Gsm7; // Includes C/D MWI groups and reserved codings.
}

// 解析完整PDU并提取用户数据
PDUInfo parsePDU(const String& pduData) {
  PDUInfo info = {"", 0, false, 0, 0, 0, "", 0, 0, 0, 0};
  if (pduData.length() < 20 || !isHexPayload(pduData)) return info;
  
  // 转换为字节数组
  std::vector<uint8_t> p;
  for (int i = 0; i < pduData.length() - 1; i += 2) {
    p.push_back(strtol(pduData.substring(i, i + 2).c_str(), NULL, 16));
  }
    
    if (p.size() < 10) return info;
    
    int idx = 0;
    
    // SMSC长度和地址
    uint8_t smscLen = p[idx++];
    idx += smscLen; // 跳过SMSC
    
    if (idx >= p.size()) return info;
    
    // PDU类型
    uint8_t pduType = p[idx++];
    if ((pduType & 0x03) != 0) return info;
    info.hasUDH = (pduType & 0x40) != 0;
    
    if (idx >= p.size()) return info;
    
    // 发送方地址
    uint8_t senderLen = p[idx++]; // 数字个数
    if (idx >= p.size()) return info;
    
    uint8_t toa = p[idx++]; // 地址类型
    bool alphaAddr = ((toa & 0x70) == 0x50);
    int senderBytes = (senderLen + 1) / 2;
    
    if (idx + senderBytes > p.size()) return info;
    
    if (alphaAddr) {
      // 字母数字地址：GSM 7-bit
      String senderHex = "";
      senderHex.reserve(senderBytes * 2);
      for (int i = 0; i < senderBytes; i++) {
        char hex[3];
        sprintf(hex, "%02X", p[idx + i]);
        senderHex += hex;
      }
      int septetCount = getAlphaAddressSeptetCount(senderLen, senderBytes);
      String decoded = decode7Bit(senderHex, septetCount);
      info.sender = normalizeSender(decoded.isEmpty() ? senderHex : decoded);
    } else {
      // 数字地址：BCD解码，并过滤非法nibble，避免产生';','<','='等乱码
      for (int i = 0; i < senderBytes && info.sender.length() < senderLen; i++) {
        uint8_t b = p[idx + i];
        uint8_t lo = b & 0x0F;
        uint8_t hi = (b >> 4) & 0x0F;
        if (lo <= 9 && info.sender.length() < senderLen) info.sender += char('0' + lo);
        if (hi <= 9 && hi != 0x0F && info.sender.length() < senderLen) info.sender += char('0' + hi);
      }
      if ((toa & 0x70) == 0x10 && !info.sender.startsWith("+")) {
        info.sender = "+" + info.sender;
      }
      info.sender = normalizeSender(info.sender);
    }
    idx += senderBytes;
    
    if (idx + 9 > p.size()) return info; // PID + DCS + SCTS
    
    // 跳过PID
    idx++;
    
    // DCS
    info.dcs = p[idx++];
    
    // 跳过SCTS（7字节）
    idx += 7;
    
    if (idx >= p.size()) return info;
    
    // UDL
    uint8_t udl = p[idx++];
    info.udl = udl;

    SmsAlphabet alphabet = smsAlphabet(info.dcs);
    if (alphabet == SmsAlphabet::Compressed) return info;
    bool is7bit = alphabet == SmsAlphabet::Gsm7;
    int udBytes = is7bit ? (int)((udl * 7 + 7) / 8) : udl;
    if (idx + udBytes > p.size()) return info;

    // 用户数据
    const uint8_t* ud = p.data() + idx;
    const uint8_t* userData = ud;
    int userDataLen = udBytes;
    info.udhBytes = 0;
    info.septetCount = is7bit ? udl : 0;
    info.skipBits = 0;
    
    // 处理UDH
    if (info.hasUDH && udBytes > 0) {
      uint8_t udhl = ud[0];
      int udhBytes = 1 + udhl;
      if (udhBytes > udBytes) return info;
      if (udhBytes <= udBytes) {
        userData = ud + udhBytes; // 跳过UDH
        userDataLen = udBytes - udhBytes;
        info.udhBytes = udhBytes;
        if (is7bit) {
          info.skipBits = (7 - ((udhBytes * 8) % 7)) % 7;
          int udhSeptets = (udhBytes * 8 + 6) / 7;
          info.septetCount = (int)udl - udhSeptets;
          if (info.septetCount < 0) info.septetCount = 0;
        }
        
        // 解析UDH中的长短信标识
        int pos = 1;
        while (pos + 1 < 1 + udhl) {
          uint8_t iei = ud[pos];
          uint8_t iedl = ud[pos + 1];
          if (pos + 1 + iedl > udhl) break;
          
          if (iei == 0x00 && iedl == 0x03 && pos + 4 < 1 + udhl) {
            // 8-bit ref
            info.ref = ud[pos + 2];
            info.total = ud[pos + 3];
            info.seq = ud[pos + 4];
            break;
          } else if (iei == 0x08 && iedl == 0x04 && pos + 5 < 1 + udhl) {
            // 16-bit ref
            info.ref = (uint16_t(ud[pos + 2]) << 8) | ud[pos + 3];
            info.total = ud[pos + 4];
            info.seq = ud[pos + 5];
            break;
          }
          pos += 2 + iedl;
        }
      }
    }
    
  // 转换用户数据为hex字符串
  for (int i = 0; i < userDataLen; i++) {
    char hex[3];
    sprintf(hex, "%02X", userData[i]);
    info.userData += hex;
  }
  info.valid = !info.sender.isEmpty();
  return info;
}

// 从PDU数据中提取短信内容
static String decodePduContent(const PDUInfo& info) {
  if (info.userData.isEmpty()) return "";
  
  // 根据DCS解码
  SmsAlphabet alphabet = smsAlphabet(info.dcs);
  if (alphabet == SmsAlphabet::Ucs2) {
    return decodeUCS2BE(info.userData);
  }
  if (alphabet == SmsAlphabet::EightBit) {
    return decode8Bit(info.userData, info.userData.length() / 2);
  }
  return decode7BitWithOffset(info.userData, info.septetCount, info.skipBits);
}

// 7bit解码函数（兼容UDH对齐）
String decode7Bit(const String& hexData, int length) {
  return decode7BitWithOffset(hexData, length, 0);
}

String decode7BitWithOffset(const String& hexData, int septetCount, int skipBits) {
  if (hexData.length() == 0 || septetCount <= 0) return "";
  
  std::vector<uint8_t> bytes;
  for (int i = 0; i < hexData.length() - 1; i += 2) {
    bytes.push_back(strtol(hexData.substring(i, i + 2).c_str(), NULL, 16));
  }
  
  String result = "";
  
  auto getSeptet = [&](int index, uint8_t &out) -> bool {
    int bitIndex = index * 7 + skipBits;
    int byteIndex = bitIndex / 8;
    int bitOffset = bitIndex % 8;
    if (byteIndex >= (int)bytes.size()) return false;
    uint8_t v = 0;
    if (bitOffset <= 1) {
      v = (bytes[byteIndex] >> bitOffset) & 0x7F;
    } else {
      v = (bytes[byteIndex] >> bitOffset) & (0x7F >> (bitOffset - 1));
      if (byteIndex + 1 < (int)bytes.size()) {
        v |= (bytes[byteIndex + 1] << (8 - bitOffset)) & 0x7F;
      }
    }
    out = v;
    return true;
  };
  
  auto appendBasic = [&](uint8_t v) {
    switch (v) {
      case 0x00: result += "@"; break;
      case 0x01: result += "£"; break;
      case 0x02: result += "$"; break;
      case 0x03: result += "¥"; break;
      case 0x04: result += "è"; break;
      case 0x05: result += "é"; break;
      case 0x06: result += "ù"; break;
      case 0x07: result += "ì"; break;
      case 0x08: result += "ò"; break;
      case 0x09: result += "Ç"; break;
      case 0x0A: result += "\n"; break;
      case 0x0B: result += "Ø"; break;
      case 0x0C: result += "ø"; break;
      case 0x0D: result += "\r"; break;
      case 0x0E: result += "Å"; break;
      case 0x0F: result += "å"; break;
      case 0x10: result += "Δ"; break;
      case 0x11: result += "_"; break;
      case 0x12: result += "Φ"; break;
      case 0x13: result += "Γ"; break;
      case 0x14: result += "Λ"; break;
      case 0x15: result += "Ω"; break;
      case 0x16: result += "Π"; break;
      case 0x17: result += "Ψ"; break;
      case 0x18: result += "Σ"; break;
      case 0x19: result += "Θ"; break;
      case 0x1A: result += "Ξ"; break;
      case 0x1C: result += "Æ"; break;
      case 0x1D: result += "æ"; break;
      case 0x1E: result += "ß"; break;
      case 0x1F: result += "É"; break;
      case 0x24: result += "¤"; break;
      case 0x40: result += "¡"; break;
      case 0x5B: result += "Ä"; break;
      case 0x5C: result += "Ö"; break;
      case 0x5D: result += "Ñ"; break;
      case 0x5E: result += "Ü"; break;
      case 0x5F: result += "§"; break;
      case 0x60: result += "¿"; break;
      case 0x7B: result += "ä"; break;
      case 0x7C: result += "ö"; break;
      case 0x7D: result += "ñ"; break;
      case 0x7E: result += "ü"; break;
      case 0x7F: result += "à"; break;
      default:
        if (v >= 0x20 && v <= 0x7E) {
          result += (char)v;
        }
        break;
    }
  };
  
  auto appendExt = [&](uint8_t v) {
    switch (v) {
      case 0x0A: result += "\f"; break;
      case 0x14: result += "^"; break;
      case 0x28: result += "{"; break;
      case 0x29: result += "}"; break;
      case 0x2F: result += "\\"; break;
      case 0x3C: result += "["; break;
      case 0x3D: result += "~"; break;
      case 0x3E: result += "]"; break;
      case 0x40: result += "|"; break;
      case 0x65: result += "€"; break;
      default: break;
    }
  };
  
  for (int i = 0; i < septetCount; i++) {
    uint8_t v = 0;
    if (!getSeptet(i, v)) break;
    if (v == 0x1B) {
      if (i + 1 < septetCount) {
        uint8_t ext = 0;
        if (getSeptet(i + 1, ext)) {
          appendExt(ext);
        }
        i++;
      }
      continue;
    }
    appendBasic(v);
  }
  
  return result;
}

String decode8Bit(const String& hexData, int length) {
  if (hexData.length() == 0 || length <= 0) return "";
  
  String result = "";
  int maxBytes = min(length, (int)(hexData.length() / 2));
  for (int i = 0; i < maxBytes; i++) {
    uint8_t b = strtol(hexData.substring(i * 2, i * 2 + 2).c_str(), NULL, 16);
    if ((b >= 32 && b <= 126) || b == '\n' || b == '\r' || b == '\t') {
      result += (char)b;
    } else if (b >= 0x80) {
      appendUtf8CodePoint(result, decodeWindows1252Byte(b));
    } else {
      result += '.';
    }
  }
  return result;
}

static uint32_t decodeWindows1252Byte(uint8_t byteValue) {
  static const uint16_t cp1252Map[32] = {
    0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
    0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
    0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
    0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178
  };

  if (byteValue >= 0x80 && byteValue <= 0x9F) {
    uint16_t mapped = cp1252Map[byteValue - 0x80];
    if (mapped >= 0x20 && mapped != 0x0081 && mapped != 0x008D && mapped != 0x008F &&
        mapped != 0x0090 && mapped != 0x009D) {
      return mapped;
    }
    return '.';
  }
  if (byteValue >= 0xA0) {
    return byteValue;
  }
  return '.';
}

// 提取原始内容
String extractRawContent(const String& rawData) {
  int headerPos = rawData.indexOf("+CMGR:");
  if (headerPos < 0) headerPos = rawData.indexOf("+CMGL:");
  if (headerPos >= 0) {
    int lineEnd = rawData.indexOf('\n', headerPos);
    if (lineEnd >= 0) {
      int nextLineStart = lineEnd + 1;
      int nextLineEnd = rawData.indexOf('\n', nextLineStart);
      if (nextLineEnd < 0) nextLineEnd = rawData.indexOf("OK", nextLineStart);
      if (nextLineEnd < 0) nextLineEnd = rawData.length();
      
      String nextLine = rawData.substring(nextLineStart, nextLineEnd);
      nextLine.trim();
      
      if (nextLine.startsWith("\"") && nextLine.endsWith("\"")) {
        nextLine = nextLine.substring(1, nextLine.length() - 1);
      }
      
      // 只检查是否为有效hex字符串（移除'0'开头限制）
      if (nextLine.length() > 0) {
        return nextLine;
      }
    }
  }
  return "";
}

// 验证PDU长度
bool validatePduLength(const String &pduHex, int tpduLength) {
  String pdu = pduHex;
  pdu.trim();
  if (pdu.length() < 2) return false; // 至少要有1字节SMSC长度
  int smscLen = strtol(pdu.substring(0, 2).c_str(), NULL, 16);
  int expected = (1 + smscLen + tpduLength) * 2; // 全部字节转成HEX字符数
  return pdu.length() == expected;
}

// 解析CMT数据（分离第一行和纯hex第二行）
CMTData parseCMTData(const String& cmtData) {
  CMTData result = {0, ""};
  
  // 查找+CMT:行
  int cmtPos = cmtData.indexOf("+CMT:");
  if (cmtPos < 0) return result;
  
  // 提取第一行（+CMT行）
  int firstLineEnd = cmtData.indexOf('\n', cmtPos);
  if (firstLineEnd < 0) return result;
  
  String cmtLine = cmtData.substring(cmtPos, firstLineEnd);
  
  // 从+CMT行提取length参数（最后一个数字）
  int lastComma = cmtLine.lastIndexOf(',');
  if (lastComma > 0) {
    String lengthStr = cmtLine.substring(lastComma + 1);
    lengthStr.trim();
    result.length = lengthStr.toInt();
  }
  
  // 提取第二行（纯hex PDU数据）
  int secondLineStart = firstLineEnd + 1;
  int secondLineEnd = cmtData.indexOf('\n', secondLineStart);
  if (secondLineEnd < 0) secondLineEnd = cmtData.length();
  
  String pduLine = cmtData.substring(secondLineStart, secondLineEnd);
  pduLine.trim();
  
  // 验证PDU数据长度
  if (result.length > 0) {
    if (validatePduLength(pduLine, result.length)) {
      result.pduHex = pduLine;
      LOGD("CMT_PARSE", "cmt_pdu_length_ok", String(result.length).c_str(), String(pduLine.length()).c_str());
    } else {
      LOGW("CMT_PARSE", "cmt_pdu_length_fail", String(result.length).c_str(), String(pduLine.length()).c_str());
      result.pduHex = pduLine; // 仍然使用数据，但记录警告
    }
  } else {
    // 如果无法从CMT行解析长度，直接使用PDU数据
    result.pduHex = pduLine;
    LOGD("CMT_PARSE", "cmt_pdu_length_full", String(pduLine.length()).c_str());
  }
  
  return result;
}

// 长短信会话管理
struct CMTSession {
  bool used;
  String key;
  uint16_t ref;
  String sender;
  uint8_t total;
  uint8_t received;
  String parts[MAX_CMT_SESSION_PARTS];
  unsigned long lastSeen;
};

CMTSession cmtSessions[6];

// 存储分片并尝试拼接
String storeSegmentAndAssemble(const String& sender, uint16_t ref, uint8_t total, uint8_t seq, const String& payloadText) {
  cleanupLongSMSBuffers();

  if (total == 0 || total > MAX_CMT_SESSION_PARTS || seq == 0 || seq > total) {
    LOGW("LONG_SMS", "long_sms_parse_fail");
    return "";
  }

  String key = sender + ":" + String(ref);
  int idx = -1;
  
  // 找已有会话
  for (int i = 0; i < 6; ++i) {
    if (cmtSessions[i].used && cmtSessions[i].key == key) {
      idx = i;
      break;
    }
  }
  
  // 找空槽
  if (idx == -1) {
    for (int i = 0; i < 6; ++i) {
      if (!cmtSessions[i].used) {
        idx = i;
        break;
      }
    }
  }
  
  if (idx == -1) return ""; // 无可用槽
  
  // 初始化新会话
  if (!cmtSessions[idx].used) {
    cmtSessions[idx].used = true;
    cmtSessions[idx].key = key;
    cmtSessions[idx].ref = ref;
    cmtSessions[idx].sender = sender;
    cmtSessions[idx].total = total;
    cmtSessions[idx].received = 0;
    for (int partIndex = 0; partIndex < MAX_CMT_SESSION_PARTS; ++partIndex) {
      cmtSessions[idx].parts[partIndex] = "";
    }
  }
  
  // 存储分片
  if (cmtSessions[idx].parts[seq-1].length() == 0) {
    cmtSessions[idx].parts[seq-1] = payloadText;
    cmtSessions[idx].received++;
  }
  cmtSessions[idx].lastSeen = millis();
  
  // 检查是否收齐
  if (cmtSessions[idx].received >= cmtSessions[idx].total) {
    String full = "";
    for (int p = 0; p < cmtSessions[idx].total; ++p) {
      full += cmtSessions[idx].parts[p];
    }
    // 释放会话
    cmtSessions[idx].used = false;
    return full;
  }
  
  return ""; // 未收齐
}

// 处理CMT PDU数据
static void handleReceivedPDU(const String& pduHex, SmsSlot slot, bool listEntry) {
  // 从PDU解析所有信息
  PDUInfo info = parsePDU(pduHex);
  
  if (!info.valid) {
    LOGW("SMS_CMT", "sms_cmt_sender_parse_fail");
    if (slot.valid()) requestSMSFullScan();
    return;
  }
  
  LOGD("SMS_CMT", "sms_cmt_parsed", info.sender.c_str(), String(info.dcs, HEX).c_str());
  
  // 处理长短信或普通短信
  if (info.hasUDH && info.total > 1) {
    LOGI("SMS_CMT", "sms_cmt_long_fragment",
         info.sender.c_str(),
         String(info.ref).c_str(),
         String(info.seq).c_str(),
         String(info.total).c_str());
    
    handleLongSMSFragment(info, slot, listEntry);
  } else {
    processSingleSMS(info.sender, decodePduContent(info), slot);
  }
}

void handleCMTPDU(const String& pduHex) {
  handleReceivedPDU(pduHex, {});
}

// 处理CMT短信数据
void handleCMTSMS(const String& cmtData) {
  CMTData cmt = parseCMTData(cmtData);
  
  if (cmt.pduHex.isEmpty()) {
    LOGW("SMS_CMT", "sms_cmt_parse_fail");
    return;
  }
  
  handleCMTPDU(cmt.pduHex);
}

// CMT短信缓存
std::vector<String> pendingCMTMessages;

// 存储待处理的CMT短信（纯PDU hex）
void storePendingCMTSMS(const String& pduHex) {
  pendingCMTMessages.push_back(pduHex);
  LOGD("SMS_CMT", "sms_cmt_pending_count", String(pendingCMTMessages.size()).c_str());
}

// 处理所有待处理的CMT短信
void processPendingCMTSMS() {
  LOGI("SMS_CMT", "sms_cmt_process_start", String(pendingCMTMessages.size()).c_str());
  
  for (const String& pduHex : pendingCMTMessages) {
    handleCMTPDU(pduHex); // 直接处理PDU
  }
  
  pendingCMTMessages.clear();
}



// 清空临时存储
void cleanupLongSMSBuffers() {
  unsigned long now = millis();

  for (auto senderIt = longSMSBuffer.begin(); senderIt != longSMSBuffer.end();) {
    auto& refGroups = senderIt->second;
    for (auto refIt = refGroups.begin(); refIt != refGroups.end();) {
      bool expired = false;
      for (const auto& partEntry : refIt->second) {
        if (now - partEntry.second.timestamp >= LONG_SMS_FRAGMENT_TIMEOUT_MS) {
          expired = true;
          break;
        }
      }

      if (expired) {
        LOGW("LONG_SMS", "long_sms_wait_more");
        requestSMSFullScan();
        refIt = refGroups.erase(refIt);
      } else {
        ++refIt;
      }
    }

    if (refGroups.empty()) {
      senderIt = longSMSBuffer.erase(senderIt);
    } else {
      ++senderIt;
    }
  }

  for (int sessionIndex = 0; sessionIndex < 6; sessionIndex++) {
    if (cmtSessions[sessionIndex].used &&
        now - cmtSessions[sessionIndex].lastSeen >= LONG_SMS_FRAGMENT_TIMEOUT_MS) {
      LOGW("LONG_SMS", "long_sms_wait_more");
      cmtSessions[sessionIndex].used = false;
      cmtSessions[sessionIndex].key = "";
      cmtSessions[sessionIndex].sender = "";
      cmtSessions[sessionIndex].received = 0;
      cmtSessions[sessionIndex].total = 0;
      for (int partIndex = 0; partIndex < MAX_CMT_SESSION_PARTS; partIndex++) {
        cmtSessions[sessionIndex].parts[partIndex] = "";
      }
    }
  }
}
