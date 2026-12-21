#include "net.h"

#include <WiFi.h>

#include "settings.h"

static bool s_was_connected = false;
static uint32_t s_last_attempt = 0;

void wifiBegin() {
  WiFi.persistent(false);
  WiFi.setHostname(WIFI_HOSTNAME);   // has to come before mode() to reach the DHCP request
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.setSleep(false);              // lower latency, steadier MQTT
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  s_last_attempt = millis();
  Serial.printf("WiFi: connecting to %s\n", WIFI_SSID);
}

void wifiUpdate() {
  bool up = WiFi.status() == WL_CONNECTED;
  if (up && !s_was_connected) {
    s_was_connected = true;
    Serial.printf("WiFi: connected, IP %s, RSSI %d dBm\n", WiFi.localIP().toString().c_str(), WiFi.RSSI());
  }
  if (!up) {
    if (s_was_connected) {
      s_was_connected = false;
      s_last_attempt = millis();
      Serial.println("WiFi: connection lost");
    }
    // auto-reconnect normally recovers on its own; this is the fallback
    if (millis() - s_last_attempt >= WIFI_RETRY_INTERVAL_MS) {
      s_last_attempt = millis();
      Serial.println("WiFi: retrying");
      WiFi.disconnect();
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }
  }
}

bool wifiConnected() {
  return s_was_connected;
}
