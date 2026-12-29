#include "cartridge.h"
#include "bus.h"
#include "mappers/mapper000.h"
#include <algorithm>

Cartridge::Cartridge(const uint8_t *data, size_t size)
{
	if (!data || size < 16 || std::memcmp(data, "NES\x1a", 4) ||
		(data[6] >> 4 | (data[7] & 0xf0)) != 0 || (data[7] & 0x0c) == 8 || data[4] < 1 ||
		data[4] > 2 || data[5] > 1 || (data[6] & 8))
		return;
	const size_t offset = 16 + ((data[6] & 4) ? 512 : 0);
	mROM.prg_size = data[4] * 16384u;
	mROM.chr_size = data[5] * 8192u;
	if (size < offset + mROM.prg_size + mROM.chr_size)
		return;
	mROM.prg_base = data + offset;
	mROM.chr_base = data + offset + mROM.prg_size;
	hardware_mirror = mirror = (data[6] & 1) ? MIRROR::VERTICAL : MIRROR::HORIZONTAL;
	mapper = createMapper000(data[4], data[5], ROMBackend::FLASH, this);
	auto *state = static_cast<Mapper000_state *>(mapper.state);
	valid = state && (data[5] || state->CHR_ROM);
	if (valid && !data[5])
		std::memset(state->CHR_ROM, 0, 8192);
}

Cartridge::~Cartridge()
{
	auto *state = static_cast<Mapper000_state *>(mapper.state);
	if (state) {
		std::free(state->PRG_ROM);
		std::free(state->CHR_ROM);
		delete state;
	}
}

void Cartridge::reset()
{
	mapper000_reset(&mapper);
}
void Cartridge::mapPages(Bus *value)
{
	mapper000_mapPages(&mapper, value);
}
void Cartridge::mapPPUPages(Ppu2C02 *ppu)
{
	mapper000_mapPPUPages(&mapper, ppu);
}
void Cartridge::setMirrorMode(MIRROR value)
{
	mirror = value;
	if (bus)
		bus->setPPUMirrorMode(value);
}
void Cartridge::IRQ()
{
	if (bus)
		bus->IRQ();
}
void Cartridge::loadPRGBank(uint8_t *bank, uint16_t size, uint32_t offset)
{
	std::memset(bank, 0, size);
	if (offset < mROM.prg_size)
		std::memcpy(bank, mROM.prg_base + offset, std::min<uint32_t>(size, mROM.prg_size - offset));
}
void Cartridge::loadCHRBank(uint8_t *bank, uint16_t size, uint32_t offset)
{
	std::memset(bank, 0, size);
	if (offset < mROM.chr_size)
		std::memcpy(bank, mROM.chr_base + offset, std::min<uint32_t>(size, mROM.chr_size - offset));
}
