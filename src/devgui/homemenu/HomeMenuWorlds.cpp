#include "devgui/categories/edit/EditLayout.h"
#include "devgui/homemenu/HomeMenuWorlds.h"

#include "hk/ro/RoUtil.h"

#include "al/Library/Base/StringUtil.h"

#include "game/MapObj/ChangeStageInfo.h"
#include "game/Player/PlayerFunction.h"
#include "game/System/GameDataFunction.h"
#include "game/System/WorldList.h"

#include "devgui/DevGuiManager.h"
#include "helpers/GetHelper.h"
#include "smo-tas/Script.h"
#include "imgui.h"

HomeMenuWorlds::HomeMenuWorlds(DevGuiManager* parent, const char* menuName, bool isDisplayInListByDefault)
    : HomeMenuBase(parent, menuName, isDisplayInListByDefault) {}

void HomeMenuWorlds::updateMenuDisplay() {
    StageScene* scene = tryGetStageScene();
    if (!scene) {
        mScenarioPicker = -1;
        ImGui::MenuItem("No stage is loaded!", nullptr, false, false);
        return;
    }

    GameDataHolderAccessor holder(scene);
    s32 worldID = GameDataFunction::getCurrentWorldId(holder);
    const char* worldName = GameDataFunction::getWorldDevelopName(holder, worldID);

    // Draw the top components to select kindom and scenario
    drawKingdomPicker(worldName, holder);
    if (GameDataFunction::isMainStage(holder))
        drawScenarioPicker(mainNames[worldID], scene);

    if (addMenu("Sub-Areas")) {
        if (hk::ro::getMainModule()->isVersion("120")) {
            ImGui::MenuItem("Not available on 1.2!", nullptr, false, false);
            ImGui::EndMenu();
            return;
        }
        ImGui::BeginChild("Sub-Area Child", ImVec2(525, 325), false, ImGuiWindowFlags_NoBackground);

        for (auto& dbEntry : edit::field<WorldList*>(holder.mData, edit::layout->GameDataHolder_mWorldList)->mWorldList[worldID]->stageList) {
            bool isDemo = al::isEqualString(dbEntry.category, "Demo");

            if (ImGui::MenuItem(dbEntry.name.cstr(), dbEntry.name.cstr(), false, !isDemo))
                warpToStage(holder, dbEntry.name.cstr(), dbEntry.useScenarioNo);
        }

        ImGui::EndChild();
        ImGui::EndMenu();
    }
}

inline void HomeMenuWorlds::drawKingdomPicker(const char* worldName, GameDataHolderAccessor holder) {
    ImGui::SetNextItemWidth(140.f);
    if (ImGui::BeginCombo("Kingdom", worldName, ImGuiComboFlags_HeightLargest)) {
        ImGui::SetWindowFontScale(DevGuiManager::cMenuBarFontScale);

        for (auto& entry : mainNames)
            if (ImGui::Selectable(entry.mShort, false))
                warpToStage(holder, entry.mInternal, -1);

        ImGui::EndCombo();
    }
}

inline void HomeMenuWorlds::drawScenarioPicker(KingdomEnglishNameMain& entry, StageScene* scene) {
    PlayerActorBase* player = tryGetPlayerActor(scene);
    if (player && mScenarioPicker == -1)
        mScenarioPicker = GameDataFunction::getScenarioNo(player);

    ImGui::Text("Scenario (%s)", getScenarioType(entry, mScenarioPicker));

    ImGui::SetNextItemWidth(60.f);
    ImGui::DragInt("\n\0", &mScenarioPicker, 0.075f, 1, 15, nullptr, ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoInput);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Click and drag to change the scenario!\nClick load to reload the kingdom with this scenario");

    ImGui::SameLine();
    if (ImGui::Button(" Load "))
        warpToStage(scene, GameDataFunction::getCurrentStageName(scene), mScenarioPicker);
}

inline const char* HomeMenuWorlds::getScenarioType(KingdomEnglishNameMain& entry, int scenario) {
    if (scenario == entry.clearMainScenario)
        return "Peace";
    if (scenario == entry.endingScenario)
        return "Post-game";
    if (scenario == entry.moonRockScenario)
        return "Moon Rock";

    return "Unknown";
}

bool HomeMenuWorlds::warpToStage(GameDataHolderAccessor data, const char* stageName, int scenario, const CmdGo* script) {
    if (!script) {
        auto* player = tryGetPlayerActor();
        if (!player || PlayerFunction::isPlayerDeadStatus(player))
            return false;
    }

    const auto sub = script ? static_cast<ChangeStageInfo::SubScenarioType>(script->subScenario)
                            : ChangeStageInfo::SubScenarioType::NO_SUB_SCENARIO;
    ChangeStageInfo info(data.mData, script ? script->entrId : "start", stageName, script && script->returnPrev, scenario, sub);
    if (!script)
        return GameDataFunction::tryChangeNextStage(data.mData, &info);
    auto* holder = data.mData;
    if (compat::isV130() && !script->returnPrev && !holder->mIsStageChanging) {
        // The game updates the current world only for main stages.
        auto* worlds = edit::field<WorldList*>(holder, compat::layout130.GameDataHolder_mWorldList);
        auto* file = holder->getGameDataFile();
        if (file && worlds && worlds->tryFindWorldIndexByMainStageName(stageName) < 0) {
            const int world = worlds->tryFindWorldIndexByStageName(stageName);
            auto& current = edit::field<int>(file, compat::layout130.GameDataFile_mCurrentWorldId);
            if (world >= 0 && world < worlds->mWorldList.size() && world != current) {
                const int previous = current;
                current = world;
                holder->changeNextStage(&info);
                if (!holder->mIsStageChanging)
                    current = previous;
                return holder->mIsStageChanging;
            }
        }
    }
    holder->changeNextStage(&info);
    return true;
}
