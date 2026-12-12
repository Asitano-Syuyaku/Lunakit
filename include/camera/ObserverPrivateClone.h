#pragma once

#include "camera/ObserverCameraInput.h"
#include "camera/ObserverPrivateNative.h"
#include "camera/ObserverPrivateScene.h"

#include <cstddef>
#include <cstdint>
#include <new>

// Research-only construction of an unregistered, unstarted camera. Memory is
// owned by the caller's scene heap and must outlive every returned pointer.
// The caller checks the live scene, build, native function signatures, heap,
// concurrency and attempt count. Target services and native collision scratch
// remain shared; the optional separate collision director is not sufficient to
// make a camera update safe.
using ObserverPrivateAllocate = void* (*)(void*, std::size_t, std::size_t);

enum class ObserverPrivateCloneStage {
    Allocate,
    DirectorCtor,
    InputHolderCtor,
    InputSetup,
    GetterCheck,
    CameraCreate,
    Finished,
};
using ObserverPrivateCloneProgress = void (*)(ObserverPrivateCloneStage);

enum class ObserverPrivateCloneStatus {
    Created,
    MissingData,
    PreflightFailed,
    AllocationFailed,
    InvalidStorage,
    InputSetupFailed,
    GetterMismatch,
    CloneFailed,
};

struct ObserverPrivateCloneResult {
    ObserverPrivateCloneStatus status = ObserverPrivateCloneStatus::MissingData;
    ObserverPrivateInputStatus inputStatus = ObserverPrivateInputStatus::MissingData;
    ObserverCameraCloneStatus cloneStatus = ObserverCameraCloneStatus::PreflightFailed;
    al::CameraDirector* director = nullptr;
    al::CameraPoserSceneInfo* sceneInfo = nullptr;
    ObserverCameraInput* input = nullptr;
    al::CameraTicket* ticket = nullptr;
};

inline ObserverPrivateCloneResult createObserverPrivateClone(
    al::CameraDirector* primary, const ObserverPrivateNativeFunctions& native,
    ObserverPrivateAllocate allocate, void* allocatorContext, ObserverPrivateCloneProgress progress = nullptr,
    al::CollisionDirector* privateCollision = nullptr,
    ObserverClonePreflight check = checkObserverCameraPreflight,
    std::size_t directorSize = sizeof(al::CameraDirector)) {
    ObserverPrivateCloneResult result;
    if (directorSize < sizeof(al::CameraDirector) || !primary || !primary->mPoserSceneInfo || !native.directorCtor || !native.inputHolderCtor ||
        !native.getViewInput || !native.setViewInput || !native.createCamera || !allocate)
        return result;
    if (check(primary, true) != ObserverCameraPreflight::Ready) {
        result.status = ObserverPrivateCloneStatus::PreflightFailed;
        return result;
    }

    if (progress)
        progress(ObserverPrivateCloneStage::Allocate);
    struct Storage { void* ptr; std::size_t size; std::size_t alignment; };
    Storage memory[] = {
        {allocate(allocatorContext, directorSize, alignof(al::CameraDirector)), directorSize, alignof(al::CameraDirector)},
        {allocate(allocatorContext, sizeof(al::CameraInputHolder), alignof(al::CameraInputHolder)), sizeof(al::CameraInputHolder), alignof(al::CameraInputHolder)},
        {allocate(allocatorContext, sizeof(al::CameraPoserSceneInfo), alignof(al::CameraPoserSceneInfo)), sizeof(al::CameraPoserSceneInfo), alignof(al::CameraPoserSceneInfo)},
        {allocate(allocatorContext, sizeof(ObserverCameraInput), alignof(ObserverCameraInput)), sizeof(ObserverCameraInput), alignof(ObserverCameraInput)},
    };
    for (const auto& item : memory) {
        if (!item.ptr) {
            result.status = ObserverPrivateCloneStatus::AllocationFailed;
            return result;
        }
        const auto start = reinterpret_cast<std::uintptr_t>(item.ptr);
        if (start % item.alignment || start > UINTPTR_MAX - item.size) {
            result.status = ObserverPrivateCloneStatus::InvalidStorage;
            return result;
        }
    }
    for (std::size_t i = 0; i < 4; ++i) {
        const auto a = reinterpret_cast<std::uintptr_t>(memory[i].ptr);
        for (std::size_t j = i + 1; j < 4; ++j) {
            const auto b = reinterpret_cast<std::uintptr_t>(memory[j].ptr);
            if (a < b + memory[j].size && b < a + memory[i].size) {
                result.status = ObserverPrivateCloneStatus::InvalidStorage;
                return result;
            }
        }
    }

    // On this target these invoke the verified native AArch64 constructors.
    // No destructor runs here: the scene heap owns these research objects.
    result.director = static_cast<al::CameraDirector*>(memory[0].ptr);
    auto* holder = static_cast<al::CameraInputHolder*>(memory[1].ptr);
    if (progress)
        progress(ObserverPrivateCloneStage::DirectorCtor);
    native.directorCtor(result.director, 0);
    if (progress)
        progress(ObserverPrivateCloneStage::InputHolderCtor);
    native.inputHolderCtor(holder, 2);
    result.sceneInfo = ::new (memory[2].ptr) al::CameraPoserSceneInfo(*primary->mPoserSceneInfo);
    result.input = ::new (memory[3].ptr) ObserverCameraInput();
    if (progress)
        progress(ObserverPrivateCloneStage::InputSetup);
    result.inputStatus = prepareObserverPrivateScene(primary, result.director, result.sceneInfo, holder,
                                                     result.input, native.setViewInput, privateCollision);
    if (result.inputStatus != ObserverPrivateInputStatus::Installed) {
        result.status = ObserverPrivateCloneStatus::InputSetupFailed;
        return result;
    }

    ObserverCameraInput::Sample sample{};
    sample.rightStick = {0.25f, -0.5f};
    result.input->setSample(sample);
    if (progress)
        progress(ObserverPrivateCloneStage::GetterCheck);
    auto* first = native.getViewInput(result.director, 0);
    auto* second = native.getViewInput(result.director, 1);
    sead::Vector2f actual = {0.0f, 0.0f};
    if (second == result.input)
        second->calcInputStick(&actual);
    result.input->clear();
    if (first != result.input || second != result.input || actual.x != 0.25f || actual.y != -0.5f) {
        result.status = ObserverPrivateCloneStatus::GetterMismatch;
        return result;
    }

    if (progress)
        progress(ObserverPrivateCloneStage::CameraCreate);
    const auto clone = createObserverCameraClone(primary, true, native.createCamera, result.director, result.input, check);
    result.cloneStatus = clone.status;
    result.ticket = clone.ticket;
    result.status = clone.status == ObserverCameraCloneStatus::Created && clone.ticket
                        ? ObserverPrivateCloneStatus::Created : ObserverPrivateCloneStatus::CloneFailed;
    if (progress)
        progress(ObserverPrivateCloneStage::Finished);
    return result;
}
