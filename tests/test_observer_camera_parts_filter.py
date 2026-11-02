#!/usr/bin/env python3
"""Exercise the isolated 1.0.0 native camera collision filter behavior."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
program = r'''
#include "camera/ObserverCameraPartsFilter.h"
#include <cassert>
int main() {
    ObserverCameraPartsFilter filter;
    al::CollisionParts parts{};
    assert(filter.isInvalidParts(nullptr));
    assert(!filter.isInvalidParts(&parts));
    parts.mSpecialPurpose = "CameraMoveLimit";
    assert(!filter.isInvalidParts(&parts));
    for (const char* other : {"", "CameraMove", "CameraMoveLimitExtra", "cameramovelimit", "2DOnly"}) {
        parts.mSpecialPurpose = other;
        assert(filter.isInvalidParts(&parts));
    }
    al::CollisionPartsFilterBase& base = filter;
    parts.mSpecialPurpose = "CameraMoveLimit";
    assert(!base.isInvalidParts(&parts));
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-camera-parts-filter-") as directory:
    directory = Path(directory)
    collision = directory / "al/Library/Collision"
    collision.mkdir(parents=True)
    (collision / "CollisionParts.h").write_text('#pragma once\nnamespace al { struct CollisionParts { const char* mSpecialPurpose=nullptr; }; }\n')
    (collision / "KCollisionServer.h").write_text('#pragma once\nnamespace al { class CollisionPartsFilterBase { public: virtual bool isInvalidParts(CollisionParts*)=0; }; }\n')
    source, executable = directory / "test.cpp", directory / "test"
    source.write_text('#include <initializer_list>\n' + program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: camera special-purpose filter decisions (ASan/UBSan)")
