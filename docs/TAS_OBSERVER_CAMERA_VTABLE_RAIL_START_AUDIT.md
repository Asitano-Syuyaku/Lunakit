# TAS観賞用カメラ — FollowLimit仮想呼出し・開始処理・レール共有状態の追跡

日付: 2026-11-01。対象: SMO 1.0.0 `main-100`（NSO全体SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`）、[OdysseyDecomp@696db2ff](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。[静的解析の再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)、[根拠・命令台帳](TAS_OBSERVER_CAMERA_PROVENANCE.md)を先に参照。

**検証区分**: [B] はユーザー提供NSOの実命令／メモリ初期値を確認、[D] は固定コミットのOdysseyDecomp、[I] は設計上の推論。すべてゲーム実行・実機確認とは別。

## 1. 仮想関数呼び出し先を`_ZTV`で直接検証 [B]

NSO動的シンボル `_ZTV22CameraPoserFollowLimit` の仮想表アドレスは `0x01C7CF70`、サイズ `0x140`。Itanium ABIの先頭16バイトはoffset-to-top（0）とRTTI（`0x01C7D0B0`）、**実際の主vptrは `0x01C7CF80`**（`+0x10`）。コンストラクタ `CameraPoserFollowLimit::CameraPoserFollowLimit`（`0x0C74D0`）は `0x0C74EC`でGOT `0x01E4F788`の値を取り出し、`0x0C74F0 add x9,x8,#0x10` → `0x0C7500 stp x9,x10,[x19]` で主vptrをインスタンス先頭へ設定する。

| 主vptrからの相対slot | VTable内アドレス | 8バイト値（実行先） | メソッド |
| ---: | ---: | ---: | --- |
| `+0x08` | `0x01C7CF88` | `0x0C7640` | `CameraPoserFollowLimit::init` |
| `+0x20` | `0x01C7CFA0` | `0x0C7E80` | `CameraPoserFollowLimit::start` |
| `+0x28` | `0x01C7CFA8` | `0x0CA8B0` | `CameraPoserFollowLimit::update` |
| `+0xA0` | `0x01C7D020` | `0x0C8E08` | `CameraPoserFollowLimit::movement` |
| `+0xA8` | `0x01C7D028` | `0x0CAA60` | `CameraPoserFollowLimit::calcCameraPose` |

**呼び出し命令も整合する。** `CameraPoser::appear`の`0x8335A0–0x8335B0`は`ldr x8,[x19]; ldr x8,[x8,#0x20]; blr x8`で`start`を呼ぶ。[B/D: CameraPoser.cpp L230–251](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.cpp#L230-L251)。

`CameraPoseUpdater::exeActive`の`0x838050–0x838074`は同じposerの主vptr `+0xA0` で `movement`、`+0xA8`で`calcCameraPose`を呼ぶ。[B/D: CameraPoseUpdater.cpp L208–250](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L208-L250)。

`FollowLimit::movement`は`0x0C9A08`で基底`CameraPoser::movement`へ直接BLし、基底の`0x833748–0x833754`は`vptr+0x28`を使って派生`FollowLimit::update`を実行する。**派生`movement`のあとに別途`update`を呼ぶと二重更新になる可能性**がここから分かる。[B/D: CameraPoser.cpp L280–336](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.cpp#L280-L336)。

### 読み取り専用再検証コード

[NSOの再検証手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)を実行して展開した`rodata.bin`と`data.bin`がある前提で、以下を実行する（参照は**仮想VA**。ファイルオフセットではない）。

```python
from pathlib import Path
import struct
segments = [
    (0xBF2000, Path("/tmp/observer-nso-audit/rodata.bin").read_bytes()),
    (0x1C4E000, Path("/tmp/observer-nso-audit/data.bin").read_bytes()),
]
def u64(va):
    for begin, blob in segments:
        if begin <= va and va + 8 <= begin + len(blob):
            return struct.unpack_from("<Q", blob, va - begin)[0]
    raise ValueError(hex(va))
vtable = 0x1C7CF70
assert u64(vtable) == 0
assert u64(vtable+8) == 0x1C7D0B0  # RTTI
assert u64(0x1E4F788) == vtable     # constructor GOT
for slot, addr in {0x08:0xC7640, 0x20:0xC7E80, 0x28:0xCA8B0,
                   0xA0:0xC8E08, 0xA8:0xCAA60}.items():
    assert u64(vtable + 0x10 + slot) == addr, hex(slot)
print("PASS: FollowLimit actual runtime vtable slots")
```

※vtableの`+0xC8`以降には複数インターフェイスのadjustor thunkとオフセット情報がある。**主vptrのslotと混同しないこと**。

## 2. `FollowLimit::start` の前提と状態書き込み [B]

`CameraPoserFollowLimit::start`は`0x0C7E80`（サイズ`0xCF4`）。`x0 = this`、`x1 = const CameraStartInfo&`。開始時の最初の書き込み：

| VA | 書き込み | 用途 |
| --- | --- | --- |
| `0x0C7EC4` | `strb wzr,[poser,#0x21D]` | 派生モードフラグを初期化、詳細意味未同定 |
| `0x0C7EC8` | `strb wzr,[poser,#0x284]` | 派生モードフラグ初期化 |
| `0x0C7ECC` | `str xzr,[poser,#0x220]` | 派生ポインタ／状態を初期化 |
| `0x0C7ED0` | `str wzr,[poser,#0x1E4]` | 派生カウンタを初期化 |
| `0x0C7ED8` | `stp w8,w8,[derived+0x60]` | `+0x178`補間オブジェクト内の2値を`-1`へ |
| `0x0C7EE4` | `bl 0x834990` | `calcTargetTrans`（マリオ追従の入力） |

角度の初期化は、`CameraStartInfo`の「前カメラに基づく次の角度」「エリア角度」を優先する分岐を持つ。

| VA | 関数 | 条件の意味 |
| --- | --- | --- |
| `0x0C7F08` | `isExistNextPoseByPreCamera` | 次姿勢指定が存在する場合 |
| `0x0C7F14` | `getNextAngleVByPreCamera` | 指定された垂直角を使用 |
| `0x0C7F20` | `isExistAreaAngleV` | エリア角度指定が存在する場合 |
| `0x0C7F2C` | `getAreaAngleV` | エリアの垂直角を使用 |
| `0x0C7F48` | `isSceneCameraFirstCalc` | 初回の特別処理 |
| `0x0C7F54` | `isValidResetPreCameraPose` | 前姿勢リセット判定 |
| `0x0C7F60` | `isPrePriorityDemoAll` | デモ優先度 |
| `0x0C7F6C` | `isPrePriorityEntranceAll` | 入場/初回の優先度 |
| `0x0C7FBC` | `CameraAngleVerticalCtrl::start` | 垂直角度制御開始 |

`CameraStartInfo`の構造体は[OdysseyDecomp CameraStartInfo.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraStartInfo.h)の`sizeof=0x40`、フィールド名と照合すること。[D]。

また`start`中には少なくとも次の処理がある：

| VA | 関数／処理 | 条件 |
| --- | --- | --- |
| `0x0C80CC` | `isInvalidCollider` | 初回の衝突チェックへ進むか |
| `0x0C8118` | `checkFirstCameraCollisionArrow` | 条件付き初回の衝突検査 |
| `0x0C8588` | `checkFirstCameraCollisionArrow` | 前カメラ距離保持の分岐で再利用 |
| `0x0C83A8` | `FollowLimit::calcDistanceRaw` | カメラ距離計算 |
| `0x0C85D8` | `tryGetBossDistanceCurve` | ボス固有距離曲線 |
| `0x0C85E4` | `tryGetEquipmentDistanceCurve` | 装備固有距離曲線 |
| `0x0C88CC` | `CameraArrowCollider::start` | **`poser+0x190` の派生Collider**を開始 |
| `0x0C891C` | `CameraPoser::makeLookAtCameraPrev` | 補間用の初期カメラ作成 |
| `0x0C8928` | `CameraPoser::makeLookAtCameraPost` | 補間用の初期カメラ補正 |
| `0x0C8938–0x0C8990` | `poser+0x178`の内部値へ大量コピー | 姿勢補間用とみられる状態の初期化 |
| `0x0C89AC` | `FollowLimit::tryStartWater` | 水中状態に合わせて開始 |
| `0x0C89E4` | `al::setNerve` | 初期状態機械の選択 |

**結論 [I]**：未開始cloneを単に`movement`する、あるいは既存の`CameraStartInfo`を無視したゼロ入力で`start`する方式は純正カメラの再現にも安全性にも不適切。さらに`CameraPoser::appear`は`start`後に**基底Collider `+0xD0`**とvertical absorber等を初期化するため、派生start単体の呼び出しも正規起動の代替ではない。[D: CameraPoser.cpp L230–251](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.cpp#L230-L251)。

## 3. 純正レール制限は「ビュー別の可変Rider」を使う [B/D]

[OdysseyDecomp CameraLimitRailKeeper.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraLimitRailKeeper.h)には`Rail* mRail`、`RailRider** mRiders`、`s32 mRiderCount`があり、`sizeof=0x48`。NSOにも以下の実体がある。

- `CameraLimitRailKeeper::init` (`0x8326BC`) は`0x832710 str w21,[x20,#0x10]`でビュー数を保存し、`0x832714–0x832718`でビュー数×8バイトのRiderポインタ配列を確保／保持。ループ `0x832728–0x832750` で各`RailRider`を新規作成し`0x832740 str x21,[x8,x22,lsl #3]`で個別格納。
- `FollowLimit::trySwitchLimitObj` (`0x0CAF88`) は`0x0CAFA0 bl 0x836FF0`で`tryFindNearestLimitRailKeeper`を呼び、見つかったKeeperを`0x0CB024 str x20,[x19,#0x148]`（別分岐では`0x0CB044`）でposerへ保持する。カメラ角度制御器にレール側制限を渡し、Nerveも切り替える。
- `FollowLimit::movement` の `0x0C99F4 ldr x0,[x19,#0x148]` は非nullなら`0x0C9A00 bl 0x83291C`で`CameraLimitRailKeeper::updateRider`を呼ぶ。

`CameraLimitRailKeeper::updateRider` (`0x83291C`) の重要な実命令：

```asm
832934: bl   0x8341cc                    ; alCameraPoserFunction::getViewIndex(poser)
832938: ldp  x8, x9, [x20]             ; mRail, mRiders
832940: ldr  x20, [x9, w0, sxtw #3]    ; mRiders[viewIndex]
83294c: bl   0x9c2988                    ; Rail::calcNearestRailPosCoord
83295c: b    0x9c3554                    ; RailRider::setCoord (tail call)
```

`CameraLimitRailKeeper::getRider` (`0x832960`) も`0x832974`で`getViewIndex`を呼び、`0x832978–0x83297C`で`mRiders[viewIndex]`を読む。**いずれの関数本体にも明示的な添字検査はない**（初期化時のview数と索引を一致させる必要）。

**重要な独立性の結論：**

1. 観賞用cloneに`viewIndex=0`を設定してレール更新を呼ぶと、**TAS用のview0 Riderが書き換わる可能性**がある。[B/I]
2. `viewIndex=1`なら別Riderを選べる場合があるが、sceneのレールKeeperが確実に2ビュー分を確保しているか、ほかのゲーム処理が同じRider1を使っていないか検証が必要。[B/I]
3. 観賞用の入力だけを分離しても`CameraLimitRailKeeper`のビュー番号が合わなければ隔離できない。**入力分離・target共有・レール制限・描画の全てでindexを一貫させることが必須**。[I]
4. `RailRider::setCoord`はRider状態を実際に更新する。共有`CameraLimitRailKeeper`を「全メソッドが読み取り専用」とみなすのは誤り。[B]

### レール選択の共有参照

`alCameraPoserFunction::tryFindNearestLimitRailKeeper` (`0x836FF0`) は、`0x837010–0x837034`で`poser->sceneInfo`経由のレールホルダー配列（sceneInfo `+0x50`、個数`+0x58`）を列挙し、各レールの候補の距離を計算する。**sceneInfoを新しくする場合、同じstageのレールホルダーをどのように参照させるか**を保つ必要がある。ここで元のレールKeeperを共有するなら、前述のRider書き込み先を監査する。[B/I]


## 3.1 `CameraStartInfo`バイナリ互換レイアウト（直接アクセサで追加検証）

[OdysseyDecomp@696db2ff CameraStartInfo.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraStartInfo.h)には`sizeof(CameraStartInfo)==0x40`がある。この固定コミットの宣言と`main-100`の`alCameraPoserFunction`アクセサの実命令（`ldrb`／`ldr s0`）を照合した。

| `CameraStartInfo + offset` | 宣言上のメンバー | 型 | 検証に使ったNSO関数VA | 用途 |
| --- | --- | --- | --- | --- |
| `0x00` | `prePriorityType` | s32 | `0x8342CC / 0x8342E0 / 0x8342FC` | Demo / Entrance / Player等の判定 |
| `0x08` | `preCameraName` | const char* | `0x83430C` | 前カメラ名の比較で使用 |
| `0x10` | `preCameraSwingAngleH` | float | `0x834388` | 前スイング角H |
| `0x14` | `preCameraSwingAngleV` | float | `0x834390` | 前スイング角V |
| `0x18` | `preCameraMaxSwingAngleH` | float | `0x834398` | 前最大スイング角H |
| `0x1C` | `preCameraMaxSwingAngleV` | float | `0x8343A0` | 前最大スイング角V |
| `0x20` | `isInvalidCollidePreCamera` | bool | `0x834360` | 前カメラ衝突無効 |
| `0x21` | `isInvalidKeepPreCameraDistance` | bool | `0x834368` | 前距離引継ぎ無効 |
| `0x22` | `isInvalidKeepPreCameraDistanceIfNoCollide` | bool | `0x834370` | 前距離引継ぎの追加条件 |
| `0x23` | `isValidResetPreCameraPose` | bool | `0x834378` | 前姿勢リセット |
| `0x24` | `isValidKeepPreSelfCameraPose` | bool | `0x834380` | 自身の前姿勢の継続 |
| `0x25` | `_25` | bool | srcの構造体で確認、直接アクセサ未同定 | 縦吸収器が参照 |
| `0x26` | `isExistAreaAngleH` | bool | `0x8343A8` | エリア角度Hの有無 |
| `0x28` | `areaAngleH` | float | `0x8343B8` | エリア角度H |
| `0x2C` | `isExistAreaAngleV` | bool | `0x8343B0` | エリア角度Vの有無 |
| `0x30` | `areaAngleV` | float | `0x8343C0` | エリア角度V |
| `0x34` | `isExistNextPoseByPreCamera` | bool | `0x8343C8` | 前カメラ依存の次姿勢フラグ |
| `0x38` | `nextAngleHByPreCamera` | float | `0x8343D0` | 次姿勢角度H |
| `0x3C` | `nextAngleVByPreCamera` | float | `0x8343D8` | 次姿勢角度V |

**注意**：構造体の場所が一致することと、「どういう開始時条件で値を設定すべきか」は別。例えば`CameraPoseUpdater::trySwitchCamera`は**前ticketがあるかないか**により`CameraStartInfo`を構成する経路が異なる。[OdysseyDecomp CameraPoseUpdater.cpp L115–207](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L115-L207)。cloneへの`CameraStartInfo`は単にバイト列をコピーして使えば良い、とは判断していない。

**必須ゲート**：observer用`CameraViewInfo`を適切な寿命で設定し、`startInfo`の前カメラ・エリア・デモ・距離・衝突フラグの出所を確定してから、純正`CameraPoser::appear`を考える。前情報がない新規カメラへの初期化方法はまだ未検証。

## 4. Codexに求める次の証拠

| 重要度 | 要調査事項 | 成功条件 |
| --- | --- | --- |
| P0 | cloneを開始するための`CameraStartInfo` | `trySwitchCamera`が純正に組み立てるフィールド、初回時の補間姿勢、viewInfoと入力の設定順を特定 |
| P0 | レールKeeperとRiderの所有関係 | 全レールで`mRiderCount >= 2`、view1が本来未使用である条件、シーン破棄の寿命 |
| P0 | Colliderの共有書き込み | [副作用監査](TAS_OBSERVER_CAMERA_SIDE_EFFECT_AUDIT.md)で確認した`CollisionDirector +0x08`の管理と復元条件 |
| P1 | start→movementの各サブオブジェクト | `CameraAngleVerticalCtrl`、派生補間`+0x178`、vertical absorber、distance curve、limit railの参照先と書込 |
| P1 | view1の非公開と視野外描画 | `SceneCameraInfo`へ公開しない場合、描画カリングで消えたアクターの欠落をどう扱うか |

実装後の実ゲーム比較は別途必要。**この文書は静的に確認できた依存と危険箇所を固定するもの**であり、独立camera更新が安全と判定したわけではない。
