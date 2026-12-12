#pragma once
#include <new>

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

// One LunaKit allocation per entry, including the packed BYAML immediately
// after the state. The list is newest first. No storage or scans per tick.
template<class State, unsigned Limit>
class Checkpoints {
public:
    struct Entry {
        Entry* next;
        unsigned frame, bytes;
        State state;
        unsigned char* data() { return reinterpret_cast<unsigned char*>(this + 1); }
    };

    Entry* atOrBefore(unsigned frame) const {
        auto* p = head;
        while (p && p->frame > frame)
            p = p->next;
        return p;
    }

    template<class Heap>
    void clear(Heap* heap) {
        while (head)
            remove(heap, head);
    }

    template<class Heap>
    bool evict(Heap* heap) {
        auto** p = &head;
        if (!*p || !(*p)->frame)
            return false;
        while ((*p)->next && (*p)->next->frame)
            p = &(*p)->next;
        remove(heap, *p);
        return true;
    }

    template<class Heap>
    Entry* allocate(Heap* heap, unsigned frame, unsigned payload) {
        static_assert(sizeof(Entry) <= Limit);
        if ((!frame && head) || payload > Limit - sizeof(Entry))
            return nullptr;
        const unsigned size = sizeof(Entry) + payload;
        // A newly reached boundary replaces any superseded future branch.
        while (head && head->frame >= frame)
            remove(heap, head);
        do {
            if (size <= Limit - bytes) {
                if (void* ptr = heap->tryAlloc(size, alignof(Entry))) {
                    bytes += size;
                    return head = new (ptr) Entry{head, frame, size, {}};
                }
            }
        } while (evict(heap));
        return nullptr;
    }

    template<class Heap>
    void discardNewest(Heap* heap) { remove(heap, head); }

private:
    template<class Heap>
    void remove(Heap* heap, Entry*& entry) {
        auto* old = entry;
        entry = old->next;
        bytes -= old->bytes;
        old->~Entry();
        heap->free(old);
    }

    Entry* head = nullptr;
    unsigned bytes = 0;
};
}
