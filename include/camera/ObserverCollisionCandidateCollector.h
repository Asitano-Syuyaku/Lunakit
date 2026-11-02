#pragma once

#include <prim/seadDelegate.h>

#include <cstddef>

namespace al { class CollisionParts; }

// Bounded, non-owning callback storage for a future synchronous Octree search.
// This class neither searches nor dereferences parts. It is not thread-safe;
// its owner must ensure the search, all readers and the parts' lifetimes are
// synchronized with scene destruction. Never expose a partial/failed search.
template <std::size_t Capacity>
class ObserverCollisionCandidateCollector final : public sead::IDelegate1<al::CollisionParts*> {
    static_assert(Capacity > 0, "candidate storage must not be empty");

public:
    enum class State { Empty, Collecting, Ready, Failed };

    ObserverCollisionCandidateCollector() = default;
    ObserverCollisionCandidateCollector(const ObserverCollisionCandidateCollector&) = delete;
    ObserverCollisionCandidateCollector& operator=(const ObserverCollisionCandidateCollector&) = delete;

    bool begin() {
        if (mState != State::Empty)
            return false;
        mState = State::Collecting;
        return true;
    }

    void invoke(al::CollisionParts* part) override {
        if (mState != State::Collecting)
            return;
        if (!part || mCount == Capacity) {
            mState = State::Failed;
            return;
        }
        mParts[mCount++] = part;
    }

    bool finish() {
        if (mState != State::Collecting)
            return false;
        mState = State::Ready;
        return true;
    }

    State state() const { return mState; }
    std::size_t count() const { return mState == State::Ready ? mCount : 0; }
    al::CollisionParts* const* parts() const { return mState == State::Ready ? mParts : nullptr; }

    // Call only after the search and every reader have stopped using the array.
    void invalidate() {
        for (std::size_t i = 0; i < mCount; ++i)
            mParts[i] = nullptr;
        mCount = 0;
        mState = State::Empty;
    }

private:
    al::CollisionParts* mParts[Capacity]{};
    std::size_t mCount = 0;
    State mState = State::Empty;
};
