#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

// Read-only check for the audited SMO 1.0.0 FollowLimit layout. The caller
// must validate the build, native code, scene lifetime and region ownership.
// A heap range check alone cannot establish that an allocation is still live.
using ObserverReadableRegion = bool (*)(void*, const void*, std::size_t);

enum class ObserverPrivateColliderStatus {
    Matched,
    MissingData,
    AddressOverflow,
    PoserOutsideHeap,
    UnexpectedPoserType,
    ColliderOutsideHeap,
    DirectorMismatch,
};

inline ObserverPrivateColliderStatus checkObserverPrivateCollider(
    const void* poser, const void* expectedDirector, std::uintptr_t textBase,
    ObserverReadableRegion readable, void* context) {
    if (!poser || !expectedDirector || !textBase || !readable)
        return ObserverPrivateColliderStatus::MissingData;

    constexpr std::uintptr_t vtableOffset = 0x1c7cf80;
    constexpr std::size_t colliderOffset = 0x190;
    constexpr std::size_t directorOffset = 0x18;
    constexpr std::size_t poserBytes = colliderOffset + sizeof(void*);
    constexpr std::size_t colliderBytes = directorOffset + sizeof(void*);
    const auto poserAddress = reinterpret_cast<std::uintptr_t>(poser);
    if (textBase > UINTPTR_MAX - vtableOffset || poserAddress > UINTPTR_MAX - poserBytes)
        return ObserverPrivateColliderStatus::AddressOverflow;
    if (!readable(context, poser, poserBytes))
        return ObserverPrivateColliderStatus::PoserOutsideHeap;

    std::uintptr_t vptr = 0;
    std::memcpy(&vptr, poser, sizeof(vptr));
    if (vptr != textBase + vtableOffset)
        return ObserverPrivateColliderStatus::UnexpectedPoserType;
    const void* collider = nullptr;
    std::memcpy(&collider, reinterpret_cast<const std::uint8_t*>(poser) + colliderOffset, sizeof(collider));
    const auto colliderAddress = reinterpret_cast<std::uintptr_t>(collider);
    if (!collider || colliderAddress > UINTPTR_MAX - colliderBytes ||
        !readable(context, collider, colliderBytes))
        return ObserverPrivateColliderStatus::ColliderOutsideHeap;

    const void* director = nullptr;
    std::memcpy(&director, reinterpret_cast<const std::uint8_t*>(collider) + directorOffset, sizeof(director));
    return director == expectedDirector ? ObserverPrivateColliderStatus::Matched
                                        : ObserverPrivateColliderStatus::DirectorMismatch;
}
