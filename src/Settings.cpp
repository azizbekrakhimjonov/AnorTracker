/**
 * @file    Settings.cpp
 * @brief   Implementation of NVS-backed persistent settings.
 */
#include "Settings.h"

#include "Config.h"
#include "Logger.h"
#include "Utils.h"

namespace {
constexpr const char* NVS_NAMESPACE   = "anortracker";
constexpr const char* KEY_PHONE       = "phone";
constexpr const char* KEY_SOS_COUNTER = "sosCount";
} // namespace

void Settings::begin() {
    m_prefs.begin(NVS_NAMESPACE, /*readOnly=*/false);
    // isKey() guards avoid the core's NOT_FOUND error log on a fresh NVS.
    m_emergencyNumber = m_prefs.isKey(KEY_PHONE)
        ? m_prefs.getString(KEY_PHONE, Config::DEFAULT_EMERGENCY_NUMBER)
        : String(Config::DEFAULT_EMERGENCY_NUMBER);

    if (!Utils::isValidPhoneNumber(m_emergencyNumber)) {
        Logger::warn("Stored emergency number invalid — reverting to default");
        m_emergencyNumber = Config::DEFAULT_EMERGENCY_NUMBER;
    }
    const uint32_t count =
        m_prefs.isKey(KEY_SOS_COUNTER) ? m_prefs.getUInt(KEY_SOS_COUNTER, 0)
                                       : 0;
    Logger::info("Emergency contact: %s (lifetime SOS count: %lu)",
                 m_emergencyNumber.c_str(),
                 static_cast<unsigned long>(count));
}

bool Settings::setEmergencyNumber(const String& number) {
    if (!Utils::isValidPhoneNumber(number)) {
        Logger::error("Rejected emergency number '%s' — expected +<digits>",
                      number.c_str());
        return false;
    }
    m_emergencyNumber = number;
    m_prefs.putString(KEY_PHONE, m_emergencyNumber);
    Logger::info("Emergency contact updated to %s (persisted)",
                 m_emergencyNumber.c_str());
    return true;
}

uint32_t Settings::incrementSosCounter() {
    const uint32_t count =
        (m_prefs.isKey(KEY_SOS_COUNTER) ? m_prefs.getUInt(KEY_SOS_COUNTER, 0)
                                        : 0) + 1;
    m_prefs.putUInt(KEY_SOS_COUNTER, count);
    return count;
}
