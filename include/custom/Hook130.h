#pragma once

#include "compat/PatchSites.h"
#include "hk/ro/RoUtil.h"

namespace lunakit::detail {
inline bool checkSites(unsigned first, unsigned last) {
    const auto text = hk::ro::getMainModule()->text();
    for (unsigned line = first; line <= last; ++line) {
        const auto& site = compat::patchSites[line - 2];
        const auto offset = site.offset130;
        const bool pair = site.kind == compat::Kind::Pair;
        if (!offset || offset % 4 || offset + (pair ? 8 : 4) > text.size())
            return false;
        const auto* words = reinterpret_cast<const uint32_t*>(text.start() + offset);
        if (words[0] != site.original130 || (pair && words[1] != site.secondOriginal))
            return false;
    }
    return true;
}

template <class Hook>
bool hookAt(unsigned line, Hook& hook) {
    return hook.installAtOffset(hk::ro::getMainModule(), compat::patchSites[line - 2].offset130).succeeded();
}

bool installServer130();
bool installActor130();
bool installLists130();
bool installDrawer130();
}  // namespace lunakit::detail
