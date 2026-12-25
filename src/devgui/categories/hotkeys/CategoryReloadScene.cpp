#include "devgui/GuiCompat.h"
#include "devgui/categories/edit/EditLayout.h"
#include "devgui/categories/hotkeys/CategoryReloadScene.h"

#include "compat/Layout.h"
#include "compat/PatchSites.h"

#include "al/Library/LiveActor/ActorMovementFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/LiveActor/LiveActorGroup.h"
#include "al/Library/Nerve/NerveKeeper.h"
#include "al/Library/Nerve/NerveStateCtrl.h"
#include "al/Library/Scene/SceneObjHolder.h"
#include "al/Library/Scene/SceneUtil.h"

#include "game/MapObj/ChangeStageInfo.h"
#include "game/Scene/SceneAudioSystemPauseController.h"
#include "game/System/GameDataFile.h"
#include "game/System/GameDataFunction.h"
#include "game/System/PlayerHitPointData.h"
#include "game/System/GameDataHolder.h"

#include "custom/game/Scene/StageScene.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <cxxabi.h>
#include <typeinfo>

#include "helpers/GetHelper.h"
#include "helpers/PlayerHelper.h"
#include "smo-tas/STAS.h"
#include "imgui.h"

namespace {
enum : unsigned {
    L2ProcForRestart = 117,
    L2StopCollectBgm = 118,
    L2StopAllSound = 119,
    L2ClearBgmData = 120,
    L2ClearAllFreezedSe = 121,
};

struct SavedEntrance {
    GameDataFile* file = nullptr;
    int slot = -1;
    bool valid = false;
    char stage[128]{};
    char startId[128]{};
    char checkpoint[128]{};
};

SavedEntrance sSavedEntrance{};
std::atomic<bool> sReloadPending{false};

template <size_t N>
void copyText(char (&dst)[N], const char* src) {
    if (!src) {
        dst[0] = '\0';
        return;
    }
    const size_t len = strnlen(src, N - 1);
    memcpy(dst, src, len);
    dst[len] = '\0';
}

template <class Fn>
Fn* verifiedGameFn(unsigned l2Line) {
    return reinterpret_cast<Fn*>(compat::verifiedMainFunction(l2Line));
}

bool canReloadScene(StageScene* scene) {
    auto* holder = tryGetGameDataHolder();
    if (!holder || !holder->getGameDataFile() || holder->mNextFile || holder->mIsStageChanging || holder->mIsStageEnding)
        return false;
    if (!scene || tryGetStageScene() != scene || !scene->getNerveKeeper() || !scene->getNerveKeeper()->mStateCtrl)
        return false;

    al::NerveKeeper* sceneNerveKeeper = scene->getNerveKeeper();
    const al::Nerve* sceneNerve = sceneNerveKeeper->getCurrentNerve();
    if (!sceneNerve || sceneNerve == edit::nativePause)
        return false;
    auto* ctrl = sceneNerveKeeper->mStateCtrl;
    auto* state = gui::findStateInfo(ctrl, sceneNerve);
    if (state && state->state && state->state->getNerveKeeper()) {
        const al::Nerve* stateNerve = state->state->getNerveKeeper()->getCurrentNerve();
        if (!stateNerve)
            return false;
        int status;
        char* sceneName = abi::__cxa_demangle(typeid(*scene).name(), nullptr, nullptr, &status);
        char* stateName = abi::__cxa_demangle(typeid(*state->state).name(), nullptr, nullptr, &status);

        if (stateName && sceneName) {
            char* stateNrvName = abi::__cxa_demangle(typeid(*stateNerve).name(), nullptr, nullptr, &status);
            char* sceneNerveName = abi::__cxa_demangle(typeid(*sceneNerve).name(), nullptr, nullptr, &status);

            if (stateNrvName && sceneNerveName) {
                auto action = [](const char* name, const char* owner) {
                    auto prefix = name[0] == '(' ? strlen("(anonymous namespace)::") : 0;
                    auto offset = prefix + strlen(owner) + strlen("Nrv");
                    return strlen(name) >= offset ? name + offset : "";
                };
                const char* stateAction = action(stateNrvName, stateName);
                bool skip = strcmp(stateAction, "SkipDemo") == 0 || strcmp(stateAction, "Skip") == 0 ||
                            strcmp(action(sceneNerveName, sceneName), "Pause") == 0;

                free(stateNrvName);
                free(sceneNerveName);

                if (skip) {
                    free(stateName);
                    free(sceneName);
                    return false;
                }
            }
            free(stateName);
            free(sceneName);
        }
    }
    return true;
}

bool isShopEntrance(StageScene* scene, const char* startId) {
    if (!*startId)
        return false;
    auto* group = edit::field<al::LiveActorGroup*>(scene, edit::layout->StageScene_mShoppingWatcherGroup);
    if (!group || !group->mActors)
        return false;
    for (int i = 0; i < group->mActorCount; ++i) {
        auto* watcher = group->mActors[i];
        // ShoppingWatcher::init registers its placement string (+0x120, data +0x128)
        // as a player start on both versions. Other actors also use "obj..." IDs.
        const char* id = watcher ? edit::field<const char*>(watcher, 0x128) : nullptr;
        if (id && !strcmp(id, startId))
            return true;
    }
    return false;
}

// A fresh entry has full health. Same rule as PlayerHitPointData::recoverMax.
void recoverHealth(GameDataHolder* holder) {
    auto* file = holder ? holder->getGameDataFile() : nullptr;
    auto* health = file ? file->getPlayerHitPointData() : nullptr;
    if (!health)
        return;
    const bool assist = health->mIsKidsMode && !health->mIsForceNormalMode;
    const bool extra = health->mIsHaveMaxUpItem && !health->mIsForceNormalMode;
    health->mCurrentHealth = (assist ? 6 : 3) + (extra ? 3 : 0);
}

void resetAudio(StageScene* scene) {
    const compat::Layout* layout = compat::selectLayout();
    if (!layout || !scene)
        return;

    // 1. Immediately clear any scene audio pause (SnapShot, CollectionList, StagePause,
    //    RacePause, or a pending 1-frame delayed resume) and pad rumble pause.
    if (auto* pauseCtrl = edit::field<SceneAudioSystemPauseController*>(scene, layout->StageScene_mAudioSystemPauseController))
        pauseCtrl->resume(0);
    al::endPausePadRumble(scene);

    // 2. Stop CollectBgm (music list) immediately and re-enable BGM situation changes.
    // 1.0.0 rs::stopCollectBgm dereferences scene object 9 unconditionally.
    auto* objects = scene->getSceneObjHolder();
    if (objects && objects->mArraySize > 9 && objects->mSceneObjArray && objects->mSceneObjArray[9]) {
        if (auto* stopCollect = verifiedGameFn<void(al::Scene*, int)>(L2StopCollectBgm))
            stopCollect(scene, 0);
    }

    al::Sequence* seq = tryGetSequence();
    void* sceneAudio = edit::field<void*>(scene, layout->Scene_mAudioDirector);
    void* seqAudio = seq ? edit::field<void*>(seq, layout->Sequence_mAudioDirector) : nullptr;

    // 3. Stop scene-local SE/BGM (including ShopBgmPlayer's BgmMultiPlayingController, which
    //    BgmDirector::finalize would otherwise keep playing with isKeepBgm=true) and clear
    //    recorded play/pause points before sequence-level restart reset.
    if (sceneAudio) {
        if (auto* clearFreezed = verifiedGameFn<void(const void*)>(L2ClearAllFreezedSe))
            clearFreezed(sceneAudio);
        if (auto* stopAll = verifiedGameFn<void(const void*, int, bool)>(L2StopAllSound))
            stopAll(sceneAudio, 0, true);
        if (auto* clearBgm = verifiedGameFn<void(const void*)>(L2ClearBgmData))
            clearBgm(sceneAudio);
    }

    // 4. Perform the native restart audio reset on the persistent sequence AudioDirector:
    //    stop all sequence SE/BGM, clear BgmPlayPointRecorder, clear all BGM situations
    //    (In2DArea, Capture, Shop, Boss*, InWater, ShowMap, Talk, etc.), reset 3D BGM,
    //    and finalize + restart AudioDuckingDirector on both directors.
    if (auto* procRestart = verifiedGameFn<void(const void*, const void*, bool)>(L2ProcForRestart))
        procRestart(sceneAudio, seqAudio, false);
}

void resetAudioAndSceneState(StageScene* scene, bool restoreEntrance) {
    const compat::Layout* layout = compat::selectLayout();
    if (!layout || !scene)
        return;
    resetAudio(scene);

    // 5. Clear non-save sequence/scene flags that survive StageScene::kill():
    //    boss battle / invalid-save flags and shop post-buy status.
    GameDataHolder* holder = tryGetGameDataHolder();
    if (!holder)
        return;
    recoverHealth(holder);
    if (auto* seqInfo = edit::field<unsigned char*>(holder, layout->GameDataHolder_mSequenceInfo)) {
        *reinterpret_cast<int32_t*>(seqInfo + 0) = 0; // mSceneStatus
        seqInfo[4] = 0;                               // mIsBossBattle
        seqInfo[5] = 0;                               // mIsInvalidSave
        *reinterpret_cast<int32_t*>(seqInfo + 8) = 0; // mShopStatus
    }

    if (!restoreEntrance)
        return;

    // 6. Restore stage entrance start ID and clear mid-stage restart points without touching
    //    save progression (moons, coins, unlocked flags). This prevents ShoppingWatcher from
    //    triggering ShoppingWatcherStateWear ("WearEnd") after buying a Moon/item in a shop,
    //    and prevents RestartArea / mid-stage checkpoints from overriding the scene entrance.
    GameDataFile* file = holder->getGameDataFile();
    if (!file)
        return;
    edit::field<sead::FixedSafeString<128>>(file, layout->GameDataFile_mRestartPoint).format("%s", "");
    edit::field<bool>(file, layout->GameDataFile_mIsWarpCheckpoint) = false;
    edit::field<bool>(file, layout->GameDataFile_mMissRestart) = false;

    const char* stage = GameDataFunction::getCurrentStageName(holder);
    if (sSavedEntrance.valid && sSavedEntrance.file == file && sSavedEntrance.slot == holder->getPlayingFileId() &&
        stage && strcmp(sSavedEntrance.stage, stage) == 0) {
        edit::field<sead::FixedSafeString<128>>(file, layout->GameDataFile_mPlayerStartId)
            .format("%s", sSavedEntrance.startId);
        edit::field<sead::FixedSafeString<128>>(file, layout->GameDataFile_mCheckpointName)
            .format("%s", sSavedEntrance.checkpoint);
    }
}
}  // namespace

CategoryReloadScene::CategoryReloadScene(const char* catName, const char* catDesc, sead::Heap* heap) : CategoryHotkeyBase(catName, catDesc, heap) {
    edit::selectLayout();
    // D-pad Up reloads the scene without having to enable it every boot.
    mIsOverride = true;
}

CategoryReloadScene::StageInitSnapshot CategoryReloadScene::captureStageInit() {
    StageInitSnapshot snap{};
    const compat::Layout* layout = compat::selectLayout();
    if (!layout)
        return snap;
    GameDataHolder* holder = tryGetGameDataHolder();
    GameDataFile* file = holder ? holder->getGameDataFile() : nullptr;
    if (!file)
        return snap;

    snap.file = file;
    if (auto* seqInfo = edit::field<unsigned char*>(holder, layout->GameDataHolder_mSequenceInfo))
        snap.shopStatus = *reinterpret_cast<int32_t*>(seqInfo + 8);
    snap.isWarpCheckpoint = edit::field<bool>(file, layout->GameDataFile_mIsWarpCheckpoint);
    snap.isMissRestart = edit::field<bool>(file, layout->GameDataFile_mMissRestart);
    copyText(snap.startId, edit::field<sead::FixedSafeString<128>>(file, layout->GameDataFile_mPlayerStartId).cstr());
    copyText(snap.checkpoint, edit::field<sead::FixedSafeString<128>>(file, layout->GameDataFile_mCheckpointName).cstr());
    snap.valid = true;
    return snap;
}

void CategoryReloadScene::recordStageEntrance(StageScene* scene, const StageInitSnapshot& snap) {
    const bool fromReload = sReloadPending.exchange(false, std::memory_order_acq_rel);
    if (!snap.valid) {
        sSavedEntrance = {};
        return;
    }

    GameDataHolder* holder = tryGetGameDataHolder();
    GameDataFile* file = holder ? holder->getGameDataFile() : nullptr;
    if (!file || file != snap.file) {
        sSavedEntrance = {};
        return;
    }

    const char* stage = GameDataFunction::getCurrentStageName(holder);
    if (!stage || !*stage) {
        sSavedEntrance = {};
        return;
    }

    const bool sameStage =
        sSavedEntrance.valid && sSavedEntrance.file == file && sSavedEntrance.slot == holder->getPlayingFileId() &&
        strcmp(sSavedEntrance.stage, stage) == 0;
    const bool isShopOrCloset = snap.shopStatus != 0 || !strcmp(snap.startId, "ClosetStart") ||
                                (!snap.isWarpCheckpoint && !snap.isMissRestart && isShopEntrance(scene, snap.startId));

    if (!sameStage) {
        sSavedEntrance.file = file;
        sSavedEntrance.slot = holder->getPlayingFileId();
        copyText(sSavedEntrance.stage, stage);
        copyText(sSavedEntrance.startId, isShopOrCloset ? "" : snap.startId);
        copyText(sSavedEntrance.checkpoint, snap.isWarpCheckpoint ? snap.checkpoint : "");
        sSavedEntrance.valid = true;
        return;
    }

    if (fromReload || isShopOrCloset || snap.isMissRestart)
        return;

    if (snap.isWarpCheckpoint) {
        copyText(sSavedEntrance.startId, snap.startId);
        copyText(sSavedEntrance.checkpoint, snap.checkpoint);
        return;
    }

    copyText(sSavedEntrance.startId, snap.startId);
    sSavedEntrance.checkpoint[0] = '\0';
}

void CategoryReloadScene::updateCat() {
    CategoryHotkeyBase::updateCat();
    PlayerActorHakoniwa* player = tryGetPlayerActorHakoniwa();

    // check if player exists
    if (!player)
        return;

    // stage reload code if position reloading is enabled (has to run in a constant loop)
    if (reloadStageForPos != -1) {
        if (auto* tas = STAS::instance(); tas && (tas->isRunning() || tas->rewinding())) {
            reloadStageForPos = -1;
            return;
        }
        reloadStageForPos++;
        if (reloadStageForPos == PlayerHelper::ReloadPlacementFrame) {
            PlayerHelper::placeAfterReload(player, reloadStageTrans, reloadStageQuat, sead::Vector3f::zero);
            reloadStageForPos = -1;
        }
    }
}

void CategoryReloadScene::hotkeyFunc() {
    tryReload();
}

bool CategoryReloadScene::tryReload() {
    // While a TAS plays, reloading restarts the TAS from the start of this scene
    // (its checkpoint) instead of reloading under the running script.
    if (auto* tas = STAS::instance(); tas && (tas->isRunning() || tas->rewinding())) {
        if (!tas->canRestartScene())
            return false;
        tas->restartScene();
        return tas->rewinding();
    }
    PlayerActorHakoniwa* player = tryGetPlayerActorHakoniwa();
    StageScene* stageScene = tryGetStageScene();
    GameDataHolder* holder = tryGetGameDataHolder();

    // check if player exists
    if (!player || !stageScene || !holder)
        return false;

    // reload stage at entrance if position reloading is disabled
    if (!mIsLoadPos) {
        if (!tryReloadAtEntrance(stageScene))
            return false;
        reloadStageForPos = -1;
        return true;
    }

    // reload stage at current position if position reloading is enabled
    if (mIsLoadPos) {
        if (!canReloadScene(stageScene))
            return false;
        reloadStageForPos = 0;
        reloadStageTrans = al::getTrans(player);
        reloadStageQuat = al::getQuat(player);
        auto accessor = edit::field<GameDataHolderAccessor>(stageScene, edit::layout->StageScene_mGameDataHolder);
        ChangeStageInfo info = ChangeStageInfo(holder, "start", GameDataFunction::getCurrentStageName(accessor), false, -1,
                                               ChangeStageInfo::SubScenarioType::NO_SUB_SCENARIO);
        sReloadPending.store(true, std::memory_order_release);
        holder->changeNextStage(&info, 0);
        resetAudioAndSceneState(stageScene, false);
        stageScene->kill();
    }
    return true;
}

bool CategoryReloadScene::tryReloadAtEntrance(StageScene* scene) {
    if (!canReloadScene(scene))
        return false;
    sReloadPending.store(true, std::memory_order_release);
    resetAudioAndSceneState(scene, true);
    scene->kill();
    return true;
}

bool CategoryReloadScene::tryReloadAtEntranceForTas(StageScene* scene, bool resetSound) {
    if (!canReloadScene(scene))
        return false;
    if (resetSound)
        resetAudio(scene);
    scene->kill();
    return true;
}

void CategoryReloadScene::resetForTasStart(StageScene* scene, GameDataHolder* holder) {
    resetAudio(scene);
    recoverHealth(holder);
}

void CategoryReloadScene::updateCatDisplay() {
    CategoryHotkeyBase::updateCatDisplay();

    if (!mIsOverride)
        return;

    // draw checkbox to enable/disable position reloading
    ImGui::Checkbox("Reload At Position", &mIsLoadPos);
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("Reloads the scene at the position\nyou are currently at");

    if (auto* tas = STAS::instance()) {
        ImGui::Checkbox("Keep TAS Speed", &tas->mRestartKeepsSpeed);
        if (ImGui::IsItemHovered())
            ImGui::SetTooltip("While a TAS is running, Reload Scene restarts it\nfrom where it entered this scene.\nOn: continue at the script's speedup.\nOff: continue at normal speed.");
    }
}
