/**
 * @file    BatteryMonitor.cpp
 * @brief   Implementation of the Li-Ion battery monitor.
 */
#include "BatteryMonitor.h"

#include "Config.h"
#include "Logger.h"

namespace {

/** One point on the Li-Ion open-circuit-voltage discharge curve. */
struct SocPoint {
    float   voltage;
    uint8_t percent;
};

/** Typical 1S Li-Ion discharge curve, highest voltage first. */
constexpr SocPoint SOC_CURVE[] = {
    {4.20f, 100}, {4.06f, 90}, {3.98f, 80}, {3.92f, 70},
    {3.87f, 60},  {3.82f, 50}, {3.79f, 40}, {3.77f, 30},
    {3.74f, 20},  {3.68f, 10}, {3.45f, 5},  {3.00f, 0},
};
constexpr size_t SOC_POINTS = sizeof(SOC_CURVE) / sizeof(SOC_CURVE[0]);

} // namespace

void BatteryMonitor::begin() {
    pinMode(Config::BATTERY_ADC_PIN, INPUT);
    // 11 dB attenuation extends the usable ADC range to ~3.1 V at the pin,
    // which covers 4.2 V behind the 1:2 divider.
    analogSetPinAttenuation(Config::BATTERY_ADC_PIN, ADC_11db);
    m_voltage      = sampleVoltage();
    m_lastSampleMs = millis();

    if (!senseConnected()) {
        Logger::warn("Battery sense reads %.2f V — divider on GPIO%d looks "
                     "unwired/floating; SMS will report battery as n/a",
                     static_cast<double>(m_voltage), Config::BATTERY_ADC_PIN);
    }
}

void BatteryMonitor::update() {
    const uint32_t now = millis();
    if (now - m_lastSampleMs < Config::BATTERY_SAMPLE_PERIOD_MS) {
        return;
    }
    m_lastSampleMs = now;
    // Exponential smoothing rejects load spikes from GSM TX bursts.
    m_voltage = 0.8f * m_voltage + 0.2f * sampleVoltage();
}

uint8_t BatteryMonitor::percent() const {
    const float v = m_voltage;
    if (v >= SOC_CURVE[0].voltage) {
        return 100;
    }
    if (v <= SOC_CURVE[SOC_POINTS - 1].voltage) {
        return 0;
    }
    // Linear interpolation between the two neighbouring curve points.
    for (size_t i = 1; i < SOC_POINTS; ++i) {
        if (v >= SOC_CURVE[i].voltage) {
            const SocPoint& hi = SOC_CURVE[i - 1];
            const SocPoint& lo = SOC_CURVE[i];
            const float span   = hi.voltage - lo.voltage;
            const float frac   = (v - lo.voltage) / span;
            return lo.percent +
                   static_cast<uint8_t>(frac * (hi.percent - lo.percent) + 0.5f);
        }
    }
    return 0;
}

float BatteryMonitor::sampleVoltage() const {
    // analogReadMilliVolts() applies the factory eFuse ADC calibration.
    uint32_t sumMv = 0;
    for (uint8_t i = 0; i < Config::BATTERY_SAMPLES; ++i) {
        sumMv += analogReadMilliVolts(Config::BATTERY_ADC_PIN);
    }
    const float pinVolts = (sumMv / Config::BATTERY_SAMPLES) / 1000.0f;
    return pinVolts * Config::BATTERY_DIVIDER_RATIO;
}
