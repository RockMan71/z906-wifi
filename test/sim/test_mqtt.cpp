// Host-side tests of the Home Assistant / MQTT layer (src/ha_mqtt.cpp) with a
// recording broker stand-in. Checks discovery, state publishing and command
// parsing, including that the v1.x entities are updated in place.
#include <ArduinoJson.h>
#include <cstdio>
#include <set>

#include "../../src/ha_mqtt.h"
#include "../../src/hal.h"
#include "PubSubClient.h"

uint32_t g_millis = 5000;
SerialStub Serial;
EspStub ESP;
WiFiStub WiFi;
PubSubClient* PubSubClient::instance = nullptr;

using namespace z906;

// ---- stand-in for hal.cpp ----
static HalSnapshot g_snap;
struct Call { std::string what; int a, b; };
static std::vector<Call> g_calls;
static bool g_accept = true;
namespace hal {
bool setLevel(Channel ch, uint8_t level) { g_calls.push_back({"level", ch, level}); return g_accept; }
bool setInput(uint8_t input) { g_calls.push_back({"input", input, 0}); return g_accept; }
bool setEffect(Effect fx) { g_calls.push_back({"effect", fx, 0}); return g_accept; }
bool setPower(bool on) { g_calls.push_back({"power", on, 0}); return g_accept; }
bool setMute(bool on) { g_calls.push_back({"mute", on, 0}); return g_accept; }
bool requestStatus() { g_calls.push_back({"status", 0, 0}); return g_accept; }
void snapshot(HalSnapshot& out, bool) { out = g_snap; }
float rawToVolts(uint16_t raw) { return raw * 3.3f / 4095.0f; }
}  // namespace hal

static int g_fail = 0, g_checks = 0;
#define CHECK(cond) do { g_checks++; if (!(cond)) { g_fail++; printf("    FAIL line %d  %s\n", __LINE__, #cond); } } while (0)

static PubSubClient& B() { return *PubSubClient::instance; }
static void change() { g_snap.change++; }
static void spin(int ms) { for (int i = 0; i < ms; i += 10) { g_millis += 10; hamqtt::loop(); } }
static std::string ret(const char* t) { auto it = B().retained.find(t); return it == B().retained.end() ? "<none>" : it->second; }
static int published_since(size_t mark, const char* topic) { int n = 0; for (size_t i = mark; i < B().log.size(); i++) n += B().log[i].topic == topic; return n; }

int main() {
  g_snap.state.link_up = true; g_snap.state.known = true;
  g_snap.state.level[CH_MAIN] = 22; g_snap.state.level[CH_REAR] = 10; g_snap.state.level[CH_CENTER] = 43; g_snap.state.level[CH_SUB] = 0;
  g_snap.state.input = 5; for (int i = 0; i < 6; i++) g_snap.state.effect[i] = FX_NONE; g_snap.state.effect[4] = FX_4_1;
  g_snap.state.power = -1; g_snap.state.decode = 0x17;
  g_snap.change = 1;

  hamqtt::begin();
  hamqtt::loop();
  CHECK(B().connected());
  CHECK(B().client_id == "z906-AABBCCDDEEFF");
  CHECK(B().will_topic == "z906/availability");
  CHECK(ret("z906/availability") == "online");

  printf("  discovery\n");
  // the eight v1.x entities: same discovery topic and unique_id as before, so Home Assistant keeps them
  const char* legacy[8][2] = {
    {"homeassistant/number/z906/volume/config", "Z906_Volume"}, {"homeassistant/number/z906/volume_bass/config", "Z906_Volume_Bass"},
    {"homeassistant/number/z906/volume_center/config", "Z906_Volume_Center"}, {"homeassistant/number/z906/volume_rear/config", "Z906_Volume_Rear"},
    {"homeassistant/binary_sensor/z906/power/config", "Z906_Power"}, {"homeassistant/switch/z906/power/config", "Z906_Power_Switch"},
    {"homeassistant/select/z906/input/config", "Z906_Input"}, {"homeassistant/select/z906/effect/config", "Z906_Effect"}};
  // entity ids Home Assistant had for them; pinned so that recreated entities get the same
  const char* ids[8] = {"number.z906_volume", "number.z906_volume_bass", "number.z906_volume_center", "number.z906_volume_rear",
                        "binary_sensor.z906_power", "switch.z906_power", "select.z906_input", "select.z906_effect"};
  int li = 0;
  for (auto& l : legacy) {
    JsonDocument d; CHECK(B().retained.count(l[0]) == 1);
    { JsonDocument e; deserializeJson(e, B().retained[l[0]]); CHECK(std::string(e["default_entity_id"] | "") == ids[li++]); }
    CHECK(!deserializeJson(d, B().retained[l[0]]));
    CHECK(std::string(d["unique_id"] | "") == l[1]);
    CHECK(std::string(d["device"]["identifiers"][0] | "") == "Z906");
    CHECK(std::string(d["availability_topic"] | "") == "z906/availability");
  }
  std::set<std::string> uids; size_t biggest = 0; int configs = 0;
  for (auto& kv : B().retained) {
    if (kv.first.size() < 7 || kv.first.compare(kv.first.size() - 7, 7, "/config") != 0 || kv.second.empty()) continue;
    configs++;
    JsonDocument d; CHECK(!deserializeJson(d, kv.second));
    uids.insert(d["unique_id"] | "");
    if (kv.second.size() > biggest) biggest = kv.second.size();
    if (d["command_topic"].is<const char*>()) CHECK(std::string(d["command_topic"] | "").rfind("z906/", 0) == 0);
  }
  CHECK(configs == 15); CHECK((int)uids.size() == configs);
  for (const char* id : {"switch.z906_mute", "sensor.z906_signal", "sensor.z906_wifi_signal", "sensor.z906_serial_errors", "sensor.z906_console_link_drops", "button.z906_restart", "button.z906_resync"}) {
    bool found = false;
    for (auto& kv : B().retained) if (kv.second.find(std::string("\"default_entity_id\":\"") + id + "\"") != std::string::npos) found = true;
    CHECK(found);
  }
  // found on the first real flash: the original firmware's discovery topics were
  // still retained and owned the entities, so ours was ignored as a duplicate
  { int cleared = -1, ours = -1;
    for (size_t i = 0; i < B().log.size(); i++) {
      if (B().log[i].topic == "homeassistant/number/volume/config" && B().log[i].payload.empty()) cleared = (int)i;
      if (B().log[i].topic == "homeassistant/number/z906/volume/config" && ours < 0) ours = (int)i;
    }
    CHECK(cleared >= 0); CHECK(ours > cleared); }                 // old one removed first, then ours
  for (const char* tpc : {"homeassistant/number/volume/bass/config", "homeassistant/binary_sensor/power/config", "homeassistant/select/input/config", "homeassistant/select/effect/config"})
    CHECK(ret(tpc) == "");
  printf("    %d entities, largest discovery payload %zu bytes (buffer %zu)\n", configs, biggest, B().buffer);
  { JsonDocument d; deserializeJson(d, B().retained["homeassistant/select/z906/input/config"]);
    CHECK(d["options"].size() == 6); CHECK(std::string(d["options"][2] | "") == "Input 3"); }
  { JsonDocument d; deserializeJson(d, B().retained["homeassistant/number/z906/volume/config"]);
    CHECK(d["min"] == 0); CHECK(d["max"] == 100); CHECK(std::string(d["state_topic"] | "") == "z906/volume/state"); }
  CHECK(B().subs.size() == 2 && B().subs[0] == "z906/+/set" && B().subs[1] == "z906/availability");

  printf("  stale last-will\n");
  // found on the first real flash: the broker published the old firmware's
  // last-will ("offline") about 20 s after 2.0.0 had connected and said "online"
  B().retained["z906/availability"] = "offline"; B().deliver("z906/availability", "offline");
  CHECK(ret("z906/availability") == "online");
  { size_t m0 = B().log.size(); B().deliver("z906/availability", "online"); CHECK(B().log.size() == m0); }   // no echo loop

  printf("  initial state\n");
  CHECK(ret("z906/volume/state") == "51"); CHECK(ret("z906/rear/state") == "23"); CHECK(ret("z906/center/state") == "100"); CHECK(ret("z906/bass/state") == "0");
  CHECK(ret("z906/input/state") == "Input 5"); CHECK(ret("z906/effect/state") == "4.1");
  CHECK(ret("z906/power/state") == "<none>");            // unknown after a restart: retained value left alone
  CHECK(ret("z906/console/state") == "ON"); CHECK(ret("z906/signal/state") == "5.1"); CHECK(ret("z906/mute/state") == "OFF");
  CHECK(ret("homeassistant/number/z906/volume/state") == "");   // old retained topics cleared
  CHECK(ret("homeassistant/switch/z906/power/state") == "");

  printf("  commands\n");
  auto last = [] { return g_calls.empty() ? Call{"", -1, -1} : g_calls.back(); };
  B().deliver("z906/volume/set", "50"); CHECK(last().what == "level" && last().a == CH_MAIN && last().b == 22);
  B().deliver("z906/bass/set", "100"); CHECK(last().a == CH_SUB && last().b == 43);
  B().deliver("z906/center/set", "0"); CHECK(last().a == CH_CENTER && last().b == 0);
  B().deliver("z906/rear/set", "50.2"); CHECK(last().a == CH_REAR && last().b == 22);
  size_t n = g_calls.size();
  for (const char* junk : {"200", "-1", "unavailable", "unknown", "None", "", "12abc"}) B().deliver("z906/volume/set", junk);
  CHECK(g_calls.size() == n);                            // v1.2 turned these into volume 0
  B().deliver("z906/input/set", "Input 3"); CHECK(last().what == "input" && last().a == 3);
  B().deliver("z906/input/set", "6"); CHECK(last().a == 6);
  n = g_calls.size(); B().deliver("z906/input/set", "unavailable"); B().deliver("z906/input/set", "Input 7"); CHECK(g_calls.size() == n);   // v1.2 switched to Input 1
  B().deliver("z906/effect/set", "2.1"); CHECK(last().what == "effect" && last().a == FX_2_1);
  n = g_calls.size(); B().deliver("z906/effect/set", "Stereo"); CHECK(g_calls.size() == n);
  B().deliver("z906/power/set", "OFF"); CHECK(last().what == "power" && last().a == 0);
  B().deliver("z906/power/set", "ON"); CHECK(last().a == 1);
  n = g_calls.size(); B().deliver("z906/power/set", "toggle"); CHECK(g_calls.size() == n);
  B().deliver("z906/mute/set", "ON"); CHECK(last().what == "mute" && last().a == 1);
  B().deliver("z906/resync/set", "PRESS"); CHECK(last().what == "status");
  n = g_calls.size(); B().deliver("z906/volume/state", "10"); B().deliver("other/volume/set", "10"); CHECK(g_calls.size() == n);

  printf("  state updates\n");
  // slider released at 50 %: amp lands on level 22; HA is told 50, not 51
  change(); spin(300); CHECK(ret("z906/volume/state") == "50");
  // console knob moves it: the true figure is shown again
  g_snap.state.level[CH_MAIN] = 23; change(); spin(300); CHECK(ret("z906/volume/state") == "53");
  // input change in progress: level dips to zero, HA must not see that
  size_t mark = B().log.size();
  g_snap.state.busy = true; g_snap.state.level[CH_MAIN] = 0; change(); spin(200);
  g_snap.state.input = 3; g_snap.state.effect[2] = FX_3D; change(); spin(200);
  CHECK(ret("z906/volume/state") == "53"); CHECK(ret("z906/input/state") == "Input 3"); CHECK(ret("z906/effect/state") == "3D");
  g_snap.state.level[CH_MAIN] = 23; g_snap.state.busy = false; change(); spin(300);
  CHECK(published_since(mark, "z906/volume/state") == 0);
  // a long ramp does show up after a while
  g_snap.state.busy = true; g_snap.state.level[CH_MAIN] = 30; change(); spin(2000); CHECK(ret("z906/volume/state") == "70");
  g_snap.state.busy = false; change(); spin(200);
  // power and mute
  g_snap.state.power = 0; g_snap.state.muted = true; change(); spin(300);
  CHECK(ret("z906/power/state") == "OFF"); CHECK(ret("z906/mute/state") == "ON");
  // after a migration the discovery and all values are sent once more, 15 s in
  mark = B().log.size(); spin(16000);
  CHECK(published_since(mark, "homeassistant/number/z906/volume/config") == 1);
  CHECK(published_since(mark, "z906/volume/state") == 1); CHECK(published_since(mark, "z906/input/state") == 1);
  // nothing changes -> nothing is sent, apart from the console heartbeat and diagnostics
  mark = B().log.size(); spin(65000);
  CHECK(published_since(mark, "homeassistant/number/z906/volume/config") == 0);
  CHECK(published_since(mark, "z906/volume/state") == 0);
  CHECK(published_since(mark, "z906/console/state") >= 3);
  CHECK(published_since(mark, "z906/diag") >= 2);
  { JsonDocument d; std::string p; for (auto& m : B().log) if (m.topic == "z906/diag") p = m.payload;
    CHECK(!deserializeJson(d, p)); CHECK(d["rssi"] == -61); CHECK(d["sense_v"]["console_pin9"].size() == 3); CHECK(d["link_drops"].is<int>());
    printf("    diagnostics payload %zu bytes\n", p.size()); }
  // console switched off
  g_snap.state.link_up = false; change(); spin(300); CHECK(ret("z906/console/state") == "OFF");

  printf("  broker outage\n");
  B().up = false; B().allow_connect = false; mark = B().log.size();
  spin(30000); CHECK(B().log.size() == mark);
  B().allow_connect = true; g_snap.state.level[CH_MAIN] = 5; change(); spin(11000);
  CHECK(B().connected()); CHECK(ret("z906/volume/state") == "12"); CHECK(ret("z906/availability") == "online");

  printf("\n%d checks, %d failed\n", g_checks, g_fail);
  return g_fail ? 1 : 0;
}
