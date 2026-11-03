#pragma once

#include "camera/ObserverDrawCopy.h"
#include <cstdint>

namespace al { class Scene; class SceneCameraInfo; class CameraPoseUpdater; }

namespace ObserverCamera {
struct Draw {
    al::SceneCameraInfo* sceneInfo = nullptr;
    al::CameraPoseUpdater* updater = nullptr;
    ObserverDrawPose pose{};
};
bool enabled();
void setEnabled(bool value);
float sensitivity();
void setSensitivity(float value);
const char* statusText();
void resetScene();
void update(al::Scene* scene);
bool prepareDraw(Draw& result);
}
