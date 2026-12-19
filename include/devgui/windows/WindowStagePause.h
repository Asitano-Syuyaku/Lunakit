#pragma once

#include "al/Library/Nerve/NerveKeeper.h"
#include "al/Library/Nerve/NerveStateCtrl.h"

#include "devgui/windows/WindowBase.h"

namespace al { class Scene; }

__attribute__((used)) static const char* windowNameStagePause = "Stage Pauser";

class WindowStagePause : public WindowBase {
private:
    bool mIsStagePaused = false;
    bool mIsPauseAudio = false;
    bool mIsAdvanceFrame = false;
    al::NerveKeeper mPreviousNerveKeeper = {nullptr, nullptr, 0};
    al::NerveStateCtrl::State* mPreviousState = nullptr;
    bool mIsPausing = false;
    bool mIsUseBuffer = false;
    bool mCamDuringPause = false;
    bool mShouldPause = false;
    void runFrame();

public:
    WindowStagePause(DevGuiManager* parent, const char* winName, bool isActiveByDefault);
    bool tryUpdateWinDisplay() override;
    void updateWin() override;
    void requestAdvance() { mIsAdvanceFrame = true; }
    bool advancePending() const { return mIsAdvanceFrame; }
    bool tryAdvanceFrame();
    bool beginAdvance(al::Scene* scene);
    static inline al::Scene* awaitingMovement = nullptr;
    bool tryPauseScene();
    bool tryUnpauseScene();
    void tryTogglePause();
    void onStageSceneInit();
    void resetScene130();

    bool getStagePaused() { return mIsStagePaused; }

    bool isPausing() { return mIsPausing; };

    bool isCamDuringPause() { return mCamDuringPause; };

    bool pauseRequested() const { return mShouldPause; }
    void requestPause() { mShouldPause = true; };

    al::NerveKeeper* getPreviousNerveKeeper() { return &mPreviousNerveKeeper; }

    al::NerveStateCtrl::State* getPreviousState() { return mPreviousState; }
};

[[nodiscard]] bool installStageScene130();
