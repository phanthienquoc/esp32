# ESP32 OTA API

Private, per-device authenticated firmware distribution API. It serves the manifest contract consumed by the ESP32 firmware and stores immutable release binaries on a persistent volume.

## Runtime configuration

- `DATABASE_URL`: PostgreSQL connection string.
- `OTA_ADMIN_TOKEN`: high-entropy admin bearer token; provision as a Kubernetes Secret.
- `OTA_PUBLIC_BASE_URL`: public HTTPS origin, normally `https://ota.mrcute.space`.
- `OTA_FIRMWARE_DIR`: persistent artifact directory (default `/var/lib/ota`).

## Device provisioning

Register a device with a unique random token (minimum 32 characters):

```sh
curl -X POST https://ota.mrcute.space/api/v1/admin/devices \
  -H "Authorization: Bearer $OTA_ADMIN_TOKEN" \
  -H 'Content-Type: application/json' \
  -d '{"device_id":"esp32-env-monitor-01","token":"<random-device-token>","hardware":"esp32-nodemcu32-v1.3"}'
```

The API stores only SHA-256 of device tokens. Never reuse one token across devices.

## Publish and activate firmware

Upload a compiled `firmware.bin` (maximum 4 MiB). Uploading and activation are separate operations; the release is inactive by default.

```sh
curl -X POST 'https://ota.mrcute.space/api/v1/admin/releases?version=1.0.1&hardware=esp32-nodemcu32-v1.3' \
  -H "Authorization: Bearer $OTA_ADMIN_TOKEN" \
  -F firmware=@.pio/build/nodemcu32/firmware.bin

curl -X POST 'https://ota.mrcute.space/api/v1/admin/releases/1.0.1/activate?hardware=esp32-nodemcu32-v1.3' \
  -H "Authorization: Bearer $OTA_ADMIN_TOKEN"
```

## Device contract

The device calls `GET /api/v1/firmware/manifest?device_id=<id>` and sends its device token in the Bearer header. The response contains `version`, `hardware`, `firmware_url`, `size`, and `sha256`. The firmware download URL is also authenticated with the same device token and device ID.

Releases are immutable by version. Only an explicitly activated release is served. Deactivate a release by activating a previous version for the same hardware.

## Operational notes

- PostgreSQL must be provisioned separately; schema is created on API startup.
- Firmware files live on the PVC. Back up both PostgreSQL metadata and the artifact volume.
- Configure TLS at the Traefik Ingress. The ESP32 must trust the issuing CA.
- The API does not expose OpenAPI docs or unauthenticated release listing.
- Keep the admin token and per-device tokens outside Git.
