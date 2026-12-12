from pathlib import Path
from runpy import run_path

compare = run_path(str(Path(__file__).resolve().parents[1] / "tools/compare_tas_determinism.py"))["compare"]
first = "0 1 " + "00000000 " * 10 + "abc 0\n"
last = "1" + first[1:-2] + "1\n"
trace = [first, last]
assert compare(trace, trace) == 2
pad = last.replace("abc ", "abc " + "00000000 " * 40)
assert compare([pad], [pad]) == 1
for a, b, message in [
    ([pad], [last], "different trace formats"),
    ([pad], [pad.replace("abc 00000000 00000000", "abc 00000000 00000002")], "p1_trigger"),
    ([pad], [pad[:-11] + "00000001 1\n"], "p2_right_gz"),
    ([], [], "incomplete"),
    ([first], [first], "incomplete"),
    (trace, [first], "early"),
    (trace, [first, last.strip()], "invalid"),
    (trace, [first.replace("00000000", "80000000"), first], "frame 0, x"),
    (trace, [first, last.replace("abc", "def")], "frame 1, nerve"),
    (trace, [first, last.replace("00000000 abc", "12345678 abc")], "rng3"),
]:
    try:
        compare(a, b)
    except ValueError as e:
        assert message in str(e), e
    else:
        raise AssertionError(message)

# Recover the GlobalRandom GOT load in al::getRandom(int) from each local image.
root = Path(__file__).resolve().parents[1]
source = (root / "include/smo-tas/TasRandom.h").read_text()
for version, function in [(100, 0x9228a0), (130, 0x692f20)]:
    image = root.parent / f"Lunakit/build-hakkun/port130/images/main{version}-flat.bin"
    if not image.exists():
        print("SKIP RNG image", version)
        continue
    with image.open("rb") as f:
        pc = function + 12
        f.seek(pc)
        adrp, load, _, deref = [int.from_bytes(f.read(4), "little") for _ in range(4)]
    assert adrp & 0x9f00001f == 0x90000008  # adrp x8, positive page delta
    assert load & 0xffc003ff == 0xf9400108  # ldr x8, [x8, #offset]
    assert deref == 0xf9400100  # ldr x0, [x8]
    pages = ((adrp >> 5 & 0x7ffff) << 2) | (adrp >> 29 & 3)
    slot = (pc & ~4095) + (pages << 12) + ((load >> 10 & 4095) << 3)
    assert hex(slot) in source
