/**
 * @file    GpsModule.cpp
 * @brief   Implementation of the NEO-7M GPS wrapper.
 */
#include "GpsModule.h"

#include <cstdio>

#include "Config.h"
#include "Logger.h"

void GpsModule::begin() {
    // TX pin -1 = receive-only UART; the NEO-7M is never written to and
    // its RX line must stay off the GPIO2 boot-strap pin.
    m_serial.begin(Config::GPS_BAUD, SERIAL_8N1,
                   Config::GPS_RX_PIN, Config::GPS_TX_PIN);
    m_beginMs = millis();
    Logger::info("GPS UART%u up (receive-only): RX=GPIO%d @ %lu baud",
                 Config::GPS_UART_NUM, Config::GPS_RX_PIN,
                 static_cast<unsigned long>(Config::GPS_BAUD));
}

void GpsModule::update() {
    while (m_serial.available() > 0) {
        const char c = static_cast<char>(m_serial.read());
        if (m_rawEcho) {
            Serial.write(c); // live NMEA passthrough for bench diagnosis
        }
        m_gps.encode(c);
    }

    // One-time wiring health check: a live NEO-7M streams NMEA within a
    // second of power-up, so 10 s of silence means a hardware fault.
    if (!m_healthWarned && millis() - m_beginMs > 10000 &&
        charsProcessed() == 0) {
        m_healthWarned = true;
        Logger::warn("GPS HEALTH: 0 bytes in 10 s — check (1) GPS TX -> "
                     "GPIO%d wire, (2) GPS VCC=3.3V and GND, (3) the GPS "
                     "power LED. Console cmd 'raw' shows the live stream.",
                     Config::GPS_RX_PIN);
    }
}

bool GpsModule::hasValidFix() const {
    // TinyGPSPlus getters are logically const; the library does not mark
    // them as such, hence the cast.
    auto& gps = const_cast<TinyGPSPlus&>(m_gps);

    if (!gps.location.isValid() ||
        gps.location.age() > Config::GPS_FIX_MAX_AGE_MS) {
        return false;
    }
    if (gps.satellites.isValid() &&
        gps.satellites.value() < Config::GPS_MIN_SATELLITES) {
        return false;
    }
    if (gps.hdop.isValid() &&
        static_cast<float>(gps.hdop.hdop()) > Config::GPS_MAX_HDOP) {
        return false;
    }
    return true;
}

GpsFix GpsModule::snapshot() const {
    auto&  gps = const_cast<TinyGPSPlus&>(m_gps);
    GpsFix fix;

    fix.valid = hasValidFix();
    if (!fix.valid) {
        return fix;
    }

    fix.latitude   = gps.location.lat();
    fix.longitude  = gps.location.lng();
    fix.speedKmph  = gps.speed.isValid()
                         ? static_cast<float>(gps.speed.kmph()) : 0.0f;
    fix.altitudeM  = gps.altitude.isValid()
                         ? static_cast<float>(gps.altitude.meters()) : 0.0f;
    fix.hdop       = gps.hdop.isValid()
                         ? static_cast<float>(gps.hdop.hdop()) : 0.0f;
    fix.satellites = gps.satellites.isValid()
                         ? static_cast<uint8_t>(gps.satellites.value()) : 0;

    if (gps.time.isValid()) {
        snprintf(fix.utcTime, sizeof(fix.utcTime), "%02u:%02u:%02u",
                 gps.time.hour(), gps.time.minute(), gps.time.second());
    }
    return fix;
}

uint8_t GpsModule::satellitesInUse() const {
    auto& gps = const_cast<TinyGPSPlus&>(m_gps);
    return gps.satellites.isValid()
               ? static_cast<uint8_t>(gps.satellites.value()) : 0;
}

uint32_t GpsModule::charsProcessed() const {
    return const_cast<TinyGPSPlus&>(m_gps).charsProcessed();
}

uint32_t GpsModule::sentencesWithFix() const {
    return const_cast<TinyGPSPlus&>(m_gps).sentencesWithFix();
}

uint32_t GpsModule::failedChecksums() const {
    return const_cast<TinyGPSPlus&>(m_gps).failedChecksum();
}
