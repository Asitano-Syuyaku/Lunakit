#pragma once

#include "camera/ObserverSceneTrace.h"
#include <cstdint>

namespace al { class Scene; class CameraTicket; }

namespace ObserverCameraResearch {
// UI thread only: enqueue; never retain or dereference scene on that thread.
bool requestCloneTest(const al::Scene* scene);
bool requestPrivateCloneTest(const al::Scene* scene);
bool requestPrivateCollisionCloneTest(const al::Scene* scene);
// Called during stage initialization; it may run on an initialization thread.
void resetForScene(al::Scene* scene);
// Scene update thread only.
void runCloneTest(al::Scene* scene);
void runPrivateCloneTest(al::Scene* scene);
void runPrivateCollisionCloneTest(al::Scene* scene);
// Call only with the current live scene on its update thread, after scene initialization.
al::CameraTicket* getPreparedClone(al::Scene* scene);
al::CameraTicket* getPreparedPrivateClone(al::Scene* scene);
al::CameraTicket* getPreparedPrivateCollisionClone(al::Scene* scene);
using SceneTrace = ObserverSceneTrace<128>;
// Any thread; records the pointer value only and never dereferences scene.
bool traceSceneEnabled();
void traceScene(SceneTrace::Event event, const void* scene, bool stopAfter = false);
// Diagnostic only; returns zero if no dummy reader was acquired.
std::uint32_t beginDummyReader(const void* scene);
void endDummyReader(const void* scene, std::uint32_t epoch);
std::uint64_t beginPhaseFrame(const void* scene);
void endPhaseFrame(const void* scene, std::uint64_t frame);
}
