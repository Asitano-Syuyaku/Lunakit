#include "camera/ObserverSceneTraceFilter.h"
#include <cassert>

int main() {
    using Trace = ObserverSceneTrace<128>;
    using Event = Trace::Event;
    using Phase = ObserverDiagnosticLease::Phase;
    ObserverSceneTraceFilter filter;
    Trace trace;
    int scene = 0;
    assert(trace.arm(&scene));
    auto record = [&](Event event, Phase phase, bool failed = false) {
        if (filter.accept(event, phase, failed)) trace.record(event, &scene, 1, 1);
    };
    // A failed transition must not suppress the later successful observation.
    record(Event::HakoniwaPrepare, Phase::Active, true);
    record(Event::QuiesceFailed, Phase::Active);
    record(Event::HakoniwaPrepare, Phase::Quiescing);
    for (int i = 0; i < 6000; ++i) {
        record(Event::MovementBegin, Phase::Quiescing);
        record(Event::DummyReject, Phase::Quiescing);
        record(Event::MovementEnd, Phase::Quiescing);
        record(Event::HakoniwaDeleteState, Phase::Quiescing);
    }
    record(Event::DeleteWorkerBegin, Phase::Quiescing);
    record(Event::StageDestructorBegin, Phase::Quiescing);
    record(Event::DummyRelease, Phase::Quiescing);
    auto snap = trace.snapshot();
    assert(snap.next == 10 && snap.dropped == 0 && filter.suppressed() == 23996);
    Trace::Record item;
    assert(trace.read(2, snap.session, item) && item.event == Event::HakoniwaPrepare);
    assert(trace.read(3, snap.session, item) && item.event == Event::MovementBegin);
    assert(trace.read(4, snap.session, item) && item.event == Event::DummyReject);
    assert(trace.read(8, snap.session, item) && item.event == Event::StageDestructorBegin);
    assert(trace.read(9, snap.session, item) && item.event == Event::DummyRelease);
    filter.reset();
    assert(filter.suppressed() == 0 && filter.accept(Event::HakoniwaPrepare, Phase::Quiescing));
}
