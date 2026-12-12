#!/usr/bin/env python3
"""Observer TAS-only passthrough, on-screen status and the heap alloc-failed log (host stubs, ASan/UBSan)."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
camera = (ROOT / 'src/camera/ObserverCamera.cpp').read_text()
header = (ROOT / 'include/camera/ObserverCamera.h').read_text()
main = (ROOT / 'src/main.cpp').read_text()
save = (ROOT / 'src/devgui/savedata/DevGuiSaveData.cpp').read_text()
window = (ROOT / 'src/devgui/windows/WindowTASTools.cpp').read_text()


def method(source, signature):
    start = source.index(signature)
    pos = source.index('{', start)
    end, depth = pos + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


def check(name, program):
    with tempfile.TemporaryDirectory(prefix='observer-tas-only-') as tmp:
        cpp, exe = Path(tmp) / 'test.cpp', Path(tmp) / 'test'
        cpp.write_text(program)
        subprocess.run(['clang++', '-std=c++20', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
        subprocess.run([str(exe)], check=True)
    print('PASS:', name, flush=True)


# Item 5: the TAS-only gate sits right after the disabled check.
update = method(camera, 'void update(al::Scene* scene)')
start = update.index('    if (!enabled()) { passthrough(Status::Off); return; }')
end = update.index('    if (freecamEnabled())', start)
gate = update[start:end]
assert 'tasOnly()' in gate and 'passthrough(Status::TasIdle)' in gate
enum = camera[camera.index('enum class Status {'):camera.index('};', camera.index('enum class Status {'))]
assert enum.strip().endswith('TasIdle')
names = method(camera, 'void setStatus(Status status)')
assert '"Waiting", "TasIdle"}' in names
assert 'case Status::TasIdle: return "Passthrough: TAS not running";' in method(camera, 'const char* statusText()')
assert 'std::atomic<bool> sTasOnly{true};' in camera and 'std::atomic<bool> sStatusOnScreen{true};' in camera
for decl in ('bool tasOnly();', 'void setTasOnly(bool value);', 'bool statusOnScreen();', 'void setStatusOnScreen(bool value);'):
    assert decl in header
assert 'bool prepareDraw(Draw& out) {\n    if (!enabled() || sStatus.load(std::memory_order_acquire) != Status::Following' in camera.replace("    LK_SCOPE(prepareDraw);\n", "")

check('5 observer passes through unless a TAS runs (when TAS-only)', r'''
#include <cassert>
enum class Status { None, Off, TasIdle, Reached };
Status last = Status::None;
bool on = true, only = true, running = false, exists = true;
bool enabled() { return on; }
bool tasOnly() { return only; }
void passthrough(Status s) { last = s; }
struct STAS { static STAS* instance(); bool isRunning() { return running; } };
STAS* STAS::instance() { static STAS t; return exists ? &t : nullptr; }
void run() {
''' + gate + r'''
    last = Status::Reached;
}
int main() {
    on = false; run(); assert(last == Status::Off);
    on = true; only = true; running = false; run(); assert(last == Status::TasIdle);
    running = true; run(); assert(last == Status::Reached);
    exists = false; run(); assert(last == Status::TasIdle);
    exists = true; only = false; running = false; run(); assert(last == Status::Reached);
}
''')

# Item 5/6 persistence: missing keys keep the current values, both keys are always written.
read_block = method(save, 'if (root.isExistKey("ObserverCamera"))')
write_start = save.index('    file->pushHash("ObserverCamera");')
write_end = save.index('    file->pop();', write_start) + len('    file->pop();')
write_block = save[write_start:write_end]
check('5/6 TasOnly and StatusOnScreen persist in the ObserverCamera hash', r'''
#include <cassert>
#include <cstring>
#include <map>
#include <string>
namespace ObserverCamera {bool e=false,t=true,o=true;float s=1;bool enabled(){return e;}float sensitivity(){return s;}void setEnabled(bool v){e=v;}void setSensitivity(float v){s=v;}
 bool tasOnly(){return t;}void setTasOnly(bool v){t=v;}bool statusOnScreen(){return o;}void setStatusOnScreen(bool v){o=v;}}
namespace al {struct ByamlIter {std::map<std::string,bool> bools;bool isExistKey(const char*){return true;}ByamlIter getIterByKey(const char*){return *this;}
 void tryGetBoolByKey(bool* p,const char* k){auto i=bools.find(k);if(i!=bools.end())*p=i->second;}void tryGetFloatByKey(float*,const char*){}};}
struct Writer {std::map<std::string,bool> bools;void pushHash(const char* s){assert(!std::strcmp(s,"ObserverCamera"));}void addBool(const char* k,bool v){bools[k]=v;}void addFloat(const char*,float){}void pop(){}};
void read(al::ByamlIter root){
''' + read_block + r'''
}
void write(Writer* file){
''' + write_block + r'''
}
int main(){al::ByamlIter root;read(root);assert(ObserverCamera::t && ObserverCamera::o);
 root.bools["TasOnly"]=false;read(root);assert(!ObserverCamera::t && ObserverCamera::o);
 root.bools["StatusOnScreen"]=false;read(root);assert(!ObserverCamera::t && !ObserverCamera::o);
 Writer w;write(&w);assert(w.bools.count("TasOnly") && !w.bools["TasOnly"] && w.bools.count("StatusOnScreen") && !w.bools["StatusOnScreen"]);
 ObserverCamera::t=ObserverCamera::o=true;Writer w2;write(&w2);assert(w2.bools["TasOnly"] && w2.bools["StatusOnScreen"]);}
''')

# Item 6: on-screen status timing and visibility.
draw_status = method(window, 'void WindowTASTools::drawObserverStatus()')
check('6 status shows for 2 s after each change, never first or while off', r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <string>
struct ImVec2 {float x=0,y=0;ImVec2(){}ImVec2(float a,float b):x(a),y(b){}};
#define IM_COL32(R,G,B,A) (((unsigned)(A)<<24)|((unsigned)(B)<<16)|((unsigned)(G)<<8)|((unsigned)(R)))
std::string drawn;ImVec2 rectMin,rectMax,textPos;unsigned rectColor=0,textColor=0;float rounding=0;int draws=0;
struct DrawList {void AddRectFilled(ImVec2 a,ImVec2 b,unsigned c,float r){rectMin=a;rectMax=b;rectColor=c;rounding=r;}void AddText(ImVec2 p,unsigned c,const char* t){textPos=p;textColor=c;drawn=t;++draws;}};
namespace ImGui {double now=0;double GetTime(){return now;}ImVec2 CalcTextSize(const char* t){return {float(std::strlen(t))*10.f,20.f};}DrawList list;DrawList* GetForegroundDrawList(){return &list;}}
namespace ObserverCamera {const char* text="Passthrough: scene unavailable";bool on=true,shown=true;const char* statusText(){return on?text:"Off";}bool enabled(){return on;}bool statusOnScreen(){return shown;}}
struct WindowTASTools {const char* mLastObserverStatus=nullptr;double mObserverStatusUntil=0.0;void drawObserverStatus();};
''' + draw_status + r'''
int frame(WindowTASTools& w,double t){ImGui::now=t;int before=draws;w.drawObserverStatus();return draws-before;}
int main(){WindowTASTools w;
 assert(!frame(w,1.0));
 ObserverCamera::text="Following";assert(frame(w,5.0));assert(drawn=="Observer: Following");
 assert(textPos.x==32 && textPos.y==32 && rectMin.x==20 && rectMin.y==24 && rectMax.x==32+190+12 && rectMax.y==32+20+8);
 assert(rectColor==IM_COL32(20,20,20,220) && rounding==6 && textColor==IM_COL32(255,255,255,255));
 assert(frame(w,6.99));assert(!frame(w,7.0));
 ObserverCamera::text="Passthrough: paused";assert(frame(w,8.0) && drawn=="Observer: Passthrough: paused");
 ObserverCamera::shown=false;ObserverCamera::text="Following";assert(!frame(w,9.0));ObserverCamera::shown=true;assert(frame(w,9.5));
 ObserverCamera::on=false;assert(!frame(w,12.0));assert(!frame(w,12.5));
 ObserverCamera::on=true;ObserverCamera::text="Passthrough: TAS not running";assert(frame(w,13.0) && drawn=="Observer: Passthrough: TAS not running");
 assert(!frame(w,15.0));}
''')

ui_start = window.index('    bool observerEnabled = ObserverCamera::enabled();')
ui = window[ui_start:window.index('    ImGui::TextUnformatted(ObserverCamera::statusText());', ui_start)]
assert ui.index('"Observer camera"') < ui.index('"Only while a TAS is running"') < ui.index('"Show status on screen"')
assert ui.count('mParent->getSaveData()->queueSaveWrite();') == 3
assert 'ObserverCamera::setTasOnly(observerTasOnly);' in ui and 'ObserverCamera::setStatusOnScreen(observerStatusOnScreen);' in ui
draw_fn = method(main, 'void draw()')
assert draw_fn.index('tasWindow->updateFilesAndDrawNotification();') < draw_fn.index('toolsWindow->drawObserverStatus();') < draw_fn.index('DevGuiManager::instance()->updateDisplay();')

# Diagnostic: a failed heap allocation is named in the log, then the game's handler still runs.
logger_start = main.index('class AllocFailedLogger')
logger_end = main.index('void draw() {', logger_start)
logger = main[logger_start:logger_end]
check('heap alloc-failed log names the heap and forwards to the game handler', r'''
#include <cassert>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
namespace sead {
struct SafeString {const char* s;const char* cstr() const{return s;}};
struct Heap {SafeString name{"WorldResourceHeap"};int queries=0;const SafeString& getName() const{return name;}std::size_t getSize(){++queries;return 1000;}std::size_t getFreeSize(){++queries;return 300;}std::size_t getMaxAllocatableSize(int){++queries;return 200;}};
template <typename A> struct IDelegate1 {virtual void invoke(A) = 0;virtual ~IDelegate1() = default;};
struct HeapMgr {struct AllocFailedCallbackArg {Heap* heap;std::size_t request_size;int request_alignment;std::size_t alloc_size;int alloc_alignment;};
 using IAllocFailedCallback = IDelegate1<const AllocFailedCallbackArg*>;IAllocFailedCallback* mAllocFailedCallback=nullptr;static HeapMgr* ptr;static HeapMgr* instance(){return ptr;}};
HeapMgr* HeapMgr::ptr=nullptr;}
std::string logged;namespace hk::svc {void OutputDebugString(const char* s,std::size_t n){logged.append(s,n);}}
struct Game : sead::HeapMgr::IAllocFailedCallback {int calls=0;const sead::HeapMgr::AllocFailedCallbackArg* last=nullptr;void invoke(const sead::HeapMgr::AllocFailedCallbackArg* a) override{++calls;last=a;}};
''' + logger + r'''
int main(){installAllocFailedLogger();
 sead::HeapMgr mgr;Game game;mgr.mAllocFailedCallback=&game;sead::HeapMgr::ptr=&mgr;
 installAllocFailedLogger();assert(mgr.mAllocFailedCallback==&sAllocFailedLogger && sAllocFailedLogger.mOriginal==&game);
 installAllocFailedLogger();assert(sAllocFailedLogger.mOriginal==&game);
 sead::Heap heap;sead::HeapMgr::AllocFailedCallbackArg arg{&heap,4096,-32,4096,-32};
 mgr.mAllocFailedCallback->invoke(&arg);
 assert(game.calls==1 && game.last==&arg);
 assert(logged=="HEAP_ALLOC_FAILED heap=WorldResourceHeap size=4096 align=-32 heapSize=1000 free=300 maxAlloc=200\n");
 sead::HeapMgr::AllocFailedCallbackArg none{nullptr,1,8,1,8};mgr.mAllocFailedCallback->invoke(&none);assert(game.calls==2);}
''')
assert draw_fn.index('installAllocFailedLogger();') < draw_fn.index('ImGui::NewFrame();')
