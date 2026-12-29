#include "catalog.hpp"
#include "runtime.hpp"
#include "engine.hpp"
#include <algorithm>
#include <cassert>

namespace fc {
std::span<const Cartridge> cartridges()
{
	static const Cartridge games[] = {{"Input test", nullptr, 0}};
	return games;
}
}
namespace fc_runtime {
bool loaded = false, active = false;
uint8_t pad = 0;
int volume = 40, frames = 0, stops = 0, resets = 0;
const char *load(size_t index)
{
	loaded = index == 0;
	return loaded ? nullptr : "Invalid iNES file";
}
void resume() { assert(loaded); active = true; }
void pause() { active = false; pad = 0; }
void stop() { if (loaded) ++stops; loaded = active = false; pad = 0; }
void reset() { ++resets; }
void set_pad(uint8_t value) { pad = value; }
void set_volume(int value) { volume = value; }
bool sound_ok() { return true; }
bool copy_frame(uint16_t *destination)
{
	if (!active)
		return false;
	++frames;
	// A deterministic color field for LVGL layout checks, not emulated game content.
	for (int y = 0; y < fc::height; ++y)
		std::fill_n(destination + y * fc::width, fc::width, static_cast<uint16_t>((y / 30 + 1) << 11));
	return true;
}
}
