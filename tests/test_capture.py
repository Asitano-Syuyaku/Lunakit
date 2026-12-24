"""Run teleports, warp slots and Noclip on a simulated Mario and captures of each pose type."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]


def read(path):
    return '\n'.join(line for line in (root / path).read_text().splitlines()
                     if not line.startswith('#include') and line != '#pragma once')


def between(text, start, end):
    return text[text.index(start):text.index(end, text.index(start))]


helper = read('include/helpers/CaptureHelper.h') + read('src/helpers/CaptureHelper.cpp')
warp = read('src/devgui/categories/edit/CategoryWarp.cpp')
warp = warp[warp.index('void CategoryWarp::saveTeleportData'):]
stas = between(read('src/smo-tas/STAS.cpp'), 'void STAS::teleportMario', '\nnamespace {')
noclip = between(read('src/devgui/settings/SettingsHooks.cpp'), 'static void moveNoclip', 'HkTrampoline SaveHook')
scene_hook = between(read('src/main.cpp'), 'HkTrampoline SceneEndInitHook', '\n};')
assert 'CaptureHelper::forgetHold();' in scene_hook.split('if (scene')[0]

program = r'''
#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <typeinfo>
namespace sead {
struct Vector2f { float x, y; }; using Vector2 = Vector2f;
struct Vector3f { float x, y, z; bool operator==(const Vector3f&) const = default; };
struct Quatf { float x, y, z, w; Quatf() = default;
    Quatf(float w, float x, float y, float z) : x(x), y(y), z(z), w(w) {}
    bool operator==(const Quatf&) const = default; };
}
using sead::Vector3f; using sead::Quatf;
bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }
bool near(Vector3f a, Vector3f b) { return near(a.x, b.x) && near(a.y, b.y) && near(a.z, b.z); }
Vector3f frontOf(const Quatf& q) {
    return {2 * (q.x * q.z + q.w * q.y), 2 * (q.y * q.z - q.w * q.x), 1 - 2 * (q.x * q.x + q.y * q.y)};
}
int actorTouches;
namespace al {
struct LiveActorFlag { bool isDead = false, isCollideOff = false; };
struct ActorPoseKeeperBase {
    Vector3f trans{}, velocity{}, gravity{0, -1, 0};
    virtual ~ActorPoseKeeperBase() = default;
    virtual Vector3f* getFrontPtr() { return nullptr; }
    virtual Quatf* getQuatPtr() { return nullptr; }
    virtual const Vector3f& getGravity() const { return gravity; }
    virtual void updatePoseQuat(const Quatf&) = 0;
    virtual Quatf calcQuat() const = 0;
};
struct QuatPose : ActorPoseKeeperBase {
    Quatf quat{1, 0, 0, 0};
    Quatf* getQuatPtr() override { return &quat; }
    void updatePoseQuat(const Quatf& q) override { quat = q; }
    Quatf calcQuat() const override { assert(false); return quat; }
};
struct FrontPose : ActorPoseKeeperBase {
    Vector3f front{0, 0, 1};
    int full = 0;
    Vector3f* getFrontPtr() override { return &front; }
    void updatePoseQuat(const Quatf& q) override { front = frontOf(q); ++full; }
    Quatf calcQuat() const override {
        const float half = std::atan2(front.x, front.z) / 2;
        return {std::cos(half), 0, std::sin(half), 0};
    }
};
// Rotation or matrix: no quaternion and no front.
struct OtherPose : ActorPoseKeeperBase {
    Quatf value{1, 0, 0, 0};
    void updatePoseQuat(const Quatf& q) override { value = q; }
    Quatf calcQuat() const override { return value; }
};
struct LiveActor {
    virtual ~LiveActor() = default;
    ActorPoseKeeperBase* pose = nullptr;
    LiveActorFlag flags;
    ActorPoseKeeperBase* getPoseKeeper() const { return pose; }
    LiveActorFlag* getFlags() const { return const_cast<LiveActorFlag*>(&flags); }
};
void offCollide(LiveActor* a) { ++actorTouches; a->flags.isCollideOff = true; }
void onCollide(LiveActor* a) { ++actorTouches; a->flags.isCollideOff = false; }
void setTrans(LiveActor* a, const Vector3f& v) { a->pose->trans = v; }
const Vector3f& getTrans(const LiveActor* a) { return a->pose->trans; }
Vector3f* getTransPtr(LiveActor* a) { return &a->pose->trans; }
void setVelocityZero(LiveActor* a) { a->pose->velocity = {}; }
void updatePoseQuat(LiveActor* a, const Quatf& q) { a->pose->updatePoseQuat(q); }
const Quatf& getQuat(const LiveActor* a) { static const Quatf unit{1, 0, 0, 0}; auto* q = a->pose->getQuatPtr(); return q ? *q : unit; }
void calcQuat(Quatf* q, const LiveActor* a) { *q = a->pose->calcQuat(); }
void setFront(LiveActor* a, const Vector3f& v) { *a->pose->getFrontPtr() = v; }
Vector3f camera{0, 0, -100};
const Vector3f& getCameraPos(const LiveActor*, int) { return camera; }
float clamp(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }
}
struct Koopa : al::LiveActor {};
struct Kuribo : al::LiveActor {};
struct PlayerHackKeeper { al::LiveActor* mHackActor = nullptr; bool mIsHackDemoStarted = false; };
struct PlayerActorHakoniwa : al::LiveActor {
    PlayerHackKeeper* mHackKeeper = nullptr;
    int starts = 0, ends = 0;
    void startDemoPuppetable() { ++starts; }
    void endDemoPuppetable() { ++ends; }
};
bool demo;
namespace rs { bool isActiveDemo(const al::LiveActor*) { return demo; } }
struct CmdTpMarCap { Vector3f pos; Quatf rot; };
struct IUsePlayerCollision;
namespace rs { void resetCollision(IUsePlayerCollision*) { assert(false); } }
int follows;
struct STAS {
    bool mIsTeleportThroughWalls = false;
    static STAS* instance() { return nullptr; }
    static void followTeleport() { ++follows; }
    static void teleportMario(PlayerActorHakoniwa*, const CmdTpMarCap&);
};
struct Holder { bool getGameDataFile() { return true; } } holder;
Holder* tryGetGameDataHolder() { return &holder; }
namespace GameDataFunction { const char* getCurrentStageName(Holder*) { return "stage"; } }
struct WarpSaveState { char stage[128]{}; bool mSaved = false; Vector3f mTrans{}; Quatf mQuat{1, 0, 0, 0}; };
struct CategoryWarp {
    WarpSaveState mStates[2]; bool disablePuppet = false;
    void saveTeleportData(PlayerActorHakoniwa*, int);
    void loadTeleportData(PlayerActorHakoniwa*, int);
};
struct DevGuiManager {
    bool on = false;
    static DevGuiManager* instance() { static DevGuiManager m; return &m; }
    DevGuiManager* getSettings() { return this; }
    bool getStateByName(const char* n) { assert(!std::strcmp(n, "Noclip")); return on; }
};
struct InputHelper {
    static inline sead::Vector2f stick{}; static inline bool zl = false, zr = false;
    static sead::Vector2f getLeftStick() { return stick; }
    static bool isHoldX() { return false; } static bool isHoldY() { return false; }
    static bool isHoldA() { return false; } static bool isHoldB() { return false; }
    static bool isHoldZL() { return zl; } static bool isHoldZR() { return zr; }
};
float power(float v, int) { return v * v; }
bool ready = true;
bool isCaptureNoclipReady() { return ready; }
#define LK_SCOPE(x)
#define TrampolineStatic() void (*orig)(PlayerActorHakoniwa*)
using HkTrampoline = void (*)(void (*)(PlayerActorHakoniwa*), PlayerActorHakoniwa*);
''' + helper + warp + stas + noclip + r'''
int origs;
void step(PlayerActorHakoniwa& p, bool on) {
    DevGuiManager::instance()->on = on;
    const int before = origs;
    NoclipMovementHook([](PlayerActorHakoniwa*) { ++origs; }, &p);
    assert(origs == before + 1);
}
Quatf yaw(float degrees) { const float h = degrees * float(M_PI) / 360; return {std::cos(h), 0, std::sin(h), 0}; }

int main() {
    al::QuatPose marioPose, goombaPose; al::FrontPose bowserPose, frogPose; al::OtherPose otherPose, badBowser;
    PlayerHackKeeper keeper; PlayerActorHakoniwa mario; mario.pose = &marioPose; mario.mHackKeeper = &keeper;
    Koopa bowser; bowser.pose = &bowserPose;
    Kuribo goomba; goomba.pose = &goombaPose;
    Kuribo frog; frog.pose = &frogPose;
    Kuribo other; other.pose = &otherPose;
    const Quatf none{0, 0, 0, 0};

    // Teleports: Mario alone, then captures.
    STAS::teleportMario(&mario, {{1, 2, 3}, yaw(90)});
    assert(mario.starts == 1 && mario.ends == 1 && marioPose.trans == (Vector3f{1, 2, 3}) && marioPose.quat == yaw(90));
    assert(follows == 1);
    keeper.mHackActor = &bowser;
    bowserPose.velocity = {5, 5, 5};
    STAS::teleportMario(&mario, {{10, 20, 30}, yaw(90)});
    assert(bowserPose.trans == (Vector3f{10, 20, 30}) && bowserPose.velocity == Vector3f{} && near(bowserPose.front, {1, 0, 0}));
    assert(mario.starts == 1 && marioPose.trans == (Vector3f{1, 2, 3}) && !bowserPose.full && !bowser.flags.isCollideOff && follows == 2);
    STAS::teleportMario(&mario, {{11, 20, 30}, none});
    assert(bowserPose.trans.x == 11 && near(bowserPose.front, {1, 0, 0}));
    // Not normalized, tilted, looking straight down, and NaN.
    STAS::teleportMario(&mario, {{}, {0, 0, 3, 0}}); assert(near(bowserPose.front, {0, 0, -1}));
    STAS::teleportMario(&mario, {{}, {std::cos(0.3f), std::sin(0.3f), 0, 0}}); assert(near(bowserPose.front, {0, 0, 1}));
    STAS::teleportMario(&mario, {{}, yaw(90)});
    STAS::teleportMario(&mario, {{}, {std::sqrt(0.5f), std::sqrt(0.5f), 0, 0}}); assert(near(bowserPose.front, {1, 0, 0}));
    STAS::teleportMario(&mario, {{}, {NAN, 0, 0, 0}}); assert(near(bowserPose.front, {1, 0, 0}));
    // The turn stays on the plane of a sideways gravity.
    bowserPose.gravity = {1, 0, 0};
    STAS::teleportMario(&mario, {{}, yaw(45)}); assert(near(bowserPose.front, {0, 0, 1}));
    bowserPose.gravity = {0, -1, 0};
    // A pose without a front must not reach setFront.
    bowser.pose = &badBowser; STAS::teleportMario(&mario, {{}, yaw(90)}); assert(badBowser.value == yaw(90)); bowser.pose = &bowserPose;
    // Collision that was off stays off. A capture without a pose is not moved.
    bowser.flags.isCollideOff = true; STAS::teleportMario(&mario, {{}, none}); assert(bowser.flags.isCollideOff);
    bowser.flags.isCollideOff = false;
    bowser.pose = nullptr; STAS::teleportMario(&mario, {{4, 4, 4}, none}); assert(marioPose.trans.x == 4 && mario.starts == 2);
    bowser.pose = &bowserPose;

    // Warp slots read and restore the capture, for every pose type.
    CategoryWarp warp;
    al::LiveActor* all[] = {&bowser, &goomba, &frog, &other};
    for (auto* actor : all) {
        keeper.mHackActor = actor;
        STAS::teleportMario(&mario, {{7, 8, 9}, yaw(120)});
        warp.saveTeleportData(&mario, 0); assert(!std::strcmp(warp.mStates[0].stage, "stage"));
        assert(warp.mStates[0].mSaved && near(frontOf(warp.mStates[0].mQuat), frontOf(yaw(120))));
        STAS::teleportMario(&mario, {{}, yaw(-30)});
        warp.loadTeleportData(&mario, 0);
        assert(actor->pose->trans == (Vector3f{7, 8, 9}) && near(frontOf(CaptureHelper::getQuat(actor)), frontOf(yaw(120))));
    }
    assert(mario.starts == 2 && mario.ends == 2);
    keeper.mHackActor = nullptr;
    warp.saveTeleportData(&mario, 1); assert(warp.mStates[1].mTrans.x == 4 && warp.mStates[1].mQuat == yaw(90));
    warp.loadTeleportData(&mario, 0); assert(mario.starts == 3 && marioPose.trans.x == 7 && near(frontOf(marioPose.quat), frontOf(yaw(120))));

    // Noclip off touches nothing.
    keeper.mHackActor = &bowser;
    actorTouches = 0; mario.starts = mario.ends = 0;
    step(mario, false);
    assert(!actorTouches && !mario.starts && !mario.ends);
    // Held against gravity, moved up and down, facing kept, Mario never puppeted.
    bowserPose.trans = {0, 100, 0}; bowserPose.front = {1, 0, 0};
    step(mario, true);
    assert(CaptureHelper::isHeld() && bowser.flags.isCollideOff);
    for (int i = 0; i < 100; ++i) { bowserPose.trans.y -= 2; bowserPose.velocity.y = -2; step(mario, true); }
    assert(bowserPose.trans == (Vector3f{0, 100, 0}) && bowserPose.velocity == Vector3f{});
    InputHelper::zr = true; step(mario, true); assert(bowserPose.trans.y == 110);
    InputHelper::zr = false; InputHelper::zl = true; step(mario, true); assert(bowserPose.trans.y == 100);
    InputHelper::zl = false; InputHelper::stick = {0, 1}; step(mario, true); assert(near(bowserPose.trans, {0, 100, 20}));
    // Directly above the camera.
    al::camera = {0, 0, 20}; step(mario, true); assert(near(bowserPose.trans, {0, 100, 20}));
    al::camera = {0, 0, -100}; InputHelper::stick = {};
    // Teleports move the hold too.
    STAS::teleportMario(&mario, {{500, 1, 2}, yaw(180)}); step(mario, true);
    assert(bowserPose.trans == (Vector3f{500, 1, 2}) && near(bowserPose.front, {0, 0, -1}) && bowser.flags.isCollideOff);
    // Demos: the game places the actor, and the hold goes on from there.
    for (bool* flag : {&demo, &keeper.mIsHackDemoStarted, &bowser.flags.isDead}) {
        *flag = true; step(mario, true);
        assert(!CaptureHelper::isHeld() && !bowser.flags.isCollideOff);
        bowserPose.trans = {1, 1, 1}; step(mario, true); assert(bowserPose.trans.x == 1);
        *flag = false; step(mario, true); assert(CaptureHelper::isHeld() && bowserPose.trans.x == 1);
    }
    // Off: collision back, facing and position kept, no puppet end.
    step(mario, false);
    assert(!CaptureHelper::isHeld() && !bowser.flags.isCollideOff && near(bowserPose.front, {0, 0, -1}) && !mario.starts && !mario.ends);
    // Collision that was off before stays off; another capture takes over; capture ends -> Mario.
    bowser.flags.isCollideOff = true; step(mario, true); keeper.mHackActor = &goomba; step(mario, true);
    assert(bowser.flags.isCollideOff && goomba.flags.isCollideOff);
    keeper.mHackActor = nullptr; step(mario, true);
    assert(!goomba.flags.isCollideOff && mario.starts == 1 && !mario.ends);
    step(mario, false); assert(mario.ends == 1); step(mario, false); assert(mario.ends == 1);
    // A capture forced while Mario is a puppet is not ended by switching off.
    step(mario, true); keeper.mHackActor = &goomba; step(mario, true); step(mario, false); assert(mario.ends == 1 && !goomba.flags.isCollideOff);
    // Scene change: the old actor is never touched again.
    step(mario, true); CaptureHelper::forgetHold(); keeper.mHackActor = nullptr; actorTouches = 0;
    step(mario, true); step(mario, false); assert(!actorTouches);
    // Without the ZL/ZR patch Noclip behaves as before.
    ready = false; keeper.mHackActor = &goomba; mario.starts = mario.ends = 0;
    step(mario, true); step(mario, false); assert(mario.starts == 1 && mario.ends == 1 && !actorTouches);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'test'
    subprocess.run(['clang++', '-std=c++20', '-fsanitize=address,undefined', '-x', 'c++', '-', '-o', str(exe)],
                   input=program, text=True, check=True)
    subprocess.run([exe], check=True)
print('PASS: capture teleports, warp slots and Noclip')
