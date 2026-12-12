#pragma once

#include "compat/Layout.h"
#include "hk/ro/RoUtil.h"

namespace al { class Nerve; }

namespace edit {
inline const compat::Layout* layout = &compat::layout100;
inline const al::Nerve* nativePause = nullptr;
// PlayerConst fields from about +0x94 onward sit one float later on 1.2.0 and
// 1.3.0 (1.3.0 has one more getter; all 129 getters in +0x200..+0x400 match
// their 1.0.0 types only when shifted by 4). The jump and speed editors write
// those fields, so both versions take the shifted path.
inline bool legacy120 = false;

// Category creation precedes the first update.
inline void selectLayout() {
    static bool selected = false;
    if (selected)
        return;
    selected = true;
    legacy120 = hk::ro::getMainModule()->isVersion("120") || compat::isV130();
    layout = legacy120 || compat::isV130() ? &compat::layout130 : &compat::layout100;
}

template <typename T>
T& field(void* object, uint32_t offset) {
    return *reinterpret_cast<T*>(static_cast<unsigned char*>(object) + offset);
}
}  // namespace edit
