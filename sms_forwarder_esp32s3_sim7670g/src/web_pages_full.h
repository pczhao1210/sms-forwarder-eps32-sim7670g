#ifndef WEB_PAGES_FULL_H
#define WEB_PAGES_FULL_H

// Use PROGMEM to store HTML in Flash / 使用PROGMEM存储HTML页面到Flash
const char INDEX_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
    <meta charset="utf-8">
    <meta name="viewport" content="width=device-width, initial-scale=1.0">
    <title>SMS Forwarder</title>
    <style>
        body { font-family: Arial, sans-serif; margin: 0; padding: 20px; background: #f5f5f5; }
        .container { max-width: 1200px; margin: 0 auto; }
        .nav { background: #007bff; padding: 15px; border-radius: 8px; margin-bottom: 20px; display: flex; align-items: center; gap: 8px; flex-wrap: wrap; }
        .nav-btn { background: rgba(255,255,255,0.2); color: white; border: none; padding: 10px 20px; margin: 0 5px; border-radius: 5px; cursor: pointer; }
        .nav-btn.active { background: rgba(255,255,255,0.3); }
        .nav-spacer { flex: 1; }
        .lang-toggle { display: flex; gap: 6px; }
        .lang-btn { background: rgba(255,255,255,0.2); color: white; border: none; padding: 6px 10px; border-radius: 5px; cursor: pointer; }
        .lang-btn.active { background: rgba(255,255,255,0.4); }
        .card { background: white; padding: 20px; margin: 10px 0; border-radius: 8px; box-shadow: 0 2px 4px rgba(0,0,0,0.1); }
        .dashboard-title-row { display: flex; align-items: flex-start; justify-content: space-between; gap: 16px; margin-bottom: 18px; }
        .dashboard-title-row h2 { margin: 0; }
        .dashboard-local-time { text-align: right; color: #495057; font-size: 13px; line-height: 1.35; }
        .dashboard-local-time-value { display: block; margin-top: 4px; font-size: 18px; line-height: 1.2; font-weight: bold; color: #007bff; white-space: nowrap; }
        .dashboard-sections { display: flex; flex-direction: column; gap: 18px; }
        .status-section { display: flex; flex-direction: column; gap: 10px; }
        .status-section-title { margin: 0; font-size: 16px; line-height: 1.3; color: #343a40; }
        .status-row { display: flex; flex-wrap: wrap; gap: 10px; align-items: stretch; }
        .status-item { flex: 0 0 150px; width: 150px; background: #f8f9fa; padding: 10px; border-radius: 5px; text-align: center; min-height: 92px; box-sizing: border-box; display: grid; grid-template-rows: minmax(42px, 1fr) 28px; align-items: center; gap: 6px; }
        .status-item > div:last-child { min-height: 28px; display: flex; align-items: center; justify-content: center; line-height: 1.2; font-size: 14px; }
        .status-value { min-height: 42px; display: flex; align-items: center; justify-content: center; text-align: center; font-size: 22px; line-height: 1.15; font-weight: bold; color: #007bff; overflow-wrap: anywhere; word-break: break-word; }
        .status-value-small { font-size: 20px; }
        .form-group { margin: 15px 0; }
        .form-group label { display: flex; align-items: center; gap: 8px; margin-bottom: 5px; font-weight: bold; }
        .form-group input, .form-group select { width: 100%; box-sizing: border-box; padding: 8px; border: 1px solid #ddd; border-radius: 4px; }
        .form-group input[type="checkbox"] { width: 16px; height: 16px; flex: 0 0 16px; padding: 0; margin: 0; }
        .form-group label:has(input[type="checkbox"]) { margin-bottom: 0; }
        .checkbox-group label { display: inline-flex; align-items: center; gap: 8px; margin-bottom: 0; }
        .checkbox-group input[type="checkbox"] { width: 16px; height: 16px; flex: 0 0 16px; padding: 0; margin: 0; }
        @media (max-width: 640px) { .dashboard-title-row { flex-direction: column; } .dashboard-local-time { text-align: left; } .status-item { flex-basis: calc(50% - 5px); width: calc(50% - 5px); } }
        @media (max-width: 420px) { .status-item { flex-basis: 100%; width: 100%; } .dashboard-local-time-value { white-space: normal; } }
        .btn { background: #007bff; color: white; border: none; padding: 10px 20px; border-radius: 5px; cursor: pointer; margin: 5px; }
        .btn:hover { background: #0056b3; }
        .btn-danger { background: #dc3545; }
        .btn-success { background: #28a745; }
        .logs { background: #f8f9fa; padding: 15px; border-radius: 5px; max-height: 300px; overflow-y: auto; font-family: monospace; font-size: 12px; }
        .log-entry { margin: 2px 0; padding: 2px 5px; border-radius: 3px; }
        .log-debug { background: #e9ecef; }
        .log-info { background: #d1ecf1; }
        .log-warn { background: #fff3cd; }
        .log-error { background: #f8d7da; }
        .hidden { display: none; }
    </style>
</head>
<body>
    <div class="container">
        <div class="nav">
            <button class="nav-btn active" data-page="dashboard" onclick="showPage('dashboard')" data-i18n="nav_dashboard">仪表板</button>
            <button class="nav-btn" data-page="config" onclick="showPage('config')" data-i18n="nav_config">配置</button>
            <button class="nav-btn" data-page="sms" onclick="showPage('sms')" data-i18n="nav_sms">短信</button>
            <button class="nav-btn" data-page="logs" onclick="showPage('logs')" data-i18n="nav_logs">日志</button>
            <button class="nav-btn" data-page="debug" onclick="showPage('debug')" data-i18n="nav_debug">调试</button>
            <div class="nav-spacer"></div>
            <div class="lang-toggle">
                <button class="lang-btn" id="lang-zh" onclick="switchLang('zh')" data-i18n="lang_zh">中文</button>
                <button class="lang-btn" id="lang-en" onclick="switchLang('en')" data-i18n="lang_en">EN</button>
            </div>
        </div>

        <!-- Dashboard / 仪表板页面 -->
        <div id="dashboard" class="page">
            <div class="card">
                <div class="dashboard-title-row">
                    <h2 data-i18n="dashboard_title">系统状态</h2>
                    <div class="dashboard-local-time">
                        <span data-i18n="status_local_time">本地时间</span>
                        <span class="dashboard-local-time-value" id="localTimeText">--</span>
                    </div>
                </div>
                <div class="dashboard-sections" id="statusGrid">
                    <section class="status-section">
                        <h3 class="status-section-title" data-i18n="dashboard_section_power">电源状态</h3>
                        <div class="status-row">
                            <div class="status-item">
                                <div class="status-value" id="batteryLevel">--</div>
                                <div data-i18n="status_battery_level">电池电量</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="batteryVoltage">--</div>
                                <div data-i18n="status_battery_voltage">电池电压</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="chargingStatus">--</div>
                                <div data-i18n="status_charging_status">充电状态</div>
                            </div>
                        </div>
                    </section>

                    <section class="status-section">
                        <h3 class="status-section-title" data-i18n="dashboard_section_network">蜂窝网络</h3>
                        <div class="status-row">
                            <div class="status-item">
                                <div class="status-value" id="signalStrength">--</div>
                                <div data-i18n="status_signal_strength">信号强度</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="networkOperator">--</div>
                                <div data-i18n="status_operator">当前运营商</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="homeOperator">--</div>
                                <div data-i18n="status_home_operator">源运营商</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="networkType">--</div>
                                <div data-i18n="status_network_type">网络类型</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="simStatusText">--</div>
                                <div data-i18n="status_sim_status">SIM 状态</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="roamingStatus">--</div>
                                <div data-i18n="status_roaming_status">漫游状态</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="csRegStatus">--</div>
                                <div data-i18n="status_cs_reg_status">CS 注册</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="epsRegStatus">--</div>
                                <div data-i18n="status_eps_reg_status">EPS 注册</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="smsStatus">--</div>
                                <div data-i18n="status_sms_network">短信网络</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="dataPolicyState">--</div>
                                <div data-i18n="status_data_policy">策略是否允许激活</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="dataAttachment">--</div>
                                <div data-i18n="status_data_attachment">蜂窝数据附着</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="dataStatus">--</div>
                                <div data-i18n="status_data_connection">蜂窝数据上下文（CID 1）</div>
                            </div>
                        </div>
                    </section>

                    <section class="status-section">
                        <h3 class="status-section-title" data-i18n="dashboard_section_wifi">WiFi 状态</h3>
                        <div class="status-row">
                            <div class="status-item">
                                <div class="status-value" id="wifiStatus">--</div>
                                <div data-i18n="status_wifi_status">WiFi 状态</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value status-value-small" id="wifiIp">--</div>
                                <div data-i18n="status_wifi_ip">WiFi IP</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value status-value-small" id="wifiRssi">--</div>
                                <div data-i18n="status_wifi_rssi">WiFi RSSI</div>
                            </div>
                        </div>
                    </section>

                    <section class="status-section">
                        <h3 class="status-section-title" data-i18n="dashboard_section_system">系统状态</h3>
                        <div class="status-row">
                            <div class="status-item">
                                <div class="status-value" id="freeMemory">--</div>
                                <div data-i18n="status_free_memory">可用内存</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="totalMemory">--</div>
                                <div data-i18n="status_total_memory">总内存</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="cpuFreq">--</div>
                                <div data-i18n="status_cpu_freq">CPU 频率</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="flashSize">--</div>
                                <div data-i18n="status_flash_size">Flash 大小</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="uptime">--</div>
                                <div data-i18n="status_uptime">运行时间</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="timeZone">--</div>
                                <div data-i18n="status_timezone_current">当前时区</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="timeSource">--</div>
                                <div data-i18n="status_time_source">对时来源</div>
                            </div>
                        </div>
                    </section>

                    <section class="status-section">
                        <h3 class="status-section-title" data-i18n="dashboard_section_sms">短信状态</h3>
                        <div class="status-row">
                            <div class="status-item">
                                <div class="status-value" id="smsReceived">--</div>
                                <div data-i18n="status_sms_received">接收短信</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="smsForwarded">--</div>
                                <div data-i18n="status_sms_forwarded">转发短信</div>
                            </div>
                        </div>
                    </section>

                    <section class="status-section">
                        <h3 class="status-section-title" data-i18n="dashboard_section_led">LED 状态</h3>
                        <div class="status-row">
                            <div class="status-item">
                                <div class="status-value" id="ledStatus">--</div>
                                <div data-i18n="status_led_status">LED 状态</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="ledReason">--</div>
                                <div data-i18n="status_led_reason">LED 原因</div>
                            </div>
                            <div class="status-item">
                                <div class="status-value" id="ledQuietActive">--</div>
                                <div data-i18n="status_led_quiet">LED 定时关闭</div>
                            </div>
                        </div>
                    </section>
                </div>
            </div>
        </div>

        <!-- Config / 配置页面 -->
        <div id="config" class="page hidden">
            <div class="card">
                <h2 data-i18n="wifi_config_title">WiFi配置</h2>
                <form id="wifiForm" onsubmit="saveWiFiConfig(); return false;">
                    <div class="form-group">
                        <label data-i18n="wifi_ssid_label">WiFi名称:</label>
                        <input type="text" id="wifi-ssid" name="ssid" required>
                    </div>
                    <div class="form-group">
                        <label data-i18n="wifi_password_label">WiFi密码:</label>
                        <input type="password" id="wifi-password" name="password">
                    </div>
                    <div class="form-group">
                        <label data-i18n="wifi_dns_current_label">当前DNS:</label>
                        <input type="text" id="wifi-dns-current" readonly>
                    </div>
                    <div class="form-group checkbox-group">
                        <label><input type="checkbox" id="wifi-use-custom-dns" name="useCustomDns"> <span data-i18n="wifi_use_custom_dns">使用自定义DNS</span></label>
                    </div>
                    <div class="form-group checkbox-group">
                        <label><input type="checkbox" id="wifi-force-static-dns" name="forceStaticDns"> <span data-i18n="wifi_static_ip_enable">使用静态IP(停用DHCP)</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="wifi_static_ip_label">静态IP:</label>
                        <input type="text" id="wifi-static-ip" name="staticIp" placeholder="如 192.168.1.171" data-i18n-placeholder="wifi_static_ip_placeholder">
                    </div>
                    <div class="form-group">
                        <label data-i18n="wifi_static_gateway_label">网关:</label>
                        <input type="text" id="wifi-static-gateway" name="staticGateway" placeholder="如 192.168.1.1" data-i18n-placeholder="wifi_static_gateway_placeholder">
                    </div>
                    <div class="form-group">
                        <label data-i18n="wifi_static_subnet_label">子网掩码:</label>
                        <input type="text" id="wifi-static-subnet" name="staticSubnet" placeholder="如 255.255.255.0" data-i18n-placeholder="wifi_static_subnet_placeholder">
                    </div>
                    <div class="form-group">
                        <label data-i18n="wifi_dns1_label">DNS 1:</label>
                        <input type="text" id="wifi-dns1" name="dns1" placeholder="如 1.1.1.1" data-i18n-placeholder="wifi_dns1_placeholder">
                    </div>
                    <div class="form-group">
                        <label data-i18n="wifi_dns2_label">DNS 2:</label>
                        <input type="text" id="wifi-dns2" name="dns2" placeholder="可选，如 8.8.8.8" data-i18n-placeholder="wifi_dns2_placeholder">
                    </div>
                    <button type="submit" class="btn" data-i18n="wifi_save_btn">保存WiFi配置</button>
                </form>
            </div>
            
            <div class="card">
                <h2 data-i18n="notification_config_title">推送配置</h2>
                <form id="notificationForm" onsubmit="saveNotificationConfig(); return false;">
                    <h3 data-i18n="bark_title">Bark推送</h3>
                    <div class="form-group">
                        <label><input type="checkbox" id="bark-enabled" name="bark-enabled"> <span data-i18n="bark_enable">启用Bark推送</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="bark_key_label">Bark密钥:</label>
                        <input type="text" id="bark-key" name="barkKey">
                    </div>
                    <div class="form-group">
                        <label data-i18n="bark_url_label">Bark服务器:</label>
                        <input type="text" id="bark-url" name="barkUrl" value="https://api.day.app">
                    </div>
                    
                    <h3 data-i18n="serverchan_title">Server酱推送</h3>
                    <div class="form-group">
                        <label><input type="checkbox" id="serverchan-enabled" name="serverchan-enabled"> <span data-i18n="serverchan_enable">启用Server酱推送</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="serverchan_key_label">Server酱密钥:</label>
                        <input type="text" id="serverchan-key" name="serverChanKey">
                    </div>
                    <div class="form-group">
                        <label data-i18n="serverchan_url_label">Server酱服务器:</label>
                        <input type="text" id="serverchan-url" name="serverChanUrl" value="https://sctapi.ftqq.com">
                    </div>
                    
                    <h3 data-i18n="telegram_title">Telegram推送</h3>
                    <div class="form-group">
                        <label><input type="checkbox" id="telegram-enabled" name="telegram-enabled"> <span data-i18n="telegram_enable">启用Telegram推送</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="telegram_token_label">Bot Token:</label>
                        <input type="text" id="telegram-token" name="telegramToken">
                    </div>
                    <div class="form-group">
                        <label data-i18n="telegram_chatid_label">Chat ID:</label>
                        <input type="text" id="telegram-chatid" name="telegramChatId">
                    </div>
                    <div class="form-group">
                        <label data-i18n="telegram_url_label">Telegram服务器:</label>
                        <input type="text" id="telegram-url" name="telegramUrl" value="https://api.telegram.org">
                    </div>
                    
                    <h3 data-i18n="dingtalk_title">钉钉推送</h3>
                    <div class="form-group">
                        <label><input type="checkbox" id="dingtalk-enabled" name="dingtalk-enabled"> <span data-i18n="dingtalk_enable">启用钉钉推送</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="dingtalk_webhook_label">钉钉Webhook:</label>
                        <input type="text" id="dingtalk-webhook" name="dingtalkWebhook">
                    </div>
                    
                    <h3 data-i18n="feishu_title">飞书推送</h3>
                    <div class="form-group">
                        <label><input type="checkbox" id="feishu-enabled" name="feishu-enabled"> <span data-i18n="feishu_enable">启用飞书推送</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="feishu_webhook_label">飞书Webhook:</label>
                        <input type="text" id="feishu-webhook" name="feishuWebhook">
                    </div>
                    
                    <h3 data-i18n="custom_title">自定义推送</h3>
                    <div class="form-group">
                        <label><input type="checkbox" id="custom-enabled" name="custom-enabled"> <span data-i18n="custom_enable">启用自定义推送</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="custom_url_label">自定义URL:</label>
                        <input type="text" id="custom-url" name="customUrl">
                    </div>
                    <div class="form-group">
                        <label data-i18n="custom_key_label">自定义密钥:</label>
                        <input type="text" id="custom-key" name="customKey">
                    </div>
                    
                    <div class="form-group">
                        <label for="tls-handshake-timeout" data-i18n="tls_handshake_timeout_label">HTTPS TLS 握手超时 (秒):</label>
                        <input type="number" id="tls-handshake-timeout" name="tlsHandshakeTimeoutSeconds" min="1" max="60" step="1" value="5" required aria-describedby="tls-handshake-timeout-help">
                        <small id="tls-handshake-timeout-help" data-i18n="tls_handshake_timeout_help">默认5秒，可设1-60秒；TCP/读取仍为2秒。看门狗需至少多5秒，不足时会拒绝保存，不会自动放宽保护。</small>
                    </div>
                    <div class="form-group">
                        <label for="private-ca-host" data-i18n="private_ca_host">私有 CA 主机名:</label>
                        <input type="text" id="private-ca-host" name="privateCaHost" maxlength="253">
                    </div>
                    <div style="margin-top: 20px;">
                        <button type="submit" class="btn" data-i18n="notification_save_btn">保存推送配置</button>
                        <button type="button" class="btn btn-success" onclick="testAllNotifications()" data-i18n="notification_test_all_btn">测试所有推送</button>
                    </div>
                </form>
            </div>
            
            <div class="card">
                <h2 data-i18n="battery_config_title">电池管理配置</h2>
                <form id="batteryForm" onsubmit="saveBatteryConfig(); return false;">
                    <div class="form-group">
                        <label data-i18n="battery_low_threshold_label">低电量阈值 (%):</label>
                        <input type="number" id="battery-low-threshold" name="lowThreshold" min="5" max="50" value="15">
                    </div>
                    <div class="form-group">
                        <label data-i18n="battery_critical_threshold_label">极低电量阈值 (%):</label>
                        <input type="number" id="battery-critical-threshold" name="criticalThreshold" min="1" max="20" value="5">
                    </div>
                    <div class="form-group">
                        <label><input type="checkbox" id="battery-alert-enabled" name="battery-alert-enabled"> <span data-i18n="battery_alert_enable">启用电池警告</span></label>
                    </div>
                    <div class="form-group">
                        <label><input type="checkbox" id="low-battery-alert-enabled" name="low-battery-alert-enabled"> <span data-i18n="battery_low_alert_enable">低电量警告</span></label>
                    </div>
                    <div class="form-group">
                        <label><input type="checkbox" id="charging-alert-enabled" name="charging-alert-enabled"> <span data-i18n="battery_charging_alert_enable">充电状态通知</span></label>
                    </div>
                    <div class="form-group">
                        <label><input type="checkbox" id="full-charge-alert-enabled" name="full-charge-alert-enabled"> <span data-i18n="battery_full_alert_enable">满电通知</span></label>
                    </div>
                    <button type="submit" class="btn" data-i18n="battery_save_btn">保存电池配置</button>
                </form>
            </div>

            <div class="card">
                <h2 data-i18n="led_config_title">LED设置</h2>
                <form id="ledForm" onsubmit="saveLEDConfig(); return false;">
                    <div class="form-group checkbox-group">
                        <label><input type="checkbox" id="led-enabled" name="led-enabled"> <span data-i18n="led_enable">启用LED</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="led_brightness_label">LED亮度 (%):</label>
                        <input type="number" id="led-brightness" name="brightness" min="1" max="100" value="30">
                    </div>
                    <div class="form-group checkbox-group">
                        <label><input type="checkbox" id="led-quiet-enabled" name="led-quiet-enabled"> <span data-i18n="led_quiet_enable">启用定时关闭</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="led_quiet_start_label">关闭开始时间:</label>
                        <input type="time" id="led-quiet-start" name="quietStart" value="22:00">
                    </div>
                    <div class="form-group">
                        <label data-i18n="led_quiet_end_label">关闭结束时间:</label>
                        <input type="time" id="led-quiet-end" name="quietEnd" value="07:00">
                    </div>
                    <button type="submit" class="btn" data-i18n="led_save_btn">保存LED配置</button>
                </form>
            </div>
            
            <div class="card">
                <h2 data-i18n="network_config_title">网络管理配置</h2>
                <form id="networkForm" onsubmit="saveNetworkConfig(); return false;">
                    <div class="form-group">
                        <label><input type="checkbox" id="roaming-alert-enabled" name="roaming-alert-enabled"> <span data-i18n="roaming_alert_enable">漫游警告</span></label>
                    </div>
                    <div class="form-group">
                        <label><input type="checkbox" id="auto-disable-data-roaming" name="auto-disable-data-roaming"> <span data-i18n="roaming_disable_data">漫游时自动关闭数据</span></label>
                    </div>
                    <div class="form-group">
                        <label><input type="checkbox" id="allow-sms-data-roaming" name="allow-sms-data-roaming"> <span data-i18n="roaming_allow_sms_data">允许漫游时激活蜂窝数据</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="data_policy_label">移动数据策略:</label>
                        <select id="data-policy" name="dataPolicy">
                            <option value="0" data-i18n="data_policy_off">仅短信（禁用移动数据）</option>
                            <option value="1" data-i18n="data_policy_roaming_only">仅本地启用（可显式允许漫游）</option>
                            <option value="2" data-i18n="data_policy_on">启用数据（遵循漫游限制）</option>
                        </select>
                    </div>
                    <div class="form-group">
                        <label data-i18n="signal_interval_label">信号检查间隔 (秒):</label>
                        <input type="number" id="signal-check-interval" name="signalCheckInterval" min="10" max="300" value="30">
                    </div>
                    <div class="form-group">
                        <label data-i18n="operator_mode_label">运营商选择:</label>
                        <select id="operator-mode" name="operatorMode">
                            <option value="0" data-i18n="operator_auto">自动选网</option>
                            <option value="1" data-i18n="operator_cmcc">中国移动(46000)</option>
                            <option value="2" data-i18n="operator_cu">中国联通(46001)</option>
                            <option value="3" data-i18n="operator_ct">中国电信(46003)</option>
                            <option value="4" data-i18n="operator_giffgaff">英国 giffgaff(APN giffgaff.com)</option>
                        </select>
                    </div>
                    <div class="form-group">
                        <label data-i18n="radio_mode_label">网络制式:</label>
                        <select id="radio-mode" name="radioMode">
                            <option value="2" data-i18n="radio_mode_auto">自动 (2G/3G/4G)</option>
                            <option value="38" data-i18n="radio_mode_lte_only">仅 4G (LTE)</option>
                        </select>
                    </div>
                    <div class="form-group">
                        <label data-i18n="apn_label">APN设置:</label>
                        <input type="text" id="apn" name="apn" placeholder="留空自动" data-i18n-placeholder="apn_placeholder">
                    </div>
                    <div class="form-group">
                        <label data-i18n="apn_user_label">APN用户名 (可选):</label>
                        <input type="text" id="apn-user" name="apnUser" placeholder="留空表示无需认证" data-i18n-placeholder="apn_user_placeholder">
                    </div>
                    <div class="form-group">
                        <label data-i18n="apn_pass_label">APN密码 (可选):</label>
                        <input type="password" id="apn-pass" name="apnPass" placeholder="留空表示无需认证" data-i18n-placeholder="apn_pass_placeholder">
                    </div>
                    <button type="submit" class="btn" data-i18n="network_save_btn">保存网络配置</button>
                </form>
            </div>
            
            <div class="card">
                <h2 data-i18n="sms_filter_title">短信过滤配置</h2>
                <form id="smsFilterForm" onsubmit="saveSMSFilterConfig(); return false;">
                    <div class="form-group">
                        <label><input type="checkbox" id="whitelist-enabled" name="whitelist-enabled"> <span data-i18n="whitelist_enable">启用白名单过滤</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="whitelist_label">白名单 (一行一个号码):</label>
                        <textarea id="whitelist" name="whitelist" rows="3" placeholder="输入允许的号码，一行一个" data-i18n-placeholder="whitelist_placeholder"></textarea>
                    </div>
                    <div class="form-group">
                        <label><input type="checkbox" id="keyword-filter-enabled" name="keyword-filter-enabled"> <span data-i18n="keyword_enable">启用关键词过滤</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="keyword_label">屏蔽关键词 (一行一个):</label>
                        <textarea id="blocked-keywords" name="blockedKeywords" rows="3" placeholder="输入需要屏蔽的关键词" data-i18n-placeholder="keyword_placeholder"></textarea>
                    </div>
                    <button type="submit" class="btn" data-i18n="sms_filter_save_btn">保存过滤配置</button>
                </form>
            </div>
            
            <div class="card">
                <h2 data-i18n="system_config_title">系统设置</h2>
                <form id="systemForm" onsubmit="saveSystemConfig(); return false;">
                    <div class="form-group">
                        <label><input type="checkbox" id="daily-report-enabled" name="daily-report-enabled"> <span data-i18n="daily_report_enable">启用日报</span></label>
                    </div>
                    <div class="form-group">
                        <label><input type="checkbox" id="weekly-report-enabled" name="weekly-report-enabled"> <span data-i18n="weekly_report_enable">启用周报</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="report_hour_label">报告时间 (24小时制):</label>
                        <input type="number" id="report-hour" name="reportHour" min="0" max="23" value="9">
                    </div>
                    <div class="form-group">
                        <label data-i18n="timezone_offset_label">设备时区 (UTC偏移分钟):</label>
                        <input type="number" id="timezone-offset" name="timezoneOffsetMinutes" min="-720" max="840" step="15" value="480">
                        <div style="font-size: 12px; color: #666; margin-top: 6px;" data-i18n="timezone_offset_help">中国时间 UTC+8 填 480。</div>
                    </div>
                    <div class="form-group">
                        <label><input type="checkbox" id="sleep-enabled" name="sleep-enabled"> <span data-i18n="sleep_enable">启用休眠</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="sleep_timeout_label">休眠超时 (秒):</label>
                        <input type="number" id="sleep-timeout" name="sleep-timeout" min="60" max="86400" value="1800">
                    </div>
                    <div class="form-group">
                        <label data-i18n="sleep_mode_label">休眠模式:</label>
                        <select id="sleep-mode" name="sleep-mode">
                            <option value="0" data-i18n="sleep_mode_light">浅睡眠</option>
                            <option value="1" data-i18n="sleep_mode_deep">深度睡眠</option>
                        </select>
                        <div style="font-size: 12px; color: #666; margin-top: 6px;" data-i18n="sleep_mode_help">浅睡眠保留更多状态，唤醒快但更耗电；深度睡眠省电但唤醒更慢。</div>
                    </div>
                    <div class="form-group">
                        <label data-i18n="wdt_timeout_label">看门狗超时 (秒):</label>
                        <input type="number" id="wdt-timeout" name="wdt-timeout" min="10" max="300" value="60">
                    </div>
                    <div class="form-group">
                        <label><input type="checkbox" id="web-auth-enabled" name="web-auth-enabled"> <span data-i18n="web_auth_enable">启用 Web 鉴权</span></label>
                    </div>
                    <div class="form-group">
                        <label data-i18n="web_auth_username_label">Web 用户名:</label>
                        <input type="text" id="web-auth-username" name="web-auth-username" placeholder="admin" data-i18n-placeholder="web_auth_username_placeholder">
                    </div>
                    <div class="form-group">
                        <label data-i18n="web_auth_password_label">Web 密码:</label>
                        <input type="password" id="web-auth-password" name="web-auth-password" placeholder="留空则保持现有密码" data-i18n-placeholder="web_auth_password_placeholder">
                        <div style="font-size: 12px; color: #666; margin-top: 6px;" data-i18n="web_auth_password_help">留空表示不修改当前密码。</div>
                    </div>
                    <button type="submit" class="btn" data-i18n="system_save_btn">保存系统配置</button>
                </form>
            </div>
        </div>

        <!-- SMS / 短信管理页面 -->
        <div id="sms" class="page hidden">
            <div class="card">
                <h2 data-i18n="sms_send_title">发送短信</h2>
                <form id="sendSMSForm" onsubmit="sendSMS(); return false;">
                    <div class="form-group">
                        <label data-i18n="sms_phone_label">手机号码:</label>
                        <input type="tel" id="phoneNumber" placeholder="请输入手机号" data-i18n-placeholder="sms_phone_placeholder" required>
                    </div>
                    <div class="form-group">
                        <label data-i18n="sms_message_label">短信内容:</label>
                        <textarea id="smsMessage" rows="3" placeholder="请输入短信内容" data-i18n-placeholder="sms_message_placeholder" maxlength="70" required></textarea>
                    </div>
                    <button type="submit" class="btn" data-i18n="sms_send_btn">发送短信</button>
                </form>
            </div>
            
            <div class="card">
                <h2 data-i18n="sms_manage_title">短信管理</h2>
                <div style="margin-bottom: 15px;">
                    <button class="btn" onclick="refreshSMS()" data-i18n="sms_refresh_btn">刷新短信</button>
                    <button class="btn btn-success" onclick="checkSMS()" data-i18n="sms_manual_check_btn">手动查询短信</button>
                    <button class="btn btn-danger" onclick="clearAllSMS()" data-i18n="sms_clear_btn">清空短信</button>
                </div>
                <p id="smsForwardResult" role="status" aria-live="polite"></p>
                <div id="smsContainer" data-i18n="sms_loading">加载中...</div>
            </div>
        </div>

        <!-- Logs / 日志页面 -->
        <div id="logs" class="page hidden">
            <div class="card">
                <h2 data-i18n="logs_title">系统日志</h2>
                <div style="margin-bottom: 10px;">
                    <button class="btn" onclick="refreshLogs()" data-i18n="logs_refresh_btn">刷新日志</button>
                    <button class="btn" id="logsLoadMoreBtn" onclick="loadMoreLogs()" data-i18n="logs_load_more_btn">加载更多</button>
                    <button class="btn" id="logsLoadAllBtn" onclick="loadAllLogs()" data-i18n="logs_load_all_btn">查看全部</button>
                    <button class="btn btn-danger" onclick="clearLogs()" data-i18n="logs_clear_btn">清空日志</button>
                </div>
                <div id="logsStatus" style="margin-bottom: 10px; color: #666; font-size: 12px;"></div>
                <div id="logsContainer" class="logs" data-i18n="logs_loading">加载中...</div>
            </div>
        </div>

        <!-- Debug / 调试页面 -->
        <div id="debug" class="page hidden">
            <div class="card">
                <h2 data-i18n="debug_title">系统调试</h2>
                <button class="btn btn-danger" onclick="restartSystem()" data-i18n="restart_btn">重启系统</button>
                <button class="btn" onclick="testNotification()" data-i18n="test_push_btn">测试推送</button>
                <button class="btn" onclick="diagnoseWiFi()" data-i18n="diag_wifi_btn">诊断WiFi</button>
                <button class="btn" onclick="diagnoseNetwork()" data-i18n="diag_net_btn">网络诊断</button>
                <button class="btn" onclick="checkSystem()" data-i18n="system_check_btn">系统检查</button>
                <button class="btn" id="timeSyncBtn" onclick="syncTimeNow()" data-i18n="time_sync_btn">手动对时</button>
                <button class="btn btn-success" onclick="checkSMS()" data-i18n="sms_manual_check_btn">手动查询短信</button>
                <button class="btn" onclick="testLEDHardware()" data-i18n="led_test_hw_btn">LED硬件测试</button>
                <button class="btn" onclick="testLEDStates()" data-i18n="led_test_states_btn">LED状态测试</button>
                <div style="margin-top: 10px;">
                    <form id="netDiagForm" onsubmit="diagnoseNetwork(); return false;">
                        <div class="form-group">
                            <label data-i18n="netdiag_url_label">诊断URL:</label>
                            <input type="text" id="netDiagUrl" name="url" placeholder="留空使用 Bark 服务器或 https://api.day.app" data-i18n-placeholder="netdiag_url_placeholder">
                        </div>
                        <div class="form-group">
                            <label data-i18n="netdiag_method_label">诊断方法:</label>
                            <select id="netDiagMethod" name="method">
                                <option value="GET" selected>GET</option>
                                <option value="POST">POST</option>
                            </select>
                        </div>
                        <div class="form-group">
                            <label data-i18n="netdiag_payload_label">POST内容(可选):</label>
                            <input type="text" id="netDiagPayload" name="payload" placeholder="仅在POST时使用" data-i18n-placeholder="netdiag_payload_placeholder">
                        </div>
                    </form>
                </div>
                <div style="margin-top: 15px;">
                    <label style="display: flex; align-items: center; gap: 10px;">
                        <input type="checkbox" id="atCommandEcho" onchange="toggleATEcho()">
                        <span data-i18n="at_echo_label">AT指令回显调试</span>
                    </label>
                </div>
            </div>
            

            
            <div class="card">
                <h2 data-i18n="sd_check_title">SD 卡</h2>
                <button class="btn" id="sdCheckBtn" onclick="checkSdCard()" data-i18n="sd_check_btn">检测 SD 卡</button>
                <p id="sdCheckResult" role="status"><span id="sdCheckStatus" data-i18n="sd_check_idle">插卡后点击检测。只检查挂载和容量，不写文件、不格式化。</span><span id="sdCheckDetail"></span></p>
            </div>

            <div class="card">
                <h2 data-i18n="at_test_title">AT指令测试</h2>
                <div class="form-group">
                    <input type="text" id="atCommand" placeholder="输入AT指令" data-i18n-placeholder="at_command_placeholder" value="AT">
                    <button class="btn" onclick="sendATCommand()" data-i18n="at_send_btn">发送</button>
                </div>
                <div id="atResponse" class="logs" style="max-height: 150px;" data-i18n="at_waiting">等待指令...</div>
            </div>
        </div>
    </div>

    <script>
        const I18N = {
            zh: {
                ui_title: 'SMS Forwarder',
                nav_dashboard: '仪表板',
                nav_config: '配置',
                nav_sms: '短信',
                nav_logs: '日志',
                nav_debug: '调试',
                lang_zh: '中文',
                lang_en: 'English',
                dashboard_title: '系统状态',
                dashboard_section_power: '电源状态',
                dashboard_section_network: '蜂窝网络',
                dashboard_section_wifi: 'WiFi 状态',
                dashboard_section_system: '系统状态',
                dashboard_section_sms: '短信状态',
                dashboard_section_led: 'LED 状态',
                status_battery_level: '电池电量',
                status_battery_voltage: '电池电压',
                status_charging_status: '充电状态',
                status_signal_strength: '信号强度',
                status_operator: '当前运营商',
                status_home_operator: '源运营商',
                status_network_type: '网络类型',
                status_sim_status: 'SIM 状态',
                status_roaming_status: '漫游状态',
                status_cs_reg_status: 'CS 注册',
                status_eps_reg_status: 'EPS 注册',
                status_free_memory: '可用内存',
                status_total_memory: '总内存',
                status_cpu_freq: 'CPU 频率',
                status_flash_size: 'Flash 大小',
                status_sms_received: '接收短信',
                status_sms_forwarded: '转发短信',
                status_uptime: '运行时间',
                status_local_time: '本地时间',
                status_time_now: '当前时间',
                status_timezone_current: '当前时区',
                status_time_source: '对时来源',
                status_sms_network: '短信网络',
                status_data_policy: '策略是否允许激活',
                status_data_attachment: '蜂窝数据附着',
                status_data_connection: '蜂窝数据上下文（CID 1）',
                status_wifi_status: 'WiFi 状态（通知转发）',
                status_wifi_ip: 'WiFi IP',
                status_wifi_rssi: 'WiFi RSSI',
                status_led_status: 'LED 状态',
                status_led_reason: 'LED 原因',
                status_led_quiet: 'LED 定时关闭',
                wifi_config_title: 'WiFi配置',
                wifi_ssid_label: 'WiFi名称:',
                wifi_password_label: 'WiFi密码:',
                wifi_dns_current_label: '当前DNS:',
                wifi_use_custom_dns: '使用自定义DNS',
                wifi_static_ip_enable: '使用静态IP(停用DHCP)',
                wifi_static_ip_label: '静态IP:',
                wifi_static_gateway_label: '网关:',
                wifi_static_subnet_label: '子网掩码:',
                wifi_dns1_label: 'DNS 1:',
                wifi_dns2_label: 'DNS 2:',
                wifi_static_ip_placeholder: '如 192.168.1.171',
                wifi_static_gateway_placeholder: '如 192.168.1.1',
                wifi_static_subnet_placeholder: '如 255.255.255.0',
                wifi_dns1_placeholder: '如 1.1.1.1',
                wifi_dns2_placeholder: '可选，如 8.8.8.8',
                wifi_save_btn: '保存WiFi配置',
                notification_config_title: '推送配置',
                bark_title: 'Bark推送',
                bark_enable: '启用Bark推送',
                bark_key_label: 'Bark密钥:',
                bark_url_label: 'Bark服务器:',
                serverchan_title: 'Server酱推送',
                serverchan_enable: '启用Server酱推送',
                serverchan_key_label: 'Server酱密钥:',
                serverchan_url_label: 'Server酱服务器:',
                telegram_title: 'Telegram推送',
                telegram_enable: '启用Telegram推送',
                telegram_token_label: 'Bot Token:',
                telegram_chatid_label: 'Chat ID:',
                telegram_url_label: 'Telegram服务器:',
                dingtalk_title: '钉钉推送',
                dingtalk_enable: '启用钉钉推送',
                dingtalk_webhook_label: '钉钉Webhook:',
                feishu_title: '飞书推送',
                feishu_enable: '启用飞书推送',
                feishu_webhook_label: '飞书Webhook:',
                custom_title: '自定义推送',
                custom_enable: '启用自定义推送',
                custom_url_label: '自定义URL:',
                custom_key_label: '自定义密钥:',
                notification_save_btn: '保存推送配置',
                notification_test_all_btn: '测试所有推送',
                private_ca_host: '私有 CA 主机名:',
                tls_handshake_timeout_label: 'HTTPS TLS 握手超时 (秒):',
                tls_handshake_timeout_help: '默认5秒，可设1-60秒；TCP/读取仍为2秒。看门狗需至少多5秒，不足时会拒绝保存，不会自动放宽保护。',
                secret_keep: '保持不变',
                secret_replace: '替换',
                secret_clear: '清除',
                secret_set: '已设置',
                secret_unset: '未设置',
                battery_config_title: '电池管理配置',
                battery_low_threshold_label: '低电量阈值 (%):',
                battery_critical_threshold_label: '极低电量阈值 (%):',
                battery_alert_enable: '启用电池警告',
                battery_low_alert_enable: '低电量警告',
                battery_charging_alert_enable: '充电状态通知',
                battery_full_alert_enable: '满电通知',
                battery_save_btn: '保存电池配置',
                led_config_title: 'LED设置',
                led_enable: '启用LED',
                led_brightness_label: 'LED亮度 (%):',
                led_quiet_enable: '启用定时关闭',
                led_quiet_start_label: '关闭开始时间:',
                led_quiet_end_label: '关闭结束时间:',
                led_save_btn: '保存LED配置',
                network_config_title: '网络管理配置',
                roaming_alert_enable: '漫游警告',
                roaming_disable_data: '漫游时自动关闭数据',
                roaming_allow_sms_data: '允许漫游时激活蜂窝数据',
                data_policy_label: '移动数据策略:',
                data_policy_off: '仅短信（禁用移动数据）',
                data_policy_roaming_only: '仅本地启用（可显式允许漫游）',
                data_policy_on: '启用数据（遵循漫游限制）',
                signal_interval_label: '信号检查间隔 (秒):',
                operator_mode_label: '运营商选择:',
                operator_auto: '自动选网',
                operator_cmcc: '中国移动(46000)',
                operator_cu: '中国联通(46001)',
                operator_ct: '中国电信(46003)',
                operator_giffgaff: '英国 giffgaff(APN giffgaff.com)',
                radio_mode_label: '网络制式:',
                radio_mode_auto: '自动 (2G/3G/4G)',
                radio_mode_lte_only: '仅 4G (LTE)',
                apn_label: 'APN设置:',
                apn_user_label: 'APN用户名 (可选):',
                apn_pass_label: 'APN密码 (可选):',
                apn_placeholder: '留空自动',
                apn_user_placeholder: '留空表示无需认证',
                apn_pass_placeholder: '留空表示无需认证',
                network_save_btn: '保存网络配置',
                sms_filter_title: '短信过滤配置',
                whitelist_enable: '启用白名单过滤',
                whitelist_label: '白名单 (一行一个号码):',
                whitelist_placeholder: '输入允许的号码，一行一个',
                keyword_enable: '启用关键词过滤',
                keyword_label: '屏蔽关键词 (一行一个):',
                keyword_placeholder: '输入需要屏蔽的关键词',
                sms_filter_save_btn: '保存过滤配置',
                system_config_title: '系统设置',
                daily_report_enable: '启用日报',
                weekly_report_enable: '启用周报',
                report_hour_label: '报告时间 (24小时制):',
                timezone_offset_label: '设备时区 (UTC偏移分钟):',
                timezone_offset_help: '中国时间 UTC+8 填 480。日报、周报和LED定时会使用这个时区。',
                sleep_enable: '启用休眠',
                sleep_timeout_label: '休眠超时 (秒):',
                sleep_mode_label: '休眠模式:',
                sleep_mode_light: '浅睡眠',
                sleep_mode_deep: '深度睡眠',
                sleep_mode_help: '浅睡眠保留更多状态，唤醒快但更耗电；深度睡眠省电但唤醒更慢。',
                wdt_timeout_label: '看门狗超时 (秒):',
                system_save_btn: '保存系统配置',
                sms_send_title: '发送短信',
                sms_phone_label: '手机号码:',
                sms_phone_placeholder: '请输入手机号',
                sms_message_label: '短信内容:',
                sms_message_placeholder: '请输入短信内容',
                sms_send_btn: '发送短信',
                sms_manage_title: '短信管理',
                sms_refresh_btn: '刷新短信',
                sms_manual_check_btn: '手动查询短信',
                sms_clear_btn: '清空短信',
                sms_loading: '加载中...',
                logs_title: '系统日志',
                logs_refresh_btn: '刷新日志',
                logs_load_more_btn: '加载更多',
                logs_load_all_btn: '查看全部',
                logs_clear_btn: '清空日志',
                logs_loading: '加载中...',
                logs_loading_more: '正在加载更多日志...',
                logs_loading_all: '正在加载全部日志...',
                debug_title: '系统调试',
                restart_btn: '重启系统',
                test_push_btn: '测试推送',
                diag_wifi_btn: '诊断WiFi',
                diag_net_btn: '网络诊断',
                system_check_btn: '系统检查',
                sd_check_title: 'SD 卡',
                sd_check_btn: '检测 SD 卡',
                sd_check_idle: '插卡后点击检测。只检查挂载和容量，不写文件、不格式化。',
                sd_check_running: '正在检测，请勿拔卡…',
                sd_check_ok: '已成功挂载并卸载。卡片总容量：',
                sd_check_no_size: '已成功挂载并卸载，但未能读取卡片容量。',
                sd_check_mount_failed: '无法挂载。请检查卡是否插好，或用一张已知正常的 FAT32 卡重试。',
                sd_check_card_init: 'SD 卡没有完成通信初始化。请重新插紧卡，或换一张在电脑上可读的卡对比；还没检查到文件系统。',
                sd_check_no_filesystem: '已识别到卡，但未找到可读的 FAT 分区。请在电脑上检查分区和文件系统，先备份，不要直接格式化。',
                sd_check_fat_mount: '已识别到卡，但读取或挂载卷失败。请在电脑上确认能读出文件，再换一张正常卡对比。',
                sd_check_setup: '设备未能准备好 SD 接口或挂载资源；这不是卡格式的检测结果。',
                sd_check_unmount_failed: '未能确认 SD 资源已释放。请先关机再拔卡。',
                sd_check_timeout: '等待结果超时，无法确认检测已结束。请勿直接拔卡。',
                sd_check_request_failed: '未能取得检测结果：',
                time_sync_btn: '手动对时',
                led_test_hw_btn: 'LED硬件测试',
                led_test_states_btn: 'LED状态测试',
                netdiag_url_label: '诊断URL:',
                netdiag_url_placeholder: '留空使用 Bark 服务器或 https://api.day.app',
                netdiag_method_label: '诊断方法:',
                netdiag_payload_label: 'POST内容(可选):',
                netdiag_payload_placeholder: '仅在POST时使用',
                at_echo_label: 'AT指令回显调试',
                at_test_title: 'AT指令测试',
                at_command_placeholder: '输入AT指令',
                at_send_btn: '发送',
                at_waiting: '等待指令...',
                time_sync_ok: '对时成功 ({0})',
                time_sync_fail: '对时失败',
                time_sync_fail_detail: '对时失败: {0}',
                time_sync_source_ntp: 'NTP',
                time_sync_source_modem: 'SIM时间',
                time_sync_source_none: '未知',
                value_unknown: '未知',
                value_empty: '(空)',
                status_charging: '充电中',
                status_not_charging: '未充电',
                status_ready: '就绪',
                status_not_ready: '未就绪',
                status_roaming: '漫游',
                status_local: '本地',
                status_yes: '是',
                status_no: '否',
                status_enabled: '已启用',
                status_active: '生效中',
                status_available: '可用',
                status_unavailable: '不可用',
                sms_indications_unconfirmed: '接收通知未确认',
                data_context_inactive: '未激活',
                data_context_active: '已激活',
                status_connected: '已连接',
                status_disconnected: '未连接',
                status_reg_format: 'CS:{0} / EPS:{1}',
                status_uptime_suffix: 's',
                duration_day: '天',
                duration_hour: '小时',
                duration_minute: '分',
                duration_second: '秒',
                logs_show_recent: '显示最近{0}条日志（共{1}条）',
                logs_show_loaded: '已显示{0}条匹配日志（匹配共{1}条，总缓存{2}条）',
                logs_all_loaded: '已显示全部{0}条匹配日志',
                logs_empty: '暂无日志',
                logs_load_error: '加载日志失败: {0}',
                invalid_response: '设备返回了无效响应',
                http_status_error: '网络请求失败: {0}',
                json_parse_error: 'JSON格式错误: {0}',
                logs_clear_confirm: '确定要清空所有日志吗？',
                logs_cleared: '日志已清空',
                logs_clear_fail: '清空失败: {0}',
                restart_confirm: '确定要重启系统吗？',
                restart_in_progress: '系统正在重启...',
                restart_fail: '重启失败',
                notify_save_success: '推送配置保存成功',
                save_fail: '保存失败',
                invalid_config_field: '请检查字段 {0}',
                save_fail_detail: '保存失败: {0}',
                notify_test_confirm: '确定要测试所有已启用的推送渠道吗？',
                notify_test_result: '测试结果:\\n',
                notify_test_message: '短信转发器测试消息 - {0}',
                result_success: '成功',
                result_fail: '失败',
                notify_test_done: '测试完成',
                notify_test_fail: '测试失败: {0}',
                battery_save_success: '电池配置保存成功',
                led_save_success: 'LED配置保存成功',
                network_save_success: '网络配置保存成功',
                network_restart_required: '请重新初始化 SIM 或重启设备以应用网络设置。',
                smsfilter_save_success: '短信过滤配置保存成功',
                wifi_save_success: 'WiFi配置保存成功，设备将重启并连接新WiFi',
                wifi_save_fail: '保存失败: {0}',
                system_save_success: '系统配置保存成功',
                web_auth_enable: '启用 Web 鉴权',
                web_auth_username_label: 'Web 用户名:',
                web_auth_username_placeholder: '输入 Web 用户名',
                web_auth_password_label: 'Web 密码:',
                web_auth_password_placeholder: '留空则保持现有密码',
                web_auth_password_help: '留空表示不修改当前密码。',
                at_echo_on: 'AT指令回显已开启',
                at_echo_off: 'AT指令回显已关闭',
                at_echo_fail: '设置失败',
                at_command_label: '命令: ',
                at_response_label: '响应: ',
                at_error_label: '错误: ',
                at_queued_label: '已入队，等待响应...',
                wifi_diag_done: 'WiFi诊断完成，请查看日志获取详细信息',
                wifi_diag_fail: '诊断失败: {0}',
                net_diag_done: '网络诊断完成，请查看日志获取详细信息',
                net_diag_fail: '诊断失败: {0}',
                led_test_done: 'LED硬件测试完成',
                led_state_test_done: 'LED状态测试完成',
                test_push_success: '测试推送成功',
                test_fail: '测试失败: {0}',
                sms_stats_label: '统计信息:',
                sms_stats_received: '接收',
                sms_stats_forwarded: '转发',
                sms_stats_filtered: '过滤',
                sms_stats_stored: '存储',
                sms_sender_label: '发送方',
                sms_status_received: '历史记录（未确认转发）',
                sms_status_invalid: '内容无效',
                sms_status_filtered: '已过滤',
                sms_status_pending_forward: '待转发',
                sms_status_forward_success: '转发成功',
                sms_status_forward_failed: '转发失败',
                sms_status_retry_scheduled: '等待重试',
                sms_status_retrying: '重试中',
                sms_status_retry_exhausted: '重试耗尽',
                sms_status_manual_forward_success: '手动转发成功',
                sms_status_unknown: '未知状态',
                sms_forward_btn: '转发',
                sms_delete_btn: '删除',
                sms_time_label: '时间',
                sms_id_label: 'ID',
                sms_retry_count_label: '重试次数',
                sms_last_attempt_label: '最近尝试',
                sms_last_error_label: '最近错误',
                sms_no_records: '暂无短信记录',
                sms_load_fail: '加载失败: {0}',
                sms_clear_confirm: '确定要清空所有短信记录吗？',
                sms_clear_success: '短信记录已清空',
                sms_clear_fail: '清空失败',
                sms_send_missing: '请填写手机号和短信内容',
                sms_send_queued: '短信发送已入队，请稍候...',
                sms_send_success_msg: '短信发送成功',
                sms_send_fail_msg: '发送失败: {0}',
                sms_check_started: '短信查询已启动，请稍后刷新短信列表或查看日志',
                sms_check_fail: '查询失败: {0}',
                sms_forward_confirm: '确定要转发这条短信吗？',
                sms_forward_queued: '短信 #{0} 已入队，尚未确认送达。',
                sms_forward_deferred: '短信 #{0} 已安排自动重试，尚未确认送达。',
                sms_forward_result: '短信 #{0}：{1}',
                sms_forward_lookup_fail: '无法查询短信 #{0} 的送达状态：{1}',
                sms_forward_fail_msg: '转发失败: {0}',
                sms_delete_confirm: '确定要删除这条短信吗？',
                sms_delete_success_msg: '短信已删除',
                sms_delete_fail_msg: '删除失败: {0}',
                system_status_prefix: '系统状态: {0}',
                led_status_init: '初始化',
                led_status_ready: '就绪',
                led_status_working: '工作中',
                led_status_error: '错误',
                led_status_low_battery: '低电量',
                led_status_charging: '充电中',
                led_status_off: '关闭',
                led_status_ap: 'AP模式',
                led_reason_low_battery: '低电量',
                led_reason_sim_init_timeout: 'SIM初始化超时',
                led_reason_sms_network_timeout: '短信网络超时',
                led_reason_charging: '充电中',
                led_reason_sim_not_ready: 'SIM未就绪',
                led_reason_wifi_not_connected: 'WiFi未连接',
                led_reason_wifi_ap_mode: 'AP模式',
                led_reason_ready: '就绪'
            },
            en: {
                ui_title: 'SMS Forwarder',
                nav_dashboard: 'Dashboard',
                nav_config: 'Config',
                nav_sms: 'SMS',
                nav_logs: 'Logs',
                nav_debug: 'Debug',
                lang_zh: '中文',
                lang_en: 'English',
                dashboard_title: 'System Status',
                dashboard_section_power: 'Power',
                dashboard_section_network: 'Cellular Network',
                dashboard_section_wifi: 'WiFi',
                dashboard_section_system: 'System',
                dashboard_section_sms: 'SMS',
                dashboard_section_led: 'LED',
                status_battery_level: 'Battery',
                status_battery_voltage: 'Voltage',
                status_charging_status: 'Charging',
                status_signal_strength: 'Signal',
                status_operator: 'Operator',
                status_home_operator: 'Home Operator',
                status_network_type: 'Network Type',
                status_sim_status: 'SIM Status',
                status_roaming_status: 'Roaming',
                status_cs_reg_status: 'CS Registration',
                status_eps_reg_status: 'EPS Registration',
                status_free_memory: 'Free Memory',
                status_total_memory: 'Total Memory',
                status_cpu_freq: 'CPU Frequency',
                status_flash_size: 'Flash Size',
                status_sms_received: 'SMS Received',
                status_sms_forwarded: 'SMS Forwarded',
                status_uptime: 'Uptime',
                status_local_time: 'Local Time',
                status_time_now: 'System Time',
                status_timezone_current: 'Timezone',
                status_time_source: 'Last Sync Source',
                status_sms_network: 'SMS Network',
                status_data_policy: 'Activation allowed by policy',
                status_data_attachment: 'Cellular attachment',
                status_data_connection: 'Cellular data context (CID 1)',
                status_wifi_status: 'WiFi status (notification transport)',
                status_wifi_ip: 'WiFi IP',
                status_wifi_rssi: 'WiFi RSSI',
                status_led_status: 'LED Status',
                status_led_reason: 'LED Reason',
                status_led_quiet: 'LED Quiet Hours',
                wifi_config_title: 'WiFi Config',
                wifi_ssid_label: 'WiFi SSID:',
                wifi_password_label: 'WiFi Password:',
                wifi_dns_current_label: 'Current DNS:',
                wifi_use_custom_dns: 'Use custom DNS',
                wifi_static_ip_enable: 'Use static IP (disable DHCP)',
                wifi_static_ip_label: 'Static IP:',
                wifi_static_gateway_label: 'Gateway:',
                wifi_static_subnet_label: 'Subnet Mask:',
                wifi_dns1_label: 'DNS 1:',
                wifi_dns2_label: 'DNS 2:',
                wifi_static_ip_placeholder: 'e.g. 192.168.1.171',
                wifi_static_gateway_placeholder: 'e.g. 192.168.1.1',
                wifi_static_subnet_placeholder: 'e.g. 255.255.255.0',
                wifi_dns1_placeholder: 'e.g. 1.1.1.1',
                wifi_dns2_placeholder: 'optional, e.g. 8.8.8.8',
                wifi_save_btn: 'Save WiFi',
                notification_config_title: 'Notifications',
                bark_title: 'Bark',
                bark_enable: 'Enable Bark',
                bark_key_label: 'Bark Key:',
                bark_url_label: 'Bark Server:',
                serverchan_title: 'ServerChan',
                serverchan_enable: 'Enable ServerChan',
                serverchan_key_label: 'ServerChan Key:',
                serverchan_url_label: 'ServerChan Server:',
                telegram_title: 'Telegram',
                telegram_enable: 'Enable Telegram',
                telegram_token_label: 'Bot Token:',
                telegram_chatid_label: 'Chat ID:',
                telegram_url_label: 'Telegram Server:',
                dingtalk_title: 'DingTalk',
                dingtalk_enable: 'Enable DingTalk',
                dingtalk_webhook_label: 'DingTalk Webhook:',
                feishu_title: 'Feishu',
                feishu_enable: 'Enable Feishu',
                feishu_webhook_label: 'Feishu Webhook:',
                custom_title: 'Custom',
                custom_enable: 'Enable Custom',
                custom_url_label: 'Custom URL:',
                custom_key_label: 'Custom Key:',
                notification_save_btn: 'Save Notifications',
                notification_test_all_btn: 'Test All',
                private_ca_host: 'Private CA hostname:',
                tls_handshake_timeout_label: 'HTTPS TLS handshake timeout (s):',
                tls_handshake_timeout_help: 'Default 5s, range 1-60s; TCP/read remain 2s. The watchdog must allow at least 5s more. Conflicting settings are rejected, never silently relaxed.',
                secret_keep: 'Keep unchanged',
                secret_replace: 'Replace',
                secret_clear: 'Clear',
                secret_set: 'Configured',
                secret_unset: 'Not configured',
                battery_config_title: 'Battery',
                battery_low_threshold_label: 'Low Battery Threshold (%):',
                battery_critical_threshold_label: 'Critical Threshold (%):',
                battery_alert_enable: 'Enable Battery Alerts',
                battery_low_alert_enable: 'Low Battery Alert',
                battery_charging_alert_enable: 'Charging Alert',
                battery_full_alert_enable: 'Full Charge Alert',
                battery_save_btn: 'Save Battery',
                led_config_title: 'LED Settings',
                led_enable: 'Enable LED',
                led_brightness_label: 'LED Brightness (%):',
                led_quiet_enable: 'Enable quiet hours',
                led_quiet_start_label: 'Quiet start:',
                led_quiet_end_label: 'Quiet end:',
                led_save_btn: 'Save LED',
                network_config_title: 'Network',
                roaming_alert_enable: 'Roaming alert',
                roaming_disable_data: 'Disable data when roaming',
                roaming_allow_sms_data: 'Allow cellular data activation when roaming',
                data_policy_label: 'Mobile Data Policy:',
                data_policy_off: 'SMS only (data off)',
                data_policy_roaming_only: 'Local only (unless roaming is allowed)',
                data_policy_on: 'Enable data (respect roaming controls)',
                signal_interval_label: 'Signal check interval (s):',
                operator_mode_label: 'Operator selection:',
                operator_auto: 'Auto',
                operator_cmcc: 'China Mobile (46000)',
                operator_cu: 'China Unicom (46001)',
                operator_ct: 'China Telecom (46003)',
                operator_giffgaff: 'UK giffgaff (APN giffgaff.com)',
                radio_mode_label: 'Radio mode:',
                radio_mode_auto: 'Auto (2G/3G/4G)',
                radio_mode_lte_only: 'LTE only',
                apn_label: 'APN:',
                apn_user_label: 'APN Username (optional):',
                apn_pass_label: 'APN Password (optional):',
                apn_placeholder: 'Leave blank for auto',
                apn_user_placeholder: 'Leave blank if none',
                apn_pass_placeholder: 'Leave blank if none',
                network_save_btn: 'Save Network',
                sms_filter_title: 'SMS Filter',
                whitelist_enable: 'Enable whitelist',
                whitelist_label: 'Whitelist (one per line):',
                whitelist_placeholder: 'Allowed numbers, one per line',
                keyword_enable: 'Enable keyword filter',
                keyword_label: 'Blocked keywords (one per line):',
                keyword_placeholder: 'Keywords to block',
                sms_filter_save_btn: 'Save Filter',
                system_config_title: 'System',
                daily_report_enable: 'Enable daily report',
                weekly_report_enable: 'Enable weekly report',
                report_hour_label: 'Report hour (24h):',
                timezone_offset_label: 'Device timezone (UTC offset minutes):',
                timezone_offset_help: 'Use 480 for China UTC+8. Daily reports, weekly reports, and LED quiet hours use this timezone.',
                sleep_enable: 'Enable sleep',
                sleep_timeout_label: 'Sleep timeout (s):',
                sleep_mode_label: 'Sleep mode:',
                sleep_mode_light: 'Light sleep',
                sleep_mode_deep: 'Deep sleep',
                sleep_mode_help: 'Light sleep wakes faster but uses more power; deep sleep saves power but wakes slower.',
                wdt_timeout_label: 'WDT timeout (s):',
                system_save_btn: 'Save System',
                sms_send_title: 'Send SMS',
                sms_phone_label: 'Phone number:',
                sms_phone_placeholder: 'Enter phone number',
                sms_message_label: 'Message:',
                sms_message_placeholder: 'Enter message',
                sms_send_btn: 'Send SMS',
                sms_manage_title: 'SMS Management',
                sms_refresh_btn: 'Refresh',
                sms_manual_check_btn: 'Check SMS',
                sms_clear_btn: 'Clear SMS',
                sms_loading: 'Loading...',
                logs_title: 'System Logs',
                logs_refresh_btn: 'Refresh Logs',
                logs_load_more_btn: 'Load More',
                logs_load_all_btn: 'View All',
                logs_clear_btn: 'Clear Logs',
                logs_loading: 'Loading...',
                logs_loading_more: 'Loading more logs...',
                logs_loading_all: 'Loading all logs...',
                debug_title: 'System Debug',
                restart_btn: 'Restart',
                test_push_btn: 'Test Push',
                diag_wifi_btn: 'Diagnose WiFi',
                diag_net_btn: 'Diagnose Network',
                system_check_btn: 'System Check',
                sd_check_title: 'SD Card',
                sd_check_btn: 'Check SD card',
                sd_check_idle: 'Insert a card, then check it. Only mounting and capacity are tested; no files are written and the card is never formatted.',
                sd_check_running: 'Checking. Do not remove the card…',
                sd_check_ok: 'Mounted and unmounted successfully. Card capacity:',
                sd_check_no_size: 'Mounted and unmounted successfully, but the card capacity was unavailable.',
                sd_check_mount_failed: 'Could not mount. Check that the card is seated, or try a known-good FAT32 card.',
                sd_check_card_init: 'Card communication did not initialize. Reseat the card or try a card readable on a computer. The filesystem has not been checked.',
                sd_check_no_filesystem: 'Card identified, but no readable FAT volume was found. Check the partition and filesystem on a computer. Back up before formatting.',
                sd_check_fat_mount: 'Card identified, but the volume could not be read or mounted. Check it on a computer and compare with a known-good card.',
                sd_check_setup: 'The device could not prepare the SD interface or filesystem resources. This does not identify a card format problem.',
                sd_check_unmount_failed: 'SD resources may still be in use. Power off before removing the card.',
                sd_check_timeout: 'Timed out waiting for the result. The check may still be running; do not remove the card.',
                sd_check_request_failed: 'Could not get the check result:',
                time_sync_btn: 'Sync Time',
                led_test_hw_btn: 'LED Hardware Test',
                led_test_states_btn: 'LED State Test',
                netdiag_url_label: 'Test URL:',
                netdiag_url_placeholder: 'Leave blank to use Bark or https://api.day.app',
                netdiag_method_label: 'Method:',
                netdiag_payload_label: 'POST payload (optional):',
                netdiag_payload_placeholder: 'Only for POST',
                at_echo_label: 'AT echo debug',
                at_test_title: 'AT Command Test',
                at_command_placeholder: 'Enter AT command',
                at_send_btn: 'Send',
                at_waiting: 'Waiting...',
                time_sync_ok: 'Time sync ok ({0})',
                time_sync_fail: 'Time sync failed',
                time_sync_fail_detail: 'Time sync failed: {0}',
                time_sync_source_ntp: 'NTP',
                time_sync_source_modem: 'Modem time',
                time_sync_source_none: 'Unknown',
                value_unknown: 'Unknown',
                value_empty: '(empty)',
                status_charging: 'Charging',
                status_not_charging: 'Not charging',
                status_ready: 'Ready',
                status_not_ready: 'Not ready',
                status_roaming: 'Roaming',
                status_local: 'Local',
                status_yes: 'Yes',
                status_no: 'No',
                status_enabled: 'Enabled',
                status_active: 'Active',
                status_available: 'Available',
                status_unavailable: 'Unavailable',
                sms_indications_unconfirmed: 'Receive notifications unconfirmed',
                data_context_inactive: 'Inactive',
                data_context_active: 'Active',
                status_connected: 'Connected',
                status_disconnected: 'Disconnected',
                status_reg_format: 'CS:{0} / EPS:{1}',
                status_uptime_suffix: 's',
                duration_day: 'd',
                duration_hour: 'h',
                duration_minute: 'm',
                duration_second: 's',
                logs_show_recent: 'Showing latest {0} logs (total {1})',
                logs_show_loaded: 'Showing {0} matched logs ({1} matched, {2} cached total)',
                logs_all_loaded: 'Showing all {0} matched logs',
                logs_empty: 'No logs',
                logs_load_error: 'Failed to load logs: {0}',
                invalid_response: 'Invalid response from device',
                http_status_error: 'Request failed: {0}',
                json_parse_error: 'JSON parse error: {0}',
                logs_clear_confirm: 'Clear all logs?',
                logs_cleared: 'Logs cleared',
                logs_clear_fail: 'Clear failed: {0}',
                restart_confirm: 'Restart system?',
                restart_in_progress: 'System restarting...',
                restart_fail: 'Restart failed',
                notify_save_success: 'Notification settings saved',
                save_fail: 'Save failed',
                invalid_config_field: 'Check the {0} field',
                save_fail_detail: 'Save failed: {0}',
                notify_test_confirm: 'Test all enabled channels?',
                notify_test_result: 'Test results:\\n',
                notify_test_message: 'SMS Forwarder test message - {0}',
                result_success: 'Success',
                result_fail: 'Fail',
                notify_test_done: 'Test complete',
                notify_test_fail: 'Test failed: {0}',
                battery_save_success: 'Battery settings saved',
                led_save_success: 'LED settings saved',
                network_save_success: 'Network settings saved',
                network_restart_required: 'Reinitialize the SIM or restart the device to apply network settings.',
                smsfilter_save_success: 'Filter settings saved',
                wifi_save_success: 'WiFi saved. Rebooting to connect.',
                wifi_save_fail: 'Save failed: {0}',
                system_save_success: 'System settings saved',
                web_auth_enable: 'Enable Web auth',
                web_auth_username_label: 'Web username:',
                web_auth_username_placeholder: 'Enter web username',
                web_auth_password_label: 'Web password:',
                web_auth_password_placeholder: 'Leave blank to keep current password',
                web_auth_password_help: 'Leave blank to keep the current password.',
                at_echo_on: 'AT echo enabled',
                at_echo_off: 'AT echo disabled',
                at_echo_fail: 'Failed to set AT echo',
                at_command_label: 'Command: ',
                at_response_label: 'Response: ',
                at_error_label: 'Error: ',
                at_queued_label: 'Queued, waiting for response...',
                wifi_diag_done: 'WiFi diagnostics complete. Check logs.',
                wifi_diag_fail: 'Diagnosis failed: {0}',
                net_diag_done: 'Network diagnostics complete. Check logs.',
                net_diag_fail: 'Diagnosis failed: {0}',
                led_test_done: 'LED hardware test completed',
                led_state_test_done: 'LED state test completed',
                test_push_success: 'Test push succeeded',
                test_fail: 'Test failed: {0}',
                sms_stats_label: 'Statistics:',
                sms_stats_received: 'Received',
                sms_stats_forwarded: 'Forwarded',
                sms_stats_filtered: 'Filtered',
                sms_stats_stored: 'Stored',
                sms_sender_label: 'Sender',
                sms_status_received: 'History (delivery unconfirmed)',
                sms_status_invalid: 'Invalid',
                sms_status_filtered: 'Filtered',
                sms_status_pending_forward: 'Pending forward',
                sms_status_forward_success: 'Forwarded',
                sms_status_forward_failed: 'Forward failed',
                sms_status_retry_scheduled: 'Retry scheduled',
                sms_status_retrying: 'Retrying',
                sms_status_retry_exhausted: 'Retry exhausted',
                sms_status_manual_forward_success: 'Manual forward ok',
                sms_status_unknown: 'Unknown status',
                sms_forward_btn: 'Forward',
                sms_delete_btn: 'Delete',
                sms_time_label: 'Time',
                sms_id_label: 'ID',
                sms_retry_count_label: 'Retries',
                sms_last_attempt_label: 'Last attempt',
                sms_last_error_label: 'Last error',
                sms_no_records: 'No SMS records',
                sms_load_fail: 'Load failed: {0}',
                sms_clear_confirm: 'Clear all SMS?',
                sms_clear_success: 'SMS cleared',
                sms_clear_fail: 'Clear failed',
                sms_send_missing: 'Please enter phone number and message',
                sms_send_queued: 'SMS send queued. Please wait...',
                sms_send_success_msg: 'SMS sent',
                sms_send_fail_msg: 'Send failed: {0}',
                sms_check_started: 'SMS query started. Refresh later or check logs.',
                sms_check_fail: 'Query failed: {0}',
                sms_forward_confirm: 'Forward this SMS?',
                sms_forward_queued: 'SMS #{0} queued; delivery not yet confirmed.',
                sms_forward_deferred: 'SMS #{0} scheduled for retry; delivery not yet confirmed.',
                sms_forward_result: 'SMS #{0}: {1}',
                sms_forward_lookup_fail: 'Cannot check delivery of SMS #{0}: {1}',
                sms_forward_fail_msg: 'Forward failed: {0}',
                sms_delete_confirm: 'Delete this SMS?',
                sms_delete_success_msg: 'SMS deleted',
                sms_delete_fail_msg: 'Delete failed: {0}',
                system_status_prefix: 'System status: {0}',
                led_status_init: 'Init',
                led_status_ready: 'Ready',
                led_status_working: 'Working',
                led_status_error: 'Error',
                led_status_low_battery: 'Low battery',
                led_status_charging: 'Charging',
                led_status_off: 'Off',
                led_status_ap: 'AP mode',
                led_reason_low_battery: 'Low battery',
                led_reason_sim_init_timeout: 'SIM init timeout',
                led_reason_sms_network_timeout: 'SMS network timeout',
                led_reason_charging: 'Charging',
                led_reason_sim_not_ready: 'SIM not ready',
                led_reason_wifi_not_connected: 'WiFi not connected',
                led_reason_wifi_ap_mode: 'AP mode',
                led_reason_ready: 'Ready'
            }
        };

        let currentLang = 'zh';
        let languageInitialized = false;
        const VALID_PAGES = ['dashboard', 'config', 'sms', 'logs', 'debug'];
        const LOGS_PAGE_SIZE = 100;
        let logsOffset = 0;
        let logsHasMore = false;
        let logsEntries = [];
        let logsMatchedTotal = 0;
        let logsTotal = 0;
        let logsRequestInFlight = false;

        function t(key) {
            return (I18N[currentLang] && I18N[currentLang][key]) || key;
        }

        function tFmt(key, ...args) {
            return t(key).replace(/\{(\d+)\}/g, (match, idx) => {
                const i = parseInt(idx, 10);
                return (i >= 0 && i < args.length) ? args[i] : match;
            });
        }

        function detectBrowserLang() {
            const lang = (navigator.language || '').toLowerCase();
            return lang.startsWith('zh') ? 'zh' : 'en';
        }

        function escapeHtml(value) {
            return String(value == null ? '' : value)
                .replace(/&/g, '&amp;')
                .replace(/</g, '&lt;')
                .replace(/>/g, '&gt;')
                .replace(/"/g, '&quot;')
                .replace(/'/g, '&#39;');
        }

        function setLogsStatus(message) {
            const statusEl = document.getElementById('logsStatus');
            if (statusEl) statusEl.textContent = message || '';
        }

        function updateLogsButtons() {
            const loadMoreBtn = document.getElementById('logsLoadMoreBtn');
            const loadAllBtn = document.getElementById('logsLoadAllBtn');
            const disabled = logsRequestInFlight || !logsHasMore;
            if (loadMoreBtn) loadMoreBtn.disabled = disabled;
            if (loadAllBtn) loadAllBtn.disabled = disabled;
        }

        function renderLogs(keepScrollPosition, previousScrollHeight, previousScrollTop) {
            const container = document.getElementById('logsContainer');
            if (!container) return;

            let html = '';
            if (logsEntries.length > 0) {
                logsEntries.forEach(log => {
                    if (log && typeof log === 'object') {
                        const levelClass = ['log-debug', 'log-info', 'log-warn', 'log-error'][log.level] || 'log-info';
                        const levelText = ['DEBUG', 'INFO', 'WARN', 'ERROR'][log.level] || 'INFO';
                        const timestamp = new Date(log.timestamp).toLocaleTimeString();
                        const tag = escapeHtml((log.tag || 'UNKNOWN').substring(0, 20));
                        const message = escapeHtml((log.message || '').substring(0, 200));
                        html += '<div class="log-entry ' + levelClass + '">[' + timestamp + '] [' + levelText + '] ' + tag + ': ' + message + '</div>';
                    }
                });
            } else {
                html = '<div class="log-entry">' + t('logs_empty') + '</div>';
            }

            container.innerHTML = html;
            if (keepScrollPosition) {
                container.scrollTop = container.scrollHeight - previousScrollHeight + previousScrollTop;
            } else {
                container.scrollTop = container.scrollHeight;
            }

            if (logsEntries.length === 0) {
                setLogsStatus('');
            } else if (logsHasMore) {
                setLogsStatus(tFmt('logs_show_loaded', logsEntries.length, logsMatchedTotal, logsTotal));
            } else {
                setLogsStatus(tFmt('logs_all_loaded', logsEntries.length));
            }
            updateLogsButtons();
        }

        async function fetchLogsPage(offset, limit) {
            const response = await fetch('/api/logs?offset=' + encodeURIComponent(offset) + '&limit=' + encodeURIComponent(limit));
            if (!response.ok) {
                throw new Error(tFmt('http_status_error', response.status));
            }
            const data = await response.json();
            if (data && data.error) throw new Error(data.error);
            if (!data || !Array.isArray(data.logs) || typeof data.hasMore !== 'boolean' ||
                (data.hasMore && (data.logs.length === 0 || data.offset !== offset))) {
                throw new Error(t('invalid_response'));
            }
            return data;
        }

        async function loadLogsPage(options) {
            const opts = options || {};
            const reset = opts.reset !== false;
            const statusMessage = opts.statusMessage || (reset ? t('logs_loading') : t('logs_loading_more'));
            if (logsRequestInFlight) return false;

            const container = document.getElementById('logsContainer');
            const previousScrollHeight = container ? container.scrollHeight : 0;
            const previousScrollTop = container ? container.scrollTop : 0;

            logsRequestInFlight = true;
            if (reset && container && !logsEntries.length) {
                container.textContent = t('logs_loading');
            }
            setLogsStatus(statusMessage);
            updateLogsButtons();

            try {
                const data = await fetchLogsPage(reset ? 0 : logsOffset, LOGS_PAGE_SIZE);
                const pageLogs = data.logs;
                if (reset) {
                    logsEntries = pageLogs;
                } else if (pageLogs.length > 0) {
                    logsEntries = pageLogs.concat(logsEntries);
                }

                logsMatchedTotal = data.matchedTotal || pageLogs.length || 0;
                logsTotal = data.total || logsMatchedTotal;
                logsOffset = (typeof data.offset === 'number' ? data.offset : (reset ? 0 : logsOffset)) + pageLogs.length;
                logsHasMore = !!data.hasMore;
                renderLogs(!reset, previousScrollHeight, previousScrollTop);
                return true;
            } catch (err) {
                console.error('日志加载错误:', err);
                if (reset && container && !logsEntries.length) container.textContent = '';
                setLogsStatus(tFmt('logs_load_error', err.message));
                return false;
            } finally {
                logsRequestInFlight = false;
                updateLogsButtons();
            }
        }

        function renderI18n() {
            document.title = t('ui_title');
            document.querySelectorAll('[data-i18n]').forEach(el => {
                const key = el.getAttribute('data-i18n');
                if (key) el.textContent = t(key);
            });
            document.querySelectorAll('[data-i18n-placeholder]').forEach(el => {
                const key = el.getAttribute('data-i18n-placeholder');
                if (key) el.placeholder = t(key);
            });
        }

        function updateLangButtons() {
            const zhBtn = document.getElementById('lang-zh');
            const enBtn = document.getElementById('lang-en');
            if (zhBtn) zhBtn.classList.toggle('active', currentLang === 'zh');
            if (enBtn) enBtn.classList.toggle('active', currentLang === 'en');
        }

        function saveLanguage(lang) {
            const formData = new FormData();
            formData.set('lang', lang);
            return fetch('/api/config/lang', { method: 'POST', body: formData });
        }

        function setLanguage(lang, persist) {
            currentLang = lang;
            document.documentElement.lang = lang;
            renderI18n();
            updateLangButtons();
            if (persist) {
                saveLanguage(lang)
                    .catch(err => console.error('save language failed', err))
                    .finally(() => refreshCurrentPage());
            } else {
                refreshCurrentPage();
            }
        }

        function switchLang(lang) {
            if (lang === currentLang) return;
            setLanguage(lang, true);
        }

        function initLanguage(configLang) {
            if (languageInitialized) return;
            let lang = configLang;
            if (!lang || lang === 'auto') {
                lang = detectBrowserLang();
                setLanguage(lang, true);
            } else {
                setLanguage(lang, false);
            }
            languageInitialized = true;
        }

        function loadLanguageConfig() {
            fetch('/api/config')
                .then(response => response.json())
                .then(data => initLanguage(data.lang))
                .catch(() => initLanguage('auto'));
        }

        function refreshCurrentPage() {
            const pages = [
                { id: 'dashboard', fn: loadDashboard },
                { id: 'config', fn: loadConfig },
                { id: 'sms', fn: refreshSMS },
                { id: 'logs', fn: refreshLogs },
                { id: 'debug', fn: loadDebugConfig }
            ];
            pages.forEach(page => {
                const el = document.getElementById(page.id);
                if (el && !el.classList.contains('hidden')) {
                    page.fn();
                }
            });
        }

        function normalizePageId(pageId) {
            return VALID_PAGES.indexOf(pageId) >= 0 ? pageId : 'dashboard';
        }

        function getPageFromHash() {
            const pageId = (location.hash || '#dashboard').substring(1);
            return normalizePageId(pageId);
        }

        function showPage(pageId, options) {
            const opts = options || {};
            const targetPageId = normalizePageId(pageId);
            const targetHash = '#' + targetPageId;
            if (!opts.fromHash && location.hash !== targetHash) {
                location.hash = targetHash;
                return;
            }

            document.querySelectorAll('.page').forEach(p => p.classList.add('hidden'));
            document.querySelectorAll('.nav-btn').forEach(b => b.classList.remove('active'));
            document.getElementById(targetPageId).classList.remove('hidden');

            const activeBtn = document.querySelector('.nav-btn[data-page="' + targetPageId + '"]');
            if (activeBtn) {
                activeBtn.classList.add('active');
            }
            
            if (targetPageId === 'dashboard') loadDashboard();
            if (targetPageId === 'config') loadConfig();
            if (targetPageId === 'sms') refreshSMS();
            if (targetPageId === 'logs') refreshLogs();
            if (targetPageId === 'debug') loadDebugConfig();
        }
        
        function loadDebugConfig() {
            fetch('/api/config')
                .then(response => response.json())
                .then(data => {
                    if (data.debug) {
                        document.getElementById('atCommandEcho').checked = data.debug.atCommandEcho || false;
                    }
                })
                .catch(err => console.error('加载调试配置失败:', err));
        }

        function normalizeStatusText(value) {
            if (!value) return t('value_unknown');
            return String(value).replace(/_/g, ' ').trim();
        }

        function mapLedStatus(value) {
            if (!value) return t('value_unknown');
            const key = 'led_status_' + String(value).toLowerCase();
            const translated = t(key);
            return translated === key ? normalizeStatusText(value) : translated;
        }

        function mapLedReason(value) {
            if (!value) return t('value_unknown');
            const key = 'led_reason_' + String(value).toLowerCase();
            const translated = t(key);
            return translated === key ? normalizeStatusText(value) : translated;
        }

        function mapTimeSource(value) {
            if (!value) return t('value_unknown');
            const key = 'time_sync_source_' + String(value).toLowerCase();
            const translated = t(key);
            return translated === key ? normalizeStatusText(value) : translated;
        }

        function mapSmsStatus(value) {
            if (!value) return t('sms_status_unknown');
            const key = 'sms_status_' + String(value).toLowerCase();
            const translated = t(key);
            return translated === key ? normalizeStatusText(value) : translated;
        }

        function smsStatusColor(value) {
            switch (String(value || '')) {
                case 'forward_success':
                case 'manual_forward_success':
                    return '#28a745';
                case 'received':
                case 'filtered':
                    return '#6c757d';
                case 'retry_scheduled':
                case 'retrying':
                case 'pending_forward':
                    return '#fd7e14';
                case 'invalid':
                case 'forward_failed':
                case 'retry_exhausted':
                    return '#dc3545';
                default:
                    return '#6c757d';
            }
        }

        function formatTimestampValue(value) {
            const num = parseInt(value, 10);
            if (!Number.isFinite(num) || num <= 0) return '--';
            if (num >= 1609459200000) {
                return new Date(num).toLocaleString();
            }
            return Math.floor(num / 1000) + 's';
        }

        function pad2(value) {
            return String(value).padStart(2, '0');
        }

        function formatDurationSeconds(value) {
            const totalSeconds = Math.floor(Number(value) || 0);
            if (!Number.isFinite(totalSeconds) || totalSeconds <= 0) return '--';

            const days = Math.floor(totalSeconds / 86400);
            const hours = Math.floor((totalSeconds % 86400) / 3600);
            const minutes = Math.floor((totalSeconds % 3600) / 60);
            const seconds = totalSeconds % 60;
            const joiner = currentLang === 'en' ? ' ' : '';

            if (days > 0) {
                return days + t('duration_day') + joiner + pad2(hours) + t('duration_hour');
            }
            if (hours > 0) {
                return hours + t('duration_hour') + joiner + pad2(minutes) + t('duration_minute');
            }
            if (minutes > 0) {
                return minutes + t('duration_minute') + joiner + pad2(seconds) + t('duration_second');
            }
            return seconds + t('duration_second');
        }

        function minutesToTime(value) {
            let minutes = parseInt(value, 10);
            if (!Number.isFinite(minutes) || minutes < 0 || minutes > 1439) minutes = 0;
            return pad2(Math.floor(minutes / 60)) + ':' + pad2(minutes % 60);
        }

        function formatTimezoneOffset(offsetMinutes) {
            const offset = parseInt(offsetMinutes, 10) || 0;
            const sign = offset >= 0 ? '+' : '-';
            const absOffset = Math.abs(offset);
            return 'UTC' + sign + pad2(Math.floor(absOffset / 60)) + ':' + pad2(absOffset % 60);
        }

        function formatDeviceTime(epochMs, offsetMinutes) {
            const num = parseInt(epochMs, 10);
            const offset = parseInt(offsetMinutes, 10) || 0;
            if (!Number.isFinite(num) || num <= 0) return '--';
            const date = new Date(num + offset * 60000);
            return date.getUTCFullYear() + '-' + pad2(date.getUTCMonth() + 1) + '-' + pad2(date.getUTCDate()) + ' ' +
                pad2(date.getUTCHours()) + ':' + pad2(date.getUTCMinutes()) + ':' + pad2(date.getUTCSeconds()) +
                ' ' + formatTimezoneOffset(offset);
        }

        function setDeviceTimeDisplay(epochMs, offsetMinutes) {
            const localTimeEl = document.getElementById('localTimeText');
            const zoneEl = document.getElementById('timeZone');
            const num = parseInt(epochMs, 10);
            const offset = parseInt(offsetMinutes, 10) || 0;
            zoneEl.textContent = formatTimezoneOffset(offset);
            if (!Number.isFinite(num) || num <= 0) {
                localTimeEl.textContent = '--';
                return;
            }
            const date = new Date(num + offset * 60000);
            localTimeEl.textContent = date.getUTCFullYear() + '-' + pad2(date.getUTCMonth() + 1) + '-' + pad2(date.getUTCDate()) + ' ' +
                pad2(date.getUTCHours()) + ':' + pad2(date.getUTCMinutes()) + ':' + pad2(date.getUTCSeconds());
        }

        function mapLedQuietState(enabled, active) {
            if (!enabled) return t('status_no');
            return active ? t('status_active') : t('status_enabled');
        }

        function loadDashboard() {
            // 加载系统状态
            fetch('/api/status')
                .then(response => response.json())
                .then(data => {
                    const batteryDisplay = (data.batteryDisplay !== undefined) ? data.batteryDisplay : data.battery;
                    const batteryAvailable = data.batteryAvailable !== false;
                    document.getElementById('batteryLevel').textContent = batteryAvailable ? (batteryDisplay || 0) + '%' : '--';
                    document.getElementById('batteryVoltage').textContent = batteryAvailable ? (data.voltage || 0) + 'V' : '--';
                    document.getElementById('chargingStatus').textContent = batteryAvailable
                        ? (data.isCharging ? t('status_charging') : t('status_not_charging'))
                        : t('value_unknown');
                    document.getElementById('signalStrength').textContent = (data.signal || 0) + 'dBm';
                    const networkType = data.networkType && data.networkType !== 'Unknown' ? data.networkType : t('value_unknown');
                    document.getElementById('networkType').textContent = networkType;
                    document.getElementById('simStatusText').textContent = (data.simStatus === 'Ready') ? t('status_ready') : t('status_not_ready');
                    document.getElementById('roamingStatus').textContent = data.isRoaming ? t('status_roaming') : t('status_local');
                    document.getElementById('csRegStatus').textContent = data.csRegistered ? t('status_yes') : t('status_no');
                    document.getElementById('epsRegStatus').textContent = data.epsRegistered ? t('status_yes') : t('status_no');
                    document.getElementById('freeMemory').textContent = (data.memory || 0) + 'KB';
                    document.getElementById('uptime').textContent = formatDurationSeconds((data.timestamp || 0) / 1000);
                    const smsAvailable = (data.smsAvailable !== undefined)
                        ? data.smsAvailable
                        : (data.network === 'Connected');
                    document.getElementById('smsStatus').textContent = data.smsReceptionConfirmed === false && data.network === 'Connected'
                        ? t('sms_indications_unconfirmed') : t(smsAvailable ? 'status_available' : 'status_unavailable');

                    // Report the firmware's effective policy and cached observations separately.
                    const stateText = (value, yes, no) => t(value === true ? yes : value === false ? no : 'value_unknown');
                    document.getElementById('dataPolicyState').textContent = stateText(data.dataActivationAllowed, 'status_yes', 'status_no');
                    document.getElementById('dataAttachment').textContent = stateText(data.dataAttachmentKnown ? data.dataAttached : null, 'status_yes', 'status_no');
                    document.getElementById('dataStatus').textContent = stateText(data.dataContextActive, 'data_context_active', 'data_context_inactive');

                    const wifiConnected = data.wifiConnected || false;
                    document.getElementById('wifiStatus').textContent = wifiConnected ? t('status_connected') : t('status_disconnected');
                    document.getElementById('wifiIp').textContent = data.wifiIp || '--';
                    const rssi = (data.wifiRssi !== undefined) ? data.wifiRssi : null;
                    document.getElementById('wifiRssi').textContent = (rssi === null ? '--' : (rssi + ' dBm'));
                    let currentOp = data.operator || t('value_unknown');
                    if (currentOp === 'Unknown') currentOp = t('value_unknown');
                    let homeOp = data.homeOperator || '';
                    if (homeOp === 'Unknown') homeOp = t('value_unknown');
                    document.getElementById('networkOperator').textContent = currentOp;
                    const homeDisplay = homeOp || currentOp || t('value_unknown');
                    document.getElementById('homeOperator').textContent = homeDisplay;
                    document.getElementById('ledStatus').textContent = mapLedStatus(data.ledStatus);
                    document.getElementById('ledReason').textContent = mapLedReason(data.ledReason);
                    document.getElementById('ledQuietActive').textContent = mapLedQuietState(data.ledQuietHoursEnabled, data.ledQuietActive);
                })
                .catch(err => console.error('加载状态失败:', err));
            
            // 加载系统信息
            fetch('/api/system/info')
                .then(response => response.json())
                .then(data => {
                    document.getElementById('totalMemory').textContent = (data.totalMemory || 0) + 'KB';
                    document.getElementById('cpuFreq').textContent = (data.cpuFreq || 0) + 'MHz';
                    document.getElementById('flashSize').textContent = (data.flashSize || 0) + 'MB';

                })
                .catch(err => console.error('加载系统信息失败:', err));
                
            // 加载统计信息
            fetch('/api/statistics')
                .then(response => response.json())
                .then(data => {
                    document.getElementById('smsReceived').textContent = data.totalSMSReceived ?? t('value_unknown');
                    document.getElementById('smsForwarded').textContent = data.totalSMSForwarded ?? t('value_unknown');
                })
                .catch(err => console.error('加载统计失败:', err));

            // 加载时间状态
            fetch('/api/system/time')
                .then(response => response.json())
                .then(data => {
                    const epochMs = data.epochMs || 0;
                    if (data.synced && epochMs > 0) {
                        setDeviceTimeDisplay(epochMs, data.timezoneOffsetMinutes || 0);
                    } else {
                        setDeviceTimeDisplay(0, 0);
                    }
                    document.getElementById('timeSource').textContent = mapTimeSource(data.source);
                })
                .catch(err => console.error('加载时间失败:', err));
        }

        function configureSecretInputs(data) {
            const fields = [
                ['wifi-password', data.wifi, 'hasPassword'],
                ['bark-key', data.bark, 'hasKey'], ['bark-url', data.bark, 'hasUrl'],
                ['serverchan-key', data.serverChan, 'hasKey'], ['serverchan-url', data.serverChan, 'hasUrl'],
                ['telegram-token', data.telegram, 'hasToken'], ['telegram-chatid', data.telegram, 'hasChatId'],
                ['telegram-url', data.telegram, 'hasUrl'], ['dingtalk-webhook', data.dingtalk, 'hasWebhook'],
                ['feishu-webhook', data.feishu, 'hasWebhook'], ['custom-url', data.custom, 'hasUrl'],
                ['custom-key', data.custom, 'hasKey'], ['apn-user', data.network, 'hasApnUser'],
                ['apn-pass', data.network, 'hasApnPass']
            ];
            fields.forEach(([id, section, flag]) => {
                if (!section) return;
                const input = document.getElementById(id);
                input.value = '';
                input.type = 'password';
                input.autocomplete = 'new-password';
                input.disabled = true;
                input.removeAttribute('data-i18n-placeholder');
                input.placeholder = t(section[flag] ? 'secret_set' : 'secret_unset');
                let action = document.getElementById(id + '-action');
                if (!action) {
                    action = document.createElement('select');
                    action.id = id + '-action';
                    action.name = input.name + 'Action';
                    action.setAttribute('aria-label', input.name);
                    ['keep', 'replace', 'clear'].forEach(value => action.add(new Option(t('secret_' + value), value)));
                    input.after(action);
                }
                Array.from(action.options).forEach(option => { option.textContent = t('secret_' + option.value); });
                action.value = 'keep';
                action.onchange = () => {
                    input.value = '';
                    input.disabled = action.value !== 'replace';
                    if (!input.disabled) input.focus();
                };
            });
        }

        function loadConfig() {
            fetch('/api/config')
                .then(response => response.json())
                .then(data => {
                    // WiFi配置
                    if (data.wifi) {
                        document.getElementById('wifi-ssid').value = data.wifi.ssid || '';
                        document.getElementById('wifi-password').value = data.wifi.password || '';
                        const dns1 = data.wifi.dns1Current || '';
                        const dns2 = data.wifi.dns2Current || '';
                        const dnsDisplay = dns2 ? (dns1 + ', ' + dns2) : dns1;
                        document.getElementById('wifi-dns-current').value = dnsDisplay || '--';
                        document.getElementById('wifi-use-custom-dns').checked = data.wifi.useCustomDns || false;
                        document.getElementById('wifi-force-static-dns').checked = data.wifi.forceStaticDns || false;
                        document.getElementById('wifi-static-ip').value = data.wifi.staticIp || '';
                        document.getElementById('wifi-static-gateway').value = data.wifi.staticGateway || '';
                        document.getElementById('wifi-static-subnet').value = data.wifi.staticSubnet || '';
                        document.getElementById('wifi-dns1').value = data.wifi.dns1 || '';
                        document.getElementById('wifi-dns2').value = data.wifi.dns2 || '';
                    }
                    
                    // Bark配置
                    if (data.bark) {
                        document.getElementById('bark-enabled').checked = data.bark.enabled || false;
                        document.getElementById('bark-key').value = data.bark.key || '';
                        document.getElementById('bark-url').value = data.bark.url || 'https://api.day.app';
                    }
                    
                    // Server酱配置
                    if (data.serverChan) {
                        document.getElementById('serverchan-enabled').checked = data.serverChan.enabled || false;
                        document.getElementById('serverchan-key').value = data.serverChan.key || '';
                        document.getElementById('serverchan-url').value = data.serverChan.url || 'https://sctapi.ftqq.com';
                    }
                    
                    // Telegram配置
                    if (data.telegram) {
                        document.getElementById('telegram-enabled').checked = data.telegram.enabled || false;
                        document.getElementById('telegram-token').value = data.telegram.token || '';
                        document.getElementById('telegram-chatid').value = data.telegram.chatId || '';
                        document.getElementById('telegram-url').value = data.telegram.url || 'https://api.telegram.org';
                    }
                    
                    // 钉钉配置
                    if (data.dingtalk) {
                        document.getElementById('dingtalk-enabled').checked = data.dingtalk.enabled || false;
                        document.getElementById('dingtalk-webhook').value = data.dingtalk.webhook || '';
                    }
                    
                    // 飞书配置
                    if (data.feishu) {
                        document.getElementById('feishu-enabled').checked = data.feishu.enabled || false;
                        document.getElementById('feishu-webhook').value = data.feishu.webhook || '';
                    }
                    
                    // 自定义配置
                    if (data.custom) {
                        document.getElementById('custom-enabled').checked = data.custom.enabled || false;
                        document.getElementById('custom-url').value = data.custom.url || '';
                        document.getElementById('custom-key').value = data.custom.key || '';
                    }
                    

                    
                    // 定时报告配置
                    if (data.reporting) {
                        document.getElementById('daily-report-enabled').checked = data.reporting.dailyReportEnabled || false;
                        document.getElementById('weekly-report-enabled').checked = data.reporting.weeklyReportEnabled || false;
                        document.getElementById('report-hour').value = data.reporting.reportHour ?? 9;
                    }
                    if (data.time) {
                        document.getElementById('timezone-offset').value = (data.time.timezoneOffsetMinutes !== undefined) ? data.time.timezoneOffsetMinutes : 480;
                    }
                    if (data.sleep) {
                        document.getElementById('sleep-enabled').checked = data.sleep.enabled || false;
                        document.getElementById('sleep-timeout').value = data.sleep.timeout || 1800;
                        document.getElementById('sleep-mode').value = data.sleep.mode ?? 1;
                    }
                    if (data.watchdog) {
                        document.getElementById('wdt-timeout').value = data.watchdog.timeout || 60;
                    }
                    if (data.webAuth) {
                        document.getElementById('web-auth-enabled').checked = data.webAuth.enabled || false;
                        document.getElementById('web-auth-username').value = data.webAuth.username || '';
                        document.getElementById('web-auth-password').value = '';
                    }
                    
                    // 电池配置
                    if (data.battery) {
                        document.getElementById('battery-low-threshold').value = data.battery.lowThreshold || 15;
                        document.getElementById('battery-critical-threshold').value = data.battery.criticalThreshold || 5;
                        document.getElementById('battery-alert-enabled').checked = data.battery.alertEnabled || false;
                        document.getElementById('low-battery-alert-enabled').checked = data.battery.lowBatteryAlertEnabled || false;
                        document.getElementById('charging-alert-enabled').checked = data.battery.chargingAlertEnabled || false;
                        document.getElementById('full-charge-alert-enabled').checked = data.battery.fullChargeAlertEnabled || false;
                    }
                    if (data.led) {
                        document.getElementById('led-enabled').checked = data.led.enabled !== false;
                        document.getElementById('led-brightness').value = data.led.brightness || 30;
                        document.getElementById('led-quiet-enabled').checked = data.led.quietHoursEnabled || false;
                        document.getElementById('led-quiet-start').value = minutesToTime(data.led.quietStartMinutes !== undefined ? data.led.quietStartMinutes : 1320);
                        document.getElementById('led-quiet-end').value = minutesToTime(data.led.quietEndMinutes !== undefined ? data.led.quietEndMinutes : 420);
                    }
                    
                    // 短信过滤配置
                    if (data.smsFilter) {
                        document.getElementById('whitelist-enabled').checked = data.smsFilter.whitelistEnabled || false;
                        document.getElementById('keyword-filter-enabled').checked = data.smsFilter.keywordFilterEnabled || false;
                        document.getElementById('whitelist').value = data.smsFilter.whitelist || '';
                        document.getElementById('blocked-keywords').value = data.smsFilter.blockedKeywords || '';
                    }
                    
                    // 网络配置
                    if (data.network) {
                        document.getElementById('roaming-alert-enabled').checked = data.network.roamingAlertEnabled || false;
                        document.getElementById('auto-disable-data-roaming').checked = data.network.autoDisableDataRoaming || false;
                        document.getElementById('allow-sms-data-roaming').checked = data.network.allowSmsDataRoaming || false;
                        document.getElementById('signal-check-interval').value = data.network.signalCheckInterval || 30;
                        document.getElementById('operator-mode').value = data.network.operatorMode || 0;
                        document.getElementById('radio-mode').value = data.network.radioMode || 38;
                        document.getElementById('data-policy').value = data.network.dataPolicy ?? 0;
                        document.getElementById('apn').value = data.network.apn || '';
                        document.getElementById('apn-user').value = data.network.apnUser || '';
                        document.getElementById('apn-pass').value = data.network.apnPass || '';
                    }
                    document.getElementById('private-ca-host').value = data.tls?.privateCaHost || '';
                    document.getElementById('tls-handshake-timeout').value = data.tls?.handshakeTimeoutSeconds ?? 5;
                    configureSecretInputs(data);
                })
                .catch(err => console.error('加载配置失败:', err));
        }



        function saveNotificationConfig() {
            const form = document.getElementById('notificationForm');
            const formData = new FormData(form);
            form.querySelectorAll('input[type="checkbox"][name]').forEach(input => formData.set(input.name, String(input.checked)));
            fetch('/api/config/notification', {
                method: 'POST',
                body: formData
            })
            .then(response => response.json())
            .then(data => {
                const reason = data.field ? tFmt('invalid_config_field', data.field) : data.error;
                alert(data.success ? t('notify_save_success') : tFmt('save_fail_detail', reason || t('save_fail')));
            })
            .catch(err => alert(tFmt('save_fail_detail', err)));
        }
        
        async function testAllNotifications() {
            const buttons = document.querySelectorAll('[onclick="testAllNotifications()"], [onclick="testNotification()"]');
            if (Array.from(buttons).some(button => button.disabled)) return;
            if (!confirm(t('notify_test_confirm'))) return;
            buttons.forEach(button => { button.disabled = true; });
            try {
                const submitted = await fetch('/api/test/notification', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/json' },
                    body: JSON.stringify({ message: tFmt('notify_test_message', new Date().toLocaleString()) })
                });
                const job = await submitted.json();
                if (!submitted.ok) throw new Error(job.error || submitted.status);
                while (true) {
                    await new Promise(resolve => setTimeout(resolve, 500));
                    const response = await fetch('/api/test/notification?id=' + encodeURIComponent(job.id));
                    const data = await response.json();
                    if (!response.ok) throw new Error(data.error || response.status);
                    if (!data.complete) continue;
                    let result = t('notify_test_result');
                    Object.keys(data.results || {}).forEach(channel => {
                        result += channel + ': ' + (data.results[channel] ? t('result_success') : t('result_fail')) + '\n';
                    });
                    alert(result);
                    return;
                }
            } catch (error) {
                alert(tFmt('notify_test_fail', error));
            } finally {
                buttons.forEach(button => { button.disabled = false; });
            }
        }
        
        function saveBatteryConfig() {
            const formData = new FormData(document.getElementById('batteryForm'));
            fetch('/api/config/battery', {
                method: 'POST',
                body: formData
            })
            .then(response => response.json())
            .then(data => alert(data.success ? t('battery_save_success') : t('save_fail')))
            .catch(err => alert(tFmt('save_fail_detail', err)));
        }

        function saveLEDConfig() {
            const formData = new FormData(document.getElementById('ledForm'));
            fetch('/api/config/led', {
                method: 'POST',
                body: formData
            })
            .then(response => response.json())
            .then(data => alert(data.success ? t('led_save_success') : t('save_fail')))
            .catch(err => alert(tFmt('save_fail_detail', err)));
        }
        
        function saveNetworkConfig() {
            const formData = new FormData(document.getElementById('networkForm'));
            fetch('/api/config/network', {
                method: 'POST',
                body: formData
            })
            .then(response => response.json())
            .then(data => alert(data.success ? t('network_save_success') + (data.restartRequired ? '\n' + t('network_restart_required') : '') : t('save_fail')))
            .catch(err => alert(tFmt('save_fail_detail', err)));
        }
        
        function saveSMSFilterConfig() {
            const formData = new FormData(document.getElementById('smsFilterForm'));
            fetch('/api/config/smsfilter', {
                method: 'POST',
                body: formData
            })
            .then(response => response.json())
            .then(data => alert(data.success ? t('smsfilter_save_success') : t('save_fail')))
            .catch(err => alert(tFmt('save_fail_detail', err)));
        }
        
        function saveWiFiConfig() {
            const formData = new FormData(document.getElementById('wifiForm'));
            formData.set('useCustomDns', document.getElementById('wifi-use-custom-dns').checked ? 'true' : 'false');
            formData.set('forceStaticDns', document.getElementById('wifi-force-static-dns').checked ? 'true' : 'false');
            fetch('/api/config/wifi', {
                method: 'POST',
                body: formData
            })
            .then(response => response.json())
            .then(data => {
                if (data.success) {
                    alert(t('wifi_save_success'));
                    setTimeout(() => location.reload(), 2000);
                } else {
                    alert(tFmt('wifi_save_fail', data.error || ''));
                }
            })
            .catch(err => alert(tFmt('save_fail_detail', err)));
        }
        
        function saveSystemConfig() {
            const formData = new FormData(document.getElementById('systemForm'));
            fetch('/api/config/system', {
                method: 'POST',
                body: formData
            })
            .then(response => response.json())
            .then(data => alert(data.success ? t('system_save_success') : tFmt('save_fail_detail', data.error || t('save_fail'))))
            .catch(err => alert(tFmt('save_fail_detail', err)));
        }

        function refreshLogs() {
            return loadLogsPage({ reset: true, statusMessage: t('logs_loading') });
        }

        function loadMoreLogs() {
            return loadLogsPage({ reset: false, statusMessage: t('logs_loading_more') });
        }

        async function loadAllLogs() {
            if (logsRequestInFlight) return;
            if (logsEntries.length === 0) {
                if (!await loadLogsPage({ reset: true, statusMessage: t('logs_loading_all') })) return;
            }
            while (logsHasMore) {
                if (!await loadLogsPage({ reset: false, statusMessage: t('logs_loading_all') })) return;
            }
        }

        function clearLogs() {
            if (confirm(t('logs_clear_confirm'))) {
                fetch('/api/logs', { method: 'DELETE' })
                    .then(() => {
                        refreshLogs();
                        alert(t('logs_cleared'));
                    })
                    .catch(err => alert(tFmt('logs_clear_fail', err)));
            }
        }

        function restartSystem() {
            if (confirm(t('restart_confirm'))) {
                fetch('/api/debug/restart', { method: 'POST' })
                    .then(() => alert(t('restart_in_progress')))
                    .catch(err => alert(tFmt('restart_fail', err)));
            }
        }

        function testNotification() {
            return testAllNotifications();
        }

        function checkSystem() {
            fetch('/api/debug/system')
                .then(response => response.json())
                .then(data => alert(tFmt('system_status_prefix', data.status)))
                .catch(err => alert(tFmt('notify_test_fail', err)));
        }

        async function fetchDebugJson(url, options) {
            const response = await fetch(url, options);
            const data = await response.json();
            if (!response.ok || (data && data.error)) {
                throw new Error((data && data.error) || tFmt('http_status_error', response.status));
            }
            if (!data || typeof data !== 'object') throw new Error(t('invalid_response'));
            return data;
        }

        function showSdCheck(key, detail = '') {
            const status = document.getElementById('sdCheckStatus');
            status.dataset.i18n = key;
            status.textContent = t(key);
            document.getElementById('sdCheckDetail').textContent = detail ? ' ' + detail : '';
        }

        async function checkSdCard() {
            const button = document.getElementById('sdCheckBtn');
            if (button.disabled) return;
            button.disabled = true;
            showSdCheck('sd_check_running');
            const controller = new AbortController();
            const signal = controller.signal;
            const timeout = setTimeout(() => controller.abort(), 30000);
            try {
                const job = await fetchDebugJson('/api/debug/sd', { method: 'POST', signal });
                if (!Number.isSafeInteger(job.id) || job.id <= 0 || job.complete !== false) throw new Error(t('invalid_response'));
                let result;
                do {
                    await new Promise(resolve => setTimeout(resolve, 500));
                    result = await fetchDebugJson('/api/debug/sd?id=' + job.id, { signal });
                    if (result.id !== job.id || typeof result.complete !== 'boolean') throw new Error(t('invalid_response'));
                } while (!result.complete);

                if (result.status === 'ok') {
                    const bytes = result.capacityBytes;
                    if (!Number.isSafeInteger(bytes) || bytes < 0) throw new Error(t('invalid_response'));
                    if (bytes === 0) showSdCheck('sd_check_no_size');
                    else if (bytes >= 2 ** 30) showSdCheck('sd_check_ok', (bytes / 2 ** 30).toFixed(2) + ' GiB');
                    else showSdCheck('sd_check_ok', (bytes / 2 ** 20).toFixed(2) + ' MiB');
                } else if (result.status === 'mount_failed' || result.status === 'unmount_failed') {
                    let key = 'sd_check_' + result.status;
                    if (result.status === 'mount_failed') {
                        if (result.stage === 'card_init') key = 'sd_check_card_init';
                        if (result.stage === 'fat_mount') key = result.driverError === 'FR_NO_FILESYSTEM' ? 'sd_check_no_filesystem' : 'sd_check_fat_mount';
                        if (['host_init', 'slot_init', 'fat_setup'].includes(result.stage)) key = 'sd_check_setup';
                    }
                    let detail = [result.stage, result.driverError].filter(Boolean).join(': ');
                    if (Number.isInteger(result.fatResult)) detail += ' (' + result.fatResult + ')';
                    showSdCheck(key, detail);
                } else throw new Error(t('invalid_response'));
            } catch (err) {
                if (signal.aborted) showSdCheck('sd_check_timeout');
                else showSdCheck('sd_check_request_failed', err.message);
            } finally {
                clearTimeout(timeout);
                button.disabled = false;
            }
        }

        async function syncTimeNow() {
            const button = document.getElementById('timeSyncBtn');
            if (button.disabled) return;
            button.disabled = true;
            try {
                const job = await fetchDebugJson('/api/debug/time?async=1', { method: 'POST' });
                if (job.complete !== false || !Number.isSafeInteger(job.id) || job.id <= 0) throw new Error(t('invalid_response'));
                let result;
                do {
                    await new Promise(resolve => setTimeout(resolve, 500));
                    result = await fetchDebugJson('/api/debug/time?id=' + job.id);
                    if (result.id !== job.id || typeof result.complete !== 'boolean') throw new Error(t('invalid_response'));
                } while (!result.complete);
                if (result.success === false) {
                    alert(t('time_sync_fail'));
                    return;
                }
                if (result.success !== true || (result.source !== 'ntp' && result.source !== 'modem')) throw new Error(t('invalid_response'));
                alert(tFmt('time_sync_ok', t('time_sync_source_' + result.source)));
            } catch (err) {
                alert(tFmt('time_sync_fail_detail', err.message));
            } finally {
                button.disabled = false;
            }
        }
        
        function toggleATEcho() {
            const enabled = document.getElementById('atCommandEcho').checked;
            fetch('/api/debug/echo', {
                method: 'POST',
                headers: { 'Content-Type': 'application/json' },
                body: JSON.stringify({ enabled: enabled })
            })
            .then(response => response.json())
            .then(data => {
                if (data.success) {
                    alert(enabled ? t('at_echo_on') : t('at_echo_off'));
                } else {
                    alert(t('at_echo_fail'));
                }
            })
            .catch(err => alert(tFmt('save_fail_detail', err)));
        }

        function sendATCommand() {
            const command = document.getElementById('atCommand').value;
            const safeCommand = escapeHtml(command);
            return fetchDebugJson('/api/debug/at', {
                method: 'POST',
                headers: { 'Content-Type': 'application/json' },
                body: JSON.stringify({ command: command })
            })
            .then(data => {
                if (data.success === false) throw new Error(t('invalid_response'));
                if (data.queued === true) {
                    if (data.success !== true || !Number.isSafeInteger(data.jobId) || data.jobId <= 0) throw new Error(t('invalid_response'));
                    document.getElementById('atResponse').innerHTML =
                        '<div class="log-entry">' + t('at_command_label') + safeCommand + '</div>' +
                        '<div class="log-entry log-info">' + t('at_queued_label') + '</div>';
                    pollATCommandStatus(data.jobId, command, 0);
                    return;
                }
                if (typeof data.response !== 'string') throw new Error(t('invalid_response'));
                const resp = data.response;
                const showResp = escapeHtml((resp === '') ? t('value_empty') : resp);
                document.getElementById('atResponse').innerHTML = 
                    '<div class="log-entry">' + t('at_command_label') + safeCommand + '</div>' +
                    '<div class="log-entry log-info">' + t('at_response_label') + showResp + '</div>';
            })
            .catch(err => {
                document.getElementById('atResponse').innerHTML = 
                    '<div class="log-entry log-error">' + t('at_error_label') + escapeHtml(err) + '</div>';
            });
        }

        function pollATCommandStatus(jobId, command, attempt) {
            const safeCommand = escapeHtml(command);
            return fetchDebugJson('/api/debug/at/status?id=' + encodeURIComponent(jobId))
                .then(data => {
                    if (data.success !== true || data.jobId !== jobId || typeof data.complete !== 'boolean') {
                        throw new Error(t('invalid_response'));
                    }
                    if (!data.complete) {
                        if (attempt < 90) {
                            setTimeout(() => pollATCommandStatus(jobId, command, attempt + 1), 500);
                        } else {
                            throw new Error('timeout');
                        }
                        return;
                    }
                    if (typeof data.response !== 'string') throw new Error(t('invalid_response'));
                    const resp = data.response;
                    const showResp = escapeHtml((resp === '') ? t('value_empty') : resp);
                    document.getElementById('atResponse').innerHTML =
                        '<div class="log-entry">' + t('at_command_label') + safeCommand + '</div>' +
                        '<div class="log-entry log-info">' + t('at_response_label') + showResp + '</div>';
                })
                .catch(err => {
                    document.getElementById('atResponse').innerHTML =
                        '<div class="log-entry log-error">' + t('at_error_label') + escapeHtml(err) + '</div>';
                });
        }
        

        
        function diagnoseWiFi() {
            fetch('/api/debug/wifi', { method: 'POST' })
                .then(response => response.json())
                .then(() => {
                    alert(t('wifi_diag_done'));
                })
                .catch(err => alert(tFmt('wifi_diag_fail', err)));
        }

        function diagnoseNetwork() {
            const formData = new FormData(document.getElementById('netDiagForm'));
            fetch('/api/debug/network', { method: 'POST', body: formData })
                .then(response => response.json())
                .then(() => {
                    alert(t('net_diag_done'));
                })
                .catch(err => alert(tFmt('net_diag_fail', err)));
        }
        
        function testLEDHardware() {
            fetch('/api/debug/led', {
                method: 'POST',
                headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
                body: 'test=hardware'
            })
            .then(response => response.json())
            .then(data => alert(data.message || t('led_test_done')))
            .catch(err => alert(tFmt('test_fail', err)));
        }
        
        function testLEDStates() {
            fetch('/api/debug/led', {
                method: 'POST',
                headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
                body: 'test=states'
            })
            .then(response => response.json())
            .then(data => alert(data.message || t('led_state_test_done')))
            .catch(err => alert(tFmt('test_fail', err)));
        }
        
        function refreshSMS() {
            fetch('/api/sms')
                .then(response => response.json())
                .then(data => {
                    let html = '<div style="margin-bottom: 15px; padding: 10px; background: #f8f9fa; border-radius: 5px;">';
                    html += '<strong>' + t('sms_stats_label') + '</strong> ';
                    const count = key => data.stats.ready !== false && Number.isFinite(data.stats[key]) ? data.stats[key] : t('value_unknown');
                    html += t('sms_stats_received') + ': ' + count('received') + ' | ';
                    html += t('sms_stats_forwarded') + ': ' + count('forwarded') + ' | ';
                    html += t('sms_stats_filtered') + ': ' + count('filtered') + ' | ';
                    html += t('sms_stats_stored') + ': ' + (data.stats.stored || 0);
                    html += '</div>';
                    
                    if (data.messages && data.messages.length > 0) {
                        html += '<div style="max-height: 400px; overflow-y: auto;">';
                        data.messages.forEach(msg => {
                            const statusColor = smsStatusColor(msg.status);
                            const statusText = escapeHtml(mapSmsStatus(msg.status));
                            const time = escapeHtml(formatTimestampValue(msg.timestamp));
                            const retryCount = (msg.retryCount !== undefined) ? msg.retryCount : 0;
                            const lastAttempt = escapeHtml(msg.lastAttemptAt ? formatTimestampValue(msg.lastAttemptAt) : '--');
                            const lastError = escapeHtml(msg.lastError || '--');
                            const sender = escapeHtml(msg.sender);
                            const content = escapeHtml(msg.content);
                            const canManualForward = (msg.canManualForward !== undefined) ? msg.canManualForward : !msg.forwarded;
                            
                            html += '<div style="border: 1px solid #ddd; margin: 10px 0; padding: 15px; border-radius: 5px; background: white;">';
                            html += '<div style="display: flex; justify-content: space-between; align-items: center; margin-bottom: 10px;">';
                            html += '<strong>' + t('sms_sender_label') + ': ' + sender + '</strong>';
                            html += '<div>';
                            html += '<span style="color: ' + statusColor + '; font-weight: bold; margin-right: 10px;">' + statusText + '</span>';
                            if (canManualForward) {
                                html += '<button class="btn" style="padding: 5px 10px; font-size: 12px;" onclick="forwardSMS(' + msg.id + ')">' + t('sms_forward_btn') + '</button>';
                            }
                            html += '<button class="btn btn-danger" style="padding: 5px 10px; font-size: 12px; margin-left: 5px;" onclick="deleteSMS(' + msg.id + ')">' + t('sms_delete_btn') + '</button>';
                            html += '</div>';
                            html += '</div>';
                            html += '<div style="margin-bottom: 10px;">' + content + '</div>';
                            html += '<div style="font-size: 12px; color: #666;">' + t('sms_time_label') + ': ' + time + ' | ' + t('sms_id_label') + ': ' + msg.id + ' | ' + t('sms_retry_count_label') + ': ' + retryCount + '</div>';
                            html += '<div style="font-size: 12px; color: #666; margin-top: 4px;">' + t('sms_last_attempt_label') + ': ' + lastAttempt + ' | ' + t('sms_last_error_label') + ': ' + lastError + '</div>';
                            html += '</div>';
                        });
                        html += '</div>';
                    } else {
                        html += '<div style="text-align: center; padding: 20px; color: #666;">' + t('sms_no_records') + '</div>';
                    }
                    
                    document.getElementById('smsContainer').innerHTML = html;
                })
                .catch(err => {
                    document.getElementById('smsContainer').innerHTML = '<div style="color: #dc3545; text-align: center; padding: 20px;">' + escapeHtml(tFmt('sms_load_fail', err)) + '</div>';
                });
        }
        
        function clearAllSMS() {
            if (confirm(t('sms_clear_confirm'))) {
                fetch('/api/sms', { method: 'DELETE' })
                    .then(response => response.json())
                    .then(data => {
                        if (data.success) {
                            alert(t('sms_clear_success'));
                            refreshSMS();
                        } else {
                            alert(t('sms_clear_fail'));
                        }
                    })
                    .catch(() => alert(t('sms_clear_fail')));
            }
        }
        
        function sendSMS() {
            const phoneNumber = document.getElementById('phoneNumber').value;
            const message = document.getElementById('smsMessage').value;
            
            if (!phoneNumber || !message) {
                alert(t('sms_send_missing'));
                return;
            }
            
            fetch('/api/sms/send', {
                method: 'POST',
                headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
                body: 'phoneNumber=' + encodeURIComponent(phoneNumber) + '&message=' + encodeURIComponent(message)
            })
            .then(response => response.json())
            .then(data => {
                if (data.queued && data.jobId) {
                    alert(data.message || t('sms_send_queued'));
                    pollSmsSendStatus(data.jobId, 0);
                    return;
                }
                if (data.success) {
                    alert(t('sms_send_success_msg'));
                    document.getElementById('sendSMSForm').reset();
                } else {
                    alert(tFmt('sms_send_fail_msg', data.error || t('value_unknown')));
                }
            })
            .catch(err => alert(tFmt('sms_send_fail_msg', err)));
        }

        function pollSmsSendStatus(jobId, attempt) {
            fetch('/api/sms/send/status?id=' + encodeURIComponent(jobId))
                .then(response => response.json())
                .then(data => {
                    if (!data.success) {
                        throw new Error(data.error || t('value_unknown'));
                    }
                    if (!data.complete) {
                        if (attempt < 45) {
                            setTimeout(() => pollSmsSendStatus(jobId, attempt + 1), 1000);
                        } else {
                            throw new Error('timeout');
                        }
                        return;
                    }
                    if (data.sent) {
                        alert(t('sms_send_success_msg'));
                        document.getElementById('sendSMSForm').reset();
                    } else {
                        alert(tFmt('sms_send_fail_msg', data.error || t('value_unknown')));
                    }
                })
                .catch(err => alert(tFmt('sms_send_fail_msg', err)));
        }
        
        function checkSMS() {
            fetch('/api/sms/check', { method: 'POST' })
                .then(response => response.json())
                .then(data => {
                    if (data.success) {
                        alert(t('sms_check_started'));
                        // 自动刷新短信列表
                        setTimeout(refreshSMS, 2000);
                    } else {
                        alert(tFmt('sms_check_fail', data.error || t('value_unknown')));
                    }
                })
                .catch(err => alert(tFmt('sms_check_fail', err)));
        }
        
        let trackedForwardId = 0;
        let checkingForward = false;
        async function checkForwardResult() {
            const id = trackedForwardId;
            if (!id || checkingForward) return;
            checkingForward = true;
            const result = document.getElementById('smsForwardResult');
            try {
                const response = await fetch('/api/sms/forward/status?id=' + encodeURIComponent(id));
                const data = await response.json();
                if (id !== trackedForwardId) return;
                if (!response.ok || data.id !== id || !data.status) {
                    if (response.status === 404) trackedForwardId = 0;
                    throw new Error(data.error || t('invalid_response'));
                }
                result.textContent = tFmt('sms_forward_result', id, mapSmsStatus(data.status));
                if (data.complete) { trackedForwardId = 0; refreshSMS(); }
            } catch (err) {
                if (!trackedForwardId || trackedForwardId === id) result.textContent = tFmt('sms_forward_lookup_fail', id, err.message);
            } finally { checkingForward = false; }
        }

        async function forwardSMS(id) {
            if (!confirm(t('sms_forward_confirm'))) return;
            try {
                const response = await fetch('/api/sms/forward', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
                    body: 'id=' + id
                });
                const data = await response.json();
                if (response.status !== 202 || data.id !== id || !['queued','deferred'].includes(data.admission)) {
                    throw new Error(data.error || t('invalid_response'));
                }
                trackedForwardId = id;
                document.getElementById('smsForwardResult').textContent = tFmt('sms_forward_' + data.admission, id);
                refreshSMS();
            } catch (err) { alert(tFmt('sms_forward_fail_msg', err.message)); }
        }

        function deleteSMS(id) {
            if (confirm(t('sms_delete_confirm'))) {
                fetch('/api/sms/delete', {
                    method: 'POST',
                    headers: { 'Content-Type': 'application/x-www-form-urlencoded' },
                    body: 'id=' + id
                })
                .then(response => response.json())
                .then(data => {
                    if (data.success) {
                        alert(t('sms_delete_success_msg'));
                        refreshSMS();
                    } else {
                        alert(tFmt('sms_delete_fail_msg', data.error || t('value_unknown')));
                    }
                })
                .catch(err => alert(tFmt('sms_delete_fail_msg', err)));
            }
        }

        // 自动刷新状态
        setInterval(() => {
            if (!document.getElementById('dashboard').classList.contains('hidden')) {
                loadDashboard();
            }
            if (!document.hidden && !document.getElementById('sms').classList.contains('hidden')) checkForwardResult();
        }, 5000);

        window.addEventListener('hashchange', () => {
            const targetPage = getPageFromHash();
            const normalizedHash = '#' + targetPage;
            if (location.hash !== normalizedHash) {
                history.replaceState(null, '', normalizedHash);
            }
            showPage(targetPage, { fromHash: true });
        });

        // 页面加载完成后初始化
        document.addEventListener('DOMContentLoaded', () => {
            const initialPage = getPageFromHash();
            const normalizedHash = '#' + initialPage;
            if (location.hash !== normalizedHash) {
                history.replaceState(null, '', normalizedHash);
            }
            showPage(initialPage, { fromHash: true });
            loadLanguageConfig();
        });
    </script>
</body>
</html>
)rawliteral";

#endif
