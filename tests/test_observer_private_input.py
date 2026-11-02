#!/usr/bin/env python3
"""Exercise observer input installation using native-setter-shaped doubles."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
stub = r'''
#pragma once
#include <cstdint>
using s32=int;
namespace al {
struct ICameraInput {virtual void sample() const=0;};
struct SimpleCameraInput;
struct CollisionDirector {};
struct CameraInputHolder {SimpleCameraInput* mDefaultInput=nullptr;SimpleCameraInput** mInputs=nullptr;int mInputsSize=0;};
struct CameraPoserSceneInfo {CameraInputHolder* inputHolder=nullptr;int sharedService=0;CollisionDirector* collisionDirector=nullptr;};
struct CameraDirector {CameraInputHolder* mInputHolder=nullptr;CameraPoserSceneInfo* mPoserSceneInfo=nullptr;
 int mCountCameraPoseUpdaters=0;void* mTicketHolder=nullptr;const void* mCameraResourceHolder=nullptr;};
}
'''
program = r'''
#include "camera/ObserverPrivateScene.h"
#include <cassert>
#include <cstring>
struct Input : al::ICameraInput {void sample()const override{}};
int calls=0;bool ignoreSecond=false;
void setInput(al::CameraDirector* d,const al::ICameraInput* input,int index){
 ++calls;if(ignoreSecond && index==1)return;std::memcpy(&d->mInputHolder->mInputs[index],&input,sizeof(input));
}
int main(){
 using S=ObserverPrivateInputStatus;Input input;al::SimpleCameraInput* origSlots[2]{};al::SimpleCameraInput* privateSlots[2]{};
 al::CameraInputHolder orig{nullptr,origSlots,2},priv{nullptr,privateSlots,2};
 al::CameraPoserSceneInfo origInfo{&orig},privInfo{&priv};al::CameraDirector main{&orig,&origInfo},other{&priv,&privInfo};
 assert(ObserverPrivateInput::install(nullptr,&other,&privInfo,&input,setInput)==S::MissingData);
 assert(ObserverPrivateInput::install(&main,&main,&privInfo,&input,setInput)==S::SharedState);
 assert(ObserverPrivateInput::install(&main,&other,&origInfo,&input,setInput)==S::SharedState);
 priv.mInputsSize=1;assert(ObserverPrivateInput::install(&main,&other,&privInfo,&input,setInput)==S::UnsupportedSlots);priv.mInputsSize=2;
 al::SimpleCameraInput* overlapping[3]{};orig.mInputs=overlapping;priv.mInputs=overlapping+1;
 assert(ObserverPrivateInput::install(&main,&other,&privInfo,&input,setInput)==S::SharedState);
 orig.mInputs=origSlots;priv.mInputs=privateSlots;
 const al::ICameraInput* ptr=&input;std::memcpy(&origSlots[1],&ptr,sizeof(ptr));
 assert(ObserverPrivateInput::install(&main,&other,&privInfo,&input,setInput)==S::SharedState);origSlots[1]=nullptr;
 std::memcpy(&orig.mDefaultInput,&ptr,sizeof(ptr));
 assert(ObserverPrivateInput::install(&main,&other,&privInfo,&input,setInput)==S::SharedState);orig.mDefaultInput=nullptr;
 priv.mDefaultInput=reinterpret_cast<al::SimpleCameraInput*>(0x1000);
 assert(ObserverPrivateInput::install(&main,&other,&privInfo,&input,setInput)==S::SlotsInUse);priv.mDefaultInput=nullptr;
 privateSlots[0]=reinterpret_cast<al::SimpleCameraInput*>(0x1000);
 assert(ObserverPrivateInput::install(&main,&other,&privInfo,&input,setInput)==S::SlotsInUse);privateSlots[0]=nullptr;
 assert(calls==0);ignoreSecond=true;
 assert(ObserverPrivateInput::install(&main,&other,&privInfo,&input,setInput)==S::SetterFailed);
 assert(ObserverPrivateInput::slotBits(priv,0)==reinterpret_cast<std::uintptr_t>(&input));
 privateSlots[0]=nullptr;ignoreSecond=false;calls=0;
 assert(ObserverPrivateInput::install(&main,&other,&privInfo,&input,setInput)==S::Installed);
 assert(calls==2 && !origSlots[0] && !origSlots[1] && main.mInputHolder==&orig && origInfo.inputHolder==&orig);
 assert(ObserverPrivateInput::slotBits(priv,0)==reinterpret_cast<std::uintptr_t>(&input));
 assert(ObserverPrivateInput::slotBits(priv,1)==reinterpret_cast<std::uintptr_t>(&input));
 assert(ObserverPrivateInput::isInstalled(&main,&other,&input));
 privateSlots[0]=nullptr;assert(!ObserverPrivateInput::isInstalled(&main,&other,&input));
 std::memcpy(&privateSlots[0],&ptr,sizeof(ptr));
 std::memcpy(&origSlots[0],&ptr,sizeof(ptr));assert(!ObserverPrivateInput::isInstalled(&main,&other,&input));origSlots[0]=nullptr;
 assert(ObserverPrivateInput::install(&main,&other,&privInfo,&input,setInput)==S::SlotsInUse);
 // Prepare fresh private objects before native camera initialization.
 privateSlots[0]=nullptr;privateSlots[1]=nullptr;other={};main.mCameraResourceHolder=&main;origInfo.sharedService=17;
 al::CollisionDirector originalCollision,privateCollision;origInfo.collisionDirector=&originalCollision;
 al::CameraPoserSceneInfo shadowInfo{};
 assert(prepareObserverPrivateScene(&main,&other,&shadowInfo,&priv,&input,setInput,&originalCollision)==S::SharedState);
 assert(prepareObserverPrivateScene(&main,&other,&shadowInfo,&priv,&input,setInput,&privateCollision)==S::Installed);
 assert(other.mPoserSceneInfo==&shadowInfo && other.mInputHolder==&priv && other.mCameraResourceHolder==&main);
 assert(shadowInfo.inputHolder==&priv && shadowInfo.sharedService==17 && shadowInfo.collisionDirector==&privateCollision);
 assert(origInfo.inputHolder==&orig && origInfo.sharedService==17 && origInfo.collisionDirector==&originalCollision && !origSlots[0] && !origSlots[1]);
 // A preoccupied holder must leave the new director unconfigured.
 other={};privateSlots[0]=reinterpret_cast<al::SimpleCameraInput*>(0x1000);privateSlots[1]=nullptr;
 assert(prepareObserverPrivateScene(&main,&other,&shadowInfo,&priv,&input,setInput)==S::SlotsInUse);
 assert(!other.mPoserSceneInfo && !other.mInputHolder && !other.mCameraResourceHolder);
 // A failed native setter can leave partial state, which must remain reachable.
 privateSlots[0]=nullptr;ignoreSecond=true;
 assert(prepareObserverPrivateScene(&main,&other,&shadowInfo,&priv,&input,setInput)==S::SetterFailed);
 assert(other.mInputHolder==&priv && other.mPoserSceneInfo==&shadowInfo);
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-observer-private-input-") as directory:
    directory = Path(directory)
    camera = directory / "al/Library/Camera"
    camera.mkdir(parents=True)
    (camera / "stub.h").write_text(stub)
    for name in ("CameraDirector", "CameraInputHolder", "CameraPoserSceneInfo", "ICameraInput"):
        (camera / f"{name}.h").write_text('#include "stub.h"\n')
    source, executable = directory / "test.cpp", directory / "test"
    source.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: native-setter input isolation rejects shared and occupied holders (ASan/UBSan)")
