#include "sd_card_check.h"
#include "sim7670g_manager.h"  // Board pin map
#include "log_manager.h"
#include <driver/sdmmc_host.h>
#include <ff.h>
#include <diskio_impl.h>
#include <diskio_sdmmc.h>
#include <sdmmc_cmd.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <limits.h>
#include <memory>
#include <new>

namespace {
portMUX_TYPE checkLock = portMUX_INITIALIZER_UNLOCKED;
SdCardCheck latest;

SdCardCheck failure(const char* stage, const char* error, SdCheckState state = SdCheckState::MountFailed) {
  SdCardCheck result;
  result.state = state;
  result.stage = stage;
  result.driverError = error;
  return result;
}

SdCardCheck fatFailure(FRESULT code, bool unmount) {
  const char* name;
  switch (code) {
    case FR_NO_FILESYSTEM: name = "FR_NO_FILESYSTEM"; break;
    case FR_DISK_ERR: name = "FR_DISK_ERR"; break;
    case FR_NOT_READY: name = "FR_NOT_READY"; break;
    case FR_INT_ERR: name = "FR_INT_ERR"; break;
    case FR_NOT_ENOUGH_CORE: name = "FR_NOT_ENOUGH_CORE"; break;
    default: name = "FRESULT"; break;
  }
  auto result = failure(unmount ? "fat_unmount" : "fat_mount", name,
                        unmount ? SdCheckState::UnmountFailed : SdCheckState::MountFailed);
  result.fatResult = static_cast<int>(code);
  return result;
}

// No VFS path, file operations or formatting are needed. Mount immediately so
// FatFs actually reads the volume. Its convenience wrapper discards the FRESULT.
SdCardCheck checkVolume(sdmmc_card_t& card) {
  BYTE drive;
  esp_err_t err = ff_diskio_get_drive(&drive);
  if (err != ESP_OK) return failure("fat_setup", esp_err_to_name(err));
  // Large sector window: allocate only during a manual check, not on the task stack.
  static std::unique_ptr<FATFS> volume;
  volume.reset(new (std::nothrow) FATFS{});
  if (!volume) return failure("fat_setup", esp_err_to_name(ESP_ERR_NO_MEM));
  ff_diskio_register_sdmmc(drive, &card);
  const TCHAR path[] = {static_cast<TCHAR>('0' + drive), ':', 0};
  const FRESULT mount = f_mount(volume.get(), path, 1);
  // Even a failed immediate mount can have registered the work area.
  const FRESULT unmount = f_mount(nullptr, path, 0);
  if (unmount != FR_OK) return fatFailure(unmount, true); // retain volume, card and slot until reboot
  ff_diskio_unregister(drive);
  volume.reset();
  if (mount != FR_OK) return fatFailure(mount, false);

  SdCardCheck result;
  result.state = SdCheckState::Ok;
  if (card.csd.sector_size > 0) {
    result.capacityBytes = static_cast<uint64_t>(static_cast<uint32_t>(card.csd.capacity)) * card.csd.sector_size;
  }
  return result;
}

SdCardCheck probeCard() {
  sdmmc_host_t host = SDMMC_HOST_DEFAULT();
  // Native SD on the V1 bus; no guessed alternate pin maps or SPI fallback.
  host.flags &= ~(SDMMC_HOST_FLAG_4BIT | SDMMC_HOST_FLAG_8BIT | SDMMC_HOST_FLAG_DDR);
  host.max_freq_khz = SDMMC_FREQ_PROBING;  // This is a mount check, not a speed test.
  sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
  slot.width = 1;
  slot.clk = static_cast<gpio_num_t>(SDMMC_CLK);
  slot.cmd = static_cast<gpio_num_t>(SDMMC_CMD);
  slot.d0 = static_cast<gpio_num_t>(SDMMC_DATA);
  slot.d1 = slot.d2 = slot.d3 = slot.d4 = slot.d5 = slot.d6 = slot.d7 = GPIO_NUM_NC;
  slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

  esp_err_t err = sdmmc_host_init();
  if (err != ESP_OK) return failure("host_init", esp_err_to_name(err));
  err = sdmmc_host_init_slot(host.slot, &slot);
  SdCardCheck result;
  if (err != ESP_OK) {
    result = failure("slot_init", esp_err_to_name(err));
  } else {
    // The disk driver borrows this pointer; keep it valid even if unlink fails.
    static sdmmc_card_t card;
    err = sdmmc_card_init(&host, &card);
    result = err == ESP_OK ? checkVolume(card) : failure("card_init", esp_err_to_name(err));
  }
  if (result.state != SdCheckState::UnmountFailed) {
    err = sdmmc_host_deinit_slot(host.slot);
    if (err != ESP_OK) return failure("host_deinit", esp_err_to_name(err), SdCheckState::UnmountFailed);
  }
  return result;
}

void checkWorker(void*) {
  // On V1 GPIO46 is DAT3/CS, not the insertion switch. Do not drive it.
  pinMode(SD_CD_PIN, INPUT_PULLUP);
  SdCardCheck reading = probeCard();
  pinMode(SD_CD_PIN, INPUT);
  if (reading.fatResult >= 0) {
    LOGW("SD", "sd_check_fat_failure", reading.stage, reading.driverError, reading.fatResult);
  } else if (reading.driverError) {
    LOGW("SD", "sd_check_failure", reading.stage, reading.driverError);
  }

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
