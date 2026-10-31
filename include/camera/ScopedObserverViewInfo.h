#pragma once

#include "al/Library/Camera/CameraPoseUpdater.h"
#include "al/Library/Camera/CameraViewInfo.h"
#include "al/Library/Camera/SceneCameraInfo.h"

// Temporarily routes one synchronous updater call through a private view-info
// object, while leaving the scene's registered (invalid) sub-view untouched.
// The caller must keep the scene, updater, original view and private view alive
// throughout the call. A poser may retain the private pointer after the scope;
// its owner must keep that private view alive until the poser is stopped.
// This is not connected to the game yet and is not proof of TAS isolation.
class ScopedObserverViewInfo {
public:
    ScopedObserverViewInfo(al::CameraPoseUpdater& updater, const al::SceneCameraInfo& scene,
                           al::CameraViewInfo& privateView)
        : mUpdater(updater), mScene(scene), mOriginal(updater.mViewInfo), mPrivate(privateView) {
        if (scene.mViewNumMax < 2 || !scene.mViewArray || !mOriginal || scene.mViewArray[1] != mOriginal ||
            mOriginal == &privateView || mOriginal->index != 1 || mOriginal->isValid || privateView.index != 1 ||
            &mOriginal->lookAtCam != &privateView.lookAtCam || &mOriginal->projection != &privateView.projection ||
            &mOriginal->flag != &privateView.flag || &mOriginal->orthoProjectionInfo != &privateView.orthoProjectionInfo)
            return;
        updater.mViewInfo = &privateView;
        mApplied = true;
    }

    ~ScopedObserverViewInfo() { restore(); }

    // False means the registration changed while the updater still refers to
    // privateView; its owner must keep privateView alive and resolve cleanup.
    bool restore() {
        if (!mApplied)
            return true;
        if (mUpdater.mViewInfo != &mPrivate) {
            mApplied = false;
            return true;
        }
        if (!mScene.mViewArray || mScene.mViewNumMax < 2 || mScene.mViewArray[1] != mOriginal)
            return false;
        mUpdater.mViewInfo = mOriginal;
        mApplied = false;
        return true;
    }

    bool isApplied() const { return mApplied; }
    ScopedObserverViewInfo(const ScopedObserverViewInfo&) = delete;
    ScopedObserverViewInfo& operator=(const ScopedObserverViewInfo&) = delete;

private:
    al::CameraPoseUpdater& mUpdater;
    const al::SceneCameraInfo& mScene;
    al::CameraViewInfo* mOriginal;
    al::CameraViewInfo& mPrivate;
    bool mApplied = false;
};
