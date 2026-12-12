#pragma once

#include "compat/Layout.h"
#include "hk/ro/RoUtil.h"

namespace al { class Nerve; }

namespace edit {
inline const compat::Layout* layout = &compat::layout100;
inline const al::Nerve* nativePause = nullptr;
inline bool legacy120 = false;

// Category creation precedes the first update. 120 shares these three
// shifted fields with 130, but has different player constants.
inline void selectLayout() {
    static bool selected = false;
    if (selected)
        return;
    selected = true;
    legacy120 = hk::ro::getMainModule()->isVersion("120");
    layout = legacy120 || compat::isV130() ? &compat::layout130 : &compat::layout100;
}

template <typename T>
T& field(void* object, uint32_t offset) {
    return *reinterpret_cast<T*>(static_cast<unsigned char*>(object) + offset);
}
}  // namespace edit
