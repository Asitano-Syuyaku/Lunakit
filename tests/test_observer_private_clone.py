#!/usr/bin/env python3
"""Exercise private native clone construction with a mock scene allocator."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
stub = r'''
#pragma once
#include <cstring>
using s32=int;
namespace sead {struct Vector2f{float x=0,y=0;};struct Vector3f{float x=0,y=0,z=0;};struct Matrix34f{int tag=0;};}
namespace al {
struct ICameraInput {
 virtual void calcInputStick(sead::Vector2f*)const=0;virtual bool isTriggerReset()const=0;virtual bool isHoldZoom()const=0;
 virtual bool tryCalcSnapShotMoveStick(sead::Vector2f*)const{return false;}
 virtual bool isHoldSnapShotZoomIn()const=0;virtual bool isHoldSnapShotZoomOut()const=0;
 virtual bool isHoldSnapShotRollLeft()const{return false;}virtual bool isHoldSnapShotRollRight()const{return false;}
 virtual void calcGyroPose(sead::Vector3f*,sead::Vector3f*,sead::Vector3f*)const{}
};
struct SimpleCameraInput;
struct CollisionDirector {};
struct CameraInputHolder{SimpleCameraInput* mDefaultInput=nullptr;SimpleCameraInput** mInputs=nullptr;int mInputsSize=0;};
struct CameraPoserSceneInfo{CameraInputHolder* inputHolder=nullptr;int sharedState=0;CollisionDirector* collisionDirector=nullptr;};
struct PlacementId{};struct CameraTicketId{const PlacementId* getPlacementId()const{return nullptr;}const char* getSuffix()const{return nullptr;}};
struct CameraPoserFlag{};
struct CameraPoser{const char* mPoserName=nullptr;void* mViewInfo=nullptr;CameraPoserFlag* mPoserFlag=nullptr;CameraPoserSceneInfo* mSceneInfo=nullptr;sead::Matrix34f mViewMtx;};
struct CameraTicket{CameraPoser* mPoser=nullptr;CameraTicketId* mTicketId=nullptr;int mPriority=0;bool mIsActiveCamera=false;};
struct CameraPoseUpdater{CameraTicket* mTicket=nullptr;};
using CameraPoserCreatorFunction=CameraPoser*(*)(const char*);
struct Entry{const char* name;CameraPoserCreatorFunction creationFunction;};
struct CameraPoserFactory{Entry* mFactoryEntries=nullptr;int mNumFactoryEntries=0;};
struct CameraDirector{CameraPoserFactory* mPoserFactory=nullptr;CameraPoseUpdater** mPoseUpdaters=nullptr;CameraPoserSceneInfo* mPoserSceneInfo=nullptr;
 CameraInputHolder* mInputHolder=nullptr;int mCountCameraPoseUpdaters=0;void* mTicketHolder=nullptr;const void* mCameraResourceHolder=nullptr;};
}
enum class ObserverCameraPreflight{Ready,Failed};
inline bool fakeReady=true;
inline ObserverCameraPreflight checkObserverCameraPreflight(const al::CameraDirector* d,bool supported){return d&&supported&&fakeReady?ObserverCameraPreflight::Ready:ObserverCameraPreflight::Failed;}
'''
program = r'''
#include "camera/ObserverPrivateClone.h"
#include <cassert>
#include <cstdlib>
#include <vector>
using namespace al;
struct Arena {std::vector<void*> blocks;int calls=0,failAt=0;bool overlap=false;~Arena(){for(auto p:blocks)std::free(p);}};
void* allocate(void* ctx,size_t size,size_t){auto& a=*static_cast<Arena*>(ctx);++a.calls;if(a.calls==a.failAt)return nullptr;
 if(a.overlap && !a.blocks.empty())return a.blocks.front();void* p=std::malloc(size);a.blocks.push_back(p);return p;}
SimpleCameraInput* privateSlots[2]{};CameraPoserFlag cloneFlag;CameraPoser clone;CameraTicket made;int ctorCalls=0,createCalls=0;
CollisionDirector* expectedCollision=nullptr;
bool ignoreSecond=false,badGetter=false;
std::vector<ObserverPrivateCloneStage> stages;
void progress(ObserverPrivateCloneStage stage){stages.push_back(stage);}
ObserverCameraPreflight privateReady(const CameraDirector* d,bool supported){return d && supported ? ObserverCameraPreflight::Ready : ObserverCameraPreflight::Failed;}
void directorCtor(CameraDirector* p,int n){++ctorCalls;assert(n==0);::new(p) CameraDirector{};}
void holderCtor(CameraInputHolder* p,int n){++ctorCalls;assert(n==2);privateSlots[0]=privateSlots[1]=nullptr;::new(p) CameraInputHolder{nullptr,privateSlots,2};}
void setView(CameraDirector* d,const ICameraInput* input,int index){if(ignoreSecond && index==1)return;std::memcpy(&d->mInputHolder->mInputs[index],&input,sizeof(input));}
ICameraInput* getView(const CameraDirector* d,int index){if(badGetter)return nullptr;ICameraInput* p=nullptr;std::memcpy(&p,&d->mInputHolder->mInputs[index],sizeof(p));return p;}
CameraPoser* createPoser(const char*){clone={"制限付きフォロー",nullptr,&cloneFlag,nullptr,{}};return &clone;}
CameraTicket* create(CameraDirector* d,CameraPoser* p,const PlacementId*,const char*,int priority,const sead::Matrix34f&,bool registered){
 ++createCalls;assert(!registered && d->mCountCameraPoseUpdaters==0 && d->mPoserSceneInfo->inputHolder==d->mInputHolder);
 assert(d->mPoserSceneInfo->collisionDirector==expectedCollision);
 p->mSceneInfo=d->mPoserSceneInfo;made={p,nullptr,priority,false};return &made;
}
int main(){
 SimpleCameraInput* originalSlots[2]{};CameraInputHolder originalHolder{nullptr,originalSlots,2};CollisionDirector originalCollision,privateCollision;
 CameraPoserSceneInfo originalScene{&originalHolder,42,&originalCollision};
 CameraPoserFlag originalFlag;CameraPoser original{"制限付きフォロー",nullptr,&originalFlag,&originalScene,{123}};
 CameraTicketId id;CameraTicket originalTicket{&original,&id,1,false};CameraPoseUpdater updater{&originalTicket};CameraPoseUpdater* updaters[]{&updater};
 Entry entry{"制限付きフォロー",createPoser};CameraPoserFactory factory{&entry,1};CameraDirector primary{&factory,updaters,&originalScene,&originalHolder,2,nullptr,&factory};
 ObserverPrivateNativeFunctions native{directorCtor,holderCtor,setView,getView,create};
 using S=ObserverPrivateCloneStatus;
 {Arena a;assert(createObserverPrivateClone(nullptr,native,allocate,&a).status==S::MissingData && a.calls==0);}
 {Arena a;fakeReady=false;assert(createObserverPrivateClone(&primary,native,allocate,&a).status==S::PreflightFailed && a.calls==0);fakeReady=true;}
 {Arena a;a.failAt=2;assert(createObserverPrivateClone(&primary,native,allocate,&a,progress).status==S::AllocationFailed && ctorCalls==0);
  assert(stages.size()==1 && stages[0]==ObserverPrivateCloneStage::Allocate);stages.clear();}
 {Arena a;a.overlap=true;assert(createObserverPrivateClone(&primary,native,allocate,&a).status==S::InvalidStorage && ctorCalls==0);}
 {Arena a;ignoreSecond=true;auto r=createObserverPrivateClone(&primary,native,allocate,&a);assert(r.status==S::InputSetupFailed && r.input && r.director);ignoreSecond=false;}
 {Arena a;badGetter=true;auto r=createObserverPrivateClone(&primary,native,allocate,&a);assert(r.status==S::GetterMismatch && !createCalls);badGetter=false;}
 {Arena a;expectedCollision=&privateCollision;auto r=createObserverPrivateClone(&primary,native,allocate,&a,progress,&privateCollision);assert(r.status==S::Created && r.ticket==&made && createCalls==1);
  const std::vector<ObserverPrivateCloneStage> expected{ObserverPrivateCloneStage::Allocate,ObserverPrivateCloneStage::DirectorCtor,
   ObserverPrivateCloneStage::InputHolderCtor,ObserverPrivateCloneStage::InputSetup,ObserverPrivateCloneStage::GetterCheck,
   ObserverPrivateCloneStage::CameraCreate,ObserverPrivateCloneStage::Finished};assert(stages==expected);
  assert(r.sceneInfo!=&originalScene && r.sceneInfo->inputHolder==r.director->mInputHolder && r.sceneInfo->sharedState==42 && r.sceneInfo->collisionDirector==&privateCollision);
  assert(r.ticket->mPoser->mSceneInfo==r.sceneInfo && !r.ticket->mIsActiveCamera);
  sead::Vector2f input{1,1};r.input->calcInputStick(&input);assert(input.x==0 && input.y==0);
  assert(original.mSceneInfo==&originalScene && originalScene.inputHolder==&originalHolder && !originalSlots[0] && !originalSlots[1]);}
 {Arena a;fakeReady=false;expectedCollision=&originalCollision;
  auto r=createObserverPrivateClone(&primary,native,allocate,&a,nullptr,nullptr,privateReady);
  assert(r.status==S::Created && r.sceneInfo->collisionDirector==&originalCollision);
  assert(r.director!=&primary && r.sceneInfo!=&originalScene && r.director->mInputHolder!=&originalHolder);
  fakeReady=true;}
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-observer-private-clone-") as directory:
    directory = Path(directory)
    camera = directory / "al/Library/Camera"
    camera.mkdir(parents=True)
    (camera / "stub.h").write_text(stub)
    for name in ("CameraDirector", "CameraInputHolder", "CameraPoserSceneInfo", "ICameraInput", "CameraPoserFactory", "CameraTicketId"):
        (camera / f"{name}.h").write_text('#include "stub.h"\n')
    (directory / "camera").mkdir()
    (directory / "camera/ObserverCameraPreflight.h").write_text('#include "al/Library/Camera/stub.h"\n')
    source, executable = directory / "test.cpp", directory / "test"
    source.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: scene-owned private clone setup, input and rejection paths (ASan/UBSan)")
