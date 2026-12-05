# ESP32 DHT11 Environment Monitor — OTA

## First installation (USB)

1. Copy `.env.example` to `.env`.
2. Set `WIFI_SSID`, `WIFI_PASSWORD`, and a strong unique `OTA_PASSWORD`.
3. Keep `.env` local; it is ignored by Git.
4. Build and upload the initial firmware through USB:

```powershell
make build
make upload
make monitor
```

5. Read the ESP32 IP from Serial Monitor. The device advertises the mDNS hostname
   `esp32-env-monitor.local` after Wi-Fi connects.

## Subsequent OTA updates

Close Serial Monitor first if it is holding COM3. Then run:

```powershell
make build ENV=nodemcu32-ota
make upload ENV=nodemcu32-ota
```

The OTA PlatformIO environment uses `espota` and takes its upload password from
the ignored local `.env` file through `scripts/load_env.py`. The OTA service
is authenticated with the same password.

If mDNS resolution does not work on Windows, set the device IP as
`upload_port` in the `[env:nodemcu32-ota]` section of `platformio.ini`, or
override it from the command line if your Makefile passes `PORT` through.

## Recovery

If OTA is unavailable, connect USB and use the normal `nodemcu32` environment.
The default ESP32 partition table must provide OTA app slots; this project sets
`board_build.partitions = default.csv`.

## Security

- Never commit `.env` or the generated `include/local_config.h`.
- Use a long, unique OTA password.
- OTA is intended for a trusted local network; do not expose its port to the public Internet.
