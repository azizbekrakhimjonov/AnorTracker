# AnorTracker — ESP32 Child SOS Tracker

Production firmware for a wearable child-safety tracker. Holding the SOS
button for 2 seconds sends an SMS with live GPS coordinates and battery
state to the emergency contact, then places a voice call so the parent can
listen through the onboard microphone.

## Hardware

| Function | Part          | Wiring                                            |
|----------|---------------|---------------------------------------------------|
| MCU      | ESP32-WROOM-32| —                                                 |
| GSM      | SIM800L       | TX→GPIO16, RX→GPIO17, own 3.7 V Li-Ion, common GND|
| GPS      | NEO-7M        | TX→GPIO4, RX **not connected**, 3.3 V             |
| Button   | momentary     | GPIO15 → button → GND (internal pull-up)          |
| Mic      | KY-037        | AO→SIM800L MIC+, GND→MIC−, VCC 3.3 V (DO unused)  |
| Battery  | 1:2 divider   | Batt+ → 100 kΩ → GPIO34 → 100 kΩ → GND            |

> The microphone path is purely analog (KY-037 → SIM800L MIC input); the
> firmware only sets the modem mic gain (`AT+CMIC`). Swapping in an electret
> capsule later requires no code change.

## SOS sequence

1. Wake / autobaud-sync the SIM800L (`AT`), configure it (echo off, SMS text
   mode, mic gain).
2. `AT+CPIN?` — SIM must report READY (retries, then re-runs bring-up).
3. `AT+CREG?` — poll until registered on the network.
4. `AT+CSQ` — poll until signal ≥ CSQ 5 (≈ −103 dBm).
5. **Immediately** send the alert SMS — the sequence never waits for GPS.
   If the always-on receiver already has a fix it is included; otherwise the
   SMS says `GPS:searching / Location SMS follows`. Waits for the `+CMGS`
   network confirmation, up to 5 attempts.
6. Call the emergency number; `AT+CLCC` polling detects answer. Live audio
   flows while the call is up; the call ends after a configurable talk-time
   limit (default 180 s). Up to 3 call attempts.
7. Only if the alert had no coordinates: wait for a GPS fix (120 s per
   attempt, 3 attempts) and send a **second** SMS (`SOS LOCATION`) with the
   Google Maps link.
8. 15 s cooldown, then the device re-arms.

Every step is logged on the USB serial port at 115200 baud.

## Serial console commands

| Command             | Effect                                          |
|---------------------|-------------------------------------------------|
| `num +99890XXXXXXX` | Set + persist the emergency contact (NVS)       |
| `status`            | Print battery / GPS / state summary             |
| `gps`               | GPS parser statistics + wiring diagnosis        |
| `raw`               | Toggle live raw NMEA echo (see the GPS stream)  |
| `sos`               | Trigger the SOS sequence manually (bench tests) |

## Configuration

All pins, timeouts, retry limits and thresholds live in
[include/Config.h](include/Config.h). The default emergency number is used
only until a number is stored via the `num` console command.

## Build & flash

```bash
pio run                 # build
pio run -t upload       # flash
pio device monitor      # 115200 baud, step-by-step logs
```

## Architecture

```
main.cpp            composition root + cooperative scheduler (no delay())
SosController       12-step emergency state machine, all retries
GsmModule           non-blocking AT engine (one command in flight, URC scan)
GpsModule           TinyGPSPlus wrapper with fix-quality gating
SosButton           debounce + 2 s long-press detector (state machine)
BatteryMonitor      calibrated ADC sampling + Li-Ion SoC curve
Settings            NVS-persisted contact number and SOS counter
Logger / Utils      timestamped logging, shared helpers
```

## Known hardware notes

- **SIM800L power**: TX bursts draw up to 2 A. If the log shows
  `UNDER-VOLTAGE` warnings, improve the battery wiring / add a ≥1000 µF
  bulk capacitor at the module.
- The requested 🚨 emoji is intentionally not in the SMS: GSM-7 text mode
  cannot encode it, and switching to UCS-2 would halve the payload. The
  alert uses plain ASCII for maximum deliverability.
