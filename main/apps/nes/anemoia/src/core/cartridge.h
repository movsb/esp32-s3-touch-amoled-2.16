#pragma once
#include "../flash_mmap.h"
#include "mapper.h"
#include "mirror_mode.h"
#include "platform.hpp"
class Bus;
class Ppu2C02;

// Embedded iNES adapter; emulation and page mapping use upstream Mapper 0.
class Cartridge
{
  public:
	Cartridge(const uint8_t *data, size_t size);
	~Cartridge();
	bool isValid() const
	{
		return valid;
	}
	void ppuScanline()
	{
	}
	void cpuCycle(int)
	{
	}
	void reset();
	void mapPages(Bus *bus);
	void mapPPUPages(Ppu2C02 *ppu);
	void loadPRGBank(uint8_t *bank, uint16_t size, uint32_t offset);
	void loadCHRBank(uint8_t *bank, uint16_t size, uint32_t offset);
	void connectBus(Bus *value)
	{
		bus = value;
	}
	void setMirrorMode(MIRROR value);
	MIRROR getMirrorMode()
	{
		return mirror;
	}
	void IRQ();
	MappedROM mROM;
	Mapper mapper;
	MIRROR hardware_mirror = MIRROR::HORIZONTAL;
	MIRROR mirror = MIRROR::HORIZONTAL;

  private:
	Bus *bus = nullptr;
	bool valid = false;
};
