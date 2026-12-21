# Review of firmware 1.2

Reviewed December 2026: the 1.2 sources (the improved fork of Jupsi/logi_z906_wifi, about 1,550 lines), checked against the protocol documentation at nomis/logitech-z906 and against upstream as it stands today.

Where it says **reproduced**, the unmodified 1.2 sources were compiled for a PC and run against a simulated amplifier and console. The simulator follows the protocol documentation; how often the timing-dependent problems occur on a real amp is not known.

## Problems reproduced by running 1.2

**1. Wrong input after every status read.** `z906_serial.cpp:259` turns the amp's input index (0–5) into the internal value by adding 1, but the internal value is the *command byte* for that input (1→0x02, 2→0x05, 3→0x03, 4→0x04, 5→0x06, 6→0x07). Result:

| Amp is on | Home Assistant shows |
|---|---|
| Input 1 | Input 1 |
| Input 2 | **Input 1** |
| Input 3 | Input 3 |
| Input 4 | Input 4 |
| Input 5 | **Input 2** |
| Input 6 | **Input 5** |

It corrects itself the next time the input is changed. Until then a "next input" script starts from the wrong place. The same line is in upstream today.

**2. Volume overshoot when commands arrive close together.** The number of steps is computed from the level tracked through echoes, which lags behind what has already been sent. Two commands 4 ms apart (40 % then 60 %, starting from level 10): the amp ended on level 31 where 26 was asked for. Commands 30 ms apart came out right, so a slider that sends once on release is fine; a rotary controller sending a stream of values is not.

**3. Status messages the console did not ask for.** At start the firmware requests the amp's status twice (constructor, then first loop) and forwards both replies to the console. It does the same every time the link comes up. The protocol notes say a running console misreads the amplifier's version of this message (the digital-signal field uses different codes), which fits upstream's known issue "console is switching inputs and/or effect on its own".

**4. Console's own status request answered after about 500 ms.** After the console sends `0x34`, the amp's reply sits unread until the 500 ms block window ends. Measured 503 ms; the amp had answered within a few milliseconds.

**5. The firmware's own status request is unprotected.** The block window is only opened for the console's request. When the firmware asks (at link-up, which is when the console sends its power-on burst), console bytes are forwarded into the amp's reply. In the simulation the reply came back with seven bytes overwritten, was forwarded to the console anyway, and the echoes of the console's power-on commands were lost inside it. Depends on timing.

**6. Bad MQTT payloads are acted on.** Volume `"200"` set the volume to 0 (the value wraps in an 8-bit variable). Any non-numeric volume payload means 0. An unrecognised input name selects Input 1; an unrecognised effect selects None.

## Problems found by reading

**7. No checksum check, and no recovery after a damaged message.** A multi-byte message is parsed and forwarded whatever its checksum. If one arrives truncated or two run together, the leftover bytes are then read as one-byte commands. Level values look like level and effect commands, small values look like input selections, so both Home Assistant and the console are told about changes that never happened.

**8. Only `0x34` is treated as a request with a long answer.** `0x31` (the console's idle-time poll, every 60 s), `0x2F` and `0x25` also get multi-byte answers, and commands from Home Assistant can land in the middle of them.

**9. Console multi-byte messages are not followed.** Commands from Home Assistant can be inserted into the middle of a configuration write (configuration reset, automatic-standby toggle), and a `0x34` inside such a message opens a block window halfway through it.

**10. Link detection has no filtering.** One ADC sample per pin per loop decides. A single sample outside its threshold empties both serial buffers, drops whatever was in transit, and triggers a new status request (problem 3). The thresholds (0.1 V on one pin, 3.0 V on the others, uncalibrated ESP32 ADC) leave little margin. With marginal connectors this would show up as occasional lost commands and stale values.

**11. Network and serial proxy share one loop.** While the MQTT broker is unreachable (Home Assistant restarting), each reconnect attempt can block for several seconds, every 15 seconds; a firmware upload blocks for its whole duration. Console input is not forwarded during that time.

**12. Power switch state.** It starts as OFF after every restart of the ESP32 and is published that way, whatever the amp is doing. The console's power-off (`30 37 36`) is not recognised, so the switch can stay ON with the system off. Also: `0x10`/`0x11` are, per the protocol notes, "speakers off / on" as used for headphones, not a standby command. The "under 1 W" figure in the hand-over notes has not been measured.

**13. Input change from Home Assistant.** The effect sent with the new input is the current effect for inputs 1, 2, 6 and "None" for 3, 4, 5, which overwrites what the amp had stored for that input. The console sends each input's own effect. The mute/unmute around the change uses the tracked volume, so if that is off, the volume afterwards is different from before.

**14. Transmit lines are not held idle before the UARTs start**, so the amp and console can see a glitch byte when the ESP32 boots. Upstream fixed this in September 2026.

**15. Smaller things.** State reaches Home Assistant up to 2.5 s late, and all seven topics are republished for any change. 50 % reads back as 51 %. The WiFi hostname is set after `WiFi.mode()`, too late for the DHCP request. Commands are sent to the amp while the console is off. The version string still says 1.1. The project folder has no `platformio.ini`, so the build cannot be repeated from it. Mute code and several enums are unused. The hand-over notes list input names (AUX, Coax, Optical…) that the firmware does not use; it publishes "Input 1" to "Input 6".

**16. Publishing.** `config.h` holds the WiFi, MQTT and OTA passwords, and so do the files in `build/` (in plain text inside the firmware image). Neither should go into a repository.

## What 1.2 got right

The timeout on multi-byte reads (the original could hang forever), MQTT reconnect back-off, flushing both UARTs while the console boots, `millis()` rollover handling, the availability topic and OTA. Upstream has since merged equivalents of the first two (October 2026).

## What 2.0 does about it

All of the above are addressed in 2.0; see [how-it-works.md](how-it-works.md) and the [changelog](../CHANGELOG.md). Problem 1 is still in upstream today, as is most of 2 to 9, so they would be worth reporting there.
