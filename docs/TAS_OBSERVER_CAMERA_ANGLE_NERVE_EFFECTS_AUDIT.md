# TAS観賞用カメラ — CameraAngleVerticalCtrl Nerve実行と書き込み先の静的監査

調査日：2026-11-01。対象：SMO 1.0.0 `main-100`。LunaKit `feature/tas-observer-camera`。**C++変更・実機/Yuzu/ゲーム実行なし。**

既存の[レール/角度状態監査](TAS_OBSERVER_CAMERA_RAIL_SWITCH_ANGLE_STATE_AUDIT.md)および[CameraAngleUpdateInfoのABI監査](TAS_OBSERVER_CAMERA_ANGLE_UPDATE_INFO_ABI_AUDIT.md)に続くP0/P1解析。今回は`CameraAngleVerticalCtrl::update`が実行する**静的Nerveオブジェクト8件の実体**と、主要exe関数の**直接書き込み先**を調べた。TAS非干渉を保証する資料ではない。

## 1. 版・証拠

- NSO SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`
- build ID: `3ca12dfaaf9c82da064d1698df79cda1`（後続16バイトは0）
- 展開text: VA0、SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`
- 展開data: VA `0x1C4E000`、SHA-256 `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`
- OdysseyDecomp固定コミット: [`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。FollowLimit側の[宣言](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/src/Camera/CameraPoserFollowLimit.h#L19-L35)とゲーム内実命令の証拠を混同しない。
- [B]は本NSOの静的データ・実命令、[I]は設計上の推論。

## 2. AngleCtrlのNerve配列は8件 [B]

`CameraAngleVerticalCtrl::update`の`0x0C5A80–0x0C5B38`は、ADRP+ADDにより**.data VA `0x01C7CF30`**を使い、`al::isNerve(0x959C58)`、`al::setNerve(0x959AF4)`を呼ぶ。続いて`0x0C5B44`で`al::NerveExecutor::updateNerve(0x9595D4)`。

この基点から8バイトずつの静的Nerveオブジェクトを実際に読み、各オブジェクトが持つvptrを読み、主vptrの`+0x00`にあるexecute thunkの実体を逆アセンブルした。`CameraPoserFollowLimit`自身のNerve配列`0x1C7D290`とは**別系統**である。

| NerveオブジェクトVA | vptr VA | execute thunk VA | 実行先（tail branchまたはinline） |
| --- | --- | --- | --- |
| `0x1C7CF30` | `0x1C7CD38` | `0x0C73F4` | `0x0C6310` `CameraAngleVerticalCtrl::exeUserCtrl` |
| `0x1C7CF38` | `0x1C7CD78` | `0x0C73FC` | `0x0C67C0` `exeWaterCtrl` |
| `0x1C7CF40` | `0x1C7CDB8` | `0x0C7404` | `0x0C6C08` `exeHackFlyerCtrl` |
| `0x1C7CF48` | `0x1C7CDF8` | `0x0C740C` | `0x0C6F50` `exeInterp` |
| `0x1C7CF50` | `0x1C7CE38` | `0x0C7414` | `0x0C70CC` `exeSnapStart` |
| `0x1C7CF58` | `0x1C7CE78` | `0x0C741C` | **thunk自体が状態操作を実装**、`0x0C7428–0x0C74BC`でAngleCtrl角度/flagを更新し条件時にsetNerve |
| `0x1C7CF60` | `0x1C7CEB8` | `0x0C74C0` | `0x0C7280` `exeSnapEnd` |
| `0x1C7CF68` | `0x1C7CEF8` | `0x0C74C8` | `0x0C6F50` `exeInterp` |

**注意**：`exeInterp`へ行く2オブジェクトは同一メソッドでも静的Nerve identityは異なる。逆に`0x0C741C`は別メソッドへtail branchしないため、名前が不明なまま`「inline処理」`として残す。3状態だけを見てAngleCtrlのNerve全体を尽くしたとみなさない。

実命令の例：

~~~asm
c73f4: ldr x0, [x1]
c73f8: b 0xc6310        ; exeUserCtrl
c73fc: ldr x0, [x1]
c7400: b 0xc67c0        ; exeWaterCtrl
c7404: ldr x0, [x1]
c7408: b 0xc6c08        ; exeHackFlyerCtrl
c740c: ldr x0, [x1]
c7410: b 0xc6f50        ; exeInterp
~~~

全て`[x1]`からAngleCtrl自身を取得してexeへ引数`x0`として渡している。[B]

## 3. 主要4つのexe関数：直接BL呼出し先 [B]

今回、textの関数区間を全走査し、直接`BL/B`で**関数区間外**へ行く呼び出しを抽出。`BLR`/virtual経由・非同期呼出しの不存在までは証明しない。

| 関数 / VA / size | 関数区間外への主な直接呼び出し |
| --- | --- |
| `exeUserCtrl` `0x0C6310` / `0x4B0` | `isFirstStep 0x959CC8`、`CameraPoserFollowLimitFunction::getRotateStickThreshold 0xCC620`、`calcRotateSpeedDegree 0xCC5E4`、`isNearZero`、`calcAngleDegree`、`lerpValue 0x920F0C`、`startTargetInterpoleByStep 0x0C5C78`、`setNerve 0x959AF4` |
| `exeWaterCtrl` `0x0C67C0` / `0x448` | `isFirstStep`、`tryNormalizeOrZero 0x91EFD8`、`isNearZero`、`getRotateStickThreshold`、`calcRotateSpeedDegree`、`normalize`、`lerpValue` |
| `exeHackFlyerCtrl` `0x0C6C08` / `0x348` | `isFirstStep`、`getRotateStickThreshold`、`calcRotateSpeedDegree`、`isGreaterEqualStep 0x959C24`、`isInRange`、`normalize`、`lerpValue` |
| `exeInterp` `0x0C6F50` / `0x17C` | `getNerveStep 0x959C8C`、`normalize`、`easeInOut`、`lerpValue`、`getRotateStickThreshold`、`calcRotateSpeedDegree`、`isGreaterEqualStep`、`setNerve` |

ここでいう`CameraPoserFollowLimitFunction`の2つは**ヘルパーのnamespace名**であり、これだけを根拠にposerやdirectorへ書き込むと断定していない。引数とcallee内部の監査が必要。

## 4. 主要4つのexe関数：書き込みベースレジスタ [B]

それぞれのプロローグは`mov x19,x0`を行い、`x19`がAngleCtrlの`this`に相当する。

| exe | 関数本体の直接`str/strb/stp/stur`書き込み先 | 具体的命令 |
| --- | --- | --- |
| `exeUserCtrl` | `x19`（AngleCtrl自身）、`sp`（ローカル一時領域）のみ | `0x0C6334` +0xB8、`0x0C633C` +0xBD、`0x0C6608` +0xC4、`0x0C6720` +0xC0 |
| `exeWaterCtrl` | `x19`、`sp`のみ | `0x0C67E4` +0xC4、`0x0C6868` +0xDC、`0x0C69D4` +0xC0 |
| `exeHackFlyerCtrl` | `x19`、`sp`、`x8`、`x20`。ただし`x8/x20`は`[x19,#0x80]`からロードされたAngleCtrl内部サブオブジェクト | `0x0C6C28–0x0C6C30`、`0x0C6CD8`、`0x0C6D44`、`0x0C6D58`、`0x0C6DB8`、`0x0C6F38` |
| `exeInterp` | `x19`、`sp`のみ | `0x0C6F94` +0xC0、`0x0C7054` +0xBC、`0x0C705C` +0xC4 |

`exeHackFlyerCtrl`の`0x0C6C28`は`ldr x8,[x19,#0x80]`、`0x0C6CE4`は`ldr x20,[x19,#0x80]`、`0x0C6D48`も同様であり、この4関数内の直接storeは**sceneInfoやCollisionDirectorをbase registerにしたものではない**。

このサブオブジェクト`AngleCtrl+0x80`は[既存初期化監査](TAS_OBSERVER_CAMERA_RAIL_SWITCH_ANGLE_STATE_AUDIT.md)の`CameraAngleVerticalCtrl` ctor `0x0C5798`で0x14バイトを別確保したもの。**同一AngleCtrlを共有・浅いコピーしない場合は、それぞれ別メモリを指せる**。[B/I]

**限定的な結論**：この4つのexe関数本体の**直接書き込み**だけからはsceneInfo、CameraDirector、CollisionDirectorへのstoreは見えない。ただし、calleeが書き換える状態、`setNerve`が行う仮想dispatch、共有のcamera入力/targetを生成する元、再入性はこの直接storeリストの範囲外。**「副作用ゼロ」「TASに絶対干渉しない」とは主張しない**。

## 5. 純正の制限を省略できない理由 [B/I]

1. `update(0x0C5980)`の`0x0C5B44`で**Nerveを必ず更新する経路**がある。呼び出し回数を増やすとuser/水中/flyer/補間のステップが進む可能性。[B/I]
2. `exeUserCtrl`と`exeWaterCtrl`はstick閾値・速度・正規化と補間を使うため、単純なEuler角の足し引きに置換しても純正制約を保持できない。[B/I]
3. `exeHackFlyerCtrl`は専用`+0x80`サブオブジェクトの値・カウンタ/フラグを変える。AngleCtrlだけを浅くコピーすると**同じ状態を共有する**。[B/I]
4. Nerveは**8 identity**を持ち、同じ`exeInterp`実体に着地しても状態idは別。[B]
5. inputの分離は`calcCameraRotateStick`のper-view入力経路に従う。AngleUpdateInfoが値コピーでも、そのコピーがTAS入力を読んでいたら独立とはいえない。[B/I]

## 6. 読み取り専用再現手順 [B]

[再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)でNSO全体とtext/dataのSHA照合後、以下の範囲を逆アセンブル：

~~~bash
llvm-objdump -d --start-address=0xc5980 --stop-address=0xc5b78 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc6310 --stop-address=0xc67c0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc67c0 --stop-address=0xc6c08 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc6c08 --stop-address=0xc6f50 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc6f50 --stop-address=0xc70cc /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc73f4 --stop-address=0xc74d0 /tmp/observer-nso-audit/text.o
~~~

静的8-object/vptr/execute関係とエントリバイトの読み取り専用検査：

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
root=Path("/tmp/observer-nso-audit")
t=(root/"text.bin").read_bytes()
d=(root/"data.bin").read_bytes()
assert sha256(t).hexdigest()=="ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"
assert sha256(d).hexdigest()=="761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586"
prefix={
  0xc6310:"ff0301d1e923016df44f02a9fd7b03a9",
  0xc67c0:"ff4301d1e923026df44f03a9fd7b04a9",
  0xc6c08:"ea0f1cfce923016df44f02a9fd7b03a9",
  0xc6f50:"e923bd6df44f01a9fd7b02a9fd830091",
}
for va,hx in prefix.items():assert t[va:va+16]==bytes.fromhex(hx),hex(va)
def u64(va):return unpack_from("<Q",d,va-0x1c4e000)[0]
expected=[
 (0x1c7cd38,0xc73f4),
 (0x1c7cd78,0xc73fc),
 (0x1c7cdb8,0xc7404),
 (0x1c7cdf8,0xc740c),
 (0x1c7ce38,0xc7414),
 (0x1c7ce78,0xc741c),
 (0x1c7ceb8,0xc74c0),
 (0x1c7cef8,0xc74c8),
]
for i,(vptr,execute) in enumerate(expected):
    assert u64(0x1c7cf30+i*8)==vptr
    assert u64(vptr)==execute
print("PASS: 8 AngleCtrl Nerve objects, 4 function prefixes")
~~~

オフラインで各関数に直接`BL`を列挙する際、実命令の`B` tail-callも確認すること。`BL`だけでvirtual/indirectの不存在を結論しない。

## 7. 次の優先解析ゲート

- **P0**: `NerveExecutor::updateNerve`、`setNerve`の**仮想呼出し先まで**追い、8静的Nerveオブジェクトが共有状態を書かないかチェックする。
- **P0**: `CameraAngleVerticalCtrl::start`、`startTargetInterpoleByStep`、`startWaterCtrl`、`exeSnapStart/End`、inline `0x0C741C`のcalleeを含めて全storeを分類する。
- **P0**: camera input / target collision / sceneInfoが、observer cloneの専用holder・per-view indexを通っているか別途監査。pure-lookingなangle getterだけで独立とはいえない。
- **P1**: `CameraAngleUpdateInfo::chaseToSubTarget`の`+0x58/+0x5C/+0x60`がどのNerveと条件で消費されるかを確定する。
- **P1**: レール/2D/water/キャプチャ固有の角度制限と描画・カリングの独立性は未検証。

静的に確定したのは今回列挙した実命令・静的オブジェクト関係。TASとobserverのフレーム同一性と副作用ゼロを判定するには**今後別途の検証**が必要であり、今は実装しない。
