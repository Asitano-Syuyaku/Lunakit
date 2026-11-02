#include "camera/ObserverPreparedClone.h"

#include <atomic>
#include <cassert>
#include <thread>

namespace al { class Scene {}; class CameraTicket {}; }

int main() {
    al::Scene reusedScene, otherScene;
    al::CameraTicket oldTicket, newTicket;
    ObserverCloneRequest request;
    ObserverPreparedClone prepared;
    request.resetForScene(&reusedScene);
    assert(request.request(&reusedScene));
    std::uint64_t oldGeneration = 0;
    assert(request.consume(&reusedScene, &oldGeneration));
    assert(request.markAttempted(&reusedScene, oldGeneration));
    assert(prepared.publish(&reusedScene, &oldTicket, oldGeneration, request));
    assert(prepared.get(&reusedScene, request) == &oldTicket);
    assert(!prepared.get(&otherScene, request));

    // Reset may occur on the initializer thread while an old update is still
    // trying to publish. Reusing the same address must not revive its ticket.
    std::atomic<bool> running{true};
    std::thread oldWriter([&] {
        while (running.load(std::memory_order_acquire))
            prepared.publish(&reusedScene, &oldTicket, oldGeneration, request);
    });
    request.resetForScene(&reusedScene);
    prepared.invalidate();
    assert(!prepared.get(&reusedScene, request));
    assert(!prepared.publish(&reusedScene, &oldTicket, oldGeneration, request));
    assert(request.request(&reusedScene));
    std::uint64_t newGeneration = 0;
    assert(request.consume(&reusedScene, &newGeneration));
    assert(request.markAttempted(&reusedScene, newGeneration));
    while (!prepared.publish(&reusedScene, &newTicket, newGeneration, request))
        std::this_thread::yield();
    for (int i = 0; i < 100000; ++i)
        assert(prepared.get(&reusedScene, request) != &oldTicket);
    running.store(false, std::memory_order_release);
    oldWriter.join();
    assert(prepared.get(&reusedScene, request) == &newTicket);
    request.resetForScene(&otherScene);
    prepared.invalidate();
    assert(!prepared.get(&reusedScene, request) && !prepared.get(&otherScene, request));
}
