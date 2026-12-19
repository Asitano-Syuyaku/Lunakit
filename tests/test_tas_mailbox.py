"""Exercise the real mailbox with host doubles for the game and GUI."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/smo-tas/Mailbox.cpp').read_text()
program = r'''
#include <atomic>
#include <cassert>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
using u32 = uint32_t;
using s32 = int32_t;
using s64 = int64_t;
namespace hk::svc {
void OutputDebugString(const char* line, size_t n) {
    assert(strstr(line, "MCP mailbox address=0x") && line[n-1]=='\n');
}
}
struct Entry { char mName[256]; };
struct Result { bool error; bool failed() { return error; } };
struct STAS {
    enum { Pending = 2 };
    std::atomic<unsigned> mStartTasks{};
    bool running=false, mIsSpeedupDone=true, mEntryLoaded=false;
    s64 mCurFrame=-1, mEntryCount=1;
    Entry mLoadedEntry{}, entries[2]={{"A.stas"},{"a.stas"}};
    unsigned starts=0, speed=1;
    bool isRunning(){ return running; }
    unsigned userSpeed(){ return speed; }
    void setUserSpeed(u32 value){ speed=value; }
    s64 getEntryCount(){ return mEntryCount; }
    Entry* getScripts(){ return entries; }
    void setScript(Entry entry){ mLoadedEntry=entry; mEntryLoaded=true; }
    Result tryStartScript(){ ++starts; running=mEntryLoaded; return {!running}; }
    void endScript(){ running=false; }
    static void logMailbox();
    void pollMailbox();
};
struct GhostManager {
    bool record=false, replay=false;
    static GhostManager* instance(){ static GhostManager g; return &g; }
    bool tryStartRecord(){ return record=true; }
    bool tryStartReplay(){ return replay=true; }
    void endRecord(){ record=false; }
    void endReplay(){ replay=false; }
};
const char* windowNameTas="TAS";
struct WindowTAS {
    bool pending=false, failed=false;
    int calls=0;
    void requestRefresh(bool mailbox){ assert(mailbox); ++calls; pending=true; }
    bool refreshPending(){ return pending; }
    bool refreshFailed(){ return failed; }
} window;
struct DevGuiManager {
    static DevGuiManager* instance(){ static DevGuiManager gui; return &gui; }
    template<class T> T* getWindow(const char*){ return &window; }
};
''' + source[source.index('namespace {'):] + r'''
int main(){
    STAS t;
    t.logMailbox();
    auto command=[&](u32 cmd){
        box.cmd=cmd;
        box.cmd_seq=box.ack_seq+1;
        t.pollMailbox();
    };
    auto check=[](int result){
        assert(box.ack_seq==box.cmd_seq && box.result==result);
        assert(bool(box.message[0])==bool(result));
    };
    t.mStartTasks=5;
    t.pollMailbox();
    assert(box.heartbeat==1 && !box.loaded[0] && !box.pending && !box.frame && box.script_count==1);
    command(99); check(1);
    command(0); check(0);
    command(2); check(1);
    box.arg_flags=1; command(2); check(4);
    command(1); check(1);
    for (auto& c : box.arg_name) c='x';
    command(1); check(1);
    publish(box.arg_name,"A.stas"); command(1); check(0);
    assert(!window.calls && box.loaded[0]=='A');
    publish(box.arg_name,"a.stas"); command(1);
    t.pollMailbox();
    assert(box.ack_seq!=box.cmd_seq && window.calls==1);
    t.mEntryCount=2; window.pending=false; t.pollMailbox(); check(0);
    assert(box.loaded[0]=='a' && box.script_count==2);
    box.arg_flags=7; command(2); check(0);
    auto* g=GhostManager::instance();
    t.mStartTasks=2; t.mCurFrame=12; t.pollMailbox();
    assert(t.starts==2 && !t.mIsSpeedupDone && g->record && g->replay);
    assert(box.running && box.pending && box.frame==12);
    command(1); check(3); assert(window.calls==1);
    box.arg_value=11; command(4); check(1); assert(box.speed==1);
    box.arg_value=10; command(4); check(0); assert(box.speed==10);
    command(3); check(0); assert(!box.running && !g->record && !g->replay);
    publish(box.arg_name,"missing"); command(1);
    window.pending=false; t.pollMailbox(); check(2);
    command(5); assert(box.ack_seq!=box.cmd_seq);
    window.pending=false; window.failed=true; t.pollMailbox(); check(4);
    command(5); window.pending=false; window.failed=false; t.pollMailbox(); check(0);
}
'''
with tempfile.TemporaryDirectory() as directory:
    cpp = Path(directory) / 'mailbox.cpp'
    exe = cpp.with_suffix('')
    cpp.write_text(program)
    subprocess.run(['clang++', '-std=c++20', '-fsanitize=address,undefined', cpp, '-o', exe], check=True)
    subprocess.run([exe], check=True)
