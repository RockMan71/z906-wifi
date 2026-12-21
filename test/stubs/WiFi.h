#pragma once
#include "Arduino.h"
struct IPAddress {
  bool fromString(const char* s) { int a, b, c, d; return sscanf(s, "%d.%d.%d.%d", &a, &b, &c, &d) == 4; }
  String toString() const { return String("192.168.1.50"); }
};
struct WiFiClient {};
struct WiFiStub {
  int RSSI() { return -61; }
  IPAddress localIP() { return IPAddress(); }
  String macAddress() { return String("AA:BB:CC:DD:EE:FF"); }
};
extern WiFiStub WiFi;
