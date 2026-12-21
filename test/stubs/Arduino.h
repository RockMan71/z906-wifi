// Just enough of the Arduino API to compile src/ha_mqtt.cpp on a PC.
#pragma once
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <strings.h>

extern uint32_t g_millis;
inline uint32_t millis() { return g_millis; }
inline void delay(uint32_t ms) { g_millis += ms; }

class String {
  std::string s_;
public:
  String() {}
  String(const char* c) : s_(c ? c : "") {}
  String(const std::string& c) : s_(c) {}
  String(float v, int dec) { char b[32]; snprintf(b, sizeof b, "%.*f", dec, (double)v); s_ = b; }
  String& operator=(const char* c) { s_ = c ? c : ""; return *this; }
  const char* c_str() const { return s_.c_str(); }
  size_t length() const { return s_.size(); }
  bool concat(const char* c) { if (c) s_ += c; return true; }
  String& operator+=(const char* c) { s_ += c; return *this; }
  String& operator+=(char c) { s_ += c; return *this; }
  String& operator+=(const String& o) { s_ += o.s_; return *this; }
  String operator+(const char* c) const { return String(s_ + c); }
  String operator+(const String& o) const { return String(s_ + o.s_); }
  bool operator==(const char* c) const { return s_ == c; }
  bool endsWith(const char* c) const { size_t n = strlen(c); return s_.size() >= n && s_.compare(s_.size() - n, n, c) == 0; }
  String substring(size_t a, size_t b) const { return String(s_.substr(a, b - a)); }
  String substring(size_t a) const { return String(s_.substr(a)); }
  void replace(const char* a, const char* b) { size_t p; while ((p = s_.find(a)) != std::string::npos) s_.replace(p, strlen(a), b); }
  long toInt() const { return atol(s_.c_str()); }
  void reserve(size_t) {}
};
inline String operator+(const char* a, const String& b) { return String(a) + b; }

struct SerialStub {
  void printf(const char*, ...) {}
  void println(const char*) {}
  void begin(int) {}
};
extern SerialStub Serial;
struct EspStub {
  uint32_t getFreeHeap() { return 200000; }
  void restart() { restarted = true; }
  bool restarted = false;
};
extern EspStub ESP;
