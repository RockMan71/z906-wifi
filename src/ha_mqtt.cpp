#include "ha_mqtt.h"

#include <ArduinoJson.h>
#include <PubSubClient.h>
#include <WiFi.h>
#include <esp_system.h>

#include "hal.h"
#include "settings.h"
#include "version.h"

using namespace z906;

namespace {

WiFiClient s_net;
PubSubClient s_mqtt(s_net);
String s_client_id;
uint32_t s_last_attempt = 0;
bool s_attempted = false;
uint32_t s_reconnects = 0;
bool s_legacy_cleared = false;
bool s_rediscover = false;
uint32_t s_rediscover_at = 0;

const char* const kInputNames[6] = {INPUT_NAME_1, INPUT_NAME_2, INPUT_NAME_3, INPUT_NAME_4, INPUT_NAME_5, INPUT_NAME_6};
const char* const kEffectNames[4] = {"3D", "2.1", "4.1", "None"};
// MQTT object name per channel, in z906::Channel order (main, rear, centre, sub)
const char* const kChannelTopic[CH_COUNT] = {"volume", "rear", "center", "bass"};

#define T(suffix) MQTT_BASE_TOPIC "/" suffix
const char* const kAvailability = T("availability");

// ---- what Home Assistant was last told ----
struct Published {
  bool valid = false;
  int level[CH_COUNT] = {-1, -1, -1, -1};
  int input = -1, effect = -1, power = -2, muted = -1, link = -1, decode = -1;
} s_pub;
uint32_t s_seen_change = 0xFFFFFFFF;
uint32_t s_busy_since = 0;
bool s_was_busy = false;
uint32_t s_last_state_pub = 0, s_last_link_pub = 0, s_last_diag = 0;
bool s_diag_now = false;

// A slider set to 50 % lands on level 22, which reads back as 51 %. While the
// amp is still on the level a command asked for, report the commanded figure
// so sliders in Home Assistant do not jump after release.
int s_cmd_percent[CH_COUNT] = {-1, -1, -1, -1};

int shownPercent(int ch, uint8_t level) {
  if (s_cmd_percent[ch] >= 0 && percentToLevel(s_cmd_percent[ch]) == level) return s_cmd_percent[ch];
  s_cmd_percent[ch] = -1;
  return levelToPercent(level);
}

const char* decodeText(uint8_t d) {
  switch (d) {
    case 0x17: return "5.1";
    case 0x18: return "No signal";
    case 0x19: return "4.1";
    case 0x1A: return "3.1";
    case 0x1B: return "2.1";
    case 0x1C: return "2.0";
    case 0x1D: return "Signal";
    case 0x1E: return "2.0 (effects)";
    case 0x1F: return "Unknown";
    default: return "None";
  }
}

void pub(const char* topic, const char* payload, bool retained = true) {
  if (s_mqtt.connected()) s_mqtt.publish(topic, payload, retained);
}

void pubInt(const char* topic, int v) {
  char b[12];
  snprintf(b, sizeof b, "%d", v);
  pub(topic, b);
}

// ---------------------------------------------------------------- discovery

void deviceBlock(JsonDocument& doc) {
  JsonObject dev = doc["device"].to<JsonObject>();
  dev["name"] = DEVICE_NAME;
  dev["model"] = "Z906";
  dev["manufacturer"] = "Logitech";
  dev["sw_version"] = FW_VERSION;
  dev["configuration_url"] = String("http://") + WiFi.localIP().toString() + "/";
  dev["identifiers"].to<JsonArray>().add(HA_UNIQUE_PREFIX);
  doc["availability_topic"] = kAvailability;
}

// entity_suffix pins the entity id (<domain>.<node>_<suffix>) for entities that
// Home Assistant creates fresh; existing entities keep whatever id they have.
void sendConfig(const char* component, const char* object, JsonDocument& doc, const char* entity_suffix = nullptr) {
  deviceBlock(doc);
  doc["default_entity_id"] = String(component) + "." HA_NODE_ID "_" + (entity_suffix ? entity_suffix : object);
  String topic = String(HA_DISCOVERY_PREFIX "/") + component + "/" HA_NODE_ID "/" + object + "/config";
  String payload;
  serializeJson(doc, payload);
  if (!s_mqtt.publish(topic.c_str(), payload.c_str(), true)) {
    Serial.printf("MQTT: discovery for %s did not fit (%u bytes)\n", object, (unsigned)payload.length());
  }
}

void discoverNumber(const char* object, const char* name, const char* uid, const char* topic, const char* icon) {
  JsonDocument doc;
  doc["name"] = name;
  doc["unique_id"] = uid;
  doc["state_topic"] = String(MQTT_BASE_TOPIC "/") + topic + "/state";
  doc["command_topic"] = String(MQTT_BASE_TOPIC "/") + topic + "/set";
  doc["unit_of_measurement"] = "%";
  doc["min"] = 0;
  doc["max"] = 100;
  doc["icon"] = icon;
  sendConfig("number", object, doc);
}

void discoverDiagSensor(const char* object, const char* entity_suffix, const char* name, const char* uid, const char* tmpl, const char* unit, const char* dev_class, const char* state_class) {
  JsonDocument doc;
  doc["name"] = name;
  doc["unique_id"] = uid;
  doc["state_topic"] = T("diag");
  doc["value_template"] = tmpl;
  doc["entity_category"] = "diagnostic";
  if (unit) doc["unit_of_measurement"] = unit;
  if (dev_class) doc["device_class"] = dev_class;
  if (state_class) doc["state_class"] = state_class;
  sendConfig("sensor", object, doc, entity_suffix);
}

void discovery() {
  // The first eight keep their v1.x discovery topics and unique_ids, so
  // Home Assistant updates the existing entities in place.
  discoverNumber("volume", "Volume", HA_UNIQUE_PREFIX "_Volume", "volume", "mdi:volume-high");
  discoverNumber("volume_bass", "Volume Bass", HA_UNIQUE_PREFIX "_Volume_Bass", "bass", "mdi:speaker");
  discoverNumber("volume_center", "Volume Center", HA_UNIQUE_PREFIX "_Volume_Center", "center", "mdi:speaker");
  discoverNumber("volume_rear", "Volume Rear", HA_UNIQUE_PREFIX "_Volume_Rear", "rear", "mdi:speaker");
  {
    JsonDocument doc;
    doc["name"] = "Console connected";
    doc["unique_id"] = HA_UNIQUE_PREFIX "_Power";
    doc["state_topic"] = T("console/state");
    doc["device_class"] = "connectivity";
    doc["expire_after"] = 60;
    sendConfig("binary_sensor", "power", doc);
  }
  {
    JsonDocument doc;
    doc["name"] = "Power";
    doc["unique_id"] = HA_UNIQUE_PREFIX "_Power_Switch";
    doc["state_topic"] = T("power/state");
    doc["command_topic"] = T("power/set");
    doc["device_class"] = "switch";
    sendConfig("switch", "power", doc);
  }
  {
    JsonDocument doc;
    doc["name"] = "Input";
    doc["unique_id"] = HA_UNIQUE_PREFIX "_Input";
    doc["state_topic"] = T("input/state");
    doc["command_topic"] = T("input/set");
    doc["icon"] = "mdi:import";
    JsonArray o = doc["options"].to<JsonArray>();
    for (auto n : kInputNames) o.add(n);
    sendConfig("select", "input", doc);
  }
  {
    JsonDocument doc;
    doc["name"] = "Effect";
    doc["unique_id"] = HA_UNIQUE_PREFIX "_Effect";
    doc["state_topic"] = T("effect/state");
    doc["command_topic"] = T("effect/set");
    doc["icon"] = "mdi:surround-sound";
    JsonArray o = doc["options"].to<JsonArray>();
    for (auto n : kEffectNames) o.add(n);
    sendConfig("select", "effect", doc);
  }
  // new in 2.0
  {
    JsonDocument doc;
    doc["name"] = "Mute";
    doc["unique_id"] = HA_UNIQUE_PREFIX "_Mute";
    doc["state_topic"] = T("mute/state");
    doc["command_topic"] = T("mute/set");
    doc["icon"] = "mdi:volume-off";
    sendConfig("switch", "mute", doc);
  }
  {
    JsonDocument doc;
    doc["name"] = "Signal";
    doc["unique_id"] = HA_UNIQUE_PREFIX "_Signal";
    doc["state_topic"] = T("signal/state");
    doc["icon"] = "mdi:waveform";
    sendConfig("sensor", "signal", doc);
  }
  discoverDiagSensor("rssi", "wifi_signal", "WiFi signal", HA_UNIQUE_PREFIX "_RSSI", "{{ value_json.rssi }}", "dBm", "signal_strength", "measurement");
  discoverDiagSensor("serial_errors", "serial_errors", "Serial errors", HA_UNIQUE_PREFIX "_Serial_Errors", "{{ value_json.serial_errors }}", nullptr, nullptr, "total_increasing");
  discoverDiagSensor("link_drops", "console_link_drops", "Console link drops", HA_UNIQUE_PREFIX "_Link_Drops", "{{ value_json.link_drops }}", nullptr, nullptr, "total_increasing");
  {
    JsonDocument doc;
    doc["name"] = "Restart";
    doc["unique_id"] = HA_UNIQUE_PREFIX "_Restart";
    doc["command_topic"] = T("restart/set");
    doc["device_class"] = "restart";
    doc["entity_category"] = "config";
    sendConfig("button", "restart", doc);
  }
  {
    JsonDocument doc;
    doc["name"] = "Resync";
    doc["unique_id"] = HA_UNIQUE_PREFIX "_Resync";
    doc["command_topic"] = T("resync/set");
    doc["entity_category"] = "diagnostic";
    doc["icon"] = "mdi:sync";
    sendConfig("button", "resync", doc);
  }
}

void clearLegacyTopics() {
#if MQTT_CLEAR_LEGACY_TOPICS
  static const char* const old[] = {
    // Discovery topics of the original firmware (no node id in the path).
    // They stay retained in the broker and Home Assistant keeps the entities
    // bound to them, ignoring our own discovery for the same unique_id. The
    // entities then listen on topics nothing publishes to any more. Emptying
    // them makes Home Assistant drop those entities; our discovery, sent
    // right after, creates them again under the same entity ids.
    "homeassistant/number/volume/config",            "homeassistant/number/volume/bass/config",
    "homeassistant/number/volume/center/config",     "homeassistant/number/volume/rear/config",
    "homeassistant/binary_sensor/power/config",      "homeassistant/binary_sensor/mute/config",
    "homeassistant/select/input/config",             "homeassistant/select/effect/config",
    // v1.x kept its retained state under the discovery prefix
    "homeassistant/number/z906/volume/state",        "homeassistant/number/z906/volume/bass/state",
    "homeassistant/number/z906/volume/center/state", "homeassistant/number/z906/volume/rear/state",
    "homeassistant/select/z906/input/state",         "homeassistant/select/z906/effect/state",
    "homeassistant/switch/z906/power/state",         "homeassistant/binary_sensor/z906/power/state",
  };
  for (auto t : old) s_mqtt.publish(t, "", true);
#endif
}

// ---------------------------------------------------------------- state

void publishState(bool force) {
  HalSnapshot s;
  hal::snapshot(s);
  uint32_t now = millis();
  const State& st = s.state;

  // console link: on change, and periodically so Home Assistant's expire_after stays satisfied
  int link = st.link_up ? 1 : 0;
  if (force || link != s_pub.link || now - s_last_link_pub >= 20000UL) {
    pub(T("console/state"), link ? "ON" : "OFF");
    s_pub.link = link;
    s_last_link_pub = now;
  }

  if (!force && s.change == s_seen_change) return;
  if (!force && now - s_last_state_pub < 100) return;      // at most ten updates a second

  // While one of our own commands is running the level passes through values
  // nobody asked for (down to zero and back for an input change). Hold those
  // back, but not for long.
  if (st.busy && !s_was_busy) s_busy_since = now;
  s_was_busy = st.busy;
  bool settle = st.busy && now - s_busy_since < 1500;

  if (st.known) {
    for (int ch = 0; ch < CH_COUNT; ch++) {
      if (settle && !force) continue;
      int p = shownPercent(ch, st.level[ch]);
      if (force || p != s_pub.level[ch]) {
        pubInt((String(MQTT_BASE_TOPIC "/") + kChannelTopic[ch] + "/state").c_str(), p);
        s_pub.level[ch] = p;
      }
    }
    if ((force || st.input != s_pub.input) && st.input >= 1 && st.input <= 6) {
      pub(T("input/state"), kInputNames[st.input - 1]);
      s_pub.input = st.input;
    }
    int fx = st.currentEffect();
    if ((force || fx != s_pub.effect) && fx <= FX_NONE) {
      pub(T("effect/state"), kEffectNames[fx]);
      s_pub.effect = fx;
    }
  }
  if ((force || st.power != s_pub.power) && st.power >= 0) {   // unknown after a restart: leave the retained value alone
    pub(T("power/state"), st.power ? "ON" : "OFF");
    s_pub.power = st.power;
  }
  int muted = st.muted ? 1 : 0;
  if (force || muted != s_pub.muted) {
    pub(T("mute/state"), muted ? "ON" : "OFF");
    s_pub.muted = muted;
  }
  if (force || st.decode != s_pub.decode) {
    pub(T("signal/state"), decodeText(st.decode));
    s_pub.decode = st.decode;
  }
  if (!settle || force) s_seen_change = s.change;
  s_last_state_pub = now;
}

void publishDiag() {
  HalSnapshot s;
  hal::snapshot(s, true);
  const Stats& k = s.stats;
  JsonDocument doc;
  doc["version"] = FW_VERSION;
  doc["uptime_s"] = (uint32_t)(esp_timer_get_time() / 1000000ULL);
  doc["rssi"] = WiFi.RSSI();
  doc["ip"] = WiFi.localIP().toString();
  doc["heap"] = ESP.getFreeHeap();
  doc["reset"] = hamqtt::resetReasonText();
  doc["mqtt_reconnects"] = s_reconnects;
  doc["safe_mode"] = s.safe_mode;
  doc["link_up"] = s.state.link_up;
  doc["state_known"] = s.state.known;
  doc["link_drops"] = k.link_downs;
  uint32_t uart = 0;
  for (int l = 0; l < 2; l++) uart += s.uart_parity[l] + s.uart_frame[l] + s.uart_break[l] + s.uart_overflow[l];
  doc["serial_errors"] = uart + k.checksum_errors + k.frame_timeouts + k.frame_length_errors + k.reply_timeouts + k.echo_timeouts;
  JsonObject u = doc["uart"].to<JsonObject>();
  u["console_parity"] = s.uart_parity[0];
  u["console_framing"] = s.uart_frame[0];
  u["console_break"] = s.uart_break[0];
  u["console_overflow"] = s.uart_overflow[0];
  u["amp_parity"] = s.uart_parity[1];
  u["amp_framing"] = s.uart_frame[1];
  u["amp_break"] = s.uart_break[1];
  u["amp_overflow"] = s.uart_overflow[1];
  JsonObject p = doc["protocol"].to<JsonObject>();
  p["checksum_errors"] = k.checksum_errors;
  p["frame_timeouts"] = k.frame_timeouts;
  p["reply_timeouts"] = k.reply_timeouts;
  p["echo_timeouts"] = k.echo_timeouts;
  p["dropped_amp"] = k.dropped_amp;
  p["dropped_console"] = k.dropped_console;
  p["state_corrections"] = k.state_corrections;
  p["cmd_ok"] = k.cmd_ok;
  p["cmd_failed"] = k.cmd_failed;
  p["cmd_rejected"] = k.cmd_rejected;
  JsonObject v = doc["sense_v"].to<JsonObject>();   // min / last / max since the previous report
  static const char* const names[3] = {"amp_boot_pin8", "console_pin9", "comms_pin15"};
  for (int i = 0; i < 3; i++) {
    JsonArray a = v[names[i]].to<JsonArray>();
    a.add(serialized(String(hal::rawToVolts(s.sense[i].min), 2)));
    a.add(serialized(String(hal::rawToVolts(s.sense[i].last), 2)));
    a.add(serialized(String(hal::rawToVolts(s.sense[i].max), 2)));
  }
  JsonObject a = doc["amp"].to<JsonObject>();
  a["digital"] = s.state.amp_digital;
  a["standby"] = s.state.amp_standby;
  a["auto_standby"] = s.state.amp_auto_standby;
  String payload;
  serializeJson(doc, payload);
  pub(T("diag"), payload.c_str(), false);
}

// ---------------------------------------------------------------- commands

bool parsePercent(const char* s, int& out) {
  char* end = nullptr;
  double v = strtod(s, &end);
  if (end == s) return false;
  while (*end == ' ') end++;
  if (*end != '\0' || v < 0 || v > 100) return false;   // "unavailable", "200", "" ... are ignored, not read as 0
  out = (int)(v + 0.5);
  return true;
}

bool parseOnOff(const char* s, bool& out) {
  if (!strcasecmp(s, "ON")) { out = true; return true; }
  if (!strcasecmp(s, "OFF")) { out = false; return true; }
  return false;
}

void onMessage(char* topic, uint8_t* payload, unsigned int length) {
  char msg[48];
  if (length >= sizeof msg) length = sizeof msg - 1;
  memcpy(msg, payload, length);
  msg[length] = '\0';

  // A stale last-will can arrive after we are already connected: the broker
  // publishes it when it gives up on an earlier connection of this device
  // (for example one made under a different client id by older firmware).
  // That would leave every entity "unavailable" while we are running.
  if (strcmp(topic, kAvailability) == 0) {
    if (strcmp(msg, "online") != 0) {
      Serial.println("MQTT: availability was overwritten, restoring");
      pub(kAvailability, "online");
    }
    return;
  }

  const char* prefix = MQTT_BASE_TOPIC "/";
  if (strncmp(topic, prefix, strlen(prefix)) != 0) return;
  String rest = String(topic + strlen(prefix));
  if (!rest.endsWith("/set")) return;
  String what = rest.substring(0, rest.length() - 4);
  bool ok = false;

  for (int ch = 0; ch < CH_COUNT; ch++) {
    if (what == kChannelTopic[ch]) {
      int percent;
      if (parsePercent(msg, percent)) {
        s_cmd_percent[ch] = percent;
        ok = hal::setLevel((Channel)ch, percentToLevel(percent));
      }
      Serial.printf("MQTT: %s -> %s%s\n", what.c_str(), msg, ok ? "" : " (ignored)");
      return;
    }
  }
  if (what == "input") {
    for (uint8_t n = 1; n <= 6; n++) {
      char generic[10], digit[2] = {(char)('0' + n), 0};
      snprintf(generic, sizeof generic, "Input %u", n);
      if (!strcmp(msg, kInputNames[n - 1]) || !strcmp(msg, generic) || !strcmp(msg, digit)) {
        ok = hal::setInput(n);
        break;
      }
    }
  } else if (what == "effect") {
    for (uint8_t i = 0; i < 4; i++) {
      if (!strcmp(msg, kEffectNames[i])) {
        ok = hal::setEffect((Effect)i);
        break;
      }
    }
  } else if (what == "power") {
    bool on;
    if (parseOnOff(msg, on)) ok = hal::setPower(on);
  } else if (what == "mute") {
    bool on;
    if (parseOnOff(msg, on)) ok = hal::setMute(on);
  } else if (what == "resync") {
    ok = hal::requestStatus();
    s_diag_now = true;
  } else if (what == "restart") {
    Serial.println("MQTT: restart requested");
    pub(kAvailability, "offline");
    s_mqtt.disconnect();
    delay(200);
    ESP.restart();
  }
  Serial.printf("MQTT: %s -> %s%s\n", what.c_str(), msg, ok ? "" : " (ignored)");
}

void connect() {
  Serial.printf("MQTT: connecting to %s:%d as %s\n", MQTT_HOST, MQTT_PORT, s_client_id.c_str());
  if (!s_mqtt.connect(s_client_id.c_str(), MQTT_USER, MQTT_PASSWORD, kAvailability, 0, true, "offline")) {
    Serial.printf("MQTT: failed, state %d\n", s_mqtt.state());
    return;
  }
  Serial.println("MQTT: connected");
  s_reconnects++;
  s_mqtt.publish(kAvailability, "online", true);
  if (!s_legacy_cleared) {
    s_legacy_cleared = true;
    clearLegacyTopics();
    // give Home Assistant a moment to remove the old entities before the
    // new ones ask for the same entity ids
    for (uint32_t t0 = millis(); millis() - t0 < 3000;) {
      s_mqtt.loop();
      delay(10);
    }
    s_rediscover_at = millis() + 15000;
    s_rediscover = true;
  }
  discovery();
  s_mqtt.subscribe(T("+/set"));
  s_mqtt.subscribe(kAvailability);
  publishState(true);
  s_diag_now = true;
}

}  // namespace

namespace hamqtt {

const char* resetReasonText() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on";
    case ESP_RST_SW: return "restart";
    case ESP_RST_PANIC: return "crash";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT: return "watchdog";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_EXT: return "reset pin";
    default: return "other";
  }
}

void begin() {
  String mac = WiFi.macAddress();
  mac.replace(":", "");
  s_client_id = String(HA_NODE_ID "-") + mac;
  IPAddress ip;
  if (ip.fromString(MQTT_HOST)) s_mqtt.setServer(ip, MQTT_PORT);
  else s_mqtt.setServer(MQTT_HOST, MQTT_PORT);
  s_mqtt.setCallback(onMessage);
  s_mqtt.setBufferSize(1536);    // discovery and diagnostics payloads
  s_mqtt.setSocketTimeout(3);
  s_mqtt.setKeepAlive(15);
}

void loop() {
  if (!s_mqtt.connected()) {
    if (!s_attempted || millis() - s_last_attempt >= MQTT_RECONNECT_INTERVAL_MS) {
      s_attempted = true;
      s_last_attempt = millis();
      connect();
    }
    return;
  }
  s_mqtt.loop();
  if (s_rediscover && (int32_t)(millis() - s_rediscover_at) >= 0) {
    // once more after a migration, in case Home Assistant was still tidying up
    s_rediscover = false;
    discovery();
    s_pub = Published();           // send every value again through the normal path
    s_seen_change = ~s_seen_change;
  }
  publishState(false);
  if (s_diag_now || millis() - s_last_diag >= DIAG_INTERVAL_MS) {
    s_diag_now = false;
    s_last_diag = millis();
    publishDiag();
  }
}

bool connected() { return s_mqtt.connected(); }
uint32_t reconnects() { return s_reconnects; }

}  // namespace hamqtt
