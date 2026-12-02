# Waveshare 2026/V2 硬件引脚变更说明 / Hardware V2 Pin Notes

> 重点提示：本固件默认使用 V1 引脚定义。2026 年购买或收到的模块，请先检查背面丝印、摄像头型号或 Waveshare FAQ 中的版本说明；V1 无需修改。V2 需按该板修订的原理图核对，不要直接套用示例。
>
> Important: this firmware uses the V1 pin mapping by default. For modules purchased or received in 2026 or later, check the rear silkscreen, camera model, or Waveshare FAQ revision notes first. Leave V1 unchanged. For V2, verify the exact revision’s schematic rather than copying the example pins.

Waveshare FAQ 提示：如为 2026 年元旦后收到的模块，请使用示例程序 V2。新版本硬件与旧版本在部分外设引脚和摄像头方案上有差异，使用本项目时需要先确认板子版本。

Waveshare's FAQ notes that modules received after 2026-01-01 should use the V2 examples. The new hardware revision changes some peripheral pins and the camera module, so confirm the board revision before using this firmware.

FAQ: <https://docs.waveshare.net/ESP32-S3-SIM7670G-4G/FAQ>

## 如何识别 / How to Identify

1. 2026 年元旦后收到的 ESP32-S3-SIM7670G-4G 模块，优先按 V2 示例处理。/ For ESP32-S3-SIM7670G-4G modules received after 2026-01-01, prefer the V2 examples.
2. FAQ 中说明 2026 年后新版本默认配套 OV5640 摄像头，背面带有 `V2.0` 丝印；旧版本使用 OV2640，两者摄像头程序不通用。/ The FAQ says the 2026+ revision ships with an OV5640 camera by default and has `V2.0` silkscreen on the back. Older boards use OV2640, and the camera programs are not interchangeable.
3. 本项目不启用摄像头，但摄像头/I2C 等引脚变化会影响 MAX17048 电池监控和可选外设文档。/ This firmware does not use the camera, but camera and I2C pin changes affect MAX17048 battery monitoring and optional peripheral references.

## 刷写配置也需区分版本 / Revision-Specific Flashing Settings

V1 选择 `QSPI PSRAM`，V2 选择 `OPI PSRAM`，不要因为固件默认使用 V1 引脚就把两版的 PSRAM 配置混为一谈。完整对照表见 [通用刷写配置](../../README.zh.md#通用刷写配置)。

Select `QSPI PSRAM` for V1 and `OPI PSRAM` for V2. The firmware's default V1 pin mapping does not make the PSRAM settings interchangeable. See the full [flashing settings table](../../README.md#firmware-flashing-settings).

V1 的通用分区参考为 `16M Flash (3MB APP / 9.9MB FATFS)`，V2 为 `Custom`。但本项目依赖 SPIFFS，因此刷写本项目时两版均需使用工程自带的 [partitions.csv](../partitions.csv) 并选择 `Custom`。

The general partition reference is `16M Flash (3MB APP / 9.9MB FATFS)` for V1 and `Custom` for V2. This project uses SPIFFS, so both revisions must use the sketch's [partitions.csv](../partitions.csv) with `Custom` when flashing this firmware.

## 迁移前核对引脚 / Check before porting

当前目标是 **V1**：MAX17048 的 SDA/SCL 在 GPIO **3/2**，SIM7670G 的 RESET/PWR_KEY 在 **15/16**；两者不冲突，不需要改引脚。

The **V1** map uses GPIO **3/2** for MAX17048 SDA/SCL and **15/16** for modem RESET/PWR_KEY. There is no overlap; no V1 changes are needed.

V2 示例中的 **15/16 只是示例，不是通用替换值**。仅把 I2C 改到这两脚，会与固件当前的调制解调器控制脚冲突。先按实际 PCB 丝印及对应原理图逐项确认电量计 SDA/SCL、调制解调器 RESET/PWR_KEY 和 UART；摄像头的 I2C 示例并不能证明电量计接在同一总线上。未能确认时不要烧录修改后的映射。

**15/16 are example values, not a universal V2 assignment.** Changing only I2C would overlap the current modem controls. Check the fuel gauge SDA/SCL, modem RESET/PWR_KEY and UART together against the schematic for the exact PCB marking. A camera I2C example does not establish the fuel gauge wiring. Do not flash a guessed map.

核对后仅修改该板实际不同的定义，保持 [battery_manager.h](../src/battery_manager.h) 和 [sim7670g_manager.h](../src/sim7670g_manager.h) 的 I2C 定义一致。Only change verified differences and keep the I2C definitions in those two headers consistent.

## V2 示例中确认仍一致的核心引脚 / Pins That Stay The Same In V2 Samples

这些示例的引脚与当前固件默认值一致，但不能代替对实板的核对：

These examples match the current firmware defaults; they do not establish the pinout of another revision:

| 功能 / Function | 当前固件 / Current firmware | V2 示例 / V2 sample | 来源 / Source |
| --- | --- | --- | --- |
| SIM7670G UART RX/TX | `17 / 18` | `17 / 18` | `v2_change/GNSS-With-WaveshareCloud/GNSS-With-WaveshareCloud.ino` |
| WS2812 RGB LED | `38` | `38` | `v2_change/RGB/RGB.ino` |
| SDMMC CLK/CMD/DATA | `5 / 4 / 6` | `5 / 4 / 6` | `v2_change/SD/SD.ino` |

## 可选外设参考 / Optional Peripheral Reference

本项目当前未启用 LCD、摄像头和 AP 示例里的普通 LED，但如果后续合并 Waveshare V2 示例，请注意这些 V2 引脚：

This firmware currently does not enable the LCD, camera, or the normal LED from the AP example. If you later merge Waveshare V2 examples, check these V2 pins:

| 外设 / Peripheral | V2 示例引脚 / V2 sample pins | 来源 / Source |
| --- | --- | --- |
| LCD ST7789 | `SCLK=39`, `MOSI=41`, `CS=45`, `DC=42`, `RST=1`, `BL=21` | `v2_change/LCD/LCD.ino` |
| AP 示例 LED | `LED_BUILTIN=2` | `v2_change/AP/AP.ino` |
| Camera OV5640/WAVESHARE_7670_BOARD | `XCLK=39`, `SIOD=15`, `SIOC=16`, `Y9=14`, `Y8=13`, `Y7=12`, `Y6=11`, `Y5=10`, `Y4=9`, `Y3=8`, `Y2=7`, `VSYNC=42`, `HREF=41`, `PCLK=46` | `v2_change/CameraWebServer/camera_pins.h` |

## 验证建议 / Verification

1. 核对全部引脚无冲突后再编译烧录。/ Build and flash only after verifying the complete map.
2. 开机日志应出现 MAX17048 初始化成功；如果仍失败，确认模块版本、排线/电池状态和是否使用了正确的 V2 示例引脚。/ The boot log should show successful MAX17048 initialization. If it still fails, verify the board revision, cable/battery state, and whether the correct V2 sample pins are used.
3. SMS 收发核心路径依赖 SIM7670G UART `17/18`，V2 示例中该引脚未变；如果 AT 无响应，优先检查拨码开关、电源和串口接线/宏定义。/ SMS send/receive depends on SIM7670G UART `17/18`, which is unchanged in the V2 samples. If AT commands do not respond, first check DIP switches, power, wiring, and UART macros.
