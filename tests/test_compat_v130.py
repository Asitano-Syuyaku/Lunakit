#!/usr/bin/env python3
"""Run the platform-independent v130 helpers with the host compiler."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = r"""
#include "compat/v130/Logic.h"
#include <cassert>
#include <cstring>
using namespace compat::v130::detail;

int main() {
    const char* strings[] = {"", "aaa", "aaab", "aab", "ab", "b", "B", "ba"};
    for (auto text : strings)
        for (auto key : strings)
            assert(contains(text, key) == (std::strstr(text, key) != nullptr));

    assert(angleRate(-90, false) == .5f);
    assert(angleRate(270, false) == .5f);
    assert(angleRate(180, false) == 0);
    assert(angleRate(180, true) == 1);
    assert(angleRate(90, true) == 0);
    assert(angleRate(-225, true) == .5f);
    assert(angleRate(360, true) == 1);
    assert(roundedScore(-8) == 0);
    assert(roundedScore(1.49f) == 1);
    assert(roundedScore(1.5f) == 2);
    assert(roundedScore(99.5f) == 100);
    assert(roundedScore(110) == 100);

    int a, b, count = 0;
    int* entries[2] = {};
    assert(append(entries, count, &a) == &a);
    assert(append(entries, count, &b) == &b);
    assert(count == 2 && entries[0] == &a && entries[1] == &b);
}
"""

if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as tmp:
        exe = Path(tmp) / "test"
        subprocess.run(["c++", "-std=c++17", "-O2", "-I", str(ROOT / "include"),
                        "-x", "c++", "-", "-o", str(exe)],
                       input=SOURCE, text=True, check=True)
        subprocess.run([exe], check=True)
    print("compat v130 OK")
