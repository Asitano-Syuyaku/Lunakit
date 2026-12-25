"""Run the first visit exit, No Damage and capture Noclip call hooks against simulated 1.0.0 and 1.3.0 images."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
program = r'''
#include "devgui/settings/LeafWind.h"
#include <cassert>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <vector>
#include "compat/PatchSites.h"

alignas(8) unsigned char image[0x1000000];
int writes, failAt;
struct Result { bool ok; bool succeeded() const { return ok; } };
namespace hk::ro {
struct Module {
    Module text() const { return {}; }
    uintptr_t start() const { return uintptr_t(image); }
    unsigned size() const { return sizeof(image); }
    Result writeRo(uintptr_t offset, const void* data, size_t size) const {
        if (++writes == failAt) return {false};
        memcpy(image + offset, data, size);
        return {true};
    }
    Result writeRo(uintptr_t offset, uint32_t word) const { return writeRo(offset, &word, 4); }
} module;
Module* getMainModule() { return &module; }
}
namespace compat { GameVersion version; GameVersion gameVersion() { return version; } }
bool noDamageOn, held, rescue;
namespace FallRescue { bool deadFloor(const void*, bool immune) { assert(immune == noDamageOn); return !immune && rescue; } }
namespace CaptureHelper { bool isHeld() { return held; } }
struct DevGuiSettings { bool fixOceanWaveSeed = false; unsigned oceanWaveSeed = 0; bool fixLeafWind = false; unsigned leafWindSeed = 0; bool getStateByName(std::string_view n) { assert(n == "No Damage"); return noDamageOn; } } settings;
struct DevGuiManager {
    static DevGuiManager* instance() { static DevGuiManager m; return &m; }
    DevGuiSettings* getSettings() { return &settings; }
};
TABLE
CALLS

using namespace compat;
unsigned offset(unsigned line) {
    const auto& s = patchSites[line - 2];
    return version == GameVersion::V130 ? s.offset130 : s.offset100;
}
uint32_t original(unsigned line) {
    const auto& s = patchSites[line - 2];
    return version == GameVersion::V130 ? s.original130 : s.original100;
}
uint32_t& word(unsigned line) { return *reinterpret_cast<uint32_t*>(image + offset(line)); }
void fill() { for (unsigned i = 70; i <= 128; ++i) if (offset(i)) word(i) = original(i); }

void install(bool (*installer)(), unsigned first, unsigned last, int calls) {
    fill();
    writes = failAt = 0;
    for (unsigned i = first; i <= last; ++i) {
        if (!offset(i)) continue;
        word(i) ^= 1;
        assert(!installer() && !writes);
        word(i) ^= 1;
    }
    for (int fail = 1; fail <= calls; ++fail) {
        writes = 0;
        failAt = fail;
        assert(!installer());
        for (unsigned i = 70; i <= 128; ++i) assert(!offset(i) || word(i) == original(i));
    }
    writes = failAt = 0;
    assert(installer() && writes == calls);
    for (unsigned i = 70; i <= 128; ++i) {
        if (!offset(i)) continue;
        const bool patched = i >= first && i <= last && patchSites[i - 2].kind == Kind::Branch;
        assert(patched ? word(i) >> 26 == 0x25 && word(i) != original(i) : word(i) == original(i));
    }
}

// Game functions, reached through x86 jumps placed at the reference rows.
bool answer, liquid, done;
int destroyed, requested;
alignas(8) unsigned char loader[0x30];
void jump(unsigned line, void* target) {
    unsigned char code[12] = {0x48, 0xb8};
    memcpy(code + 2, &target, 8);
    code[10] = 0xff; code[11] = 0xe0;
    memcpy(image + offset(line), code, 12);
}
void heap(size_t at, bool set) { *reinterpret_cast<void**>(loader + at) = set ? loader : nullptr; }

int draws;
void leafBehaviour() {
    jump(127, (void*)+[]() { ++draws; return 0.125f; });
    struct Actor { unsigned char padding[0x138]; float x, y, z; };
    Actor a{{}, 2908.9954f, 1077.2750f, 8166.5103f}, b{{}, -1.9f, 2.9f, -3.9f};
    settings.fixLeafWind = false;
    settings.leafWindSeed = 0;
    LeafWind::beginScene();
    settings.fixLeafWind = true;
    draws = 0;
    assert(leafRandom(nullptr, 1) == 0.125f && draws == 1);
    LeafWind::beginScene();
    settings.fixLeafWind = false;
    settings.leafWindSeed = ~0u;
    assert(mix(0x65cfebed) == 0xc8afdc84);
    assert(mix(0x66e7563d) == 0x6cb1f1f8);
    assert(leafRandom(&a, 1) == 3561720 / 8388608.f);
    assert(leafRandom(&a, 5) == 5732304 / 8388608.f);
    assert(leafRandom(&b, 1) == 4715070 / 8388608.f);
    assert(leafRandom(&a, 1) == 2830996 / 8388608.f);
    Actor moved = a;
    assert(leafRandom(&moved, 1) == 7242372 / 8388608.f && draws == 6);
    settings.fixLeafWind = true;
    LeafWind::beginScene();
    assert(leafRandom(&b, 0) == 5911740 / 8388608.f);
    settings.leafWindSeed = 0;
    LeafWind::beginScene();
    assert(leafRandom(&a, 1) == 3561720 / 8388608.f);
    for (int i = 1; i < 32; ++i) {
        b.x = i;
        leafRandom(&b, 1);
    }
    b.x = 32;
    assert(leafRandom(&b, 1) == 0.125f && draws == 40);
    assert(leafRandom(&a, 1) == 2830996 / 8388608.f && draws == 41);
}

void behaviour() {
    jump(70, (void*)+[](void* l, int w, int s) { assert(l == loader && s == 3); requested = w; return answer; });
    jump(71, (void*)+[](void* l) { assert(l == loader); ++destroyed; });
    jump(72, (void*)+[](void*) { return done; });
    for (unsigned i : {84u, 85u, 86u, 88u, 89u, 97u}) jump(i, (void*)+[](const void*) { return answer; });
    jump(87, (void*)+[](const void*) { return liquid; });

    for (int bits = 0; bits < 32; ++bits)
        for (int world = -1; world < 17; ++world) {
            const bool cap = bits & 1, waterfall = bits & 2, thread = bits & 4;
            done = bits & 8;
            answer = bits & 16;
            heap(0x18, cap); heap(0x20, waterfall); heap(0x8, thread);
            destroyed = 0;
            requested = -2;
            assert(requestHome(loader, world, 3) == answer && requested == world);
            const bool leaves = world > 1 || (world == 0 && !cap);
            assert(destroyed == (waterfall && thread && done && leaves));
        }
    for (int bits = 0; bits < 8; ++bits) {
        answer = bits & 1; noDamageOn = bits & 2; liquid = bits & 4;
        const bool expected = answer && !noDamageOn;
        assert(deadFloor(0, 0, 0, 0, 7) == expected && damageFloor(0, 0) == expected);
        rescue = true; assert(!deadFloor(0, 0, 0, 0, 7)); rescue = false;
        assert(damageMsg<MsgDamage>(0) == expected && damageMsg<MsgBlowDown>(0) == expected);
        assert(fireFloor(0, 0, 0) == (answer && (!noDamageOn || liquid)));
        held = bits & 2;
        assert(triggerHackEnd(0) == (answer && !held));
    }

    jump(124, (void*)+[](unsigned* random) { *random = 1; });
    jump(125, (void*)+[](unsigned* random, unsigned seed) { *random = seed; });
    for (unsigned seed : {0u, 4473966u, 0xffffffffu}) {
        unsigned random = 7;
        settings.oceanWaveSeed = seed;
        settings.fixOceanWaveSeed = false;
        initOceanWaveRandom(&random);
        assert(random == 1);
        settings.fixOceanWaveSeed = true;
        initOceanWaveRandom(&random);
        assert(random == seed);
    }
}
int main() {
    version = GameVersion::Unknown;
    assert(!installFirstVisitExit() && !installNoDamageContacts() && !installCaptureNoclip() && !installOceanWaveSeed() && !installLeafWind() && !writes);
    for (auto v : {GameVersion::V100, GameVersion::V130}) {
        version = v;
        const bool old = v == GameVersion::V100;
        install(installFirstVisitExit, 70, 83, old ? 11 : 9);
        install(installNoDamageContacts, 84, 96, old ? 6 : 7);
        captureNoclipReady = true;
        word(98) ^= 1;
        assert(!installCaptureNoclip() && !isCaptureNoclipReady());
        install(installCaptureNoclip, 97, 98, 1);
        assert(isCaptureNoclipReady());
        assert(!isOceanWaveSeedReady());
        install(installOceanWaveSeed, 124, 126, 1);
        assert(isOceanWaveSeedReady());
        oceanWaveSeedReady = false;
        install(installLeafWind, 127, 128, 1);
        assert(isLeafWindReady());
        assert(!mprotect(image, sizeof(image), PROT_READ | PROT_WRITE | PROT_EXEC));
        behaviour();
        leafBehaviour();
    }
}
'''


def source(path):
    lines = (root / path).read_text().splitlines()
    return '\n'.join(line for line in lines if not line.startswith('#include'))


table = source('src/compat/PatchSites.cpp')
program = program.replace('TABLE', table).replace('CALLS', source('src/devgui/settings/CallHooks.cpp'))
program = '#include <sys/mman.h>\n' + program.replace('alignas(8) unsigned char image', 'alignas(4096) unsigned char image')
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'test'
    subprocess.run(['clang++', '-std=c++20', '-I', str(root / 'include'), '-x', 'c++', '-', '-o', str(exe)],
                   input=program, text=True, check=True)
    subprocess.run([exe], check=True)
print('PASS: call hooks check every word, undo a failed write and keep the original behaviour')
