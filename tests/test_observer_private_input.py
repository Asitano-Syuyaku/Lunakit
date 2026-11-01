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
struct CameraInputHolder {SimpleCameraInput* mDefaultInput=nullptr;SimpleCameraInput** mInputs=nullptr;int mInputsSize=0;};
struct CameraPoserSceneInfo {CameraInputHolder* inputHolder=nullptr;};
struct CameraDirector {CameraInputHolder* mInputHolder=nullptr;CameraPoserSceneInfo* mPoserSceneInfo=nullptr;};
}
'''
program = r'''
#include "camera/ObserverPrivateInput.h"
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
 assert(ObserverPrivateInput::install(&main,&other,&privInfo,&input,setInput)==S::SlotsInUse);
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
