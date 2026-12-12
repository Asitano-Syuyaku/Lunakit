#!/usr/bin/env python3
"""Exercise the D installer preflight against simulated main text."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
installer = (root / 'src/custom/Install130.cpp').read_text()
table = (root / 'src/compat/PatchSites.cpp').read_text()
with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    header = folder / 'hk/ro/RoUtil.h'
    header.parent.mkdir(parents=True)
    header.write_text('''
namespace hk::ro {
inline uint32_t words[0x700000 / 4];
struct Module {
    auto text() const {return *this;}
    uintptr_t start() const {return uintptr_t(words);}
    unsigned size() const {return sizeof(words);}
};
inline Module module;
inline auto getMainModule(){return &module;}
}
''')
    source = folder / 'check.cpp'
    source.write_text('''
#include <cassert>
#include "custom/Install130.h"
#include "custom/Hook130.h"
namespace compat {
GameVersion version = GameVersion::V130;
GameVersion gameVersion(){return version;}
''' + table[table.index('const PatchSite patchSites'):table.index('static bool matches130')] + '''
}
int writes;
namespace lunakit::detail {
bool installServer130(){++writes;return true;}
bool installActor130(){++writes;return true;}
bool installLists130(){++writes;return true;}
bool installDrawer130(){++writes;return true;}
}
''' + installer[installer.index('bool lunakit::installCollisionAndExecute130()'):] + '''
int main(){
    using namespace compat;
    using lunakit::installCollisionAndExecute130;
    auto selected=[](int i){return (3<=i&&i<=14)||(31<=i&&i<=32)||(41<=i&&i<=49);};
    for(int i=3;i<=49;i++){
        if(!selected(i))continue;
        const auto& s=patchSites[i-2];
        auto* p=hk::ro::words+s.offset130/4;
        p[0]=s.original130;
        if(s.kind==Kind::Pair)p[1]=s.secondOriginal;
    }
    version=GameVersion::V100;
    assert(!installCollisionAndExecute130());
    version=GameVersion::V130;
    for(int i=3;i<=49;i++){
        if(!selected(i))continue;
        const auto& s=patchSites[i-2];
        for(int j=0;j<(s.kind==Kind::Pair?2:1);++j){
            auto& word=hk::ro::words[s.offset130/4+j];
            word^=1;
            assert(!installCollisionAndExecute130());
            word^=1;
        }
    }
    assert(writes==0);
    assert(installCollisionAndExecute130()&&writes==4);
}
''')
    exe = folder / 'check'
    subprocess.run(['clang++', '-std=c++20', '-I', tmp, '-I', root / 'include', source, '-o', exe], check=True)
    subprocess.run([exe], check=True)
print('PASS: collision/execute preflight, including both words at L2:14')
