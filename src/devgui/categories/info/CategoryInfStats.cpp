#include "devgui/categories/edit/EditLayout.h"
#include "devgui/categories/info/CategoryInfStats.h"

#include "game/System/GameDataFunction.h"
#include "game/Util/AchievementUtil.h"

#include "helpers/GetHelper.h"
#include "imgui.h"

CategoryInfStats::CategoryInfStats(const char* catName, const char* catDesc, sead::Heap* heap) : CategoryBase(catName, catDesc, heap) {}

void CategoryInfStats::updateCatDisplay() {
    LK_SCOPE(CategoryInfStats_updateCatDisplay);
    StageScene* stageScene = tryGetStageScene();

    if (!stageScene) {
        ImGui::Text("StageScene does not exist!");
        return;
    }

    auto holder = edit::field<GameDataHolderAccessor>(stageScene, edit::layout->StageScene_mGameDataHolder);
    jumpCount = rs::getPlayerJumpCount(holder);
    throwCapCount = rs::getPlayerThrowCapCount(holder);
    playTimeTotal = GameDataFunction::getPlayTimeTotal(holder);
    playTimeAcrossFile = GameDataFunction::getPlayTimeAcrossFile(holder);
    totalCoinNum = rs::getTotalCoinNum(holder);

    ImGui::Text("Jump Count: %d", jumpCount);
    ImGui::Text("Throw Cap Count: %d", throwCapCount);
    ImGui::Text("Total Play Time: %d", playTimeTotal);
    ImGui::Text("Play Time Across File: %d", playTimeAcrossFile);
    ImGui::Text("Total Coin Num: %d", totalCoinNum);

    return;
}
