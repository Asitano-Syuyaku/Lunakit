#pragma once

#include "al/Library/Camera/CameraViewInfo.h"
#include "al/Library/Camera/SceneCameraInfo.h"
#include "al/Library/Projection/Projection.h"
#include "sead/gfx/seadCamera.h"

// A rendering-only primitive, not a second game camera. The owner must ensure
// the override is used only in a suitable draw phase and that the referenced
// objects outlive the scope. Backup storage must be independent of both the
// game and observer projections. Use only one Backup per storage object. The
// target and backup must not be any camera/projection registered in the scene.
// It is intentionally not hooked up yet.
class ScopedObserverCameraDraw {
public:
    struct Pose {
        sead::Vector3f pos;
        sead::Vector3f at;
        sead::Vector3f up;
    };

    class Backup {
    public:
        explicit Backup(al::Projection& storage) : mStorage(storage) {}
        Backup(const Backup&) = delete;
        Backup& operator=(const Backup&) = delete;

    private:
        friend class ScopedObserverCameraDraw;
        al::Projection& mStorage;
        bool mInUse = false;
    };

    ScopedObserverCameraDraw(const al::SceneCameraInfo& scene, sead::LookAtCamera& camera, al::Projection& projection, Backup& backup,
                             const Pose& observer, const al::Projection& observerProjection)
        : mCamera(camera), mProjection(projection), mOriginalPos(camera.mPos), mOriginalAt(camera.mAt),
          mOriginalUp(camera.mUp), mOriginalMatrix(camera.getMatrix()), mBackup(backup) {
        if (backup.mInUse || &backup.mStorage == &projection || &backup.mStorage == &observerProjection)
            return;
        // Until additional configurations are audited, only the known two-view
        // stage layout is accepted. Check invalid views as well: their objects
        // still belong to the scene and can become valid later.
        if (scene.mViewNumMax != 2 || !scene.mViewArray)
            return;
        for (int i = 0; i < scene.mViewNumMax; ++i) {
            const auto* view = scene.mViewArray[i];
            if (!view || &view->lookAtCam == &camera || &view->projection == &projection ||
                &view->projection == &backup.mStorage)
                return;
        }
        mBackup.mStorage.copyFrom(projection);
        mBackup.mInUse = true;
        mApplied = true;
        camera.mPos = observer.pos;
        camera.mAt = observer.at;
        camera.mUp = observer.up;
        camera.updateViewMatrix();
        if (&projection != &observerProjection)
            projection.copyFrom(observerProjection);
    }

    ~ScopedObserverCameraDraw() {
        if (!mApplied)
            return;
        mCamera.mPos = mOriginalPos;
        mCamera.mAt = mOriginalAt;
        mCamera.mUp = mOriginalUp;
        // Restore the exact original matrix, even if it did not correspond to
        // the stored vectors at the moment the draw began.
        mCamera.getMatrix() = mOriginalMatrix;
        mProjection.copyFrom(mBackup.mStorage);
        mBackup.mInUse = false;
    }

    ScopedObserverCameraDraw(const ScopedObserverCameraDraw&) = delete;
    ScopedObserverCameraDraw& operator=(const ScopedObserverCameraDraw&) = delete;
    bool isApplied() const { return mApplied; }

private:
    sead::LookAtCamera& mCamera;
    al::Projection& mProjection;
    sead::Vector3f mOriginalPos;
    sead::Vector3f mOriginalAt;
    sead::Vector3f mOriginalUp;
    sead::Matrix34f mOriginalMatrix;
    Backup& mBackup;
    bool mApplied = false;
};
