/**
 * @file    GpsModule.h
 * @brief   NEO-7M GPS receiver wrapper built on TinyGPSPlus.
 *
 * The receiver is permanently powered from 3.3 V; this class continuously
 * feeds NMEA bytes into the parser so a fix is often already available the
 * moment an SOS is triggered.
 */
#pragma once

#include <Arduino.h>
#include <TinyGPS++.h>

/** Immutable snapshot of one position solution. */
struct GpsFix {
    bool    valid       = false;
    double  latitude    = 0.0;
    double  longitude   = 0.0;
    float   speedKmph   = 0.0f;
    float   altitudeM   = 0.0f;
    float   hdop        = 0.0f;
    uint8_t satellites  = 0;
    char    utcTime[12] = "--:--:--";
};

class GpsModule {
public:
    explicit GpsModule(HardwareSerial& serial) : m_serial(serial) {}

    GpsModule(const GpsModule&)            = delete;
    GpsModule& operator=(const GpsModule&) = delete;

    /** Open the GPS UART. Call once from setup(). */
    void begin();

    /** Drain the UART into the NMEA parser; call every loop() iteration. */
    void update();

    /**
     * True when the current solution passes all quality gates:
     * fresh sentence, enough satellites, acceptable HDOP.
     */
    bool hasValidFix() const;

    /** Capture the current solution (valid flag mirrors hasValidFix()). */
    GpsFix snapshot() const;

    /** Satellites currently used in the solution (0 if unknown). */
    uint8_t satellitesInUse() const;

    /** Total NMEA characters parsed — useful to detect a wiring fault. */
    uint32_t charsProcessed() const;

    /** NMEA sentences that carried a position fix. */
    uint32_t sentencesWithFix() const;

    /** Corrupted sentences — nonzero with chars flowing = baud/noise fault. */
    uint32_t failedChecksums() const;

    /** Mirror every raw NMEA byte to the debug console (console cmd "raw"). */
    void setRawEcho(bool enabled) { m_rawEcho = enabled; }
    bool rawEcho() const { return m_rawEcho; }

private:
    HardwareSerial& m_serial;
    TinyGPSPlus     m_gps;
    uint32_t        m_beginMs      = 0;
    bool            m_rawEcho      = false;
    bool            m_healthWarned = false;
};
