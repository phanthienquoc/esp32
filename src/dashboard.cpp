#include "dashboard.h"

#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>

#include "build_config.h"

namespace
{
WebServer server(APP_HTTP_PORT);
SensorData *sensorData = nullptr;

// HTML/CSS/JS is kept in PROGMEM so it does not consume the ESP32 heap.
const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>ESP32 Environment Monitor</title>
<style>
* { box-sizing: border-box; }
body {
    margin: 0; padding: 24px; background: #101827; color: #f8fafc;
    font-family: Arial, sans-serif;
}
.container { max-width: 700px; margin: auto; }
h1 { font-size: 24px; }
.subtitle { color: #94a3b8; }
.status {
    display: inline-block; padding: 8px 14px; border-radius: 20px;
    background: #334155; font-size: 13px;
}
.online { background: #14532d; color: #86efac; }
.offline { background: #7f1d1d; color: #fecaca; }
.grid {
    display: grid; grid-template-columns: 1fr 1fr; gap: 16px; margin-top: 24px;
}
.card {
    padding: 24px; background: #1e293b; border: 1px solid #334155;
    border-radius: 16px;
}
.label { color: #94a3b8; font-size: 13px; }
.value { font-size: clamp(30px, 8vw, 48px); font-weight: bold; margin-top: 16px; }
.unit { font-size: 18px; color: #94a3b8; }
.meta {
    margin-top: 24px; padding: 18px; background: #1e293b;
    border-radius: 12px; line-height: 2; color: #cbd5e1;
}
.footer { margin-top: 24px; color: #64748b; font-size: 12px; }
@media(max-width: 480px) { .grid { grid-template-columns: 1fr; } }
</style>
</head>
<body>
<div class="container">
    <h1>ESP32 Environment Monitor</h1>
    <p class="subtitle">DHT11 Temperature & Humidity</p>
    <span id="status" class="status offline">CONNECTING</span>
    <div class="grid">
        <div class="card">
            <div class="label">TEMPERATURE</div>
            <div class="value"><span id="temperature">--</span><span class="unit"> °C</span></div>
        </div>
        <div class="card">
            <div class="label">HUMIDITY</div>
            <div class="value"><span id="humidity">--</span><span class="unit"> %</span></div>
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
    <div class="footer">ESP32 NodeMCU-32 V1.3 | Refresh every 3 seconds</div>
</div>
<script>
async function updateDashboard() {
    try {
        const response = await fetch('/api/sensor', { cache: 'no-store' });
        if (!response.ok) throw new Error('HTTP ' + response.status);
        const data = await response.json();
        const status = document.getElementById('status');

        if (data.sensor_status === 'ok') {
            document.getElementById('temperature').textContent = data.temperature.toFixed(1);
            document.getElementById('humidity').textContent = data.humidity.toFixed(1);
            status.textContent = 'SENSOR ONLINE';
            status.className = 'status online';
        } else {
            status.textContent = 'SENSOR ERROR';
            status.className = 'status offline';
        }

        document.getElementById('wifi').textContent = data.wifi_connected ? 'Connected' : 'Disconnected';
        document.getElementById('ip').textContent = data.ip;
        document.getElementById('rssi').textContent = data.rssi + ' dBm';
        document.getElementById('success').textContent = data.successful_reads;
        document.getElementById('failed').textContent = data.failed_reads;
        document.getElementById('updated').textContent =
            data.last_read_seconds_ago >= 0 ? data.last_read_seconds_ago + ' seconds ago' : 'Never';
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

void handleRoot()
{
    server.send_P(200, "text/html; charset=utf-8", DASHBOARD_HTML);
}

void handleSensorAPI()
{
    if (sensorData == nullptr)
    {
        server.send(503, "application/json", "{\"error\":\"Sensor data unavailable\"}");
        return;
    }

    String json = "{";
    json += "\"device\":\"ESP32-NodeMCU-32-V1.3\",";
    json += "\"sensor\":\"DHT11\",";
    json += "\"sensor_status\":\"";
    json += sensorData->valid ? "ok" : "error";
    json += "\",";
    json += "\"temperature\":";
    json += sensorData->valid ? String(sensorData->temperature, 1) : "null";
    json += ",";
    json += "\"humidity\":";
    json += sensorData->valid ? String(sensorData->humidity, 1) : "null";
    json += ",";
    json += "\"wifi_connected\":";
    json += WiFi.isConnected() ? "true" : "false";
    json += ",";
    json += "\"ip\":\"";
    json += WiFi.isConnected() ? WiFi.localIP().toString() : "";
    json += "\",";
    json += "\"rssi\":";
    json += WiFi.isConnected() ? String(WiFi.RSSI()) : "0";
    json += ",";
    json += "\"successful_reads\":";
    json += String(sensorData->successfulReads);
    json += ",";
    json += "\"failed_reads\":";
    json += String(sensorData->failedReads);
    json += ",";
    json += "\"last_read_seconds_ago\":";
    json += sensorData->lastReadAt > 0
        ? String((millis() - sensorData->lastReadAt) / 1000)
        : "-1";
    json += "}";

    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", json);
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

    server.send(200, "application/json", json);
}

void handleNotFound()
{
    server.send(404, "application/json", "{\"error\":\"Not Found\"}");
}
} // namespace

void dashboardBegin(SensorData &data)
{
    sensorData = &data;

    server.on("/", HTTP_GET, handleRoot);
    server.on("/api/sensor", HTTP_GET, handleSensorAPI);
    server.on("/api/health", HTTP_GET, handleHealthAPI);
    server.onNotFound(handleNotFound);
    server.begin();

    Serial.println("[HTTP] Dashboard server started");
}

void dashboardHandleClient()
{
    server.handleClient();
}
