"""Run the settings installers against a simulated 1.3.0 image."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]


def function(path, signature):
    text = (root / path).read_text()
    start = text.index(signature)
    return text[start:text.index('\n}', start) + 2]


settings = function('src/devgui/settings/SettingsHooks.cpp', 'bool installSettingsHooks130()')
demo = function('src/devgui/settings/DemoSettingsHooks.cpp', 'bool installDemoSettings130()')
check = function('include/custom/Hook130.h', 'inline bool checkSites(')
table = (root / 'src/compat/PatchSites.cpp').read_text()
sites = table[table.index('const PatchSite patchSites'):table.index('\n};') + 3]
hooks = re.findall(r'hookAt\(\d+, (\w+)\)', demo + settings)
assert len(set(hooks)) == 14
program = r'''
#include "compat/PatchSites.h"
#include <cassert>
#include <cstring>

alignas(8) unsigned char image[0x1000000];
uintptr_t LoadCurrentFilePatch = uintptr_t(image) + 128;
uintptr_t moonTextOffset;
int installs;
namespace hk::ro {
struct Module {
    Module text() const { return {}; }
    Module range() const { return {}; }
    uintptr_t start() const { return uintptr_t(image); }
    unsigned size() const { return sizeof(image); }
} module;
Module* getMainModule() { return &module; }
}
namespace edit { void selectLayout() {} }
namespace compat {
GameVersion version;
GameVersion gameVersion() { return version; }
namespace v130 { void clearCapJumpAndWallAirLimit() {} void powerIn() {} }
bool applyPatch130(unsigned line, uintptr_t target, GameVersion) {
    return line == 30 && target == LoadCurrentFilePatch && ++installs == 15;
}
''' + sites + r'''
}
void (*clearLimits)();
void (*power)();
namespace lunakit::detail {
bool hookAt(int line, int) { return ++installs == line - (line < 20 ? 14 : 15); }
''' + check + '\n}\nint ' + ', '.join(hooks) + ';\n' + demo + '\n' + settings + r'''
int main() {
    using namespace compat;
    auto word = [](int i) -> uint32_t& {
        return *reinterpret_cast<uint32_t*>(image + patchSites[i-2].offset130);
    };
    for (int i = 15; i <= 30; ++i)
        if (i != 20) word(i) = patchSites[i-2].original130;
    auto* text = image + patchSites[18].offset130;
    memcpy(text, moonRefreshOriginal, sizeof(moonRefreshOriginal));
    version = GameVersion::V100;
    assert(!installSettingsHooks130() && !installs);
    version = GameVersion::V130;
    for (int i = 15; i <= 30; ++i) {
        auto& byte = image[patchSites[i-2].offset130];
        byte ^= 1;
        assert(!installSettingsHooks130() && !installs);
        byte ^= 1;
    }
    text[23] = 1;
    assert(!installSettingsHooks130() && !installs);
    text[23] = 0;
    assert(installSettingsHooks130() && installs == 15);
    assert(moonTextOffset == patchSites[18].offset130);
    assert(clearLimits == v130::clearCapJumpAndWallAirLimit && power == v130::powerIn);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / 'test'
    subprocess.run(['clang++', '-std=c++20', '-I', str(root / 'include'), '-x', 'c++', '-',
                    '-o', str(exe)], input=program, text=True, check=True)
    subprocess.run([exe], check=True)
print('PASS: settings and demo installer rejects each mismatch before any hook')
