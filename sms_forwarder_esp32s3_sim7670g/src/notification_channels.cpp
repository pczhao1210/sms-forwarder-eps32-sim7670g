#include "notification_channels.h"
#include "notification_manager.h"

template <auto Section>
static constexpr NotificationChannel channel(uint8_t bit, const char* id, const char* name, const char* toggle,
                                             decltype(NotificationChannel::send) send) {
  return {static_cast<uint8_t>(1U << bit), id, name, toggle,
          [](const NotificationSettings& s) { return (s.*Section).enabled; },
          [](NotificationSettings& s) -> bool& { return (s.*Section).enabled; }, send};
}

const NotificationChannel notificationChannels[] = {
  channel<&NotificationSettings::bark>(0, "bark", "web_channel_bark", "bark-enabled", NotificationManager::sendToBark),
  channel<&NotificationSettings::serverChan>(1, "serverChan", "web_channel_serverchan", "serverchan-enabled", NotificationManager::sendToServerChan),
  channel<&NotificationSettings::telegram>(2, "telegram", "web_channel_telegram", "telegram-enabled", NotificationManager::sendToTelegram),
  channel<&NotificationSettings::dingtalk>(3, "dingtalk", "web_channel_dingtalk", "dingtalk-enabled", NotificationManager::sendToDingTalk),
  channel<&NotificationSettings::feishu>(4, "feishu", "web_channel_feishu", "feishu-enabled", NotificationManager::sendToFeishu),
  channel<&NotificationSettings::custom>(5, "custom", "web_channel_custom", "custom-enabled", NotificationManager::sendToCustom),
};
