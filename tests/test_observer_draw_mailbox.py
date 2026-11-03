#!/usr/bin/env python3
"""Check that observer snapshots are coherent across update/draw threads."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
view_stub = r'''
#pragma once
namespace sead {
struct Vector3f {float x=0,y=0,z=0;};
struct LookAtCamera {Vector3f mPos,mAt,mUp; void updateViewMatrix(){}};
}
namespace al {struct CameraViewInfo {const sead::LookAtCamera& lookAtCam;};}
'''
scene_stub = r'''
#pragma once
namespace al {struct CameraViewInfo;struct SceneCameraInfo {int mViewNumMax;CameraViewInfo** mViewArray;};}
'''
program = r'''
#include "camera/ObserverDrawMailbox.h"
#include <atomic>
#include <cassert>
#include <thread>
int main(){
 ObserverDrawMailbox mailbox;ObserverDrawMailbox::Snapshot out{};
 out.sequence=999;assert(!mailbox.tryRead(1,out) && out.sequence==999);
 assert(!mailbox.tryPublish({}));assert(!mailbox.tryRead(0,out));
 ObserverDrawMailbox::Snapshot first{1,1,{{1,2,3},{4,5,6},{7,8,9}}};
 assert(mailbox.tryPublish(first));assert(mailbox.tryRead(1,out) && out.sequence==1);
 assert(!mailbox.tryRead(2,out) && out.sequence==1);
 constexpr unsigned count=200000;std::atomic<bool> done=false;
 std::thread producer([&]{
  for(unsigned i=1;i<=count;++i){
   float v=float(i);ObserverDrawMailbox::Snapshot p{2,i,{{v,v+1,v+2},{v+3,v+4,v+5},{v+6,v+7,v+8}},v+9};
   while(!mailbox.tryPublish(p))std::this_thread::yield();
  }
  done.store(true,std::memory_order_release);
 });
 do {
  ObserverDrawMailbox::Snapshot p{};
  if(mailbox.tryRead(2,p)){
   float v=float(p.sequence);
   assert(p.generation==2 && p.pose.position.x==v && p.pose.position.y==v+1 && p.pose.position.z==v+2);
   assert(p.pose.target.x==v+3 && p.pose.target.y==v+4 && p.pose.target.z==v+5);
   assert(p.pose.up.x==v+6 && p.pose.up.y==v+7 && p.pose.up.z==v+8);
   assert(p.fovyDegree==v+9);
  }
 }while(!done.load(std::memory_order_acquire));
 producer.join();assert(mailbox.tryRead(2,out) && out.sequence==count);
 assert(!mailbox.tryRead(1,out) && out.sequence==count);
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-observer-mailbox-") as directory:
    directory = Path(directory)
    camera = directory / "al/Library/Camera"
    camera.mkdir(parents=True)
    (camera / "CameraViewInfo.h").write_text(view_stub)
    (camera / "SceneCameraInfo.h").write_text(scene_stub)
    test, executable = directory / "test.cpp", directory / "test"
    test.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined", "-pthread",
                    "-I", str(directory), "-I", str(root / "include"), str(test), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: nonblocking snapshot handoff rejects stale generations and preserves coherence (ASan/UBSan)")
