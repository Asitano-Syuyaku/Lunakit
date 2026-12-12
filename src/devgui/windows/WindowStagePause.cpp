#include "devgui/windows/WindowStagePause.h"

#include "hk/hook/Trampoline.h"

#include "sead/controller/seadControllerMgr.h"
#include "sead/heap/seadHeapMgr.h"

#include "al/Library/Controller/InputFunction.h"
#include "al/Library/Controller/JoyPadAccelerometerAddon.h"
#include "al/Library/Controller/NpadController.h"
#include "al/Library/Controller/PadGyroAddon.h"
#include "al/Library/Nerve/NerveUtil.h"

#include "game/Util/StageInputFunction.h"

#include "custom/game/Scene/StageScene.h"

#include "devgui/DevGuiHooks.h"
#include "devgui/DevGuiManager.h"
#include "helpers/GetHelper.h"
#include "helpers/TasController.h"
#include "imgui.h"
#include "stage-pause/StageSceneStateStagePause.h"

WindowStagePause::WindowStagePause(DevGuiManager* parent, const char* winName, bool isActiveByDefault)
    : WindowBase(parent, winName, isActiveByDefault) {}

bool WindowStagePause::tryUpdateWinDisplay() {
    if (!WindowBase::tryUpdateWinDisplay())
        return false;

    if (ImGui::Button("Toggle Scene Pause"))
        tryTogglePause();
    if (ImGui::Button("Advance Frame") && mIsStagePaused)
        mIsAdvanceFrame = true;
    ImGui::Checkbox("Pause Music?", &mIsPauseAudio);

    ImGui::Checkbox("Enable Buffering Inputs", &mIsUseBuffer);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Breaks inputs if not paused");

    ImGui::Checkbox("Camera during Stage pause", &mCamDuringPause);
    return true;
}

void WindowStagePause::runFrame() {
    if (!mIsUseBuffer)
        return;
    sead::ScopedCurrentHeapSetter heapSetter(DevGuiManager::instance()->getHeap());
    auto* scene = tryGetStageScene();
    const int players = scene && rs::isSeparatePlay(scene) ? 2 : 1;
    for (int player = 0; player < players; ++player) {
        auto* controller = TasController::get(player);
        if (!controller)
            continue;
        controller->mLeftStick = {0, 0};
        controller->mRightStick = {0, 0};
        controller->mPadTrig = 0;
        controller->mPadRelease = 0;
        controller->mPadHold = 0;
    }
}

void WindowStagePause::updateWin() {
    WindowBase::updateWin();
    tryAdvanceFrame();
    runFrame();
    if (mShouldPause && !mIsPausing) {
        mShouldPause = false;
        tryTogglePause();
    }
}

void WindowStagePause::onStageSceneInit() {
    // Discard pause state belonging to the previous scene.
    if (mIsStagePaused) {
        mIsStagePaused = false;
        mIsPausing = false;
    }
}

void WindowStagePause::tryTogglePause() {
    if (!(mIsStagePaused ? tryUnpauseScene() : tryPauseScene()))
        return;
    mIsStagePaused = !mIsStagePaused;
    mIsPausing = !mIsPausing;
}

bool WindowStagePause::tryPauseScene() {
    if (mIsStagePaused)
        return false;

    StageScene* stage = tryGetStageScene();
    if (!stage) {
        mIsStagePaused = false;
        return false;
    }

    if (!stage->getNerveKeeper()) {
        mIsStagePaused = false;
        return false;
    }

    if (!stage->mStatePause) {
        mIsStagePaused = false;
        return false;
    }

    mPreviousNerveKeeper = *stage->getNerveKeeper();
    auto state = stage->getNerveKeeper()->mStateCtrl;
    mPreviousState = state->mCurrentState;
    stage->mStatePause->mIsPauseAudio = mIsPauseAudio;
    stage->mStatePause->mIsPaused = true;
    stage->getNerveKeeper()->mCurrentNerve = &StageSceneNrvStagePause::sInstance;
    state->startState(&StageSceneNrvStagePause::sInstance);

    return true;
}

bool WindowStagePause::tryUnpauseScene() {
    if (!mIsStagePaused)
        return false;

    StageScene* stage = tryGetStageScene();
    if (!stage)
        return false;

    if (!stage->getNerveKeeper())
        return false;

    if (!stage->mStatePause)
        return false;

    stage->mStatePause->mIsPaused = false;
    stage->getNerveKeeper()->mStateCtrl->tryEndCurrentState();
    *stage->getNerveKeeper() = mPreviousNerveKeeper;
    stage->getNerveKeeper()->mStateCtrl->mCurrentState = mPreviousState;

    return true;
}

bool WindowStagePause::tryAdvanceFrame() {
    if (mIsAdvanceFrame && !mIsStagePaused) {
        if (!tryPauseScene())
            return false;
        mIsAdvanceFrame = false;
        mIsStagePaused = true;
    }
    if (mIsAdvanceFrame && mIsStagePaused) {
        if (!tryUnpauseScene())
            return false;
        mIsStagePaused = false;
    }
    return true;
}

HkTrampoline StageSceneInitHook = [](TrampolineStatic(), StageScene* thisPtr, al::SceneInitInfo* initInfo) -> void {
    orig(thisPtr, initInfo);
    if (auto* win = DevGuiManager::instance()->getWindow<WindowStagePause>(windowNameStagePause))
        win->onStageSceneInit();
    thisPtr->mStatePause = new StageSceneStateStagePause("StagePause", thisPtr, thisPtr->mAudioSystemPauseController);
    if (thisPtr->mStatePause)
        al::initNerveState(thisPtr, thisPtr->mStatePause, &StageSceneNrvStagePause::sInstance, "StagePause");
};

HkTrampoline ShadowUpdateHook = [](TrampolineStatic(), al::ShadowKeeper* thisPtr) -> void {
    WindowStagePause* win = DevGuiManager::instance()->getWindow<WindowStagePause>(windowNameStagePause);
    if (win && win->getStagePaused())
        return;

    orig(thisPtr);
};

void DevGuiHooks::exlSetupStageSceneHooks() {
    StageSceneInitHook.installAtSym<"_ZN10StageScene4initERKN2al13SceneInitInfoE">();
    ShadowUpdateHook.installAtSym<"_ZN2al18ShadowMaskDirector16updateShadowMaskEv">();

    hk::hook::a64::assemble<"mov x0 #0x4c8">().installAtSym<"$StagePauseHook1">();
    hk::hook::a64::assemble<"mov x0 #0x4c8">().installAtSym<"$StagePauseHook2">();
}
