#include "compat/PatchSites.h"
#include "compat/Layout.h"
#include "hk/ro/RoUtil.h"

namespace compat {

// L2 order preserves shared entries (C1/C2 and both drawMain hooks).
const PatchSite patchSites[68] = {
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
