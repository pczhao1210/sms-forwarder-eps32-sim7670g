# SMS 转发器 - ESP32-S3 + SIM7670G

[English](README.md) | 中文

> 重要硬件提示：本固件默认使用 V1 引脚定义。2026 年购买或收到的 ESP32-S3-SIM7670G-4G 模组，请在烧录前先检查是否为 V2 版本；V1 不需修改。V2 请按实际板子的原理图一起核对电量计 I2C 和调制解调器复位、电源控制引脚，见 [硬件 V2 引脚说明](sms_forwarder_esp32s3_sim7670g/docs/hardware_v2_pin_changes.md)。

这是面向 Waveshare ESP32-S3-SIM7670G-4G 模组的固件。设备通过 SIM7670G 接收短信，将最近短信保存在本地，并通过内置 Web 控制台配置 WiFi 推送渠道进行转发。

## 概览

- 以 PDU 模式接收短信，支持 GSM 7-bit、UCS2 和 8-bit 文本解码。
- 长短信分片收齐后再存储和转发。
- 支持 Bark、Server 酱、钉钉、Telegram、飞书和自定义 Webhook 推送。
- 通过 Web UI 管理 WiFi、推送渠道、短信过滤、日志和诊断工具。
- 在电池监控电路可用时，通过 MAX17048 读取电池状态。
- Web UI 和运行日志支持中文/英文双语。

## 文档入口

| 主题 | 链接 |
| --- | --- |
| Waveshare 2026/V2 硬件引脚变更 | [硬件 V2 引脚说明](sms_forwarder_esp32s3_sim7670g/docs/hardware_v2_pin_changes.md) |
| PDU 解码测试覆盖 | [PDU 解码测试](sms_forwarder_esp32s3_sim7670g/docs/pdu_decode_tests.md) |
| 运营商 MCC/MNC 表 | [运营商表维护](sms_forwarder_esp32s3_sim7670g/docs/operator_readme.md) |
| UI/日志翻译维护 | [i18n 维护指南](sms_forwarder_esp32s3_sim7670g/docs/i18n_readme.md) |
| 投递语义、凭据、TLS 和恢复 | [可靠性与安全说明](sms_forwarder_esp32s3_sim7670g/docs/reliability_security.md) |
| 可复现的主机、浏览器与固件检查 | [测试指南](tests/README.md) |

## 硬件要求

- Waveshare ESP32-S3-SIM7670G-4G 模组
- 支持 4G 的 Nano-SIM 卡
- LTE 天线，建议连接以获得更稳定的信号
- 18650 电池，可选

重要：Waveshare FAQ 提示，如为 2026 年元旦后收到的模块，请使用示例程序 V2。示例用于识别可能的差异，电量计和调制解调器控制引脚以该修订版的原理图为准。为新模块编译前，请先查看 [硬件 V2 引脚说明](sms_forwarder_esp32s3_sim7670g/docs/hardware_v2_pin_changes.md)。

## 编译与烧录

1. 使用 Arduino IDE 2.x 打开 [sms_forwarder_esp32s3_sim7670g/sms_forwarder_esp32s3_sim7670g.ino](sms_forwarder_esp32s3_sim7670g/sms_forwarder_esp32s3_sim7670g.ino)。
2. 安装 ESP32 core `3.3.0`、ArduinoJson `6.21.5` 和 Adafruit NeoPixel `1.12.5`。这些是已验证版本，ArduinoJson 7 不能直接替换。
3. 选择开发板 `ESP32S3 Dev Module`。
4. 先确认 V1/V2 硬件版本，再按下表设置编译与刷写选项，并注意下方的本项目分区要求。
5. 通过 USB 编译并上传固件。

### 通用刷写配置

V1 与 V2 使用不同的 PSRAM 配置，不能统一设置为 OPI。两版硬件的通用配置如下：

| Arduino IDE 选项 | V1 硬件 | V2 硬件 |
| --- | --- | --- |
| Board | `ESP32S3 Dev Module` | `ESP32S3 Dev Module` |
| USB CDC On Boot | `Disabled` | `Disabled` |
| CPU Frequency | `240MHz` | `240MHz` |
| Flash Size | `16MB (128Mb)` | `16MB (128Mb)` |
| PSRAM | `QSPI PSRAM` | `OPI PSRAM` |
| Flash Mode | `QIO 80MHz` | `QIO 80MHz` |
| Partition Scheme | `16M Flash (3MB APP / 9.9MB FATFS)` | `Custom` |

- **本项目分区要求**：上表 V1 的 FATFS 分区是通用参考配置，不适用于本项目的 SPIFFS 存储实现。刷写本项目固件时，**V1 和 V2 均需选择 `Custom`**，使用工程自带的 [partitions.csv](sms_forwarder_esp32s3_sim7670g/partitions.csv)，每个应用槽为 **3 MiB**；PSRAM 仍按对应硬件选择 V1 的 QSPI 或 V2 的 OPI。
- 硬件版本识别和引脚差异见 [硬件 V2 引脚说明](sms_forwarder_esp32s3_sim7670g/docs/hardware_v2_pin_changes.md)，厂商配置参考见 [Waveshare FAQ](https://docs.waveshare.net/ESP32-S3-SIM7670G-4G/FAQ/)。
- `USB CDC On Boot: Disabled` 关闭原生 USB CDC，固件的 `Serial` 控制台使用 UART0；查看日志或恢复 Web 密码时，应连接 UART0 对应的 USB 转串口接口，波特率为 `115200`。如果需要使用 ESP32-S3 原生 USB CDC 控制台，请改为 `Enabled` 后重新编译烧录，并连接对应的原生 USB 接口。
- 2026 年元旦后收到的模块，按厂商说明使用 V2 示例核对硬件。刷写本项目时仍需先按 [硬件 V2 引脚说明](sms_forwarder_esp32s3_sim7670g/docs/hardware_v2_pin_changes.md) 核对实板引脚，而非照搬示例值；选择上述菜单项不会自动切换 V1/V2 引脚。

## 首次启动

1. 烧录后给设备上电。默认密码固定，首次登录不需要查看串口输出。
2. 连接 WiFi 热点 `SMS-Forwarder-Setup`，密码 `12345678`。
3. 在浏览器打开 `http://192.168.4.1`。
4. 使用用户名 `admin`、密码 `admin1234` 登录。
5. 配置本地 WiFi 和至少一个推送渠道。
6. 重启设备，或等待设备使用保存的配置重新连接。

升级会保留已有的自定义 Web 用户名和密码。如果曾使用上一版自动生成的随机密码，只在它与旧 NVS 记录精确匹配时还原为 `admin1234`，其他已保存密码保留。默认密码不会随重启变化。

忘记自行设置的 Web 密码时，可通过 115200 波特率的物理串口控制台发送 `RESET WEB AUTH` 并换行，恢复为 `admin/admin1234`，不会清除 WiFi 设置或短信历史。控制台接口取决于 USB CDC 设置，见上面的 [通用刷写配置](#通用刷写配置)。管理页面使用公开默认凭据和 HTTP Basic 鉴权，而非 HTTPS，请仅在可信局域网中使用。

## Web 控制台

- Dashboard：电池、SIM 注册、信号、内存和设备状态。
- Config：WiFi、推送渠道、电池告警、网络选项、短信过滤和系统设置。
- SMS：短信列表、手动转发、删除、发送和统计。
- Logs：查看、翻页或清理日志。翻页失败时保留已加载的内容，可以再次点击“查看全部”重试。
- Debug：AT 指令测试、WiFi/网络诊断、LED 测试和手动对时。对时在后台进行，完成后显示实际使用的来源（NTP 或 SIM 时间）。
- **调试 → 检测 SD 卡**：插入 microSD（TF）卡后点击检测，等待结果再取卡。固件按 V1 接线在后台临时挂载，显示的是**整张卡的容量**，不是剩余空间；随后卸载。不写文件、不格式化，也不在启动时探测。无法挂载并不等于卡坏了，可以用一张已知正常的 FAT32 卡对照。短信历史和配置仍在板载 Flash，无需插卡。
- **准备检测卡**：已有能正常读取的 FAT32 卡可以直接使用，空卡也可以；不用创建目录、复制配置或固件。如果要重新格式化，先备份卡上数据，再在电脑上选择 FAT32。不要把刷机时选择的板载 Flash 分区方案用到 SD 卡上。
- **如果检测失败**：旧版的 `ESP_FAIL` 不能区分卡通信和文件系统错误。新版在页面和 `SD` 日志显示失败阶段。`card_init` 表示尚未检查文件系统，优先检查插卡和触点，用另一张可读的卡对比；`fat_mount: FR_NO_FILESYSTEM (13)` 表示已识别到卡，但找不到支持的 FAT 卷。本次 V1 构建不支持 exFAT；可用电脑能读取、MBR 单分区的 FAT32 卡作对照，无需先改动原卡。`fat_mount: FR_DISK_ERR (1)` 是底层读盘出错，不等于格式不对。请保留完整的阶段和错误码。

## 使用说明

- 短信收发由 SIM7670G 调制解调器完成，通知推送通过 ESP32 WiFi 发送。
- 部分网络配置 AT 指令在特定 SIM 卡、运营商、漫游状态或模组固件下可能返回 `ERROR` 或 `+CME ERROR`。固件会按需重试并跳过这些指令；这通常不影响短信转发主流程。
- `AT+CNMP=2` 被拒绝只表示这次可选制式设置未生效，不代表注册失败。`Last PDN disconnection not allowed`（CME 171）表示不能断开最后一个数据连接。在关闭数据的策略下，固件查询附着和 CID 1 实况；未确认关闭时保留实际观测，同一注册/漫游状态下暂停断开尝试 10 分钟，不强制脱网。不必为消除告警而开启数据漫游。
- 仪表盘分别显示蜂窝注册、策略是否允许激活、数据附着和 CID 1 实际上次确认的状态；未确认时显示“未知”。**附着不等于数据上下文已激活**，也不代表 WiFi 通知能送达。漫游时显式允许数据会计入策略判断；选择“仅短信”则仍不启用数据。
- 统计文件暂时不可读时，短信照常收发和转发；界面不把缺失的历史总数显示为零。统计恢复前不写回、不允许重置统计，也不调度日报或周报。
- 自定义 DNS 可在 Web UI 中配置；只有需要同时固定 IP 和 DNS 时才需要启用静态 IP。
- 短信记录和日志保存在本地，并设置了保留上限以保护 Flash 和内存。
- SIM 短信只有在本地持久化成功后才删除。待投递记录不会被历史清理淘汰；待处理存储满时，新短信保留在 SIM 上等待后续扫描。
- SPIFFS 挂载失败时不会格式化非空分区。如果启动时无法恢复短信历史，调制解调器和 Web 服务不会启动。请查看串口提示，先备份分区，再尝试修复。
- SIM 短信索引 `0` 有效（例如 `+CMTI: "SM",0`）。自动通知、手动检查和启动扫描均包含此索引；直接上报的 `+CMT` 短信没有 SIM 存储索引，不会触发删除索引 `0`。
- 至少一个已启用渠道确认成功即视为转发成功。重试和重启恢复属于“至少一次”，不保证恰好一次。通知测试改为后台执行，覆盖全部六个渠道。
- 发送短信限制为单段 UCS2，即最多 70 个 UTF-16 代码单元；一个代理对 emoji 占两个。暂不支持发送分段长短信。
- 网络设置保存后需要重新初始化 SIM 或重启。PDP PAP 认证按 SIM767XX 手册的“密码在前、用户名在后”顺序发送；WiFi 推送不依赖蜂窝数据。
- 调制解调器正在收发短信或执行其他 AT 指令时，网络和数据维护会延后，以 1 秒间隔等待空闲后重试。`BUSY` 不会使已知数据状态失效，也不代表数据切换失败；重试时按当前数据策略执行。
- HTTPS 会验证证书和主机名，失败时不会退回不安全模式。私有 CA 配置和系统时间要求见安全说明。配置接口不再返回已保存凭据，表单中可选择保持、替换或清除。
- 推送配置页支持设置 TLS 握手超时，范围 1-60 秒，默认 5 秒。TCP/读取仍为 2 秒，HTTPS 的 I/O 预算随握手设置延长。看门狗必须至少多留 5 秒，否则会拒绝保存并提示原因；不会自动关闭或放宽看门狗。旧配置没有该字段时使用 5 秒。[TLS 说明](sms_forwarder_esp32s3_sim7670g/docs/reliability_security.md#configurable-handshake-timeout)包含预算规则、短证书链配置和根证书核对结论。
- 推送失败日志包含渠道、失败阶段、耗时、生效的超时设置及可获取的 HTTP/TLS 错误码，不记录响应正文或凭据。HTTP `-1`（`connect_failed`）可能表示 DNS、TCP 或 TLS 建连失败，不再标成服务器拒绝或响应过大。诊断详情分为短日志，避免被网页控制台截断。推送使用 Wi-Fi，SIM `READY` 不代表已经能够访问互联网。

## 项目结构

```text
.
├── README.md
├── README.zh.md
├── sms_forwarder_esp32s3_sim7670g/
│   ├── sms_forwarder_esp32s3_sim7670g.ino
│   ├── data/
│   ├── docs/
│   └── src/
└── tests/
```

## 测试

在仓库根目录运行轻量基线测试：

```bash
node tests/pdu_decode.test.js
g++ -std=c++11 -Wall -Wextra -pedantic tests/millis_utils.test.cpp -o /tmp/millis_utils_test
/tmp/millis_utils_test
```

[测试指南](tests/README.md) 还包含真实 C++ 接收、持久化、重试与 AT 响应代码的故障注入，以及浏览器检查和固定版本的 ESP32-S3 构建。主机测试或编译通过不代表已经完成真机短信、电池、TLS 和断电测试。
