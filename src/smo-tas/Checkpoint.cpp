#include "smo-tas/STAS.h"
#include "smo-tas/TasRandom.h"

#include <cstring>

#include "hk/hook/InstrUtil.h"
#include "hk/hook/Trampoline.h"
#include "sead/heap/seadFrameHeap.h"
#include "sead/heap/seadHeapMgr.h"
#include "sead/stream/seadRamStream.h"
#include "al/Library/Controller/JoyPadAccelerometerAddon.h"
#include "al/Library/Controller/PadGyroAddon.h"
#include "al/Library/Yaml/ByamlIter.h"
#include "al/Library/Yaml/Writer/ByamlWriter.h"
#include "game/MapObj/ChangeStageInfo.h"
#include "game/System/GameDataFile.h"
#include "game/System/GameDataFunction.h"
#include "game/System/GameDataHolder.h"
#include "game/System/GameDataHolderWriter.h"
#include "game/System/GameProgressData.h"
#include "game/System/SaveDataAccessFunction.h"
#include "game/System/WorldList.h"
#include "game/System/WorldWarpTalkData.h"
#include "compat/Layout.h"
#include "devgui/DevGuiManager.h"
#include "helpers/GetHelper.h"
#include "helpers/TasController.h"
#include "logger/Logger.hpp"

namespace {
const compat::Layout* layout;
bool installed;
constexpr int maxWorlds = sNumWorlds;

static_assert(offsetof(WorldWarpTalkData, mPrev) == 0x10);
static_assert(offsetof(WorldWarpTalkData, mTipsId) == 0x20);
static_assert(offsetof(GameDataHolder, mPlayingFile) == 0x20);
static_assert(offsetof(GameDataHolder, mIsStageChanging) == 0x49);
static_assert(offsetof(GameProgressData, mHomeStatus) == 0x34);
static_assert(offsetof(GameProgressData, mIsFirstTimeWorld) == 0x48);
static_assert(offsetof(GameProgressData, mWaterfallWorldProgress) == 0x50);

template<class T>
T& field(void* obj, unsigned offset) {
    return *reinterpret_cast<T*>(static_cast<unsigned char*>(obj) + offset);
}

// Never retain a game's SafeString (its data pointer often refers into itself).
template<int N = 128>
struct Text {
    char value[N];
    void set(const char* source) {
        const auto len = strnlen(source, N - 1);
        memcpy(value, source, len);
        value[len] = 0;
    }
    void read(GameDataFile* file, unsigned offset) {
        set(field<sead::FixedSafeString<N>>(file, offset).cstr());
    }
    void write(GameDataFile* file, unsigned offset) const {
        field<sead::FixedSafeString<N>>(file, offset).format("%s", value);
    }
};

// The flight itself consumes talk flags and advances Tips (capped at 16).
// The stage snapshot is already too late to infer the previous values.
struct TalkState {
    int size, tips;
    bool prev[maxWorlds], next[maxWorlds], koopa, raid;

    void read(GameDataFile* file) {
        auto* talk = field<WorldWarpTalkData*>(file, layout->GameDataFile_mWorldWarpTalkData);
        if (!talk || talk->mSize <= 0 || talk->mSize > maxWorlds)
            return;
        size = talk->mSize;
        tips = talk->mTipsId;
        memcpy(prev, talk->mPrev, size);
        memcpy(next, talk->mNext, size);
        koopa = talk->mIsTalkFindKoopa;
        raid = talk->mIsTalkBossRaid;
    }

    void write(GameDataFile* file) const {
        auto* talk = field<WorldWarpTalkData*>(file, layout->GameDataFile_mWorldWarpTalkData);
        if (!size || !talk || talk->mSize != size)
            return;
        talk->mTipsId = tips;
        memcpy(talk->mPrev, prev, size);
        memcpy(talk->mNext, next, size);
        talk->mIsTalkFindKoopa = koopa;
        talk->mIsTalkBossRaid = raid;
    }
};
TalkState departing;

struct SceneEntry {
    TalkState flight;
    Text<> stage, start, checkpoint, checkpointStage, restart, previous, returnId;
    Text<256> warpObj;
    Text<> changeId, placement, wipe;
    int scenario, race, priority, world, prevWorld, nextWorld, started;
    ChangeStageInfo::SubScenarioType sub;
    bool request, returning, first, warpCheckpoint, miss, toHome, award, hole, warp, alreadyWarp;
    GameProgressData::HomeStatus home;
    GameProgressData::WaterfallWorldProgress waterfall;
    bool firstVisit[maxWorlds];
    int scenarios[maxWorlds], scenarioOverride;
    int worlds;

    void read(GameDataFile* file, const char* name, int number);
    bool enter(GameDataHolder* holder, bool sceneStart) const;
};

// startStage consumes arrival flags. Keep only the current scene's entry
// metadata until endInit publishes it to the movement thread, even if the user
// starts a script later in the scene. No save or heap allocation here.
SceneEntry current;

void SceneEntry::read(GameDataFile* file, const char* name, int number) {
    stage.set(name);
    scenario = number;
    scenarioOverride = field<int>(file, layout->GameDataFile_mScenarioOverride);
    auto* info = field<ChangeStageInfo*>(file, layout->GameDataFile_mChangeStageInfo);
    if (info && !strcmp(name, info->getStageName())) {
        request = true;
        changeId.set(info->getChangeStageId());
        placement.set(info->getPlacementString());
        wipe.set(info->mWipeType.cstr());
        returning = info->isReturn();
        sub = info->getSubScenarioType();
        priority = info->mHintPriority;
    }
    race = field<int>(file, layout->GameDataFile_mRaceType);
    previous.read(file, layout->GameDataFile_mPrevStageName);
    returnId.read(file, layout->GameDataFile_mReturnId);
    warpObj.read(file, layout->GameDataFile_mCheckpointWarpObjId);
    alreadyWarp = field<bool>(file, layout->GameDataFile_mAlreadyWarp);
    warp = field<int>(file, layout->GameDataFile_mWorldWarp) == 1;
    if (warp)
        flight = departing;
    departing = {};
    world = field<int>(file, layout->GameDataFile_mCurrentWorldId);
    prevWorld = field<int>(file, layout->GameDataFile_mPrevWorldId);
    nextWorld = field<int>(file, layout->GameDataFile_mNextWorldId);
    first = field<bool>(file, layout->GameDataFile_mIsEnterStageFirst);
    warpCheckpoint = field<bool>(file, layout->GameDataFile_mIsWarpCheckpoint);
    miss = field<bool>(file, layout->GameDataFile_mMissRestart);
    toHome = field<bool>(file, layout->GameDataFile_mReturnToHome);
    award = field<bool>(file, layout->GameDataFile_mAwardSpecial);
    hole = field<bool>(file, layout->GameDataFile_mWorldWarpHole);
    auto* progress = field<GameProgressData*>(file, layout->GameDataFile_mGameProgressData);
    home = progress->mHomeStatus;
    waterfall = progress->mWaterfallWorldProgress;
    worlds = progress->mWorldList->mWorldList.size();
    if (worlds > 0 && worlds <= maxWorlds) {
        memcpy(firstVisit, progress->mIsFirstTimeWorld, worlds);
        memcpy(scenarios, field<int*>(file, layout->GameDataFile_mScenarios), worlds * sizeof(int));
    }
    auto* objects = field<UniqObjInfo*>(file, layout->GameDataFile_mStartedObj);
    while (objects && started < 512 && *objects[started].stageName.cstr())
        ++started;
}

void startStage(GameDataHolder* holder, const char* stage, int scenario) {
    auto* file = holder->getGameDataFile();
    current = {};
    current.read(file, stage, scenario);
    holder->startStage(stage, scenario);
    // These are the *effective* IDs used by StageScene to place the player.
    current.start.read(file, layout->GameDataFile_mPlayerStartId);
    current.checkpoint.read(file, layout->GameDataFile_mCheckpointName);
    current.checkpointStage.read(file, layout->GameDataFile_mCheckpointStage);
    current.restart.read(file, layout->GameDataFile_mRestartPoint);
}

bool SceneEntry::enter(GameDataHolder* holder, bool sceneStart) const {
    auto* file = holder->getGameDataFile();
    auto* progress = field<GameProgressData*>(file, layout->GameDataFile_mGameProgressData);
    if (sceneStart || warp) {
        // The packed save is from movement, after startStage consumed the
        // first visit, selected the next HomeStatus and started demo objects.
        progress->mHomeStatus = home;
        progress->mWaterfallWorldProgress = waterfall;
        if (worlds > 0 && worlds <= maxWorlds && worlds == progress->mWorldList->mWorldList.size())
            memcpy(progress->mIsFirstTimeWorld, firstVisit, worlds);
    }
    if (sceneStart) {
        auto* objects = field<UniqObjInfo*>(file, layout->GameDataFile_mStartedObj);
        for (int i = started; objects && i < 512 && *objects[i].stageName.cstr(); ++i) {
            objects[i].stageName.clear();
            objects[i].objId.clear();
        }
    }
    field<int>(file, layout->GameDataFile_mCurrentWorldId) = world;
    field<int>(file, layout->GameDataFile_mWorldWarp) = 0;
    field<bool>(file, layout->GameDataFile_mAlreadyWarp) = alreadyWarp;
    if (warp) {
        // Going through the native travel request matters for interrupted
        // flights (HomeStatus selects Cloud / Ruined) and arrival demos.
        flight.write(file);
        GameDataFunction::tryChangeNextStageWithDemoWorldWarp(holder, stage.value);
        if (!GameDataFunction::isPlayDemoWorldWarp(holder))
            return false;
    } else {
        ChangeStageInfo info(holder, request ? changeId.value : start.value, stage.value, returning, scenario, sub);
        if (request) {
            info.mPlacementString.format("%s", placement.value);
            info.mWipeType.format("%s", wipe.value);
            info.mHintPriority = priority;
        }
        holder->changeNextStage(&info, race);
        if (!holder->mIsStageChanging)
            return false;
    }
    // changeNextStage replaces some of these with defaults. The save only
    // contains PlayerStartIdForSave, which need not be the live entrance.
    field<int>(file, layout->GameDataFile_mScenarioNoPlacement) = scenario;
    field<int>(file, layout->GameDataFile_mScenarioOverride) = scenarioOverride;
    if (sceneStart && worlds > 0 && worlds <= maxWorlds && worlds == progress->mWorldList->mWorldList.size())
        memcpy(field<int*>(file, layout->GameDataFile_mScenarios), scenarios, worlds * sizeof(int));
    field<int>(file, layout->GameDataFile_mPrevWorldId) = prevWorld;
    field<int>(file, layout->GameDataFile_mNextWorldId) = nextWorld;
    field<bool>(file, layout->GameDataFile_mIsEnterStageFirst) = first;
    field<bool>(file, layout->GameDataFile_mIsWarpCheckpoint) = warpCheckpoint;
    field<bool>(file, layout->GameDataFile_mMissRestart) = miss;
    field<bool>(file, layout->GameDataFile_mReturnToHome) = toHome;
    field<bool>(file, layout->GameDataFile_mAwardSpecial) = award;
    field<bool>(file, layout->GameDataFile_mWorldWarpHole) = hole;
    previous.write(file, layout->GameDataFile_mPrevStageName);
    returnId.write(file, layout->GameDataFile_mReturnId);
    warpObj.write(file, layout->GameDataFile_mCheckpointWarpObjId);
    start.write(file, layout->GameDataFile_mPlayerStartId);
    checkpoint.write(file, layout->GameDataFile_mCheckpointName);
    checkpointStage.write(file, layout->GameDataFile_mCheckpointStage);
    restart.write(file, layout->GameDataFile_mRestartPoint);
    return true;
}

struct Addons {
    sead::AccelerometerAddon* accel;
    al::PadGyroAddon* gyro;
    bool find(al::NpadController* pad, int side) {
        using Id = sead::ControllerDefine;
        auto* a = TasController::getAddonByOrder(pad, Id::cAddon_Accelerometer, side);
        auto* g = TasController::getAddonByOrder(pad, Id::cAddon_Gyro, side);
        if (!a || !g || a->mController != pad || g->mController != pad ||
            a->mId != Id::cAddon_Accelerometer || g->mId != Id::cAddon_Gyro)
            return false;
        accel = static_cast<sead::AccelerometerAddon*>(a);
        gyro = static_cast<al::PadGyroAddon*>(g);
        return true;
    }
};

struct PadState {
    sead::BitFlag32 hold, trigger, release, repeat;
    decltype(al::NpadController::mPadHoldCounts) counts;
    int idle, sensors;
    nn::hid::NpadStyleTag style;
    sead::Vector2f left, right;
    bool synthetic, active[2];
    struct Motion {
        bool present, enabled, status;
        sead::Vector3f acceleration, velocity, angle, side, up, front;
    } motion[2];

    void read(al::NpadController* pad) {
        hold = pad->mPadHold;
        trigger = pad->mPadTrig;
        release = pad->mPadRelease;
        repeat = pad->mPadRepeat;
        memcpy(counts, pad->mPadHoldCounts, sizeof(counts));
        idle = pad->mIdleFrame;
        left = pad->mLeftStick;
        right = pad->mRightStick;
        sensors = pad->mSixAxisSensorCount;
        style = pad->mNpadStyleIndex;
        for (int i = 0; i < 2; ++i) {
            Addons pair;
            if (!pair.find(pad, i))
                break;
            auto* g = pair.gyro;
            motion[i] = {true, pair.accel->mIsEnable, field<bool>(g, layout->PadGyroAddon_mGyroStatus),
                         pair.accel->mAcceleration, g->mAngularVelocity, g->mAngle, g->mSide, g->mUp, g->mFront};
        }
    }

    void write(al::NpadController* pad, Addons* pairs) const {
        pad->mPadHold = hold;
        pad->mPadTrig = trigger;
        pad->mPadRelease = release;
        pad->mPadRepeat = repeat;
        memcpy(pad->mPadHoldCounts, counts, sizeof(counts));
        pad->mIdleFrame = idle;
        pad->mLeftStick = left;
        pad->mRightStick = right;
        if (synthetic) {
            pad->mSixAxisSensorCount = sensors;
            pad->mNpadStyleIndex = style;
        }
        for (int i = 0; i < 2 && motion[i].present; ++i) {
            const auto& m = motion[i];
            pairs[i].accel->mIsEnable = m.enabled;
            pairs[i].accel->mAcceleration = m.acceleration;
            auto* g = pairs[i].gyro;
            field<bool>(g, layout->PadGyroAddon_mGyroStatus) = m.status;
            g->mAngularVelocity = m.velocity;
            g->mAngle = m.angle;
            g->mSide = m.side;
            g->mUp = m.up;
            g->mFront = m.front;
        }
    }
};

bool validSave(const u8* data) {
    // ByamlIter verifies the header. The game's reader resets empty files
    // (IsPlayDemoOpening), so such a file cannot be a restore point.
    al::ByamlIter root(data);
    bool opening = true;
    return root.mRootNode && root.tryGetBoolByKey(&opening, "IsPlayDemoOpening") && !opening;
}
} // namespace

struct STAS::Snapshot {
    SceneEntry entry;
    TalkState talk;
    GameDataFile* file;
    int slot;
    bool sceneStart, saveRequested;
    u32 saveFrame, random[4];
    u64 cursor, previous[2];
    s64 frame, next;
    const char* mario;
    const char* cap;
    bool absolute, separate, warned;
    u32 speed, until;
    bool done;
    PadState pads[2];

    bool canRestore(GameDataHolder* holder) const {
        return holder && holder->getGameDataFile() == file && holder->getPlayingFileId() == slot &&
               !holder->mNextFile && !holder->mIsStageChanging && holder->getSaveDataAccessSequence() &&
               SaveDataAccessFunction::isDoneSave(holder);
    }
};

void STAS::clearCheckpoints() {
    mCheckpoints.clear(DevGuiManager::instance()->getHeap());
}

bool STAS::captureCheckpoint(bool first) {
    auto* holder = tryGetGameDataHolder();
    auto* file = holder ? holder->getGameDataFile() : nullptr;
    auto* random = TasRandom::state();
    const int slot = file ? holder->getPlayingFileId() : -1;
    const char* stage = file ? GameDataFunction::getCurrentStageName(holder) : nullptr;
    if (!installed || !stage || !random || !*current.stage.value || slot < 0 || slot >= 5 ||
        strcmp(current.stage.value, stage))
        return false;
    auto* heap = DevGuiManager::instance()->getHeap();
    while (heap->getMaxAllocatableSize(8) < writerSize + 4096) {
        if (!mCheckpoints.evict(heap))
            return false;
    }
    // The native writer uses a 2 MiB frame heap. Its temporary nodes are
    // reclaimed together. Do not borrow the game's live autosave workspace.
    struct Scratch {
        sead::Heap* heap;
        ~Scratch() {
            if (heap)
                heap->destroy();
        }
    } scratch{sead::FrameHeap::tryCreate(writerSize, "TasByaml", heap)};
    if (!scratch.heap)
        return false;
    sead::ScopedCurrentHeapSetter scope(scratch.heap);
    al::ByamlWriter writer(scratch.heap, false);
    if (!file->tryWriteByByaml(&writer))
        return false;
    const auto len = writer.calcPackSize();
    if (len < 16 || len > writerSize)
        return false;
    auto* point = mCheckpoints.allocate(heap, static_cast<u32>(mCurFrame + 1), len);
    if (!point)
        return false;
    auto& s = point->state;
    {
        sead::RamWriteStream stream(point->data(), len, sead::Stream::Modes::Binary);
        writer.write(&stream);
        if (stream.mSrc.mCurrentPos != len || !validSave(point->data())) {
            mCheckpoints.discardNewest(heap);
            return false;
        }
    }
    s.entry = current;
    s.talk.read(file);
    s.file = file;
    s.slot = slot;
    s.sceneStart = first;
    s.saveRequested = holder->mIsRequireSave;
    s.saveFrame = holder->mRequireSaveFrame;
    s.frame = mCurFrame;
    s.next = mNextFrame;
    s.cursor = mScript->cursor();
    // Section names point into this same retained script.
    s.mario = mCurMarTASer;
    s.cap = mCurCapTASer;
    s.absolute = mIsUseAbsJoystick;
    s.separate = mScript->is2P();
    s.warned = mWarnedMotion;
    s.speed = seeking() ? mSavedSpeed : mSpeed;
    s.until = seeking() ? mSavedUntil : mSpeedupFrame;
    s.done = seeking() ? mSavedDone : mIsSpeedupDone;
    for (int i = 0; i < (s.separate ? 2 : 1); ++i) {
        auto* pad = TasController::get(i);
        if (!pad || (i && pad == TasController::get(0))) {
            mCheckpoints.discardNewest(heap);
            return false;
        }
        s.previous[i] = mPrevButtons[i];
        s.pads[i].synthetic = mMotionControllers[i] == pad;
        memcpy(s.pads[i].active, mActiveMotion[i], sizeof(mActiveMotion[i]));
        s.pads[i].read(pad);
    }
    memcpy(s.random, random, sizeof(s.random));
    Logger::log("TAS checkpoint frame=%u stage=%s scenario=%d start=%s placement=%s warp=%d bytes=%u first=%d\n",
                point->frame, current.stage.value, current.scenario, current.start.value, current.placement.value,
                current.warp, len, first);
    return true;
}

bool STAS::selectCheckpoint() {
    auto* point = mCheckpoints.atOrBefore(mTarget);
    if (!point || !point->state.canRestore(tryGetGameDataHolder()) || !validSave(point->data()))
        return false;
    mResume = point;
    return true;
}

bool STAS::restoreGame(GameDataHolder* holder) {
    const auto& s = mResume->state;
    if (!s.canRestore(holder) || !validSave(mResume->data()))
        return false;
    Logger::log("Rewind: checkpoint=%u target=%u stage=%s scenario=%d%s\n", mResume->frame, mTarget,
                s.entry.stage.value, s.entry.scenario, s.sceneStart ? "" : " mid-scene start, best effort");
    // Initialize the playing file only. Holder::initializeData wipes all five.
    s.file->initializeData();
    if (!s.file->tryReadByamlData(mResume->data()))
        return false;
    holder->setPlayingFileId(s.slot);
    holder->mIsRequireSave = s.saveRequested;
    holder->mRequireSaveFrame = s.saveFrame;
    mRestored = s.entry.enter(holder, s.sceneStart);
    return mRestored;
}

bool STAS::restorePlayback() {
    const auto& s = mResume->state;
    auto* random = TasRandom::state();
    auto* holder = tryGetGameDataHolder();
    if (!random || !holder || holder->getGameDataFile() != s.file ||
        strcmp(s.entry.stage.value, current.stage.value) || s.entry.scenario != current.scenario ||
        (s.entry.request && !s.entry.warp && strcmp(s.entry.placement.value, current.placement.value)) ||
        strcmp(s.entry.start.value, current.start.value) || strcmp(s.entry.checkpoint.value, current.checkpoint.value) ||
        strcmp(s.entry.restart.value, current.restart.value))
        return false;
    Addons pairs[2][2];
    al::NpadController* pads[2] = {};
    for (int i = 0; i < (s.separate ? 2 : 1); ++i) {
        pads[i] = TasController::get(i);
        if (!pads[i] || (i && pads[0] == pads[1]))
            return false;
        for (int j = 0; j < 2; ++j)
            if (s.pads[i].motion[j].present && !pairs[i][j].find(pads[i], j))
                return false;
    }
    for (int i = 0; i < (s.separate ? 2 : 1); ++i) {
        mPrevButtons[i] = s.previous[i];
        if (s.pads[i].synthetic) {
            mMotionControllers[i] = pads[i];
            mOriginalSensorCounts[i] = pads[i]->mSixAxisSensorCount;
            mOriginalStyles[i] = static_cast<u32>(pads[i]->mNpadStyleIndex);
        }
        memcpy(mActiveMotion[i], s.pads[i].active, sizeof(mActiveMotion[i]));
        s.pads[i].write(pads[i], pairs[i]);
    }
    s.talk.write(s.file);
    mCurFrame = s.frame;
    mNextFrame = s.next;
    mScript->restoreCursor(s.cursor);
    mCurMarTASer = s.mario;
    mCurCapTASer = s.cap;
    mIsUseAbsJoystick = s.absolute;
    mIsSeparatePlay = s.separate;
    mWarnedMotion = s.warned;
    mSavedSpeed = s.speed;
    mSavedUntil = s.until;
    mSavedDone = s.done;
    Logger::log("Rewind: resume frame=%u stage=%s scenario=%d start=%s placement=%s warp=%d\n",
                mResume->frame, current.stage.value, current.scenario, current.start.value, current.placement.value, current.warp);
    memcpy(random, s.random, sizeof(s.random));
    return true;
}

bool STAS::installCheckpointHooks(bool v130) {
    TasRandom::init(v130);
    layout = v130 ? &compat::layout130 : &compat::layout100;
    // exeDestroy checks world warp twice. Force old stage resources to be
    // disposed on the first check. Only swap data at the second, after
    // deletion, before choosing DemoWorldWarp or LoadStage.
    auto dispose = +[](GameDataHolder* holder) {
        auto* tas = STAS::instance();
        return (tas && tas->mReloading && tas->mResume && !tas->mRestored) || GameDataFunction::isPlayDemoWorldWarp(holder);
    };
    auto restore = +[](GameDataHolder* holder) {
        auto* tas = STAS::instance();
        if (tas && tas->mReloading && tas->mResume && !tas->mRestored && !tas->restoreGame(holder)) {
            Logger::log("Rewind: restore refused after scene destruction\n");
            tas->endScript();
        }
        const bool flight = GameDataFunction::isPlayDemoWorldWarp(holder);
        departing = {};
        if (flight)
            departing.read(holder->getGameDataFile());
        return flight;
    };
    struct Site { uintptr_t offset, original, replacement; };
    const uintptr_t warp = v130 ? 0x4d6720 : 0x52b3e8;
    const Site sites[] = {
        {v130 ? 0x46ea78u : 0x4c88a4u, v130 ? 0x4db250u : 0x52f8c0u, reinterpret_cast<uintptr_t>(&startStage)},
        {v130 ? 0x4b6094u : 0x5101e0u, warp, reinterpret_cast<uintptr_t>(dispose)},
        {v130 ? 0x4b62c8u : 0x510474u, warp, reinterpret_cast<uintptr_t>(restore)},
    };
    static hk::hook::HookOneInstr calls[3];
    const auto* module = hk::ro::getMainModule();
    auto code = module->text();
    unsigned count = 0;
    for (const auto& site : sites) {
        const auto pc = code.start() + site.offset;
        const auto delta = site.replacement - pc;
        if (site.offset + 4 > code.size() || (delta & 3) || delta + 0x8000000u >= 0x10000000u ||
            *reinterpret_cast<const u32*>(pc) != hk::hook::makeBL(site.offset, site.original) ||
            calls[count].installAtOffset(module, site.offset, hk::hook::makeBL(pc, site.replacement)).failed()) {
            while (count)
                calls[--count].uninstall();
            return false;
        }
        ++count;
    }
    installed = true;
    return true;
}
