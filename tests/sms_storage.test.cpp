#include <cassert>
#include <iostream>
#include <sys/stat.h>
#include "SPIFFS.h"

static int fakeSpiffsStat(const char* path, struct stat* st) {
  std::string name(path);
  assert(name.rfind("/spiffs/", 0) == 0);
  auto entry = SPIFFS.files.find(name.substr(7));
  if (entry == SPIFFS.files.end()) { errno = ENOENT; return -1; }
  st->st_size = entry->second->size();
  return 0;
}
#define stat(path, st) fakeSpiffsStat(path, st)
#include "../sms_forwarder_esp32s3_sim7670g/src/sms_storage.cpp"
#undef stat

static void reset() {
  FakeFS::writeRemaining = std::numeric_limits<size_t>::max();
  FakeFS::failOpen = false;
  FakeFS::readFailureFile = nullptr;
  FakeFS::corruptOnFlush = false;
  FakeFS::failRenameTo.clear();
  SPIFFS.files.clear();
  assert(smsStorage.init());
}

int main() {
  reset();
  for (int index = 1; index <= MAX_SMS_COUNT; index++) {
    assert(smsStorage.saveSMS("sender", "pending", "123", SMSStatus::PENDING_FORWARD) == index);
  }
  assert(smsStorage.saveSMS("sender", "overflow", "123", SMSStatus::PENDING_FORWARD) == 0);
  assert(smsStorage.init());
  assert(smsStorage.getSMSCount() == MAX_SMS_COUNT);
  assert(smsStorage.getSMSById(1).status == SMSStatus::PENDING_FORWARD);
  assert(smsStorage.updateSMSStatus(2, SMSStatus::FORWARD_SUCCESS));
  assert(smsStorage.saveSMS("sender", "accepted", "123", SMSStatus::PENDING_FORWARD) == 51);
  assert(smsStorage.getSMSById(1).id == 1);
  assert(smsStorage.getSMSById(2).id == 0);

  reset();
  assert(smsStorage.saveSMS("sender", "keep me", "123", SMSStatus::PENDING_FORWARD) == 1);
  SPIFFS.files["/sms.bak"] = std::make_shared<std::string>(*SPIFFS.files.at("/sms.json"));
  const auto candidates = SPIFFS.files;
  FakeFS::failOpen = true;
  assert(!smsStorage.init());
  assert(SPIFFS.files == candidates);
  FakeFS::failOpen = false;
  assert(!smsStorage.clearAllSMS());
  FakeFS::readFailureFile = candidates.at("/sms.json").get();
  for (size_t cut = 0; cut < FakeFS::readFailureFile->size(); ++cut) {
    FakeFS::readRemaining = cut;
    assert(!smsStorage.init() && SPIFFS.files == candidates);
  }
  FakeFS::readFailureFile = nullptr;
  assert(smsStorage.init());
  assert(smsStorage.getSMSById(1).content == "keep me");
  assert(SPIFFS.rename("/sms.json", "/sms.corrupt"));
  SPIFFS.files["/sms.bak"] = std::make_shared<std::string>("{");
  assert(smsStorage.init());
  assert(smsStorage.getSMSById(1).content == "keep me");
  assert(smsStorage.clearAllSMS());
  smsStorage.init();
  assert(smsStorage.saveSMS("sender", "next", "123", SMSStatus::PENDING_FORWARD) == 2);

  reset();
  SPIFFS.files["/sms.json"] = std::make_shared<std::string>("not-json");
  SPIFFS.files["/sms.bak"] = std::make_shared<std::string>("also-not-json");
  const auto invalid = SPIFFS.files;
  assert(!smsStorage.init() && !smsStorage.flush() && SPIFFS.files == invalid);
  SPIFFS.files["/sms.json"] = std::make_shared<std::string>("{\"sms\":[null]}");
  SPIFFS.files["/sms.bak"] = candidates.at("/sms.bak");
  assert(smsStorage.init() && smsStorage.getSMSById(1).content == "keep me");

  reset();
  int admitted = 0;
  while (smsStorage.saveSMS("sender", String(788, 'x'), "123", SMSStatus::PENDING_FORWARD)) admitted++;
  assert(admitted > 0);
  smsStorage.init();
  for (int id = 1; id <= admitted; ++id) {
    assert(smsStorage.updateSMSStatus(id, SMSStatus::RETRY_SCHEDULED, "1733000000000", "push_all_failed", 1));
  }
  smsStorage.init();
  assert(smsStorage.getSMSCount() == admitted);
  for (int id = 1; id <= admitted; ++id) {
    assert(smsStorage.getSMSById(id).lastError == "push_all_failed");
  }

  // Upgrades may already have 50 long pending records. The actual byte limit,
  // not the more conservative new-admission estimate, governs status commits.
  std::string legacy = "{\"nextId\":51,\"sms\":[";
  for (int id = 1; id <= 50; ++id) {
    if (id > 1) legacy += ',';
    legacy += "{\"id\":" + std::to_string(id) + ",\"sender\":\"sender\",\"timestamp\":\"123\","
              "\"status\":\"pending_forward\",\"content\":\"" + std::string(788, 'x') + "\"}";
  }
  SPIFFS.files["/sms.json"] = std::make_shared<std::string>(legacy + "]}");
  assert(smsStorage.init() && smsStorage.getSMSCount() == 50);
  for (int id = 1; id <= 50; ++id) {
    assert(smsStorage.updateSMSStatus(id, SMSStatus::RETRY_SCHEDULED, "1733000000000", "push_all_failed", 1));
  }
  assert(SPIFFS.files.at("/sms.json")->size() <= 48 * 1024);
  assert(smsStorage.init() && smsStorage.getSMSById(50).status == SMSStatus::RETRY_SCHEDULED);

  for (int failure = 0; failure < 4; failure++) {
    reset();
    assert(smsStorage.saveSMS("sender", "old", "123", SMSStatus::PENDING_FORWARD) == 1);
    const auto original = *SPIFFS.files.at("/sms.json");
    if (failure == 0) FakeFS::writeRemaining = 20;
    if (failure == 1) FakeFS::corruptOnFlush = true;
    if (failure == 2) FakeFS::failRenameTo = "/sms.bak";
    if (failure == 3) FakeFS::failRenameTo = "/sms.json";
    assert(smsStorage.saveSMS("sender", "new", "123", SMSStatus::PENDING_FORWARD) == 0);
    assert(smsStorage.getSMSCount() == 1);
    assert(SPIFFS.exists("/sms.json") || SPIFFS.exists("/sms.bak"));
    FakeFS::writeRemaining = std::numeric_limits<size_t>::max();
    FakeFS::corruptOnFlush = false;
    FakeFS::failRenameTo.clear();
    smsStorage.init();
    assert(smsStorage.getSMSById(1).content == "old");
    assert(*SPIFFS.files.at("/sms.json") == original);
  }

  reset();
  int accepted = 0;
  String large(4000, 'x');
  while (smsStorage.saveSMS("sender", large, "123", SMSStatus::RETRY_SCHEDULED)) accepted++;
  assert(accepted > 0 && accepted < MAX_SMS_COUNT);
  smsStorage.init();
  assert(smsStorage.getSMSCount() == accepted);
  assert(smsStorage.getSMSById(1).content == large);
  assert(smsStorage.updateSMSStatus(1, SMSStatus::FORWARD_SUCCESS));
  FakeFS::failOpen = true;
  assert(smsStorage.saveSMS("sender", large, "123", SMSStatus::PENDING_FORWARD) == 0);
  assert(smsStorage.getSMSById(1).status == SMSStatus::FORWARD_SUCCESS);
  FakeFS::failOpen = false;
  assert(smsStorage.saveSMS("sender", large, "123", SMSStatus::PENDING_FORWARD) > 0);
  assert(smsStorage.getSMSById(1).id == 0);
  std::cout << "SMS storage tests passed (production C++).\n";
}