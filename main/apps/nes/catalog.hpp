#pragma once
#include <cstddef>
#include <cstdint>
#include <span>

namespace fc {
struct Cartridge {
	const char *name;
	const uint8_t *data;
	size_t size;
};
std::span<const Cartridge> cartridges();
}
