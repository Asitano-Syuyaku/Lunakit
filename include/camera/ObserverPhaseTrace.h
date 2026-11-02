#pragma once

#include "camera/ObserverSceneTrace.h"
#include <atomic>
#include <cstdint>
#include <cstring>

// Value-only diagnostic. The context is held only around the native movement
// call; no scene/director object is dereferenced or kept for use by this class.
// Overlapping or nested movements are skipped instead of waiting. Director
// calls on other threads/outside that context are counted, not attributed.
class ObserverPhaseTrace {
    static_assert(sizeof(float) == sizeof(std::uint32_t));
public:
    using Trace = ObserverSceneTrace<128>;
    using Event = Trace::Event;
    struct Snapshot {
        Trace::Snapshot trace;
        std::uint64_t first, droppedAtStart, skippedFrames, outsideCalls;
    };

    bool arm(const void* scene) {
        if (!scene || mGate.test_and_set(std::memory_order_acquire)) return false;
        bool ok = false;
        if (!mTrace.armed()) {
            const auto before = mTrace.snapshot();
            mTarget.store(reinterpret_cast<std::uintptr_t>(scene), std::memory_order_relaxed);
            mFirst.store(before.next, std::memory_order_relaxed);
            mDroppedAtStart.store(before.dropped, std::memory_order_relaxed);
            mSkipped.store(0, std::memory_order_relaxed);
            mOutside.store(0, std::memory_order_relaxed);
            ok = mTrace.arm(scene);
        }
        mGate.clear(std::memory_order_release);
        return ok;
    }
    void stop() { mTrace.stop(); }
    bool armed() const { return mTrace.armed(); }

    // tasFrame is STAS::getCurFrame() after runTas; -1 means no running TAS.
    std::uint64_t begin(const void* scene, std::uintptr_t thread, std::uint64_t tick,
                        std::int64_t tasFrame = -1, std::uint8_t tasFlags = 0, std::uint32_t tasTotal = 0) {
        if (!thread || !mTrace.armed() || mTarget.load(std::memory_order_relaxed) != reinterpret_cast<std::uintptr_t>(scene))
            return 0;
        if (mGate.test_and_set(std::memory_order_acquire)) {
            mSkipped.fetch_add(1, std::memory_order_relaxed);
            return 0;
        }
        if (!mTrace.armed() || mTarget.load(std::memory_order_relaxed) != reinterpret_cast<std::uintptr_t>(scene)) {
            mGate.clear(std::memory_order_release);
            return 0;
        }
        const auto frame = mNextFrame.fetch_add(1, std::memory_order_relaxed) + 1;
        if (!frame) {
            mGate.clear(std::memory_order_release);
            return 0;
        }
        mFrame.store(frame, std::memory_order_relaxed);
        mOwner.store(thread, std::memory_order_release);
        std::uint64_t rawFrame = 0;
        std::memcpy(&rawFrame, &tasFrame, sizeof(rawFrame));
        const std::uint32_t values[4] = {tasTotal, 0, 0, 0};
        mTrace.record(Event::PhaseMovementBegin, scene, thread, tick, false, rawFrame, tasFlags, frame, 0, values);
        return frame;
    }
    void end(const void* scene, std::uintptr_t thread, std::uint64_t tick, std::uint64_t frame, bool stopAfter = false) {
        if (!frame) return;
        mTrace.record(Event::PhaseMovementEnd, scene, thread, tick, stopAfter, 0, 0, frame);
        mOwner.store(0, std::memory_order_release);
        mGate.clear(std::memory_order_release);
    }
    void director(Event event, const void* object, std::uintptr_t thread, std::uint64_t tick) {
        if (!mTrace.armed()) return;
        if (!thread || mOwner.load(std::memory_order_acquire) != thread) {
            mOutside.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        const auto scene = reinterpret_cast<const void*>(mTarget.load(std::memory_order_relaxed));
        const auto frame = mFrame.load(std::memory_order_relaxed);
        mTrace.record(event, scene, thread, tick, false, 0, 0, frame, reinterpret_cast<std::uintptr_t>(object));
    }
    bool observing(std::uintptr_t thread) const {
        return thread && mTrace.armed() && mOwner.load(std::memory_order_acquire) == thread;
    }
    // Position/target/up are read from a live updater on its execute thread;
    // only copied bits enter the trace and no reference survives the call.
    void cameraPose(const void* director, const void* position, const void* target, const void* up,
                    const float* nearClip, const float* farClip, const float* aspect, const float* fovy,
                    bool mainView, std::uintptr_t thread, std::uint64_t tick) {
        if (!observing(thread) || !director || !position || !target || !up ||
            !nearClip || !farClip || !aspect || !fovy) return;
        const auto scene = reinterpret_cast<const void*>(mTarget.load(std::memory_order_relaxed));
        const auto frame = mFrame.load(std::memory_order_relaxed);
        const void* vectors[] = {position, target, up};
        const Event events[] = {Event::CameraPosePosition, Event::CameraPoseTarget, Event::CameraPoseUp};
        for (unsigned i = 0; i < 3; ++i) {
            std::uint32_t bits[4]{};
            std::memcpy(bits, vectors[i], 3 * sizeof(float));
            bits[3] = mainView ? 1u : 0u;
            mTrace.record(events[i], scene, thread, tick, false, 0, 0, frame,
                          reinterpret_cast<std::uintptr_t>(director), bits);
        }
        const float* projection[] = {nearClip, farClip, aspect, fovy};
        std::uint32_t bits[4]{};
        for (unsigned i = 0; i < 4; ++i) std::memcpy(&bits[i], projection[i], sizeof(float));
        mTrace.record(Event::CameraPoseProjection, scene, thread, tick, false, 0,
                      mainView ? 1 : 0, frame, reinterpret_cast<std::uintptr_t>(director), bits);
    }
    // These input vectors are consumed unconditionally by the native update.
    // The object and inputs are only read while this invocation is live.
    std::uint64_t colliderBegin(const void* collider, const float* a, const float* b,
                                std::uintptr_t thread, std::uint64_t tick) {
        if (!mTrace.armed()) return 0;
        if (!thread || mOwner.load(std::memory_order_acquire) != thread) {
            mOutside.fetch_add(1, std::memory_order_relaxed);
            return 0;
        }
        if (!collider || !a || !b) return 0;
        const auto update = mNextCollider.fetch_add(1, std::memory_order_relaxed) + 1;
        if (!update) return 0;
        const auto frame = mFrame.load(std::memory_order_relaxed);
        const auto scene = reinterpret_cast<const void*>(mTarget.load(std::memory_order_relaxed));
        std::uint32_t values[4]{};
        std::memcpy(values, a, 3 * sizeof(float));
        values[3] = *(static_cast<const unsigned char*>(collider) + 0x48d);
        mTrace.record(Event::CameraColliderBegin, scene, thread, tick, false, 0, 0, frame,
                      reinterpret_cast<std::uintptr_t>(collider), values, update);
        std::memcpy(values, b, 3 * sizeof(float));
        values[3] = 0;
        mTrace.record(Event::CameraColliderInputB, scene, thread, tick, false, 0, 0, frame,
                      reinterpret_cast<std::uintptr_t>(collider), values, update);
        return update;
    }
    void colliderEnd(const void* collider, std::uintptr_t thread, std::uint64_t tick, std::uint64_t update) {
        if (!update || !mTrace.armed() || !collider || !thread || mOwner.load(std::memory_order_acquire) != thread) return;
        const auto scene = reinterpret_cast<const void*>(mTarget.load(std::memory_order_relaxed));
        mTrace.record(Event::CameraColliderEnd, scene, thread, tick, false, 0, 0,
                      mFrame.load(std::memory_order_relaxed), reinterpret_cast<std::uintptr_t>(collider), nullptr, update);
    }
    // The caller provides the native call's live stack center. Copy its bits
    // only within the call and never retain the address.
    std::uint64_t sphere(const void* object, const float* center, float radius, std::uintptr_t thread, std::uint64_t tick) {
        if (!mTrace.armed()) return 0;
        if (!thread || mOwner.load(std::memory_order_acquire) != thread) {
            mOutside.fetch_add(1, std::memory_order_relaxed);
            return 0;
        }
        if (!center || !object) return 0;
        const auto search = mNextSearch.fetch_add(1, std::memory_order_relaxed) + 1;
        if (!search) return 0;
        std::uint32_t bits[4];
        static_assert(sizeof(float) == sizeof(std::uint32_t));
        std::memcpy(bits, center, 3 * sizeof(float));
        std::memcpy(bits + 3, &radius, sizeof(radius));
        const auto scene = reinterpret_cast<const void*>(mTarget.load(std::memory_order_relaxed));
        mTrace.record(Event::CameraSearchSphere, scene, thread, tick, false, 0, 0,
                      mFrame.load(std::memory_order_relaxed), reinterpret_cast<std::uintptr_t>(object), bits, search);
        return search;
    }
    // Only called immediately after the original native search returns, while
    // its caller still owns the collision-user object. The two u32 values are
    // native PtrArray count/capacity; no candidate pointers are loaded.
    void sphereResult(const void* object, std::uintptr_t thread, std::uint64_t tick, std::uint64_t search) {
        if (!search || !mTrace.armed() || !object || !thread || mOwner.load(std::memory_order_acquire) != thread) return;
        std::uint32_t values[4]{};
        const auto* nativeUser = static_cast<const unsigned char*>(object);
        std::memcpy(values, nativeUser + 0x10, 2 * sizeof(std::uint32_t));
        const auto scene = reinterpret_cast<const void*>(mTarget.load(std::memory_order_relaxed));
        mTrace.record(Event::CameraSearchResult, scene, thread, tick, false, 0, 0,
                      mFrame.load(std::memory_order_relaxed), reinterpret_cast<std::uintptr_t>(object), values, search);
    }
    Snapshot snapshot() const {
        return {mTrace.snapshot(), mFirst.load(std::memory_order_relaxed),
                mDroppedAtStart.load(std::memory_order_relaxed), mSkipped.load(std::memory_order_relaxed),
                mOutside.load(std::memory_order_relaxed)};
    }
    bool read(std::uint64_t seq, std::uint64_t session, Trace::Record& out) { return mTrace.read(seq, session, out); }

private:
    Trace mTrace;
    std::atomic_flag mGate = ATOMIC_FLAG_INIT;
    std::atomic<std::uintptr_t> mTarget{0}, mOwner{0};
    std::atomic<std::uint64_t> mNextFrame{0}, mNextSearch{0}, mNextCollider{0}, mFrame{0}, mFirst{0}, mDroppedAtStart{0}, mSkipped{0}, mOutside{0};
};
