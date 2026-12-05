#include "https_ota.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <Update.h>
#include <mbedtls/version.h>
#if MBEDTLS_VERSION_MAJOR >= 4
#include <psa/crypto.h>
#else
#include <mbedtls/sha256.h>
#endif
#include "build_config.h"

namespace {
constexpr unsigned long OTA_CHECK_INTERVAL_MS = 15UL * 60UL * 1000UL;
constexpr size_t OTA_BUFFER_SIZE = 1024;
constexpr size_t OTA_SHA256_SIZE = 32;
unsigned long lastCheckAt = 0;
bool checkStarted = false;

bool isHttpsUrl(const String &url) { return url.startsWith("https://"); }

// Mbed TLS 4.x moved cryptographic primitives to PSA Crypto. Keep the legacy
// wrapper for older ESP32 Arduino SDKs so the OTA client works on both.
class Sha256Stream {
public:
    bool begin() {
#if MBEDTLS_VERSION_MAJOR >= 4
        const psa_status_t initStatus = psa_crypto_init();
        if (initStatus != PSA_SUCCESS) {
            Serial.printf("[HTTPS OTA] PSA initialization failed: %d\n", static_cast<int>(initStatus));
            return false;
        }

        const psa_status_t setupStatus = psa_hash_setup(&operation_, PSA_ALG_SHA_256);
        if (setupStatus != PSA_SUCCESS) {
            Serial.printf("[HTTPS OTA] PSA SHA-256 setup failed: %d\n", static_cast<int>(setupStatus));
            return false;
        }
        active_ = true;
        return true;
#else
        mbedtls_sha256_init(&context_);
        const int status = mbedtls_sha256_starts(&context_, 0);
        if (status != 0) {
            mbedtls_sha256_free(&context_);
            Serial.printf("[HTTPS OTA] Mbed TLS SHA-256 setup failed: %d\n", status);
            return false;
        }
        active_ = true;
        return true;
#endif
    }

    bool update(const uint8_t *data, size_t length) {
        if (!active_) return false;
#if MBEDTLS_VERSION_MAJOR >= 4
        const psa_status_t status = psa_hash_update(&operation_, data, length);
        if (status != PSA_SUCCESS) {
            Serial.printf("[HTTPS OTA] PSA SHA-256 update failed: %d\n", static_cast<int>(status));
            abort();
            return false;
        }
        return true;
#else
        const int status = mbedtls_sha256_update(&context_, data, length);
        if (status != 0) {
            Serial.printf("[HTTPS OTA] Mbed TLS SHA-256 update failed: %d\n", status);
            abort();
            return false;
        }
        return true;
#endif
    }

    bool finish(uint8_t *digest, size_t digestCapacity) {
        if (!active_) return false;
#if MBEDTLS_VERSION_MAJOR >= 4
        size_t digestLength = 0;
        const psa_status_t status = psa_hash_finish(&operation_, digest, digestCapacity, &digestLength);
        if (status != PSA_SUCCESS) {
            Serial.printf("[HTTPS OTA] PSA SHA-256 finish failed: %d\n", static_cast<int>(status));
            psa_hash_abort(&operation_);
            active_ = false;
            return false;
        }
        active_ = false;
        return digestLength == OTA_SHA256_SIZE;
#else
        const int status = mbedtls_sha256_finish(&context_, digest);
        mbedtls_sha256_free(&context_);
        active_ = false;
        if (status != 0) {
            Serial.printf("[HTTPS OTA] Mbed TLS SHA-256 finish failed: %d\n", status);
            return false;
        }
        return digestCapacity >= OTA_SHA256_SIZE;
#endif
    }

    void abort() {
        if (!active_) return;
#if MBEDTLS_VERSION_MAJOR >= 4
        psa_hash_abort(&operation_);
#else
        mbedtls_sha256_free(&context_);
#endif
        active_ = false;
    }

    ~Sha256Stream() { abort(); }

private:
    bool active_ = false;
#if MBEDTLS_VERSION_MAJOR >= 4
    psa_hash_operation_t operation_ = PSA_HASH_OPERATION_INIT;
#else
    mbedtls_sha256_context context_;
#endif
};

bool isNewerVersion(const String &candidate, const String &current) {
    unsigned long candidateParts[3] = {0, 0, 0};
    unsigned long currentParts[3] = {0, 0, 0};
    String left = candidate;
    String right = current;
    for (int i = 0; i < 3; ++i) {
        const int leftDot = left.indexOf('.');
        const int rightDot = right.indexOf('.');
        String leftPart = i == 2 ? left : left.substring(0, leftDot);
        String rightPart = i == 2 ? right : right.substring(0, rightDot);
        if (leftPart.isEmpty() || rightPart.isEmpty()) return false;
        for (size_t j = 0; j < leftPart.length(); ++j) if (!isDigit(leftPart[j])) return false;
        for (size_t j = 0; j < rightPart.length(); ++j) if (!isDigit(rightPart[j])) return false;
        candidateParts[i] = strtoul(leftPart.c_str(), nullptr, 10);
        currentParts[i] = strtoul(rightPart.c_str(), nullptr, 10);
        if (i < 2) {
            if (leftDot < 0 || rightDot < 0) return false;
            left = left.substring(leftDot + 1);
            right = right.substring(rightDot + 1);
        }
    }
    for (int i = 0; i < 3; ++i) {
        if (candidateParts[i] > currentParts[i]) return true;
        if (candidateParts[i] < currentParts[i]) return false;
    }
    return false;
}

bool downloadAndInstall(const String &url, const String &expectedHash, size_t expectedSize) {
    if (!isHttpsUrl(url) || expectedHash.length() != 64 || expectedSize == 0) {
        Serial.println("[HTTPS OTA] Invalid firmware URL/hash/size");
        return false;
    }

    WiFiClientSecure client;
    client.setCACert(APP_OTA_ROOT_CA);
    HTTPClient http;
    http.setTimeout(20000);
    if (!http.begin(client, url)) return false;
    http.addHeader("Authorization", String("Bearer ") + APP_OTA_DEVICE_TOKEN);
    const int status = http.GET();
    if (status != HTTP_CODE_OK) {
        Serial.printf("[HTTPS OTA] Firmware HTTP status: %d\n", status);
        http.end();
        return false;
    }

    const int contentLength = http.getSize();
    if (contentLength <= 0 || static_cast<size_t>(contentLength) != expectedSize ||
        !Update.begin(expectedSize, U_FLASH)) {
        Serial.println("[HTTPS OTA] Size mismatch or Update.begin failed");
        http.end();
        return false;
    }

    Sha256Stream sha;
    if (!sha.begin()) {
        Update.abort();
        http.end();
        return false;
    }

    WiFiClient *stream = http.getStreamPtr();
    uint8_t buffer[OTA_BUFFER_SIZE];
    size_t written = 0;
    bool ok = true;
    unsigned long lastDataAt = millis();

    while (http.connected() && written < expectedSize) {
        const size_t available = stream->available();
        if (available) {
            const size_t remaining = expectedSize - written;
            const size_t chunkSize = min(static_cast<size_t>(available), min(sizeof(buffer), remaining));
            const size_t count = stream->readBytes(buffer, chunkSize);
            if (count == 0) continue;
            if (!sha.update(buffer, count) || Update.write(buffer, count) != count) {
                ok = false;
                break;
            }
            written += count;
            lastDataAt = millis();
        } else {
            if (millis() - lastDataAt > 20000) { ok = false; break; }
            delay(2);
        }
    }

    uint8_t digest[OTA_SHA256_SIZE];
    char actualHash[65] = {};
    const bool hashFinished = ok && written == expectedSize && sha.finish(digest, sizeof(digest));
    if (hashFinished) {
        for (size_t i = 0; i < sizeof(digest); ++i) {
            sprintf(actualHash + i * 2, "%02x", digest[i]);
        }
        actualHash[64] = '\0';
    } else {
        sha.abort();
    }

    if (!ok || written != expectedSize || !hashFinished || !expectedHash.equalsIgnoreCase(actualHash)) {
        Serial.println("[HTTPS OTA] Download/hash verification failed; aborting");
        Update.abort();
        http.end();
        return false;
    }

    if (!Update.end(true) || !Update.isFinished()) {
        Serial.printf("[HTTPS OTA] Flash finalization failed: %s\n", Update.errorString());
        http.end();
        return false;
    }
    http.end();
    Serial.println("[HTTPS OTA] Firmware verified and staged; restarting");
    delay(500);
    ESP.restart();
    return true;
}

void checkForUpdate() {
    if (!APP_OTA_MANIFEST_URL[0] || !APP_OTA_DEVICE_TOKEN[0] || !APP_OTA_ROOT_CA[0]) {
        return; // Fail closed: no insecure TLS fallback.
    }
    if (!isHttpsUrl(APP_OTA_MANIFEST_URL)) {
        Serial.println("[HTTPS OTA] Manifest URL must use HTTPS");
        return;
    }

    WiFiClientSecure client;
    client.setCACert(APP_OTA_ROOT_CA);
    HTTPClient http;
    http.setTimeout(15000);
    String manifestUrl = String(APP_OTA_MANIFEST_URL);
    manifestUrl += manifestUrl.indexOf('?') >= 0 ? "&device_id=" : "?device_id=";
    manifestUrl += APP_OTA_DEVICE_ID;
    if (!http.begin(client, manifestUrl)) return;
    http.addHeader("Authorization", String("Bearer ") + APP_OTA_DEVICE_TOKEN);
    const int status = http.GET();
    if (status != HTTP_CODE_OK) {
        Serial.printf("[HTTPS OTA] Manifest HTTP status: %d\n", status);
        http.end();
        return;
    }

    JsonDocument doc;
    const DeserializationError error = deserializeJson(doc, http.getString());
    http.end();
    if (error) { Serial.println("[HTTPS OTA] Invalid manifest JSON"); return; }

    const String version = doc["version"] | "";
    const String hardware = doc["hardware"] | "";
    const String firmwareUrl = doc["firmware_url"] | "";
    const String sha256 = doc["sha256"] | "";
    const size_t size = doc["size"] | 0;
    if (version.isEmpty() || !isNewerVersion(version, APP_FIRMWARE_VERSION)) return;
    if (hardware != APP_FIRMWARE_HARDWARE) {
        Serial.println("[HTTPS OTA] Hardware mismatch; update rejected");
        return;
    }
    Serial.printf("[HTTPS OTA] Update available: %s\n", version.c_str());
    downloadAndInstall(firmwareUrl, sha256, size);
}
}

void httpsOtaBegin() {
    checkStarted = false;
    lastCheckAt = millis() - OTA_CHECK_INTERVAL_MS;
}

void httpsOtaLoop() {
    if (WiFi.status() != WL_CONNECTED) return;
    const unsigned long now = millis();
    if (!checkStarted || now - lastCheckAt >= OTA_CHECK_INTERVAL_MS) {
        checkStarted = true;
        lastCheckAt = now;
        checkForUpdate();
    }
}
