# TAS観賞用カメラ — レール切替Nerveと垂直角度制御の追加監査

調査日: 2026-11-01。対象: LunaKitのfeature/tas-observer-camera、SMO 1.0.0のmain-100。**静的解析のみ。ゲーム実行・C++変更は行っていない。**

この資料は[研究インデックス](TAS_OBSERVER_CAMERA_RESEARCH_INDEX.md)、[既存レール監査](TAS_OBSERVER_CAMERA_VTABLE_RAIL_START_AUDIT.md)を補完する。既存資料で判明したFollowLimitのvtable、レールKeeperのview別Rider、共有CollisionDirectorの話題は繰り返さず、**レール切替時の具体的なフラグ・AngleCtrlの状態書き込み・Nerve遷移**を確定させる。

証拠区分: [B]はNSO実命令/静的データ、[D]はOdysseyDecomp固定ソース、[I]は設計上の推定。**TAS非干渉は未証明。**

## 1. 対象バイナリと固定出典

- NSO SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`
- build ID: `3ca12dfaaf9c82da064d1698df79cda1`（以降ゼロ16バイト）
- 展開text SHA-256: `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`
- OdysseyDecomp: commit `696db2ff5ed558b053c753de420504b8682f24b0`
- [CameraPoserFunction.cpp L1107–1132](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserFunction.cpp#L1107-L1132)、[CameraLimitRailKeeper.h L11–50](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraLimitRailKeeper.h#L11-L50)、[CameraPoserSceneInfo.h L17–36](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserSceneInfo.h#L17-L36)
- [FollowLimit.h L19–35](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/src/Camera/CameraPoserFollowLimit.h#L19-L35)は宣言のみ。以下のFollowLimitの実体はNSOから確認した。

## 2. 最寄りレール選択はsceneInfoを参照 [B/D]

`alCameraPoserFunction::tryFindNearestLimitRailKeeper` はtext VA `0x836FF0`、size `0x140`。`0x0CAFA0`から呼ばれる。

| VA | 確認した命令と意味 |
| --- | --- |
| `0x837010` | `ldr x8,[x20,#0xA0]`: poserのsceneInfo |
| `0x837014` | `ldr w9,[x8,#0x58]`: railHolderNum |
| `0x837030–0x83704C` | sceneInfo+`0x50`のholder配列からKeeperを走査 |
| `0x837064` | `bl 0x832CF0`: `CameraLimitRailKeeper::calcNearestRailPos` |
| `0x837068–0x83709C` | 3次元距離を計算 |
| `0x8370B0–0x8370D8` | Keeper+`0x18`のactivateDistance以内で最小距離を選択 |
| `0x837110–0x83712C` | 選択したKeeper*、なければnullを返す |

固定ソースのL1109–1131と一致。**この選択関数本体にはsceneInfo/keeperへの直接strは見えないが、呼び出し先の副作用や参照先の寿命はまだ未証明。** Keeperはシーンの配列由来で、cloneの専用オブジェクトではない。

## 3. FollowLimit::trySwitchLimitObjの分岐 [B/D]

関数VA `0x0CAF88`、size `0x144`。

### Keeper変更時の角度ルール

| 条件/VA | フィールド（OdysseyDecompの宣言順と照合） | 呼ぶ純正処理 |
| --- | --- | --- |
| `0x0CAFAC–0x0CAFB0` | 新Keeperとposer+`0x148`（現Keeper）が同一 | `0x0CB014`からfalseを返す |
| `0x0CAFB8–0x0CAFC0` | 新Keeper+`0x40`: `mIsApplyAngleElevation` | falseなら角度範囲をリセット |
| `0x0CAFC4` | 新Keeper+`0x20`: `mAngleElevation` | 垂直角度パラメータ |
| `0x0CAFD0` | 新Keeper+`0x28`: `mAngleElevationIterpStep` | 補間長 |
| `0x0CAFD4` | 新Keeper+`0x42`: `mIsFixedAngle` | trueなら固定角度範囲の設定 |
| `0x0CAFD8–0x0CAFDC` | 新Keeper+`0x24`: `mAngleElevation2` | `0x0C616C` setRailAngleDegreeRangeAndInterp |
| `0x0CB01C` | `mIsFixedAngle`がfalse | `0x0C5C78` startTargetInterpoleByStep |
| `0x0CAFE4–0x0CAFE8` | 適用角度なし | `0x0C626C` resetRailAngleDegreeRange |

新Keeperがnull、または適用角度フラグなしの場合には、以前のKeeperの`+0x41`（`mIsResetAngleElevation`）を調べる。trueなら以前のKeeperの`+0x2C`（`mAngleElevationResetStep`）を使い、`0x0CB03C`でAngleCtrlへ`startTargetInterpoleByStep`を呼ぶ。目標角度はposer+`0x213`がtrueならposer+`0x1E0`、falseなら`0x0C5B78` getDefaultAngleDegreeで得る（`0x0CB004–0x0CB034`）。

新しいKeeper（nullも含む）はposer+`0x148`へ`0x0CB024`または`0x0CB044`で保存される。**ポインタ更新だけでなく、前Keeperの設定を使う角度の復元も起きる。** [B]

### 切替時のNerve遷移 [B]

静的Nerveオブジェクト配列は.data VA `0x1C7D290`。新Keeperが非nullなら`0x0CB05C`でレール用オブジェクト（基点+`0x20`）を`al::setNerve(0x959AF4)`へ渡す。

新Keeperがnullなら：

1. `0x0CB080–0x0CB090`: 既にFollowのNerveならfalse返却。**この時点でkeeperポインタはnullに更新済みの場合があるため、「false＝何も変化していない」とは限らない。**
2. `0x0CB094–0x0CB0A0`: FollowRailUserCtrlのNerveかを検査。
3. FollowRailUserCtrl以外なら`0x0CB0A8–0x0CB0BC`でposer+`0x28C`=1、+`0x290`=poser+`0x1E4`の32-bit値、+`0x294`=0、+`0x298`=30を書き込む。FollowRailUserCtrlならこの初期化をスキップ。
4. `0x0CB0C0–0x0CB0C8`: Follow（基点+`0x00`）へ切り替え、true返却。

### Nerveオブジェクトを実データで照合 [B]

.dataの各8バイトはvptrを指し、vptrの先頭8バイトはexecute thunkを指す。そのthunkのtail branch先をtextで追った。

| Nerve object VA | vptr | thunk → FollowLimitメソッド |
| --- | --- | --- |
| `0x1C7D290` | `0x1C7D0D8` | `0xCC6C0` → `0xCAEE4` exeFollow |
| `0x1C7D298` | `0x1C7D118` | `0xCC7A8` → `0xCBEE8` exeWater |
| `0x1C7D2A0` | `0x1C7D158` | `0xCC7BC` → `0xCC2DC` exeWaterRadicon |
| `0x1C7D2A8` | `0x1C7D198` | `0xCC7D0` → `0xCB458` exeResetAngle |
| `0x1C7D2B0` | `0x1C7D1D8` | `0xCC7E4` → `0xCB950` exeFollowRail |
| `0x1C7D2B8` | `0x1C7D218` | `0xCC7F8` → `0xCBB64` exeFollowRailUserCtrl |
| `0x1C7D2C0` | `0x1C7D258` | `0xCC80C` → `0xCB458` exeResetAngle（別Nerve） |

**同じexeResetAngleへ飛ぶ2つのNerveオブジェクトは同一identityと見なさない。**

直接BLの呼び出し元は`0x0CAF54` exeFollow、`0x0CB690` exeResetAngle、`0x0CB9E8` exeFollowRail、`0x0CBBFC` exeFollowRailUserCtrlの4件。間接呼び出しの不存在は証明していない。

## 4. CameraAngleVerticalCtrlの専用ヒープ [B]

`FollowLimit::init`が`0x0C76CC`で0xE0バイトを確保→`0x0C76D4`でAngleCtrl ctor (`0x0C56CC`)→`0x0C76DC`でposer+`0x150`へ保存。

AngleCtrl ctorで個別確保したメモリ：

| 確保call VA | サイズ | 保存先 |
| --- | --- | --- |
| `0x0C5780` | `0x08` | `0x0C5794`でcontroller+`0x78` |
| `0x0C5798` | `0x14` | `0x0C57A4`でcontroller+`0x80` |
| `0x0C57AC` | `0x14` | `0x0C57C4`でcontroller+`0x88` |
| `0x0C57CC` | `0x0C` | `0x0C57DC`でcontroller+`0x90` |

`setRailAngleDegreeRangeAndInterp` (`0x0C616C`) は`0x0C6184`でcontroller+`0x90`の参照先+0に有効byte=1、`0x0C618C`で+4にfloat角度1、`0x0C6194`で+8にfloat角度2を書く。`resetRailAngleDegreeRange` (`0x0C626C`) は同じ専用領域の先頭byteを0にする。

**正規ctorで生成した別AngleCtrlならこの角度範囲の3フィールドは分離可能。** ただしsceneInfo/keeper/Riderの独立性は保証せず、既存インスタンスの浅いメモリコピーは避ける。[B/I]

## 5. CameraAngleVerticalCtrl::updateの入口と更新順 [B]

- 関数`0x0C5980`、size`0x1F8`。`FollowLimit::movement`中の`0x0CA174`が直接BLする。直前`0x0CA16C`でposer+`0x150`をx0、`0x0CA170`でsp+`0xE0`のstack上`CameraAngleUpdateInfo`をx1に設定。
- `0x0C5998–0x0C5A50`: 入力レコードの各wordをcontroller+`0x10`〜+`0x70`等へコピー。64-bitロードは型がポインタとは断定できず、float組等の可能性あり。
- `0x0C5A54–0x0C5A7C`: controller+`0x88`の条件と入力フラグを読み、専用領域controller+`0x78`の+4に-1/0を書き込む。
- `0x0C5A88–0x0C5B38`: Nerveの現在状態を確認して必要時に`al::setNerve`を呼ぶ。
- `0x0C5B44`: `al::NerveExecutor::updateNerve(0x9595D4)` を呼ぶ。`0x0C5B3C–0x0C5B50`: controller+`0xC0`の更新前後の差をcontroller+`0xD0`に記録。
- `0x0C5B54–0x0C5B60`: 入力の一部をcontroller+`0xA0/+0x98`へコピー。

**追加課題**: stack上のCameraAngleUpdateInfoのフィールド名・作成元、Nerve exeUserCtrl/exeWaterCtrl/exeHackFlyerCtrlが読むポインタ/書込先は未確定。これらを先に特定するまで「純正角度制限を独立に再現できた」とは判定しない。

## 6. 直接再検証手順 [B]

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)を使ってNSOハッシュ、展開SHA、動的シンボルを照合し、text.binからtext.oを作る。命令の確認範囲：

~~~bash
llvm-objdump -d --start-address=0x836ff0 --stop-address=0x837130 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xcaf88 --stop-address=0xcb0cc /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc56cc --stop-address=0xc5834 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc5980 --stop-address=0xc5b78 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc616c --stop-address=0xc629c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xcc7a8 --stop-address=0xcc820 /tmp/observer-nso-audit/text.o
~~~

以下は**実測した先頭16バイト**と.dataのNerve配列の再確認。読み取り専用。data.binの展開VAは`0x1C4E000`。

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from

root = Path("/tmp/observer-nso-audit")
text = (root / "text.bin").read_bytes()
data = (root / "data.bin").read_bytes()
assert sha256(text).hexdigest() == "ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"
prefix = {
    0x836ff0: "ff8301d1e80b00fdf85f02a9f65703a9",
    0xcaf88: "f657bda9f44f01a9fd7b02a9fd830091",
    0xc5980: "e80f1dfcf50700f9f44f01a9fd7b02a9",
    0xc616c: "f44fbea9fd7b01a9fd430091f40300aa",
    0xc56cc: "f70f1cf8f65701a9f44f02a9fd7b03a9",
    0xcc7e4: "280040f9098100d11f0100f1e003899a",
}
for va, hx in prefix.items():
    assert text[va:va+16] == bytes.fromhex(hx), hex(va)
def u64(va):
    return unpack_from("<Q", data, va - 0x1c4e000)[0]
pairs = [
    (0x1c7d0d8, 0xcc6c0), (0x1c7d118, 0xcc7a8),
    (0x1c7d158, 0xcc7bc), (0x1c7d198, 0xcc7d0),
    (0x1c7d1d8, 0xcc7e4), (0x1c7d218, 0xcc7f8),
    (0x1c7d258, 0xcc80c),
]
for i, (vptr, thunk) in enumerate(pairs):
    assert u64(0x1c7d290 + i*8) == vptr
    assert u64(vptr) == thunk
print("PASS: 6 function prefixes; 7 Nerve vptr-thunk pairs")
~~~

### 追加の静的解析ゲート

1. **P0**: CameraAngleUpdateInfoのstack上フィールド構築をmovement内で遡り、入力/targetの所有元を分類する。
2. **P0**: レールKeeper数とview1 Riderの割り当て/実使用者/破棄タイミングを静的に追跡する。
3. **P0**: 純正CameraStartInfoによる初期Nerve・前カメラ姿勢を復元し、clone側の開始条件を整理する。
4. **P1**: AngleCtrlの各exe*（特にUserCtrl/WaterCtrl/HackFlyerCtrl）で共有状態への書込がないか追跡する。
5. **P1**: calcNearestRailPos以降のcalleeの副作用を検査し、単に「探索本体にstrなし」で安全と断定しない。

C++は変更していない。ゲーム実行/フック/比較検証は行っていない。純正カメラの関数使用とTAS非干渉の証明は別問題。
