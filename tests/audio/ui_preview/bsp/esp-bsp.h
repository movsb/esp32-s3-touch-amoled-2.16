#pragma once
#include <cstdint>
constexpr int ESP_OK = 0;
inline int esp_lv_adapter_lock(int32_t) { return ESP_OK; }
inline void esp_lv_adapter_unlock() {}
