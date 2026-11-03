#pragma once
#include <cstddef>
#include <cstdint>

// Scene-thread-owned table; its owner clears it when the scene generation changes.
template <typename Clone, std::size_t Capacity = 8>
class ObserverCloneRegistry {
public:
    struct Entry { std::uintptr_t ticket = 0; Clone clone{}; bool failed = false; };
    void clear() { for (auto& entry : mEntries) entry = {}; mSize = 0; }
    Entry* find(std::uintptr_t ticket) {
        if (!ticket) return nullptr;
        for (std::size_t i = 0; i < mSize; ++i)
            if (mEntries[i].ticket == ticket) return &mEntries[i];
        return nullptr;
    }
    Entry* reserve(std::uintptr_t ticket) {
        if (!ticket || find(ticket) || mSize == Capacity) return nullptr;
        auto& result = mEntries[mSize++];
        result.ticket = ticket;
        result.failed = true; // a failed or interrupted attempt is never retried in this scene
        return &result;
    }
    Entry* usable(std::uintptr_t ticket) {
        auto* entry = find(ticket);
        return entry && !entry->failed ? entry : nullptr;
    }
    std::size_t size() const { return mSize; }
    template <typename Func> void forEach(Func fn) {
        for (std::size_t i = 0; i < mSize; ++i) fn(mEntries[i]);
    }
private:
    Entry mEntries[Capacity]{};
    std::size_t mSize = 0;
};
