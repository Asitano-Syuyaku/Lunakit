#!/usr/bin/env python3
"""Run actual TAS method bodies with SDK/controller doubles under ASan/UBSan."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / 'src/smo-tas/STAS.cpp').read_text()
def method(text, name):
    start = text.index(name)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

motion = source.split('    case CommandType::MOTION: {', 1)[1].split('\n    case CommandType::SAVEFILE:', 1)[0]
motion = motion.rsplit('    }', 1)[0]
hooks = ''.join(method(source, 'HkTrampoline inputHook' + name).replace(
    'HkTrampoline', 'auto').replace('TrampolineStatic(), ', '') + ';\n' for name in ('Cont', 'Accel', 'Gyro'))
get_controller = method((ROOT / 'include/helpers/TasController.h').read_text(), 'inline al::NpadController* get(')
end_script = method(source, 'void STAS::endScript(')
prefix = r'''
#include <cassert>
#include <cstring>
#include <cstdint>
#include <array>
using s32=int32_t; using u32=uint32_t; using u64=uint64_t; using u8=uint8_t;
namespace nn::hid {enum class NpadStyleTag {NpadStyleFullKey=0,NpadStyleJoyDual=2};}
namespace hk {template<class T>struct ValueOrResult {T value{};bool valid=false;ValueOrResult(T v):value(v),valid(true){}ValueOrResult(std::nullptr_t){}bool hasValue(){return valid;}const T& getInnerValue(){return value;}};}
struct Flag {u64 value=0;void makeAllZero(){value=0;}operator u64()const{return value;}};
struct Vec { float x=0,y=0,z=0; };
namespace sead {
struct ControllerDefine { enum {cController_Npad=15,cAddon_Accelerometer=1,cAddon_Gyro=4}; };
struct Controller;
struct ControllerAddon { int mId=0; Controller* mController=nullptr; };
struct AccelerometerAddon:ControllerAddon { Vec mAcceleration; bool mIsEnable=false; };
struct Controller { int mId=15; ControllerAddon* a[2]={}; ControllerAddon* g[2]={};
 ControllerAddon* getAddonByOrder(int id,int side){return id==1?a[side]:g[side];} };
struct Controllers { Controller* p[2]={}; int n=2; int size(){return n;} };
struct ControllerMgr { Controllers mControllers; static ControllerMgr* manager; static ControllerMgr* instance(){return manager;}
 Controller* getController(int port){assert(port>=0 && port<mControllers.n);return mControllers.p[port];}};
ControllerMgr* ControllerMgr::manager=nullptr;
struct ScopedCurrentHeapSetter { explicit ScopedCurrentHeapSetter(void*){} };
}
namespace al {
using JoyPadAccelerometerAddon=sead::AccelerometerAddon;
struct NpadController:sead::Controller { int mSixAxisSensorCount=0; bool connected=false;Vec mLeftStick,mRightStick;u64 mPadHold=0;Flag mPadTrig,mPadRelease; nn::hid::NpadStyleTag mNpadStyleIndex=nn::hid::NpadStyleTag::NpadStyleFullKey; };
struct PadGyroAddon:sead::ControllerAddon {Vec mAngularVelocity,mSide,mUp,mFront; bool mGyroStatus=false;};
int ports[2]={0,1}; int getPlayerControllerPort(int player){return ports[player];}
void setNerve(void*,void*){}
}
void enableGyro(al::PadGyroAddon* gyro){gyro->mGyroStatus=true;}
namespace TasController {
auto getAddonByOrder(al::NpadController* pad,int id,int side){return pad->getAddonByOrder(id,side);}
'''
prefix += get_controller + '\n}\n'
prefix += r'''
struct Scene { bool two=false; }; namespace al {using Scene=::Scene;} namespace rs {bool isSeparatePlay(Scene* s){return s->two;}}
struct Command {u64 size; u8* data;};
struct Script { static int deleted; bool two=false;u32 frames=0;Command* pending[2]={};int cursor=0;
 bool is2P(){return two;}u32 getFrames(){return frames;}
 hk::ValueOrResult<Command> tryReadCommand(){auto* c=cursor<2?pending[cursor++]:nullptr;if(!c)return {nullptr};Command value=*c;delete c;return {value};}
 ~Script(){++deleted;} }; int Script::deleted=0;
struct WindowStagePause {bool paused=false;bool getStagePaused(){return paused;}void tryTogglePause(){paused=!paused;}};
constexpr int windowNameStagePause=0;
struct DevGuiManager {template<class T>T* getWindow(int){static T win;return &win;}static DevGuiManager* instance(){static DevGuiManager d;return &d;} void* getHeap(){return nullptr;}};
struct GhostManager {bool recording=false;int ended=0;static GhostManager* instance(){static GhostManager g;return &g;}
 bool isRecording(){return recording;}void setNerveRecordEnd(){++ended;recording=false;}};
struct Logger {static void log(const char*,...){}};
struct {int Wait;} NrvSTAS;
struct CmdMotion {u8 player=0,conId=2,pad[2]={}; Vec accel,gyro;};
namespace FallRescue { void finishReload(Scene*); }
struct STAS {
 static inline STAS* current=nullptr;static STAS* instance(){return current;}
 enum class MotionRelease {None,Pending,Applied};MotionRelease mMotionRelease=MotionRelease::None;bool mActiveMotion[2][2]={};
 void restoreMotion();void prepareFrame(Scene* scene);void refreshReleasedMotion(al::NpadController* controller);
 bool isRunning(){return mScript!=nullptr;}bool ownsController(const sead::Controller* controller);bool ownsMotionController(const sead::Controller* controller);
 Script* mScript=nullptr; Scene* mScene=nullptr; bool isSeparatePlayScene(){return mScene && rs::isSeparatePlay(mScene);}
 al::NpadController* mMotionControllers[2]={}; int mOriginalSensorCounts[2]={};u32 mOriginalStyles[2]={}; bool mWarnedMotion=false;enum {End=1,Seek=2,Kill=4}; unsigned char mFinishTasks=0;
 void* mFirstMovement=nullptr;void finishFirstMovement(){}void tryKillForRewind(){} void finishRewindFrame();void cancelRewind();
 bool mReloading=false,mSavedDone=false;int mSpeed=8,mSavedSpeed=2,mSpeedupFrame=0,mSavedUntil=99;
 int mTarget=0;bool mPauseAtTarget=true,mKeepSpeedAtTarget=false;unsigned mUserSpeed=0;bool mIsSpeedupDone=false;enum {NewStage=4};unsigned mStartTasks=0;void clearCheckpoints(){}void* mResume=nullptr;bool mRestored=false;
 long long mCurFrame=0,mNextFrame=0; std::array<u64,2> mPrevButtons{};bool mIsUseAbsJoystick=false;const char* mCurMarTASer="";const char* mCurCapTASer="";
 void exeUpdate();void finishFrame(Scene* = nullptr);void applyCommand(const Command* cmd){motion(cmd);}
 void endScript(bool preserveMotion=false); void motion(const Command* cmd){do {
'''
program = prefix + motion + r'''
 }while(false);}
};
''' + end_script + method(source, 'void STAS::exeUpdate()')  + ''.join(method(source, name) for name in ['void STAS::cancelRewind()', 'void STAS::finishFrame(', 'void STAS::finishRewindFrame()', 'void STAS::restoreMotion()', 'void STAS::prepareFrame(', 'void STAS::refreshReleasedMotion(', 'bool STAS::ownsController(', 'bool STAS::ownsMotionController(']) + r'''
struct Pair {
 sead::AccelerometerAddon a[2];al::PadGyroAddon g[2];al::NpadController c;
 Pair(){for(int i=0;i<2;++i){a[i].mId=1;a[i].mController=&c;g[i].mId=4;g[i].mController=&c;c.a[i]=&a[i];c.g[i]=&g[i];}}
};
int samples=0;
void orig(al::NpadController*){++samples;}
bool orig(al::JoyPadAccelerometerAddon*){++samples;return true;}
bool orig(al::PadGyroAddon*){++samples;return false;}
''' + hooks + r'''
namespace FallRescue {
 STAS* restarting=nullptr;
 void finishReload(Scene* scene) {
   assert(scene && restarting->mScript && (restarting->mFinishTasks & STAS::End));
   restarting->mFinishTasks &= ~STAS::End;
 }
}
int main(){
 sead::ControllerMgr manager;sead::ControllerMgr::manager=&manager;Pair p,q;
 manager.mControllers.p[0]=&p.c;manager.mControllers.p[1]=&q.c;
 Scene scene;STAS tas;tas.mScene=&scene;tas.mScript=new Script;
 STAS::current=&tas;
 // The owned controller gets no physical samples. The other controller
 // forwards each virtual exactly once, including both bool return values.
 inputHookCont(&p.c);assert(!inputHookAccel(&p.a[0]) && !inputHookGyro(&p.g[0]) && samples==0);
 inputHookCont(&q.c);assert(inputHookAccel(&q.a[0]) && !inputHookGyro(&q.g[0]) && samples==3);
 CmdMotion m; m.accel={0,3,0};m.gyro={2,0,0};Command cmd{sizeof(m),reinterpret_cast<u8*>(&m)};
 // Hardware connection is intentionally irrelevant to injection into existing addons.
 for(bool connected:{false,true}){p.c.connected=connected;tas.motion(&cmd);assert(p.a[0].mAcceleration.y==3 && p.a[1].mAcceleration.y==3);
 assert(p.g[0].mAngularVelocity.x==2 && p.g[1].mAngularVelocity.x==2);assert(p.a[0].mIsEnable && p.g[0].mGyroStatus);assert(p.c.mSixAxisSensorCount==2);assert(p.c.mNpadStyleIndex==nn::hid::NpadStyleTag::NpadStyleJoyDual);}
 // The real converter emits separate L/R commands in the same frame.
 p.g[0].mAngularVelocity={};p.g[1].mAngularVelocity={};
 m.conId=0;tas.motion(&cmd);assert(p.g[0].mAngularVelocity.x==2 && p.g[1].mAngularVelocity.x==0);
 m.conId=1;tas.motion(&cmd);assert(p.g[0].mAngularVelocity.x==2 && p.g[1].mAngularVelocity.x==2);
 assert(p.c.mNpadStyleIndex==nn::hid::NpadStyleTag::NpadStyleJoyDual);m.conId=2;
 m.player=1;tas.motion(&cmd);assert(q.a[0].mAcceleration.y==0); // converter's 1P/P2 reset must be ignored
 tas.mScript->two=true;tas.motion(&cmd);assert(q.a[0].mAcceleration.y==0); // script/scene disagreement
 scene.two=true;tas.motion(&cmd);assert(q.a[0].mAcceleration.y==3);m.player=0;
 inputHookCont(&q.c);assert(!inputHookAccel(&q.a[0]) && !inputHookGyro(&q.g[0]) && samples==3);
 // Pro/one pair: never claim two sensors or access the absent pair.
 p.c.a[1]=nullptr;p.c.g[1]=nullptr;tas.motion(&cmd);assert(p.c.mSixAxisSensorCount==1);assert(p.c.mNpadStyleIndex==nn::hid::NpadStyleTag::NpadStyleFullKey);
 p.c.a[0]=nullptr;tas.motion(&cmd);assert(p.c.mSixAxisSensorCount==0);
 p.c.a[0]=&p.a[0];p.a[0].mController=&q.c;tas.motion(&cmd);assert(p.c.mSixAxisSensorCount==0);
 p.a[0].mController=&p.c;p.a[0].mId=4;tas.motion(&cmd);assert(p.c.mSixAxisSensorCount==0);p.a[0].mId=1;
 cmd.size=1;tas.motion(&cmd);cmd.size=sizeof(m);
 m.player=2;tas.motion(&cmd);m.player=0;m.conId=9;tas.motion(&cmd);m.conId=2;
 al::ports[0]=-1;tas.motion(&cmd);assert(!TasController::get(0));al::ports[0]=2;assert(!TasController::get(0));al::ports[0]=0;
 manager.mControllers.p[0]=nullptr;tas.motion(&cmd);manager.mControllers.p[0]=&p.c;
 p.c.mId=0;assert(!TasController::get(0));p.c.mId=15;
 sead::ControllerMgr::manager=nullptr;tas.motion(&cmd);sead::ControllerMgr::manager=&manager;
 tas.endScript();assert(!tas.mScript && p.c.mSixAxisSensorCount==0 && q.c.mSixAxisSensorCount==0);
 assert(p.c.mNpadStyleIndex==nn::hid::NpadStyleTag::NpadStyleFullKey && q.c.mNpadStyleIndex==nn::hid::NpadStyleTag::NpadStyleFullKey);
 tas.endScript();assert(Script::deleted==1); // repeated End / failed-load cleanup / retry
 // Restore a different original style/count as well, not a hard-coded Pro default.
 p.c.a[0]=&p.a[0];p.c.a[1]=&p.a[1];p.c.g[1]=&p.g[1];
 p.c.mNpadStyleIndex=static_cast<nn::hid::NpadStyleTag>(1);p.c.mSixAxisSensorCount=1;
 tas.mScript=new Script;tas.motion(&cmd);assert(p.c.mNpadStyleIndex==nn::hid::NpadStyleTag::NpadStyleJoyDual);
 tas.endScript();assert(Script::deleted==2 && static_cast<int>(p.c.mNpadStyleIndex)==1 && p.c.mSixAxisSensorCount==1);
 // TAS frames end on schedule; release takes place in the first *normal* frame.
 for(bool two:{false,true}) for(int held:{1,2}) for(int trailing:{0,1,3}) {
   scene.two=two;p.c.mSixAxisSensorCount=0;p.c.mNpadStyleIndex=nn::hid::NpadStyleTag::NpadStyleFullKey;
   tas.mScript=new Script;tas.mScript->two=two;tas.mScript->frames=held-1+trailing;
   CmdMotion down[2],neutral[2];
   for(int player=0;player<(two?2:1);++player){down[player].player=neutral[player].player=player;down[player].accel={0,3,0};down[player].gyro={2,0,0};
     tas.mScript->pending[player]=new Command{sizeof(CmdMotion),reinterpret_cast<u8*>(&down[player])};}
   tas.mCurFrame=0;tas.mNextFrame=0;auto* ghost=GhostManager::instance();ghost->recording=true;int stopped=ghost->ended,frames=0;
   for(int frame=0;frame<held+trailing;++frame){
     if(frame==held){tas.mScript->cursor=0;for(int player=0;player<(two?2:1);++player)
       tas.mScript->pending[player]=new Command{sizeof(CmdMotion),reinterpret_cast<u8*>(&neutral[player])};}
     tas.prepareFrame(&scene);tas.exeUpdate();++frames;
     assert(tas.isRunning() && tas.mScript && p.c.mSixAxisSensorCount==2 && p.c.mNpadStyleIndex==nn::hid::NpadStyleTag::NpadStyleJoyDual);
     assert(p.a[0].mAcceleration.y==(frame<held?3:0) && p.g[0].mAngularVelocity.x==(frame<held?2:0));
     if(two)assert(q.c.mSixAxisSensorCount==2);
     assert(tas.mFinishTasks==(frame==held+trailing-1));tas.finishFrame();
     if(frame<held+trailing-1)assert(tas.mScript);else assert(!tas.mScript && !tas.isRunning() && !tas.mFinishTasks && tas.mCurFrame==-1);
   }
   assert(frames==held+trailing && ghost->ended==stopped+1);
   if(trailing==0){
     assert(tas.mMotionRelease==STAS::MotionRelease::Pending);
     // Native controller polling resumes. Only motion is overridden afterward.
     p.c.mPadHold=0x55;p.c.mPadTrig.value=8;p.c.mPadRelease.value=16;p.c.mLeftStick={0.25f,0.5f,0};p.c.mRightStick={-0.25f,0.75f,0};
     p.c.mSixAxisSensorCount=0;p.c.mNpadStyleIndex=nn::hid::NpadStyleTag::NpadStyleFullKey;
     p.a[0].mIsEnable=false;p.g[0].mGyroStatus=false;
     tas.prepareFrame(&scene);
     assert(!tas.isRunning() && !tas.mScript && tas.mCurFrame==-1 && tas.mMotionRelease==STAS::MotionRelease::Applied);
     assert(!tas.ownsController(&p.c) && tas.ownsMotionController(&p.c));
     assert(p.c.mPadHold==0x55 && p.c.mPadTrig.value==8 && p.c.mPadRelease.value==16 && p.c.mLeftStick.x==0.25f && p.c.mRightStick.y==0.75f);
     assert(p.c.mSixAxisSensorCount==2 && p.c.mNpadStyleIndex==nn::hid::NpadStyleTag::NpadStyleJoyDual);
     assert(p.a[0].mAcceleration.y==0 && p.a[1].mAcceleration.y==0 && p.g[0].mAngularVelocity.x==0 && p.g[1].mAngularVelocity.x==0);
     assert(p.a[0].mIsEnable && p.g[0].mGyroStatus);
     if(two)assert(q.a[0].mAcceleration.y==0 && q.g[1].mAngularVelocity.x==0);
     // If polling occurs again during Scene::movement, reapply motion after it, preserving buttons.
     p.c.mSixAxisSensorCount=0;tas.refreshReleasedMotion(&p.c);assert(p.c.mSixAxisSensorCount==2 && p.c.mPadHold==0x55);
     tas.finishFrame();
   }
   assert(tas.mMotionRelease==STAS::MotionRelease::None && p.c.mSixAxisSensorCount==0 && p.c.mNpadStyleIndex==nn::hid::NpadStyleTag::NpadStyleFullKey);
   p.a[0].mAcceleration.y=7;tas.prepareFrame(&scene);tas.refreshReleasedMotion(&p.c);assert(p.a[0].mAcceleration.y==7);
   assert(!tas.ownsMotionController(&p.c));tas.finishFrame();tas.endScript();
 }
 // Inactive 2P motion and a transition back to 1P are never overridden.
 for(bool modeChange:{false,true}) {
   scene.two=true;tas.mScene=&scene;tas.mScript=new Script;tas.mScript->two=true;
   CmdMotion other;other.player=1;if(modeChange){other.accel={0,3,0};other.gyro={2,0,0};}
   Command otherCommand{sizeof(other),reinterpret_cast<u8*>(&other)};tas.motion(&otherCommand);tas.motion(&cmd);tas.endScript(true);
   scene.two=!modeChange;q.a[0].mAcceleration.y=9;tas.prepareFrame(&scene);
   assert(q.a[0].mAcceleration.y==9 && !tas.ownsMotionController(&q.c));tas.finishFrame();
 }
 // Manual cancellation/restart and a scene change discard a deferred release safely.
 for(int action=0;action<3;++action){
   scene.two=false;tas.mScene=&scene;tas.mScript=new Script;tas.motion(&cmd);tas.endScript(true);
   assert(tas.mMotionRelease==STAS::MotionRelease::Pending);
   if(action==0){tas.endScript();tas.prepareFrame(&scene);}
   if(action==1){Scene changed;tas.prepareFrame(&changed);}
   if(action==2){Pair replacement;replacement.a[0].mAcceleration.y=9;manager.mControllers.p[0]=&replacement.c;
     tas.prepareFrame(&scene);tas.finishFrame();assert(replacement.a[0].mAcceleration.y==9 && replacement.c.mSixAxisSensorCount==0);manager.mControllers.p[0]=&p.c;}
   assert(tas.mMotionRelease==STAS::MotionRelease::None);tas.endScript();
 }
 // A fall on the final movement restarts before endScript frees the script.
 tas.mScript=new Script;tas.mFinishTasks=STAS::End;FallRescue::restarting=&tas;
 tas.finishFrame(&scene);assert(tas.mScript && !tas.mFinishTasks);tas.endScript();
 // A script ending without motion does not schedule any post-TAS override.
 tas.mScript=new Script;tas.mCurFrame=0;tas.mNextFrame=0;tas.exeUpdate();tas.finishFrame();
 assert(!tas.mScript && tas.mMotionRelease==STAS::MotionRelease::None);
 tas.mScript=new Script;tas.mFinishTasks=STAS::End;tas.endScript();assert(!tas.mFinishTasks);tas.finishFrame();

 auto* pause=DevGuiManager::instance()->getWindow<WindowStagePause>(0);
 for(int target:{0,3}) {
   tas.mTarget=target;tas.mFinishTasks=STAS::Seek;tas.mScript=new Script;tas.mScript->frames=5;
   for(int frame=0;frame<=target;++frame){
     tas.exeUpdate();tas.finishFrame();
     assert(tas.mCurFrame==frame && pause->paused==(frame==target));
   }
   // A finished rewind resumes at normal speed; the script's speed setting is kept.
   assert(tas.mIsSpeedupDone && tas.mSpeed==2 && tas.mSpeedupFrame==99 && !tas.mFinishTasks);
   tas.mIsSpeedupDone=false;pause->tryTogglePause();tas.endScript();
 }
 tas.mReloading=true;tas.endScript();assert(!tas.mReloading);
 tas.mFinishTasks=STAS::Seek;tas.endScript();
 assert(!tas.mFinishTasks && !tas.mIsSpeedupDone && !pause->paused);
}
'''
hook = (ROOT / 'src/main.cpp').read_text().split('HkTrampoline RunTasHookScene', 1)[1].split('HkTrampoline SceneEndInitHook', 1)[0]
assert hook.index('orig(scene);') < hook.index('tas->finishFrame(rescue ? scene : nullptr);')
main = (ROOT / 'src/main.cpp').read_text()
assert main.index('tas->prepareFrame(scene);') < main.index('tas->setScene(scene);')
controller_hook=source.split('HkTrampoline inputHookCont',1)[1].split('HkTrampoline inputHookAccel',1)[0]
assert controller_hook.index('orig(controller);') < controller_hook.index('tas->refreshReleasedMotion(controller);')
with tempfile.TemporaryDirectory(prefix='lunakit-tas-test-') as d:
    cpp=Path(d)/'tas.cpp'; exe=Path(d)/'tas';cpp.write_text(program)
    subprocess.run(['clang++','-include',str(ROOT / 'include/FrameProfile.h'),'-std=c++20','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS: actual TAS motion/end bodies: disconnected/connected, missing/wrong-owner addons, one sensor, 1P/2P, invalid ports, repeated cleanup, unchanged TAS duration, post-TAS neutral motion, native buttons/sticks, cancellation/scene/controller changes (ASan/UBSan).')
