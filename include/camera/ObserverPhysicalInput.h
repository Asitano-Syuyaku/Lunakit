#pragma once

#include "camera/ObserverCameraInput.h"
#include "helpers/InputHelper.h"

// Sample only after InputHelper::updatePadState() on its owning thread. This
// adapter does not install hooks or modify the controller used by the TAS.
inline void sampleObserverPhysicalInput(ObserverCameraInput& observer) {
    if (!InputHelper::hasCurrentControllerState()) {
        observer.clear();
        return;
    }

    ObserverCameraInput::Sample sample;
    sample.rightStick = InputHelper::getRightStick();
    sample.resetLeft = InputHelper::isHoldL();
    sample.resetRight = InputHelper::isHoldR();
    sample.zoomIn = InputHelper::isHoldZL();
    sample.zoomOut = InputHelper::isHoldZR();
    observer.setSample(sample);
}
