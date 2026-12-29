#include "anemoia/src/core/cpu6502.h"
#include "engine.hpp"
#include <algorithm>
#include <new>
#ifdef ESP_PLATFORM
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
static SemaphoreHandle_t apu_mutex;
void anemoia_apu_lock()
{
	xSemaphoreTake(apu_mutex, portMAX_DELAY);
}
void anemoia_apu_unlock()
{
	xSemaphoreGive(apu_mutex);
}
#else
#include <mutex>
static std::mutex apu_mutex;
void anemoia_apu_lock()
{
	apu_mutex.lock();
}
void anemoia_apu_unlock()
{
	apu_mutex.unlock();
}
#endif

namespace fc
{
struct AnemoiaState {
	Cpu6502 cpu;
	::Cartridge cart;
	uint16_t *pixels = nullptr;
	size_t offset = 0;
	bool draw = true;
	int16_t pcm[AUDIO_BUFFER_SIZE]{};
	AnemoiaState(const Cartridge &source) : cart(source.data, source.size)
	{
	}
};
namespace
{
AnemoiaState *drawing;
void scanlines(uint8_t *data, uint32_t size)
{
	if (drawing && drawing->draw && drawing->offset + size <= width * height * 2) {
		std::memcpy(reinterpret_cast<uint8_t *>(drawing->pixels) + drawing->offset, data, size);
		drawing->offset += size;
	}
}
} // namespace

const char *Engine::open(const Cartridge &source)
{
	close();
#ifdef ESP_PLATFORM
	apu_mutex = xSemaphoreCreateMutex();
	if (!apu_mutex)
		return "Not enough memory for APU mutex";
	void *memory = heap_caps_malloc(sizeof(AnemoiaState), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
#else
	void *memory = std::malloc(sizeof(AnemoiaState));
#endif
	if (!memory) {
		close();
		return "Not enough memory for Anemoia";
	}
	anemoia = new (memory) AnemoiaState(source);
	if (!anemoia->cart.isValid()) {
		close();
		return "Anemoia requires a valid Mapper 0 iNES ROM";
	}
#ifdef ESP_PLATFORM
	anemoia->pixels = static_cast<uint16_t *>(
		heap_caps_calloc(width * height, 2, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
#else
	anemoia->pixels = static_cast<uint16_t *>(std::calloc(width * height, 2));
#endif
	if (!anemoia->pixels) {
		close();
		return "Not enough memory for Anemoia video";
	}
	anemoia->cpu.bus.insertCartridge(&anemoia->cart);
	anemoia->cpu.bus.ppu.setDrawCallback(scanlines);
	reset();
	return nullptr;
}

void Engine::close()
{
	if (anemoia) {
		if (drawing == anemoia)
			drawing = nullptr;
		std::free(anemoia->pixels);
		anemoia->~AnemoiaState();
		std::free(anemoia);
		anemoia = nullptr;
	}
#ifdef ESP_PLATFORM
	if (apu_mutex) {
		vSemaphoreDelete(apu_mutex);
		apu_mutex = nullptr;
	}
#endif
}

void Engine::reset()
{
	if (!anemoia)
		return;
	anemoia->cpu.reset();
	anemoia->offset = 0;
	anemoia->cpu.apu.buffer_index = 0;
	std::memset(anemoia->pixels, 0, width * height * 2);
}

void Engine::frame(uint8_t pad, bool draw)
{
	if (!anemoia)
		return;
	drawing = anemoia;
	anemoia->offset = 0;
	anemoia->draw = draw;
	anemoia->cpu.bus.setController(pad);
	anemoia->cpu.clockFrame();
}

void Engine::render(uint16_t *destination) const
{
	if (anemoia)
		std::memcpy(destination, anemoia->pixels, width * height * 2);
}

std::span<const int16_t> Engine::samples() const
{
	if (!anemoia)
		return {};
	// Upstream clocks APU independently; the codec paces these 128-frame blocks.
	anemoia_apu_lock();
	do {
		anemoia->cpu.apu.clock();
	} while (anemoia->cpu.apu.buffer_index == 0);
	do {
		anemoia->cpu.apu.clock();
	} while (anemoia->cpu.apu.buffer_index != 0);
	for (size_t i = 0; i < AUDIO_BUFFER_SIZE; ++i)
		anemoia->pcm[i] = static_cast<int16_t>(Apu2A03::audio_buffer[i * 2]);
	anemoia_apu_unlock();
	return anemoia->pcm;
}

int Engine::refresh_rate() const
{
	return 60;
}
} // namespace fc
