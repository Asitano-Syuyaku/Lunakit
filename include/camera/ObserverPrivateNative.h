#pragma once

#include "camera/ObserverCameraClone.h"

#include <cstddef>
#include <cstdint>
#include <cstring>

// Native constructors are exposed only for the exact audited 1.0.0 build.
// The caller must allocate suitably aligned storage in the correct scene heap,
// call them with the platform's AArch64 C++ ABI, and own all object lifetimes.
// These checks do not establish that starting a camera is safe.
using ObserverNativeDirectorCtor = void (*)(al::CameraDirector*, s32);
using ObserverNativeInputHolderCtor = void (*)(al::CameraInputHolder*, s32);
using ObserverNativeGetViewInput = al::ICameraInput* (*)(const al::CameraDirector*, s32);

struct ObserverPrivateNativeFunctions {
    ObserverNativeDirectorCtor directorCtor = nullptr;
    ObserverNativeInputHolderCtor inputHolderCtor = nullptr;
    ObserverSetViewInput setViewInput = nullptr;
    ObserverNativeGetViewInput getViewInput = nullptr;
    ObserverNativeCameraCreate createCamera = nullptr;
};

enum class ObserverPrivateNativeStatus {
    Ready,
    MissingData,
    UnsupportedBuild,
    TextTooSmall,
    CodeMismatch,
};

inline ObserverPrivateNativeStatus resolveObserverPrivateNative(
    const std::uint8_t* buildId, std::size_t buildIdSize, bool version100,
    const std::uint8_t* text, std::size_t textSize, ObserverPrivateNativeFunctions& out) {
    out = {};
    if (!buildId || !text)
        return ObserverPrivateNativeStatus::MissingData;
    constexpr std::uint8_t expectedBuildId[] = {0x3c, 0xa1, 0x2d, 0xfa, 0xaf, 0x9c, 0x82, 0xda,
                                                 0x06, 0x4d, 0x16, 0x98, 0xdf, 0x79, 0xcd, 0xa1};
    if (!version100 || buildIdSize < sizeof(expectedBuildId) ||
        std::memcmp(buildId, expectedBuildId, sizeof(expectedBuildId)) != 0)
        return ObserverPrivateNativeStatus::UnsupportedBuild;

    constexpr std::size_t directorCtorOffset = 0x830eec;
    constexpr std::size_t holderCtorOffset = 0x832478;
    constexpr std::size_t getOffset = 0x831f60;
    constexpr std::size_t setOffset = 0x831f74;
    constexpr std::size_t createOffset = 0x831860;
    constexpr std::size_t followInitOffset = 0x0c7640;
    constexpr std::size_t colliderCtorOffset = 0x97215c;
    constexpr std::uint8_t directorCtor[] = {0xf5,0x0f,0x1d,0xf8,0xf4,0x4f,0x01,0xa9,0xfd,0x7b,0x02,0xa9,0xfd,0x83,0x00,0x91};
    constexpr std::uint8_t holderCtor[] = {0xf4,0x4f,0xbe,0xa9,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91,0xf4,0x03,0x01,0x2a};
    constexpr std::uint8_t getInput[] = {0x00,0x2c,0x40,0xf9,0x73,0x01,0x00,0x14,0x08,0x2c,0x40,0xf9,0x01,0x01,0x00,0xf9};
    constexpr std::uint8_t setInput[] = {0x08,0x2c,0x40,0xf9,0x08,0x05,0x40,0xf9,0x01,0xd9,0x22,0xf8,0xc0,0x03,0x5f,0xd6};
    constexpr std::uint8_t create[] = {0xff,0xc3,0x01,0xd1,0xfa,0x67,0x02,0xa9,0xf8,0x5f,0x03,0xa9,0xf6,0x57,0x04,0xa9};
    constexpr std::uint8_t followInit[] = {0xf4,0x4f,0xbe,0xa9,0xfd,0x7b,0x01,0xa9,0xfd,0x43,0x00,0x91,0xa1,0xdd,0x00,0xd0};
    constexpr std::uint8_t colliderCtor[] = {0xf5,0x0f,0x1d,0xf8,0xf4,0x4f,0x01,0xa9,0xfd,0x7b,0x02,0xa9,0xfd,0x83,0x00,0x91};
    if (textSize < colliderCtorOffset + sizeof(colliderCtor) ||
        reinterpret_cast<std::uintptr_t>(text) > UINTPTR_MAX - textSize)
        return ObserverPrivateNativeStatus::TextTooSmall;
    if (std::memcmp(text + directorCtorOffset, directorCtor, sizeof(directorCtor)) ||
        std::memcmp(text + holderCtorOffset, holderCtor, sizeof(holderCtor)) ||
        std::memcmp(text + getOffset, getInput, sizeof(getInput)) ||
        std::memcmp(text + setOffset, setInput, sizeof(setInput)) ||
        std::memcmp(text + createOffset, create, sizeof(create)) ||
        std::memcmp(text + followInitOffset, followInit, sizeof(followInit)) ||
        std::memcmp(text + colliderCtorOffset, colliderCtor, sizeof(colliderCtor)))
        return ObserverPrivateNativeStatus::CodeMismatch;

    out.directorCtor = reinterpret_cast<ObserverNativeDirectorCtor>(const_cast<std::uint8_t*>(text + directorCtorOffset));
    out.inputHolderCtor = reinterpret_cast<ObserverNativeInputHolderCtor>(const_cast<std::uint8_t*>(text + holderCtorOffset));
    out.getViewInput = reinterpret_cast<ObserverNativeGetViewInput>(const_cast<std::uint8_t*>(text + getOffset));
    out.setViewInput = reinterpret_cast<ObserverSetViewInput>(const_cast<std::uint8_t*>(text + setOffset));
    out.createCamera = reinterpret_cast<ObserverNativeCameraCreate>(const_cast<std::uint8_t*>(text + createOffset));
    return ObserverPrivateNativeStatus::Ready;
}
