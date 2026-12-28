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
#include "devgui/settings/LeafWind.h"
#include <cassert>
#include <atomic>
#include <vector>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include <typeinfo>
#include "smo-tas/Rewind.h"
#define LK_SCOPE(name)
using u8=unsigned char;using u32=unsigned;using s64=long long;using u64=unsigned long long;
struct Logger {
    static inline int calls;
    static inline std::string last, movement;
    static inline std::vector<std::string> trace;
    template<class... Args> static void log(const char* fmt,Args... args) {
        char text[512];
        if constexpr(sizeof...(args))std::snprintf(text,sizeof(text),fmt,args...);
        else std::snprintf(text,sizeof(text),"%s",fmt);
        last=text; ++calls;
        if(last.starts_with("Rewind: rng "))trace.push_back(last);
        if(last.starts_with("Rewind: first movement match="))movement=last;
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
struct Scene {
    Scene* getNerveKeeper(){return this;}
    Scene* getCurrentNerve(){return this;}
    sead::Vector3f mPos{},mAt{};
} stage,old;
const Scene& getLookAtCamera(Scene* scene,int){return *scene;}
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
namespace al {struct LiveActor {virtual ~LiveActor()=default;};}
struct PlayerRippleGenerator {
    const al::LiveActor* owner;
    u8 pad[0x38];
    void *hands,*spine;
};
struct PlayerActorHakoniwa : al::LiveActor {PlayerRippleGenerator* mRippleGenerator=nullptr;} mario;
int playerReads=0;
auto* tryGetPlayerActorHakoniwa(){++playerReads;return &mario;}
al::LiveActor* actor=&mario;
auto* tryGetPlayerActor(){return actor;}
sead::Vector3f pos{10,0,0};
namespace al {auto getTrans(LiveActor*){return pos;}int getQuat(LiveActor*){return 20;}sead::Vector3f getVelocity(LiveActor*){return {30,0,0};}}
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
''' + between(source,"template<class T>", "// Never retain") + r'''
template<class T>T& field(GameDataFile*,unsigned){return world;}
template<class T>T& field(al::PadGyroAddon* g,unsigned){return g->enabled;}
struct Temporary{u8 banks[2*3*64*256];} atStart;
std::atomic<bool> seedPending=false;
struct TalkState{void read(GameDataFile*){}void write(GameDataFile*)const{}};
namespace FallRescue {
struct SavedPoses {};
SavedPoses savePoses(PlayerActorHakoniwa*){return {};}
void restorePoses(PlayerActorHakoniwa*, SavedPoses){}
}
struct ShopTalk {
    int shown=1;
    void read(GameDataFile*) { shown=7; }
};
struct SceneEntry{ShopTalk shopTalk;struct Text{const char* value="Stage";} stage,start,placement,checkpoint,restart,sourceStage;
    int scenario=1,nextWorld=2,home=2,shopStatus=0;bool warp=false,hole=false,request=true,miss=false;
    bool hasSeed=false,seedApplied=false,hasBgm=false,shopBgm=false,anyBgm=false;u32 seed[4]{};} current;
void samplePlayerDetail(al::LiveActor*,sead::Vector3f&,const char*&){}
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
#ifdef LUNAKIT_TAS_DETERMINISM
// Exercise the real trace boundary with simulated main text, callers and TLS.
u32 textWords[11];
namespace TasRandom {uintptr_t base=reinterpret_cast<uintptr_t>(textWords);}
namespace hk::ro {
struct Module {
    auto text()const{return *this;}
    auto size()const{return 0xc00000;}
    auto start()const{return TasRandom::base;}
    auto end()const{return start()+size();}
} module;
auto getMainModule(){return &module;}
auto getSelfModule(){return &module;}
}
namespace hk::svc {int thread;void* getTLSPtr(){return &thread+thread;}}
namespace hk::util {
u32 caller;
void visitReturnAddresses(auto visit,int) {
    visit(TasRandom::base-16,0);
    visit(TasRandom::base+0x692f40,1);
    visit(TasRandom::base+caller+4,2);
}
}
u32 orig(void* state) {
    auto* w=static_cast<u32*>(state);
    u32 t=w[0]^(w[0]<<11);
    w[0]=w[1];w[1]=w[2];w[2]=w[3];
    return w[3]=w[3]^(w[3]>>19)^t^(t>>8);
}
#define TrampolineStatic() int
struct HkTrampoline {
    u32 (*invoke)(int,void*);
    bool active=false;
    HkTrampoline(auto f):invoke(f){}
    bool isInstalled(){return active;}
    struct Result {bool failed(){return false;}};
    Result installAtOffset(const hk::ro::Module*,uintptr_t){assert(!active);active=true;return {};}
    Result uninstall(){assert(active);active=false;return {};}
};
''' + between(source, "struct MovementTrace {", "#endif") + r'''
#endif
struct STAS {
''' + between(header,"    s64 rewindDivergenceFrame()", "    void applyCommand(") + between(
    header,"    struct Snapshot;", "    bool restoreGame(") + r'''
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
    bool rewinding(){return mReloading || (mFinishTasks & (Seek|Kill));}
    bool mRestartKeepsSpeed=false;
    bool canRestartScene(bool=false);void restartScene(bool=false);
    void rewindTo(u32 frame){mTarget=frame;}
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
    source, "bool STAS::restorePlayback()", "bool STAS::installCheckpointHooks") + source[
    source.index("bool STAS::canRestartScene("):] + "\n".join(
        method(signature) for signature in ["void STAS::stageInitialized(", "bool STAS::resolvePendingStart(",
            "void STAS::beginSeek()", "void STAS::cancelRewind()", "void STAS::exeUpdate()"]) + r'''

// Restore the inputs to the ripple decision, including heap residue. The
// second scene has a different player, generator and both allocations.
void rippleBoundary(){
    STAS t;
    t.mCurFrame=4057;
    u32 hands[]={1,2,3,4,5,0x80000000}, spine[]={0x7fc01234,7,8,9};
    PlayerRippleGenerator original{&mario,{},hands,spine};
    mario.mRippleGenerator=&original;
    assert(t.captureCheckpoint(false));
    t.mResume=t.mCheckpoints.atOrBefore(4058);
    assert(!t.mResume->state.ripple.present);
    t.clearCheckpoints();
    LeafWind::counts.size=1;
    LeafWind::counts.trees[0].draws[1]=42;
    assert(t.captureCheckpoint(true));
    t.mResume=t.mCheckpoints.atOrBefore(4058);
    assert(t.mResume->state.ripple.present);
    t.finishFirstMovement();
    hands[0]=spine[0]=0;
    mario.mRippleGenerator=nullptr;
    PlayerActorHakoniwa next;
    u32 h[6]{},q[4]{};
    PlayerRippleGenerator live{&mario,{},h,q};
    next.mRippleGenerator=&live;
    actor=&next;
    assert(!t.restorePlayback() && !t.mFirstMovement); // wrong owner
    live.owner=&next;
    live.spine=nullptr;
    assert(!t.restorePlayback() && h[0]==0 && !t.mFirstMovement);
    live.spine=q;
    for(int i=0;i<2;++i){
        memset(h,0xff,sizeof(h));memset(q,0xff,sizeof(q));
        LeafWind::counts={};
        assert(t.restorePlayback() && t.mFirstMovement);
        assert(LeafWind::counts.size==1 && LeafWind::counts.trees[0].draws[1]==42);
        assert(h[0]==1 && q[0]==0x7fc01234);
        assert(!memcmp(h+1,hands+1,sizeof(h)-4) && !memcmp(q+1,spine+1,sizeof(q)-4));
        assert(!hands[0] && !spine[0] && live.hands==h && live.spine==q);
        t.finishFirstMovement();
    }
    actor=&mario;
    t.clearCheckpoints();
}

void historyBoundary(){
    STAS t;
    t.mCurFrame=4057;
    current.hasSeed=true;
    current.seed[2]=42;
    auto finish=[&](int frame){
        assert(t.mFirstMovement);
        t.mCurFrame=frame;
        t.finishFirstMovement();
    };
    assert(t.captureCheckpoint(true));
    finish(4058);
    auto* home=t.mCheckpoints.atOrBefore(4058);
    auto resume=[&](bool applied=true,bool drift=false){
        current=home->state.entry;
        current.seedApplied=applied;
        t.mResume=home;
        auto* rng=TasRandom::rng;
        memcpy(rng,home->state.random,sizeof(home->state.random));
        if(drift)++rng[0];
        seedPending=!applied;
        assert(t.restorePlayback() && t.mCurFrame==4057 && !seedPending);
        assert(home->state.seedMatched==applied && home->state.initMatched==!drift);
        assert(rng[0]==home->state.random[0] && !t.hasRewindDivergence());
        t.mResume=nullptr;
    };
    // Restart, then immediately re-seek the same point. Distinguish a
    // missed startStage from a draw between startStage and movement.
    t.mCurFrame=4888;
    resume(false);
    finish(4058);
    assert(t.rewindDivergenceFrame()==4058);
    resume(true,true);
    finish(4058);
    assert(t.rewindDivergenceFrame()==4058 && t.mRecordedThrough==4888);
    resume();
    finish(4058);
    t.mCurFrame=4484;
    assert(!t.captureCheckpoint(true) && t.rewindDivergenceFrame()==4485);
    assert(!t.mCheckpoints.after(4058)); // even without a later checkpoint

    resume();
    finish(4058);
    t.mCurFrame=10915;
    current.seedApplied=false;
    current.placement.value="obj93";
    assert(t.captureCheckpoint(true));
    finish(10916);
    auto* secret=t.mCheckpoints.after(4058);
    assert(secret && secret->frame==10916);
    t.mCurFrame=11161;
    for(bool mismatch:{true,false}){
        resume();
        if(mismatch)++TasRandom::rng[1];
        finish(4058);
        t.mCurFrame=4484;
        assert(!t.captureCheckpoint(true));
        t.cancelRewind();
        assert(t.rewindDivergenceFrame()==(mismatch?4058:4485));
        assert(t.mCheckpoints.atOrBefore(10753)==home && t.mCheckpoints.after(4058)==secret);
        t.mCurFrame=11269;
        assert(!t.captureCheckpoint(true)); // no append beyond the old route either
        t.restartScene();
        assert(t.mTarget==4058);
    }
    resume();
    finish(4058);
    t.mCurFrame=10916; // never entered the expected scene
    assert(t.rewindDivergenceFrame()==10916);
    assert(!t.captureCheckpoint(true));
    t.restartScene();
    assert(t.mTarget==4058 && t.mRecordedThrough==11161);
    t.beginSeek();
    assert(!t.canRestartScene() && t.canRestartScene(true));
    t.mTarget=12000;
    t.restartScene(true);
    assert(!t.seeking() && t.mTarget==4058);
    for(int error:{1,2,0}){
        resume();
        finish(4058);
        t.mCurFrame=10915;
        current=secret->state.entry;
        if(error==1)current.placement.value="wrong";
        if(error==2)++script.index;
        al::ByamlWriter::shortWrite=true; // a replay must not pack a new save
        assert(t.captureCheckpoint(true)==!error);
        al::ByamlWriter::shortWrite=false;
        assert(t.mCheckpoints.after(4058)==secret);
        if(error){
            assert(!t.mFirstMovement && t.rewindDivergenceFrame()==10916);
        }else{
            assert(t.mFirstMovement==&secret->state);
            finish(10916);
            assert(!t.hasRewindDivergence());
            t.restartScene();
            assert(t.mTarget==10916);
        }
    }
    t.clearCheckpoints();
    assert(!t.hasRewindDivergence() && t.mRecordedThrough==-1);
    current={};
}

#ifdef LUNAKIT_TAS_DETERMINISM
void rngBoundary(){
    STAS t;
    Logger::trace.clear();
    t.mCurFrame=4057;
    assert(t.captureCheckpoint(false) && !traceDraw.active);
    t.clearCheckpoints();
    beginMovementTrace();
    assert(!traceDraw.active); // unexpected instructions
    ''' + between(source, "constexpr u32 getU32[]", "    const auto* module = hk::ro::getMainModule();") + r'''
    memcpy(textWords,getU32,sizeof(textWords));
    // Synthetic split at draw 580. The two terminal states are from frame 4058.
    u32 start[]={0xd84a7fde,0xad85326e,0xac32a4a1,0xcfdd7311};
    memcpy(TasRandom::rng,start,sizeof(start));
    assert(t.captureCheckpoint(true) && traceDraw.active);
    auto* point=t.mCheckpoints.atOrBefore(4058);
    auto draw=[&](unsigned caller){
        hk::util::caller=caller;
        const auto result=traceDraw.invoke(0,TasRandom::rng);
        assert(result==TasRandom::rng[3]);
    };
    u32 local[]={1,2,3,4};
    traceDraw.invoke(0,local);
    hk::svc::thread=1;draw(0x333);hk::svc::thread=0;
    assert(!movementTrace.draws);
    memcpy(TasRandom::rng,start,sizeof(start));
    auto finish=[&]{
        t.mCurFrame=4058;
        t.finishFirstMovement();
        assert(!traceDraw.active && !t.mFirstMovement);
    };
    for(auto id:{0x100,0x200,0x100,0x200})draw(id);
    finish();
    auto& ref=point->state.trace;
    assert(ref.draws==4 && ref.used==2 && ref.sites[0].count==2 && Logger::trace.empty());
    const u32 expected[]={0x44e251bb,0xc0700d0b,0xf95eae08,0xdd3f0fc9};
    assert(!memcmp(TasRandom::rng,expected,sizeof(expected)));
    for(int extra:{9,9,0}){
        memcpy(TasRandom::rng,start,sizeof(start));
        t.mResume=point;
        assert(t.restorePlayback() && traceDraw.active && point->state.initMatched);
        for(auto id:{0x100,0x200,0x100,0x200})draw(id);
        for(int i=0;i<extra;++i)draw(0x300);
        finish();
        assert(ref.draws==4);
        assert(t.rewindDivergenceFrame()==(extra ? 4058 : -1));
        if(extra){
            const u32 replay[]={0x60236b99,0x44c4ab7d,0x65b1ee72,0xbcc4a5ac};
            assert(!memcmp(TasRandom::rng,replay,sizeof(replay)));
            assert(Logger::trace.size()==3);
            assert(Logger::trace[0].find("hook=1/1 draws=13/4 dropped=0/0 prefix=4")!=std::string::npos);
            assert(Logger::trace[2].find("count=9/0 first-diff=1/0 bl=692f3c,300,")!=std::string::npos);
        }else{
            assert(Logger::trace.size()==1);
            assert(Logger::trace[0].find("hook=1/1 draws=4/4 dropped=0/0 prefix=4")!=std::string::npos);
        }
        Logger::trace.clear();
    }
    // Identical terminal RNG, but the consumers traded places.
    assert(t.restorePlayback());
    for(auto id:{0x200,0x100,0x200,0x100})draw(id);
    finish();
    assert(!memcmp(TasRandom::rng,expected,sizeof(expected)));
    assert(t.rewindDivergenceFrame()==4058);
    assert(Logger::trace.size()==4 && Logger::trace[0].find("prefix=0")!=std::string::npos);
    assert(Logger::trace[2].find("count=2/2 first-diff=1/0")!=std::string::npos);
    assert(Logger::trace[3].find("count=2/2 first-diff=0/1")!=std::string::npos);
    MovementTrace full{};
    for(unsigned i=0;i<1100;++i)full.record({{i+1}});
    full.record({{1}});
    assert(full.draws==1101 && full.dropped==1036 && full.sites[0].count==2);
    assert(!full.orderDiffers(full,start));
    assert(t.restorePlayback() && traceDraw.active);
    t.clearCheckpoints();
    assert(!traceDraw.active && !t.mFirstMovement);
}
#endif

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
        assert(Logger::movement.find("first movement match=1 init-rng=0 frame=2695/2695")!=std::string::npos);
        assert(t.rewindDivergenceFrame()==2695);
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
    }
    t.mCurFrame=-1;
    assert(!t.captureCheckpoint(true) && Logger::last.find("duplicate-zero")!=std::string::npos);
    assert(t.mCheckpoints.atOrBefore(100)->frame==0);
    t.mCurFrame=0;
    assert(t.canRestartScene(true));
    holder.busy=true;
    assert(!t.canRestartScene(true));
    t.mCurFrame=-1;
    assert(!t.selectCheckpoint() && Logger::last.find("save-busy")!=std::string::npos);
    holder.busy=false;assert(t.selectCheckpoint() && !t.mResume->frame && t.mResume->state.random[3]==4);
    auto& pose=t.mResume->state;assert(playerReads==1 && pose.position.x==10 && pose.rotation==20 && pose.velocity.x==30 && pose.health==2);
    assert(pose.entry.shopTalk.shown==7);
    t.mTarget=3900;assert(t.selectCheckpoint() && t.mResume->frame==3900);
    assert(t.mResume->state.entry.shopTalk.shown==1);
    auto& arrival=t.mResume->state.entry;
    arrival.warp=true;assert(t.selectCheckpoint() && t.mResume->frame==3900);
    world=3;assert(t.selectCheckpoint() && t.mResume->frame==3800);
    assert(Logger::last.find("world-not-resident")!=std::string::npos);
    world=2;arrival.home=3;assert(t.selectCheckpoint() && t.mResume->frame==3800);
    arrival.home=2;arrival.hole=true;assert(t.selectCheckpoint() && t.mResume->frame==3800);
    t.mTarget=0;pose.entry.warp=true;assert(!t.selectCheckpoint());pose.entry.warp=false;
    // Verify entryError catches shopStatus mismatch and shouldResetSoundForRewind matches saved BGM.
    t.mResume=t.mCheckpoints.atOrBefore(3900);
    auto& rs=t.mResume->state;
    const bool prevWarp=rs.entry.warp;
    rs.entry.warp=false;
    rs.entry.shopStatus=1; current.shopStatus=0;
    assert(rs.entryError() && !strcmp(rs.entryError(), "shop-status"));
    current.shopStatus=1; assert(!rs.entryError());
    rs.entry.shopStatus=0; current.shopStatus=0;
    rs.entry.warp=prevWarp;
    rs.entry.hasBgm=true; rs.entry.shopBgm=false; assert(t.shouldResetSoundForRewind());
    rs.entry.shopBgm=true; assert(!t.shouldResetSoundForRewind());
    rs.entry.hasBgm=false; rs.entry.shopBgm=false; assert(!t.shouldResetSoundForRewind());
    t.mResume=nullptr;
    Writer::len=STAS::Timeline::maxPayload;
    t.mCurFrame=3999;assert(!t.captureCheckpoint(true) && Logger::last.find("history-alloc")!=std::string::npos);
    assert(t.mCheckpoints.atOrBefore(4000)->frame==0);
    t.clearCheckpoints();assert(history.room==initial);
    Writer::len=111916;boundary();rippleBoundary();historyBoundary();
#ifdef LUNAKIT_TAS_DETERMINISM
    rngBoundary();
#endif
}
'''
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / 'capture'
    for flags in ([], ['-DLUNAKIT_TAS_DETERMINISM=1']):
        subprocess.run(['clang++', '-std=c++20', '-fsanitize=address,undefined', *flags, '-I', root / 'include',
                        '-x', 'c++', '-', '-o', exe], input=program, text=True, check=True)
        subprocess.run([exe], check=True)
