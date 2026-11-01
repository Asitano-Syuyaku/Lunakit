#include "camera/ObserverDrawSite.h"

#include <cassert>
#include <cstdint>
#include <vector>

int main() {
    using namespace ObserverDrawSite;
    constexpr std::uint8_t build[] = {0x3c, 0xa1, 0x2d, 0xfa, 0xaf, 0x9c, 0x82, 0xda,
                                       0x06, 0x4d, 0x16, 0x98, 0xdf, 0x79, 0xcd, 0xa1};
    constexpr std::uint8_t projection[] = {0xec, 0x0f, 0x1b, 0xfc, 0xeb, 0xab, 0x00, 0x6d,
                                            0xf5, 0x17, 0x00, 0xf9, 0xe9, 0xa3, 0x01, 0x6d};
    constexpr std::uint8_t lookAt[] = {0xed, 0x33, 0xbb, 0x6d, 0xeb, 0x2b, 0x01, 0x6d,
                                        0xe9, 0x23, 0x02, 0x6d, 0xf4, 0x4f, 0x03, 0xa9};
    std::vector<std::uint8_t> text(projectionCtorOffset + sizeof(projection));
    for (std::size_t i = 0; i < sizeof(projection); ++i) {
        text[projectionCtorOffset + i] = projection[i];
        text[lookAtUpdateOffset + i] = lookAt[i];
    }
    const auto hash = hashBytes(text.data() + drawOffset, drawSize);
    const auto target = reinterpret_cast<std::uintptr_t>(text.data()) + callOffset;
    auto checkFixture = [&](const std::uint8_t* id, std::size_t idSize, const std::uint8_t* code,
                            std::size_t codeSize, std::uintptr_t hook) {
        return detail::check(id, idSize, code, codeSize, hook, hash);
    };
    assert(checkFixture(build, sizeof(build), text.data(), text.size(), target) == ObserverDrawSiteStatus::Ready);
    assert(check(build, sizeof(build), text.data(), text.size(), target) == ObserverDrawSiteStatus::DrawCodeMismatch);
    assert(checkFixture(nullptr, sizeof(build), text.data(), text.size(), target) == ObserverDrawSiteStatus::MissingData);
    assert(checkFixture(build, 3, text.data(), text.size(), target) == ObserverDrawSiteStatus::BuildMismatch);
    assert(checkFixture(build, sizeof(build), text.data(), projectionCtorOffset, target) == ObserverDrawSiteStatus::TextTooSmall);
    text[drawOffset + 32] ^= 1;
    assert(checkFixture(build, sizeof(build), text.data(), text.size(), target) == ObserverDrawSiteStatus::DrawCodeMismatch);
    text[drawOffset + 32] ^= 1;
    text[lookAtUpdateOffset] ^= 1;
    assert(checkFixture(build, sizeof(build), text.data(), text.size(), target) == ObserverDrawSiteStatus::NativeFunctionMismatch);
    text[lookAtUpdateOffset] ^= 1;
    text[projectionCtorOffset] ^= 1;
    assert(checkFixture(build, sizeof(build), text.data(), text.size(), target) == ObserverDrawSiteStatus::NativeFunctionMismatch);
    text[projectionCtorOffset] ^= 1;
    assert(checkFixture(build, sizeof(build), text.data(), text.size(), target + 0x8000000) == ObserverDrawSiteStatus::BranchOutOfRange);
    assert(!branchLinkReachable(0x10000000, 0x10000002));
    assert(branchLinkReachable(0x10000000, 0x17fffffc));
    assert(!branchLinkReachable(0x10000000, 0x18000000));
    assert(branchLinkReachable(0x10000000, 0x08000000));
    assert(!branchLinkReachable(0x10000000, 0x07fffffc));
    constexpr std::uint8_t empty[] = {0};
    assert(hashBytes(empty, 0) == 14695981039346656037ULL);
}
