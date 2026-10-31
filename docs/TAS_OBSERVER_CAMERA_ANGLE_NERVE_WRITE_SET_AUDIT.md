# TAS観賞用カメラ — CameraAngleVerticalCtrl Nerve実体と書込先の静的監査

調査日: 2026-11-01。対象はSMO 1.0.0 `main-100`（全体 SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`）、LunaKit `feature/tas-observer-camera`。**実機/Yuzu実行、C++変更、フック動作確認なし。**

**同時期に追加された資料との差分**: [ANGLE_NERVE_EFFECTS_AUDIT](TAS_OBSERVER_CAMERA_ANGLE_NERVE_EFFECTS_AUDIT.md)は8 Nerveの実体と主要4関数の書き込みを説明する。本資料では重複する関数同定を基準情報として扱い、**7 exe関数すべての直接BLR/BR検査・書き込み先・NerveExecutor専用contextのctorからの生成・更新**まで監査範囲を広げる。両者の共通内容に矛盾があれば、実命令と再現手順で解決する。

既存の[レール切替・AngleCtrl資料](TAS_OBSERVER_CAMERA_RAIL_SWITCH_ANGLE_STATE_AUDIT.md)では`CameraAngleVerticalCtrl::update`のNerve呼出しまでを確認。本資料は**その先で実際に走るNerve thunkと各状態関数の直接メモリ書込先**を追加監査する。

[B] NSO実命令・初期データ、[D] OdysseyDecomp固定コミット、[I] 静的推論。NSOの対象版と展開手順は[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)参照。OdysseyDecompは`696db2ff5ed558b053c753de420504b8682f24b0`。`CameraAngleVerticalCtrl`の完全cpp実装は利用できず、関数本体の根拠は[B]。

## 1. 静的Nerveは8オブジェクトである [B]

`CameraAngleVerticalCtrl::update`（`0xC5980`）の`0xC5A80`は`0x1C7CF30`をベースとして、`al::isNerve(0x959C58)`へ`base`、`base+0x8`、`base+0x10`を渡す。`.data`の`0x1C7CF30–0x1C7CF6F`には8つのNerve object用vptrが並ぶ（各8バイト）。そのvptr先頭は実行thunkポインタ。

| object VA | vptr | 先頭thunk | 実行先 |
| --- | --- | --- | --- |
| `0x1C7CF30` | `0x1C7CD38` | `0xC73F4` | `0xC6310` exeUserCtrl |
| `0x1C7CF38` | `0x1C7CD78` | `0xC73FC` | `0xC67C0` exeWaterCtrl |
| `0x1C7CF40` | `0x1C7CDB8` | `0xC7404` | `0xC6C08` exeHackFlyerCtrl |
| `0x1C7CF48` | `0x1C7CDF8` | `0xC740C` | `0xC6F50` exeInterp |
| `0x1C7CF50` | `0x1C7CE38` | `0xC7414` | `0xC70CC` exeSnapStart |
| `0x1C7CF58` | `0x1C7CE78` | `0xC741C` | **インラインのSnap継続/解除Nerve処理（下記）** |
| `0x1C7CF60` | `0x1C7CEB8` | `0xC74C0` | `0xC7280` exeSnapEnd |
| `0x1C7CF68` | `0x1C7CEF8` | `0xC74C8` | `0xC6F50` exeInterp（別object） |

`0xC73F4–0xC7418`は`ldr x0,[x1]`でControllerへのポインタを得て各exeメソッドへtail `b`。`0xC74C0/0xC74C8`も同形式。**2つのNerveがexeInterpへ飛ぶ点は重複ではなく、別object identity**。一方、動的シンボル`CameraAngleVerticalCtrl::exeSnap`（`0xC71DC`、size `0xA4`）も存在するが、上の8つの先頭thunkでは直接の実行先ではない。BLだけでは他の経路からの呼出しの不存在を示さない。

### 例外：object `0x1C7CF58` のthunk自身が処理を持つ

`0xC741C–0xC74BC`は単純tail branchではない。`0xC7428`でcontrollerポインタを取得し、`0xC7434`でcontroller`+0xC0`と`+0xC4`を読み、`lerpValue(0x920F0C)`で平滑化した値を`0xC7440`でcontroller`+0xC0`へ保存する。`0xC744C`の`controller+0x78`（ctor時に個別確保）を参照し、範囲条件で`0xC74BC`の`al::setNerve(0x959AF4)`へtail branchする。

したがって「Nerve毎に名前付きexe関数1件」ではなく**thunk本体に状態処理が存在する場合**を含めて監査する必要がある。[B]

## 2. 7つのexe関数の直接BLと間接BLR/BR [B]

以下は各関数の**指定されたシンボルサイズの範囲**を4バイト刻みで走査した結果。直接BL回数は多重呼び出しを含み、異なるcalleeの数ではない。

| exe関数 | VA / size | 直接BL命令数 | 間接BLR/BR命令数 | 代表的callee |
| --- | --- | ---: | ---: | --- |
| exeUserCtrl | `0xC6310` / `0x4B0` | 23 | 0 | `isFirstStep`、`calcAngleDegree`、`calcRotateSpeedDegree`、`lerpValue`、`startTargetInterpoleByStep` |
| exeWaterCtrl | `0xC67C0` / `0x448` | 23 | 0 | `isFirstStep`、`tryNormalizeOrZero`、`normalizeAbs`、`lerpValue` |
| exeHackFlyerCtrl | `0xC6C08` / `0x348` | 19 | 0 | `isFirstStep`、`isGreaterEqualStep`、`isInRange`、`lerpValue` |
| exeInterp | `0xC6F50` / `0x17C` | 12 | 0 | `getNerveStep`、`easeInOut`、`lerpValue`、`isNerve` |
| exeSnapStart | `0xC70CC` / `0x110` | 5 | 0 | `isFirstStep`、`getNerveStep`、`easeInOut`、`lerpValue` |
| exeSnap | `0xC71DC` / `0xA4` | 1 | 0 | `lerpValue` |
| exeSnapEnd | `0xC7280` / `0x150` | 6 | 0 | `isFirstStep`、`getNerveStep`、`easeInOut`、`lerpValue` |

**いずれにも直接BLとしてのCollisionDirector / CameraTargetHolder / CameraPoserSceneInfo呼出しは見つからず、BLR/BRもない**。[B] ただしcallee内部の動作・global参照・タイミングを含めた非干渉の証明ではない。実際に呼ぶ共通ヘルパー`al::tryNormalizeOrZero`などについては、ポインタ引数の指す先（以下ではstack）にも注意する。

`CameraPoserFollowLimitFunction::getRotateStickThreshold(0xCC620)`は`.rodata`定数を読むだけ（`ADRP; LDR s0; RET`）。`calcRotateSpeedDegree(0xCC5E4)`は感度レベルに応じて定数/テーブルからfloatを読むだけで`STR`はない。この2つの直接calleeは静的なglobal書込を発生させない。[B]

## 3. Nerve本体の直接メモリ書込 [B]

命令`str`/`stur`/`stp`（サイズ違いを含む）を一覧化し、関数prologueのstack退避は除外して分類した。全ての`x19`はその関数の引数である`CameraAngleVerticalCtrl*`を保持する。

| 関数 | controller本体への実際の書込例 | その他の実際の書込 |
| --- | --- | --- |
| UserCtrl | `0xC6334` +`0xB8`、`0xC633C` +`0xBD`、`0xC6608` +`0xC4`、`0xC6720` +`0xC0` | `0xC64DC/0xC64E8` stackに正規化用Vec3 |
| WaterCtrl | `0xC67E4` +`0xC4`、`0xC6868` +`0xDC`、`0xC68FC` +`0xB4`、`0xC69D4` +`0xC0` | `0xC6804/0xC6808`、`0xC6A08/0xC6A0C` stack |
| HackFlyerCtrl | `0xC6F30/0xC6F38` +`0xC4/0xC0` | controller+`0x80`の専用subobjectへ`0xC6C2C/0xC6C30/0xC6CD8/0xC6E04`等で書込 |
| Interp | `0xC6F94` +`0xC0`、`0xC7054` +`0xBC`、`0xC705C` +`0xC4` | stack退避のみ |
| SnapStart | `0xC70EC` +`0xC8`、`0xC7134` +`0xC4`、`0xC7140` +`0xC0` | stack退避のみ |
| Snap | `0xC7200` +`0xC0` | stack退避のみ |
| SnapEnd | `0xC72A0` +`0xC8`、`0xC72F0` +`0xC4`、`0xC72FC` +`0xC0` | stack退避のみ |
| object `0x1C7CF58` inline thunk | `0xC7440` +`0xC0` | 条件時`al::setNerve`（controller本体のNerve状態） |

**特にFlyerの`x8/x20`の出所を確認した**: `0xC6C28`、`0xC6CC8`、`0xC6CE4`、`0xC6DB0`、`0xC6DC0`、`0xC6DF4`等でcontroller`+0x80`を`ldr`している。`+0x80`は[既存AngleCtrl ctor監査](TAS_OBSERVER_CAMERA_RAIL_SWITCH_ANGLE_STATE_AUDIT.md#4-cameraangleverticalctrlの専用ヒープ-b)で、ctor`0xC5798`から`0x14`バイトを別確保し`0xC57A4`で保存する。`+0x88/+0x90`のサブオブジェクト参照は`0xC6E78`付近で**読み取り**に使う。[B]

これら**列挙した直接書き込みに限れば**、cloneが正規ctorで独立生成したAngleCtrl本体・その専用subobject・stackだけを更新する。関数内で共有`CollisionDirector`へ直接書き込む命令は見つかっていない。[B/I]

### 注意すべき3つの条件

1. `CameraAngleVerticalCtrl::update(0xC5980)`そのもの、`al::NerveExecutor::updateNerve(0x9595D4)`、`al::setNerve(0x959AF4)`の内部書き込みは**この表のexe本体限定の結果とは別**。NerveKeeper等の所有が専用かという前提を維持する必要がある。
2. `exeUserCtrl`の`startTargetInterpoleByStep(0xC5C78)`など直接calleeについては`controller+0xC0/+0xC4/+0xB0/+0xC8`への書込みを確認したが、すべての数学系calleeの全再入性・スレッド安全性までは完了していない。
3. 独立AngleCtrlでも、**入力情報を作る`FollowLimit::movement`は別**。ターゲットの読み方、衝突配列、レールRider、主カメラのカリングへ波及する可能性は残る。特に共有Directorの書込リスクは[衝突状態機械](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)で別途確定済み。

## 3.1 NerveExecutorの所有関係まで静的に追跡 [B]

上表の「clone専用AngleCtrlへの書込み」の前提をさらに検査した。`CameraAngleVerticalCtrl::ctor(0xC56CC)`の`0xC56EC`は`al::NerveExecutor::NerveExecutor(0x959518)`を呼ぶ。基底ctorの`0x959524`は、`x0=AngleCtrl*`の先頭にvptrと`+0x08` nullを保存する。

AngleCtrlのctor末尾`0xC5818–0xC5830`は、初期Nerve（.data`0x1C7CF30`のいずれか）と`w2=0`を渡して`al::NerveExecutor::initNerve(0x959588)`へtail branchする。

- `0x95959C`で`0x30`バイトを`operator new(0x72CBD8)`に要求。
- `0x9595B8`で新しいメモリへ`0x9595E4`（Nerve用コンテキストの初期化）を呼ぶ。`0x9595FC`で`context+0x10`に静的Nerve*、`0x959600`で`context+0x00`に**AngleCtrl owner pointer**、`0x959604`で`context+0x18`にstep=0、`0x959608–0x959610`で補助領域を初期化。
- `0x9595C0`でこの新規割当`context*`を`AngleCtrl+0x08`に保存。**別AngleCtrlなら別contextを確保する**ことを実命令で確認。
- `NerveExecutor::updateNerve(0x9595D4)`は`AngleCtrl+0x08`をロードし、非nullなら`0x959640`へ進む。`0x959650–0x9596A0`がcontextにあるNerve*とownerを使って`BLR`で上表のNerve thunkを呼び、`0x9596A4–0x9596AC`が`context+0x18`のstepを進める。
- `al::setNerve(0x959AF4)`はvirtual getterからcontextを得て`0x959734`の設定処理へ進む。`0x95976C`で`context+0x10`に次の静的Nerve*を保存、`0x959770`で`context+0x18`を-1にする。ただし`0x959754–0x959764`には既存Nerveの仮想コールバックがあり、その副作用は別途監査が必要。

これは**cloneごとにNerve contextが確保される**ことの直接証拠。ただしstaticなNerve object/vtableは共通の読み取り参照を使う。共有静的データが完全に不変であるか、hookや外部スレッドが書かないかまでの実行時証明ではない。

再検証:

~~~bash
llvm-objdump -d --start-address=0xc56cc --stop-address=0xc5834 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x959518 --stop-address=0x9596e8 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x959af4 --stop-address=0x959b20 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x959734 --stop-address=0x959780 /tmp/observer-nso-audit/text.o
~~~


## 4. オフライン再現コード [B]

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)で展開した`text.bin`/`data.bin`を読む。これはゲームを起動せず、対象バイナリを読み取るのみ。

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from

base = Path("/tmp/observer-nso-audit")
t = (base / "text.bin").read_bytes()
d = (base / "data.bin").read_bytes()
assert sha256(t).hexdigest() == "ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"

def u64(va):
    return unpack_from("<Q", d, va - 0x1c4e000)[0]

objects = [
    (0x1c7cd38, 0xc73f4),
    (0x1c7cd78, 0xc73fc),
    (0x1c7cdb8, 0xc7404),
    (0x1c7cdf8, 0xc740c),
    (0x1c7ce38, 0xc7414),
    (0x1c7ce78, 0xc741c),
    (0x1c7ceb8, 0xc74c0),
    (0x1c7cef8, 0xc74c8),
]
for i, (vptr, thunk) in enumerate(objects):
    assert u64(0x1c7cf30 + i*8) == vptr
    assert u64(vptr) == thunk

states = [
    ("user", 0xc6310, 0x4b0, 23),
    ("water", 0xc67c0, 0x448, 23),
    ("flyer", 0xc6c08, 0x348, 19),
    ("interp", 0xc6f50, 0x17c, 12),
    ("snapStart", 0xc70cc, 0x110, 5),
    ("snap", 0xc71dc, 0xa4, 1),
    ("snapEnd", 0xc7280, 0x150, 6),
]
for name, start, size, expected_bl in states:
    instr = [unpack_from("<I", t, addr)[0] for addr in range(start, start+size, 4)]
    # AArch64 BL immediate, and BLR/BR register forms
    bl = sum((x >> 26) == 0b100101 for x in instr)
    indirect = sum((x & 0xfffffc1f) in (0xd63f0000, 0xd61f0000) for x in instr)
    assert bl == expected_bl, (name, bl)
    assert indirect == 0, name
print("PASS: 8 AngleCtrl Nerve object-vptr pairs / 7 exe direct-call counts, no BLR/BR")
~~~

直接書込み元の再点検：

~~~bash
llvm-objdump -d --start-address=0xc6310 --stop-address=0xc67c0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc67c0 --stop-address=0xc6c08 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc6c08 --stop-address=0xc6f50 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc6f50 --stop-address=0xc73d0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc73f4 --stop-address=0xc74d0 /tmp/observer-nso-audit/text.o
~~~

## 5. 今後の重点ゲート

- **進捗**: AngleCtrlのctor→NerveExecutor::initNerveで0x30バイトの専用contextを確保し、ownerポインタとstepの初期化を確認。**残るP0**は既存Nerveのvirtual exit callback、破棄側の寿命、共有の静的Nerve/vtableの不変性の検査。
- **P0**: `FollowLimit::movement`でのPose/Target/Collision/Rail更新を呼ぶ順序と、observer専用入力に接続した際の共有副作用。値コピーだけでは安全を証明しない。
- **P1**: `exeSnap(0xC71DC)`と`0xC741C`の関係をもう一段追跡し、スナップショット遷移の状態名/意味を区別。
- **P1**: すべての直接calleeを対象にした静的な関数間write-set監査と、extern参照/静的global書込みの有無。
- **実行試験**: 後日別途承認と環境を要する。現時点ではC++/ゲームに変更なし、TAS非干渉は未証明。
