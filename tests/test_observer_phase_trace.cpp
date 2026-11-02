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
    auto frame = trace.begin(&stage, 1, 3);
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
    struct NativeUser { unsigned char prefix[0x10]; std::uint32_t count, capacity; } native{};
    native.count = 17;
    native.capacity = 128;
    const auto firstSearch = trace.sphere(&native, center, radius, 1, 6);
    const auto secondSearch = trace.sphere(&native, center, radius, 1, 6);
    assert(firstSearch && secondSearch && firstSearch != secondSearch);
    trace.sphereResult(&native, 1, 6, secondSearch);
    native.count = 128;
    trace.sphereResult(&native, 1, 6, firstSearch);
    trace.director(Event::CameraExecuteEnd, &camera, 1, 7);
    trace.director(Event::CollisionExecuteBegin, &collision, 1, 8);
    trace.director(Event::CollisionExecuteEnd, &collision, 1, 9);
    trace.end(&stage, 1, 10, frame);
    trace.stop();
    auto snap = trace.snapshot();
    assert(snap.trace.next - snap.first == 10 && snap.skippedFrames == 1 && snap.outsideCalls == 2);
    ObserverPhaseTrace::Trace::Record rec;
    assert(trace.read(snap.first + 1, snap.trace.session, rec));
    assert(rec.event == Event::CameraExecuteBegin && rec.frame == frame && rec.object == reinterpret_cast<std::uintptr_t>(&camera));
    assert(trace.read(snap.first + 2, snap.trace.session, rec) && rec.event == Event::CameraSearchSphere);
    assert(!std::memcmp(rec.values, originalBits, sizeof(originalBits)) && rec.correlation == firstSearch);
    assert(trace.read(snap.first + 4, snap.trace.session, rec) && rec.event == Event::CameraSearchResult);
    assert(rec.correlation == secondSearch && rec.values[0] == 17 && rec.values[1] == 128);
    assert(trace.read(snap.first + 5, snap.trace.session, rec) && rec.correlation == firstSearch);
    assert(rec.values[0] == 128 && rec.values[1] == 128);
    assert(!std::memcmp(center, originalBits, sizeof(center)));
    assert(trace.read(snap.first + 9, snap.trace.session, rec) && rec.event == Event::PhaseMovementEnd);

    assert(trace.arm(&stage));
    frame = trace.begin(&stage, 1, 11);
    trace.stop();
    assert(!trace.arm(&other)); // an old movement is still in progress
    trace.end(&stage, 1, 12, frame);
    assert(trace.arm(&other));
    assert(!trace.begin(&stage, 1, 13));
    trace.stop();
}
