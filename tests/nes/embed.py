import importlib.util
from pathlib import Path
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
spec = importlib.util.spec_from_file_location('embed', ROOT / 'tools/embed_nes.py')
embed = importlib.util.module_from_spec(spec)
spec.loader.exec_module(embed)


class Embedding(unittest.TestCase):
	def test_catalog_and_validation(self):
		with tempfile.TemporaryDirectory() as temporary:
			root = Path(temporary)
			roms = root / 'roms'
			output = root / 'generated'
			roms.mkdir()
			embed.generate(roms, output)
			self.assertIn('return {};', (output / 'nes_catalog.cpp').read_text())
			data = bytearray(16 + 16384)
			data[:5] = b'NES\x1a\x01'
			path = roms / 'Test "quote" 中文.NES'
			path.write_bytes(data)
			embed.generate(roms, output)
			catalog = (output / 'nes_catalog.cpp').read_text()
			self.assertIn('fc_rom_0', catalog)
			self.assertIn('\\"quote\\"', catalog)
			self.assertIn('中文', catalog)
			self.assertIn('.incbin', (output / 'nes_roms.S').read_text())
			mtime = (output / 'nes_catalog.cpp').stat().st_mtime_ns
			embed.generate(roms, output)
			self.assertEqual(mtime, (output / 'nes_catalog.cpp').stat().st_mtime_ns)
			for change, message in (({7: 8}, 'NES 2.0'), ({6: 0x50}, 'mapper 5'), ({7: 1}, 'VS/PlayChoice'), ({4: 0}, 'empty'), ({9: 1}, 'NTSC'), ({5: 2}, 'bank sizes')):
				bad = bytearray(data)
				for index, value in change.items():
					bad[index] = value
				path.write_bytes(bad)
				with self.assertRaisesRegex(ValueError, message):
					embed.generate(roms, output)
			path.write_bytes(data)
			second = roms / 'second.nes'
			second.write_bytes(data)
			with self.assertRaisesRegex(ValueError, 'exactly one'):
				embed.generate(roms, output)
			second.unlink()
			path.write_bytes(data[:20])
			with self.assertRaisesRegex(ValueError, 'truncated'):
				embed.generate(roms, output)
			path.unlink()
			embed.generate(roms, output)
			self.assertIn('return {};', (output / 'nes_catalog.cpp').read_text())


if __name__ == '__main__':
	unittest.main()
