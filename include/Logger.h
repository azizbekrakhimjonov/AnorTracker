/**
 * @file    Logger.h
 * @brief   Timestamped, levelled serial logging.
 *
 * Every subsystem logs through this façade so output stays uniform:
 *   [   12345 ms] [INFO ] Network OK (CSQ=21, -71 dBm)
 */
#pragma once

#include <Arduino.h>

namespace Logger {

/** Initialise the USB debug port. Call once from setup(). */
void begin(uint32_t baud);

/** Informational progress messages ("SMS Sent", "GPS Fixed", ...). */
void info(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

/** Recoverable problems — a retry will follow. */
void warn(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

/** Unrecoverable step failures (the system still never crashes). */
void error(const char* fmt, ...) __attribute__((format(printf, 1, 2)));

} // namespace Logger
