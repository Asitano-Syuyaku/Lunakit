#include "devgui/windows/WindowEditor.h"

#include <iterator>

#include "hk/ro/RoUtil.h"

#include "compat/GameVersion.h"

#include "devgui/DevGuiManager.h"
#include "devgui/categories/CategoryBase.h"
#include "devgui/categories/edit/CategoryCoins.h"
#include "devgui/categories/edit/CategoryHealth.h"
#include "devgui/categories/edit/CategoryHomeShip.h"
#include "devgui/categories/edit/CategoryJump.h"
#include "devgui/categories/edit/CategoryOutfit.h"
#include "devgui/categories/edit/CategorySpeed.h"
#include "devgui/categories/edit/CategoryWarp.h"
#include "devgui/savedata/DevGuiSaveData.h"
#include "devgui/settings/DevGuiSettings.h"
#include "devgui/settings/SettingsHooks.h"
#include "imgui.h"

namespace {

struct SeedGrowthSite {
    ptr offset;
    u32 original;
};

// SMO 1.0.0 GrowFlowerPot calls to sead::DateTime::diff.
constexpr SeedGrowthSite cSeedGrowthSites100[] = {
    {0x28e960, 0x941358e3},  // initAfterPlacement
    {0x28ede4, 0x941357c2},  // calcGrowLevelFromImplantTime
    {0x290634, 0x941351ae},  // calcGrowLevelTargetLocal
};

// SMO 1.3.0 has only these two calls to sead::DateTime::diff (0x96bef0) in the
// whole executable, both in GrowFlowerPot: initAfterPlacement and the per-frame
// grow level, which absorbed 1.0.0's calcGrowLevelFromImplantTime.
constexpr SeedGrowthSite cSeedGrowthSites130[] = {
    {0x25c428, 0x941c3eb2},  // initAfterPlacement
    {0x25df18, 0x941c37f6},  // grow level
};

constexpr u32 cInstantElapsed = 0xd2a80000;  // mov x0, #0x40000000 (2^30 seconds)

bool setInstantSeedGrowth(bool enabled) {
    const auto* module = hk::ro::getMainModule();
    const auto text = module->text();
    const bool v130 = compat::isV130();
    const SeedGrowthSite* begin = v130 ? cSeedGrowthSites130 : cSeedGrowthSites100;
    const SeedGrowthSite* end = v130 ? std::end(cSeedGrowthSites130) : std::end(cSeedGrowthSites100);
    for (const auto* site = begin; site != end; ++site) {
        const u32 expected = enabled ? site->original : cInstantElapsed;
        if (site->offset + sizeof(u32) > text.size() ||
            *reinterpret_cast<const u32*>(text.start() + site->offset) != expected)
            return false;
    }

    for (const auto* site = begin; site != end; ++site) {
        if (module->writeRo(site->offset, enabled ? cInstantElapsed : site->original).succeeded())
            continue;

        for (const auto* previous = begin; previous != site; ++previous)
            module->writeRo(previous->offset, enabled ? previous->original : cInstantElapsed);
        return false;
    }
    return true;
}

class CategorySeeds : public CategoryBase {
public:
    using CategoryBase::CategoryBase;

    void updateCatDisplay() override {
        CategoryBase::updateCatDisplay();

        bool enabled = mInstantGrowth;
        if (ImGui::Checkbox("Seeds Grow Instantly", &enabled))
            setGrowth(enabled);
        if (mPatchFailed)
            ImGui::TextUnformatted("Could not change instant seed growth.");
    }

    bool setGrowth(bool enabled) {
        if (enabled != mInstantGrowth) {
            mPatchFailed = !setInstantSeedGrowth(enabled);
            if (!mPatchFailed)
                mInstantGrowth = enabled;
        }
        return enabled == mInstantGrowth;
    }

private:
    bool mInstantGrowth = false;
    bool mPatchFailed = false;
};

template <bool Leaves>
class CategoryWindSeed : public CategoryBase {
public:
    using CategoryBase::CategoryBase;

    void updateCatDisplay() override {
        CategoryBase::updateCatDisplay();

        if (!(Leaves ? isLeafWindReady() : isOceanWaveSeedReady())) {
            ImGui::TextUnformatted(Leaves ? "Leaf wind is not available." : "The wave seed is not available.");
            return;
        }

        auto* manager = DevGuiManager::instance();
        auto* set = manager->getSettings();
        auto& seed = Leaves ? set->leafWindSeed : set->oceanWaveSeed;
        bool changed = ImGui::Checkbox(Leaves ? "Fix Leaf Wind" : "Fix Wave Seed",
                                       Leaves ? &set->fixLeafWind : &set->fixOceanWaveSeed);

        // Keep a half-typed number out of a stage load.
        if (!mIsEditing)
            mSeed = seed;
        ImGui::InputScalar("Seed", ImGuiDataType_U32, &mSeed);
        mIsEditing = ImGui::IsItemActive();
        if (!mIsEditing && mSeed != seed) {
            seed = mSeed;
            changed = true;
        }
        ImGui::TextUnformatted("Applies from the next stage load.");

        if (changed)
            manager->getSaveData()->queueSaveWrite();
    }

private:
    u32 mSeed = 0;
    bool mIsEditing = false;
};

using CategoryOcean = CategoryWindSeed<false>;
using CategoryLeaves = CategoryWindSeed<true>;
}  // namespace

bool WindowEditor::growSeeds() {
    auto* seeds = findCategory<CategorySeeds>();
    return seeds && seeds->setGrowth(true);
}

WindowEditor::WindowEditor(DevGuiManager* parent, const char* winName, bool isActiveByDefault) : WindowBase(parent, winName, isActiveByDefault) {
    createCategory<CategoryHealth>("HP", "Edit the player's health");
    createCategory<CategoryCoins>("Coins", "Edit the player's coin count");
    createCategory<CategorySpeed>("Speed", "Edit the player's speed");
    createCategory<CategoryJump>("Jump", "Edit the player's jump height");
    createCategory<CategoryWarp>("Warp", "Save warp positions for player");
    createCategory<CategoryOutfit>("Outfit", "Change player's outfit quickly");
    createCategory<CategoryHomeShip>("Ship", "Edit Odyssey ship progression");
    if (compat::isV100() || compat::isV130()) {
        createCategory<CategorySeeds>("Seeds", "Skip the growth timer for planted seeds");
        createCategory<CategoryOcean>("Ocean", "Fix the random waves in Lake and Seaside");
        createCategory<CategoryLeaves>("Leaves", "Fix the wind on the trees in Lost");
    }
}
