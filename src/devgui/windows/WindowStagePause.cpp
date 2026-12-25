#include "devgui/settings/LeafWind.h"
#include "devgui/windows/WindowStagePause.h"

#include "hk/hook/Trampoline.h"
#include "compat/PatchSites.h"
#include "compat/v130/GameFunctions.h"
#include "compat/v130/Reimpl.h"
#include "devgui/categories/edit/EditLayout.h"
#include "devgui/categories/hotkeys/CategoryReloadScene.h"
#include "ghost/GhostManager.h"
#include "al/Library/Draw/GraphicsFunction.h"
#include "al/Library/Scene/SceneUtil.h"
#include "game/Scene/SceneAudioSystemPauseController.h"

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
#include "smo-tas/STAS.h"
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
        requestAdvance();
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
        // A draw-time physical input buffer must not erase a held TAS sample.
        if (auto* tas = STAS::instance(); tas && tas->ownsController(controller))
            continue;
        controller->mLeftStick = {0, 0};
        controller->mRightStick = {0, 0};
        controller->mPadTrig = 0;
        controller->mPadRelease = 0;
        controller->mPadHold = 0;
    }
}

bool WindowStagePause::beginAdvance(al::Scene* scene) {
    if (!mIsStagePaused || mIsAdvanceFrame)
        return false;
    requestAdvance();
    if (!tryAdvanceFrame()) {
        mIsAdvanceFrame = false;
        return false;
    }
    awaitingMovement = scene;
    return true;
}

void WindowStagePause::updateWin() {
    WindowBase::updateWin();
    if (!awaitingMovement)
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

namespace {
StageScene* owner130;


StageSceneStateStagePause*& tail130(StageScene* scene) {
    return edit::field<StageSceneStateStagePause*>(scene, compat::layout130.StageScene_nativeSize);
}

WindowStagePause* window130() {
    auto* gui = DevGuiManager::instance();
    return gui ? gui->getWindow<WindowStagePause>(windowNameStagePause) : nullptr;
}

// tryEndCurrentState calls kill directly, without another exeWait.
class Pause130 final : public StageSceneStateStagePause {
public:
    using StageSceneStateStagePause::StageSceneStateStagePause;

    void kill() override {
        if (mIsDead)
            return;
        StageSceneStateStagePause::kill();
        if (!getNerveKeeper()->mNextNerve && getNerveKeeper()->mStep > 0) {
            al::endPausePadRumble(mParent);
            if (mIsPauseAudio)
                mAudioSystemPauseController->resume(1);
            alGraphicsFunction::setRainUpdateFlag(mParent, true);
            alGraphicsFunction::setFogNoiseUpdateFlag(mParent, true);
        }
        // A native transition ended the state independently of the window.
        if (mIsPaused && owner130 == mParent)
            if (auto* win = window130())
                win->resetScene130();
        mIsPaused = false;
    }
};

void detach130(StageScene* scene) {
    if (auto* ghosts = GhostManager::instance())
        ghosts->detachScene(scene);
    if (scene != owner130)
        return;
    owner130 = nullptr;
    if (auto* win = window130())
        win->resetScene130();
    if (auto* pause = tail130(scene))
        pause->kill();
}
}  // namespace

void WindowStagePause::resetScene130() {
    mIsStagePaused = mIsPausing = mIsAdvanceFrame = mShouldPause = false;
    mPreviousState = nullptr;
    mPreviousNerveKeeper.mParent = nullptr;
    mPreviousNerveKeeper.mCurrentNerve = mPreviousNerveKeeper.mNextNerve = nullptr;
    mPreviousNerveKeeper.mStateCtrl = nullptr;
    mPreviousNerveKeeper.mActionCtrl = nullptr;
    mPreviousNerveKeeper.mStep = 0;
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

    auto* keeper = stage->getNerveKeeper();
    auto* state = keeper->mStateCtrl;
    StageSceneStateStagePause* pause;
    if (edit::nativePause) {
        if (stage != owner130 || !stage->mIsAlive || !state || keeper->mNextNerve ||
            !keeper->mCurrentNerve || keeper->mCurrentNerve == edit::nativePause)
            return false;
        pause = tail130(stage);
    } else {
        pause = stage->mStatePause;
    }
    if (!pause)
        return false;

    mPreviousNerveKeeper = *keeper;
    mPreviousState = state->mCurrentState;
    pause->mIsPauseAudio = mIsPauseAudio;
    pause->mIsPaused = true;
    keeper->mCurrentNerve = &StageSceneNrvStagePause::sInstance;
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

    if (edit::nativePause) {
        auto* keeper = stage->getNerveKeeper();
        auto* ctrl = keeper->mStateCtrl;
        if (stage != owner130 || !ctrl || ctrl != mPreviousNerveKeeper.mStateCtrl ||
            keeper->mCurrentNerve != &StageSceneNrvStagePause::sInstance || keeper->mNextNerve ||
            !ctrl->mCurrentState || !tail130(stage) || ctrl->mCurrentState->state != tail130(stage))
            return false;
        tail130(stage)->mIsPaused = false;
    } else {
        if (!stage->mStatePause)
            return false;
        stage->mStatePause->mIsPaused = false;
    }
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
    LK_SCOPE(StageSceneInitHook);
    LeafWind::beginScene();
    const auto reloadSnap = CategoryReloadScene::captureStageInit();
    orig(thisPtr, initInfo);
    CategoryReloadScene::recordStageEntrance(thisPtr, reloadSnap);
    if (auto* win = DevGuiManager::instance()->getWindow<WindowStagePause>(windowNameStagePause))
        win->onStageSceneInit();
    thisPtr->mStatePause = new StageSceneStateStagePause("StagePause", thisPtr, thisPtr->mAudioSystemPauseController);
    if (thisPtr->mStatePause)
        al::initNerveState(thisPtr, thisPtr->mStatePause, &StageSceneNrvStagePause::sInstance, "StagePause");
};

HkTrampoline ShadowUpdateHook = [](TrampolineStatic(), al::ShadowKeeper* thisPtr) -> void {
    LK_SCOPE(ShadowUpdateHook);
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

namespace {
HkTrampoline construct130 = [](TrampolineStatic(), StageScene* scene) -> StageScene* {
    orig(scene);
    tail130(scene) = nullptr;
    return scene;
};

HkTrampoline init130 = [](TrampolineStatic(), StageScene* scene, al::SceneInitInfo* info) -> void {
    LeafWind::beginScene();
    const auto reloadSnap = CategoryReloadScene::captureStageInit();
    orig(scene, info);
    CategoryReloadScene::recordStageEntrance(scene, reloadSnap);
    if (tail130(scene))
        return;
    owner130 = nullptr;
    if (auto* win = window130())
        win->resetScene130();
    auto* keeper = scene->getNerveKeeper();
    auto* ctrl = keeper ? keeper->mStateCtrl : nullptr;
    auto* audio = edit::field<SceneAudioSystemPauseController*>(scene, compat::layout130.StageScene_mAudioSystemPauseController);
    if (!ctrl || !audio || !ctrl->mStates || ctrl->mStateCount < 0 || ctrl->mStateCount >= ctrl->mMaxStates ||
        ctrl->mStateCount >= 30 || compat::v130::findStateInfo(ctrl, &StageSceneNrvStagePause::sInstance))
        return;

    owner130 = scene;
    auto* pause = new Pause130("StagePause", scene, audio);
    tail130(scene) = pause;
    if (pause)
        al::initNerveState(scene, pause, &StageSceneNrvStagePause::sInstance, "StagePause");
};

HkTrampoline kill130 = [](TrampolineStatic(), StageScene* scene) -> void {
    detach130(scene);
    orig(scene);
};

HkTrampoline destroy130 = [](TrampolineStatic(), StageScene* scene) -> void {
    detach130(scene);
    // The controller retains the registration until scene teardown.
    tail130(scene) = nullptr;
    orig(scene);
};
}  // namespace

bool installStageScene130() {
    if (!compat::isV130())
        return false;
    const auto* module = hk::ro::getMainModule();
    const auto& init = compat::patchSites[34 - 2];
    const auto& shadow = compat::patchSites[35 - 2];
    auto matches = [](unsigned offset, unsigned word) {
        return *compat::v130::game::bind<const unsigned*>(offset) == word;
    };
    if (!matches(0x46e2a0, 0xa9ba6ffc) || !matches(0x472ee0, 0xd101c3ff) || !matches(0x46e5b0, 0xf81d0ff5) ||
        !matches(init.offset130, init.original130) || !matches(shadow.offset130, shadow.original130) ||
        !compat::expandStageScene130())
        return false;

    edit::nativePause = compat::v130::game::bind<const al::Nerve*>(0x12c5e48);
    Ghost::selectPlay130();
    return construct130.installAtOffset(module, 0x46e2a0).succeeded() &&
           kill130.installAtOffset(module, 0x472ee0).succeeded() &&
           destroy130.installAtOffset(module, 0x46e5b0).succeeded() &&
           ShadowUpdateHook.installAtOffset(module, shadow.offset130).succeeded() &&
           init130.installAtOffset(module, init.offset130).succeeded();
}
