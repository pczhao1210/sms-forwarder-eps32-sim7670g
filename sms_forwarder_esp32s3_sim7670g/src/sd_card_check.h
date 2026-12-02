#pragma once

#include <stdint.h>

enum class SdCheckState { Checking, Ok, MountFailed, UnmountFailed };
struct SdCardCheck {
  int id = 0;
  SdCheckState state = SdCheckState::Checking;
  uint64_t capacityBytes = 0;
  const char* driverError = nullptr;
};

enum class SdCheckStart { Started, Busy, Unavailable, NeedsRestart };
SdCheckStart startSdCardCheck(int& id);
bool getSdCardCheck(int id, SdCardCheck& result);
