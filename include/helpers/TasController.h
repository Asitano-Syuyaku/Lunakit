#pragma once

#include "sead/controller/seadControllerMgr.h"

#include "al/Library/Controller/InputFunction.h"
#include "al/Library/Controller/NpadController.h"

namespace TasController {
using Lookup = sead::ControllerAddon* (*)(const sead::Controller*, sead::ControllerDefine::AddonId, int);
extern Lookup getAddonByOrder;

inline al::NpadController* get(int player) {
    auto* manager = sead::ControllerMgr::instance();
    if (!manager || player < 0 || player > 1)
        return nullptr;
    const int port = al::getPlayerControllerPort(player);
    if (port < 0 || port >= manager->mControllers.size())
        return nullptr;
    auto* controller = manager->getController(port);
    if (!controller || controller->mId != sead::ControllerDefine::cController_Npad)
        return nullptr;
    return static_cast<al::NpadController*>(controller);
}
}  // namespace TasController
