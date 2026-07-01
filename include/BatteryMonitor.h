/**
 * @file    BatteryMonitor.h
 * @brief   Li-Ion battery voltage / state-of-charge monitor.
 *
 * Samples the ADC through a 1:2 resistor divider, applies exponential
 * smoothing and maps the cell voltage onto a Li-Ion discharge curve.
 * Fully non-blocking: update() self-schedules with millis().
 */
#pragma once

#include <Arduino.h>

class BatteryMonitor {
public:
    /** Configure the ADC pin and take the first reading. */
    void begin();

    /** Periodic re-sampling; call every loop() iteration. */
    void update();

    /** Smoothed cell voltage in volts. */
    float voltage() const { return m_voltage; }

    /** Estimated state of charge, 0–100 %. */
    uint8_t percent() const;

    /**
     * True when the reading is a plausible Li-Ion voltage. A floating or
     * unwired divider reads far below 2.5 V — in that case percent() is
     * meaningless and callers should report "n/a" instead.
     */
    bool senseConnected() const { return m_voltage >= 2.5f; }

private:
    float sampleVoltage() const;

    float    m_voltage      = 0.0f;
    uint32_t m_lastSampleMs = 0;
};
