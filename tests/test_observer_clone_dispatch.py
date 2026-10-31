#!/usr/bin/env python3
"""Exercise the production clone-test dispatcher without calling game code."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/devgui/windows/WindowTASTools.cpp").read_text()
start = source.index("void ObserverCameraResearch::runCloneTest(")
brace = source.index("{", start)
end, depth = brace + 1, 1
while depth:
    depth += (source[end] == "{") - (source[end] == "}")
    end += 1
function = source[start:end]
program = r'''
#include "camera/ObserverCloneRequest.h"
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdarg>
#include <cstring>
#include <vector>
struct Vector {int x=0,y=0,z=0;};
struct Matrix {int value=0;};
struct Camera {Vector mPos,mAt,mUp;Matrix matrix;const Matrix& getMatrix()const{return matrix;}};
struct Updater {int* mTicket=nullptr;Camera mLookAtCamera;};
struct TicketHolder {int mNumTickets=0;int* mDefaultTicket=nullptr;};
struct Director {Updater** mPoseUpdaters=nullptr;TicketHolder* mTicketHolder=nullptr;};
namespace al {
struct Kit {Director* director=nullptr;Director* getCameraDirector(){return director;}};
struct Scene {bool mIsAlive=true;Kit* kit=nullptr;Kit* getLiveActorKit(){return kit;}};
}
struct STAS {bool running=false;static STAS* instance(){static STAS t;return &t;}bool isRunning(){return running;}};
struct WindowFreecam {bool mEnabled=false;};const char* windowNameFreecam="Freecam";
struct DevGuiManager {WindowFreecam camera;static DevGuiManager* instance(){static DevGuiManager d;return &d;}
 template<class T>T* getWindow(const char*){return static_cast<T*>(&camera);}};
namespace hk::ro {
struct Range {std::uintptr_t begin=0;std::size_t length=0;std::uintptr_t start()const{return begin;}std::size_t size()const{return length;}};
struct Module {bool supported=true;Range range;unsigned char buildId[16]{0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
 bool isVersion(const char*)const{return supported;}Range text()const{return range;}const unsigned char* getBuildId()const{return buildId;}};
Module module;const Module* getMainModule(){return &module;}
}
namespace sead {
struct Heap {std::size_t free=3*1024*1024,max=200*1024;std::size_t getFreeSize(){return free;}std::size_t getMaxAllocatableSize(int){return max;}};
Heap* activeHeap=nullptr;
struct ScopedCurrentHeapSetter {Heap* previous;explicit ScopedCurrentHeapSetter(Heap* h):previous(activeHeap){activeHeap=h;}~ScopedCurrentHeapSetter(){activeHeap=previous;}};
}
namespace al {sead::Heap heap;sead::Heap* getSceneHeap(){return &heap;}}
struct Logger {static void log(const char*,...) {}};
al::Scene* currentScene=nullptr;al::Scene* tryGetScene(){return currentScene;}
bool inStage=true;bool isInStageScene(al::Scene*){return inStage;}
enum class ObserverCameraPreflight {Ready,Failed};
ObserverCameraPreflight readiness=ObserverCameraPreflight::Ready;
ObserverCameraPreflight checkObserverCameraPreflight(Director* d,bool){return d?readiness:ObserverCameraPreflight::Failed;}
using ObserverNativeCameraCreate=void(*)();
struct CloneResult {int status=0;};int cloneCalls=0;
CloneResult createObserverCameraClone(Director*,bool,ObserverNativeCameraCreate create){assert(create && sead::activeHeap==&al::heap);++cloneCalls;return {};}
ObserverCloneRequest sObserverCloneRequest;
namespace ObserverCameraResearch {void runCloneTest(al::Scene*);}
'''
program += function + "\n"
program += r'''
int main(){
 constexpr std::size_t offset=0x831860;
 const unsigned char expected[]={0xff,0xc3,0x01,0xd1,0xfa,0x67,0x02,0xa9,0xf8,0x5f,0x03,0xa9,0xf6,0x57,0x04,0xa9};
 std::vector<unsigned char> text(offset+sizeof(expected));
 std::memcpy(text.data()+offset,expected,sizeof(expected));hk::ro::module.range={reinterpret_cast<std::uintptr_t>(text.data()),text.size()};
 int ticket=0;Updater updater;updater.mTicket=&ticket;Updater* updaters[]{&updater};TicketHolder holder{3,&ticket};
 Director director{updaters,&holder};al::Kit kit{&director};al::Scene scene{true,&kit};currentScene=&scene;
 STAS::instance()->running=true;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);
 STAS::instance()->running=false;hk::ro::module.supported=false;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);hk::ro::module.supported=true;
 DevGuiManager::instance()->camera.mEnabled=true;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);DevGuiManager::instance()->camera.mEnabled=false;
 hk::ro::module.buildId[0]=0;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);hk::ro::module.buildId[0]=0x3c;
 text[offset]=0;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);text[offset]=expected[0];
 al::heap.free=1;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);al::heap.free=3*1024*1024;
 al::heap.max=1;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);al::heap.max=200*1024;
 readiness=ObserverCameraPreflight::Failed;assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==0);readiness=ObserverCameraPreflight::Ready;
 assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);
 assert(cloneCalls==1 && sead::activeHeap==nullptr && !sObserverCloneRequest.request(&scene));
 sObserverCloneRequest.resetForScene();assert(sObserverCloneRequest.request(&scene));ObserverCameraResearch::runCloneTest(&scene);assert(cloneCalls==2);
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
