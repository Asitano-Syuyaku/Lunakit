#!/usr/bin/env python3
"""Verify that observer input is routed only for the explicit update scope."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
vector_stub = r'''
#pragma once
namespace sead {
struct Vector2f {float x=0, y=0;};
struct Vector3f {float x=0, y=0, z=0; void set(const Vector3f& v){*this=v;}
 static const Vector3f ex, ey, ez;};
inline const Vector3f Vector3f::ex{1,0,0};
inline const Vector3f Vector3f::ey{0,1,0};
inline const Vector3f Vector3f::ez{0,0,1};
}
'''
program = r'''
#include "camera/ObserverCameraInputRoute.h"
#include "camera/ObserverCameraInput.h"
#include <cassert>
void earlyReturn(ObserverCameraInputRoute& route, ObserverCameraInput& observer) {
 ObserverCameraInputRoute::Scope scope(route, observer);
 sead::Vector2f v{99,99};
 assert(route.tryCalcMoveInput(&v) && v.x==.25f && v.y==-.5f);
 return;
}
int main() {
 ObserverCameraInputRoute route;
 ObserverCameraInput observer, second;
 ObserverCameraInput::Sample sample;
 sample.rightStick={.25f,-.5f}; observer.setSample(sample);
 sample.rightStick={-.75f,.9f}; second.setSample(sample);
 sead::Vector2f gameInput{7,8};
 assert(!route.tryCalcMoveInput(&gameInput));
 assert(gameInput.x==7 && gameInput.y==8); // native TAS input untouched
 earlyReturn(route,observer);
 assert(!route.tryCalcMoveInput(&gameInput));
 {
  ObserverCameraInputRoute::Scope outer(route,observer);
  assert(!route.tryCalcMoveInput(nullptr));
  assert(route.tryCalcMoveInput(&gameInput) && gameInput.x==.25f);
  {
   ObserverCameraInputRoute::Scope inner(route,second);
   assert(route.tryCalcMoveInput(&gameInput) && gameInput.x==-.75f && gameInput.y==.9f);
  }
  assert(route.tryCalcMoveInput(&gameInput) && gameInput.x==.25f && gameInput.y==-.5f);
 }
 gameInput={7,8};
 assert(!route.tryCalcMoveInput(&gameInput) && gameInput.x==7 && gameInput.y==8);
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-observer-route-") as directory:
    directory = Path(directory)
    (directory / "math").mkdir()
    (directory / "math" / "seadVector.h").write_text(vector_stub)
    test, executable = directory / "test.cpp", directory / "test"
    test.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"),
                    "-I", str(root / "lib" / "OdysseyHeaders"), str(test), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: scoped observer input routing and native-input fallback (ASan/UBSan)")
