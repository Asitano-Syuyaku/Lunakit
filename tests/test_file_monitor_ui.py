#!/usr/bin/env python3
"""Run monitor scheduling/toasts with controllable scan events and UI doubles."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/devgui/windows/WindowTAS.cpp').read_text()


def method(name):
    start = source.index(name)
    end, depth = source.index('{', start) + 1, 1
    while depth:
        depth += (source[end] == '{') - (source[end] == '}')
        end += 1
    return source[start:end]


toggle = method('if (ImGui::Checkbox("Detect File Changes"')
manual = method('if (ImGui::Button("Refresh Directories"')
program = r'''
#include <cassert>
#include <cstddef>
#define LK_SCOPE(x)
using s64=long long;namespace nn::fs{struct DirectoryEntry{};}
using u8=unsigned char;
namespace sead{struct ScopedCurrentHeapSetter{ScopedCurrentHeapSetter(void*){}};}
struct FileMonitor{enum class Result{Idle,Working,BaselineReady,MetadataChanged,ListChanged};int calls=0,suspends=0;Result next=Result::Working;
 bool forced=false;bool manual(){return forced;}bool closing(){return false;}
 void requestRefresh(){forced=true;next=Result::BaselineReady;}
 bool copyEntries(nn::fs::DirectoryEntry*&,s64&){return true;}
 bool active=true;bool due(double){return active || forced;}
 Result step(double){++calls;forced=false;auto r=next;next=Result::Working;return r;}void suspend(){++suspends;}};
struct STAS{bool loaded=false;bool hasScript(){return loaded;}bool running=false;bool isRunning(){return running;}int refreshes=0;bool success=true;static STAS* instance(){static STAS t;return &t;}bool adoptDirectory(nn::fs::DirectoryEntry*,s64){++refreshes;return success;}};
struct GhostManager{int refreshes=0;static GhostManager* instance(){static GhostManager g;return &g;}bool adoptDirectory(nn::fs::DirectoryEntry*,s64){++refreshes;return true;}};
struct ImVec2{float x,y;ImVec2(float x,float y):x(x),y(y){}};
#define IM_COL32(r,g,b,a) 0
namespace ImGui{double now=0;int notifications=0;const char* text=nullptr;bool turnOff=false,refreshClicked=false;
double GetTime(){return now;}ImVec2 CalcTextSize(const char*){return {200,20};}struct IO{ImVec2 DisplaySize{1280,720};};IO& GetIO(){static IO io;return io;}
struct Draw{void AddRectFilled(ImVec2,ImVec2,int,int){}void AddText(ImVec2,int,const char* t){++notifications;text=t;}};
Draw* GetForegroundDrawList(){static Draw d;return &d;}bool Button(const char*){return refreshClicked;}bool Checkbox(const char*,bool* b){if(turnOff){*b=false;return true;}return false;}}
struct WindowTAS{void* mHeap=nullptr;FileMonitor mScriptMonitor,mReplayMonitor;bool mDetectFileChanges=true;
 unsigned mNextMonitor=0;bool mRefreshNeeded[2]={},mNotifyAfterRefresh[2]={};double mNextRefresh[2]={},mNotifyUntil=0;unsigned mNotification=0;
 unsigned mMailboxPending=0;bool mRefreshFailed=false;void requestRefresh(bool mailbox=false);
 void updateFilesAndDrawNotification();void toggle(){
''' + toggle + r'''
 }void refresh(){auto* tas=STAS::instance();auto* ghostManager=GhostManager::instance();
''' + manual + r'''
 }};
''' + method('void WindowTAS::requestRefresh(') + method('void WindowTAS::updateFilesAndDrawNotification()') + r'''
int main(){WindowTAS window;auto* tas=STAS::instance();auto* ghost=GhostManager::instance();
 window.mScriptMonitor.next=FileMonitor::Result::BaselineReady;window.mReplayMonitor.next=FileMonitor::Result::BaselineReady;
 window.updateFilesAndDrawNotification();assert(tas->refreshes==1 && !ghost->refreshes);
 window.updateFilesAndDrawNotification();assert(ghost->refreshes==1 && !window.mNotification);
 tas->loaded=true;
 for(int i=0;i<8;++i)window.updateFilesAndDrawNotification();
 assert(window.mScriptMonitor.calls==5 && window.mReplayMonitor.calls==5);
 tas->running=true;window.updateFilesAndDrawNotification();tas->running=false;
 assert(window.mScriptMonitor.calls==5 && window.mReplayMonitor.calls==5);
 int before=0;
 // Timestamp-only changes notify without reallocating directory lists.
 window.mScriptMonitor.next=FileMonitor::Result::MetadataChanged;window.updateFilesAndDrawNotification();assert(window.mNotification==1 && tas->refreshes==1);
 ImGui::now=3;window.updateFilesAndDrawNotification();assert(!window.mNotification);
 // Failed list refresh is retried once a second, and only then notified.
 tas->success=false;window.mScriptMonitor.next=FileMonitor::Result::ListChanged;window.updateFilesAndDrawNotification();assert(!window.mNotification && window.mRefreshNeeded[0]);
 window.mScriptMonitor.active=window.mReplayMonitor.active=false;
 int attempts=tas->refreshes;window.updateFilesAndDrawNotification();assert(tas->refreshes==attempts);
 ImGui::now=4;tas->success=true;window.updateFilesAndDrawNotification();assert(window.mNotification==1 && !window.mRefreshNeeded[0]);
 // The actual OFF checkbox handler suspends both watchers; subsequent frames perform no monitor or list work.
 ImGui::turnOff=true;window.toggle();assert(!window.mDetectFileChanges && window.mScriptMonitor.suspends==1 && window.mReplayMonitor.suspends==1);
 before=window.mScriptMonitor.calls+window.mReplayMonitor.calls;attempts=tas->refreshes;
 for(int i=0;i<1000;++i){ImGui::now+=0.02;window.updateFilesAndDrawNotification();}
 assert(window.mScriptMonitor.calls+window.mReplayMonitor.calls==before && tas->refreshes==attempts && !window.mNotification);
 // The actual manual button works with automatic detection OFF.
 ImGui::now=6;ImGui::refreshClicked=true;window.refresh();window.updateFilesAndDrawNotification();window.updateFilesAndDrawNotification();assert(tas->refreshes==attempts+1);
 window.mDetectFileChanges=true;window.updateFilesAndDrawNotification();assert(!window.mRefreshNeeded[0]);
 window.mDetectFileChanges=false;tas->running=true;window.requestRefresh(true);
 before=window.mScriptMonitor.calls+window.mReplayMonitor.calls;
 window.updateFilesAndDrawNotification();
 assert(window.mMailboxPending==3 && before==window.mScriptMonitor.calls+window.mReplayMonitor.calls);
 tas->running=false;window.updateFilesAndDrawNotification();window.updateFilesAndDrawNotification();
 assert(window.mMailboxPending==3);
 ImGui::now=7;window.updateFilesAndDrawNotification();assert(!window.mMailboxPending && !window.mRefreshFailed);
 window.requestRefresh(true);window.mScriptMonitor.next=FileMonitor::Result::Idle;
 ImGui::now=8;window.updateFilesAndDrawNotification();window.updateFilesAndDrawNotification();
 assert(!window.mMailboxPending && window.mRefreshFailed);
}
'''
with tempfile.TemporaryDirectory(prefix='lunakit-monitor-ui-') as directory:
    cpp, exe = Path(directory) / 'ui.cpp', Path(directory) / 'ui'
    cpp.write_text(program)
    subprocess.run(['clang++', '-std=c++20', '-g', '-fsanitize=address,undefined', str(cpp), '-o', str(exe)], check=True)
    subprocess.run([str(exe)], check=True)
main = (root / 'src/main.cpp').read_text()
draw = main[main.index('void draw()'):main.index('HkTrampoline GameSystemInit')]
assert draw.index('ImGui::NewFrame();') < draw.index('updateFilesAndDrawNotification();') < draw.index('updateDisplay();') < draw.index('ImGui::Render();')
assert 'Refresh Directories' in source
assert 'mReadBuffer' not in source
print('PASS: metadata step budget, notifications, retry, OFF/resume, manual refresh while OFF and drawing while menu is closed (ASan/UBSan).')
