#!/usr/bin/env python3
"""Exercise the production scene-reset and sensor-comparison paths on the host."""
import argparse
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser()
parser.add_argument('--ref', help='Read production sources from this Git revision')
parser.add_argument('--case', choices=('all', 'angle'), default='all')
args = parser.parse_args()


def read(path):
    if args.ref:
        return subprocess.check_output(['git', 'show', f'{args.ref}:{path}'], cwd=ROOT, text=True)
    return (ROOT / path).read_text()


def method(source, signature):
    start = source.index(signature)
    brace = source.index('{', start)
    end, depth = brace + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


actor = read('src/devgui/categories/actor/CategoryActorList.cpp')
inspectors = read('src/devgui/categories/actor/CategoryActorInspectors.cpp')
window = read('src/devgui/windows/WindowActorBrowse2.cpp')
sensor = read('src/info/InfoProviderSensor.cpp')
main_source = read('src/main.cpp')
program = r'''
#include <cassert>
#include <cmath>
#include <cstdarg>
#include <cstring>
#include <vector>
using f32 = float;
namespace sead {
struct Vector3f { float x,y,z; Vector3f operator-(const Vector3f& b) const {return {x-b.x,y-b.y,z-b.z};}
 float length() const {return std::sqrt(x*x+y*y+z*z);} };
struct Mathf {static float atan2(float y,float x){return std::atan2(y,x);}
 static float rad2deg(float r){return r*180.f/3.14159265358979323846f;}};
}
namespace al {
struct LiveActorGroup {std::vector<int*> actors; void removeActorAll(){actors.clear();}};
struct LiveActorKit {LiveActorGroup* mLiveActorGroupAllActors=nullptr;};
struct Name {const char* cstr() const {return "StageScene";}};
struct Scene {LiveActorKit* mLiveActorKit=nullptr;Name mName;};
bool isEqualString(const char* a,const char* b){return std::strcmp(a,b)==0;}
struct HitSensor {sead::Vector3f pos;float radius;sead::Vector3f getPos(){return pos;}float getRadius(){return radius;}};
float wrapAngle(float d){float r=std::fmod(d,360.f);return r<0?r+360.f:r;}
}
al::Scene* currentScene=nullptr;al::Scene* tryGetScene(){return currentScene;}
struct SearchFilter {bool active=false;char InputBuf[256]{};void Clear(){active=false;InputBuf[0]=0;}void Build(){active=InputBuf[0]!=0;}};
struct Pins {void clear(){}};
struct CategoryActorList {int* mSelectedActor=nullptr;Pins mPinnedActors;al::LiveActorGroup* mFilterActorGroup=nullptr;
 SearchFilter mSearchFilter;const char* mSearchText=nullptr;bool mIsPickingActor=false,mIsPopupKeyboardOpen=false,mRestorePopupSearch=false;
 int regenerations=0;void resetScene();void syncPopup(al::LiveActorGroup* group);
 void regenerateFilerActorGroup(al::LiveActorGroup*){++regenerations;}};
struct InspectorMap {bool empty=false;void clear(){empty=true;}};
struct CategoryActorInspectors {InspectorMap mProviders;const void* mPendingDelete=nullptr;void resetScene();};
struct InfoProviderBase {virtual ~InfoProviderBase()=default;};
struct Storage {template<class T>void forEach(T){}void clear(){}};
CategoryActorList* observedList=nullptr;bool expectCleared=false;int updates=0;
struct WindowBase {void updateWin(){++updates;if(expectCleared){assert(!observedList->mSelectedActor);
 assert(observedList->mFilterActorGroup->actors.empty());assert(!observedList->mSearchFilter.active);}}};
struct WindowActorBrowse2:WindowBase {CategoryActorList* mCatList;CategoryActorInspectors* mCatInspectors;Storage mProviderStorage;
 unsigned mGeneration=0;const al::Scene* mScene=nullptr;const al::LiveActorGroup* mActorGroup=nullptr;
 void updateWin();void resetScene();};
namespace ImGui {float lastDistance=0,lastAngle=0;void Text(const char*,...){va_list a;va_start(a,nullptr);}}
'''
# The fake text sink records the same varargs produced by the real comparison function.
program = program.replace('void Text(const char*,...){va_list a;va_start(a,nullptr);}',
                          'void Text(const char* fmt,...){va_list a;va_start(a,fmt);(void)va_arg(a,const char*);lastDistance=va_arg(a,double);lastAngle=va_arg(a,double);va_end(a);}')
program += method(actor, 'void CategoryActorList::resetScene()')
popup_start = actor.find('    if ((mIsPopupKeyboardOpen || mRestorePopupSearch)')
if popup_start < 0:
    popup_start = actor.index('    if (mIsPopupKeyboardOpen && mSearchText != nullptr)')
popup_end = actor.index('    auto primQueue', popup_start)
program += 'void CategoryActorList::syncPopup(al::LiveActorGroup* group) {\n' + actor[popup_start:popup_end] + '}\n'
program += method(inspectors, 'void CategoryActorInspectors::resetScene()')
program += method(window, 'void WindowActorBrowse2::updateWin()')
program += method(window, 'void WindowActorBrowse2::resetScene()')
program += method(sensor, 'static void displaySensorComparison(')
program += r'''
namespace al {struct ActorInitInfo {};}
namespace ObserverCamera {void resetScene(){}}
namespace ObserverCameraResearch {void resetForScene(al::Scene*){}}
const char* windowNameActorBrowse2="Actor Browser 2";
WindowActorBrowse2* browser=nullptr;
struct DevGuiManager {static DevGuiManager* instance(){static DevGuiManager m;return &m;}
 template<class T>T* getWindow(const char*){return static_cast<T*>(browser);}};
struct STAS {static STAS* instance(){static STAS t;return &t;}void stageInitialized(al::Scene*){}};
struct GhostManager {static GhostManager* instance(){static GhostManager g;return &g;}
 void setScene(al::Scene*) {} void init(const al::ActorInitInfo&) {}};
namespace FallRescue { void sceneInit(al::Scene*) {} }
int forgets=0;namespace CaptureHelper {void forgetHold(){++forgets;}}
void orig(al::Scene*,const al::ActorInitInfo&) {assert(forgets==1);}
#define HkTrampoline auto
#define TrampolineStatic() int
'''
program += method(main_source, 'HkTrampoline SceneEndInitHook') + ';\n'
program += r'''
int main(int argc,char**){
 if(argc == 1){
 int oldActor=1,newActor=2;al::LiveActorGroup cached, group1, group2;
 al::LiveActorKit kit1{&group1},kit2{&group2};al::Scene scene1{&kit1},scene2{&kit2};
 CategoryActorList list;list.mFilterActorGroup=&cached;CategoryActorInspectors inspectors;
 WindowActorBrowse2 window;window.mCatList=&list;window.mCatInspectors=&inspectors;observedList=&list;browser=&window;
 currentScene=&scene1;expectCleared=true;window.updateWin();assert(updates==1);
 list.mSelectedActor=&oldActor;cached.actors.push_back(&oldActor);list.mSearchFilter.active=true;list.mSearchText="old";
 expectCleared=false;window.updateWin();assert(list.mSelectedActor==&oldActor && cached.actors.size()==1);
 inspectors.mProviders.empty=false;inspectors.mPendingDelete=&oldActor;
 currentScene=&scene2;expectCleared=true;window.updateWin();assert(!list.mSearchText);
 assert(inspectors.mProviders.empty && !inspectors.mPendingDelete);
 list.mSelectedActor=&newActor;cached.actors.push_back(&newActor);list.mSearchFilter.active=true;
 currentScene=nullptr;window.updateWin();assert(!list.mSearchText);
 list.mIsPopupKeyboardOpen=true;list.mSearchText="partial";window.resetScene();
 assert(list.mRestorePopupSearch && list.mSearchText);list.mIsPopupKeyboardOpen=false;window.resetScene();
 assert(list.mRestorePopupSearch && list.mSearchText);list.syncPopup(&group2);
 assert(!list.mRestorePopupSearch && list.mSearchFilter.active && !std::strcmp(list.mSearchFilter.InputBuf,"partial") && list.regenerations==1);
 list.mSearchFilter.Clear();list.mSearchText=nullptr;
 // Scene init explicitly invalidates cached state, even if addresses are reused.
 currentScene=&scene1;window.updateWin();list.mSelectedActor=&oldActor;cached.actors.push_back(&oldActor);list.mSearchFilter.active=true;
 al::ActorInitInfo info;SceneEndInitHook(0,&scene1,info);assert(forgets==1);
 assert(!list.mSelectedActor && cached.actors.empty() && !list.mSearchFilter.active);
 window.updateWin();
 }
 al::HitSensor a{{0,0,0},2},b{{1,0,0},1};
 auto test=[&](float x,float z,float angle){b.pos={x,0,z};displaySensorComparison("sensor",&a,&b);
  assert(std::fabs(ImGui::lastAngle-angle)<0.001f);assert(std::fabs(ImGui::lastDistance-(std::sqrt(x*x+z*z)-3))<0.001f);};
 test(1,0,0);test(0,-1,90);test(-1,0,180);test(0,1,270);test(1,-1,45);
}
'''
with tempfile.TemporaryDirectory(prefix='lunakit-scene-test-') as directory:
    cpp, exe = Path(directory) / 'test.cpp', Path(directory) / 'test'
    cpp.write_text(program)
    subprocess.run(['clang++', '-include', str(ROOT / 'include/FrameProfile.h'), '-std=c++20', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)] + (['angle'] if args.case == 'angle' else []), check=True)
print('PASS: scene invalidation before updates, direct scene changes, reused scene and sensor angles (ASan/UBSan)')
