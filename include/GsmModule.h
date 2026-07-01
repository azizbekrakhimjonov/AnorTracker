/**
 * @file    GsmModule.h
 * @brief   Non-blocking AT-command engine for the SIM800L modem.
 *
 * Design: one command may be "in flight" at a time. sendCommand() writes the
 * command and arms a matcher; update() (called from loop()) accumulates the
 * modem's reply and resolves the command to Ok / Error / Timeout — no
 * delay() anywhere. Unsolicited result codes such as NO CARRIER are detected
 * on complete lines at any time, including between commands.
 */
#pragma once

#include <Arduino.h>

class GsmModule {
public:
    enum class CmdResult : uint8_t {
        None,     ///< no command issued yet
        Pending,  ///< waiting for the modem
        Ok,       ///< expected token received
        Error,    ///< modem replied ERROR / +CME ERROR / +CMS ERROR
        Timeout,  ///< no conclusive reply within the deadline
    };

    explicit GsmModule(HardwareSerial& serial) : m_serial(serial) {}

    GsmModule(const GsmModule&)            = delete;
    GsmModule& operator=(const GsmModule&) = delete;

    /** Open the modem UART (and the reset line, when wired). */
    void begin();

    /** Pump RX bytes, resolve the in-flight command, detect URCs. */
    void update();

    // --- Asynchronous command interface ------------------------------------

    /**
     * Send an AT command and arm the response matcher.
     * @param cmd        command without trailing CR/LF
     * @param expect     token that resolves the command as Ok (e.g. "OK", ">")
     * @param timeoutMs  deadline for a conclusive reply
     * @return false when another command is still in flight
     */
    bool sendCommand(const char* cmd, const char* expect = "OK",
                     uint32_t timeoutMs = 5000);

    /**
     * Arm the matcher without sending anything — used to await the +CMGS
     * confirmation after the SMS body has been written.
     */
    void expectResponse(const char* expect, uint32_t timeoutMs);

    /** Write raw text (SMS body). Does not touch the matcher. */
    void writeText(const String& text);

    /** Write a single control byte (Ctrl+Z = 0x1A submit, ESC = 0x1B abort). */
    void writeByte(uint8_t b);

    bool             isBusy() const { return m_result == CmdResult::Pending; }
    CmdResult        result() const { return m_result; }
    const String&    response() const { return m_response; }

    // --- Parsers over the last completed response ---------------------------

    /** AT+CPIN?  ->  "+CPIN: READY" present. */
    bool simReady() const;

    /** AT+CREG?  ->  registered home (1) or roaming (5). */
    bool networkRegistered() const;

    /**
     * AT+CREG?  ->  raw <stat> value, -1 when unparsable.
     * 0 = idle (not searching!), 1 = registered, 2 = searching,
     * 3 = registration denied, 4 = unknown, 5 = roaming.
     */
    int cregStatus() const;

    /** AT+CSQ    ->  RSSI index 0..31, or -1 when unknown (99) / unparsable. */
    int signalCsq() const;

    /** AT+CBC    ->  modem's own VBAT measurement in millivolts, -1 on fail. */
    int batteryMilliVolts() const;

    /** AT+CMGS   ->  "+CMGS: <ref>" message reference received. */
    bool smsAccepted() const;

    /** AT+CLCC   ->  at least one call entry with stat==0 (active/answered). */
    bool hasActiveCall() const;

    /** AT+CLCC   ->  any call entry present (dialing/alerting/active/...). */
    bool hasCallInProgress() const;

    // --- Unsolicited result codes -------------------------------------------

    /**
     * True once when NO CARRIER / BUSY / NO ANSWER / NO DIALTONE was seen
     * since the last consume. Cleared by this call.
     */
    bool consumeCallDropped();

private:
    void processIncomingByte(char c);
    void checkUrcLine(const String& line);
    void resolvePendingCommand();

    static constexpr size_t RESPONSE_LIMIT = 2048;

    HardwareSerial& m_serial;
    String          m_response;      ///< accumulated reply of current command
    String          m_lineBuffer;    ///< current partial line for URC scan
    const char*     m_expect     = nullptr;
    uint32_t        m_sentAtMs   = 0;
    uint32_t        m_timeoutMs  = 0;
    CmdResult       m_result     = CmdResult::None;
    bool            m_callDropped = false;
};
