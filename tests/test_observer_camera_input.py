#!/usr/bin/env python3
"""Test isolated observer input and button edges through the real header."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]

stub = r'''
#pragma once
namespace sead {
struct Vector2f {float x=0, y=0;};
struct Vector3f {float x=0, y=0, z=0; void set(const Vector3f& v){*this=v;}
 static const Vector3f ex, ey, ez;};
}
'''

program = r'''
#include "camera/ObserverCameraInput.h"
#include <cassert>
int main() {
    ObserverCameraInput observer;
    al::ICameraInput& gameInterface = observer;
    ObserverCameraInput::Sample sample;
    sample.rightStick = {.25f, -.5f};
    sample.resetLeft = true;
    sample.zoomIn = true;
    observer.setSample(sample);
    sample.resetLeft = false;
    observer.setSample(sample); // a press and release between camera updates
    assert(!gameInterface.isTriggerReset());
    observer.beginStep();
    assert(gameInterface.isTriggerReset() && gameInterface.isTriggerReset());
    assert(gameInterface.isHoldZoom() && gameInterface.isHoldSnapShotZoomIn());
    assert(!gameInterface.isHoldSnapShotZoomOut());
    sead::Vector2f stick;
    gameInterface.calcInputStick(&stick);
    assert(stick.x == .25f && stick.y == -.5f);
    sead::Vector3f gx,gy,gz;
    gameInterface.calcGyroPose(&gx,&gy,&gz);
    assert(gx.x==1 && gx.y==0 && gx.z==0);
    assert(gy.x==0 && gy.y==1 && gy.z==0);
    assert(gz.x==0 && gz.y==0 && gz.z==1);
    gameInterface.calcGyroPose(nullptr,&gy,nullptr);
    observer.beginStep();
    assert(!gameInterface.isTriggerReset()); // no repeated edge in a later step
    sample.resetLeft = true;
    observer.setSample(sample);
    observer.beginStep();
    assert(gameInterface.isTriggerReset());
    sample.resetRight = true; // pressing R while L stays held is a new press
    observer.setSample(sample);
    observer.beginStep();
    assert(gameInterface.isTriggerReset());
    observer.beginStep();
    assert(!gameInterface.isTriggerReset());
    sample.resetLeft = false;
    sample.resetRight = false;
    sample.zoomIn = false;
    sample.zoomOut = true;
    observer.setSample(sample);
    assert(gameInterface.isHoldZoom() && gameInterface.isHoldSnapShotZoomOut());
    observer.clear();
    gameInterface.calcInputStick(&stick);
    assert(stick.x == 0 && stick.y == 0 && !gameInterface.isHoldZoom());
    observer.beginStep();
    assert(!gameInterface.isTriggerReset());
    sample.resetLeft = true;
    observer.setSample(sample);
    observer.clear(); // disconnect cancels any queued event
    observer.beginStep();
    assert(!gameInterface.isTriggerReset());
}
'''

with tempfile.TemporaryDirectory(prefix="lunakit-observer-input-") as directory:
    directory = Path(directory)
    (directory / "math").mkdir()
    (directory / "math" / "seadVector.h").write_text(stub)
    test = directory / "test.cpp"
    executable = directory / "test"
    test.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-O2", "-g", "-fsanitize=address,undefined", "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                    "-I", str(directory), "-I", str(root / "include"),
                    "-I", str(root / "lib" / "OdysseyHeaders"), str(test), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: isolated input snapshot, button edges, repeated steps and disconnect (ASan/UBSan)")
