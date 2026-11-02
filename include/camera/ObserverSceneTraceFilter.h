#pragma once

#include "camera/ObserverDiagnosticLease.h"
#include "camera/ObserverSceneTrace.h"
#include <atomic>
#include <cstdint>

// Suppresses repetitive events after quiescence. Critical worker, destructor,
// reader-release and failure events always pass. Not a guarantee against ring
// overwrites: a long active phase or many critical events can still wrap it.
class ObserverSceneTraceFilter {
    using Event = ObserverSceneTrace<128>::Event;
public:
    void reset() {
        mSeen.store(0, std::memory_order_relaxed);
        mSuppressed.store(0, std::memory_order_relaxed);
    }
    bool accept(Event event, ObserverDiagnosticLease::Phase phase, bool quiesceFailed = false) {
        unsigned bit = 0;
        if (phase != ObserverDiagnosticLease::Phase::Active) {
            if (event == Event::MovementBegin) bit = 8;
            if (event == Event::MovementEnd) bit = 16;
            if (event == Event::DummyReject) bit = 32;
        }
        if (event == Event::HakoniwaPrepare) bit = 1;
        if (event == Event::HakoniwaDeleteState) bit = 2;
        if (event == Event::E3DeleteState) bit = 4;
        if (event == Event::E3DestroyState) bit = 64;
        if (bit && !quiesceFailed && (mSeen.fetch_or(bit, std::memory_order_relaxed) & bit)) {
            mSuppressed.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
        return true;
    }
    std::uint64_t suppressed() const { return mSuppressed.load(std::memory_order_relaxed); }
private:
    std::atomic<unsigned> mSeen{0};
    std::atomic<std::uint64_t> mSuppressed{0};
};
