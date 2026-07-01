/**
 * @file    Utils.h
 * @brief   Small shared helper functions.
 */
#pragma once

#include <Arduino.h>

namespace Utils {

/** Build a clickable Google Maps link: https://maps.google.com/?q=LAT,LON */
String googleMapsLink(double latitude, double longitude);

/**
 * Convert a SIM800L +CSQ RSSI index (0..31) to dBm.
 * Returns 0 for the "unknown" value 99.
 */
int csqToDbm(int csq);

/** True when the string looks like an E.164 phone number ("+9989...") . */
bool isValidPhoneNumber(const String& number);

} // namespace Utils
