# Changelog

## 2.0.2

First version tested between a real console and amplifier. All functions worked, with no serial errors. Findings are in [docs/how-it-works.md](docs/how-it-works.md#observed-on-real-hardware).

Fixed
- Coming from the original firmware (or the 1.x fork), the seven original entities stayed bound to the original firmware's retained discovery topics (`homeassistant/number/volume/config` and so on, without a node id). Home Assistant ignored this firmware's discovery as a duplicate, so those entities kept old values and their commands went nowhere. On first connect the firmware now empties those topics, waits, and publishes its own discovery; Home Assistant removes the seven entities and creates them again.
- Entity ids are pinned with `default_entity_id`, so recreated entities get the ids they had.

## 2.0.1

First run on real hardware (ESP32 on the bench, no console attached): boots, joins WiFi, connects to MQTT, entities updated in place.

Fixed
- All entities showed "unavailable" after updating from 1.x. The old firmware used a different MQTT client id, so the broker published its last-will ("offline") about 20 seconds after 2.0.0 had already announced "online". The firmware now watches its availability topic and restores "online" if anything overwrites it.

## 2.0.0

Rewrite of the protocol handling after a review of 1.2 ([docs/review-v1.2.md](docs/review-v1.2.md)).

Fixed
- Input reported wrongly after a status read when the amp was on input 2, 5 or 6.
- Volume overshoot when volume commands arrived close together.
- Status frames the console never asked for were forwarded to it at every start.
- The console's own status request was answered after about 500 ms; now about 7 ms.
- The firmware's own status request could collide with console traffic.
- Corrupt amp frames were parsed and forwarded, and their tail read as commands.
- Out-of-range or non-numeric MQTT payloads were acted on (volume "200" set volume 0, unknown input text selected input 1).
- Power switch was published as OFF after every restart.
- Transmit lines were not held idle before the UARTs started.
- Commands were sent to the amp while the console was off.

Changed
- Serial proxy runs in its own task; network stalls no longer delay the console.
- Volume control is closed-loop on the amp's echoes.
- Input change sends the effect stored for that input (was: carry over / None). `INPUT_EFFECT_MODE_LEGACY 1` restores the old behaviour.
- State and command topics moved from `homeassistant/...` to `z906/...`. Discovery topics and unique_ids are unchanged, so existing entities are kept.
- State is published on change (was: every 2.5 s).
- Link detection uses a median of three samples.
- Project is a PlatformIO project; settings split into `include/config.h` (yours) and `src/settings.h` (defaults).

Added
- Mute switch, Signal sensor, diagnostic sensors, Restart and Resync buttons.
- Web status page, traffic log, per-line UART error counters, sense-pin voltages.
- Safe mode after repeated crashes.
- Host-side tests with a simulated amplifier and console.

## 1.2 (2026-06-13)

Power switch, "Console connected" sensor, HTTP firmware update page.

## 1.1 (2026-06-12)

Fork of Jupsi/logi_z906_wifi: timeout on multi-byte reads, MQTT reconnect back-off, both UARTs flushed while the console boots, `millis()` rollover fix, availability topic, OTA, settings in `config.h`.
