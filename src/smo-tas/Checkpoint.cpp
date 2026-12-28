#include "devgui/settings/LeafWind.h"
#include "smo-tas/STAS.h"
#include "smo-tas/TasRandom.h"

#include <cstring>

#include "hk/hook/InstrUtil.h"
#include "hk/hook/Trampoline.h"
#include "al/Library/Bgm/BgmLineFunction.h"
#include "al/Library/Camera/CameraUtil.h"
#include "al/Library/Sequence/Sequence.h"
#ifdef LUNAKIT_TAS_DETERMINISM
#include "hk/svc/cpu.h"
#include "hk/util/Context.h"
#endif
#include "sead/heap/seadFrameHeap.h"
#include "sead/heap/seadHeapMgr.h"
#include "sead/stream/seadRamStream.h"
#include "al/Library/Controller/JoyPadAccelerometerAddon.h"
#include "al/Library/Controller/PadGyroAddon.h"
#include "al/Library/Memory/HeapUtil.h"
#include "al/Library/Yaml/ByamlIter.h"
#include "al/Library/Yaml/Writer/ByamlWriter.h"
#include "game/MapObj/ChangeStageInfo.h"
#include "game/System/GameDataFile.h"
#include "game/System/GameDataFunction.h"
#include "game/System/GameDataHolder.h"
#include "game/System/GameDataHolderWriter.h"
#include "game/System/GameProgressData.h"
#include "game/System/SaveDataAccessFunction.h"
#include "game/System/TempSaveData.h"
#include "game/System/WorldList.h"
#include "game/System/WorldWarpTalkData.h"
#include "compat/Layout.h"
#include "compat/PatchSites.h"
#include "devgui/DevGuiManager.h"
#include "helpers/FallRescue.h"
#include "helpers/GetHelper.h"
#include "helpers/PlayerHelper.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "al/Library/LiveActor/ActorPoseKeeper.h"
#include "al/Library/Nerve/NerveKeeper.h"
#include <typeinfo>
#include "al/Library/LiveActor/ActorMovementFunction.h"
#include "game/System/PlayerHitPointData.h"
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
static_assert(offsetof(GameDataHolder, mTempSaveData) == compat::layout100.GameDataHolder_mTempSaveData);
static_assert(offsetof(GameDataFile, mCurrentStageName) == 0x328);
static_assert(offsetof(GameDataFile, mCoinNum) == 0x5d8);
static_assert(offsetof(TempSaveData, mWorldIndex) == 0x18);
static_assert(offsetof(TempSaveData, mWorldValues) == 0x20);
static_assert(offsetof(GameProgressData, mHomeStatus) == 0x34);
static_assert(offsetof(GameProgressData, mIsFirstTimeWorld) == 0x48);
static_assert(offsetof(GameProgressData, mWaterfallWorldProgress) == 0x50);
static_assert(offsetof(PlayerActorHakoniwa, mRippleGenerator) == 0x278);

bool sampleEntryBgm(bool& shopOut, bool& anyOut) {
    auto* seq = tryGetSequence();
    if (!seq)
        return false;
    auto* keeper = static_cast<const al::IUseAudioKeeper*>(seq);
    auto* isPlayingNamed = reinterpret_cast<bool (*)(const al::IUseAudioKeeper*, const char*)>(
        compat::verifiedMainFunction(122));
    if (!isPlayingNamed)
        return false;
    shopOut = isPlayingNamed(keeper, "Shop");
    anyOut = al::isPlayingBgm(keeper);
    return true;
}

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

// Restore the flags after the flight, before the arrival actors initialize.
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

// ShopTalkData::read has a native key typo ("IsShowNewItemMoonNunList") on
// both 1.0.0 and 1.3.0, leaving the moon-threshold shown list zeroed after
// tryReadByamlData(). Preserve it so reopening a shop cannot replay dialogue.
struct ShopTalkState {
    static constexpr int maxMoonNum = 64;
    int count;
    u8 shown[maxMoonNum];

    void read(GameDataFile* file) {
        count = 0;
        auto* data = field<unsigned char*>(file, layout->GameDataFile_mShopTalkData);
        if (!data)
            return;
        const int n = field<int>(data, layout->ShopTalkData_mShowNewItemMoonNumCount);
        auto* list = field<u8*>(data, 0x20);
        if (!list || n <= 0 || n > maxMoonNum)
            return;
        count = n;
        memcpy(shown, list, n);
    }

    void write(GameDataFile* file) const {
        if (!count)
            return;
        auto* data = field<unsigned char*>(file, layout->GameDataFile_mShopTalkData);
        if (!data)
            return;
        const int n = field<int>(data, layout->ShopTalkData_mShowNewItemMoonNumCount);
        auto* list = field<u8*>(data, 0x20);
        if (!list || n != count)
            return;
        memcpy(list, shown, n);
    }
};
// setPlayingFileId resets both TempSaveData banks, including the objects
// explicitly marked "no write save data". Copy IDs only, never SafeStrings,
// heap arrays, tree links or actors. The banks change places on a world swap.
struct Temporary {
    struct Object { Text<> stage, id; };
    struct Bank {
        int world, scenario;
        Object objects[3][TempSaveData::maxObjEntries];
    } banks[2];

    void transfer(GameDataHolder* holder, bool restore) {
        for (int i = 0; i < 2; ++i) {
            auto* data = field<TempSaveData*>(holder, layout->GameDataHolder_mTempSaveData + i * sizeof(void*));
            auto& b = banks[i];
            if (!data)
                continue;
            if (restore) {
                data->mWorldIndex = b.world;
                data->mScenarioIndex = b.scenario;
            } else {
                b.world = data->mWorldIndex;
                b.scenario = data->mScenarioIndex;
            }
            UniqObjInfo* groups[] = {data->mWorldObjects.begin(), data->mMiniGameObjects.begin(), data->mScenarioObjects.begin()};
            for (int group = 0; group < 3; ++group) {
                for (int n = 0; n < TempSaveData::maxObjEntries; ++n) {
                    auto& obj = groups[group][n];
                    auto& copy = b.objects[group][n];
                    if (restore) {
                        // The game's reset already cleared every slot.
                        if (*copy.stage.value) {
                            obj.stageName.format("%s", copy.stage.value);
                            obj.objId.format("%s", copy.id.value);
                        }
                    } else {
                        copy.stage.set(obj.stageName.cstr());
                        if (*copy.stage.value)
                            copy.id.set(obj.objId.cstr());
                    }
                }
            }
        }
    }
};
Temporary atStart;

// The loader can outlive End All. Publish a copy, never a history pointer.
struct InitSeed {
    GameDataFile* file;
    Text<> stage;
    int scenario;
    u32 words[4];
    u8 cameraPlayed[16];
    bool hasCamera;
};
InitSeed initSeed;
std::atomic<bool> seedPending{false};

struct SceneEntry {
    TalkState talk;
    ShopTalkState shopTalk;
    Text<> sourceStage;
    int requestScenario, coins, hp;
    bool hasHp, maxUp, forced, hasSeed, hasCamera, seedApplied;
    u32 seed[4];
    u8 cameraPlayed[16];
    struct ShopShine {
        int index;
        bool isGet;
        int status;
        u64 getTime;
    };
    static constexpr int maxShopShines = 4;
    int shopStatus, shopWorld, shopShineNum, shineNum, shopShineCount;
    bool hasShopShine, hasBgm, shopBgm, anyBgm;
    ShopShine shopShines[maxShopShines];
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

    void read(GameDataHolder* holder, GameDataFile* file, const char* name, int number);
    bool enter(GameDataHolder* holder, bool sceneStart) const;
};

// startStage consumes arrival flags. Keep only the current scene's entry
// metadata until endInit publishes it to the movement thread, even if the user
// starts a script later in the scene. No save or heap allocation here.
SceneEntry current;

void SceneEntry::read(GameDataHolder* holder, GameDataFile* file, const char* name, int number) {
    stage.set(name);
    scenario = number;
    sourceStage.set(file->mCurrentStageName.cstr());
    coins = file->mCoinNum;
    if (auto* health = file->getPlayerHitPointData()) {
        hasHp = true;
        hp = health->mCurrentHealth;
        maxUp = health->mIsHaveMaxUpItem;
        forced = health->mIsForceNormalMode;
    }
    talk.read(file);
    shopTalk.read(file);
    scenarioOverride = field<int>(file, layout->GameDataFile_mScenarioOverride);
    auto* info = field<ChangeStageInfo*>(file, layout->GameDataFile_mChangeStageInfo);
    if (info && !strcmp(name, info->getStageName())) {
        request = true;
        requestScenario = info->getScenarioNo();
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
    world = field<int>(file, layout->GameDataFile_mCurrentWorldId);
    prevWorld = field<int>(file, layout->GameDataFile_mPrevWorldId);
    nextWorld = field<int>(file, layout->GameDataFile_mNextWorldId);
    first = field<bool>(file, layout->GameDataFile_mIsEnterStageFirst);
    warpCheckpoint = field<bool>(file, layout->GameDataFile_mIsWarpCheckpoint);
    miss = field<bool>(file, layout->GameDataFile_mMissRestart);
    toHome = field<bool>(file, layout->GameDataFile_mReturnToHome);
    award = field<bool>(file, layout->GameDataFile_mAwardSpecial);
    hole = field<bool>(file, layout->GameDataFile_mWorldWarpHole);
    if (auto* seqInfo = field<unsigned char*>(holder, layout->GameDataHolder_mSequenceInfo))
        shopStatus = field<int>(seqInfo, 8);
    // StageScene::init consumes mShopStatus (BuyShine=1, BuyShineMany=2):
    // Shine::initAfterPlacement calls Shine::getDirect() -> setGotShine() BEFORE
    // movement captures the checkpoint BYAML. Snapshot the pre-getDirect shop moon
    // counts and HintInfo flags so re-entering replays Shine::getDirect once.
    if (shopStatus == 1 || shopStatus == 2) {
        const int w = world > 0 ? world : 0;
        auto* shopNums = field<int*>(file, layout->GameDataFile_mShopShineNum);
        auto* shineNums = field<int*>(file, layout->GameDataFile_mShineNum);
        auto* hints = field<unsigned char*>(file, layout->GameDataFile_mHintList);
        if (w < maxWorlds && shopNums && shineNums && hints) {
            hasShopShine = true;
            shopWorld = w;
            shopShineNum = shopNums[w];
            shineNum = shineNums[w];
            for (int i = 0; i < 1024 && shopShineCount < maxShopShines; ++i) {
                auto* hint = hints + i * 0x238;
                if (field<int>(hint, 0x1cc) == w && field<bool>(hint, 0x1d4)) {
                    shopShines[shopShineCount++] = {
                        i, field<bool>(hint, 0x1d1), field<int>(hint, 0x1e0), field<u64>(hint, 0x1e8)
                    };
                }
            }
        }
    }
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
    // GameDataHolder::startStage is before placement and actor initialization.
    // Restoring only the first-movement RNG cannot undo their random choices.
    // Only the requested load may consume the one-shot seed and camera
    // state. End All cancels an outstanding request.
    const bool same = seedPending.load(std::memory_order_acquire) && initSeed.file == file &&
                      initSeed.scenario == scenario && !strcmp(initSeed.stage.value, stage) &&
                      seedPending.exchange(false, std::memory_order_acquire);
    if (auto* random = TasRandom::state()) {
        if (same) {
            memcpy(random, initSeed.words, sizeof(initSeed.words));
            current.seedApplied = true;
        }
        memcpy(current.seed, random, sizeof(current.seed));
        current.hasSeed = true;
    }
    atStart.transfer(holder, false);
    current.read(holder, file, stage, scenario);
    current.hasBgm = sampleEntryBgm(current.shopBgm, current.anyBgm);
    holder->startStage(stage, scenario);
    // Whether the scenario start camera (and the arrival talk it leads to) plays
    // depends on these runtime bytes. Reloading the save clears them, so a replay
    // put back exactly what the original scene start saw.
    if (auto* played = field<u8*>(holder, layout->GameDataHolder_mScenarioCameraPlayed)) {
        if (same && initSeed.hasCamera)
            memcpy(played, initSeed.cameraPlayed, sizeof(initSeed.cameraPlayed));
        memcpy(current.cameraPlayed, played, sizeof(current.cameraPlayed));
        current.hasCamera = true;
    }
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
        // changeNextStage consults the source level. The packed save, taken
        // after init, already names the destination.
        file->mCurrentStageName.format("%s", sourceStage.value);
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
        // Rebuild the native destination and arrival marker on the restored
        // file. Only the scene-load half of travel is replayed (see H1).
        GameDataFunction::tryChangeNextStageWithDemoWorldWarp(holder, stage.value);
        if (!GameDataFunction::isPlayDemoWorldWarp(holder))
            return false;
    } else {
        ChangeStageInfo info(holder, request ? changeId.value : start.value, stage.value, returning, request ? requestScenario : scenario, sub);
        if (request) {
            info.mPlacementString.format("%s", placement.value);
            info.mWipeType.format("%s", wipe.value);
            info.mHintPriority = priority;
        }
        holder->changeNextStage(&info, race);
        if (!holder->mIsStageChanging)
            return false;
    }
    if (sceneStart) {
        talk.write(file);
        file->mCoinNum = coins;
        if (auto* health = file->getPlayerHitPointData(); health && hasHp) {
            health->mCurrentHealth = hp;
            health->mIsHaveMaxUpItem = maxUp;
            health->mIsForceNormalMode = forced;
        }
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
    shopTalk.write(file);
    if (auto* seqInfo = field<unsigned char*>(holder, layout->GameDataHolder_mSequenceInfo))
        field<int>(seqInfo, 8) = sceneStart ? shopStatus : 0;
    if (sceneStart && (shopStatus == 1 || shopStatus == 2) && hasShopShine) {
        auto* shopNums = field<int*>(file, layout->GameDataFile_mShopShineNum);
        auto* shineNums = field<int*>(file, layout->GameDataFile_mShineNum);
        auto* hints = field<unsigned char*>(file, layout->GameDataFile_mHintList);
        if (shopWorld >= 0 && shopWorld < maxWorlds && shopNums && shineNums && hints) {
            shopNums[shopWorld] = shopShineNum;
            shineNums[shopWorld] = shineNum;
            for (int i = 0; i < shopShineCount; ++i) {
                const auto& b = shopShines[i];
                if (b.index < 0 || b.index >= 1024)
                    continue;
                auto* hint = hints + b.index * 0x238;
                field<bool>(hint, 0x1d1) = b.isGet;
                field<int>(hint, 0x1e0) = b.status;
                field<u64>(hint, 0x1e8) = b.getTime;
            }
        }
    }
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

// Mismatch diagnostics for the first replayed movement (outside the host-tested ranges).
void samplePlayerDetail(al::LiveActor* player, sead::Vector3f& velocityOut, const char*& nerveOut) {
    if (player->mPoseKeeper)
        if (auto* velocity = player->mPoseKeeper->getVelocityPtr())
            velocityOut = *velocity;
    // RTTI names live in the game image, so the pointer outlives the scene.
    if (auto* keeper = player->getNerveKeeper(); keeper && keeper->mCurrentNerve)
        nerveOut = typeid(*keeper->mCurrentNerve).name();
}

void logEntryDifference(const SceneEntry& e) {
    Logger::log("Rewind: entry saved req=%d ret=%d sub=%d change=%s start=%s place=%s prev=%s retId=%s restart=%s cp=%s/%s warpObj=%s "
                "live req=%d ret=%d sub=%d change=%s start=%s place=%s prev=%s retId=%s restart=%s cp=%s/%s warpObj=%s\n",
                e.request, e.returning, static_cast<int>(e.sub), e.changeId.value, e.start.value, e.placement.value,
                e.previous.value, e.returnId.value, e.restart.value, e.checkpoint.value, e.checkpointStage.value, e.warpObj.value,
                current.request, current.returning, static_cast<int>(current.sub), current.changeId.value, current.start.value,
                current.placement.value, current.previous.value, current.returnId.value, current.restart.value,
                current.checkpoint.value, current.checkpointStage.value, current.warpObj.value);
    Logger::log("Rewind: entry detail shop=%d/%d bgm(shop=%d/%d any=%d/%d has=%d/%d) wipe=%s/%s "
                "seed=%08x,%08x,%08x,%08x/%08x,%08x,%08x,%08x applied=%d\n",
                current.shopStatus, e.shopStatus, current.shopBgm, e.shopBgm, current.anyBgm, e.anyBgm,
                current.hasBgm, e.hasBgm, current.wipe.value, e.wipe.value,
                current.seed[0], current.seed[1], current.seed[2], current.seed[3],
                e.seed[0], e.seed[1], e.seed[2], e.seed[3], current.seedApplied);
}

#ifdef LUNAKIT_TAS_DETERMINISM
// init-rng compares the state *at movement entry*, before restorePlayback
// copies it. Trace only the remaining interval, on the movement thread.
struct MovementTrace {
    static constexpr unsigned maxSites = 64, depth = 8;
    struct Path {
        u32 pc[depth]; // main call sites, innermost first: getU32, al wrapper, requesters
        bool operator==(const Path&) const = default;
    };
    struct Site {
        Path path;
        unsigned count;
    } sites[maxSites];
    unsigned used, draws, dropped;
    u8 order[1024];
    bool hooked;
    const char* nerve;
    sead::Vector3f pos, at;

    unsigned find(const Path& path) const {
        for (unsigned i = 0; i < used; ++i)
            if (sites[i].path == path)
                return i;
        return used;
    }

    void record(const Path& path) {
        const unsigned i = find(path);
        if (draws < sizeof(order))
            order[draws] = i;
        ++draws;
        if (i == maxSites) {
            ++dropped;
            return;
        }
        if (i == used)
            sites[used++] = {path, 0};
        ++sites[i].count;
    }

    bool orderDiffers(const MovementTrace& ref, const u32* start) const {
        unsigned prefix = 0;
        while (prefix < draws && prefix < ref.draws && prefix < sizeof(order)) {
            const unsigned a = order[prefix], b = ref.order[prefix];
            if (a >= used || b >= ref.used || sites[a].path != ref.sites[b].path)
                break;
            ++prefix;
        }
        Logger::log("Rewind: rng movement hook=%d/%d draws=%u/%u dropped=%u/%u prefix=%u "
                    "start=%08x,%08x,%08x,%08x nerve=%s/%s\n",
                    hooked, ref.hooked, draws, ref.draws, dropped, ref.dropped, prefix,
                    start[0], start[1], start[2], start[3], nerve ? nerve : "-", ref.nerve ? ref.nerve : "-");
        if (prefix == draws && prefix == ref.draws)
            return false;
        Logger::log("Rewind: rng camera pos=%.9g,%.9g,%.9g/%.9g,%.9g,%.9g at=%.9g,%.9g,%.9g/%.9g,%.9g,%.9g\n",
                    pos.x, pos.y, pos.z, ref.pos.x, ref.pos.y, ref.pos.z,
                    at.x, at.y, at.z, ref.at.x, ref.at.y, ref.at.z);
        // Include the first difference even if two consumers just traded places.
        auto report = [&](const Path& path) {
            const unsigned a = find(path), b = ref.find(path);
            const unsigned n = a < used ? sites[a].count : 0, m = b < ref.used ? ref.sites[b].count : 0;
            const bool here = prefix < sizeof(order) && prefix < draws && order[prefix] == a && a < used;
            const bool there = prefix < sizeof(order) && prefix < ref.draws && ref.order[prefix] == b && b < ref.used;
            if (n != m || here || there) {
                const auto& p = path.pc;
                Logger::log("Rewind: rng count=%u/%u first-diff=%d/%d bl=%x,%x,%x,%x,%x,%x,%x,%x\n",
                            n, m, here, there, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
            }
        };
        for (unsigned i = 0; i < used; ++i)
            report(sites[i].path);
        for (unsigned i = 0; i < ref.used; ++i)
            if (find(ref.sites[i].path) == used)
                report(ref.sites[i].path);
        // A truncated or unavailable trace cannot establish a different order.
        return hooked && ref.hooked && !dropped && !ref.dropped && prefix < sizeof(order);
    }
};

MovementTrace movementTrace;
std::atomic<void*> movementThread{nullptr};
uintptr_t randomOffset;

HkTrampoline traceDraw = [](TrampolineStatic(), void* self) -> u32 {
    const auto value = orig(self);
    if (movementThread.load(std::memory_order_acquire) == hk::svc::getTLSPtr() && self == TasRandom::state()) {
        MovementTrace::Path path{};
        unsigned depth = 0;
        const auto size = hk::ro::getMainModule()->text().size();
        hk::util::visitReturnAddresses([&](uintptr_t lr, int) {
            const auto pc = lr - 4 - TasRandom::base;
            if (pc < size && depth < MovementTrace::depth)
                path.pc[depth++] = pc;
        }, MovementTrace::depth + 2);
        movementTrace.record(path);
    }
    return value;
};

void endMovementTrace() {
    movementThread.store(nullptr, std::memory_order_release);
    if (traceDraw.isInstalled() && traceDraw.uninstall().failed())
        movementTrace.hooked = false;
}

void beginMovementTrace() {
    movementTrace = {};
    if (auto* scene = tryGetStageScene()) {
        auto* keeper = scene->getNerveKeeper();
        if (const auto* nerve = keeper ? keeper->getCurrentNerve() : nullptr)
            movementTrace.nerve = typeid(*nerve).name();
        const auto& camera = al::getLookAtCamera(scene, 0);
        movementTrace.pos = camera.mPos;
        movementTrace.at = camera.mAt;
    }
    // Identical leaf on both builds. Never displace another mod's hook.
    constexpr u32 getU32[] = {0x29402408, 0x4a082d08, 0xb9000009, 0x29412809, 0x4a482108, 0x4a0a0108,
                              0x4a4a4d08, 0x2900a809, 0xb9000c08, 0x2a0803e0, 0xd65f03c0};
    const auto* module = hk::ro::getMainModule();
    const auto pc = TasRandom::base + randomOffset;
    const auto code = hk::ro::getSelfModule()->text();
    // Level-1 trampolines need a direct branch in both directions.
    if (randomOffset + sizeof(getU32) > module->text().size() ||
        code.end() > pc + 0x8000000 || pc + 4 >= code.start() + 0x8000000 ||
        memcmp(reinterpret_cast<const void*>(pc), getU32, sizeof(getU32)) ||
        traceDraw.installAtOffset(module, randomOffset).failed())
        return;
    movementTrace.hooked = true;
    movementThread.store(hk::svc::getTLSPtr(), std::memory_order_release);
}
#endif

struct PadState {
    sead::BitFlag32 hold, trigger, release, repeat;
    decltype(al::NpadController::mPadHoldCounts) counts;
    decltype(al::NpadController::mPadRepeatDelays) delays;
    decltype(al::NpadController::mPadRepeatPulses) pulses;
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
        memcpy(delays, pad->mPadRepeatDelays, sizeof(delays));
        memcpy(pulses, pad->mPadRepeatPulses, sizeof(pulses));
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
        memcpy(pad->mPadRepeatDelays, delays, sizeof(delays));
        memcpy(pad->mPadRepeatPulses, pulses, sizeof(pulses));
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

// PlayerRippleGenerator (100: 461400, 130: 404210) allocates two hand
// positions and a Spine1 quaternion without initializing their contents.
// updateAndGenerate reads them before writing them. A spine delta > 20
// degrees alone consumes three global draws, before the birds pick actions.
// Resolve these scene-owned buffers afresh on each side of the reload.
struct RippleBuffers {
    void* hands;
    void* spine;
};

RippleBuffers getRippleBuffers() {
    auto* actor = tryGetPlayerActor();
    if (!actor || strcmp(typeid(*actor).name(), typeid(PlayerActorHakoniwa).name()))
        return {};
    auto* generator = static_cast<PlayerActorHakoniwa*>(actor)->mRippleGenerator;
    if (!generator || field<const al::LiveActor*>(generator, 0) != actor)
        return {};
    return {field<void*>(generator, 0x40), field<void*>(generator, 0x48)};
}

const char* saveError(const u8* data) {
    // ByamlIter verifies the header. The game's reader resets empty files
    // (IsPlayDemoOpening), so such a file cannot be a restore point.
    al::ByamlIter root(data);
    bool opening = true;
    if (!root.mRootNode)
        return "byaml-root";
    if (!root.tryGetBoolByKey(&opening, "IsPlayDemoOpening"))
        return "byaml-opening-key";
    return opening ? "opening-save" : nullptr;
}
} // namespace

struct STAS::Snapshot {
    SceneEntry entry;
    Temporary temporary;
    FallRescue::SavedPoses rescue;
    LeafWind::Counts leafWind;
    struct {
        // Preserve the original bit patterns, even for non-finite floats.
        u8 hands[0x18], spine[0x10];
        bool present;
    } ripple;
#ifdef LUNAKIT_TAS_DETERMINISM
    MovementTrace trace;
    u32 endInitRandom[4];
    bool hasEndInitRandom;
#endif
    struct Observation {
        s64 frame;
        u64 cursor;
        u32 random[4];
        sead::Vector3f position, velocity, camPos, camAt;
        const char* nerve;
        bool player, hasCam;
    } after;
    bool recorded, initMatched, seedMatched;
    int arrivalWorld;
    TalkState talk;
    GameDataFile* file;
    int slot;
    bool sceneStart, saveRequested;
    // Hack targets and thrown Cappy depend on scene-owned actors and nerves.
    // Never carry those references through a reload.
    sead::Vector3f position, velocity;
    sead::Quatf rotation;
    int health;
    u32 saveFrame, random[4];
    u64 cursor, previous[2];
    s64 frame, next;
    const char* mario;
    const char* cap;
    bool absolute, separate, warned;
    u32 speed, until;
    bool done;
    PadState pads[2];

    const char* entryError() const;
    bool restoreRipple() const;
    void checkInit(const STAS& tas, const void* random, bool direct);

    const char* unsafeArrival(GameDataHolder* holder) const {
        // The hole flag is a separate test immediately after H1.
        if (entry.hole)
            return "warp-hole";
        if (!entry.warp)
            return nullptr;
        if (!sceneStart)
            return "mid-scene-flight";
        if (arrivalWorld < 2 || arrivalWorld >= maxWorlds || entry.nextWorld != arrivalWorld ||
            !holder || !holder->getGameDataFile() ||
            field<int>(holder->getGameDataFile(), layout->GameDataFile_mCurrentWorldId) != arrivalWorld)
            return "world-not-resident";
        // These flights redirect or have extra state in HakoniwaStateDemoWorldWarp.
        const int status = static_cast<int>(entry.home);
        if (status == 3 || status == 4 || status == 6)
            return "interrupted-flight";
        return nullptr;
    }

    const char* restoreError(GameDataHolder* holder, const u8* data) const {
        if (!holder)
            return "no-holder";
        if (holder->getGameDataFile() != file)
            return "file-changed";
        if (holder->getPlayingFileId() != slot)
            return "slot-changed";
        if (holder->mNextFile)
            return "next-file";
        if (holder->mIsStageChanging)
            return "stage-changing";
        if (!holder->getSaveDataAccessSequence())
            return "no-save-sequence";
        if (!SaveDataAccessFunction::isDoneSave(holder))
            return "save-busy";
        return saveError(data);
    }
};

const char* STAS::Snapshot::entryError() const {
    if (strcmp(entry.stage.value, current.stage.value))
        return "stage";
    if (entry.scenario != current.scenario)
        return "scenario";
    if (entry.warp != current.warp)
        return "arrival";
    if (entry.request && !entry.warp && strcmp(entry.placement.value, current.placement.value))
        return "placement";
    if (strcmp(entry.start.value, current.start.value))
        return "start";
    if (strcmp(entry.checkpoint.value, current.checkpoint.value))
        return "checkpoint";
    if (strcmp(entry.restart.value, current.restart.value))
        return "restart";
    if ((sceneStart ? entry.shopStatus : 0) != current.shopStatus)
        return "shop-status";
    return nullptr;
}

bool STAS::Snapshot::restoreRipple() const {
    if (!ripple.present)
        return true;
    const auto buffers = getRippleBuffers();
    if (!buffers.hands || !buffers.spine)
        return false;
#ifdef LUNAKIT_TAS_DETERMINISM
    Logger::log("Rewind: ripple frame=%u spine-diff=%d hands-diff=%d\n", static_cast<u32>(frame + 1),
                memcmp(buffers.spine, ripple.spine, sizeof(ripple.spine)) != 0,
                memcmp(buffers.hands, ripple.hands, sizeof(ripple.hands)) != 0);
#endif
    memcpy(buffers.hands, ripple.hands, sizeof(ripple.hands));
    memcpy(buffers.spine, ripple.spine, sizeof(ripple.spine));
    return true;
}

void STAS::Snapshot::checkInit([[maybe_unused]] const STAS& tas, const void* live, bool direct) {
    // Compare before restoring the movement seed. A later difference does
    // not imply startStage missed the request.
    seedMatched = !entry.hasSeed || (current.hasSeed && (!direct || current.seedApplied) &&
                                    !memcmp(current.seed, entry.seed, sizeof(entry.seed)));
    initMatched = !memcmp(live, random, sizeof(random));
#ifdef LUNAKIT_TAS_DETERMINISM
    const int endMatch = hasEndInitRandom && tas.mHasEndInitRandom
        ? int(!memcmp(tas.mEndInitRandom, endInitRandom, sizeof(endInitRandom))) : -1;
    const auto* words = static_cast<const u32*>(live);
    Logger::log("Rewind: init frame=%u direct=%d applied=%d seed-match=%d end-init-match=%d "
                "entry=%08x,%08x,%08x,%08x/%08x,%08x,%08x,%08x\n",
                static_cast<u32>(frame + 1), direct, current.seedApplied, seedMatched, endMatch,
                words[0], words[1], words[2], words[3], random[0], random[1], random[2], random[3]);
    if (!seedMatched || !initMatched || endMatch == 0) {
        const auto* end = tas.mEndInitRandom;
        Logger::log("Rewind: startStage=%08x,%08x,%08x,%08x/%08x,%08x,%08x,%08x "
                    "endInit=%08x,%08x,%08x,%08x/%08x,%08x,%08x,%08x\n",
                    current.seed[0], current.seed[1], current.seed[2], current.seed[3],
                    entry.seed[0], entry.seed[1], entry.seed[2], entry.seed[3],
                    end[0], end[1], end[2], end[3],
                    endInitRandom[0], endInitRandom[1], endInitRandom[2], endInitRandom[3]);
    }
#endif
}

void STAS::clearCheckpoints() {
#ifdef LUNAKIT_TAS_DETERMINISM
    endMovementTrace();
#endif
    seedPending.store(false, std::memory_order_release);
    mFirstMovement = nullptr;
    mRecordedThrough = mExpectedFrame = mDivergedAt = -1;
    mCheckpoints.clear(&history);
}

void STAS::expectNextCheckpoint(u32 frame) {
    const auto* next = mCheckpoints.after(frame);
    mExpectedFrame = next ? static_cast<s64>(next->frame) : -1;
}

void STAS::markDivergence(s64 frame, const char* reason) {
    if (mDivergedAt >= 0)
        return;
    mDivergedAt = frame;
    Logger::log("Rewind: path diverged frame=%lld reason=%s expected=%lld\n",
                static_cast<long long>(frame), reason, static_cast<long long>(mExpectedFrame));
}

// A normal scene change during replay may cross a recorded checkpoint.
// Keep the original save, inputs and observations. Restore only the scratch
// history that the game left uninitialized, then verify this movement too.
bool STAS::replayBoundary(Timeline::Entry* point, GameDataHolder* holder, const void* random) {
    auto& s = point->state;
    const char* error = s.entryError();
    if (!error && (!s.sceneStart || !s.recorded || s.file != holder->getGameDataFile() ||
                   s.slot != holder->getPlayingFileId() || s.entry.miss != current.miss ||
                   strcmp(s.entry.sourceStage.value, current.sourceStage.value)))
        error = "scene-entry";
    if (!error && (s.cursor != mScript->cursor() || s.next != mNextFrame))
        error = "script-cursor";
    if (!error && !s.restoreRipple())
        error = "ripple-buffers";
    if (error) {
        markDivergence(point->frame, error);
        return false;
    }
    LeafWind::counts = s.leafWind;
    s.checkInit(*this, random, false);
    expectNextCheckpoint(point->frame);
    mFirstMovement = &s;
#ifdef LUNAKIT_TAS_DETERMINISM
    beginMovementTrace();
#endif
    return true;
}

bool STAS::captureCheckpoint(bool first) {
    LK_SCOPE(STAS_captureCheckpoint);
    const u32 frame = static_cast<u32>(mCurFrame + 1);
    if (mDivergedAt >= 0)
        return false;
    if (mExpectedFrame >= 0 && mCurFrame >= mExpectedFrame) {
        markDivergence(mExpectedFrame, "missed-scene");
        return false;
    }
    auto fail = [frame](const char* reason) {
        Logger::log("TAS checkpoint failed frame=%u reason=%s\n", frame, reason);
        return false;
    };
    if (!installed)
        return fail("hooks");
    if (!mScript)
        return fail("no-script");
    auto* holder = tryGetGameDataHolder();
    if (!holder)
        return fail("no-holder");
    auto* file = holder->getGameDataFile();
    if (!file)
        return fail("no-file");
    auto* random = TasRandom::state();
    if (!random)
        return fail("no-rng");
    if (first && (mExpectedFrame >= 0 || frame <= mRecordedThrough)) {
        if (frame && frame <= mCheckpoints.evictedThrough())
            return false; // History gap. Wait for the first retained boundary.
        auto* point = mCheckpoints.atOrBefore(frame);
        if (frame != mExpectedFrame || !point || point->frame != frame) {
            markDivergence(frame, "unexpected-scene");
            return false;
        }
        return replayBoundary(point, holder, random);
    }
    const int slot = holder->getPlayingFileId();
    if (slot < 0 || slot >= 5)
        return fail("invalid-slot");
    if (!*current.stage.value)
        return fail("no-startStage");
    const char* stage = GameDataFunction::getCurrentStageName(holder);
    if (!stage || !*stage)
        return fail("no-stage");
    if (strcmp(current.stage.value, stage)) {
        Logger::log("TAS checkpoint failed frame=%u reason=stage-mismatch entry=%s live=%s\n", frame, current.stage.value, stage);
        return false;
    }
    if (!frame && mCheckpoints.atOrBefore(0))
        return fail("duplicate-zero");
    const bool separate = mScript->is2P();
    al::NpadController* pads[] = {TasController::get(0), separate ? TasController::get(1) : nullptr};
    if (!pads[0])
        return fail("no-pad1");
    if (separate && !pads[1])
        return fail("no-pad2");
    if (pads[0] == pads[1])
        return fail("shared-pad");

    // Movement has verified the live StageScene. Never retain its heap
    // across frames. Only the packed bytes go into LunaKit's history.
    sead::Heap* parents[] = {al::getSceneHeap(), DevGuiManager::instance()->getHeap(), mScratchParent};
    size_t available = 0;
    struct Scratch {
        sead::Heap* heap;
        ~Scratch() {
            if (heap)
                heap->destroy();
        }
    } scratch{nullptr};
    for (auto* parent : parents) {
        if (!parent)
            continue;
        scratch.heap = sead::FrameHeap::tryCreate(writerSize, "TasByaml", parent);
        if (scratch.heap)
            break;
        const auto room = parent->getMaxAllocatableSize(8);
        if (room > available)
            available = room;
    }
    if (!scratch.heap) {
        if (!parents[0] && !parents[1] && !mScratchParent)
            return fail("no-scratch-heap");
        if (available >= writerSize)
            return fail("scratch-create");
        Logger::log("TAS checkpoint failed frame=%u reason=scratch-space need=%u max=%zu\n", frame, writerSize, available);
        return false;
    }
    // Reverse destruction order releases the stream and writer, restores
    // the current heap, then destroys scratch on every return path.
    sead::ScopedCurrentHeapSetter scope(scratch.heap);
    al::ByamlWriter writer(scratch.heap, false);
    if (!file->tryWriteByByaml(&writer))
        return fail("byaml-write");
    const auto len = writer.calcPackSize();
    if (len < 16 || len > Timeline::maxPayload) {
        Logger::log("TAS checkpoint failed frame=%u reason=pack-size bytes=%u\n", frame, len);
        return false;
    }

    auto* point = mCheckpoints.allocate(&history, frame, len);
    if (!point) {
        Logger::log("TAS checkpoint failed frame=%u reason=history-alloc bytes=%zu capacity=%u\n",
                    frame, sizeof(Timeline::Entry) + len, history.capacity);
        return false;
    }
    u32 written;
    {
        sead::RamWriteStream stream(point->data(), len, sead::Stream::Modes::Binary);
        writer.write(&stream);
        written = stream.mSrc.mCurrentPos;
    }
    if (written != len) {
        mCheckpoints.discardNewest(&history);
        Logger::log("TAS checkpoint failed frame=%u reason=stream-size written=%u expected=%u\n", frame, written, len);
        return false;
    }
    if (const char* reason = saveError(point->data())) {
        mCheckpoints.discardNewest(&history);
        return fail(reason);
    }
    auto& s = point->state;
    s.entry = current;
    s.arrivalWorld = field<int>(file, layout->GameDataFile_mCurrentWorldId);
    if (first)
        s.temporary = atStart;
    s.talk.read(file);
    s.file = file;
    s.slot = slot;
    s.sceneStart = first;
    s.leafWind = LeafWind::counts;
    if (!first) {
        auto* player = tryGetPlayerActorHakoniwa();
        auto* hp = file->getPlayerHitPointData();
        if (!player || !hp) {
            mCheckpoints.discardNewest(&history);
            return fail("no-player-state");
        }
        // Mid-scene playback skips the entrance event and starts with live dialogue flags.
        s.entry.shopTalk.read(file);
        s.rescue = FallRescue::savePoses(player);
        s.position = al::getTrans(player);
        s.rotation = al::getQuat(player);
        s.velocity = al::getVelocity(player);
        s.health = hp->mCurrentHealth;
    }
    s.saveRequested = holder->mIsRequireSave;
    s.saveFrame = holder->mRequireSaveFrame;
    s.frame = mCurFrame;
    s.next = mNextFrame;
    s.cursor = mScript->cursor();
    // Section names point into this same retained script.
    s.mario = mCurMarTASer;
    s.cap = mCurCapTASer;
    s.absolute = mIsUseAbsJoystick;
    s.separate = separate;
    s.warned = mWarnedMotion;
    s.speed = seeking() ? mSavedSpeed : mSpeed;
    s.until = seeking() ? mSavedUntil : mSpeedupFrame;
    s.done = seeking() ? mSavedDone : mIsSpeedupDone;
    for (int i = 0; i < (s.separate ? 2 : 1); ++i) {
        auto* pad = pads[i];
        s.previous[i] = mPrevButtons[i];
        s.pads[i].synthetic = mMotionControllers[i] == pad;
        memcpy(s.pads[i].active, mActiveMotion[i], sizeof(mActiveMotion[i]));
        s.pads[i].read(pad);
    }
    memcpy(s.random, random, sizeof(s.random));
    if (first) {
        const auto buffers = getRippleBuffers();
        if (buffers.hands && buffers.spine) {
            memcpy(s.ripple.hands, buffers.hands, sizeof(s.ripple.hands));
            memcpy(s.ripple.spine, buffers.spine, sizeof(s.ripple.spine));
            s.ripple.present = true;
        }
        mFirstMovement = &s;
#ifdef LUNAKIT_TAS_DETERMINISM
        s.hasEndInitRandom = mHasEndInitRandom;
        memcpy(s.endInitRandom, mEndInitRandom, sizeof(s.endInitRandom));
        beginMovementTrace();
#endif
    }
    return true;
}

bool STAS::selectCheckpoint() {
    auto* holder = tryGetGameDataHolder();
    auto* point = mCheckpoints.atOrBefore(mTarget);
    while (point) {
        const char* unsafe = point->state.unsafeArrival(holder);
        if (!unsafe)
            break;
        Logger::log("Rewind: skip checkpoint=%u target=%u reason=%s fallback=%lld\n",
                    point->frame, mTarget, unsafe, point->next ? static_cast<long long>(point->next->frame) : -1LL);
        point = point->next;
    }
    const char* reason = point ? point->state.restoreError(holder, point->data()) : "no-checkpoint";
    if (reason) {
        Logger::log("Rewind: select failed target=%u reason=%s\n", mTarget, reason);
        return false;
    }
    mResume = point;
    return true;
}

bool STAS::restoreGame(GameDataHolder* holder) {
    auto& s = mResume->state;
    if (const char* reason = s.unsafeArrival(holder)) {
        Logger::log("Rewind: restore failed reason=%s\n", reason);
        return false;
    }
    if (const char* reason = s.restoreError(holder, mResume->data())) {
        Logger::log("Rewind: restore failed reason=%s\n", reason);
        return false;
    }
    Logger::log("Rewind: checkpoint=%u target=%u stage=%s scenario=%d%s\n", mResume->frame, mTarget,
                s.entry.stage.value, s.entry.scenario, s.sceneStart ? "" : " mid-scene start, best effort");
    // Initialize the playing file only. Holder::initializeData wipes all five.
    s.file->initializeData();
    if (!s.file->tryReadByamlData(mResume->data())) {
        Logger::log("Rewind: restore failed reason=byaml-read\n");
        return false;
    }
    holder->setPlayingFileId(s.slot);
    mRestored = s.entry.enter(holder, s.sceneStart);
    if (!mRestored) {
        Logger::log("Rewind: restore failed reason=%s\n", s.entry.warp ? "flight-request" : "stage-request");
        return false;
    }
    if (s.sceneStart) {
        // Both setPlayingFileId and the travel request reset temporary data.
        s.temporary.transfer(holder, true);
        if (s.entry.hasSeed) {
            initSeed.file = s.file;
            initSeed.stage = s.entry.stage;
            initSeed.scenario = s.entry.scenario;
            memcpy(initSeed.words, s.entry.seed, sizeof(initSeed.words));
            initSeed.hasCamera = s.entry.hasCamera;
            memcpy(initSeed.cameraPlayed, s.entry.cameraPlayed, sizeof(initSeed.cameraPlayed));
            seedPending.store(true, std::memory_order_release);
        }
    }
    holder->mIsRequireSave = s.saveRequested;
    holder->mRequireSaveFrame = s.saveFrame;
    return true;
}

bool STAS::waitingForPlacement() {
    const auto& s = mResume->state;
    if (s.sceneStart || mPlacementFrames >= PlayerHelper::ReloadPlacementFrame)
        return false;
    auto* player = tryGetPlayerActorHakoniwa();
    auto* holder = tryGetGameDataHolder();
    if (!player || !holder || holder->getGameDataFile() != s.file || !s.file->getPlayerHitPointData() ||
        strcmp(s.entry.stage.value, current.stage.value) || s.entry.scenario != current.scenario) {
        Logger::log("Rewind: resume failed reason=player-placement\n");
        endScript();
        return true;
    }
    if (++mPlacementFrames == PlayerHelper::ReloadPlacementFrame) {
        PlayerHelper::placeAfterReload(player, s.position, s.rotation, s.velocity);
        s.file->getPlayerHitPointData()->mCurrentHealth = s.health;
        Logger::log("Rewind: mid-scene start restored player pose (enemies and RNG may differ)\n");
    }
    mStartTasks.fetch_or(NewStage, std::memory_order_release);
    return true;
}

bool STAS::restorePlayback() {
    auto& s = mResume->state;
    auto* random = TasRandom::state();
    auto* holder = tryGetGameDataHolder();
    auto fail = [](const char* reason) {
        Logger::log("Rewind: resume failed reason=%s\n", reason);
        return false;
    };
    if (!random)
        return fail("no-rng");
    if (!holder)
        return fail("no-holder");
    if (holder->getGameDataFile() != s.file)
        return fail("file-changed");
    if (const char* reason = s.entryError())
        return fail(reason);
    Addons pairs[2][2];
    al::NpadController* pads[2] = {};
    for (int i = 0; i < (s.separate ? 2 : 1); ++i) {
        pads[i] = TasController::get(i);
        if (!pads[i])
            return fail(i ? "no-pad2" : "no-pad1");
        if (i && pads[0] == pads[1])
            return fail("shared-pad");
        for (int j = 0; j < 2; ++j)
            if (s.pads[i].motion[j].present && !pairs[i][j].find(pads[i], j))
                return fail(i ? "motion-pad2" : "motion-pad1");
    }
    if (s.sceneStart && !s.restoreRipple())
        return fail("ripple-buffers");
    LeafWind::counts = s.leafWind;
    // This load has reached movement. An unclaimed request must never
    // apply to a later natural visit to the same stage.
    seedPending.store(false, std::memory_order_release);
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
    if (!s.sceneStart)
        FallRescue::restorePoses(tryGetPlayerActorHakoniwa(), s.rescue);
    // Record the old high-water mark once per restore, not once per tick.
    // A bad replay must not extend the trusted part of the route.
    if (!hasRewindDivergence() && mCurFrame > mRecordedThrough)
        mRecordedThrough = mCurFrame;
    mDivergedAt = -1;
    expectNextCheckpoint(mResume->frame);
    mCurFrame = s.frame;
    mNextFrame = s.next;
    mScript->restoreCursor(s.cursor);
    mCurMarTASer = s.mario;
    mCurCapTASer = s.cap;
    mIsUseAbsJoystick = s.absolute;
    mIsSeparatePlay = s.separate;
    mWarnedMotion = s.warned;
    mSpeed = mSavedSpeed = s.speed;
    mSavedUntil = s.until;
    mSavedDone = s.done;
    if (s.sceneStart) {
        Logger::log("Rewind: resume frame=%u shop=%d/%d bgm(shop=%d/%d any=%d/%d) start=%s/%s reloadWait=%u\n",
                    mResume->frame, current.shopStatus, s.entry.shopStatus,
                    current.shopBgm, s.entry.shopBgm, current.anyBgm, s.entry.anyBgm,
                    current.start.value, s.entry.start.value, mReloadWaitFrames);
        s.checkInit(*this, random, true);
        mFirstMovement = &s;
    }
    memcpy(random, s.random, sizeof(s.random));
#ifdef LUNAKIT_TAS_DETERMINISM
    if (s.sceneStart)
        beginMovementTrace();
#endif
    return true;
}

// One sample after the original movement, one after each replay. Store no
// actor pointers. Compare raw floats so even a subpixel difference is visible.
void STAS::finishFirstMovement() {
#ifdef LUNAKIT_TAS_DETERMINISM
    endMovementTrace();
#endif
    auto& s = *mFirstMovement;
    mFirstMovement = nullptr;
    auto* random = TasRandom::state();
    if (!random || !mScript) {
        if (s.recorded)
            markDivergence(s.frame + 1, "missing-observation");
        return;
    }
    Snapshot::Observation now{};
    now.frame = mCurFrame;
    now.cursor = mScript->cursor();
    memcpy(now.random, random, sizeof(now.random));
    if (auto* player = tryGetPlayerActor()) {
        now.player = true;
        now.position = al::getTrans(player);
        samplePlayerDetail(player, now.velocity, now.nerve);
    }
    if (auto* scene = tryGetStageScene()) {
        const auto& camera = al::getLookAtCamera(scene, 0);
        now.camPos = camera.mPos;
        now.camAt = camera.mAt;
        now.hasCam = true;
    }
    if (!s.recorded) {
#ifdef LUNAKIT_TAS_DETERMINISM
        s.trace = movementTrace;
#endif
        s.after = now;
        s.recorded = true;
        return;
    }
    const auto& ref = s.after;
    const bool same = now.frame == ref.frame && now.cursor == ref.cursor && now.player == ref.player &&
                      !memcmp(now.random, ref.random, sizeof(now.random)) &&
                      !memcmp(&now.position, &ref.position, sizeof(now.position)) &&
                      !memcmp(&now.velocity, &ref.velocity, sizeof(now.velocity)) && now.nerve == ref.nerve;
    if (!s.seedMatched || !s.initMatched || !same)
        markDivergence(s.frame + 1, !s.seedMatched ? "start-seed" : !s.initMatched ? "init-rng" : "first-movement");
    const bool matched = same && s.initMatched && s.seedMatched;
    // Only a mismatch is worth a line: it marks where the replay can drift.
    if (!matched) {
        Logger::log("Rewind: first movement match=%d init-rng=%d frame=%lld/%lld cursor=%llu/%llu "
                    "rng=%08x,%08x,%08x,%08x/%08x,%08x,%08x,%08x player=%d/%d pos=%.9g,%.9g,%.9g/%.9g,%.9g,%.9g\n",
                    same, s.initMatched, static_cast<long long>(now.frame), static_cast<long long>(ref.frame),
                    static_cast<unsigned long long>(now.cursor), static_cast<unsigned long long>(ref.cursor),
                    now.random[0], now.random[1], now.random[2], now.random[3],
                    ref.random[0], ref.random[1], ref.random[2], ref.random[3], now.player, ref.player,
                    now.position.x, now.position.y, now.position.z, ref.position.x, ref.position.y, ref.position.z);
        Logger::log("Rewind: first movement camera has=%d/%d pos=%.9g,%.9g,%.9g/%.9g,%.9g,%.9g "
                    "at=%.9g,%.9g,%.9g/%.9g,%.9g,%.9g reloadWait=%u\n",
                    now.hasCam, ref.hasCam,
                    now.camPos.x, now.camPos.y, now.camPos.z, ref.camPos.x, ref.camPos.y, ref.camPos.z,
                    now.camAt.x, now.camAt.y, now.camAt.z, ref.camAt.x, ref.camAt.y, ref.camAt.z,
                    mReloadWaitFrames);
    }
    if (!same)
        Logger::log("Rewind: first movement player vel=%.9g,%.9g,%.9g/%.9g,%.9g,%.9g nerve=%s/%s\n",
                    now.velocity.x, now.velocity.y, now.velocity.z, ref.velocity.x, ref.velocity.y, ref.velocity.z,
                    now.nerve ? now.nerve : "-", ref.nerve ? ref.nerve : "-");
    if (!matched)
        logEntryDifference(s.entry);
#ifdef LUNAKIT_TAS_DETERMINISM
    // An equal final RNG can hide two consumers trading places.
    if (movementTrace.orderDiffers(s.trace, s.random))
        markDivergence(s.frame + 1, "rng-order");
#endif
}

bool STAS::installCheckpointHooks(bool v130) {
    TasRandom::init(v130);
#ifdef LUNAKIT_TAS_DETERMINISM
    randomOffset = v130 ? 0x96a200 : 0x7620fc;
#endif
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
        if (tas && tas->mReloading && tas->mResume && !tas->mRestored) {
            if (!tas->restoreGame(holder)) {
                tas->endScript();
            } else if (tas->mResume->state.entry.warp) {
                // H1 (510474 / 4b62c8): keep file->warp == 1 for StageScene,
                // but take LoadStage now. The checkpoint is *after* the flight.
                // Replaying DemoChangeWorldScene with STAS waiting for StageScene
                // leaves its dialogue without the original input stream.
                return false;
            }
        }
        return GameDataFunction::isPlayDemoWorldWarp(holder);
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

bool STAS::canRestartScene(bool allowSeek) {
    if (!isRunning() || (rewinding() && !(allowSeek && seeking())) || mCurFrame < 0)
        return false;
    const auto limit = mExpectedFrame >= 0 && mCurFrame >= mExpectedFrame ? mExpectedFrame - 1 : mCurFrame;
    if (limit < 0)
        return false;
    auto* point = mCheckpoints.atOrBefore(static_cast<u32>(limit));
    if (!allowSeek)
        return point != nullptr;
    // Fall Rescue runs on the game thread. Before suppressing death, check
    // the same fallback and save readiness as selectCheckpoint(), without
    // changing the active seek or its resume point.
    auto* holder = tryGetGameDataHolder();
    while (point && point->state.unsafeArrival(holder))
        point = point->next;
    return point && !point->state.restoreError(holder, point->data());
}

void STAS::restartScene(bool allowSeek) {
    if (!canRestartScene(allowSeek))
        return Logger::log("Restart scene: no checkpoint for the current scene\n");
    // A fall during seek must replay the same restart as the original fall.
    // Release the seek before rewindTo, which rejects overlapping requests.
    if (seeking())
        cancelRewind();
    // Don't jump into a later original scene that this replay never entered.
    const auto limit = mExpectedFrame >= 0 && mCurFrame >= mExpectedFrame ? mExpectedFrame - 1 : mCurFrame;
    const u32 frame = mCheckpoints.atOrBefore(static_cast<u32>(limit))->frame;
    mPauseAtTarget = false;
    mKeepSpeedAtTarget = mRestartKeepsSpeed;
    rewindTo(frame);
    if (!rewinding()) {
        mPauseAtTarget = true;
        mKeepSpeedAtTarget = false;
    }
}

bool STAS::shouldResetSoundForRewind() const {
    if (!mResume || !mResume->state.sceneStart)
        return true;
    const auto& e = mResume->state.entry;
    return e.hasBgm && !e.shopBgm;
}
