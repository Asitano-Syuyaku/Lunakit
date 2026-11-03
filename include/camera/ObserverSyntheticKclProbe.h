#pragma once

#include "al/Library/Collision/KCollisionServer.h"
#include "camera/ObserverArrowScratch.h"
#include "camera/ObserverDrawSite.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

// Diagnostic using a locally owned one-triangle KCL and private scratch. No
// stage, actor, game CollisionDirector, or game-owned KCL is accessed here.
namespace ObserverSyntheticKclProbe {
using Query = const al::KCPrismData* (*)(const void*, const sead::Vector3f&, const sead::Vector3f&,
                                         ObserverArrowScratch::Ring*, std::uint32_t*, std::uint32_t);
enum class Status { Passed, NativeMismatch, GuardRejected, HitMismatch, MissMismatch, CleanupFailed, AllocationFailed };
enum class Step { Hit, OutsideMiss, ZeroDelta, Finished };
using Progress = void (*)(Step);

inline Query resolve(const std::uint8_t* id, bool version100, const std::uint8_t* text, std::size_t textSize,
                     const std::uint8_t* rodata, std::size_t rodataSize) {
    constexpr std::uint8_t expectedId[] = {0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
    struct Check { std::size_t offset, size; std::uint64_t hash; };
    constexpr Check checks[] = {{0x85357c,0x738,0x368beb5c7363e359ULL},
                                {0x853d20,0x1f8,0x915242d7fcbbf2baULL},
                                {0x923da8,0x010,0xfd6ece98e9cfd4f9ULL},
                                {0x91df0c,0x010,0xdf2678155eddf722ULL},
                                {0x91f49c,0x010,0xb922f1679fe038e5ULL}};
    struct Constant { std::size_t offset; std::uint32_t bits; };
    constexpr Constant constants[] = {{0xc8dc80,0x3a83126f}, {0xc8e8cc,0x4e6e6b28}, {0xc8dd64,0x3c23d70a}};
    if (!id || !version100 || !text || !rodata || std::memcmp(id, expectedId, sizeof(expectedId)) != 0 ||
        reinterpret_cast<std::uintptr_t>(text) > UINTPTR_MAX - 0xbf2000 ||
        reinterpret_cast<std::uintptr_t>(rodata) > UINTPTR_MAX - rodataSize ||
        reinterpret_cast<std::uintptr_t>(rodata) != reinterpret_cast<std::uintptr_t>(text) + 0xbf2000)
        return nullptr;
    for (const auto& c : checks)
        if (c.offset > textSize || c.size > textSize - c.offset ||
            ObserverDrawSite::hashBytes(text + c.offset, c.size) != c.hash)
            return nullptr;
    for (const auto& c : constants) {
        if (c.offset > rodataSize || sizeof(c.bits) > rodataSize - c.offset) return nullptr;
        std::uint32_t actual = 0;
        std::memcpy(&actual, rodata + c.offset, sizeof(actual));
        if (actual != c.bits) return nullptr;
    }
    return reinterpret_cast<Query>(const_cast<std::uint8_t*>(text + 0x85357c));
}

inline Status run(Query query, ObserverArrowScratch& scratch, const void* owner, Progress progress = nullptr) {
    if (!query) return Status::NativeMismatch;
    if (!owner) return Status::GuardRejected;
    static_assert(sizeof(sead::Vector3f) == 12 && sizeof(al::KCPrismData) == 20);
    static_assert(offsetof(al::KCPrismHeader, octreeOffset) == 12 &&
                  offsetof(al::KCPrismHeader, octreeOrigin) == 20 &&
                  offsetof(al::KCPrismHeader, widthMask) == 32 &&
                  offsetof(al::KCPrismHeader, widthShift) == 44);
    struct Tree { std::uint32_t root; std::uint16_t unused, index, end, pad; };
    static_assert(offsetof(Tree, index) == 6 && offsetof(Tree, end) == 8);
    struct Fixture {
        al::KCPrismHeader header;
        sead::Vector3f positions[1];
        sead::Vector3f normals[4];
        al::KCPrismData prism;
        Tree tree;
    } f{};
    f.header.positionsOffset = offsetof(Fixture, positions);
    f.header.normalsOffset = offsetof(Fixture, normals);
    f.header.trianglesOffset = offsetof(Fixture, prism);
    f.header.octreeOffset = offsetof(Fixture, tree);
    f.header.octreeOrigin = {-100.0f, -100.0f, -100.0f};
    f.header.widthMask = {0xffff0000u, 0xffff0000u, 0xffff0000u};
    f.header.widthShift = {16u, 0u, 0u};
    f.positions[0] = {0.0f, 0.0f, 0.0f};
    f.normals[0] = {0.0f, 1.0f, 0.0f};
    f.normals[1] = {-1.0f, 0.0f, 0.0f};
    f.normals[2] = {0.0f, 0.0f, -1.0f};
    f.normals[3] = {0.70710677f, 0.0f, 0.70710677f};
    f.prism.length = 0.70710677f;
    f.prism.edgeNormalIndex[0] = 1;
    f.prism.edgeNormalIndex[1] = 2;
    f.prism.edgeNormalIndex[2] = 3;
    f.tree = {0x80000004u, 0, 0, 0xffffu, 0};

    // Native checkArrow reads the model-array count/pointer at server+0/+8
    // and the outer model count from *(server+0x10)+0x0c. This fixture owns
    // every one of those pointers for the duration of the call.
    alignas(8) std::uint8_t server[0x50]{};
    std::uint32_t outer[4]{0,0,0,1};
    al::KCPrismHeader* model = &f.header;
    al::KCPrismHeader** models = &model;
    void* outerPtr = outer;
    const std::uint32_t one = 1;
    std::memcpy(server, &one, 4);
    std::memcpy(server + 4, &one, 4);
    std::memcpy(server + 8, &models, sizeof(models));
    std::memcpy(server + 0x10, &outerPtr, sizeof(outerPtr));

    const sead::Vector3f starts[]{{0.25f,1.0f,0.25f}, {2.0f,1.0f,2.0f}, {0.25f,1.0f,0.25f}};
    const sead::Vector3f deltas[]{{0.0f,-2.0f,0.0f}, {0.0f,-2.0f,0.0f}, {0.0f,0.0f,0.0f}};
    constexpr Step steps[]{Step::Hit, Step::OutsideMiss, Step::ZeroDelta};
    Status status = Status::Passed;
    {
        ObserverArrowScratch::Access access(scratch, owner);
        if (!access) return Status::GuardRejected;
        for (unsigned i = 0; i < 3; ++i) {
            ObserverArrowScratch::Access::Part part(access, owner, 0, 512);
            if (!part || !part.ring()) { status = Status::GuardRejected; break; }
            auto* ring = part.ring();
            ring->start = ring->count = 0;
            std::uint32_t count = 0xdeadbeefu;
            if (progress) progress(steps[i]);
            const auto* hit = query(server, starts[i], deltas[i], ring, &count, 1);
            if (i == 0) {
                float fraction = 0;
                std::memcpy(&fraction, &ring->entries[0].distanceBits, sizeof(fraction));
                if (hit != &f.prism || count != 1 || ring->count != 1 ||
                    ring->entries[0].header != reinterpret_cast<std::uintptr_t>(&f.header) ||
                    ring->entries[0].prism != reinterpret_cast<std::uintptr_t>(&f.prism) ||
                    !(fraction >= 0.49999f && fraction <= 0.50001f) ||
                    (ring->entries[0].locationBits & 0xffu) != 1u) { status = Status::HitMismatch; break; }
            } else if (hit || ring->count != 0 || (i == 1 && count != 0) ||
                       (i == 2 && count != 0xdeadbeefu)) { status = Status::MissMismatch; break; }
        }
    } // scrub borrowed fixture pointers before the fixture goes out of scope
    {
        ObserverArrowScratch::Access access(scratch, owner);
        ObserverArrowScratch::Access::Part part(access, owner, 0, 512);
        if (!part || !part.ring() || part.ring()->entries[0].header || part.ring()->entries[0].prism)
            return Status::CleanupFailed;
    }
    if (progress) progress(Step::Finished);
    return status;
}
} // namespace ObserverSyntheticKclProbe
