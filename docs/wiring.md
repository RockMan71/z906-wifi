# Wiring

The console's cable normally plugs straight into the amplifier (subwoofer) with a DE-15 ("VGA") connector. The ESP32 goes in between: every pin is passed straight through **except 12 and 13**, the serial lines, which are cut and routed through the ESP32.

| DE-15 pin | Function | Amp side | Console side | ESP32 |
|---|---|---|---|---|
| 1, 2 | headphone audio R, L | straight through | | – |
| 3 | audio ground | straight through | | – |
| 4, 5 | console aux input R, L | straight through | | – |
| 6 | ground | straight through | | **GND** |
| 7 | unknown (handshake between amp and console) | straight through | | – |
| 8 | amp start-up signal (3.3 V while the amp boots or shuts down) | straight through | | **GPIO 32** (sense) |
| 9 | 3.3 V from the console while it is plugged in | straight through | | **GPIO 34** (sense) |
| 10 | unknown | straight through | | – |
| 11 | 3.3 V supply for the console | straight through | | – |
| 12 | amp Tx → console Rx | amp pin 12 → **GPIO 22** | console pin 12 ← **GPIO 17** | |
| 13 | console Tx → amp Rx | amp pin 13 ← **GPIO 23** | console pin 13 → **GPIO 16** | |
| 14 | unused | straight through | | – |
| 15 | console pulls this to 0 V while it is on | straight through | | **GPIO 35** (sense) |

Serial is 3.3 V, 57600 baud, 8 data bits, odd parity, 1 stop bit. Pins can be changed in `include/config.h`.

The three sense lines only listen. Together they tell the firmware when the console is present, switched on, and the amp has finished starting; outside that window whatever is on the serial lines is ignored.

## Recommended additions

**Pull-up resistors on the two ESP32 transmit lines.** 10 kΩ from GPIO 17 to 3.3 V and 10 kΩ from GPIO 23 to 3.3 V. While the ESP32 restarts (power-up, firmware update, crash) its pins float for a few hundred milliseconds. A UART reads a floating or low line as data, so the amp and the console can receive random bytes, and to the amp random bytes are commands. The pull-ups keep both lines at their idle level until the firmware takes over.

**Soldered connections.** Jumper wires pushed into screw terminals, or joined to each other, are the usual reason for a link that works most of the time. A small prototype board with the two DE-15 connectors and the ESP32 soldered to it removes every one of those joints.

**Keep the audio pins short.** Pins 1–5 carry analogue audio. They only need to go from one connector to the other; long loops near the ESP32's antenna can pick up noise.

## Cables

If a VGA cable is used between the box and the amplifier, it has to connect **all 15 pins individually**. Many VGA cables leave pin 9 out, and some join the ground pins (5, 6, 7, 8, 10) together, which here would short an audio channel and the amp's start-up signal to ground. A cable sold as "fully wired" or "15-pin straight through", or a short hand-made pigtail, avoids both.

## Power

The ESP32 needs its own 5 V supply (USB). Pin 11 is the console's 3.3 V supply from the amp; how much spare current it has is unknown, and an ESP32 draws short peaks of several hundred milliamps when transmitting, so it should not be powered from there.

Note that the console and amp cannot talk to each other while the ESP32 is unpowered. Power the ESP32 before, or together with, the speaker system.

## Enclosure

One box is enough:

- a panel-mount DE-15 **socket** for the console's own cable,
- a short DE-15 **plug** on a cable (or a second panel connector plus a short fully-wired cable) to the amplifier,
- an opening for USB power,
- keep the ESP32's antenna end away from metal and from the audio wires.
