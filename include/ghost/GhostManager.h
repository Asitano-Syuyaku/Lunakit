#pragma once

#include "hk/Result.h"

#include "nn/fs/fs_types.h"

#include "sead/container/seadPtrArray.h"
#include "sead/heap/seadDisposer.h"

#include "al/Library/Scene/Scene.h"

#include "game/Player/PlayerActorHakoniwa.h"

#include "ghost/Ghost.h"

#define REPLAY_SAVEPATH "sd:/smo/tas/replay"
#define MAX_GHOST_COUNT 8

class GhostManager : public al::NerveExecutor {
    SEAD_SINGLETON_DISPOSER(GhostManager);
    GhostManager();
    ~GhostManager();

public:
    void init(const al::ActorInitInfo& info);
    void exeWait();
    void exeRecord();
    void exeRecordEnd();
    void updateGhostNerve();

    void detachScene(al::Scene* scene) {
        if (scene != mScene)
            return;
        mScene = nullptr;
        mPlayer = nullptr;
        for (auto& ghost : ghosts)
            ghost.removePuppet();
    }

    void setScene(al::Scene* scene) { mScene = scene; };

    bool tryStartRecord();
    void endRecord();
    void recordEnd();
    bool tryStartReplay();
    void endReplay();
    bool updateDir();
    bool adoptDirectory(nn::fs::DirectoryEntry* entries, s64 entryCount);
    void setNerveRecordEnd();
    bool isRecording();
    bool isReplaying() {
        for (auto& ghost : ghosts)
            if (ghost.isRunning())
                return true;
        return false;
    }

    bool* getActiveReplays() { return mActiveReplays; };

    int* getMaxGhosts() { return &mMaxGhostNum; };

    nn::fs::DirectoryEntry* getReplays() const { return mEntries; };

    s64 getEntryCount() const { return mEntryCount; };

    void setMaxGhosts(int max) { mMaxGhostNum = max; };

private:
    void dropStalePuppets();
    hk::Result write();
    s64 mEntryCount = 0;
    nn::fs::DirectoryEntry* mEntries = nullptr;
    bool* mActiveReplays = nullptr;
    int mMaxGhostNum = 1;
    sead::PtrArray<Ghost> ghosts;
    al::Scene* mScene = nullptr;
    bool mIsPuppetSceneStarted = false;
    PlayerActorHakoniwa* mPlayer = nullptr;
    sead::FixedSafeString<256> mReplayPath;
    u32 mFrameLength = 0;
    u32 mFrameCapacity = 0;
    ReplayFrame* mFrames = nullptr;
};
