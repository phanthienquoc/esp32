 
#include <Arduino.h>
#include <WiFi.h>
#include <ArduinoOTA.h>
#include "https_ota.h"
#include <DHT.h>
#include <math.h>
#include <esp_sleep.h>

#include "build_config.h"
#include "dashboard.h"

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
SensorData sensorData;

unsigned long lastSensorRead = 0;
unsigned long lastWifiRetry = 0;
bool otaInitialized = false;

// RTC memory survives timer-triggered deep-sleep resets.
RTC_DATA_ATTR uint32_t deepSleepWakeCount = 0;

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
        APP_OTA_MANIFEST_URL[0] != '\0' &&
        APP_OTA_DEVICE_TOKEN[0] != '\0' &&
        APP_OTA_ROOT_CA[0] != '\0';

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

#if APP_POWER_MODE_DEEP_SLEEP && !APP_DASHBOARD_FORCE_ON
    runBatteryDeepSleepCycle();
    return; // Deep-sleep start does not return.
#endif

    // Connect WiFi
    connectWiFi();

    // Initialize OTA after Wi-Fi connection
    beginOTA();
    httpsOtaBegin();

    // Start the dashboard HTTP module.
    dashboardBegin(sensorData);

    lastSensorRead = millis();
    lastWifiRetry = millis();

    Serial.println("[SYSTEM] Initialization completed");
}

// =====================================================
// LOOP
// =====================================================

void loop()
{
    dashboardHandleClient();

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
