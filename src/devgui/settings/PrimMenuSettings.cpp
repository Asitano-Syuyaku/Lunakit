#include "devgui/settings/PrimMenuSettings.h"

#include "logger/Logger.hpp"

PrimMenuSettings::PrimMenuSettings(DevGuiManager*) {
    Logger::log("Starting primitive settings constructor\n");
    Logger::log("   Completed primitive settings constructor with %i items\n", getTotalSettings());
}

int PrimMenuSettings::getTotalSettingsInCat(PrimMenuCategories cat) {
    int total = 0;

    for (int i = 0; i < mSettings.size(); i++)
        if (mSettings[i].getCategory() == cat)
            total++;

    return total;
}

PrimMenuEntry* PrimMenuSettings::getSettingEntryInCat(int idx, PrimMenuCategories cat) {
    int catIdx = 0;

    for (int i = 0; i < mSettings.size(); i++) {
        if (mSettings[i].getCategory() != cat)
            continue;

        if (catIdx == idx)
            return &mSettings[i];

        catIdx++;
    }

    return nullptr;
}
