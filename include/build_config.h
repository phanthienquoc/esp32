#pragma once

// PlatformIO generates local_config.h from the ignored .env file before each build.
#if __has_include("local_config.h")
#include "local_config.h"
#endif

#ifndef APP_WIFI_SSID
#define APP_WIFI_SSID ""
#endif
#ifndef APP_WIFI_PASSWORD
#define APP_WIFI_PASSWORD ""
#endif
#ifndef APP_DHT_PIN
#define APP_DHT_PIN 4
#endif

// Battery-first profile: sample once, then enter timer deep sleep.
#ifndef APP_POWER_MODE_DEEP_SLEEP
#define APP_POWER_MODE_DEEP_SLEEP 1
#endif

// Override Deep Sleep and keep the Wi-Fi dashboard available continuously.
#ifndef APP_DASHBOARD_FORCE_ON
#define APP_DASHBOARD_FORCE_ON 0
#endif

#ifndef APP_DEEP_SLEEP_INTERVAL_SEC
#define APP_DEEP_SLEEP_INTERVAL_SEC 300UL
#endif
#ifndef APP_OTA_CHECK_EVERY_N_WAKES
#define APP_OTA_CHECK_EVERY_N_WAKES 288UL
#endif
#ifndef APP_SENSOR_INTERVAL_MS
#define APP_SENSOR_INTERVAL_MS 300000UL
#endif
#ifndef APP_WIFI_RETRY_INTERVAL_MS
#define APP_WIFI_RETRY_INTERVAL_MS 10000UL
#endif
#ifndef APP_HTTP_PORT
#define APP_HTTP_PORT 80
#endif
#ifndef APP_OTA_PASSWORD
#define APP_OTA_PASSWORD ""
#endif
#ifndef APP_OTA_MANIFEST_URL
#define APP_OTA_MANIFEST_URL ""
#endif
#ifndef APP_OTA_DEVICE_ID
#define APP_OTA_DEVICE_ID "esp32-env-monitor-01"
#endif
#ifndef APP_OTA_DEVICE_TOKEN
#define APP_OTA_DEVICE_TOKEN ""
#endif
#ifndef APP_OTA_ROOT_CA
#define APP_OTA_ROOT_CA ""
#endif
#ifndef APP_FIRMWARE_VERSION
#define APP_FIRMWARE_VERSION "1.0.0"
#endif
#ifndef APP_FIRMWARE_HARDWARE
#define APP_FIRMWARE_HARDWARE "esp32-nodemcu32-v1.3"
#endif
