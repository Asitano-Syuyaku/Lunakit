#!/usr/bin/env python3
"""Test the independent triangle fixture and the native-result checks."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
stub = r'''
#pragma once
#include <cstdint>
namespace sead { struct Vector3f { float x, y, z; }; }
namespace al {
struct KCPrismHeader { std::uint32_t positionsOffset, normalsOffset; };
struct KCPrismData {
    float length; std::uint16_t posIndex, faceNormalIndex, edgeNormalIndex[3], collisionType;
    std::uint32_t triIndex;
};
}
'''
program = r'''
#include "camera/ObserverSyntheticTriangleProbe.h"
#include <cassert>
#include <limits>
using namespace ObserverSyntheticTriangleProbe;
int calls=0; bool mutate=false, invalidDistance=false;
bool fake(const void*, const al::KCPrismData* p, const al::KCPrismHeader* h,
          const sead::Vector3f& start, const sead::Vector3f& delta, float* distance, std::uint8_t* location) {
    ++calls;
    const auto* base=reinterpret_cast<const unsigned char*>(h);
    const auto* positions=reinterpret_cast<const sead::Vector3f*>(base+h->positionsOffset);
    const auto* normals=reinterpret_cast<const sead::Vector3f*>(base+h->normalsOffset);
    assert(positions[0].y==0 && normals[p->faceNormalIndex].y==1 && p->edgeNormalIndex[2]==3);
    if (mutate) const_cast<al::KCPrismData*>(p)->length=5;
    const float t=-start.y/delta.y, x=start.x+delta.x*t, z=start.z+delta.z*t;
    if (start.y<=0 || delta.y>=0 || t<0 || t>1 || x<0 || z<0 || x+z>1) { *location=0; return false; }
    *distance=invalidDistance ? std::numeric_limits<float>::quiet_NaN() : t; *location=1; return true;
}
int main() {
    assert(run(nullptr)==Status::NativeMismatch);
    assert(run(fake)==Status::Passed && calls==5);
    invalidDistance=true; assert(run(fake)==Status::UnexpectedMiss); invalidDistance=false;
    mutate=true; assert(run(fake)==Status::GeometryChanged);
    std::uint8_t id[16]{}, text[8]{}, rodata[8]{};
    assert(!resolve(id,true,text,sizeof(text),rodata,sizeof(rodata)));
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-triangle-probe-") as directory:
    directory = Path(directory)
    path = directory / "al/Library/Collision"
    path.mkdir(parents=True)
    (path / "KCollisionServer.h").write_text(stub)
    source, executable = directory / "test.cpp", directory / "test"
    source.write_text(program)
    subprocess.run(["clang++", "-std=c++17", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: synthetic triangle hit/miss fixture and guarded results (ASan/UBSan)")
