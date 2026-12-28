#include "smo-tas/STAS.h"
#include "helpers/FallRescue.h"

#include <cctype>

#include "hk/Result.h"
#include "hk/ValueOrResult.h"
#include "hk/hook/Trampoline.h"
#include "hk/prim/traits/Integer.h"
#include "hk/types.h"

#include "nn/fs/fs_directories.h"

#include "sead/controller/seadControllerMgr.h"
#include "sead/heap/seadHeapMgr.h"
#include "sead/math/seadQuat.h"

#include "al/Library/Camera/CameraUtil.h"
#include "al/Library/Base/StringUtil.h"
#include "al/Library/Controller/InputFunction.h"
#include "al/Library/Controller/JoyPadAccelerometerAddon.h"
#include "al/Library/Controller/NpadController.h"
#include "al/Library/Controller/PadGyroAddon.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/Memory/HeapUtil.h"
#include "al/Library/Nerve/NerveSetupUtil.h"
#include "al/Library/Nerve/NerveUtil.h"
#include "al/Library/Scene/Scene.h"
#include "al/Library/Sequence/Sequence.h"

#include "game/Player/HackCap.h"
#include "game/Player/PlayerActorHakoniwa.h"
#include "game/Sequence/HakoniwaSequence.h"
#include "game/System/GameDataHolder.h"
#include "game/System/GameDataHolderAccessor.h"
#include "game/Util/StageInputFunction.h"

#include <cstring>
#include <limits>

#include "devgui/DevGuiManager.h"
#include "devgui/homemenu/HomeMenuFile.h"
#include "devgui/homemenu/HomeMenuWorlds.h"
#include "devgui/windows/WindowStagePause.h"
#include "ghost/GhostManager.h"
#include "devgui/categories/hotkeys/CategoryReloadScene.h"
#include "helpers/CaptureHelper.h"
#include "helpers/GetHelper.h"
#include "helpers/TasController.h"
#include "compat/Layout.h"
#include "compat/PatchSites.h"
#include "compat/v130/Reimpl.h"
#include "helpers/fsHelper.h"
#include "logger/Logger.hpp"
#include "smo-tas/Script.h"
#ifdef LUNAKIT_TAS_DETERMINISM
#include "smo-tas/TasRandom.h"
#endif

// Shared offsets confirmed by the 1.3.0 controller probes.
static_assert(offsetof(al::NpadController, mPadHold) == 0x114);
static_assert(offsetof(al::NpadController, mLeftStick) == 0x120);
static_assert(offsetof(al::NpadController, mNpadStyleIndex) == 0x180);
static_assert(offsetof(al::NpadController, mSixAxisSensorCount) == 0x184);
static_assert(offsetof(al::PadGyroAddon, mGyroStatus) == compat::layout100.PadGyroAddon_mGyroStatus);

TasController::Lookup TasController::getAddonByOrder = [](const sead::Controller* pad, sead::ControllerDefine::AddonId id, int side) {
    return pad->getAddonByOrder(id, side);
};

static const compat::Layout* sTasLayout = &compat::layout100;

static void enableGyro(al::PadGyroAddon* gyro) {
    *reinterpret_cast<bool*>(reinterpret_cast<unsigned char*>(gyro) + sTasLayout->PadGyroAddon_mGyroStatus) = true;
}

namespace {
NERVE_IMPL(STAS, Update);
NERVE_IMPL(STAS, Wait);

NERVES_MAKE_STRUCT(STAS, Update, Wait)

}  // namespace

SEAD_SINGLETON_DISPOSER_IMPL(STAS);

STAS::STAS() : al::NerveExecutor("STAS") {
    initNerve(&NrvSTAS.Wait, 0);
    if (auto* parent = al::getStationedHeap())
        Logger::log("TAS history: BSS=%u stationed free=%zu max=%zu after LunaKitHeap\n",
                    history.capacity, parent->getFreeSize(), parent->getMaxAllocatableSize(8));
    if (!FsHelper::isDirExist("sd:/smo/tas"))
        nn::fs::CreateDirectory("sd:/smo/tas");
    if (!FsHelper::isDirExist(TAS_SCRIPTPATH))
        nn::fs::CreateDirectory(TAS_SCRIPTPATH);

    updateDir();
}

bool STAS::updateDir() {
    sead::ScopedCurrentHeapSetter heapSetter(DevGuiManager::instance()->getHeap());
    nn::fs::DirectoryHandle handle = {};
    if (nn::fs::OpenDirectory(&handle, TAS_SCRIPTPATH, nn::fs::OpenDirectoryMode_File).IsFailure())
        return false;

    s64 entryCount = 0;
    if (nn::fs::GetDirectoryEntryCount(&entryCount, handle).IsFailure()) {
        nn::fs::CloseDirectory(handle);
        return false;
    }

    if (entryCount < 0 || static_cast<u64>(entryCount) > std::numeric_limits<size_t>::max() / sizeof(nn::fs::DirectoryEntry)) {
        nn::fs::CloseDirectory(handle);
        return false;
    }
    const size_t bytes = static_cast<size_t>(entryCount) * sizeof(nn::fs::DirectoryEntry);
    if (bytes > DevGuiManager::instance()->getHeap()->getMaxAllocatableSize(alignof(void*))) {
        nn::fs::CloseDirectory(handle);
        return false;
    }
    auto* entryBuffer = entryCount ? new nn::fs::DirectoryEntry[entryCount] : nullptr;
    if (entryCount && !entryBuffer) {
        nn::fs::CloseDirectory(handle);
        return false;
    }
    if (entryCount && nn::fs::ReadDirectory(&entryCount, entryBuffer, handle, entryCount).IsFailure()) {
        nn::fs::CloseDirectory(handle);
        delete[] entryBuffer;
        return false;
    }

    nn::fs::CloseDirectory(handle);
    return adoptDirectory(entryBuffer, entryCount);
}

bool STAS::adoptDirectory(nn::fs::DirectoryEntry* entryBuffer, s64 entryCount) {
    // Only .stas files are scripts; notes, exports and backups stay hidden.
    s64 scriptCount = 0;
    for (s64 i = 0; i < entryCount; ++i) {
        const char* name = entryBuffer[i].mName;
        const size_t length = std::strlen(name);
        bool script = length > 5;
        for (size_t c = 0; script && c < 5; ++c)
            script = std::tolower(static_cast<unsigned char>(name[length-5+c])) == ".stas"[c];
        if (script)
            entryBuffer[scriptCount++] = entryBuffer[i];
    }
    entryCount = scriptCount;
    delete[] mEntries;
    mEntries = entryBuffer;
    mEntryCount = entryCount;
    return true;
}

hk::Result STAS::tryStartScript() {
    if (hk::Result r = tryLoadScript(); r.failed())
        return r;

    // Started during a load: the script waits and begins on the first frame
    // the next scene runs (TAS frames only advance with scene movement).
    al::Sequence* seq = tryGetSequence();
    if (!seq || !seq->mCurrentScene || !seq->mCurrentScene->mIsAlive) {
        mStartTasks |= Pending;
        al::setNerve(this, &NrvSTAS.Update);
        Logger::log("TAS start pending until the scene runs\n");
        return hk::ResultSuccess();
    }

    if (hk::Result r = applyPlayerMode(); r.failed())
        return r;

    // The button is processed at draw time. Sample only when movement resumes.
    mStartTasks |= Immediate;
    al::setNerve(this, &NrvSTAS.Update);

    return hk::ResultSuccess();
}

// check if script uses 2 - player mode
hk::Result STAS::applyPlayerMode() {
    al::Sequence* seq = tryGetSequence();
    if (!mScript || !seq || !seq->mCurrentScene || !seq->mCurrentScene->mIsAlive)
        return hk::ResultFailed();

    if (mScript->is2P() != rs::isSeparatePlay(seq->mCurrentScene)) {
        HakoniwaSequence* s = tryGetHakoniwaSequence();
        if (!s || !s->mCurrentScene || !s->mCurrentScene->mIsAlive)
            return hk::ResultFailed();

        if (mScript->is2P()) {
            if (!ControllerAppletFunction::connectControllerSeparatePlay(s->mGamePadSystem))
                return hk::ResultFailed();
            rs::changeSeparatePlayMode(s->mCurrentScene, true);
        } else {
            if (!ControllerAppletFunction::connectControllerSinglePlay(s->mGamePadSystem))
                return hk::ResultFailed();
            rs::changeSeparatePlayMode(s->mCurrentScene, false);
        }
    }
    return hk::ResultSuccess();
}

bool STAS::resolvePendingStart(al::Scene* scene) {
    LK_SCOPE(STAS_resolvePendingStart);
    const auto tasks = mStartTasks.load(std::memory_order_acquire);
    if (!tasks)
        return true;

    const bool first = (tasks & NewStage) && scene == mInitialStage;
    if (first)
        mStartTasks &= ~NewStage;
    if (mReloading) {
        // A world flight can move a different scene while StageScene loads.
        if (!first)
            return true;
        if (mResume && !mRestored) {
            Logger::log("Rewind: stage loaded without restore, stopping playback\n");
            endScript();
            return false;
        }
        if (mResume && waitingForPlacement())
            return false;
        beginSeek();
    } else if (!isRunning() || (!first && !(tasks & (Immediate | Pending)))) {
        return true;
    }

    if (tasks & (Immediate | Pending))
        mStartTasks &= ~(Immediate | Pending);
    if (((tasks & Pending) || mReloading) && applyPlayerMode().failed()) {
        Logger::log("TAS pending start failed: player mode\n");
        endScript();
        return false;
    }
    mReloading = false;
    if (mResume) {
        if (!restorePlayback()) {
            endScript();
            return false;
        }
        mResume = nullptr;
        mRestored = false;
    } else if (tryGetStageScene() == scene) {
        captureCheckpoint(first);
    }
    return true;
}

hk::Result STAS::tryLoadScript() {
    sead::ScopedCurrentHeapSetter heapSetter(DevGuiManager::instance()->getHeap());
    // Finalize a recording before its script is replaced, even if loading fails.
    if (auto* ghosts = GhostManager::instance(); ghosts && ghosts->isRecording())
        ghosts->setNerveRecordEnd();
    endScript();
    updateDir();
    bool isEntryExist = false;
    for (int i = 0; i < mEntryCount; i++) {
        if (al::isEqualString(mEntries[i].mName, mLoadedEntry.mName)) {
            mLoadedEntry = mEntries[i];
            mEntryLoaded = true;
            isEntryExist = true;
        }
    }
    if (!isEntryExist)
        return hk::ResultNotFound();
    al::StringTmp<0x100> scriptPath(TAS_SCRIPTPATH "/%s", mLoadedEntry.mName);

    mScript = new Script(DevGuiManager::instance()->getHeap());
    if (mScript->load(scriptPath.cstr()).failed()) {
        endScript();
        return hk::ResultFailed();
    };

    if (mScript->getPlayerCount() < 1 || mScript->getPlayerCount() > 2) {
        Logger::log("Invalid player count (expected 1 or 2)\n");
        endScript();
        return hk::ResultInvalidArgument();
    }

    return hk::ResultSuccess();
}

void STAS::endScript(bool preserveMotion) {
    sead::ScopedCurrentHeapSetter heapSetter(DevGuiManager::instance()->getHeap());
    al::setNerve(this, &NrvSTAS.Wait);
    cancelRewind();
    mFinishTasks &= ~End;
    mStartTasks &= NewStage;
    clearCheckpoints();
    mCurFrame = -1;
    mNextFrame = -1;
    mPrevButtons.fill(0);
    mIsUseAbsJoystick = false;
    mCurMarTASer = "";
    mCurCapTASer = "";
    if (preserveMotion)
        mMotionRelease = MotionRelease::Pending;
    else
        restoreMotion();
    mWarnedMotion = false;
    delete mScript;
    mScript = nullptr;
}

void STAS::restoreMotion() {
    for (int player = 0; player < 2; ++player) {
        if (mMotionControllers[player] && TasController::get(player) == mMotionControllers[player]) {
            mMotionControllers[player]->mSixAxisSensorCount = mOriginalSensorCounts[player];
            mMotionControllers[player]->mNpadStyleIndex = static_cast<nn::hid::NpadStyleTag>(mOriginalStyles[player]);
        }
        mMotionControllers[player] = nullptr;
        mActiveMotion[player][0] = mActiveMotion[player][1] = false;
    }
    mMotionRelease = MotionRelease::None;
}

void STAS::prepareFrame(al::Scene* scene) {
    LK_SCOPE(STAS_prepareFrame);
    if (mMotionRelease != MotionRelease::Pending)
        return;
    if (scene != mScene) {
        restoreMotion();
        return;
    }
    mMotionRelease = MotionRelease::Applied;
    for (auto* controller : mMotionControllers)
        if (controller)
            refreshReleasedMotion(controller);
}

// Keep controller ownership stable while the last scene is no longer live.
bool STAS::isSeparatePlayScene() {
    if (mScene && mScene == tryGetScene())
        mIsSeparatePlay = rs::isSeparatePlay(mScene);
    return mIsSeparatePlay;
}

void STAS::refreshReleasedMotion(al::NpadController* controller) {
    if (!controller || mMotionRelease != MotionRelease::Applied)
        return;
    for (int player = 0; player < 2; ++player) {
        if ((!mActiveMotion[player][0] && !mActiveMotion[player][1]) || (player == 1 && (!isSeparatePlayScene())))
            continue;
        if (controller != mMotionControllers[player] || controller != TasController::get(player))
            continue;
        int count = 0;
        for (int side = 0; side < 2; ++side) {
            auto* a = TasController::getAddonByOrder(controller, sead::ControllerDefine::cAddon_Accelerometer, side);
            auto* g = TasController::getAddonByOrder(controller, sead::ControllerDefine::cAddon_Gyro, side);
            if (!a || !g || a->mController != controller || g->mController != controller || a->mId != sead::ControllerDefine::cAddon_Accelerometer ||
                g->mId != sead::ControllerDefine::cAddon_Gyro)
                break;
            auto* accel = static_cast<sead::AccelerometerAddon*>(a);
            auto* gyro = static_cast<al::PadGyroAddon*>(g);
            accel->mAcceleration = {0, 0, 0};
            accel->mIsEnable = true;
            gyro->mAngularVelocity = {0, 0, 0};
            enableGyro(gyro);
            ++count;
        }
        controller->mSixAxisSensorCount = count;
        controller->mNpadStyleIndex =
            count == 2 ? nn::hid::NpadStyleTag::NpadStyleJoyDual : static_cast<nn::hid::NpadStyleTag>(mOriginalStyles[player]);
    }
}

sead::BitFlag32 convertButtonsSTASToSead(sead::BitFlag64 stasPad) {
    static_assert(cSTAS_A == 0 && cSTAS_DDown == 15);
    u32 raw = static_cast<u32>(static_cast<u64>(stasPad)) & 0xffffu;
    if (!raw)
        return 0;

    static constexpr u32 kSeadMask[16] = {
        1u << sead::Controller::cPadIdx_A,
        1u << sead::Controller::cPadIdx_B,
        1u << sead::Controller::cPadIdx_X,
        1u << sead::Controller::cPadIdx_Y,
        1u << sead::Controller::cPadIdx_1,
        1u << sead::Controller::cPadIdx_2,
        1u << sead::Controller::cPadIdx_L,
        1u << sead::Controller::cPadIdx_R,
        1u << sead::Controller::cPadIdx_ZL,
        1u << sead::Controller::cPadIdx_ZR,
        (1u << sead::Controller::cPadIdx_Plus) | (1u << sead::Controller::cPadIdx_Start),
        1u << sead::Controller::cPadIdx_Minus,
        1u << sead::Controller::cPadIdx_Left,
        1u << sead::Controller::cPadIdx_Up,
        1u << sead::Controller::cPadIdx_Right,
        1u << sead::Controller::cPadIdx_Down,
    };

    u32 mask = 0;
    while (raw) {
        mask |= kSeadMask[__builtin_ctz(raw)];
        raw &= raw - 1;
    }
    return mask;
}

template <typename T>
T read(u8* src, u64* cursor) {
    T data;
    memcpy(&data, &src[*cursor], sizeof(T));
    *cursor += sizeof(T);
    return data;
}

inline bool invalidCmd(const char* name, u64 need, u64 has) {
    Logger::log("Invalid %s command: needs %llu bytes, has %llu\n", name, need, has);
    return false;
};

static bool isValidCmd(CommandType type, u64 size) {
    switch (type) {
    case CommandType::FRAME:
        if (size < sizeof(CmdFrame))
            return invalidCmd("FRAME", sizeof(CmdFrame), size);
        break;

    case CommandType::CONTROLLER:
        if (size < sizeof(CmdController))
            return invalidCmd("CONTROLLER", sizeof(CmdController), size);
        break;

    case CommandType::MOTION:
        if (size < sizeof(CmdMotion))
            return invalidCmd("MOTION", sizeof(CmdMotion), size);
        break;

    case CommandType::SAVEFILE:
        if (size < sizeof(CmdSaveFile))
            return invalidCmd("SAVEFILE", sizeof(CmdSaveFile), size);
        break;

    case CommandType::GO:
        // scenario(1) + subScenario(1) + returnPrev(1) + pad(1) + stageLen(2)
        if (size < 6)
            return invalidCmd("GO", 6, size);
        break;

    case CommandType::TPMARIO:
        if (size < sizeof(CmdTpMarCap))
            return invalidCmd("TPMARIO", sizeof(CmdTpMarCap), size);
        break;

    case CommandType::TPCAP:
        if (size < sizeof(CmdTpMarCap))
            return invalidCmd("TPCAP", sizeof(CmdTpMarCap), size);
        break;

    case CommandType::ABSSTICK:
        if (size < sizeof(CmdAbsStick))
            return invalidCmd("ABSSTICK", sizeof(CmdAbsStick), size);
        break;

    case CommandType::SPEEDUP:
        if (size < sizeof(CmdSpeedup))
            return invalidCmd("SPEEDUP", sizeof(CmdSpeedup), size);
        break;

    case CommandType::DEMO:
        if (size < sizeof(CmdDemo))
            return invalidCmd("DEMO", sizeof(CmdDemo), size);
        break;

    case CommandType::SECTION:
        // player(1) + taserLen(2)
        if (size < 3)
            return invalidCmd("SECTION", 3, size);
        break;

    // PAUSE carries no payload, and the rest are never executed.
    case CommandType::PAUSE:
    case CommandType::AMIIBO:
    case CommandType::TOUCH:
    case CommandType::COMMENT:
    case CommandType::INVALID:
        break;
    }
    return true;
}

namespace rs {
void resetCollision(IUsePlayerCollision*);
}

void STAS::teleportMario(PlayerActorHakoniwa* p, const CmdTpMarCap& c) {
    if (CaptureHelper::teleport(p, c.pos, c.rot)) {
        followTeleport();
        return;
    }
    p->startDemoPuppetable();
    al::setTrans(p, c.pos);
    if (c.rot != sead::Quatf{0, 0, 0, 0})
        al::updatePoseQuat(p, c.rot);
    // Mario's collider sweeps from where it last was, so walls in between stop him.
    // rs::resetCollision forgets that point (same fix as smo-practice-3 3c1a169).
    auto* tas = instance();
    if (tas && tas->mIsTeleportThroughWalls)
        if (auto* collision = *reinterpret_cast<IUsePlayerCollision**>(reinterpret_cast<uintptr_t>(p) + 0x170))
            rs::resetCollision(collision);
    p->endDemoPuppetable();
    followTeleport();
}

namespace {
// Same window as smo-practice-3: the movement of the teleport and the four after it.
constexpr int teleportCameraWindow = 5;
int teleportCameraFrames = 0;
}  // namespace

void STAS::followTeleport() {
    teleportCameraFrames = teleportCameraWindow;
}

void STAS::updateTeleportCamera(al::Scene* scene) {
    if (!teleportCameraFrames)
        return;
    --teleportCameraFrames;
    auto* player = isInStageScene(scene) ? tryGetPlayerActorHakoniwa() : nullptr;
    if (player)
        al::requestCancelCameraInterpole(player, 0);
    else
        teleportCameraFrames = 0;
}

void STAS::applyCommand(const Command* cmd) {
    // exeUpdate holds the LunaKit heap for the entire command batch.
    if (!isValidCmd(cmd->type, cmd->size))
        return;

    switch (cmd->type) {
    case CommandType::FRAME: {
        mNextFrame = ((CmdFrame*)cmd->data)->frame;
        break;
    }

    case CommandType::CONTROLLER: {
        if (cmd->size < sizeof(CmdController))
            break;
        CmdController c;
        memcpy(&c, cmd->data, sizeof(c));

        if (c.player > 1 || !mScript || (c.player == 1 && (!mScript->is2P() || !isSeparatePlayScene())))
            break;

        auto* controller = TasController::get(c.player);

        if (!controller)
            break;

        controller->mLeftStick = {(f32)c.stickL.x / 32767.f, (f32)c.stickL.y / 32767.f};
        controller->mRightStick = {(f32)c.stickR.x / 32767.f, (f32)c.stickR.y / 32767.f};

        u64 buttons = 0;
        memcpy(&buttons, c.buttons, sizeof(c.buttons));
        buttons = convertButtonsSTASToSead(buttons);

        controller->mPadTrig = buttons & ~mPrevButtons[c.player];
        // Upstream LunaKit (and the older TAS player) set release to buttons held in
        // both frames; existing TAS scripts were made against that, so it is kept.
        controller->mPadRelease = buttons & mPrevButtons[c.player];
        controller->mPadHold = buttons;
        mPrevButtons[c.player] = buttons;

        if (controller->mPadTrig.isOnBit(sead::Controller::cPadIdx_1 /*Left Stick*/))
            mIsUseAbsJoystick = !mIsUseAbsJoystick;

        break;
    }

    case CommandType::MOTION: {
        if (cmd->size < sizeof(CmdMotion))
            break;
        CmdMotion c;
        memcpy(&c, cmd->data, sizeof(c));
        if (c.player > 1 || c.conId > 2 || !mScript || (c.player == 1 && (!mScript->is2P() || !isSeparatePlayScene())))
            break;
        const bool hasMotion = c.accel.x != 0 || c.accel.y != 0 || c.accel.z != 0 || c.gyro.x != 0 || c.gyro.y != 0 || c.gyro.z != 0;
        auto* controller = TasController::get(c.player);
        if (!controller) {
            mWarnedMotion |= hasMotion;
            break;
        }

        // Synthetic input needs game-owned addons, but does not require connected hardware.
        sead::AccelerometerAddon* accel[2] = {};
        al::PadGyroAddon* gyro[2] = {};
        int count = 0;
        for (int side = 0; side < 2; ++side) {
            auto* a = TasController::getAddonByOrder(controller, sead::ControllerDefine::cAddon_Accelerometer, side);
            auto* g = TasController::getAddonByOrder(controller, sead::ControllerDefine::cAddon_Gyro, side);
            if (!a || !g || a->mController != controller || g->mController != controller || a->mId != sead::ControllerDefine::cAddon_Accelerometer ||
                g->mId != sead::ControllerDefine::cAddon_Gyro)
                break;
            accel[side] = static_cast<sead::AccelerometerAddon*>(a);
            gyro[side] = static_cast<al::PadGyroAddon*>(g);
            ++count;
        }
        if (mMotionControllers[c.player] != controller) {
            mMotionControllers[c.player] = controller;
            mOriginalSensorCounts[c.player] = controller->mSixAxisSensorCount;
            mOriginalStyles[c.player] = static_cast<u32>(controller->mNpadStyleIndex);
        }
        controller->mSixAxisSensorCount = count;
        // A two-sided STAS motion source is a Joy-Con pair, regardless of attached hardware.
        // Only advertise it when both game-owned accel/gyro pairs actually exist.
        controller->mNpadStyleIndex =
            count == 2 ? nn::hid::NpadStyleTag::NpadStyleJoyDual : static_cast<nn::hid::NpadStyleTag>(mOriginalStyles[c.player]);
        if (hasMotion && ((count < 2 && c.conId == 2) || (c.conId < 2 && c.conId >= count))) {
            if (!mWarnedMotion)
                Logger::log("STAS: requested motion addon unavailable; unsupported side skipped\n");
            mWarnedMotion = true;
        }
        for (int side = 0; side < count; ++side) {
            if (c.conId != 2 && c.conId != side)
                continue;
            mActiveMotion[c.player][side] = hasMotion;
            accel[side]->mAcceleration = c.accel;
            accel[side]->mIsEnable = true;
            gyro[side]->mAngularVelocity = c.gyro;
            enableGyro(gyro[side]);
            gyro[side]->mSide = {1.0f, 0.0f, 0.0f};
            gyro[side]->mUp = {0.0f, 1.0f, 0.0f};
            gyro[side]->mFront = {0.0f, 0.0f, 1.0f};
        }
        break;
    }

    case CommandType::SAVEFILE: {
        CmdSaveFile* c = (CmdSaveFile*)cmd->data;
        if (StageScene* scene = tryGetStageScene(); scene) {
            if (GameDataHolder* holder = tryGetGameDataHolder(); holder) {
                HomeMenuFile::loadFile(scene, holder, c->reload ? holder->getPlayingFileId() : c->fileId,
                                       sTasLayout->StageSceneStatePauseMenu_mStateOption);
            }
        }
        break;
    }

    case CommandType::GO: {
        CmdGo c;
        u8* data = cmd->data;
        u64 cursor = 0;

        c.scenario = read<s8>(data, &cursor);
        c.subScenario = read<s8>(data, &cursor);
        c.returnPrev = read<bool>(data, &cursor);
        cursor++;
        c.stageLen = read<u16>(data, &cursor);
        if (c.stageLen == 0 || c.stageLen > cmd->size - cursor || data[cursor + c.stageLen - 1] != 0) {
            Logger::log("Invalid GO stage name length");
            break;
        }

        c.stageName = (char*)&data[cursor];
        cursor += c.stageLen;
        cursor = hk::alignUp(cursor, 4);
        if (cursor > cmd->size || cmd->size - cursor < sizeof(u16))
            break;
        c.entrLen = read<u16>(data, &cursor);
        if (c.entrLen == 0 || c.entrLen > cmd->size - cursor || data[cursor + c.entrLen - 1] != 0) {
            Logger::log("Invalid GO entrance id length");
            break;
        }
        c.entrId = (char*)&data[cursor];

        GameDataHolder* holder = tryGetGameDataHolder();
        if (!holder)
            break;

        const bool warped = HomeMenuWorlds::warpToStage(holder, c.stageName, c.scenario, &c);
        // The script's opening warp starts fresh, like Reload Scene: full health and
        // music from the beginning. Later warps are part of the route.
        if (warped && holder->mIsStageChanging && mCurFrame <= 0)
            CategoryReloadScene::resetForTasStart(tryGetStageScene(), holder);
        break;
    }

    case CommandType::TPMARIO: {
        CmdTpMarCap c = *(CmdTpMarCap*)cmd->data;
        PlayerActorHakoniwa* p = tryGetPlayerActorHakoniwa();
        if (!p)
            break;
        teleportMario(p, c);
        break;
    }

    case CommandType::TPCAP: {
        CmdTpMarCap c = *(CmdTpMarCap*)cmd->data;
        PlayerActorHakoniwa* p = tryGetPlayerActorHakoniwa();
        if (!p)
            break;
        HackCap* cap = p->mHackCap;
        if (!cap)
            break;
        cap->startPuppet();
        al::setTrans(cap, c.pos);
        if (c.rot != sead::Quatf{0, 0, 0, 0})
            al::updatePoseQuat(cap, c.rot);
        cap->endPuppet();
        break;
    }

    case CommandType::ABSSTICK: {
        CmdAbsStick* c = (CmdAbsStick*)cmd->data;
        setAbsoluteJoystick(c->enable);
        break;
    }

    case CommandType::SPEEDUP: {
        CmdSpeedup* c = (CmdSpeedup*)cmd->data;
        if (seeking())
            mSavedSpeed = c->speed;
        else
            mSpeed = c->speed;
        break;
    }

    case CommandType::PAUSE: {
        if (rewinding())
            break;
        WindowStagePause* win = (WindowStagePause*)DevGuiManager::instance()->getWindow(windowNameStagePause);
        if (!win)
            break;
        win->requestPause();
        break;
    }

    case CommandType::DEMO: {
        CmdDemo* c = (CmdDemo*)cmd->data;
        PlayerActorHakoniwa* p = tryGetPlayerActorHakoniwa();
        if (p) {
            if (c->enable)
                p->startDemoPuppetable();
            else
                p->endDemoPuppetable();
        }
        break;
    }

    case CommandType::SECTION: {
        CmdSection c;
        u8* data = cmd->data;
        u64 cursor = 0;

        const u8 player = read<u8>(data, &cursor);
        if (player > 1)
            break;
        c.player = player;
        c.taserLen = read<u16>(data, &cursor);

        if (c.taserLen == 0 || c.taserLen > cmd->size - cursor || data[cursor + c.taserLen - 1] != 0) {
            Logger::log("Invalid SECTION taser length");
            break;
        }
        c.taser = (char*)&data[cursor];

        if (c.player)
            mCurCapTASer = c.taser;
        else
            mCurMarTASer = c.taser;
        break;
    }

    case CommandType::COMMENT:
    case CommandType::INVALID:
        break;

    default: {
        Logger::log("Command 0x%04X unknown or not implemented\n", cmd->type);
        break;
    }
    }
}

void STAS::exeUpdate() {
    LK_SCOPE(STAS_exeUpdate);
    sead::ScopedCurrentHeapSetter heapSetter(DevGuiManager::instance()->getHeap());

    if (!mScript) {
        endScript();
        return;
    }
    const int players = mScript->is2P() && isSeparatePlayScene() ? 2 : 1;
    for (int player = 0; player < players; player++) {
        auto* controller = TasController::get(player);
        if (controller) {
            mPrevButtons[player] = controller->mPadHold;
            controller->mPadTrig.makeAllZero();
            controller->mPadRelease.makeAllZero();
        }
    }

    while (mCurFrame <= mScript->getFrames() && mCurFrame >= mNextFrame) {
        hk::ValueOrResult<Command> cmd = mScript->tryReadCommand();
        if (!cmd.hasValue())
            break;
        applyCommand(&cmd.getInnerValue());
    }

    if (mCurFrame >= mScript->getFrames()) {
        auto* ghostMgr = GhostManager::instance();
        if (ghostMgr->isRecording())
            ghostMgr->setNerveRecordEnd();
        // Keep the final synthetic controller state until the game consumes it.
        mFinishTasks |= End;
        return;
    }
    mCurFrame++;
}

void STAS::finishFrame(al::Scene* rescueScene) {
    LK_SCOPE(STAS_finishFrame);
    if (mFirstMovement)
        finishFirstMovement();
    // A successful restart clears End. Give it the last scripted movement
    // before endScript releases the script and its checkpoints.
    if (rescueScene)
        FallRescue::finishReload(rescueScene);
    if (mFinishTasks)
        finishRewindFrame();
    else if (mMotionRelease == MotionRelease::Applied)
        restoreMotion();
}

void STAS::finishRewindFrame() {
    if (mFinishTasks & Kill)
        tryKillForRewind();
    if ((mFinishTasks & Seek) && mCurFrame >= mTarget) {
        // Restart Scene keeps playing from the scene start; a rewind stops there.
        if (mPauseAtTarget) {
            auto* pause = DevGuiManager::instance()->getWindow<WindowStagePause>(windowNameStagePause);
            if (pause && !pause->getStagePaused())
                pause->tryTogglePause();
            if (!pause || !pause->getStagePaused())
                Logger::log("Rewind: stage pause unavailable\n");
        }
        const bool keepSpeed = mKeepSpeedAtTarget;
        const u32 userSpeed = mUserSpeed;
        cancelRewind();
        // After a rewind the user steps or watches from the target: resume at
        // normal speed even if the script's speedup had not reached its end yet.
        // Start resets this, as before. Restart Scene may keep the speed (option).
        if (userSpeed) {
            mSpeed = userSpeed;
            mSpeedupFrame = 0;
            mIsSpeedupDone = false;
        } else if (!keepSpeed) {
            mIsSpeedupDone = true;
        }
    }
    if (mFinishTasks & End) {
        const bool active = mActiveMotion[0][0] || mActiveMotion[0][1] || mActiveMotion[1][0] || mActiveMotion[1][1];
        endScript(active);
    } else if (mMotionRelease == MotionRelease::Applied) {
        restoreMotion();
    }
}

bool STAS::ownsController(const sead::Controller* controller) {
    if (!controller || !mScript || !isRunning())
        return false;
    return controller == TasController::get(0) || (mScript->is2P() && isSeparatePlayScene() && controller == TasController::get(1));
}

bool STAS::ownsMotionController(const sead::Controller* controller) {
    if (ownsController(controller))
        return true;
    if (!controller || mMotionRelease != MotionRelease::Applied)
        return false;
    for (int player = 0; player < 2; ++player) {
        if ((!mActiveMotion[player][0] && !mActiveMotion[player][1]) || (player == 1 && (!isSeparatePlayScene())))
            continue;
        if (controller == mMotionControllers[player] && controller == TasController::get(player))
            return true;
    }
    return false;
}

bool STAS::isRunning() {
    return al::isNerve(this, &NrvSTAS.Update);
}

// The framework calculates controllers once before the outer update. Each
// additional sequence update needs the same derivative, repeat and addon pass.
// The virtual calcImpl_ and addon hooks below retain ownership of TAS samples.
bool STAS::advanceControllers() {
    LK_SCOPE(STAS_advanceControllers);
    // Missing motion sides are skipped per command, just as at 1x.
    if (!mScript)
        return false;
    auto* pad = TasController::get(0);
    const bool separate = mScript->is2P() && isSeparatePlayScene();
    auto* second = separate ? TasController::get(1) : nullptr;
    if (!pad || !ownsController(pad) || (separate && (!second || second == pad || !ownsController(second))))
        return false;
    pad->calc();
    if (second)
        second->calc();
    return true;
}

HkTrampoline inputHookCont = [](TrampolineStatic(), al::NpadController* controller) -> void {
    LK_SCOPE(inputHookCont);
    auto* tas = STAS::instance();
    if (tas && tas->ownsController(controller))
        return;
    orig(controller);
    if (tas)
        tas->refreshReleasedMotion(controller);
};
// Both addon virtuals return bool. Controller::calc consumes that result for
// idle accounting even when the physical sample is suppressed.
HkTrampoline inputHookAccel = [](TrampolineStatic(), al::JoyPadAccelerometerAddon* addon) -> bool {
    LK_SCOPE(inputHookAccel);
    auto* tas = STAS::instance();
    if (tas && tas->ownsMotionController(addon ? addon->mController : nullptr))
        return false;
    return orig(addon);
};
HkTrampoline inputHookGyro = [](TrampolineStatic(), al::PadGyroAddon* addon) -> bool {
    LK_SCOPE(inputHookGyro);
    auto* tas = STAS::instance();
    if (tas && tas->ownsMotionController(addon ? addon->mController : nullptr))
        return false;
    return orig(addon);
};

void STAS::installHooks() {
    inputHookCont.installAtSym<"_ZN2al14NpadController9calcImpl_Ev">();
    inputHookAccel.installAtSym<"_ZN2al24JoyPadAccelerometerAddon4calcEv">();
    inputHookGyro.installAtSym<"_ZN2al12PadGyroAddon4calcEv">();
}

// WindowTASTools.cpp, only called after checking all six original words.
bool installTasTools130();

bool STAS::installHooks130() {
    const auto* module = hk::ro::getMainModule();
    if (!compat::isV130() || !module)
        return false;
    const auto code = module->text();
    for (unsigned line : {38u, 39u, 40u, 63u, 64u, 65u}) {
        const auto& site = compat::patchSites[line - 2];
        if (site.kind != compat::Kind::Branch || !site.offset130 || site.offset130 + sizeof(uint32_t) > code.size() ||
            *reinterpret_cast<const uint32_t*>(code.start() + site.offset130) != site.original130)
            return false;
    }

    if (inputHookCont.installAtOffset(module, compat::patchSites[63 - 2].offset130).failed())
        return false;
    if (!inputHookAccel.installAtOffset(module, compat::patchSites[64 - 2].offset130).failed()) {
        if (!inputHookGyro.installAtOffset(module, compat::patchSites[65 - 2].offset130).failed()) {
            if (installTasTools130()) {
                sTasLayout = &compat::layout130;
                TasController::getAddonByOrder = compat::v130::getAddonByOrder;
                return true;
            }
            inputHookGyro.uninstall();
        }
        inputHookAccel.uninstall();
    }
    inputHookCont.uninstall();
    return false;
}

void STAS::rewindTo(u32 frame) {
    if (rewinding())
        return Logger::log("Rewind: request failed target=%u reason=already-rewinding\n", frame);
    // During a stage transition keep only the target, never the old scene.
    const bool waitForStage = !tryGetStageScene();
    if (waitForStage && (!isRunning() || !tryGetGameDataHolder()))
        return Logger::log("Rewind: request failed target=%u reason=no-stage\n", frame);
    if (!mScript && tryLoadScript().failed())
        return Logger::log("Rewind: request failed target=%u reason=script-load\n", frame);
    auto* pause = DevGuiManager::instance()->getWindow<WindowStagePause>(windowNameStagePause);
    if (!pause)
        return Logger::log("Rewind: request failed target=%u reason=no-pause-window\n", frame);
    // Own the request through unpause, selection and the synchronous scene
    // kill. In particular a deferred request must not be replaced on redraw.
    mTarget = frame > getFrameCount() ? getFrameCount() : frame;
    mFinishTasks |= Kill;
    const bool paused = pause->getStagePaused();
    if (paused) {
        pause->tryTogglePause();
        if (pause->getStagePaused()) {
            mFinishTasks &= ~Kill;
            return Logger::log("Rewind: request failed target=%u reason=unpause\n", frame);
        }
    }

    if (!waitForStage) {
        // tryUnpauseScene restores the keeper synchronously. Do not let the
        // next TAS command run (it might itself kill the scene).
        tryKillForRewind();
        if (paused && !rewinding() && !pause->getStagePaused())
            pause->tryTogglePause();
    }
}

void STAS::tryKillForRewind() {
    auto* scene = tryGetStageScene();
    if (!scene && isRunning() && tryGetGameDataHolder())
        return;
    if (scene && scene->getNerveKeeper() && al::isNerve(scene, &StageSceneNrvStagePause::sInstance))
        return;

    struct FinishKill {
        unsigned char& tasks;
        ~FinishKill() { tasks &= ~Kill; }
    } finish{mFinishTasks};
    if (!scene)
        return Logger::log("Rewind: reload failed target=%u reason=no-stage\n", mTarget);
    if (!tryGetPlayerActorHakoniwa())
        return Logger::log("Rewind: reload failed target=%u reason=no-player\n", mTarget);
    if (!tryGetGameDataHolder())
        return Logger::log("Rewind: reload failed target=%u reason=no-holder\n", mTarget);
    // With no active run the existing Rewind button starts a fresh run
    // from the selected script. Never silently do that for a running TAS.
    if (isRunning() && !selectCheckpoint())
        return;
    // Reproduce the checkpoint's original scene entry (keeping mShopStatus and
    // start ID intact for Checkpoint.cpp). Music starts over, except when the
    // original entry had Shop BGM playing: that entry must be reproduced.
    if (!CategoryReloadScene::tryReloadAtEntranceForTas(scene, shouldResetSoundForRewind())) {
        Logger::log("Rewind: reload failed target=%u reason=refused\n", mTarget);
        mResume = nullptr;
        return;
    }

    // Keep the parsed script, cursor references and checkpoints alive until
    // End All. No game data is replaced while the old scene can still use it.
    al::setNerve(this, &NrvSTAS.Wait);
    mFinishTasks &= ~End;
    restoreMotion();
    mPlacementFrames = 0;
    mReloadWaitFrames = 0;
    mReloading = true;
}

void STAS::stageInitialized(al::Scene* scene) {
    mInitialStage = scene;
#ifdef LUNAKIT_TAS_DETERMINISM
    // Published with the scene. This is the entry to Scene::endInit,
    // before appear and any wait for the first movement.
    auto* random = TasRandom::state();
    mHasEndInitRandom = random != nullptr;
    if (random)
        memcpy(mEndInitRandom, random, sizeof(mEndInitRandom));
#endif
    mStartTasks.fetch_or(NewStage, std::memory_order_release);
}

void STAS::beginSeek() {
    mSavedSpeed = mSpeed;
    mSavedUntil = mSpeedupFrame;
    mSavedDone = mIsSpeedupDone;
    mSpeedupFrame = 0;
    mIsSpeedupDone = false;
    mFinishTasks |= Seek;
    al::setNerve(this, &NrvSTAS.Update);
}

void STAS::cancelRewind() {
    mPauseAtTarget = true;
    mKeepSpeedAtTarget = false;
    mUserSpeed = 0;
    mFinishTasks &= ~Kill;
    mReloading = false;
    mResume = nullptr;
    mRestored = false;
    if (mFinishTasks & Seek) {
        mFinishTasks &= ~Seek;
        mSpeed = mSavedSpeed;
        mSpeedupFrame = mSavedUntil;
        mIsSpeedupDone = mSavedDone;
    }
}

void STAS::setUserSpeed(u32 speed) {
    if (rewinding()) {
        mUserSpeed = speed;
        return;
    }
    // A manual speed replaces the script's speedup, including where it was
    // set to end: past that frame the speedup would otherwise stay off.
    mSpeed = speed;
    mSpeedupFrame = 0;
    mIsSpeedupDone = false;
}
