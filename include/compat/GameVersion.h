#pragma once

#include <cstdint>

// Which SMO executable LunaKit is running against. Decided once at boot,
// before any hook or patch is installed, and never changed afterwards.
namespace compat {

enum class GameVersion : uint8_t {
    Unknown,
    V100,
    V130,
};

// Detects the running version from the main module. Call once from hkMain.
GameVersion detectGameVersion();

// The version decided at boot. Unknown until detectGameVersion() has run.
GameVersion gameVersion();

inline bool isV100() { return gameVersion() == GameVersion::V100; }
inline bool isV130() { return gameVersion() == GameVersion::V130; }

} // namespace compat
