import pathlib
import subprocess
import tempfile

root = pathlib.Path(__file__).resolve().parents[1]
with tempfile.TemporaryDirectory() as directory:
    exe = pathlib.Path(directory) / "rewind"
    subprocess.run(["c++", "-std=c++17", "-I", str(root / "include"), "-x", "c++", "-", "-o", str(exe)],
                   check=True, text=True, input=r"""
#include <cassert>
#include "smo-tas/Rewind.h"
using namespace rewindTas;
static_assert(back(0, 60)==0 && back(59,60)==0 && back(60,60)==0);
static_assert(back(301,300)==1 && back(700,60)==640);
int main() {
    History<int> h;
    for(int i=0;i<60;i++) h.push(i);
    assert(!h.rewindSecond());
    h.push(60);
    assert(*h.rewindSecond()==0);
    for(int i=1;i<=905;i++) h.push(i);
    assert(h.count==300);
    for(int i=1;i<=4;i++) assert(*h.rewindSecond()==905-60*i);
    assert(!h.rewindSecond());
    for(int i=1;i<=60;i++) h.push(-i);
    assert(*h.rewindSecond()==665);
}
""")
    subprocess.run([str(exe)], check=True)
