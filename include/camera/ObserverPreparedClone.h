#pragma once

#include "camera/ObserverCloneRequest.h"

#include <atomic>
#include <cstdint>

namespace al { class Scene; class CameraTicket; }

// The scene initializer may run on a different thread from the scene update.
// Store only atomic pointer values and tag each publication with the request's
// stage generation. This does not extend any game object's lifetime; a caller
// must still guarantee the current scene remains alive while using the result.
class ObserverPreparedClone {
public:
    void invalidate() { mGeneration.store(0, std::memory_order_release); }

    bool publish(const al::Scene* scene, al::CameraTicket* ticket, std::uint64_t generation,
                 const ObserverCloneRequest& request) {
        if (!scene || !ticket || !request.isCurrent(scene, generation) || mWriter.test_and_set(std::memory_order_acquire))
            return false;
        if (!request.isCurrent(scene, generation)) {
            mWriter.clear(std::memory_order_release);
            return false;
        }
        mGeneration.store(0, std::memory_order_release);
        mScene.store(scene, std::memory_order_relaxed);
        mTicket.store(ticket, std::memory_order_relaxed);
        const bool current = request.isCurrent(scene, generation);
        if (current)
            mGeneration.store(generation, std::memory_order_release);
        mWriter.clear(std::memory_order_release);
        return current;
    }

    al::CameraTicket* get(const al::Scene* scene, const ObserverCloneRequest& request) const {
        const auto generation = request.generation();
        if (!request.isCurrent(scene, generation) || mGeneration.load(std::memory_order_acquire) != generation)
            return nullptr;
        const auto* storedScene = mScene.load(std::memory_order_relaxed);
        auto* ticket = mTicket.load(std::memory_order_relaxed);
        return storedScene == scene && mGeneration.load(std::memory_order_acquire) == generation &&
                       request.isCurrent(scene, generation) ? ticket : nullptr;
    }

private:
    std::atomic_flag mWriter = ATOMIC_FLAG_INIT;
    std::atomic<const al::Scene*> mScene{nullptr};
    std::atomic<al::CameraTicket*> mTicket{nullptr};
    std::atomic<std::uint64_t> mGeneration{0};
};
