#!/usr/bin/env python3
"""Exercise the actual native-camera preflight against representative graphs."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
stub = r'''
#pragma once
namespace al {
struct CameraSwitchRequestInfo {void** mRequests=nullptr;int mNumRequests=0;};
struct CameraSwitchRequester {CameraSwitchRequestInfo* mStart=nullptr;CameraSwitchRequestInfo* mEnd=nullptr;};
struct CameraSwitcher {CameraSwitchRequester mRequester;};
struct CameraInputHolder {void** mInputs=nullptr;int mInputsSize=0;};
struct CameraTargetBase {};
struct TargetArray {CameraTargetBase* value=nullptr;bool isEmpty()const{return !value;} CameraTargetBase* front()const{return value;}};
struct CameraTargetHolder {int mViewTargetSize=0;CameraTargetBase** mViewTargetArray=nullptr;void* mViewTargetInfo=nullptr;TargetArray mTargetArray;};
struct CameraPoserSceneInfo {CameraInputHolder* inputHolder=nullptr;CameraTargetHolder* targetHolder=nullptr;};
struct CameraViewInfo {int index=0;bool isValid=false;};
struct CameraPoserFlag {bool isInvalidCollider=false;};
struct CameraPoser {const char* mPoserName=nullptr;CameraPoserSceneInfo* mSceneInfo=nullptr;CameraViewInfo* mViewInfo=nullptr;CameraPoserFlag* mPoserFlag=nullptr;};
struct CameraTicket {CameraPoser* mPoser=nullptr;void* mTicketId=nullptr;int mPriority=0;};
struct CameraPoseUpdater {bool mIsMainView=false;CameraTicket* mTicket=nullptr;CameraViewInfo* mViewInfo=nullptr;CameraSwitcher* mSwitcher=nullptr;};
struct SceneCameraInfo {int mViewNumMax=0;CameraViewInfo** mViewArray=nullptr;};
struct CameraDirector {int mCountCameraPoseUpdaters=0;CameraPoseUpdater** mPoseUpdaters=nullptr;SceneCameraInfo* mSceneCameraInfo=nullptr;
 CameraInputHolder* mInputHolder=nullptr;void* mPoserFactory=nullptr;CameraPoserSceneInfo* mPoserSceneInfo=nullptr;
 void* mCameraResourceHolder=nullptr;CameraTargetHolder* mTargetHolder=nullptr;void* mTicketHolder=nullptr;};
}
'''
program = r'''
#include "camera/ObserverCameraPreflight.h"
#include <cassert>
using Result=ObserverCameraPreflight;
int main(){
 using namespace al;
 CameraSwitchRequestInfo pstart[13],pend[13],start[13],end[13];void* buffers[52][4]{};
 for(int i=0;i<13;i++){pstart[i].mRequests=buffers[i];pend[i].mRequests=buffers[13+i];start[i].mRequests=buffers[26+i];end[i].mRequests=buffers[39+i];}
 CameraSwitcher ps{{pstart,pend}},os{{start,end}};
 CameraViewInfo pv{0,true},ov{1,false};CameraViewInfo* views[]{&pv,&ov};SceneCameraInfo scene{2,views};
 void* slots[2]{};CameraInputHolder inputs{slots,2};int resource=0,id=0;CameraTargetBase target,otherTarget;
 CameraTargetBase* targetViews[2]{};CameraTargetHolder targetHolder{2,targetViews,&resource,{&target}};
 CameraPoserSceneInfo sceneInfo{&inputs,&targetHolder};CameraPoserFlag flag;CameraPoser poser{"制限付きフォロー",&sceneInfo,&pv,&flag};CameraTicket ticket{&poser,&id,1};
 CameraPoseUpdater primary{true,&ticket,&pv,&ps},observer{false,nullptr,&ov,&os};CameraPoseUpdater* updaters[]{&primary,&observer};
 CameraDirector director{2,updaters,&scene,&inputs,&resource,&sceneInfo,&resource,&targetHolder,&resource};
 auto check=[&](){return checkObserverCameraPreflight(&director,true);};
 assert(checkObserverCameraPreflight(&director,false)==Result::UnsupportedBuild);
 assert(checkObserverCameraPreflight(nullptr,true)==Result::DirectorUnavailable);
 assert(check()==Result::Ready);
 director.mCountCameraPoseUpdaters=1;assert(check()==Result::ViewUnavailable);director.mCountCameraPoseUpdaters=2;
 views[1]=nullptr;assert(check()==Result::ViewUnavailable);views[1]=&ov;
 pv.isValid=false;assert(check()==Result::ViewUnavailable);pv.isValid=true;
 observer.mTicket=&ticket;assert(check()==Result::ViewInUse);observer.mTicket=nullptr;
 ov.isValid=true;assert(check()==Result::ViewInUse);ov.isValid=false;
 observer.mIsMainView=true;assert(check()==Result::ViewInUse);observer.mIsMainView=false;
 observer.mSwitcher=&ps;assert(check()==Result::SharedSwitcher);observer.mSwitcher=&os;
 os.mRequester.mStart=pstart;assert(check()==Result::SharedSwitcher);os.mRequester.mStart=start;
 inputs.mInputsSize=1;assert(check()==Result::InputUnavailable);inputs.mInputsSize=2;
 slots[1]=&resource;assert(check()==Result::InputInUse);slots[1]=nullptr;
 primary.mTicket=nullptr;assert(check()==Result::CameraUnavailable);primary.mTicket=&ticket;
 poser.mPoserName="other";assert(check()==Result::UnsupportedCamera);poser.mPoserName="制限付きフォロー";
 flag.isInvalidCollider=true;assert(check()==Result::CollisionUnavailable);flag.isInvalidCollider=false;
 ticket.mPriority=13;assert(check()==Result::InvalidPriority);ticket.mPriority=-1;assert(check()==Result::InvalidPriority);ticket.mPriority=1;
 sceneInfo.inputHolder=nullptr;assert(check()==Result::MissingResources);sceneInfo.inputHolder=&inputs;
 director.mTicketHolder=nullptr;assert(check()==Result::MissingResources);director.mTicketHolder=&resource;
 targetHolder.mViewTargetSize=1;assert(check()==Result::TargetUnavailable);targetHolder.mViewTargetSize=2;
 targetViews[1]=&otherTarget;assert(check()==Result::TargetMismatch);targetViews[1]=nullptr;
 targetHolder.mTargetArray.value=nullptr;assert(check()==Result::TargetUnavailable);targetHolder.mTargetArray.value=&target;
 start[6].mRequests=nullptr;assert(check()==Result::RequestQueueUnavailable);start[6].mRequests=buffers[32];
 start[3].mRequests=pstart[8].mRequests;assert(check()==Result::SharedSwitcher);start[3].mRequests=buffers[29];
 end[3].mRequests=start[8].mRequests;assert(check()==Result::SharedSwitcher);end[3].mRequests=buffers[42];
 start[1].mNumRequests=1;assert(check()==Result::RequestQueueInUse);start[1].mNumRequests=0;
 end[12].mNumRequests=4;assert(check()==Result::RequestQueueInUse);end[12].mNumRequests=0;
 assert(check()==Result::Ready);
 assert(!observer.mTicket && !observer.mIsMainView && !ov.isValid && slots[1]==nullptr);
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-camera-preflight-") as directory:
    directory = Path(directory)
    camera_dir = directory / "al" / "Library" / "Camera"
    camera_dir.mkdir(parents=True)
    (camera_dir / "stub.h").write_text(stub)
    names = ("CameraDirector", "CameraInputHolder", "CameraPoseUpdater", "CameraPoser", "CameraPoserFlag", "CameraPoserSceneInfo",
             "CameraSwitchRequestInfo", "CameraSwitcher", "CameraTargetHolder", "CameraTicket", "CameraViewInfo", "SceneCameraInfo")
    for name in names:
        (camera_dir / f"{name}.h").write_text('#include "stub.h"\n')
    cpp, executable = directory / "test.cpp", directory / "test"
    cpp.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined", "-I", str(directory),
                    "-I", str(root / "include"), str(cpp), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: observer preflight rejects occupied, inconsistent and unsupported camera state (ASan/UBSan)")
