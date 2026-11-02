#!/usr/bin/env python3
"""Confirm virtual deleting-destructor operands in SMO 1.0.0 (read-only).

Checks individual register provenance across the audited E3/Hakoniwa callsites.
Does NOT claim to enumerate every possible virtual destructor in the game.
"""
from pathlib import Path
import hashlib
import struct
import argparse
import lz4.block

EXPECTED = "e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a"
SITES = [
    ("E3 SoftReset component +0x1A8",0x50C8DC,0xF940D660,0x50C8EC,0xF9400908,0x50C8F0),
    ("E3 SoftReset component +0x1B0",0x50C8F4,0xF940DA60,0x50C904,0xF9400908,0x50C908),
    ("E3 SoftReset component +0x1B8",0x50C90C,0xF940DE60,0x50C91C,0xF9400908,0x50C920),
    ("E3 LoadStage component +0x1B0",0x50CE58,0xF940DA60,0x50CE64,0xF9400908,0x50CE68),
    ("Hakoniwa LoadStage component +0x1D0",0x50F890,0xF940EA60,0x50F898,0xF9400908,0x50F89C),
    ("E3 Sequence directly owned Stage",0x50AFE8,0xF9405A60,0x50AFF4,0xF9400908,0x50AFF8),
    ("E3 async delete worker Stage",0x50BB0C,0xF9405A60,0x50BB18,0xF9400908,0x50BB1C),
    ("Hakoniwa Sequence directly owned Stage",0x50E49C,0xF9405A60,0x50E4A8,0xF9400908,0x50E4AC),
    ("Hakoniwa worker State+0x20 Scene",0x5118D4,0xF9401260,0x5118E0,0xF9400908,0x5118E4),
]

def main(path):
    raw=Path(path).read_bytes()
    if hashlib.sha256(raw).hexdigest() != EXPECTED:
        raise ValueError("Unexpected NSO SHA256")
    offset,va,size=struct.unpack_from("<III",raw,0x10)
    compressed=struct.unpack_from("<I",raw,0x60)[0]
    text=lz4.block.decompress(raw[offset:offset+compressed],uncompressed_size=size)
    def word(address):
        return struct.unpack_from("<I",text,address)[0]
    for name,load,expected_load,vptr,expected_vptr,blr in SITES:
        if (word(load),word(vptr),word(blr)) != (expected_load,expected_vptr,0xD63F0100):
            raise ValueError(f"Native virtual delete operand mismatch: {name}")
        print("PASS",name)
    # This is the critical operand overwrite that disambiguates E3 LoadStage.
    if (word(0x50CE44),word(0x50CE4C),word(0x50CE54),word(0x50CE58)) != (
       0xF9405A60,0xF9401108,0xF9405A68,0xF940DA60):
        raise ValueError("E3 LoadStage provenance changed")
    print("PASS 9 audited virtual-delete operand paths, 5 not targeting Sequence+0xB0 Stage")

if __name__=="__main__":
    cli=argparse.ArgumentParser()
    cli.add_argument("nso",type=Path)
    main(cli.parse_args().nso)
