#pragma once

#include "hk/Result.h"

#include "nn/fs/fs_types.h"
#include "nn/types.h"

#include "sead/container/seadSafeArray.h"

#include "al/Library/Nerve/NerveExecutor.h"
#include "al/Library/Scene/Scene.h"

#include <atomic>
#include <cstddef>

#include "smo-tas/Rewind.h"
#include "smo-tas/Script.h"

class GameDataHolder;
class PlayerActorHakoniwa;

#define TAS_SCRIPTPATH "sd:/smo/tas/scripts"

namespace al {
class NpadController;
}

namespace sead {
class Controller;
class Heap;
}

class STAS : public al::NerveExecutor {
    SEAD_SINGLETON_DISPOSER(STAS);
    STAS();
    ~STAS() = default;

public:
    static void installHooks();
    // Includes TAS Tools. Call once before any input processing.
    [[nodiscard]] static bool installHooks130();

    static void logMailbox();
    void pollMailbox();
    void stopTasks(u32 flags);
    void setAbsoluteJoystick(bool enabled) { mIsUseAbsJoystick = enabled; }
    void setTeleportThroughWalls(bool enabled) { mIsTeleportThroughWalls = enabled; }
    static void teleportMario(PlayerActorHakoniwa* player, const CmdTpMarCap& c);
    // Makes the camera jump with Mario instead of gliding after him: call at a teleport,
    // then once before each scene movement.
    static void followTeleport();
    static void updateTeleportCamera(al::Scene* scene);
    void endScript(bool preserveMotion = false);
    void prepareFrame(al::Scene* scene);
    void refreshReleasedMotion(al::NpadController* controller);
    void finishFrame(al::Scene* rescueScene);
    static bool installCheckpointHooks(bool v130);
    void setCheckpointScratchParent(sead::Heap* heap) { mScratchParent = heap; }
    void stageInitialized(al::Scene* scene);
    bool seeking() const { return mFinishTasks & Seek; }
    // Speed Mult as the user sees it; changes during a rewind or Restart Scene
    // apply when it reaches its target, and always lift the speedup-done latch.
    // The speed play will actually run at (what the Speed Mult sliders show).
    // During a rewind or restart: the speed it resumes at once it reaches its target.
    u32 userSpeed() const {
        if (rewinding())
            return mUserSpeed ? mUserSpeed : (mKeepSpeedAtTarget && !mSavedDone ? mSavedSpeed : 1);
        if (mIsSpeedupDone || (mSpeedupFrame && mCurFrame >= mSpeedupFrame))
            return 1;
        return mSpeed;
    }
    void setUserSpeed(u32 speed);
    bool advanceControllers();
    void rewindTo(u32 frame);
    // Back to the start of the current scene (latest checkpoint) and keep playing.
    bool canRestartScene(bool allowSeek = false);
    void restartScene(bool allowSeek = false);
    // Reload Scene option: keep the script's unfinished speedup after a restart.
    bool mRestartKeepsSpeed = false;
    bool rewinding() const { return mReloading || (mFinishTasks & (Seek | Kill)); }
    void tickReloadWait() {
        if (mReloading)
            ++mReloadWaitFrames;
    }
    u32 target() const { return mTarget; }
    // -1 while on the recorded route. A missed scene boundary is visible
    // even if the replay never enters another scene.
    s64 rewindDivergenceFrame() const {
        if (mDivergedAt >= 0)
            return mDivergedAt;
        return mCurFrame >= mExpectedFrame ? mExpectedFrame : -1;
    }
    bool hasRewindDivergence() const { return rewindDivergenceFrame() >= 0; }
    void applyCommand(const Command* cmd);
    void exeUpdate();
    void exeWait() {};
    bool updateDir();
    bool adoptDirectory(nn::fs::DirectoryEntry* entryBuffer, s64 entryCount);
    hk::Result tryStartScript();
    hk::Result tryLoadScript();
    bool hasStartTasks() const { return mStartTasks.load(std::memory_order_relaxed) != 0; }
    bool resolvePendingStart(al::Scene* scene);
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
    // Off by default: scripts recorded with the old /tp keep their exact motion.
    bool mIsTeleportThroughWalls = false;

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
    enum { End = 1, Seek = 2, Kill = 4 };
    unsigned char mFinishTasks = 0;
    bool mReloading = false;
    u32 mTarget = 0;
    bool mPauseAtTarget = true;
    bool mKeepSpeedAtTarget = false;
    u32 mUserSpeed = 0;
    u32 mSavedSpeed = 1;
    u32 mSavedUntil = 0;
    bool mSavedDone = false;
    void finishRewindFrame();
    void tryKillForRewind();
    void cancelRewind();
    // The loader publishes the scene once. The movement hook consumes the event
    // together with any pending script start, before reading commands.
    enum { Immediate = 1, Pending = 2, NewStage = 4 };
    std::atomic<unsigned char> mStartTasks{0};
    al::Scene* mInitialStage = nullptr;
    struct Snapshot;
    sead::Heap* mScratchParent = nullptr;
    static constexpr unsigned writerSize = 2 * 1024 * 1024;
    // Do not embed this 2 MiB buffer in the singleton allocated on LunaKitHeap.
    static inline rewindTas::Storage<32> history;
    using Timeline = rewindTas::Checkpoints<Snapshot, decltype(history)::capacity>;
    Timeline mCheckpoints;
    Timeline::Entry* mResume = nullptr;
    Snapshot* mFirstMovement = nullptr;
#ifdef LUNAKIT_TAS_DETERMINISM
    u32 mEndInitRandom[4]{};
    bool mHasEndInitRandom = false;
#endif
    s64 mRecordedThrough = -1;
    s64 mExpectedFrame = -1;
    s64 mDivergedAt = -1;
    void expectNextCheckpoint(u32 frame);
    void markDivergence(s64 frame, const char* reason);
    bool replayBoundary(Timeline::Entry* point, GameDataHolder* holder, const void* random);
    void finishFirstMovement();
    bool mRestored = false;
    u32 mReloadWaitFrames = 0;
    bool shouldResetSoundForRewind() const;
    void clearCheckpoints();
    bool captureCheckpoint(bool first);
    bool selectCheckpoint();
    bool restoreGame(GameDataHolder* holder);
    int mPlacementFrames = 0;
    bool waitingForPlacement();
    bool restorePlayback();
    void beginSeek();
    hk::Result applyPlayerMode();

    al::Scene* mScene = nullptr;
    bool mIsSeparatePlay = false;
};
