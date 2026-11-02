#!/usr/bin/env python3
"""Test inactive private collision-object construction with native-shaped doubles."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
stub = r'''
#pragma once
using s32=int;
namespace al {
struct ExecuteDirector {int mRequestCount=0,mUpdateTableCount=0;void* mUpdateTables=nullptr;int mDrawTableCount=0;void* mDrawTables=nullptr;void* mRequestKeeper=nullptr;};
struct CollisionDirector {void* mActivePartsKeeper=nullptr;void* mRootOctree=nullptr;void* mCollisionPartsKeeperPtrArray=nullptr;
 void* mCollisionPartsFilterBase=nullptr;void* mTriangleFilterBase=nullptr;void* mStrikeArrowHitInfos=nullptr;
 void* mStrikeSphereHitInfos=nullptr;void* mStrikeDiskHitInfos=nullptr;void* mSphereHitArray=nullptr;void* mDiskHitArray=nullptr;};
}
using ObserverNativeExecuteDirectorCtor=void(*)(al::ExecuteDirector*,s32);
using ObserverNativeCollisionDirectorCtor=void(*)(al::CollisionDirector*,al::ExecuteDirector*);
struct ObserverPrivateCollisionNativeFunctions {ObserverNativeExecuteDirectorCtor executeCtor=nullptr;ObserverNativeCollisionDirectorCtor collisionCtor=nullptr;};
'''
program = r'''
#include "camera/ObserverPrivateCollision.h"
#include <cassert>
#include <cstdlib>
#include <new>
#include <vector>
using namespace al;
struct Arena {std::vector<void*> blocks;int calls=0,failAt=0;bool overlap=false;~Arena(){for(void* p:blocks)std::free(p);}};
void* allocate(void* ctx,size_t n,size_t){auto& a=*static_cast<Arena*>(ctx);++a.calls;if(a.calls==a.failAt)return nullptr;
 if(a.overlap && !a.blocks.empty())return a.blocks.front();void* p=std::malloc(n);a.blocks.push_back(p);return p;}
int calls=0,storage[16]{};bool badExec=false,shared=false;
void executeCtor(ExecuteDirector* e,int n){assert(n==0);++calls;::new(e) ExecuteDirector{};if(badExec)e->mUpdateTableCount=1;}
void collisionCtor(CollisionDirector* c,ExecuteDirector* e){assert(e && !e->mUpdateTableCount && !e->mDrawTableCount);++calls;::new(c) CollisionDirector{};
 c->mActivePartsKeeper=c->mRootOctree=&storage[0];c->mCollisionPartsKeeperPtrArray=&storage[1];
 c->mStrikeArrowHitInfos=&storage[2];c->mStrikeSphereHitInfos=&storage[3];c->mStrikeDiskHitInfos=&storage[4];
 c->mSphereHitArray=&storage[5];c->mDiskHitArray=shared?&storage[15]:&storage[6];}
std::vector<ObserverPrivateCollisionStage> stages;
void progress(ObserverPrivateCollisionStage s){stages.push_back(s);}
int main(){
 CollisionDirector original;original.mRootOctree=&storage[10];original.mCollisionPartsKeeperPtrArray=&storage[11];
 original.mStrikeArrowHitInfos=&storage[12];original.mStrikeSphereHitInfos=&storage[13];original.mStrikeDiskHitInfos=&storage[14];
 original.mSphereHitArray=&storage[9];original.mDiskHitArray=&storage[15];
 ObserverPrivateCollisionNativeFunctions native{executeCtor,collisionCtor};using S=ObserverPrivateCollisionStatus;
 {Arena a;assert(createObserverPrivateCollision(nullptr,native,allocate,&a).status==S::MissingData && !a.calls);}
 {Arena a;a.failAt=2;assert(createObserverPrivateCollision(&original,native,allocate,&a,progress).status==S::AllocationFailed && !calls);
  assert(stages.size()==1 && stages[0]==ObserverPrivateCollisionStage::Allocate);stages.clear();}
 {Arena a;a.overlap=true;assert(createObserverPrivateCollision(&original,native,allocate,&a).status==S::InvalidStorage && !calls);}
 {Arena a;badExec=true;auto r=createObserverPrivateCollision(&original,native,allocate,&a);assert(r.status==S::UnexpectedExecutor && calls==1);badExec=false;}
 {Arena a;shared=true;auto r=createObserverPrivateCollision(&original,native,allocate,&a);assert(r.status==S::UnexpectedCollision && calls==3);shared=false;}
 {Arena a;auto r=createObserverPrivateCollision(&original,native,allocate,&a,progress);assert(r.status==S::Created && calls==5);
  assert(r.executor && r.collision && r.collision->mRootOctree!=original.mRootOctree);
  assert(original.mRootOctree==&storage[10] && original.mStrikeArrowHitInfos==&storage[12]);
  const std::vector<ObserverPrivateCollisionStage> expected{ObserverPrivateCollisionStage::Allocate,ObserverPrivateCollisionStage::ExecutorCtor,
   ObserverPrivateCollisionStage::CollisionCtor,ObserverPrivateCollisionStage::Finished};assert(stages==expected);}
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-observer-private-collision-") as directory:
    directory = Path(directory)
    (directory / "camera").mkdir()
    (directory / "camera/ObserverPrivateCollisionNative.h").write_text(stub)
    source, executable = directory / "test.cpp", directory / "test"
    source.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: inactive private collision construction rejects shared state (ASan/UBSan)")
