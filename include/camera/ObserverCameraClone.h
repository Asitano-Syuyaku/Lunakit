#pragma once
#include <cstdint>

#include "al/Library/Camera/CameraPoserFactory.h"
#include "al/Library/Camera/CameraTicketId.h"
#include "camera/ObserverCameraPreflight.h"
#include "camera/ObserverPrivateInput.h"
#include "camera/ObserverNativeCameraNames.h"

// Only the audited members from mPoserName through mAngleSwingInfo move.
// Keep the actual object pointer for virtual calls and native functions.
namespace ObserverPoser {
inline unsigned shift = 0;
template<class T> inline T& field(T& member) {
    return *reinterpret_cast<T*>(reinterpret_cast<std::uintptr_t>(&member) + shift);
}
}

// This prepares an unregistered, unstarted native camera only. The caller must
// select and verify the game's matching function, use a scene-owned heap with
// sufficient space, run on the game thread, and limit attempts per scene. No
// object returned here may outlive the scene. Creation is not side-effect free.
using ObserverNativeCameraCreate = al::CameraTicket* (*)(al::CameraDirector*, al::CameraPoser*,
                                                         const al::PlacementId*, const char*, s32,
                                                         const sead::Matrix34f&, bool);
using ObserverClonePreflight = ObserverCameraPreflight (*)(const al::CameraDirector*, bool);

enum class ObserverCameraCloneStatus {
    Created,
    PreflightFailed,
    MissingCreateFunction,
    FactoryUnavailable,
    FactoryEntryUnavailable,
    DuplicateFactoryEntry,
    PoserCreationFailed,
    CameraCreationFailed,
    UnexpectedCameraState,
    PrivateContextUnavailable,
};

struct ObserverCameraCloneResult {
    ObserverCameraCloneStatus status;
    ObserverCameraPreflight preflight;
    al::CameraTicket* ticket;
};

inline ObserverCameraCloneResult createObserverCameraClone(al::CameraDirector* director, bool isVersion100,
                                                           ObserverNativeCameraCreate create,
                                                           al::CameraDirector* privateDirector = nullptr,
                                                           const al::ICameraInput* privateInput = nullptr,
                                                           ObserverClonePreflight check = checkObserverCameraPreflight) {
    const auto preflight = check(director, isVersion100);
    if (preflight != ObserverCameraPreflight::Ready)
        return {ObserverCameraCloneStatus::PreflightFailed, preflight, nullptr};
    if (!create)
        return {ObserverCameraCloneStatus::MissingCreateFunction, preflight, nullptr};

    auto* creationDirector = director;
    if (privateDirector || privateInput) {
        if (!privateDirector || !privateInput || privateDirector->mCountCameraPoseUpdaters != 0 ||
            privateDirector->mTicketHolder || privateDirector->mCameraResourceHolder != director->mCameraResourceHolder ||
            !ObserverPrivateInput::isInstalled(director, privateDirector, privateInput))
            return {ObserverCameraCloneStatus::PrivateContextUnavailable, preflight, nullptr};
        creationDirector = privateDirector;
    }

    auto* factory = director->mPoserFactory;
    if (!factory->mFactoryEntries || factory->mNumFactoryEntries <= 0 || factory->mNumFactoryEntries > 512)
        return {ObserverCameraCloneStatus::FactoryUnavailable, preflight, nullptr};

    const auto* originalTicket = director->mPoseUpdaters[0]->mTicket;
    const auto* originalPoser = originalTicket->mPoser;
    if (!isObserverNativeCameraSupported(ObserverPoser::field(originalPoser->mPoserName)))
        return {ObserverCameraCloneStatus::FactoryEntryUnavailable, preflight, nullptr};
    al::CameraPoserCreatorFunction creator = nullptr;
    bool found = false;
    for (s32 i = 0; i < factory->mNumFactoryEntries; ++i) {
        const auto& entry = factory->mFactoryEntries[i];
        if (!entry.name || std::strcmp(entry.name, ObserverPoser::field(originalPoser->mPoserName)) != 0)
            continue;
        if (found)
            return {ObserverCameraCloneStatus::DuplicateFactoryEntry, preflight, nullptr};
        found = true;
        creator = entry.creationFunction;
    }
    if (!creator)
        return {ObserverCameraCloneStatus::FactoryEntryUnavailable, preflight, nullptr};

    auto* poser = creator(ObserverPoser::field(originalPoser->mPoserName));
    if (!poser || poser == originalPoser)
        return {ObserverCameraCloneStatus::PoserCreationFailed, preflight, nullptr};

    const auto* id = originalTicket->mTicketId;
    auto* ticket = create(creationDirector, poser, id->getPlacementId(), id->getSuffix(), originalTicket->mPriority,
                          ObserverPoser::field(originalPoser->mViewMtx), false);
    if (!ticket)
        return {ObserverCameraCloneStatus::CameraCreationFailed, preflight, nullptr};

    // A valid unregistered clone has separate mutable flags and has not been
    // attached to a view. Shared scene services are expected and still need
    // isolation before the poser is ever updated.
    if (ticket == originalTicket || ticket->mPoser != poser || ticket->mPriority != originalTicket->mPriority ||
        ticket->mIsActiveCamera || ObserverPoser::field(poser->mViewInfo) || !ObserverPoser::field(poser->mPoserFlag) || ObserverPoser::field(poser->mPoserFlag) == ObserverPoser::field(originalPoser->mPoserFlag) ||
        ObserverPoser::field(poser->mSceneInfo) != creationDirector->mPoserSceneInfo)
        return {ObserverCameraCloneStatus::UnexpectedCameraState, preflight, nullptr};
    return {ObserverCameraCloneStatus::Created, preflight, ticket};
}
