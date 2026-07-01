/**
 * @file    SosButton.h
 * @brief   Debounced long-press detector for the SOS button.
 *
 * Wiring: GPIO15 -> button -> GND, internal pull-up (active LOW).
 * The SOS event fires exactly once after the button has been held
 * continuously for Config::BUTTON_LONG_PRESS_MS (2 s). Releasing the
 * button re-arms the detector. Entirely millis()-driven.
 */
#pragma once

#include <Arduino.h>

class SosButton {
public:
    /** Configure the GPIO. Call once from setup(). */
    void begin();

    /** Debounce / long-press state machine; call every loop() iteration. */
    void update();

    /**
     * Returns true exactly once per completed 2-second hold.
     * The flag is cleared by this call (consume semantics).
     */
    bool consumeLongPress();

private:
    enum class State : uint8_t {
        Released,    ///< button up, idle
        Debouncing,  ///< edge seen, waiting out contact bounce
        Held,        ///< confirmed down, timing towards long-press
        Latched,     ///< long-press fired, waiting for release
    };

    bool rawPressed() const;

    State    m_state       = State::Released;
    uint32_t m_edgeMs      = 0;     ///< time of the last observed edge
    bool     m_longPressed = false; ///< pending event flag
};
