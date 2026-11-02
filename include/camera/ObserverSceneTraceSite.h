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
    {0x5119c4, 0x2c, 0x9d6a697ffc0c325fULL},
    {0x511a60, 0x5c, 0x5093d72dea1d8655ULL},
    {0x50d330, 0xc0, 0xecf51321e0cd93b4ULL},
};
constexpr std::size_t siteCount = sizeof(sites) / sizeof(sites[0]);
struct Target { std::uintptr_t hook = 0, trampoline = 0; };
enum class Status { Ready, MissingData, UnsupportedBuild, TextTooSmall, CodeMismatch, BranchOutOfRange };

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
