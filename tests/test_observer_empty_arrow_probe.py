#!/usr/bin/env python3
"""Exercise private empty native-query dispatch and rejection with game doubles."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
stub = r'''
#pragma once
#include <cstdint>
namespace sead {
struct Vector3f { float x, y, z; };
template <typename T> struct PtrArray {
    std::int32_t mPtrNum=0, mPtrNumMax=0; void** mPtrs=nullptr;
    int size() const { return mPtrNum; } int capacity() const { return mPtrNumMax; }
};
}
namespace al {
struct CollisionParts {}; struct ArrowHitInfo {};
struct CollisionDirector {
    void* mActivePartsKeeper=nullptr; void* mRootOctree=nullptr;
    void* mCollisionPartsKeeperPtrArray=nullptr;
    void* mCollisionPartsFilterBase=nullptr; void* mTriangleFilterBase=nullptr;
    sead::PtrArray<ArrowHitInfo>* mStrikeArrowHitInfos=nullptr;
};
}
'''
program = r'''
#include "camera/ObserverEmptyArrowProbe.h"
#include <cassert>
#include <cstdint>
using namespace ObserverEmptyArrowProbe;
struct Keeper { std::uintptr_t* vptr; void* array; };
int selectCount=0, queryCount=0, restoreCount=0; bool selectWorks=true, queryWorks=true, restoreWorks=true;
void select(al::CollisionDirector* d, Array* a) {
    ++selectCount;
    if (selectWorks) { static_cast<Keeper*>(d->mCollisionPartsKeeperPtrArray)->array=a; d->mActivePartsKeeper=d->mCollisionPartsKeeperPtrArray; }
}
void restore(al::CollisionDirector* d) { ++restoreCount; if (restoreWorks) d->mActivePartsKeeper=d->mRootOctree; }
std::int32_t query(al::CollisionDirector* d, const sead::Vector3f&, const sead::Vector3f&) {
    ++queryCount; auto* a=static_cast<Array*>(static_cast<Keeper*>(d->mCollisionPartsKeeperPtrArray)->array);
    assert(a && a->size()==0); return queryWorks ? 0 : 1;
}
bool readable(void*, const void* p, std::size_t) { return p != nullptr; }
int main() {
    std::uintptr_t table[8]{}; table[7]=reinterpret_cast<std::uintptr_t>(&query);
    Keeper keeper{table,nullptr}, otherKeeper{table,nullptr}; int root=0, otherRoot=0;
    sead::PtrArray<al::ArrowHitInfo> holder, otherHolder; holder.mPtrNumMax=512; otherHolder.mPtrNumMax=512;
    al::CollisionDirector d, original;
    d.mRootOctree=&root; d.mActivePartsKeeper=&root; d.mCollisionPartsKeeperPtrArray=&keeper; d.mStrikeArrowHitInfos=&holder;
    original.mRootOctree=&otherRoot; original.mActivePartsKeeper=&otherRoot;
    original.mCollisionPartsKeeperPtrArray=&otherKeeper; original.mStrikeArrowHitInfos=&otherHolder;
    ObserverArrowScratch scratch(&holder); Functions f{select,restore,query};
    auto runOne=[&] { return run(&original,&d,f,scratch,reinterpret_cast<std::uintptr_t>(table),
                                 reinterpret_cast<std::uintptr_t>(&query),readable,nullptr); };
    assert(runOne()==Status::Passed && selectCount==1 && queryCount==2 && restoreCount==1);
    assert(d.mActivePartsKeeper==&root && keeper.array==nullptr && holder.size()==0);
    d.mRootOctree=original.mRootOctree; assert(runOne()==Status::InvalidPrivateState && queryCount==2); d.mRootOctree=&root;
    d.mStrikeArrowHitInfos=original.mStrikeArrowHitInfos; assert(runOne()==Status::InvalidPrivateState && queryCount==2); d.mStrikeArrowHitInfos=&holder;
    holder.mPtrNum=512; assert(runOne()==Status::InvalidPrivateState && queryCount==2); holder.mPtrNum=0;
    table[7]=0; assert(runOne()==Status::UnexpectedKeeper && queryCount==2); table[7]=reinterpret_cast<std::uintptr_t>(&query);
    keeper.array=&root; assert(runOne()==Status::UnexpectedKeeper && queryCount==2); keeper.array=nullptr;
    selectWorks=false; assert(runOne()==Status::SelectionFailed && queryCount==2 && keeper.array==nullptr); selectWorks=true;
    queryWorks=false; assert(runOne()==Status::QueryFailed && keeper.array==nullptr); queryWorks=true;
    restoreWorks=false; assert(runOne()==Status::RestoreFailed && keeper.array==nullptr); restoreWorks=true; d.mActivePartsKeeper=&root;
    ObserverArrowScratch wrongScratch(&otherHolder);
    assert(run(&original,&d,f,wrongScratch,reinterpret_cast<std::uintptr_t>(table),
               reinterpret_cast<std::uintptr_t>(&query),readable,nullptr)==Status::GuardRejected);
    Functions unresolved;
    unsigned char badId[16]{}, bytes[4]{};
    assert(!resolve(badId,true,bytes,sizeof(bytes),unresolved) && !unresolved.query);
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-empty-arrow-") as directory:
    directory = Path(directory)
    path = directory / "al/Library/Collision"
    path.mkdir(parents=True)
    (path / "CollisionDirector.h").write_text(stub)
    source, executable = directory / "test.cpp", directory / "test"
    source.write_text(program)
    subprocess.run(["clang++", "-std=c++17", "-g", "-fsanitize=address,undefined",
                    "-I", str(directory), "-I", str(root / "include"), str(source), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: empty private Arrow query dispatch, rejection, cleanup and isolation (ASan/UBSan)")
