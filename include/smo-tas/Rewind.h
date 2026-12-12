#pragma once

namespace rewindTas {
constexpr unsigned back(unsigned frame, unsigned delta) {
    return frame > delta ? frame - delta : 0;
}

template<class State>
struct History {
    static constexpr unsigned capacity = 300;
    State frames[capacity];
    unsigned next = 0;
    unsigned count = 0;

    void push(const State& state) {
        frames[next] = state;
        next = (next + 1) % capacity;
        if (count < capacity)
            ++count;
    }

    const State* rewindSecond() {
        // The newest sample represents the current frame. Drop the abandoned future.
        if (count <= 60)
            return nullptr;
        next = (next + capacity - 60) % capacity;
        count -= 60;
        return &frames[(next + capacity - 1) % capacity];
    }
};
}
