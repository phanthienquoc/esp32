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


## Internet OTA (HTTPS Pull)

The device periodically polls a firmware manifest over outbound HTTPS, so it works behind NAT/CGNAT without port forwarding. Configure these values in the ignored local `.env` file:

- `OTA_MANIFEST_URL`: `https://ota.mrcute.space/api/v1/firmware/manifest` (HTTPS endpoint returning the JSON manifest).
- `OTA_DEVICE_ID` and `OTA_DEVICE_TOKEN`: unique device identity and bearer token.
- `OTA_ROOT_CA`: PEM CA certificate, on one line with literal `\\n` separators.
- `FIRMWARE_VERSION` and `FIRMWARE_HARDWARE`: current firmware identity.

Manifest contract:

```json
{
  "version": "1.0.1",
  "hardware": "esp32-nodemcu32-v1.3",
  "firmware_url": "https://ota.mrcute.space/api/v1/firmware/releases/1.0.1/firmware.bin?device_id=esp32-env-monitor-01",
  "size": 812544,
  "sha256": "64-character-lowercase-hex-sha256"
}
```

Both manifest and firmware requests use `Authorization: Bearer <device-token>` and validate TLS against the configured CA. Firmware URLs must use HTTPS. The device checks every 15 minutes, verifies hardware, byte count and SHA-256, and aborts the staged update on verification failure. Only a complete verified image is finalized.

The server must authenticate each device token, authorize the device ID, and serve immutable firmware artifacts. Never use a shared fleet-wide token. Keep tokens and certificates out of Git. This implementation does not yet provide automatic boot-health rollback or signed-manifest verification; add and test those before unattended fleet-wide rollout.
