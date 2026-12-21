// ESP32 side of the proxy: UARTs, sense pins, the proxy task, and the
// thread-safe hand-over of commands, state and the traffic log between that
// task and the network code running in loop().
#pragma once
#include <Arduino.h>

#include "z906_core.h"

struct SenseReading {
  uint16_t last, min, max;   // raw 12-bit ADC values
};

struct HalSnapshot {
  z906::State state;
  z906::Stats stats;
  uint32_t change = 0;             // increments whenever state changes
  SenseReading sense[3];           // amp boot (pin 8), console present (pin 9), comms active (pin 15)
  bool link_signal = false;
  uint32_t uart_parity[2] = {0, 0};    // [0] console line, [1] amp line
  uint32_t uart_frame[2] = {0, 0};
  uint32_t uart_break[2] = {0, 0};
  uint32_t uart_overflow[2] = {0, 0};
  uint32_t max_tick_us = 0;
  bool safe_mode = false;
};

struct TraceEntry {
  uint32_t ms;
  uint8_t kind;
  uint8_t value;
};

namespace hal {

void begin(bool safe_mode);      // safe mode: plain byte bridge, no protocol logic

// commands (any task)
bool setLevel(z906::Channel ch, uint8_t level);
bool setInput(uint8_t input);
bool setEffect(z906::Effect fx);
bool setPower(bool on);
bool setMute(bool on);
bool requestStatus();

void snapshot(HalSnapshot& out, bool reset_sense_minmax = false);
uint32_t changeCounter();

// copies the newest entries (oldest first) into out, returns how many
size_t traceCopy(TraceEntry* out, size_t max);
void traceClear();
uint32_t traceTotal();

float rawToVolts(uint16_t raw);

}  // namespace hal
