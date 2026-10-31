# TAS観賞用カメラ — CameraAngleUpdateInfoのABI・生成元・更新順監査

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。ゲーム実行、Yuzu、フック、C++編集は**未実施**。本資料は、[レール切替・AngleCtrl監査](TAS_OBSERVER_CAMERA_RAIL_SWITCH_ANGLE_STATE_AUDIT.md) `5 の「UpdateInfoの生成元」P0を静的に前進させる。

## 1. 証拠の区分・固定性

- [B]: NSOの実命令と動的シンボル。NSO SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1`。
- [D]: OdysseyDecomp `696db2ff5ed558b053c753de420504b8682f24b0`、[FollowLimit.h L19–28](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/src/Camera/CameraPoserFollowLimit.h#L19-L28)、[CameraPoserFunction.cpp L1134–1180](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserFunction.cpp#L1134-L1180)。
- [I]: 静的推論。FollowLimit/AngleUpdateInfoのコンストラクタ**実装はNSOが根拠**であり、上記ヘッダーから推定していない。

`text.bin`はVA=0起点、SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。[再展開手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)を先に実行すること。

## 2. 実在する動的シンボル・呼出し [B]

| 機能 | NSO VA / size | 直接BLの場所 |
| --- | --- | --- |
| `CameraAngleUpdateInfo::CameraAngleUpdateInfo(bool,bool,float,Vector3f const&×4,Vector2f const&,int,float,bool,bool,bool,Vector3f const&)` | `0x0C560C` / `0xAC` | `0x0C9B54` （FollowLimit::movement） |
| `CameraAngleUpdateInfo::chaseToSubTarget(float,float)` | `0x0C56B8` / `0x14` | `0x0CA654` （FollowLimit::movement） |
| `CameraAngleVerticalCtrl::update(CameraAngleUpdateInfo const&)` | `0x0C5980` / `0x1F8` | `0x0CA174` （FollowLimit::movement） |
| `CameraPoserFollowLimit::movement()` | `0x0C8E08` / `0x18E8` | vtable経由の呼び出しもあるため直接BL限定で数えない |

正式なctorのItanium mangled名: `_ZN21CameraAngleUpdateInfoC1EbbfRKN4sead7Vector3IfEES4_S4_S4_RKNS0_7Vector2IfEEifbbbS4_`。ここに`Vector3f`参照が計5個（4個と末尾1個）あり、構造体には以下のとおり**その値をコピーする**。`std::shared_ptr`等を保持する構造体ではない。

## 3. コンストラクタの実メモリ配置 [B]

`x0`は呼び出し側の`sp+0xE0`（`0x0C9B30`）。コンストラクタ`0xC560C–0xC56B4`がbyte単位で書くフィールドを列挙する。boolの意味は呼び出し元から解釈できる範囲に限定。

| UpdateInfoオフセット | 大きさ | ctor引数・実命令 | 分類 |
| --- | --- | --- | --- |
| `+0x00` | byte | `0xC560C–0xC5610`: bool1 `w1 & 1` | mode==2フラグ |
| `+0x01` | byte | `0xC5614–0xC5618`: bool2 `w2 & 1` | snapshot状態 |
| `+0x04` | float | `0xC561C`: `s0` | 起動角度/目標角度の文脈依存値、要追跡 |
| `+0x08–0x13` | 12B | `0xC5620–0xC562C`: `*x3` | Vector3f #1 |
| `+0x14–0x1F` | 12B | `0xC5630–0xC563C`: `*x4` | Vector3f #2 |
| `+0x20–0x2B` | 12B | `0xC5640–0xC564C`: `*x5` | Vector3f #3 |
| `+0x2C–0x37` | 12B | `0xC5650–0xC5678`: `*x6` | Vector3f #4 |
| `+0x38–0x3F` | 8B | `0xC567C/0xC5698`: `*x7` | Vector2f（カメラスティック） |
| `+0x40` | 4B | `0xC5684`: stackのint | stick sensitivity level |
| `+0x44` | float | `0xC5688`: `s1` | stick sensitivity scale |
| `+0x48` | byte | `0xC568C`: bool3 | isPlayerTypeFlyer |
| `+0x49` | byte | `0xC5690`: bool4 | isOnRideObj |
| `+0x4A` | byte | `0xC5694`: bool5 | ground時のcollision-under-target結果 |
| `+0x4C–0x57` | 12B | `0xC569C–0xC56A8`: stackの最後の`Vector3f*` | Vector3f #5 |
| `+0x58` | byte | `0xC56AC`: 0 | sub-target chase無効 |
| `+0x5C–0x63` | 8B | `0xC56B0`: 0 | chase 2 floatを初期化 |

最後の書込みは`+0x63`まで。これは**最低0x64バイト**のrecordが構築されるという直接証拠だが、`sizeof(CameraAngleUpdateInfo)==0x64`というC++側assertがあることは確認していない。アライメント等を理由にコンパイラの`sizeof`まで断定しない。上記記録中の`+0x02/+0x03/+0x4B/+0x59–0x5B`のpaddingは明示的にゼロ初期化された証拠がない（byte比較する場合に重要）。

### 独立したchase設定 [B]

`chaseToSubTarget(float,float)`の全命令：

~~~asm
c56b8: mov  w8, #1
c56bc: strb w8, [x0, #0x58]
c56c0: str  s0, [x0, #0x5c]
c56c4: str  s1, [x0, #0x60]
c56c8: ret
~~~

FollowLimit側の`0xCA638–0xCA654`では`sp+0xE0`をx0に渡す。経路は`getSubTargetTurnRestartStep(0x835638)`と正規化判定`tryNormalizeOrZero(0x91EFD8)`等で分岐しており、無条件にchaseが有効になるのではない。角度は`clampAngleSubTargetTurnRangeV(0x8357C0)`を経由している。[B]

## 4. movement側の引数形成を登録 [B]

`0xC99F0–0xC9B54`と`0xCA6F0`を読んだ。コンストラクタに実際に渡す情報：

| xレジスタ/浮動レジスタ/stack | 根拠 | 現在言えること |
| --- | --- | --- |
| `w1` | `0xC9A1C` poser+`0x140`を読み、`0xC9B14–0xC9B18`で`==2` | modeフラグ。2の意味は要追跡 |
| `w2` | `0xC9A24` `isSnapShotMode(0x835E0C)` →`w23` →`0xC9B2C` | snapshot boolをコピー |
| `s0` | `0xC9A28–0xC9A8C`でposer+`0x1E0`、Nerveに応じて15度、または`AngleCtrl::getDefaultAngleDegree`; `0xC9B0C`でv8 | mode/nerve依存角度、単一固定値ではない |
| `x3` | `0xC9AE8`: poser+`0x200` → `0xC9B38` | clone側のVec3領域 |
| `x4` | `0xC96E0`で`x24=poser+0x48`、`0xC9B3C`でx4に渡す | poser内部のVec3領域。`0xC96CC–0xC96D4`で各座標を書き込んでから参照 |
| `x5` | `0xC8E5C`で`x27=poser+0x22C`、`0xC8E74`で`calcTargetTrans(out=x27,poser)`、`0xC9A34`でx27をstack+`0x38`に保持→`0xC9B08`でx5に読む | 純正`calcTargetTrans`が算出した現在のターゲット位置 |
| `x6` | `0xC8E68–0xC8E70`でposer+`0x22C`の旧Vec3をposer+`0x238`にコピー、その後`0xC9A94`で`x25=poser+0x238` → `0xC9B40` | 旧ターゲット位置の値を保持したclone内部Vec3領域 |
| `x7` | `0xC9A0C–0xC9A18`で`0xCA6F0`へ出力Vec2を渡す。`0xC9B34`で`x29-0xC8` | `0xCA70C`の`calcCameraRotateStick(0x837130)`に由来。`0xCA714–0xCA71C`でx成分反転 |
| `stack[0x00]` | `0xC9A98` `getStickSensitivityLevel(0x83733C)` → `w26` | 感度レベルint |
| `s1` | `0xC9AA4` `getStickSensitivityScale(0x83734C)` → v9 | 感度スケールfloat |
| `stack[0x08]` | `0xC9AB0` `isPlayerTypeFlyer(0x837574)` → w27 → `0xC9B4C` | bool3 |
| `stack[0x10]` | `0xC9ABC` `isOnRideObj(0x8375A4)` → w28 → `0xC9B48` | bool4 |
| `stack[0x18]` | `0xC9AC8` `isTargetCollideGround(0x835C48)`, trueなら`isExistCollisionUnderTarget(0x83524C)`→ w22 →`0xC9B44` | bool5 |
| `stack[0x20]` | `0xC9AE4` `isExistCollisionUnderTarget` trueなら`getUnderTargetCollisionNormal(0x83526C)`、falseならGOT由来の定数ベクトル（`0xC9B00–0xC9B04`） | Vec3f #5、ポインタはコピー元のみ |

**重要**：`calcCameraRotateStick`は[CameraPoserFunction.cpp L1134–1141](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserFunction.cpp#L1134-L1141)にあるper-view入力系。`0xCA6F0`の後半はsnapshot mode時のスティック補正も含むので、独立物理入力を直結した8バイトをそのまま使用するとは限らない。[B/D]

### 4.1 後続の静的追跡でVec3 #2/#3の起源も確定 [B]

初回のABI資料では`x24`と旧`x27`の起源を保留していたが、`FollowLimit::movement`全体（`0xC8E08–0xC9B54`）で保存レジスタを遡った結果、以下を確定。

- `0xC8E5C`: `add x27,x19,#0x22c`。`0xC8E60`でこれをout引数にし、`0xC8E74`で`alCameraPoserFunction::calcTargetTrans(0x834990)`を呼ぶ。**ターゲット位置はこの場所に更新**される。
- `0xC8E68–0xC8E70`: 現在の`poser+0x22c`の旧値から8バイトを`poser+0x238`へコピーし、さらに`+0x234`を`+0x240`へコピーする。新たな`calcTargetTrans`より前なので、`+0x238`は1フレーム前相当の保持値となる（フレーム境界については[I]）。
- `0xC96CC–0xC96D4`: 計算した3つのfloatを`poser+0x48/0x4c/0x50`へ書く。`0xC96E0`で`x24 = poser+0x48`とし、後に`0xC9B3C`でctorのVec3 #2へ渡す。値は関数内計算値であり外部の参照ポインタをそのまま格納したものではない。
- `0xC9A34`: `x27`をスタック`+0x38`へ退避。`0xC9AB4`で`w27`を別のboolに再利用していても、ctorに渡す`x5`は`0xC9B08`の退避ポインタなので**targetのVec3のまま**。
- `0xC9A94`と`0xC9B40`: `x25=poser+0x238`をVec3 #4として渡す。

この追跡により5つのVec3の**直接ポインタ参照先**は次のように確定：#1`poser+0x200`、#2`poser+0x48`、#3`poser+0x22C`、#4`poser+0x238`、#5`getUnderTargetCollisionNormal`またはGOT由来の定数。ただし各値の幾何学的意味やgetterの共有副作用まですべて確定したわけではない。

再検証追加コマンド：

~~~bash
llvm-objdump -d --start-address=0xc8e50 --stop-address=0xc8e84 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc96c0 --stop-address=0xc96f0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc9a18 --stop-address=0xc9b54 /tmp/observer-nso-audit/text.o
~~~


## 5. AngleCtrl::updateへの渡し方とコピー [B]

`0xCA16C`: `ldr x0,[poser,#0x150]`、`0xCA170`: `add x1,sp,#0xE0`、`0xCA174`: `bl 0xC5980`。

`0xC5998–0xC5A50`ではrecordの多くのword/byteをAngleCtrl自身の`+0x10–0x70`へコピーする。例：

~~~asm
c5998: ldr x8, [x20]
c59a0: str x8, [x19, #0x10]
c59a4: ldr w8, [x20, #0x8]
c59a8: str w8, [x19, #0x18]
...
c5a14: ldrb w8, [x20, #0x2a] ; x20は先行するpost-indexによりrecord+0x20
c5a18: strb w8, [x19, #0x5a]
...
c5a44: ldr w8, [x20, #0x40]
c5a48: str w8, [x19, #0x70]
~~~

注意：`0xC59D4`は`ldr w8,[x20,#0x20]!`でポインタを**20h進める**ので、その後の命令の`x20`相対オフセットをrecord先頭相対と誤記しないこと。`0xC5A14`の`[x20,#0x2a]`はrecord`+0x4a`に相当する。

`0xC5A54–0xC5A7C`の専用`+0x78`メンバーの更新、`0xC5A88–0xC5B38`のNerve切替、`0xC5B44`の`NerveExecutor::updateNerve`は[前資料](TAS_OBSERVER_CAMERA_RAIL_SWITCH_ANGLE_STATE_AUDIT.md)参照。

**限定された結論**: `AngleCtrl::update`の上記命令はrecordの値をメンバーにコピーしており、`sp+0xE0`へのポインタをそのままフィールドに保存していない。この部分の引数受け渡しはstackスナップショットであり、コンストラクタの5つの`Vector3f const&`と1つの`Vector2f const&`についても**値コピー**する。[B] ただし、AngleCtrlのNerve実行中の外部参照、poser/sceneInfo/target/collision、再入性まで保証するものではない。

## 6. オフラインでのバイト・命令再検証

[再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)の`text.bin`および`text.o`が前提。以下はすべて読み取り専用。エントリと呼出し部分を逆アセンブル：

~~~bash
llvm-objdump -d --start-address=0xc560c --stop-address=0xc56cc /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc9a00 --stop-address=0xc9b68 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xca130 --stop-address=0xca190 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xca5d4 --stop-address=0xca66c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xca6f0 --stop-address=0xca7d0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc5980 --stop-address=0xc5b78 /tmp/observer-nso-audit/text.o
~~~

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t = Path("/tmp/observer-nso-audit/text.bin").read_bytes()
assert sha256(t).hexdigest() == "ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"
known = {
    0xc560c: "2d0000120d0000394d0000120d040039",
    0xc56b8: "e803003208600139005c00bd016000bd",
    0xc9b54: "aeeeff97e00313aaacb01d94b98357f8",
    0xca174: "03eeff97e00313aa2cac1d94600000b5",
    0xca654: "19ecff97e00313aa51ac1d9408000012",
    0xc5980: "e80f1dfcf50700f9f44f01a9fd7b02a9",
}
for va, expected in known.items():
    assert t[va:va+16] == bytes.fromhex(expected), hex(va)

def bl_target(va):
    insn = unpack_from("<I", t, va)[0]
    assert insn >> 26 == 0b100101
    imm = insn & ((1 << 26) - 1)
    if imm & (1 << 25):
        imm -= 1 << 26
    return va + (imm << 2)
assert bl_target(0xc9b54) == 0xc560c
assert bl_target(0xca174) == 0xc5980
assert bl_target(0xca654) == 0xc56b8
print("PASS: six function/callsite prefixes + three BL targets")
~~~

## 7. 次の静的解析ターゲット

1. **確定済**: `x24=poser+0x48`、旧`x27=poser+0x22C`（`calcTargetTrans`の出力）、`x25=poser+0x238`（旧ターゲット）を確認。ただし幾何学的意味、各値の寿命・共有への逆参照は継続監査。
2. P0: `CameraAngleVerticalCtrl`の各exe*（user/water/flyer）を追い、値コピー後の外部への`str`とvirtual helperを列挙。**入力が分かれてもTAS非干渉とは限らない。**
3. P0: 専用`CameraPoserSceneInfo`が`CameraInputHolder`、`CameraTargetHolder`、`CameraRequestParamHolder`、`CameraTargetCollideInfoHolder`をどこまで分離すべきか、値・寿命・キャッシュの観点で追う。
4. P1: スナップショット/レール/水中/特殊ステージのbranchで、UpdateInfoのmodeとchaseがどう変わるか追う。
5. 実装検証は別: オフライン逆アセンブルは非干渉や描画カリングの証明にならない。C++・実機・Yuzuは未変更・未実行。
