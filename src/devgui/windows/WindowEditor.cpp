#include "devgui/windows/WindowEditor.h"

#include "hk/ro/RoUtil.h"

#include "devgui/DevGuiManager.h"
#include "devgui/categories/CategoryBase.h"
#include "devgui/categories/edit/CategoryCoins.h"
#include "devgui/categories/edit/CategoryHealth.h"
#include "devgui/categories/edit/CategoryHomeShip.h"
#include "devgui/categories/edit/CategoryJump.h"
#include "devgui/categories/edit/CategoryOutfit.h"
#include "devgui/categories/edit/CategorySpeed.h"
#include "devgui/categories/edit/CategoryWarp.h"
#include "imgui.h"

namespace {

// SMO 1.0.0 GrowFlowerPot calls to sead::DateTime::diff.
constexpr struct {
    ptr offset;
    u32 original;
} cSeedGrowthSites[] = {
    {0x28e960, 0x941358e3},  // initAfterPlacement
    {0x28ede4, 0x941357c2},  // calcGrowLevelFromImplantTime
    {0x290634, 0x941351ae},  // calcGrowLevelTargetLocal
};

constexpr u32 cInstantElapsed = 0xd2a80000;  // mov x0, #0x40000000 (2^30 seconds)

bool setInstantSeedGrowth(bool enabled) {
    const auto* module = hk::ro::getMainModule();
    const auto text = module->text();
    for (const auto& site : cSeedGrowthSites) {
        const u32 expected = enabled ? site.original : cInstantElapsed;
        if (site.offset + sizeof(u32) > text.size() ||
            *reinterpret_cast<const u32*>(text.start() + site.offset) != expected)
            return false;
    }

    for (const auto& site : cSeedGrowthSites) {
        if (module->writeRo(site.offset, enabled ? cInstantElapsed : site.original).succeeded())
            continue;

        for (const auto& previous : cSeedGrowthSites) {
            if (previous.offset == site.offset)
                break;
            module->writeRo(previous.offset, enabled ? previous.original : cInstantElapsed);
        }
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
        if (ImGui::Checkbox("Seeds Grow Instantly", &enabled)) {
            mPatchFailed = !setInstantSeedGrowth(enabled);
            if (!mPatchFailed)
                mInstantGrowth = enabled;
        }
        if (mPatchFailed)
            ImGui::TextUnformatted("Could not change instant seed growth.");
    }

private:
    bool mInstantGrowth = false;
    bool mPatchFailed = false;
};

}  // namespace

WindowEditor::WindowEditor(DevGuiManager* parent, const char* winName, bool isActiveByDefault) : WindowBase(parent, winName, isActiveByDefault) {
    createCategory<CategoryHealth>("HP", "Edit the player's health");
    createCategory<CategoryCoins>("Coins", "Edit the player's coin count");
    createCategory<CategorySpeed>("Speed", "Edit the player's speed");
    createCategory<CategoryJump>("Jump", "Edit the player's jump height");
    createCategory<CategoryWarp>("Warp", "Save warp positions for player");
    createCategory<CategoryOutfit>("Outfit", "Change player's outfit quickly");
    createCategory<CategoryHomeShip>("Ship", "Edit Odyssey ship progression");
    if (hk::ro::getMainModule()->isVersion("100"))
        createCategory<CategorySeeds>("Seeds", "Skip the growth timer for planted seeds");
}
