#pragma once

#include "camera/ObserverDrawSite.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

// Does not install hooks or establish that observation is non-perturbing.
// Full-function hashes detect changes to the audited 1.0.0 sites.
namespace ObserverSceneTraceSite {
struct Site { std::size_t offset, size; std::uint64_t hash; };
constexpr Site sites[] = {
    {0x5118c4, 0x38, 0xb509057604737c23ULL},
    {0x50bafc, 0x7c, 0x53078a9531f9285eULL},
    {0x4c85f8, 0x24, 0xd522f60e182703a1ULL},
    {0x511abc, 0x30, 0xe1d86060ac9e47f2ULL},
    {0x511aec, 0x60, 0x401e99e89452efb2ULL},
    {0x50d330, 0xc0, 0xecf51321e0cd93b4ULL},
    {0x50af7c, 0x13c, 0xb12d2cf5389e2924ULL},
    {0x50e428, 0x188, 0x92fa2fb290e31aedULL},
    {0x4c8474, 0x184, 0xdeb411f857c40599ULL},
    {0x50d13c, 0x1f4, 0xfdc4a1d218d92b67ULL},
};
constexpr std::size_t siteCount = sizeof(sites) / sizeof(sites[0]);
struct Target { std::uintptr_t hook = 0, trampoline = 0; };
enum class Status { Ready, MissingData, UnsupportedBuild, TextTooSmall, CodeMismatch, BranchOutOfRange, DispatchMismatch };

// Check the relocated execute slots, not merely the bytes of a function that
// might be bypassed by virtual dispatch. dataStart is the module-relative VA.
inline bool checkNerveDispatch(const std::uint8_t* data, std::size_t dataSize,
                               std::size_t dataStart, std::uintptr_t moduleBase) {
    if (!data || moduleBase > UINTPTR_MAX - 0x511aec) return false;
    constexpr std::size_t slots[] = {0x1d97b18, 0x1d97b58};
    constexpr std::uintptr_t targets[] = {0x511abc, 0x511aec};
    for (std::size_t i = 0; i < 2; ++i) {
        if (slots[i] < dataStart) return false;
        const auto offset = slots[i] - dataStart;
        if (offset > dataSize || sizeof(std::uintptr_t) > dataSize - offset) return false;
        std::uintptr_t actual = 0;
        std::memcpy(&actual, data + offset, sizeof(actual));
        if (actual != moduleBase + targets[i]) return false;
    }
    return true;
}

namespace detail {
inline Status check(const std::uint8_t* buildId, std::size_t idSize, bool version100,
                    const std::uint8_t* text, std::size_t textSize,
                    const Target* targets, const Site* expected) {
    if (!buildId || !text || !targets || !expected)
        return Status::MissingData;
    constexpr std::uint8_t id[] = {0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,
                                   0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
    if (!version100 || idSize < sizeof(id) || std::memcmp(buildId, id, sizeof(id)))
        return Status::UnsupportedBuild;
    const auto base = reinterpret_cast<std::uintptr_t>(text);
    if (base > UINTPTR_MAX - textSize)
        return Status::TextTooSmall;
    for (std::size_t i = 0; i < siteCount; ++i) {
        const auto& site = expected[i];
        if (site.offset > textSize || site.size > textSize - site.offset || site.size < 8)
            return Status::TextTooSmall;
        if (ObserverDrawSite::hashBytes(text + site.offset, site.size) != site.hash)
            return Status::CodeMismatch;
        if (!targets[i].hook || !targets[i].trampoline || targets[i].trampoline > UINTPTR_MAX - 20 ||
            !ObserverDrawSite::branchLinkReachable(base + site.offset, targets[i].hook) ||
            !ObserverDrawSite::branchLinkReachable(targets[i].trampoline, base + site.offset) ||
            !ObserverDrawSite::branchLinkReachable(targets[i].trampoline + 20, base + site.offset + 8))
            return Status::BranchOutOfRange;
    }
    return Status::Ready;
}
} // namespace detail

inline Status check(const std::uint8_t* buildId, std::size_t idSize, bool version100,
                    const std::uint8_t* text, std::size_t textSize, const Target* targets) {
    return detail::check(buildId, idSize, version100, text, textSize, targets, sites);
}
} // namespace ObserverSceneTraceSite
