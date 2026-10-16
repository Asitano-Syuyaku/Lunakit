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
get_controller = method((ROOT / 'include/helpers/TasController.h').read_text(), 'inline al::NpadController* get(')
end_script = method(source, 'void STAS::endScript()')
prefix = r'''
#include <cassert>
#include <cstring>
#include <cstdint>
#include <array>
using s32=int32_t; using u32=uint32_t; using u64=uint64_t; using u8=uint8_t;
namespace nn::hid {enum class NpadStyleTag {NpadStyleFullKey=0,NpadStyleJoyDual=2};}
namespace hk {template<class T>struct ValueOrResult {T value{};bool hasValue(){return value!=nullptr;}T getInnerValue(){return value;}};}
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
struct NpadController:sead::Controller { int mSixAxisSensorCount=0; bool connected=false;u64 mPadHold=0;Flag mPadTrig,mPadRelease; nn::hid::NpadStyleTag mNpadStyleIndex=nn::hid::NpadStyleTag::NpadStyleFullKey; };
struct PadGyroAddon:sead::ControllerAddon {Vec mAngularVelocity,mSide,mUp,mFront; bool mGyroStatus=false;};
int ports[2]={0,1}; int getPlayerControllerPort(int player){return ports[player];}
void setNerve(void*,void*){}
}
namespace TasController {
'''
prefix += get_controller + '\n}\n'
prefix += r'''
struct Scene { bool two=false; }; namespace rs {bool isSeparatePlay(Scene* s){return s->two;}}
struct Command;
struct Script { static int deleted; bool two=false;u32 frames=0;Command* pending[2]={};int cursor=0;
 bool is2P(){return two;}u32 getFrames(){return frames;}
 hk::ValueOrResult<Command*> tryReadCommand(){return {cursor<2?pending[cursor++]:nullptr};}
 ~Script(){++deleted;} }; int Script::deleted=0;
struct DevGuiManager {static DevGuiManager* instance(){static DevGuiManager d;return &d;} void* getHeap(){return nullptr;}};
struct GhostManager {bool recording=false;int ended=0;static GhostManager* instance(){static GhostManager g;return &g;}
 bool isRecording(){return recording;}void setNerveRecordEnd(){++ended;recording=false;}};
struct Logger {static void log(const char*,...){}};
struct {int Wait;} NrvSTAS;
struct CmdMotion {u8 player=0,conId=2,pad[2]={}; Vec accel,gyro;};
struct Command {u64 size; u8* data;};
struct STAS {
 Script* mScript=nullptr; Scene* mScene=nullptr;
 al::NpadController* mMotionControllers[2]={}; int mOriginalSensorCounts[2]={};u32 mOriginalStyles[2]={}; bool mWarnedMotion=false;bool mIsEndPending=false;
 int mCurFrame=0,mNextFrame=0; std::array<u64,2> mPrevButtons{};bool mIsUseAbsJoystick=false;const char* mCurTASer="?";
 void exeUpdate();void finishFrame();void applyCommand(Command* cmd){motion(cmd);delete cmd;}
 void endScript(); void motion(Command* cmd){do {
'''
program = prefix + motion + r'''
 }while(false);}
};
''' + end_script + method(source, 'void STAS::exeUpdate()') + method(source, 'void STAS::finishFrame()') + r'''
struct Pair {
 sead::AccelerometerAddon a[2];al::PadGyroAddon g[2];al::NpadController c;
 Pair(){for(int i=0;i<2;++i){a[i].mId=1;a[i].mController=&c;g[i].mId=4;g[i].mController=&c;c.a[i]=&a[i];c.g[i]=&g[i];}}
};
int main(){
 sead::ControllerMgr manager;sead::ControllerMgr::manager=&manager;Pair p,q;
 manager.mControllers.p[0]=&p.c;manager.mControllers.p[1]=&q.c;
 Scene scene;STAS tas;tas.mScene=&scene;tas.mScript=new Script;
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
 // Model the actual hook order: TAS update -> game consumes input -> finishFrame.
 // The last command must work without trailing neutral frames, for 1P and 2P.
 for(bool two:{false,true}) for(int trailing:{0,3}) {
   scene.two=two;p.c.mSixAxisSensorCount=0;p.c.mNpadStyleIndex=nn::hid::NpadStyleTag::NpadStyleFullKey;
   tas.mScript=new Script;tas.mScript->two=two;tas.mScript->frames=trailing;
   CmdMotion down[2];for(int player=0;player<(two?2:1);++player){down[player].player=player;down[player].accel={0,3,0};down[player].gyro={2,0,0};
     tas.mScript->pending[player]=new Command{sizeof(CmdMotion),reinterpret_cast<u8*>(&down[player])};}
   tas.mCurFrame=0;tas.mNextFrame=0;auto* ghost=GhostManager::instance();ghost->recording=true;int stopped=ghost->ended;
   for(int frame=0;frame<=trailing;++frame){
     tas.exeUpdate();
     // This is where orig(scene) reads the final motion. Old exeUpdate already freed/restored it.
     assert(tas.mScript && p.c.mSixAxisSensorCount==2 && p.c.mNpadStyleIndex==nn::hid::NpadStyleTag::NpadStyleJoyDual);
     assert(p.a[0].mAcceleration.y==3 && p.a[1].mAcceleration.y==3 && p.g[0].mAngularVelocity.x==2 && p.g[1].mAngularVelocity.x==2);
     if(two)assert(q.c.mSixAxisSensorCount==2 && q.c.mNpadStyleIndex==nn::hid::NpadStyleTag::NpadStyleJoyDual);
     assert(tas.mIsEndPending==(frame==trailing));
     tas.finishFrame();
     if(frame<trailing)assert(tas.mScript);else assert(!tas.mScript && !tas.mIsEndPending && p.c.mSixAxisSensorCount==0 && p.c.mNpadStyleIndex==nn::hid::NpadStyleTag::NpadStyleFullKey);
   }
   assert(ghost->ended==stopped+1);
   tas.finishFrame();tas.endScript(); // Cleanup remains safe if called again.
 }
 tas.mScript=new Script;tas.mIsEndPending=true;tas.endScript();assert(!tas.mIsEndPending);tas.finishFrame();
}
'''
hook = (ROOT / 'src/main.cpp').read_text().split('HkTrampoline RunTasHookScene', 1)[1].split('HkTrampoline SceneEndInitHook', 1)[0]
assert hook.index('orig(scene);') < hook.index('tas->finishFrame();')
with tempfile.TemporaryDirectory(prefix='lunakit-tas-test-') as d:
    cpp=Path(d)/'tas.cpp'; exe=Path(d)/'tas';cpp.write_text(program)
    subprocess.run(['clang++','-std=c++20','-g','-fsanitize=address,undefined','-fno-omit-frame-pointer',str(cpp),'-o',str(exe)],check=True)
    subprocess.run([str(exe)],check=True)
print('PASS: actual TAS motion/end bodies: disconnected/connected, missing/wrong-owner addons, one sensor, 1P/2P, invalid ports, repeated cleanup, final-frame consumption before restoration with/without padding (ASan/UBSan).')
