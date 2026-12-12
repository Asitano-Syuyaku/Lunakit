#!/usr/bin/env python3
"""Exercise the pre-install gate against a synthetic 1.3.0 text segment."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
program = r'''
#include "camera/ObserverCode.h"
#include <cassert>
#include <cstring>
#include <vector>

int main() {
    using namespace ObserverCode;
    static_assert(v130.cUpdateSubMesh.offset == 0x6acc40);
    static_assert(v130.cUpdateSubMesh.bytes[1] == 0x83);
    static_assert(v130.getInput.offset == 0x5a6980);
    const NativeCode* sites[] = {
        &v130.cInterpoleCtor, &v130.cInterpoleStart, &v130.cInterpoleUpdate,
        &v130.cInterpoleIsActive, &v130.cInterpoleMake, &v130.cLookAtCtor,
        &v130.cKeepPreSelfPose, &v130.cIsAbsorbing, &v130.cTransferParam,
        &v130.cNextInterpoleStep, &v130.cIsNextKeepPose, &v130.cIsSetNextPoseInfo,
        &v130.cGetNextPoseInfo, &v130.cPoserFovy, &v130.cNormalize, &v130.cAtan2,
        &v130.cAsin, &v130.cProjectionMatrix, &v130.cUpdateSubMesh, &v130.appearCode,
        &v130.directorCtor, &v130.holderCtor, &v130.getInput, &v130.create,
        &v130.followInit, &v130.colliderCtor, &v130.viewCtor,
    };
    std::vector<std::uint8_t> text(v130.cAsin.offset + 16);
    for (auto site : sites)
        std::memcpy(text.data() + site->offset, site->bytes, 16);
    assert(matches(v130, text.data(), text.size()));
    assert(!matches(v130, text.data(), text.size() - 1));
    assert(!matches(v100, text.data(), text.size()));
    for (auto site : sites) {
        text[site->offset + 15] ^= 1;
        assert(!matches(v130, text.data(), text.size()));
        text[site->offset + 15] ^= 1;
    }
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'observer-code'
    subprocess.run(['clang++', '-std=c++20', '-I', str(root / 'include'),
                    '-x', 'c++', '-', '-o', str(exe)], input=program, text=True, check=True)
    subprocess.run([exe], check=True)

# Use the same optional local images as test_compat_tables.py.
source = (root / 'include/camera/ObserverCode.h').read_text()
for version in ('100', '130'):
    image = Path.home() / f'Lunakit/build-hakkun/port130/images/main{version}-flat.bin'
    if image.is_file():
        table = source.split(f'Table v{version}{{')[1].split('};')[0]
        rows = re.findall(r'\.(\w+) = \{(0x\w+),\{([^}]+)', table)
        assert len(rows) == 27
        with image.open('rb') as stream:
            for name, address, signature in rows:
                stream.seek(int(address, 16))
                assert stream.read(16) == bytes.fromhex(signature.replace('0x', '').replace(',', '')), (version, name)
