#pragma once

#include <cstddef>
#include <cstdint>

// Offline/runtime precondition checks only. These do not install a hook, prove
// the stack layout at runtime, establish object lifetime or isolate GPU state.
enum class ObserverDrawSiteStatus {
    Ready,
    MissingData,
    BuildMismatch,
    TextTooSmall,
    DrawCodeMismatch,
    NativeFunctionMismatch,
    BranchOutOfRange,
};

namespace ObserverDrawSite {
constexpr std::size_t drawOffset = 0x4ccaf8;
constexpr std::size_t drawSize = 0xa7c;
constexpr std::size_t callOffset = 0x4ccbdc;
constexpr std::size_t projectionCtorOffset = 0x9c0060;
constexpr std::size_t lookAtUpdateOffset = 0x75c238;
constexpr std::uint64_t drawHash = 0x9541537896b1d989ULL;

inline std::uint64_t hashBytes(const std::uint8_t* bytes, std::size_t size) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (std::size_t i = 0; i < size; ++i)
        hash = (hash ^ bytes[i]) * 1099511628211ULL;
    return hash;
}

inline bool bytesEqual(const std::uint8_t* a, const std::uint8_t* b, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i)
        if (a[i] != b[i])
            return false;
    return true;
}

// AArch64 BL has a signed 26-bit word displacement, in the range
// [-128 MiB, +128 MiB - 4]. Do not silently truncate an out-of-range target.
inline bool branchLinkReachable(std::uintptr_t from, std::uintptr_t to) {
    if ((from & 3) || (to & 3))
        return false;
    return to >= from ? to - from <= 0x7fffffc : from - to <= 0x8000000;
}

namespace detail {
// Injecting the expected digest here lets tests exercise the full guard with
// synthetic data; production always uses the fixed digest below.
inline ObserverDrawSiteStatus check(const std::uint8_t* buildId, std::size_t buildIdSize,
                                    const std::uint8_t* text, std::size_t textSize,
                                    std::uintptr_t branchTarget, std::uint64_t expectedDrawHash) {
    constexpr std::uint8_t expectedBuildId[] = {0x3c, 0xa1, 0x2d, 0xfa, 0xaf, 0x9c, 0x82, 0xda,
                                                 0x06, 0x4d, 0x16, 0x98, 0xdf, 0x79, 0xcd, 0xa1};
    constexpr std::uint8_t projectionPrefix[] = {0xec, 0x0f, 0x1b, 0xfc, 0xeb, 0xab, 0x00, 0x6d,
                                                  0xf5, 0x17, 0x00, 0xf9, 0xe9, 0xa3, 0x01, 0x6d};
    constexpr std::uint8_t lookAtPrefix[] = {0xed, 0x33, 0xbb, 0x6d, 0xeb, 0x2b, 0x01, 0x6d,
                                              0xe9, 0x23, 0x02, 0x6d, 0xf4, 0x4f, 0x03, 0xa9};
    if (!buildId || !text || !branchTarget)
        return ObserverDrawSiteStatus::MissingData;
    if (buildIdSize < sizeof(expectedBuildId) || !bytesEqual(buildId, expectedBuildId, sizeof(expectedBuildId)))
        return ObserverDrawSiteStatus::BuildMismatch;
    if (textSize < projectionCtorOffset + sizeof(projectionPrefix))
        return ObserverDrawSiteStatus::TextTooSmall;
    if (hashBytes(text + drawOffset, drawSize) != expectedDrawHash)
        return ObserverDrawSiteStatus::DrawCodeMismatch;
    if (!bytesEqual(text + projectionCtorOffset, projectionPrefix, sizeof(projectionPrefix)) ||
        !bytesEqual(text + lookAtUpdateOffset, lookAtPrefix, sizeof(lookAtPrefix)))
        return ObserverDrawSiteStatus::NativeFunctionMismatch;
    const auto start = reinterpret_cast<std::uintptr_t>(text);
    if (start > UINTPTR_MAX - callOffset || !branchLinkReachable(start + callOffset, branchTarget))
        return ObserverDrawSiteStatus::BranchOutOfRange;
    return ObserverDrawSiteStatus::Ready;
}
}  // namespace detail

inline ObserverDrawSiteStatus check(const std::uint8_t* buildId, std::size_t buildIdSize,
                                   const std::uint8_t* text, std::size_t textSize, std::uintptr_t branchTarget) {
    return detail::check(buildId, buildIdSize, text, textSize, branchTarget, drawHash);
}
}  // namespace ObserverDrawSite
