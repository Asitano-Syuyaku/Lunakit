#!/usr/bin/env python3
"""Exercise extracted observer control paths with host stubs (ASan/UBSan)."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
camera = (ROOT / 'src/camera/ObserverCamera.cpp').read_text()
main = (ROOT / 'src/main.cpp').read_text()
save = (ROOT / 'src/devgui/savedata/DevGuiSaveData.cpp').read_text()
window = (ROOT / 'src/devgui/windows/WindowTASTools.cpp').read_text()

def method(source, signature):
    start = source.index(signature)
    pos = source.index('{', start)
    end, depth = pos + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]

def check(name, program):
    with tempfile.TemporaryDirectory(prefix='observer-native-first-') as tmp:
        cpp, exe = Path(tmp) / 'test.cpp', Path(tmp) / 'test'
        cpp.write_text(program)
        subprocess.run(['clang++', '-std=c++20', '-g', '-fsanitize=address,undefined', '-I', str(ROOT / 'include'), str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    print('PASS:', name, flush=True)

update = method(camera, 'void update(al::Scene* scene)')
start = update.index('    sead::Vector2f stick;')
end = update.index('    if (epoch != sEpoch.load', update.index('    const auto activeTicket'))
branch = update[start:end]
check('C3 native first, fallback, readiness and collision hold', r'''
#include <cassert>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <string>
#include "camera/ObserverFollow.h"
namespace sead {struct Vector2f {float x=0,y=0;};struct Vector3f {float x=0,y=0,z=0;};Vector3f operator-(Vector3f a,Vector3f b){return {a.x-b.x,a.y-b.y,a.z-b.z};}}
ObserverFollow::Vec value(sead::Vector3f x){return {x.x,x.y,x.z};}sead::Vector3f vector(ObserverFollow::Vec x){return {x.x,x.y,x.z};}
struct ObserverDrawPose {sead::Vector3f position,target,up;};
struct ObserverCameraInput {struct Sample {sead::Vector2f rightStick;bool zoomIn=false,zoomOut=false,resetRight=false;};void calcInputStick(sead::Vector2f* x){*x={.5f,-.5f};}bool isHoldSnapShotZoomIn(){return true;}bool isHoldSnapShotZoomOut(){return false;}bool isTriggerReset(){return false;}} sInput;
ObserverFollow::State sFollow;ObserverFollow::ReadyGate sReady;ObserverDrawPose sLastPose{{0,200,400},{0,100,0},{0,1,0}};bool sLastPoseValid=true;float sLastFovy=50;std::uintptr_t sNativeActiveTicket=9;unsigned sCollisionHold=1;std::atomic<unsigned long> sEpoch{1};
struct Updater {struct {sead::Vector3f mPos{0,200,400},mAt{0,100,0},mUp{0,1,0};}mLookAtCamera;float mFovyDegree=45;};Updater updaterValue;Updater* updater=&updaterValue;struct Player{} playerValue;Player* player=&playerValue;int directorValue;int* director=&directorValue;
namespace al {sead::Vector3f getTrans(Player*){return {0,0,0};}}
float sensitivity(){return 1;}enum class Status {Camera,Scene,Waiting,Following,Collision};std::atomic<Status> sStatus{Status::Following};void passthrough(Status){sNativeActiveTicket=0;}void setStatus(Status){}
''' + method(camera, 'void collisionUnavailable()') + r'''
std::string events;bool nativeResult=false;int failArrow=0;int arrowCalls=0;bool arrow(Player*,sead::Vector3f,sead::Vector3f,bool& hit,float& dist){events+='A';++arrowCalls;hit=false;dist=0;return arrowCalls!=failArrow;}
bool updateNative(int*,Player*,const ObserverCameraInput::Sample& i,bool reset,bool demo,const ObserverDrawPose& shown,float f,ObserverDrawPose& out,float& fovy,std::uintptr_t& ticket){events+='N';assert(i.rightStick.x==.5f && i.rightStick.y==-.5f && i.zoomIn && !i.zoomOut && !reset && !demo && shown.position.z==400 && f==50);out=shown;fovy=50;ticket=77;return nativeResult;}
long long tasFrame(){return 1;}void output(const char*){}
void run(){auto epoch=1ul;bool demo=false;
''' + branch + r'''
}
void setup(unsigned ready,bool result,int fail=0){sReady.consecutive=ready;sNativeActiveTicket=9;sCollisionHold=1;sStatus=Status::Following;sFollow.initialized=false;nativeResult=result;failArrow=fail;arrowCalls=0;events.clear();}
int main(){setup(10,true);run();assert(events=="N" && sNativeActiveTicket==77 && !sCollisionHold && !sFollow.initialized);
 setup(10,false);run();assert(events=="NAA" && sNativeActiveTicket==0);
 setup(9,true);run();assert(events=="AAN" && sNativeActiveTicket==77);
 setup(10,false,1);run();assert(events=="NA" && sNativeActiveTicket==9 && sCollisionHold==2);events.clear();arrowCalls=0;run();assert(events=="NA" && sNativeActiveTicket==9 && sCollisionHold==3);
 setup(10,false,2);run();assert(events=="NAA" && sNativeActiveTicket==9 && sCollisionHold==2);
 setup(10,false,1);sCollisionHold=30;run();assert(sNativeActiveTicket==0);}
''')

native = method(camera, 'bool updateNative(')
cut = native.index('    auto* poser = slot->clone.clone.ticket->mPoser;')
head = native[:cut]
assert '    sLastNativeTransientReason = nullptr;\n    return true;' in native
check('C4 retry four early failures, deduplicate logs, preserve permanent failure', r'''
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
struct ObserverDrawPose{};struct ObserverCameraInput {struct Sample{};};
namespace al {struct CameraTargetBase{};struct Ticket{};struct Array {bool isEmpty(){return true;}CameraTargetBase* front(){return nullptr;}};struct Holder {int mViewTargetSize=2;CameraTargetBase** mViewTargetArray=nullptr;void* mViewTargetInfo=(void*)1;Array mTargetArray;};struct Updater {Ticket* mTicket=(Ticket*)1;void* mProjection=(void*)1;void* mViewInfo=(void*)1;};struct CameraDirector {Updater** mPoseUpdaters=nullptr;Holder* mTargetHolder=nullptr;};}
struct PlayerActorHakoniwa {void* getCollisionDirector(){return (void*)1;}};
struct SceneInfo {void* collisionDirector=(void*)1;};struct Clone {struct {void* ticket=(void*)1;void* input=(void*)1;SceneInfo* sceneInfo=nullptr;}clone;struct {void* view=(void*)1;}view;};struct Slot {bool failed=false;Clone clone;};Slot slot;struct Registry {Slot* usable(std::uintptr_t){return slot.failed?nullptr:&slot;}} sClones;std::uintptr_t sNativeActiveTicket=0;
const char* sLastNativeTransientReason=nullptr;std::string logs;long long tasFrame(){return 1;}void output(const char* x){logs+=x;}
struct Module {unsigned char bytes[0x833534+16]{};struct Text {unsigned char* p;std::size_t size(){return 0x833534+16;}std::uintptr_t start(){return reinterpret_cast<std::uintptr_t>(p);}};Text text() const{return {const_cast<unsigned char*>(bytes)};}} module;
namespace hk::ro {const Module* getMainModule(){return &module;}}
struct InterpoleFunctions{};void* sInterpole=(void*)1;void* sInterpoleCamera=(void*)1;bool interpoleFunctions(InterpoleFunctions&){return true;}
struct PrimarySnapshot{};bool primaryOK=true;bool primarySnapshot(al::CameraDirector*,PrimarySnapshot&){return primaryOK;}
bool collisionOK=true;struct SharedCollisionScope {SharedCollisionScope(void*){}explicit operator bool(){return collisionOK;}};
#include "''' + str(ROOT / 'include/camera/ObserverCode.h') + r'''"
constexpr auto* sCode = &ObserverCode::v100;
''' + head + r'''
    sLastNativeTransientReason = nullptr;
    return true;
}
int main(){constexpr unsigned char code[]={0xff,0x03,0x01,0xd1,0xf5,0x0b,0x00,0xf9,0xf4,0x4f,0x02,0xa9,0xfd,0x7b,0x03,0xa9};std::memcpy(module.bytes+0x833534,code,sizeof(code));
 al::Updater u;al::Updater* up=&u;al::CameraTargetBase target;al::CameraTargetBase* targets[]={&target,nullptr};al::Holder holder;holder.mViewTargetArray=targets;al::CameraDirector d{&up,&holder};SceneInfo info;slot.clone.clone.sceneInfo=&info;PlayerActorHakoniwa p;ObserverCameraInput::Sample input;ObserverDrawPose pose;float f=0;std::uintptr_t t=0;
 auto call=[&](){return updateNative(&d,&p,input,false,false,pose,1,pose,f,t);};
 auto repeat=[&](const char* reason){auto n=logs.size();assert(!call() && !slot.failed);assert(logs.size()>n && logs.find(reason,n)!=std::string::npos);n=logs.size();assert(!call() && !slot.failed && logs.size()==n);};
 u.mProjection=nullptr;repeat("view unavailable");u.mProjection=(void*)1;d.mTargetHolder=nullptr;repeat("target unavailable");d.mTargetHolder=&holder;primaryOK=false;repeat("primary unavailable");primaryOK=true;collisionOK=false;repeat("collision unavailable");collisionOK=true;assert(call() && !sLastNativeTransientReason);u.mProjection=nullptr;repeat("view unavailable");u.mProjection=(void*)1;info.collisionDirector=nullptr;assert(!call() && slot.failed && logs.find("collision mismatch")!=std::string::npos);
}
''')

check('C2 disabled TESTB exits before touching TAS or output', r'''
#include <cassert>
#include <cstdio>
#include <cstring>
namespace ObserverCamera {bool flag=false;bool frameLogEnabled(){return flag;}}
struct Vec {float x=0,y=0,z=0;};struct Projection {float getFovy() const{return 1;}float getNear() const{return 1;}float getFar() const{return 1;}};
struct Updater {Projection* mProjection=nullptr;struct {Vec mPos,mAt,mUp;}mLookAtCamera;};struct Director {Updater** mPoseUpdaters=nullptr;int mCountCameraPoseUpdaters=0;};struct Kit {Director* getCameraDirector(){return nullptr;}};
namespace al {struct Scene {bool mIsAlive=true;Kit* getLiveActorKit(){return nullptr;}};}
int accesses=0,outputs=0;struct STAS {bool mIsUseAbsJoystick=false;static STAS* instance(){++accesses;static STAS t;return &t;}bool isRunning(){return true;}int getCurFrame(){return 0;}};
al::Scene* tryGetScene(){return nullptr;}bool isInStageScene(al::Scene*){return true;}namespace hk::svc {void OutputDebugString(const char*,unsigned long){++outputs;}}
''' + method(main, 'static void logTestBCamera(') + r'''
int main(){logTestBCamera(nullptr);assert(!accesses && !outputs);ObserverCamera::flag=true;logTestBCamera(nullptr);assert(accesses==1 && outputs==1);}
''')
assert 'if (frameLogEnabled())' in update[update.index('    // Per-frame observer view'):]

assert 'if (FsHelper::loadFileFromPath(loadData).failed() || !loadData.buffer)' in save
read_block = method(save, 'if (root.isExistKey("ObserverCamera"))')
write_start = save.index('    file->pushHash("ObserverCamera");')
write_end = save.index('    file->pop();', write_start) + len('    file->pop();')
write_block = save[write_start:write_end]
check('C1 settings preserve missing keys and save both fields', r'''
#include <cassert>
#include <cstring>
namespace ObserverCamera {bool e=false;float s=1;bool t=true,o=true;bool enabled(){return e;}float sensitivity(){return s;}void setEnabled(bool v){e=v;}void setSensitivity(float v){s=v<.25f?.25f:v>2?2:v;}bool tasOnly(){return t;}void setTasOnly(bool v){t=v;}bool statusOnScreen(){return o;}void setStatusOnScreen(bool v){o=v;}}
namespace al {struct ByamlIter {bool exists=false,hasEnabled=false,hasSensitivity=false;bool enabled=false;float sensitivity=0;bool isExistKey(const char*){return exists;}ByamlIter getIterByKey(const char*){return *this;}void tryGetBoolByKey(bool* p,const char*){if(hasEnabled)*p=enabled;}void tryGetFloatByKey(float* p,const char*){if(hasSensitivity)*p=sensitivity;}};}
struct Writer {int fields=0;void pushHash(const char* s){assert(!std::strcmp(s,"ObserverCamera"));}void addBool(const char*,bool v){assert(v);fields++;}void addFloat(const char*,float v){assert(v==2);fields++;}void pop(){}};
void read(al::ByamlIter root){
''' + read_block + r'''
}
void write(Writer* file){
''' + write_block + r'''
}
int main(){al::ByamlIter root;read(root);assert(!ObserverCamera::e && ObserverCamera::s==1);root.exists=true;root.hasEnabled=true;root.enabled=true;read(root);assert(ObserverCamera::e && ObserverCamera::s==1);root.hasSensitivity=true;root.sensitivity=3;read(root);assert(ObserverCamera::s==2);Writer w;write(&w);assert(w.fields==4);}
''')
assert window.count('mParent->getSaveData()->queueSaveWrite();') >= 2
assert 'Per-frame camera log' in window and 'Needed for scripts/collect_observer_testb.sh.' in window
