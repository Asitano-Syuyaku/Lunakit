#pragma once

#include "camera/ObserverDrawCopy.h"

#include <atomic>
#include <cstdint>

// A nonblocking, bounded handoff from an observer update to a draw call. The
// mailbox owns only values, never a scene or engine pointer. The owner must
// assign a nonzero generation that changes on every stage initialization and
// ensure the generation is still current before using a returned pose.
// Contention drops an attempt rather than making a game or render thread wait.
class ObserverDrawMailbox {
public:
    struct Snapshot {
        std::uint64_t generation = 0;
        std::uint64_t sequence = 0;
        ObserverDrawPose pose{};
        float fovyDegree = -1.f; // negative retains the current game's projection
    };

    bool tryPublish(const Snapshot& snapshot) {
        if (!snapshot.generation || mLock.test_and_set(std::memory_order_acquire))
            return false;
        mSnapshot = snapshot;
        mLock.clear(std::memory_order_release);
        return true;
    }

    // On failure out is left unchanged. A generation mismatch prevents a
    // previously published scene's values being reused in a new scene.
    bool tryRead(std::uint64_t expectedGeneration, Snapshot& out) {
        if (!expectedGeneration || mLock.test_and_set(std::memory_order_acquire))
            return false;
        const bool matches = mSnapshot.generation == expectedGeneration;
        if (matches)
            out = mSnapshot;
        mLock.clear(std::memory_order_release);
        return matches;
    }

private:
    std::atomic_flag mLock = ATOMIC_FLAG_INIT;
    Snapshot mSnapshot{};
};
