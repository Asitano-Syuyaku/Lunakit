#include "compat/v130/Reimpl.h"
#include "custom/Hook130.h"
#include "devgui/categories/edit/EditLayout.h"
#include "devgui/settings/SettingsHooks.h"

#include "hk/hook/InstrUtil.h"
#include "hk/hook/Trampoline.h"
#include "hk/ro/RoUtil.h"

#include "al/Library/Bgm/BgmLineFunction.h"
#include "al/Library/Camera/CameraUtil.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/Math/MathUtil.h"

#include "game/Layout/MapMini.h"
#include "game/Layout/StageSceneLayout.h"
#include "game/Player/HackCap.h"
#include "game/Player/PlayerActorHakoniwa.h"
#include "game/Player/PlayerCapActionHistory.h"
#include "game/Player/PlayerWallActionHistory.h"
#include "game/System/GameDataFile.h"
#include "game/System/GameDataHolder.h"
#include "game/System/GameDataHolderWriter.h"
#include "game/System/PlayerHitPointData.h"

#include "custom/game/Scene/StageScene.h"

#include <cstring>

#include "devgui/DevGuiManager.h"
#include "devgui/settings/DevGuiSettings.h"
#include "devgui/windows/WindowMoonRefresh.h"
#include "helpers/CaptureHelper.h"
#include "helpers/GetHelper.h"
#include "helpers/InputHelper.h"

namespace {
auto clearLimits = +[](PlayerCapActionHistory* history) {
    history->clearCapJump();
    history->clearWallAirLimit();
};
auto power = &al::powerIn;
ptr moonTextOffset;
}  // namespace

HkTrampoline ControlHook = [](TrampolineStatic(), StageScene* scene) -> void {
    LK_SCOPE(ControlHook);
    DevGuiSettings* set = DevGuiManager::instance()->getSettings();
    const bool infCap = set->getStateByName("Infinite Cap Bounce");
    const bool clearWall = set->getStateByName("Clear Wall Jump Limits");

    if (infCap || clearWall) {
        if (PlayerActorHakoniwa* player = tryGetPlayerActorHakoniwa(scene)) {
            if (infCap)
                clearLimits(player->mCapActionHistory);
            if (clearWall)
                player->mWallActionHistory->reset();
        }
    }

    auto* layout = edit::field<StageSceneLayout*>(scene, edit::layout->StageScene_mStageSceneLayout);
    if (!set->getStateByName("Display HUD") && layout->isWait()) {
        layout->end();
        MapMini* compass = layout->mMapMini;
        if (compass->mIsAlive)
            compass->end();
    }

    if (!set->getStateByName("Play Music")) {
        if (al::isPlayingBgm(scene))
            al::stopAllBgm(scene, 0);
    }

    orig(scene);
};

static void moveNoclip(PlayerActorHakoniwa* player, sead::Vector3f* pos) {
    static float speed = 20.0f;
    static float speedMax = 250.0f;
    static float vspeed = 10.0f;
    static float speedGain = 0.0f;

    const sead::Vector3f* cameraPos = &al::getCameraPos(player, 0);
    const sead::Vector2 leftStick = InputHelper::getLeftStick();

    float d = sqrt(power(pos->x - cameraPos->x, 2) + (power(pos->z - cameraPos->z, 2)));
    float vx = ((speed + speedGain) / d) * (pos->x - cameraPos->x);
    float vz = ((speed + speedGain) / d) * (pos->z - cameraPos->z);

    // Right below the camera there is no direction to move in.
    if (d > 0) {
        pos->x -= leftStick.x * vz;
        pos->z += leftStick.x * vx;

        pos->x += leftStick.y * vx;
        pos->z += leftStick.y * vz;
    }

    if (InputHelper::isHoldX() || InputHelper::isHoldY())
        speedGain = al::clamp(speedGain + 0.5f, 0.f, speedMax);

    if (InputHelper::isHoldA() || InputHelper::isHoldB())
        speedGain = al::clamp(speedGain - 0.5f, 0.f, speedMax);

    if (InputHelper::isHoldZL())
        pos->y -= (vspeed + speedGain / 3);
    if (InputHelper::isHoldZR())
        pos->y += (vspeed + speedGain / 3);
}

HkTrampoline NoclipMovementHook = [](TrampolineStatic(), PlayerActorHakoniwa* player) -> void {
    LK_SCOPE(NoclipMovementHook);
    static bool isPuppet = false;
    bool isNoclip = DevGuiManager::instance()->getSettings()->getStateByName("Noclip");

    if (!isNoclip) {
        CaptureHelper::releaseHold();
        if (isPuppet)
            player->endDemoPuppetable();
        isPuppet = false;
    } else if (isCaptureNoclipReady() && CaptureHelper::getActor(player)) {
        // Mario follows his capture. Puppeting him, or ending a puppet, would end the capture.
        isPuppet = false;
        if (sead::Vector3f* pos = CaptureHelper::hold(player)) {
            moveNoclip(player, pos);
            CaptureHelper::applyHold();
        }
    } else {
        CaptureHelper::releaseHold();
        player->startDemoPuppetable();
        isPuppet = true;
        moveNoclip(player, al::getTransPtr(player));
    }

    orig(player);
};

HkTrampoline SaveHook = [](TrampolineStatic(), StageScene* scene) -> bool {
    LK_SCOPE(SaveHook);
    if (DevGuiManager::instance()->getSettings()->getStateByName("Autosave"))
        return orig(scene);

    return false;
};

HkTrampoline CheckpointWarpHook = [](TrampolineStatic(), void* thisPtr) -> bool {
    LK_SCOPE(CheckpointWarpHook);
    if (DevGuiManager::instance()->getSettings()->getStateByName("Always Allow Checkpoints"))
        return true;
    return orig(thisPtr);
};

HkTrampoline GreyShineRefreshHook = [](TrampolineStatic(), GameDataHolderWriter writer, const void* shineInfo) -> bool {
    LK_SCOPE(GreyShineRefreshHook);
    if (WindowMoonRefresh* win = DevGuiManager::instance()->getWindow<WindowMoonRefresh>(windowNameMoonRefresh);
        win && win->getIsGrayRefreshEnabled())
        return false;
    else
        return orig(writer, shineInfo);
};

HkTrampoline ShineRefreshHook = [](TrampolineStatic(), GameDataHolderWriter writer, const void* shineInfo) -> void {
    LK_SCOPE(ShineRefreshHook);
    WindowMoonRefresh* win = DevGuiManager::instance()->getWindow<WindowMoonRefresh>(windowNameMoonRefresh);
    if (!win) {
        orig(writer, shineInfo);
        return;
    }

    const char* text = win->getRefreshText();
    // The original patch reserves 24 bytes, including the terminating NUL.
    hk::ro::getMainModule()->writeRo(moonTextOffset, text, strlen(text) + 1);

    if (!win->getIsRefreshEnabled())
        orig(writer, shineInfo);
};

HkTrampoline DisableMoonLockHook = [](TrampolineStatic(), GameDataHolder* thisPtr, bool* isCrashList, int worldID) -> int {
    LK_SCOPE(DisableMoonLockHook);
    int lockSize = orig(thisPtr, isCrashList, worldID);

    if (DevGuiManager::instance()->getSettings()->getStateByName("Disable Kingdom Moon Lock"))
        return 0;

    return lockSize;
};

HkTrampoline ButtonMotionRollHook = [](TrampolineStatic(), void* thisPtr) -> bool {
    LK_SCOPE(ButtonMotionRollHook);
    if (DevGuiManager::instance()->getSettings()->getStateByName("Button Motion Roll"))
        return true;

    return orig(thisPtr);
};

HkTrampoline NoDamageHook = [](TrampolineStatic(), PlayerHitPointData* hitPointData) -> void {
    LK_SCOPE(NoDamageHook);
    if (!DevGuiManager::instance()->getSettings()->getStateByName("No Damage"))
        return orig(hitPointData);
};

int LoadCurrentFilePatch(GameDataHolder* holder) {
    return DevGuiManager::instance()->getSettings()->getStateByName("Allow Loading Current File") ? 5 : holder->getPlayingFileId();
}

void exlSetupSettingsHooks() {
    moonTextOffset = hk::sail::lookupSymbolFromDb<>("$MoonRefreshText") - hk::ro::getMainModule()->range().start();
    ControlHook.installAtSym<"_ZN10StageScene7controlEv">();
    NoclipMovementHook.installAtSym<"_ZN19PlayerActorHakoniwa8movementEv">();
    SaveHook.installAtSym<"_ZNK10StageScene12isEnableSaveEv">();
    CheckpointWarpHook.installAtSym<"_ZNK9MapLayout22isEnableCheckpointWarpEv">();
    GreyShineRefreshHook.installAtSym<"_ZN16GameDataFunction10isGotShineE22GameDataHolderAccessorPK9ShineInfo">();
    ShineRefreshHook.installAtSym<"_ZN16GameDataFunction11setGotShineE20GameDataHolderWriterPK9ShineInfo">();
    DisableMoonLockHook.installAtSym<"_ZNK14GameDataHolder18findUnlockShineNumEPbi">();
    ButtonMotionRollHook.installAtSym<"_ZNK23PlayerJudgeStartRolling21isTriggerRestartSwingEv">();
    NoDamageHook.installAtSym<"_ZN16GameDataFunction12damagePlayerE20GameDataHolderWriter">();
    exlSetupDemoHooks();

    hk::hook::writeBranchLinkAtSym<"$loadCurrentFileHook">(LoadCurrentFilePatch);
}

bool installSettingsHooks130() {
    if (!compat::isV130() || !hk::ro::getMainModule())
        return false;
    using namespace lunakit::detail;
    const auto* module = hk::ro::getMainModule();
    const auto text = compat::patchSites[20 - 2].offset130;
    const auto& placeholder = compat::moonRefreshOriginal;
    const auto target = reinterpret_cast<uintptr_t>(LoadCurrentFilePatch);
    const auto delta = target - (module->text().start() + compat::patchSites[30 - 2].offset130);
    // Verify the entire group before writing even the first trampoline.
    if ((delta & 3) || delta + (1u << 27) >= (1u << 28) ||
        text + sizeof(placeholder) > module->range().size() ||
        !checkSites(15, 19) || !checkSites(21, 30) ||
        memcmp(reinterpret_cast<const void*>(module->range().start() + text), placeholder, sizeof(placeholder)))
        return false;

    edit::selectLayout();
    clearLimits = compat::v130::clearCapJumpAndWallAirLimit;
    power = compat::v130::powerIn;
    moonTextOffset = text;
    return installDemoSettings130() && hookAt(21, ControlHook) && hookAt(22, NoclipMovementHook) &&
           hookAt(23, SaveHook) && hookAt(24, CheckpointWarpHook) && hookAt(25, GreyShineRefreshHook) &&
           hookAt(26, ShineRefreshHook) && hookAt(27, DisableMoonLockHook) && hookAt(28, ButtonMotionRollHook) &&
           hookAt(29, NoDamageHook) &&
           compat::applyPatch130(30, target);
}
