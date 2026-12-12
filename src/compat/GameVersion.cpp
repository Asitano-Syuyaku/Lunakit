#include "compat/GameVersion.h"
#include "hk/ro/RoUtil.h"

namespace compat {
namespace {
constexpr uint8_t id100[] = {
    0x3c, 0xa1, 0x2d, 0xfa, 0xaf, 0x9c, 0x82, 0xda,
    0x6, 0x4d, 0x16, 0x98, 0xdf, 0x79, 0xcd, 0xa1,
};
constexpr uint8_t id130[] = {
    0xb4, 0x24, 0xbe, 0x15, 0xa, 0x8e, 0x7d, 0x78,
    0x70, 0x1c, 0xbe, 0x7a, 0x43, 0x9d, 0x9e, 0xbf,
};
GameVersion current = GameVersion::Unknown;
}

GameVersion detectGameVersion() {
    // sail sets the version name only after matching the build ID in VersionList.sym.
    const auto* main = hk::ro::getMainModule();
    if (!main || !main->getBuildId() || main->getVersionIndex() < 0)
        return current = GameVersion::Unknown;
    if (main->isVersion("100") && !__builtin_memcmp(main->getBuildId(), id100, sizeof(id100)))
        return current = GameVersion::V100;
    if (main->isVersion("130") && !__builtin_memcmp(main->getBuildId(), id130, sizeof(id130)))
        return current = GameVersion::V130;
    return current = GameVersion::Unknown;
}

GameVersion gameVersion() {
    return current;
}
} // namespace compat
