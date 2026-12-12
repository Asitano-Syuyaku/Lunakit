"""Exercise the actual window transitions against two mock scene layouts."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/devgui/windows/WindowStagePause.cpp').read_text()
methods = source[source.index('void WindowStagePause::resetScene130()'):
                 source.index('HkTrampoline StageSceneInitHook')]
code = r'''
#include <cassert>
struct StageSceneStateStagePause { bool mIsPauseAudio=false, mIsPaused=false; };
struct StageSceneNrvStagePause { static inline int sInstance; };
namespace edit { const int* nativePause; }
struct State { StageSceneStateStagePause* state; };
struct Ctrl {
    State entry{}, *mCurrentState=nullptr;
    void startState(int*) { mCurrentState=&entry; }
    void tryEndCurrentState() { mCurrentState=nullptr; }
};
struct Keeper {
    Ctrl* mStateCtrl;
    const int *mCurrentNerve, *mNextNerve;
    int mStep;
    void *mParent, *mActionCtrl;
};
struct StageScene {
    bool mIsAlive=true;
    StageSceneStateStagePause *mStatePause=nullptr, *tail=nullptr;
    Keeper keeper{};
    Keeper* getNerveKeeper() { return &keeper; }
} scene, *owner130;
auto tail130(StageScene* p) { return p->tail; }
auto tryGetStageScene() { return &scene; }
struct WindowStagePause {
    bool mIsStagePaused=false, mIsPausing=false, mIsAdvanceFrame=false, mShouldPause=false, mIsPauseAudio=true;
    Keeper mPreviousNerveKeeper{};
    State* mPreviousState=nullptr;
    void resetScene130();
    bool tryPauseScene();
    bool tryUnpauseScene();
    bool tryAdvanceFrame();
};
''' + methods + r'''
int main() {
    WindowStagePause w;
    StageSceneStateStagePause native, custom;
    int play, pause;
    Ctrl c;
    State previous{};
    c.entry.state=&custom;
    c.mCurrentState=&previous;
    scene.mStatePause=&native;
    scene.tail=&custom;
    auto& k=scene.keeper;
    k.mStateCtrl=&c;
    edit::nativePause=&pause;
    k.mCurrentNerve=&play;
    assert(!w.tryPauseScene());
    owner130=&scene;
    k.mNextNerve=&pause;
    assert(!w.tryPauseScene());
    k.mNextNerve=nullptr;
    k.mCurrentNerve=&pause;
    assert(!w.tryPauseScene());
    k.mCurrentNerve=&play;
    k.mStep=87;
    assert(w.tryPauseScene() && custom.mIsPaused && custom.mIsPauseAudio && !native.mIsPaused);
    w.mIsStagePaused=true;
    k.mNextNerve=&pause;
    assert(!w.tryUnpauseScene() && k.mNextNerve==&pause);
    k.mNextNerve=nullptr;
    k.mStep=90;
    w.mIsAdvanceFrame=true;
    assert(w.tryAdvanceFrame() && !w.mIsStagePaused && k.mStep==87);
    assert(c.mCurrentState==&previous && k.mCurrentNerve==&play && !custom.mIsPaused);
    ++k.mStep;
    assert(w.tryAdvanceFrame() && w.mIsStagePaused && w.mPreviousNerveKeeper.mStep==88);
    w.mIsPausing=w.mShouldPause=w.mIsAdvanceFrame=true;
    w.resetScene130();
    assert(!w.mIsStagePaused && !w.mIsPausing && !w.mIsAdvanceFrame && !w.mShouldPause);
    assert(!w.mPreviousState && !w.mPreviousNerveKeeper.mStateCtrl && !w.tryUnpauseScene());
}
'''
with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / 'pause'
    subprocess.run(['c++', '-std=c++17', '-x', 'c++', '-', '-o', binary], input=code, text=True, check=True)
    subprocess.run([binary], check=True)
