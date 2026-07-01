/**
 * @file    main.cpp
 * @brief   AnorTracker — ESP32 Child SOS Tracker composition root.
 *
 * Hardware:
 *   MCU     ESP32-WROOM-32
 *   GSM     SIM800L      UART2 (SIM TX->GPIO16, SIM RX->GPIO17), own 3.7 V cell
 *   GPS     NEO-7M       UART1 receive-only (GPS TX->GPIO4), 3.3 V
 *                        (GPS RX left unconnected — GPIO2 is a boot strap)
 *   Button  GPIO15 -> button -> GND (INPUT_PULLUP, 2 s hold = SOS)
 *   Mic     KY-037 AO -> SIM800L MIC+ (analog path, no MCU involvement)
 *   Battery divider -> GPIO34 (ADC1)
 *
 * main.cpp only wires the modules together; all behaviour lives in the
 * dedicated classes. The loop is fully cooperative — no delay() anywhere.
 */
#include <Arduino.h>

#include "BatteryMonitor.h"
#include "Config.h"
#include "GpsModule.h"
#include "GsmModule.h"
#include "Logger.h"
#include "Settings.h"
#include "SosButton.h"
#include "SosController.h"

// ---------------------------------------------------------------------------
// Module instances
// ---------------------------------------------------------------------------
namespace {

HardwareSerial gsmSerial(Config::GSM_UART_NUM);
HardwareSerial gpsSerial(Config::GPS_UART_NUM);

GsmModule      gsm(gsmSerial);
GpsModule      gps(gpsSerial);
BatteryMonitor battery;
SosButton      sosButton;
Settings       settings;
SosController  controller(gsm, gps, battery, settings);

/**
 * Minimal maintenance console on the USB serial port.
 *   num +99890XXXXXXX   set + persist the emergency contact
 *   status              print battery / GPS / state summary
 *   gps                 print GPS parser statistics (wiring diagnosis)
 *   raw                 toggle live raw NMEA echo to this console
 *   sos                 trigger the SOS sequence manually (testing)
 */
void handleSerialConsole() {
    static String line;

    while (Serial.available() > 0) {
        const char c = static_cast<char>(Serial.read());
        if (c == '\n' || c == '\r') {
            line.trim();
            if (line.length() == 0) {
                continue;
            }
            if (line.startsWith("num ")) {
                settings.setEmergencyNumber(line.substring(4));
            } else if (line == "status") {
                const GpsFix fix = gps.snapshot();
                Logger::info("STATUS: battery=%.2fV (%u%%), GPS fix=%s "
                             "(sats=%u), SOS active=%s, contact=%s",
                             static_cast<double>(battery.voltage()),
                             battery.percent(),
                             fix.valid ? "YES" : "NO",
                             gps.satellitesInUse(),
                             controller.isActive() ? "YES" : "NO",
                             settings.emergencyNumber().c_str());
            } else if (line == "gps") {
                const GpsFix fix = gps.snapshot();
                Logger::info("GPS: chars=%lu fix-sentences=%lu "
                             "bad-checksums=%lu sats=%u fix=%s",
                             static_cast<unsigned long>(gps.charsProcessed()),
                             static_cast<unsigned long>(gps.sentencesWithFix()),
                             static_cast<unsigned long>(gps.failedChecksums()),
                             gps.satellitesInUse(),
                             fix.valid ? "YES" : "NO");
                if (fix.valid) {
                    Logger::info("GPS position: %.6f, %.6f (hdop=%.1f, %s UTC)",
                                 fix.latitude, fix.longitude,
                                 static_cast<double>(fix.hdop), fix.utcTime);
                } else if (gps.charsProcessed() == 0) {
                    Logger::warn("chars=0 -> no data reaches GPIO%d: check "
                                 "GPS TX wire, 3.3V and GND",
                                 Config::GPS_RX_PIN);
                } else if (gps.failedChecksums() > 10 &&
                           gps.sentencesWithFix() == 0) {
                    Logger::warn("data is corrupt -> wrong baud or noise");
                } else {
                    Logger::info("data OK, still searching for satellites — "
                                 "needs open sky, cold start takes 1-5 min");
                }
            } else if (line == "raw") {
                gps.setRawEcho(!gps.rawEcho());
                Logger::info("Raw NMEA echo %s",
                             gps.rawEcho() ? "ON — expect $GP... lines"
                                           : "OFF");
            } else if (line == "sos") {
                Logger::info("Manual SOS trigger via console");
                controller.trigger();
            } else {
                Logger::warn("Unknown command '%s' — try: num <+E164> | "
                             "status | gps | raw | sos", line.c_str());
            }
            line = "";
        } else if (line.length() < 64) {
            line += c;
        }
    }
}

} // namespace

// ---------------------------------------------------------------------------
// Arduino entry points
// ---------------------------------------------------------------------------

void setup() {
    Logger::begin(Config::DEBUG_BAUD);

    settings.begin();
    battery.begin();
    sosButton.begin();
    gps.begin();      // GPS is always powered: fix acquisition starts now
    gsm.begin();
    controller.begin();

    if (Config::BUTTON_LONG_PRESS_MS == 0) {
        Logger::info("Boot complete — battery %.2f V (%u%%). Press the SOS "
                     "button to raise the alarm.",
                     static_cast<double>(battery.voltage()),
                     battery.percent());
    } else {
        Logger::info("Boot complete — battery %.2f V (%u%%). Hold the SOS "
                     "button for %lu ms to raise the alarm.",
                     static_cast<double>(battery.voltage()), battery.percent(),
                     static_cast<unsigned long>(Config::BUTTON_LONG_PRESS_MS));
    }
}

void loop() {
    // Cooperative scheduling: every module gets one non-blocking slice.
    sosButton.update();
    gps.update();
    gsm.update();
    battery.update();
    controller.update();
    handleSerialConsole();

    if (sosButton.consumeLongPress()) {
        controller.trigger();
    }
}
