#pragma once
#include "al/Library/LiveActor/ActorMovementFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "helpers/GetHelper.h"
#include "smo-tas/STAS.h"
#include "hk/ro/RoUtil.h"
#include "hk/svc/api.h"
#include <cstdio>
#include <cstring>

namespace TasDeterminism {
// al::getRandom(int) loads the address of GlobalRandom::sInstance from
// this GOT entry, then passes *sInstance to Random::getU32 (four u32s).
inline uintptr_t base;
inline uintptr_t randomSlot;
inline void init(bool v130) {
    base = hk::ro::getMainModule()->text().start();
    randomSlot = base + (v130 ? 0x136aad8 : 0x1e5b258);
}

inline void record(al::Scene* scene) {
    constexpr char path[] = "sd:/LunaKit/tas-determinism.log";
    static size_t offset = 0;
    static bool failed = false;
    auto* tas = STAS::instance();
    if (!tas || !tas->isRunning()) {
        offset = 0; // A cancelled trace must not prefix the next playback.
        return;
    }
    if (failed || !isInStageScene(scene)) return;
    auto fail = [] {
        failed = true;
        constexpr char msg[] = "[LunaKit] TAS determinism trace failed\n";
        hk::svc::OutputDebugString(msg, sizeof(msg)-1);
    };
    if (!offset) {
        nn::fs::DeleteFile(path);
        if (nn::fs::CreateFile(path, 0).GetInnerValueForDebug()) return fail();
    }

    const auto* slot = *reinterpret_cast<const uintptr_t* const*>(randomSlot);
    if (!slot || !*slot) return fail();
    uint32_t rng[4];
    std::memcpy(rng, reinterpret_cast<const void*>(*slot), sizeof(rng));
    auto* player = tryGetPlayerActor(scene);
    uint32_t pos[3]{}, vel[3]{};
    if (player) {
        std::memcpy(pos, &al::getTrans(player), sizeof(pos));
        std::memcpy(vel, &al::getVelocity(player), sizeof(vel));
    }
    const auto* nerve = scene->getNerveKeeper()->getCurrentNerve();
    char line[192];
    int size = std::snprintf(line, sizeof(line),
        "%lld %d %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %lx %d\n",
        static_cast<long long>(tas->getCurFrame()), player != nullptr,
        pos[0], pos[1], pos[2], vel[0], vel[1], vel[2],
        rng[0], rng[1], rng[2], rng[3], nerve ? reinterpret_cast<uintptr_t>(nerve) - base : 0UL,
        tas->isEndPending());
    if (size <= 0 || size >= int(sizeof(line))) return fail();
    nn::fs::FileHandle file;
    if (nn::fs::OpenFile(&file, path, nn::fs::OpenMode_Write | nn::fs::OpenMode_Append)
            .GetInnerValueForDebug()) return fail();
    const auto result = nn::fs::WriteFile(file, offset, line, size,
        nn::fs::WriteOption::CreateOption(nn::fs::WriteOptionFlag_Flush));
    nn::fs::CloseFile(file);
    if (result.GetInnerValueForDebug()) return fail();
    offset = tas->isEndPending() ? 0 : offset + size;
}
}
