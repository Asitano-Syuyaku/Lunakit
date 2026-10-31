#pragma once

#include "al/Library/Camera/ICameraInput.h"

// Optional routing context for camera-specific input consumers. Ownership and
// thread confinement belong to the future observer-camera update; the route
// and input must outlive every scope. This does not install a hook or change
// either the game controller or the TAS input.
class ObserverCameraInputRoute {
public:
    class Scope {
    public:
        Scope(ObserverCameraInputRoute& route, const al::ICameraInput& observerInput)
            : mRoute(route), mPrevious(route.mInput) {
            mRoute.mInput = &observerInput;
        }

        ~Scope() { mRoute.mInput = mPrevious; }

        Scope(const Scope&) = delete;
        Scope& operator=(const Scope&) = delete;

    private:
        ObserverCameraInputRoute& mRoute;
        const al::ICameraInput* mPrevious;
    };

    // False leaves the output untouched so a caller can use the native input.
    bool tryCalcMoveInput(sead::Vector2f* out) const {
        if (!mInput || !out)
            return false;
        mInput->calcInputStick(out);
        return true;
    }

    bool tryIsTriggerReset(bool* out) const {
        if (!mInput || !out)
            return false;
        *out = mInput->isTriggerReset();
        return true;
    }

    bool tryIsHoldZoom(bool* out) const {
        if (!mInput || !out)
            return false;
        *out = mInput->isHoldZoom();
        return true;
    }

    bool tryIsHoldSnapShotZoomIn(bool* out) const {
        if (!mInput || !out)
            return false;
        *out = mInput->isHoldSnapShotZoomIn();
        return true;
    }

    bool tryIsHoldSnapShotZoomOut(bool* out) const {
        if (!mInput || !out)
            return false;
        *out = mInput->isHoldSnapShotZoomOut();
        return true;
    }

private:
    const al::ICameraInput* mInput = nullptr;
};
