#include "devgui/categories/edit/CategoryWarp.h"

#include "al/Library/LiveActor/ActorMovementFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"

#include <cstring>
#include "game/System/GameDataFunction.h"
#include "game/System/GameDataHolderAccessor.h"
#include "helpers/CaptureHelper.h"
#include "helpers/GetHelper.h"
#include "helpers/InputHelper.h"
#include "imgui.h"
#include "smo-tas/STAS.h"

CategoryWarp::CategoryWarp(const char* catName, const char* catDesc, sead::Heap* heap) : CategoryBase(catName, catDesc, heap) {}

void CategoryWarp::updateCat() {
    if (!mIsUseHotkeys)
        return;

    PlayerActorHakoniwa* player = tryGetPlayerActorHakoniwa();
    if (!player)
        return;

    if (InputHelper::isPressPadLeft())
        saveTeleportData(player, mCurStateIdx);
    if (InputHelper::isPressPadRight())
        loadTeleportData(player, mCurStateIdx);
}

void CategoryWarp::updateCatDisplay() {
    CategoryBase::updateCatDisplay();

    PlayerActorHakoniwa* player = tryGetPlayerActorHakoniwa();

    if (!player) {
        ImGui::TextDisabled("Player does not exist!");
        return;
    }

    ImGui::SliderInt("Teleport Idx", &mCurStateIdx, 0, mMaxSaves - 1);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("The index of the teleport position\nto save/load to/from");

    if (ImGui::Button("Save"))
        saveTeleportData(player, mCurStateIdx);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Saves the current position and rotation\nof the player to the selected index");

    ImGui::SameLine();
    if (ImGui::Button("Load"))
        loadTeleportData(player, mCurStateIdx);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Loads the position and rotation of the\nplayer from the selected index");

    ImGui::SameLine();
    ImGui::Checkbox("Hotkeys", &mIsUseHotkeys);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Enables hotkeys\nSave - D-Pad Left\nLoad - D-Pad Right");

    ImGui::Checkbox("Disable Teleport Puppet", &disablePuppet);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Disables the teleport Puppet\nenabling teleporting\nwithout removing current animation");

    WarpSaveState& curState = mStates[mCurStateIdx];
    ImGui::Text("Saved: %s", curState.mSaved ? "true" : "false");
    ImGui::TextDisabled("Pos %.0fx %.0fy %.0fz", curState.mTrans.x, curState.mTrans.y, curState.mTrans.z);
}

void CategoryWarp::saveTeleportData(PlayerActorHakoniwa* player, int slot) {
    WarpSaveState& curState = mStates[slot];

    auto* holder = tryGetGameDataHolder();
    const char* stage = holder && holder->getGameDataFile() ? GameDataFunction::getCurrentStageName(holder) : nullptr;
    std::strcpy(curState.stage, stage && std::strlen(stage) < sizeof(curState.stage) ? stage : "");
    curState.mSaved = true;
    al::LiveActor* hack = CaptureHelper::getActor(player);
    curState.mTrans = al::getTrans(hack ? hack : player);
    curState.mQuat = hack ? CaptureHelper::getQuat(hack) : al::getQuat(player);
}

void CategoryWarp::loadTeleportData(PlayerActorHakoniwa* player, int slot) {
    WarpSaveState& curState = mStates[slot];

    if (!CaptureHelper::teleport(player, curState.mTrans, curState.mQuat)) {
        if (!disablePuppet)
            player->startDemoPuppetable();
        al::setTrans(player, curState.mTrans);
        al::updatePoseQuat(player, curState.mQuat);
        al::setVelocityZero(player);
        if (!disablePuppet)
            player->endDemoPuppetable();
    }
    STAS::followTeleport();
}
