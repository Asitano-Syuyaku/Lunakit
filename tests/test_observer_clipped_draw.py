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
    image = root / f"build-hakkun/port130/images/main{version}-flat.bin"
    if image.exists():
        with image.open("rb") as f:
            f.seek(site)
            assert f.read(4) == word.to_bytes(4, "little")
            f.seek(call)
            assert int.from_bytes(f.read(4), "little") == 0x94000000 | (((add-call)//4) & 0x3ffffff)
            for address, kind in [(add, 2), (remove, 3)]:
                f.seek(address + 12)
                assert int.from_bytes(f.read(4), "little") == (0x321f03e2 if kind == 2 else 0x320007e2)
                f.seek(address + (20 if version == 100 else 16))
                request = 0x892070 if version == 100 else 0x60ea70
                branch = 0x14000000 | (((request - f.tell()) // 4) & 0x3ffffff)
                assert int.from_bytes(f.read(4), "little") == branch
            # LiveActorKit+0x80, director+0x18, registerActor increments holder+4.
            kit, director, register = ((0x91046c, 0x8d72ec, 0x841198) if version == 100
                                       else (0x681eac, 0x65a604, 0x5b8e70))
            for address, words in [(kit, [0xf9404260]), (director, [0xf9400d00]),
                                   (register, [0xb9400688, 0x11000508, 0xb9000688])]:
                f.seek(address)
                assert [int.from_bytes(f.read(4), "little") for _ in words] == words
    else:
        print("SKIP image", version)

with tempfile.TemporaryDirectory() as tmp:
    exe = Path(tmp) / "test"
    subprocess.run(["clang++", "-std=c++20", "-I", root / "include", "-fsanitize=address,undefined", "-x", "c++",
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
    records.update(1, 8, visible, add, remove);
    assert(checks == 1 && a.calls == 1);
    inside = true;
    records.update(1, 8, visible, add, remove);
    assert(extra.calls == -1 && a.calls == 1);
    records.update(64, 8, visible, add, remove);
    assert(checks == 4 && a.calls == 0 && extra.calls == -1);
    records.retain(&a, false); // re-clipped outside before next sweep
    extra.isClipped = false;
    records.update(64, 8, visible, add, remove);
    assert(a.calls == -1 && extra.calls == -1);
    a.isDead = true;
    records.update(64, 8, visible, add, remove);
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
    records.update(4, 8, visible, add, remove);
    records.restore(remove);
    int removed = 0;
    for (auto& actor : pool) removed += actor.calls;
    assert(removed == (n+1)/2);

    // Eight actors in one bucket, then an overflow. A request limit must
    // not lose the other transitions, even on a pass with non-tail erases.
    ObserverCamera::ClipRecords<Actor, 16> bounded;
    Actor many[144];
    Actor* bucket[16][9]{};
    unsigned sizes[16]{}, key = 0;
    for (auto& actor : many) {
        key = ObserverCamera::clipHash(&actor) % 16;
        bucket[key][sizes[key]++] = &actor;
        if (sizes[key] == 9) break;
    }
    auto& same = bucket[key];
    for (unsigned i = 0; i < 8; ++i) assert(bounded.retain(same[i], false));
    assert(!bounded.retain(same[8], false));
    assert(bounded.retain(same[7], false));
    checks = 0;
    bounded.update(64, 2, visible, add, remove);
    assert(checks == 2 && same[0]->calls == -1 && same[1]->calls == -1);
    same[2]->isDead = true;
    bounded.update(64, 2, visible, add, remove);
    assert(checks == 4 && same[7]->calls == -1 && same[3]->calls == -1);
    assert(bounded.retain(same[8], false));
    bounded.update(64, 8, visible, add, remove);
    for (auto* actor : same) assert(actor->calls == (actor->isDead ? 0 : -1));
    bounded.restore(remove);
    for (auto* actor : same) assert(!actor->calls);

    // Real holder/list offsets. A lookup never fetches new list entries.
    struct Info { Actor* mLiveActor; };
    struct List { int capacity, size; const Info** data; };
    struct Holder { int capacity, total; List* lists[4]; };
    Info info[12];
    const Info* data[12];
    for (int i = 0; i < 12; ++i) { info[i] = {&many[i]}; data[i] = &info[i]; }
    List active{12, 3, data}, inactive{12, 1, data+3}, dead{12, 1, data+4}, group{12, 1, data+5};
    Holder first{12, 6, {&active, &inactive, &dead, &group}};
    ObserverCamera::SphereIndex<Info, 1> index; // deliberately overfill one bucket
    index.advance(&first, 2);
    assert(index.owns(&first) && index.find(many) == info && index.find(many+1) == info+1);
    for (int i = 0; i < 10000; ++i) assert(!index.find(many+2) && !index.find(&extra));
    index.advance(&first, 2);
    assert(index.find(many+3) && !index.find(many+4));
    index.advance(&first, 2);
    assert(index.find(many+4) && index.find(many+5));
    group.data = data+6;
    index.advance(&first, 64);
    assert(!index.find(many+6)); // no new registration
    first.total = 12;
    group.size = 6;
    index.advance(&first, 1);
    assert(!index.find(many+6));
    index.advance(&first, 64);
    assert(index.find(many+6) && index.find(many+7) && !index.find(many+8));
    Holder second{12, 6, {nullptr, &group, nullptr, nullptr}};
    index.advance(&second, 1);
    assert(!index.owns(&first) && !index.find(many) && index.find(many+6) && !index.find(many+7));
    group.size = 1; // list shrinks between passes
    index.advance(&second, 64);
    assert(!index.find(many+7));
    index.clear();
    assert(!index.owns(&second) && !index.find(many+6));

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
