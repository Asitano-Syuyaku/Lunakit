#pragma once

#include "al/Library/Collision/CollisionParts.h"
#include "al/Library/Collision/KCollisionServer.h"

#include <cstring>

// Mirrors only the audited SMO 1.0.0 CameraCollisionPartsFilter decision.
// Callers must validate the build, actual CollisionParts layout and the
// lifetime of both the parts and its special-purpose string. This helper is
// not connected to the game and does not make a collision search safe.
class ObserverCameraPartsFilter final : public al::CollisionPartsFilterBase {
public:
    // The in-tree vendor declaration uses a non-const pointer, while the
    // native 1.0.0 method is a const-reference function. Both pass the parts
    // address in the same AArch64 argument register; this method never writes.
    bool isInvalidParts(al::CollisionParts* parts) override {
        if (!parts)
            return true;
        const char* purpose = parts->mSpecialPurpose;
        return purpose && std::strcmp(purpose, "CameraMoveLimit") != 0;
    }
};
