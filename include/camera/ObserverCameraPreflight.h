#pragma once

#include "al/Library/Camera/CameraDirector.h"
#include "al/Library/Camera/CameraInputHolder.h"
#include "al/Library/Camera/CameraPoseUpdater.h"
#include "al/Library/Camera/CameraPoser.h"
#include "al/Library/Camera/CameraPoserFlag.h"
#include "al/Library/Camera/CameraPoserSceneInfo.h"
#include "al/Library/Camera/CameraSwitchRequestInfo.h"
#include "al/Library/Camera/CameraSwitcher.h"
#include "al/Library/Camera/CameraTargetHolder.h"
#include "al/Library/Camera/CameraTicket.h"
#include "al/Library/Camera/CameraViewInfo.h"
#include "al/Library/Camera/SceneCameraInfo.h"

#include <cstring>

// Read-only checks for a possible 1.0.0 observer-camera experiment. Passing
// this check does not prove that creating or updating a camera is safe. The
// caller must check on the game thread and prevent the scene from changing
// between this check and any subsequent operation.
enum class ObserverCameraPreflight {
    Ready,
    UnsupportedBuild,
    DirectorUnavailable,
    ViewUnavailable,
    ViewInUse,
    SharedSwitcher,
    InputUnavailable,
    InputInUse,
    CameraUnavailable,
    UnsupportedCamera,
    CollisionUnavailable,
    InvalidPriority,
    MissingResources,
    TargetUnavailable,
    TargetMismatch,
    RequestQueueUnavailable,
    RequestQueueInUse,
};

inline ObserverCameraPreflight checkObserverCameraPreflight(const al::CameraDirector* director, bool isVersion100) {
    if (!isVersion100)
        return ObserverCameraPreflight::UnsupportedBuild;
    if (!director)
        return ObserverCameraPreflight::DirectorUnavailable;
    if (director->mCountCameraPoseUpdaters < 2 || !director->mPoseUpdaters || !director->mSceneCameraInfo ||
        director->mSceneCameraInfo->mViewNumMax < 2 || !director->mSceneCameraInfo->mViewArray)
        return ObserverCameraPreflight::ViewUnavailable;

    const auto* primary = director->mPoseUpdaters[0];
    const auto* observer = director->mPoseUpdaters[1];
    if (!primary || !observer || !primary->mSwitcher || !observer->mSwitcher || !primary->mViewInfo || !observer->mViewInfo ||
        primary->mViewInfo->index != 0 || observer->mViewInfo->index != 1 ||
        director->mSceneCameraInfo->mViewArray[0] != primary->mViewInfo ||
        director->mSceneCameraInfo->mViewArray[1] != observer->mViewInfo)
        return ObserverCameraPreflight::ViewUnavailable;
    if (!primary->mIsMainView || !primary->mViewInfo->isValid)
        return ObserverCameraPreflight::ViewUnavailable;
    if (observer->mTicket || observer->mIsMainView || observer->mViewInfo->isValid)
        return ObserverCameraPreflight::ViewInUse;

    const auto& primaryRequester = primary->mSwitcher->mRequester;
    const auto& observerRequester = observer->mSwitcher->mRequester;
    if (primary->mSwitcher == observer->mSwitcher ||
        (primaryRequester.mStart && (primaryRequester.mStart == observerRequester.mStart || primaryRequester.mStart == observerRequester.mEnd)) ||
        (primaryRequester.mEnd && (primaryRequester.mEnd == observerRequester.mStart || primaryRequester.mEnd == observerRequester.mEnd)) ||
        (observerRequester.mStart && observerRequester.mStart == observerRequester.mEnd))
        return ObserverCameraPreflight::SharedSwitcher;

    const auto* inputs = director->mInputHolder;
    if (!inputs || inputs->mInputsSize < 2 || !inputs->mInputs)
        return ObserverCameraPreflight::InputUnavailable;
    if (inputs->mInputs[1])
        return ObserverCameraPreflight::InputInUse;

    const auto* ticket = primary->mTicket;
    const auto* poser = ticket ? ticket->mPoser : nullptr;
    if (!ticket || !ticket->mTicketId || !poser || !poser->mPoserName)
        return ObserverCameraPreflight::CameraUnavailable;
    if (std::strcmp(poser->mPoserName, "制限付きフォロー") != 0)
        return ObserverCameraPreflight::UnsupportedCamera;
    if (!poser->mPoserFlag || poser->mPoserFlag->isInvalidCollider)
        return ObserverCameraPreflight::CollisionUnavailable;
    if (ticket->mPriority < 0 || ticket->mPriority >= 13)
        return ObserverCameraPreflight::InvalidPriority;
    if (!director->mPoserFactory || !director->mPoserSceneInfo || !director->mCameraResourceHolder || !director->mTargetHolder || !director->mTicketHolder ||
        poser->mSceneInfo != director->mPoserSceneInfo || poser->mViewInfo != primary->mViewInfo ||
        director->mPoserSceneInfo->inputHolder != inputs || director->mPoserSceneInfo->targetHolder != director->mTargetHolder)
        return ObserverCameraPreflight::MissingResources;

    const auto* targets = director->mTargetHolder;
    if (targets->mViewTargetSize < 2 || !targets->mViewTargetArray || !targets->mViewTargetInfo)
        return ObserverCameraPreflight::TargetUnavailable;
    const auto* fallbackTarget = targets->mTargetArray.isEmpty() ? nullptr : targets->mTargetArray.front();
    const auto* primaryTarget = targets->mViewTargetArray[0] ? targets->mViewTargetArray[0] : fallbackTarget;
    const auto* observerTarget = targets->mViewTargetArray[1] ? targets->mViewTargetArray[1] : fallbackTarget;
    if (!primaryTarget || !observerTarget)
        return ObserverCameraPreflight::TargetUnavailable;
    if (primaryTarget != observerTarget)
        return ObserverCameraPreflight::TargetMismatch;

    // In 1.0.0 each priority has a four-entry request buffer, and addRequest
    // writes without a bounds check. Reject any pending start or end requests.
    if (!primaryRequester.mStart || !primaryRequester.mEnd || !observerRequester.mStart || !observerRequester.mEnd)
        return ObserverCameraPreflight::RequestQueueUnavailable;
    for (int priority = 0; priority < 13; ++priority) {
        const auto& start = observerRequester.mStart[priority];
        const auto& end = observerRequester.mEnd[priority];
        if (!start.mRequests || !end.mRequests)
            return ObserverCameraPreflight::RequestQueueUnavailable;
        if (start.mNumRequests != 0 || end.mNumRequests != 0)
            return ObserverCameraPreflight::RequestQueueInUse;
        for (int other = 0; other < 13; ++other) {
            const auto* mainStart = primaryRequester.mStart[other].mRequests;
            const auto* mainEnd = primaryRequester.mEnd[other].mRequests;
            const auto* subStart = observerRequester.mStart[other].mRequests;
            const auto* subEnd = observerRequester.mEnd[other].mRequests;
            if (!mainStart || !mainEnd || !subStart || !subEnd)
                return ObserverCameraPreflight::RequestQueueUnavailable;
            if (start.mRequests == mainStart || start.mRequests == mainEnd || end.mRequests == mainStart || end.mRequests == mainEnd ||
                start.mRequests == subEnd || (priority != other && (start.mRequests == subStart || end.mRequests == subEnd)))
                return ObserverCameraPreflight::SharedSwitcher;
        }
    }
    return ObserverCameraPreflight::Ready;
}
