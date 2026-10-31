#pragma once

#include "al/Library/Camera/ICameraInput.h"

// An isolated input snapshot for an eventual observer camera. It is deliberately
// not installed into the game's camera or controller until that camera has an
// independent state. The caller supplies physical input; this object never
// reads or writes the TAS controller.
class ObserverCameraInput final : public al::ICameraInput {
public:
    struct Sample {
        sead::Vector2f rightStick = {0.0f, 0.0f};
        bool resetLeft = false;
        bool resetRight = false;
        bool zoomIn = false;
        bool zoomOut = false;
    };

    // Call when a new physical-controller sample arrives. Reset presses are
    // latched until the next camera step, even if released before that step.
    void setSample(const Sample& sample) {
        mResetPending |= (sample.resetLeft && !mSample.resetLeft) || (sample.resetRight && !mSample.resetRight);
        mSample = sample;
    }

    // Call exactly once before each observer-camera update. A queued press is
    // visible for this entire update but not repeated in later updates.
    void beginStep() {
        mResetThisStep = mResetPending;
        mResetPending = false;
    }

    // Call on disconnect, disable, or when the associated scene is destroyed.
    void clear() {
        mSample = {};
        mResetPending = false;
        mResetThisStep = false;
    }

    void calcInputStick(sead::Vector2f* inputStick) const override { *inputStick = mSample.rightStick; }
    bool isTriggerReset() const override { return mResetThisStep; }
    bool isHoldZoom() const override { return mSample.zoomIn || mSample.zoomOut; }
    bool isHoldSnapShotZoomIn() const override { return mSample.zoomIn; }
    bool isHoldSnapShotZoomOut() const override { return mSample.zoomOut; }
    void calcGyroPose(sead::Vector3f* dir1, sead::Vector3f* dir2, sead::Vector3f* dir3) const override {
        // Match ICameraInput's neutral default without adding imports for its
        // static axis constants. Physical gyro support is not implemented.
        if (dir1)
            *dir1 = {1.0f, 0.0f, 0.0f};
        if (dir2)
            *dir2 = {0.0f, 1.0f, 0.0f};
        if (dir3)
            *dir3 = {0.0f, 0.0f, 1.0f};
    }

private:
    Sample mSample{};
    bool mResetPending = false;
    bool mResetThisStep = false;
};
