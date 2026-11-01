#pragma once

#include "al/Library/Camera/CameraDirector.h"
#include "al/Library/Camera/CameraInputHolder.h"
#include "al/Library/Camera/CameraPoserSceneInfo.h"
#include "al/Library/Camera/ICameraInput.h"

#include <cstdint>
#include <cstring>

// The 1.0.0 native setter accepts ICameraInput*, although the available
// CameraInputHolder header declares its slots as SimpleCameraInput**. Route
// through that setter instead of casting the observer object to the derived
// type. The caller must verify the setter's build/signature and keep every
// object alive and private until all observer camera use has stopped.
using ObserverSetViewInput = void (*)(al::CameraDirector*, const al::ICameraInput*, s32);

enum class ObserverPrivateInputStatus {
    Installed,
    MissingData,
    SharedState,
    UnsupportedSlots,
    SlotsInUse,
    SetterFailed,
};

namespace ObserverPrivateInput {
inline std::uintptr_t slotBits(const al::CameraInputHolder& holder, int index) {
    // Read object representation only; never dereference a SimpleCameraInput*
    // that was installed through the game's ICameraInput setter.
    static_assert(sizeof(std::uintptr_t) == sizeof(holder.mInputs[index]));
    std::uintptr_t bits = 0;
    std::memcpy(&bits, &holder.mInputs[index], sizeof(bits));
    return bits;
}

inline bool arraysOverlap(const al::CameraInputHolder& a, const al::CameraInputHolder& b) {
    const auto first = reinterpret_cast<std::uintptr_t>(a.mInputs);
    const auto second = reinterpret_cast<std::uintptr_t>(b.mInputs);
    constexpr std::uintptr_t bytes = 2 * sizeof(*a.mInputs);
    if (first > UINTPTR_MAX - bytes || second > UINTPTR_MAX - bytes)
        return true;
    return first < second + bytes && second < first + bytes;
}

// Read-only recheck immediately before creating an observer poser. The
// caller must prevent the director, holder and input lifetime from changing
// between this check and the native create call.
inline bool isInstalled(const al::CameraDirector* primary, const al::CameraDirector* observer,
                        const al::ICameraInput* input) {
    if (!primary || !observer || primary == observer || !input || !primary->mPoserSceneInfo ||
        !observer->mPoserSceneInfo || primary->mPoserSceneInfo == observer->mPoserSceneInfo ||
        !primary->mInputHolder || !observer->mInputHolder || primary->mInputHolder == observer->mInputHolder ||
        primary->mPoserSceneInfo->inputHolder != primary->mInputHolder ||
        observer->mPoserSceneInfo->inputHolder != observer->mInputHolder)
        return false;
    const auto* original = primary->mInputHolder;
    const auto* isolated = observer->mInputHolder;
    if (original->mInputsSize != 2 || isolated->mInputsSize != 2 || !original->mInputs || !isolated->mInputs ||
        arraysOverlap(*original, *isolated) || isolated->mDefaultInput)
        return false;
    const auto bits = reinterpret_cast<std::uintptr_t>(input);
    return reinterpret_cast<std::uintptr_t>(original->mDefaultInput) != bits &&
           slotBits(*original, 0) != bits && slotBits(*original, 1) != bits &&
           slotBits(*isolated, 0) == bits && slotBits(*isolated, 1) == bits;
}

// Both holders must have two valid slots, and the observer's slots and default
// must be empty. This does not construct or start a camera. A SetterFailed
// result means a slot may have been changed: preserve its input object's
// lifetime and inspect the private holder before attempting cleanup.
inline ObserverPrivateInputStatus install(al::CameraDirector* primary, al::CameraDirector* observer,
                                          al::CameraPoserSceneInfo* privateScene, const al::ICameraInput* input,
                                          ObserverSetViewInput setter) {
    if (!primary || !observer || !privateScene || !input || !setter || !primary->mInputHolder ||
        !primary->mPoserSceneInfo || !observer->mInputHolder)
        return ObserverPrivateInputStatus::MissingData;
    auto* original = primary->mInputHolder;
    auto* isolated = observer->mInputHolder;
    if (primary == observer || original == isolated || privateScene == primary->mPoserSceneInfo ||
        observer->mPoserSceneInfo != privateScene || privateScene->inputHolder != isolated)
        return ObserverPrivateInputStatus::SharedState;
    if (original->mInputsSize != 2 || isolated->mInputsSize != 2 || !original->mInputs || !isolated->mInputs)
        return ObserverPrivateInputStatus::UnsupportedSlots;
    if (arraysOverlap(*original, *isolated))
        return ObserverPrivateInputStatus::SharedState;

    const auto inputBits = reinterpret_cast<std::uintptr_t>(input);
    if (reinterpret_cast<std::uintptr_t>(original->mDefaultInput) == inputBits ||
        slotBits(*original, 0) == inputBits || slotBits(*original, 1) == inputBits)
        return ObserverPrivateInputStatus::SharedState;
    if (isolated->mDefaultInput || slotBits(*isolated, 0) || slotBits(*isolated, 1))
        return ObserverPrivateInputStatus::SlotsInUse;

    setter(observer, input, 0);
    setter(observer, input, 1);
    return slotBits(*isolated, 0) == inputBits && slotBits(*isolated, 1) == inputBits
               ? ObserverPrivateInputStatus::Installed : ObserverPrivateInputStatus::SetterFailed;
}
}  // namespace ObserverPrivateInput
