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
    void* tryAlloc(unsigned n,int){ if(fail)return nullptr; ++balance; return ::operator new(n); }
    void free(void* p){--balance;::operator delete(p);}
};
using namespace rewindTas;
static_assert(back(0, 60)==0 && back(59,60)==0 && back(60,60)==0);
static_assert(back(301,300)==1 && back(700,60)==640);
int main() {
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
    assert(points.allocate(&heap,200,16) && heap.balance==2);
    assert(points.atOrBefore(400)->frame==200);
    heap.fail=true;
    assert(!points.allocate(&heap,301,16) && heap.balance==1);
    assert(points.atOrBefore(1000)==zero && !points.evict(&heap));
    points.clear(&heap);
    assert(heap.balance==0 && !points.atOrBefore(0));
    History<int> h;
    for(int i=0;i<60;i++) h.push(i);
    assert(!h.rewindSecond());
    h.push(60);
    assert(*h.rewindSecond()==0);
    for(int i=1;i<=905;i++) h.push(i);
    assert(h.count==300);
    for(int i=1;i<=4;i++) assert(*h.rewindSecond()==905-60*i);
    assert(!h.rewindSecond());
    for(int i=1;i<=60;i++) h.push(-i);
    assert(*h.rewindSecond()==665);
}
""")
    subprocess.run([str(exe)], check=True)

# Exercise the real rewind transitions with a controllable scene and reload guard.
source = (root / "src/smo-tas/STAS.cpp").read_text()
header = (root / "include/smo-tas/STAS.h").read_text()
def method(name):
    start = source.index(("bool" if name=="resolvePendingStart" else "void") + " STAS::" + name + "(")
    return source[start:source.index("\n}", start) + 2]

with tempfile.TemporaryDirectory() as directory:
    exe = pathlib.Path(directory) / "reload"
    subprocess.run(["c++", "-std=c++17", "-x", "c++", "-", "-o", str(exe)],
                   check=True, text=True, input=r"""
#include <cassert>
#include <atomic>
#include <initializer_list>
using u32 = unsigned;
struct Scene { Scene* getNerveKeeper(){return this;} } stage;
Scene* tryGetStageScene(){return &stage;}
bool tryGetPlayerActorHakoniwa(){return true;}
bool tryGetGameDataHolder(){return true;}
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
    bool tryReloadAtEntrance(Scene*){if(!allowed)return false; ++kills; return true;}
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
struct Script {int resets=0;void rewindCommands(){++resets;}} script;
struct {int Update,Wait;} NrvSTAS;
struct Logger {static void log(const char*,...){}};
struct STAS {
    enum {End=1,Record=2,Seek=4,Kill=8};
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
    bool restorePlayback(){mCurFrame=399;return match;}
    bool captureCheckpoint(bool atStart){++captures;first=atStart;return true;}
    bool resolvePendingStart(Scene*);
    void beginSeek();
    int mSpeed=1,mSavedSpeed=0,mSpeedupFrame=0,mSavedUntil=0;
    u32 mTarget=0,mCurFrame=628;
    struct History {int next,count;} *mHistory=nullptr;
    Script* mScript=&script;
    struct Load {bool failed(){return true;}};
    struct Mode {bool failed(){return false;}};Mode applyPlayerMode(){++starts;return {};}
    Load tryLoadScript(){return {};}
    u32 getFrameCount(){return 700;}
    void endScript(bool=false){cancelRewind();mScript=nullptr;mCurFrame=0;}
    void playerState(bool){}
    enum class MotionRelease {None,Applied} mMotionRelease=MotionRelease::None;
    bool mActiveMotion[2][2]={};
    void restoreMotion(){}
    void rewindTo(u32);void tryKillForRewind();void finishRewindFrame();
    void cancelRewind();void stageInitialized(Scene*);
""" + next(line for line in header.splitlines() if "bool rewinding()" in line)
    + "\n};\n" + "\n".join(map(method, ["rewindTo", "tryKillForRewind", "finishRewindFrame",
                                        "cancelRewind", "stageInitialized", "beginSeek", "resolvePendingStart"])) + r"""
int main(){
    using namespace CategoryReloadScene;
    STAS start;
    start.mStartTasks=STAS::Pending;
    start.stageInitialized(&stage);
    assert(start.resolvePendingStart(&stage) && start.starts==1 && start.captures==1 && start.first);
    assert(start.resolvePendingStart(&stage) && start.captures==1);
    start.stageInitialized(&stage);
    assert(start.resolvePendingStart(&stage) && start.captures==2 && start.first);
    start.mStartTasks=STAS::Immediate;
    assert(start.resolvePendingStart(&stage) && start.captures==3 && !start.first && start.starts==1);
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
    t.rewindTo(568);
    assert(!win.paused && t.rewinding() && !kills && !t.mReloading);
    al::paused=true;
    t.finishRewindFrame();
    assert(!kills && t.rewinding());
    al::paused=false;
    t.finishRewindFrame();
    assert(kills==1 && t.mReloading && !script.resets && t.mScript==&script);
    t.mRestored=true;
    Scene flight;
    t.stageInitialized(&stage);
    assert(t.resolvePendingStart(&flight) && t.mReloading && t.mResume);
    assert(t.resolvePendingStart(&stage));
    assert(t.mCurFrame==399 && t.mFinishTasks==STAS::Seek && t.mTarget==568 && t.starts==1 && !t.captures);
    t.mCurFrame=567;t.finishRewindFrame();assert(t.rewinding() && !win.paused);
    t.mCurFrame=568;
    t.finishRewindFrame();
    assert(win.paused && !t.rewinding() && t.mSpeed==1);
    t.rewindTo(0);
    t.endScript();
    t.finishRewindFrame();
    assert(!t.rewinding() && kills==1);
    STAS other;
    other.rewindTo(800);
    assert(kills==2 && other.mReloading && other.mTarget==700);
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
