#include "helpers/FallRescue.h"

#include <atomic>
#include <cmath>
#include <cstring>
#include <typeinfo>

#include "al/Library/Collision/CollisionParts.h"
#include "al/Library/LiveActor/ActorMovementFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/LiveActor/LiveActorFlag.h"
#include "al/Library/Nerve/Nerve.h"
#include "al/Library/Nerve/NerveKeeper.h"
#include "compat/PatchSites.h"
#include "devgui/DevGuiManager.h"
#include "devgui/categories/edit/CategoryWarp.h"
#include "devgui/categories/hotkeys/CategoryReloadScene.h"
#include "devgui/settings/DevGuiSettings.h"
#include "devgui/windows/WindowEditor.h"
#include "game/Player/PlayerHackKeeper.h"
#include "game/System/GameDataFunction.h"
#include "game/System/GameDataHolderAccessor.h"
#include "helpers/CaptureHelper.h"
#include "helpers/GetHelper.h"
#include "smo-tas/STAS.h"

namespace rs {
void resetCollision(IUsePlayerCollision*);
bool isPlayerBinding(const al::LiveActor*);
bool isActiveDemo(const al::LiveActor*);
}

namespace FallRescue {
namespace {
using Place = DevGuiSettings::RescuePlace;
using Actor = al::LiveActor;
using Player = PlayerActorHakoniwa;

static_assert(offsetof(GameDataHolder, mIsStageChanging) == 0x49);
static_assert(offsetof(Player, mCollider) == 0x170 && offsetof(Player, mHackKeeper) == 0x208 &&
              offsetof(Player, mRecoverySafetyPoint) == 0x270);
static_assert(offsetof(PlayerHackKeeper, mParentBodySensor) == 0x50 && offsetof(PlayerHackKeeper, mHackHitSensor) == 0x70);
static_assert(offsetof(al::CollisionParts, mIsMoving) == 0x16d);

enum : unsigned { ActorArea = 99, PositionArea, SelfCheck, CanRecover, OneHP, Grounded, MarioPart, ActorPart };

template<class Fn>
Fn* game(unsigned line) {
    return reinterpret_cast<Fn*>(compat::mainFunction(line));
}

bool installed;
std::atomic<uintptr_t> owner{};
uintptr_t threadId() {
    uintptr_t value;
    asm volatile("mrs %0, tpidrro_el0" : "=r"(value));
    return value;
}

struct Pose {
    sead::Vector3f pos{};
    sead::Quatf rot{0, 0, 0, 0};

    bool valid() const {
        float norm = rot.x * rot.x + rot.y * rot.y + rot.z * rot.z + rot.w * rot.w;
        return norm > .5f && norm < 1.5f && std::isfinite(pos.x) && std::isfinite(pos.y) && std::isfinite(pos.z);
    }
};

struct History {
    Player* player;
    Actor* body;
    Pose entry, ground;
} history{};

struct Reload {
    enum Phase { Idle, Requested, Loading, Arrived, Failed } phase;
    Place place;
    Pose target;
    char stage[128];
    GameDataFile* file;
    al::Sequence* sequence;
    int remaining, frames;
} reload{};

Place place;
bool reloadEnabled, lethalFloor;
Actor* rescuedBody;
Pose rescuedPose;

bool active() {
    const auto id = owner.load(std::memory_order_acquire);
    return id && id == threadId();
}

bool playing(al::Scene* scene) {
    auto* keeper = scene->getNerveKeeper();
    auto* nerve = keeper ? keeper->getCurrentNerve() : nullptr;
    return nerve && !strcmp(typeid(*nerve).name(), "N12_GLOBAL__N_117StageSceneNrvPlayE");
}

bool alive(Actor* actor) {
    return actor && actor->getPoseKeeper() && !actor->getFlags()->isDead;
}

Actor* controlled(Player* player) {
    auto* keeper = player->mHackKeeper;
    auto* hack = CaptureHelper::getActor(player);
    if (keeper && keeper->mHackHitSensor)
        return keeper->mIsHackDemoStarted ? nullptr : hack;
    return hack ? nullptr : player;
}

bool inArea(Actor* actor, const Pose& pose) {
    return game<bool(const al::IUseAreaObj*, const sead::Vector3f&)>(PositionArea)(actor, pose.pos);
}

bool safe(Player* player, Actor* body, const Pose& pose) {
    return pose.valid() && !inArea(player, pose) && (body == player || !inArea(body, pose));
}

bool apply(Player* player, Actor* body, const Pose& pose) {
    if (!safe(player, body, pose) || rs::isPlayerBinding(player))
        return false;
    if (body != player) {
        if (!CaptureHelper::teleport(player, pose.pos, pose.rot))
            return false;
        // Mario's own DeathArea check still uses his position during a capture.
        al::setTrans(player, pose.pos);
        al::setVelocityZero(player);
    } else {
        if (!player->mCollider)
            return false;
        al::setTrans(player, pose.pos);
        al::updatePoseQuat(player, pose.rot);
        al::setVelocityZero(player);
        rs::resetCollision(reinterpret_cast<IUsePlayerCollision*>(player->mCollider));
    }
    STAS::followTeleport();
    return true;
}

const char* stageName(GameDataHolder* holder) {
    return holder && holder->getGameDataFile() ? GameDataFunction::getCurrentStageName(holder) : nullptr;
}

Pose destination(Actor* body) {
    if (place == Place::Entry)
        return history.entry;
    if (place == Place::Ground && history.body == body)
        return history.ground;
    if (place == Place::Slot) {
        auto* editor = DevGuiManager::instance()->getWindow<WindowEditor>(windowNameParamEditor);
        auto* warp = editor ? editor->findCategory<CategoryWarp>() : nullptr;
        if (warp) {
            const auto& slot = warp->selectedSlot();
            const char* stage = stageName(tryGetGameDataHolder());
            if (slot.mSaved && stage && *stage && !strcmp(stage, slot.stage))
                return {slot.mTrans, slot.mQuat};
        }
    }
    return {};
}

bool rescue(Actor* body, bool actorOwnDeath = false) {
    Player* player = history.player;
    if (!alive(player) || !alive(body) || rs::isActiveDemo(player) || rs::isPlayerBinding(player))
        return false;
    if (rescuedBody || reload.phase == Reload::Requested || reload.phase == Reload::Loading)
        return true;
    // The stock recovery consumes HP without dying. Independent actor checks don't go through it.
    auto* safety = player->mRecoverySafetyPoint;
    if (!actorOwnDeath && safety && game<bool(const void*)>(CanRecover)(safety) && !game<bool(Player*)>(OneHP)(player))
        return false;
    Pose target = destination(body);
    if (!reloadEnabled) {
        if (!apply(player, body, target))
            return false;
        rescuedBody = body;
        rescuedPose = target;
        return true;
    }
    if (reload.phase == Reload::Failed)
        return false;
    // Do not swallow even one death check when a restart is unavailable.
    if (auto* tas = STAS::instance(); tas && tas->isRunning() && !tas->canRestartScene(true))
        return false;

    reload = {};
    reload.phase = Reload::Requested;
    reload.place = place;
    auto* holder = tryGetGameDataHolder();
    const char* stage = stageName(holder);
    if (stage && *stage && strlen(stage) < sizeof(reload.stage) && safe(player, body, target)) {
        strcpy(reload.stage, stage);
        reload.file = holder->getGameDataFile();
        reload.sequence = tryGetSequence();
        reload.target = target;
    }
    return true;
}

bool marioArea(Player* player) {
    if (!game<bool(Actor*)>(ActorArea)(player))
        return false;
    // Let the capture receive its native self-check first.
    return !active() || player != history.player || controlled(player) != player || !rescue(player);
}

bool captureCheck(al::HitSensor* receiver, al::HitSensor* sender) {
    if (game<bool(al::HitSensor*, al::HitSensor*)>(SelfCheck)(receiver, sender))
        return true;
    if (!active())
        return false;
    auto* keeper = history.player->mHackKeeper;
    return keeper && receiver && sender && keeper->mHackHitSensor == receiver && keeper->mParentBodySensor == sender &&
           rescue(controlled(history.player));
}

bool actorArea(Actor* actor) {
    if (!game<bool(Actor*)>(ActorArea)(actor))
        return false;
    return !active() || actor == history.player || controlled(history.player) != actor || !rescue(actor, true);
}

void recordGround(Player* player, Actor* body) {
    // Never hold a collision pointer across frames. Keep the last stationary support
    // when a moving platform could leave the saved position.
    using Part = const al::CollisionParts*(const void*);
    const al::CollisionParts* part;
    if (body == player) {
        if (!player->mCollider || !game<bool(const void*)>(Grounded)(player->mCollider))
            return;
        part = game<Part>(MarioPart)(player->mCollider);
    } else {
        if (!body->getCollider() || body->getFlags()->isCollideOff)
            return;
        part = game<Part>(ActorPart)(body);
    }
    if (!part || part->isMoving())
        return;
    Pose pose{al::getTrans(body), CaptureHelper::getQuat(body)};
    if (pose.valid() && !inArea(body, pose))
        history.ground = pose;
}
} // namespace

SavedPoses savePoses(Player* player) {
    // A mid-scene checkpoint restores Mario only. Never reuse a capture's ground.
    const Pose entry = history.player == player ? history.entry : Pose{};
    const Pose ground = history.player == player && history.body == player ? history.ground : Pose{};
    return {entry.pos, ground.pos, entry.rot, ground.rot};
}

void restorePoses(Player* player, const SavedPoses& poses) {
    history = {player, player, {poses.entry, poses.entryRot}, {poses.ground, poses.groundRot}};
}

bool install() {
    const auto actor = reinterpret_cast<uintptr_t>(actorArea);
    const uintptr_t callbacks[] = {0, 0, 0, 0, 0, 0, 0, 0, reinterpret_cast<uintptr_t>(marioArea),
        reinterpret_cast<uintptr_t>(captureCheck), actor, actor, actor, actor, actor, actor, actor, actor};
    return installed = compat::replaceCalls(ActorArea, callbacks);
}

bool deadFloor(const void* actor, bool noDamage) {
    if (!active() || history.player != actor)
        return false;
    lethalFloor = true;
    return !noDamage && controlled(history.player) == history.player && rescue(history.player);
}

void sceneInit(al::Scene* scene) {
    history = {};
    if (reload.phase == Reload::Loading && reload.target.valid() && scene && !strcmp(scene->mName.cstr(), "StageScene")) {
        reload.phase = Reload::Arrived;
        reload.remaining = 3600;
    } else {
        reload = {};
    }
}

bool begin(al::Scene* scene) {
    auto* gui = DevGuiManager::instance();
    auto* settings = gui ? gui->getSettings() : nullptr;
    if (!installed || !settings)
        return false;
    place = settings->rescuePlace;
    reloadEnabled = settings->rescueReload;
    if (reload.phase != Reload::Idle) {
        if (!reloadEnabled || reload.place != place)
            reload = {};
        else if (reload.remaining > 0 && --reload.remaining == 0)
            reload.phase = reload.phase == Reload::Loading ? Reload::Failed : Reload::Idle;
    }
    if (place != Place::Ground && history.ground.valid())
        history.ground = {};
    const bool enabled = reloadEnabled || place != Place::Off;
    if (!enabled && history.entry.valid())
        return false;

    if (!scene->mIsAlive || !playing(scene) || tryGetStageScene() != scene)
        return false;
    auto* base = tryGetPlayerActor(scene);
    if (!base || strcmp(typeid(*base).name(), typeid(Player).name()))
        return false;
    auto* player = static_cast<Player*>(base);
    if (!alive(player))
        return false;
    if (history.player != player)
        history = {player};
    // Snapshot the first Play pose even if the user enables rescue later in the stage.
    if (!history.entry.valid())
        history.entry = {al::getTrans(player), al::getQuat(player)};
    if (!enabled)
        return false;

    auto* tas = STAS::instance();
    // A rewind seeks by replaying the script. Rescue there too, or the replay would
    // die where the first run was rescued.
    const bool playback = settings->rescueDuringTas && tas && tas->isRunning() && (!tas->rewinding() || tas->seeking());
    // End is set before the last movement and cleared by finishFrame(). Keep
    // tracking ground through that movement so manual play inherits it.
    if ((tas && (((tas->isRunning() || tas->rewinding() || tas->isEndPending()) && !playback) || tas->hasStartTasks())) ||
        settings->getStateByName("Noclip") || CaptureHelper::isHeld()) {
        reload = {};
        history.ground = {};
        return false;
    }
    rescuedBody = nullptr;
    lethalFloor = false;
    owner.store(threadId(), std::memory_order_release);
    return true;
}

void end(al::Scene* scene) {
    owner.store(0, std::memory_order_release);
    if (!scene->mIsAlive || !playing(scene) || tryGetStageScene() != scene) {
        if (reload.phase == Reload::Requested)
            reload = {};
        return;
    }
    if (reload.phase == Reload::Requested)
        return;
    auto* player = history.player;
    if (!alive(player))
        return;
    auto* body = controlled(player);
    if (body != history.body) {
        history.body = body;
        history.ground = {};
    }
    if (!alive(body) || rs::isActiveDemo(player))
        return;
    if (rescuedBody) {
        // A death check can run before the actor finishes its movement.
        // Correct any later displacement, but never move a different capture.
        if (body == rescuedBody) {
            const auto& pos = al::getTrans(body);
            const auto& target = rescuedPose.pos;
            if (pos.x != target.x || pos.y != target.y || pos.z != target.z)
                apply(player, body, rescuedPose);
        }
        return;
    }
    if (reload.phase == Reload::Arrived) {
        auto* holder = tryGetGameDataHolder();
        const char* stage = stageName(holder);
        if (!stage || holder->mIsStageChanging || strcmp(stage, reload.stage) ||
            holder->getGameDataFile() != reload.file || tryGetSequence() != reload.sequence) {
            reload = {};
        } else {
            // First playable update is frame zero. Give placement eleven further updates.
            if (reload.frames == 0)
                reload.remaining = 300;
            if (reload.frames++ >= 11 && apply(player, body, reload.target)) {
                reload = {};
                return;
            }
        }
    }
    if (place == Place::Ground && !lethalFloor && !rs::isPlayerBinding(player))
        recordGround(player, body);
}

// After movement observation, while the last TAS frame still owns its checkpoints.
void finishReload(al::Scene* scene) {
    if (reload.phase != Reload::Requested)
        return;
    auto* holder = tryGetGameDataHolder();
    if (tryGetStageScene() != scene || !holder || holder->mIsStageChanging || holder->mIsStageEnding) {
        reload.phase = Reload::Failed;
        return;
    }
    if (auto* tas = STAS::instance(); tas && tas->isRunning()) {
        // A save may have started after the death check. A refused TAS
        // restart must not latch Failed for the rest of the scene.
        reload = {};
        if (tas->canRestartScene(true))
            tas->restartScene(true);
        return;
    }
    reload.phase = Reload::Loading;
    reload.remaining = 90;
    if (!CategoryReloadScene::tryReloadAtEntrance(static_cast<StageScene*>(scene)))
        reload.phase = Reload::Failed;
}
} // namespace FallRescue
