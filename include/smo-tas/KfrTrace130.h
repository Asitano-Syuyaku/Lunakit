#pragma once

#include "hk/types.h"

namespace lunakit {
// Installs the KFRCascade5 collider trace hooks on SMO 1.3.0.
// Returns a bit mask of the hooks that were installed (0 = none).
u32 installKfrTrace130();
void pollKfrTrace(const volatile f32* pos, const volatile f32* vel, f32 angle, const void* player);
}  // namespace lunakit
