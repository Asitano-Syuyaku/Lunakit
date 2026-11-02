#include "camera/ObserverSceneTrace.h"

#include <cassert>
#include <cstdint>
#include <thread>
#include <vector>

int main() {
    using Trace = ObserverSceneTrace<64>;
    using Event = Trace::Event;
    Trace trace;
    int a = 0, b = 0;
    Trace::Record result;
    assert(!trace.arm(nullptr));
    assert(trace.arm(&a) && !trace.arm(&a));
    trace.record(Event::MovementBegin, &b, 1, 1);
    assert(trace.snapshot().next == 0);
    trace.record(Event::MovementBegin, &a, 17, 42, false, 0x123456789abcdef0ULL, 1);
    auto first = trace.snapshot();
    assert(first.armed && first.next == 1 && trace.read(0, first.session, result));
    assert(result.scene == reinterpret_cast<std::uintptr_t>(&a) && result.thread == 17 && result.tick == 42 &&
           result.diagnostic == 0x123456789abcdef0ULL && result.quiesce == 1);
    trace.record(Event::StageDestructorBegin, &a, 18, 43, true);
    assert(!trace.armed() && trace.read(1, first.session, result) && result.event == Event::StageDestructorBegin);
    trace.record(Event::MovementEnd, &a, 17, 44);
    assert(trace.snapshot().next == 2);
    assert(trace.arm(&b));
    auto second = trace.snapshot();
    assert(second.session != first.session && !trace.read(0, second.session, result));
    trace.record(Event::MovementBegin, &a, 17, 45, true);
    assert(trace.armed());

    std::vector<std::thread> writers;
    for (std::uintptr_t id = 1; id <= 4; ++id)
        writers.emplace_back([&trace, &b, id] {
            for (std::uint64_t i = 0; i < 20000; ++i)
                trace.record(Event::MovementBegin, &b, id, i);
        });
    std::thread reader([&trace] {
        Trace::Record current;
        for (int i = 0; i < 10000; ++i) {
            auto snap = trace.snapshot();
            if (snap.next)
                trace.read(snap.next - 1, snap.session, current);
        }
    });
    for (auto& thread : writers) thread.join();
    reader.join();
    trace.stop();
    auto last = trace.snapshot();
    assert(!last.armed && last.writers == 0 && last.next == 80002);
    std::size_t found = 0;
    for (auto seq = last.next - Trace::capacity(); seq < last.next; ++seq) {
        if (!trace.read(seq, last.session, result)) continue;
        assert(result.sequence == seq && result.session == last.session);
        assert(result.scene == reinterpret_cast<std::uintptr_t>(&b));
        assert(result.thread >= 1 && result.thread <= 4 && result.tick < 20000);
        ++found;
    }
    assert(found > 0 && found <= Trace::capacity());
}
