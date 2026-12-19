#!/usr/bin/env python3
"""Regression tests for pause, scene lifetime, and replay paths."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--ref')
parser.add_argument('--old-case', choices=('F1', 'F2', 'F3', 'F4'))
args = parser.parse_args()

def read(path):
    old_paths = {'F1': {'src/main.cpp'}, 'F2': {'src/devgui/windows/WindowStagePause.cpp'},
                 'F3': {'src/smo-tas/STAS.cpp'}, 'F4': {'src/ghost/GhostManager.cpp'}}
    ref = args.ref or ('HEAD' if args.old_case and path in old_paths[args.old_case] else None)
    if ref:
        return subprocess.check_output(['git', 'show', f'{ref}:{path}'], cwd=ROOT, text=True)
    return (ROOT / path).read_text()

def method(text, signature):
    start = text.index(signature)
    brace = text.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (text[end] == '{') - (text[end] == '}')
        end += 1
    return text[start:end]

def check(name, program):
    with tempfile.TemporaryDirectory(prefix='lunakit-scan-') as directory:
        cpp, exe = Path(directory) / 'test.cpp', Path(directory) / 'test'
        cpp.write_text(program)
        subprocess.run(['clang++', '-include', str(ROOT / 'include/FrameProfile.h'), '-std=c++20', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    print('PASS:', name, flush=True)

main = read('src/main.cpp')
pause = read('src/devgui/windows/WindowStagePause.cpp')
stas = read('src/smo-tas/STAS.cpp')
ghost = read('src/ghost/GhostManager.cpp')

check('F1 speedup pause success and failure', r'''
#include <cassert>
namespace al {struct Scene {bool paused=false;};bool isNerve(Scene* s,const void*){return s->paused;}}
struct StageSceneNrvStagePause {static int sInstance;};int StageSceneNrvStagePause::sInstance;
struct WindowStagePause {al::Scene* scene;bool succeeds=false;void tryTogglePause(){scene->paused=succeeds;}};WindowStagePause* win;
const char* windowNameStagePause="pause";
struct DevGuiManager {static DevGuiManager* instance(){static DevGuiManager d;return &d;}template<class T>T* getWindow(const char*){return win;}};
struct STAS {int mSpeedupFrame=1;bool mIsSpeedupDone=false;int updates=0;static STAS* instance(){static STAS t;return &t;}bool isRunning(){return true;}int getCurFrame(){return 1;}bool hasStartTasks(){return false;}bool resolvePendingStart(al::Scene*){__builtin_trap();}void prepareFrame(al::Scene*){}void setScene(al::Scene*){}void updateNerve(){updates++;}};
struct GhostManager {static GhostManager* instance(){static GhostManager g;return &g;}void setScene(al::Scene*){}void updateNerve(){}void updateGhostNerve(){}};
''' + method(main, 'void runTas(al::Scene* scene)') + r'''
int main(){al::Scene s;WindowStagePause w{&s};win=&w;auto* t=STAS::instance();runTas(&s);assert(t->updates==1 && t->mIsSpeedupDone && !s.paused);t->mIsSpeedupDone=false;w.succeeds=true;runTas(&s);assert(t->updates==1 && s.paused);}
''')

check('F2 scene init clears only stale pause', r'''
#include <cassert>
struct WindowStagePause {bool mIsStagePaused=false,mIsPausing=false,mIsAdvanceFrame=false,mShouldPause=false;void onStageSceneInit();};
''' + method(pause, 'void WindowStagePause::onStageSceneInit()') + r'''
int main(){WindowStagePause p;p.mIsStagePaused=p.mIsPausing=p.mIsAdvanceFrame=p.mShouldPause=true;p.onStageSceneInit();assert(!p.mIsStagePaused && !p.mIsPausing && p.mIsAdvanceFrame && p.mShouldPause);p.mIsPausing=true;p.onStageSceneInit();assert(p.mIsPausing && p.mIsAdvanceFrame && p.mShouldPause);}
''')
assert 'win->onStageSceneInit()' in method(pause, 'HkTrampoline StageSceneInitHook')

check('F3 two-player ownership survives load', r'''
#include <cassert>
namespace al {struct Scene {bool separate;};} namespace sead {struct Controller {};}
al::Scene* current=nullptr;al::Scene* tryGetScene(){return current;}int reads=0;
namespace rs {bool isSeparatePlay(al::Scene* s){++reads;assert(s==current);return s->separate;}}
struct Script {bool two=true;bool is2P(){return two;}};
struct TasController {static sead::Controller* get(int i){static sead::Controller c[2];return &c[i];}};
struct STAS {al::Scene* mScene=nullptr;bool mIsSeparatePlay=false;Script* mScript=nullptr;bool isRunning(){return true;}bool isSeparatePlayScene();bool ownsController(const sead::Controller*);};
''' + method(stas, 'bool STAS::isSeparatePlayScene()') + method(stas, 'bool STAS::ownsController(') + r'''
int main(){al::Scene a{true},b{false};Script script;STAS t;t.mScript=&script;t.mScene=current=&a;auto* p2=TasController::get(1);assert(t.ownsController(p2));current=nullptr;assert(t.ownsController(p2));current=&b;assert(t.ownsController(p2));t.mScene=&b;assert(!t.ownsController(p2));script.two=false;int n=reads;t.ownsController(p2);assert(reads==n);}
''')
assert stas.count('isSeparatePlayScene()') == 8
assert 'mScript->is2P() && isSeparatePlayScene()' in method(stas, 'bool STAS::advanceControllers()')
assert 'rs::isSeparatePlay(mScene)' not in stas.replace(method(stas, 'bool STAS::isSeparatePlayScene()'), '')

check('F4 stale and excess puppets are cleared', r'''
#include <cassert>
#include <vector>
namespace al {struct Scene {};struct ActorInitInfo {};}
al::Scene* current=nullptr;al::Scene* tryGetScene(){return current;}
bool valid=true;
struct Ghost {bool puppet=true;int ends=0;void removePuppet(){puppet=false;}void init(const al::ActorInitInfo&){puppet=true;}void endReplay(){assert(!puppet || valid);ends++;}};
struct GhostManager {al::Scene* mScene=nullptr;bool mIsPuppetSceneStarted=true;int mMaxGhostNum=1;std::vector<Ghost> ghosts=std::vector<Ghost>(3);void init(const al::ActorInitInfo&);void dropStalePuppets();void endReplay();};
''' + method(ghost, 'void GhostManager::init(') + method(ghost, 'void GhostManager::dropStalePuppets()') + method(ghost, 'void GhostManager::endReplay()') + r'''
int main(){GhostManager g;al::Scene s;al::ActorInitInfo info;g.mScene=&s;g.init(info);assert(!g.mIsPuppetSceneStarted && g.ghosts[0].puppet && !g.ghosts[1].puppet && !g.ghosts[2].puppet);
 g.endReplay();assert(g.ghosts[0].puppet); // initialised, scene not running yet: fresh
 current=&s;g.mIsPuppetSceneStarted=true;g.endReplay();assert(g.ghosts[0].puppet); // running
 current=nullptr;valid=false;g.endReplay();assert(!g.ghosts[0].puppet);} // ran and was destroyed: stale
''')
assert 'ghostIdx >= mMaxGhostNum || ghostIdx >= ghosts.size()' in method(ghost, 'bool GhostManager::tryStartReplay()')
hook = method(main, 'HkTrampoline SceneEndInitHook')
assert hook.index('GhostManager::instance()->setScene(scene)') < hook.index('GhostManager::instance()->init(info)')
