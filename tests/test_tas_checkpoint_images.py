"""Check both entry hooks and the new save imports against local game images."""
from pathlib import Path
from struct import unpack_from

root = Path(__file__).resolve().parents[1]
source = (root / "src/smo-tas/Checkpoint.cpp").read_text()
old, new = (root / "syms/rewind.sym").read_text().split("@smo:130")
imports = dict(line.split(" = ") for line in new.splitlines() if line)
assert list(imports) == [line for line in old.splitlines() if line.startswith("_Z")]
# In the same order as the symbol file. 100 offsets come from RedStar's dynsym.
starts = [
    (0x5184a0, 0x4c2ef0, 0xf81b0ff9, 0xf81b0ff9),
    (0x518f28, 0x4c3bf0, 0xa9ba6ffc, 0xa9ba6ffc),
    (0x526ae0, 0x4d1960, 0xd101c3ff, 0xd10443ff),
    (0x52f8c0, 0x4db250, 0xa9be4ff4, 0xa9be4ff4),
    (0x52ef70, 0x4da8a0, 0xa9be4ff4, 0xa9be4ff4),
    (0x52b3e8, 0x4d6720, 0xf9401008, 0xf9401008),
    (0x527b10, 0x4d2d30, 0xa9bf7bfd, 0xa9bf7bfd),
    (0x7571a0, 0x960060, 0xa9bd57f6, 0xa9bd57f6),
    (0x757278, 0x9600d0, 0xf81e0ff3, 0xf81e0ff3),
    (0x742ce4, 0x953e80, 0xf81b0ff9, 0xf81b0ff9),
]
assert [int(value, 16) for value in imports.values()] == [entry[1] for entry in starts]
for i, version in enumerate((100, 130)):
    path = root.parent / f"Lunakit/build-hakkun/port130/images/main{version}-flat.bin"
    if not path.exists():
        print("SKIP checkpoint image", version)
        continue
    image = path.read_bytes()

    def word(pc):
        return unpack_from("<I", image, pc)[0]

    for entry in starts:
        assert word(entry[i]) == entry[i+2], hex(entry[i])
    for a, b, symbol in [(0x4c88a4, 0x46ea78, 3), (0x5101e0, 0x4b6094, 5), (0x510474, 0x4b62c8, 5)]:
        site, dest = (a, b)[i], starts[symbol][i]
        assert hex(site) in source and hex(dest) in source
        assert word(site) == 0x94000000 | (((dest - site) // 4) & 0x3ffffff)
    assert b"N12_GLOBAL__N_117StageSceneNrvPlayE\0" in image
    # noPlayDemoWorldWarp sets the first-flight marker before clearing the request.
    start = (0x522bc0, 0x4cdf80)[i]
    assert word(start + 12) == 0x39000008 | ((0x691, 0x689)[i] << 10)
    assert word(start + 16) == 0xb900001f | ((0x9f8, 0xa40)[i] << 8)
