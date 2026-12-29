#pragma once
#include "catalog.hpp"
#include <cstdint>
#include <span>

namespace fc {
struct AnemoiaState;
inline constexpr int width = 256, height = 240, sample_rate = 44100;
enum Pad : uint8_t { a = 1, b = 2, select = 4, start = 8, up = 16, down = 32, left = 64, right = 128 };

// Anemoia uses separate CPU/PPU and audio workers, as in its upstream platform.
class Engine {
public:
	~Engine() { close(); }
	const char *open(const Cartridge &cart);
	void close();
	void reset();
	void frame(uint8_t pad, bool draw);
	void render(uint16_t *rgb565) const;
	std::span<const int16_t> samples() const;
	int refresh_rate() const;
private:
	AnemoiaState *anemoia = nullptr;
};
}
