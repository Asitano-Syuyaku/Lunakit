"""Exercise the actual boot installer with a simulated text segment and hooks."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
stas = (root / 'src/smo-tas/STAS.cpp').read_text()
tools = (root / 'src/devgui/windows/WindowTASTools.cpp').read_text()

def body(source, signature):
    start = source.index(signature)
    return source[start:source.index('\n}', start) + 2]

code = r'''
#include <cassert>
#include <cstdint>
#include <initializer_list>
uint32_t words[68];
int attempts, active, failAt;
void isPatternReverse() {}
void getMofumofuTarget() {}
namespace compat {
enum class Kind { Branch };
struct Site { Kind kind; unsigned offset130, original130; } patchSites[68];
bool enabled;
bool isV130() { return enabled; }
int layout130;
namespace v130 { void getAddonByOrder() {} }
}
namespace TasController { void (*getAddonByOrder)(); }
int* sTasLayout;
struct STAS { static bool installHooks130(); };
namespace hk::ro {
struct Module {
    Module text() const { return {}; }
    uintptr_t start() const { return reinterpret_cast<uintptr_t>(words); }
    unsigned size() const { return sizeof(words); }
} module;
Module* getMainModule() { return &module; }
}
namespace hk::hook {
int makeBL(uintptr_t,uintptr_t) { return 1; }
struct HookOneInstr {
    bool on=false;
    HookOneInstr& installAtOffset(const hk::ro::Module*, unsigned, int=0) {
        assert(!on);
        on = ++attempts != failAt;
        active += on;
        return *this;
    }
    bool failed() const { return !on; }
    void uninstall() { assert(on); on=false; --active; }
};
}
hk::hook::HookOneInstr inputHookCont,inputHookAccel,inputHookGyro,getPlayerViewMtxHook;
'''
code += body(tools, 'bool installTasTools130() {')
code += body(stas, 'bool STAS::installHooks130() {')
code += r'''
int main() {
    for (unsigned i=0;i<68;i++) {
        compat::patchSites[i]={compat::Kind::Branch,4*i,i};
        words[i]=i;
    }
    assert(!STAS::installHooks130());
    compat::enabled=true;
    for (int line : {38,39,40,63,64,65}) {
        words[line-2]++;
        assert(!STAS::installHooks130() && !attempts);
        words[line-2]--;
    }
    for (failAt=1;failAt<=6;failAt++) {
        attempts=0;
        assert(!STAS::installHooks130() && attempts==failAt && !active && !sTasLayout && !TasController::getAddonByOrder);
    }
    attempts=0;
    assert(STAS::installHooks130() && active==6);
    assert(sTasLayout==&compat::layout130 && TasController::getAddonByOrder==compat::v130::getAddonByOrder);
}
'''
with tempfile.TemporaryDirectory() as d:
    exe = Path(d) / 'test'
    subprocess.run(['g++', '-falign-functions=4', '-std=c++17', '-x', 'c++', '-', '-o', exe], input=code, text=True, check=True)
    subprocess.run([exe], check=True)
