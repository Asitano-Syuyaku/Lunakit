#pragma once

#include <array>
#include "devgui/settings/SettingKey.h"

class DevGuiManager;  // Forward declaration (include is in cpp file)

enum PrimMenuCategories {
    PrimMenuCat_NONE,
    PrimMenuCat_PLAYER,
    PrimMenuCat_TRIANGLE,
    PrimMenuCat_AREA,
    PrimMenuCat_HITSENSOR,
    PrimMenuCat_TOTALSIZE
};

class PrimMenuEntry {
public:
    constexpr PrimMenuEntry(bool initState, const char* name, PrimMenuCategories category, bool dependency) {
        mValue = initState;
        mName = name;
        mCategory = category;
        mIsDependent = dependency;
    }

    // Current state/value related functions
    bool isTrue() { return mValue; }

    bool* getValuePtr() { return &mValue; }

    void toggleValue() { mValue = !mValue; }

    // Name related functions
    constexpr const char* getName() const { return mName; }

    constexpr PrimMenuCategories getCategory() const { return mCategory; }

    bool isDependent() { return mIsDependent; }

private:
    bool mValue = false;
    bool mIsDependent = false;
    PrimMenuCategories mCategory = PrimMenuCat_NONE;
    const char* mName = nullptr;
};

// Main class holding all settings
class PrimMenuSettings {
    // Save keys are positional. Keep registration order stable.
    static constexpr auto defaults = std::to_array<PrimMenuEntry>({
        {false, "Is Enabled", PrimMenuCat_NONE, false},
        {false, "Player Axis", PrimMenuCat_PLAYER, false},
        {false, "World Axis", PrimMenuCat_PLAYER, false},
        {false, "Player Front", PrimMenuCat_PLAYER, false},
        {false, "Player Velocity (XZ)", PrimMenuCat_PLAYER, false},
        {false, "Player Velocity (XYZ)", PrimMenuCat_PLAYER, false},
        {false, "Cappy Info", PrimMenuCat_PLAYER, false},
        {false, "Assist Bubble", PrimMenuCat_PLAYER, false},
        {false, "Collision", PrimMenuCat_TRIANGLE, false},
        {false, "Areas", PrimMenuCat_AREA, false},
        {false, "DeathArea", PrimMenuCat_AREA, true},
        {false, "RecoveryArea", PrimMenuCat_AREA, true},
        {false, "CameraArea", PrimMenuCat_AREA, true},
        {false, "ChangeStageArea", PrimMenuCat_AREA, true},
        {false, "WarpArea", PrimMenuCat_AREA, true},
        {false, "WorldEndBorderArea", PrimMenuCat_AREA, true},
        {false, "WaterArea", PrimMenuCat_AREA, true},
        {false, "2DMoveArea", PrimMenuCat_AREA, true},
        {false, "CameraArea2D", PrimMenuCat_AREA, true},
        {false, "SnapMoveArea", PrimMenuCat_AREA, true},
        {false, "Draw Sensors", PrimMenuCat_HITSENSOR, false},
        {false, "Attack", PrimMenuCat_HITSENSOR, true},
        {false, "Eye", PrimMenuCat_HITSENSOR, true},
        {false, "NPC", PrimMenuCat_HITSENSOR, true},
        {false, "Trample", PrimMenuCat_HITSENSOR, true},
        {false, "Bind", PrimMenuCat_HITSENSOR, true},
        {false, "Enemy Body", PrimMenuCat_HITSENSOR, true},
        {false, "Map Obj", PrimMenuCat_HITSENSOR, true},
        {false, "Player All", PrimMenuCat_HITSENSOR, true},
        {false, "Hold Obj", PrimMenuCat_HITSENSOR, true},
        {false, "Misc", PrimMenuCat_HITSENSOR, true},
    });

public:
    using Key = SettingKey<defaults>;

    PrimMenuSettings(DevGuiManager* parent);

    PrimMenuEntry* getSettingEntry(int idx) { return &mSettings[idx]; }

    PrimMenuEntry* getSettingEntryInCat(int idx, PrimMenuCategories cat);
    PrimMenuEntry* getSettingEntryByName(Key key) { return &mSettings[key.index]; }

    int getTotalSettings() { return mSettings.size(); }

    int getTotalSettingsInCat(PrimMenuCategories cat);

private:
    // Each category occupies one contiguous range of save indices.
    static constexpr auto offsets = [] {
        std::array<int, PrimMenuCat_TOTALSIZE + 1> result{};
        int index = 0;
        for (int cat = 0; cat < PrimMenuCat_TOTALSIZE; ++cat) {
            result[cat] = index;
            while (index < defaults.size() && defaults[index].getCategory() == cat)
                ++index;
        }
        result.back() = index;
        return result;
    }();
    static_assert(offsets.back() == defaults.size());

    std::array<PrimMenuEntry, defaults.size()> mSettings = defaults;
};
