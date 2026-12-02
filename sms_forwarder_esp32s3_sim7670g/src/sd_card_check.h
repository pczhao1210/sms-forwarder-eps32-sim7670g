#pragma once

#include <stdint.h>

enum class SdCheckState { Checking, Ok, MountFailed, UnmountFailed };
struct SdCardCheck {
  int id = 0;
  SdCheckState state = SdCheckState::Checking;
  uint64_t capacityBytes = 0;
  const char* driverError = nullptr;
  const char* stage = nullptr;
  int fatResult = -1;  // FRESULT, not an esp_err_t
};

enum class SdCheckStart { Started, Busy, Unavailable, NeedsRestart };
SdCheckStart startSdCardCheck(int& id);
bool getSdCardCheck(int id, SdCardCheck& result);
