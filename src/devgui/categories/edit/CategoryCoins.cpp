#include "devgui/categories/edit/CategoryCoins.h"

#include "devgui/categories/edit/EditLayout.h"

#include "game/Layout/CoinCounter.h"
#include "game/Layout/StageSceneLayout.h"
#include "game/System/GameDataFile.h"

#include "helpers/GetHelper.h"
#include "imgui.h"

CategoryCoins::CategoryCoins(const char* catName, const char* catDesc, sead::Heap* heap) : CategoryBase(catName, catDesc, heap) {
    edit::selectLayout();
}

void CategoryCoins::updateCat() {
    if (mIsOverrideCoins) {
        GameDataHolder* holder = tryGetGameDataHolder();

        if (!holder)
            return;
        holder->getGameDataFile()->mCoinNum = mTargetCoins;

        StageScene* scene = tryGetStageScene();
        if (!scene)
            return;

        auto* layout = edit::field<StageSceneLayout*>(scene, edit::layout->StageScene_mStageSceneLayout);
        if (layout && layout->mCoinCounter)
            layout->mCoinCounter->updateCountImmidiate();
    }
}

void CategoryCoins::updateCatDisplay() {
    CategoryBase::updateCatDisplay();

    GameDataHolder* holder = tryGetGameDataHolder();
    if (!holder)
        return;

    if (ImGui::Checkbox("Edit Coins", &mIsOverrideCoins))
        mTargetCoins = holder->getGameDataFile()->mCoinNum;

    if (mIsOverrideCoins) {
        ImGui::SameLine();
        ImGui::Checkbox("Negative", &mIsExtendSlider);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("Allows entering negative Coin\nvalues which is not possible\nin the base game");

        ImGui::SliderInt("Coins", &mTargetCoins, mIsExtendSlider ? -9999 : 0, 9999);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("The amount of Coins the player has");
    }
}
