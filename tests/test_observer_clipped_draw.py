from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
header = (root / "include/camera/ObserverClippedDraw.h").read_text()
for version, offset, target in [(100, 0x90db6c, 0x893a84), (130, 0x67f8d4, 0x610920)]:
    entry = re.search(rf"clip{version}{{([^}}]+)}}", header)
    site, word, remove = [int(x, 16) for x in entry[1].split(",")]
    assert (site, remove) == (offset, target)
    assert word == 0x94000000 | (((target - site) // 4) & 0x3ffffff)
    image = root.parent / f"Lunakit/build-hakkun/port130/images/main{version}-flat.bin"
    if image.exists():
        with image.open("rb") as f:
            f.seek(site)
            assert f.read(4) == word.to_bytes(4, "little")
    else:
        print("SKIP image", version)

with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "test"
    subprocess.run(["clang++", "-std=c++20", "-I", root / "include", "-x", "c++",
                    "-", "-o", exe], check=True, text=True, input=r"""
#include "camera/ObserverClippedDraw.h"
#include <cassert>
struct Actor {
    bool isClipped = true, isDead = false, isModelHidden = false;
    int calls = 0;
    Actor* getFlags() { return this; }
};
int main() {
    ObserverCamera::ClipRecords<Actor, 4> records;
    Actor a, b, c, d, extra;
    assert(records.retain(&a) && records.retain(&b));
    assert(records.retain(&c) && records.retain(&d));
    assert(records.retain(&a) && !records.retain(&extra));
    b.isClipped = false;
    c.isDead = d.isModelHidden = true;
    auto remove = [](Actor* actor) { ++actor->calls; };
    records.restore(remove);
    records.restore(remove);
    assert(a.calls == 1 && !b.calls && !c.calls && !d.calls);
    assert(records.retain(&extra));
    records.clear();
    records.restore(remove);
    assert(!extra.calls);
}
""")
    subprocess.run([exe], check=True)
