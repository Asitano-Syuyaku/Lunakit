#pragma once

#include "camera/ObserverPrivateCollisionNative.h"

#include <cstddef>
#include <cstdint>

// Builds an inactive, empty collision director using a separate, empty native
// executor. It registers no user with the game's executor, attaches no world
// geometry and performs no query. Caller owns the scene-heap storage, verifies
// native functions, supplies sufficient heap and prevents concurrent scene
// destruction. Successful construction is not proof of query isolation.
using ObserverPrivateCollisionAllocate = void* (*)(void*, std::size_t, std::size_t);
enum class ObserverPrivateCollisionStage { Allocate, ExecutorCtor, CollisionCtor, Finished };
using ObserverPrivateCollisionProgress = void (*)(ObserverPrivateCollisionStage);

enum class ObserverPrivateCollisionStatus {
    Created,
    MissingData,
    AllocationFailed,
    InvalidStorage,
    UnexpectedExecutor,
    UnexpectedCollision,
};

struct ObserverPrivateCollisionResult {
    ObserverPrivateCollisionStatus status = ObserverPrivateCollisionStatus::MissingData;
    al::ExecuteDirector* executor = nullptr;
    al::CollisionDirector* collision = nullptr;
};

inline ObserverPrivateCollisionResult createObserverPrivateCollision(
    const al::CollisionDirector* original, const ObserverPrivateCollisionNativeFunctions& native,
    ObserverPrivateCollisionAllocate allocate, void* allocatorContext,
    ObserverPrivateCollisionProgress progress = nullptr) {
    ObserverPrivateCollisionResult result;
    if (!original || !native.executeCtor || !native.collisionCtor || !allocate)
        return result;
    if (progress)
        progress(ObserverPrivateCollisionStage::Allocate);
    void* executorStorage = allocate(allocatorContext, sizeof(al::ExecuteDirector), alignof(al::ExecuteDirector));
    void* collisionStorage = allocate(allocatorContext, sizeof(al::CollisionDirector), alignof(al::CollisionDirector));
    if (!executorStorage || !collisionStorage) {
        result.status = ObserverPrivateCollisionStatus::AllocationFailed;
        return result;
    }
    const auto executorStart = reinterpret_cast<std::uintptr_t>(executorStorage);
    const auto collisionStart = reinterpret_cast<std::uintptr_t>(collisionStorage);
    const auto originalStart = reinterpret_cast<std::uintptr_t>(original);
    if (executorStart % alignof(al::ExecuteDirector) || collisionStart % alignof(al::CollisionDirector) ||
        executorStart > UINTPTR_MAX - sizeof(al::ExecuteDirector) ||
        collisionStart > UINTPTR_MAX - sizeof(al::CollisionDirector) ||
        originalStart > UINTPTR_MAX - sizeof(al::CollisionDirector) ||
        (executorStart < collisionStart + sizeof(al::CollisionDirector) &&
         collisionStart < executorStart + sizeof(al::ExecuteDirector)) ||
        (executorStart < originalStart + sizeof(al::CollisionDirector) &&
         originalStart < executorStart + sizeof(al::ExecuteDirector)) ||
        (collisionStart < originalStart + sizeof(al::CollisionDirector) &&
         originalStart < collisionStart + sizeof(al::CollisionDirector))) {
        result.status = ObserverPrivateCollisionStatus::InvalidStorage;
        return result;
    }

    result.executor = static_cast<al::ExecuteDirector*>(executorStorage);
    result.collision = static_cast<al::CollisionDirector*>(collisionStorage);
    if (progress)
        progress(ObserverPrivateCollisionStage::ExecutorCtor);
    native.executeCtor(result.executor, 0);
    if (result.executor->mRequestCount != 0 || result.executor->mUpdateTableCount != 0 ||
        result.executor->mUpdateTables || result.executor->mDrawTableCount != 0 ||
        result.executor->mDrawTables || result.executor->mRequestKeeper) {
        result.status = ObserverPrivateCollisionStatus::UnexpectedExecutor;
        return result;
    }
    if (progress)
        progress(ObserverPrivateCollisionStage::CollisionCtor);
    native.collisionCtor(result.collision, result.executor);
    const auto* collision = result.collision;
    if (!collision->mActivePartsKeeper || !collision->mRootOctree || !collision->mCollisionPartsKeeperPtrArray ||
        !collision->mStrikeArrowHitInfos || !collision->mStrikeSphereHitInfos || !collision->mStrikeDiskHitInfos ||
        !collision->mSphereHitArray || !collision->mDiskHitArray || collision->mCollisionPartsFilterBase ||
        collision->mTriangleFilterBase ||
        reinterpret_cast<std::uintptr_t>(collision->mActivePartsKeeper) != reinterpret_cast<std::uintptr_t>(collision->mRootOctree) ||
        collision->mRootOctree == original->mRootOctree ||
        collision->mCollisionPartsKeeperPtrArray == original->mCollisionPartsKeeperPtrArray ||
        collision->mStrikeArrowHitInfos == original->mStrikeArrowHitInfos ||
        collision->mStrikeSphereHitInfos == original->mStrikeSphereHitInfos ||
        collision->mStrikeDiskHitInfos == original->mStrikeDiskHitInfos ||
        collision->mSphereHitArray == original->mSphereHitArray || collision->mDiskHitArray == original->mDiskHitArray) {
        result.status = ObserverPrivateCollisionStatus::UnexpectedCollision;
        return result;
    }
    result.status = ObserverPrivateCollisionStatus::Created;
    if (progress)
        progress(ObserverPrivateCollisionStage::Finished);
    return result;
}
