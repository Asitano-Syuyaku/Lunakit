
/*
    - LunaKit Settings -

    This class is all the settings inside the "Settings" category in the top bar menu
    All information here is automatically written to the save file
    This information can be accessed anywhere to use the settings

    Append new settings to defaults to preserve saved indices

    You can access settings by name or index in various different ways depending on the situation
    Read the wiki to learn more! https://github.com/Amethyst-szs/smo-lunakit/wiki/Code-Documentation#settings
*/

#pragma once

#include <array>
#include "devgui/settings/SettingKey.h"

class DevGuiManager;  // Forward declaration (include is in cpp file)

// Each entry is definied as a DevGuiSettingsEntry, containing helper functions
// along with a state, name, and if it should be saved
class DevGuiSettingsEntry {
public:
    constexpr DevGuiSettingsEntry(bool initState, bool isSave, const char* name) {
        mValue = initState;
        mName = name;
        mIsSave = isSave;
    }

    // Save related functions
    bool isAllowSave() { return mIsSave; }

    // Current state/value related functions
    bool isTrue() { return mValue; }

    bool* getValuePtr() { return &mValue; }

    // Name related functions
    constexpr const char* getName() const { return mName; }

private:
    bool mValue = false;
    bool mIsSave = true;
    const char* mName = nullptr;
};

// Main class holding all settings
class DevGuiSettings {
    // Save keys are positional. Keep registration order stable.
    static constexpr auto defaults = std::to_array<DevGuiSettingsEntry>({
        {false, false, "Noclip"},
        {false, true, "No Damage"},
        {false, true, "Infinite Cap Bounce"},
        {false, true, "Clear Wall Jump Limits"},
        {false, true, "Button Motion Roll"},
        {false, true, "Disable Kingdom Moon Lock"},
        {false, true, "Always Allow Checkpoints"},
        {false, true, "Always Manually Skip Cutscenes"},
        {false, true, "Allow Loading Current File"},
        {true, true, "Autosave"},
        {true, true, "Display HUD"},
        {true, true, "Play Music"},
    });

public:
    enum class RescuePlace { Off, Slot, Entry, Ground };
    RescuePlace rescuePlace = RescuePlace::Off;
    bool rescueReload = false;
    bool rescueDuringTas = false;
    // The default seed makes the water surface flat and invisible.
    bool fixOceanWaveSeed = false;
    unsigned oceanWaveSeed = 4473966;
    bool fixLeafWind = false;
    unsigned leafWindSeed = 0;

    using Key = SettingKey<defaults>;

    DevGuiSettings(DevGuiManager* parent);

    DevGuiSettingsEntry* getSettingEntry(int idx) { return &mSettings[idx]; }

    int getTotalSettings() { return mSettings.size(); }

    // Access SettingsEntry by the setting name
    bool getStateByName(Key key) { return mSettings[key.index].isTrue(); }

    // Access SettingsEntry by index in settings list
    bool getStateByIdx(int idx) { return mSettings[idx].isTrue(); }

    bool* getStatePtrByIdx(int idx) { return mSettings[idx].getValuePtr(); }

private:
    std::array<DevGuiSettingsEntry, defaults.size()> mSettings = defaults;
};
