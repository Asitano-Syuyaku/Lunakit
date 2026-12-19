#include "devgui/categories/edit/EditLayout.h"
#include "devgui/homemenu/HomeMenuFile.h"

#include "game/Scene/StageSceneStateOption.h"
#include "game/Scene/StageSceneStatePauseMenu.h"
#include "game/System/SaveDataAccessFunction.h"

#include "custom/game/Scene/StageScene.h"

#include "al/Library/Nerve/NerveKeeper.h"

#include "devgui/DevGuiManager.h"
#include "helpers/GetHelper.h"
#include "imgui.h"

#include <cstring>
#include <typeinfo>

// Loading a file kills the scene. While the game's own pause menu (+ button)
// is open, that leaves the game on an endless loading screen.
bool HomeMenuFile::isGamePauseMenuOpen(StageScene* scene) {
    auto* keeper = scene->getNerveKeeper();
    const al::Nerve* nerve = keeper ? keeper->getCurrentNerve() : nullptr;
    // Same RTTI name in 1.0.0 and 1.3.0.
    return nerve && !strcmp(typeid(*nerve).name(), "N12_GLOBAL__N_118StageSceneNrvPauseE");
}

bool HomeMenuFile::loadFile(StageScene* scene, GameDataHolder* holder, int index, u32 optionOffset) {
    if (!scene->mStagePauseMenu)
        return false;
    auto* option = edit::field<StageSceneStateOption*>(scene->mStagePauseMenu, optionOffset);
    if (!option)
        return false;
    option->mIsLoadData = true;
    holder->requestSetPlayingFileId(index);
    scene->kill();
    return true;
}

HomeMenuFile::HomeMenuFile(DevGuiManager* parent, const char* menuName, bool isDisplayInListByDefault)
    : HomeMenuBase(parent, menuName, isDisplayInListByDefault) {}

void HomeMenuFile::updateMenuDisplay() {
    GameDataHolder* holder = tryGetGameDataHolder();

    if (!holder)
        return;

    bool isSaved = SaveDataAccessFunction::isDoneSave(holder);

    // Quick save file loader
    StageScene* stageScene = tryGetStageScene();
    const bool menuOpen = stageScene && isGamePauseMenuOpen(stageScene);
    if (addMenu("Load", !menuOpen)) {
        SaveFileIdx targetIdx = selectSaveFile(holder, true);

        if (StageScene* scene = tryGetStageScene(); scene && targetIdx != SaveFileIdx::NONE && !isGamePauseMenuOpen(scene)) {
            loadFile(scene, holder, targetIdx, edit::layout->StageSceneStatePauseMenu_mStateOption);
        }

        ImGui::EndMenu();
    }
    if (menuOpen && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("Close the game's pause menu first");

    // Quick save
    if (ImGui::MenuItem("Save", NULL, false, isSaved))
        SaveDataAccessFunction::startSaveDataWrite(holder);

    // Write current save into another slot
    if (addMenu("Save As", isSaved)) {
        int curIdx = holder->getPlayingFileId();

        SaveFileIdx targetIdx = selectSaveFile(holder, false);

        // FIND A WAY TO GET THE CURRENT SAVE FILE'S INDEX FOR THE FIRST PARAM!!
        if (targetIdx != SaveFileIdx::NONE)
            SaveDataAccessFunction::startSaveDataCopyWithWindow(holder, curIdx, (int)targetIdx);

        ImGui::EndMenu();
    }

    // Delete a save file.
    if (addMenu("Delete", isSaved)) {
        SaveFileIdx targetIdx = selectSaveFile(holder, false);

        if (targetIdx != SaveFileIdx::NONE)
            SaveDataAccessFunction::startSaveDataDeleteWithWindow(holder, (int)targetIdx);

        ImGui::EndMenu();
    }
}

SaveFileIdx HomeMenuFile::selectSaveFile(GameDataHolder* holder, bool isAllowCurrentSave) {
    SaveFileIdx sel = SaveFileIdx::NONE;

    for (int i = 0; i < SaveFileIdx::MAX_SIZE; i++) {
        sead::FormatFixedSafeString<0x10> buttonName("File %i", i + 1);

        if (!isAllowCurrentSave && i == holder->getPlayingFileId()) {
            ImGui::MenuItem(buttonName.cstr(), NULL, false, false);
            continue;
        }

        if (ImGui::MenuItem(buttonName.cstr()))
            sel = (SaveFileIdx)i;
    }

    return sel;
}
