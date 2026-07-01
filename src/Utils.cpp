/**
 * @file    Utils.cpp
 * @brief   Implementation of shared helper functions.
 */
#include "Utils.h"

namespace Utils {

String googleMapsLink(double latitude, double longitude) {
    String link;
    link.reserve(48);
    link += "https://maps.google.com/?q=";
    link += String(latitude, 6);
    link += ',';
    link += String(longitude, 6);
    return link;
}

int csqToDbm(int csq) {
    if (csq < 0 || csq > 31) {
        return 0; // 99 = not known / not detectable
    }
    // 3GPP TS 27.007: 0 => -113 dBm, 31 => -51 dBm, 2 dBm per step.
    return -113 + 2 * csq;
}

bool isValidPhoneNumber(const String& number) {
    if (number.length() < 8 || number.length() > 16 || number[0] != '+') {
        return false;
    }
    for (size_t i = 1; i < number.length(); ++i) {
        if (!isDigit(number[i])) {
            return false;
        }
    }
    return true;
}

} // namespace Utils
