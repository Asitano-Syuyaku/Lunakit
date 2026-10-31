// Compile for the Switch target when changing ReplayFrame or the comparison tool.
#include "ghost/ReplayFrame.h"
#include <cstddef>

static_assert(sizeof(ReplayFrame) == 104);
static_assert(offsetof(ReplayFrame, playerAnim) == 0);
static_assert(offsetof(ReplayFrame, capAnim) == 2);
static_assert(offsetof(ReplayFrame, blendWeights) == 4);
static_assert(offsetof(ReplayFrame, pTrans) == 28);
static_assert(offsetof(ReplayFrame, pRotation) == 40);
static_assert(offsetof(ReplayFrame, cTrans) == 56);
static_assert(offsetof(ReplayFrame, cRotation) == 68);
static_assert(offsetof(ReplayFrame, cJoint) == 84);
static_assert(offsetof(ReplayFrame, cSkew) == 96);
static_assert(offsetof(ReplayFrame, isCapVisible) == 100);
static_assert(offsetof(ReplayFrame, is2D) == 101);
static_assert(offsetof(ReplayFrame, isHack) == 102);
