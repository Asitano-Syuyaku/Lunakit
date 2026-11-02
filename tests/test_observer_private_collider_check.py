#!/usr/bin/env python3
"""Check the version-specific read-only collider inspection, including rejection paths."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
program = r'''
#include "camera/ObserverPrivateColliderCheck.h"
#include <cassert>
#include <cstring>
#include <cstdint>

struct Regions { unsigned char* poser; unsigned char* collider; bool poserReadable=true; bool colliderReadable=true; };
bool readable(void* context, const void* p, std::size_t size) {
    auto& r = *static_cast<Regions*>(context);
    return (r.poserReadable && p == r.poser && size == 0x198) ||
           (r.colliderReadable && p == r.collider && size == 0x20);
}
int main() {
    alignas(void*) unsigned char poser[0x198]{};
    alignas(void*) unsigned char collider[0x20]{};
    int director, other;
    Regions regions{poser, collider};
    constexpr std::uintptr_t base = 0x10000000;
    std::uintptr_t vptr = base + 0x1c7cf80;
    const void* colliderPtr = collider;
    const void* directorPtr = &director;
    std::memcpy(poser, &vptr, sizeof(vptr));
    std::memcpy(poser + 0x190, &colliderPtr, sizeof(colliderPtr));
    std::memcpy(collider + 0x18, &directorPtr, sizeof(directorPtr));
    using S = ObserverPrivateColliderStatus;
    auto check = [&] { return checkObserverPrivateCollider(poser, &director, base, readable, &regions); };
    assert(check() == S::Matched);
    assert(checkObserverPrivateCollider(nullptr, &director, base, readable, &regions) == S::MissingData);
    assert(checkObserverPrivateCollider(poser, &director, UINTPTR_MAX, readable, &regions) == S::AddressOverflow);
    assert(checkObserverPrivateCollider(reinterpret_cast<void*>(UINTPTR_MAX - 1), &director, base, readable, &regions) == S::AddressOverflow);
    regions.poserReadable = false; assert(check() == S::PoserOutsideHeap); regions.poserReadable = true;
    vptr++; std::memcpy(poser, &vptr, sizeof(vptr)); assert(check() == S::UnexpectedPoserType);
    vptr--; std::memcpy(poser, &vptr, sizeof(vptr));
    regions.colliderReadable = false; assert(check() == S::ColliderOutsideHeap); regions.colliderReadable = true;
    colliderPtr = nullptr; std::memcpy(poser + 0x190, &colliderPtr, sizeof(colliderPtr)); assert(check() == S::ColliderOutsideHeap);
    colliderPtr = reinterpret_cast<void*>(UINTPTR_MAX - 1); std::memcpy(poser + 0x190, &colliderPtr, sizeof(colliderPtr)); assert(check() == S::ColliderOutsideHeap);
    colliderPtr = collider; std::memcpy(poser + 0x190, &colliderPtr, sizeof(colliderPtr));
    directorPtr = &other; std::memcpy(collider + 0x18, &directorPtr, sizeof(directorPtr)); assert(check() == S::DirectorMismatch);
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-observer-collider-check-") as directory:
    source, executable = Path(directory) / "test.cpp", Path(directory) / "test"
    source.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined",
                    "-I", str(root / "include"), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: private collider identity and bounded rejection paths (ASan/UBSan)")
