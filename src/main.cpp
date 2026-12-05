
#include <Arduino.h>
#include <WiFi.h>
#include <ArduinoOTA.h>
#include "https_ota.h"
#include <WebServer.h>
#include <DHT.h>
#include <math.h>
#include <esp_sleep.h>

#include "build_config.h"

// =====================================================
// HARDWARE CONFIGURATION
// =====================================================

#define DHT_PIN APP_DHT_PIN
#define DHT_TYPE DHT11

#define SENSOR_INTERVAL_MS APP_SENSOR_INTERVAL_MS
#define WIFI_RETRY_INTERVAL_MS APP_WIFI_RETRY_INTERVAL_MS

// =====================================================
// WIFI CONFIGURATION
// =====================================================

const char *WIFI_SSID = APP_WIFI_SSID;
const char *WIFI_PASSWORD = APP_WIFI_PASSWORD;

// =====================================================
// APPLICATION
// =====================================================

DHT dht(DHT_PIN, DHT_TYPE);
WebServer server(APP_HTTP_PORT);

struct SensorData
{
    float temperature = NAN;
    float humidity = NAN;

    bool valid = false;

    unsigned long lastReadAt = 0;
    unsigned long successfulReads = 0;
    unsigned long failedReads = 0;
};

SensorData sensorData;

unsigned long lastSensorRead = 0;
unsigned long lastWifiRetry = 0;
bool otaInitialized = false;

// RTC memory survives timer-triggered deep-sleep resets.
RTC_DATA_ATTR uint32_t deepSleepWakeCount = 0;

// =====================================================
// HTML DASHBOARD
// =====================================================

const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESP32 Environment Monitor</title>

<style>
* {
    box-sizing: border-box;
}

body {
    margin: 0;
    padding: 24px;
    background: #101827;
    color: #f8fafc;
    font-family: Arial, sans-serif;
}

.container {
    max-width: 700px;
    margin: auto;
}

h1 {
    font-size: 24px;
}

.subtitle {
    color: #94a3b8;
}

.status {
    display: inline-block;
    padding: 8px 14px;
    border-radius: 20px;
    background: #334155;
    font-size: 13px;
}

.online {
    background: #14532d;
    color: #86efac;
}

.offline {
    background: #7f1d1d;
    color: #fecaca;
}

.grid {
    display: grid;
    grid-template-columns: 1fr 1fr;
    gap: 16px;
    margin-top: 24px;
}

.card {
    padding: 24px;
    background: #1e293b;
    border: 1px solid #334155;
    border-radius: 16px;
}

.label {
    color: #94a3b8;
    font-size: 13px;
}

.value {
    font-size: clamp(30px, 8vw, 48px);
    font-weight: bold;
    margin-top: 16px;
}

.unit {
    font-size: 18px;
    color: #94a3b8;
}

.meta {
    margin-top: 24px;
    padding: 18px;
    background: #1e293b;
    border-radius: 12px;
    line-height: 2;
    color: #cbd5e1;
}

.footer {
    margin-top: 24px;
    color: #64748b;
    font-size: 12px;
}

@media(max-width: 480px) {
    .grid {
        grid-template-columns: 1fr;
    }
}
</style>
</head>

<body>
<div class="container">

    <h1>ESP32 Environment Monitor</h1>
    <p class="subtitle">DHT11 Temperature & Humidity</p>

    <span id="status" class="status offline">
        CONNECTING
    </span>

    <div class="grid">

        <div class="card">
            <div class="label">TEMPERATURE</div>
            <div class="value">
                <span id="temperature">--</span>
                <span class="unit">°C</span>
            </div>
        </div>

        <div class="card">
            <div class="label">HUMIDITY</div>
            <div class="value">
                <span id="humidity">--</span>
                <span class="unit">%</span>
            </div>
        </div>

    </div>

    <div class="meta">
        <div>Wi-Fi: <span id="wifi">--</span></div>
        <div>IP: <span id="ip">--</span></div>
        <div>Signal: <span id="rssi">--</span></div>
        <div>Successful reads: <span id="success">0</span></div>
        <div>Failed reads: <span id="failed">0</span></div>
        <div>Last update: <span id="updated">--</span></div>
    </div>

    <div class="footer">
        ESP32 NodeMCU-32 V1.3 | Refresh every 3 seconds
    </div>

</div>

<script>
async function updateDashboard() {
    try {
        const response = await fetch('/api/sensor', {
            cache: 'no-store'
        });

        if (!response.ok) {
            throw new Error('HTTP ' + response.status);
        }

        const data = await response.json();

        const status = document.getElementById('status');

        if (data.sensor_status === 'ok') {
            document.getElementById('temperature').textContent =
                data.temperature.toFixed(1);

            document.getElementById('humidity').textContent =
                data.humidity.toFixed(1);

            status.textContent = 'SENSOR ONLINE';
            status.className = 'status online';
        } else {
            status.textContent = 'SENSOR ERROR';
            status.className = 'status offline';
        }

        document.getElementById('wifi').textContent =
            data.wifi_connected ? 'Connected' : 'Disconnected';

        document.getElementById('ip').textContent = data.ip;
        document.getElementById('rssi').textContent =
            data.rssi + ' dBm';

        document.getElementById('success').textContent =
            data.successful_reads;

        document.getElementById('failed').textContent =
            data.failed_reads;

        document.getElementById('updated').textContent =
            data.last_read_seconds_ago >= 0
                ? data.last_read_seconds_ago + ' seconds ago'
                : 'Never';

    } catch (error) {
        const status = document.getElementById('status');

        status.textContent = 'CONNECTION ERROR';
        status.className = 'status offline';
    }
}

updateDashboard();
setInterval(updateDashboard, 3000);
</script>

</body>
</html>
)rawliteral";

// =====================================================
// SENSOR SERVICE
// =====================================================

void readSensor()
{
    float temperature = dht.readTemperature();
    float humidity = dht.readHumidity();

    if (isnan(temperature) || isnan(humidity))
    {
        sensorData.failedReads++;
        sensorData.valid = false;

        Serial.println("[DHT11] ERROR: Failed to read sensor");

        return;
    }

    sensorData.temperature = temperature;
    sensorData.humidity = humidity;

    sensorData.valid = true;
    sensorData.lastReadAt = millis();
    sensorData.successfulReads++;

    Serial.printf(
        "[DHT11] Temperature: %.1f C | Humidity: %.1f %%\n",
        temperature,
        humidity);
}

// =====================================================
// HTTP HANDLERS
// =====================================================

void handleRoot()
{
    server.send_P(
        200,
        "text/html; charset=utf-8",
        DASHBOARD_HTML);
}

void handleSensorAPI()
{
    String json = "{";

    json += "\"device\":\"ESP32-NodeMCU-32-V1.3\",";
    json += "\"sensor\":\"DHT11\",";

    json += "\"sensor_status\":\"";
    json += sensorData.valid ? "ok" : "error";
    json += "\",";

    json += "\"temperature\":";
    json += sensorData.valid
                ? String(sensorData.temperature, 1)
                : "null";

    json += ",";

    json += "\"humidity\":";
    json += sensorData.valid
                ? String(sensorData.humidity, 1)
                : "null";

    json += ",";

    json += "\"wifi_connected\":";
    json += WiFi.isConnected() ? "true" : "false";

    json += ",";

    json += "\"ip\":\"";
    json += WiFi.isConnected()
                ? WiFi.localIP().toString()
                : "";
    json += "\",";

    json += "\"rssi\":";
    json += WiFi.isConnected()
                ? String(WiFi.RSSI())
                : "0";

    json += ",";

    json += "\"successful_reads\":";
    json += String(sensorData.successfulReads);

    json += ",";

    json += "\"failed_reads\":";
    json += String(sensorData.failedReads);

    json += ",";

    json += "\"last_read_seconds_ago\":";
    json += sensorData.lastReadAt > 0
                ? String((millis() - sensorData.lastReadAt) / 1000)
                : "-1";

    json += "}";

    server.sendHeader("Cache-Control", "no-store");

    server.send(
        200,
        "application/json",
        json);
}

void handleHealthAPI()
{
    String json = "{";

    json += "\"status\":\"ok\",";
    json += "\"device\":\"ESP32\",";
    json += "\"wifi_connected\":";
    json += WiFi.isConnected() ? "true" : "false";
    json += ",";
    json += "\"uptime_ms\":";
    json += String(millis());

    json += "}";

    server.send(
        200,
        "application/json",
        json);
}

void handleNotFound()
{
    server.send(
        404,
        "application/json",
        "{\"error\":\"Not Found\"}");
}

// =====================================================
// WIFI SERVICE
// =====================================================

void connectWiFi()
{
    Serial.println();
    Serial.println("[WIFI] Connecting...");

    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);

    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    Serial.printf("[WIFI] SSID: %s\n", WIFI_SSID);

    for (int i = 0; i < 20; i++)
    {
        if (WiFi.status() == WL_CONNECTED)
        {
            break;
        }

        Serial.printf("[WIFI] Status: %d\n", WiFi.status());
        delay(500);
    }

    if (WiFi.status() == WL_CONNECTED)
    {
        Serial.println("[WIFI] Connected!");
        Serial.print("[WIFI] IP: ");
        Serial.println(WiFi.localIP());
    }
    else
    {
        Serial.printf("[WIFI] Failed, status=%d\n", WiFi.status());
    }
}

void maintainWiFi()
{
    if (WiFi.status() == WL_CONNECTED)
    {
        return;
    }

    unsigned long now = millis();

    if (now - lastWifiRetry < WIFI_RETRY_INTERVAL_MS)
    {
        return;
    }

    lastWifiRetry = now;

    Serial.println("[WIFI] Reconnecting...");

    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
}


// =====================================================
// OTA SERVICE
// =====================================================

void beginOTA()
{
    if (otaInitialized || WiFi.status() != WL_CONNECTED)
    {
        return;
    }

    ArduinoOTA.setHostname("esp32-env-monitor");
    ArduinoOTA.setPassword(APP_OTA_PASSWORD);

    ArduinoOTA.onStart([]()
    {
        Serial.println("[OTA] Firmware update started");
    });

    ArduinoOTA.onEnd([]()
    {
        Serial.println("\n[OTA] Firmware update completed");
    });

    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total)
    {
        Serial.printf("[OTA] Progress: %u%%\r", (progress * 100U) / total);
    });

    ArduinoOTA.onError([](ota_error_t error)
    {
        Serial.printf("[OTA] Error: %u\n", error);
    });

    ArduinoOTA.begin();
    otaInitialized = true;

    Serial.println("[OTA] Ready: esp32-env-monitor.local");
}

// =====================================================
// BATTERY / DEEP SLEEP MODE
// =====================================================

void runBatteryDeepSleepCycle()
{
    // A power-on/reset starts a new RTC wake counter; timer wake preserves it.
    if (esp_reset_reason() != ESP_RST_DEEPSLEEP)
    {
        deepSleepWakeCount = 0;
    }

    ++deepSleepWakeCount;

    // DHT11 needs a short stabilization period after the ESP32 wakes.
    delay(250);
    readSensor();

    Serial.printf(
        "[POWER] Battery cycle %lu/%u | deep sleep %u seconds\n",
        static_cast<unsigned long>(deepSleepWakeCount),
        static_cast<unsigned int>(APP_OTA_CHECK_EVERY_N_WAKES),
        static_cast<unsigned int>(APP_DEEP_SLEEP_INTERVAL_SEC));

    // No telemetry endpoint exists in this repository yet. Keep Wi-Fi off
    // except for the optional, infrequent HTTPS OTA manifest check.
    const bool otaConfigured =
        APP_OTA_MANIFEST_URL[0] != '\\0' &&
        APP_OTA_DEVICE_TOKEN[0] != '\\0' &&
        APP_OTA_ROOT_CA[0] != '\\0';

    if (otaConfigured &&
        (deepSleepWakeCount % APP_OTA_CHECK_EVERY_N_WAKES) == 0)
    {
        Serial.println("[POWER] Scheduled HTTPS OTA check");
        connectWiFi();

        if (WiFi.status() == WL_CONNECTED)
        {
            httpsOtaBegin();
            httpsOtaLoop();
        }
    }

    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);

    Serial.flush();

    // Keep RTC memory powered for the wake counter; shut down unused RTC
    // peripherals where supported by the ESP32 Arduino core.
    esp_sleep_enable_timer_wakeup(
        static_cast<uint64_t>(APP_DEEP_SLEEP_INTERVAL_SEC) * 1000000ULL);

    Serial.println("[POWER] Entering deep sleep");
    Serial.flush();
    esp_deep_sleep_start();
}

// =====================================================
// SETUP
// =====================================================

void setup()
{
    Serial.begin(115200);

    delay(500);

    Serial.println();
    Serial.println("================================");
    Serial.println(" ESP32 DHT11 WIFI MONITOR");
    Serial.println(" NodeMCU-32 V1.3");
    Serial.println("================================");

    // Initialize DHT11
    dht.begin();

    Serial.println("[DHT11] Initialized");

#if APP_POWER_MODE_DEEP_SLEEP
    runBatteryDeepSleepCycle();
    return; // Deep-sleep start does not return.
#endif

    // Connect WiFi
    connectWiFi();

    // Initialize OTA after Wi-Fi connection
    beginOTA();
    httpsOtaBegin();

    // Initialize HTTP routes
    server.on("/", HTTP_GET, handleRoot);

    server.on(
        "/api/sensor",
        HTTP_GET,
        handleSensorAPI);

    server.on(
        "/api/health",
        HTTP_GET,
        handleHealthAPI);

    server.onNotFound(handleNotFound);

    // Start web server even if WiFi is not connected yet.
    server.begin();

    Serial.println("[HTTP] Server started");

    lastSensorRead = millis();
    lastWifiRetry = millis();

    Serial.println("[SYSTEM] Initialization completed");
}

// =====================================================
// LOOP
// =====================================================

void loop()
{
    server.handleClient();

    unsigned long now = millis();

    // Read DHT11 periodically
    if (now - lastSensorRead >= SENSOR_INTERVAL_MS)
    {
        lastSensorRead = now;
        readSensor();
    }

    // Maintain WiFi and initialize OTA after reconnection
    maintainWiFi();
    beginOTA();
    httpsOtaLoop();

    if (otaInitialized)
    {
        ArduinoOTA.handle();
    }

    delay(2);
}
