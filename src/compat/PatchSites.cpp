#include "compat/PatchSites.h"
#include "compat/Layout.h"
#include "hk/ro/RoUtil.h"

namespace compat {

// L2 order preserves shared entries (C1/C2 and both drawMain hooks).
const PatchSite patchSites[127] = {
    {Kind::Reference, 0x444028, 0xa9ba6ffc, 0x3e67d0, 0xa9ba6ffc, 0}, // L2:2 $initMarioModelCommon
    {Kind::Fixed, 0x84763c, 0x52800a00, 0x5be380, 0x52800a00, 0xd2807300}, // L2:3 $kCollisionServerSize
    {Kind::Branch, 0x84769c, 0x940029d2, 0x5be390, 0x940024f8, 0x94000000}, // L2:4 CustomKCollisionServer_ctor
    {Kind::Branch, 0x851e14, 0xf81d0ff5, 0x5c7790, 0xf81d0ff5, 0x14000000}, // L2:5 hookKCollisionServerInit
    {Kind::Branch, 0x891bbc, 0xf81e0ff3, 0x60e620, 0xf9000001, 0x14000000}, // L2:6 hookCtor
    {Kind::Branch, 0x891bbc, 0xf81e0ff3, 0x60e620, 0xf9000001, 0x14000000}, // L2:7 hookCtor
    {Kind::Branch, 0x891bfc, 0xb9800808, 0x60e650, 0xb9800808, 0x14000000}, // L2:8 hookAddUpdater
    {Kind::Branch, 0x891c18, 0xb9803008, 0x60e670, 0xb9803008, 0x14000000}, // L2:9 hookAddDrawer
    {Kind::Fixed, 0x891e6c, 0x910042d8, 0x60e854, 0x910042d8, 0xf9400ad8}, // L2:10 $actorExecuteInfoUpdaters1
    {Kind::Fixed, 0x891ef8, 0x910042d8, 0x60e8e4, 0x910042d8, 0xf9400ad8}, // L2:11 $actorExecuteInfoUpdaters2
    {Kind::Fixed, 0x891f84, 0x9100e2d8, 0x60e974, 0x9100e2d8, 0xf9401ed8}, // L2:12 $actorExecuteInfoDrawers1
    {Kind::Fixed, 0x89201c, 0x9100e2d8, 0x60ea14, 0x9100e2d8, 0xf9401ed8}, // L2:13 $actorExecuteInfoDrawers2
    {Kind::Pair, 0x893ae0, 0x8b150d08, 0x61098c, 0x8b150d08, 0xf9401d08, 0xf9401d00, 0xf8757900}, // L2:14 $actorExecuteInfoDrawers3
    {Kind::Branch, 0x5516a8, 0xf9404808, 0x4f5960, 0xf9404808, 0x14000000}, // L2:15 RsDemoHook
    {Kind::Branch, 0x551774, 0xd10103ff, 0x4f5a50, 0xd10103ff, 0x14000000}, // L2:16 FirstDemoScenarioHook
    {Kind::Branch, 0x551708, 0xd100c3ff, 0x4f59e0, 0xd100c3ff, 0x14000000}, // L2:17 FirstDemoWorldHook
    {Kind::Branch, 0x537fb4, 0x39408008, 0x4e4060, 0x39408008, 0x14000000}, // L2:18 FirstDemoMoonRockHook
    {Kind::Branch, 0xd4840, 0xd10103ff, 0xc69b0, 0xd10103ff, 0x14000000}, // L2:19 ShowDemoHackHook
    {Kind::Text, 0x1832301, 0, 0xe6dedd, 0, 0}, // L2:20 $MoonRefreshText
    {Kind::Branch, 0x4cc348, 0xd101c3ff, 0x472af0, 0xd101c3ff, 0x14000000}, // L2:21 ControlHook
    {Kind::Branch, 0x41dd34, 0xd105c3ff, 0x3c06b0, 0xd105c3ff, 0x14000000}, // L2:22 NoclipMovementHook
    {Kind::Branch, 0x4cca40, 0xf81d0ff5, 0x4731a0, 0xa9be4ff4, 0x14000000}, // L2:23 SaveHook
    {Kind::Branch, 0x1f2998, 0xd10103ff, 0x1d0b00, 0xd10103ff, 0x14000000}, // L2:24 CheckpointWarpHook
    {Kind::Branch, 0x528864, 0xf9401000, 0x4d3ae0, 0xf9401000, 0x14000000}, // L2:25 GreyShineRefreshHook
    {Kind::Branch, 0x52896c, 0xf9401000, 0x4d3c10, 0xf9401000, 0x14000000}, // L2:26 ShineRefreshHook
    {Kind::Branch, 0x5304bc, 0xb980e00a, 0x4dbe90, 0xb980f00a, 0x14000000}, // L2:27 DisableMoonLockHook
    {Kind::Branch, 0x45b6f4, 0xf81e0ff3, 0x3fee40, 0xf81e0ff3, 0x14000000}, // L2:28 ButtonMotionRollHook
    {Kind::Branch, 0x528810, 0xa9bf7bfd, 0x4d3a70, 0xa9bf7bfd, 0x14000000}, // L2:29 NoDamageHook
    {Kind::Branch, 0x4e7f88, 0x94011ecb, 0x4934b0, 0x94012024, 0x94000000}, // L2:30 LoadCurrentFilePatch
    {Kind::Branch, 0x910450, 0xf81d0ff5, 0x681e90, 0xf81d0ff5, 0x14000000}, // L2:31 hookEndInit
    {Kind::Branch, 0x87f780, 0xf85583a1, 0x5f5c5c, 0xf85503a1, 0x94000000}, // L2:32 drawCollisionWrapper
    {Kind::Branch, 0x536820, 0xf81e0ff3, 0x4e29a0, 0xf81e0ff3, 0x14000000}, // L2:33 drawMainHook
    {Kind::Branch, 0x4c861c, 0xfc190fe8, 0x46e7a0, 0xfc190fe8, 0x14000000}, // L2:34 StageSceneInitHook
    {Kind::Branch, 0xa2317c, 0xa9be4ff4, 0x7a3d80, 0xa9be4ff4, 0x14000000}, // L2:35 ShadowUpdateHook
    {Kind::StageSize, 0x50f73c, 0x52809800, 0x4b5504, 0x52809e00, 0x52809f00}, // L2:36 $StagePauseHook1
    {Kind::StageSize, 0x5106c8, 0x52809800, 0x4b6700, 0x52809e00, 0x52809f00}, // L2:37 $StagePauseHook2
    {Kind::Branch, 0xb07a8, 0x9421cc84, 0xa4698, 0x9417bd46, 0x94000000}, // L2:38 isPatternReverse
    {Kind::Branch, 0xb07f8, 0x9421c82a, 0xa46ec, 0x9417ba0d, 0x94000000}, // L2:39 getMofumofuTarget
    {Kind::Branch, 0x447dac, 0xf9400008, 0x3ea500, 0xf9400008, 0x14000000}, // L2:40 getPlayerViewMtxHook
    {Kind::Branch, 0x892240, 0xa9ba6ffc, 0x60eca0, 0xd10203ff, 0x14000000}, // L2:41 hookDrawTableInit
    {Kind::Branch, 0x8931f0, 0xa9ba6ffc, 0x6100c0, 0xd101c3ff, 0x14000000}, // L2:42 hookUpdateTableInit
    {Kind::Branch, 0xa5e574, 0xa9bd57f6, 0x60ff10, 0xa9bd57f6, 0x14000000}, // L2:43 hookCalcDrawListActorNumMax
    {Kind::Branch, 0xa5e5d8, 0xf81d0ff5, 0x60ff80, 0xf81d0ff5, 0x14000000}, // L2:44 hookCalcDrawListActorModelNumMax
    {Kind::Branch, 0xa5e634, 0xf81c0ff7, 0x60ffe0, 0xf81c0ff7, 0x14000000}, // L2:45 hookCalcDrawListLayoutNumMax
    {Kind::Branch, 0xa5e4b4, 0xf81b0ff9, 0x60fe50, 0xf81b0ff9, 0x14000000}, // L2:46 hookCalcUpdateListActorNumMax
    {Kind::Branch, 0xa5e454, 0xa9bd57f6, 0x60fdf0, 0xa9bd57f6, 0x14000000}, // L2:47 hookCalcUpdateListLayoutNumMax
    {Kind::Branch, 0x8924dc, 0xaa1f03fb, 0x60ef38, 0xaa1f03fb, 0x94000000}, // L2:48 registerCustomDrawListWrapper
    {Kind::Branch, 0x89341c, 0xaa1f03fc, 0x6102e8, 0xaa1f03fc, 0x94000000}, // L2:49 registerCustomUpdateListWrapper
    {Kind::Sdk, 0, 0, 0, 0, 0}, // L2:50 _ZN2nn6socket10InitializeEPvmmi
    {Kind::Branch, 0x535850, 0xd10303ff, 0x4e1720, 0xd10303ff, 0x14000000}, // L2:51 GameSystemInit
    {Kind::Branch, 0x536820, 0xf81e0ff3, 0x4e29a0, 0xf81e0ff3, 0x14000000}, // L2:52 DrawMainHook
    {Kind::Branch, 0xb59e28, 0xa9be4ffc, 0x97b530, 0xa9be4ffc, 0x14000000}, // L2:53 ReplaceSeadPrint
    {Kind::Branch, 0x76cfe0, 0xd10243ff, 0x944260, 0xd10243ff, 0x14000000}, // L2:54 RedirectFileDevice
    {Kind::Branch, 0xa5ef64, 0xd102c3ff, 0x6156b0, 0xd102c3ff, 0x14000000}, // L2:55 FileLoaderLoadArc
    {Kind::Branch, 0x76c8d4, 0xf81d0ff5, 0x943d60, 0xf81d0ff5, 0x14000000}, // L2:56 CreateFileDeviceMgr
    {Kind::Branch, 0xa5ed28, 0xaa0103e8, 0x615620, 0xaa0203e8, 0x14000000}, // L2:57 FileLoaderIsExistFile
    {Kind::Branch, 0xa5ed74, 0xaa0103e8, 0x615660, 0xaa0203e8, 0x14000000}, // L2:58 FileLoaderIsExistArchive
    {Kind::Branch, 0x50f030, 0xa9be4ff4, 0x4b4e90, 0xf81e0ff3, 0x14000000}, // L2:59 RunTasHook
    {Kind::Branch, 0x9ce604, 0xf81e0ff3, 0x74c900, 0xf81e0ff3, 0x14000000}, // L2:60 RunTasHookScene
    {Kind::Branch, 0x9cea7c, 0xa9be4ff4, 0x74cc20, 0xa9be4ff4, 0x14000000}, // L2:61 SceneEndInitHook
    {Kind::Branch, 0x50f1d8, 0xd10143ff, 0x4b5030, 0xd10183ff, 0x14000000}, // L2:62 UpdateLunaKit
    {Kind::Branch, 0x866a90, 0x6db82beb, 0x5d65c0, 0x6db82beb, 0x14000000}, // L2:63 inputHookCont
    {Kind::Branch, 0xa4d6d0, 0xf81a0ffb, 0x626110, 0xf81a0ffb, 0x14000000}, // L2:64 inputHookAccel
    {Kind::Branch, 0x8675a0, 0xf81e0ff3, 0x5d7150, 0xf81e0ff3, 0x14000000}, // L2:65 inputHookGyro
    {Kind::Branch, 0x940740, 0xd10543ff, 0x6acc40, 0xd10583ff, 0x14000000}, // L2:66 sUpdateSubMeshHook
    {Kind::StageSize, 0, 0, 0x4685dc, 0x52809e00, 0x52809f00}, // L2:67 StageScene追加確保 0x4685dc
    {Kind::StageSize, 0, 0, 0x4b2660, 0x52809e00, 0x52809f00}, // L2:68 StageScene追加確保 0x4b2660
    {Kind::StageSize, 0, 0, 0x4b3030, 0x52809e00, 0x52809f00}, // L2:69 StageScene追加確保 0x4b3030
    // Call sites replaced on both versions (see replaceCalls). References are the functions they call.
    {Kind::Reference, 0x514540, 0xd10143ff, 0x4bddb0, 0xd10143ff, 0}, // L2:70 WorldResourceLoader::requestLoadWorldHomeStageResource
    {Kind::Reference, 0x5143fc, 0xd100c3ff, 0x4bdc60, 0xd100c3ff, 0}, // L2:71 WorldResourceLoader::tryDestroyWorldResource
    {Kind::Reference, 0xa2bc84, 0x39406000, 0x7acaa0, 0x39406000, 0}, // L2:72 al::AsyncFunctorThread::isDone
    {Kind::Branch, 0x50f414, 0x9400144b, 0x4b52a0, 0x940022c4, 0x94000000}, // L2:73 requestHome: HakoniwaSequence::exeLoadWorldResource
    {Kind::Branch, 0x50f5cc, 0x940013dd, 0x4b5380, 0x9400228c, 0x94000000}, // L2:74 requestHome: HakoniwaSequence::exeLoadStage
    {Kind::Branch, 0x511524, 0x94000c07, 0x4b76ec, 0x940019b1, 0x94000000}, // L2:75 requestHome: HakoniwaStateBootLoadData::exeMenu
    {Kind::Branch, 0x5115e8, 0x94000bd6, 0x4b77e4, 0x94001973, 0x94000000}, // L2:76 requestHome: HakoniwaStateBootLoadData::exeMenu
    {Kind::Branch, 0x512280, 0x940008b0, 0x4b8888, 0x9400154a, 0x94000000}, // L2:77 requestHome: HakoniwaStateDemoEnding::exeLoadStaffRoll
    {Kind::Branch, 0x511e28, 0x940009c6, 0x4b8990, 0x94001508, 0x94000000}, // L2:78 requestHome: HakoniwaStateDemoEnding::exeLoadWorldResource
    {Kind::Branch, 0x512dc8, 0x940005de, 0x4b9250, 0x940012d8, 0x94000000}, // L2:79 requestHome: HakoniwaStateDemoOpening::exeDemoOpening
    {Kind::Branch, 0x513538, 0x94000402, 0x4b9a50, 0x940010d8, 0x94000000}, // L2:80 requestHome: HakoniwaStateDemoWorldWarp::exeDemoWorldWarp
    {Kind::Branch, 0x513670, 0x940003b4, 0x4b9b9c, 0x94001085, 0x94000000}, // L2:81 requestHome: HakoniwaStateDemoWorldWarp::exeDemoWorldWarpHoleLoop
    {Kind::Branch, 0x50f4ac, 0x94001425, 0, 0, 0x94000000}, // L2:82 requestHome: HakoniwaSequence::exeLoadWorldResourceWithBoot (1.0.0 only)
    {Kind::Branch, 0x512454, 0x9400083b, 0, 0, 0x94000000}, // L2:83 requestHome: HakoniwaStateDemoEnding::exeEnd (1.0.0 only)
    {Kind::Reference, 0x55e3b8, 0xf81d0ff5, 0x5028b0, 0xf81d0ff5, 0}, // L2:84 rs::isTouchDeadCode
    {Kind::Reference, 0x55e538, 0xa9be4ff4, 0x502a60, 0xa9be4ff4, 0}, // L2:85 rs::isTouchDamageFireCode
    {Kind::Reference, 0x55e4c8, 0xa9be4ff4, 0x5029e0, 0xa9be4ff4, 0}, // L2:86 rs::isTouchDamageCode
    {Kind::Reference, 0x95794c, 0xa9be4ff4, 0x6c5ba0, 0xa9be4ff4, 0}, // L2:87 al::isInFire
    {Kind::Reference, 0x593244, 0xf81e0ff3, 0x53a110, 0xf81e0ff3, 0}, // L2:88 rs::isMsgPlayerDamage
    {Kind::Reference, 0x593868, 0xf81e0ff3, 0x53aa30, 0xf81e0ff3, 0}, // L2:89 rs::isMsgPlayerDamageBlowDown
    {Kind::Branch, 0x41faa8, 0x9404fa44, 0x3c25d4, 0x940500b7, 0x94000000}, // L2:90 deadFloor: PlayerActorHakoniwa::checkDamageFromCollision
    {Kind::Branch, 0x41fae4, 0x9404fa95, 0x3c2618, 0x94050112, 0x94000000}, // L2:91 fireFloor: PlayerActorHakoniwa::checkDamageFromCollision
    {Kind::Branch, 0x41fb08, 0x9404fa70, 0x3c263c, 0x940500e9, 0x94000000}, // L2:92 damageFloor: PlayerActorHakoniwa::checkDamageFromCollision
    {Kind::Branch, 0x428f84, 0x9405a8b0, 0x3cbc48, 0x9405b932, 0x94000000}, // L2:93 damageMsg: PlayerActorHakoniwa::receiveMsg
    {Kind::Branch, 0x428a98, 0x9405ab74, 0x3cb760, 0x9405bcb4, 0x94000000}, // L2:94 blowDownMsg: PlayerActorHakoniwa::receiveMsg
    {Kind::Branch, 0x428dec, 0x9405aa9f, 0x3cb8b0, 0x9405bc60, 0x94000000}, // L2:95 blowDownMsg: PlayerActorHakoniwa::receiveMsg
    {Kind::Branch, 0, 0, 0x3cbb28, 0x9405bbc2, 0x94000000}, // L2:96 blowDownMsg: PlayerActorHakoniwa::receiveMsg (1.3.0 only)
    {Kind::Reference, 0x56e638, 0xa9bf7bfd, 0x512840, 0xa9bf7bfd, 0}, // L2:97 HackFunction::isTriggerHackEnd
    {Kind::Branch, 0x426878, 0x94051f70, 0x3c94d0, 0x940524dc, 0x94000000}, // L2:98 triggerHackEnd: PlayerActorHakoniwa::exeHack
    {Kind::Reference, 0x8d6bb8, 0xa9be4ff4, 0x65a310, 0xa9be4ff4, 0}, // L2:99 actor in DeathArea
    {Kind::Reference, 0x8050ec, 0xf81e0ff3, 0x575a70, 0xf81e0ff3, 0}, // L2:100 position in DeathArea
    {Kind::Reference, 0x57b424, 0xd10083ff, 0x522ba0, 0xd10083ff, 0}, // L2:101 capture self-check
    {Kind::Reference, 0x460c90, 0xf81e0ff3, 0x403a60, 0xf81e0ff3, 0}, // L2:102 safety recovery
    {Kind::Reference, 0x447bdc, 0xd10083ff, 0x3ea320, 0xd10083ff, 0}, // L2:103 one health
    {Kind::Reference, 0x565e8c, 0xa9bf7bfd, 0x50a3b0, 0xa9bf7bfd, 0}, // L2:104 Mario grounded
    {Kind::Reference, 0x5661ac, 0xa9bf7bfd, 0x50a6e0, 0xa9bf7bfd, 0}, // L2:105 Mario ground parts
    {Kind::Reference, 0x8d955c, 0xf9403c08, 0x65d160, 0xf9403c08, 0}, // L2:106 actor ground parts (null in air)
    {Kind::Branch, 0x4272f0, 0x9412be32, 0x3c9f24, 0x940a40fb, 0x94000000}, // L2:107 Mario DeathArea
    {Kind::Branch, 0x449b2c, 0x9404c63e, 0x3ec668, 0x9404d94e, 0x94000000}, // L2:108 capture self-check
    {Kind::Branch, 0x103de4, 0x941f4b75, 0x0f01f0, 0x9415a848, 0x94000000}, // L2:109 Gamane
    {Kind::Branch, 0, 0, 0x0f0244, 0x9415a833, 0x94000000}, // L2:110 Gamane
    {Kind::Branch, 0x14cf88, 0x941e270c, 0x13535c, 0x941493ed, 0x94000000}, // L2:111 KuriboHack
    {Kind::Branch, 0x14cfe8, 0x941e26f4, 0x135394, 0x941493df, 0x94000000}, // L2:112 KuriboHack
    {Kind::Branch, 0x15cb80, 0x941de80e, 0x14432c, 0x941457f9, 0x94000000}, // L2:113 KuriboWing
    {Kind::Branch, 0x164e50, 0x941dc75a, 0x14c9b8, 0x94143656, 0x94000000}, // L2:114 Megane
    {Kind::Branch, 0x1a2b94, 0x941cd009, 0x186b20, 0x94134dfc, 0x94000000}, // L2:115 Tsukkun
    {Kind::Branch, 0x38be8c, 0x94152b4b, 0x338c60, 0x940c85ac, 0x94000000}, // L2:116 Frog
    // Audio reset references verified on both 1.0.0 and 1.3.0 for full Reload Scene.
    {Kind::Reference, 0x7258, 0xf81d0ff5, 0x5b70, 0xf81d0ff5, 0}, // L2:117 rs::procForRestart
    {Kind::Reference, 0x7434, 0xa9be4ff4, 0x5d60, 0xa9be4ff4, 0}, // L2:118 rs::stopCollectBgm
    {Kind::Reference, 0x809da0, 0xf81d0ff5, 0x57a510, 0xf81d0ff5, 0}, // L2:119 alAudioSystemFunction::stopAllSound
    {Kind::Reference, 0x809ee8, 0xb4000080, 0x57a600, 0xb4000080, 0}, // L2:120 alAudioSystemFunction::clearBgmDataForStepOverScene
    {Kind::Reference, 0x9e2340, 0xf9400808, 0x75b2a0, 0xf9400808, 0}, // L2:121 alSeFunction::clearAllFreezedSe
    // Named BGM query/stop verified on both 1.0.0 and 1.3.0 for TAS rewind BGM matching.
    {Kind::Reference, 0x82547c, 0xf81e0ff3, 0x59afd0, 0xf81e0ff3, 0}, // L2:122 al::isPlayingBgm(IUseAudioKeeper*, const char*)
    {Kind::Reference, 0x8252f4, 0xa9be4ff4, 0x59ae20, 0xa9be4ff4, 0}, // L2:123 al::stopBgm(IUseAudioKeeper*, const char*, int)
    {Kind::Reference, 0x762010, 0xf81e0ff3, 0x96a150, 0xf81e0ff3, 0}, // L2:124 sead::Random::init()
    {Kind::Reference, 0x762070, 0x4a417828, 0x96a1b0, 0x4a417828, 0}, // L2:125 sead::Random::init(u32)
    {Kind::Branch, 0x992930, 0x97f73db8, 0x701790, 0x9409a270, 0x94000000}, // L2:126 Random::init(): al::RandomTextureKeeper
    {Kind::Reference, 0x9227d0, 0xa9bf7bfd, 0x692e40, 0xa9bf7bfd, 0}, // L2:127 al::getRandom()
    {Kind::Branch, 0x21afe0, 0x941c1dfc, 0x1f3e70, 0x94127bf4, 0x94000000}, // L2:128 BendLeafTree::control
};

static bool matches130(const PatchSite& site) {
    const auto text = hk::ro::getMainModule()->text();
    const auto offset = site.offset130;
    const bool pair = site.kind == Kind::Pair;
    if (!offset || offset % 4 || offset + (pair ? 8 : 4) > text.size())
        return false;
    const auto* words = reinterpret_cast<const uint32_t*>(text.start() + offset);
    return words[0] == site.original130 && (!pair || words[1] == site.secondOriginal);
}

bool applyPatch130(unsigned l2Line, uintptr_t target, GameVersion version) {
    if (version != GameVersion::V130 || l2Line < 2 || l2Line >= 2 + sizeof(patchSites) / sizeof(PatchSite))
        return false;
    const auto& site = patchSites[l2Line - 2];
    if (site.kind != Kind::Fixed && site.kind != Kind::Pair && site.kind != Kind::Branch)
        return false;
    if (!matches130(site))
        return false;

    const auto* module = hk::ro::getMainModule();
    uint32_t words[] = {site.replacement130, site.secondReplacement130};
    if (site.kind == Kind::Branch) {
        // A64 imm26 is a signed displacement in words from the instruction PC.
        const uintptr_t pc = module->text().start() + site.offset130;
        const uintptr_t delta = target - pc;
        if (!target || delta % 4 || delta + (1u << 27) >= (1u << 28))
            return false;
        words[0] |= (delta >> 2) & 0x03ffffff;
    }
    return module->writeRo(site.offset130, words, site.kind == Kind::Pair ? 8 : 4).succeeded();
}

// The rows' column for one version. Offset 0: the call does not exist there.
static uint32_t offsetIn(const PatchSite& site, GameVersion version) {
    return version == GameVersion::V130 ? site.offset130 : version == GameVersion::V100 ? site.offset100 : 0;
}

uintptr_t mainFunction(unsigned l2Line, GameVersion version) {
    return hk::ro::getMainModule()->text().start() + offsetIn(patchSites[l2Line - 2], version);
}

uintptr_t verifiedMainFunction(unsigned l2Line, GameVersion version) {
    const auto* module = hk::ro::getMainModule();
    if (!module || (version != GameVersion::V100 && version != GameVersion::V130) || l2Line < 2 ||
        l2Line >= 2 + sizeof(patchSites) / sizeof(PatchSite))
        return 0;
    const auto& site = patchSites[l2Line - 2];
    if (site.kind != Kind::Reference)
        return 0;
    const auto offset = offsetIn(site, version);
    const auto expected = version == GameVersion::V130 ? site.original130 : site.original100;
    const auto text = module->text();
    if (!offset || offset % 4 || offset + 4 > text.size())
        return 0;
    const uintptr_t addr = text.start() + offset;
    if (*reinterpret_cast<const uint32_t*>(addr) != expected)
        return 0;
    // procForRestart and stopAllSound share even their first four instructions.
    // Check a call or tail branch to a distinctive callee in each audio helper.
    struct Branch { unsigned word, v100, v130; };
    static constexpr Branch audio[] = {
        {11, 0x94200ac7, 0x9415d25d}, // stopAllSound
        {16, 0x940005a3, 0x94000698}, // CollectBgmPlayer::stop
        {7, 0x94076129, 0x9407834d},
        {3, 0x14003e06, 0x140052e5},
        {4, 0x14002de6, 0x14003820},
        {15, 0x17ffd2cf, 0x17ffd2b5},
        {17, 0x17ffd24c, 0x17ffd233},
    };
    if (l2Line >= 117 && l2Line <= 123) {
        const auto& branch = audio[l2Line - 117];
        if (offset + (branch.word + 1) * 4 > text.size() ||
            reinterpret_cast<const uint32_t*>(addr)[branch.word] !=
                (version == GameVersion::V130 ? branch.v130 : branch.v100))
            return 0;
    }
    return addr;
}

bool replaceCalls(unsigned l2Line, std::span<const uintptr_t> callbacks, GameVersion version) {
    const auto* module = hk::ro::getMainModule();
    if (!module || (version != GameVersion::V100 && version != GameVersion::V130) || l2Line < 2 ||
        l2Line - 2 + callbacks.size() > sizeof(patchSites) / sizeof(PatchSite))
        return false;
    const auto* sites = patchSites + l2Line - 2;
    const auto text = module->text();
    const auto original = [&](size_t i) {
        return version == GameVersion::V130 ? sites[i].original130 : sites[i].original100;
    };

    // Check every word and every branch distance before the first write.
    for (size_t i = 0; i < callbacks.size(); ++i) {
        const bool call = sites[i].kind == Kind::Branch;
        if ((!call && sites[i].kind != Kind::Reference) || call != (callbacks[i] != 0))
            return false;
        const auto offset = offsetIn(sites[i], version);
        if (!offset && call)
            continue;
        const uintptr_t pc = text.start() + offset;
        const uintptr_t delta = callbacks[i] - pc;
        if (!offset || offset % 4 || offset + 4 > text.size() ||
            *reinterpret_cast<const uint32_t*>(pc) != original(i) ||
            (call && (delta % 4 || delta + (1u << 27) >= (1u << 28))))
            return false;
    }

    for (size_t i = 0; i < callbacks.size(); ++i) {
        const auto offset = offsetIn(sites[i], version);
        if (!callbacks[i] || !offset)
            continue;
        const uintptr_t delta = callbacks[i] - (text.start() + offset);
        const uint32_t word = 0x94000000 | ((delta >> 2) & 0x03ffffff);
        if (module->writeRo(offset, word).succeeded())
            continue;
        while (i--)
            if (const auto done = offsetIn(sites[i], version); callbacks[i] && done)
                (void)module->writeRo(done, original(i));
        return false;
    }
    return true;
}

// C3/C4: preflight every allocator before extending the native tail by one pointer.
// A failed install must never enable access to the extra slot.
bool expandStageScene130(GameVersion version) {
    if (version != GameVersion::V130)
        return false;
    for (const auto& site : patchSites)
        if (site.kind == Kind::StageSize && !matches130(site))
            return false;

    const auto* module = hk::ro::getMainModule();
    for (const auto& site : patchSites) {
        if (site.kind != Kind::StageSize || module->writeRo(site.offset130, site.replacement130).succeeded())
            continue;
        for (const auto* prev = patchSites; prev != &site; ++prev)
            if (prev->kind == Kind::StageSize)
                (void)module->writeRo(prev->offset130, prev->original130);
        return false;
    }
    return true;
}

} // namespace compat
