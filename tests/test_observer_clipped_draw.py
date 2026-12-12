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
    call, add = [int(x, 16) for x in re.search(rf"add{version}{{([^}}]+)}}", header)[1].split(",")]
    assert (call, add) == ((0x90dc9c, 0x893a54) if version == 100 else (0x67fa04, 0x6108e0))
    image = root.parent / f"Lunakit/build-hakkun/port130/images/main{version}-flat.bin"
    if image.exists():
        with image.open("rb") as f:
            f.seek(site)
            assert f.read(4) == word.to_bytes(4, "little")
            f.seek(call)
            assert int.from_bytes(f.read(4), "little") == 0x94000000 | (((add-call)//4) & 0x3ffffff)
            for address, kind in [(add, 2), (remove, 3)]:
                f.seek(address + 12)
                assert int.from_bytes(f.read(4), "little") == (0x321f03e2 if kind == 2 else 0x320007e2)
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
    assert(records.retain(&a, true) && records.retain(&b, true));
    assert(records.retain(&c, true) && records.retain(&d, true));
    assert(records.retain(&a, true) && !records.retain(&extra, true));
    b.isClipped = false;
    c.isDead = d.isModelHidden = true;
    auto remove = [](Actor* actor) { ++actor->calls; };
    records.restore(remove);
    records.restore(remove);
    assert(a.calls == 1 && !b.calls && !c.calls && !d.calls);
    assert(records.retain(&extra, true));
    records.clear();
    records.restore(remove);
    assert(!extra.calls);

    auto add = [](Actor* actor) { --actor->calls; };
    int checks = 0;
    bool inside = false;
    auto visible = [&](Actor*) { ++checks; return inside; };
    a.calls = 0;
    records.retain(&a, true);
    records.retain(&extra, false);
    records.update(1, visible, add, remove);
    assert(checks == 1 && a.calls == 1);
    inside = true;
    records.update(1, visible, add, remove);
    assert(extra.calls == -1 && a.calls == 1);
    records.update(64, visible, add, remove);
    assert(checks == 4 && a.calls == 0 && extra.calls == -1);
    records.retain(&a, false); // re-clipped outside before next sweep
    extra.isClipped = false;
    records.update(64, visible, add, remove);
    assert(a.calls == -1 && extra.calls == -1);
    a.isDead = true;
    records.update(64, visible, add, remove);
    records.restore(remove);
    assert(a.calls == -1 && extra.calls == -1);

    // Force one hash chain and delete non-tail entries.
    Actor pool[16];
    int n = 0;
    for (auto& actor : pool) {
        if (ObserverCamera::clipHash(&actor) % 4 != ObserverCamera::clipHash(pool) % 4) continue;
        actor.isDead = n++ % 2;
        assert(records.retain(&actor, true));
        if (n == 4) break;
    }
    records.update(4, visible, add, remove);
    records.restore(remove);
    int removed = 0;
    for (auto& actor : pool) removed += actor.calls;
    assert(removed == (n+1)/2);

    ObserverCamera::ClipFrustum frustum;
    float view[3][4] = {{1,0,0,-10},{0,1,0,0},{0,0,1,0}};
    float projection[4][4] = {{1,0,0,0},{0,1,0,0},{0,0,-1.25f,-2.25f},{0,0,-1,0}};
    assert(frustum.build(view, projection));
    assert(frustum.intersects(10,0,-4,0));
    assert(frustum.intersects(15,0,-4,0.8f));
    assert(!frustum.intersects(15,0,-4,0.6f));
    assert(!frustum.intersects(10,-6,-4,1));
    assert(!frustum.intersects(10,0,0,0.9f));
    assert(!frustum.intersects(10,0,-11,1));
    projection[2][2] = -1;
    assert(!frustum.build(view, projection));
}
""")
    subprocess.run([exe], check=True)
