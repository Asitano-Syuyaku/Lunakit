#include "ghost/GhostManager.h"

#include <cstring>
#include <limits>

#include "nn/fs/fs_directories.h"
#include "nn/fs/fs_files.h"
#include "nn/fs/fs_types.h"

#include "sead/heap/seadHeapMgr.h"

#include "al/Library/LiveActor/ActorActionFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/LiveActor/LiveActorFlag.h"
#include "al/Library/Nerve/NerveSetupUtil.h"
#include "al/Library/Nerve/NerveUtil.h"

#include "game/Player/HackCap.h"
#include "game/Player/HackCapJointControlKeeper.h"
#include "game/Player/PlayerAnimator.h"
#include "game/Util/PlayerUtil.h"

#include "devgui/DevGuiManager.h"
#include "helpers/GetHelper.h"
#include "helpers/fsHelper.h"
#include "logger/Logger.hpp"
#include "smo-tas/STAS.h"

namespace {
NERVE_IMPL(GhostManager, Record);
NERVE_IMPL(GhostManager, Wait);
NERVE_IMPL(GhostManager, RecordEnd);
NERVES_MAKE_STRUCT(GhostManager, Record, Wait, RecordEnd);

}  // namespace

SEAD_SINGLETON_DISPOSER_IMPL(GhostManager);

GhostManager::GhostManager() : al::NerveExecutor("GhostManager") {
    sead::ScopedCurrentHeapSetter heapSetter(DevGuiManager::instance()->getHeap());
    ghosts.allocBuffer(MAX_GHOST_COUNT, DevGuiManager::instance()->getHeap());
    for (int i = 0; i < ghosts.capacity(); i++)
        ghosts.pushBack(new Ghost());
    initNerve(&NrvGhostManager.Wait, 0);
    nn::fs::CreateDirectory("sd:/smo/tas");
    nn::fs::CreateDirectory(REPLAY_SAVEPATH);
    updateDir();
}

GhostManager::~GhostManager() {
    ghosts.freeBuffer();
}

void GhostManager::init(const al::ActorInitInfo& info) {
    for (auto& ghost : ghosts)
        ghost.removePuppet();
    mIsPuppetSceneStarted = false;
    int ghostIdx = 0;
    for (auto& ghost : ghosts) {
        if (ghostIdx >= mMaxGhostNum)
            return;
        ghost.init(info);
        ghostIdx++;
    }
}

void GhostManager::updateGhostNerve() {
    mIsPuppetSceneStarted = true;
    if (ghosts.isEmpty())
        return;
    for (int i = 0; i < mMaxGhostNum; i++)
        if (ghosts.at(i))
            ghosts.at(i)->updateNerve();
}

bool GhostManager::tryStartRecord() {
    sead::ScopedCurrentHeapSetter heapSetter(DevGuiManager::instance()->getHeap());
    auto* tas = STAS::instance();
    if (!tas || !tas->hasScript())
        return false;
    mReplayPath = sead::FormatFixedSafeString<256>(REPLAY_SAVEPATH "/%s", tas->getScriptName());
    Logger::log("%s\n", mReplayPath.cstr());
    auto* heap = DevGuiManager::instance()->getHeap();
    Logger::log("LunaKit heap before recording: free=%zu max=%zu\n", (size_t)heap->getFreeSize(), (size_t)heap->getMaxAllocatableSize(8));
    // OScript* script = tas->getScript();
    // mFrameLength = script->mFrames[script->mFrameCount - 1].mStep;

    delete[] mFrames;
    mFrames = nullptr;
    mFrameCapacity = 0;
    mFrameLength = 0;
    // A failed allocation halts the game, so a long script that does not fit is not recorded.
    const size_t frames = tas->getScript()->getFrames();
    if (frames > heap->getMaxAllocatableSize(alignof(ReplayFrame)) / sizeof(ReplayFrame)) {
        Logger::log("Recording skipped: not enough contiguous LunaKit heap\n");
        return false;
    }
    mFrameCapacity = frames;
    mFrames = new ReplayFrame[mFrameCapacity];
    //    static const uint workBufSize = sizeof(ReplayFrame)* mFrameLength;
    //    mWorkBuf = new u8[workBufSize];
    //    sead::Stream::Modes streamMode = sead::Stream::Modes::Binary;
    //    mRamStream = new sead::RamStreamSrc(mWorkBuf, workBufSize);
    //    mWriteStream = new DevGuiWriteStream(mRamStream, streamMode);
    al::setNerve(this, &NrvGhostManager.Record);
    return true;
}

void GhostManager::endRecord() {
    al::setNerve(this, &NrvGhostManager.Wait);
    recordEnd();
}

void GhostManager::recordEnd() {
    sead::ScopedCurrentHeapSetter heapSetter(DevGuiManager::instance()->getHeap());
    mFrameLength = 0;
    mPlayer = nullptr;
    delete[] mFrames;
    mFrames = nullptr;
    mFrameCapacity = 0;
    //    delete[] mWorkBuf;
    //    delete mRamStream;
    //    delete mWriteStream;
}

void GhostManager::tryStartReplay() {
    sead::ScopedCurrentHeapSetter heapSetter(DevGuiManager::instance()->getHeap());
    endReplay();
    int ghostIdx = 0;
    for (int i = 0; i < mEntryCount; i++) {
        if (!mActiveReplays[i])
            continue;

        if (ghostIdx >= mMaxGhostNum || ghostIdx >= ghosts.size()) {
            Logger::log("Too many active replays, ignoring the rest\n");
            break;
        }

        nn::fs::DirectoryEntry& curEntry = mEntries[i];
        sead::FormatFixedSafeString<256> scriptPath(REPLAY_SAVEPATH "/%s", curEntry.mName);
        nn::fs::FileHandle handle;
        hk::Result r = nn::fs::OpenFile(&handle, scriptPath.cstr(), nn::fs::OpenMode::OpenMode_Read).GetInnerValueForDebug();
        if (r.failed())
            continue;

        s32 frameCount = curEntry.mFileSize / sizeof(ReplayFrame);
        if (frameCount <= 0) {
            nn::fs::CloseFile(handle);
            continue;
        }

        if (static_cast<size_t>(frameCount) > DevGuiManager::instance()->getHeap()->getMaxAllocatableSize(alignof(ReplayFrame)) / sizeof(ReplayFrame)) {
            nn::fs::CloseFile(handle);
            Logger::log("Ghost skipped: not enough contiguous LunaKit heap\n");
            continue;
        }
        auto* frames = new ReplayFrame[frameCount];
        r = nn::fs::ReadFile(handle, 0, frames, frameCount * sizeof(ReplayFrame)).GetInnerValueForDebug();
        nn::fs::CloseFile(handle);
        if (r.failed()) {
            delete[] frames;
            continue;
        }
        if (!ghosts.at(ghostIdx))
            Logger::log("Current Ghost is null!\n");
        ghosts.at(ghostIdx++)->startReplay(frames, frameCount);
    }
}

void GhostManager::dropStalePuppets() {
    if (mScene && mScene == tryGetScene())
        return;
    // Puppets made for a scene that has not started running yet (end of a load) are fresh.
    if (mScene && !mIsPuppetSceneStarted)
        return;
    for (auto& ghost : ghosts)
        ghost.removePuppet();
}

void GhostManager::endReplay() {
    dropStalePuppets();
    for (auto& ghost : ghosts)
        ghost.endReplay();
}

void GhostManager::exeWait() {}

void GhostManager::exeRecord() {
    Logger::log("Ghost Manager: exeRecord\n");
    auto* tas = STAS::instance();
    if (!tas || !tas->isRunning())
        return;
    Logger::log("    TAS is running!\n");
    mPlayer = tryGetPlayerActorHakoniwa(mScene);
    if (!mPlayer)
        return;
    Logger::log("    Player exists!\n");
    const u32 step = mFrameLength;
    if (!mFrames || step >= mFrameCapacity || step >= tas->getFrameCount() || tas->getCurFrame() >= tas->getFrameCount()) {
        al::setNerve(this, &NrvGhostManager.RecordEnd);
        return;
    }
    Logger::log("    TAS is still running!\n");
    sead::SafeString pAnim = mPlayer->mAnimator->mCurAnim;
    Logger::log("    Player Animation: %s\n", pAnim.cstr());
    const char* capAnim = al::getActionName(mPlayer->mHackCap);
    Logger::log("    Cap Anim: %s\n", capAnim);
    mFrames[step].playerAnim = PlayerAnims::FindEnum(pAnim.cstr());
    Logger::log("    PlayerAnims::FindEnum: %d\n", mFrames[step].playerAnim);
    if (capAnim)
        mFrames[step].capAnim = PlayerAnims::FindEnum(capAnim);
    for (int i = 0; i < 6; i++)
        mFrames[step].blendWeights[i] = mPlayer->mAnimator->getBlendWeight(i);
    mFrames[step].pTrans = al::getTrans(mPlayer);
    mFrames[step].pRotation = al::getQuat(mPlayer);
    mFrames[step].cTrans = al::getTrans(mPlayer->mHackCap);
    mFrames[step].cRotation = al::getQuat(mPlayer->mHackCap);
    mFrames[step].cJoint = mPlayer->mHackCap->mHackCapJointControlKeeper->mJointRot;
    mFrames[step].cSkew = mPlayer->mHackCap->mHackCapJointControlKeeper->mSkew;
    mFrames[step].isCapVisible = !mPlayer->mHackCap->mFlags->isModelHidden;
    mFrames[step].is2D = rs::isPlayer2D(mPlayer);
    mFrames[step].isHack = false;
    ++mFrameLength;
    Logger::log("    End of GhostManager::exeRecord()\n");
}

void GhostManager::exeRecordEnd() {
    if (al::isFirstStep(this)) {
        write();
        recordEnd();
    }
    al::setNerve(this, &NrvGhostManager.Wait);
}

bool GhostManager::updateDir() {
    sead::ScopedCurrentHeapSetter heapSetter(DevGuiManager::instance()->getHeap());
    nn::fs::DirectoryHandle handle{};
    if (nn::fs::OpenDirectory(&handle, REPLAY_SAVEPATH, nn::fs::OpenDirectoryMode_File).IsFailure())
        return false;
    s64 entryCount = 0;
    if (nn::fs::GetDirectoryEntryCount(&entryCount, handle).IsFailure() || entryCount < 0 ||
        static_cast<u64>(entryCount) > std::numeric_limits<size_t>::max() / (sizeof(nn::fs::DirectoryEntry) + sizeof(bool)) ||
        static_cast<u64>(entryCount) * (sizeof(nn::fs::DirectoryEntry) + sizeof(bool)) >
            DevGuiManager::instance()->getHeap()->getMaxAllocatableSize(alignof(void*))) {
        nn::fs::CloseDirectory(handle);
        return false;
    }
    auto* entries = entryCount ? new nn::fs::DirectoryEntry[entryCount] : nullptr;
    if (entryCount && !entries) {
        nn::fs::CloseDirectory(handle);
        return false;
    }
    if (entryCount && nn::fs::ReadDirectory(&entryCount, entries, handle, entryCount).IsFailure()) {
        nn::fs::CloseDirectory(handle);
        delete[] entries;
        return false;
    }
    nn::fs::CloseDirectory(handle);
    auto* active = entryCount ? new bool[entryCount]{} : nullptr;
    if (entryCount && !active) {
        delete[] entries;
        return false;
    }
    for (s64 j = 0; j < mEntryCount; ++j) {
        if (!mActiveReplays[j])
            continue;
        for (s64 i = 0; i < entryCount; ++i)
            if (std::strcmp(entries[i].mName, mEntries[j].mName) == 0) {
                active[i] = true;
                break;
            }
    }
    delete[] mEntries;
    delete[] mActiveReplays;
    mEntries = entries;
    mEntryCount = entryCount;
    mActiveReplays = active;
    return true;
}

hk::Result GhostManager::write() {
    // An empty recording (Record without a running TAS) must not replace an existing replay.
    if (!mFrames || mFrameLength == 0)
        return hk::ResultFailed();
    return FsHelper::writeFileToPath(mFrames, sizeof(ReplayFrame) * mFrameLength, mReplayPath.cstr());
}

void GhostManager::setNerveRecordEnd() {
    al::setNerve(this, &NrvGhostManager.RecordEnd);
}

bool GhostManager::isRecording() {
    return al::isNerve(this, &NrvGhostManager.Record);
}
