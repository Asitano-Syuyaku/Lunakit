#include "camera/ObserverDiagnosticLease.h"

#include <atomic>
#include <cassert>
#include <cstdint>
#include <thread>

int main() {
    using Gate = ObserverDiagnosticLease;
    Gate gate;
    std::uint32_t epoch = 0;
    assert(!gate.tryAcquire(0));
    assert(gate.tryStart(epoch) && epoch == 1);
    assert(!gate.tryStart(epoch));

    // Force a reader to stay in flight while the controller quiesces.
    std::atomic<bool> entered{false}, leave{false};
    std::thread reader([&] {
        assert(gate.tryAcquire(epoch));
        entered.store(true, std::memory_order_release);
        while (!leave.load(std::memory_order_acquire)) std::this_thread::yield();
        assert(gate.release(epoch));
    });
    while (!entered.load(std::memory_order_acquire)) std::this_thread::yield();
    Gate::Snapshot observed{};
    assert(gate.tryQuiesceDetailed(epoch, observed) == Gate::QuiesceResult::Succeeded);
    assert(observed.epoch == epoch && observed.phase == Gate::Phase::Quiescing && observed.readers == 1);
    assert(gate.tryQuiesceDetailed(epoch, observed) == Gate::QuiesceResult::AlreadyQuiescing);
    auto state = gate.snapshot();
    assert(state.epoch == epoch && state.phase == Gate::Phase::Quiescing && state.readers == 1);
    assert(!gate.tryAcquire(epoch) && !gate.tryRetire(epoch));
    leave.store(true, std::memory_order_release);
    reader.join();
    assert(gate.tryRetire(epoch));
    assert(!gate.release(epoch));
    const auto oldEpoch = epoch;
    assert(gate.tryStart(epoch) && epoch == oldEpoch + 1);
    assert(!gate.tryAcquire(oldEpoch) && !gate.release(oldEpoch) && !gate.tryQuiesce(oldEpoch));
    assert(gate.tryAcquire(epoch));
    assert(!gate.release(oldEpoch));
    assert(gate.release(epoch));
    assert(gate.tryQuiesce(epoch) && gate.tryRetire(epoch));

    // Simultaneously race admission and quiescing. An admitted reader must
    // remain counted; an admission after successful quiescing must fail.
    for (int i = 0; i < 1000; ++i) {
        assert(gate.tryStart(epoch));
        std::atomic<bool> go{false}, acquired{false}, finish{false};
        std::thread contender([&] {
            while (!go.load(std::memory_order_acquire)) std::this_thread::yield();
            const bool ok = gate.tryAcquire(epoch);
            acquired.store(ok, std::memory_order_relaxed);
            finish.store(true, std::memory_order_release);
        });
        go.store(true, std::memory_order_release);
        while (!gate.tryQuiesce(epoch)) std::this_thread::yield();
        while (!finish.load(std::memory_order_acquire)) std::this_thread::yield();
        contender.join();
        const bool held = acquired.load(std::memory_order_relaxed);
        assert(gate.snapshot().readers == static_cast<unsigned>(held));
        assert(!gate.tryAcquire(epoch));
        if (held) assert(gate.release(epoch));
        assert(gate.tryRetire(epoch));
    }
}
