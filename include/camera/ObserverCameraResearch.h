#pragma once

namespace al { class Scene; class CameraTicket; }

namespace ObserverCameraResearch {
// UI thread only: enqueue; never retain or dereference scene on that thread.
bool requestCloneTest(const al::Scene* scene);
bool requestPrivateCloneTest(const al::Scene* scene);
// Scene update thread only.
void resetForScene(al::Scene* scene);
void runCloneTest(al::Scene* scene);
void runPrivateCloneTest(al::Scene* scene);
// Call only with the current live scene on its update thread, after scene initialization.
al::CameraTicket* getPreparedClone(al::Scene* scene);
al::CameraTicket* getPreparedPrivateClone(al::Scene* scene);
}
