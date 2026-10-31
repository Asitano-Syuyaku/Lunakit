#include "camera/ObserverCloneRequest.h"

#include <cassert>

int main() {
    ObserverCloneRequest request;
    int sceneA = 1, sceneB = 2;
    assert(!request.request(nullptr));
    assert(!request.consume(&sceneA));
    assert(request.request(&sceneA));
    assert(!request.consume(&sceneB));
    assert(!request.consume(&sceneA));  // wrong-scene consumption drops the request
    assert(request.request(&sceneA));
    assert(request.consume(&sceneA));
    assert(!request.consume(&sceneA));
    assert(request.request(&sceneA));   // a rejected attempt can be retried
    assert(request.consume(&sceneA));
    request.markAttempted();
    assert(!request.request(&sceneA));  // at most one allocation attempt per scene
    request.resetForScene();
    assert(request.request(&sceneA));   // pointer reuse after a new scene is allowed
    request.resetForScene();
    assert(!request.consume(&sceneA));  // a request from the old scene is cancelled
    assert(request.request(&sceneB));
    assert(request.consume(&sceneB));
}
