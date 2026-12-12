#!/usr/bin/env python3
"""Check the production L2 table against local, main-relative SMO images."""
from pathlib import Path
import re
import struct
import unittest

ROOT = Path(__file__).resolve().parents[1]
IMAGES = Path.home() / 'Lunakit/build-hakkun/port130/images'
SOURCE = (ROOT / 'src/compat/PatchSites.cpp').read_text()
HEADER = (ROOT / 'include/compat/PatchSites.h').read_text()
TEXT = re.search(r'moonRefreshOriginal\[\] = "(/+)"', HEADER)[1].encode() + b'\0'
ROWS = {}
for kind, fields, line in re.findall(r'\{Kind::(\w+), ([^}]+)\}, // L2:(\d+)', SOURCE):
    ROWS[int(line)] = (kind, [int(field, 0) for field in fields.split(',')])


class CompatTables(unittest.TestCase):
    def test_structure(self):
        self.assertEqual(list(ROWS), list(range(2, 70)))
        self.assertEqual(len(TEXT), 24)
        stages = set()
        for line, (kind, fields) in ROWS.items():
            self.assertEqual(len(fields), 7 if line == 14 else 5)
            self.assertEqual(fields[0] == 0, line in (50, 67, 68, 69))
            self.assertEqual(fields[2] == 0, line == 50)
            if kind == 'StageSize':
                stages.add(fields[2])
                self.assertEqual(fields[3:], [0x52809e00, 0x52809f00])
            if kind == 'Branch':
                self.assertIn(fields[4], (0x14000000, 0x94000000))
        self.assertEqual(stages, {0x4685dc, 0x4b2660, 0x4b3030, 0x4b5504, 0x4b6700})

    def check_image(self, filename, column):
        path = IMAGES / filename
        if not path.is_file():
            self.skipTest(str(path))
        with path.open('rb') as image:
            for line, (kind, fields) in ROWS.items():
                offset, original = fields[column:column + 2]
                if not offset:  # SDK symbol or 1.3.0-only allocation
                    continue
                with self.subTest(line=line, offset=hex(offset)):
                    expected = TEXT if kind == 'Text' else struct.pack('<I', original)
                    if kind == 'Pair':
                        expected += struct.pack('<I', fields[5])
                    image.seek(offset)
                    self.assertEqual(image.read(len(expected)), expected)

    def test_100(self):
        self.check_image('main100-flat.bin', 0)

    def test_130(self):
        self.check_image('main130-reloc.bin', 2)


if __name__ == '__main__':
    unittest.main()
