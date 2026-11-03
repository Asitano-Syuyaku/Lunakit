#!/usr/bin/env python3
"""Exercise synthetic KCL layout, native-query expectations and scratch cleanup."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
stub = r'''
#pragma once
#include <cstdint>
namespace sead { struct Vector3f { float x,y,z; }; struct Vector3u { std::uint32_t x,y,z; }; }
namespace al {
struct KCPrismHeader {
    std::uint32_t positionsOffset,normalsOffset,trianglesOffset,octreeOffset;
    float thickness; sead::Vector3f octreeOrigin; sead::Vector3u widthMask,widthShift; float hitboxRadiusCap;
};
struct KCPrismData { float length; std::uint16_t posIndex,faceNormalIndex,edgeNormalIndex[3],collisionType; std::uint32_t triIndex; };
}
'''
program = r'''
#include "camera/ObserverSyntheticKclProbe.h"
#include <cassert>
#include <cstring>
using namespace ObserverSyntheticKclProbe;
int calls=0; bool corrupt=false;
const al::KCPrismData* fake(const void* server, const sead::Vector3f& start, const sead::Vector3f& delta,
                            ObserverArrowScratch::Ring* ring, std::uint32_t* count, std::uint32_t limit) {
    ++calls; assert(limit==1 && ring && ring->count==0 && ring->capacity==512);
    const auto* raw=static_cast<const unsigned char*>(server);
    std::uint32_t n=0; std::memcpy(&n,raw,4); assert(n==1);
    al::KCPrismHeader** models=nullptr; std::memcpy(&models,raw+8,sizeof(models));
    const auto* header=models[0]; const auto* base=reinterpret_cast<const unsigned char*>(header);
    const auto* prism=reinterpret_cast<const al::KCPrismData*>(base+header->trianglesOffset);
    const auto* tree=base+header->octreeOffset;
    std::uint32_t leaf=0; std::memcpy(&leaf,tree,4); assert(leaf==0x80000004);
    std::uint16_t index=99,end=0; std::memcpy(&index,tree+6,2); std::memcpy(&end,tree+8,2);
    assert(index==0 && end==0xffff && prism->length>0.7f && header->widthShift.x==16);
    if (delta.y==0) return nullptr; // native zero-delta path leaves count untouched
    if (start.x>1) { *count=0; return nullptr; }
    ring->count=1; ring->entries[0].header=reinterpret_cast<std::uintptr_t>(header);
    ring->entries[0].prism=reinterpret_cast<std::uintptr_t>(prism);
    const float fraction=corrupt ? 0.7f : 0.5f;
    std::memcpy(&ring->entries[0].distanceBits,&fraction,4); ring->entries[0].locationBits=1;
    *count=1; return prism;
}
int main() {
    int owner=0, other=0; ObserverArrowScratch scratch(&owner);
    assert(run(nullptr,scratch,&owner)==Status::NativeMismatch);
    assert(run(fake,scratch,&other)==Status::GuardRejected);
    assert(run(fake,scratch,&owner)==Status::Passed && calls==3);
    corrupt=true; assert(run(fake,scratch,&owner)==Status::HitMismatch);
    ObserverArrowScratch::Access a(scratch,&owner); ObserverArrowScratch::Access::Part p(a,&owner,0,512);
    assert(p && !p.ring()->entries[0].header && !p.ring()->entries[0].prism);
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-kcl-probe-") as directory:
    directory = Path(directory)
    path = directory / "al/Library/Collision"
    path.mkdir(parents=True)
    (path / "KCollisionServer.h").write_text(stub)
    source, executable = directory / "test.cpp", directory / "test"
    source.write_text(program)
    subprocess.run(["clang++", "-std=c++17", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: synthetic KCL layout, private ring hit/miss and cleanup (ASan/UBSan)")
