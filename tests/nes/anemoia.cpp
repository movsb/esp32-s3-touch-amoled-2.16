#include "anemoia/src/core/cpu6502.h"
#include "engine.hpp"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <vector>

int main(int argc, char **argv)
{
	std::vector<uint8_t> rom(16 + 16384 + 8192);
	const uint8_t header[] = {'N', 'E', 'S', 0x1a, 1, 1};
	std::copy(std::begin(header), std::end(header), rom.begin());
	const uint8_t code[] = {0x78, 0xd8, 0xa2, 0xff, 0x9a, 0xa9, 0x37, 0x85, 0x02, 0x4c, 0x09, 0x80};
	std::copy(std::begin(code), std::end(code), rom.begin() + 16);
	for (int i = 0; i < 6; i += 2)
		rom[16 + 16384 - 5 + i] = 0x80;
	{
		Cartridge cart(rom.data(), rom.size());
		assert(cart.isValid());
		Cpu6502 cpu;
		cpu.bus.insertCartridge(&cart);
		cpu.reset();
		cpu.clockFrame();
		assert(cpu.bus.RAM[2] == 0x37);
		cpu.bus.setController(fc::a | fc::left);
		cpu.bus.cpuWrite(0x4016, 1);
		cpu.bus.cpuWrite(0x4016, 0);
		for (unsigned i = 0; i < 8; ++i)
			assert((cpu.bus.cpuRead(0x4016) & 1) == (((fc::a | fc::left) >> i) & 1));
		cpu.apu.cpuWrite(0x4015, 1);
		cpu.apu.cpuWrite(0x4000, 0xbf);
		cpu.apu.cpuWrite(0x4002, 100);
		cpu.apu.cpuWrite(0x4003, 0xf8);
		for (unsigned i = 0; i < 20000; ++i)
			cpu.apu.clock();
		assert(std::any_of(std::begin(Apu2A03::audio_buffer), std::end(Apu2A03::audio_buffer),
						   [](uint16_t v) { return v != 0; }));
	}
	fc::Engine engine;
	std::array<uint16_t, fc::width * fc::height> pixels;
	for (int i = 0; i < 20; ++i) {
		assert(!engine.open({"fixture", rom.data(), rom.size()}));
		engine.frame(0, true);
		engine.render(pixels.data());
		assert(engine.samples().size() == 128);
		engine.reset();
		engine.frame(0, false);
		engine.close();
	}
	assert(engine.open({"short", rom.data(), 8}));
	assert(engine.open({"truncated", rom.data(), 20}));
	rom[6] = 0x10;
	assert(engine.open({"mapper1", rom.data(), rom.size()}));
	if (argc > 1) {
		std::ifstream input(argv[1], std::ios::binary);
		rom.assign(std::istreambuf_iterator<char>(input), {});
		assert(!engine.open({"local", rom.data(), rom.size()}));
		bool audible = false;
		for (int i = 0; i < 600; ++i) {
			engine.frame(i >= 180 && i < 184 ? fc::start : 0, true);
			for (int block = 0; block < 6; ++block) {
				const auto pcm = engine.samples();
				audible |= std::any_of(pcm.begin(), pcm.end(), [](int16_t v) { return v != 0; });
			}
		}
		engine.render(pixels.data());
		assert(std::adjacent_find(pixels.begin(), pixels.end(), std::not_equal_to<uint16_t>()) !=
			   pixels.end());
		assert(audible);
		std::puts("Local ROM: 600 frames, Start, nonuniform video and nonzero APU passed");
	}
	std::puts("Anemoia: CPU/RAM, controller, pulse APU, load/unload, reset and video passed");
}
