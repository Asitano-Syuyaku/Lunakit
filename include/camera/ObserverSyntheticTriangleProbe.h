#pragma once

#include "al/Library/Collision/KCollisionServer.h"
#include "camera/ObserverDrawSite.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

// Diagnostic: exercise the audited 1.0.0 native triangle/arrow predicate on
// caller-owned synthetic data. No Stage geometry, camera or shared ring is used.
namespace ObserverSyntheticTriangleProbe {
using Query = bool (*)(const void*, const al::KCPrismData*, const al::KCPrismHeader*,
                       const sead::Vector3f&, const sead::Vector3f&, float*, std::uint8_t*);
enum class Status { Passed, NativeMismatch, UnexpectedHit, UnexpectedMiss, GeometryChanged };
enum class Step { InteriorHit, AngledHit, OutsideMiss, WrongDirectionMiss, BackFaceMiss, Finished };
using Progress = void (*)(Step);

inline Query resolve(const std::uint8_t* id, bool version100, const std::uint8_t* text, std::size_t textSize,
                     const std::uint8_t* rodata, std::size_t rodataSize) {
    constexpr std::uint8_t expectedId[] = {0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
    constexpr std::size_t offset = 0x853d20, length = 0x1f8, thresholdOffset = 0xc8dd64;
    constexpr std::uint32_t thresholdBits = 0x3c23d70a;
    if (!id || !version100 || !text || !rodata || std::memcmp(id, expectedId, sizeof(expectedId)) != 0 ||
        offset > textSize || length > textSize - offset || thresholdOffset > rodataSize ||
        sizeof(thresholdBits) > rodataSize - thresholdOffset ||
        reinterpret_cast<std::uintptr_t>(text) > UINTPTR_MAX - 0xbf2000 ||
        reinterpret_cast<std::uintptr_t>(rodata) > UINTPTR_MAX - rodataSize ||
        reinterpret_cast<std::uintptr_t>(rodata) != reinterpret_cast<std::uintptr_t>(text) + 0xbf2000 ||
        ObserverDrawSite::hashBytes(text + offset, length) != 0x915242d7fcbbf2baULL)
        return nullptr;
    std::uint32_t actualThreshold = 0;
    std::memcpy(&actualThreshold, rodata + thresholdOffset, sizeof(actualThreshold));
    if (actualThreshold != thresholdBits) return nullptr;
    return reinterpret_cast<Query>(const_cast<std::uint8_t*>(text + offset));
}

inline Status run(Query query, Progress progress = nullptr) {
    if (!query) return Status::NativeMismatch;
    static_assert(sizeof(sead::Vector3f) == 12);
    static_assert(offsetof(al::KCPrismHeader, positionsOffset) == 0 &&
                  offsetof(al::KCPrismHeader, normalsOffset) == 4);
    static_assert(offsetof(al::KCPrismData, posIndex) == 4 &&
                  offsetof(al::KCPrismData, edgeNormalIndex) == 8);
    struct Fixture {
        al::KCPrismHeader header;
        sead::Vector3f positions[1];
        sead::Vector3f normals[4];
        al::KCPrismData prism;
    } fixture{};
    fixture.header.positionsOffset = offsetof(Fixture, positions);
    fixture.header.normalsOffset = offsetof(Fixture, normals);
    fixture.positions[0] = {0.0f, 0.0f, 0.0f};
    fixture.normals[0] = {0.0f, 1.0f, 0.0f};
    fixture.normals[1] = {-1.0f, 0.0f, 0.0f};
    fixture.normals[2] = {0.0f, 0.0f, -1.0f};
    fixture.normals[3] = {0.70710677f, 0.0f, 0.70710677f};
    fixture.prism.length = 0.70710677f;
    fixture.prism.posIndex = 0;
    fixture.prism.faceNormalIndex = 0;
    fixture.prism.edgeNormalIndex[0] = 1;
    fixture.prism.edgeNormalIndex[1] = 2;
    fixture.prism.edgeNormalIndex[2] = 3;
    std::uint8_t baseline[sizeof(fixture)];
    std::memcpy(baseline, &fixture, sizeof(fixture));
    // The audited native function never dereferences x0 (server); use local
    // aligned storage, with no connection to any game server or KCL resource.
    alignas(8) std::uint8_t server[0x50]{};
    const sead::Vector3f origins[]{{0.25f,1.0f,0.25f}, {0.2f,2.0f,0.3f}, {2.0f,1.0f,2.0f},
                                   {0.25f,1.0f,0.25f}, {0.25f,-1.0f,0.25f}};
    const sead::Vector3f deltas[]{{0.0f,-2.0f,0.0f}, {0.4f,-4.0f,0.2f}, {0.0f,-2.0f,0.0f},
                                  {0.0f,2.0f,0.0f}, {0.0f,2.0f,0.0f}};
    constexpr Step steps[]{Step::InteriorHit, Step::AngledHit, Step::OutsideMiss,
                           Step::WrongDirectionMiss, Step::BackFaceMiss};
    for (unsigned i = 0; i < 5; ++i) {
        float distance = -1.0f;
        std::uint8_t location = 0xff;
        if (progress) progress(steps[i]);
        const bool hit = query(server, &fixture.prism, &fixture.header, origins[i], deltas[i], &distance, &location);
        if (std::memcmp(&fixture, baseline, sizeof(fixture)) != 0) return Status::GeometryChanged;
        if (i < 2) {
            if (!hit || !(distance >= 0.49999f && distance <= 0.50001f) || location != 1)
                return Status::UnexpectedMiss;
        } else if (hit || location != 0) {
            return Status::UnexpectedHit;
        }
    }
    if (progress) progress(Step::Finished);
    return Status::Passed;
}
} // namespace ObserverSyntheticTriangleProbe
