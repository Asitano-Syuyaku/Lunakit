"""Exercise the shipping update loop, controller pass and command injection together."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/smo-tas/STAS.cpp').read_text()
main = (root / 'src/main.cpp').read_text()


def body(text, signature):
    start = text.index(signature)
    return text[start:text.index('\n}', start) + 2]


controller = source.split('case CommandType::CONTROLLER: {')[1].split('case CommandType::MOTION:')[0]
controller = controller.rsplit('}', 1)[0]
program = r'''
#define LUNAKIT_TEST_TRACE 1
#include <cassert>
#include <cstdint>
#include <vector>
#include <cstring>
#include <typeinfo>
using u32=unsigned;using u64=uint64_t;using f32=float;
#define LK_SCOPE(x)
int ticks,clockReads,batchChecks,windowLookups;
namespace hk::svc {int getSystemTick(){++clockReads;return ticks;} int getSystemTickFrequency(){++clockReads;return 1000;}}
struct Logger {
 static inline int calls;
 static inline const char* last;
 static void log(const char*,const char* reason){++calls;last=reason;}
};
struct Nerve {virtual ~Nerve()=default;};
namespace {
struct HakoniwaSequenceNrvPlayStage:Nerve {} sequenceNerve;
struct StageSceneNrvPlay:Nerve {} playNerve;
struct StageSceneNrvDemoShineGet:Nerve {} moon;
struct StageSceneNrvDemoTalk:Nerve {} talk;
struct StageSceneNrvSkipDemo:Nerve {} skip;
struct StageSceneNrvSnapShot:Nerve {} snapshot;
struct StageSceneNrvPause:Nerve {} menu;
struct StageSceneNrvWarp:Nerve {} warp;
}
struct HakoniwaSequence {
 bool play=true,mIsStageChanging=false,mIsStageEnding=false,demo=false;
 Nerve* mCurrentNerve=&sequenceNerve;
 int step=4;
 HakoniwaSequence* stage=nullptr;
 HakoniwaSequence* getNerveKeeper(){++batchChecks;return this;}
 bool isNewNerve(){return !play;}
 int getCurrentStep(){return step;}
};
namespace al {bool isLessEqualStep(HakoniwaSequence* s,int n){return s->getCurrentStep()<=n;}}
namespace rs {bool isActiveDemo(HakoniwaSequence* s){return s->demo;}}
auto* tryGetPlayerActor(HakoniwaSequence* s){return s;}
auto* tryGetGameDataHolder(HakoniwaSequence* s){return s;}
using StageScene=HakoniwaSequence;
StageScene* tryGetStageScene(HakoniwaSequence* seq){return seq->stage;}

struct WindowStagePause {
 bool requested=false;
 bool isPausing(){return false;} bool getStagePaused(){return false;} bool pauseRequested(){return requested;}
};
namespace sead {struct Controller {enum {cPadIdx_1=30};};struct ScopedCurrentHeapSetter {ScopedCurrentHeapSetter(int){}};}
constexpr int windowNameStagePause=0;
struct DevGuiManager {
 WindowStagePause* pause;
 template<class T> T* getWindow(int){++windowLookups;return pause;}
 static DevGuiManager* instance(){static DevGuiManager d;return &d;}int getHeap(){return 0;}};
struct GhostManager {static GhostManager* instance(){static GhostManager g;return &g;}
 bool isRecording(){return false;}void setNerveRecordEnd(){}};
struct Flag {
 u64 value=0; Flag& operator=(u64 n){value=n;return *this;}
 bool isOnBit(int n){return value&(1ull<<n);} void makeAllZero(){value=0;}
};
struct Pad {
 struct Vec {float x,y;}; Vec mLeftStick,mRightStick;
 Flag mPadTrig,mPadRelease;u64 mPadHold;
 int updates,held;
 void calc(){updates++;held=mPadHold ? held+1 : 0;}
} pads[2];
namespace TasController {bool alias; Pad* get(int i){return &pads[alias?0:i];}}
u64 convertButtonsSTASToSead(u64 b){return b;}
struct CmdController {int player;struct {int x,y;}stickL,stickR; u64 buttons[1];};
struct Command {unsigned size;CmdController* data;};
namespace hk {template<class T> struct ValueOrResult {
 T value;bool hasValue(){return value.data;}T& getInnerValue(){return value;}
};}
struct Script {
 int cursor=0;CmdController cmd{};
 bool is2P(){return true;}int getFrames(){return 99;}
 hk::ValueOrResult<Command> tryReadCommand(){
   int frame=cursor/2, player=cursor++%2;
   cmd.player=player;cmd.buttons[0]=((frame+player)%4==0 ? 1 : 0) | ((frame+player)%7<3 ? 2 : 0);
   cmd.stickL.x=frame*7;return {{sizeof(cmd),&cmd}};
 }
};
struct STAS {
 void tickReloadWait() {}
 void pollMailbox() {}
 static inline STAS* current;static STAS* instance(){return current;}
 bool running=true,seek=false,mWarnedMotion=false,mIsSpeedupDone=false,mIsUseAbsJoystick=false;
 Script* mScript;
 int mCurFrame=-1,mNextFrame=-1;u32 mSpeedupFrame=0,mSpeed=10;u64 mPrevButtons[2]={};
 enum { End=1 };unsigned mFinishTasks=0;
 bool separate=true,owned=true;bool isSeparatePlayScene(){return separate;} bool ownsController(Pad*){return running && owned;}
 bool isRunning(){return running;}bool seeking(){return seek;}int getCurFrame(){return mCurFrame;}
 void endScript(){running=false;}
 bool advanceControllers();void exeUpdate();
 void applyCommand(Command* cmd){
   if (cmd->data->player==1) {
      // FRAME advances the cursor even when the following tick holds both pads unchanged.
      mNextFrame=mCurFrame+1+(mCurFrame%9==4);
   }
   do {
''' + controller + r'''
   }while(false);
 }
};
''' + body(source, 'bool STAS::advanceControllers()') + body(source, 'void STAS::exeUpdate()') + '\n' + main[main.index('static const char* batchRefusal('):main.index('HkTrampoline RunTasHook =')] + r'''
template<class Update>
void runHook(HakoniwaSequence* seq, Update orig) ''' + body(main, 'HkTrampoline RunTasHook =').split('-> void ', 1)[1] + r'''
std::vector<int> run(int speed, bool timed, bool missing=false){
    pads[0]={};pads[1]={};STAS tas;Script script;tas.mScript=&script;tas.mSpeed=speed;tas.seek=timed;tas.mWarnedMotion=missing;
    HakoniwaSequence seq,stage;seq.stage=&stage;stage.mCurrentNerve=&playNerve;WindowStagePause pause;std::vector<int> log;
    STAS::current=&tas;DevGuiManager::instance()->pause=&pause;
    batchChecks=clockReads=windowLookups=0;
    int displays=0;
    while(tas.running){
        ++displays;int before=tas.getCurFrame();ticks=0;
        pads[0].calc();pads[1].calc();
        runHook(&seq,[&](HakoniwaSequence*){
            ticks+=3;tas.exeUpdate();
            for(auto& pad:pads){
                assert(pad.updates==tas.getCurFrame()+1);
                for(int v:{int(pad.mPadHold),int(pad.mPadTrig.value),int(pad.mPadRelease.value),
                           pad.held,int(pad.mLeftStick.x*32767)})log.push_back(v);
            }
            if(tas.getCurFrame()==12){stage.mCurrentNerve=&moon;stage.step=0;}
            else if(tas.getCurFrame()==28){stage.mCurrentNerve=&talk;stage.step=0;}
            else ++stage.step;
            if(tas.getCurFrame()==36)pause.requested=true;
            if(tas.getCurFrame()==52)seq.play=false;
            if(tas.getCurFrame()==81)tas.running=false;
        });
        if(missing && displays==1)assert(tas.mCurFrame-before==10);
        assert(tas.mCurFrame-before<=(timed?5:speed));
        if(pause.requested){assert(tas.mCurFrame==36);pause.requested=false;}
        if(!seq.play){assert(tas.mCurFrame==52);seq.play=true;}
    }
    assert(tas.mCurFrame==81 && (displays==82)==(!timed && speed==1));
    assert((clockReads>0)==timed);
    assert((batchChecks>0)==(timed || speed>1));
    assert((windowLookups>0)==(timed || speed>1));
    return log;
}
int main(){
    auto ref=run(1,false);
    assert(!Logger::calls);
    assert(ref==run(10,false,true));
    for(auto n:{2,3,8,10,100})assert(ref==run(n,false));
    assert(ref==run(1,true));
    HakoniwaSequence seq,stage;seq.stage=&stage;stage.mCurrentNerve=&playNerve;WindowStagePause pause;STAS tas;Script script;tas.mScript=&script;
    STAS::current=&tas;DevGuiManager::instance()->pause=&pause;
    auto display=[&]{
        int before=tas.mCurFrame;
        runHook(&seq,[&](auto*){++tas.mCurFrame;});
        return tas.mCurFrame-before;
    };
    int logs=Logger::calls;
    pause.requested=true;
    assert(display()==1 && display()==1 && Logger::calls==logs+1 && !strcmp(Logger::last,"pause-requested"));
    pause.requested=false;seq.demo=true;
    stage.demo=true;
    assert(display()==10 && Logger::calls==logs+1);
    stage.mCurrentNerve=&moon;seq.step=1;
    assert(display()==10 && display()==10);
    stage.mCurrentNerve=&talk;
    assert(display()==10);
    stage.step=0;assert(display()==1 && !strcmp(Logger::last,"stage-step"));stage.step=1;
    seq.step=0;assert(display()==1 && !strcmp(Logger::last,"sequence-step"));seq.step=4;
    for(Nerve* n:std::vector<Nerve*>{&menu,&snapshot,&skip,&warp}){
        stage.mCurrentNerve=n;assert(display()==1 && !strcmp(Logger::last,"stage-state"));
    }
    stage.mCurrentNerve=&playNerve;
    seq.mIsStageChanging=true;assert(display()==1);seq.mIsStageChanging=false;
    seq.mIsStageEnding=true;assert(display()==1);seq.mIsStageEnding=false;
    seq.stage=nullptr;assert(display()==1);seq.stage=&stage;
    seq.demo=false;tas.separate=false;TasController::alias=true;
    assert(display()==10);
    seq.demo=false;tas.owned=false;
    assert(display()==1 && !strcmp(Logger::last,"controller"));
    tas.owned=true;tas.separate=true;TasController::alias=false;
    int count=0;tas.seek=true;
    runTasUpdates(&seq,&tas,&pause,[&]{if(++count==4)tas.seek=false; ++tas.mCurFrame;});
    assert(count==4); // reached target
    runTasUpdates(&seq,&tas,&pause,[&]{++count;});
    assert(count==5); // no movement
    seq.play=false;
    runTasUpdates(&seq,&tas,&pause,[&]{++count;++tas.mCurFrame;});
    assert(count==6); // transition
    seq.play=true;TasController::alias=true;int before=pads[0].updates;
    runTasUpdates(&seq,&tas,&pause,[&]{++count;++tas.mCurFrame;});
    assert(count==7 && pads[0].updates==before); // never partially update invalid 2P
}
'''
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / 'cadence'
    subprocess.run(['clang++', '-std=c++20', '-fsanitize=address,undefined', '-x', 'c++', '-', '-o', exe],
                   input=program, text=True, check=True)
    subprocess.run([exe], check=True)
