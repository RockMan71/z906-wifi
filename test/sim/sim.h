// Host-side simulation of the Z906 console <-> amplifier serial link.
// Virtual time, two UART pairs with real byte timing (57600 8O1), a stateful
// amplifier model and a scripted console. Behaviour follows
// https://github.com/nomis/logitech-z906/blob/main/protocol.rst
// The collision model (what the amp does when a request arrives while it is
// still sending a multi-byte reply) is an interpretation of that document.
#pragma once
#include <cstdint>
#include <cstdio>
#include <deque>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace sim {

extern uint64_t now_us;          // virtual clock
extern uint32_t millis_offset;   // lets tests start near the 32-bit rollover
inline uint32_t millis32() { return (uint32_t)(now_us / 1000ULL + millis_offset); }

const uint64_t BYTE_US = 191;    // 11 bits at 57600 baud

struct Wire {
  struct B { uint64_t t; uint8_t v; };
  std::deque<B> q;
  std::vector<B> history;        // every byte ever put on the wire (arrival time)
  uint64_t busy_until = 0;
  void send(uint8_t v) {
    uint64_t s = now_us > busy_until ? now_us : busy_until;
    busy_until = s + BYTE_US;
    q.push_back({busy_until, v});
    history.push_back({busy_until, v});
  }
  void send(const uint8_t* p, size_t n) { for (size_t i = 0; i < n; i++) send(p[i]); }
  int available() const {
    int n = 0;
    for (auto& b : q) { if (b.t <= now_us) n++; else break; }
    return n;
  }
  int read() {
    if (q.empty() || q.front().t > now_us) return -1;
    uint8_t v = q.front().v; q.pop_front(); return v;
  }
  void clear() { q.clear(); }
  std::vector<uint8_t> bytes_since(uint64_t t0) const {
    std::vector<uint8_t> r; for (auto& b : history) if (b.t >= t0) r.push_back(b.v); return r;
  }
};

// input number (1..6) <-> select command byte
inline uint8_t input_cmd(int n) { static const uint8_t c[7] = {0, 0x02, 0x05, 0x03, 0x04, 0x06, 0x07}; return c[n]; }
inline int cmd_input(uint8_t c) { for (int n = 1; n <= 6; n++) if (input_cmd(n) == c) return n; return 0; }

struct AmpSim {
  Wire* rx = nullptr;            // from ESP
  Wire* tx = nullptr;            // to ESP
  // state
  uint8_t main = 10, rear = 21, center = 21, sub = 21;
  int input = 3;                 // 1..6
  uint8_t fx[7] = {0, 3, 0, 0, 0, 0, 0};  // effect per input number (0=3D 1=2.1 2=4.1 3=none)
  uint8_t digital = 0x0C, decode = 0x1E;
  uint8_t standby = 0, auto_standby = 0;
  bool powered = true;           // false: amp ignores everything (console off)
  // behaviour knobs
  uint64_t proc_us = 400;        // processing latency per request
  bool echo_when_clamped = true;
  double drop_echo_prob = 0.0;   // simulate lost echoes (bad wiring)
  std::mt19937 rng{12345};
  // statistics
  int max_main_seen = 0, n_requests = 0, n_status_requests = 0, n_collisions = 0;
  int n_frames_rx = 0, n_bad_frames_rx = 0;
  std::vector<uint8_t> rx_log;

  // output shift queue
  std::deque<uint8_t> out; int frame_left = 0; uint64_t next_out = 0;
  // inbound frame parser (console -> amp multi-byte)
  int in_state = 0, in_len = 0; std::vector<uint8_t> in_buf; uint64_t in_last = 0;
  uint64_t in_timeout_us = 100000;   // assumed: the amp abandons a frame that stalls
  struct Pend { uint64_t t; uint8_t v; }; std::deque<Pend> pend;

  static uint8_t cks(const std::vector<uint8_t>& f) {  // f starts at type
    uint8_t s = 0; for (auto v : f) s += v; return (uint8_t)(0x100 - s);
  }
  std::vector<uint8_t> status_frame() const {
    std::vector<uint8_t> f = {0x0A, 0x14, main, rear, center, sub, (uint8_t)(input - 1), 0,
                              fx[4], fx[5], fx[2], fx[6], fx[1], fx[3], digital, 0x00, 0x01, 0x05, 0x04,
                              standby, 0x00, auto_standby};
    f.push_back(cks(f));
    f.insert(f.begin(), 0xAA);
    return f;
  }
  void reply_single(uint8_t v) {
    if (drop_echo_prob > 0 && std::uniform_real_distribution<>(0, 1)(rng) < drop_echo_prob) return;
    if (frame_left > 0 && !out.empty()) { out.front() = v; n_collisions++; }  // overwrites part of the frame
    else out.push_back(v);
  }
  void reply_frame(const std::vector<uint8_t>& f) {
    if (frame_left > 0) { out.clear(); n_collisions++; }                      // starts again
    for (auto v : f) out.push_back(v);
    frame_left = (int)out.size();
  }
  void step_level(uint8_t& lvl, int d, uint8_t echo) {
    int n = (int)lvl + d; bool clamped = (n < 0 || n > 43);
    if (!clamped) lvl = (uint8_t)n;
    if (!clamped || echo_when_clamped) reply_single(echo);
    if (main > max_main_seen) max_main_seen = main;
  }
  void handle(uint8_t b) {
    rx_log.push_back(b);
    if (in_state && now_us - in_last > in_timeout_us) { in_state = 0; in_buf.clear(); }
    in_last = now_us;
    if (in_state) {                                 // inside a console->amp frame
      in_buf.push_back(b);
      if (in_state == 1) { in_state = 2; }
      else if (in_state == 2) { in_len = b; in_state = 3; }
      else if ((int)in_buf.size() == in_len + 3) {
        uint8_t s = 0; for (auto v : in_buf) s += v;
        n_frames_rx++; if (s != 0) n_bad_frames_rx++;
        else if (in_buf[0] == 0x0A) reply_frame({0xAA, 0xFF, 0x01, 0x8A, 0x76});
        in_state = 0; in_buf.clear();
      }
      return;
    }
    n_requests++;
    switch (b) {
      case 0xAA: in_state = 1; in_buf.clear(); n_requests--; break;
      case 0x08: step_level(main, +1, b); break;
      case 0x09: step_level(main, -1, b); break;
      case 0x0A: step_level(sub, +1, b); break;
      case 0x0B: step_level(sub, -1, b); break;
      case 0x0C: step_level(center, +1, b); break;
      case 0x0D: step_level(center, -1, b); break;
      case 0x0E: step_level(rear, +1, b); break;
      case 0x0F: step_level(rear, -1, b); break;
      case 0x02: case 0x05: case 0x03: case 0x04: case 0x06: case 0x07:
        input = cmd_input(b); reply_single(b);
        if (input >= 3 && input <= 5) reply_single(decode);
        break;
      case 0x14: fx[input] = 0; reply_single(b); break;
      case 0x16: fx[input] = 1; reply_single(b); break;
      case 0x15: fx[input] = 2; reply_single(b); break;
      case 0x35: fx[input] = 3; reply_single(b); break;
      case 0x34: n_status_requests++; reply_frame(status_frame()); break;
      case 0x31: reply_single(b); { std::vector<uint8_t> f = {0x0F, 0x03, 0x00, 0x00, 0x2A}; f.push_back(cks(f)); f.insert(f.begin(), 0xAA); reply_frame(f); } break;
      case 0x25: reply_single(b); { std::vector<uint8_t> f = {0x0C, 0x05, 0x00, 0x28, 0x29, 0x2A, 0x00}; f.push_back(cks(f)); f.insert(f.begin(), 0xAA); reply_frame(f); } break;
      case 0x2F: reply_single(b); { std::vector<uint8_t> f = {0x08, 0x03, 0x00, 0x04, 0x00}; f.push_back(cks(f)); f.insert(f.begin(), 0xAA); reply_frame(f); } break;
      default: reply_single(b); break;              // 10 11 30 36 37 38 39 3F ...
    }
  }
  void step() {
    while (rx->available() > 0) { int v = rx->read(); if (powered) pend.push_back({now_us + proc_us, (uint8_t)v}); }
    while (!pend.empty() && pend.front().t <= now_us) { uint8_t v = pend.front().v; pend.pop_front(); handle(v); }
    if (!out.empty() && now_us >= next_out) {
      tx->send(out.front()); out.pop_front(); next_out = now_us + BYTE_US;
      if (frame_left > 0) frame_left--;
      if (out.empty()) frame_left = 0;
    }
  }
};

struct World {
  Wire con2esp, esp2con, amp2esp, esp2amp;
  AmpSim amp;
  // sense pins as raw 12-bit ADC values: [0]=pin8 amp boot, [1]=pin9 console present, [2]=pin15 comms low
  int adc_boot = 0, adc_present = 4095, adc_low = 0;
  struct Ev { uint64_t t; std::function<void()> fn; };
  std::vector<Ev> events;
  World() { amp.rx = &esp2amp; amp.tx = &amp2esp; }
  void at_ms(double ms, std::function<void()> fn) { events.push_back({now_us + (uint64_t)(ms * 1000), fn}); }
  void console_send_at(double ms, std::vector<uint8_t> bytes) { at_ms(ms, [this, bytes] { con2esp.send(bytes.data(), bytes.size()); }); }
  void tick() {
    for (size_t i = 0; i < events.size();) {
      if (events[i].t <= now_us) { auto fn = events[i].fn; events.erase(events.begin() + i); fn(); } else i++;
    }
    amp.step();
  }
  void advance_us(uint64_t us) {
    uint64_t end = now_us + us;
    while (now_us < end) { now_us += 25; tick(); }
  }
  std::vector<uint8_t> console_rx() const { std::vector<uint8_t> r; for (auto& b : esp2con.history) r.push_back(b.v); return r; }
};

extern World* world;   // the world the firmware under test is attached to

inline std::string hex(const std::vector<uint8_t>& v) {
  std::string s; char b[4];
  for (auto x : v) { snprintf(b, sizeof b, "%02X ", x); s += b; }
  if (!s.empty()) s.pop_back();
  return s;
}

}  // namespace sim
