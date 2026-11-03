#!/usr/bin/env python3
"""Verify unregistered native-camera creation with controlled doubles."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
stub = r'''
#pragma once
#include <cstring>
using s32=int;
namespace sead {struct Matrix34f {int tag=0;};}
namespace al {
struct PlacementId {int tag=0;};
struct CameraTicketId {const PlacementId* placement=nullptr;const char* suffix=nullptr;
 const PlacementId* getPlacementId()const{return placement;}const char* getSuffix()const{return suffix;}};
struct CameraPoserFlag {};
struct CameraPoser {const char* mPoserName=nullptr;void* mViewInfo=nullptr;CameraPoserFlag* mPoserFlag=nullptr;void* mSceneInfo=nullptr;sead::Matrix34f mViewMtx;};
struct CameraTicket {CameraPoser* mPoser=nullptr;CameraTicketId* mTicketId=nullptr;int mPriority=0;bool mIsActiveCamera=false;};
using CameraPoserCreatorFunction=CameraPoser* (*)(const char*);
struct Entry {const char* name;CameraPoserCreatorFunction creationFunction;};
struct CameraPoserFactory {Entry* mFactoryEntries=nullptr;int mNumFactoryEntries=0;};
struct CameraPoseUpdater {CameraTicket* mTicket=nullptr;};
struct ICameraInput {};
struct CameraDirector {CameraPoserFactory* mPoserFactory=nullptr;CameraPoseUpdater** mPoseUpdaters=nullptr;
 void* mPoserSceneInfo=nullptr;int mCountCameraPoseUpdaters=0;void* mTicketHolder=nullptr;void* mCameraResourceHolder=nullptr;};
}
enum class ObserverCameraPreflight {Ready, Failed};
inline ObserverCameraPreflight fakePreflight=ObserverCameraPreflight::Ready;
inline ObserverCameraPreflight checkObserverCameraPreflight(const al::CameraDirector*,bool supported){
 return supported?fakePreflight:ObserverCameraPreflight::Failed;
}
'''
program = r'''
#include "camera/ObserverCameraClone.h"
#include <cassert>
using namespace al;
CameraPoser clone;CameraTicket made;CameraTicket* originalTicket;CameraDirector* expectedDirector=nullptr;int creatorCalls=0,createCalls=0;bool failCreator=false,failCreate=false,wrongState=false;
CameraPoser* creator(const char* name){++creatorCalls;assert(isObserverNativeCameraSupported(name));return failCreator?nullptr:&clone;}
CameraTicket* create(CameraDirector* director,CameraPoser* poser,const PlacementId* id,const char* suffix,int priority,const sead::Matrix34f& matrix,bool registered){
 ++createCalls;assert(poser==&clone && id==originalTicket->mTicketId->placement);
 assert(director==expectedDirector);
 assert(suffix==originalTicket->mTicketId->suffix && priority==1 && matrix.tag==123 && !registered);
 if(failCreate)return nullptr;
 poser->mSceneInfo=director->mPoserSceneInfo;made.mPoser=poser;made.mPriority=priority;made.mIsActiveCamera=wrongState;return &made;
}
int main(){
 int sharedScene=0;CameraPoserFlag originalFlag,cloneFlag;PlacementId placement{12};CameraTicketId id{&placement,"ticket"};
 CameraPoser original{"制限付きフォロー",nullptr,&originalFlag,&sharedScene,{123}};
 clone={"制限付きフォロー",nullptr,&cloneFlag,&sharedScene,{0}};
 CameraTicket originalValue{&original,&id,1,false};originalTicket=&originalValue;
 CameraPoseUpdater primary{&originalValue};CameraPoseUpdater* updaters[]{&primary};
 Entry entries[]={{"制限付きフォロー",creator},{"other",creator}};CameraPoserFactory factory{entries,2};CameraDirector director{&factory,updaters};
 director.mPoserSceneInfo=&sharedScene;director.mCameraResourceHolder=&director;expectedDirector=&director;
 auto result=createObserverCameraClone(&director,false,create);assert(result.status==ObserverCameraCloneStatus::PreflightFailed && !creatorCalls);
 result=createObserverCameraClone(&director,true,nullptr);assert(result.status==ObserverCameraCloneStatus::MissingCreateFunction);
 factory.mNumFactoryEntries=0;result=createObserverCameraClone(&director,true,create);assert(result.status==ObserverCameraCloneStatus::FactoryUnavailable);factory.mNumFactoryEntries=2;
 entries[0].name="unknown";result=createObserverCameraClone(&director,true,create);assert(result.status==ObserverCameraCloneStatus::FactoryEntryUnavailable);entries[0].name="制限付きフォロー";
 entries[1].name="制限付きフォロー";result=createObserverCameraClone(&director,true,create);assert(result.status==ObserverCameraCloneStatus::DuplicateFactoryEntry);entries[1].name="other";
 failCreator=true;result=createObserverCameraClone(&director,true,create);assert(result.status==ObserverCameraCloneStatus::PoserCreationFailed && createCalls==0);failCreator=false;
 failCreate=true;result=createObserverCameraClone(&director,true,create);assert(result.status==ObserverCameraCloneStatus::CameraCreationFailed);failCreate=false;
 wrongState=true;result=createObserverCameraClone(&director,true,create);assert(result.status==ObserverCameraCloneStatus::UnexpectedCameraState);wrongState=false;
 result=createObserverCameraClone(&director,true,create);assert(result.status==ObserverCameraCloneStatus::Created && result.ticket==&made);
 assert(originalValue.mPoser==&original && original.mPoserFlag==&originalFlag && original.mViewMtx.tag==123 && !originalValue.mIsActiveCamera);
 int privateScene=0;CameraDirector privateDirector{};privateDirector.mPoserSceneInfo=&privateScene;
 privateDirector.mCameraResourceHolder=&director;ICameraInput privateInput;expectedDirector=&privateDirector;
 result=createObserverCameraClone(&director,true,create,&privateDirector,nullptr);
 assert(result.status==ObserverCameraCloneStatus::PrivateContextUnavailable);
 fakePrivateInstalled=false;result=createObserverCameraClone(&director,true,create,&privateDirector,&privateInput);
 assert(result.status==ObserverCameraCloneStatus::PrivateContextUnavailable);
 fakePrivateInstalled=true;privateDirector.mCountCameraPoseUpdaters=1;
 result=createObserverCameraClone(&director,true,create,&privateDirector,&privateInput);
 assert(result.status==ObserverCameraCloneStatus::PrivateContextUnavailable);privateDirector.mCountCameraPoseUpdaters=0;
 result=createObserverCameraClone(&director,true,create,&privateDirector,&privateInput);
 assert(result.status==ObserverCameraCloneStatus::Created && clone.mSceneInfo==&privateScene);
 original.mPoserName="制限付き平行"; entries[0].name="制限付き平行";
 result=createObserverCameraClone(&director,true,create,&privateDirector,&privateInput);
 assert(result.status==ObserverCameraCloneStatus::Created);
 original.mPoserName="プログラマブル"; entries[0].name="プログラマブル";
 int prior=creatorCalls; result=createObserverCameraClone(&director,true,create,&privateDirector,&privateInput);
 assert(result.status==ObserverCameraCloneStatus::FactoryEntryUnavailable && creatorCalls==prior);
 assert(original.mSceneInfo==&sharedScene && director.mPoserSceneInfo==&sharedScene);
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-observer-clone-") as directory:
    directory = Path(directory)
    (directory / "al" / "Library" / "Camera").mkdir(parents=True)
    (directory / "camera").mkdir()
    (directory / "camera" / "ObserverCameraPreflight.h").write_text(stub)
    (directory / "camera" / "ObserverPrivateInput.h").write_text(
        '#include "camera/ObserverCameraPreflight.h"\n'
        'inline bool fakePrivateInstalled=true;\n'
        'namespace ObserverPrivateInput {inline bool isInstalled(const al::CameraDirector*,const al::CameraDirector*,const al::ICameraInput*) {return fakePrivateInstalled;}}\n')
    for name in ("CameraPoserFactory", "CameraTicketId"):
        (directory / "al" / "Library" / "Camera" / f"{name}.h").write_text('#include "camera/ObserverCameraPreflight.h"\n')
    cpp, executable = directory / "test.cpp", directory / "test"
    cpp.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined", "-I", str(directory),
                    "-I", str(root / "include"), str(cpp), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: unregistered camera creation validates factory, state and native-call arguments (ASan/UBSan)")
