#pragma once

namespace al { class Scene; }

namespace ObserverCameraResearch {
// UI thread only: enqueue; never retain or dereference scene on that thread.
bool requestCloneTest(const al::Scene* scene);
// Scene update thread only.
void resetForScene();
void runCloneTest(al::Scene* scene);
}
