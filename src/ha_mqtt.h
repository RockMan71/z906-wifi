// MQTT client, Home Assistant discovery, state publishing and command parsing.
#pragma once
#include <Arduino.h>

namespace hamqtt {
void begin();
void loop();            // call from loop() while WiFi is up
bool connected();
uint32_t reconnects();
const char* resetReasonText();
}  // namespace hamqtt
