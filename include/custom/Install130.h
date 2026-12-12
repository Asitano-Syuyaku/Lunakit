#pragma once

namespace lunakit {
// Call once before the first scene, in place of the two al::Custom* installers.
[[nodiscard]] bool installCollisionAndExecute130();
}
