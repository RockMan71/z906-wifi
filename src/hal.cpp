#include "hal.h"

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>

#include "settings.h"

using namespace z906;

namespace {

HardwareSerial g_con(1);
HardwareSerial g_amp(2);

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;

// ---- traffic log (ring buffer) ----
TraceEntry* g_trace = nullptr;
size_t g_trace_head = 0, g_trace_count = 0;
uint32_t g_trace_total = 0;

void tracePush(uint8_t kind, uint8_t value) {
  if (!g_trace) return;
  uint32_t ms = millis();
  portENTER_CRITICAL(&g_mux);
  size_t pos = (g_trace_head + g_trace_count) % TRACE_ENTRIES;
  g_trace[pos] = {ms, kind, value};
  if (g_trace_count < TRACE_ENTRIES) g_trace_count++;
  else g_trace_head = (g_trace_head + 1) % TRACE_ENTRIES;
  g_trace_total++;
  portEXIT_CRITICAL(&g_mux);
}

struct Esp32Io : Io {
  uint32_t millis() override { return ::millis(); }
  int ampAvailable() override { return g_amp.available(); }
  int ampRead() override { return g_amp.read(); }
  void ampWrite(const uint8_t* p, size_t n) override { g_amp.write(p, n); }
  int consoleAvailable() override { return g_con.available(); }
  int consoleRead() override { return g_con.read(); }
  void consoleWrite(const uint8_t* p, size_t n) override { g_con.write(p, n); }
  void trace(uint8_t kind, uint8_t value) override { tracePush(kind, value); }
};

Esp32Io g_io;
Core* g_core = nullptr;
bool g_safe_mode = false;

// ---- commands from other tasks ----
enum CmdType : uint8_t { C_LEVEL, C_INPUT, C_EFFECT, C_POWER, C_MUTE, C_STATUS };
struct Cmd {
  uint8_t type, a, b;
};
QueueHandle_t g_cmdq = nullptr;

bool post(uint8_t type, uint8_t a = 0, uint8_t b = 0) {
  if (!g_cmdq || g_safe_mode) return false;
  Cmd c = {type, a, b};
  return xQueueSend(g_cmdq, &c, 0) == pdTRUE;
}

// ---- shared snapshot ----
HalSnapshot g_snap;
volatile uint32_t g_change = 0;
volatile uint32_t g_uart_err[2][4];   // [line][parity, frame, break, overflow]
volatile bool g_count_uart_errors = false;

#if UART_ERROR_COUNTERS
void uartError(int line, hardwareSerial_error_t e) {
  // Only while the console is on: with it off or unplugged its transmit line
  // idles low, which the UART reports as an endless stream of breaks.
  if (!g_count_uart_errors) return;
  switch (e) {
    case UART_PARITY_ERROR: g_uart_err[line][0] = g_uart_err[line][0] + 1; break;
    case UART_FRAME_ERROR: g_uart_err[line][1] = g_uart_err[line][1] + 1; break;
    case UART_BREAK_ERROR: g_uart_err[line][2] = g_uart_err[line][2] + 1; break;
    case UART_FIFO_OVF_ERROR:
    case UART_BUFFER_FULL_ERROR: g_uart_err[line][3] = g_uart_err[line][3] + 1; break;
    default: break;
  }
}
#endif

// ---- sense pins ----
const uint8_t kSensePins[3] = {PIN_SENSE_AMP_BOOT, PIN_SENSE_CONSOLE, PIN_SENSE_COMMS};
uint16_t g_hist[3][3];          // last three samples per pin
uint8_t g_hist_pos = 0;
SenseReading g_sense[3];

uint16_t median3(uint16_t a, uint16_t b, uint16_t c) {
  if (a > b) { uint16_t t = a; a = b; b = t; }
  if (b > c) { uint16_t t = b; b = c; c = t; }
  return a > b ? a : b;
}

uint16_t voltsToRaw(float v) {
  return (uint16_t)(v * 4095.0f / 3.3f);
}

// One sample per pin per tick; the decision uses the median of the last
// three, so a single noisy conversion cannot take the link down.
bool sampleLink() {
  uint16_t med[3];
  for (int i = 0; i < 3; i++) {
    uint16_t raw = (uint16_t)analogRead(kSensePins[i]);
    g_hist[i][g_hist_pos] = raw;
    med[i] = median3(g_hist[i][0], g_hist[i][1], g_hist[i][2]);
    g_sense[i].last = raw;
    if (raw < g_sense[i].min) g_sense[i].min = raw;
    if (raw > g_sense[i].max) g_sense[i].max = raw;
  }
  g_hist_pos = (uint8_t)((g_hist_pos + 1) % 3);
  static const uint16_t boot_max = voltsToRaw(SENSE_AMP_BOOT_MAX_V);
  static const uint16_t console_min = voltsToRaw(SENSE_CONSOLE_MIN_V);
  static const uint16_t comms_max = voltsToRaw(SENSE_COMMS_MAX_V);
  if (med[0] > boot_max) return false;       // amp booting or shutting down
  if (med[1] < console_min) return false;    // no console
  if (med[2] > comms_max) return false;      // console off
  return true;
}

void publishSnapshot(bool link_signal, uint32_t tick_us) {
  portENTER_CRITICAL(&g_mux);
  if (g_core) {
    g_snap.state = g_core->state();
    g_snap.stats = g_core->stats();
    g_snap.change = g_core->changeCounter();
  }
  for (int i = 0; i < 3; i++) g_snap.sense[i] = g_sense[i];
  g_snap.link_signal = link_signal;
  g_count_uart_errors = g_core ? g_snap.state.link_up : link_signal;
  if (tick_us > g_snap.max_tick_us) g_snap.max_tick_us = tick_us;
  portEXIT_CRITICAL(&g_mux);
  g_change = g_snap.change;
}

void applyCommands() {
  Cmd c;
  while (xQueueReceive(g_cmdq, &c, 0) == pdTRUE) {
    switch (c.type) {
      case C_LEVEL: g_core->setLevel((Channel)c.a, c.b); break;
      case C_INPUT: g_core->setInput(c.a); break;
      case C_EFFECT: g_core->setEffect((Effect)c.a); break;
      case C_POWER: g_core->setPower(c.a != 0); break;
      case C_MUTE: g_core->setMute(c.a != 0); break;
      case C_STATUS: g_core->requestStatus(); break;
      default: break;
    }
  }
}

// Fallback used after repeated crashes: copy bytes both ways and nothing
// else, so the console keeps working while a fixed firmware is uploaded.
void bridgeOnce() {
  uint8_t buf[64];
  int n = 0;
  while (n < (int)sizeof(buf) && g_con.available() > 0) buf[n++] = (uint8_t)g_con.read();
  if (n) g_amp.write(buf, (size_t)n);
  n = 0;
  while (n < (int)sizeof(buf) && g_amp.available() > 0) buf[n++] = (uint8_t)g_amp.read();
  if (n) g_con.write(buf, (size_t)n);
}

void proxyTask(void*) {
  TickType_t wake = xTaskGetTickCount();
  for (;;) {
    uint32_t t0 = micros();
    bool link = sampleLink();
    if (g_safe_mode) {
      if (link) bridgeOnce();
    } else {
      applyCommands();
      g_core->poll(link);
    }
    publishSnapshot(link, micros() - t0);
    vTaskDelayUntil(&wake, pdMS_TO_TICKS(1));
  }
}

}  // namespace

namespace hal {

float rawToVolts(uint16_t raw) {
  return raw * 3.3f / 4095.0f;
}

void begin(bool safe_mode) {
  g_safe_mode = safe_mode;

  // Hold both transmit lines at their idle level before the UARTs take over,
  // so the amp and console do not see a low pulse (= garbage byte) at start.
  pinMode(PIN_CONSOLE_TX, OUTPUT);
  digitalWrite(PIN_CONSOLE_TX, HIGH);
  pinMode(PIN_AMP_TX, OUTPUT);
  digitalWrite(PIN_AMP_TX, HIGH);

  for (int i = 0; i < 3; i++) {
    uint16_t raw = (uint16_t)analogRead(kSensePins[i]);
    g_hist[i][0] = g_hist[i][1] = g_hist[i][2] = raw;
    g_sense[i] = {raw, raw, raw};
  }

  g_con.setRxBufferSize(1024);
  g_amp.setRxBufferSize(1024);
  g_con.begin(57600, SERIAL_8O1, PIN_CONSOLE_RX, PIN_CONSOLE_TX);
  g_amp.begin(57600, SERIAL_8O1, PIN_AMP_RX, PIN_AMP_TX);
#if UART_ERROR_COUNTERS
  g_con.onReceiveError([](hardwareSerial_error_t e) { uartError(0, e); });
  g_amp.onReceiveError([](hardwareSerial_error_t e) { uartError(1, e); });
#endif

  g_trace = (TraceEntry*)calloc(TRACE_ENTRIES, sizeof(TraceEntry));
  g_cmdq = xQueueCreate(24, sizeof(Cmd));
  g_snap.safe_mode = safe_mode;

  if (!safe_mode) {
    Config cfg;
    cfg.link_down_samples = 2;
    cfg.input_effect_mode = INPUT_EFFECT_MODE_LEGACY ? FX_MODE_LEGACY : FX_MODE_STORED;
    cfg.forward_bad_frames = FORWARD_BAD_FRAMES != 0;
    cfg.swallow_own_replies = SWALLOW_OWN_REPLIES != 0;
    cfg.status_resync_ms = (uint32_t)STATUS_RESYNC_SECONDS * 1000UL;
    g_core = new Core(g_io, cfg);
  }

  // Own task, above loop(): WiFi, MQTT reconnects and firmware uploads can
  // block loop() for seconds without the console noticing.
  xTaskCreatePinnedToCore(proxyTask, "z906", 6144, nullptr, 10, nullptr, 1);
}

bool setLevel(Channel ch, uint8_t level) { return post(C_LEVEL, ch, level); }
bool setInput(uint8_t input) { return post(C_INPUT, input); }
bool setEffect(Effect fx) { return post(C_EFFECT, fx); }
bool setPower(bool on) { return post(C_POWER, on); }
bool setMute(bool on) { return post(C_MUTE, on); }
bool requestStatus() { return post(C_STATUS); }

void snapshot(HalSnapshot& out, bool reset_sense_minmax) {
  portENTER_CRITICAL(&g_mux);
  out = g_snap;
  if (reset_sense_minmax) {
    for (int i = 0; i < 3; i++) g_sense[i].min = g_sense[i].max = g_sense[i].last;
    g_snap.max_tick_us = 0;
  }
  portEXIT_CRITICAL(&g_mux);
  for (int l = 0; l < 2; l++) {
    out.uart_parity[l] = g_uart_err[l][0];
    out.uart_frame[l] = g_uart_err[l][1];
    out.uart_break[l] = g_uart_err[l][2];
    out.uart_overflow[l] = g_uart_err[l][3];
  }
}

uint32_t changeCounter() { return g_change; }

size_t traceCopy(TraceEntry* out, size_t max) {
  if (!g_trace) return 0;
  portENTER_CRITICAL(&g_mux);
  size_t n = g_trace_count < max ? g_trace_count : max;
  size_t start = (g_trace_head + (g_trace_count - n)) % TRACE_ENTRIES;
  for (size_t i = 0; i < n; i++) out[i] = g_trace[(start + i) % TRACE_ENTRIES];
  portEXIT_CRITICAL(&g_mux);
  return n;
}

void traceClear() {
  portENTER_CRITICAL(&g_mux);
  g_trace_head = g_trace_count = 0;
  portEXIT_CRITICAL(&g_mux);
}

uint32_t traceTotal() { return g_trace_total; }

}  // namespace hal
