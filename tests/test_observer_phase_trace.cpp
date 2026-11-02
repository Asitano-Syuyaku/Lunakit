#include "camera/ObserverPhaseTrace.h"
#include <atomic>
#include <cassert>
#include <cstring>
#include <cstdint>
#include <thread>

int main() {
    using Event = ObserverPhaseTrace::Event;
    ObserverPhaseTrace trace;
    int stage = 0, other = 0, camera = 0, collision = 0;
    assert(!trace.arm(nullptr) && trace.arm(&stage) && !trace.arm(&stage));
    trace.director(Event::CameraExecuteBegin, &camera, 9, 1);
    assert(!trace.begin(&other, 1, 2));
    auto frame = trace.begin(&stage, 1, 3, 42, 3, 120);
    assert(frame);
    std::atomic<bool> attempted{false};
    std::thread competitor([&] {
        assert(!trace.begin(&stage, 2, 4));
        trace.director(Event::CollisionExecuteBegin, &collision, 2, 5);
        attempted.store(true, std::memory_order_release);
    });
    competitor.join();
    assert(attempted.load(std::memory_order_acquire));
    trace.director(Event::CameraExecuteBegin, &camera, 1, 6);
    const std::uint32_t originalBits[] = {0x80000000u, 0x7fc00001u, 0x3f800000u, 0x40200000u};
    float center[3], radius;
    std::memcpy(center, originalBits, sizeof(center));
    std::memcpy(&radius, originalBits + 3, sizeof(radius));
    unsigned char nativeCollider[0x490]{};
    std::uint32_t count = 17, capacity = 128;
    std::memcpy(nativeCollider + 0x20, &count, sizeof(count));
    std::memcpy(nativeCollider + 0x24, &capacity, sizeof(capacity));
    nativeCollider[0x48d] = 1;
    const auto update = trace.colliderBegin(nativeCollider, center, center, 1, 6);
    assert(update);
    const auto firstSearch = trace.sphere(nativeCollider + 0x10, center, radius, 1, 6);
    const auto secondSearch = trace.sphere(nativeCollider + 0x10, center, radius, 1, 6);
    assert(firstSearch && secondSearch && firstSearch != secondSearch);
    trace.sphereResult(nativeCollider + 0x10, 1, 6, secondSearch);
    count = 128;
    std::memcpy(nativeCollider + 0x20, &count, sizeof(count));
    trace.sphereResult(nativeCollider + 0x10, 1, 6, firstSearch);
    trace.colliderEnd(nativeCollider, 1, 6, update);
    trace.director(Event::CameraExecuteEnd, &camera, 1, 7);
    trace.director(Event::CollisionExecuteBegin, &collision, 1, 8);
    trace.director(Event::CollisionExecuteEnd, &collision, 1, 9);
    trace.end(&stage, 1, 10, frame);
    trace.stop();
    auto snap = trace.snapshot();
    assert(snap.trace.next - snap.first == 13 && snap.skippedFrames == 1 && snap.outsideCalls == 2);
    ObserverPhaseTrace::Trace::Record rec;
    assert(trace.read(snap.first, snap.trace.session, rec));
    assert(rec.event == Event::PhaseMovementBegin && rec.diagnostic == 42 && rec.quiesce == 3 && rec.values[0] == 120);
    assert(trace.read(snap.first + 1, snap.trace.session, rec));
    assert(rec.event == Event::CameraExecuteBegin && rec.frame == frame && rec.object == reinterpret_cast<std::uintptr_t>(&camera));
    assert(trace.read(snap.first + 2, snap.trace.session, rec) && rec.event == Event::CameraColliderBegin);
    assert(rec.correlation == update && rec.values[3] == 1 && !std::memcmp(rec.values, originalBits, sizeof(center)));
    assert(trace.read(snap.first + 3, snap.trace.session, rec) && rec.event == Event::CameraColliderInputB);
    assert(rec.correlation == update && !std::memcmp(rec.values, originalBits, sizeof(center)));
    assert(trace.read(snap.first + 4, snap.trace.session, rec) && rec.event == Event::CameraSearchSphere);
    assert(!std::memcmp(rec.values, originalBits, sizeof(originalBits)) && rec.correlation == firstSearch);
    assert(trace.read(snap.first + 6, snap.trace.session, rec) && rec.event == Event::CameraSearchResult);
    assert(rec.correlation == secondSearch && rec.values[0] == 17 && rec.values[1] == 128);
    assert(trace.read(snap.first + 7, snap.trace.session, rec) && rec.correlation == firstSearch);
    assert(rec.values[0] == 128 && rec.values[1] == 128);
    assert(trace.read(snap.first + 8, snap.trace.session, rec) && rec.event == Event::CameraColliderEnd);
    assert(rec.correlation == update && rec.values[0] == 0);
    assert(!std::memcmp(center, originalBits, sizeof(center)));
    assert(trace.read(snap.first + 12, snap.trace.session, rec) && rec.event == Event::PhaseMovementEnd);

    assert(trace.arm(&stage));
    frame = trace.begin(&stage, 1, 11);
    trace.stop();
    assert(!trace.arm(&other)); // an old movement is still in progress
    trace.end(&stage, 1, 12, frame);
    assert(trace.arm(&other));
    assert(!trace.begin(&stage, 1, 13));
    frame = trace.begin(&other, 1, 14);
    assert(frame);
    // End records a value only; the pointer need not still be dereferenceable.
    trace.colliderEnd(reinterpret_cast<const void*>(1), 1, 15, 42);
    trace.end(&other, 1, 16, frame);
    trace.stop();
    trace.sphereResult(reinterpret_cast<const void*>(1), 1, 17, 42);

    assert(trace.arm(&stage));
    frame = trace.begin(&stage, 1, 18, 100, 5);
    trace.cameraPose(&camera, center, center, center, &radius, &radius, &radius, &radius, true, 1, 19);
    trace.end(&stage, 1, 20, frame, true);
    snap = trace.snapshot();
    assert(!snap.trace.armed && snap.trace.next - snap.first == 6);
    assert(trace.read(snap.first + 1, snap.trace.session, rec) && rec.event == Event::CameraPosePosition);
    assert(!std::memcmp(rec.values, originalBits, sizeof(center)) && rec.values[3] == 1);
    assert(trace.read(snap.first + 4, snap.trace.session, rec) && rec.event == Event::CameraPoseProjection);
    assert(rec.values[0] == originalBits[3] && rec.values[3] == originalBits[3] && rec.quiesce == 1);
    assert(trace.read(snap.first + 5, snap.trace.session, rec) && rec.event == Event::PhaseMovementEnd);
}
