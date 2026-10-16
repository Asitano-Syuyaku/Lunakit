#!/usr/bin/env python3
"""Check optional keyboard imports, Sail DB, and the deployable NSO. Requires pyelftools/lz4."""
import argparse
import re
import struct
from pathlib import Path

import lz4.block
from elftools.elf.elffile import ELFFile

ROOT = Path(__file__).resolve().parents[1]
NAMES = set(re.findall(r'"(_ZN2nn5swkbd[^"\n]+)"', (ROOT / 'include/helpers/SoftwareKeyboard.h').read_text()))
assert len(NAMES) == 6


def dynamic_symbols(path):
    with path.open('rb') as stream:
        elf = ELFFile(stream)
        return {s.name: s['st_shndx'] for s in elf.get_section_by_name('.dynsym').iter_symbols() if s.name}


def sail_entries(path):
    with path.open('rb') as stream:
        elf = ELFFile(stream)
        symbols = elf.get_section_by_name('.symtab')

        def symbol_bytes(name, size):
            symbol = symbols.get_symbol_by_name(name)[0]
            section = elf.get_section(symbol['st_shndx'])
            start = symbol['st_value'] - section['sh_addr']
            return section.data()[start:start + size]

        count = struct.unpack('<Q', symbol_bytes('_ZN2hk4sail11gNumSymbolsE', 8))[0]
        data = symbol_bytes('_ZN2hk4sail8gSymbolsE', count * 32)
        return dict(struct.unpack_from('<II', data, i * 32) for i in range(count))


def verify_nso(build):
    # Same header layout as sys/tools/nxo.py, without depending on a module search path.
    nso = (build / 'smo-lunakit.nso').read_bytes()
    assert nso[:4] == b'NSO0'
    flags = struct.unpack_from('<I', nso, 0xc)[0]
    with (build / 'smo-lunakit.nss').open('rb') as stream:
        elf = ELFFile(stream)
        loads = [p for p in elf.iter_segments() if p['p_type'] == 'PT_LOAD']
        assert len(loads) == 3
        for index, load in enumerate(loads):
            offset, address, size = struct.unpack_from('<III', nso, 0x10 + index * 0x10)
            compressed_size = struct.unpack_from('<I', nso, 0x60 + index * 4)[0]
            data = nso[offset:offset + compressed_size]
            if flags & (1 << index):
                data = lz4.block.decompress(data, uncompressed_size=size)
            assert address == load['p_vaddr'] and size == load['p_filesz']
            assert data == load.data(), f'ELF/NSO segment {index} differs'
    deployed = build / 'sd/atmosphere/contents/0100000000010000/exefs/subsdk4'
    assert deployed.read_bytes() == nso


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('build', type=Path)
    parser.add_argument('--before', type=Path, help='Optional pre-fix artifact directory')
    args = parser.parse_args()
    current = dynamic_symbols(args.build / 'smo-lunakit.nss')
    fake = dynamic_symbols(args.build / 'fakesymbols.so')
    assert not any('swkbd' in name for name in current), 'Keyboard ELF import/export remains'
    assert not any('swkbd' in name for name in fake), 'Keyboard Sail fake symbol remains'
    assert not (ROOT / 'syms/nn/swkbd.sym').exists(), 'Mandatory keyboard registration remains'
    if args.before:
        previous = dynamic_symbols(args.before / 'smo-lunakit.nss')
        old_imports = {n for n, section in previous.items() if section == 'SHN_UNDEF'}
        new_imports = {n for n, section in current.items() if section == 'SHN_UNDEF'}
        assert old_imports - new_imports == NAMES
        assert not new_imports - old_imports, 'New startup import added'
        old_db = sail_entries(args.before / 'symboldb.o')
        new_db = sail_entries(args.build / 'symboldb.o')
        removed = old_db.keys() - new_db.keys()
        assert len(removed) == 6 and all(old_db[key] == 1 for key in removed)
        assert not new_db.keys() - old_db.keys()
        assert all(old_db[key] == value for key, value in new_db.items())
        print('Only six keyboard imports/Dynamic records removed; no new startup imports.')
    verify_nso(args.build)
    print('PASS: no mandatory keyboard symbols; all three NSO segments match ELF; deployed subsdk4 matches.')


if __name__ == '__main__':
    main()
