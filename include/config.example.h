// Copy this file to include/config.h and fill in your own values.
// include/config.h is ignored by git, so your passwords stay on your machine.
#pragma once

// ----- WiFi -----
#define WIFI_SSID      "your-wifi-name"
#define WIFI_PASSWORD  "your-wifi-password"
#define WIFI_HOSTNAME  "z906"

// ----- MQTT broker (Home Assistant Mosquitto add-on) -----
#define MQTT_HOST      "192.168.1.10"      // IP address or host name
#define MQTT_PORT      1883
#define MQTT_USER      "mqtt-user"
#define MQTT_PASSWORD  "mqtt-password"

// ----- Firmware updates over WiFi -----
// Used for ArduinoOTA and for http://<device-ip>/update (user "admin").
#define OTA_PASSWORD   "choose-a-password"

// Anything in src/settings.h can be overridden here, for example:
// #define INPUT_NAME_3 "TV (optical)"
// #define INPUT_EFFECT_MODE_LEGACY 1
