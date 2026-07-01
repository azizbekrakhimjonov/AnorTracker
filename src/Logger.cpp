/**
 * @file    Logger.cpp
 * @brief   Implementation of the serial logging façade.
 */
#include "Logger.h"

#include <cstdarg>
#include <cstdio>

namespace Logger {
namespace {

constexpr size_t LINE_BUFFER_SIZE = 192;

void printLine(const char* level, const char* fmt, va_list args) {
    char body[LINE_BUFFER_SIZE];
    vsnprintf(body, sizeof(body), fmt, args);
    Serial.printf("[%8lu ms] [%s] %s\r\n",
                  static_cast<unsigned long>(millis()), level, body);
}

} // namespace

void begin(uint32_t baud) {
    Serial.begin(baud);
    Serial.println();
    Serial.println(F("============================================"));
    Serial.println(F(" AnorTracker — ESP32 Child SOS Tracker"));
    Serial.println(F("============================================"));
}

void info(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    printLine("INFO ", fmt, args);
    va_end(args);
}

void warn(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    printLine("WARN ", fmt, args);
    va_end(args);
}

void error(const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    printLine("ERROR", fmt, args);
    va_end(args);
}

} // namespace Logger
