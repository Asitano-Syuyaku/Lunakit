#pragma once

#include "al/Library/Collision/CollisionDirector.h"
#include "al/Library/Execute/ExecuteDirector.h"
#include "camera/ObserverDrawSite.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

// Exact-build resolver for a future inactive collision-director experiment.
// No function is called here. Hashes catch code changes, not malicious input or
// the side effects of unexamined callees. Never run collision queries merely
// because these checks pass: the native KCollision scratch is still shared.
using ObserverNativeExecuteDirectorCtor = void (*)(al::ExecuteDirector*, s32);
using ObserverNativeCollisionDirectorCtor = void (*)(al::CollisionDirector*, al::ExecuteDirector*);

struct ObserverPrivateCollisionNativeFunctions {
    ObserverNativeExecuteDirectorCtor executeCtor = nullptr;
    ObserverNativeCollisionDirectorCtor collisionCtor = nullptr;
};

enum class ObserverPrivateCollisionNativeStatus {
    Ready,
    MissingData,
    UnsupportedBuild,
    TextTooSmall,
    CodeMismatch,
};

namespace ObserverPrivateCollisionNative {
struct CodeCheck { std::size_t offset; std::size_t size; std::uint64_t hash; };
constexpr CodeCheck checks[] = {
    {0x846950, 0x790, 0xa3c38c53196a370dULL},  // CollisionDirector constructor
    {0x891158, 0x024, 0x4b93666cbb03dd7dULL},  // ExecuteDirector constructor
    {0x893a04, 0x010, 0x67634d62e6c1989fULL},  // executor registration wrapper
    {0x891698, 0x094, 0x4f9c2a2aa5c136e3ULL},  // registration on empty executor
};

namespace detail {
inline ObserverPrivateCollisionNativeStatus resolve(const std::uint8_t* buildId, std::size_t buildIdSize,
    bool version100, const std::uint8_t* text, std::size_t textSize,
    const CodeCheck* expected, std::size_t expectedCount, ObserverPrivateCollisionNativeFunctions& out) {
    out = {};
    if (!buildId || !text || !expected || expectedCount != 4)
        return ObserverPrivateCollisionNativeStatus::MissingData;
    constexpr std::uint8_t id[] = {0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
    if (!version100 || buildIdSize < sizeof(id) || std::memcmp(buildId,id,sizeof(id)) != 0)
        return ObserverPrivateCollisionNativeStatus::UnsupportedBuild;
    if (reinterpret_cast<std::uintptr_t>(text) > UINTPTR_MAX - textSize)
        return ObserverPrivateCollisionNativeStatus::TextTooSmall;
    for (std::size_t i = 0; i < expectedCount; ++i) {
        const auto& item = expected[i];
        if (item.offset > textSize || item.size > textSize - item.offset)
            return ObserverPrivateCollisionNativeStatus::TextTooSmall;
        if (ObserverDrawSite::hashBytes(text + item.offset,item.size) != item.hash)
            return ObserverPrivateCollisionNativeStatus::CodeMismatch;
    }
    if (textSize < 0x891158 + 0x24 || textSize < 0x846950 + 0x790)
        return ObserverPrivateCollisionNativeStatus::TextTooSmall;
    out.executeCtor = reinterpret_cast<ObserverNativeExecuteDirectorCtor>(const_cast<std::uint8_t*>(text + 0x891158));
    out.collisionCtor = reinterpret_cast<ObserverNativeCollisionDirectorCtor>(const_cast<std::uint8_t*>(text + 0x846950));
    return ObserverPrivateCollisionNativeStatus::Ready;
}
}  // namespace detail

inline ObserverPrivateCollisionNativeStatus resolve(const std::uint8_t* buildId, std::size_t buildIdSize,
    bool version100, const std::uint8_t* text, std::size_t textSize, ObserverPrivateCollisionNativeFunctions& out) {
    return detail::resolve(buildId,buildIdSize,version100,text,textSize,checks,sizeof(checks)/sizeof(checks[0]),out);
}
}  // namespace ObserverPrivateCollisionNative
