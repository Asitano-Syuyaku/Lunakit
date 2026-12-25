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
    # ExecuteDirector::execute selects update table zero. Both actor
    # executors call movement (+0x38), calcAnim (+0x40) is later.
    update = (0x8918f8, 0x60e3c4)[i]
    assert word(update - 8) == 0xf9400a68 and word(update - 4) == 0xf9400100
    for call, slot in [((0x893930, 0x610790)[i], 0x10), ((0x897488, 0x6145f0)[i], 0),
                       ((0xa5e7a8, 0x614884)[i], 0x38), ((0xa5e8c4, 0x6149b8)[i], 0x38)]:
        assert word(call - 4) == 0xf9400108 | (slot << 7)
        assert word(call) == 0xd63f0100
    assert word((0xa5e8e0, 0x6149d4)[i]) == 0xf9402108
    # PlayerActorHakoniwa::initPlayer stores the generator at +0x278.
    # Its ctor stores the owner, then new[]s 24 and 16 bytes at +0x40/+0x48.
    assert word((0x41bc3c, 0x3be52c)[i]) == 0xf9013e74
    assert word((0x41f104, 0x3c1bcc)[i]) == (0xf9413e74, 0xf9413e75)[i]
    assert word((0x461418, 0x404220)[i]) == (0xa9000a61, 0xa9000801)[i]
    alloc = (0x461450, 0x404260)[i]
    assert word(alloc) == 0x321d07e0 and word(alloc + 16) == 0xf9002260
    assert word(alloc + 20) == 0x321c03e0 and word(alloc + 28) == 0xf9002660
    # updateAndGenerate reads the old Spine1 quaternion, branches over
    # tryAddRippleRandomBlur at <=20 degrees, then writes the new sample.
    angle = (0x461778, 0x404578)[i]
    assert word(angle - 16) == 0xf9402662  # ldr x2, [x19, #0x48]
    assert word(angle + 8) == 0x1e269001 and word(angle + 16) == 0x5400038d
    assert word(angle + 0x80) == 0xf9402668
    assert word((0x46188c, 0x404644)[i]) == 0xf9402268  # hands
    new_array = (0x72cc38, 0x93e870)[i]
    for call, target in [
        ((0x4c8708, 0x46e894)[i], (0x923994, 0x693b80)[i]),  # initRandomSeedByString before startStage
        ((0x92399c, 0x693b88)[i], (0x815d70, 0x58c690)[i]),  # stage name hash
        (update, (0x893900, 0x610760)[i]),
        ((0x41bc34, 0x3be524)[i], (0x461400, 0x404210)[i]),
        (alloc + 12, new_array),
        (alloc + 24, new_array),
        ((0x41f2a0, 0x3c1d74)[i], (0x4615b0, 0x4043c0)[i]),
        ((0x4615f8, 0x404400)[i], (0x9575f4, 0x6c5880)[i]),  # isExistFluidSurface
        ((0x46170c, 0x40450c)[i], (0x8e0344, 0x6638f0)[i]),  # calcJointQuat
        (angle, (0x927674, 0x696b30)[i]),
        (angle + 0x7c, (0x95809c, 0x6c6320)[i]),
        ((0x9580c8, 0x6c634c)[i], (0x9229d4, 0x693070)[i]),  # getRandomVector
        ((0x922a04, 0x6930a0)[i], rng),
        ((0x922a30, 0x6930cc)[i], rng),
        ((0x922a50, 0x6930ec)[i], rng),
        ((0x90d8b0, 0x67f608)[i], (0x959640, 0x6c7650)[i]),  # NerveKeeper::update
        ((0x37d43c, 0x32be38)[i], (0x95b1f0, 0x6c8d40)[i]),  # Bird::exeWait
        ((0x9597e4, 0x6c7820)[i], (0x9595d4, 0x6c75e0)[i]),
        ((0x3d1ae8, 0x37caf0)[i], (0x9239b8, 0x693bb0)[i]),  # SmallBirdStateWait
        ((0x9239cc, 0x693bc4)[i], rng),
        ((0x90d96c, 0x67f6c4)[i], (0x7ff500, 0x56b090)[i]),  # updatePost
        ((0x7ff644, 0x56b1bc)[i], (0xa3af6c, 0x56c080)[i]),
        ((0xa3afc0, 0x56c0c0)[i], (0xa3a8d0, 0x56b9b0)[i]),
        ((0xa3ad84, 0x56beb0)[i], (0x9e6ce4, 0x762330)[i]),  # requestPlaySe
        ((0x9e738c, 0x762a3c)[i], wrapper),
        ((0x9e7678, 0x7626dc)[i], (0x9e7888, 0x762f30)[i]),
        ((0x9e4ba8, 0x75f134)[i], (0x9ed8f8, 0x769130)[i]),
        ((0xa96f4c, 0x76cc48)[i], (0xa98a80, 0x76e4c0)[i]),
        ((0xa98bb4, 0x76e5f0)[i], (0x922804, 0x692e80)[i]),
        ((0xa98bf0, 0x76e62c)[i], (0x9e2c74, 0x75b910)[i]),
        ((0x9e2cb8, 0x75b954)[i], (0x922850, 0x692ed0)[i]),
        ((0x9e2da8, 0x75ba84)[i], (0x922850, 0x692ed0)[i]),
        ((0x9228bc, 0x692f3c)[i], rng),
        ((0x922820, 0x692e9c)[i], rng),
        ((0x922870, 0x692ef0)[i], rng),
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
    # rs::setShopStatusNone loads GameDataHolder->mSequenceInfo then zeroes +8 (mShopStatus).
    seq_info = (0x258, 0x268)[i]
    assert word((0x50e2ac, 0x4b3db0)[i]) == 0xf9400108 | ((seq_info // 8) << 10)
    assert word((0x50e2b0, 0x4b3db4)[i]) == 0xb900091f  # str wzr, [x8, #8]
    # GameDataFile shop/shine/hint/ShopTalkData offsets verified against tryReadByamlData / tryWriteByByaml.
    if i == 0:
        assert word(0x5192a0) == 0xf9400f88  # tryReadByamlData: ldr x8, [x28, #0x18] (mShopShineNum)
        assert word(0x5192d0) == 0xf9442f88  # tryReadByamlData: ldr x8, [x28, #0x858] (mShineNum)
        assert word(0x5194a0) == 0xf944d388  # tryReadByamlData: ldr x8, [x28, #0x9a0] (mHintList)
        assert word(0x526bbc) == 0xf944d288  # tryWriteByByaml: ldr x8, [x20, #0x9a0] (mHintList)
        assert word(0x526c70) == 0xf9453280  # tryWriteByByaml: ldr x0, [x20, #0xa60] (mShopTalkData)
        assert word(0x526f64) == 0xf9400e88  # tryWriteByByaml: ldr x8, [x20, #0x18] (mShopShineNum)
        assert word(0x53cb5c) == 0xb9403288  # ShopTalkData::write: ldr w8, [x20, #0x30]
        assert word(0x53cb6c) == 0xf9401288  # ShopTalkData::write: ldr x8, [x20, #0x20]
    else:
        assert word(0x4c3f5c) == 0xf9400f88  # tryReadByamlData: ldr x8, [x28, #0x18] (mShopShineNum)
        assert word(0x4c3f8c) == 0xf9445388  # tryReadByamlData: ldr x8, [x28, #0x8a0] (mShineNum)
        assert word(0x4c4178) == 0xf944f788  # tryReadByamlData: ldr x8, [x28, #0x9e8] (mHintList)
        assert word(0x4d1af0) == 0xf9455680  # tryWriteByByaml: ldr x0, [x20, #0xaa8] (mShopTalkData)
        assert word(0x4e918c) == 0xb9403a88  # ShopTalkData::write: ldr w8, [x20, #0x38]
        assert word(0x4e919c) == 0xf9401288  # ShopTalkData::write: ldr x8, [x20, #0x20]
    # setGotShine scans raw HintInfo slots. The public world-local number skips
    # locked moon-rock entries and is not a valid index into the backing array.
    assert word((0x51ecd4, 0x4c99b4)[i]) == 0x9108e39c  # add x28, x28, #0x238
    assert word((0x51eccc, 0x4c99b8)[i]) & ~0x3e0 == 0xf110001f  # cmp Xn, #1024
    assert word((0x523fbc, 0x4ceef0)[i]) == 0xb941cd09  # world +0x1cc
    assert word((0x523fc8, 0x4ceefc)[i]) == 0x39474108  # moon rock +0x1d0
    assert word((0x52402c, 0x4cef64)[i]) == 0x39475108  # shop +0x1d4
    assert word((0x51ef30, 0x4c9bf0)[i]) == 0xb901e109  # status +0x1e0
    assert word((0x51ef48, 0x4c9c08)[i]) == 0x39074509  # acquired +0x1d1
    assert word((0x51ef64, 0x4c9c24)[i]) == 0xf900f528  # timestamp +0x1e8
    # StageScene::init stores the group, ShoppingWatcher::init reads the placement ID.
    assert word((0x4c9764, 0x46f99c)[i]) == (0xf901c274, 0xf901cb74)[i]
    assert word((0x3152e4, 0x2d4abc)[i]) == 0xf9409661
    # Named BGM query/stop entry prologues.
    assert word((0x82547c, 0x59afd0)[i]) == 0xf81e0ff3  # al::isPlayingBgm(IUseAudioKeeper*, const char*)
    assert word((0x8252f4, 0x59ae20)[i]) == 0xa9be4ff4  # al::stopBgm(IUseAudioKeeper*, const char*, int)
