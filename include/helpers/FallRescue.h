#pragma once

#include "sead/math/seadQuat.h"
#include "sead/math/seadVector.h"

class PlayerActorHakoniwa;
namespace al { class Scene; }

namespace FallRescue {
struct SavedPoses {
    sead::Vector3f entry, ground;
    sead::Quatf entryRot, groundRot;
};
SavedPoses savePoses(PlayerActorHakoniwa* player);
void restorePoses(PlayerActorHakoniwa* player, const SavedPoses& poses);
[[nodiscard]] bool install();
void sceneInit(al::Scene* scene);
bool begin(al::Scene* scene);
void end(al::Scene* scene);
void finishReload(al::Scene* scene);
bool deadFloor(const void* actor, bool noDamage);
}
