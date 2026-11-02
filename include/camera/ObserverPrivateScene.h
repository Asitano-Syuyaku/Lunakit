#pragma once

#include "camera/ObserverPrivateInput.h"

// Prepares already-constructed, scene-owned private objects for a later native
// camera creation experiment. It does not allocate, create, start or update a
// camera. Target and other scene services are copied as pointers. Collision is
// shared unless a separate director is supplied; native scratch may be shared
// even then, so this helper does not establish query safety.
//
// The caller must verify native object construction and object lifetimes,
// execute on the scene thread, and prevent concurrent use of these objects.
inline ObserverPrivateInputStatus prepareObserverPrivateScene(al::CameraDirector* primary,
                                                             al::CameraDirector* observer,
                                                             al::CameraPoserSceneInfo* privateScene,
                                                             al::CameraInputHolder* privateInput,
                                                             const al::ICameraInput* input,
                                                             ObserverSetViewInput setter,
                                                             al::CollisionDirector* privateCollision = nullptr) {
    if (!primary || !observer || !privateScene || !privateInput || !input || !setter ||
        !primary->mPoserSceneInfo || !primary->mInputHolder || !primary->mCameraResourceHolder)
        return ObserverPrivateInputStatus::MissingData;
    if (primary == observer || privateScene == primary->mPoserSceneInfo || privateInput == primary->mInputHolder ||
        primary->mPoserSceneInfo->inputHolder != primary->mInputHolder ||
        observer->mCountCameraPoseUpdaters != 0 || observer->mTicketHolder || observer->mPoserSceneInfo ||
        observer->mInputHolder || observer->mCameraResourceHolder)
        return ObserverPrivateInputStatus::SharedState;
    if (privateCollision && (!primary->mPoserSceneInfo->collisionDirector ||
                             primary->mPoserSceneInfo->collisionDirector == privateCollision))
        return ObserverPrivateInputStatus::SharedState;

    *privateScene = *primary->mPoserSceneInfo;
    privateScene->inputHolder = privateInput;
    if (privateCollision)
        privateScene->collisionDirector = privateCollision;
    observer->mPoserSceneInfo = privateScene;
    observer->mInputHolder = privateInput;
    observer->mCameraResourceHolder = primary->mCameraResourceHolder;
    const auto result = ObserverPrivateInput::install(primary, observer, privateScene, input, setter);
    if (result != ObserverPrivateInputStatus::Installed && result != ObserverPrivateInputStatus::SetterFailed) {
        observer->mPoserSceneInfo = nullptr;
        observer->mInputHolder = nullptr;
        observer->mCameraResourceHolder = nullptr;
    }
    // SetterFailed can leave one slot populated; keep all private objects and
    // the input alive until the caller has explicitly resolved that state.
    return result;
}
