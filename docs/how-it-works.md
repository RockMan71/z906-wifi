# How it works

## The protocol in one paragraph

The console sends one-byte commands to the amplifier (volume up, select input 3, …). The amplifier keeps all the state and echoes each command back; the console updates its display from the echoes. A few requests are answered with a longer message that starts with `0xAA`, followed by a type, a length, the data and a checksum. The amplifier has one weakness that shapes this firmware: **while it is sending a multi-byte answer, any further byte it receives corrupts that answer.** Full reference: [nomis/logitech-z906, protocol.rst](https://github.com/nomis/logitech-z906/blob/main/protocol.rst).

## Code layout

| File | Role |
|---|---|
| `src/z906_core.*` | All protocol logic. Plain C++, no Arduino calls, so it also runs in the PC simulator. |
| `src/hal.*` | UARTs, sense pins, the 1 ms task that runs the core, and the hand-over of commands, state and the traffic log to the network side. |
| `src/ha_mqtt.*` | MQTT connection, Home Assistant discovery, state publishing, command parsing. |
| `src/web.*` | Status page, traffic log, firmware upload. |
| `src/net.*`, `src/main.cpp` | WiFi and start-up. |

## Two tasks

The proxy task runs every millisecond at a higher priority than `loop()`. Everything that can block (WiFi, MQTT connect, HTTP upload) lives in `loop()`. The two sides only exchange three things: a queue of commands going in, a snapshot of state and counters coming out, and the traffic log.

## Console → amp

Bytes from the console are forwarded immediately, with one exception: after a request that the amp answers with a multi-byte message (`0x34` status, `0x31` idle time, `0x2F`, `0x25`), further console bytes wait until that answer is complete, then go out in order. The wait is normally under 10 ms and never more than 500 ms.

Multi-byte messages *from* the console (configuration reset, automatic-standby toggle, speaker test) are followed byte by byte so that their contents are not mistaken for commands and nothing is inserted into them.

## Amp → console

Single bytes are forwarded as they arrive and used to track state: level steps, input, effect, speakers on/off, decode state.

`0xAA` messages are collected completely and checksum-verified before anything is done with them. A good one is forwarded; a status message also refreshes the tracked state. A bad one is discarded, the bytes that follow are ignored until the line has been quiet for 30 ms (they are most likely the rest of the damaged message), and the firmware asks the amp for its status again.

## The firmware's own traffic

The firmware only sends something when the console has been quiet for 30 ms, no reply is outstanding and no console message is in progress.

- **Status request.** Sent after the console comes up (once its power-on burst is over), after anything that suggests the tracked state may be wrong, and after a console configuration write. The reply is used and **not forwarded**: the protocol notes say a running console misreads the amplifier's format of this message.
- **Volume and levels.** A target level is stored per channel. Steps are sent a few at a time; a step counts when its echo arrives. The remaining distance is recomputed from the echoed level each time, so a new target simply replaces the old one. If echoes stop, the firmware reads the status back before continuing, and gives up after three attempts.
- **Input change.** Same sequence as the console: volume to zero, select the input, select that input's stored effect, volume back.
- **Effect, speakers on/off.** One byte, confirmed by its echo, repeated up to twice if the echo does not come.
- **Mute.** Remembers the level, goes to zero, restores on unmute. Touching the console's knob or setting a volume ends the mute. This is separate from the console's own mute button.

## Link detection

Three DE-15 pins are sampled each millisecond (see [wiring.md](wiring.md)). The link counts as up when the console is present, on, and the amp is not starting. A median of the last three samples is used, and two consecutive bad results are needed to take the link down. While the link is down everything on the serial lines is discarded.

## Observed on real hardware

One Z906, firmware 2.0.2, December 2026. Taken from the firmware's own traffic log.

- **Status message length.** This amp sends 19 data bytes (`AA 0A 13 …`), not the 20 in the protocol notes. The layout is the same up to and including the digital-signal byte; the standby byte is at offset 17. The parser accepts both.
- **Echo timing.** The amp echoes a command about 1 ms after receiving it, and it echoes volume steps even when the level is already at its limit.
- **Console cold start.** As soon as the link is up the console sends `34`, and it lets go of the link about 20 ms after the reply. A reply that arrives late would miss that window.
- **Console power on.** Link up for about 120 ms, down for about one second while the amp starts, then up for good. The console's own power-on commands (`11 11`, effect, `39 38 39`) follow 1.3 to 1.5 seconds later. The firmware's status request, 400 ms after link-up, sits well clear of them.
- **Console power off.** `37 36`, then `34`; the link drops right after the reply.
- **Digital inputs.** After a switch to a digital input the amp first reports "no signal" (`18`) and the real decode state a few hundred milliseconds later. The console answers each with an effect command of its own (`35`, then the input's effect). These interleave harmlessly with the firmware's own input-change sequence.
- **Standby byte.** Reads 1 after the console is switched on until its `11 11` arrives, and 0 in the status read at power off. Shown on the status page, not used.

## Still unconfirmed

- That the amp echoes volume steps while the speakers are switched off with the Power switch.
- Behaviour over days of uptime.
