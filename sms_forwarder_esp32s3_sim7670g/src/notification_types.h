#ifndef NOTIFICATION_TYPES_H
#define NOTIFICATION_TYPES_H

#include <cstdint>

enum class NotificationKind { Sms, System, DailyReport, WeeklyReport, RoamingAlert, Test };
enum class ForwardAdmission { Queued, Deferred, Rejected, StorageError };

struct NotificationTestResult {
  uint32_t id = 0;
  bool complete = false;
  uint8_t enabledMask = 0;
  uint8_t successMask = 0;
};

#endif
