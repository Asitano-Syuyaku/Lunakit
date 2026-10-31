#pragma once

#include "al/Library/Projection/Projection.h"
#include "sead/gfx/seadCamera.h"

// A rendering-only primitive, not a second game camera. The owner must ensure
// the override is used only in a suitable draw phase and that the referenced
// objects outlive the scope. Backup storage must be independent of both the
// game and observer projections. Use only one Backup per storage object.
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

    ScopedObserverCameraDraw(sead::LookAtCamera& camera, al::Projection& projection, Backup& backup,
                             const Pose& observer, const al::Projection& observerProjection)
        : mCamera(camera), mProjection(projection), mOriginalPos(camera.mPos), mOriginalAt(camera.mAt),
          mOriginalUp(camera.mUp), mOriginalMatrix(camera.getMatrix()), mBackup(backup) {
        if (backup.mInUse || &backup.mStorage == &projection || &backup.mStorage == &observerProjection)
            return;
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
