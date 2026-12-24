#pragma once

namespace al { class Scene; }

namespace FallRescue {
[[nodiscard]] bool install();
void sceneInit(al::Scene* scene);
bool begin(al::Scene* scene);
void end(al::Scene* scene);
bool deadFloor(const void* actor, bool noDamage);
}
