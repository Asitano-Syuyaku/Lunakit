#include "camera/ObserverCloneRequest.h"

#include <cassert>
#include <atomic>
#include <thread>

int main() {
    ObserverCloneRequest request;
    int sceneA = 1, sceneB = 2;
    assert(!request.request(nullptr));
    assert(!request.consume(&sceneA));
    assert(!request.request(&sceneA));  // no initialized stage yet
    request.resetForScene(&sceneA);
    assert(request.request(&sceneA));
    assert(!request.consume(&sceneB));
    assert(request.consume(&sceneA));    // another scene must not steal the request
    assert(!request.consume(&sceneA));
    assert(request.request(&sceneA));   // a rejected attempt can be retried
    std::uint64_t oldGeneration=0;
    assert(request.consume(&sceneA,&oldGeneration));
    assert(request.markAttempted(&sceneA,oldGeneration));
    assert(!request.markAttempted(&sceneA,oldGeneration));
    assert(!request.request(&sceneA));  // at most one allocation attempt per scene
    request.resetForScene(&sceneA);
    assert(request.request(&sceneA));   // pointer reuse after a new scene is allowed
    request.resetForScene(&sceneB);
    assert(!request.consume(&sceneA));  // a request from the old scene is cancelled
    assert(!request.request(&sceneA));  // old live scene cannot queue work for the new stage
    assert(!request.markAttempted(&sceneA,oldGeneration));
    assert(request.request(&sceneB));
    std::uint64_t newGeneration=0;
    assert(request.consume(&sceneB,&newGeneration));
    assert(newGeneration!=oldGeneration && request.markAttempted(&sceneB,newGeneration));
    assert(!request.markAttempted(&sceneA,oldGeneration));
    assert(!request.request(&sceneB)); // delayed old attempt cannot reopen new-stage work

    ObserverCloneRequest concurrent;
    concurrent.resetForScene(&sceneA);
    assert(concurrent.request(&sceneA));
    std::uint64_t generation=0;
    assert(concurrent.consume(&sceneA,&generation));
    std::atomic<int> winners{0};
    auto attempt=[&] { if (concurrent.markAttempted(&sceneA,generation)) ++winners; };
    std::thread first(attempt),second(attempt),third(attempt),fourth(attempt);
    first.join();second.join();third.join();fourth.join();
    assert(winners==1 && !concurrent.request(&sceneA));

    ObserverCloneRequest concurrentReset;
    std::atomic<int> resetters{2};
    auto reset=[&](const void* scene) {
        for (int i=0;i<50000;++i) concurrentReset.resetForScene(scene);
        --resetters;
    };
    std::thread resetA(reset,&sceneA),resetB(reset,&sceneB);
    while (resetters.load()) {
        const auto g=concurrentReset.generation();
        if (concurrentReset.isCurrent(&sceneA,g))
            assert(!concurrentReset.isCurrent(&sceneB,g));
    }
    resetA.join();resetB.join();
    const auto g=concurrentReset.generation();
    assert(!(concurrentReset.isCurrent(&sceneA,g) && concurrentReset.isCurrent(&sceneB,g)));
}
