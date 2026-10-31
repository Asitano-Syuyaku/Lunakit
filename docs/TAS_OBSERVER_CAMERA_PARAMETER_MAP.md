# TAS観賞用カメラ — ゲーム純正のカメラ設定BYMLキー逆引き

日付：2026-11-01。対象：ユーザー保有`main-100`（SMO 1.0.0）。[検証手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)、[根拠台帳](TAS_OBSERVER_CAMERA_PROVENANCE.md)。**OdysseyDecompの未復元コードを推測で補ったものではなく、NSOから読み出した命令のデータ参照とRODATA文字列を組にした結果**。

> 重要：これは`CameraPoserFollowLimit`／`CameraAngleVerticalCtrl`が**読み得るキー名**の一覧。全ステージで有効な値・存在するパラメータ・プレイヤー入力時の挙動を証明するものではない。実際のステージ側BYMLは本調査で解析していない。

## 1. 関数と読み取りAPIの特定

- `CameraPoserFollowLimit::loadParam(const al::ByamlIter&)`：text VA `0x0C7934`、サイズ `0x54C`。
- `CameraAngleVerticalCtrl::loadParam(const al::ByamlIter&)`：text VA `0x0C583C`、サイズ `0xD0`。FollowLimitの`0x0C7D04`から呼ばれる。
- `al::tryGetByamlBool(bool*,const ByamlIter&,const char*)`：`0xA2F10C`。
- `al::tryGetByamlF32(float*,const ByamlIter&,const char*)`：`0xA2E584`。
- `al::getByamlKeyFloat(const ByamlIter&,const char*)`：`0xA2F18C`。
- `ByamlIter::tryGetIterByKey`：`0xA2C604`。

列の「call VA」はBYML関数を呼ぶ`BL`命令の位置。「文字列 VA」は`ADRP`と`ADD`で渡される、実際の`.rodata`内のキー名がある場所。キー名の一致は両者を確認してから確定させた。[B]

## 2. FollowLimit::loadParamで直接取り出せる30キー

| call VA | 文字列VA | BYMLキー | 呼び出しAPIの値 |
| --- | --- | --- | --- |
| `0x0C797C` | `0x018242B2` | `IsValidCtrlDistance` | bool |
| `0x0C799C` | `0x018242C6` | `DistanceByUser` | float |
| `0x0C79B0` | `0x018242D5` | `IsBlendFollowAndParallel` | bool |
| `0x0C79C4` | `0x018242EE` | `IsInvalidInWater` | bool |
| `0x0C79D8` | `0x018242FF` | `IsInvalidRequestSetAngleV` | bool |
| `0x0C79EC` | `0x01824319` | `IsInvalidSubTargetTurn` | bool |
| `0x0C7A04` | `0x01824330` | `IsInvalidSearchCollisionParts` | bool |
| `0x0C7A74` | `0x0182434E` | `IsSetTargetBackAngleH` | bool |
| `0x0C7A90` | `0x01824490` | `MultiStartAngleDegreeH` | ByamlIter |
| `0x0C7BF0` | `0x01824364` | `IsSetAngleV` | bool |
| `0x0C7C0C` | `0x01824370` | `StartAngleDegreeV` | float |
| `0x0C7C34` | `0x01824503` | `IsClampAngleOffsetH` | bool |
| `0x0C7C50` | `0x01824517` | `MinAngleOffsetH` | float |
| `0x0C7C74` | `0x018244A7` | `IsClampAngleOffsetH2D` | bool |
| `0x0C7C90` | `0x018244BD` | `MinAngleOffsetH2D` | float |
| `0x0C7CA4` | `0x018244CF` | `MaxAngleOffsetH2D` | float |
| `0x0C7CC4` | `0x018244E1` | `IsClampAngleH` | bool |
| `0x0C7CE0` | `0x018244EF` | `MinAngleH` | float |
| `0x0C7CF4` | `0x018244F9` | `MaxAngleH` | float |
| `0x0C7D1C` | `0x01824382` | `IsInvalidOutWaterResetAngleV` | bool |
| `0x0C7D3C` | `0x0182439F` | `OutWaterResetAngleV` | float |
| `0x0C7D50` | `0x018243B3` | `IsInvalidWaterAutoCtrlAngleV` | bool |
| `0x0C7D6C` | `0x018243D0` | `IsInvalidSlopeSnapAngleV` | bool |
| `0x0C7D8C` | `0x01824401` | `IsApplyStartMovingDirOffset` | bool |
| `0x0C7DA4` | `0x0182441D` | `IsValid2DGalaxy` | bool |
| `0x0C7DE4` | `0x018243E9` | `IsInvalidDistanceChaser` | bool |
| `0x0C7DFC` | `0x0182442D` | `IsSetClimbPoleAngleV` | bool |
| `0x0C7E18` | `0x01824442` | `ClimbPoleAngleV` | float |
| `0x0C7E30` | `0x01824452` | `MaxMovingDirOffset` | float |
| `0x0C7E44` | `0x01824465` | `MovingDirOffsetChaseRate` | float |

**条件つきの動的キーは別扱い。** `0x0C7A38`、`0x0C7A54`、`0x0C7B0C`、`0x0C7B28`、`0x0C7B88`、`0x0C7BA4`、`0x0C7BC0`、`0x0C7BDC` はキー文字列への固定参照ではなく、`poser+0x1C8/+0x1D0/+0x1D8`に設けた設定用オブジェクトからキー名ポインタを読み出す。ここを「キー不明=読み取らない」と解釈してはならない。関連して`MultiStartAngleDegreeH`は`ByamlIter`として子要素を読み取る経路を持つ。

## 3. CameraAngleVerticalCtrl::loadParamの7キー

| call VA | 文字列VA | BYMLキー | 呼び出しAPIの値 |
| --- | --- | --- | --- |
| `0x0C5860` | `0x018241FF` | `DefaultAngle` | float |
| `0x0C5878` | `0x0182420C` | `IsSetAngleRangeV` | bool |
| `0x0C5898` | `0x0182421D` | `MinAngle` | float |
| `0x0C58AC` | `0x01824226` | `MaxAngle` | float |
| `0x0C58C0` | `0x0182422F` | `WaterNeutralAngle` | float |
| `0x0C58D4` | `0x01824241` | `IsValidAutoLook` | bool |
| `0x0C58E8` | `0x01824251` | `IsInvalidHackFlyerCtrl` | bool |

この7キーは**FollowLimit本体から呼び出される別コンポーネントの設定**であり、FollowLimitの直接30キーとは異なる。垂直角度の範囲、デフォルト角度、水中の中立角度、オートルックなどを制御する意図の名前を持つが、各値の適用条件・算式は`CameraAngleVerticalCtrl::update`（`0x0C5980`）側でさらに確認する必要がある。

## 4. 追加で追跡できた実際の設定反映経路

### 4.1 `IsInvalidSearchCollisionParts` のColliderへの転送

- `0x0C7A04`でBYML boolを読み取り、存在しtrueなら`0x0C7A14 ldr x8,[poser,#0x190]`→`0x0C7A1C strb w9,[x8,#0x48D]`で派生Colliderへフラグを設定。
- `CameraArrowCollider::update`は`0x972B40`で同フラグを読み、trueなら衝突配列検索をスキップする。詳細な3分岐は[衝突状態遷移資料](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)参照。

### 4.2 `IsValid2DGalaxy` による2D専用部品の生成

`0x0C7DA4`でキーを読み、キーが存在しtrueのとき：

```asm
c7da8: tbz  w0, #0, 0xc7de8
c7dac: ldrb w8, [x21]
c7db0: cbz  w8, 0xc7de8
c7db4: mov  w0, #0x70
c7db8: bl   0x72cbd8          ; operator new
c7dc0: bl   0x9813e0         ; CameraVerticalAbsorber2DGalaxy::ctor
c7dc8: str  x21,[poser,#0x170]
c7dcc: bl   0x83603c         ; offVerticalAbsorb
```

つまり2Dモードは単なる「高度制限の係数変更」ではなく、**専用の`CameraVerticalAbsorber2DGalaxy`を別途確保する分岐**を含む。今後observerカメラで純正の2D制限まで扱うなら、この部品の初期化とstart/update経路も独立性監査対象。[B]

### 4.3 水中・レール・特殊ステージの条件は別々

例えば`IsInvalidInWater`、`IsInvalidOutWaterResetAngleV`、`IsInvalidWaterAutoCtrlAngleV`、`IsInvalidSlopeSnapAngleV`、`IsSetClimbPoleAngleV`は別のキー。すべてを「カメラのvertical clamp」1個の値で置き換えることは、純正挙動の再現にはならない。[キー名B・設計判断I]

## 5. CodexによるRODATA文字列の独立検証

[オフライン再検証手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)で生成した`rodata.bin`が必要。以下はこの文書の2・3節にある**37個のキー文字列と仮想アドレスの全対**を検査するコード。

```python
from pathlib import Path
ro = Path("/tmp/observer-nso-audit/rodata.bin").read_bytes()
base = 0xBF2000
checks = [
    (0x018242B2, "IsValidCtrlDistance"),
    (0x018242C6, "DistanceByUser"),
    (0x018242D5, "IsBlendFollowAndParallel"),
    (0x018242EE, "IsInvalidInWater"),
    (0x018242FF, "IsInvalidRequestSetAngleV"),
    (0x01824319, "IsInvalidSubTargetTurn"),
    (0x01824330, "IsInvalidSearchCollisionParts"),
    (0x0182434E, "IsSetTargetBackAngleH"),
    (0x01824490, "MultiStartAngleDegreeH"),
    (0x01824364, "IsSetAngleV"),
    (0x01824370, "StartAngleDegreeV"),
    (0x01824503, "IsClampAngleOffsetH"),
    (0x01824517, "MinAngleOffsetH"),
    (0x018244A7, "IsClampAngleOffsetH2D"),
    (0x018244BD, "MinAngleOffsetH2D"),
    (0x018244CF, "MaxAngleOffsetH2D"),
    (0x018244E1, "IsClampAngleH"),
    (0x018244EF, "MinAngleH"),
    (0x018244F9, "MaxAngleH"),
    (0x01824382, "IsInvalidOutWaterResetAngleV"),
    (0x0182439F, "OutWaterResetAngleV"),
    (0x018243B3, "IsInvalidWaterAutoCtrlAngleV"),
    (0x018243D0, "IsInvalidSlopeSnapAngleV"),
    (0x01824401, "IsApplyStartMovingDirOffset"),
    (0x0182441D, "IsValid2DGalaxy"),
    (0x018243E9, "IsInvalidDistanceChaser"),
    (0x0182442D, "IsSetClimbPoleAngleV"),
    (0x01824442, "ClimbPoleAngleV"),
    (0x01824452, "MaxMovingDirOffset"),
    (0x01824465, "MovingDirOffsetChaseRate"),
    (0x018241FF, "DefaultAngle"),
    (0x0182420C, "IsSetAngleRangeV"),
    (0x0182421D, "MinAngle"),
    (0x01824226, "MaxAngle"),
    (0x0182422F, "WaterNeutralAngle"),
    (0x01824241, "IsValidAutoLook"),
    (0x01824251, "IsInvalidHackFlyerCtrl"),
]
for address, expected in checks:
    p = address - base
    assert 0 <= p < len(ro), hex(address)
    actual = ro[p:ro.index(b"\x00", p)].decode("utf-8")
    assert actual == expected, (hex(address), expected, actual)
print(f"PASS: {len(checks)} exact native camera parameter strings")
```

文字列一致は`ADRP/ADD`からのキー参照先を保証するための追加確認。必要なら`llvm-objdump -d --start-address=... --stop-address=...`で各callの前数命令を確認すること。固定文字列が存在しても、そのBYML値がステージに存在するかは別途検証が必要。

## 6. 実装前のチェック項目

1. clone生成では`CameraDirector::createCamera`の純正パラメータ読み込みを保持する。単に`FollowLimit`をnewして固定角度で回すのは本来のステージ設定を失う。
2. `CameraAngleVerticalCtrl`も独立cloneの所有メモリか確認。元カメラの角度制御器を共有させない。
3. `MultiStartAngleDegreeH`と`poser+0x1C8/+0x1D0/+0x1D8`の動的キー群を別途解析し、ステージごとの差の原因を絞る。
4. `IsValid2DGalaxy`で生成される`+0x170`の部品のコンストラクタ／start/update／破棄／sceneInfo参照を追跡する。
5. ゲーム実行中のキーの実値はこのNSOの実命令解析からは分からないため、別途アーカイブ内のBYMLデータがある場合のみ確認し、推測で埋めない。
