"""Exercise the real mailbox with host doubles for the game and GUI."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/smo-tas/Mailbox.cpp').read_text()
program = r'''
#include <atomic>
#include <cmath>
#include <typeinfo>
#include <vector>
using f32=float;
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
namespace compat { bool v130=false; bool isV130(){return v130;} }
namespace lunakit {
struct { int calls=0; float x=0,vz=0,angle=0; const void* player=nullptr; } kfr;
void pollKfrTrace(const volatile f32* pos, const volatile f32* vel, f32 angle, const void* player) {
    ++kfr.calls; kfr.x=pos[0]; kfr.vz=vel[2]; kfr.angle=angle; kfr.player=player;
}
}
struct Entry { char mName[256]; };
struct Result { bool error; bool failed() { return error; } };
namespace sead {
struct Vector3f { float x,y,z; static const Vector3f zero; };
const Vector3f Vector3f::zero{};
struct Quatf { float w,x,y,z; };
template<int N> struct FixedSafeString {
    const char* text="TestStage";
    const char* cstr(){return text;}
};
}
struct CmdTpMarCap { sead::Vector3f pos; sead::Quatf rot; } lastTp;
struct PlayerActorHakoniwa;
struct STAS {
    bool mIsUseAbsJoystick=false;
    void setAbsoluteJoystick(bool v){mIsUseAbsJoystick=v;}
    bool mIsTeleportThroughWalls=false;
    void setTeleportThroughWalls(bool v){mIsTeleportThroughWalls=v;}
    void stopTasks(u32);
    static void teleportMario(PlayerActorHakoniwa*, const CmdTpMarCap& tp){lastTp=tp;}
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
    bool isRecording(){return record;}
    bool isReplaying(){return replay;}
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

struct PlayerStateWait {} wait;
struct State { PlayerStateWait* state=&wait; } state;
struct Keeper { int mStateCtrl=1; int getCurrentNerve(){return 1;} } keeper;
namespace gui { auto findStateInfo=+[](int,int){return &state;}; }
struct Pose {
    sead::Vector3f getTrans(){return {1,2,3};}
    sead::Vector3f getVelocity(){return {4,5,6};}
    int getQuatPtr(){return 1;}
} pose;
namespace MathHelper { sead::Vector3f QuatToEuler(int){return {0,float(M_PI/2),0};} }
struct PlayerActorBase { virtual Keeper* getNerveKeeper(){return &keeper;} };
struct PlayerActorHakoniwa : PlayerActorBase { Pose* mPoseKeeper=&pose; bool mHackKeeper=true; } player;
bool dead;
namespace PlayerFunction { bool isPlayerDeadStatus(PlayerActorBase*){return dead;} }
namespace PlayerHelper { void killPlayer(PlayerActorHakoniwa*){dead=true;} }
struct StageScene {} stage, *scene;
auto tryGetStageScene(StageScene* = nullptr){return scene;}
auto tryGetHakoniwaSequence(){return &stage;}
auto tryGetPlayerActor(StageScene*){return &player;}
struct Hit { int mCurrentHealth=3; bool mIsKidsMode=false; } hit;
struct Data {
    int index=0,mCoinNum=45;
    auto getGameDataFile(){return this;}
    auto getPlayerHitPointData(){return &hit;}
    int getPlayingFileId(){return index;}
} data;
auto tryGetGameDataHolder(StageScene* = nullptr){return &data;}
using Name=sead::FixedSafeString<128>;
struct EntryDB {Name name, category;};
struct World {const char* mainStageName="TestStage"; std::vector<EntryDB> stageList;};
struct WorldList {std::vector<World> mWorldList{World{}};} list;
namespace edit {
struct Layout {int HakoniwaSequence_mStageName,mNext,HakoniwaSequence_mNextScenarioNum,GameDataHolder_mWorldList,StageSceneStatePauseMenu_mStateOption;} offsets,*layout=&offsets;
template<class T> T& field(auto,int){
    if constexpr(std::is_same_v<T,WorldList*>){static auto* ptr=&list;return ptr;}
    else if constexpr(std::is_same_v<T,s32>){static int scenario=2;return scenario;}
    else {static T value{};return value;}
}
}
struct Custom {
    int getResourceCount(){return 0;}
    Custom* getResource(int){return this;}
    int getResourceSize(){return 0;}
    Custom* getCategory(int){return this;}
    int getCategorySize(){return 0;}
    bool getEntryValid(int){return false;}
    const char* getEntryName(int){return "";}
};
enum SaveFileIdx { MAX_SIZE=5 };
struct HomeMenuFile {
    static inline bool open=false;
    static bool isGamePauseMenuOpen(StageScene*){return open;}
    static bool loadFile(StageScene*,Data* d,int i,int){d->index=i;scene=nullptr;return true;}
};
struct HomeMenuWorlds {
    static bool warpToStage(Data*,const char*,int scenario){return scenario==-1;}
};
struct CategoryReloadScene {bool tryReload(){return true;}};
struct CategoryWarp {
    static constexpr int mMaxSaves=8;
    int slot=-1;
    void saveTeleportData(PlayerActorHakoniwa*,int i){slot=i;}
    void loadTeleportData(PlayerActorHakoniwa*,int i){assert(slot==i);}
};
struct CategoryHealth {void setHealth(Hit* h,int v,bool){h->mCurrentHealth=v;}};
struct CategoryCoins {bool setCoins(int v){data.mCoinNum=v;return true;}};
struct WindowEditor {
    template<class T> T* findCategory(){static T cat;return &cat;}
    bool growSeeds(){return true;}
};
using WindowDupHotkeys=WindowEditor;
struct WindowMoonRefresh {
    bool gray=false, disable=false;
    void setMoonOptions(bool g,bool d){gray=g;disable=d;}
    bool getIsRefreshEnabled(){return disable;}
    bool getIsGrayRefreshEnabled(){return gray;}
};
struct WindowStagePause {
    static inline StageScene* awaitingMovement=nullptr;
    bool paused=false,pending=false;
    bool getStagePaused(){return paused;}
    bool isPausing(){return paused || pending;}
    void tryTogglePause(){paused=!paused;}
    bool advancePending(){return pending;}
    bool beginAdvance(StageScene* s){awaitingMovement=s;paused=false;pending=true;return true;}
    bool tryAdvanceFrame(){if(pending){paused=true;pending=false;} return true;}
};
const char *windowNameStagePause="", *windowNameMoonRefresh="", *windowNameParamEditor="", *windowNameDupHotkeys="";
struct DevGuiManager {
    static DevGuiManager* instance(){ static DevGuiManager gui; return &gui; }
    Custom* getCustomStageManager(){return nullptr;}
    template<class T> T* getWindow(const char*){
        if constexpr(std::is_same_v<T,WindowTAS>) return &window;
        else {static T instance; return &instance;}
    }
};
''' + source[source.index('namespace {'):] + r'''
int main(){
    STAS t;
    t.logMailbox();
    assert(box.version==2 && box.size==0x390);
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
    assert((box.flags & 24)==24);
    box.arg_flags=2; command(20); check(0); assert(box.running && !g->record && g->replay);
    command(3); check(0); assert(!box.running && !g->record && !g->replay);
    publish(box.arg_name,"missing"); command(1);
    window.pending=false; t.pollMailbox(); check(2);
    command(5); assert(box.ack_seq!=box.cmd_seq);
    window.pending=false; window.failed=true; t.pollMailbox(); check(4);
    command(5); window.pending=false; window.failed=false; t.pollMailbox(); check(0);
    command(8); check(4);
    scene=&stage;
    t.pollMailbox();
    assert(box.flags==96 && box.hp==3 && box.coins==45 && box.file_id==1 && box.scenario==2);
    assert(box.player_pos[1]==2 && box.player_vel[2]==6 && fabs(box.player_angle-90)<0.001);
    assert(!strcmp((const char*)box.player_state,"PlayerStateWait") && !strcmp((const char*)box.stage,"TestStage"));
    box.arg_value=5; HomeMenuFile::open=true;
    command(6); check(4); command(7); check(4);
    HomeMenuFile::open=false; command(6); check(0); assert(data.index==4);
    assert(!box.flags && !box.stage[0] && !box.player_state[0] && !box.player_pos[1] && !box.player_vel[2]);
    assert(!box.file_id && !box.scenario && !box.hp && !box.coins && !box.player_angle);
    scene=&stage; command(7); check(0); assert(!scene && data.index==4);
    scene=&stage; command(8); check(0);
    box.arg_value=~1u; command(9); check(1); box.arg_value=~0u;
    publish(box.arg_name,"TestStage"); command(9); check(0);
    box.arg_flags=1; box.arg_f32[0]=42; box.arg_f32[3]=180; command(10); check(0);
    assert(lastTp.pos.x==42 && lastTp.rot.y==1);
    box.arg_flags=0; command(10); check(0); assert(!lastTp.rot.w && !lastTp.rot.y);
    box.arg_value=8; command(11); check(1); command(12); check(1);
    box.arg_value=7; command(11); check(0); command(12); check(0);
    box.arg_value=1; command(14); check(4);
    command(13); check(0); command(13); check(0); assert(box.flags&1);
    box.arg_value=601; command(14); check(1);
    box.arg_value=600; command(14);
    for(int i=0;i<600;i++){
        t.pollMailbox(); assert(box.ack_seq!=box.cmd_seq && WindowStagePause::awaitingMovement==scene);
        WindowStagePause::awaitingMovement=nullptr;
        t.pollMailbox();
    }
    check(0); assert(box.flags&1);
    box.arg_value=1; command(14); scene=nullptr; t.pollMailbox(); check(4);
    scene=&stage; command(15); check(0); command(16); check(0); assert(box.flags&2);
    command(21); check(0); assert(box.flags&4);
    command(22); check(0);
    box.arg_value=8; command(18); check(0); assert(box.hp==8);
    box.arg_value=9999; command(19); check(0); assert(box.coins==9999);
    command(17); check(0); assert(dead);
    box.arg_value=2; command(18); check(4);
    box.arg_value=2; command(23); check(1); assert(!t.mIsTeleportThroughWalls);
    box.arg_value=1; command(23); check(0); assert(t.mIsTeleportThroughWalls);
    box.arg_value=0; command(23); check(0); assert(!t.mIsTeleportThroughWalls);
    // The KFR trace runs once per poll on 1.3.0 only, with the values just published.
    assert(!lunakit::kfr.calls);
    compat::v130=true;
    t.pollMailbox();
    assert(lunakit::kfr.calls==1 && lunakit::kfr.player==&player);
    assert(lunakit::kfr.x==1 && lunakit::kfr.vz==6 && fabs(lunakit::kfr.angle-90)<0.001);
    scene=nullptr; t.pollMailbox();
    assert(lunakit::kfr.calls==2 && !lunakit::kfr.player && !lunakit::kfr.x);
}
'''
with tempfile.TemporaryDirectory() as directory:
    cpp = Path(directory) / 'mailbox.cpp'
    exe = cpp.with_suffix('')
    cpp.write_text(program)
    subprocess.run(['clang++', '-std=c++20', '-fsanitize=address,undefined', cpp, '-o', exe], check=True)
    subprocess.run([exe], check=True)
