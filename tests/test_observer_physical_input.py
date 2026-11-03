#!/usr/bin/env python3
"""Verify observer sampling drops stale input when a controller disappears."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
vector_stub = r'''
#pragma once
namespace sead {
struct Vector2f {float x=0,y=0;};
struct Vector3f {float x=0,y=0,z=0;void set(const Vector3f& v){*this=v;}
 static const Vector3f ex,ey,ez;};
}
'''
input_stub = r'''
#pragma once
#include "math/seadVector.h"
struct InputHelper {
 inline static bool connected=false,l=false,r=false,stickR=false,zl=false,zr=false;
 inline static sead::Vector2f stick{};
 static bool hasCurrentControllerState(){return connected;}
 static sead::Vector2f getRightStick(){return stick;}
 static bool isHoldL(){return l;} static bool isHoldR(){return r;}
 static bool isHoldStickR(){return stickR;}
 static bool isHoldZL(){return zl;} static bool isHoldZR(){return zr;}
};
'''
program = r'''
#include "camera/ObserverPhysicalInput.h"
#include <cassert>
int main(){
 ObserverCameraInput observer;
 InputHelper::stick={.7f,-.4f}; InputHelper::stickR=true; InputHelper::zl=true;
 sampleObserverPhysicalInput(observer); // state exists but physical read failed
 observer.beginStep(); sead::Vector2f stick; observer.calcInputStick(&stick);
 assert(stick.x==0 && stick.y==0 && !observer.isTriggerReset() && !observer.isHoldZoom());
 InputHelper::connected=true; sampleObserverPhysicalInput(observer); observer.beginStep();
 observer.calcInputStick(&stick);
 assert(stick.x==.7f && stick.y==-.4f && observer.isTriggerReset() && observer.isHoldZoom());
 observer.beginStep();assert(!observer.isTriggerReset());
 InputHelper::connected=false; sampleObserverPhysicalInput(observer); observer.beginStep();
 observer.calcInputStick(&stick);
 assert(stick.x==0 && stick.y==0 && !observer.isTriggerReset() && !observer.isHoldZoom());
 InputHelper::connected=true; InputHelper::stickR=false; InputHelper::zl=false;
 InputHelper::l=true; InputHelper::r=true; InputHelper::zr=true; sampleObserverPhysicalInput(observer); observer.beginStep();
 assert(!observer.isTriggerReset());
 InputHelper::stickR=true; sampleObserverPhysicalInput(observer); observer.beginStep();
 assert(observer.isTriggerReset() && observer.isHoldSnapShotZoomOut() && !observer.isHoldSnapShotZoomIn());
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-observer-physical-") as directory:
    directory = Path(directory)
    (directory / "math").mkdir()
    (directory / "helpers").mkdir()
    (directory / "math" / "seadVector.h").write_text(vector_stub)
    (directory / "helpers" / "InputHelper.h").write_text(input_stub)
    cpp, executable = directory / "test.cpp", directory / "test"
    cpp.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-O2", "-g", "-fsanitize=address,undefined",
                    "-ffunction-sections", "-fdata-sections", "-Wl,--gc-sections",
                    "-I", str(directory), "-I", str(root / "include"),
                    "-I", str(root / "lib" / "OdysseyHeaders"), str(cpp), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: physical input sampling and disconnected controller fallback (ASan/UBSan)")
