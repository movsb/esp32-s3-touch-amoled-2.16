#!/usr/bin/env python3
"""Generate an assembly incbin catalog; ROM bytes stay out of generated C++."""
import argparse
import json
from pathlib import Path

SUPPORTED = {0}


def inspect(path):
	data = path.read_bytes()
	if len(data) < 16 or data[:4] != b"NES\x1a":
		raise ValueError(f"{path.name}: invalid iNES header")
	if data[7] & 0x0c == 0x08:
		raise ValueError(f"{path.name}: NES 2.0 is not supported; use iNES 1.0")
	if data[7] & 3:
		raise ValueError(f"{path.name}: VS/PlayChoice ROMs are not supported")
	mapper = (data[6] >> 4) | (data[7] & 0xf0 if not any(data[12:16]) else 0)
	if mapper not in SUPPORTED:
		raise ValueError(f"{path.name}: unsupported mapper {mapper}; supported: {sorted(SUPPORTED)}")
	if not data[4]:
		raise ValueError(f"{path.name}: PRG ROM is empty")
	if data[4] not in (1, 2) or data[5] > 1:
		raise ValueError(f"{path.name}: invalid NROM bank sizes")
	if data[9] & 1:
		raise ValueError(f"{path.name}: only NTSC is supported")
	expected = 16 + (512 if data[6] & 4 else 0) + data[4] * 16384 + data[5] * 8192
	if len(data) < expected:
		raise ValueError(f"{path.name}: truncated ROM ({len(data)} < {expected} bytes)")
	return mapper, len(data)


def write_if_changed(path, value):
	if not path.exists() or path.read_text() != value:
		path.write_text(value)


def generate(directory, output):
	files = sorted((p for p in directory.iterdir() if p.is_file() and p.suffix.lower() == ".nes"), key=lambda p: p.name)
	if len(files) > 1:
		raise ValueError("keep exactly one .nes test ROM in roms/")
	output.mkdir(parents=True, exist_ok=True)
	cpp = ['#include "catalog.hpp"', 'extern "C" {']
	asm = ['.section .rodata.fc_roms,"a"', '.balign 4']
	entries = []
	total = 0
	for i, path in enumerate(files):
		mapper, size = inspect(path)
		total += size
		name = f"fc_rom_{i}"
		cpp.append(f'extern const uint8_t {name}[];')
		asm += [f'.global {name}', '.balign 4', f'{name}:', f'.incbin {json.dumps(str(path.resolve()), ensure_ascii=False)}']
		entries.append(f'\t{{{json.dumps(path.stem, ensure_ascii=False)}, {name}, {size}}},')
		print(f"FC: {path.name} / mapper {mapper} / {size} bytes")
	# Leave room in the existing 8 MiB app partition for code and other assets.
	if total > 5 * 1024 * 1024:
		raise ValueError("embedded NES files exceed the 5 MiB ROM budget")
	cpp += ['}', 'namespace fc {']
	if entries:
		cpp += ['static const Cartridge games[] = {', *entries, '};', 'std::span<const Cartridge> cartridges() { return games; }']
	else:
		cpp += ['std::span<const Cartridge> cartridges() { return {}; }']
	cpp += ['}', '']
	write_if_changed(output / 'nes_catalog.cpp', '\n'.join(cpp))
	write_if_changed(output / 'nes_roms.S', '\n'.join(asm) + '\n')
	print(f"FC: embedding {len(files)} ROM(s), {total} bytes")


if __name__ == '__main__':
	parser = argparse.ArgumentParser(description=__doc__)
	parser.add_argument('directory', type=Path)
	parser.add_argument('output', type=Path)
	args = parser.parse_args()
	try:
		generate(args.directory, args.output)
	except ValueError as error:
		parser.exit(1, f"FC: {error}\n")
