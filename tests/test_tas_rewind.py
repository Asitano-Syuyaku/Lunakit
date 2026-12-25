import pathlib
import subprocess
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as directory:
    exe = pathlib.Path(directory) / "rewind"
    subprocess.run(["c++", "-std=c++17", "-I", str(root / "include"), "-x", "c++", "-", "-o", str(exe)],
                   check=True, text=True, input=r"""
#include <cassert>
#include "smo-tas/Rewind.h"
struct Heap {
    int balance=0;bool fail=false;
    unsigned getMaxAllocatableSize(int){return 120;}
    void* tryAlloc(unsigned n,int){ if(fail)return nullptr; ++balance; return ::operator new(n); }
    void free(void* p){--balance;::operator delete(p);}
};
using namespace rewindTas;
static_assert(back(0, 60)==0 && back(59,60)==0 && back(60,60)==0);
static_assert(back(301,300)==1 && back(700,60)==640);
int main() {
    Storage<4,32> pages;
    assert(!pages.tryAlloc(129,8));
    auto* a=pages.tryAlloc(33,8);
    auto* b=pages.tryAlloc(64,8);
    assert(a && b && a!=b && !pages.tryAlloc(1,8));
    pages.free(a);
    assert(!pages.tryAlloc(65,8));
    pages.free(b);
    assert(pages.tryAlloc(128,8)==a);
    Heap heap;
    Checkpoints<int,120> points;
    assert(!points.atOrBefore(0));
    auto* zero=points.allocate(&heap,0,16);
    assert(zero && zero->bytes==40);
    zero->data()[15]=42;
    points.allocate(&heap,100,16);
    points.allocate(&heap,200,16);
    assert(points.atOrBefore(199)->frame==100 && points.atOrBefore(200)->frame==200);
    assert(points.allocate(&heap,300,16) && heap.balance==3);
    assert(points.atOrBefore(199)==zero && zero->data()[15]==42);
    assert(!points.allocate(&heap,400,121) && heap.balance==3);
    assert(!points.allocate(&heap,200,16) && !points.allocate(&heap,250,16));
    assert(heap.balance==3 && points.atOrBefore(400)->frame==300);
    assert(points.evictedThrough()==100 && points.after(0)->frame==200);
    assert(points.after(200)->frame==300 && !points.after(300));
    heap.fail=true;
    assert(!points.allocate(&heap,301,16) && heap.balance==1);
    assert(points.atOrBefore(1000)==zero && !points.evict(&heap));
    points.clear(&heap);
    assert(heap.balance==0 && !points.atOrBefore(0) && !points.evictedThrough());
}
""")
    subprocess.run([str(exe)], check=True)

# Exercise the real rewind transitions with a controllable scene and reload guard.
source = (root / "src/smo-tas/STAS.cpp").read_text()
header = (root / "include/smo-tas/STAS.h").read_text()
checkpoint = (root / "src/smo-tas/Checkpoint.cpp").read_text()
placement = checkpoint[checkpoint.index("bool STAS::waitingForPlacement()"):checkpoint.index("bool STAS::restorePlayback()")]
def method(name):
    start = source.index(("bool" if name=="resolvePendingStart" else "void") + " STAS::" + name + "(")
    return source[start:source.index("\n}", start) + 2]

with tempfile.TemporaryDirectory() as directory:
    exe = pathlib.Path(directory) / "reload"
    subprocess.run(["c++", "-std=c++17", "-x", "c++", "-", "-o", str(exe)],
                   check=True, text=True, input=r"""
#include <cassert>
#include <atomic>
#define LK_SCOPE(name)
#include <initializer_list>
using u32 = unsigned;
struct Scene { Scene* getNerveKeeper(){return this;} } stage;
Scene* liveStage=&stage;
Scene* tryGetStageScene(){return liveStage;}
#include <cstring>
struct File {
    int mCurrentHealth=3;
    File* getGameDataFile(){return this;}
    File* getPlayerHitPointData(){return this;}
} save;
File* tryGetPlayerActorHakoniwa(){return &save;}
File* tryGetGameDataHolder(){return &save;}
struct Entry {struct {const char* value="stage";} stage; int scenario=2;} current;
struct Snapshot {
    bool sceneStart=true;
    File* file=&save;
    Entry entry;
    int health=2,position=11,rotation=12,velocity=13;
};
namespace PlayerHelper {
    constexpr int ReloadPlacementFrame=11;
    int placements=0;
    void placeAfterReload(File* player,int pos,int quat,int velocity){
        assert(player==&save && pos==11 && quat==12 && velocity==13);
        ++placements;
    }
}
struct StageSceneNrvStagePause {static inline int sInstance;};
namespace al {
    using Scene=::Scene;
    bool paused=false;
    bool isNerve(Scene*,int*){return paused;}
    void setNerve(void*,int*){}
}
namespace CategoryReloadScene {
    int kills=0;
    bool allowed=false;
    bool lastStopShopBgm=false;
    bool tryReloadAtEntranceForTas(Scene*, bool stopShopBgm=false){
        if(!allowed)return false;
        lastStopShopBgm=stopShopBgm;
        ++kills;
        return true;
    }
}
struct WindowStagePause {
    bool paused=false;
    bool getStagePaused(){return paused;}
    void tryTogglePause(){paused=!paused;}
} win;
constexpr int windowNameStagePause=0;
struct DevGuiManager {
    static DevGuiManager* instance(){static DevGuiManager d;return &d;}
    template<class T>T* getWindow(int){return &win;}
};
struct Script {Snapshot state;int resets=0;void rewindCommands(){++resets;}} script;
struct {int Update,Wait;} NrvSTAS;
struct Logger {static void log(const char*,...){}};
struct STAS {
    enum {End=1,Seek=2,Kill=4};
    unsigned char mFinishTasks=0;
    bool mReloading=false,mSavedDone=false,mIsSpeedupDone=false,mRestored=false;
    enum {Immediate=1,Pending=2,NewStage=4};
    std::atomic<unsigned char> mStartTasks{0};
    Scene* mInitialStage=nullptr;
    Script* mResume=nullptr;
    bool busy=false,match=true,first=false;
    int starts=0,captures=0;
    bool isRunning(){return mScript && !mReloading;}
    bool selectCheckpoint(){if(busy)return false;mResume=mScript;return true;}
    int mPlacementFrames=0;
    u32 mReloadWaitFrames=0;
    bool stopShopBgm=false;
    bool shouldStopShopBgmForRewind() const { return stopShopBgm; }
    bool waitingForPlacement();
    bool restorePlayback(){mCurFrame=399;return match;}
    bool captureCheckpoint(bool atStart){++captures;first=atStart;return true;}
    bool resolvePendingStart(Scene*);
    void beginSeek();
    int mSpeed=1,mSavedSpeed=0,mSpeedupFrame=0,mSavedUntil=0;
    u32 mTarget=0,mCurFrame=628;bool mPauseAtTarget=true,mKeepSpeedAtTarget=false;u32 mUserSpeed=0;
    Script* mScript=&script;
    struct Load {bool failed(){return true;}};
    struct Mode {bool failed(){return false;}};Mode applyPlayerMode(){++starts;return {};}
    Load tryLoadScript(){return {};}
    u32 getFrameCount(){return 700;}
    void endScript(bool=false){cancelRewind();mScript=nullptr;mCurFrame=0;}
    enum class MotionRelease {None,Applied} mMotionRelease=MotionRelease::None;
    bool mActiveMotion[2][2]={};
    void restoreMotion(){}
    void rewindTo(u32);void tryKillForRewind();void finishRewindFrame();
    void cancelRewind();void stageInitialized(Scene*);
""" + "\n".join(line for line in header.splitlines() if "bool rewinding()" in line or "bool hasStartTasks()" in line)
    + "\n};\n" + placement + "\n".join(map(method, ["rewindTo", "tryKillForRewind", "finishRewindFrame",
                                        "cancelRewind", "stageInitialized", "beginSeek", "resolvePendingStart"])) + r"""
int main(){
    using namespace CategoryReloadScene;
    STAS start;
    assert(!start.hasStartTasks());
    start.mStartTasks=STAS::Pending;
    start.stageInitialized(&stage);
    assert(start.hasStartTasks());
    assert(start.resolvePendingStart(&stage) && start.starts==1 && start.captures==1 && start.first);
    assert(!start.hasStartTasks());
    start.stageInitialized(&stage);
    assert(start.resolvePendingStart(&stage) && start.captures==2 && start.first);
    start.mStartTasks=STAS::Immediate;
    assert(start.resolvePendingStart(&stage) && start.captures==3 && !start.first && start.starts==1);
    STAS transition;
    liveStage=nullptr;
    transition.rewindTo(568);
    transition.rewindTo(12); // deferred, no stage
    transition.finishRewindFrame();
    assert(transition.rewinding() && transition.mTarget==568 && !transition.mResume);
    liveStage=&stage;
    transition.finishRewindFrame();
    assert(!transition.rewinding() && !transition.mResume && !kills); // reload refused
    STAS t;
    t.rewindTo(568);
    assert(!t.rewinding() && t.mScript==&script && t.mCurFrame==628 && !script.resets);
    assert(!t.mResume);
    allowed=true;
    t.busy=true;
    t.rewindTo(400);
    assert(!kills && !t.rewinding() && t.mCurFrame==628);
    t.busy=false;
    win.paused=true;
    al::paused=true; // keeper still pausing
    t.rewindTo(568);
    t.rewindTo(1);
    assert(!win.paused && t.rewinding() && !kills && !t.mReloading && t.mTarget==568);
    t.finishRewindFrame();
    assert(!kills && t.rewinding());
    al::paused=false;
    t.stopShopBgm=true;
    t.finishRewindFrame();
    assert(kills==1 && lastStopShopBgm && t.mReloading && !script.resets && t.mScript==&script);
    t.stopShopBgm=false;
    t.rewindTo(7);assert(t.mTarget==568 && kills==1 && t.mResume==&script);
    t.mRestored=true;
    t.rewindTo(8);assert(t.mTarget==568 && kills==1 && t.mRestored);
    Scene flight;
    t.stageInitialized(&stage);
    assert(t.resolvePendingStart(&flight) && t.mReloading && t.mResume);
    script.state.sceneStart=false;
    auto frozen=t.mCurFrame;
    for(int i=0;i<11;++i){
        assert(!t.resolvePendingStart(&stage));
        t.rewindTo(9);
        assert(t.mTarget==568 && t.rewinding() && t.mResume==&script);
        assert(t.mCurFrame==frozen && !t.starts && t.mReloading && t.mStartTasks);
    }
    assert(PlayerHelper::placements==1 && save.mCurrentHealth==2);
    assert(t.resolvePendingStart(&stage));
    assert(PlayerHelper::placements==1);
    script.state.sceneStart=true;
    assert(t.mCurFrame==399 && t.mFinishTasks==STAS::Seek && t.mTarget==568 && t.starts==1 && !t.captures);
    t.rewindTo(10);assert(t.mTarget==568 && kills==1);
    t.mCurFrame=567;t.finishRewindFrame();assert(t.rewinding() && !win.paused);
    t.mCurFrame=568;
    t.finishRewindFrame();
    assert(win.paused && !t.rewinding() && t.mSpeed==1);
    // A repeated relative request from the paused target uses that frame.
    t.rewindTo(t.mCurFrame-300);
    assert(t.mTarget==268 && t.mCurFrame==568 && !win.paused && t.mReloading && kills==2);
    t.rewindTo(0);
    assert(t.mTarget==268 && kills==2);
    t.endScript();
    t.finishRewindFrame();
    assert(!t.rewinding() && kills==2);
    STAS refused;
    win.paused=true;refused.busy=true;refused.rewindTo(99);
    assert(win.paused && !refused.rewinding() && !refused.mResume && kills==2);
    win.paused=false;
    STAS other;
    other.rewindTo(800);
    assert(kills==3 && other.mReloading && other.mTarget==700);
    other.endScript();
    other.stageInitialized(&stage);
    assert(other.resolvePendingStart(&stage) && !other.rewinding() && !other.starts && !other.mResume);
    for(bool restored : {false,true}){
        STAS bad;
        bad.rewindTo(123);
        bad.mRestored=restored;bad.match=false;
        bad.stageInitialized(&stage);
        assert(!bad.resolvePendingStart(&stage) && !bad.rewinding() && !bad.mScript);
    }
}
""")
    subprocess.run([str(exe)], check=True)
