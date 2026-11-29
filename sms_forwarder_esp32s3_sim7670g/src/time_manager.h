#ifndef TIME_MANAGER_H
#define TIME_MANAGER_H

#include <Arduino.h>

bool initTimeSync();
struct ManualTimeSyncResult {
  int id = 0;
  bool complete = false;
  String source = "none";
};
int startManualTimeSync();
const ManualTimeSyncResult& getManualTimeSyncResult();
bool isTimeSynced();
bool syncTimeFromModem();
void pollTimeSyncRecovery(bool modemRegistered);
uint64_t getEpochMillis();
int getConfiguredTimezoneOffsetMinutes();
int getConfiguredLocalMinuteOfDay();
bool getConfiguredLocalTime(struct tm& timeinfo);
const char* getTimeSyncSource();
String getTimestampMsString();

#endif
