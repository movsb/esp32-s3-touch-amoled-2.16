#pragma once
#include <cstdint>
#include <cstdlib>
#include <cstring>
#ifdef ESP_PLATFORM
#include "esp_attr.h"
#else
#define IRAM_ATTR
#define DRAM_ATTR
#define DMA_ATTR
#endif

// Serialize upstream APU register writes with the audio worker.
void anemoia_apu_lock();
void anemoia_apu_unlock();
