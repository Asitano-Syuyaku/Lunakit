#pragma once
#include <cstdint>
#include <cmath>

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

template <class Actor, unsigned Capacity>
class ClipRecords {
    // One-based hash chains into a dense array. Moving the tail into a hole
    // keeps the round-robin sweep proportional to live records.
    struct Record { Actor* actor; unsigned next; bool drawn; };
    Record records[Capacity]{};
    unsigned heads[Capacity]{};
    unsigned count = 0, cursor = 0;

    unsigned& link(Actor* actor) {
        auto* slot = &heads[clipHash(actor) % Capacity];
        while (*slot && records[*slot-1].actor != actor)
            slot = &records[*slot-1].next;
        return *slot;
    }

    void erase(unsigned i) {
        link(records[i].actor) = records[i].next;
        if (i != --count) {
            link(records[count].actor) = i+1;
            records[i] = records[count];
        }
    }

public:
    bool retain(Actor* actor, bool drawn) {
        auto& slot = link(actor);
        if (slot) {
            // endClipped and another startClipped can occur between sweeps.
            records[slot-1].drawn = drawn;
            return true;
        }
        if (count == Capacity) return false;
        records[count++] = {actor, 0, drawn};
        slot = count;
        return true;
    }

    template<class Visible>
    void update(unsigned budget, Visible visible, void (*add)(Actor*), void (*remove)(Actor*)) {
        if (budget > count) budget = count;
        while (budget--) {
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
