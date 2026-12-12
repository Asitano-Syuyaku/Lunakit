#pragma once

#include "hk/ro/RoUtil.h"

namespace TasRandom {
// al::getRandom(int) loads GlobalRandom::sInstance via the GOT and passes
// *sInstance to Random::getU32. The singleton may change during a reload.
inline uintptr_t base;
inline const uintptr_t* const* slot;

inline void init(bool v130) {
    base = hk::ro::getMainModule()->text().start();
    slot = reinterpret_cast<const uintptr_t* const*>(base + (v130 ? 0x136aad8 : 0x1e5b258));
}

inline void* state() {
    return slot && *slot ? reinterpret_cast<void*>(**slot) : nullptr;
}
} // namespace TasRandom
