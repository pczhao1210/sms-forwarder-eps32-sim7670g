#pragma once

#include "config_manager.h"

struct NotificationChannel {
  uint8_t mask; // Stable bit in queued test results, independent of display order.
  const char* id;
  const char* nameKey;
  const char* formToggle;
  bool (*enabled)(const NotificationSettings&);
  bool& (*toggle)(NotificationSettings&);
  bool (*send)(const String&, const String&, const NotificationSettings&);
};

extern const NotificationChannel notificationChannels[6];
