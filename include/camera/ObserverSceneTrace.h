#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>

// Diagnostic only: records pointer VALUES, ticks and thread tokens; it never
// owns or dereferences scene objects. A successful trace does not synchronize
// scene destruction or establish pointer lifetime. Writers never wait for a
// reader or for another writer; a busy slot is counted as a dropped event.
template <std::size_t Capacity>
class ObserverSceneTrace {
    static_assert(Capacity > 0);
public:
    enum class Event : std::uint32_t {
        InitBegin, InitEnd, MovementBegin, MovementEnd,
        DeleteWorkerBegin, E3DeleteBegin, StageDestructorBegin,
        DummyAcquire, DummyReject, DummyRelease, DummyReleaseFailed,
        HakoniwaPrepare, HakoniwaDeleteState, E3DeleteState, QuiesceFailed,
        E3SequenceDestructor, HakoniwaSequenceDestructor, StageNormalDestructor, E3DestroyState,
        PhaseMovementBegin, PhaseMovementEnd, CameraExecuteBegin, CameraExecuteEnd,
        CollisionExecuteBegin, CollisionExecuteEnd,
        CameraSearchSphere, CameraSearchResult, CameraColliderBegin, CameraColliderInputB, CameraColliderEnd,
        CameraPosePosition, CameraPoseTarget, CameraPoseUp, CameraPoseProjection,
    };
    struct Record {
        std::uint64_t sequence = 0;
        std::uint64_t session = 0;
        std::uintptr_t scene = 0;
        std::uintptr_t thread = 0;
        std::uint64_t tick = 0;
        Event event = Event::InitBegin;
        std::uint64_t diagnostic = 0;
        std::uint8_t quiesce = 0;
        std::uint64_t frame = 0;
        std::uintptr_t object = 0;
        std::uint32_t values[4]{};
        std::uint64_t correlation = 0;
    };
    struct Snapshot {
        std::uint64_t session = 0;
        std::uint64_t next = 0;
        std::uint64_t dropped = 0;
        std::uint32_t writers = 0;
        bool armed = false;
    };

    // Control operations are UI-thread only. No borrowed scene pointers are
    // accessed; callers provide a value to match events during this session.
    bool arm(const void* scene) {
        if (!scene || armed())
            return false;
        mTarget.store(reinterpret_cast<std::uintptr_t>(scene), std::memory_order_relaxed);
        const auto session = mSession.fetch_add(1, std::memory_order_acq_rel) + 1;
        if (!session)
            return false;
        mActiveSession.store(session, std::memory_order_release);
        return true;
    }
    void stop() { mActiveSession.store(0, std::memory_order_release); }
    bool armed() const { return mActiveSession.load(std::memory_order_acquire) != 0; }

    void record(Event event, const void* scene, std::uintptr_t thread, std::uint64_t tick, bool stopAfter = false,
                std::uint64_t diagnostic = 0, std::uint8_t quiesce = 0,
                std::uint64_t frame = 0, std::uintptr_t object = 0, const std::uint32_t* values = nullptr,
                std::uint64_t correlation = 0) {
        const auto session = mActiveSession.load(std::memory_order_acquire);
        if (!session || !scene ||
            mTarget.load(std::memory_order_relaxed) != reinterpret_cast<std::uintptr_t>(scene))
            return;
        mWriters.fetch_add(1, std::memory_order_acq_rel);
        if (mActiveSession.load(std::memory_order_acquire) != session) {
            mWriters.fetch_sub(1, std::memory_order_release);
            return;
        }
        const auto sequence = mNext.fetch_add(1, std::memory_order_relaxed);
        Slot& slot = mSlots[sequence % Capacity];
        if (slot.lock.test_and_set(std::memory_order_acquire)) {
            mDropped.fetch_add(1, std::memory_order_relaxed);
        } else {
            // A delayed writer must not overwrite a newer wraparound record.
            if (slot.valid && slot.record.sequence > sequence) {
                mDropped.fetch_add(1, std::memory_order_relaxed);
            } else {
                slot.record = {sequence, session, reinterpret_cast<std::uintptr_t>(scene), thread, tick, event,
                               diagnostic, quiesce, frame, object};
                if (values)
                    for (std::size_t i = 0; i < 4; ++i) slot.record.values[i] = values[i];
                slot.record.correlation = correlation;
                slot.valid = true;
            }
            slot.lock.clear(std::memory_order_release);
        }
        if (stopAfter) {
            auto active = session;
            mActiveSession.compare_exchange_strong(active, 0, std::memory_order_acq_rel);
        }
        mWriters.fetch_sub(1, std::memory_order_release);
    }

    Snapshot snapshot() const {
        return {mSession.load(std::memory_order_acquire), mNext.load(std::memory_order_acquire),
                mDropped.load(std::memory_order_relaxed), mWriters.load(std::memory_order_acquire), armed()};
    }
    bool read(std::uint64_t sequence, std::uint64_t session, Record& out) {
        Slot& slot = mSlots[sequence % Capacity];
        if (slot.lock.test_and_set(std::memory_order_acquire))
            return false;
        const bool found = slot.valid && slot.record.sequence == sequence && slot.record.session == session;
        if (found)
            out = slot.record;
        slot.lock.clear(std::memory_order_release);
        return found;
    }
    static constexpr std::size_t capacity() { return Capacity; }

private:
    struct Slot {
        std::atomic_flag lock = ATOMIC_FLAG_INIT;
        Record record{};
        bool valid = false;
    };
    Slot mSlots[Capacity]{};
    std::atomic<std::uintptr_t> mTarget{0};
    std::atomic<std::uint64_t> mSession{0}, mActiveSession{0}, mNext{0}, mDropped{0};
    std::atomic<std::uint32_t> mWriters{0};
};
