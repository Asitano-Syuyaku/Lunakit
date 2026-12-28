"""Exercise the production rescue callbacks around simulated scene movements."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
source = (root / 'src/helpers/FallRescue.cpp').read_text()
source = source[source.index('namespace FallRescue {'):]
# Replace only platform layout checks, thread ID and the game's RTTI nerve name.
source = source[:source.index('static_assert')] + source[source.index('enum : unsigned'):]
source = source[:source.index('uintptr_t threadId()')] + 'uintptr_t threadId() { return tid; }\n' + source[source.index('struct Pose'):]
source = source.replace('N12_GLOBAL__N_117StageSceneNrvPlayE', '4Play')
program = r'''
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstring>
#include <string>
#include <span>
#include <typeinfo>
uintptr_t tid = 1;
bool falling, handled, recovery, lastHP, grounded, binding, demo, held, accept = true;
int follows, resets, kills, restarts;
struct Play {};
namespace sead { struct Vector3f { float x,y,z; }; struct Quatf { float w,x,y,z; }; }
namespace al {
struct HitSensor {} receiver, sender;
struct IUseAreaObj {};
struct CollisionParts { bool moving; bool isMoving() const { return moving; } } part;
struct LiveActor : IUseAreaObj {
    virtual ~LiveActor() = default;
    sead::Vector3f pos{}; sead::Quatf rot{1};
    bool isDead{}, isCollideOff{};
    LiveActor* getFlags() { return this; }
    bool getCollider() { return true; }
    bool getPoseKeeper() { return true; }
};
auto getTrans(LiveActor* a) { return a->pos; }
auto getQuat(LiveActor* a) { return a->rot; }
void setTrans(LiveActor* a, sead::Vector3f p) { a->pos=p; }
void setVelocityZero(LiveActor*) {}
void updatePoseQuat(LiveActor* a, sead::Quatf q) { a->rot=q; }
struct Sequence {} seq;
struct Scene {
    struct { const char* cstr() { return "StageScene"; } } mName; bool mIsAlive=true, play=true; Play nerve;
    Scene* getNerveKeeper() { return this; }
    Play* getCurrentNerve() { return play ? &nerve : nullptr; }
};
}
struct StageScene : al::Scene {} scene;
struct PlayerHackKeeper {
    al::HitSensor *mHackHitSensor{}, *mParentBodySensor{};
    bool mIsHackDemoStarted{};
    al::LiveActor* actor{};
} keeper;
struct IUsePlayerCollision {} collider;
struct PlayerActorHakoniwa : al::LiveActor {
    PlayerHackKeeper* mHackKeeper=&keeper;
    IUsePlayerCollision* mCollider=&collider;
    void* mRecoverySafetyPoint=this;
} p;
struct GameDataFile {} file;
struct GameDataHolder {
    bool mIsStageChanging{}, mIsStageEnding{};
    GameDataFile* getGameDataFile() { return &file; }
} holder;
const char* stage="A";
namespace GameDataFunction { const char* getCurrentStageName(GameDataHolder*) { return stage; } }
auto* tryGetGameDataHolder() { return &holder; }
auto* tryGetSequence() { return &al::seq; }
auto* tryGetStageScene() { return &scene; }
al::LiveActor* tryGetPlayerActor(al::Scene*) { return &p; }
namespace rs {
bool isActiveDemo(al::LiveActor*) { return demo; }
bool isPlayerBinding(al::LiveActor*) { return binding; }
void resetCollision(IUsePlayerCollision*) { ++resets; }
}
namespace CaptureHelper {
bool isHeld() { return held; }
auto* getActor(PlayerActorHakoniwa*) { return keeper.actor; }
auto getQuat(al::LiveActor* a) { return a->rot; }
bool teleport(PlayerActorHakoniwa*, sead::Vector3f v, sead::Quatf q) {
    keeper.actor->pos=v; keeper.actor->rot=q; return true;
}
}
struct STAS {
    bool running{}, rewind{}, seek{}, restartable{}, ending{};
    static STAS* instance() { static STAS tas; return &tas; }
    bool isRunning() { return running; }
    bool rewinding() { return rewind; }
    bool seeking() { return seek; }
    bool canRestartScene(bool allowSeek) { return running && (!rewind || (allowSeek && seek)) && restartable; }
    void restartScene(bool allowSeek) { assert(canRestartScene(allowSeek)); ++restarts; running=false; rewind=true; seek=false; }
    bool isEndPending() { return ending; }
    bool hasStartTasks() { return false; }
    static void followTeleport() { ++follows; }
};
struct DevGuiSettings {
    enum class RescuePlace { Off, Slot, Entry, Ground } rescuePlace{};
    bool rescueReload{}, rescueDuringTas{}, noclip{};
    bool getStateByName(const char*) { return noclip; }
} settings;
struct CategoryWarp {
    bool mSaved{}; const char* stage="A"; sead::Vector3f mTrans{30}; sead::Quatf mQuat{1};
    auto& selectedSlot() { return *this; }
} slot;
const char* windowNameParamEditor="Param Editor";
struct WindowEditor { template<class T> T* findCategory() { return &slot; } } editor;
struct DevGuiManager {
    static DevGuiManager* instance() { static DevGuiManager gui; return &gui; }
    auto* getSettings() { return &settings; }
    template<class T> T* getWindow(const char*) { return &editor; }
};
struct CategoryReloadScene {
    static bool tryReloadAtEntrance(StageScene*) { ++kills; return accept; }
};
namespace compat {
bool replaceCalls(unsigned start, std::span<const uintptr_t> hooks) {
    assert(start==99 && hooks.size()==18);
    for (unsigned i=0;i<hooks.size();++i) assert(bool(hooks[i])==(i>=8));
    return true;
}
uintptr_t mainFunction(unsigned line) {
    switch(line) {
    case 99: return uintptr_t(+[](al::LiveActor*) { return falling; });
    case 100: return uintptr_t(+[](const al::IUseAreaObj*, const sead::Vector3f& v) { return v.x<0; });
    case 101: return uintptr_t(+[](al::HitSensor*,al::HitSensor*) { return handled; });
    case 102: return uintptr_t(+[](const void*) { return recovery; });
    case 103: return uintptr_t(+[](PlayerActorHakoniwa*) { return lastHP; });
    case 104: return uintptr_t(+[](const void*) { return grounded; });
    case 105: case 106: return uintptr_t(+[](const void*) -> const al::CollisionParts* { return grounded ? &al::part : nullptr; });
    default: std::abort();
    }
}
}
namespace FallRescue {
struct SavedPoses {sead::Vector3f entry, ground; sead::Quatf entryRot, groundRot;};
}
''' + source + r'''
using namespace FallRescue;
void start() { assert(begin(&scene)); }
void finish() { end(&scene); finishReload(&scene); }
void tick() { start(); finish(); }
int main() {
    assert(install());
    sceneInit(&scene);
    p.pos.x=10; falling=true;
    assert(!begin(&scene) && marioArea(&p) && !deadFloor(&p, false));
    settings.rescuePlace=Place::Entry;
    p.pos.x=20;
    settings.noclip=true; assert(!begin(&scene)); settings.noclip=false;
    STAS::instance()->running=true; assert(!begin(&scene)); STAS::instance()->running=false;
    STAS::instance()->rewind=true; assert(!begin(&scene)); STAS::instance()->rewind=false;
    scene.play=false; assert(!begin(&scene)); scene.play=true;
    start();
    tid=2; assert(marioArea(&p)); tid=1;
    binding=true; assert(marioArea(&p)); binding=false;
    recovery=true; assert(marioArea(&p)); lastHP=true;
    assert(!marioArea(&p) && p.pos.x==10 && resets==1 && follows==1);
    assert(deadFloor(&p, false) && follows==1); finish();
    recovery=false;
    settings.rescuePlace=Place::Slot;
    start();
    assert(marioArea(&p)); slot.mSaved=true; stage="B"; assert(marioArea(&p)); stage="A";
    slot.mTrans.x=-1; assert(marioArea(&p)); slot.mTrans.x=NAN; assert(marioArea(&p));
    slot.mTrans.x=30; assert(deadFloor(&p, false) && p.pos.x==30); finish();
    settings.rescuePlace=Place::Ground;
    start(); assert(marioArea(&p)); grounded=true; p.pos.x=40; finish();
    start(); p.pos.x=45; assert(!deadFloor(&p, true)); finish();
    al::part.moving=true; p.pos.x=50; tick(); al::part.moving=false; grounded=false;
    start(); assert(!marioArea(&p) && p.pos.x==40); finish();
    al::LiveActor cap, npc;
    keeper={&al::receiver,&al::sender,false,&cap};
    start(); assert(!deadFloor(&p, false) && marioArea(&p) && actorArea(&cap)); grounded=true; cap.pos.x=60; finish(); tick();
    start(); cap.pos.x=70;
    handled=true; assert(captureCheck(&al::receiver,&al::sender) && cap.pos.x==70); handled=false;
    assert(!captureCheck(&al::sender,&al::receiver) && actorArea(&npc));
    assert(captureCheck(&al::receiver,&al::sender) && cap.pos.x==60 && p.pos.x==60); finish();
    start(); cap.pos.x=80; assert(!actorArea(&cap) && cap.pos.x==60); finish();
    keeper={}; sceneInit(&scene); start(); assert(marioArea(&p)); finish();

    settings.rescuePlace=Place::Off; settings.rescueReload=true;
    start(); assert(!marioArea(&p) && deadFloor(&p, false) && kills==0); finish(); assert(kills==1);
    sceneInit(&scene); p.pos.x=90;
    for(int i=0;i<12;++i) tick();
    assert(p.pos.x==90);
    settings.rescuePlace=Place::Slot;
    start(); assert(!marioArea(&p)); finish(); sceneInit(&scene);
    slot.mTrans.x=99;
    for(int i=0;i<11;++i) tick();
    assert(p.pos.x==90); tick(); assert(p.pos.x==30);
    start(); assert(!marioArea(&p)); finish(); sceneInit(&scene); stage="B";
    for(int i=0;i<13;++i) tick();
    assert(p.pos.x==30);
    stage="A"; accept=false;
    start(); assert(!marioArea(&p)); finish(); start(); assert(marioArea(&p)); finish();
    sceneInit(&scene); accept=true;
    start(); assert(!marioArea(&p)); finish();
    for(int i=0;i<89;++i) tick();
    start(); assert(marioArea(&p)); finish();

    // During a TAS: off by default, teleports also while a rewind seeks.
    auto* tas = STAS::instance();
    tas->running=true; settings.rescueReload=false; settings.rescuePlace=Place::Entry;
    p.pos.x=10; sceneInit(&scene); assert(!begin(&scene));
    settings.rescueDuringTas=true;
    p.pos.x=20; start(); assert(!marioArea(&p) && p.pos.x==10); finish();
    tas->rewind=true; assert(!begin(&scene));
    tas->seek=true; p.pos.x=20; start(); assert(!marioArea(&p) && p.pos.x==10); finish();
    tas->rewind=tas->seek=false;
    // Restore the checkpoint's last static ground after a mid-scene reload.
    settings.rescuePlace=Place::Ground; grounded=true; p.pos.x=44; tick();
    auto saved=savePoses(&p);
    sceneInit(&scene); p.pos.x=88; tick();
    grounded=false; restorePoses(&p,saved);
    tas->rewind=tas->seek=true;
    start(); assert(!marioArea(&p) && p.pos.x==44); finish();
    tas->rewind=tas->seek=false;
    // The last scripted movement still belongs to the run. Hand off in
    // midair without losing the last ground, even if the next frame is manual.
    tas->ending=true; p.pos.x=75; tick();
    tas->ending=tas->running=false;
    start(); assert(!marioArea(&p) && p.pos.x==44);
    p.pos.x=76; // remaining movement after the death callback
    finish(); assert(p.pos.x==44);
    // Landing on the last input must update the point used in manual play.
    tas->running=tas->ending=grounded=true; p.pos.x=55; tick();
    tas->running=tas->ending=grounded=false; p.pos.x=90;
    start(); assert(!marioArea(&p) && p.pos.x==55); finish();
    // A fall on the final input is rescued too, but only when opted in.
    tas->running=tas->ending=true; p.pos.x=91;
    start(); assert(!marioArea(&p) && p.pos.x==55); finish();
    settings.rescueDuringTas=false; assert(!begin(&scene));
    tas->ending=false; settings.rescueDuringTas=true;
    // A save can begin between the death check and the end of movement.
    // Refusing that restart must not disable the next rescue.
    settings.rescueReload=tas->restartable=true;
    start(); assert(!marioArea(&p)); end(&scene);
    tas->restartable=false; finishReload(&scene);
    assert(restarts==0 && reload.phase==Reload::Idle);
    // Reload restarts the script instead of reloading under it.
    const int before=kills; settings.rescueReload=true; tas->restartable=true;
    start(); assert(!marioArea(&p)); end(&scene);
    assert(restarts==0 && kills==before);
    finishReload(&scene);
    assert(restarts==1 && kills==before && !begin(&scene));
    sceneInit(&scene); tas->running=tas->seek=true;
    start(); assert(!marioArea(&p)); finish();
    assert(restarts==2 && kills==before && !tas->seek);
    // No checkpoint: the TAS dies normally instead of being held alive.
    sceneInit(&scene); tas->running=true; tas->rewind=tas->restartable=false;
    start(); assert(marioArea(&p)); finish(); assert(restarts==2 && kills==before);
    start(); assert(marioArea(&p)); finish();
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'rescue'
    subprocess.run(['clang++', '-std=c++20', '-x', 'c++', '-', '-o', exe], input=program, text=True, check=True)
    subprocess.run([exe], check=True)
print('PASS: Fall Rescue')
