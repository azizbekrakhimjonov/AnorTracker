/**
 * @file    SosButton.cpp
 * @brief   Implementation of the debounced long-press detector.
 */
#include "SosButton.h"

#include "Config.h"
#include "Logger.h"

void SosButton::begin() {
    pinMode(Config::SOS_BUTTON_PIN, INPUT_PULLUP);
    if (Config::BUTTON_LONG_PRESS_MS == 0) {
        Logger::info("SOS button armed on GPIO%d (single press triggers)",
                     Config::SOS_BUTTON_PIN);
    } else {
        Logger::info("SOS button armed on GPIO%d (hold %lu ms to trigger)",
                     Config::SOS_BUTTON_PIN,
                     static_cast<unsigned long>(Config::BUTTON_LONG_PRESS_MS));
    }
}

void SosButton::update() {
    const uint32_t now     = millis();
    const bool     pressed = rawPressed();

    switch (m_state) {
    case State::Released:
        if (pressed) {
            m_edgeMs = now;
            m_state  = State::Debouncing;
        }
        break;

    case State::Debouncing:
        if (!pressed) {
            m_state = State::Released; // bounce / accidental tap
        } else if (now - m_edgeMs >= Config::BUTTON_DEBOUNCE_MS) {
            m_state = State::Held;     // confirmed press; m_edgeMs keeps the
                                       // original edge so the debounce window
                                       // counts towards the 2 s hold
        }
        break;

    case State::Held:
        if (!pressed) {
            m_state = State::Released; // released before the hold elapsed
        } else if (now - m_edgeMs + 1 > Config::BUTTON_LONG_PRESS_MS) {
            // (equivalent to ">= LONG_PRESS_MS"; written this way so the
            //  hold-time-0 configuration compiles without -Wtype-limits)
            // With BUTTON_LONG_PRESS_MS == 0 this fires as soon as the
            // debounce window confirms a genuine press.
            m_longPressed = true;
            m_state       = State::Latched;
            Logger::info("SOS button pressed — SOS TRIGGERED");
        }
        break;

    case State::Latched:
        if (!pressed) {
            m_state = State::Released; // re-arm for the next emergency
        }
        break;
    }
}

bool SosButton::consumeLongPress() {
    const bool fired = m_longPressed;
    m_longPressed    = false;
    return fired;
}

bool SosButton::rawPressed() const {
    return digitalRead(Config::SOS_BUTTON_PIN) == LOW;
}
