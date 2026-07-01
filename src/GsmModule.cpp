/**
 * @file    GsmModule.cpp
 * @brief   Implementation of the non-blocking SIM800L AT-command engine.
 */
#include "GsmModule.h"

#include <cstdio>

#include "Config.h"
#include "Logger.h"

void GsmModule::begin() {
    m_serial.begin(Config::GSM_BAUD, SERIAL_8N1,
                   Config::GSM_RX_PIN, Config::GSM_TX_PIN);
    m_response.reserve(RESPONSE_LIMIT);
    m_lineBuffer.reserve(64);

    if (Config::GSM_RST_PIN >= 0) {
        // Keep reset released; the SosController performs a soft wake via
        // "AT" autobaud sync instead of a disruptive hardware reset.
        pinMode(Config::GSM_RST_PIN, OUTPUT);
        digitalWrite(Config::GSM_RST_PIN, HIGH);
    }
    Logger::info("GSM UART%u up: RX=GPIO%d TX=GPIO%d @ %lu baud",
                 Config::GSM_UART_NUM, Config::GSM_RX_PIN, Config::GSM_TX_PIN,
                 static_cast<unsigned long>(Config::GSM_BAUD));
}

void GsmModule::update() {
    while (m_serial.available() > 0) {
        processIncomingByte(static_cast<char>(m_serial.read()));
    }
    resolvePendingCommand();
}

bool GsmModule::sendCommand(const char* cmd, const char* expect,
                            uint32_t timeoutMs) {
    if (isBusy()) {
        return false;
    }
    m_response = "";
    m_expect    = expect;
    m_timeoutMs = timeoutMs;
    m_sentAtMs  = millis();
    m_result    = CmdResult::Pending;

    m_serial.print(cmd);
    m_serial.print("\r\n");
    return true;
}

void GsmModule::expectResponse(const char* expect, uint32_t timeoutMs) {
    m_response  = "";
    m_expect    = expect;
    m_timeoutMs = timeoutMs;
    m_sentAtMs  = millis();
    m_result    = CmdResult::Pending;
}

void GsmModule::writeText(const String& text) {
    m_serial.print(text);
}

void GsmModule::writeByte(uint8_t b) {
    m_serial.write(b);
}

// ---------------------------------------------------------------------------
// RX processing
// ---------------------------------------------------------------------------

void GsmModule::processIncomingByte(char c) {
    // Bound the buffer so a chatty modem can never exhaust memory. The
    // in-flight matcher only needs the tail of the conversation anyway.
    if (m_response.length() >= RESPONSE_LIMIT) {
        m_response.remove(0, RESPONSE_LIMIT / 2);
    }
    m_response += c;

    // Assemble complete lines for unsolicited-result-code detection.
    if (c == '\n') {
        checkUrcLine(m_lineBuffer);
        m_lineBuffer = "";
    } else if (c != '\r') {
        if (m_lineBuffer.length() < 63) {
            m_lineBuffer += c;
        }
    }
}

void GsmModule::checkUrcLine(const String& line) {
    if (line == "NO CARRIER" || line == "BUSY" ||
        line == "NO ANSWER"  || line == "NO DIALTONE") {
        m_callDropped = true;
        Logger::info("Modem URC: %s", line.c_str());
    } else if (line.startsWith("UNDER-VOLTAGE")) {
        // Classic SIM800L symptom of an insufficient supply during TX bursts.
        Logger::warn("SIM800L reports %s — check battery/wiring", line.c_str());
    } else if (line == "RDY" || line == "+CFUN: 1") {
        // Boot banner: the modem just (re)started. Mid-sequence this means
        // a power brownout reset it — the controller's no-reply recovery
        // will re-run the bring-up.
        Logger::warn("SIM800L (re)booted — if unexpected, the supply is "
                     "sagging (needs 2 A bursts; add a >=1000 uF capacitor)");
    }
}

void GsmModule::resolvePendingCommand() {
    if (m_result != CmdResult::Pending) {
        return;
    }
    if (m_expect != nullptr && m_response.indexOf(m_expect) >= 0) {
        m_result = CmdResult::Ok;
        return;
    }
    if (m_response.indexOf("+CME ERROR") >= 0 ||
        m_response.indexOf("+CMS ERROR") >= 0 ||
        m_response.indexOf("\r\nERROR")  >= 0) {
        m_result = CmdResult::Error;
        return;
    }
    if (millis() - m_sentAtMs >= m_timeoutMs) {
        m_result = CmdResult::Timeout;
    }
}

// ---------------------------------------------------------------------------
// Response parsers
// ---------------------------------------------------------------------------

bool GsmModule::simReady() const {
    return m_response.indexOf("+CPIN: READY") >= 0;
}

bool GsmModule::networkRegistered() const {
    const int stat = cregStatus();
    return stat == 1 || stat == 5; // 1 = home network, 5 = roaming
}

int GsmModule::cregStatus() const {
    const int idx = m_response.indexOf("+CREG:");
    if (idx < 0) {
        return -1;
    }
    int mode = 0;
    int stat = 0;
    if (sscanf(m_response.c_str() + idx + 6, " %d,%d", &mode, &stat) != 2) {
        return -1;
    }
    return stat;
}

int GsmModule::signalCsq() const {
    const int idx = m_response.indexOf("+CSQ:");
    if (idx < 0) {
        return -1;
    }
    int rssi = 99;
    int ber  = 99;
    if (sscanf(m_response.c_str() + idx + 5, " %d,%d", &rssi, &ber) < 1) {
        return -1;
    }
    return (rssi >= 0 && rssi <= 31) ? rssi : -1;
}

int GsmModule::batteryMilliVolts() const {
    // +CBC: <charge status>,<percent>,<millivolts>
    const int idx = m_response.indexOf("+CBC:");
    if (idx < 0) {
        return -1;
    }
    int status = 0;
    int percent = 0;
    int mv = -1;
    if (sscanf(m_response.c_str() + idx + 5, " %d,%d,%d",
               &status, &percent, &mv) != 3) {
        return -1;
    }
    return mv;
}

bool GsmModule::smsAccepted() const {
    return m_response.indexOf("+CMGS:") >= 0;
}

bool GsmModule::hasActiveCall() const {
    // +CLCC: <id>,<dir>,<stat>,...   stat 0 = active (answered)
    int idx = m_response.indexOf("+CLCC:");
    while (idx >= 0) {
        int id   = 0;
        int dir  = 0;
        int stat = -1;
        if (sscanf(m_response.c_str() + idx + 6, " %d,%d,%d",
                   &id, &dir, &stat) == 3 && stat == 0) {
            return true;
        }
        idx = m_response.indexOf("+CLCC:", idx + 6);
    }
    return false;
}

bool GsmModule::hasCallInProgress() const {
    return m_response.indexOf("+CLCC:") >= 0;
}

bool GsmModule::consumeCallDropped() {
    const bool dropped = m_callDropped;
    m_callDropped      = false;
    return dropped;
}
