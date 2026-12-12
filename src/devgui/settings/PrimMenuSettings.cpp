#include "devgui/settings/PrimMenuSettings.h"

#include "logger/Logger.hpp"

PrimMenuSettings::PrimMenuSettings(DevGuiManager*) {
    Logger::log("Starting primitive settings constructor\n");
    Logger::log("   Completed primitive settings constructor with %i items\n", getTotalSettings());
}

int PrimMenuSettings::getTotalSettingsInCat(PrimMenuCategories cat) {
    if (static_cast<unsigned>(cat) >= PrimMenuCat_TOTALSIZE)
        return 0;
    return offsets[cat + 1] - offsets[cat];
}

PrimMenuEntry* PrimMenuSettings::getSettingEntryInCat(int idx, PrimMenuCategories cat) {
    if (idx < 0 || idx >= getTotalSettingsInCat(cat))
        return nullptr;
    return &mSettings[offsets[cat] + idx];
}
