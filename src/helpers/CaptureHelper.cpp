#include "helpers/CaptureHelper.h"

#include <cmath>
#include <cstring>
#include <typeinfo>

#include "al/Library/LiveActor/ActorFlagFunction.h"
#include "al/Library/LiveActor/ActorMovementFunction.h"
#include "al/Library/LiveActor/ActorPoseKeeper.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/LiveActor/LiveActor.h"
#include "al/Library/LiveActor/LiveActorFlag.h"

#include "game/Player/PlayerActorHakoniwa.h"
#include "game/Player/PlayerHackKeeper.h"

namespace rs {
bool isActiveDemo(const al::LiveActor*);
}

namespace {
struct {
    al::LiveActor* actor;
    sead::Vector3f pos;
    bool wasCollideOff;
} held{};

// Bowser turns by writing his pose's front vector and keeps his gravity (smo-practice-3 e919b21).
// The game's setFront writes through a null pointer for poses without one.
bool setBowserFront(al::LiveActor* actor, const sead::Quatf& quat) {
    auto* pose = actor->getPoseKeeper();
    if (std::strcmp(typeid(*actor).name(), "5Koopa") != 0 || !pose->getFrontPtr())
        return false;
    const float norm = quat.x * quat.x + quat.y * quat.y + quat.z * quat.z + quat.w * quat.w;
    const float s = 2 / norm;
    sead::Vector3f front{s * (quat.x * quat.z + quat.w * quat.y), s * (quat.y * quat.z - quat.w * quat.x),
                         1 - s * (quat.x * quat.x + quat.y * quat.y)};
    const sead::Vector3f& gravity = pose->getGravity();
    const float down = front.x * gravity.x + front.y * gravity.y + front.z * gravity.z;
    front = {front.x - down * gravity.x, front.y - down * gravity.y, front.z - down * gravity.z};
    const float length = std::sqrt(front.x * front.x + front.y * front.y + front.z * front.z);
    // Facing straight up or down has no heading: keep the current one. False for NaN too.
    if (length > 1e-3f)
        al::setFront(actor, {front.x / length, front.y / length, front.z / length});
    return true;
}
}  // namespace

al::LiveActor* CaptureHelper::getActor(const PlayerActorHakoniwa* player) {
    auto* hack = player->mHackKeeper ? player->mHackKeeper->mHackActor : nullptr;
    return hack && hack->getPoseKeeper() ? hack : nullptr;
}

sead::Quatf CaptureHelper::getQuat(const al::LiveActor* actor) {
    if (const auto* quat = actor->getPoseKeeper()->getQuatPtr())
        return *quat;
    sead::Quatf quat;
    al::calcQuat(&quat, actor);
    return quat;
}

bool CaptureHelper::teleport(PlayerActorHakoniwa* player, const sead::Vector3f& pos, const sead::Quatf& quat) {
    auto* hack = getActor(player);
    if (!hack)
        return false;
    // Turning collision on again also drops the collider's old contacts.
    const bool wasCollideOff = hack->getFlags()->isCollideOff;
    al::offCollide(hack);
    al::setTrans(hack, pos);
    al::setVelocityZero(hack);
    if (quat != sead::Quatf{0, 0, 0, 0} && !setBowserFront(hack, quat))
        al::updatePoseQuat(hack, quat);
    if (!wasCollideOff)
        al::onCollide(hack);
    if (held.actor == hack)
        held.pos = pos;
    return true;
}

sead::Vector3f* CaptureHelper::hold(PlayerActorHakoniwa* player) {
    auto* hack = getActor(player);
    // In a demo the game places the actor; the hold starts again from where it left it.
    if (!hack || hack->getFlags()->isDead || player->mHackKeeper->mIsHackDemoStarted || rs::isActiveDemo(player)) {
        releaseHold();
        return nullptr;
    }
    if (held.actor != hack) {
        releaseHold();
        held = {hack, al::getTrans(hack), hack->getFlags()->isCollideOff};
    }
    return &held.pos;
}

void CaptureHelper::applyHold() {
    if (!held.actor)
        return;
    al::offCollide(held.actor);
    al::setTrans(held.actor, held.pos);
    al::setVelocityZero(held.actor);
}

void CaptureHelper::releaseHold() {
    if (held.actor && !held.wasCollideOff)
        al::onCollide(held.actor);
    held.actor = nullptr;
}

void CaptureHelper::forgetHold() {
    held.actor = nullptr;
}

bool CaptureHelper::isHeld() {
    return held.actor;
}
