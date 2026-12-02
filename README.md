# SMS Forwarder - ESP32-S3 + SIM7670G

English | [中文](README.zh.md)

> Important hardware note: this firmware uses the V1 pin mapping by default. If your ESP32-S3-SIM7670G-4G module was purchased or received in 2026 or later, check whether it is a V2 board before flashing. Leave V1 unchanged. For V2, verify the MAX17048 bus and modem reset/power pins together against the exact board schematic; see [Hardware V2 Pin Notes](sms_forwarder_esp32s3_sim7670g/docs/hardware_v2_pin_changes.md).

Firmware for the Waveshare ESP32-S3-SIM7670G-4G module. It receives SMS through the SIM7670G modem, stores recent messages locally, and forwards them through WiFi-based notification channels from a built-in web console.

## Overview

- Receive SMS in PDU mode and decode GSM 7-bit, UCS2, and 8-bit text.
- Reassemble long SMS fragments before storing or forwarding them.
- Forward messages to Bark, ServerChan, DingTalk, Telegram, Feishu, or a custom webhook.
- Manage WiFi, notification channels, SMS filters, logs, and diagnostics from the web UI.
- Monitor battery status with MAX17048 when the battery circuit is available.
- Provide bilingual UI and logs in English and Chinese.

## Documentation

| Topic | Link |
| --- | --- |
| Waveshare 2026/V2 hardware pin changes | [Hardware V2 Pin Notes](sms_forwarder_esp32s3_sim7670g/docs/hardware_v2_pin_changes.md) |
| PDU decoder test coverage | [PDU Decode Tests](sms_forwarder_esp32s3_sim7670g/docs/pdu_decode_tests.md) |
| Operator MCC/MNC table | [Operator Table Maintenance](sms_forwarder_esp32s3_sim7670g/docs/operator_readme.md) |
| UI/log translation maintenance | [i18n Maintenance Guide](sms_forwarder_esp32s3_sim7670g/docs/i18n_readme.md) |
| Delivery guarantees, credentials, TLS and recovery | [Reliability And Security](sms_forwarder_esp32s3_sim7670g/docs/reliability_security.md) |
| Reproducible host, browser and firmware checks | [Test Guide](tests/README.md) |

## Hardware

- Waveshare ESP32-S3-SIM7670G-4G module
- Nano-SIM card with 4G service
- LTE antenna, recommended for reliable reception
- 18650 battery, optional

Important: Waveshare notes that modules received after 2026-01-01 should use the V2 examples. The examples illustrate possible differences; the actual revision determines the fuel gauge and modem control pins. Check [Hardware V2 Pin Notes](sms_forwarder_esp32s3_sim7670g/docs/hardware_v2_pin_changes.md) before building for newer modules.

## Build And Flash

1. Open [sms_forwarder_esp32s3_sim7670g/sms_forwarder_esp32s3_sim7670g.ino](sms_forwarder_esp32s3_sim7670g/sms_forwarder_esp32s3_sim7670g.ino) in Arduino IDE 2.x.
2. Install ESP32 core `3.3.0`, ArduinoJson `6.21.5`, and Adafruit NeoPixel `1.12.5`. These are the tested versions; ArduinoJson 7 is not a drop-in replacement.
3. Select `ESP32S3 Dev Module`.
4. Identify the V1/V2 hardware revision, set the build and flashing options using the table below, and follow the project-specific partition requirement underneath.
5. Build and upload the firmware over USB.

### Firmware Flashing Settings

V1 and V2 require different PSRAM settings; OPI is not a universal setting. The general settings for each hardware revision are:

| Arduino IDE option | V1 hardware | V2 hardware |
| --- | --- | --- |
| Board | `ESP32S3 Dev Module` | `ESP32S3 Dev Module` |
| USB CDC On Boot | `Disabled` | `Disabled` |
| CPU Frequency | `240MHz` | `240MHz` |
| Flash Size | `16MB (128Mb)` | `16MB (128Mb)` |
| PSRAM | `QSPI PSRAM` | `OPI PSRAM` |
| Flash Mode | `QIO 80MHz` | `QIO 80MHz` |
| Partition Scheme | `16M Flash (3MB APP / 9.9MB FATFS)` | `Custom` |

- **Project-specific partition requirement:** the V1 FATFS partition above is a general reference, not a compatible layout for this project's SPIFFS storage implementation. When flashing this firmware, **select `Custom` for both V1 and V2** and use the sketch's [partitions.csv](sms_forwarder_esp32s3_sim7670g/partitions.csv), with **3 MiB** per application slot. Still select QSPI PSRAM for V1 and OPI PSRAM for V2.
- See [Hardware V2 Pin Notes](sms_forwarder_esp32s3_sim7670g/docs/hardware_v2_pin_changes.md) for revision identification and pin differences, and the [Waveshare FAQ](https://docs.waveshare.net/ESP32-S3-SIM7670G-4G/FAQ/) for the manufacturer's configuration reference.
- `USB CDC On Boot: Disabled` disables native USB CDC, so the firmware's `Serial` console uses UART0. For logs or Web password recovery, connect the USB-to-UART interface wired to UART0 at `115200` baud. To use the ESP32-S3 native USB CDC console instead, select `Enabled`, rebuild and flash, then connect the corresponding native USB interface.
- For modules received after 2026-01-01, use the manufacturer's V2 examples to check the hardware. Before flashing this project, verify the revision-specific map rather than copying example values from [Hardware V2 Pin Notes](sms_forwarder_esp32s3_sim7670g/docs/hardware_v2_pin_changes.md); these menu settings do not automatically select V1/V2 pins.

## First Boot

1. Power on the device after flashing. The default passwords are fixed; reading serial output is not required to sign in.
2. Connect to WiFi AP `SMS-Forwarder-Setup` with password `12345678`.
3. Open `http://192.168.4.1` in a browser.
4. Sign in with username `admin` and password `admin1234`.
5. Configure local WiFi and at least one notification channel.
6. Reboot or wait for the device to reconnect using the saved settings.

Upgrades preserve existing custom Web credentials. A password generated by the previous random-password implementation is restored to `admin1234` only when it exactly matches its old NVS record; other saved passwords are retained. The default passwords do not change on reboot.

If you forget a custom Web password, send `RESET WEB AUTH` followed by a newline over the physical serial console at 115200 baud to restore `admin/admin1234`, without erasing WiFi settings or SMS history. The console interface depends on the USB CDC setting; see [Firmware Flashing Settings](#firmware-flashing-settings). Keep the console on a trusted LAN; it uses public default credentials and HTTP Basic authentication, not HTTPS.

## Web Console

- Dashboard: battery, SIM registration, signal, memory, and device status.
- Config: WiFi, notification channels, battery alerts, network options, SMS filters, and system settings.
- SMS: message list, manual forwarding, deletion, sending, and statistics.
- Logs: view, page through or clear recent entries. A failed page leaves the entries on screen; select **View All** again to retry.
- Debug: AT command testing, WiFi/network diagnostics, LED tests, and manual time sync. Sync runs in the background and reports whether NTP or the modem supplied the time.
- **Debug → Check SD card**: insert a microSD (TF) card and wait for the result before removing it. The on-demand V1 check mounts the card in the background, reads **whole-card capacity** (not free space), then unmounts. It does not write files, format cards, or probe at boot. A mount failure does not prove a bad card; compare with a known-good FAT32 card. SMS history and configuration stay on internal flash and do not require a card.
- **Preparing a test card**: use an existing readable FAT32 card, even an empty one. No directories, configuration or firmware files are needed. If reformatting, back up the card first and select FAT32 on a computer. The board's flash partition scheme does not apply to the SD card.
- **If the check fails**: the former `ESP_FAIL` alone could not distinguish card communication from filesystem errors. The UI and `SD` log now report the failing stage. `card_init` means the filesystem was never tested: reseat the card and compare with another readable card. `fat_mount: FR_NO_FILESYSTEM (13)` means the card was identified but no supported FAT volume was found. This V1 build does not support exFAT; a computer-readable FAT32 card with a single MBR partition is a useful control without altering the original. `fat_mount: FR_DISK_ERR (1)` indicates a disk read error, not proof of a format problem. Keep the stage and error code when reporting failures.

## Notes

- SMS receive/send uses the SIM7670G modem. Notification delivery uses ESP32 WiFi.
- Some network configuration AT commands may return `ERROR` or `+CME ERROR` with certain SIM cards, carriers, roaming states, or modem firmware. The firmware retries and skips these commands when needed; this normally does not block SMS forwarding.
- A rejected `AT+CNMP=2` means the optional radio preference was not applied, not that registration failed. `Last PDN disconnection not allowed` (CME 171) means the last data connection cannot be deactivated. Under an off policy, firmware reads attachment and CID 1 back; if off is unconfirmed it retains the observation, backs off disconnect attempts for 10 minutes under unchanged registration/roaming conditions, and never forces a detach. Do not enable data roaming just to silence this warning.
- The dashboard separates cellular registration, permission to activate data, attachment and the last confirmed state of CID 1. An unknown context is not shown as off. Attachment alone does not mean the context is active or that WiFi notifications can be delivered. Explicit roaming permission counts towards the policy; SMS-only mode still blocks activation.
- If historical statistics cannot be read, SMS and notification delivery continue. Unknown totals are not displayed as zero; saving/resetting statistics and scheduling daily/weekly reports wait for recovery.
- Custom DNS can be configured from the web UI. Static IP is only needed when you want to force static IP and DNS together.
- SMS records and logs are stored locally with bounded retention to protect flash and memory.
- SIM-backed messages are deleted only after durable local admission. Pending deliveries are protected from history eviction; a full pending store retains new messages on the SIM for a later scan.
- A nonblank SPIFFS partition is not formatted on mount failure. If startup cannot recover SMS history, modem and Web services stay off; check the serial console and back up the partition before attempting repair.
- SIM slot `0` is valid (for example, `+CMTI: "SM",0`). Notifications and manual/startup scans include it; direct `+CMT` messages have no SIM slot and must not delete slot `0`.
- Delivery succeeds when at least one enabled channel acknowledges it. Retries and reboot recovery are at-least-once, not exactly-once. Notification tests run asynchronously and cover all six channels.
- Outbound SMS is one UCS2 segment: at most 70 UTF-16 code units (an emoji surrogate pair uses two). Multipart sending is not implemented.
- Network saves require SIM reinitialization or a reboot. PDP PAP authentication uses the documented SIM767XX password-before-username order; cellular data is not needed for WiFi notifications.
- If the modem is handling SMS or another AT command, network/data maintenance is deferred and retried at one-second intervals until idle. `BUSY` does not invalidate cached data state or mean that a data transition failed; the retry uses the current data policy.
- HTTPS verifies the peer certificate and hostname; it never falls back to insecure TLS. See the security guide for private-CA provisioning and clock requirements. Saved secrets are not returned by the configuration API; choose Keep, Replace, or Clear in the form.
- The notification settings page exposes a TLS handshake timeout of 1-60 seconds, defaulting to 5. TCP/read timeouts stay at 2 seconds; the HTTPS I/O budget grows with the handshake setting. The watchdog must allow at least 5 seconds more, otherwise saving is rejected with an explanation. Existing configuration files without this field use 5 seconds. See the [TLS guide](sms_forwarder_esp32s3_sim7670g/docs/reliability_security.md#configurable-handshake-timeout) for limits and shorter trusted chains.
- Push failures log the provider, failure phase, elapsed time, effective timeout settings and available HTTP/TLS codes without response bodies or credentials. HTTP `-1` (`connect_failed`) can mean DNS, TCP or TLS connection failure; it is not labeled as a server refusal or an oversized response. Details use short log entries so the Web console does not truncate them. Pushes use Wi-Fi, so SIM `READY` alone does not establish Internet access.

## Repository Layout

```text
.
|-- README.md
|-- README.zh.md
|-- sms_forwarder_esp32s3_sim7670g/
|   |-- sms_forwarder_esp32s3_sim7670g.ino
|   |-- data/
|   |-- docs/
|   `-- src/
`-- tests/
```

## Tests

Run the lightweight baseline tests from the repository root:

```bash
node tests/pdu_decode.test.js
g++ -std=c++11 -Wall -Wextra -pedantic tests/millis_utils.test.cpp -o /tmp/millis_utils_test
/tmp/millis_utils_test
```

The [test guide](tests/README.md) also runs the actual C++ admission, persistence, retry and AT response logic with fault injection, plus browser checks and the pinned ESP32-S3 build. Passing host tests or compilation does not replace modem, battery, TLS and power-loss tests on the board.
