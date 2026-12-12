#pragma once
#include <cstdint>
#include <cmath>
#include <cstring>

namespace al { class LiveActor; }

namespace ObserverCamera {
struct ClipSite {
    uint32_t offset, original, remove;
};
inline constexpr ClipSite clip100{0x90db6c, 0x97fe17c6, 0x893a84};
inline constexpr ClipSite clip130{0x67f8d4, 0x97fe4413, 0x610920};

// LiveActor::endClipped calls these with x0 = actor after checking model visibility.
struct AddSite { uint32_t call, target; };
inline constexpr AddSite add100{0x90dc9c, 0x893a54};
inline constexpr AddSite add130{0x67fa04, 0x6108e0};

struct ClipFrustum {
    float planes[6][4];

    // Extract normalized world-space planes from the expanded observer P * V.
    bool build(const float (&view)[3][4], const float (&projection)[4][4]) {
        for (unsigned i = 0; i < 6; ++i) {
            auto& p = planes[i];
            const float sign = i & 1 ? -1.f : 1.f;
            for (unsigned j = 0; j < 4; ++j) {
                p[j] = 0;
                for (unsigned k = 0; k < 4; ++k)
                    p[j] += (projection[3][k] + sign * projection[i/2][k]) *
                            (k == 3 ? float(j == 3) : view[k][j]);
            }
            float length = std::sqrt(p[0]*p[0] + p[1]*p[1] + p[2]*p[2]);
            if (!(length > 0) || !std::isfinite(length)) return false;
            for (float& v : p) {
                v /= length;
                if (!std::isfinite(v)) return false;
            }
        }
        return true;
    }

    bool intersects(float x, float y, float z, float radius) const {
        for (const auto& p : planes)
            if (p[0]*x + p[1]*y + p[2]*z + p[3] < -radius) return false;
        return true;
    }
};

inline unsigned clipHash(const void* ptr) {
    auto key = uint32_t(reinterpret_cast<uintptr_t>(ptr) >> 3) * 2654435769u;
    return key ^ (key >> 16);
}

// ClippingActorHolder::registerActor (841158/5b8e30) increments holder+4.
// The same Info moves between the four lists without changing that count.
// Only advance() walks lists. A miss (including a synchronized subactor)
// never starts a scan, and full buckets fall back to the default sphere.
template<class Info, unsigned Buckets = 4096>
class SphereIndex {
    static constexpr unsigned ways = 8;
    const Info* entries[Buckets][ways]{};
    uint8_t sizes[Buckets]{};
    const void* holder = nullptr;
    int registered = 0, cursor = 0;
    unsigned list = 0; // idle, or one of the four pointer slots at +8..+32

    template<class T>
    static T read(const void* base, unsigned offset) {
        T value;
        std::memcpy(&value, static_cast<const unsigned char*>(base) + offset, sizeof(T));
        return value;
    }

    void insert(const Info* info) {
        if (!info || !info->mLiveActor) return;
        const auto b = clipHash(info->mLiveActor) % Buckets;
        for (unsigned i = 0; i < sizes[b]; ++i) {
            if (entries[b][i]->mLiveActor == info->mLiveActor) {
                entries[b][i] = info;
                return;
            }
        }
        if (sizes[b] < ways) entries[b][sizes[b]++] = info;
    }

public:
    bool owns(const void* current) const { return current && current == holder; }

    void clear() {
        if (holder) std::memset(sizes, 0, sizeof(sizes));
        holder = nullptr;
        registered = cursor = 0;
        list = 0;
    }

    void advance(const void* current, unsigned budget) {
        const int total = current ? read<int>(current, 4) : 0;
        if (holder != current || total < registered) {
            clear();
            holder = current;
        }
        if (total <= 0 || total > read<int>(holder, 0)) return;
        // Finish a pass before accepting another registration count. Re-read
        // list sizes and data pointers because actors can move between steps.
        if (!list) {
            if (registered == total) return;
            registered = total;
            list = 1;
        }
        while (budget && list) {
            const auto* array = read<const void*>(holder, list * 8);
            if (array) {
                const int size = read<int>(array, 4);
                auto* data = read<const Info* const*>(array, 8);
                if (data && size <= total && size <= read<int>(array, 0)) {
                    while (budget && cursor < size) {
                        insert(data[cursor++]);
                        --budget;
                    }
                    if (cursor < size) return;
                }
            }
            if (++list > 4) list = 0;
            cursor = 0;
        }
    }

    const Info* find(const void* actor) const {
        const auto b = clipHash(actor) % Buckets;
        for (unsigned i = 0; i < sizes[b]; ++i)
            if (entries[b][i]->mLiveActor == actor) return entries[b][i];
        return nullptr;
    }
};

template <class Actor, unsigned Capacity>
class ClipRecords {
    // One-based hash chains into a dense array. Moving the tail into a hole
    // keeps the round-robin sweep proportional to live records.
    struct Record { Actor* actor; unsigned next; bool drawn; };
    Record records[Capacity]{};
    unsigned heads[Capacity]{};
    unsigned count = 0, cursor = 0;

    // Refuse a ninth collision at insertion. Erasing a known member and
    // moving the tail can therefore always find their links in eight probes.
    unsigned* link(Actor* actor) {
        auto* slot = &heads[clipHash(actor) % Capacity];
        for (unsigned i = 0; i < 8; ++i) {
            if (!*slot || records[*slot-1].actor == actor) return slot;
            slot = &records[*slot-1].next;
        }
        return nullptr;
    }

    void erase(unsigned i) {
        *link(records[i].actor) = records[i].next;
        if (i != --count) {
            *link(records[count].actor) = i+1;
            records[i] = records[count];
        }
    }

public:
    bool retain(Actor* actor, bool drawn) {
        auto* slot = link(actor);
        if (!slot) return false;
        if (*slot) {
            // endClipped and another startClipped can occur between sweeps.
            records[*slot-1].drawn = drawn;
            return true;
        }
        if (count == Capacity) return false;
        records[count++] = {actor, 0, drawn};
        *slot = count;
        return true;
    }

    template<class Visible>
    void update(unsigned budget, unsigned requests, Visible visible, void (*add)(Actor*), void (*remove)(Actor*)) {
        if (budget > count) budget = count;
        // ExecuteRequestKeeper::request scans both pending queues linearly.
        // Stop at the request limit and resume at the next record next time.
        while (requests && budget--) {
            if (cursor >= count) cursor = 0;
            auto& r = records[cursor];
            const auto* flags = r.actor->getFlags();
            if (!flags->isClipped || flags->isDead) {
                erase(cursor);
                continue;
            }
            const bool draw = !flags->isModelHidden && visible(r.actor);
            if (draw != r.drawn) {
                (draw ? add : remove)(r.actor);
                r.drawn = draw;
                --requests;
            }
            ++cursor;
        }
    }

    void clear() {
        if (count) for (auto& head : heads) head = 0;
        count = cursor = 0;
    }

    void restore(void (*remove)(Actor*)) {
        for (unsigned i = 0; i < count; ++i) {
            const auto& r = records[i];
            if (!r.drawn) continue;
            const auto* flags = r.actor->getFlags();
            if (flags->isClipped && !flags->isDead && !flags->isModelHidden)
                remove(r.actor);
        }
        clear();
    }
};

using RemoveDraw = void (*)(al::LiveActor*);
extern RemoveDraw originalRemoveDraw, originalAddDraw;
void onClipDraw(al::LiveActor* actor);
}
