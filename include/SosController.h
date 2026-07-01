/**
 * @file    SosController.h
 * @brief   Emergency-sequence state machine.
 *
 * Orchestrates the full SOS flow after a confirmed 2-second button hold.
 * ALERT-FIRST policy: the SMS and the voice call go out IMMEDIATELY after
 * the network is up — the sequence never waits for GPS. If no fix was
 * available for the first SMS, a follow-up location SMS is sent as soon
 * as the receiver produces one.
 *
 *   ModemSync    — wake / autobaud-sync the SIM800L        (STEP 1)
 *   ModemInit    — echo off, text mode, mic gain, ...
 *   SimCheck     — AT+CPIN?  must report READY             (STEP 2)
 *   NetworkCheck — AT+CREG?  poll until registered         (STEP 3)
 *   SignalCheck  — AT+CSQ    poll until above the floor    (STEP 4)
 *   SmsHeader    — immediate alert SMS: AT+CMGS '>'        (STEP 5)
 *   SmsBody      — payload + Ctrl+Z, await +CMGS
 *   Dial         — ATD<number>;                            (STEP 6)
 *   CallMonitor  — AT+CLCC polling; live mic audio while
 *                  the call is up
 *   HangUp       — ATH after the configured talk time
 *   GpsAcquire   — (only if the alert had no fix) wait for
 *                  a fix, 120 s per attempt                (STEP 7)
 *   SmsHeader    — follow-up location SMS                  (STEP 8)
 *   Cooldown     — re-arm delay, then back to Idle
 *
 * Every state is entered and left through transitionTo(); every wait is
 * millis()-based; every failure path retries per the Config policy. The
 * machine can always reach Cooldown — it never deadlocks and never crashes.
 */
#pragma once

#include <Arduino.h>

#include "BatteryMonitor.h"
#include "GpsModule.h"
#include "GsmModule.h"
#include "Settings.h"

class SosController {
public:
    SosController(GsmModule& gsm, GpsModule& gps,
                  BatteryMonitor& battery, Settings& settings)
        : m_gsm(gsm), m_gps(gps), m_battery(battery), m_settings(settings) {}

    SosController(const SosController&)            = delete;
    SosController& operator=(const SosController&) = delete;

    /** Log readiness. Call once from setup(). */
    void begin();

    /** Advance the state machine; call every loop() iteration. */
    void update();

    /** Start the emergency sequence (ignored while one is running). */
    void trigger();

    bool isActive() const { return m_state != State::Idle; }

private:
    enum class State : uint8_t {
        Idle,
        ModemSync,
        ModemInit,
        SimCheck,
        NetworkCheck,
        SignalCheck,
        GpsAcquire,
        SmsHeader,
        SmsBody,
        Dial,
        CallMonitor,
        HangUp,
        Cooldown,
    };

    /** What to do once ATH completes. */
    enum class AfterHangUp : uint8_t { GoCooldown, RetryCall };

    // --- state machine plumbing --------------------------------------------
    void transitionTo(State next, uint32_t delayMs = 0);
    static const char* stateName(State s);

    /**
     * One-shot command helper: issues @p cmd on first invocation within the
     * current state, then reports Pending until the modem resolves it.
     */
    GsmModule::CmdResult runCommand(const char* cmd, const char* expect,
                                    uint32_t timeoutMs);

    // --- per-state handlers --------------------------------------------------
    void handleModemSync();
    void handleModemInit();
    void handleSimCheck();
    void handleNetworkCheck();
    void handleSignalCheck();
    void handleGpsAcquire();
    void handleSmsHeader();
    void handleSmsBody();
    void handleDial();
    void handleCallMonitor();
    void handleHangUp();
    void handleCooldown();

    // --- helpers -------------------------------------------------------------
    String buildSmsText() const;
    void   onCallFailed(const char* reason);
    void   afterCall();      ///< route to GPS follow-up or straight to cooldown
    void   enterCooldown();

    // --- collaborators ---------------------------------------------------------
    GsmModule&      m_gsm;
    GpsModule&      m_gps;
    BatteryMonitor& m_battery;
    Settings&       m_settings;

    // --- machine state -----------------------------------------------------
    State    m_state           = State::Idle;
    uint32_t m_resumeAtMs      = 0;     ///< entry delay deadline (retry pauses)
    bool     m_commandIssued   = false; ///< one-shot latch for runCommand()

    // retry counters (reset on trigger)
    uint8_t  m_syncAttempts = 0;
    uint8_t  m_initIndex    = 0;
    uint8_t  m_initRetries  = 0; ///< retries of the current init command
    uint8_t  m_simAttempts  = 0;
    uint16_t m_netAttempts  = 0; ///< unbounded poll — needs the wider type
    uint8_t  m_netNoReplies = 0; ///< consecutive polls with no modem reply
    uint8_t  m_probeStep    = 0; ///< pending probes while searching:
                                 ///< 2 = AT+CSQ next, 1 = AT+CBC next
    uint8_t  m_gpsAttempts  = 0;
    uint8_t  m_smsAttempts  = 0;
    uint8_t  m_callAttempts = 0;

    // step context
    uint32_t    m_gpsDeadlineMs   = 0;
    uint32_t    m_gpsStatusLogMs  = 0;
    GpsFix      m_fix;
    int         m_lastCsq         = -1;
    String      m_smsText;
    uint32_t    m_dialStartedMs   = 0;
    uint32_t    m_callConnectedMs = 0;
    uint32_t    m_nextCallPollMs  = 0;
    bool        m_callAnswered    = false;
    AfterHangUp m_afterHangUp     = AfterHangUp::GoCooldown;
    bool        m_locationPhase   = false; ///< false = initial alert SMS,
                                           ///< true  = follow-up location SMS
};
