/*
  Logitech Z906 WiFi / MQTT mod for Home Assistant

  An ESP32 sits between the Z906 console and the amplifier. It passes their
  serial traffic through, follows the amplifier's state, and lets Home
  Assistant change volume, levels, input, effect and speaker power over MQTT.

  Based on https://github.com/Jupsi/logi_z906_wifi (GPL-3.0).
  Protocol: https://github.com/nomis/logitech-z906

  Structure
    z906_core.*   protocol logic, portable C++, tested on a PC (test/)
    hal.*         UARTs, sense pins and the 1 ms proxy task
    ha_mqtt.*     MQTT, Home Assistant discovery, commands
    web.*         status page, traffic log, firmware upload
    net.*         WiFi
  Settings: include/config.h (yours) on top of src/settings.h (defaults).
*/
#include <Arduino.h>
#include <esp_system.h>

#include "ha_mqtt.h"
#include "hal.h"
#include "net.h"
#include "settings.h"
#include "version.h"
#include "web.h"

#if OTA_ENABLED
#include <ArduinoOTA.h>
#endif
static bool s_net_services = false;

// Survives a crash or watchdog reset (not a power cycle). After three crashes
// in a row within a minute of starting, the next boot runs in safe mode: the
// console and amp are bridged byte for byte and only WiFi and the firmware
// upload page run, so a bad build can always be replaced without USB.
RTC_NOINIT_ATTR static uint32_t s_crash_magic;
RTC_NOINIT_ATTR static uint32_t s_crash_count;
static const uint32_t kCrashMagic = 0x5A393036;
static bool s_safe_mode = false;
static bool s_boot_confirmed = false;

static bool crashedLastTime() {
  switch (esp_reset_reason()) {
    case ESP_RST_PANIC:
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:
      return true;
    default:
      return false;
  }
}

void setup() {
  Serial.begin(115200);
  if (s_crash_magic != kCrashMagic) {
    s_crash_magic = kCrashMagic;
    s_crash_count = 0;
  }
  if (crashedLastTime()) s_crash_count++;
  else s_crash_count = 0;
  s_safe_mode = s_crash_count >= 3;

  Serial.printf("\nZ906 WiFi mod %s, reset: %s%s\n", FW_VERSION, hamqtt::resetReasonText(), s_safe_mode ? ", SAFE MODE" : "");

  hal::begin(s_safe_mode);   // console <-> amp traffic flows from here on, independent of the network
  wifiBegin();
  if (!s_safe_mode) hamqtt::begin();
}

void loop() {
  wifiUpdate();

  if (!s_boot_confirmed && millis() > 60000UL) {
    s_boot_confirmed = true;
    s_crash_count = 0;
  }

  if (wifiConnected()) {
    if (!s_net_services) {
      s_net_services = true;
#if OTA_ENABLED
      ArduinoOTA.setHostname(WIFI_HOSTNAME);
      ArduinoOTA.setPassword(OTA_PASSWORD);
      ArduinoOTA.begin();
      Serial.println("OTA: ready (http://<ip>/update, espota on 3232)");
#endif
      web::begin(OTA_ENABLED != 0);
    }
#if OTA_ENABLED
    ArduinoOTA.handle();
#endif
    web::loop();
    if (!s_safe_mode) hamqtt::loop();
  }
  delay(2);
}
