#include "compat/v130/Reimpl.h"
#include "devgui/categories/edit/EditLayout.h"
#include "devgui/categories/hotkeys/CategoryReloadScene.h"

#include "al/Library/LiveActor/ActorMovementFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/Nerve/NerveKeeper.h"
#include "al/Library/Nerve/NerveStateCtrl.h"

#include "game/MapObj/ChangeStageInfo.h"
#include "game/System/GameDataFile.h"
#include "game/System/GameDataFunction.h"

#include "custom/game/Scene/StageScene.h"

#include <cxxabi.h>
#include <typeinfo>

#include "helpers/GetHelper.h"
#include "helpers/PlayerHelper.h"
#include "imgui.h"

CategoryReloadScene::CategoryReloadScene(const char* catName, const char* catDesc, sead::Heap* heap) : CategoryHotkeyBase(catName, catDesc, heap) {
    edit::selectLayout();
    // D-pad Up reloads the scene without having to enable it every boot.
    mIsOverride = true;
}

void CategoryReloadScene::updateCat() {
    CategoryHotkeyBase::updateCat();
    PlayerActorHakoniwa* player = tryGetPlayerActorHakoniwa();

    // check if player exists
    if (!player)
        return;

    // stage reload code if position reloading is enabled (has to run in a constant loop)
    if (reloadStageForPos != -1) {
        reloadStageForPos++;
        if (reloadStageForPos == 11) {
            player->startDemoPuppetable();
            al::setTrans(player, reloadStageTrans);
            al::updatePoseQuat(player, reloadStageQuat);
            al::setVelocityZero(player);
            player->endDemoPuppetable();
            reloadStageForPos = -1;
        }
    }
}

void CategoryReloadScene::hotkeyFunc() {
    PlayerActorHakoniwa* player = tryGetPlayerActorHakoniwa();
    StageScene* stageScene = tryGetStageScene();
    GameDataHolder* holder = tryGetGameDataHolder();

    // check if player exists
    if (!player || !stageScene || !holder)
        return;

    // reload stage at entrance if position reloading is disabled
    if (!mIsLoadPos) {
        StageScene* scene = stageScene;

        if (!scene->getNerveKeeper() || !scene->getNerveKeeper()->mStateCtrl)
            return;

        al::NerveKeeper* sceneNerveKeeper = scene->getNerveKeeper();
        const al::Nerve* sceneNerve = sceneNerveKeeper->getCurrentNerve();
        if (!sceneNerve || sceneNerve == edit::nativePause)
            return;
        auto* ctrl = sceneNerveKeeper->mStateCtrl;
        auto* state = edit::nativePause ? compat::v130::findStateInfo(ctrl, sceneNerve) : ctrl->findStateInfo(sceneNerve);
        if (state && state->state && state->state->getNerveKeeper()) {
            const al::Nerve* stateNerve = state->state->getNerveKeeper()->getCurrentNerve();
            if (!stateNerve)
                return;
            int status;
            char* sceneName = abi::__cxa_demangle(typeid(*scene).name(), nullptr, nullptr, &status);
            char* stateName = abi::__cxa_demangle(typeid(*state->state).name(), nullptr, nullptr, &status);

            if (stateName && sceneName) {
                char* stateNrvName = abi::__cxa_demangle(typeid(*stateNerve).name(), nullptr, nullptr, &status);
                char* sceneNerveName = abi::__cxa_demangle(typeid(*sceneNerve).name(), nullptr, nullptr, &status);

                if (stateNrvName && sceneNerveName) {
                    auto action = [](const char* name, const char* owner) {
                        auto prefix = name[0] == '(' ? strlen("(anonymous namespace)::") : 0;
                        auto offset = prefix + strlen(owner) + strlen("Nrv");
                        return strlen(name) >= offset ? name + offset : "";
                    };
                    const char* stateAction = action(stateNrvName, stateName);
                    bool skip = strcmp(stateAction, "SkipDemo") == 0 || strcmp(stateAction, "Skip") == 0 ||
                                strcmp(action(sceneNerveName, sceneName), "Pause") == 0;

                    free(stateNrvName);
                    free(sceneNerveName);

                    if (skip) {
                        free(stateName);
                        free(sceneName);
                        return;
                    }
                }
                free(stateName);
                free(sceneName);
            }
        }
        scene->kill();
    }

    // reload stage at current position if position reloading is enabled
    if (mIsLoadPos) {
        reloadStageForPos = 0;
        if (player) {
            reloadStageTrans = al::getTrans(player);
            reloadStageQuat = al::getQuat(player);
        }
        const char* entry = holder->getGameDataFile()->getPlayerStartId();
        auto accessor = edit::field<GameDataHolderAccessor>(stageScene, edit::layout->StageScene_mGameDataHolder);
        ChangeStageInfo info = ChangeStageInfo(holder, "start", GameDataFunction::getCurrentStageName(accessor), false, -1,
                                               ChangeStageInfo::SubScenarioType::NO_SUB_SCENARIO);
        holder->changeNextStage(&info, 0);
    }
}

void CategoryReloadScene::updateCatDisplay() {
    CategoryHotkeyBase::updateCatDisplay();

    if (!mIsOverride)
        return;

    // draw checkbox to enable/disable position reloading
    ImGui::Checkbox("Reload At Position", &mIsLoadPos);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Reloads the scene at the position\nyou are currently at\n(will \"break\" reload if disabled again)");
}
