/**
 * @file    Settings.h
 * @brief   Persistent runtime settings stored in NVS (Preferences).
 *
 * Keeps the emergency phone number and a lifetime SOS counter across power
 * cycles, so the contact can be changed over the serial console without
 * reflashing the firmware.
 */
#pragma once

#include <Arduino.h>
#include <Preferences.h>

class Settings {
public:
    /** Open the NVS namespace and load stored values. */
    void begin();

    /** Emergency contact in E.164 format ("+998..."). */
    const String& emergencyNumber() const { return m_emergencyNumber; }

    /**
     * Validate and persist a new emergency contact.
     * @return false when the number is not a plausible E.164 string.
     */
    bool setEmergencyNumber(const String& number);

    /** Increment and persist the lifetime SOS activation counter. */
    uint32_t incrementSosCounter();

private:
    Preferences m_prefs;
    String      m_emergencyNumber;
};
