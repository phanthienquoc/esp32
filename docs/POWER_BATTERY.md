# ESP32 18650 Battery / Deep Sleep Profile

## Default behavior

The default firmware profile is battery-first:

1. Boot or timer wake.
2. Initialize DHT11 and wait 250 ms for stabilization.
3. Read temperature and humidity once.
4. Keep Wi-Fi, HTTP server, ArduinoOTA and the normal polling loop off.
5. Enter timer deep sleep for 300 seconds.

The RTC wake counter survives timer deep-sleep cycles. If HTTPS OTA credentials
and a CA certificate are configured, the device checks the OTA manifest every
288 wakes (24 hours at a five-minute interval). Wi-Fi is enabled only for that
check and is switched off before sleeping. ArduinoOTA is intentionally disabled
in this profile because it requires the device to remain reachable.

## Force the dashboard to stay online

In the local, ignored .env file, set:

    DASHBOARD_FORCE_ON=1

This overrides the battery Deep Sleep branch at build time. The ESP32 then
connects to Wi-Fi, starts the HTTP dashboard and keeps servicing it in the
normal loop. Open http://<ESP32-IP>/ from a device on the same network.

Set DASHBOARD_FORCE_ON=0 (or omit it) to return to the default battery Deep
Sleep profile. Rebuild and flash the firmware after changing this setting;
changing .env alone does not change a device that is already running.

Force-on mode consumes substantially more power because Wi-Fi and the
WebServer remain active. It is intended for USB-powered operation or testing,
not for maximizing 18650 runtime.

## Important current limitation

This repository does not currently define a sensor telemetry endpoint or a
persistent measurement store. In battery mode, measurements are printed to
serial during the short wake window; they are not uploaded to a dashboard and
the local WebServer is unavailable while the device sleeps. Add a documented
backend/API contract before implementing periodic sensor uploads.

## 18650 power hardware

- Never connect a bare 18650 cell directly to the ESP32 3V3 pin: a fully charged
  cell reaches 4.2 V and can damage the ESP32.
- Use a protected cell or a proper 1S charger/protection circuit, plus an
  efficient regulated 3.3 V buck-boost supply sized for ESP32 Wi-Fi peak current.
- Feed a regulated 3.3 V rail to the board's 3V3 input only when the board
  documentation confirms that path; do not simultaneously feed USB/5V.
- The common ESP32 DevKit/NodeMCU board regulator, USB-UART bridge and power LED
  can dominate deep-sleep current. For long battery life, measure the complete
  assembled board; a low-power ESP32 module/custom carrier may be required.
- Power the DHT11 from the switched/regulated 3.3 V rail. If it is powered
  continuously, its own current remains part of the sleep budget.

## Validation

Build with pio run -e nodemcu32, then measure current at the battery input
with a meter capable of capturing short Wi-Fi peaks and low deep-sleep current.
Record awake current, sleep current, wake duration and daily average. Runtime
cannot be estimated reliably from the cell's mAh rating alone without these
measurements.
