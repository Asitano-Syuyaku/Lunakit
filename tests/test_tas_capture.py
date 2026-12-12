"""Exercise real capture, eviction, failure diagnostics and cleanup with constrained heaps."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / "src/smo-tas/Checkpoint.cpp").read_text()
header = (root / "include/smo-tas/STAS.h").read_text()
main = (root / "src/main.cpp").read_text()
assert main.count("setCheckpointScratchParent(imgui::sImGuiHeap)") == 2


def between(text, start, end):
    return text[text.index(start):text.index(end, text.index(start))]


stas = (root / "src/smo-tas/STAS.cpp").read_text()
def method(signature):
    start = stas.index(signature)
    return stas[start:stas.index("\n}", start)+2]

program = r'''
#include <cassert>
#include <atomic>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include "smo-tas/Rewind.h"
#define LK_SCOPE(name)
using u8=unsigned char;using u32=unsigned;using s64=long long;using u64=unsigned long long;
struct Logger {
    static inline int calls;
    static inline std::string last;
    template<class... Args> static void log(const char* fmt,Args... args) {
        char text[512]; std::snprintf(text,sizeof(text),fmt,args...); last=text; ++calls;
    }
};
constexpr unsigned MiB=1024*1024;
namespace nn::hid {using NpadStyleTag=unsigned;}
using f32=float;
namespace sead {
struct Vector3f {float x,y,z;};struct Vector2f {float x,y;};using Quatf=int;
struct BitFlag32 {
    u32 v=0;
    BitFlag32& operator=(u32 n){v=n;return *this;}
    operator u32() const{return v;}
    bool isOnBit(unsigned i){return v&(1u<<i);}
    void makeAllZero(){v=0;}
};
struct Controller {enum {cPadIdx_1=30};};
struct AccelerometerAddon {bool mIsEnable;Vector3f mAcceleration;};
struct Heap {
    size_t room;
    size_t getMaxAllocatableSize(int){return room;}
    void* tryAlloc(unsigned bytes,int){
        assert(bytes<=room);room-=bytes;
        auto* block=static_cast<size_t*>(::operator new(sizeof(size_t)+bytes));
        *block=bytes;
        return block+1;
    }
    void free(void* p){
        auto* block=static_cast<size_t*>(p)-1;
        room+=*block;::operator delete(block);
    }
    void destroy();
} history{1660368}, gui{3*MiB}, scene{180*MiB}, scratch{};
Heap *sceneHeap=nullptr, *historyHeap=&history, *expected=&gui, *reject=nullptr;
bool currentScratch=false;
bool live=false,failCreate=false;
struct FrameHeap {
    static Heap* tryCreate(unsigned bytes,const char*,Heap* parent){
        if(parent->room<bytes)return nullptr;
        assert(parent==expected && !live && bytes==2*MiB);
        if(parent==reject){expected=&history;return nullptr;}
        if(failCreate)return nullptr;
        live=true;return &scratch;
    }
};
void Heap::destroy(){assert(this==&scratch && live && !currentScratch);live=false;}
struct ScopedCurrentHeapSetter{
    explicit ScopedCurrentHeapSetter(Heap* h){if(h==&scratch){assert(live);currentScratch=true;}else assert(h==&history);}
    ~ScopedCurrentHeapSetter(){assert(live==currentScratch);currentScratch=false;}};
struct Stream{enum class Modes{Binary};};
struct RamWriteStream{
    struct {u32 mCurrentPos=0;} mSrc;
    u8* data;u32 len;
    RamWriteStream(u8* p,u32 n,Stream::Modes):data(p),len(n){assert(currentScratch);}
    ~RamWriteStream(){assert(currentScratch); }
};
}
struct DevGuiManager {
    static DevGuiManager* instance(){static DevGuiManager d;return &d;}
    sead::Heap* getHeap(){return sead::historyHeap;}
};
namespace al {
sead::Heap* getSceneHeap(){return sead::sceneHeap;}
struct Scene{} stage,old;
void setNerve(void*,int*){}
struct PadGyroAddon {bool enabled;sead::Vector3f mAngularVelocity,mAngle,mSide,mUp,mFront;};
struct NpadController {
    sead::BitFlag32 mPadHold,mPadTrig,mPadRelease,mPadRepeat;
    u32 mPadHoldCounts[32]{};
    u8 mPadRepeatDelays[32]{},mPadRepeatPulses[32]{};
    int mIdleFrame=0,mSixAxisSensorCount=0;
    u32 mNpadStyleIndex=0;
    sead::Vector2f mLeftStick{},mRightStick{};
    sead::AccelerometerAddon accel[2]{};
    PadGyroAddon gyro[2]{};
    void calc(){
        auto& n=mPadHoldCounts[0];n=(mPadHold&1)?n+1:0;
        mPadRepeat=n>mPadRepeatDelays[0] && n%3==1;
    }
} pad1,pad2;
struct ByamlWriter{
    static inline unsigned len=0x22d9c;
    static inline bool shortWrite=false;
    ByamlWriter(sead::Heap* h,bool){assert(sead::live && h==&sead::scratch);}
    ~ByamlWriter(){assert(sead::currentScratch);}
    unsigned calcPackSize(){return len;}
    void write(sead::RamWriteStream* s){assert(s->len==len);s->mSrc.mCurrentPos=len-shortWrite;*s->data=42;}
};
struct ByamlIter {
    static inline bool root=true,key=true,opening=false;
    bool mRootNode=root;
    ByamlIter(const u8* p){assert(*p==42);}
    bool tryGetBoolByKey(bool* v,const char* name) {
        assert(!std::strcmp(name,"IsPlayDemoOpening"));*v=opening;return key;
    }
};
}
namespace TasController {
    al::NpadController* pads[]={&al::pad1,&al::pad2};
    auto get(int i){return pads[i];}
}
namespace TasRandom {unsigned stateWords[]={1,2,3,4};unsigned* rng=stateWords;auto state(){return rng;}}
int playerReads=0;int* tryGetPlayerActorHakoniwa(){++playerReads;return &playerReads;}
int* tryGetPlayerActor(){return &playerReads;}
sead::Vector3f pos{10,0,0};
namespace al {auto getTrans(int*){return pos;}int getQuat(int*){return 20;}sead::Vector3f getVelocity(int*){return {30,0,0};}}
struct GameDataFile{int mCurrentHealth=2;GameDataFile* getPlayerHitPointData(){return this;}bool ok=true;bool tryWriteByByaml(al::ByamlWriter*){return ok;}} file;
struct GameDataHolder {
    GameDataFile* playing=&file;int slot=0;bool mIsRequireSave=false,mNextFile=false,mIsStageChanging=false,busy=false;
    unsigned mRequireSaveFrame=0;
    auto getGameDataFile(){return playing;}int getPlayingFileId(){return slot;}
    bool getSaveDataAccessSequence(){return true;}
} holder;
GameDataHolder* active=&holder;
auto tryGetGameDataHolder(){return active;}
namespace GameDataFunction {const char* stage="Stage";auto getCurrentStageName(GameDataHolder*){return stage;}}
namespace SaveDataAccessFunction {bool isDoneSave(GameDataHolder* h){return !h->busy;}}
bool installed=true;
constexpr int maxWorlds=20;
struct Layout {unsigned GameDataFile_mCurrentWorldId=0,PadGyroAddon_mGyroStatus=0;} offsets,*layout=&offsets;
int world=2;
template<class T>T& field(GameDataFile*,unsigned){return world;}
template<class T>T& field(al::PadGyroAddon* g,unsigned){return g->enabled;}
struct Temporary{u8 banks[2*3*64*256];} atStart;
std::atomic<bool> seedPending=false;
struct TalkState{void read(GameDataFile*){}void write(GameDataFile*)const{}};
struct SceneEntry{struct Text{const char* value="Stage";} stage,start,placement,checkpoint,restart;
    int scenario=1,nextWorld=2,home=2;bool warp=false,hole=false,request=true;} current;
void samplePlayerDetail(int*,sead::Vector3f&,const char*&){}
void logEntryDifference(const SceneEntry&){}
struct Addons {
    sead::AccelerometerAddon* accel;
    al::PadGyroAddon* gyro;
    bool find(al::NpadController* p,int side){accel=&p->accel[side];gyro=&p->gyro[side];return true;}
};
''' + between(source,"struct PadState {","const char* saveError(") + r'''
struct CmdController {int player;struct {int x,y;}stickL,stickR;u64 buttons[1];};
struct Command {unsigned size;CmdController* data;};
namespace hk {template<class T> struct ValueOrResult{
 T cmd;bool hasValue(){return true;}T& getInnerValue(){return cmd;}
};}
u64 convertButtonsSTASToSead(u64 b){return b;}
struct Script {
    int index=22;
    CmdController cmd{};
    int cursor(){return index;}
    void restoreCursor(int n){index=n;}
    bool is2P(){return true;}
    int getFrames(){return 3000;}
    hk::ValueOrResult<Command> tryReadCommand(){
        int step=index/2,player=index++%2;
        cmd.player=player;cmd.buttons[0]=(step+player)%6<4 ? 1:2;
        cmd.stickL.x=step*16;
        return {{sizeof(cmd),&cmd}};
    }
} script;
struct GhostManager {static GhostManager* instance(){static GhostManager g;return &g;}
 bool isRecording(){return false;}void setNerveRecordEnd(){}};
struct {int Update;} NrvSTAS;
auto* tryGetStageScene(){return &al::stage;}
struct STAS {
''' + between(header,"    struct Snapshot;", "    bool restoreGame(") + r'''
    Script* mScript=&script; s64 mCurFrame=-1,mNextFrame=-1;u64 mPrevButtons[2]{};
    al::NpadController* mMotionControllers[2]{};bool mActiveMotion[2][2]{};
    const char *mCurMarTASer="",*mCurCapTASer="";
    bool mIsUseAbsJoystick=false,mWarnedMotion=false,mSavedDone=false,mIsSpeedupDone=false;
    u32 mSavedSpeed=1,mSpeed=1,mSavedUntil=0,mSpeedupFrame=0,mTarget=0;bool mPauseAtTarget=true,mKeepSpeedAtTarget=false;u32 mUserSpeed=0;
    bool mIsSeparatePlay=true,mReloading=false;
    int mOriginalSensorCounts[2]{};u32 mOriginalStyles[2]{};
    enum {End=1,Seek=2,Kill=4,NewStage=4,Immediate=1,Pending=2};
    unsigned mFinishTasks=0;
    std::atomic<unsigned char> mStartTasks=0;
    al::Scene* mInitialStage=nullptr;
    bool seeking(){return mFinishTasks&Seek;}
    bool isRunning(){return !mReloading;}
    bool isSeparatePlayScene(){return true;}
    bool waitingForPlacement(){return false;}
    struct Mode {bool failed(){return false;}};Mode applyPlayerMode(){return {};}
    void endScript(){assert(false);}
    void stageInitialized(al::Scene*);bool resolvePendingStart(al::Scene*);
    void beginSeek();void cancelRewind();bool restorePlayback();void exeUpdate();
    void applyCommand(Command* cmd){
        if(cmd->data->player==1)mNextFrame=mCurFrame+1+(mScript->index%10==0);
        do {
''' + between(stas,"case CommandType::CONTROLLER: {","case CommandType::MOTION:").split("{",1)[1].rsplit("}",1)[0] + r'''
        }while(false);
    }
};
''' + between(source, "const char* saveError(", "} // namespace") + between(
    source, "struct STAS::Snapshot", "bool STAS::restoreGame(") + between(
    source, "bool STAS::restorePlayback()", "bool STAS::installCheckpointHooks") + "\n".join(
        method(signature) for signature in ["void STAS::stageInitialized(", "bool STAS::resolvePendingStart(",
            "void STAS::beginSeek()", "void STAS::cancelRewind()", "void STAS::exeUpdate()"]) + r'''

// Use the actual start gate, snapshot, cursor, input injection, pad restore
// and first-movement comparison on a boundary with a held input and motion.
void boundary(){
    STAS t;
    t.mCurFrame=2693;t.mNextFrame=2693;t.mSpeed=10;t.mSpeedupFrame=2900;
    t.mMotionControllers[1]=&al::pad2;t.mActiveMotion[1][0]=true;
    al::pad2.mSixAxisSensorCount=2;al::pad2.mNpadStyleIndex=4;
    al::pad2.gyro[0].mAngularVelocity.x=9;
    al::pad1.mPadRepeatDelays[0]=2;
    t.exeUpdate();assert(t.mCurFrame==2694);
    t.stageInitialized(&al::stage);
    auto run=[&]{
        std::vector<int> out;
        for(int frame=2695;frame<=2771;++frame) {
            al::pad1.calc();al::pad2.calc(); // outer ControllerMgr before movement
            assert(t.resolvePendingStart(&al::stage));
            t.exeUpdate();
            assert(t.mCurFrame==frame && t.mActiveMotion[1][0] && t.mMotionControllers[1]==&al::pad2);
            for(auto* pad:TasController::pads){
                for(int v:{int(pad->mPadHold),int(pad->mPadTrig),int(pad->mPadRelease),int(pad->mPadRepeat),
                    int(pad->mPadHoldCounts[0]),int(pad->mLeftStick.x*32767),int(pad->mNpadStyleIndex),
                    int(pad->gyro[0].mAngularVelocity.x)}) out.push_back(v);
            }
            auto& word=TasRandom::rng[3];word=word*31+al::pad1.mPadHold;
            pos.x+=int(word%17);
            out.push_back(frame);out.push_back(script.cursor());out.push_back(word);out.push_back(pos.x);
            if(t.mFirstMovement){assert(frame==2695);t.finishFirstMovement();}
        }
        return out;
    };
    auto before=script.cursor();auto ref=run();
    auto* p=t.mCheckpoints.atOrBefore(2771);
    assert(p && p->frame==2695 && p->state.frame==2694 && p->state.cursor==before && p->state.after.frame==2695);
    for(int i=0;i<2;++i){
        t.mTarget=2771;assert(t.selectCheckpoint());
        t.mRestored=t.mReloading=true;
        t.mSpeed=1;t.mSpeedupFrame=55;
        t.mMotionControllers[1]=nullptr;t.mActiveMotion[1][0]=false;
        al::pad1={};al::pad2={};TasRandom::rng[3]=123;pos.x=10;
        t.stageInitialized(&al::stage);
        assert(t.resolvePendingStart(&al::old) && t.mReloading && t.mStartTasks);
        assert(run()==ref);
        assert(Logger::last.find("first movement match=1 init-rng=0 frame=2695/2695")!=std::string::npos);
        assert(t.seeking() && !t.mResume && !t.mReloading);
        t.cancelRewind();assert(t.mSpeed==10 && t.mSpeedupFrame==2900);
    }
    t.clearCheckpoints();
}
int main(){
    STAS t;
    using namespace sead;
    auto initial=history.room;
    assert(initial<STAS::writerSize+4096);
    static_assert(STAS::Timeline::maxPayload+sizeof(STAS::Timeline::Entry)+STAS::writerSize<=4*MiB);
    auto fail=[&](std::string reason) {
        int before=Logger::calls;
        assert(!t.captureCheckpoint(true));
        assert(!live && history.room==initial && !t.mCheckpoints.atOrBefore(0));
        assert(Logger::calls==before+1 && Logger::last.find("frame=0 reason="+reason)!=std::string::npos);
    };
    assert(!t.selectCheckpoint() && Logger::last.find("no-checkpoint")!=std::string::npos);
    installed=false;fail("hooks");installed=true;
    t.mScript=nullptr;fail("no-script");t.mScript=&script;
    active=nullptr;fail("no-holder");active=&holder;
    holder.playing=nullptr;fail("no-file");holder.playing=&file;
    TasRandom::rng=nullptr;fail("no-rng");TasRandom::rng=TasRandom::stateWords;
    holder.slot=-1;fail("invalid-slot");holder.slot=5;fail("invalid-slot");holder.slot=0;
    current.stage.value="";fail("no-startStage");current.stage.value="Stage";
    GameDataFunction::stage=nullptr;fail("no-stage");
    GameDataFunction::stage="Other";fail("stage-mismatch");GameDataFunction::stage="Stage";
    TasController::pads[0]=nullptr;fail("no-pad1");TasController::pads[0]=&al::pad1;
    TasController::pads[1]=nullptr;fail("no-pad2");
    TasController::pads[1]=&al::pad1;fail("shared-pad");TasController::pads[1]=&al::pad2;
    historyHeap=nullptr;fail("no-scratch-heap");historyHeap=&history;
    t.mScratchParent=&gui;
    gui.room=2*MiB-1;fail("scratch-space");gui.room=2*MiB;
    failCreate=true;fail("scratch-create");failCreate=false;
    file.ok=false;
    sceneHeap=&scene;expected=&scene;history.room=initial=3*MiB;
    fail("byaml-write");
    reject=&scene;fail("byaml-write");assert(expected==&history);reject=nullptr;
    scene.room=2*MiB-1;fail("byaml-write");
    history.room=initial=1660368;expected=&gui;fail("byaml-write");
    scene.room=180*MiB;expected=&scene;gui.room=1630224;file.ok=true;
    using Writer=al::ByamlWriter;using Iter=al::ByamlIter;
    Writer::len=15;fail("pack-size");Writer::len=2*MiB;fail("pack-size");
    Writer::len=0x22d9c;
    Writer::shortWrite=true;fail("stream-size");Writer::shortWrite=false;
    Iter::root=false;fail("byaml-root");Iter::root=true;
    Iter::key=false;fail("byaml-opening-key");Iter::key=true;
    Iter::opening=true;fail("opening-save");Iter::opening=false;
    for(int i=0;i<40;++i){
        t.mCurFrame=i*100-1;
        assert(t.captureCheckpoint(i!=0) && !live && history.room==initial);
        assert(Logger::last.find("TAS checkpoint frame=")==0);
    }
    t.mCurFrame=-1;
    assert(!t.captureCheckpoint(true) && Logger::last.find("duplicate-zero")!=std::string::npos);
    assert(t.mCheckpoints.atOrBefore(100)->frame==0);
    holder.busy=true;assert(!t.selectCheckpoint() && Logger::last.find("save-busy")!=std::string::npos);
    holder.busy=false;assert(t.selectCheckpoint() && !t.mResume->frame && t.mResume->state.random[3]==4);
    auto& pose=t.mResume->state;assert(playerReads==1 && pose.position.x==10 && pose.rotation==20 && pose.velocity.x==30 && pose.health==2);
    t.mTarget=3900;assert(t.selectCheckpoint() && t.mResume->frame==3900);
    auto& arrival=t.mResume->state.entry;
    arrival.warp=true;assert(t.selectCheckpoint() && t.mResume->frame==3900);
    world=3;assert(t.selectCheckpoint() && t.mResume->frame==3800);
    assert(Logger::last.find("world-not-resident")!=std::string::npos);
    world=2;arrival.home=3;assert(t.selectCheckpoint() && t.mResume->frame==3800);
    arrival.home=2;arrival.hole=true;assert(t.selectCheckpoint() && t.mResume->frame==3800);
    t.mTarget=0;pose.entry.warp=true;assert(!t.selectCheckpoint());pose.entry.warp=false;
    Writer::len=STAS::Timeline::maxPayload;
    t.mCurFrame=3999;assert(!t.captureCheckpoint(true) && Logger::last.find("history-alloc")!=std::string::npos);
    assert(t.mCheckpoints.atOrBefore(4000)->frame==0);
    t.clearCheckpoints();assert(history.room==initial);
    Writer::len=111916;boundary();
}
'''
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / 'capture'
    subprocess.run(['clang++', '-std=c++20', '-fsanitize=address,undefined', '-I', root / 'include',
                    '-x', 'c++', '-', '-o', exe], input=program, text=True, check=True)
    subprocess.run([exe], check=True)
