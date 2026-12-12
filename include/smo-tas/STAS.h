#pragma once

#include "hk/Result.h"

#include "nn/fs/fs_types.h"
#include "nn/types.h"

#include "sead/container/seadSafeArray.h"

#include "al/Library/Nerve/NerveExecutor.h"
#include "al/Library/Scene/Scene.h"

#include <cstddef>

#include "smo-tas/Script.h"

#define TAS_SCRIPTPATH "sd:/smo/tas/scripts"

namespace al {
class NpadController;
}

namespace sead {
class Controller;
}

class STAS : public al::NerveExecutor {
    SEAD_SINGLETON_DISPOSER(STAS);
    STAS();
    ~STAS() = default;

public:
    static void installHooks();
    // Includes TAS Tools. Call once before any input processing.
    [[nodiscard]] static bool installHooks130();

    void endScript(bool preserveMotion = false);
    void prepareFrame(al::Scene* scene);
    void refreshReleasedMotion(al::NpadController* controller);
    void finishFrame();
    void stageInitialized();
    void rewindTo(u32 frame);
    bool rewinding() const { return mReloading || (mFinishTasks & (Seek | Kill)); }
    u32 target() const { return mTarget; }
    bool recording() const { return mHistory != nullptr; }
    void setRecording(bool enabled);
    void quickRewind() { if (mHistory) playerState(true); }
    void applyCommand(const Command* cmd);
    void exeUpdate();
    void exeWait() {};
    bool updateDir();
    hk::Result tryStartScript();
    hk::Result tryLoadScript();
    bool resolvePendingStart();
    bool isRunning();

    bool hasUnavailableMotion() const { return mWarnedMotion; }

    bool ownsController(const sead::Controller* controller);
    bool ownsMotionController(const sead::Controller* controller);

    void setScene(al::Scene* scene) { mScene = scene; };

    void setScript(nn::fs::DirectoryEntry entry) {
        mLoadedEntry = entry;
        mEntryLoaded = true;
    };

    const char* getScriptName() const { return mEntryLoaded ? mLoadedEntry.mName : "None"; };

    nn::fs::DirectoryEntry* getScripts() const { return mEntries; };

    s64 getEntryCount() const { return mEntryCount; };

    s64 getCurFrame() const { return mCurFrame; };
    bool isEndPending() const { return mFinishTasks & End; }

    u32 getFrameCount() const { return mScript ? mScript->getFrames() : 0; };

    Script* getScript() { return mScript; };

    bool hasScript() const { return mScript != nullptr; };

    const char* getCurMarTASer() { return mCurMarTASer; };

    const char* getCurCapTASer() { return mCurCapTASer; };

public:
    u32 mSpeed = 1;
    u32 mSpeedupFrame = 0;
    bool mIsSpeedupDone = false;

    bool mIsUseAbsJoystick = false;

private:
    bool isSeparatePlayScene();
    void restoreMotion();
    enum class MotionRelease { None, Pending, Applied };
    MotionRelease mMotionRelease = MotionRelease::None;
    bool mActiveMotion[2][2] = {};

    s64 mCurFrame = -1;
    s64 mNextFrame = -1;
    const char* mCurMarTASer = "";
    const char* mCurCapTASer = "";

    sead::SafeArray<u64, 2> mPrevButtons = {0, 0};

    s64 mEntryCount = 0;
    nn::fs::DirectoryEntry mLoadedEntry{};
    bool mEntryLoaded = false;
    nn::fs::DirectoryEntry* mEntries = nullptr;

    Script* mScript = nullptr;
    al::NpadController* mMotionControllers[2] = {};
    s32 mOriginalSensorCounts[2] = {};
    u32 mOriginalStyles[2] = {};
    bool mWarnedMotion = false;
    enum { End = 1, Record = 2, Seek = 4, Kill = 8 };
    unsigned char mFinishTasks = 0;
    struct History;
    History* mHistory = nullptr;
    bool mReloading = false;
    u32 mTarget = 0;
    u32 mSavedSpeed = 1;
    u32 mSavedUntil = 0;
    bool mSavedDone = false;
    void finishRewindFrame();
    void tryKillForRewind();
    void cancelRewind();
    void playerState(bool restore);
    bool mIsStartPending = false;
    hk::Result applyPlayerMode();

    al::Scene* mScene = nullptr;
    bool mIsSeparatePlay = false;
};
