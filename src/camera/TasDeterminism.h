#pragma once
#include "al/Library/LiveActor/ActorMovementFunction.h"
#include "al/Library/LiveActor/ActorPoseUtil.h"
#include "helpers/GetHelper.h"
#include "smo-tas/STAS.h"
#include "helpers/TasController.h"
#include "al/Library/Controller/JoyPadAccelerometerAddon.h"
#include "al/Library/Controller/PadGyroAddon.h"
#include "hk/svc/api.h"
#include <cstdio>
#include <cstring>

#include "smo-tas/TasRandom.h"

namespace TasDeterminism {
// Capture exactly what the scene will consume, before it can clear edges.
struct Inputs {
    uint32_t pad[2][20]{};
};

inline Inputs sampleInputs() {
    Inputs input;
    auto* tas = STAS::instance();
    if (!tas || !tas->isRunning() || !tas->getScript())
        return input;
    for (int i = 0; i < (tas->getScript()->is2P() ? 2 : 1); ++i) {
        auto* pad = TasController::get(i);
        if (!pad)
            continue;
        auto* p = input.pad[i];
        p[0] = pad->mPadHold;
        p[1] = pad->mPadTrig;
        p[2] = pad->mPadRelease;
        p[3] = pad->mPadRepeat;
        std::memcpy(p + 4, &pad->mLeftStick, 8);
        std::memcpy(p + 6, &pad->mRightStick, 8);
        for (int side = 0; side < 2; ++side) {
            using Id = sead::ControllerDefine;
            auto* a = TasController::getAddonByOrder(pad, Id::cAddon_Accelerometer, side);
            auto* g = TasController::getAddonByOrder(pad, Id::cAddon_Gyro, side);
            if (a && a->mController == pad && a->mId == Id::cAddon_Accelerometer)
                std::memcpy(p + 8 + 6 * side, &static_cast<sead::AccelerometerAddon*>(a)->mAcceleration, 12);
            if (g && g->mController == pad && g->mId == Id::cAddon_Gyro)
                std::memcpy(p + 11 + 6 * side, &static_cast<al::PadGyroAddon*>(g)->mAngularVelocity, 12);
        }
    }
    return input;
}

inline void record(al::Scene* scene, const Inputs& inputs, bool paused) {
    constexpr char path[] = "sd:/LunaKit/tas-determinism.log";
    static size_t offset = 0;
    static bool failed = false;
    auto* tas = STAS::instance();
    if (!tas || !tas->isRunning()) {
        offset = 0; // A cancelled trace must not prefix the next playback.
        return;
    }
    if (failed || paused || !isInStageScene(scene)) return;
    auto fail = [] {
        failed = true;
        constexpr char msg[] = "[LunaKit] TAS determinism trace failed\n";
        hk::svc::OutputDebugString(msg, sizeof(msg)-1);
    };
    if (!offset) {
        nn::fs::DeleteFile(path);
        if (nn::fs::CreateFile(path, 0).GetInnerValueForDebug()) return fail();
    }

    const auto* random = TasRandom::state();
    if (!random) return fail();
    uint32_t rng[4];
    std::memcpy(rng, random, sizeof(rng));
    auto* player = tryGetPlayerActor(scene);
    uint32_t pos[3]{}, vel[3]{};
    if (player) {
        std::memcpy(pos, &al::getTrans(player), sizeof(pos));
        std::memcpy(vel, &al::getVelocity(player), sizeof(vel));
    }
    const auto* nerve = scene->getNerveKeeper()->getCurrentNerve();
    char line[576];
    int size = std::snprintf(line, sizeof(line),
        "%lld %d %08x %08x %08x %08x %08x %08x %08x %08x %08x %08x %lx",
        static_cast<long long>(tas->getCurFrame()), player != nullptr,
        pos[0], pos[1], pos[2], vel[0], vel[1], vel[2],
        rng[0], rng[1], rng[2], rng[3], nerve ? reinterpret_cast<uintptr_t>(nerve) - TasRandom::base : 0UL);
    if (size <= 0 || size >= int(sizeof(line))) return fail();
    for (const auto& pad : inputs.pad) {
        for (auto value : pad) {
            if (std::snprintf(line + size, sizeof(line) - size, " %08x", value) != 9)
                return fail();
            size += 9;
        }
    }
    line[size++] = ' ';
    line[size++] = tas->isEndPending() ? '1' : '0';
    line[size++] = '\n';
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
