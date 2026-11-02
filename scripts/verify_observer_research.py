#!/usr/bin/env python3
"""Check selected camera research against a locally supplied SMO 1.0.0 NSO.

This is an offline binary identity and instruction check, not a safety test.
It does not modify or export the game executable. Requires Python lz4.
"""

import argparse
import hashlib
import struct
import sys
from pathlib import Path

EXPECTED_NSO = "e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a"
EXPECTED_TEXT = "ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"

# Selected instruction words supporting the design boundaries. These are not
# comprehensive call-graph or side-effect checks.
CHECKS = {
    "shared scene info before native init": {
        0x8318DC: 0xF9401B08,  # ldr x8, [x24, #0x30]
        0x8318E4: 0xF9005268,  # str x8, [x19, #0xa0]
        0x831914: 0xD63F0100,  # blr x8
    },
    "clipping checks registered view validity": {
        0x842C04: 0x39401009,  # ldrb w9, [x0, #4]
        0x842C08: 0x340001C9,  # cbz w9, ...
    },
    "collision state and shared scratch are mutable": {
        0x8473AC: 0xD63F0100,  # blr x8
        0x8473B0: 0xA9027E7F,  # stp xzr, xzr, [x19, #0x20]
        0x848D10: 0xF800C2DF,  # stur xzr, [x22, #0xc]
        0x848D24: 0xB94012DA,  # ldr w26, [x22, #0x10]
        0x853A24: 0xB900118B,  # str w11, [x12, #0x10]
        0x853A34: 0xF9000909,  # str x9, [x8, #0x10]
    },
    "collision constructor registers through an executor": {
        0x846990: 0x52A00034,  # mov w20, #0x10000
        0x846998: 0x72880014,  # movk w20, #0x4000
        0x8469D4: 0x91400695,  # add x21, x20, #1, lsl #12
        0x8469EC: 0x97FB99CE,  # first large buffer allocation
        0x846A6C: 0x97FB99AE,  # second large buffer allocation
        0x846AEC: 0x97FB998E,  # third large buffer allocation
        0x847074: 0xF94007E1,  # ldr x1, [sp, #8] (executor)
        0x847084: 0x94013260,  # bl registerExecutorUser
        0x893A10: 0x17FFF722,  # b ExecuteDirector::registerUser
        0x8916AC: 0xB9400EA8,  # ldr w8, [x21, #0xc]
        0x8916E8: 0xB9401AA8,  # ldr w8, [x21, #0x18]
    },
    "other collision shapes also use the shared scratch": {
        0x848910: 0xB000AC9B,  # sphere: shared page
        0x84891C: 0x9112637B,  # sphere: shared ring address
        0x84892C: 0xF800C37F,  # sphere: reset ring
        0x848944: 0xAA1B03E3,  # sphere: pass ring
        0x8492A4: 0x9000AC9B,  # player sphere: shared page
        0x8492B0: 0x9112637B,  # player sphere: shared ring address
        0x8492C0: 0xF800C37F,  # player sphere: reset ring
        0x8492D8: 0xAA1B03E3,  # player sphere: pass ring
        0x849694: 0x9000AC94,  # disk: shared page
        0x8496A0: 0x91126294,  # disk: shared ring address
        0x8496B0: 0xF800C29F,  # disk: reset ring
        0x8496D0: 0xAA1403E4,  # disk: pass ring
    },
    "draw and chromakey share local camera arguments": {
        0x4CCEC8: 0x910103E3,  # add x3, sp, #0x40
        0x4CCECC: 0xD10383A4,  # sub x4, x29, #0xe0
        0x4CCED8: 0x2A1F03E1,  # mov w1, wzr
        0x4CCE10: 0x3600075A,  # tbz w26, #0, 0x4ccef8 (skip main draw)
        0x4CCEF8: 0x36000956,  # tbz w22, #0, 0x4cd020 (skip chromakey)
        0x4CCFF8: 0x910103E2,  # add x2, sp, #0x40
        0x4CCFFC: 0xD10383A3,  # sub x3, x29, #0xe0
        0x4CD1AC: 0x940A486D,  # destroy stack projection
        0x4CD1B4: 0x940A3AFE,  # destroy stack camera
        0x879634: 0xF9017003,  # str x3, [x0, #0x2e0]
        0x879638: 0xF9017404,  # str x4, [x0, #0x2e8]
    },
    "occlusion result influences effect state": {
        0x2BFA88: 0x941A35E3,  # bl ModelOcclusionQuery::getZPassCount
        0x2BFB10: 0x3900029F,  # strb wzr, [x20]
        0x2BFBB4: 0x39000288,  # strb w8, [x20]
    },
}


def verify(path):
    import lz4.block

    raw = path.read_bytes()
    if hashlib.sha256(raw).hexdigest() != EXPECTED_NSO or raw[:4] != b"NSO0":
        raise ValueError("NSO identity mismatch; expected the verified 1.0.0 executable")
    flags = struct.unpack_from("<I", raw, 0x0C)[0]
    offset, address, size = struct.unpack_from("<III", raw, 0x10)
    compressed_size = struct.unpack_from("<I", raw, 0x60)[0]
    if not flags & 1 or address != 0 or offset + compressed_size > len(raw):
        raise ValueError("unexpected NSO text segment layout")
    text = lz4.block.decompress(raw[offset:offset + compressed_size], uncompressed_size=size)
    if len(text) != size or hashlib.sha256(text).hexdigest() != EXPECTED_TEXT:
        raise ValueError("text segment identity mismatch")
    # The future callsite guard checks the complete StageScene::drawMain body,
    # not just its entry point. This digest detects changes; it is not a
    # cryptographic authenticity check.
    def fnv64(data):
        digest = 14695981039346656037
        for value in data:
            digest = ((digest ^ value) * 1099511628211) & 0xFFFFFFFFFFFFFFFF
        return digest

    digest = fnv64(text[0x4CCAF8:0x4CCAF8 + 0xA7C])
    if digest != 0x9541537896B1D989:
        raise ValueError("StageScene::drawMain digest mismatch")
    if text[0x9C0060:0x9C0070].hex() != "ec0f1bfcebab006df51700f9e9a3016d" or \
       text[0x75C238:0x75C248].hex() != "ed33bb6deb2b016de923026df44f03a9":
        raise ValueError("native draw helper prefix mismatch")
    print("PASS: complete StageScene::drawMain digest and native helper prefixes")
    private_prefixes = {
        0x830EEC: "f50f1df8f44f01a9fd7b02a9fd830091",
        0x832478: "f44fbea9fd7b01a9fd430091f403012a",
        0x831F60: "002c40f973010014082c40f9010100f9",
        0x831F74: "082c40f9080540f901d922f8c0035fd6",
        0x831860: "ffc301d1fa6702a9f85f03a9f65704a9",
        0x0C7640: "f44fbea9fd7b01a9fd430091a1dd00d0",
        0x97215C: "f50f1df8f44f01a9fd7b02a9fd830091",
    }
    for address, expected in private_prefixes.items():
        if text[address:address + 16].hex() != expected:
            raise ValueError(f"private camera helper mismatch at {address:#x}")
    print("PASS: private camera native function prefixes")
    collision_functions = (
        (0x846950, 0x790, 0xA3C38C53196A370D),
        (0x891158, 0x024, 0x4B93666CBB03DD7D),
        (0x893A04, 0x010, 0x67634D62E6C1989F),
        (0x891698, 0x094, 0x4F9C2A2AA5C136E3),
    )
    for address, size, expected in collision_functions:
        if fnv64(text[address:address + size]) != expected:
            raise ValueError(f"private collision helper mismatch at {address:#x}")
    print("PASS: private collision constructor and executor code digests")
    for label, checks in CHECKS.items():
        for address, expected in checks.items():
            actual = struct.unpack_from("<I", text, address)[0]
            if actual != expected:
                raise ValueError(f"{label}: instruction mismatch at {address:#x}")
        print(f"PASS: {label} ({len(checks)} instructions)")
    print("Static evidence only: runtime isolation and TAS determinism remain unverified.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("nso", type=Path, help="local SMO 1.0.0 main NSO")
    args = parser.parse_args()
    try:
        verify(args.nso)
    except (ImportError, OSError, ValueError, struct.error) as error:
        print(f"Verification failed: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
