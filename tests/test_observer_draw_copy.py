#!/usr/bin/env python3
"""Exercise private draw-copy pose validation and registered-view protection."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
view_stub = r'''
#pragma once
namespace sead {
struct Vector3f {float x=0,y=0,z=0;};
struct LookAtCamera {Vector3f mPos,mAt,mUp; int matrix=7; void updateViewMatrix(){matrix=42;}};
}
namespace al {struct CameraViewInfo {const sead::LookAtCamera& lookAtCam;};}
'''
scene_stub = r'''
#pragma once
namespace al {struct CameraViewInfo; struct SceneCameraInfo {int mViewNumMax; CameraViewInfo** mViewArray;};}
'''
program = r'''
#include "camera/ObserverDrawCopy.h"
#include <cassert>
#include <limits>
int main() {
 sead::LookAtCamera mainCamera, subCamera, drawCamera;
 al::CameraViewInfo mainView{mainCamera}, subView{subCamera};
 al::CameraViewInfo* views[]{&mainView,&subView}; al::SceneCameraInfo scene{2,views};
 ObserverDrawPose p{{1,2,3},{4,5,6},{0,1,0}};
 assert(applyObserverDrawCopy(scene,drawCamera,p));
 assert(drawCamera.mPos.x==1 && drawCamera.mAt.z==6 && drawCamera.mUp.y==1 && drawCamera.matrix==42);
 assert(mainCamera.matrix==7 && subCamera.matrix==7);
 assert(!applyObserverDrawCopy(scene,mainCamera,p) && mainCamera.matrix==7);
 assert(!applyObserverDrawCopy(scene,subCamera,p) && subCamera.matrix==7);
 drawCamera.matrix=13;
 auto bad=p;bad.target=bad.position;assert(!applyObserverDrawCopy(scene,drawCamera,bad));
 bad=p;bad.up={0,0,0};assert(!applyObserverDrawCopy(scene,drawCamera,bad));
 bad=p;bad.up={1,1,1};assert(!applyObserverDrawCopy(scene,drawCamera,bad));
 bad=p;bad.position.x=std::numeric_limits<float>::infinity();assert(!applyObserverDrawCopy(scene,drawCamera,bad));
 bad=p;bad.up.x=std::numeric_limits<float>::quiet_NaN();assert(!applyObserverDrawCopy(scene,drawCamera,bad));
 bad=p;bad.target.x=1e20f;assert(!applyObserverDrawCopy(scene,drawCamera,bad));
 assert(drawCamera.matrix==13 && drawCamera.mPos.x==1);
 views[1]=nullptr;assert(!applyObserverDrawCopy(scene,drawCamera,p));
 views[1]=&subView;scene.mViewNumMax=3;assert(!applyObserverDrawCopy(scene,drawCamera,p));
 scene.mViewNumMax=2;scene.mViewArray=nullptr;assert(!applyObserverDrawCopy(scene,drawCamera,p));
 assert(drawCamera.matrix==13);
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-observer-draw-copy-") as directory:
    directory = Path(directory)
    camera = directory / "al/Library/Camera"
    camera.mkdir(parents=True)
    (camera / "CameraViewInfo.h").write_text(view_stub)
    (camera / "SceneCameraInfo.h").write_text(scene_stub)
    test, executable = directory / "test.cpp", directory / "test"
    test.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"), str(test), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: private draw pose rejects registered cameras and invalid look-at frames (ASan/UBSan)")
