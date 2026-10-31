#!/usr/bin/env python3
"""Test that a private observer update does not mark the scene view valid."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
stub = r'''
#pragma once
namespace al {
struct CameraViewInfo {
 int index;bool isValid;bool isFirstCalc;bool isActiveInterpole;
 const int& lookAtCam;const int& projection;const int& flag;const int& orthoProjectionInfo;
};
struct CameraPoseUpdater {CameraViewInfo* mViewInfo=nullptr;};
struct SceneCameraInfo {int mViewNumMax=0;CameraViewInfo** mViewArray=nullptr;};
}
'''
program = r'''
#include "camera/ScopedObserverViewInfo.h"
#include <cassert>
void nativeUpdate(al::CameraPoseUpdater& updater) {
 updater.mViewInfo->isValid=true;
 updater.mViewInfo->isFirstCalc=false;
 updater.mViewInfo->isActiveInterpole=true;
}
int main(){
 int camera=1,projection=2,flag=3,ortho=4,otherCamera=5;
 al::CameraViewInfo main{0,true,false,false,camera,projection,flag,ortho};
 al::CameraViewInfo original{1,false,true,false,camera,projection,flag,ortho};
 al::CameraViewInfo shadow=original;
 al::CameraViewInfo* views[]{&main,&original};al::SceneCameraInfo scene{2,views};al::CameraPoseUpdater updater{&original};
 {
  ScopedObserverViewInfo scope(updater,scene,shadow);assert(scope.isApplied());
  assert(updater.mViewInfo==&shadow && scene.mViewArray[1]==&original);
  nativeUpdate(updater);
  assert(shadow.isValid && !shadow.isFirstCalc && shadow.isActiveInterpole);
  assert(!original.isValid && original.isFirstCalc && !original.isActiveInterpole);
  assert(scope.restore());
 }
 assert(updater.mViewInfo==&original && !scene.mViewArray[1]->isValid);
 {
  ScopedObserverViewInfo scope(updater,scene,original);assert(!scope.isApplied());
 }
 al::CameraViewInfo wrong{1,false,true,false,otherCamera,projection,flag,ortho};
 {ScopedObserverViewInfo scope(updater,scene,wrong);assert(!scope.isApplied());}
 original.isValid=true;
 {ScopedObserverViewInfo scope(updater,scene,shadow);assert(!scope.isApplied());}
 original.isValid=false;
 {
  ScopedObserverViewInfo scope(updater,scene,shadow);assert(scope.isApplied());
  updater.mViewInfo=&main; // preserve a competing change instead of overwriting it
 }
 assert(updater.mViewInfo==&main);
 updater.mViewInfo=&original;
 {
  ScopedObserverViewInfo scope(updater,scene,shadow);assert(scope.isApplied());
  views[1]=&main; // a changed scene registration must not be overwritten
  assert(!scope.restore());
 }
 assert(updater.mViewInfo==&shadow);
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-view-info-") as directory:
    directory = Path(directory)
    camera_dir = directory / "al" / "Library" / "Camera"
    camera_dir.mkdir(parents=True)
    (camera_dir / "stub.h").write_text(stub)
    for name in ("CameraPoseUpdater", "CameraViewInfo", "SceneCameraInfo"):
        (camera_dir / f"{name}.h").write_text('#include "stub.h"\n')
    cpp, executable = directory / "test.cpp", directory / "test"
    cpp.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined", "-I", str(directory),
                    "-I", str(root / "include"), str(cpp), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: private observer view-info routing and registered view isolation (ASan/UBSan)")
