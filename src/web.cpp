#include "web.h"

#include <ArduinoJson.h>
#include <HTTPUpdateServer.h>
#include <WebServer.h>
#include <WiFi.h>

#include "ha_mqtt.h"
#include "hal.h"
#include "settings.h"
#include "version.h"

using namespace z906;

namespace {

WebServer s_server(80);
HTTPUpdateServer s_updater;

const char* const kKind[] = {"CON>AMP ", "AMP>CON ", "ESP>AMP ", "AMP>ESP ", "AMP drop", "CON drop", "EVENT   "};
const char* eventText(uint8_t e) {
  switch (e) {
    case EV_LINK_UP: return "console link up";
    case EV_LINK_DOWN: return "console link down";
    case EV_FRAME_OK: return "frame ok";
    case EV_FRAME_BAD_CHECKSUM: return "frame with bad checksum discarded";
    case EV_FRAME_TIMEOUT: return "incomplete frame discarded";
    case EV_FRAME_BAD_LENGTH: return "frame with impossible length discarded";
    case EV_REPLY_TIMEOUT: return "amp did not answer a request";
    case EV_ECHO_TIMEOUT: return "amp did not echo a command";
    case EV_CMD_FAILED: return "command given up";
    case EV_STATE_CORRECTED: return "state corrected from amp status";
    case EV_RESYNC_DONE: return "status read";
    default: return "?";
  }
}

void fillStatus(JsonDocument& doc) {
  HalSnapshot s;
  hal::snapshot(s);
  const State& st = s.state;
  const Stats& k = s.stats;
  doc["version"] = FW_VERSION;
  doc["uptime_s"] = (uint32_t)(esp_timer_get_time() / 1000000ULL);
  doc["reset"] = hamqtt::resetReasonText();
  doc["safe_mode"] = s.safe_mode;
  doc["rssi"] = WiFi.RSSI();
  doc["heap"] = ESP.getFreeHeap();
  doc["mqtt_connected"] = hamqtt::connected();
  doc["mqtt_connects"] = hamqtt::reconnects();

  JsonObject j = doc["state"].to<JsonObject>();
  j["link_up"] = st.link_up;
  j["link_signal"] = s.link_signal;
  j["known"] = st.known;
  j["busy"] = st.busy;
  j["volume"] = st.level[CH_MAIN];
  j["rear"] = st.level[CH_REAR];
  j["center"] = st.level[CH_CENTER];
  j["bass"] = st.level[CH_SUB];
  j["input"] = st.input;
  JsonArray fx = j["effects"].to<JsonArray>();
  for (int i = 0; i < 6; i++) fx.add(st.effect[i]);
  j["power"] = st.power;
  j["muted"] = st.muted;
  j["decode"] = st.decode;
  j["amp_digital"] = st.amp_digital;
  j["amp_standby"] = st.amp_standby;
  j["amp_auto_standby"] = st.amp_auto_standby;

  JsonObject v = doc["sense_v"].to<JsonObject>();
  static const char* const names[3] = {"amp_boot_pin8", "console_pin9", "comms_pin15"};
  for (int i = 0; i < 3; i++) {
    JsonObject o = v[names[i]].to<JsonObject>();
    o["min"] = serialized(String(hal::rawToVolts(s.sense[i].min), 2));
    o["now"] = serialized(String(hal::rawToVolts(s.sense[i].last), 2));
    o["max"] = serialized(String(hal::rawToVolts(s.sense[i].max), 2));
  }
  JsonObject th = doc["thresholds_v"].to<JsonObject>();
  th["amp_boot_max"] = SENSE_AMP_BOOT_MAX_V;
  th["console_min"] = SENSE_CONSOLE_MIN_V;
  th["comms_max"] = SENSE_COMMS_MAX_V;

  JsonObject u = doc["uart"].to<JsonObject>();
  static const char* const line[2] = {"console", "amp"};
  for (int l = 0; l < 2; l++) {
    JsonObject o = u[line[l]].to<JsonObject>();
    o["parity"] = s.uart_parity[l];
    o["framing"] = s.uart_frame[l];
    o["break"] = s.uart_break[l];
    o["overflow"] = s.uart_overflow[l];
  }

  JsonObject p = doc["protocol"].to<JsonObject>();
  p["bytes_console_to_amp"] = k.bytes_con_to_amp;
  p["bytes_amp_to_console"] = k.bytes_amp_to_con;
  p["bytes_injected"] = k.bytes_injected;
  p["frames_ok"] = k.frames_ok;
  p["frames_kept_private"] = k.frames_swallowed;
  p["checksum_errors"] = k.checksum_errors;
  p["frame_timeouts"] = k.frame_timeouts;
  p["frame_length_errors"] = k.frame_length_errors;
  p["status_invalid"] = k.status_invalid;
  p["reply_timeouts"] = k.reply_timeouts;
  p["echo_timeouts"] = k.echo_timeouts;
  p["resyncs_after_error"] = k.quarantines;
  p["dropped_amp_bytes"] = k.dropped_amp;
  p["dropped_console_bytes"] = k.dropped_console;
  p["link_ups"] = k.link_ups;
  p["link_downs"] = k.link_downs;
  p["status_requests"] = k.status_requests;
  p["state_corrections"] = k.state_corrections;
  p["cmd_ok"] = k.cmd_ok;
  p["cmd_failed"] = k.cmd_failed;
  p["cmd_rejected"] = k.cmd_rejected;
  p["console_frames"] = k.console_frames;
  p["hold_max"] = k.hold_max;
  p["hold_overflows"] = k.hold_overflows;
  p["max_tick_us"] = s.max_tick_us;
  p["trace_total"] = hal::traceTotal();
}

void handleStatusJson() {
  JsonDocument doc;
  fillStatus(doc);
  String out;
  serializeJsonPretty(doc, out);
  s_server.send(200, "application/json", out);
}

void handleRoot() {
  static const char page[] PROGMEM = R"HTML(<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1"><title>Z906</title>
<style>body{font:15px system-ui,sans-serif;margin:1.5em;max-width:46em}h1{font-size:1.3em}
pre{background:#f4f4f4;padding:1em;overflow:auto;border-radius:6px}a{margin-right:1em}
@media(prefers-color-scheme:dark){body{background:#111;color:#ddd}pre{background:#1d1d1d}a{color:#8bf}}</style></head>
<body><h1>Z906 WiFi mod</h1><p><a href="/log">Traffic log</a><a href="/api/status">Status (JSON)</a><a href="/update">Firmware update</a></p>
<pre id="s">loading…</pre>
<script>async function r(){try{const j=await (await fetch('/api/status')).json();document.getElementById('s').textContent=JSON.stringify(j,null,1)}catch(e){}}
r();setInterval(r,2000)</script></body></html>)HTML";
  s_server.send_P(200, "text/html", page);
}

void handleLog() {
  if (s_server.hasArg("clear")) {
    hal::traceClear();
    s_server.send(200, "text/plain", "cleared\n");
    return;
  }
  size_t max = TRACE_ENTRIES;
  if (s_server.hasArg("n")) {
    long n = s_server.arg("n").toInt();
    if (n > 0 && (size_t)n < max) max = (size_t)n;
  }
  TraceEntry* e = (TraceEntry*)malloc(max * sizeof(TraceEntry));
  if (!e) {
    s_server.send(500, "text/plain", "out of memory\n");
    return;
  }
  size_t n = hal::traceCopy(e, max);
  s_server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  s_server.send(200, "text/plain", "");
  String out;
  out.reserve(1500);
  char b[64];
  snprintf(b, sizeof b, "Z906 traffic log, %u entries, now = %lu ms\n", (unsigned)n, (unsigned long)millis());
  out += b;
  out += "CON>AMP console to amp | AMP>CON amp to console | ESP>AMP sent by this firmware | AMP>ESP reply kept from the console\n\n";
  size_t i = 0;
  while (i < n) {
    snprintf(b, sizeof b, "%10lu  %s ", (unsigned long)e[i].ms, e[i].kind <= TR_EVENT ? kKind[e[i].kind] : "?       ");
    out += b;
    if (e[i].kind == TR_EVENT) {
      out += eventText(e[i].value);
      i++;
    } else {
      // bytes going the same way within 20 ms share a line
      size_t j = i;
      int col = 0;
      while (j < n && e[j].kind == e[i].kind && e[j].ms - e[i].ms <= 20 && col < 32) {
        snprintf(b, sizeof b, " %02X", e[j].value);
        out += b;
        j++;
        col++;
      }
      i = j;
    }
    out += '\n';
    if (out.length() > 1200) {
      s_server.sendContent(out);
      out = "";
    }
  }
  if (out.length()) s_server.sendContent(out);
  s_server.sendContent("");
  free(e);
}

}  // namespace

namespace web {

void begin(bool with_firmware_upload) {
  s_server.on("/", handleRoot);
  s_server.on("/api/status", handleStatusJson);
  s_server.on("/log", handleLog);
  // firmware upload: http://<device-ip>/update, user "admin", password OTA_PASSWORD
  if (with_firmware_upload) s_updater.setup(&s_server, "/update", "admin", OTA_PASSWORD);
  s_server.begin();
}

void loop() {
  s_server.handleClient();
}

}  // namespace web
