#pragma once

// Safe defaults used until PlatformIO generates this file from .env.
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
