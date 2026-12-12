#pragma once
#include <new>

namespace rewindTas {
constexpr unsigned back(unsigned frame, unsigned delta) {
    return frame > delta ? frame - delta : 0;
}

// Module BSS, independent of both the game's heaps and the GUI/recording
// allocator. Most saves are ~112 KiB. Larger ones can span multiple pages.
template<unsigned Pages, unsigned PageSize = 64 * 1024>
class Storage {
public:
    static constexpr unsigned capacity = Pages * PageSize;
    void* tryAlloc(unsigned bytes, unsigned alignment) {
        if (!bytes || bytes > capacity || alignment > 8)
            return nullptr;
        const unsigned need = (bytes + PageSize - 1) / PageSize;
        unsigned run = 0;
        for (unsigned i = 0; i < Pages; ++i) {
            run = used[i] ? 0 : run + 1;
            if (run == need) {
                const unsigned first = i + 1 - need;
                for (unsigned j = first; j <= i; ++j)
                    used[j] = i + 1 - j;
                return data + first * PageSize;
            }
        }
        return nullptr;
    }
    void free(void* ptr) {
        const unsigned first = (static_cast<unsigned char*>(ptr) - data) / PageSize;
        const unsigned end = first + used[first];
        for (unsigned i = first; i < end; ++i)
            used[i] = 0;
    }
private:
    static_assert(PageSize % 8 == 0);
    unsigned used[Pages]{};
    alignas(8) unsigned char data[capacity];
};

// One allocation per entry, with packed BYAML immediately after the state.
// The list is newest first. No storage or scans per tick.
template<class State, unsigned Limit>
class Checkpoints {
public:
    struct Entry {
        Entry* next;
        unsigned frame, bytes;
        State state;
        unsigned char* data() { return reinterpret_cast<unsigned char*>(this + 1); }
    };

    static constexpr unsigned maxPayload = Limit - sizeof(Entry);

    Entry* atOrBefore(unsigned frame) const {
        auto* p = head;
        while (p && p->frame > frame)
            p = p->next;
        return p;
    }

    Entry* after(unsigned frame) const {
        auto* p = head;
        if (!p || p->frame <= frame)
            return nullptr;
        while (p->next && p->next->frame > frame)
            p = p->next;
        return p;
    }

    unsigned evictedThrough() const { return lastEvicted; }

    template<class Heap>
    void clear(Heap* heap) {
        while (head)
            remove(heap, head);
        lastEvicted = 0;
    }

    template<class Heap>
    bool evict(Heap* heap) {
        auto** p = &head;
        if (!*p || !(*p)->frame)
            return false;
        while ((*p)->next && (*p)->next->frame)
            p = &(*p)->next;
        lastEvicted = (*p)->frame;
        remove(heap, *p);
        return true;
    }

    template<class Heap>
    Entry* allocate(Heap* heap, unsigned frame, unsigned payload) {
        static_assert(sizeof(Entry) <= Limit);
        // Replaying a boundary must never truncate the original route.
        if ((head && frame <= head->frame) || payload > maxPayload)
            return nullptr;
        const unsigned size = sizeof(Entry) + payload;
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
    unsigned lastEvicted = 0;
};
}
