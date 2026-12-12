#pragma once
#include <cstdint>

namespace al { class LiveActor; }

namespace ObserverCamera {
struct ClipSite {
    uint32_t offset, original, remove;
};
inline constexpr ClipSite clip100{0x90db6c, 0x97fe17c6, 0x893a84};
inline constexpr ClipSite clip130{0x67f8d4, 0x97fe4413, 0x610920};

template <class Actor, unsigned Capacity>
class ClipRecords {
    Actor* actors[Capacity]{};
    unsigned count = 0;

public:
    bool retain(Actor* actor) {
        for (unsigned i = 0; i < count; ++i)
            if (actors[i] == actor) return true;
        if (count == Capacity) return false;
        actors[count++] = actor;
        return true;
    }

    void clear() { count = 0; }

    void restore(void (*remove)(Actor*)) {
        for (unsigned i = 0; i < count; ++i) {
            const auto* flags = actors[i]->getFlags();
            if (flags->isClipped && !flags->isDead && !flags->isModelHidden)
                remove(actors[i]);
        }
        clear();
    }
};

using RemoveDraw = void (*)(al::LiveActor*);
extern RemoveDraw originalRemoveDraw;
void onClipDraw(al::LiveActor* actor);
}
