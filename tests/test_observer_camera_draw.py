#!/usr/bin/env python3
"""Exercise the scoped draw override with nested cameras and early returns."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]

camera_stub = r'''
#pragma once
namespace sead {
struct Vector3f {float x=0,y=0,z=0;};
struct Matrix34f {int marker=0;};
struct LookAtCamera {
 Vector3f mPos,mAt,mUp; Matrix34f matrix;
 Matrix34f& getMatrix(){return matrix;}
 void updateViewMatrix(){matrix.marker = int(mPos.x * 100);}
};
}
'''
projection_stub = r'''
#pragma once
namespace al {
struct Projection {int near=0, far=0, offset=0, matrix=0;
 void copyFrom(const Projection& p){*this=p;}};
}
'''
program = r'''
#include "camera/ScopedObserverCameraDraw.h"
#include <cassert>
using Pose=ScopedObserverCameraDraw::Pose;
bool eq(sead::Vector3f a,sead::Vector3f b){return a.x==b.x && a.y==b.y && a.z==b.z;}
void earlyReturn(sead::LookAtCamera& camera, al::Projection& projection, const al::Projection& observer) {
 al::Projection backupStorage; ScopedObserverCameraDraw::Backup backup(backupStorage);
 ScopedObserverCameraDraw draw(camera,projection,backup,Pose{{3,4,5},{6,7,8},{0,1,0}},observer);
 assert(draw.isApplied());
 assert(eq(camera.mPos,{3,4,5}) && camera.getMatrix().marker==300);
 assert(projection.offset==9 && projection.matrix==10);
 return;
}
int main() {
 sead::LookAtCamera camera; camera.mPos={1,2,3};camera.mAt={4,5,6};camera.mUp={0,1,0};
 camera.getMatrix().marker=731; // deliberately differs from recomputed matrix
 al::Projection projection{1,2,3,4}, outerProjection{5,6,9,10}, innerProjection{11,12,13,14}, storage1, storage2;
 ScopedObserverCameraDraw::Backup backup1(storage1), backup2(storage2);
 earlyReturn(camera,projection,outerProjection);
 assert(eq(camera.mPos,{1,2,3}) && camera.getMatrix().marker==731);
 assert(projection.near==1 && projection.far==2 && projection.offset==3 && projection.matrix==4);
 {
  ScopedObserverCameraDraw outer(camera,projection,backup1,Pose{{3,4,5},{6,7,8},{0,1,0}},outerProjection);
  {
   ScopedObserverCameraDraw overlapping(camera,projection,backup1,Pose{{9,0,0},{0,0,0},{0,1,0}},innerProjection);
   assert(!overlapping.isApplied() && camera.getMatrix().marker==300 && projection.offset==9);
  }
  {
   ScopedObserverCameraDraw inner(camera,projection,backup2,Pose{{8,0,0},{0,0,0},{0,1,0}},innerProjection);
   assert(camera.getMatrix().marker==800 && projection.offset==13);
  }
  assert(eq(camera.mPos,{3,4,5}) && camera.getMatrix().marker==300 && projection.offset==9);
 }
 assert(eq(camera.mPos,{1,2,3}) && eq(camera.mAt,{4,5,6}) && eq(camera.mUp,{0,1,0}));
 assert(camera.getMatrix().marker==731 && projection.near==1 && projection.offset==3 && projection.matrix==4);
 {
  ScopedObserverCameraDraw sameProjection(camera,projection,backup1,Pose{{3,4,5},{6,7,8},{0,1,0}},projection);
  assert(sameProjection.isApplied());
  assert(projection.near==1 && projection.offset==3 && projection.matrix==4);
 }
 assert(camera.getMatrix().marker==731 && projection.near==1 && projection.offset==3 && projection.matrix==4);
 {
  ScopedObserverCameraDraw::Backup alias(projection);
  ScopedObserverCameraDraw badBackup(camera,projection,alias,Pose{{3,4,5},{6,7,8},{0,1,0}},outerProjection);
  assert(!badBackup.isApplied() && eq(camera.mPos,{1,2,3}) && projection.near==1);
 }
 {
  ScopedObserverCameraDraw::Backup alias(outerProjection);
  ScopedObserverCameraDraw badBackup(camera,projection,alias,Pose{{3,4,5},{6,7,8},{0,1,0}},outerProjection);
  assert(!badBackup.isApplied() && eq(camera.mPos,{1,2,3}) && projection.near==1);
 }
}
'''

with tempfile.TemporaryDirectory(prefix="lunakit-observer-draw-") as directory:
    directory = Path(directory)
    (directory / "sead" / "gfx").mkdir(parents=True)
    (directory / "al" / "Library" / "Projection").mkdir(parents=True)
    (directory / "sead" / "gfx" / "seadCamera.h").write_text(camera_stub)
    (directory / "al" / "Library" / "Projection" / "Projection.h").write_text(projection_stub)
    test, executable = directory / "test.cpp", directory / "test"
    test.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"), str(test), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: scoped draw state restoration, nested overrides and early return (ASan/UBSan)")
