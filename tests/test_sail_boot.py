"""Replay the linked imports through both sail resolvers, mocking only the target environment."""
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

from elftools.elf.elffile import ELFFile

root = Path(__file__).resolve().parents[1]
source = Path("hakkun/src/hk/sail/detail.cpp")
with (root / "build/smo-lunakit.nss").open("rb") as stream:
    elf = ELFFile(stream)
    symbols = list(elf.get_section_by_name(".dynsym").iter_symbols())
    imports = [symbols[r["r_info_sym"]].name for section in (".rela.plt", ".rela.dyn")
               for r in elf.get_section_by_name(section).iter_relocations() if symbols[r["r_info_sym"]]["st_name"]]
    db = elf.get_section_by_name(".saildb")
    table = elf.get_section_by_name(".symtab")

    def offset(name):
        return table.get_symbol_by_name(name)[0]["st_value"] - db["sh_addr"]

    count, = struct.unpack_from("<Q", db.data(), offset("_ZN2hk4sail11gNumSymbolsE"))
    records = db.data()[offset("_ZN2hk4sail8gSymbolsE"):]

driver = r'''
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include "hk/types.h"
#define HK_ABORT(...) throw 1
#define HK_ABORT_UNLESS(test, ...) do { if (!(test)) HK_ABORT(); } while (0)
#define HK_ASSERT assert
int misses, dynamicHits, version;
bool missing;
namespace hk::diag {
    void logLine(const char* format, ...) {
        if (strstr(format, "Immediate_WrongVersion")) ++misses;
    }
}
namespace hk::ro {
    constexpr size cBuildIdSize = 16;
    struct RoModule {
        int mVersionIndex;
        char mVersionName[9];
        u32 mVersionNameHash;
        int getVersionIndex() const { return version; }
        const char* getVersionName() const { return ""; }
        const char* getModuleName() const { return ""; }
        const u8* getBuildId() const { return nullptr; }
        struct Range {
            ptr start() const { return 0x80004000; }
            size_t size() const { return 0; }
        };
        Range text() const { return {}; }
        Range data() const { return {}; }
        Range rodata() const { return {}; }
        Range range() const { return {}; }
    } game;
    int getNumModules() { return 1; }
    RoModule* getModuleByIndex(int) { return &game; }
    ptr lookupSymbol(u64, u32, u32 murmur) {
        ++dynamicHits;
        return missing ? 0 : 0x100000000ULL + murmur;
    }
}
#include "hakkun/src/hk/sail/detail.cpp"
namespace hk::sail {
    const size gNumSymbols = NUM_SYMBOLS;
    ro::RoModule* gModules[16];
    const size gNumModules = 0;
    const uint32_t gVersions[] = {0};
}
// The real DB includes mutable caches and relative offsets to candidate lists.
asm(".pushsection .data\n.balign 8\n_ZN2hk4sail8gSymbolsE:\n.incbin \"records.bin\"\n.popsection");
int main(int argc, char** argv) {
    using namespace hk::sail;
    version = atoi(argv[1]);
    for (auto& module : gModules) module = &hk::ro::game;
    missing = argc > 2;
    char name[1024];
    while (scanf("%1023s", name) == 1) {
        try {
            const auto addr = lookupSymbolFromDb(name);
            assert(addr && !missing);
            printf("%lx\n", (unsigned long)addr);
        } catch (int) {
            assert(missing);
            return 0;
        }
    }
    assert(!missing);
    fprintf(stderr, "%d %d\n", dynamicHits, misses);
}
'''

with tempfile.TemporaryDirectory() as temp:
    work = Path(temp)
    (work / "records.bin").write_bytes(records)
    (work / "test.cpp").write_text(driver)
    for header in ("diag/diag", "hook/InstrUtil", "ro/RoModule", "ro/RoUtil"):
        path = work / "hk" / (header + ".h")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.touch()
    (work / source).parent.mkdir(parents=True)
    shutil.copyfile(root / "sys" / source, work / source)
    results = {}
    for mode in ("original", "patched"):
        if mode == "patched":
            subprocess.run(["git", "apply", "--no-index", root / "tools/patches/hakkun-sail-candidates.patch"],
                           cwd=work, check=True)
        subprocess.run(["clang++", "-std=c++23", "-Wno-unknown-warning-option", "-Wno-invalid-offsetof", "-I.", "-I",
                        root / "sys/hakkun/include", "-I", root / "sys/hakkun/core/include",
                        f"-DNUM_SYMBOLS={count}", "test.cpp", "-o", mode], cwd=work, check=True)
        for idx in (0, 4):
            run = subprocess.run([work / mode, str(idx)], input="\n".join(imports), text=True,
                                 capture_output=True, check=True)
            hits, misses = map(int, run.stderr.split())
            assert len(run.stdout.splitlines()) == len(imports)
            results[mode, idx] = (run.stdout, hits)
            assert (misses > 0) == (mode == "original" and idx == 0)
            print(f"sail {mode} idx={idx}: {len(imports)} relocations, {hits} dynamic, {misses} version misses logged")
        # Exhausting a multiple-candidate symbol must still abort.
        subprocess.run([work / mode, "0", "missing"], input="_ZN10GameSystem4initEv", text=True, check=True)
    for idx in (0, 4):
        assert results["original", idx] == results["patched", idx]
