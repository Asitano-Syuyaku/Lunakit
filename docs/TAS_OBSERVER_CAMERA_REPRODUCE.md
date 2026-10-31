# TAS観賞用カメラ — main-100のオフライン再検証手順（Codex向け）

この資料は[出典・再検証台帳](TAS_OBSERVER_CAMERA_PROVENANCE.md)の[B]証拠を、ユーザーが保持する`main-100`から自力で検証する方法。**一切のゲーム実行・フック・メモリ書き換えを行わない。** ゲーム実行ファイルはGitHubに置かない。

## 1. 対応する版

- Super Mario Odyssey 1.0.0、NSO0形式。
- NSO全体のSHA-256：`e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`。
- build ID：`3ca12dfaaf9c82da064d1698df79cda1` に16ゼロバイトを連結した32バイト。
- 3つの展開セグメントのSHA-256はNSOヘッダーと照合する。圧縮部分のファイルオフセットと展開後の仮想アドレスは別物。
- OdysseyDecompの参照コミット：`696db2ff5ed558b053c753de420504b8682f24b0`。LunaKitのコード照合元：`7489a59fe3c8bc1d79a76a08c10af23fbabb9323`。

## 2. 環境と入力

`python3`、Pythonパッケージ`lz4`、`llvm-objcopy`、`llvm-objdump`を使う。

~~~bash
python3 -m pip install lz4
sha256sum /path/to/main-100
# 期待値:
# e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a
~~~

以下を**リポジトリ外の一時ディレクトリ**で実行する。スクリプトは読み取り専用でNSOを開き、展開結果のみ`/tmp/observer-nso-audit/`に書く。Python 3.10以上を想定。

~~~bash
python3 - /path/to/main-100 /tmp/observer-nso-audit <<'PY'
from pathlib import Path
from hashlib import sha256
import struct, sys
import lz4.block

path, dest = Path(sys.argv[1]), Path(sys.argv[2])
raw = path.read_bytes()
assert sha256(raw).hexdigest() == (
    "e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a"
), "NSO checksum mismatch"
assert raw[:4] == b"NSO0"
assert raw[0x40:0x60] == bytes.fromhex("3ca12dfaaf9c82da064d1698df79cda1") + bytes(16)
flags = struct.unpack_from("<I", raw, 12)[0]
assert flags & 7 == 7, "unexpected segment compression"

segments = []
for i, name in enumerate(("text", "rodata", "data")):
    file_offset, virtual_address, size = struct.unpack_from("<III", raw, 0x10+i*16)
    compressed_size = struct.unpack_from("<I", raw, 0x60+i*4)[0]
    assert 0x100 <= file_offset < len(raw)
    assert file_offset + compressed_size <= len(raw)
    blob = lz4.block.decompress(
        raw[file_offset:file_offset+compressed_size], uncompressed_size=size
    )
    assert len(blob) == size
    assert sha256(blob).digest() == raw[0xA0+32*i:0xA0+32*(i+1)]
    dest.mkdir(parents=True, exist_ok=True)
    (dest / (name + ".bin")).write_bytes(blob)
    segments.append((virtual_address, blob))
    print(f"{name} VA={virtual_address:#x} size={size:#x} SHA256={sha256(blob).hexdigest()}")

def read(va, n):
    for start, data in segments:
        if start <= va and va+n <= start+len(data):
            return data[va-start:va-start+n]
    raise ValueError(f"address outside segments: {va:#x}")

def u32(va):
    return struct.unpack("<I", read(va, 4))[0]

mod0 = u32(4)
assert read(mod0, 4) == b"MOD0"
dynamic = mod0 + u32(mod0+4)
tags = {}
for i in range(256):
    tag, val = struct.unpack("<QQ", read(dynamic+i*16, 16))
    if tag == 0:
        break
    tags[tag] = val

# DT_HASH=4, DT_STRTAB=5, DT_SYMTAB=6, DT_STRSZ=10.
count = struct.unpack("<II", read(tags[4], 8))[1]
symbols = read(tags[6], count*24)
names = read(tags[5], tags[10])
print("dynamic symbols:", count)

needles = (
    b"CameraDirector6updateEv",
    b"CameraDirector12createCameraE",
    b"CameraPoserFollowLimit8movementEv",
    b"CameraArrowCollider6updateE",
    b"CameraInputHolder8getInputE",
    b"CollisionDirector30validateCollisionPartsPtrArrayE",
)
for i in range(count):
    name_idx, info, other, section, va, size = struct.unpack_from(
        "<IBBHQQ", symbols, i*24
    )
    if not name_idx or name_idx >= len(names) or section != 1 or info & 15 != 2:
        continue
    end = names.find(b"\0", name_idx)
    if end < 0:
        continue
    name = names[name_idx:end]
    if any(x in name for x in needles):
        print(f" {va:#010x} size={size:#x} {name.decode()}")

# AArch64 direct BL xrefs only; BLR/virtual calls are not included.
target = 0x83794c  # CameraPoseUpdater::update
text = segments[0][1]
for va in range(0, len(text)-3, 4):
    insn = struct.unpack_from("<I", text, va)[0]
    if insn >> 26 != 0b100101:
        continue
    imm26 = insn & ((1 << 26) - 1)
    if imm26 & (1 << 25):
        imm26 -= 1 << 26
    if va + (imm26 << 2) == target:
        print(f"BL target={target:#x} caller={va:#x}")
PY
~~~

このスクリプトは2026-11-01に提供NSOに対して実行済み。[確認した出力](#3-検証済みの期待出力)を下に示す。**初回のハッシュ検証が失敗したら以降のアドレスを信用しない。**

## 3. 検証済みの期待出力

~~~text
text   VA=0x00000000 size=0xbf1838 sha256=ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d
rodata VA=0x00bf2000 size=0x105b1f8 sha256=f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58
data   VA=0x01c4e000 size=0x213400 sha256=761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586
dynamic symbols: 91231
0x00831994 size=0x274 CameraDirector::update
0x00831860 size=0x130 CameraDirector::createCamera
0x000c8e08 size=0x18e8 CameraPoserFollowLimit::movement
0x00972470 size=0x96c CameraArrowCollider::update
0x00832530 size=0x18 CameraInputHolder::getInput
0x008475c8 size=0x14 CollisionDirector::validateCollisionPartsPtrArray
BL target=0x83794c caller=0x831bd0
~~~

シンボル名は実際には`_ZN...`から始まるItanium-mangled名。ここでは読みやすさのため上の一部をdemangle相当の短縮表記で記載した。**シンボルはbinary由来で、OdysseyDecompの推定ラベルではない。**

## 4. 実命令を確認する

先ほどの`text.bin`をAArch64のELF `.text`セクションへ変換して逆アセンブルする。`--rename-section`がないと`.data`のままになり、`llvm-objdump -d`で命令を表示できない環境があることを確認済み。

~~~bash
llvm-objcopy \
  --input-target=binary \
  --output-target=elf64-littleaarch64 \
  --binary-architecture=aarch64 \
  --rename-section .data=.text,alloc,load,readonly,code \
  /tmp/observer-nso-audit/text.bin \
  /tmp/observer-nso-audit/text.o

llvm-objdump -d --start-address=0x831860 --stop-address=0x831918 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x831f74 --stop-address=0x831f84 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x837f90 --stop-address=0x838078 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x0c76c0 --stop-address=0x0c7720 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x0ca540 --stop-address=0x0ca5a4 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x0caa60 --stop-address=0x0caacc /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x0ca7e0 --stop-address=0x0ca89c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x972d7c --stop-address=0x972dc4 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x8475c8 --stop-address=0x8475e8 /tmp/observer-nso-audit/text.o
~~~

### 実測の短い抜粋：CollisionDirectorが可変である証拠

~~~asm
8475c8: f9400c08  ldr x8, [x0, #0x18]
8475cc: f9000501  str x1, [x8, #0x8]
8475d0: f9400c08  ldr x8, [x0, #0x18]
8475d4: f9000408  str x8, [x0, #0x8]
8475d8: d65f03c0  ret
8475dc: f9400808  ldr x8, [x0, #0x10]
8475e0: f9000408  str x8, [x0, #0x8]
8475e4: d65f03c0  ret
~~~

上は`CollisionDirector::validateCollisionPartsPtrArray`と`invalidateCollisionPartsPtrArray`の本体。単に「配列を返す」だけの読み取り処理ではない。`str`により、対象オブジェクトの領域へ書き込む。

### 実測の短い抜粋：view1に入力を設定するsetter

~~~asm
831f74: f9402c08  ldr x8, [x0, #0x58]
831f78: f9400508  ldr x8, [x8, #0x8]
831f7c: f822d901  str x1, [x8, w2, sxtw #3]
831f80: d65f03c0  ret
~~~

この関数自体には添字の範囲検査も、元の入力ポインタの保存処理もない。安全性は呼び出し側が保証する必要がある。

### 4.1 関数先頭16バイトの強制照合（追加済み実測値）

§main-100§の展開§.text§から**実測した先頭16バイト**。ただしバイト照合は関数同一性を補強するガードであり、オブジェクト寿命とABI・安全性を保証しない。

| シンボルの略称 | text VA | 先頭16バイト（ファイル内のバイト順） |
| --- | --- | --- |
| Director::createCamera | `0x831860` | `ffc301d1fa6702a9f85f03a9f65704a9` |
| Director::update | `0x831994` | `ff4302d1f92300f9f85f05a9f65706a9` |
| Director::setViewCameraInput | `0x831f74` | `082c40f9080540f901d922f8c0035fd6` |
| PoseUpdater::update | `0x83794c` | `f44fbea9fd7b01a9fd430091f30300aa` |
| PoseUpdater::exeActive | `0x837f90` | `ff4302d1f53300f9f44f07a9fd7b08a9` |
| FollowLimit::init | `0xc7640` | `f44fbea9fd7b01a9fd430091a1dd00d0` |
| FollowLimit::start | `0xc7e80` | `ff8304d1ee5300fded330b6deb2b0c6d` |
| FollowLimit::movement | `0xc8e08` | `ee0f16fced33016deb2b026de923036d` |
| FollowLimit::calcCameraPose | `0xcaa60` | `f44fbea9fd7b01a9fd430091f30301aa` |
| ArrowCollider::update | `0x972470` | `ff0302d1eb2b036de923046df65705a9` |
| CollisionDirector::validate | `0x8475c8` | `080c40f9010500f9080c40f9080400f9` |
| CollisionDirector::invalidate | `0x8475dc` | `080840f9080400f9c0035fd608a440a9` |

以下は§2§のスクリプトで作った§text.bin§を検証する。違うbuildでの流用は一切しない。

~~~python
from pathlib import Path
text = Path("/tmp/observer-nso-audit/text.bin").read_bytes()
known_prefixes = {
    0x831860: "ffc301d1fa6702a9f85f03a9f65704a9",
    0x831994: "ff4302d1f92300f9f85f05a9f65706a9",
    0x831f74: "082c40f9080540f901d922f8c0035fd6",
    0x83794c: "f44fbea9fd7b01a9fd430091f30300aa",
    0x837f90: "ff4302d1f53300f9f44f07a9fd7b08a9",
    0xc7640: "f44fbea9fd7b01a9fd430091a1dd00d0",
    0xc7e80: "ff8304d1ee5300fded330b6deb2b0c6d",
    0xc8e08: "ee0f16fced33016deb2b026de923036d",
    0xcaa60: "f44fbea9fd7b01a9fd430091f30301aa",
    0x972470: "ff0302d1eb2b036de923046df65705a9",
    0x8475c8: "080c40f9010500f9080c40f9080400f9",
    0x8475dc: "080840f9080400f9c0035fd608a440a9",
}
for address, expected in known_prefixes.items():
    actual = text[address:address+16]
    assert actual == bytes.fromhex(expected), (
        f"function prefix mismatch at {address:#x}: {actual.hex()}"
    )
print(f"PASS: {len(known_prefixes)} known function prefixes")
~~~

対象NSOで**12件全て一致**を確認。命令内容まで監査する際は`llvm-objdump`の逆アセンブル出力と[出典台帳のB01–B22](TAS_OBSERVER_CAMERA_PROVENANCE.md)を突き合わせる。

## 5. OdysseyDecompとのソース行照合

OdysseyDecompの参照コミットを固定して以下を行う。

~~~bash
git clone https://github.com/MonsterDruide1/OdysseyDecomp.git /tmp/OdysseyDecomp
git -C /tmp/OdysseyDecomp checkout --detach 696db2ff5ed558b053c753de420504b8682f24b0
git -C /tmp/OdysseyDecomp rev-parse HEAD
nl -ba /tmp/OdysseyDecomp/lib/al/Library/Camera/CameraPoseUpdater.cpp | sed -n '208,250p'
nl -ba /tmp/OdysseyDecomp/lib/al/Library/Camera/CameraPoser.cpp | sed -n '280,350p'
nl -ba /tmp/OdysseyDecomp/lib/al/Library/Camera/CameraPoserFunction.cpp | sed -n '1134,1150p'
nl -ba /tmp/OdysseyDecomp/lib/al/Library/Clipping/ClippingJudge.cpp | sed -n '18,48p'
~~~

**ブラウザでの行番号付きの参照先は**[出典・再検証台帳](TAS_OBSERVER_CAMERA_PROVENANCE.md)に集約。OdysseyDecompに実装がない`CameraPoserFollowLimit`系関数はC++ソースが存在するかのように扱わず、上記のNSOアドレスで裏付ける。

## 6. 検証範囲の限界

- `BL`の探索だけではvirtual/`BLR`、関数ポインタ、データ参照からの呼び出しは検出できない。
- 動的シンボルと先頭バイトが一致しても、ゲーム側のオブジェクトの生存期間・ヒープ・更新スレッド・副作用は保証できない。
- リポジトリに未コミットのローカル変更がある場合、固定コミットのファイル行番号を現行ファイルにそのまま適用しない。
- NSOから復元した関数名・オフセットを別buildへ流用しない。
- 展開した`text/rodata/data.bin`やNSOそのものはGitHubへ登録しない。作業終了後は必要に応じて`/tmp/observer-nso-audit`を削除する。
