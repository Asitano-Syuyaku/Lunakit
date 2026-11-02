#pragma once

#include "camera/ObserverDrawSite.h"
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace ObserverPhaseTraceSite {
struct Site { std::size_t offset, size; std::uint64_t hash; };
constexpr Site sites[] = {
    // execute is a tail branch to update; the extra word fingerprints its target.
    {0x831990, 8, 0x6348a66cf3573563ULL},
    {0x847574, 0x18, 0x9c655480927f6869ULL},
};
struct Target { std::uintptr_t hook, trampoline; };
enum class Status { Ready, MissingData, UnsupportedBuild, TextTooSmall, CodeMismatch, BranchOutOfRange, DispatchMismatch };

inline Status check(const std::uint8_t* id, std::size_t idSize, bool version100,
                    const std::uint8_t* text, std::size_t textSize,
                    const std::uint8_t* data, std::size_t dataSize, std::size_t dataStart,
                    const Target* targets, const Site* expected = sites) {
    if (!id || !text || !data || !targets || !expected) return Status::MissingData;
    constexpr std::uint8_t expectedId[] = {0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,
                                           0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
    if (!version100 || idSize < sizeof(expectedId) || std::memcmp(id, expectedId, sizeof(expectedId)))
        return Status::UnsupportedBuild;
    const auto base = reinterpret_cast<std::uintptr_t>(text);
    if (base > UINTPTR_MAX - textSize) return Status::TextTooSmall;
    constexpr std::size_t slots[] = {0x1dd8218, 0x1dd9448};
    for (std::size_t i = 0; i < 2; ++i) {
        const auto& site = expected[i];
        if (site.offset > textSize || site.size < 8 || site.size > textSize - site.offset)
            return Status::TextTooSmall;
        if (ObserverDrawSite::hashBytes(text + site.offset, site.size) != site.hash)
            return Status::CodeMismatch;
        if (!targets[i].hook || !targets[i].trampoline || targets[i].trampoline > UINTPTR_MAX - 20 ||
            !ObserverDrawSite::branchLinkReachable(base + site.offset, targets[i].hook) ||
            !ObserverDrawSite::branchLinkReachable(targets[i].trampoline, base + site.offset + 4) ||
            !ObserverDrawSite::branchLinkReachable(targets[i].trampoline + 20, base + site.offset + 4))
            return Status::BranchOutOfRange;
        if (slots[i] < dataStart) return Status::DispatchMismatch;
        const auto pos = slots[i] - dataStart;
        if (pos > dataSize || sizeof(std::uintptr_t) > dataSize - pos) return Status::DispatchMismatch;
        std::uintptr_t actual = 0;
        std::memcpy(&actual, data + pos, sizeof(actual));
        if (actual != base + site.offset) return Status::DispatchMismatch;
    }
    return Status::Ready;
}
}
