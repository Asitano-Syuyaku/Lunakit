"""Check H2 sail references and run the seed provider against simulated states."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
for file, name, offsets in [
    ('redirects', '$initMarioModelCommon', {100: 0x444028, 130: 0x3e67d0}),
    ('static', 'GrowPlantSeedNrvWait', {130: 0x1245b58}),
    ('static', 'GrowPlantSeedNrvWaitWater', {130: 0x1245b78}),
]:
    symbols = (root / f'syms/{file}.sym').read_text()
    for version, offset in offsets.items():
        section = symbols.split(f'@smo:{version}\n')[1].split('@')[0]
        value = re.search(rf'^{re.escape(name)}\s*=\s*(0x\w+)', section, re.M)
        assert value and int(value[1], 16) == offset, (version, name)

program = r'''
#include <cassert>
#include <cstring>
#include <initializer_list>
int version, lookups;
bool bounce;
namespace compat { bool isV130() { return version == 130; } }
namespace hk::ro {
struct Module { bool isVersion(const char*) { return version == 120; } } module;
Module* getMainModule() { return &module; }
}
namespace al { struct Nerve {} land, water; }
struct Wait { bool connected; bool isConnecting() { return connected; } };
struct GrowPlantSeed { int mTrampleCooldown; Wait *mWait, *mWaitWater; al::Nerve* active; };
namespace al {
bool isNerve(GrowPlantSeed* seed, const Nerve* n) { return seed->active == n; }
}
namespace NrvHelper {
template<int N> struct Name { char text[N]; constexpr Name(const char (&s)[N]) {
    for(int i=0;i<N;i++) text[i]=s[i];
}};
template<Name n> auto getNerveSym() {
    ++lookups;
    return !strcmp(n.text,"GrowPlantSeedNrvWait") ? &al::land : &al::water;
}
}
namespace ImGui { void Text(const char*, const char* s) { bounce = !strcmp(s,"True"); } }
struct InfoProviderActor {
    using Key = GrowPlantSeed;
    Key* key;
    InfoProviderActor(Key* k):key(k){}
    template<class T> T* getKey() { return key; }
    virtual void displayImpl() {}
};
'''
for path in ('include/info/InfoProviderGrowSeed.h', 'src/info/InfoProviderGrowSeed.cpp'):
    program += re.sub(r'^#.*', '', (root / path).read_text(), flags=re.M)
program += r'''
struct Provider : InfoProviderGrowPlantSeed {
    using InfoProviderGrowPlantSeed::InfoProviderGrowPlantSeed;
    using InfoProviderGrowPlantSeed::displayImpl;
};
int main() {
    for(int v : {100,120,130}) {
        version=v;
        lookups=0;
        Wait land{}, water{};
        GrowPlantSeed seed{0,&land,&water,nullptr};
        Provider p(&seed);
        for(auto active : {&al::land,&al::water,(al::Nerve*)nullptr})
            for(int flags=0;flags<8;flags++) {
                seed.active=active;
                land.connected=flags&1;
                water.connected=flags&2;
                seed.mTrampleCooldown=flags&4;
                p.displayImpl();
                assert(bounce == (!(flags&4) && ((land.connected && (v==100 || active==&al::land)) ||
                                                 (water.connected && (v==100 || active==&al::water)))));
            }
        assert(lookups==(v==100 ? 0 : 2));
    }
}
'''
with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / 'seed'
    subprocess.run(['c++', '-std=c++20', '-x', 'c++', '-', '-o', binary],
                   input=program, text=True, check=True)
    subprocess.run([binary], check=True)
