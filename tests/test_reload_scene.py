#!/usr/bin/env python3
"""Host tests for full Reload Scene audio/state reset, compat verification, and TAS isolation."""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def strip_includes(path):
    lines = (ROOT / path).read_text().splitlines()
    return '\n'.join(line for line in lines if not line.startswith('#include') and line.strip() != '#pragma once')


common_harness = r'''
#include <atomic>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cxxabi.h>
#include <string>
#include <typeinfo>
#include <vector>

#include "compat/Layout.h"
#include "compat/PatchSites.h"

alignas(4096) unsigned char image[0x1000000];
struct Result { bool ok; bool succeeded() const { return ok; } };
namespace hk::ro {
struct Module {
    Module text() const { return {}; }
    uintptr_t start() const { return uintptr_t(image); }
    unsigned size() const { return sizeof(image); }
    Result writeRo(uintptr_t, const void*, size_t) const { return {true}; }
    Result writeRo(uintptr_t, uint32_t) const { return {true}; }
    bool isVersion(const char*) const { return false; }
} module;
Module* getMainModule() { return &module; }
}

namespace compat {
GameVersion version = GameVersion::V100;
GameVersion gameVersion() { return version; }
}

namespace sead {
struct Heap {};
struct Vector3f {
    float x = 0, y = 0, z = 0;
    static const Vector3f zero;
};
const Vector3f Vector3f::zero{0, 0, 0};
struct Quatf {
    float x = 0, y = 0, z = 0, w = 1;
    static const Quatf unit;
};
const Quatf Quatf::unit{0, 0, 0, 1};
template <int N>
struct FixedSafeString {
    char buf[N]{};
    const char* cstr() const { return buf; }
    void format(const char* fmt, const char* s) { snprintf(buf, N, fmt, s ? s : ""); }
};
}

namespace al {
std::vector<std::string> log;
struct Nerve { virtual ~Nerve() = default; };
struct NerveStateBase;
struct StateInfo { NerveStateBase* state; const Nerve* nerve; };
struct NerveStateCtrl { StateInfo* info = nullptr; };
struct NerveKeeper {
    const Nerve* nerve = nullptr;
    NerveStateCtrl* mStateCtrl = nullptr;
    const Nerve* getCurrentNerve() const { return nerve; }
};
struct NerveStateBase {
    NerveKeeper* keeper = nullptr;
    virtual ~NerveStateBase() = default;
    NerveKeeper* getNerveKeeper() const { return keeper; }
};
struct IUseAudioKeeper {};
struct LiveActorGroup { int mActorCount; void** mActors; };
struct Scene : IUseAudioKeeper {
    unsigned char raw[0x4f0]{};
    NerveKeeper* keeper = nullptr;
    int killCount = 0;
    int mArraySize = 10;
    bool entries[10]{};
    bool* mSceneObjArray = entries;
    Scene* getSceneObjHolder() { return this; }
    virtual ~Scene() = default;
    NerveKeeper* getNerveKeeper() const { return keeper; }
    void kill() { ++killCount; log.push_back("kill"); }
};
struct Sequence {
    unsigned char raw[0x100]{};
};
void setTrans(void*, const sead::Vector3f&) {}
sead::Vector3f getTrans(void*) { return {1, 2, 3}; }
sead::Quatf getQuat(void*) { return {0, 0, 0, 1}; }
void endPausePadRumble(const Scene*) { log.push_back("endPausePadRumble"); }
}

struct StageScene : al::Scene {};
struct PlayerActorHakoniwa {};
struct SceneAudioSystemPauseController {
    void resume(int delay) { al::log.push_back("resume:" + std::to_string(delay)); }
};
struct PlayerHitPointData {
    bool mIsKidsMode = false;
    int mCurrentHealth = 0;
    bool mIsHaveMaxUpItem = false, mIsForceNormalMode = false;
};
struct GameDataFile {
    unsigned char raw[0xc00]{};
    PlayerHitPointData hp;
    PlayerHitPointData* getPlayerHitPointData() { return &hp; }
    const char* getPlayerStartId() const { return ""; }
};
struct GameDataHolderAccessor { void* mData = nullptr; };
struct ChangeStageInfo {
    enum class SubScenarioType { NO_SUB_SCENARIO };
    const char* startId = nullptr;
    const char* stage = nullptr;
    ChangeStageInfo(void*, const char* id, const char* st, bool, int, SubScenarioType)
        : startId(id), stage(st) {}
};
struct GameDataHolder {
    unsigned char raw[0x300]{};
    bool mIsStageChanging = false, mIsStageEnding = false;
    GameDataFile* mNextFile = nullptr;
    int slot = 1;
    int getPlayingFileId() const { return slot; }
    GameDataFile* file = nullptr;
    int changeNextCount = 0;
    std::string lastChangeId;
    GameDataFile* getGameDataFile() const { return file; }
    void changeNextStage(const ChangeStageInfo* info, int) {
        ++changeNextCount;
        mIsStageChanging = true;
        lastChangeId = info->startId ? info->startId : "";
        al::log.push_back("changeNextStage:" + lastChangeId);
    }
};
struct GameDataFunction {
    static const char* currentStage;
    static const char* getCurrentStageName(GameDataHolder*) { return currentStage; }
    static const char* getCurrentStageName(GameDataHolderAccessor) { return currentStage; }
};
const char* GameDataFunction::currentStage = "SandWorldShopStage";

namespace gui {
al::StateInfo* findStateInfo(al::NerveStateCtrl* ctrl, const al::Nerve* nerve) {
    return ctrl && ctrl->info && ctrl->info->nerve == nerve ? ctrl->info : nullptr;
}
}
namespace edit {
inline const compat::Layout* layout = &compat::layout100;
inline const al::Nerve* nativePause = nullptr;
inline void selectLayout() { layout = compat::isV130() ? &compat::layout130 : &compat::layout100; }
template <typename T>
T& field(void* object, uint32_t offset) {
    return *reinterpret_cast<T*>(static_cast<unsigned char*>(object) + offset);
}
}
namespace PlayerHelper {
constexpr int ReloadPlacementFrame = 11;
void placeAfterReload(PlayerActorHakoniwa*, const sead::Vector3f&, const sead::Quatf&, const sead::Vector3f&) {}
}
struct STAS {
    bool mRestartKeepsSpeed = false;
    bool running = true;
    bool isRunning() const { return running; }
    bool canRestart = false;
    bool isRewinding = false;
    int restarts = 0;
    static STAS* inst;
    static STAS* instance() { return inst; }
    bool canRestartScene() const { return canRestart; }
    void restartScene() { ++restarts; isRewinding = true; }
    bool rewinding() const { return isRewinding; }
};
STAS* STAS::inst = nullptr;
namespace ImGui {
bool Checkbox(const char*, bool*) { return false; }
bool IsItemHovered() { return false; }
void SetTooltip(const char*) {}
}
struct CategoryHotkeyBase {
    bool mIsOverride = false;
    CategoryHotkeyBase(const char*, const char*, sead::Heap*) {}
    virtual ~CategoryHotkeyBase() = default;
    virtual void updateCat() {}
    virtual void updateCatDisplay() {}
    virtual void hotkeyFunc() {}
};

StageScene* gStage = nullptr;
al::Sequence* gSeq = nullptr;
GameDataHolder* gHolder = nullptr;
PlayerActorHakoniwa* gPlayer = nullptr;
StageScene* tryGetStageScene() { return gStage; }
al::Sequence* tryGetSequence() { return gSeq; }
GameDataHolder* tryGetGameDataHolder() { return gHolder; }
PlayerActorHakoniwa* tryGetPlayerActorHakoniwa() { return gPlayer; }

#define private public
HEADER
#undef private
'''

verify_program = common_harness + '\nTABLE\n' + r'''
int main() {
    for (auto v : {compat::GameVersion::V100, compat::GameVersion::V130}) {
        compat::version = v;
        assert(compat::verifiedMainFunction(21) == 0); // Branch, not Reference
        assert(compat::verifiedMainFunction(1) == 0);
        assert(compat::verifiedMainFunction(999) == 0);
        for (unsigned line : {117u, 118u, 119u, 120u, 121u, 122u, 123u}) {
            const auto& site = compat::patchSites[line - 2];
            const auto off = compat::isV130() ? site.offset130 : site.offset100;
            const auto orig = compat::isV130() ? site.original130 : site.original100;
            memcpy(image + off, &orig, 4);
            // A correct prologue alone must not authorize an unrelated audio function.
            assert(!compat::verifiedMainFunction(line));
            const unsigned branchWords[] = {11, 16, 7, 3, 4, 15, 17};
            const unsigned dest100[] = {0x809da0,0x8b00,0x9e2260,0x81970c,0x9edae8,0x819ff4,0x819c68};
            const unsigned dest130[] = {0x57a510,0x7800,0x75b260,0x58f1a0,0x769330,0x58fae0,0x58f730};
            const auto pc = off + branchWords[line-117] * 4;
            const auto dest = (compat::isV130() ? dest130 : dest100)[line-117];
            const uint32_t op = (line <= 119 ? 0x94000000 : 0x14000000) | (((dest-pc)/4) & 0x3ffffff);
            memcpy(image + pc, &op, 4);
            assert(compat::verifiedMainFunction(line) == uintptr_t(image) + off);
            uint32_t bad = orig ^ 1u;
            memcpy(image + off, &bad, 4);
            assert(compat::verifiedMainFunction(line) == 0);
        }
    }
    compat::version = compat::GameVersion::Unknown;
    assert(compat::verifiedMainFunction(117) == 0);
    return 0;
}
'''

behavior_program = common_harness + r'''
static void* gExpectedSceneAudio = reinterpret_cast<void*>(0x1111);
static void* gExpectedSeqAudio = reinterpret_cast<void*>(0x2222);
static bool gAllowAudioFns = true;

static void fnProcForRestart(const void* sa, const void* qa, bool noStop) {
    assert(sa == gExpectedSceneAudio && qa == gExpectedSeqAudio && !noStop);
    al::log.push_back("procForRestart");
}
static void fnStopCollectBgm(al::Scene* s, int fade) {
    assert(s == gStage && fade == 0);
    al::log.push_back("stopCollectBgm:0");
}
static void fnStopAllSound(const void* a, int fade, bool clearSit) {
    assert(a == gExpectedSceneAudio && fade == 0 && clearSit);
    al::log.push_back("stopAllSound");
}
static void fnClearBgmData(const void* a) {
    assert(a == gExpectedSceneAudio);
    al::log.push_back("clearBgmData");
}
static void fnClearAllFreezedSe(const void* a) {
    assert(a == gExpectedSceneAudio);
    al::log.push_back("clearAllFreezedSe");
}
static bool gShopBgmPlaying = false;
static bool fnIsPlayingBgmNamed(const al::IUseAudioKeeper* k, const char* name) {
    assert(k == static_cast<const al::IUseAudioKeeper*>(gStage) && strcmp(name, "Shop") == 0);
    al::log.push_back("isPlayingBgm:Shop");
    return gShopBgmPlaying;
}
static void fnStopBgmNamed(const al::IUseAudioKeeper* k, const char* name, int fade) {
    assert(k == static_cast<const al::IUseAudioKeeper*>(gStage) && strcmp(name, "Shop") == 0 && fade == 0);
    al::log.push_back("stopBgm:Shop:0");
}

namespace compat {
uintptr_t verifiedMainFunction(unsigned l2Line, GameVersion) {
    if (!gAllowAudioFns) return 0;
    switch (l2Line) {
    case 117: return reinterpret_cast<uintptr_t>(fnProcForRestart);
    case 118: return reinterpret_cast<uintptr_t>(fnStopCollectBgm);
    case 119: return reinterpret_cast<uintptr_t>(fnStopAllSound);
    case 120: return reinterpret_cast<uintptr_t>(fnClearBgmData);
    case 121: return reinterpret_cast<uintptr_t>(fnClearAllFreezedSe);
    case 122: return reinterpret_cast<uintptr_t>(fnIsPlayingBgmNamed);
    case 123: return reinterpret_cast<uintptr_t>(fnStopBgmNamed);
    default: return 0;
    }
}
}

SOURCE

struct DemoState : al::NerveStateBase {};
namespace {
struct StageSceneNrvPlay : al::Nerve {};
struct StageSceneNrvPause : al::Nerve {};
struct DemoStateNrvSkipDemo : al::Nerve {};
struct DemoStateNrvPlay : al::Nerve {};
}

int main() {
    const std::vector<std::string> fullAudioOrder = {
        "resume:0", "endPausePadRumble", "stopCollectBgm:0",
        "clearAllFreezedSe", "stopAllSound", "clearBgmData", "procForRestart", "kill",
    };

    for (auto v : {compat::GameVersion::V100, compat::GameVersion::V130}) {
        compat::version = v;
        edit::selectLayout();
        const auto* layout = compat::selectLayout();
        assert(layout != nullptr);

        StageScene scene;
        scene.mSceneObjArray[9] = true;
        al::Sequence seq;
        GameDataHolder holder;
        GameDataFile file;
        PlayerActorHakoniwa player;
        SceneAudioSystemPauseController pauseCtrl;
        unsigned char seqInfo[16]{};

        holder.file = &file;
        edit::field<unsigned char*>(&holder, layout->GameDataHolder_mSequenceInfo) = seqInfo;
        edit::field<SceneAudioSystemPauseController*>(&scene, layout->StageScene_mAudioSystemPauseController) = &pauseCtrl;
        edit::field<void*>(&scene, layout->Scene_mAudioDirector) = gExpectedSceneAudio;
        edit::field<void*>(&seq, layout->Sequence_mAudioDirector) = gExpectedSeqAudio;

        al::NerveKeeper sceneKeeper;
        al::NerveStateCtrl stateCtrl;
        StageSceneNrvPlay playNerve;
        StageSceneNrvPause pauseNerve;
        DemoState demoState;
        al::NerveKeeper demoKeeper;
        DemoStateNrvSkipDemo skipDemoNerve;
        DemoStateNrvPlay playDemoNerve;
        demoState.keeper = &demoKeeper;
        sceneKeeper.mStateCtrl = &stateCtrl;
        sceneKeeper.nerve = &playNerve;
        scene.keeper = &sceneKeeper;

        gStage = &scene;
        gSeq = &seq;
        gHolder = &holder;
        gPlayer = &player;

        // 1. Enter SandWorldShopStage via door "start".
        GameDataFunction::currentStage = "SandWorldShopStage";
        edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mPlayerStartId).format("%s", "start");
        edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mCheckpointName).format("%s", "");
        edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mRestartPoint).format("%s", "");
        edit::field<bool>(&file, layout->GameDataFile_mIsWarpCheckpoint) = false;
        edit::field<bool>(&file, layout->GameDataFile_mMissRestart) = false;
        *reinterpret_cast<int32_t*>(seqInfo + 8) = 0;
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());

        // 2. Simulate buying a Moon in the Shop: mPlayerStartId becomes "obj1234", mShopStatus = 1.
        edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mPlayerStartId).format("%s", "obj1234");
        *reinterpret_cast<int32_t*>(seqInfo + 8) = 1;
        auto snapShop = CategoryReloadScene::captureStageInit();
        *reinterpret_cast<int32_t*>(seqInfo + 8) = 0; // StageScene::init resets mShopStatus
        CategoryReloadScene::recordStageEntrance(&scene, snapShop);

        // Also dirty RestartArea and boss/shop flags.
        edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mRestartPoint).format("%s", "obj999");
        *reinterpret_cast<int32_t*>(seqInfo + 0) = 1;
        seqInfo[4] = 1;
        seqInfo[5] = 1;
        *reinterpret_cast<int32_t*>(seqInfo + 8) = 2;

        // 3. SkipDemo and Pause must still refuse both entrance reload and TAS reload.
        al::log.clear();
        sceneKeeper.nerve = &pauseNerve;
        al::StateInfo pauseInfo{&demoState, &pauseNerve};
        demoKeeper.nerve = &playDemoNerve;
        stateCtrl.info = &pauseInfo;
        assert(!CategoryReloadScene::tryReloadAtEntrance(&scene));
        assert(!CategoryReloadScene::tryReloadAtEntranceForTas(&scene, true));
        assert(al::log.empty());

        sceneKeeper.nerve = &playNerve;
        al::StateInfo skipInfo{&demoState, &playNerve};
        demoKeeper.nerve = &skipDemoNerve;
        stateCtrl.info = &skipInfo;
        assert(!CategoryReloadScene::tryReloadAtEntrance(&scene));
        assert(!CategoryReloadScene::tryReloadAtEntranceForTas(&scene, true));
        assert(al::log.empty());

        // 4. TAS path preserves Checkpoint::SceneEntry state (mShopStatus, start ID, restart point)
        //    and health (the checkpoint restores it); it can reset the sound.
        demoKeeper.nerve = &playDemoNerve;
        file.hp.mCurrentHealth = 1;
        for (bool sound : {false, true}) {
            al::log.clear();
            assert(CategoryReloadScene::tryReloadAtEntranceForTas(&scene, sound));
            assert(al::log == (sound ? fullAudioOrder : std::vector<std::string>({"kill"})));
            assert(file.hp.mCurrentHealth == 1);
            assert(*reinterpret_cast<int32_t*>(seqInfo + 0) == 1 && *reinterpret_cast<int32_t*>(seqInfo + 8) == 2);
            assert(strcmp(edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mPlayerStartId).cstr(), "obj1234") == 0);
            assert(strcmp(edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mRestartPoint).cstr(), "obj999") == 0);
        }

        // 4b. A script's opening warp gets the same sound reset and full health, without a kill.
        al::log.clear();
        CategoryReloadScene::resetForTasStart(&scene, &holder);
        assert(al::log == std::vector<std::string>(fullAudioOrder.begin(), fullAudioOrder.end() - 1));
        assert(file.hp.mCurrentHealth == 3 && *reinterpret_cast<int32_t*>(seqInfo + 8) == 2);
        al::log.clear();
        file.hp = {true, 1, true, false};
        CategoryReloadScene::resetForTasStart(nullptr, &holder);
        assert(al::log.empty() && file.hp.mCurrentHealth == 9);
        file.hp = {false, 1, true, false};
        CategoryReloadScene::resetForTasStart(nullptr, &holder);
        assert(file.hp.mCurrentHealth == 6);
        file.hp = {true, 1, true, true};
        CategoryReloadScene::resetForTasStart(nullptr, &holder);
        assert(file.hp.mCurrentHealth == 3);
        file.hp = {false, 1, false, false};

        // 5. Full entrance reload runs complete audio reset in exact order, resets GameSequenceInfo,
        //    restores shop entrance "start" (preventing ShoppingWatcherStateWear), clears RestartPoint.
        al::log.clear();
        gAllowAudioFns = true;
        assert(CategoryReloadScene::tryReloadAtEntrance(&scene));
        assert(al::log == fullAudioOrder && file.hp.mCurrentHealth == 3);
        assert(*reinterpret_cast<int32_t*>(seqInfo + 0) == 0 && seqInfo[4] == 0 && seqInfo[5] == 0);
        assert(*reinterpret_cast<int32_t*>(seqInfo + 8) == 0);
        assert(strcmp(edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mPlayerStartId).cstr(), "start") == 0);
        assert(strcmp(edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mRestartPoint).cstr(), "") == 0);
        assert(strcmp(edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mCheckpointName).cstr(), "") == 0);
        // Simulate reloaded scene init; entrance must remain "start".
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());

        // 6. Unverified audio functions degrade gracefully without crashing.
        al::log.clear();
        gAllowAudioFns = false;
        assert(CategoryReloadScene::tryReloadAtEntrance(&scene));
        assert(al::log == std::vector<std::string>({"resume:0", "endPausePadRumble", "kill"}));
        gAllowAudioFns = true;
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());

        // 7. Checkpoint warp + multiple consecutive reloads preserve checkpoint entrance.
        GameDataFunction::currentStage = "SandWorldHomeStage";
        edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mPlayerStartId).format("%s", "");
        edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mCheckpointName).format("%s", "flag_inv");
        edit::field<bool>(&file, layout->GameDataFile_mIsWarpCheckpoint) = true;
        auto snapWarp = CategoryReloadScene::captureStageInit();
        edit::field<bool>(&file, layout->GameDataFile_mIsWarpCheckpoint) = false;
        CategoryReloadScene::recordStageEntrance(&scene, snapWarp);
        assert(CategoryReloadScene::tryReloadAtEntrance(&scene));
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());
        edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mRestartPoint).format("%s", "ra_later");
        assert(CategoryReloadScene::tryReloadAtEntrance(&scene));
        assert(strcmp(edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mCheckpointName).cstr(), "flag_inv") == 0);
        assert(strcmp(edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mRestartPoint).cstr(), "") == 0);
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());

        // 8. Reload At Position: refuses during Skip/Pause and when mIsStageChanging; otherwise
        //    calls changeNextStage("start"), runs full audio reset, kills immediately, and keeps entrance.
        CategoryReloadScene cat("Reload Scene", "desc", nullptr);
        cat.mIsLoadPos = true;
        sceneKeeper.nerve = &pauseNerve;
        stateCtrl.info = &pauseInfo;
        al::log.clear();
        assert(!cat.tryReload() && al::log.empty());

        sceneKeeper.nerve = &playNerve;
        stateCtrl.info = &skipInfo;
        demoKeeper.nerve = &playDemoNerve;
        holder.mIsStageChanging = true;
        assert(!cat.tryReload() && al::log.empty());

        holder.mIsStageChanging = false;
        assert(cat.tryReload());
        std::vector<std::string> expectedPosOrder = {"changeNextStage:start"};
        expectedPosOrder.insert(expectedPosOrder.end(), fullAudioOrder.begin(), fullAudioOrder.end());
        assert(al::log == expectedPosOrder);
        assert(cat.reloadStageForPos == 0);
        // Simulate Reload At Position StageScene::init with startId="start"; must NOT clobber flag_inv!
        edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mPlayerStartId).format("%s", "start");
        edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mCheckpointName).format("%s", "");
        holder.mIsStageChanging = false;
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());
        // Disable Reload At Position and reload at entrance -> still restores flag_inv!
        cat.mIsLoadPos = false;
        assert(cat.tryReload());
        assert(strcmp(edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mCheckpointName).cstr(), "flag_inv") == 0);

        assert(cat.reloadStageForPos == -1);
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());
        al::log.clear();
        holder.mIsStageEnding = true;
        assert(!cat.tryReload() && al::log.empty());
        holder.mIsStageEnding = false;
        holder.mIsStageChanging = true;
        assert(!cat.tryReload() && al::log.empty());
        holder.mIsStageChanging = false;
        // A different slot can reuse the same file address and stage.
        holder.slot = 2;
        auto& id = edit::field<sead::FixedSafeString<128>>(&file, layout->GameDataFile_mPlayerStartId);
        id.format("%s", "obj74");
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());
        // A real door and a status-zero costume return can both use obj IDs.
        alignas(8) unsigned char watcher[0x140]{};
        edit::field<const char*>(watcher, 0x128) = "obj88";
        void* actors[] = {watcher};
        al::LiveActorGroup group{1, actors};
        edit::field<al::LiveActorGroup*>(&scene, layout->StageScene_mShoppingWatcherGroup) = &group;
        id.format("%s", "obj75");
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());
        id.format("%s", "obj88");
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());
        id.format("%s", "later");
        scene.mSceneObjArray[9] = false;
        assert(cat.tryReload() && !strcmp(id.cstr(), "obj75"));
        for (const auto& call : al::log) assert(call != "stopCollectBgm:0");
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());
        id.format("%s", "");
        edit::field<bool>(&file, layout->GameDataFile_mIsWarpCheckpoint) = true;
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());
        id.format("%s", "changed");
        assert(cat.tryReload() && !*id.cstr());
        CategoryReloadScene::recordStageEntrance(&scene, CategoryReloadScene::captureStageInit());

        // 9. While TAS is running, tryReload() delegates to STAS::restartScene() (never full reset).
        STAS tas;
        tas.canRestart = true;
        STAS::inst = &tas;
        al::log.clear();
        assert(cat.tryReload() && tas.restarts == 1 && al::log.empty());
        tas.canRestart = false;
        assert(!cat.tryReload() && al::log.empty());
        tas.isRewinding = false;
        assert(!cat.tryReload() && al::log.empty());
        STAS::inst = nullptr;
    }
    return 0;
}
'''

stas_text = (ROOT / 'src/smo-tas/STAS.cpp').read_text()
assert 'CategoryReloadScene::tryReloadAtEntranceForTas(scene,' in stas_text
assert 'CategoryReloadScene::tryReloadAtEntrance(' not in stas_text

header_src = strip_includes('include/devgui/categories/hotkeys/CategoryReloadScene.h')
with tempfile.TemporaryDirectory() as tmp:
    exe1 = Path(tmp) / 'test_verify'
    subprocess.run(
        ['clang++', '-std=c++20', '-I', str(ROOT / 'include'), '-x', 'c++', '-', '-o', str(exe1)],
        input=verify_program.replace('HEADER', header_src).replace('TABLE', strip_includes('src/compat/PatchSites.cpp')),
        text=True, check=True)
    subprocess.run([exe1], check=True)

    exe2 = Path(tmp) / 'test_behavior'
    subprocess.run(
        ['clang++', '-std=c++20', '-I', str(ROOT / 'include'), '-x', 'c++', '-', '-o', str(exe2)],
        input=behavior_program.replace('HEADER', header_src).replace('SOURCE', strip_includes('src/devgui/categories/hotkeys/CategoryReloadScene.cpp')),
        text=True, check=True)
    subprocess.run([exe2], check=True)

print('PASS: Reload Scene resets audio/sequence/shop entrance on 1.0.0 & 1.3.0 and isolates TAS')
