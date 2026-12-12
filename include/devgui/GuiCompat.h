#pragma once

#include "compat/v130/Reimpl.h"

namespace gui {
void initBindings(bool v130);
extern decltype(&compat::v130::findStateInfo) findStateInfo;
extern decltype(&compat::v130::getSceneResourceHeap) sceneHeap;
extern decltype(&compat::v130::setMoveGoingStart) railStart;
extern decltype(&compat::v130::setMoveGoingEnd) railEnd;
extern decltype(&compat::v130::getFar) farPlane;
extern decltype(&compat::v130::judgeInArea) inArea;
extern void (*initRadar)(void*);
extern compat::v130::LayoutToWorld screenToWorld;
}  // namespace gui
