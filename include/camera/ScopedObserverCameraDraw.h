#pragma once

#include "al/Library/Projection/Projection.h"
#include "sead/gfx/seadCamera.h"

// A rendering-only primitive, not a second game camera. The owner must ensure
// the override is used only in a suitable draw phase and that both referenced
// game objects outlive the scope. It is intentionally not hooked up yet.
class ScopedObserverCameraDraw {
public:
    struct Pose {
        sead::Vector3f pos;
        sead::Vector3f at;
        sead::Vector3f up;
    };

    ScopedObserverCameraDraw(sead::LookAtCamera& camera, al::Projection& projection, const Pose& observer,
                             const al::Projection& observerProjection)
        : mCamera(camera), mProjection(projection), mOriginalPos(camera.mPos), mOriginalAt(camera.mAt),
          mOriginalUp(camera.mUp), mOriginalMatrix(camera.getMatrix()) {
        mOriginalProjection.copyFrom(projection);
        camera.mPos = observer.pos;
        camera.mAt = observer.at;
        camera.mUp = observer.up;
        camera.updateViewMatrix();
        if (&projection != &observerProjection)
            projection.copyFrom(observerProjection);
    }

    ~ScopedObserverCameraDraw() {
        mCamera.mPos = mOriginalPos;
        mCamera.mAt = mOriginalAt;
        mCamera.mUp = mOriginalUp;
        // Restore the exact original matrix, even if it did not correspond to
        // the stored vectors at the moment the draw began.
        mCamera.getMatrix() = mOriginalMatrix;
        mProjection.copyFrom(mOriginalProjection);
    }

    ScopedObserverCameraDraw(const ScopedObserverCameraDraw&) = delete;
    ScopedObserverCameraDraw& operator=(const ScopedObserverCameraDraw&) = delete;

private:
    sead::LookAtCamera& mCamera;
    al::Projection& mProjection;
    sead::Vector3f mOriginalPos;
    sead::Vector3f mOriginalAt;
    sead::Vector3f mOriginalUp;
    sead::Matrix34f mOriginalMatrix;
    al::Projection mOriginalProjection;
};
