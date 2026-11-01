#pragma once

#include "al/Library/Camera/CameraViewInfo.h"
#include "al/Library/Camera/SceneCameraInfo.h"

#include <cmath>

// Applies a pose to an already-created, private draw camera. It does not
// create a view, choose a draw hook, own the camera or isolate GPU feedback.
// Call on the draw thread with scene and camera alive and stable for the call.
struct ObserverDrawPose {
    sead::Vector3f position;
    sead::Vector3f target;
    sead::Vector3f up;
};

inline bool applyObserverDrawCopy(const al::SceneCameraInfo& scene, sead::LookAtCamera& drawCamera,
                                  const ObserverDrawPose& pose) {
    // The known 1.0.0 stage has two registered views. Invalid views must also
    // be checked because they are still owned by the game and can become valid.
    if (scene.mViewNumMax != 2 || !scene.mViewArray)
        return false;
    for (int i = 0; i < scene.mViewNumMax; ++i) {
        const auto* view = scene.mViewArray[i];
        if (!view || &view->lookAtCam == &drawCamera)
            return false;
    }

    const double px = pose.position.x, py = pose.position.y, pz = pose.position.z;
    const double tx = pose.target.x, ty = pose.target.y, tz = pose.target.z;
    const double ux = pose.up.x, uy = pose.up.y, uz = pose.up.z;
    if (!std::isfinite(px) || !std::isfinite(py) || !std::isfinite(pz) ||
        !std::isfinite(tx) || !std::isfinite(ty) || !std::isfinite(tz) ||
        !std::isfinite(ux) || !std::isfinite(uy) || !std::isfinite(uz))
        return false;
    // The native look-at routine uses float arithmetic for squared lengths,
    // cross products and translation. Exclude values that could overflow its
    // intermediate calculations even though the double checks below are finite.
    constexpr double maxComponent = 1e15;
    if (std::fabs(px) > maxComponent || std::fabs(py) > maxComponent || std::fabs(pz) > maxComponent ||
        std::fabs(tx) > maxComponent || std::fabs(ty) > maxComponent || std::fabs(tz) > maxComponent ||
        std::fabs(ux) > maxComponent || std::fabs(uy) > maxComponent || std::fabs(uz) > maxComponent)
        return false;

    // Reject degenerate look-at frames before calling the engine's matrix
    // calculation. Double intermediates avoid overflow for finite float input.
    const double fx = tx - px, fy = ty - py, fz = tz - pz;
    const double forwardSq = fx * fx + fy * fy + fz * fz;
    const double upSq = ux * ux + uy * uy + uz * uz;
    const double cx = fy * uz - fz * uy, cy = fz * ux - fx * uz, cz = fx * uy - fy * ux;
    const double crossSq = cx * cx + cy * cy + cz * cz;
    if (forwardSq < 1e-12 || upSq < 1e-12 || crossSq <= forwardSq * upSq * 1e-12)
        return false;

    drawCamera.mPos = pose.position;
    drawCamera.mAt = pose.target;
    drawCamera.mUp = pose.up;
    drawCamera.updateViewMatrix();
    return true;
}
