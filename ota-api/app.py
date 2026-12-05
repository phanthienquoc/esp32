import hashlib
import os
import secrets
from pathlib import Path
from typing import Annotated

import psycopg
from fastapi import FastAPI, Header, HTTPException, Query, UploadFile, File
from fastapi.responses import FileResponse
from pydantic import BaseModel, Field

DATABASE_URL = os.environ["DATABASE_URL"]
ADMIN_TOKEN = os.environ["OTA_ADMIN_TOKEN"]
PUBLIC_BASE_URL = os.environ.get("OTA_PUBLIC_BASE_URL", "https://ota.mrcute.space")
FIRMWARE_DIR = Path(os.environ.get("OTA_FIRMWARE_DIR", "/var/lib/ota"))
FIRMWARE_DIR.mkdir(parents=True, exist_ok=True)

app = FastAPI(title="ESP32 OTA API", docs_url=None, redoc_url=None)


def db():
    return psycopg.connect(DATABASE_URL, connect_timeout=5)


def token_hash(token: str) -> str:
    return hashlib.sha256(token.encode("utf-8")).hexdigest()


def require_admin(authorization: str | None):
    expected = f"Bearer {ADMIN_TOKEN}"
    if not authorization or not secrets.compare_digest(authorization, expected):
        raise HTTPException(status_code=401, detail="Unauthorized")


def require_device(device_id: str, authorization: str | None):
    if not authorization or not authorization.startswith("Bearer "):
        raise HTTPException(status_code=401, detail="Device token required")
    supplied = token_hash(authorization[7:])
    with db() as conn:
        row = conn.execute(
            "SELECT token_sha256, hardware, enabled FROM ota_devices WHERE device_id = %s",
            (device_id,),
        ).fetchone()
    if not row or not row[2] or not secrets.compare_digest(row[0], supplied):
        raise HTTPException(status_code=401, detail="Invalid device credentials")
    return row[1]


@app.on_event("startup")
def startup():
    with db() as conn:
        conn.execute("""
            CREATE TABLE IF NOT EXISTS ota_devices (
                device_id TEXT PRIMARY KEY,
                token_sha256 CHAR(64) NOT NULL,
                hardware TEXT NOT NULL,
                enabled BOOLEAN NOT NULL DEFAULT TRUE,
                created_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
            )
        """)
        conn.execute("""
            CREATE TABLE IF NOT EXISTS ota_releases (
                version TEXT PRIMARY KEY,
                hardware TEXT NOT NULL,
                filename TEXT NOT NULL,
                size BIGINT NOT NULL CHECK (size > 0),
                sha256 CHAR(64) NOT NULL,
                active BOOLEAN NOT NULL DEFAULT FALSE,
                created_at TIMESTAMPTZ NOT NULL DEFAULT NOW()
            )
        """)
        conn.execute("""
            CREATE UNIQUE INDEX IF NOT EXISTS ota_one_active_release_per_hardware
            ON ota_releases (hardware) WHERE active = TRUE
        """)


class DeviceInput(BaseModel):
    device_id: str = Field(pattern=r"^[a-zA-Z0-9._-]{1,64}$")
    token: str = Field(min_length=32, max_length=256)
    hardware: str = Field(min_length=1, max_length=100)


@app.get("/healthz")
def health():
    return {"status": "ok"}


@app.get("/readyz")
def ready():
    try:
        with db() as conn:
            conn.execute("SELECT 1")
        return {"status": "ready"}
    except Exception:
        raise HTTPException(status_code=503, detail="Database unavailable")


@app.post("/api/v1/admin/devices", status_code=201)
def register_device(
    payload: DeviceInput,
    authorization: Annotated[str | None, Header()] = None,
):
    require_admin(authorization)
    with db() as conn:
        conn.execute("""
            INSERT INTO ota_devices (device_id, token_sha256, hardware, enabled)
            VALUES (%s, %s, %s, TRUE)
            ON CONFLICT (device_id) DO UPDATE
            SET token_sha256 = EXCLUDED.token_sha256,
                hardware = EXCLUDED.hardware, enabled = TRUE
        """, (payload.device_id, token_hash(payload.token), payload.hardware))
    return {"device_id": payload.device_id, "hardware": payload.hardware, "enabled": True}


@app.post("/api/v1/admin/releases", status_code=201)
async def publish_release(
    version: Annotated[str, Query(pattern=r"^v?[0-9]+\.[0-9]+\.[0-9]+$")],
    hardware: Annotated[str, Query(min_length=1, max_length=100)],
    firmware: UploadFile = File(...),
    activate: Annotated[bool, Query()] = False,
    authorization: Annotated[str | None, Header()] = None,
):
    require_admin(authorization)
    safe_version = version.lstrip("v")
    destination = FIRMWARE_DIR / f"{safe_version}.bin"
    temporary = FIRMWARE_DIR / f".{safe_version}.upload"
    digest = hashlib.sha256()
    size = 0
    try:
        with temporary.open("wb") as output:
            while chunk := await firmware.read(1024 * 64):
                size += len(chunk)
                if size > 1250000:
                    raise HTTPException(status_code=413, detail="Firmware exceeds the 1,250,000-byte OTA app-slot safety limit")
                digest.update(chunk)
                output.write(chunk)
        if size == 0:
            raise HTTPException(status_code=400, detail="Empty firmware")
        if destination.exists():
            raise HTTPException(status_code=409, detail="Release version already exists")
        temporary.replace(destination)
    finally:
        temporary.unlink(missing_ok=True)
        await firmware.close()

    sha = digest.hexdigest()
    try:
        with db() as conn:
            if activate:
                conn.execute("UPDATE ota_releases SET active = FALSE WHERE hardware = %s", (hardware,))
            conn.execute("""
                INSERT INTO ota_releases (version, hardware, filename, size, sha256, active)
                VALUES (%s, %s, %s, %s, %s, %s)
            """, (safe_version, hardware, destination.name, size, sha, activate))
    except Exception:
        destination.unlink(missing_ok=True)
        raise
    return {"version": safe_version, "hardware": hardware, "size": size, "sha256": sha, "active": activate}


@app.post("/api/v1/admin/releases/{version}/activate")
def activate_release(
    version: str,
    hardware: Annotated[str, Query(min_length=1, max_length=100)],
    authorization: Annotated[str | None, Header()] = None,
):
    require_admin(authorization)
    with db() as conn:
        exists = conn.execute(
            "SELECT 1 FROM ota_releases WHERE version = %s AND hardware = %s",
            (version.lstrip("v"), hardware),
        ).fetchone()
        if not exists:
            raise HTTPException(status_code=404, detail="Release not found")
        conn.execute("UPDATE ota_releases SET active = FALSE WHERE hardware = %s", (hardware,))
        conn.execute(
            "UPDATE ota_releases SET active = TRUE WHERE version = %s AND hardware = %s",
            (version.lstrip("v"), hardware),
        )
    return {"version": version.lstrip("v"), "hardware": hardware, "active": True}


@app.get("/api/v1/firmware/manifest")
def manifest(
    device_id: Annotated[str, Query(pattern=r"^[a-zA-Z0-9._-]{1,64}$")],
    authorization: Annotated[str | None, Header()] = None,
):
    hardware = require_device(device_id, authorization)
    with db() as conn:
        row = conn.execute("""
            SELECT version, hardware, filename, size, sha256
            FROM ota_releases
            WHERE hardware = %s AND active = TRUE
            ORDER BY created_at DESC LIMIT 1
        """, (hardware,)).fetchone()
    if not row:
        raise HTTPException(status_code=404, detail="No active firmware release")
    version, target, filename, size, sha = row
    return {
        "version": version,
        "hardware": target,
        "firmware_url": f"{PUBLIC_BASE_URL}/api/v1/firmware/releases/{version}/firmware.bin?device_id={device_id}",
        "size": size,
        "sha256": sha.strip(),
    }


@app.get("/api/v1/firmware/releases/{version}/firmware.bin")
def firmware(
    version: str,
    device_id: Annotated[str, Query(pattern=r"^[a-zA-Z0-9._-]{1,64}$")],
    authorization: Annotated[str | None, Header()] = None,
):
    hardware = require_device(device_id, authorization)
    with db() as conn:
        row = conn.execute("""
            SELECT filename, hardware FROM ota_releases
            WHERE version = %s
        """, (version.lstrip("v"),)).fetchone()
    if not row or row[1] != hardware:
        raise HTTPException(status_code=404, detail="Firmware not available for this device")
    path = FIRMWARE_DIR / row[0]
    if not path.is_file():
        raise HTTPException(status_code=404, detail="Firmware artifact missing")
    return FileResponse(path, media_type="application/octet-stream", filename="firmware.bin")
