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


program = r'''
#include <cassert>
#include <cstdio>
#include <cstring>
#include <cstdint>
#include <string>
#include "smo-tas/Rewind.h"
#define LK_SCOPE(name)
using u8=unsigned char;using u32=unsigned;using s64=long long;using u64=unsigned long long;
struct Logger {
    static inline int calls;
    static inline std::string last;
    template<class... Args> static void log(const char* fmt,Args... args) {
        char text[512]; std::snprintf(text,sizeof(text),fmt,args...); last=text; ++calls;
    }
};
constexpr unsigned MiB=1024*1024;
namespace sead { using Vector3f=int;using Quatf=int;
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
        assert(parent==expected && !live && bytes==2*MiB && parent->room>=bytes);
        if(parent==reject){expected=&history;return nullptr;}
        if(failCreate)return nullptr;
        live=true;return &scratch;
    }
};
void Heap::destroy(){assert(this==&scratch && live && !currentScratch);live=false;}
struct ScopedCurrentHeapSetter{explicit ScopedCurrentHeapSetter(Heap* h){assert(h==&scratch && live);currentScratch=true;}
    ~ScopedCurrentHeapSetter(){assert(live);currentScratch=false;}};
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
struct NpadController{} pad1,pad2;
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
int playerReads=0;int* tryGetPlayerActorHakoniwa(){++playerReads;return &playerReads;}
namespace al {int getTrans(int*){return 10;}int getQuat(int*){return 20;}int getVelocity(int*){return 30;}}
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
struct TalkState{void read(GameDataFile*){}};
struct SceneEntry{struct Text{const char* value="Stage";} stage,start,placement;int scenario=1;bool warp=false;} current;
struct PadState{bool synthetic,active[2];void read(al::NpadController*){}};
struct Script{int cursor(){return 22;}bool is2P(){return true;}} script;
struct STAS {
''' + between(header,"    struct Snapshot;", "    bool restoreGame(") + r'''
    Script* mScript=&script; s64 mCurFrame=-1,mNextFrame=-1;u64 mPrevButtons[2]{};
    al::NpadController* mMotionControllers[2]{};bool mActiveMotion[2][2]{};
    const char *mCurMarTASer="",*mCurCapTASer="";
    bool mIsUseAbsJoystick=false,mWarnedMotion=false,mSavedDone=false,mIsSpeedupDone=false;
    u32 mSavedSpeed=1,mSpeed=1,mSavedUntil=0,mSpeedupFrame=0,mTarget=0;
    bool seeking(){return false;}
};
''' + between(source, "const char* saveError(", "} // namespace") + between(
    source, "struct STAS::Snapshot", "bool STAS::restoreGame(") + r'''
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
    Writer::len=initial-1024;fail("history-alloc");Writer::len=0x22d9c;
    Writer::shortWrite=true;fail("stream-size");Writer::shortWrite=false;
    Iter::root=false;fail("byaml-root");Iter::root=true;
    Iter::key=false;fail("byaml-opening-key");Iter::key=true;
    Iter::opening=true;fail("opening-save");Iter::opening=false;
    for(int i=0;i<40;++i){
        t.mCurFrame=i*100-1;
        assert(t.captureCheckpoint(i!=0) && !live && history.room>=65536);
        assert(Logger::last.find("TAS checkpoint frame=")==0);
    }
    t.mCurFrame=-1;
    assert(!t.captureCheckpoint(true) && Logger::last.find("duplicate-zero")!=std::string::npos);
    assert(t.mCheckpoints.atOrBefore(100)->frame==0);
    holder.busy=true;assert(!t.selectCheckpoint() && Logger::last.find("save-busy")!=std::string::npos);
    holder.busy=false;assert(t.selectCheckpoint() && !t.mResume->frame && t.mResume->state.random[3]==4);
    auto& pose=t.mResume->state;assert(playerReads==1 && pose.position==10 && pose.rotation==20 && pose.velocity==30 && pose.health==2);
    t.mTarget=3900;assert(t.selectCheckpoint() && t.mResume->frame==3900);
    t.clearCheckpoints();assert(history.room==initial);
}
'''
with tempfile.TemporaryDirectory() as directory:
    exe = Path(directory) / 'capture'
    subprocess.run(['clang++', '-std=c++20', '-fsanitize=address,undefined', '-I', root / 'include',
                    '-x', 'c++', '-', '-o', exe], input=program, text=True, check=True)
    subprocess.run([exe], check=True)
