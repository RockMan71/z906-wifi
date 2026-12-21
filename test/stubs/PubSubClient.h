#pragma once
#include <map>
#include <string>
#include <vector>
#include "WiFi.h"
// records everything the firmware does with the broker
class PubSubClient {
public:
  typedef void (*Callback)(char*, uint8_t*, unsigned int);
  struct Msg { std::string topic, payload; bool retained; };
  static PubSubClient* instance;
  std::vector<Msg> log;
  std::map<std::string, std::string> retained;
  std::vector<std::string> subs;
  Callback cb = nullptr;
  bool up = false, allow_connect = true;
  size_t buffer = 256;
  std::string client_id, will_topic;
  explicit PubSubClient(WiFiClient&) { instance = this; }
  void setServer(IPAddress, int) {}
  void setServer(const char*, int) {}
  void setCallback(Callback c) { cb = c; }
  bool setBufferSize(size_t n) { buffer = n; return true; }
  void setSocketTimeout(int) {}
  void setKeepAlive(int) {}
  bool connect(const char* id, const char*, const char*, const char* will, int, bool, const char*) { client_id = id; will_topic = will; up = allow_connect; return up; }
  bool connected() { return up; }
  void disconnect() { up = false; }
  int state() { return -2; }
  bool loop() { return up; }
  bool subscribe(const char* t) { subs.push_back(t); return true; }
  bool publish(const char* t, const char* p, bool r) {
    if (strlen(t) + strlen(p) + 10 > buffer) return false;   // same limit as the real library
    log.push_back({t, p, r}); if (r) retained[t] = p; return true;
  }
  void deliver(const char* topic, const char* payload) {
    std::string t(topic), p(payload);
    cb(&t[0], (uint8_t*)&p[0], (unsigned)p.size());
  }
};
