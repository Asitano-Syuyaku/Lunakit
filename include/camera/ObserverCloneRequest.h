#pragma once

#include <atomic>
#include <cstdint>

// Carries an optional research request from the UI to the scene update thread.
// The scene pointer is compared only; it is never dereferenced here. Scene
// initialization must call resetForScene before accepting work for that scene.
// Initialization can run on a different thread. Only the UI thread may enqueue
// requests, and the scene update thread consumes them.
class ObserverCloneRequest {
public:
    void resetForScene(const void* scene) {
        const auto generation = mGeneration.fetch_add(1, std::memory_order_acq_rel) + 1;
        // Concurrent initializers fail closed rather than waiting for each
        // other or publishing a scene under the wrong generation.
        if (mResetting.test_and_set(std::memory_order_acquire))
            return;
        mExpectedScene.store(scene, std::memory_order_relaxed);
        mExpectedGeneration.store(generation, std::memory_order_release);
        mResetting.clear(std::memory_order_release);
    }

    bool request(const void* scene) {
        const auto generation = mGeneration.load(std::memory_order_acquire);
        if (!isCurrent(scene, generation) || mAttempted.load(std::memory_order_acquire) == generation ||
            !isCurrent(scene, generation))
            return false;
        mScene.store(scene, std::memory_order_relaxed);
        mPending.store(generation, std::memory_order_release);
        return true;
    }

    // Only the scene update thread may consume requests and mark attempts.
    bool consume(const void* scene, std::uint64_t* consumedGeneration = nullptr) {
        if (!scene || !isCurrent(scene, mGeneration.load(std::memory_order_acquire)))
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
        if (!isCurrent(scene, pending))
            return false;
        if (consumedGeneration)
            *consumedGeneration = pending;
        return true;
    }

    bool isCurrent(const void* scene, std::uint64_t generation) const {
        return scene && generation && mGeneration.load(std::memory_order_acquire) == generation &&
               mExpectedGeneration.load(std::memory_order_acquire) == generation &&
               mExpectedScene.load(std::memory_order_relaxed) == scene &&
               mExpectedGeneration.load(std::memory_order_acquire) == generation &&
               mGeneration.load(std::memory_order_acquire) == generation;
    }

    std::uint64_t generation() const { return mGeneration.load(std::memory_order_acquire); }

    bool markAttempted(const void* scene, std::uint64_t generation) {
        if (!isCurrent(scene, generation))
            return false;
        // A delayed old-stage worker must not overwrite the attempted marker
        // of a newer stage. Generations are monotonically increasing.
        auto attempted = mAttempted.load(std::memory_order_acquire);
        while (attempted < generation &&
               !mAttempted.compare_exchange_weak(attempted, generation, std::memory_order_acq_rel)) {}
        return attempted < generation && isCurrent(scene, generation);
    }

private:
    std::atomic<std::uint64_t> mGeneration{1};
    std::atomic<std::uint64_t> mPending{0};
    std::atomic<std::uint64_t> mAttempted{0};
    std::atomic_flag mResetting = ATOMIC_FLAG_INIT;
    std::atomic<std::uint64_t> mExpectedGeneration{0};
    std::atomic<const void*> mExpectedScene{nullptr};
    std::atomic<const void*> mScene{nullptr};
};
