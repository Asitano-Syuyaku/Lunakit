"""Check both entry hooks and the new save imports against local game images."""
from pathlib import Path
import re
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
fingerprint = source.split("constexpr u32 getU32[] = {", 1)[1].split("}", 1)[0]
get_u32 = tuple(int(value, 16) for value in re.findall(r"0x[0-9a-f]+", fingerprint))
assert len(get_u32) == 11 and "randomOffset = v130 ? 0x96a200 : 0x7620fc;" in source
for i, version in enumerate((100, 130)):
    path = root.parent / f"Lunakit/build-hakkun/port130/images/main{version}-flat.bin"
    if not path.exists():
        print("SKIP checkpoint image", version)
        continue
    image = path.read_bytes()

    def word(pc):
        return unpack_from("<I", image, pc)[0]

    # Trace a full caller chain through an al wrapper, not just the shared
    # getU32 call. The saved LR in the wrapper identifies the consumer.
    rng = (0x7620fc, 0x96a200)[i]
    assert unpack_from("<11I", image, rng) == get_u32
    wrapper = (0x9228a0, 0x692f20)[i]  # al::getRandom(int)
    assert word(wrapper + 4) == 0xa9017bfd and word(wrapper + 8) == 0x910043fd
    for call, target in [
        ((0x9228bc, 0x692f3c)[i], rng),
        ((0x4a4ddc, 0x444e88)[i], wrapper),  # BirdGatheringSpotDirector::execute
        ((0xa98b54, 0x76e59c)[i], wrapper),  # SeRequest::setNew
        ((0xa98b88, 0x76e5c8)[i], wrapper),
    ]:
        assert word(call) == 0x94000000 | ((target - call) // 4 & 0x3ffffff), hex(call)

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
    # Follow the branches in StageScene::init up to the hook, including the
    # out-of-line heap checks. No returning path may bypass startStage.
    entry, site = ((0x4c861c, 0x4c88a4), (0x46e7a0, 0x46ea78))[i]
    pending, seen = [entry], set()
    while pending:
        pc = pending.pop()
        if pc in seen:
            continue
        seen.add(pc)
        if pc == site:
            continue
        assert entry <= pc < entry + 0x4000, hex(pc)
        insn = word(pc)
        assert insn & 0xfffffc1f not in (0xd61f0000, 0xd65f0000), hex(pc)  # br, ret
        if insn & 0xfc000000 == 0x14000000:  # b
            offset, width = insn, 26
        else:
            pending.append(pc + 4)
            if insn & 0xff000010 == 0x54000000 or insn & 0x7e000000 == 0x34000000:  # b.cond, cbz/cbnz
                offset, width = insn >> 5, 19
            elif insn & 0x7e000000 == 0x36000000:  # tbz/tbnz
                offset, width = insn >> 5, 14
            else:
                continue
        sign = 1 << (width - 1)
        pending.append(pc + 4 * ((offset & (sign - 1)) - (offset & sign)))
    assert site in seen
    assert b"N12_GLOBAL__N_125TitleMenuSceneNrvLoadWaitE\0" in image

    # Native save writer arena size is 2 MiB in both GameDataHolder constructors.
    assert word((0x52d2e4, 0x4d8a44)[i]) == 0x320b03e0
    # tryWriteByByaml: addBool("IsPlayDemoOpening", file[0x5f8]).
    pc = (0x527610, 0x4d24ac)[i]
    assert word(pc) == 0x3957e282  # ldrb w2, [x20, #0x5f8]
    adrp, add = word(pc + 4), word(pc + 8)
    assert adrp & 0x9f00001f == 0x90000001 and add & 0xffc003ff == 0x91000021
    pages = ((adrp >> 5 & 0x7ffff) << 2) | (adrp >> 29 & 3)
    key = ((pc + 4) & ~4095) + (pages << 12) + (add >> 10 & 4095)
    assert image.startswith(b"IsPlayDemoOpening\0", key)
    add_bool = (0xa302c0, 0x7b79d0)[i]
    assert word(pc + 16) == 0x94000000 | ((add_bool - pc - 16) // 4)
    # GameDataHolder::resetScenarioStartCamera starts with `ldr x8, [x0, #played]`;
    # the checkpoint keeps and restores those runtime bytes (Layout).
    played = (0xd8, 0xe8)[i]
    assert word((0x52fd58, 0x4db700)[i]) == 0xf9400008 | ((played // 8) << 10)
    layout = (root / "include/compat/Layout.h").read_text()
    assert f".GameDataHolder_mScenarioCameraPlayed = v130 ? {hex(0xe8)}u : {hex(0xd8)}u" in layout
