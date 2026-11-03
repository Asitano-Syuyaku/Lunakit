#pragma once

#include "al/Library/Collision/CollisionDirector.h"
#include "camera/ObserverArrowScratch.h"
#include "camera/ObserverDrawSite.h"

#include <cstdint>
#include <cstring>

// Test only a freshly constructed private director with an empty native
// PtrArray keeper. This never attaches world geometry. The caller must ensure
// the two directors and their heap allocations remain live and inaccessible
// to other threads for the entire call; scene generation checks are not locks.
namespace ObserverEmptyArrowProbe {
using Array = sead::PtrArray<al::CollisionParts>;
using Select = void (*)(al::CollisionDirector*, Array*);
using Restore = void (*)(al::CollisionDirector*);
using Query = std::int32_t (*)(al::CollisionDirector*, const sead::Vector3f&, const sead::Vector3f&);
using Readable = bool (*)(void*, const void*, std::size_t);
static_assert(sizeof(Array) == 0x10, "native PtrArray layout must be 16 bytes");
struct Functions { Select select = nullptr; Restore restore = nullptr; Query query = nullptr; };
enum class Step { Select, QueryFirst, QuerySecond, Restore, Finished };
using Progress = void (*)(Step);
enum class Status { Passed, MissingData, InvalidPrivateState, UnexpectedKeeper, GuardRejected,
                    SelectionFailed, QueryFailed, RestoreFailed, NativeMismatch, AllocationFailed };

inline bool resolve(const std::uint8_t* id, bool version100, const std::uint8_t* text, std::size_t size,
                    Functions& out) {
    out = {};
    constexpr std::uint8_t expectedId[] = {0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
    struct Check { std::size_t offset, size; std::uint64_t hash; };
    constexpr Check checks[] = {
        {0x847218, 0x1ac, 0x61677321694b76e9ULL},
        {0x8475c8, 0x014, 0x6c7f0ae1a61aa8e7ULL},
        {0x8475dc, 0x00c, 0x0193f8feb145e1a1ULL},
        {0x84b798, 0x0a4, 0x56abaa9bad8521abULL},
    };
    if (!id || !version100 || !text || std::memcmp(id, expectedId, sizeof(expectedId)) != 0 ||
        reinterpret_cast<std::uintptr_t>(text) > UINTPTR_MAX - 0x1ddc650)
        return false;
    for (const auto& item : checks)
        if (item.offset > size || item.size > size - item.offset ||
            ObserverDrawSite::hashBytes(text + item.offset, item.size) != item.hash)
            return false;
    out = {reinterpret_cast<Select>(const_cast<std::uint8_t*>(text + 0x8475c8)),
           reinterpret_cast<Restore>(const_cast<std::uint8_t*>(text + 0x8475dc)),
           reinterpret_cast<Query>(const_cast<std::uint8_t*>(text + 0x847218))};
    return true;
}

// expectedVptr/expectedMethod come from the verified target module. Their
// storage must remain readable; only the keeper object uses the heap callback.
inline Status run(al::CollisionDirector* original, al::CollisionDirector* isolated,
                  const Functions& native, ObserverArrowScratch& scratch,
                  std::uintptr_t expectedVptr, std::uintptr_t expectedMethod,
                  Readable readable, void* context, Progress progress = nullptr) {
    if (!original || !isolated || !native.select || !native.restore || !native.query ||
        !expectedVptr || expectedVptr > UINTPTR_MAX - 0x40 || !expectedMethod || !readable)
        return Status::MissingData;
    if (original == isolated || !original->mRootOctree || !original->mStrikeArrowHitInfos ||
        !original->mCollisionPartsKeeperPtrArray || !isolated->mRootOctree ||
        isolated->mRootOctree == original->mRootOctree || !isolated->mCollisionPartsKeeperPtrArray ||
        !isolated->mStrikeArrowHitInfos || isolated->mStrikeArrowHitInfos == original->mStrikeArrowHitInfos ||
        isolated->mCollisionPartsKeeperPtrArray == original->mCollisionPartsKeeperPtrArray ||
        reinterpret_cast<void*>(isolated->mActivePartsKeeper) != reinterpret_cast<void*>(isolated->mRootOctree) ||
        isolated->mCollisionPartsFilterBase || isolated->mTriangleFilterBase ||
        !readable(context, isolated->mStrikeArrowHitInfos, 0x20) ||
        !readable(context, isolated->mCollisionPartsKeeperPtrArray, 0x10))
        return Status::InvalidPrivateState;
    auto* holder = isolated->mStrikeArrowHitInfos;
    if (holder->size() != 0 || holder->capacity() != 512)
        return Status::InvalidPrivateState;
    auto* keeper = reinterpret_cast<unsigned char*>(isolated->mCollisionPartsKeeperPtrArray);
    std::uintptr_t actualVptr = 0, actualMethod = 0;
    void* previousArray = nullptr;
    std::memcpy(&actualVptr, keeper, sizeof(actualVptr));
    std::memcpy(&previousArray, keeper + 8, sizeof(previousArray));
    if (actualVptr != expectedVptr || previousArray)
        return Status::UnexpectedKeeper;
    std::memcpy(&actualMethod, reinterpret_cast<const void*>(expectedVptr + 0x38), sizeof(actualMethod));
    if (actualMethod != expectedMethod)
        return Status::UnexpectedKeeper;

    bool selectedOk = false, resultOk = false, restored = false, scrubbed = false;
    {
        ObserverArrowScratch::Access access(scratch, holder);
        if (!access) return Status::GuardRejected;
        Array empty;
        if (progress) progress(Step::Select);
        native.select(isolated, &empty);
        void* selected = nullptr;
        std::memcpy(&selected, keeper + 8, sizeof(selected));
        selectedOk = reinterpret_cast<void*>(isolated->mActivePartsKeeper) == keeper && selected == &empty;
        if (selectedOk) {
            const sead::Vector3f origins[]{{0.0f, 0.0f, 0.0f}, {10.0f, 20.0f, 30.0f}};
            const sead::Vector3f directions[]{{0.0f, 1.0f, 0.0f}, {-4.0f, 0.0f, 8.0f}};
            resultOk = true;
            for (unsigned i = 0; i < 2; ++i) {
                const auto count = holder->size(), capacity = holder->capacity();
                ObserverArrowScratch::Access::Part part(access, holder,
                    static_cast<std::uint32_t>(count), static_cast<std::uint32_t>(capacity));
                if (!part || !part.ring()) { resultOk = false; break; }
                part.ring()->entries[0].header = 0x1234;
                if (progress) progress(i == 0 ? Step::QueryFirst : Step::QuerySecond);
                const auto hits = native.query(isolated, origins[i], directions[i]);
                if (hits != 0 || holder->size() != 0 || empty.size() != 0 ||
                    part.ring()->entries[0].header != 0x1234) { resultOk = false; break; }
            }
        }
        if (progress) progress(Step::Restore);
        native.restore(isolated);
        std::memcpy(keeper + 8, &previousArray, sizeof(previousArray));
        std::memcpy(&selected, keeper + 8, sizeof(selected));
        restored = reinterpret_cast<void*>(isolated->mActivePartsKeeper) == reinterpret_cast<void*>(isolated->mRootOctree) &&
                   selected == previousArray && !isolated->mCollisionPartsFilterBase && !isolated->mTriangleFilterBase;
    }
    {
        ObserverArrowScratch::Access access(scratch, holder);
        ObserverArrowScratch::Access::Part part(access, holder, 0, 512);
        scrubbed = part && part.ring() && part.ring()->entries[0].header == 0;
    }
    if (progress) progress(Step::Finished);
    if (!restored) return Status::RestoreFailed;
    if (!selectedOk) return Status::SelectionFailed;
    if (!resultOk || !scrubbed) return Status::QueryFailed;
    return Status::Passed;
}
} // namespace ObserverEmptyArrowProbe
