#pragma once

#include <atomic>
#include <cstdint>

// Carries an optional research request from the UI to the scene update thread.
// The scene pointer is compared only; it is never dereferenced here. Scene
// initialization must call resetForScene on the scene update thread before
// accepting work for that scene. Only the UI thread may enqueue requests.
class ObserverCloneRequest {
public:
    void resetForScene() {
        mGeneration.fetch_add(1, std::memory_order_acq_rel);
    }

    bool request(const void* scene) {
        if (!scene)
            return false;
        const auto generation = mGeneration.load(std::memory_order_acquire);
        if (mAttempted.load(std::memory_order_acquire) == generation)
            return false;
        mScene.store(scene, std::memory_order_relaxed);
        mPending.store(generation, std::memory_order_release);
        return true;
    }

    // Only the scene update thread may consume requests and mark attempts.
    bool consume(const void* scene) {
        if (!scene)
            return false;
        auto pending = mPending.load(std::memory_order_acquire);
        if (!pending)
            return false;
        if (pending != mGeneration.load(std::memory_order_acquire) || mAttempted.load(std::memory_order_acquire) == pending) {
            mPending.compare_exchange_strong(pending, 0, std::memory_order_acq_rel);
            return false;
        }
        if (mScene.load(std::memory_order_relaxed) != scene)
            return false;
        if (!mPending.compare_exchange_strong(pending, 0, std::memory_order_acq_rel))
            return false;
        return pending == mGeneration.load(std::memory_order_acquire);
    }

    void markAttempted() {
        mAttempted.store(mGeneration.load(std::memory_order_acquire), std::memory_order_release);
    }

private:
    std::atomic<std::uint64_t> mGeneration{1};
    std::atomic<std::uint64_t> mPending{0};
    std::atomic<std::uint64_t> mAttempted{0};
    std::atomic<const void*> mScene{nullptr};
};
