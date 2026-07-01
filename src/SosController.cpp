/**
 * @file    SosController.cpp
 * @brief   Implementation of the emergency-sequence state machine.
 */
#include "SosController.h"

#include "Config.h"
#include "Logger.h"
#include "Utils.h"

namespace {

constexpr uint8_t CTRL_Z = 0x1A; ///< submits the SMS body
constexpr uint8_t ESC    = 0x1B; ///< aborts an open '>' prompt

/** One entry of the modem bring-up sequence. */
struct InitCmd {
    const char* cmd;
    bool        critical; ///< abort bring-up when a critical command fails
};

/**
 * SIM800L bring-up. Audio commands are non-critical: the KY-037 feeding
 * MIC+/MIC- needs no software setup, the gain values below merely give the
 * far end a usable level from a suboptimal microphone.
 */
constexpr InitCmd INIT_SEQUENCE[] = {
    {"ATE0",              true },  // echo off — keeps the parser simple
    {"AT+CSCLK=0",        false},  // disable slow clock: modem stays awake
    {"AT+CMGF=1",         true },  // SMS text mode
    {"AT+CNMI=2,0,0,0,0", false},  // no unsolicited SMS indications
                                   // (<mode>=0 is rejected by some SIM800L
                                   //  firmware revisions; 2 is universal)
    {"AT+CMIC=0,12",      false},  // main-channel mic gain (0..15)
    {"AT+CLVL=80",        false},  // speaker level for SPK+/SPK-
    {"AT+CBC",            false},  // modem's own VBAT reading (diagnostic)
};
constexpr uint8_t INIT_COUNT =
    sizeof(INIT_SEQUENCE) / sizeof(INIT_SEQUENCE[0]);

} // namespace

// ---------------------------------------------------------------------------
// Public interface
// ---------------------------------------------------------------------------

void SosController::begin() {
    Logger::info("SOS controller ready — state: %s", stateName(m_state));
}

void SosController::trigger() {
    if (m_state != State::Idle) {
        Logger::warn("SOS already in progress (state: %s) — trigger ignored",
                     stateName(m_state));
        return;
    }

    const uint32_t count = m_settings.incrementSosCounter();
    Logger::info("========== SOS SEQUENCE STARTED (activation #%lu) ==========",
                 static_cast<unsigned long>(count));

    m_syncAttempts = 0;
    m_initIndex    = 0;
    m_initRetries  = 0;
    m_simAttempts  = 0;
    m_netAttempts  = 0;
    m_netNoReplies = 0;
    m_probeStep    = 0;
    m_gpsAttempts  = 0;
    m_smsAttempts  = 0;
    m_callAttempts = 0;
    m_lastCsq       = -1;
    m_callAnswered  = false;
    m_locationPhase = false;
    m_fix           = GpsFix{};

    Logger::info("STEP 1: Waking SIM800L...");
    transitionTo(State::ModemSync);
}

void SosController::update() {
    // Honour entry delays (retry back-off) without blocking the loop.
    if (m_resumeAtMs != 0) {
        if (static_cast<int32_t>(millis() - m_resumeAtMs) < 0) {
            return;
        }
        m_resumeAtMs = 0;
    }

    switch (m_state) {
    case State::Idle:                                 break;
    case State::ModemSync:    handleModemSync();      break;
    case State::ModemInit:    handleModemInit();      break;
    case State::SimCheck:     handleSimCheck();       break;
    case State::NetworkCheck: handleNetworkCheck();   break;
    case State::SignalCheck:  handleSignalCheck();    break;
    case State::GpsAcquire:   handleGpsAcquire();     break;
    case State::SmsHeader:    handleSmsHeader();      break;
    case State::SmsBody:      handleSmsBody();        break;
    case State::Dial:         handleDial();           break;
    case State::CallMonitor:  handleCallMonitor();    break;
    case State::HangUp:       handleHangUp();         break;
    case State::Cooldown:     handleCooldown();       break;
    }
}

// ---------------------------------------------------------------------------
// State machine plumbing
// ---------------------------------------------------------------------------

void SosController::transitionTo(State next, uint32_t delayMs) {
    m_state         = next;
    m_commandIssued = false;
    m_resumeAtMs    = (delayMs > 0) ? millis() + delayMs : 0;
    if (m_resumeAtMs == 0 && delayMs > 0) {
        m_resumeAtMs = 1; // guard the (theoretical) wrap to exactly 0
    }
}

GsmModule::CmdResult SosController::runCommand(const char* cmd,
                                               const char* expect,
                                               uint32_t timeoutMs) {
    if (!m_commandIssued) {
        if (m_gsm.isBusy()) {
            return GsmModule::CmdResult::Pending; // engine draining previous
        }
        m_gsm.sendCommand(cmd, expect, timeoutMs);
        m_commandIssued = true;
        return GsmModule::CmdResult::Pending;
    }
    if (m_gsm.isBusy()) {
        return GsmModule::CmdResult::Pending;
    }
    return m_gsm.result();
}

const char* SosController::stateName(State s) {
    switch (s) {
    case State::Idle:         return "Idle";
    case State::ModemSync:    return "ModemSync";
    case State::ModemInit:    return "ModemInit";
    case State::SimCheck:     return "SimCheck";
    case State::NetworkCheck: return "NetworkCheck";
    case State::SignalCheck:  return "SignalCheck";
    case State::GpsAcquire:   return "GpsAcquire";
    case State::SmsHeader:    return "SmsHeader";
    case State::SmsBody:      return "SmsBody";
    case State::Dial:         return "Dial";
    case State::CallMonitor:  return "CallMonitor";
    case State::HangUp:       return "HangUp";
    case State::Cooldown:     return "Cooldown";
    }
    return "?";
}

// ---------------------------------------------------------------------------
// STEP 1 — wake / sync the modem
// ---------------------------------------------------------------------------

void SosController::handleModemSync() {
    const auto res = runCommand("AT", "OK", 2000);
    if (res == GsmModule::CmdResult::Pending) {
        return;
    }
    if (res == GsmModule::CmdResult::Ok) {
        Logger::info("SIM800L responding — configuring modem");
        m_initIndex   = 0;
        m_initRetries = 0;
        transitionTo(State::ModemInit);
        return;
    }

    ++m_syncAttempts;
    if (m_syncAttempts >= Config::MODEM_SYNC_MAX_ATTEMPTS) {
        Logger::error("SIM800L not responding after %u attempts — "
                      "check power supply; retrying from scratch",
                      m_syncAttempts);
        m_syncAttempts = 0;
    } else {
        Logger::warn("SIM800L no response (attempt %u/%u) — retrying",
                     m_syncAttempts, Config::MODEM_SYNC_MAX_ATTEMPTS);
    }
    transitionTo(State::ModemSync, Config::RETRY_DELAY_MS);
}

void SosController::handleModemInit() {
    const InitCmd& entry = INIT_SEQUENCE[m_initIndex];
    const auto res = runCommand(entry.cmd, "OK", 3000);
    if (res == GsmModule::CmdResult::Pending) {
        return;
    }

    if (res != GsmModule::CmdResult::Ok) {
        // The SIM800L rejects SMS-related commands (CMGF, CNMI) with ERROR
        // for the first ~10-20 s after its own boot while the SMS subsystem
        // initialises — retry the SAME command in place before escalating.
        ++m_initRetries;
        const uint8_t maxRetries = entry.critical ? 5 : 2;
        if (m_initRetries < maxRetries) {
            Logger::warn("Init command '%s' failed (attempt %u/%u) — "
                         "retrying (modem may still be starting up)",
                         entry.cmd, m_initRetries, maxRetries);
            transitionTo(State::ModemInit, Config::NET_POLL_DELAY_MS);
            return;
        }
        if (entry.critical) {
            Logger::warn("Init command '%s' keeps failing — restarting "
                         "bring-up", entry.cmd);
            m_initRetries = 0;
            transitionTo(State::ModemSync, Config::RETRY_DELAY_MS);
            return;
        }
        Logger::warn("Non-critical init command '%s' failed %u times — "
                     "skipping it", entry.cmd, m_initRetries);
    }

    // The CBC entry is purely diagnostic: surface the modem's own supply
    // measurement — the definitive answer to brownout suspicions.
    if (res == GsmModule::CmdResult::Ok &&
        strcmp(entry.cmd, "AT+CBC") == 0) {
        const int mv = m_gsm.batteryMilliVolts();
        if (mv > 0) {
            Logger::info("SIM800L measures its own supply: %d.%03d V",
                         mv / 1000, mv % 1000);
            if (mv < 3500) {
                Logger::error("SIM800L SUPPLY TOO LOW (< 3.50 V) — this "
                              "causes the reboot loop; charge/replace the "
                              "battery and shorten the power wires");
            }
        }
    }

    m_initRetries = 0;
    ++m_initIndex;
    if (m_initIndex >= INIT_COUNT) {
        Logger::info("SIM Initialized");
        Logger::info("STEP 2: Checking SIM card...");
        transitionTo(State::SimCheck);
    } else {
        m_commandIssued = false; // issue the next init command
    }
}

// ---------------------------------------------------------------------------
// STEP 2 — SIM card must report READY
// ---------------------------------------------------------------------------

void SosController::handleSimCheck() {
    const auto res = runCommand("AT+CPIN?", "OK", 5000);
    if (res == GsmModule::CmdResult::Pending) {
        return;
    }
    if (res == GsmModule::CmdResult::Ok && m_gsm.simReady()) {
        Logger::info("SIM card READY");
        Logger::info("STEP 3: Waiting for GSM network registration...");
        transitionTo(State::NetworkCheck);
        return;
    }

    ++m_simAttempts;
    if (m_simAttempts >= Config::SIM_MAX_ATTEMPTS) {
        Logger::error("SIM not READY after %u attempts — re-running modem "
                      "bring-up (is a SIM inserted? PIN disabled?)",
                      m_simAttempts);
        m_simAttempts = 0;
        transitionTo(State::ModemSync, Config::RETRY_DELAY_MS);
        return;
    }
    Logger::warn("SIM not READY (attempt %u/%u) — retrying",
                 m_simAttempts, Config::SIM_MAX_ATTEMPTS);
    transitionTo(State::SimCheck, Config::RETRY_DELAY_MS);
}

// ---------------------------------------------------------------------------
// STEP 3 — network registration (poll until registered)
// ---------------------------------------------------------------------------

void SosController::handleNetworkCheck() {
    // Interleaved diagnostics while the search drags on: signal (antenna
    // health) and the modem's own supply voltage (brownout evidence).
    if (m_probeStep > 0) {
        const bool  csqProbe = (m_probeStep == 2);
        const auto  probe    = runCommand(csqProbe ? "AT+CSQ" : "AT+CBC",
                                          "OK", 5000);
        if (probe == GsmModule::CmdResult::Pending) {
            return;
        }
        --m_probeStep;
        m_commandIssued = false; // next update issues the follow-up command

        if (csqProbe) {
            const int csq =
                (probe == GsmModule::CmdResult::Ok) ? m_gsm.signalCsq() : -1;
            if (csq < 0) {
                Logger::warn("Signal while searching: unknown (CSQ=99) — no "
                             "network visible; check the GSM antenna");
            } else {
                Logger::info("Signal while searching: CSQ=%d (%d dBm)%s",
                             csq, Utils::csqToDbm(csq),
                             (csq < Config::SIGNAL_MIN_CSQ)
                                 ? " — VERY WEAK, check antenna/location"
                                 : "");
            }
        } else {
            const int mv = (probe == GsmModule::CmdResult::Ok)
                               ? m_gsm.batteryMilliVolts() : -1;
            if (mv > 0) {
                Logger::info("SIM800L supply while searching: %d.%03d V%s",
                             mv / 1000, mv % 1000,
                             (mv < 3500) ? " — TOO LOW, this is the "
                                           "brownout cause" : "");
            }
        }
        return;
    }

    const auto res = runCommand("AT+CREG?", "OK", 5000);
    if (res == GsmModule::CmdResult::Pending) {
        return;
    }
    if (res == GsmModule::CmdResult::Ok && m_gsm.networkRegistered()) {
        Logger::info("Network OK — registered on GSM network (CREG stat=%d)",
                     m_gsm.cregStatus());
        Logger::info("STEP 4: Checking signal quality...");
        transitionTo(State::SignalCheck);
        return;
    }

    // Registration can legitimately take a while after power-on: poll
    // indefinitely, as an SOS device must not give up here — but tell the
    // operator WHY it is still waiting.
    ++m_netAttempts;
    const int stat = (res == GsmModule::CmdResult::Ok) ? m_gsm.cregStatus()
                                                       : -1;

    // A modem that answered before and now goes silent has almost certainly
    // brownout-reset (SIM800L search bursts draw ~2 A). After a reset the
    // init settings (ATE0, CMGF...) are gone — re-run the full bring-up.
    if (res == GsmModule::CmdResult::Ok) {
        m_netNoReplies = 0;
    } else if (++m_netNoReplies >= 3) {
        Logger::error("Modem silent for %u consecutive polls — assuming a "
                      "power brownout reset; re-running modem bring-up. "
                      "FIX THE SUPPLY: direct battery wiring + >=1000 uF "
                      "capacitor at the SIM800L", m_netNoReplies);
        m_netNoReplies = 0;
        transitionTo(State::ModemSync, Config::RETRY_DELAY_MS);
        return;
    }
    const char* meaning = "no/invalid reply from modem";
    switch (stat) {
    case 0: meaning = "idle — modem is NOT searching";        break;
    case 2: meaning = "searching for network...";             break;
    case 3: meaning = "registration DENIED by the network";   break;
    case 4: meaning = "unknown";                              break;
    default:                                                  break;
    }
    Logger::info("Not registered yet (attempt %u, CREG stat=%d: %s)",
                 m_netAttempts, stat, meaning);

    if (stat == 3) {
        Logger::error("Network denies registration — SIM may be inactive, "
                      "out of credit, or barred from this network");
    }
    // Every 5th poll, interleave the CSQ + CBC probes on the next passes.
    if (m_netAttempts % 5 == 0) {
        m_probeStep = 2;
    }
    // Periodic deeper hint while the search drags on (~every 30 s).
    if (m_netAttempts % 15 == 0) {
        Logger::warn("Still unregistered after %u polls. NETLIGHT guide: "
                     "red LED blink 1x/sec = still searching, 1x/3sec = "
                     "registered. First registration can take 1-2 min; if "
                     "it never converges: antenna, 2G coverage, SIM800L "
                     "supply (UNDER-VOLTAGE), or test the SIM in a phone",
                     m_netAttempts);
    }
    transitionTo(State::NetworkCheck, Config::NET_POLL_DELAY_MS);
}

// ---------------------------------------------------------------------------
// STEP 4 — signal must be above the usable floor
// ---------------------------------------------------------------------------

void SosController::handleSignalCheck() {
    const auto res = runCommand("AT+CSQ", "OK", 5000);
    if (res == GsmModule::CmdResult::Pending) {
        return;
    }

    const int csq = (res == GsmModule::CmdResult::Ok) ? m_gsm.signalCsq() : -1;
    if (csq >= Config::SIGNAL_MIN_CSQ) {
        m_lastCsq = csq;
        Logger::info("Signal OK: CSQ=%d (%d dBm)", csq, Utils::csqToDbm(csq));
        // ALERT-FIRST: do not wait for GPS — the alert SMS and the call go
        // out now; the location follows in a second SMS once a fix exists.
        Logger::info("STEP 5: SMS Sending... (immediate alert, before GPS)");
        transitionTo(State::SmsHeader);
        return;
    }
    Logger::warn("Signal too low (CSQ=%d, need >= %d) — retrying",
                 csq, Config::SIGNAL_MIN_CSQ);
    transitionTo(State::SignalCheck, Config::NET_POLL_DELAY_MS);
}

// ---------------------------------------------------------------------------
// STEP 7 — GPS fix acquisition for the FOLLOW-UP location SMS.
// Runs only after the call, and only when the initial alert had no fix.
// (The receiver is always powered and parsing, so it kept searching during
// the SMS and the call.)
// ---------------------------------------------------------------------------

void SosController::handleGpsAcquire() {
    const uint32_t now = millis();

    if (m_gps.hasValidFix()) {
        m_fix = m_gps.snapshot();
        Logger::info("GPS Fixed: lat=%.6f lon=%.6f alt=%.1fm spd=%.1fkm/h "
                     "sats=%u hdop=%.1f utc=%s",
                     m_fix.latitude, m_fix.longitude,
                     static_cast<double>(m_fix.altitudeM),
                     static_cast<double>(m_fix.speedKmph),
                     m_fix.satellites, static_cast<double>(m_fix.hdop),
                     m_fix.utcTime);
        Logger::info("Google Maps link: %s",
                     Utils::googleMapsLink(m_fix.latitude,
                                           m_fix.longitude).c_str());
        Logger::info("STEP 8: Sending follow-up location SMS...");
        m_smsAttempts = 0; // fresh attempt budget for the second SMS
        transitionTo(State::SmsHeader);
        return;
    }

    // Periodic progress line so the search is observable on the console.
    if (now - m_gpsStatusLogMs >= 5000) {
        m_gpsStatusLogMs = now;
        Logger::info("GPS Searching... sats=%u, NMEA chars=%lu, "
                     "fix-sentences=%lu, bad-checksums=%lu, %lus left",
                     m_gps.satellitesInUse(),
                     static_cast<unsigned long>(m_gps.charsProcessed()),
                     static_cast<unsigned long>(m_gps.sentencesWithFix()),
                     static_cast<unsigned long>(m_gps.failedChecksums()),
                     static_cast<unsigned long>(
                         (m_gpsDeadlineMs - now) / 1000));
        if (m_gps.charsProcessed() == 0) {
            Logger::warn("No NMEA data from GPS — check GPS TX->GPIO%d "
                         "wiring and GPS power", Config::GPS_RX_PIN);
        } else if (m_gps.failedChecksums() > 10 &&
                   m_gps.sentencesWithFix() == 0) {
            Logger::warn("NMEA data corrupt — wrong baud or noisy wiring");
        }
    }

    if (static_cast<int32_t>(now - m_gpsDeadlineMs) < 0) {
        return; // keep waiting
    }

    ++m_gpsAttempts;
    if (m_gpsAttempts < Config::GPS_MAX_ATTEMPTS) {
        Logger::warn("GPS timeout (attempt %u/%u) — retrying acquisition",
                     m_gpsAttempts, Config::GPS_MAX_ATTEMPTS);
        m_gpsDeadlineMs = now + Config::GPS_FIX_TIMEOUT_MS;
        return;
    }

    Logger::error("GPS unavailable after %u attempts — no location SMS; "
                  "the initial alert and call were already delivered",
                  m_gpsAttempts);
    enterCooldown();
}

// ---------------------------------------------------------------------------
// STEP 7/8/9 — SMS: header ('>' prompt), body (Ctrl+Z), +CMGS confirmation
// ---------------------------------------------------------------------------

void SosController::handleSmsHeader() {
    if (!m_commandIssued) {
        if (!m_locationPhase) {
            // Take whatever fix the always-on receiver already has — the
            // alert must not wait for one.
            m_fix = m_gps.snapshot();
            Logger::info(m_fix.valid
                             ? "GPS fix already available — included in alert"
                             : "No GPS fix yet — alerting now, location SMS "
                               "will follow after the call");
        }
        // Compose once per attempt so battery/signal values are fresh.
        m_smsText = buildSmsText();
        Logger::info("SMS payload (%u chars):\n%s",
                     m_smsText.length(), m_smsText.c_str());

        char cmd[40];
        snprintf(cmd, sizeof(cmd), "AT+CMGS=\"%s\"",
                 m_settings.emergencyNumber().c_str());
        // Resolve on the '>' prompt that asks for the message body.
        if (!m_gsm.isBusy()) {
            m_gsm.sendCommand(cmd, ">", 10000);
            m_commandIssued = true;
        }
        return;
    }
    if (m_gsm.isBusy()) {
        return;
    }

    if (m_gsm.result() == GsmModule::CmdResult::Ok) {
        transitionTo(State::SmsBody);
        return;
    }

    ++m_smsAttempts;
    if (m_smsAttempts >= Config::SMS_MAX_ATTEMPTS) {
        if (m_locationPhase) {
            Logger::error("Location SMS failed after %u attempts — giving "
                          "up (alert and call already went out)",
                          m_smsAttempts);
            enterCooldown();
            return;
        }
        Logger::error("SMS failed after %u attempts — proceeding to the "
                      "emergency call anyway", m_smsAttempts);
        Logger::info("STEP 6: Calling %s ...",
                     m_settings.emergencyNumber().c_str());
        transitionTo(State::Dial);
        return;
    }
    Logger::warn("SMS prompt not received (attempt %u/%u) — retrying",
                 m_smsAttempts, Config::SMS_MAX_ATTEMPTS);
    transitionTo(State::SmsHeader, Config::RETRY_DELAY_MS);
}

void SosController::handleSmsBody() {
    if (!m_commandIssued) {
        m_gsm.writeText(m_smsText);
        m_gsm.writeByte(CTRL_Z);
        // The network can take many seconds to acknowledge an SMS.
        m_gsm.expectResponse("+CMGS:", 60000);
        m_commandIssued = true;
        return;
    }
    if (m_gsm.isBusy()) {
        return;
    }

    if (m_gsm.result() == GsmModule::CmdResult::Ok && m_gsm.smsAccepted()) {
        if (m_locationPhase) {
            Logger::info("Location SMS Sent — SOS sequence complete");
            enterCooldown();
            return;
        }
        Logger::info("SMS Sent");
        Logger::info("STEP 6: Calling %s ...",
                     m_settings.emergencyNumber().c_str());
        transitionTo(State::Dial);
        return;
    }

    // Abort a possibly still-open prompt before retrying from the header.
    m_gsm.writeByte(ESC);
    ++m_smsAttempts;
    if (m_smsAttempts >= Config::SMS_MAX_ATTEMPTS) {
        if (m_locationPhase) {
            Logger::error("Location SMS failed after %u attempts — giving "
                          "up (alert and call already went out)",
                          m_smsAttempts);
            enterCooldown();
            return;
        }
        Logger::error("SMS failed after %u attempts — proceeding to the "
                      "emergency call anyway", m_smsAttempts);
        Logger::info("STEP 6: Calling %s ...",
                     m_settings.emergencyNumber().c_str());
        transitionTo(State::Dial, Config::RETRY_DELAY_MS);
        return;
    }
    Logger::warn("SMS not confirmed (attempt %u/%u) — retrying",
                 m_smsAttempts, Config::SMS_MAX_ATTEMPTS);
    transitionTo(State::SmsHeader, Config::RETRY_DELAY_MS);
}

// ---------------------------------------------------------------------------
// STEP 10 — dial the emergency contact
// ---------------------------------------------------------------------------

void SosController::handleDial() {
    if (!m_commandIssued) {
        m_gsm.consumeCallDropped(); // clear any stale NO CARRIER flag
        char cmd[32];
        snprintf(cmd, sizeof(cmd), "ATD%s;",
                 m_settings.emergencyNumber().c_str());
        if (!m_gsm.isBusy()) {
            m_gsm.sendCommand(cmd, "OK", 10000);
            m_commandIssued = true;
        }
        return;
    }
    if (m_gsm.isBusy()) {
        return;
    }

    if (m_gsm.result() == GsmModule::CmdResult::Ok) {
        Logger::info("Calling... (ringing, answer timeout %lu s)",
                     static_cast<unsigned long>(
                         Config::CALL_ANSWER_TIMEOUT_MS / 1000));
        m_dialStartedMs  = millis();
        m_nextCallPollMs = m_dialStartedMs + Config::CALL_POLL_INTERVAL_MS;
        m_callAnswered   = false;
        transitionTo(State::CallMonitor);
        return;
    }
    onCallFailed("dial command rejected");
}

// ---------------------------------------------------------------------------
// STEP 11/12 — monitor the call via AT+CLCC; hang up on the talk-time limit
// ---------------------------------------------------------------------------

void SosController::handleCallMonitor() {
    const uint32_t now = millis();

    // NO CARRIER / BUSY / NO ANSWER arrives asynchronously at any moment.
    if (m_gsm.consumeCallDropped()) {
        if (m_callAnswered) {
            Logger::info("Call Ended (remote side hung up)");
            afterCall();
        } else {
            onCallFailed("dropped before answer (BUSY / NO CARRIER)");
        }
        return;
    }

    // Configurable talk-time limit once the call is connected.
    if (m_callAnswered &&
        now - m_callConnectedMs >= Config::CALL_MAX_DURATION_MS) {
        Logger::info("Talk time limit reached (%lu s) — ending call",
                     static_cast<unsigned long>(
                         Config::CALL_MAX_DURATION_MS / 1000));
        m_afterHangUp = AfterHangUp::GoCooldown;
        transitionTo(State::HangUp);
        return;
    }

    // Give up ringing after the answer timeout and retry the call.
    if (!m_callAnswered &&
        now - m_dialStartedMs >= Config::CALL_ANSWER_TIMEOUT_MS) {
        Logger::warn("No answer within %lu s — hanging up",
                     static_cast<unsigned long>(
                         Config::CALL_ANSWER_TIMEOUT_MS / 1000));
        m_afterHangUp = AfterHangUp::RetryCall;
        transitionTo(State::HangUp);
        return;
    }

    // Poll the call list at a fixed cadence.
    if (static_cast<int32_t>(now - m_nextCallPollMs) < 0) {
        return;
    }
    const auto res = runCommand("AT+CLCC", "OK", 3000);
    if (res == GsmModule::CmdResult::Pending) {
        return;
    }
    m_commandIssued  = false; // re-arm for the next poll
    m_nextCallPollMs = now + Config::CALL_POLL_INTERVAL_MS;

    if (res != GsmModule::CmdResult::Ok) {
        return; // transient — the drop detector still covers call loss
    }

    if (m_gsm.hasActiveCall()) {
        if (!m_callAnswered) {
            m_callAnswered    = true;
            m_callConnectedMs = now;
            Logger::info("Call Connected — live microphone audio active "
                         "(KY-037 -> SIM800L MIC), max %lu s",
                         static_cast<unsigned long>(
                             Config::CALL_MAX_DURATION_MS / 1000));
        }
    } else if (!m_gsm.hasCallInProgress()) {
        // No +CLCC entries at all: the call no longer exists.
        if (m_callAnswered) {
            Logger::info("Call Ended");
            afterCall();
        } else {
            onCallFailed("call vanished before answer");
        }
    }
    // else: still dialing/alerting — keep waiting.
}

void SosController::handleHangUp() {
    const auto res = runCommand("ATH", "OK", 5000);
    if (res == GsmModule::CmdResult::Pending) {
        return;
    }
    // Even a failed ATH must not deadlock the machine; the modem drops the
    // call on its own when the far end disappears.
    if (res != GsmModule::CmdResult::Ok) {
        Logger::warn("ATH did not confirm — continuing regardless");
    }

    if (m_afterHangUp == AfterHangUp::RetryCall) {
        m_afterHangUp = AfterHangUp::GoCooldown;
        onCallFailed("no answer");
        return;
    }
    Logger::info("Call Ended");
    afterCall();
}

void SosController::handleCooldown() {
    // The entry delay set by enterCooldown() has elapsed once update()
    // dispatches here — the sequence is complete, re-arm the system.
    Logger::info("System re-armed — ready for the next SOS");
    transitionTo(State::Idle);
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

void SosController::onCallFailed(const char* reason) {
    ++m_callAttempts;
    if (m_callAttempts < Config::CALL_MAX_ATTEMPTS) {
        Logger::warn("Call failed (%s) — retry %u/%u",
                     reason, m_callAttempts, Config::CALL_MAX_ATTEMPTS);
        transitionTo(State::Dial, Config::RETRY_DELAY_MS);
        return;
    }
    Logger::error("Call failed after %u attempts (%s) — giving up on voice; "
                  "the SMS alert %s delivered",
                  m_callAttempts, reason,
                  (m_smsAttempts < Config::SMS_MAX_ATTEMPTS) ? "was" : "was NOT");
    afterCall(); // still try to deliver the location by SMS
}

void SosController::afterCall() {
    if (m_fix.valid) {
        // The initial alert already carried coordinates — nothing to add.
        enterCooldown();
        return;
    }
    Logger::info("STEP 7: GPS Searching... for the follow-up location SMS "
                 "(timeout %lu s per attempt)",
                 static_cast<unsigned long>(Config::GPS_FIX_TIMEOUT_MS / 1000));
    m_locationPhase  = true;
    m_gpsAttempts    = 0;
    m_gpsDeadlineMs  = millis() + Config::GPS_FIX_TIMEOUT_MS;
    m_gpsStatusLogMs = 0;
    transitionTo(State::GpsAcquire);
}

void SosController::enterCooldown() {
    Logger::info("========== SOS SEQUENCE FINISHED — cooldown %lu s ==========",
                 static_cast<unsigned long>(Config::COOLDOWN_MS / 1000));
    transitionTo(State::Cooldown, Config::COOLDOWN_MS);
}

String SosController::buildSmsText() const {
    // Compact labels keep the payload inside a single GSM-7 SMS (160 chars).
    // Note: the requested 🚨 emoji cannot be encoded in GSM-7 text mode —
    // it would force UCS-2 and halve the payload — so the alert uses ASCII.
    String text;
    text.reserve(Config::SMS_MAX_LENGTH);

    text += m_locationPhase ? "SOS LOCATION\n" : "SOS ALERT!\n";
    if (m_fix.valid) {
        text += "Lat:";  text += String(m_fix.latitude, 6);   text += '\n';
        text += "Lon:";  text += String(m_fix.longitude, 6);  text += '\n';
        text += "Spd:";  text += String(m_fix.speedKmph, 1);  text += "km/h\n";
        text += "Alt:";  text += String(m_fix.altitudeM, 0);  text += "m\n";
        text += "Sat:";  text += String(m_fix.satellites);    text += '\n';
    } else {
        text += "GPS:searching\nLocation SMS follows\n";
    }
    text += "Sig:";  text += String(m_lastCsq);        text += "/31\n";
    text += "Bat:";
    if (m_battery.senseConnected()) {
        text += String(m_battery.percent());
        text += "%\n";
    } else {
        text += "n/a\n"; // divider not wired — never report a false 0 %
    }
    if (m_fix.valid) {
        text += Utils::googleMapsLink(m_fix.latitude, m_fix.longitude);
    }

    // Hard guard: never hand the modem more than one SMS worth of text.
    if (text.length() > Config::SMS_MAX_LENGTH) {
        text = text.substring(0, Config::SMS_MAX_LENGTH);
    }
    return text;
}
