#!/usr/bin/env python3
"""Exercise bounded candidate collection without calling game collision code."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
program = r'''
#include "camera/ObserverCollisionCandidateCollector.h"
#include <cassert>
#include <type_traits>
namespace al { class CollisionParts {}; }
int main() {
    using Collector = ObserverCollisionCandidateCollector<2>;
    using S = Collector::State;
    static_assert(!std::is_copy_constructible_v<Collector>);
    Collector c;
    al::CollisionParts a, b, third;
    assert(c.state() == S::Empty && !c.parts() && !c.count());
    c.invoke(&a); assert(!c.parts() && !c.count());
    assert(c.begin() && !c.begin());
    c.invoke(&a); c.invoke(&b);
    assert(!c.parts() && !c.count());
    assert(c.finish() && c.state() == S::Ready);
    assert(c.count() == 2 && c.parts()[0] == &a && c.parts()[1] == &b);
    assert(!c.begin() && !c.finish());
    c.invalidate(); assert(c.state() == S::Empty && !c.parts());
    assert(c.begin()); c.invoke(&a); c.invoke(&b); c.invoke(&third);
    assert(c.state() == S::Failed && !c.finish() && !c.parts() && !c.count());
    c.invalidate(); assert(c.begin()); c.invoke(nullptr);
    assert(c.state() == S::Failed && !c.finish() && !c.parts());
    c.invalidate(); assert(c.begin() && c.finish());
    assert(c.parts() && c.count() == 0); // empty enumeration, not proof of safe collision
    c.invalidate(); assert(c.begin()); c.invoke(&a); c.invoke(&a);
    assert(c.finish() && c.count() == 2 && c.parts()[0] == c.parts()[1]);
}
'''
stub = r'''
#pragma once
namespace sead { template<class T> class IDelegate1 { public: virtual void invoke(T) = 0; }; }
'''
with tempfile.TemporaryDirectory(prefix="lunakit-collision-candidates-") as directory:
    directory = Path(directory)
    (directory / "prim").mkdir()
    (directory / "prim/seadDelegate.h").write_text(stub)
    source, executable = directory / "test.cpp", directory / "test"
    source.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: bounded synchronous collision candidate collection (ASan/UBSan)")
