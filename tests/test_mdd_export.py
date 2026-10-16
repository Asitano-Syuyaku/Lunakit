#!/usr/bin/env python3
"""Verify padded and final-frame m-dd commands from the installed TSV-TAS-2 converter."""
import argparse
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument('--converter', type=Path, default=root.parent / 'TSV-TAS-2-GUI/tsv-tas.py')
args = parser.parse_args()
for trailing in (0, 119):
    with tempfile.TemporaryDirectory(prefix='lunakit-mdd-export-') as directory:
        tsv, stas = Path(directory) / 'm-dd.tsv', Path(directory) / 'm-dd.stas'
        tsv.write_text('60\tls(0)\n1\tm-dd\n' + (f'{trailing}\n' if trailing else ''))
        subprocess.run([sys.executable, str(args.converter), '-s', str(tsv), str(stas)], check=True, capture_output=True)
        data = stas.read_bytes()
    assert data[:4] == b'STAS' and struct.unpack_from('<H', data, 4)[0] == 1
    # This field is the last frame index, not the number of frames.
    assert struct.unpack_from('<I', data, 24)[0] == 60 + trailing
    cursor = 40
    for fmt in ['<H', '<I', '<I']:
        width = struct.calcsize(fmt)
        length = struct.unpack_from(fmt, data, cursor)[0]
        cursor = (cursor + width + length + 3) & ~3
    frame = -1
    nonzero = []
    while cursor < len(data):
        assert len(data) - cursor >= 8
        kind = int.from_bytes(data[cursor:cursor + 2], 'little')
        size = int.from_bytes(data[cursor + 2:cursor + 8], 'little')
        cursor += 8
        payload = data[cursor:cursor + size]
        assert len(payload) == size
        cursor += size
        if kind == 0:
            frame = struct.unpack_from('<I', payload)[0]
        elif kind == 2:
            motion = struct.unpack('<BB2x6f', payload)
            if any(motion[2:]):
                nonzero.append((frame, motion))
    assert len(nonzero) == 2
    assert {m[1][1] for m in nonzero} == {0, 1}
    assert all(frame == 60 and m[0] == 0 and m[2:] == (0., 3., 0., 2., 0., 0.) for frame, m in nonzero)
print('PASS: TSV-TAS-2 export: padded and final-frame m-dd both emit L/R at frame 60; header stores last frame index.')
