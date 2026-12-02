#include "sd_card_check.h"
#include "sim7670g_manager.h"  // Board pin map
#include <driver/sdmmc_host.h>
#include <esp_vfs_fat.h>
#include <sdmmc_cmd.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <limits.h>

namespace {
constexpr char mountPath[] = "/sdcheck";
portMUX_TYPE checkLock = portMUX_INITIALIZER_UNLOCKED;
SdCardCheck latest;

void checkWorker(void*) {
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  // Keep the driver's deinit flags; restrict only the bus width and speed.
  host.flags &= ~(SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_8BIT | SDMMC_HOST_FLAG_DDR);
  host.max_freq_khz = SDMMC_FREQ_PROBING;  // This is a mount check, not a speed test.
  sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
  slot.width = 1;
  slot.clk = static_cast<gpio_num_t>(SDMMC_CLK);
  slot.cmd = static_cast<gpio_num_t>(SDMMC_CMD);
  slot.d0 = static_cast<gpio_num_t>(SDMMC_DATA);
  slot.d1 = slot.d2 = slot.d3 = slot.d4 = slot.d5 = slot.d6 = slot.d7 = GPIO_NUM_NC;
  slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

  // On V1 GPIO46 is the card's DAT3/CS, not the socket's insertion switch.
  // Bias it high during CMD0 so the card stays in native SD mode; never drive it.
  pinMode(SD_CD_PIN, INPUT_PULLUP);
  esp_vfs_fat_sdmmc_mount_config_t config = {};
  config.format_if_mount_failed = false;
  config.max_files = 1;
  sdmmc_card_t* card = nullptr;
  SdCardCheck reading;
  esp_err_t err = esp_vfs_fat_sdmmc_mount(mountPath, &host, &slot, &config, &card);
  if (err == ESP_OK) {
    // Read the card geometry already obtained by the driver. No file opens,
    // directory listing, free-space scan or write test on removable media.
    if (card->csd.sector_size > 0) {
      const uint32_t sectors = static_cast<uint32_t>(card->csd.capacity);
      reading.capacityBytes = static_cast<uint64_t>(sectors) * card->csd.sector_size;
    }
    err = esp_vfs_fat_sdcard_unmount(mountPath, card);
    reading.state = err == ESP_OK ? SdCheckState::Ok : SdCheckState::UnmountFailed;
  } else {
    reading.state = SdCheckState::MountFailed;
  }
  pinMode(SD_CD_PIN, INPUT);
  if (err != ESP_OK) reading.driverError = esp_err_to_name(err);

  portENTER_CRITICAL(&checkLock);
  reading.id = latest.id;
  latest = reading;
  portEXIT_CRITICAL(&checkLock);
  vTaskDelete(nullptr);
}
}  // namespace

SdCheckStart startSdCardCheck(int& id) {
  id = 0;
  portENTER_CRITICAL(&checkLock);
  const SdCardCheck previous = latest;
  if (previous.id && previous.state == SdCheckState::Checking) {
    portEXIT_CRITICAL(&checkLock);
    return SdCheckStart::Busy;
  }
  if (previous.state == SdCheckState::UnmountFailed) {
    portEXIT_CRITICAL(&checkLock);
    return SdCheckStart::NeedsRestart;  // Do not reuse a possibly live mount.
  }
  id = previous.id == INT_MAX ? 1 : previous.id + 1;
  latest = SdCardCheck{id};
  portEXIT_CRITICAL(&checkLock);

  // Keep potentially slow SD I/O off the Arduino loop. Allocate and free the
  // SDMMC interrupt on the same core, including on an unsuccessful probe.
  if (xTaskCreatePinnedToCore(checkWorker, "sd-check", 6144, nullptr, 1, nullptr, xPortGetCoreID()) != pdPASS) {
    portENTER_CRITICAL(&checkLock);
    latest = previous;
    portEXIT_CRITICAL(&checkLock);
    id = 0;
    return SdCheckStart::Unavailable;
  }
  return SdCheckStart::Started;
}

bool getSdCardCheck(int id, SdCardCheck& result) {
  portENTER_CRITICAL(&checkLock);
  const bool found = id > 0 && id == latest.id;
  if (found) result = latest;
  portEXIT_CRITICAL(&checkLock);
  return found;
}
