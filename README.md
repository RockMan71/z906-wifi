# Z906 WiFi

Home Assistant control for the Logitech Z906 speaker system, with the original console still working.

An ESP32 sits between the console and the amplifier (subwoofer). It passes their serial traffic through, follows the amplifier's state, and exposes volume, levels, input, effect, mute and speaker power to Home Assistant over MQTT. Changes made from Home Assistant show up on the console, and changes made on the console show up in Home Assistant.

This is a rewrite of [Jupsi/logi_z906_wifi](https://github.com/Jupsi/logi_z906_wifi). The protocol knowledge comes from [nomis/logitech-z906](https://github.com/nomis/logitech-z906).

> **Status: new.** 2.0 runs on one real Z906 (December 2026): console pass-through, power on and off, and volume, level, input, effect, mute and speaker power from Home Assistant all work there, with no serial errors. It has hours of use behind it, not months. The protocol logic also has a test suite that runs against a simulated amplifier and console (`make -C test`). For a first flash follow [docs/first-flash.md](docs/first-flash.md), which includes how to go back to the previous firmware.

## What you get in Home Assistant

| Entity | Type | Notes |
|---|---|---|
| Volume, Volume Bass, Volume Center, Volume Rear | number, 0–100 % | the amp has 44 steps per level |
| Input | select | Input 1–6 (names can be changed in `config.h`) |
| Effect | select | 3D, 2.1, 4.1, None, remembered per input by the amp |
| Power | switch | speakers on/off, see below |
| Mute | switch | parks the volume at zero and restores it |
| Console connected | binary sensor | console plugged in and switched on |
| Signal | sensor | what the amp detects on a digital input (5.1, 2.0, no signal…) |
| WiFi signal, Serial errors, Console link drops | diagnostic sensors | |
| Restart, Resync | buttons | |

**About "Power":** the Z906 cannot be switched on remotely. The console has to be on (its own power button or remote) for the amp to accept anything. With the console on, the Power switch sends the same command the console uses to turn the speakers off and on (it is what happens when headphones are plugged in). The console's display stays lit.

## Hardware

- ESP32 dev board (ESP32-WROOM-32, "esp32dev")
- DE-15 (VGA) male and female breakout connectors
- two 10 kΩ resistors (recommended)

Wiring, pin-by-pin, with notes on cables and an enclosure: [docs/wiring.md](docs/wiring.md).

## Build and flash

Uses [PlatformIO](https://platformio.org/).

```sh
cp include/config.example.h include/config.h    # then edit: WiFi, MQTT broker, passwords
pio run                                         # build
pio run -t upload                               # first flash over USB
```

After the first flash, update over WiFi at `http://<device-ip>/update` (user `admin`, password = `OTA_PASSWORD`). Upload `.pio/build/esp32dev/firmware.bin`.

Coming from 1.x of this fork: `python3 tools/migrate_v1_config.py path/to/old/config.h` writes `include/config.h` for you.

`include/config.h` is ignored by git. Firmware images contain your WiFi and MQTT passwords in plain text, so they are ignored too. Do not publish them.

## MQTT topics

Everything lives under `z906/` (change with `MQTT_BASE_TOPIC`). State topics are retained.

| Topic | Values |
|---|---|
| `z906/availability` | `online` / `offline` (last will) |
| `z906/volume/state`, `z906/volume/set` | 0–100 |
| `z906/bass/…`, `z906/center/…`, `z906/rear/…` | 0–100 |
| `z906/input/state`, `z906/input/set` | `Input 1` … `Input 6` (or your own names; `1`–`6` are also accepted) |
| `z906/effect/state`, `z906/effect/set` | `3D`, `2.1`, `4.1`, `None` |
| `z906/power/state`, `z906/power/set` | `ON` / `OFF` |
| `z906/mute/state`, `z906/mute/set` | `ON` / `OFF` |
| `z906/console/state` | `ON` / `OFF`, console connected and switched on |
| `z906/signal/state` | decode state reported by the amp |
| `z906/diag` | JSON with counters and voltages, every 30 s |
| `z906/resync/set`, `z906/restart/set` | any payload |

Payloads that are out of range or not understood are ignored.

## Home Assistant tips

**A knob or buttons for volume.** The amp has 44 volume steps, so one step is about 2.3 %. Change the volume by 3 % or more per click and every click is guaranteed to move it:

```yaml
actions:
  - action: number.set_value
    target:
      entity_id: number.z906_volume
    data:
      value: "{{ [states('number.z906_volume') | int(0) + 3, 100] | min }}"
```

Commands sent in quick succession are safe; the firmware always ends on the last value asked for.

**A slider on panels that only draw sliders for lights.** Wrap the number in a template light:

```yaml
template:
  - light:
      - name: Z906 Volume
        state: "{{ is_state('switch.z906_power', 'on') }}"
        level: "{{ (states('number.z906_volume') | float(0) * 2.55) | round }}"
        turn_on:
          - action: switch.turn_on
            target: { entity_id: switch.z906_power }
        turn_off:
          - action: switch.turn_off
            target: { entity_id: switch.z906_power }
        set_level:
          - action: number.set_value
            target: { entity_id: number.z906_volume }
            data:
              value: "{{ (brightness / 2.55) | round }}"
```

**Coming from the original firmware.** Entity ids stay the same. On its first connection this firmware removes the original firmware's retained discovery topics (`homeassistant/number/volume/config` and similar); Home Assistant deletes the old entities and creates them again a few seconds later. Set `MQTT_CLEAR_LEGACY_TOPICS 0` if you do not want that.

## Web interface

`http://<device-ip>/`

- **Status**: tracked state, the three sense-pin voltages, error counters per serial line.
- **Traffic log** (`/log`): the last ~2000 bytes between console, amp and this firmware, with timestamps and direction. This is the tool for telling a wiring problem from a firmware problem.
- **Firmware update** (`/update`).

The same numbers are published every 30 s on `z906/diag`.

## How it behaves

- Console and amp traffic is handled in its own task, once per millisecond. WiFi drop-outs, an unreachable MQTT broker or a firmware upload do not hold it up.
- Volume changes are closed-loop: a step counts only when the amp echoes it, so commands arriving in quick succession (a rotary knob, a slider being dragged) cannot overshoot. If echoes go missing the firmware reads the level back from the amp before continuing.
- Turning the knob on the console cancels a remote volume change that is still in progress.
- While the amp owes anyone a multi-byte reply, nothing else is sent to it; console input is held for those few milliseconds and then delivered in order.
- Amp messages are checksum-verified. A corrupt one is discarded and the state is re-read.
- When the firmware asks the amp for its status, the reply is not shown to the console.
- Commands are refused while the console is off, and dropped if they cannot be carried out within 8 seconds.
- After three crashes in a row the firmware starts in safe mode: a plain byte bridge plus WiFi and the update page.

More detail: [docs/how-it-works.md](docs/how-it-works.md).

## Tests

```sh
pio run          # once, to fetch ArduinoJson
make -C test     # needs only g++
```

`test/sim` contains a simulated amplifier (stateful, with real UART byte timing and the documented "do not talk to me while I am answering" behaviour) and a scripted console. The tests run the real protocol code against them: pass-through, status decoding for all six inputs, rapid volume commands, lost echoes, corrupt frames, link drops, `millis()` rollover and random noise on both lines.

## Troubleshooting

Start with the status page.

| What you see | Likely cause |
|---|---|
| `uart.*.parity` / `framing` counting up | poor contact or noise on that serial line |
| `link_downs` counting up while the console stays on | a sense line (DE-15 pins 8, 9, 15) is loose, or a threshold is marginal: compare `sense_v` with `thresholds_v` |
| `echo_timeouts`, `reply_timeouts` | bytes get lost between ESP32 and amp |
| `state_corrections` | the tracked state had drifted (echoes were lost) and was repaired |
| `link_up: false` with the console on | sense wiring; check `sense_v` |
| console shows 3 LEDs | it gets no serial answers: Rx/Tx swapped or open, or the ESP32 is not running |

Upstream's console hints still apply: with the console off, holding **Input** for 8 seconds resets its configuration; holding **Level** for 5 seconds while on toggles automatic standby.

## Settings

Everything in [`src/settings.h`](src/settings.h) can be overridden from `include/config.h`: pins, sense thresholds, MQTT topics, input names, and switches that bring back individual 1.x behaviours (`INPUT_EFFECT_MODE_LEGACY`, `FORWARD_BAD_FRAMES`, `SWALLOW_OWN_REPLIES`).

## Credits and licence

- [Jupsi](https://github.com/Jupsi/logi_z906_wifi) for the original project and the idea of keeping the console in the loop.
- [nomis](https://github.com/nomis/logitech-z906) for reverse engineering the interface and protocol.

GPL-3.0, as upstream. See [LICENSE](LICENSE).
