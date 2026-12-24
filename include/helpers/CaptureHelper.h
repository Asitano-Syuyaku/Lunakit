#pragma once

#include "sead/math/seadQuat.h"
#include "sead/math/seadVector.h"

namespace al {
class LiveActor;
}
class PlayerActorHakoniwa;

// The actor Mario has captured. It moves instead of Mario: puppeting Mario ends the capture.
namespace CaptureHelper {
// Null while nothing is captured.
al::LiveActor* getActor(const PlayerActorHakoniwa* player);

// Also for poses that keep a rotation, matrix or front vector instead of a quaternion.
sead::Quatf getQuat(const al::LiveActor* actor);

// False if nothing is captured. A zero quaternion keeps the rotation.
bool teleport(PlayerActorHakoniwa* player, const sead::Vector3f& pos, const sead::Quatf& quat);

// Noclip holds the capture at its own position, without collision, until releaseHold().
// Returns that position for the caller to change, or null while the game owns the capture (demos).
sead::Vector3f* hold(PlayerActorHakoniwa* player);
// Puts the capture at the held position. Call after changing it.
void applyHold();
void releaseHold();
// A new scene: the held actor no longer exists.
void forgetHold();
bool isHeld();
}  // namespace CaptureHelper
