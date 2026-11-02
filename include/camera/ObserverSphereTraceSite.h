#pragma once

#include "camera/ObserverDrawSite.h"
#include <cstddef>
#include <cstdint>
#include <cstring>

// Guards the update-entry trampoline and one nested BL; never modifies code.
namespace ObserverSphereTraceSite {
constexpr std::size_t caller = 0x972470, callerSize = 0x96c;
constexpr std::uint64_t callerHash = 0xe1670b086887353cULL;
constexpr std::size_t call = 0x972d7c, callee = 0x84daf0, calleeSize = 0x54;
constexpr std::uint64_t calleeHash = 0x66fa9fc9180a97edULL;
constexpr std::size_t pushback = 0x972ddc, pushbackSize = 0x2c;
constexpr std::uint64_t pushbackHash = 0x2c733c7b0fb00d90ULL;
constexpr std::uint32_t originalCall = 0x97fb6b5d;
enum class Status { Ready, MissingData, UnsupportedBuild, TextTooSmall, CodeMismatch, BranchOutOfRange };

inline Status check(const std::uint8_t* id, std::size_t idSize, bool version100,
                    const std::uint8_t* text, std::size_t textSize, std::uintptr_t callback,
                    std::uintptr_t updateHook, std::uintptr_t updateTrampoline,
                    std::uint64_t expectedCaller = callerHash, std::uint64_t expectedCallee = calleeHash,
                    std::uint64_t expectedPushback = pushbackHash) {
    if (!id || !text || !callback || !updateHook || !updateTrampoline) return Status::MissingData;
    constexpr std::uint8_t expectedId[] = {0x3c,0xa1,0x2d,0xfa,0xaf,0x9c,0x82,0xda,
                                           0x06,0x4d,0x16,0x98,0xdf,0x79,0xcd,0xa1};
    if (!version100 || idSize < sizeof(expectedId) || std::memcmp(id, expectedId, sizeof(expectedId)))
        return Status::UnsupportedBuild;
    const auto base = reinterpret_cast<std::uintptr_t>(text);
    if (base > UINTPTR_MAX - textSize || caller > textSize || callerSize > textSize - caller ||
        callee > textSize || calleeSize > textSize - callee ||
        pushback > textSize || pushbackSize > textSize - pushback)
        return Status::TextTooSmall;
    if (ObserverDrawSite::hashBytes(text + caller, callerSize) != expectedCaller ||
        ObserverDrawSite::hashBytes(text + callee, calleeSize) != expectedCallee ||
        ObserverDrawSite::hashBytes(text + pushback, pushbackSize) != expectedPushback)
        return Status::CodeMismatch;
    std::uint32_t original = 0;
    std::memcpy(&original, text + call, sizeof(original));
    if (original != originalCall) return Status::CodeMismatch;
    if (updateTrampoline > UINTPTR_MAX - 20 ||
        !ObserverDrawSite::branchLinkReachable(base + call, callback) ||
        !ObserverDrawSite::branchLinkReachable(base + caller, updateHook) ||
        !ObserverDrawSite::branchLinkReachable(updateTrampoline, base + caller) ||
        !ObserverDrawSite::branchLinkReachable(updateTrampoline + 20, base + caller + 8))
        return Status::BranchOutOfRange;
    return Status::Ready;
}
}
