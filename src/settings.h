// Default settings. Do not edit for your own setup: put a #define with the
// same name in include/config.h and it takes precedence.
#pragma once
#include "config.h"

// ----- names in Home Assistant -----
#ifndef DEVICE_NAME
#define DEVICE_NAME "Z906"
#endif
// The select options. Changing these changes the option text Home Assistant
// sees, so automations that use select_option need the same text.
#ifndef INPUT_NAME_1
#define INPUT_NAME_1 "Input 1"   // 3.5 mm, 6 channel direct
#endif
#ifndef INPUT_NAME_2
#define INPUT_NAME_2 "Input 2"   // RCA
#endif
#ifndef INPUT_NAME_3
#define INPUT_NAME_3 "Input 3"   // optical 1
#endif
#ifndef INPUT_NAME_4
#define INPUT_NAME_4 "Input 4"   // optical 2
#endif
#ifndef INPUT_NAME_5
#define INPUT_NAME_5 "Input 5"   // coaxial
#endif
#ifndef INPUT_NAME_6
#define INPUT_NAME_6 "Input 6"   // 3.5 mm on the console
#endif

// ----- MQTT -----
#ifndef MQTT_BASE_TOPIC
#define MQTT_BASE_TOPIC "z906"                 // state and command topics live under this
#endif
#ifndef HA_DISCOVERY_PREFIX
#define HA_DISCOVERY_PREFIX "homeassistant"
#endif
#ifndef HA_NODE_ID
#define HA_NODE_ID "z906"
#endif
#ifndef HA_UNIQUE_PREFIX
#define HA_UNIQUE_PREFIX "Z906"                // unique_id prefix; unchanged from v1.x so entities are kept
#endif
#ifndef MQTT_RECONNECT_INTERVAL_MS
#define MQTT_RECONNECT_INTERVAL_MS 10000UL
#endif
#ifndef MQTT_CLEAR_LEGACY_TOPICS
#define MQTT_CLEAR_LEGACY_TOPICS 1             // remove the retained v1.x state topics under homeassistant/
#endif
#ifndef DIAG_INTERVAL_MS
#define DIAG_INTERVAL_MS 30000UL
#endif

// ----- WiFi / OTA -----
#ifndef WIFI_RETRY_INTERVAL_MS
#define WIFI_RETRY_INTERVAL_MS 30000UL
#endif
#ifndef OTA_ENABLED
#define OTA_ENABLED 1
#endif

// ----- ESP32 pins (see docs/wiring.md) -----
#ifndef PIN_CONSOLE_RX
#define PIN_CONSOLE_RX 16      // <- console pin 13 (console Tx)
#endif
#ifndef PIN_CONSOLE_TX
#define PIN_CONSOLE_TX 17      // -> console pin 12 (console Rx)
#endif
#ifndef PIN_AMP_RX
#define PIN_AMP_RX 22          // <- amplifier pin 12 (amp Tx)
#endif
#ifndef PIN_AMP_TX
#define PIN_AMP_TX 23          // -> amplifier pin 13 (amp Rx)
#endif
#ifndef PIN_SENSE_AMP_BOOT
#define PIN_SENSE_AMP_BOOT 32  // DE-15 pin 8: 3.3 V while the amp is starting / stopping
#endif
#ifndef PIN_SENSE_CONSOLE
#define PIN_SENSE_CONSOLE 34   // DE-15 pin 9: 3.3 V while the console is plugged in and powered
#endif
#ifndef PIN_SENSE_COMMS
#define PIN_SENSE_COMMS 35     // DE-15 pin 15: pulled to 0 V by the console while it is on
#endif

// ----- link detection thresholds (volts, same scale as v1.x: raw * 3.3 / 4095) -----
#ifndef SENSE_AMP_BOOT_MAX_V
#define SENSE_AMP_BOOT_MAX_V 3.0f    // above this the amp is booting: ignore the wires
#endif
#ifndef SENSE_CONSOLE_MIN_V
#define SENSE_CONSOLE_MIN_V 3.0f     // below this no console is connected
#endif
#ifndef SENSE_COMMS_MAX_V
#define SENSE_COMMS_MAX_V 0.1f       // above this the console is off
#endif

// ----- behaviour -----
#ifndef INPUT_EFFECT_MODE_LEGACY
#define INPUT_EFFECT_MODE_LEGACY 0   // 1 = v1.x effect handling on input change
#endif
#ifndef FORWARD_BAD_FRAMES
#define FORWARD_BAD_FRAMES 0         // 1 = pass amp frames with a bad checksum to the console (v1.x did)
#endif
#ifndef SWALLOW_OWN_REPLIES
#define SWALLOW_OWN_REPLIES 1        // 0 = show the console the status frames this firmware asks for (v1.x did)
#endif
#ifndef STATUS_RESYNC_SECONDS
#define STATUS_RESYNC_SECONDS 0      // periodic state refresh from the amp; 0 = only after something looked wrong
#endif
#ifndef UART_ERROR_COUNTERS
#define UART_ERROR_COUNTERS 1        // count parity / framing errors per line (wiring quality)
#endif
#ifndef TRACE_ENTRIES
#define TRACE_ENTRIES 2048           // size of the traffic log shown at http://<device-ip>/log
#endif
