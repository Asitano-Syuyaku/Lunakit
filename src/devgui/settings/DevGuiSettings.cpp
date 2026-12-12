#include "devgui/settings/DevGuiSettings.h"

#include "logger/Logger.hpp"

DevGuiSettings::DevGuiSettings(DevGuiManager*) {
    Logger::log("Starting settings menu constructor\n");
    for (auto& entry : mSettings)
        Logger::log("   Constructing %s - Enabled by Default: %s - Is Save: %s\n", entry.getName(),
                    entry.isTrue() ? "true" : "false", entry.isAllowSave() ? "true" : "false");
    Logger::log("   Created %i settings\n", getTotalSettings());
}
