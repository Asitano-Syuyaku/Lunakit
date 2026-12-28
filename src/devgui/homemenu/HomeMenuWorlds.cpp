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
    if (!holder.mData)
        return;
    s32 worldID = GameDataFunction::getCurrentWorldId(holder);
    if (worldID < 0 || worldID >= static_cast<s32>(std::size(mainNames)))
        return;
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

        auto* worlds = edit::field<WorldList*>(holder.mData, edit::layout->GameDataHolder_mWorldList);
        auto* world = worlds && worldID < worlds->mWorldList.size() ? worlds->mWorldList[worldID] : nullptr;
        if (world) {
            // WorldList::tryFindWorldIndexByStageName on 1.3.0 reads count at +0x30 and pointers at +0x38.
            // The 1.0.0 header puts stageList at +0x28, so its pointer would read the 1.3.0 count/capacity.
            auto& stages = compat::isV130() ? edit::field<decltype(world->stageList)>(world, 0x30) : world->stageList;
            for (s32 i = 0; i < stages.size() && stages.size() <= stages.capacity(); ++i) {
                auto* entry = stages[i];
                if (!entry)
                    continue;
                bool isDemo = al::isEqualString(entry->category, "Demo");
                const char* name = entry->name.cstr();
                if (ImGui::MenuItem(name, name, false, !isDemo))
                    warpToStage(holder, name, entry->useScenarioNo);
            }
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
    auto* holder = data.mData;
    if (!holder || !stageName || !*stageName)
        return false;
    if (!script) {
        if (compat::isV130() && (holder->mIsStageChanging || holder->mIsStageEnding))
            return false;
        auto* player = tryGetPlayerActor();
        if (!player || PlayerFunction::isPlayerDeadStatus(player))
            return false;
    }

    const auto sub = script ? static_cast<ChangeStageInfo::SubScenarioType>(script->subScenario)
                            : ChangeStageInfo::SubScenarioType::NO_SUB_SCENARIO;
    ChangeStageInfo info(data.mData, script ? script->entrId : "start", stageName, script && script->returnPrev, scenario, sub);
    auto request = [&] {
        if (!script)
            return GameDataFunction::tryChangeNextStage(holder, &info);
        holder->changeNextStage(&info);
        return true;
    };
    if (compat::isV130() && (!script || !script->returnPrev) && !holder->mIsStageChanging) {
        // The game updates the current world only for main stages. Mailbox GO
        // and menu warps need the same correction as a scripted GO, otherwise
        // the loader can allocate resources for both kingdoms in one heap.
        auto* worlds = edit::field<WorldList*>(holder, compat::layout130.GameDataHolder_mWorldList);
        auto* file = holder->getGameDataFile();
        if (file && worlds && worlds->tryFindWorldIndexByMainStageName(stageName) < 0) {
            const int world = worlds->tryFindWorldIndexByStageName(stageName);
            auto& current = edit::field<int>(file, compat::layout130.GameDataFile_mCurrentWorldId);
            if (world >= 0 && world < worlds->mWorldList.size() && world != current) {
                const int previous = current;
                current = world;
                if (request() && holder->mIsStageChanging)
                    return true;
                if (holder->getGameDataFile() == file)
                    current = previous;
                return false;
            }
        }
    }
    return request();
}
