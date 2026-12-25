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
        self.assertEqual(list(ROWS), list(range(2, 129)))
        self.assertEqual(len(TEXT), 24)
        stages = set()
        for line, (kind, fields) in ROWS.items():
            self.assertEqual(len(fields), 7 if line == 14 else 5)
            self.assertEqual(fields[0] == 0, line in (50, 67, 68, 69, 96, 110))
            self.assertEqual(fields[2] == 0, line in (50, 82, 83))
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

        signatures = SOURCE.split("constexpr Branch audio[] = {", 1)[1].split("};", 1)[0]
        branches = re.findall(r"\{(\d+), (0x[0-9a-f]+), (0x[0-9a-f]+)\}", signatures)
        self.assertEqual(len(branches), 7)
        with path.open('rb') as image:
            for line, (index, old, new) in enumerate(branches, 117):
                image.seek(ROWS[line][1][column] + int(index) * 4)
                self.assertEqual(image.read(4), struct.pack('<I', int(new if column else old, 16)))

    def check_calls(self, filename, column):
        """Check BL targets and the count of untouched callers."""
        path = IMAGES / filename
        if not path.is_file():
            self.skipTest(str(path))
        words = memoryview(path.read_bytes()[:0x1000000]).cast('I')
        offset = lambda line: ROWS[line][1][column]
        calls = {}
        for i, word in enumerate(words):
            if word >> 26 == 0x25:
                target = i * 4 + ((word & 0x3ffffff ^ 0x2000000) - 0x2000000) * 4
                calls.setdefault(target, set()).add(i * 4)
        for reference, lines, others in (
                (70, range(73, 84), 0), (84, [90], 0), (85, [91], 0), (86, [92], 0),
                (88, [93], 1), (89, [94, 95, 96], 0), (97, [98], 0),
                (99, [107, *range(109, 117)], None), (101, [108], None),
                (124, [126], None), (127, [128], None)):  # 88: KuriboHack also asks; 124: every other tick-seeded Random
            sites = {offset(line) for line in lines} - {0}
            with self.subTest(reference=reference):
                self.assertLessEqual(sites, calls[offset(reference)])
                if others is not None:
                    self.assertEqual(len(calls[offset(reference)] - sites), others)

    def check_leaf_loop(self, path, column, start, this_offset, index_offset):
        if not path.is_file():
            self.skipTest(str(path))
        with path.open('rb') as image:
            target, prologue = ROWS[127][1][column:column + 2]
            call, bl = ROWS[128][1][column:column + 2]
            for offset, word in ((start + this_offset, 0xaa0003f3),  # mov x19, x0
                                 (start + index_offset, 0xaa1f03f4),  # mov x20, xzr
                                 (call - 4, 0xbc356920), (call, bl),
                                 (call + 4, 0x1e292000), (target, prologue)):
                image.seek(offset)
                self.assertEqual(image.read(4), struct.pack('<I', word))
            self.assertEqual(bl, 0x94000000 | ((target - call) // 4))

    def test_leaf_100(self):
        self.check_leaf_loop(ROOT / 'build-hakkun/research/main100-flat.bin', 0, 0x21af68, 0x18, 0x48)

    def test_leaf_130(self):
        self.check_leaf_loop(IMAGES / 'main130-flat.bin', 2, 0x1f3dd0, 0x1c, 0x4c)

    def test_calls_100(self):
        self.check_calls('main100-flat.bin', 0)

    def test_calls_130(self):
        self.check_calls('main130-reloc.bin', 2)

    def test_100(self):
        self.check_image('main100-flat.bin', 0)

    def test_130(self):
        self.check_image('main130-reloc.bin', 2)


if __name__ == '__main__':
    unittest.main()
