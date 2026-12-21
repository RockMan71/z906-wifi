# First flash and test plan

2.0 has been tested against a simulated amplifier, not a real one. Work through this once; it takes about ten minutes.

## Before

1. Keep the previous `firmware.bin` (1.2) somewhere you can reach from the computer you will flash from. That is the way back.
2. Console and amp connected through the ESP32, console switched on, something playing at a low volume.

## Flash

Open `http://<device-ip>/update`, log in (`admin` / your OTA password), upload the new `firmware.bin`. The device restarts by itself.

**Going back:** the same page, upload the old `firmware.bin`. If the new firmware crashes repeatedly it starts in safe mode on its own, where the update page still works. If WiFi never comes up, flash over USB.

## Check, in this order

Open `http://<device-ip>/` and keep it visible.

| # | Do | Expect |
|---|---|---|
| 1 | Look at the status page | `link_up: true`, `known: true`, volume/input match the console, `sense_v` values well inside `thresholds_v` |
| 2 | Turn the console knob up and down | sound follows immediately, `volume` on the page follows, console LEDs normal |
| 3 | Change input on the console | input changes, page and Home Assistant follow |
| 4 | Home Assistant: move the Volume slider | amp follows within a fraction of a second, console LEDs follow, slider stays where you left it |
| 5 | Home Assistant: set Volume several times quickly | ends on the last value, no jump above it |
| 6 | Home Assistant: change Input | brief dip to silence, new input, same volume as before, the effect that input had before |
| 7 | Home Assistant: change Effect, Bass, Center, Rear | each follows |
| 8 | Home Assistant: Mute on, then off | silence, then the previous volume |
| 9 | Home Assistant: Power off, then on | speakers off and back on |
| 10 | Console power button: off, wait 5 s, on | console starts normally (no 2 or 3 LED error), "Console connected" goes off and on |
| 11 | Restart Home Assistant (or stop the MQTT broker for a minute) and use the console meanwhile | console unaffected |
| 12 | Leave it for an hour of normal use, then look at the page again | `link_downs`, `uart` errors, `checksum_errors`, `echo_timeouts` at or near zero |

## If something is off

- Save `http://<device-ip>/log` and `http://<device-ip>/api/status` right after it happens. Between them they show what each side sent and what the firmware did with it.
- Step 10 failing (console error LEDs at power-on) while everything else works: try `#define SWALLOW_OWN_REPLIES 0` in `include/config.h`.
- Step 6 giving the wrong effect on a digital input: try `#define INPUT_EFFECT_MODE_LEGACY 1`.
- Counters in step 12 climbing: that points at wiring, see the troubleshooting table in the README.
