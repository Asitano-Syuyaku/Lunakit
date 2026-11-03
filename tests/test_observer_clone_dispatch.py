#!/usr/bin/env python3
"""Exercise the production clone-test dispatcher without calling game code."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/devgui/windows/WindowTASTools.cpp").read_text()
def extract_function(signature):
    start = source.index(signature)
    brace = source.index("{", start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == "{") - (source[end] == "}")
        end += 1
    return source[start:end]

functions = "\n".join(extract_function(signature) for signature in (
    "void ObserverCameraResearch::resetForScene(",
    "al::CameraTicket* ObserverCameraResearch::getPreparedClone(",
    "al::CameraTicket* ObserverCameraResearch::getPreparedPrivateClone(",
    "al::CameraTicket* ObserverCameraResearch::getPreparedPrivateCollisionClone(",
    "void ObserverCameraResearch::runCloneTest(",
    "static void* allocateObserverSceneMemory(",
    "void ObserverCameraResearch::runPrivateCloneTest(",
    "void ObserverCameraResearch::runPrivateCollisionCloneTest(",
))
program = r'''
#include "camera/ObserverCloneRequest.h"
#include "camera/ObserverPreparedClone.h"
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdarg>
#include <cstring>
#include <new>
#include <vector>
namespace al {struct CameraTicket {void* mPoser=nullptr;};}
struct Vector {int x=0,y=0,z=0;};
struct Matrix {int value=0;};
struct Camera {Vector mPos,mAt,mUp;Matrix matrix;const Matrix& getMatrix()const{return matrix;}};
struct Updater {al::CameraTicket* mTicket=nullptr;Camera mLookAtCamera;};
struct TicketHolder {int mNumTickets=0;al::CameraTicket* mDefaultTicket=nullptr;};
struct InputHolder {void* mDefaultInput=nullptr;std::uintptr_t slots[2]{};};
struct Collision {void* mActivePartsKeeper=nullptr;void* mRootOctree=nullptr;void* mCollisionPartsKeeperPtrArray=nullptr;
 void* mCollisionPartsFilterBase=nullptr;void* mTriangleFilterBase=nullptr;void* mStrikeArrowHitInfos=nullptr;void* mStrikeSphereHitInfos=nullptr;void* mStrikeDiskHitInfos=nullptr;};
struct SceneInfo {Collision* collisionDirector=nullptr;};
struct Director {Updater** mPoseUpdaters=nullptr;TicketHolder* mTicketHolder=nullptr;InputHolder* mInputHolder=nullptr;SceneInfo* mPoserSceneInfo=nullptr;};
namespace al {
struct Kit {Director* director=nullptr;Director* getCameraDirector(){return director;}};
struct Scene {bool mIsAlive=true;Kit* kit=nullptr;Kit* getLiveActorKit(){return kit;}};
}
struct STAS {bool running=false;static STAS* instance(){static STAS t;return &t;}bool isRunning(){return running;}};
struct WindowFreecam {bool mEnabled=false;};const char* windowNameFreecam="Freecam";
namespace sead { struct Heap; }
struct DevGuiManager {WindowFreecam camera;static DevGuiManager* instance(){static DevGuiManager d;return &d;}
 template<class T>T* getWindow(const char*){return static_cast<T*>(&camera);} sead::Heap* getHeap();};
namespace hk::ro {
struct Range {std::uintptr_t begin=0;std::size_t length=0;std::uintptr_t start()const{return begin;}std::size_t size()const{return length;}};
struct Module {bool supported=true;Range range;unsigned char buildId[16]{0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
 bool isVersion(const char*)const{return supported;}Range text()const{return range;}Range rodata()const{return range;}const unsigned char* getBuildId()const{return buildId;}};
Module module;const Module* getMainModule(){return &module;}
}
namespace sead {
struct Heap {std::size_t freeBytes=3*1024*1024,max=200*1024;std::size_t getFreeSize(){return freeBytes;}std::size_t getMaxAllocatableSize(int){return max;}
 void* tryAlloc(std::size_t,int){alignas(8) static unsigned char storage[32];return storage;} void free(void*){}};
Heap* activeHeap=nullptr;
struct ScopedCurrentHeapSetter {Heap* previous;explicit ScopedCurrentHeapSetter(Heap* h):previous(activeHeap){activeHeap=h;}~ScopedCurrentHeapSetter(){activeHeap=previous;}};
}
namespace al {sead::Heap heap;sead::Heap* getSceneHeap(){return &heap;}}
sead::Heap* DevGuiManager::getHeap(){return &al::heap;}
struct Logger {static void log(const char*,...) {}};
al::Scene* currentScene=nullptr;al::Scene* tryGetScene(){return currentScene;}
bool inStage=true;bool isInStageScene(al::Scene*){return inStage;}
enum class ObserverCameraPreflight {Ready,Failed};
ObserverCameraPreflight readiness=ObserverCameraPreflight::Ready;
ObserverCameraPreflight checkObserverCameraPreflight(Director* d,bool){return d?readiness:ObserverCameraPreflight::Failed;}
using ObserverNativeCameraCreate=void(*)();
enum class ObserverCameraCloneStatus {Created};
struct CloneResult {ObserverCameraCloneStatus status=ObserverCameraCloneStatus::Created;al::CameraTicket* ticket=nullptr;};int cloneCalls=0;al::CameraTicket fakeClone;bool modifyRegistry=false;
CloneResult createObserverCameraClone(Director* director,bool,ObserverNativeCameraCreate create){assert(create && sead::activeHeap==&al::heap);++cloneCalls;if(modifyRegistry)++director->mTicketHolder->mNumTickets;return {ObserverCameraCloneStatus::Created,&fakeClone};}
using s32=int;
namespace ObserverPrivateInput {std::uintptr_t slotBits(const InputHolder& h,int i){return h.slots[i];}}
enum class ObserverPrivateNativeStatus {Ready,Failed};struct ObserverPrivateNativeFunctions {};
bool nativeReady=true;
ObserverPrivateNativeStatus resolveObserverPrivateNative(const unsigned char*,std::size_t,bool,const unsigned char*,std::size_t,ObserverPrivateNativeFunctions&){return nativeReady?ObserverPrivateNativeStatus::Ready:ObserverPrivateNativeStatus::Failed;}
enum class ObserverPrivateCloneStatus {Created,MissingData};enum class ObserverPrivateInputStatus {Installed};
enum class ObserverPrivateCloneStage {Allocate};
void logPrivateCloneProgress(ObserverPrivateCloneStage){}
struct PrivateResult {ObserverPrivateCloneStatus status=ObserverPrivateCloneStatus::MissingData;ObserverPrivateInputStatus inputStatus=ObserverPrivateInputStatus::Installed;
 ObserverCameraCloneStatus cloneStatus=ObserverCameraCloneStatus::Created;al::CameraTicket* ticket=nullptr;};
using ObserverPrivateCloneResult=PrivateResult;
int privateCalls=0;bool modifyPrivateInput=false;al::CameraTicket fakePrivateClone;
PrivateResult createObserverPrivateClone(Director* d,const ObserverPrivateNativeFunctions&,void*(*alloc)(void*,std::size_t,std::size_t),void* context,void(*progress)(ObserverPrivateCloneStage),Collision* =nullptr){
 assert(sead::activeHeap==&al::heap && context==&al::heap && alloc(context,16,8) && progress);++privateCalls;
 if(modifyPrivateInput)++d->mInputHolder->slots[0];return {ObserverPrivateCloneStatus::Created,ObserverPrivateInputStatus::Installed,ObserverCameraCloneStatus::Created,&fakePrivateClone};}
enum class ObserverPrivateCollisionNativeStatus {Ready,Failed};struct ObserverPrivateCollisionNativeFunctions {};
namespace ObserverPrivateCollisionNative {bool ready=true;ObserverPrivateCollisionNativeStatus resolve(const unsigned char*,std::size_t,bool,const unsigned char*,std::size_t,ObserverPrivateCollisionNativeFunctions&){return ready?ObserverPrivateCollisionNativeStatus::Ready:ObserverPrivateCollisionNativeStatus::Failed;}}
enum class ObserverPrivateCollisionStatus {Created,Failed};enum class ObserverPrivateCollisionStage {Allocate};
void logPrivateCollisionProgress(ObserverPrivateCollisionStage){}
struct PrivateCollisionResult {ObserverPrivateCollisionStatus status;Collision* collision;};Collision fakePrivateCollision;int collisionCalls=0;bool modifyCollision=false;
PrivateCollisionResult createObserverPrivateCollision(Collision* original,const ObserverPrivateCollisionNativeFunctions&,void*(*alloc)(void*,std::size_t,std::size_t),void* context,void(*progress)(ObserverPrivateCollisionStage)){
 assert(sead::activeHeap==&al::heap && context==&al::heap && alloc(context,16,8) && progress);++collisionCalls;
 if(modifyCollision)original->mTriangleFilterBase=original;return {ObserverPrivateCollisionStatus::Created,&fakePrivateCollision};}
enum class ObserverPrivateColliderStatus {Matched,MissingData,Failed};
bool colliderMatches=true;
bool isObserverSceneHeapRange(void*,const void*,std::size_t){return true;}
struct ObserverArrowScratch { explicit ObserverArrowScratch(const void*) {} };
namespace ObserverEmptyArrowProbe {
enum class Status {Passed,MissingData,NativeMismatch,AllocationFailed,RestoreFailed,QueryFailed};
struct Functions {}; bool ready=true; Status outcome=Status::Passed; int calls=0;
bool resolve(const unsigned char*,bool,const unsigned char*,std::size_t,Functions&){return ready;}
Status run(Collision*,Collision*,const Functions&,ObserverArrowScratch&,std::uintptr_t,std::uintptr_t,
           bool(*)(void*,const void*,std::size_t),void*,void(*)(int)){++calls;return outcome;}
}
void logEmptyArrowProgress(int){}
namespace ObserverSyntheticTriangleProbe {
enum class Status {Passed,NativeMismatch,UnexpectedMiss}; bool ready=true; Status outcome=Status::Passed; int calls=0;
void* resolve(const unsigned char*,bool,const unsigned char*,std::size_t,const unsigned char*,std::size_t){return ready?reinterpret_cast<void*>(1):nullptr;}
Status run(void* fn,void(*)(int)){++calls;return fn?outcome:Status::NativeMismatch;}
}
void logSyntheticTriangleProgress(int){}
namespace ObserverSyntheticKclProbe {
enum class Status {Passed,NativeMismatch,AllocationFailed,HitMismatch}; bool ready=true; Status outcome=Status::Passed; int calls=0;
void* resolve(const unsigned char*,bool,const unsigned char*,std::size_t,const unsigned char*,std::size_t){return ready?reinterpret_cast<void*>(1):nullptr;}
Status run(void* fn,ObserverArrowScratch&,const void*,void(*)(int)){++calls;return fn?outcome:Status::NativeMismatch;}
}
void logSyntheticKclProgress(int){}
ObserverPrivateColliderStatus checkObserverPrivateCollider(const void*,const void* director,std::uintptr_t, bool(*)(void*,const void*,std::size_t),void*){
 assert(director==&fakePrivateCollision);return colliderMatches?ObserverPrivateColliderStatus::Matched:ObserverPrivateColliderStatus::Failed;}
ObserverCloneRequest sObserverCloneRequest;
ObserverCloneRequest sObserverPrivateCloneRequest;
ObserverCloneRequest sObserverPrivateCollisionCloneRequest;
ObserverPreparedClone sObserverClone;
ObserverPreparedClone sObserverPrivateClone;
ObserverPreparedClone sObserverPrivateCollisionClone;
namespace ObserverCameraResearch {void resetForScene(al::Scene*);al::CameraTicket* getPreparedClone(al::Scene*);al::CameraTicket* getPreparedPrivateClone(al::Scene*);
 al::CameraTicket* getPreparedPrivateCollisionClone(al::Scene*);void runCloneTest(al::Scene*);void runPrivateCloneTest(al::Scene*);void runPrivateCollisionCloneTest(al::Scene*);}
'''
program += functions + "\n"
program += r'''
int main(){
 constexpr std::size_t offset=0x831860;
 const unsigned char expected[]={0xff,0xc3,0x01,0xd1,0xfa,0x67,0x02,0xa9,0xf8,0x5f,0x03,0xa9,0xf6,0x57,0x04,0xa9};
 std::vector<unsigned char> text(offset+sizeof(expected));
 std::memcpy(text.data()+offset,expected,sizeof(expected));hk::ro::module.range={reinterpret_cast<std::uintptr_t>(text.data()),text.size()};
 al::CameraTicket ticket;Updater updater;updater.mTicket=&ticket;Updater* updaters[]{&updater};TicketHolder holder{3,&ticket};
 InputHolder inputs;Collision originalCollision;originalCollision.mActivePartsKeeper=&originalCollision;originalCollision.mRootOctree=&originalCollision;
 originalCollision.mCollisionPartsKeeperPtrArray=&originalCollision;originalCollision.mStrikeArrowHitInfos=&originalCollision;
 originalCollision.mStrikeSphereHitInfos=&originalCollision;originalCollision.mStrikeDiskHitInfos=&originalCollision;
 SceneInfo sceneInfo{&originalCollision};Director director{updaters,&holder,&inputs,&sceneInfo};al::Kit kit{&director};al::Scene scene{true,&kit};currentScene=&scene;
 ObserverCameraResearch::resetForScene(&scene);
 STAS::instance()->running=true;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);
 STAS::instance()->running=false;hk::ro::module.supported=false;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);hk::ro::module.supported=true;
 DevGuiManager::instance()->camera.mEnabled=true;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);DevGuiManager::instance()->camera.mEnabled=false;
 hk::ro::module.buildId[0]=0;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);hk::ro::module.buildId[0]=0x3c;
 text[offset]=0;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);text[offset]=expected[0];
 al::heap.freeBytes=1;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);al::heap.freeBytes=3*1024*1024;
 al::heap.max=1;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);al::heap.max=200*1024;
 readiness=ObserverCameraPreflight::Failed;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);readiness=ObserverCameraPreflight::Ready;
 modifyRegistry=true;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);
 assert(cloneCalls==1 && !ObserverCameraResearch::getPreparedClone(&scene));modifyRegistry=false;holder.mNumTickets=3;sObserverCloneRequest.resetForScene(&scene);
 assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);
 assert(cloneCalls==2 && sead::activeHeap==nullptr && !sObserverCloneRequest.request(&scene));
 assert(ObserverCameraResearch::getPreparedClone(&scene)==&fakeClone);
 scene.mIsAlive=false;assert(!ObserverCameraResearch::getPreparedClone(&scene));scene.mIsAlive=true;
 currentScene=nullptr;assert(!ObserverCameraResearch::getPreparedClone(&scene));currentScene=&scene;
 inStage=false;assert(!ObserverCameraResearch::getPreparedClone(&scene));inStage=true;
 ObserverCameraResearch::resetForScene(&scene);assert(!ObserverCameraResearch::getPreparedClone(&scene));
 assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==3);
 STAS::instance()->running=true;assert(sObserverPrivateCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCloneTest(&scene);assert(privateCalls==0);
 STAS::instance()->running=false;nativeReady=false;assert(sObserverPrivateCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCloneTest(&scene);assert(privateCalls==0);nativeReady=true;
 DevGuiManager::instance()->camera.mEnabled=true;assert(sObserverPrivateCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCloneTest(&scene);assert(privateCalls==0);DevGuiManager::instance()->camera.mEnabled=false;
 al::heap.freeBytes=1;assert(sObserverPrivateCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCloneTest(&scene);assert(privateCalls==0);al::heap.freeBytes=3*1024*1024;
 modifyPrivateInput=true;assert(sObserverPrivateCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCloneTest(&scene);
 assert(privateCalls==1 && !ObserverCameraResearch::getPreparedPrivateClone(&scene));modifyPrivateInput=false;inputs.slots[0]=0;sObserverPrivateCloneRequest.resetForScene(&scene);
 assert(sObserverPrivateCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCloneTest(&scene);
 assert(privateCalls==2 && ObserverCameraResearch::getPreparedPrivateClone(&scene)==&fakePrivateClone && !sObserverPrivateCloneRequest.request(&scene));
 currentScene=nullptr;assert(!ObserverCameraResearch::getPreparedPrivateClone(&scene));currentScene=&scene;
 ObserverCameraResearch::resetForScene(&scene);assert(!ObserverCameraResearch::getPreparedPrivateClone(&scene));
 STAS::instance()->running=true;assert(sObserverPrivateCollisionCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCollisionCloneTest(&scene);assert(!collisionCalls);
 STAS::instance()->running=false;ObserverPrivateCollisionNative::ready=false;assert(sObserverPrivateCollisionCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCollisionCloneTest(&scene);assert(!collisionCalls);ObserverPrivateCollisionNative::ready=true;
 int triangleBefore=ObserverSyntheticTriangleProbe::calls;readiness=ObserverCameraPreflight::Failed;
 assert(sObserverPrivateCollisionCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCollisionCloneTest(&scene);
 assert(ObserverSyntheticTriangleProbe::calls==triangleBefore+1 && !collisionCalls);readiness=ObserverCameraPreflight::Ready;
 al::heap.freeBytes=2*1024*1024;assert(sObserverPrivateCollisionCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCollisionCloneTest(&scene);assert(!collisionCalls);al::heap.freeBytes=3*1024*1024;
 modifyCollision=true;assert(sObserverPrivateCollisionCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCollisionCloneTest(&scene);
 assert(collisionCalls==1 && !ObserverCameraResearch::getPreparedPrivateCollisionClone(&scene));modifyCollision=false;originalCollision.mTriangleFilterBase=nullptr;sObserverPrivateCollisionCloneRequest.resetForScene(&scene);
 colliderMatches=false;assert(sObserverPrivateCollisionCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCollisionCloneTest(&scene);
 assert(collisionCalls==2 && !ObserverCameraResearch::getPreparedPrivateCollisionClone(&scene));colliderMatches=true;sObserverPrivateCollisionCloneRequest.resetForScene(&scene);
 assert(sObserverPrivateCollisionCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCollisionCloneTest(&scene);
 assert(collisionCalls==3 && ObserverCameraResearch::getPreparedPrivateCollisionClone(&scene)==&fakePrivateClone && !sObserverPrivateCollisionCloneRequest.request(&scene));
 ObserverCameraResearch::resetForScene(&scene);assert(!ObserverCameraResearch::getPreparedPrivateCollisionClone(&scene));
 ObserverEmptyArrowProbe::outcome=ObserverEmptyArrowProbe::Status::RestoreFailed;int before=privateCalls;
 assert(sObserverPrivateCollisionCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCollisionCloneTest(&scene);
 assert(privateCalls==before && !ObserverCameraResearch::getPreparedPrivateCollisionClone(&scene));
 ObserverEmptyArrowProbe::outcome=ObserverEmptyArrowProbe::Status::Passed;sObserverPrivateCollisionCloneRequest.resetForScene(&scene);
 ObserverSyntheticTriangleProbe::outcome=ObserverSyntheticTriangleProbe::Status::UnexpectedMiss;
 assert(sObserverPrivateCollisionCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCollisionCloneTest(&scene);
 assert(!ObserverCameraResearch::getPreparedPrivateCollisionClone(&scene));
 ObserverSyntheticTriangleProbe::outcome=ObserverSyntheticTriangleProbe::Status::Passed;sObserverPrivateCollisionCloneRequest.resetForScene(&scene);
 ObserverSyntheticKclProbe::outcome=ObserverSyntheticKclProbe::Status::HitMismatch;
 assert(sObserverPrivateCollisionCloneRequest.request(&scene));ObserverCameraResearch::runPrivateCollisionCloneTest(&scene);
 assert(!ObserverCameraResearch::getPreparedPrivateCollisionClone(&scene));
}
'''
with tempfile.TemporaryDirectory(prefix="lunakit-clone-dispatch-") as directory:
    directory = Path(directory)
    cpp, executable = directory / "test.cpp", directory / "test"
    cpp.write_text(program)
    subprocess.run(["clang++", "-std=c++20", "-g", "-fsanitize=address,undefined", "-I", str(root / "include"),
                    str(cpp), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
print("PASS: clone dispatcher rejects unsafe state, checks native bytes and allocates once per scene (ASan/UBSan)")
