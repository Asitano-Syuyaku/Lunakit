#!/usr/bin/env python3
"""Run the boot decision and V130 hook checks with host-side Hakkun doubles."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
versions = (root / 'config/VersionList.sym').read_text().split('@smo = RedStar.nss')[1].split('@')[0]
ids = {}
for version in ('100', '130'):
    value, = re.findall(rf'^{version} = ([0-9a-f]{{32}})$', versions, re.M)
    ids[version] = ','.join(map(str, bytes.fromhex(value)))

old, new = (root / 'syms/main.sym').read_text().split('@smo:130')
symbols = {}
for line in new.splitlines():
    line = line.partition('//')[0].strip()
    if line:
        name, address = line.split(' = ')
        assert name in old.split() and name not in symbols, name
        symbols[name] = int(address, 16)
assert len(symbols) == 445 and sum(bool(addr) for addr in symbols.values()) == 399
assert symbols['_ZN10GameSystem4initEv'] == 0x4e1720
# Added after the first 439: STAS substage warps, the teleport through walls and its camera,
# and the facing of a teleported capture.
assert symbols['_ZNK9WorldList32tryFindWorldIndexByMainStageNameEPKc'] == 0x4ec410
assert symbols['_ZNK9WorldList28tryFindWorldIndexByStageNameEPKc'] == 0x4ec490
assert symbols['_ZN2rs14resetCollisionEP19IUsePlayerCollision'] == 0x50a1e0
assert symbols['_ZN2al28requestCancelCameraInterpoleEPKNS_10IUseCameraEi'] == 0x5b67b0
assert symbols['_ZN2al8setFrontEPNS_9LiveActorERKN4sead7Vector3IfEE'] == 0x66e0c0
assert symbols['_ZN2al8calcQuatEPN4sead4QuatIfEEPKNS_9LiveActorE'] == 0x66db50

main = (root / 'src/main.cpp').read_text()
# Cross-check the shared callbacks against the audited V130 sites and sail.
sites = (root / 'src/compat/PatchSites.cpp').read_text()
for name in ('CreateFileDeviceMgr', 'RedirectFileDevice', 'FileLoaderLoadArc',
             'FileLoaderIsExistFile', 'FileLoaderIsExistArchive', 'RunTasHook',
             'RunTasHookScene', 'SceneEndInitHook', 'DrawMainHook'):
    symbol, = re.findall(rf'\b{name}\.installAtSym<"([^"]+)"', main)
    site, = (line for line in sites.splitlines() if line.endswith(' ' + name))
    offset, word = re.findall(r'0x[0-9a-f]+', site)[2:4]
    assert int(offset, 16) == symbols[symbol]
    assert re.search(r'installChecked130\(\{"[^"]+", ' + offset + ', ' + word +
                     r',\s+\[\] \{ return hk::util::lookupSymbol<"' + symbol +
                     r'">\(\); \},\s+\[\]\(uintptr_t p\) \{ return !' + name +
                     r'\.installAtPtr\(p\)', main), name
boot = main[main.index('constexpr char bootPath'):main.index('    GameSystemInit.installAtSym')]
# Exercise the real checks and callbacks without the target GPU and heap.
boot = boot[:boot.index('HkTrampoline UpdateLunaKit130')] + r"""
int common, gui;
struct STAS { static void logMailbox() {} };
bool ready;
void installAllocFailedLogger() {}
bool initCommon130(InitTimes& times) { ++common; times.heap = 123; return ready; }
void installGui130() { ++gui; }
HkTrampoline ReplaceSeadPrint = [](TrampolineStatic(), GameSystem*) {};
auto CreateFileDeviceMgr = ReplaceSeadPrint, RedirectFileDevice = ReplaceSeadPrint;
auto FileLoaderLoadArc = ReplaceSeadPrint, FileLoaderIsExistFile = ReplaceSeadPrint;
auto FileLoaderIsExistArchive = ReplaceSeadPrint;
""" + boot[boot.index('HkTrampoline GameSystemInit130'):]
assert main.count('compat::detectGameVersion()') == 1
mock = r'''
#pragma once
#include <cassert>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <string>
inline std::string debug, disk;
inline int mounts, opens, closes, writes;
inline bool opened, failOpen, failWrite;
namespace hk::svc {
    inline void OutputDebugString(const char* msg, size_t size) { debug.append(msg, size); }
    inline uint64_t getSystemTick() { static uint64_t tick; return tick += 192; }
    inline uint64_t getSystemTickFrequency() { return 19200000; }
}
namespace nn::fs {
    struct Result {
        int error = 0;
        int GetInnerValueForDebug() const { return error; }
        bool failed() const { return error; }
    };
    struct FileHandle {};
    enum { OpenMode_Write=2, OpenMode_Append=4, WriteOptionFlag_Flush=1 };
    struct WriteOption { static int CreateOption(int flag) { return flag; } };
    inline void MountSdCardForDebug(const char* name) { if (strcmp(name,"sd")) ++mounts; }
    inline void CreateDirectory(const char*) {}
    inline void DeleteFile(const char*) {}
    inline Result CreateFile(const char*, int) { disk.clear(); return {}; }
    inline Result OpenFile(FileHandle*, const char*, int mode) {
        assert(!opened && mode == (OpenMode_Write | OpenMode_Append));
        ++opens;
        opened = !failOpen;
        return {failOpen};
    }
    inline Result WriteFile(FileHandle, size_t offset, const char* data, size_t size, int flags) {
        assert(opened && offset == disk.size() && flags == WriteOptionFlag_Flush);
        ++writes;
        if (failWrite) return {1};
        disk.append(data, size);
        return {};
    }
    inline void CloseFile(FileHandle) { assert(opened); opened = false; ++closes; }
}
struct Range {
    uintptr_t base, length;
    uintptr_t start() const { return base; }
    uintptr_t size() const { return length; }
    uintptr_t end() const { return base + length; }
};
struct Module {
    const char* version;
    const uint8_t* id;
    Range code;
    const char* getVersionName() const { return version; }
    bool isVersion(const char* v) const { return !strcmp(version,v); }
    int getVersionIndex() const { return version ? 0 : -1; }
    const uint8_t* getBuildId() const { return id; }
    Range text() const { return code; }
};
inline uint32_t word = 0xd10303ff;
inline uintptr_t address = uintptr_t(&word), resolved = address;
inline Module game{}, self{nullptr,nullptr,{address+4096,4096}};
inline Module* module = &game;
namespace hk::ro {
    inline Module* getSdkModule() { return &game; }
    inline Module* getMainModule() { return module; }
    inline Module* getSelfModule() { return &self; }
}
struct Name { char str[128]{}; constexpr Name(const char* s) {
    for (int i=0; s[i]; ++i) str[i]=s[i];
}};
namespace hk::util {
    template<Name name> uintptr_t lookupSymbol() {
        if (strcmp(name.str,"_ZN10GameSystem4initEv")) return 0;
        return resolved;
    }
}
'''
mock += r"""
namespace FsHelper { inline bool isFileExist(const char*) { return true; } }
namespace hk::gfx {
    struct ImGuiBackendNvn {
        static ImGuiBackendNvn* instance() { assert(false); return nullptr; }
        void installHooks(bool) {}
    };
}
"""
driver = r'''
#include "compat/GameVersion.h"
#include "hk/ro/RoUtil.h"
namespace {
int legacy, installed, calls;
struct GameSystem {};
#define TrampolineStatic() void (*orig)(GameSystem*)
struct HkTrampoline {
    using Callback = void (*)(void (*)(GameSystem*), GameSystem*);
    Callback callback;
    HkTrampoline(auto f) : callback(f) {}
    nn::fs::Result installAtPtr(uintptr_t p) {
        assert(p == address);
        ++installed;
        return {};
    }
};
''' + boot + r'''
    ++legacy;
}
int main(int argc, char**) {
    ready = argc > 1;
    using enum compat::GameVersion;
    const uint8_t a[32] = {ID100}, b[32] = {ID130};
    assert(compat::gameVersion() == Unknown);
    auto run = [](compat::GameVersion expected, int count=0) {
        legacy = installed = calls = 0;
        mounts = opens = closes = writes = 0;
        debug.clear();
        disk.clear();
        hkMain();
        assert(!opened && opens == mounts && closes == opens);
        assert(mounts == (expected != V100));
        assert(debug.empty() == (expected == V100));
        if (expected != V100)
            assert(debug.find(expected == V130 ? "version=1.3.0" : "version=Unknown") != debug.npos);
        if (expected == V130) {
            assert(debug.find("build_id=b424be150a8e7d78701cbe7a439d9ebf00000000000000000000000000000000 ") != debug.npos);
            assert(debug.find("boot us logStart=30 ") != debug.npos);
            assert(writes > opens);
        }
        if (count) {
            assert(debug.find("installed") != debug.npos);
            auto original = [](GameSystem*) {
                assert(!opened && disk == debug);
                assert(debug.find("entered") != debug.npos);
                if (!calls)
                    assert(debug.find("original returned") == debug.npos);
                ++calls;
            };
            GameSystemInit130.callback(original, nullptr);
            assert(debug.find("original returned") != debug.npos);
            assert(debug.find("boot us heap=123 ") != debug.npos && debug.find(" original=10 ") != debug.npos);
            assert(!opened && opens == 3 && closes == opens);
            auto first = debug;
            GameSystemInit130.callback(original, nullptr);
            assert(debug == first);
            assert(common == 1 && gui == int(ready));
        }
        assert(debug == disk);
        assert(compat::gameVersion() == expected);
        assert(legacy == (expected == V100));
        assert(installed == count && calls == 2 * count);
    };
    module = nullptr;
    run(Unknown);
    module = &game;
    game = {"100",a,{address-0x4e1720,0x4e1724}};
    run(V100);
    game.version = "120";
    run(Unknown);
    game.version = "130";
    run(Unknown);
    game.id = nullptr;
    run(Unknown);
    game.id = b;
    game.version = nullptr;
    run(Unknown);
    game.version = "130";
    run(V130,1);
    word ^= 1;
    run(V130);
    word ^= 1;
    resolved += 4;
    run(V130);
    resolved = address;
    game.code.length--;
    run(V130);
    game.code.length++;
    failOpen = true;
    opens = closes = writes = 0;
    debug.clear();
    hkMain();
    assert(!opened && opens == 1 && !writes && !closes && disk.empty());
    assert(debug.find("boot us logStart=") != debug.npos);
    failOpen = false;
    failWrite = true;
    opens = closes = writes = 0;
    debug.clear();
    hkMain();
    assert(!opened && opens == 1 && writes == 1 && closes == 1 && disk.empty());
    assert(debug.find("boot us logStart=") != debug.npos);
    failWrite = false;
    assert(sdkEntry130("sdk", address));
    word = 0xa9be4ffc;
    assert(sdkEntry130("sdk", address));
    game.version = "100";
    assert(!sdkEntry130("sdk", address));
    game.version = "130";
    word = 0x14000000;
    assert(!sdkEntry130("sdk", address));
    word = 0xd10303ff;
    self.code.base += 1u << 27;
    run(V130);
}
'''
with tempfile.TemporaryDirectory() as tmp:
    path = Path(tmp)
    (path / 'hk/ro').mkdir(parents=True)
    (path / 'hk/ro/RoUtil.h').write_text(mock)
    (path / 'test.cpp').write_text(driver.replace('ID100', ids['100']).replace('ID130', ids['130']))
    exe = path / 'test'
    subprocess.run(['c++', '-std=c++20', '-I', path, '-I', root / 'include',
                    root / 'src/compat/GameVersion.cpp', path / 'test.cpp', '-o', exe], check=True)
    subprocess.run([exe], check=True)
    subprocess.run([exe, "ready"], check=True)
print('Game version and boot hook checks passed')
