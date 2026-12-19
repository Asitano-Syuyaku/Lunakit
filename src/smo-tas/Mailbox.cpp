#include "smo-tas/STAS.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <typeinfo>

#include "al/Library/LiveActor/ActorPoseKeeper.h"
#include "game/Player/PlayerFunction.h"
#include "game/System/GameDataFile.h"
#include "game/System/WorldList.h"
#include "cstages/CustomStageManager.h"
#include "devgui/GuiCompat.h"
#include "devgui/categories/edit/CategoryCoins.h"
#include "devgui/categories/edit/CategoryHealth.h"
#include "devgui/categories/edit/CategoryWarp.h"
#include "devgui/categories/edit/EditLayout.h"
#include "devgui/categories/hotkeys/CategoryReloadScene.h"
#include "devgui/homemenu/HomeMenuFile.h"
#include "devgui/homemenu/HomeMenuWorlds.h"
#include "devgui/windows/WindowDupHotkeys.h"
#include "devgui/windows/WindowEditor.h"
#include "devgui/windows/WindowMoonRefresh.h"
#include "devgui/windows/WindowStagePause.h"
#include "helpers/GetHelper.h"
#include "helpers/MathHelper.h"
#include "helpers/PlayerHelper.h"
#include "devgui/DevGuiManager.h"
#include "devgui/windows/WindowTAS.h"
#include "ghost/GhostManager.h"
#include "hk/svc/api.h"

namespace {
struct alignas(16) Mailbox {
    char magic[8];
    u32 version, size;
    u32 cmd_seq, cmd, arg_flags, arg_value;
    char arg_name[256];
    u32 ack_seq;
    s32 result;
    char message[128];
    u32 heartbeat, running, pending, frame, speed, script_count;
    char loaded[256];
    f32 arg_f32[8], player_pos[3], player_vel[3], player_angle;
    s32 scenario, file_id, hp, coins;
    u32 flags;
    char player_state[64], stage[64];
};

static_assert(alignof(Mailbox) == 16 && sizeof(Mailbox) == 0x390);
static_assert(offsetof(Mailbox, magic) == 0x000);
static_assert(offsetof(Mailbox, version) == 0x008);
static_assert(offsetof(Mailbox, size) == 0x00C);
static_assert(offsetof(Mailbox, cmd_seq) == 0x010);
static_assert(offsetof(Mailbox, cmd) == 0x014);
static_assert(offsetof(Mailbox, arg_flags) == 0x018);
static_assert(offsetof(Mailbox, arg_value) == 0x01C);
static_assert(offsetof(Mailbox, arg_name) == 0x020);
static_assert(offsetof(Mailbox, ack_seq) == 0x120);
static_assert(offsetof(Mailbox, result) == 0x124);
static_assert(offsetof(Mailbox, message) == 0x128);
static_assert(offsetof(Mailbox, heartbeat) == 0x1A8);
static_assert(offsetof(Mailbox, running) == 0x1AC);
static_assert(offsetof(Mailbox, pending) == 0x1B0);
static_assert(offsetof(Mailbox, frame) == 0x1B4);
static_assert(offsetof(Mailbox, speed) == 0x1B8);
static_assert(offsetof(Mailbox, script_count) == 0x1BC);
static_assert(offsetof(Mailbox, loaded) == 0x1C0);

static_assert(offsetof(Mailbox, arg_f32) == 0x2C0);
static_assert(offsetof(Mailbox, player_pos) == 0x2E0);
static_assert(offsetof(Mailbox, player_vel) == 0x2EC);
static_assert(offsetof(Mailbox, player_angle) == 0x2F8);
static_assert(offsetof(Mailbox, scenario) == 0x2FC);
static_assert(offsetof(Mailbox, file_id) == 0x300);
static_assert(offsetof(Mailbox, hp) == 0x304);
static_assert(offsetof(Mailbox, coins) == 0x308);
static_assert(offsetof(Mailbox, flags) == 0x30C);
static_assert(offsetof(Mailbox, player_state) == 0x310);
static_assert(offsetof(Mailbox, stage) == 0x350);

constinit volatile Mailbox box __attribute__((__section__(".data"))) = {"LKMCPv1", 2, sizeof(Mailbox)};

template <size_t N>
void publish(volatile char (&dest)[N], const char* text) {
    size_t i = 0;
    for (; i + 1 < N && text[i]; ++i)
        dest[i] = text[i];
    dest[i] = 0;
}

struct Reply {
    s32 result = 0;
    const char* message = "";
};

PlayerActorHakoniwa* mario(PlayerActorBase* player) {
    return player && !std::strcmp(typeid(*player).name(), typeid(PlayerActorHakoniwa).name())
               ? static_cast<PlayerActorHakoniwa*>(player) : nullptr;
}

const char* stateName(PlayerActorBase* player) {
    auto* keeper = player->getNerveKeeper();
    if (!gui::findStateInfo || !keeper || !keeper->mStateCtrl || !keeper->getCurrentNerve())
        return "";
    auto* state = gui::findStateInfo(keeper->mStateCtrl, keeper->getCurrentNerve());
    if (!state || !state->state)
        return "";
    const char* name = typeid(*state->state).name();
    // Global class names have an Itanium length prefix.
    while (*name >= '0' && *name <= '9')
        ++name;
    return name;
}

void publishGame(STAS& tas) {
    auto* gui = DevGuiManager::instance();
    auto* pause = gui->getWindow<WindowStagePause>(windowNameStagePause);
    auto* moons = gui->getWindow<WindowMoonRefresh>(windowNameMoonRefresh);
    auto* ghosts = GhostManager::instance();
    auto* seq = tryGetHakoniwaSequence();
    auto* scene = seq ? tryGetStageScene(seq) : nullptr;
    auto* player = scene ? mario(tryGetPlayerActor(scene)) : nullptr;
    auto* pose = player ? player->mPoseKeeper : nullptr;
    auto* holder = scene ? tryGetGameDataHolder(seq) : nullptr;
    auto* file = holder ? holder->getGameDataFile() : nullptr;
    auto* hit = file ? file->getPlayerHitPointData() : nullptr;
    const int index = holder ? holder->getPlayingFileId() : -1;
    const char* stage = scene ? edit::field<sead::FixedSafeString<128>>(seq, edit::layout->HakoniwaSequence_mStageName).cstr() : "";
    box.scenario = scene ? edit::field<s32>(seq, edit::layout->HakoniwaSequence_mNextScenarioNum) : 0;
    if (scene && (!*stage || box.scenario < 0))
        box.scenario = -1;
    box.file_id = index >= 0 && index < SaveFileIdx::MAX_SIZE ? index + 1 : 0;
    box.hp = hit ? hit->mCurrentHealth : 0;
    box.coins = file ? file->mCoinNum : 0;
    const auto& pos = pose ? pose->getTrans() : sead::Vector3f::zero;
    const auto& vel = pose ? pose->getVelocity() : sead::Vector3f::zero;
    box.player_pos[0] = pos.x;
    box.player_pos[1] = pos.y;
    box.player_pos[2] = pos.z;
    box.player_vel[0] = vel.x;
    box.player_vel[1] = vel.y;
    box.player_vel[2] = vel.z;
    box.player_angle = pose ? MathHelper::QuatToEuler(pose->getQuatPtr()).y * 180 / M_PI : 0;
    publish(box.player_state, pose ? stateName(player) : "");
    publish(box.stage, stage);
    box.flags = (scene && pause && pause->getStagePaused()) | ((moons && moons->getIsRefreshEnabled()) << 1) |
                (tas.mIsUseAbsJoystick << 2) | ((ghosts && ghosts->isRecording()) << 3) |
                ((ghosts && ghosts->isReplaying()) << 4) | ((pose != nullptr) << 5) | ((*stage != 0) << 6);
}

bool knownStage(WorldList* worlds, const char* name) {
    for (auto& world : worlds->mWorldList) {
        if (world.mainStageName && !std::strcmp(world.mainStageName, name))
            return true;
        for (auto& entry : world.stageList)
            if (!std::strcmp(entry.name.cstr(), name) && std::strcmp(entry.category.cstr(), "Demo"))
                return true;
    }
    auto* custom = DevGuiManager::instance()->getCustomStageManager();
    for (int i = 0; custom && i < custom->getResourceCount(); ++i) {
        auto* resource = custom->getResource(i);
        for (int j = 0; j < resource->getResourceSize(); ++j) {
            auto* category = resource->getCategory(j);
            for (int k = 0; k < category->getCategorySize(); ++k)
                if (category->getEntryValid(k) && !std::strcmp(category->getEntryName(k), name))
                    return true;
        }
    }
    return false;
}

Reply advance(WindowStagePause* pause, StageScene* scene, u32 seq, u32 frames) {
    static StageScene* target;
    static u32 active, remaining;
    if (!frames || frames > 600)
        return {1, "Frames must be 1 to 600"};
    if (target && active == seq) {
        if (scene != target || !pause || !pause->isPausing()) {
            target = nullptr;
            WindowStagePause::awaitingMovement = nullptr;
            return {4, "Advance interrupted"};
        }
        if (WindowStagePause::awaitingMovement)
            return {-1};
        target = nullptr;
        if (!pause->tryAdvanceFrame() || !pause->getStagePaused())
            return {4, "Could not pause again"};
        if (!--remaining)
            return {};
    } else {
        active = seq;
        remaining = frames;
    }
    if (!scene || !pause || !pause->getStagePaused() || pause->advancePending())
        return {4, "Scene must be paused"};
    if (!pause->beginAdvance(scene))
        return {4, "Cannot advance scene"};
    target = scene;
    return {-1};
}

Reply executeGame(STAS& tas, u32 seq, u32 cmd) {
    const u32 value = box.arg_value;
    auto* gui = DevGuiManager::instance();
    auto* scene = tryGetStageScene();
    auto* pause = gui->getWindow<WindowStagePause>(windowNameStagePause);
    if ((cmd == 13 || cmd == 15 || cmd == 21) && value > 1)
        return {1, "Expected 0 or 1"};
    if (cmd == 14)
        return advance(pause, scene, seq, value);
    if (cmd == 15 || cmd == 16) {
        auto* moons = gui->getWindow<WindowMoonRefresh>(windowNameMoonRefresh);
        if (!moons)
            return {4, "Moon Refresh unavailable"};
        moons->setMoonOptions(cmd == 16 || moons->getIsGrayRefreshEnabled(), cmd == 15 ? value != 0 : moons->getIsRefreshEnabled());
        return {};
    }
    if (cmd == 21) {
        tas.setAbsoluteJoystick(value);
        return {};
    }
    auto* editor = gui->getWindow<WindowEditor>(windowNameParamEditor);
    if (cmd == 22)
        return editor && editor->growSeeds() ? Reply{} : Reply{4, "Seed growth unavailable"};
    if (cmd < 6 || cmd > 19)
        return {1, "Unknown command"};
    if (cmd == 6 && (!value || value > SaveFileIdx::MAX_SIZE))
        return {1, "Invalid file number"};
    if ((cmd == 11 || cmd == 12) && value >= CategoryWarp::mMaxSaves)
        return {1, "Invalid warp slot"};
    if (!scene)
        return {4, "No stage scene"};
    if (cmd <= 9 && HomeMenuFile::isGamePauseMenuOpen(scene))
        return {4, "Close the game pause menu"};
    auto* holder = tryGetGameDataHolder();
    if (cmd <= 9 && !holder)
        return {4, "No game data"};
    auto* player = tryGetPlayerActor(scene);
    auto* hak = mario(player);
    switch (cmd) {
    case 6:
    case 7: {
        int index = cmd == 6 ? int(value - 1) : holder->getPlayingFileId();
        if (index < 0 || index >= SaveFileIdx::MAX_SIZE)
            return {4, "No current file"};
        if (!HomeMenuFile::loadFile(scene, holder, index, edit::layout->StageSceneStatePauseMenu_mStateOption))
            return {4, "No load option"};
        return {};
    }
    case 8: {
        auto* window = gui->getWindow<WindowDupHotkeys>(windowNameDupHotkeys);
        auto* reload = window ? window->findCategory<CategoryReloadScene>() : nullptr;
        if (!hak || !holder->getGameDataFile() || !reload || !reload->tryReload())
            return {4, "Reload refused"};
        return {};
    }
    case 9: {
        char name[sizeof(box.arg_name)];
        size_t n = 0;
        while (n < sizeof(name) && (name[n] = box.arg_name[n]) != 0)
            ++n;
        if (!n || n >= 0x80 || static_cast<s32>(value) < -1)
            return {1, "Invalid stage or scenario"};
        auto* worlds = edit::field<WorldList*>(holder, edit::layout->GameDataHolder_mWorldList);
        if (!worlds)
            return {4, "No world list"};
        if (!knownStage(worlds, name))
            return {1, "Unknown stage"};
        if (!HomeMenuWorlds::warpToStage(holder, name, static_cast<s32>(value)))
            return {4, "Stage change refused"};
        return {};
    }
    case 10: {
        const u32 flags = box.arg_flags;
        CmdTpMarCap tp;
        tp.pos = {box.arg_f32[0], box.arg_f32[1], box.arg_f32[2]};
        const float angle = flags & 1 ? box.arg_f32[3] : 0;
        if (flags > 1 || !std::isfinite(tp.pos.x) || !std::isfinite(tp.pos.y) || !std::isfinite(tp.pos.z) || !std::isfinite(angle))
            return {1, "Invalid teleport"};
        if (!hak)
            return {4, "No Mario"};
        const float half = angle * (M_PI / 360);
        tp.rot = flags ? sead::Quatf{cosf(half), 0, sinf(half), 0} : sead::Quatf{0, 0, 0, 0};
        STAS::teleportMario(hak, tp);
        return {};
    }
    case 11:
    case 12: {
        auto* warp = editor ? editor->findCategory<CategoryWarp>() : nullptr;
        if (!warp || !hak || (cmd == 12 && !hak->mHackKeeper))
            return {4, "Warp unavailable"};
        if (cmd == 11)
            warp->saveTeleportData(hak, value);
        else
            warp->loadTeleportData(hak, value);
        return {};
    }
    case 13:
        if (!pause || pause->advancePending())
            return {4, "Stage Pauser unavailable"};
        if (pause->getStagePaused() != value)
            pause->tryTogglePause();
        return pause->getStagePaused() == value ? Reply{} : Reply{4, "Pause refused"};
    case 17:
        if (!hak)
            return {4, "No Mario"};
        PlayerHelper::killPlayer(hak);
        return {};
    case 18: {
        if (!value || value > 255)
            return {1, "Invalid HP"};
        auto* health = editor ? editor->findCategory<CategoryHealth>() : nullptr;
        auto* file = holder ? holder->getGameDataFile() : nullptr;
        auto* hit = file ? file->getPlayerHitPointData() : nullptr;
        if (!health || !hit || !player || PlayerFunction::isPlayerDeadStatus(player))
            return {4, "Health unavailable"};
        health->setHealth(hit, value, hit->mIsKidsMode);
        return {};
    }
    case 19: {
        const s32 count = static_cast<s32>(value);
        if (count < -9999 || count > 9999)
            return {1, "Invalid coins"};
        auto* coins = editor ? editor->findCategory<CategoryCoins>() : nullptr;
        return coins && coins->setCoins(count) ? Reply{} : Reply{4, "Coins unavailable"};
    }
    default:
        return {1, "Unknown command"};
    }
}

Reply execute(STAS& tas, u32 seq) {
    static bool waiting;
    static u32 refreshSeq;
    const u32 cmd = box.cmd;
    switch (cmd) {
    case 0:
        return {};
    case 1:
    case 5: {
        const bool load = cmd == 1;
        if (load && tas.isRunning())
            return {3, "TAS is running"};
        const bool requested = waiting && refreshSeq == seq;
        if (requested) {
            auto* window = DevGuiManager::instance()->getWindow<WindowTAS>(windowNameTas);
            if (window && window->refreshPending())
                return {-1};
            waiting = false;
            if (!window || window->refreshFailed())
                return {4, "Directory refresh failed"};
        }
        if (load) {
            char name[sizeof(box.arg_name)];
            size_t n = 0;
            while (n < sizeof(name) && (name[n] = box.arg_name[n]) != 0)
                ++n;
            if (!n || n == sizeof(name))
                return {1, "Invalid script name"};
            for (s64 i = 0; i < tas.getEntryCount(); ++i) {
                const auto& entry = tas.getScripts()[i];
                if (std::strcmp(entry.mName, name) == 0) {
                    tas.setScript(entry);
                    return {};
                }
            }
            if (requested)
                return {2, "Script not found"};
        } else if (requested) {
            return {};
        }
        auto* window = DevGuiManager::instance()->getWindow<WindowTAS>(windowNameTas);
        if (!window)
            return {4, "TAS window unavailable"};
        window->requestRefresh(true);
        refreshSeq = seq;
        waiting = true;
        return {-1};
    }
    case 2: {
        const u32 flags = box.arg_flags;
        if (!flags || (flags & ~7u))
            return {1, "Invalid start flags"};
        auto* ghosts = GhostManager::instance();
        tas.mIsSpeedupDone = false;
        const bool script = !(flags & 1) || !tas.tryStartScript().failed();
        const bool record = !(flags & 2) || ghosts->tryStartRecord();
        const bool replay = !(flags & 4) || ghosts->tryStartReplay();
        if (!script)
            return {4, "TAS start failed"};
        if (!record)
            return {4, "Recording start failed"};
        if (!replay)
            return {4, "Replay start failed"};
        return {};
    }
    case 3:
    case 20: {
        const u32 flags = cmd == 3 ? 7 : box.arg_flags;
        if (!flags || (flags & ~7u))
            return {1, "Invalid stop flags"};
        tas.stopTasks(flags);
        return {};
    }
    case 4: {
        const u32 speed = box.arg_value;
        if (speed < 1 || speed > 10)
            return {1, "Speed must be 1 to 10"};
        tas.setUserSpeed(speed);
        return {};
    }
    default:
        return executeGame(tas, seq, cmd);
    }
}
} // namespace

void STAS::stopTasks(u32 flags) {
    if (flags & 1)
        endScript();
    if (flags & 2)
        GhostManager::instance()->endRecord();
    if (flags & 4)
        GhostManager::instance()->endReplay();
}

void STAS::logMailbox() {
    char line[80];
    std::snprintf(line, sizeof(line), "[LunaKit] MCP mailbox address=0x%lx\n", reinterpret_cast<uintptr_t>(&box));
    hk::svc::OutputDebugString(line, std::strlen(line));
}

void STAS::pollMailbox() {
    const u32 seq = __atomic_load_n(&box.cmd_seq, __ATOMIC_ACQUIRE);
    const bool command = seq != box.ack_seq;
    const Reply reply = command ? execute(*this, seq) : Reply{};

    box.running = isRunning();
    box.pending = (mStartTasks.load(std::memory_order_relaxed) & Pending) != 0;
    box.frame = mCurFrame < 0 ? 0 : static_cast<u32>(mCurFrame);
    box.speed = userSpeed();
    box.script_count = static_cast<u32>(mEntryCount);
    publish(box.loaded, mEntryLoaded ? mLoadedEntry.mName : "");
    publishGame(*this);
    box.heartbeat = box.heartbeat + 1;
    if (command && reply.result >= 0) {
        box.result = reply.result;
        publish(box.message, reply.message);
        __atomic_store_n(&box.ack_seq, seq, __ATOMIC_RELEASE);
    }
}
