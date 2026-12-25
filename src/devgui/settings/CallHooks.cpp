#include "devgui/settings/LeafWind.h"
#include "compat/PatchSites.h"
#include "devgui/DevGuiManager.h"
#include "devgui/settings/DevGuiSettings.h"
#include "devgui/settings/SettingsHooks.h"
#include "helpers/CaptureHelper.h"
#include "helpers/FallRescue.h"

// Ported from smo-practice-3 (PracticeFeaturesF.cpp). Each callback replaces single BLs and calls
// the game's own function; the rows are in compat::patchSites, starting at these L2 lines.

namespace {
enum : unsigned {
    HomeFirst = 70,
    Home = HomeFirst,
    DestroyWorld,
    ThreadIsDone,

    DamageFirst = 84,
    TouchDead = DamageFirst,
    TouchFire,
    TouchDamage,
    InFire,
    MsgDamage,
    MsgBlowDown,

    HackEndFirst = 97,
    TriggerHackEnd = HackEndFirst,

    OceanWaveFirst = 124,
    InitTick = OceanWaveFirst,
    InitSeed,
    LeafRandom = 127,
};

bool captureNoclipReady;
bool oceanWaveSeedReady;
bool leafWindReady, fixLeafWind;
uint32_t leafWindSeed;

template <class Function>
Function* game(unsigned line) {
    return reinterpret_cast<Function*>(compat::mainFunction(line));
}

uint32_t mix(uint32_t h) {
    h ^= h >> 16;
    h *= 0x85ebca6b;
    h ^= h >> 13;
    h *= 0xc2b2ae35;
    return h ^ (h >> 16);
}

float leafRandom(const void* actor, unsigned leaf) {
    const float original = game<float()>(LeafRandom)();
    if (!fixLeafWind || leaf >= 6)
        return original;

    float pos[3];
    __builtin_memcpy(pos, static_cast<const uint8_t*>(actor) + 0x138, sizeof(pos));
    auto& table = LeafWind::counts;
    unsigned i = 0;
    for (; i < table.size; ++i) {
        const auto& tree = table.trees[i];
        if (tree.x == pos[0] && tree.y == pos[1] && tree.z == pos[2])
            break;
    }
    if (i == 32)
        return original;
    if (i == table.size)
        table.trees[table.size++] = {pos[0], pos[1], pos[2], {}};

    const uint32_t key = mix(uint32_t(int32_t(pos[0])) * 73856093u ^ uint32_t(int32_t(pos[1])) * 19349663u ^
                             uint32_t(int32_t(pos[2])) * 83492791u);
    const uint32_t n = table.trees[i].draws[leaf]++ * 8 + leaf;
    const uint32_t u = mix(leafWindSeed + key + n * 0x9E3779B9u);
    return float(u >> 9) * (1.0f / 8388608.0f);
}

#ifdef __aarch64__
// Both control loops keep this in x19 and the unscaled leaf index in x20.
__attribute__((naked)) void leafWindCall() {
    asm volatile("mov x0, x19\nmov w1, w20\nb %0" : : "i"(leafRandom));
}
#else
constexpr auto leafWindCall = leafRandom;
#endif

template <class Function>
uintptr_t address(Function* function) {
    return reinterpret_cast<uintptr_t>(function);
}

bool noDamage() {
    return DevGuiManager::instance()->getSettings()->getStateByName("No Damage");
}

// WorldResourceLoader: +0x8 loader thread, +0x18 Cap heap, +0x20 Waterfall heap.
// While the first visit's Waterfall heap exists the game ignores every world load, and it only
// drops that heap on Cap -> Waterfall. Any other destination loads into the wrong heap until an
// allocation fails: endless load. Free the heaps first, as a normal world change does.
bool requestHome(void* loader, int world, int scenario) {
    const auto field = [&](size_t offset) {
        return *reinterpret_cast<void* const*>(static_cast<const uint8_t*>(loader) + offset);
    };
    // Waterfall (1) is the game's own way out. Cap (0) leaves only once its heap is gone.
    if (loader && field(0x20) && world >= 0 && world != 1 && (world != 0 || !field(0x18))) {
        void* thread = field(0x8);
        // Never destroy heaps the loader thread is still filling.
        if (thread && game<bool(void*)>(ThreadIsDone)(thread))
            game<void(void*)>(DestroyWorld)(loader);
    }
    return game<bool(void*, int, int)>(Home)(loader, world, scenario);
}

// Dead and poison floors.
bool deadFloor(const void* actor, const void* collision, const void* model, const void* dimension, float height) {
    if (!game<bool(const void*, const void*, const void*, const void*, float)>(TouchDead)(actor, collision, model, dimension, height))
        return false;
    // Even an ignored lethal floor must not become the last safe ground.
    const bool immune = noDamage();
    const bool rescued = FallRescue::deadFloor(actor, immune);
    return !immune && !rescued;
}

// Lava floors. Liquid lava has no floor to stand on, so it keeps the game's bounce.
bool fireFloor(const void* actor, const void* collision, const void* model) {
    return game<bool(const void*, const void*, const void*)>(TouchFire)(actor, collision, model) &&
           (!noDamage() || game<bool(const void*)>(InFire)(actor));
}

bool damageFloor(const void* actor, const void* collision) {
    return game<bool(const void*, const void*)>(TouchDamage)(actor, collision) && !noDamage();
}

template <unsigned Line>
bool damageMsg(const void* msg) {
    return game<bool(const void*)>(Line)(msg) && !noDamage();
}

bool triggerHackEnd(const void* input) {
    return game<bool(const void*)>(TriggerHackEnd)(input) && !CaptureHelper::isHeld();
}

// al::RandomTextureKeeper has its own sead::Random, which decides the waves in Lake and Seaside.
void initOceanWaveRandom(void* random) {
    auto* settings = DevGuiManager::instance()->getSettings();
    if (settings->fixOceanWaveSeed)
        game<void(void*, unsigned)>(InitSeed)(random, settings->oceanWaveSeed);
    else
        game<void(void*)>(InitTick)(random);
}
}  // namespace

bool installFirstVisitExit() {
    const auto home = address(requestHome);
    const uintptr_t callbacks[] = {0, 0, 0, home, home, home, home, home, home, home, home, home, home, home};
    return compat::replaceCalls(HomeFirst, callbacks);
}

bool installNoDamageContacts() {
    const auto blowDown = address(damageMsg<MsgBlowDown>);
    const uintptr_t callbacks[] = {0, 0, 0, 0, 0, 0, address(deadFloor), address(fireFloor), address(damageFloor),
        address(damageMsg<MsgDamage>), blowDown, blowDown, blowDown};
    return compat::replaceCalls(DamageFirst, callbacks);
}

bool installCaptureNoclip() {
    const uintptr_t callbacks[] = {0, address(triggerHackEnd)};
    return captureNoclipReady = compat::replaceCalls(HackEndFirst, callbacks);
}

bool isCaptureNoclipReady() {
    return captureNoclipReady;
}

bool installOceanWaveSeed() {
    const uintptr_t callbacks[] = {0, 0, address(initOceanWaveRandom)};
    return oceanWaveSeedReady = compat::replaceCalls(OceanWaveFirst, callbacks);
}

bool isOceanWaveSeedReady() {
    return oceanWaveSeedReady;
}

bool installLeafWind() {
    const uintptr_t callbacks[] = {0, address(leafWindCall)};
    return leafWindReady = compat::replaceCalls(LeafRandom, callbacks);
}

bool isLeafWindReady() {
    return leafWindReady;
}

void LeafWind::beginScene() {
    counts = {};
    const auto* settings = DevGuiManager::instance()->getSettings();
    fixLeafWind = settings->fixLeafWind;
    leafWindSeed = settings->leafWindSeed;
}
