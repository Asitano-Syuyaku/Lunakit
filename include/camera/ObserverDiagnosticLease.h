#pragma once

#include <atomic>
#include <cstdint>

// A diagnostic counter only. It does not own a Scene or CollisionParts and
// does not prevent the game from destroying either. Epoch, phase and reader
// count share one atomic word so admission cannot race a successful quiesce.
class ObserverDiagnosticLease {
    static_assert(std::atomic<std::uint64_t>::is_always_lock_free,
                  "diagnostic lease requires lock-free 64-bit atomics");
public:
    enum class Phase : std::uint32_t { Active = 0, Quiescing = 1, Retired = 2 };
    struct Snapshot { std::uint32_t epoch; Phase phase; std::uint32_t readers; };
    enum class QuiesceResult : std::uint8_t { None, Succeeded, AlreadyQuiescing, Contended, WrongState };

    ObserverDiagnosticLease() : mWord(pack(0, Phase::Retired, 0)) {}

    Snapshot snapshot() const { return unpack(mWord.load(std::memory_order_acquire)); }

    // Control calls are nonblocking and can fail on contention. A failed call
    // must not be treated as a successful state transition.
    bool tryStart(std::uint32_t& epoch) {
        auto old = mWord.load(std::memory_order_acquire);
        const auto state = unpack(old);
        if (state.phase != Phase::Retired || state.readers || state.epoch == UINT32_MAX)
            return false;
        const auto next = state.epoch + 1;
        if (!mWord.compare_exchange_strong(old, pack(next, Phase::Active, 0),
                                           std::memory_order_acq_rel, std::memory_order_acquire))
            return false;
        epoch = next;
        return true;
    }

    bool tryAcquire(std::uint32_t epoch) {
        auto old = mWord.load(std::memory_order_acquire);
        const auto state = unpack(old);
        if (!epoch || state.epoch != epoch || state.phase != Phase::Active || state.readers == ReaderMask)
            return false;
        return mWord.compare_exchange_strong(old, pack(epoch, Phase::Active, state.readers + 1),
                                             std::memory_order_acq_rel, std::memory_order_acquire);
    }

    // Exactly one release is required for every successful acquire. A token
    // for an earlier epoch can never release a reader in a later epoch.
    bool release(std::uint32_t epoch) {
        auto old = mWord.load(std::memory_order_acquire);
        for (;;) {
            const auto state = unpack(old);
            if (!epoch || state.epoch != epoch || !state.readers || state.phase == Phase::Retired)
                return false;
            if (mWord.compare_exchange_weak(old, pack(epoch, state.phase, state.readers - 1),
                                            std::memory_order_acq_rel, std::memory_order_acquire))
                return true;
        }
    }

    bool tryQuiesce(std::uint32_t epoch) {
        Snapshot ignored{};
        return tryQuiesceDetailed(epoch, ignored) == QuiesceResult::Succeeded;
    }

    QuiesceResult tryQuiesceDetailed(std::uint32_t epoch, Snapshot& observed) {
        auto old = mWord.load(std::memory_order_acquire);
        const auto state = unpack(old);
        if (!epoch || state.epoch != epoch || state.phase != Phase::Active) {
            observed = state;
            return epoch && state.epoch == epoch && state.phase == Phase::Quiescing
                       ? QuiesceResult::AlreadyQuiescing : QuiesceResult::WrongState;
        }
        if (mWord.compare_exchange_strong(old, pack(epoch, Phase::Quiescing, state.readers),
                                           std::memory_order_acq_rel, std::memory_order_acquire)) {
            observed = {epoch, Phase::Quiescing, state.readers};
            return QuiesceResult::Succeeded;
        }
        observed = unpack(old);
        return QuiesceResult::Contended;
    }

    bool tryRetire(std::uint32_t epoch) {
        auto expected = pack(epoch, Phase::Quiescing, 0);
        return epoch && mWord.compare_exchange_strong(expected, pack(epoch, Phase::Retired, 0),
                                                       std::memory_order_acq_rel, std::memory_order_acquire);
    }

private:
    static constexpr std::uint64_t ReaderMask = (std::uint64_t{1} << 30) - 1;
    static constexpr std::uint64_t pack(std::uint32_t epoch, Phase phase, std::uint32_t readers) {
        return (std::uint64_t{epoch} << 32) | (std::uint64_t{static_cast<std::uint32_t>(phase)} << 30) | readers;
    }
    static Snapshot unpack(std::uint64_t word) {
        return {static_cast<std::uint32_t>(word >> 32), static_cast<Phase>((word >> 30) & 3),
                static_cast<std::uint32_t>(word & ReaderMask)};
    }
    std::atomic<std::uint64_t> mWord;
};
