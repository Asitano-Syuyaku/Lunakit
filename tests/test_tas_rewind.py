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
using namespace rewindTas;
static_assert(back(0, 60)==0 && back(59,60)==0 && back(60,60)==0);
static_assert(back(301,300)==1 && back(700,60)==640);
int main() {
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
    start = source.index("void STAS::" + name + "(")
    return source[start:source.index("\n}", start) + 2]

with tempfile.TemporaryDirectory() as directory:
    exe = pathlib.Path(directory) / "reload"
    subprocess.run(["c++", "-std=c++17", "-x", "c++", "-", "-o", str(exe)],
                   check=True, text=True, input=r"""
#include <cassert>
using u32 = unsigned;
struct Scene { Scene* getNerveKeeper(){return this;} } stage;
Scene* tryGetStageScene(){return &stage;}
bool tryGetPlayerActorHakoniwa(){return true;}
bool tryGetGameDataHolder(){return true;}
struct StageSceneNrvStagePause {static inline int sInstance;};
namespace al {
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
struct {int Update;} NrvSTAS;
struct Logger {static void log(const char*,...){}};
struct STAS {
    enum {End=1,Record=2,Seek=4,Kill=8};
    unsigned char mFinishTasks=0;
    bool mReloading=false,mSavedDone=false,mIsSpeedupDone=false,mIsStartPending=false;
    int mSpeed=1,mSavedSpeed=0,mSpeedupFrame=0,mSavedUntil=0;
    u32 mTarget=0,mCurFrame=628;
    struct History {int next,count;} *mHistory=nullptr;
    Script* mScript=&script;
    struct Load {bool failed(){return true;}};
    Load tryLoadScript(){return {};}
    u32 getFrameCount(){return 700;}
    void endScript(bool=false){cancelRewind();mScript=nullptr;mCurFrame=0;}
    void playerState(bool){}
    enum class MotionRelease {None,Applied} mMotionRelease=MotionRelease::None;
    bool mActiveMotion[2][2]={};
    void restoreMotion(){}
    void rewindTo(u32);void tryKillForRewind();void finishRewindFrame();
    void cancelRewind();void stageInitialized();
""" + next(line for line in header.splitlines() if "bool rewinding()" in line)
    + "\n};\n" + "\n".join(map(method, ["rewindTo", "tryKillForRewind", "finishRewindFrame",
                                        "cancelRewind", "stageInitialized"])) + r"""
int main(){
    using namespace CategoryReloadScene;
    STAS t;
    t.rewindTo(568);
    assert(!t.rewinding() && t.mScript==&script && t.mCurFrame==628 && !script.resets);
    allowed=true;
    win.paused=true;
    t.rewindTo(568);
    assert(!win.paused && t.rewinding() && !kills && !t.mReloading);
    al::paused=true;
    t.finishRewindFrame();
    assert(!kills && t.rewinding());
    al::paused=false;
    t.finishRewindFrame();
    assert(kills==1 && t.mReloading && script.resets==1 && t.mScript==&script);
    t.stageInitialized();
    assert(t.mIsStartPending && t.mSpeed==8 && t.mTarget==568);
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
    other.stageInitialized();
    assert(!other.rewinding() && !other.mIsStartPending);
}
""")
    subprocess.run([str(exe)], check=True)
