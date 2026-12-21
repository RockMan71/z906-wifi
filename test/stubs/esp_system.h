#pragma once
#include <cstdint>
enum esp_reset_reason_t { ESP_RST_POWERON, ESP_RST_SW, ESP_RST_PANIC, ESP_RST_INT_WDT, ESP_RST_TASK_WDT, ESP_RST_WDT, ESP_RST_BROWNOUT, ESP_RST_DEEPSLEEP, ESP_RST_EXT };
inline esp_reset_reason_t esp_reset_reason() { return ESP_RST_POWERON; }
extern uint32_t g_millis;
inline int64_t esp_timer_get_time() { return (int64_t)g_millis * 1000; }
