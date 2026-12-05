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

#ifndef APP_SENSOR_INTERVAL_MS
#define APP_SENSOR_INTERVAL_MS 2500UL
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
