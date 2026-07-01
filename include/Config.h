/**
 * @file    Config.h
 * @brief   Central compile-time configuration for the AnorTracker SOS device.
 *
 * Every pin assignment, timing constant and threshold lives here so that
 * hardware revisions never require touching application logic.
 */
#pragma once

#include <Arduino.h>

namespace Config {

// ---------------------------------------------------------------------------
// Debug serial (USB)
// ---------------------------------------------------------------------------
constexpr uint32_t DEBUG_BAUD = 115200;

// ---------------------------------------------------------------------------
// SIM800L GSM modem — UART2
//   SIM800L TX -> GPIO16 (ESP32 RX2)
//   SIM800L RX -> GPIO17 (ESP32 TX2)
//   Powered from a separate 3.7 V Li-Ion cell, common GND with the ESP32.
// ---------------------------------------------------------------------------
constexpr uint8_t  GSM_UART_NUM = 2;
constexpr int8_t   GSM_RX_PIN   = 16;   // ESP32 side (connects to SIM800L TX)
constexpr int8_t   GSM_TX_PIN   = 17;   // ESP32 side (connects to SIM800L RX)
constexpr uint32_t GSM_BAUD     = 115200; // SIM800L autobauds on first "AT"

// SIM800L RST / DTR / RI are physically available but not wired to GPIOs in
// the current hardware revision. Set to a valid GPIO when they get connected;
// -1 means "not connected" and the related code paths are skipped.
constexpr int8_t GSM_RST_PIN = -1;
constexpr int8_t GSM_DTR_PIN = -1;
constexpr int8_t GSM_RI_PIN  = -1;

// ---------------------------------------------------------------------------
// NEO-7M GPS — UART1
//   GPS TX -> GPIO4 (ESP32 RX1)
//   GPS RX -> NOT CONNECTED (see below)
//   GPS is powered directly from 3.3 V (always on, no enable pin).
//
// IMPORTANT: do NOT wire GPS RX to GPIO2. GPIO2 is an ESP32 boot-strapping
// pin — the GPS module pulls it high at reset, which blocks the serial
// bootloader ("Wrong boot mode detected" on upload). The firmware only
// reads NMEA from the receiver and never configures it, so its RX line is
// simply left unconnected (GPS_TX_PIN = -1 keeps the UART TX unassigned).
// ---------------------------------------------------------------------------
constexpr uint8_t  GPS_UART_NUM = 1;
constexpr int8_t   GPS_RX_PIN   = 4;    // ESP32 side (connects to GPS TX)
constexpr int8_t   GPS_TX_PIN   = -1;   // unused — never wire to GPIO2!
constexpr uint32_t GPS_BAUD     = 9600; // NEO-7M factory default

// Fix quality gates: a fix is only trusted when fresh and geometrically sane.
constexpr uint32_t GPS_FIX_MAX_AGE_MS   = 3000;  // NMEA sentence freshness
constexpr uint8_t  GPS_MIN_SATELLITES   = 4;     // minimum for a 3D solution
constexpr float    GPS_MAX_HDOP         = 5.0f;  // reject poor-geometry fixes

// ---------------------------------------------------------------------------
// SOS button — GPIO15 -> button -> GND, internal pull-up
// ---------------------------------------------------------------------------
constexpr int8_t   SOS_BUTTON_PIN     = 15;
constexpr uint32_t BUTTON_DEBOUNCE_MS = 50;    // software debounce window
// Hold time required to fire the SOS. 0 = a single (debounced) press
// triggers immediately; raise to e.g. 2000 to require a deliberate hold.
constexpr uint32_t BUTTON_LONG_PRESS_MS = 0;

// ---------------------------------------------------------------------------
// Battery measurement
//   Battery+ -> 100 kΩ -> GPIO34 -> 100 kΩ -> GND  (1:2 divider)
//   GPIO34 is input-only and ADC1 — safe to sample while WiFi/BT are off.
// ---------------------------------------------------------------------------
constexpr int8_t   BATTERY_ADC_PIN        = 34;
constexpr float    BATTERY_DIVIDER_RATIO  = 2.0f;
constexpr uint8_t  BATTERY_SAMPLES        = 16;    // per averaged reading
constexpr uint32_t BATTERY_SAMPLE_PERIOD_MS = 5000;

// ---------------------------------------------------------------------------
// SOS sequence timing / retry policy
// ---------------------------------------------------------------------------
constexpr uint32_t GPS_FIX_TIMEOUT_MS     = 120000; // per acquisition attempt
constexpr uint8_t  GPS_MAX_ATTEMPTS       = 3;      // then alert without fix

constexpr uint8_t  MODEM_SYNC_MAX_ATTEMPTS = 20;    // "AT" handshake retries
constexpr uint8_t  SIM_MAX_ATTEMPTS        = 15;    // AT+CPIN? retries
constexpr int      SIGNAL_MIN_CSQ          = 5;     // ≈ -103 dBm floor

constexpr uint8_t  SMS_MAX_ATTEMPTS  = 5;
constexpr uint8_t  CALL_MAX_ATTEMPTS = 3;

constexpr uint32_t RETRY_DELAY_MS          = 3000;  // pause between retries
constexpr uint32_t NET_POLL_DELAY_MS       = 2000;  // AT+CREG? poll interval
constexpr uint32_t CALL_POLL_INTERVAL_MS   = 2000;  // AT+CLCC poll interval
constexpr uint32_t CALL_ANSWER_TIMEOUT_MS  = 60000; // give up ringing after
constexpr uint32_t CALL_MAX_DURATION_MS    = 180000;// configurable talk time
constexpr uint32_t COOLDOWN_MS             = 15000; // re-arm delay after SOS

// ---------------------------------------------------------------------------
// Emergency contact (default — override at runtime via serial "num +998...",
// persisted in NVS through the Settings class)
// ---------------------------------------------------------------------------
constexpr const char* DEFAULT_EMERGENCY_NUMBER = "+998932608005";

// Single-SMS payload limit in GSM-7 text mode. The composed message is kept
// below this so the SIM800L never silently drops the alert.
constexpr size_t SMS_MAX_LENGTH = 158;

} // namespace Config
