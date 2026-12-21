// Host-side tests: the real protocol core (src/z906_core.cpp) against a
// simulated amplifier and console. Build and run with `make -C test`.
#include <cstdio>
#include <cstdlib>
#include <string>

#include "../../src/z906_core.h"
#include "sim.h"

namespace sim { uint64_t now_us = 0; uint32_t millis_offset = 0; World* world = nullptr; }
using namespace sim;
using namespace z906;

static int g_fail = 0, g_checks = 0;
static const char* g_test = "";
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_fail++; printf("    FAIL %s:%d  %s\n", g_test, __LINE__, #cond); } } while (0)
#define CHECK_EQ(a, b) do { g_checks++; long _a = (long)(a), _b = (long)(b); if (_a != _b) { g_fail++; printf("    FAIL %s:%d  %s == %s  (%ld vs %ld)\n", g_test, __LINE__, #a, #b, _a, _b); } } while (0)

struct SimIo : Io {
  World& w;
  std::vector<std::pair<uint8_t, uint8_t>> tr;
  explicit SimIo(World& world) : w(world) {}
  uint32_t millis() override { return millis32(); }
  int ampAvailable() override { return w.amp2esp.available(); }
  int ampRead() override { return w.amp2esp.read(); }
  void ampWrite(const uint8_t* p, size_t n) override { w.esp2amp.send(p, n); }
  int consoleAvailable() override { return w.con2esp.available(); }
  int consoleRead() override { return w.con2esp.read(); }
  void consoleWrite(const uint8_t* p, size_t n) override { w.esp2con.send(p, n); }
  void trace(uint8_t k, uint8_t v) override { tr.push_back({k, v}); }
};

struct Rig {
  World w;
  SimIo io;
  Config cfg;
  Core* core = nullptr;
  bool link_ok = true;
  explicit Rig(uint32_t start_millis = 1000) : io(w) {
    now_us = 0; millis_offset = start_millis; world = &w;
  }
  ~Rig() { delete core; }
  void boot() { core = new Core(io, cfg); }
  void run_ms(double ms) {
    uint64_t end = now_us + (uint64_t)(ms * 1000);
    while (now_us < end) { core->poll(link_ok); w.advance_us(1000); }
  }
  // boot with the console already running and let the first status sync finish
  void start() { boot(); run_ms(1500); }
  const State& st() { return core->state(); }
  const Stats& stats() { return core->stats(); }
  size_t mark() { return w.esp2con.history.size(); }
  std::vector<uint8_t> console_rx_from(size_t m) { std::vector<uint8_t> r; for (size_t i = m; i < w.esp2con.history.size(); i++) r.push_back(w.esp2con.history[i].v); return r; }
};

static int count(const std::vector<uint8_t>& v, uint8_t b) { int n = 0; for (auto x : v) n += (x == b); return n; }
static bool contains_seq(const std::vector<uint8_t>& v, const std::vector<uint8_t>& s) {
  if (s.size() > v.size()) return false;
  for (size_t i = 0; i + s.size() <= v.size(); i++) if (std::equal(s.begin(), s.end(), v.begin() + (long)i)) return true;
  return false;
}

// -------------------------------------------------------------------------

static void test_helpers() {
  g_test = "helpers";
  for (int p = 0; p <= 100; p++) CHECK(percentToLevel(p) <= 43);
  CHECK_EQ(percentToLevel(0), 0); CHECK_EQ(percentToLevel(100), 43); CHECK_EQ(percentToLevel(50), 22);
  CHECK_EQ(percentToLevel(200), 43); CHECK_EQ(percentToLevel(-5), 0);
  for (int l = 0; l <= 43; l++) CHECK_EQ(percentToLevel(levelToPercent((uint8_t)l)), l);   // round trip is stable
  for (uint8_t n = 1; n <= 6; n++) CHECK_EQ(commandToInput(inputToCommand(n)), n);
  const uint8_t doc[] = {0x0A, 0x14, 0x0A, 0x15, 0x15, 0x15, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 1, 5, 4, 0, 0, 0};
  CHECK_EQ(frameChecksum(doc, sizeof doc), 0x8C);        // example from protocol.rst
  const uint8_t doc2[] = {0x0E, 0x03, 0x20, 0x00, 0x00};
  CHECK_EQ(frameChecksum(doc2, sizeof doc2), 0xCF);
}

static void test_status_decode_all_inputs() {
  g_test = "status decode";
  for (int n = 1; n <= 6; n++) {
    Rig r; r.w.amp.input = n; r.w.amp.main = 17; r.w.amp.rear = 5; r.w.amp.center = 30; r.w.amp.sub = 43;
    for (int i = 1; i <= 6; i++) r.w.amp.fx[i] = (uint8_t)(i % 4);
    r.start();
    CHECK(r.st().known);
    CHECK_EQ(r.st().input, n);                              // v1.2 reported inputs 2, 5 and 6 wrongly
    CHECK_EQ(r.st().level[CH_MAIN], 17); CHECK_EQ(r.st().level[CH_REAR], 5);
    CHECK_EQ(r.st().level[CH_CENTER], 30); CHECK_EQ(r.st().level[CH_SUB], 43);
    for (int i = 1; i <= 6; i++) CHECK_EQ(r.st().effect[i - 1], i % 4);
    CHECK_EQ(r.st().currentEffect(), n % 4);
  }
}

static void test_own_status_request_is_private() {
  g_test = "own status private";
  Rig r; r.start();
  CHECK_EQ(r.w.amp.n_status_requests, 1);                   // one request, not two
  CHECK_EQ(r.w.console_rx().size(), 0);                     // the console never sees a reply it did not ask for
  CHECK_EQ(r.stats().frames_swallowed, 1);
  CHECK_EQ(r.w.amp.n_collisions, 0);
}

static void test_passthrough_and_tracking() {
  g_test = "passthrough";
  Rig r; r.w.amp.main = 10; r.start();
  size_t m = r.mark();
  r.w.console_send_at(1, {0x30, 0x08, 0x08, 0x08, 0x09});   // knob: up up up down
  r.run_ms(100);
  CHECK(r.console_rx_from(m) == std::vector<uint8_t>({0x30, 0x08, 0x08, 0x08, 0x09}));
  CHECK_EQ(r.w.amp.main, 12); CHECK_EQ(r.st().level[CH_MAIN], 12);
  // console input change to optical: mute, input, effect, unmute
  m = r.mark();
  std::vector<uint8_t> seq(12, 0x09); seq.push_back(0x04); seq.push_back(0x15); for (int i = 0; i < 12; i++) seq.push_back(0x08);
  r.w.console_send_at(1, seq); r.run_ms(200);
  CHECK_EQ(r.st().input, 4); CHECK_EQ(r.st().currentEffect(), FX_4_1); CHECK_EQ(r.st().level[CH_MAIN], 12);
  CHECK_EQ(r.st().decode, 0x1E);
  CHECK_EQ(r.console_rx_from(m).size(), seq.size() + 1);    // every echo plus the decode-state byte
  // power bytes
  r.w.console_send_at(1, {0x10, 0x10, 0x3F}); r.run_ms(50); CHECK_EQ(r.st().power, 0);
  r.w.console_send_at(1, {0x11, 0x11, 0x14}); r.run_ms(50); CHECK_EQ(r.st().power, 1);
  CHECK_EQ(r.stats().checksum_errors, 0); CHECK_EQ(r.stats().dropped_amp, 0);
}

static void test_console_status_request_fast() {
  g_test = "console status";
  Rig r; r.start();
  size_t m = r.mark(); uint64_t t0 = now_us + 5000;
  r.w.console_send_at(5, {0x34});
  r.w.console_send_at(6, {0x08, 0x08});                     // console keeps talking while the reply is due
  r.run_ms(300);
  auto rx = r.console_rx_from(m);
  CHECK_EQ(rx.size(), 24 + 2);
  CHECK(rx.size() >= 24 && rx[0] == 0xAA && rx[1] == 0x0A);
  double ms = (r.w.esp2con.history[m].t - t0) / 1000.0;
  CHECK(ms < 20.0);                                         // v1.2: 503 ms
  CHECK_EQ(r.w.amp.n_collisions, 0);                        // the two volume bytes were held until the reply was complete
  CHECK_EQ(r.w.amp.main, 12);
  CHECK_EQ(r.st().level[CH_MAIN], 12);
  printf("    console status reply latency: %.1f ms\n", ms);
}

static void test_idle_time_poll_protected() {
  g_test = "idle poll";
  Rig r; r.start();
  size_t m = r.mark();
  r.w.console_send_at(5, {0x31});                           // the console's 60 s idle-time poll
  r.w.at_ms(5.3, [&] { r.core->setLevel(CH_MAIN, 20); });   // HA command lands in the middle of the reply
  r.run_ms(500);
  auto rx = r.console_rx_from(m);
  CHECK(contains_seq(rx, {0x31, 0xAA, 0x0F, 0x03, 0x00, 0x00, 0x2A, 0xC4}));   // reply intact
  CHECK_EQ(r.w.amp.n_collisions, 0);
  CHECK_EQ(r.w.amp.main, 20);
}

static void test_volume_closed_loop() {
  g_test = "volume";
  for (int target = 0; target <= 43; target += 7) {
    Rig r; r.w.amp.main = 21; r.start();
    CHECK(r.core->setLevel(CH_MAIN, (uint8_t)target)); r.run_ms(1000);
    CHECK_EQ(r.w.amp.main, target); CHECK_EQ(r.st().level[CH_MAIN], target); CHECK(!r.st().busy);
  }
  { // all four channels at once
    Rig r; r.start();
    r.core->setLevel(CH_MAIN, 30); r.core->setLevel(CH_SUB, 0); r.core->setLevel(CH_CENTER, 43); r.core->setLevel(CH_REAR, 10);
    r.run_ms(1500);
    CHECK_EQ(r.w.amp.main, 30); CHECK_EQ(r.w.amp.sub, 0); CHECK_EQ(r.w.amp.center, 43); CHECK_EQ(r.w.amp.rear, 10);
    CHECK_EQ(r.stats().cmd_failed, 0);
  }
}

static void test_rapid_commands_no_overshoot() {
  g_test = "no overshoot";
  { Rig r; r.w.amp.main = 10; r.start();                    // the v1.2 failure: ended at 31 instead of 26
    r.w.at_ms(10, [&] { r.core->setLevel(CH_MAIN, 17); });
    r.w.at_ms(14, [&] { r.core->setLevel(CH_MAIN, 26); });
    r.run_ms(1000);
    CHECK_EQ(r.w.amp.main, 26); CHECK_EQ(r.w.amp.max_main_seen, 26); }
  { Rig r; r.w.amp.main = 10; r.w.amp.proc_us = 6000; r.start();   // slow amp, knob-style stream of targets
    for (int i = 0; i < 40; i++) r.w.at_ms(10 + i * 7, [&r, i] { r.core->setLevel(CH_MAIN, (uint8_t)(10 + (i % 15))); });
    r.run_ms(3000);
    CHECK_EQ(r.w.amp.main, 10 + (39 % 15)); CHECK(r.w.amp.max_main_seen <= 24); }
  { Rig r; r.w.amp.main = 30; r.start();                    // reversal mid-ramp
    r.w.at_ms(5, [&] { r.core->setLevel(CH_MAIN, 0); });
    r.w.at_ms(12, [&] { r.core->setLevel(CH_MAIN, 35); });
    r.run_ms(1500);
    CHECK_EQ(r.w.amp.main, 35); CHECK_EQ(r.w.amp.max_main_seen, 35); }
}

static void test_lost_echoes() {
  g_test = "lost echoes";
  int worst = 0;
  for (unsigned seed = 1; seed <= 40; seed++) {
    Rig r; r.w.amp.main = 5; r.w.amp.rng.seed(seed); r.start();
    r.w.amp.drop_echo_prob = 0.10;                          // flaky wiring: one echo in ten never arrives
    r.core->setLevel(CH_MAIN, 25); r.run_ms(8000);
    r.w.amp.drop_echo_prob = 0;
    r.run_ms(3000);
    if (r.w.amp.max_main_seen > worst) worst = r.w.amp.max_main_seen;
    CHECK(r.w.amp.max_main_seen <= 27);                     // never runs away
    CHECK_EQ(r.st().level[CH_MAIN], r.w.amp.main);          // and what HA shows matches the amp afterwards
    CHECK(!r.st().busy);
  }
  printf("    10%% lost echoes, target 25: highest level ever reached across 40 runs = %d\n", worst);
}

static void test_no_echo_when_clamped() {
  g_test = "clamp";
  Rig r; r.w.amp.main = 40; r.w.amp.echo_when_clamped = false; r.start();
  r.core->setLevel(CH_MAIN, 43); r.run_ms(2000);
  CHECK_EQ(r.w.amp.main, 43); CHECK_EQ(r.st().level[CH_MAIN], 43); CHECK(!r.st().busy);
}

static void test_input_switch() {
  g_test = "input switch";
  { Rig r; r.w.amp.main = 18; r.w.amp.input = 6; r.w.amp.fx[6] = 0; r.w.amp.fx[3] = 2; r.start();
    size_t a = r.w.amp.rx_log.size();
    CHECK(r.core->setInput(3)); r.run_ms(1500);
    CHECK_EQ(r.w.amp.input, 3); CHECK_EQ(r.st().input, 3);
    CHECK_EQ(r.w.amp.main, 18); CHECK_EQ(r.st().level[CH_MAIN], 18);
    CHECK_EQ(r.w.amp.fx[3], 2); CHECK_EQ(r.w.amp.fx[6], 0);  // each input keeps its own effect
    std::vector<uint8_t> sent(r.w.amp.rx_log.begin() + (long)a, r.w.amp.rx_log.end());
    std::vector<uint8_t> expect = {0x30}; for (int i = 0; i < 18; i++) expect.push_back(0x09);
    expect.push_back(0x03); expect.push_back(0x15); for (int i = 0; i < 18; i++) expect.push_back(0x08);
    CHECK(sent == expect);                                   // mute, input, that input's effect, unmute
    CHECK_EQ(r.stats().cmd_failed, 0); CHECK(!r.st().busy); }
  { Rig r; r.w.amp.input = 4; r.start();                     // selecting the current input does nothing
    size_t a = r.w.amp.rx_log.size(); r.core->setInput(4); r.run_ms(300);
    CHECK_EQ(r.w.amp.rx_log.size(), a); }
  { Rig r; r.w.amp.main = 12; r.w.amp.input = 1; r.start();  // "next input" tapped three times quickly
    r.w.at_ms(5, [&] { r.core->setInput(2); }); r.w.at_ms(40, [&] { r.core->setInput(3); }); r.w.at_ms(80, [&] { r.core->setInput(4); });
    r.run_ms(2500);
    CHECK_EQ(r.w.amp.input, 4); CHECK_EQ(r.w.amp.main, 12); CHECK(!r.st().busy); }
  { Rig r; r.w.amp.main = 12; r.w.amp.input = 1; r.start();  // volume set during an input change applies at the end
    r.w.at_ms(5, [&] { r.core->setInput(5); }); r.w.at_ms(15, [&] { r.core->setLevel(CH_MAIN, 20); });
    r.run_ms(2500);
    CHECK_EQ(r.w.amp.input, 5); CHECK_EQ(r.w.amp.main, 20); }
  { Rig r; r.cfg.input_effect_mode = FX_MODE_LEGACY; r.w.amp.input = 6; r.w.amp.fx[6] = 0; r.w.amp.fx[3] = 2; r.start();
    r.core->setInput(3); r.run_ms(1500); CHECK_EQ(r.w.amp.fx[3], 3); }   // v1.x behaviour still available
}

static void test_effect_power_mute() {
  g_test = "effect/power/mute";
  Rig r; r.w.amp.main = 15; r.w.amp.input = 2; r.w.amp.fx[2] = 0; r.start();
  CHECK(r.core->setEffect(FX_4_1)); r.run_ms(300);
  CHECK_EQ(r.w.amp.fx[2], 2); CHECK_EQ(r.st().currentEffect(), FX_4_1);
  size_t a = r.w.amp.rx_log.size();
  CHECK(r.core->setPower(false)); r.run_ms(300);
  CHECK_EQ(r.st().power, 0); CHECK(count(std::vector<uint8_t>(r.w.amp.rx_log.begin() + (long)a, r.w.amp.rx_log.end()), 0x10) == 1);
  CHECK(r.core->setPower(true)); r.run_ms(300); CHECK_EQ(r.st().power, 1);
  CHECK(r.core->setMute(true)); r.run_ms(600);
  CHECK_EQ(r.w.amp.main, 0); CHECK(r.st().muted);
  CHECK(r.core->setMute(false)); r.run_ms(600);
  CHECK_EQ(r.w.amp.main, 15); CHECK(!r.st().muted);
  r.core->setMute(true); r.run_ms(600);
  r.w.console_send_at(1, {0x08, 0x08}); r.run_ms(200);       // touching the knob ends the mute
  CHECK(!r.st().muted); CHECK_EQ(r.w.amp.main, 2);
  CHECK(!r.core->setLevel(CH_MAIN, 44)); CHECK(!r.core->setInput(7)); CHECK(!r.core->setInput(0));
}

static void test_console_wins() {
  g_test = "console wins";
  Rig r; r.w.amp.main = 5; r.w.amp.proc_us = 3000; r.start();
  r.w.at_ms(5, [&] { r.core->setLevel(CH_MAIN, 40); });
  r.w.console_send_at(60, {0x09, 0x09, 0x09});               // user grabs the knob mid-ramp
  r.run_ms(2000);
  CHECK(r.w.amp.main < 40); CHECK_EQ(r.st().level[CH_MAIN], r.w.amp.main); CHECK(!r.st().busy);
}

static void test_corrupt_frame() {
  g_test = "corrupt frame";
  Rig r; r.w.amp.main = 10; r.w.amp.sub = 21; r.w.amp.input = 3; r.start();
  size_t m = r.mark();
  auto f = r.w.amp.status_frame(); f[5] ^= 0x40;             // bit error on the wire
  r.w.at_ms(5, [&r, f] { r.w.amp2esp.send(f.data(), f.size()); });
  r.run_ms(40);
  CHECK_EQ(r.stats().checksum_errors, 1);
  CHECK_EQ(r.console_rx_from(m).size(), 0);                  // nothing of it reaches the console
  CHECK_EQ(r.st().level[CH_MAIN], 10); CHECK_EQ(r.st().input, 3);
  r.run_ms(2500);
  // truncated frame followed by its tail: the tail must not be read as commands
  std::vector<uint8_t> part(f.begin(), f.begin() + 9);
  r.w.at_ms(5, [&r, part] { r.w.amp2esp.send(part.data(), part.size()); });
  r.run_ms(2500);
  CHECK(r.stats().frame_timeouts >= 1);
  // two frames run together (what v1.2 turned into phantom input/effect changes)
  auto g = r.w.amp.status_frame(); std::vector<uint8_t> glued(g.begin(), g.begin() + 7); glued.insert(glued.end(), g.begin(), g.end());
  r.w.at_ms(5, [&r, glued] { r.w.amp2esp.send(glued.data(), glued.size()); });
  r.run_ms(2500);
  CHECK_EQ(r.console_rx_from(m).size(), 0);
  CHECK_EQ(r.st().level[CH_MAIN], 10); CHECK_EQ(r.st().level[CH_SUB], 21); CHECK_EQ(r.st().input, 3);
  CHECK(r.stats().status_requests >= 2);                     // it re-read the real state afterwards
  // normal service resumes
  r.w.console_send_at(1, {0x08}); r.run_ms(100);
  CHECK_EQ(r.st().level[CH_MAIN], 11); CHECK_EQ(r.console_rx_from(m).size(), 1);
}

static void test_stray_aa() {
  g_test = "stray 0xAA";
  Rig r; r.start();
  r.w.at_ms(5, [&] { r.w.amp2esp.send(0xAA); });
  r.run_ms(30);
  r.w.console_send_at(1, {0x08}); r.run_ms(300);             // console traffic keeps flowing to the amp meanwhile
  CHECK_EQ(r.w.amp.main, 11);
  r.run_ms(2000);
  CHECK_EQ(r.st().level[CH_MAIN], 11);                       // and state is repaired by a re-read
}

static void test_console_frame_not_interleaved() {
  g_test = "console frame";
  Rig r; r.w.amp.main = 10; r.start();
  // auto-standby toggle: AA 0E.. + AA 0A.. + 36, sent slowly so it spans many polls
  std::vector<uint8_t> a = {0xAA, 0x0E, 0x03, 0x20, 0x00, 0x00, 0xCF};
  std::vector<uint8_t> b = {0x0A, 0x14, 0x0A, 0x15, 0x15, 0x15, 0, 0, 0, 0, 0, 0, 3, 0, 0, 0, 0x34, 5, 4, 0, 0, 1};  // note the 0x34 inside the payload
  b.push_back(AmpSim::cks(b)); b.insert(b.begin(), 0xAA);
  std::vector<uint8_t> all = a; all.insert(all.end(), b.begin(), b.end()); all.push_back(0x36);
  for (size_t i = 0; i < all.size(); i++) r.w.console_send_at(5 + i * 3.0, {all[i]});
  r.w.at_ms(20, [&] { r.core->setLevel(CH_MAIN, 20); });     // HA command arrives mid-frame
  size_t before = r.w.amp.rx_log.size();
  r.run_ms(1500);
  std::vector<uint8_t> got(r.w.amp.rx_log.begin() + (long)before, r.w.amp.rx_log.begin() + (long)(before + all.size()));
  CHECK(got == all);                                         // frames reached the amp byte for byte
  CHECK_EQ(r.w.amp.n_frames_rx, 2); CHECK_EQ(r.w.amp.n_bad_frames_rx, 0);
  CHECK_EQ(r.w.amp.main, 20);                                // and the HA command ran afterwards
  CHECK_EQ(r.stats().console_frames, 2);
  CHECK(r.stats().status_requests >= 2);                     // state re-read after the config write
}

static void test_link_handling() {
  g_test = "link";
  { Rig r; r.start(); CHECK(r.st().link_up);
    r.link_ok = false; r.core->poll(false); r.w.advance_us(1000); r.link_ok = true;   // one noisy sample
    r.w.console_send_at(1, {0x08}); r.run_ms(100);
    CHECK(r.st().link_up); CHECK_EQ(r.stats().link_downs, 0); CHECK_EQ(r.w.amp.main, 11); }
  { Rig r; r.start();
    r.w.console_send_at(1, {0x11, 0x11}); r.run_ms(50); CHECK_EQ(r.st().power, 1);
    r.link_ok = false; r.run_ms(50); CHECK(!r.st().link_up); CHECK_EQ(r.st().power, 1);   // could be a glitch
    r.run_ms(2500); CHECK_EQ(r.st().power, 0);              // console really off
    CHECK(!r.core->setLevel(CH_MAIN, 30));                  // console off: commands are refused, not sent into the void
    size_t m = r.mark(); size_t a = r.w.amp.rx_log.size();
    r.w.at_ms(1, [&] { uint8_t junk[] = {0x00, 0xFF, 0xAA, 0x08, 0x02}; r.w.con2esp.send(junk, 5); r.w.amp2esp.send(junk, 5); });
    r.run_ms(100);
    CHECK_EQ(r.console_rx_from(m).size(), 0); CHECK_EQ(r.w.amp.rx_log.size(), a);   // power-cycle noise goes nowhere
    // console powers on: its burst must get through untouched and before our own status request
    r.link_ok = true; r.w.amp.main = 14;
    r.w.console_send_at(3, {0x11, 0x11, 0x14, 0x39, 0x38, 0x30, 0x39});
    r.run_ms(2000);
    std::vector<uint8_t> sent(r.w.amp.rx_log.begin() + (long)a, r.w.amp.rx_log.end());
    CHECK(sent == std::vector<uint8_t>({0x11, 0x11, 0x14, 0x39, 0x38, 0x30, 0x39, 0x34}));
    CHECK(r.console_rx_from(m) == std::vector<uint8_t>({0x11, 0x11, 0x14, 0x39, 0x38, 0x30, 0x39}));
    CHECK_EQ(r.w.amp.n_collisions, 0);
    CHECK_EQ(r.st().power, 1); CHECK_EQ(r.st().level[CH_MAIN], 14); }
}

static void test_amp_silent() {
  g_test = "amp silent";
  Rig r; r.w.amp.powered = false; r.boot(); r.run_ms(3000);
  CHECK(!r.st().known);
  CHECK(r.core->setLevel(CH_MAIN, 30)); r.run_ms(12000);
  CHECK(!r.st().busy); CHECK(r.stats().cmd_failed >= 1);
  CHECK(r.stats().status_requests <= 6);                    // backs off instead of hammering
  size_t a = r.w.esp2amp.history.size();
  r.w.console_send_at(1, {0x08, 0x34, 0x09}); r.run_ms(1000);   // console traffic still gets through after the reply timeout
  CHECK(r.w.esp2amp.history.size() >= a + 3);
}

static void test_millis_rollover() {
  g_test = "rollover";
  Rig r(0xFFFFFFFFu - 2500); r.w.amp.main = 10; r.start();  // clock wraps about a second after start
  CHECK(r.st().known);
  r.core->setLevel(CH_MAIN, 30); r.run_ms(1500);
  CHECK_EQ(r.w.amp.main, 30);
  r.w.console_send_at(1, {0x34}); r.run_ms(300);
  r.core->setInput(1); r.run_ms(1500);
  CHECK_EQ(r.w.amp.input, 1); CHECK_EQ(r.w.amp.main, 30); CHECK(!r.st().busy);
  CHECK(millis32() < 100000);                               // confirm we really crossed it
}

#ifndef FUZZ_RUNS
#define FUZZ_RUNS 60
#endif
static void test_fuzz() {
  g_test = "fuzz";
  for (unsigned seed = 1; seed <= FUZZ_RUNS; seed++) {
    Rig r;
    std::mt19937 rng(seed);
    r.w.amp.proc_us = 200 + rng() % 8000;                    // amp answering anywhere from 0.2 to 8 ms
    r.w.amp.echo_when_clamped = rng() & 1;
    r.start();
    for (int i = 0; i < 400; i++) {
      double t = std::uniform_real_distribution<>(0, 4000)(rng);
      int kind = (int)(rng() % 10);
      uint8_t b = (uint8_t)rng();
      if (kind < 3) r.w.at_ms(t, [&r, b] { r.w.amp2esp.send(b); });            // noise on the amp line
      else if (kind < 5) r.w.at_ms(t, [&r, b] { r.w.con2esp.send(b); });       // noise on the console line
      else if (kind == 5) r.w.at_ms(t, [&r, b] { r.core->setLevel((Channel)(b % 4), (uint8_t)(b % 44)); });
      else if (kind == 6) r.w.at_ms(t, [&r, b] { r.core->setInput((uint8_t)(1 + b % 6)); });
      else if (kind == 7) r.w.at_ms(t, [&r, b] { r.link_ok = (b % 8) != 0; });
      else if (kind == 8) r.w.at_ms(t, [&r, b] { r.core->setMute(b & 1); r.core->setPower(b & 2); });
      else r.w.at_ms(t, [&r, b] { r.core->setEffect((Effect)(b % 4)); });
    }
    r.run_ms(4500);
    // noise over; everything must settle and agree with the amp again
    r.link_ok = true; r.core->requestStatus(); r.run_ms(45000);
    CHECK(r.st().link_up); CHECK(!r.st().busy);
    CHECK_EQ(r.st().level[CH_MAIN], r.w.amp.main); CHECK_EQ(r.st().level[CH_SUB], r.w.amp.sub);
    CHECK_EQ(r.st().input, r.w.amp.input);
    size_t m = r.mark(); uint8_t before = r.w.amp.main;
    r.w.console_send_at(1, {(uint8_t)(before < 43 ? 0x08 : 0x09)}); r.run_ms(200);
    CHECK_EQ(r.console_rx_from(m).size(), 1);               // proxy is alive
    CHECK(r.core->setLevel(CH_MAIN, 20)); r.run_ms(2000); CHECK_EQ(r.w.amp.main, 20);
  }
}

int main() {
  struct { const char* name; void (*fn)(); } tests[] = {
    {"helpers and checksum", test_helpers},
    {"status frame decoding, all six inputs", test_status_decode_all_inputs},
    {"own status request stays private", test_own_status_request_is_private},
    {"console traffic passes through, state follows echoes", test_passthrough_and_tracking},
    {"console status request answered promptly", test_console_status_request_fast},
    {"idle-time poll protected from injected commands", test_idle_time_poll_protected},
    {"volume reaches every target", test_volume_closed_loop},
    {"rapid volume commands cannot overshoot", test_rapid_commands_no_overshoot},
    {"lost echoes (flaky wiring)", test_lost_echoes},
    {"amp that does not echo at the limit", test_no_echo_when_clamped},
    {"input switching", test_input_switch},
    {"effect, power, mute", test_effect_power_mute},
    {"console knob overrides a remote ramp", test_console_wins},
    {"corrupt and truncated frames", test_corrupt_frame},
    {"stray 0xAA byte", test_stray_aa},
    {"console multi-byte frames never interleaved", test_console_frame_not_interleaved},
    {"link up/down handling", test_link_handling},
    {"amplifier not answering", test_amp_silent},
    {"millis() rollover", test_millis_rollover},
    {"random noise on both lines", test_fuzz},
  };
  for (auto& t : tests) {
    int f0 = g_fail;
    printf("  %s\n", t.name);
    t.fn();
    if (g_fail != f0) printf("  ^^^ FAILED\n");
  }
  printf("\n%d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
