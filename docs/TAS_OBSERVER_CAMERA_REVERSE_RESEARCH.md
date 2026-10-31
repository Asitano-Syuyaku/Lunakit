# TAS観賞用カメラ：SMO 1.0.0 静的逆アセンブル調査・実装判断資料

> **最新の資料構成**：[Codex用インデックス](TAS_OBSERVER_CAMERA_RESEARCH_INDEX.md) → [出典台帳](TAS_OBSERVER_CAMERA_PROVENANCE.md) → [NSO再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)。新規の[仮想関数・レール・開始条件](TAS_OBSERVER_CAMERA_VTABLE_RAIL_START_AUDIT.md)、[衝突フラグと状態遷移](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)、[純正設定37キー](TAS_OBSERVER_CAMERA_PARAMETER_MAP.md)、[2D Galaxy専用処理](TAS_OBSERVER_CAMERA_2D_GALAXY_AUDIT.md)も参照。

更新日：2026-11-01  
対象：LunaKit `feature/tas-observer-camera`（調査時HEAD `7825d1058d1ad553e22fc3a36f8a01deb3e7e050`）  
入力：ユーザー提供の `main-100`（Nintendo Switch NSO、Super Mario Odyssey 1.0.0）  
比較対象：[MonsterDruide1/OdysseyDecomp](https://github.com/MonsterDruide1/OdysseyDecomp)  
**状態：調査専用。実装・ゲーム側フック・実機／Yuzuでの追加実行検証なし。**

> **検証の入口**：この資料の各結論が「どこから来たか」は[出典・アドレス・行番号台帳](TAS_OBSERVER_CAMERA_PROVENANCE.md)を、同じ`main-100`からの再現コマンドは[NSOオフライン再検証](TAS_OBSERVER_CAMERA_REPRODUCE.md)を、追加の`FollowLimit`可変オブジェクトと衝突共有状態は[副作用監査](TAS_OBSERVER_CAMERA_SIDE_EFFECT_AUDIT.md)を参照。OdysseyDecompの参照コミットは`696db2ff5ed558b053c753de420504b8682f24b0`。`main-100`のSHA-256は`e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`。**NSO由来の解析とゲーム上の安全性は分けて扱う。**

この資料は [TAS_OBSERVER_CAMERA_PLAN.md](TAS_OBSERVER_CAMERA_PLAN.md) の実装前調査を具体化するもの。TASの本来のカメラ／ゲーム進行を完全に維持し、観賞用だけが独立入力で動き、壁・角度・距離・レール・水中・ステージ固有制限をゲーム純正の仕組みでなるべく再現することが目標。**「カメラ複製が成功した」と「安全に更新できる」は別の命題である。**

## 0. 根拠の区分と再現条件

- **[NSO]**：提供バイナリの命令・動的シンボルを直接確認。
- **[Decomp]**：OdysseyDecompの公開ソース／ヘッダーと照合。完全一致でない部分や未実装の関数もある。
- **[LunaKit]**：調査時ブランチのコード／計画書で確認。
- **[推定]**：設計判断であり実行時安全性の証明ではない。
- **[未検証]**：追加静的解析またはゲーム実行環境での比較が必要。

NSOヘッダー `NSO0`、build ID先頭16バイト `3CA12DFAAF9C82DA064D1698DF79CDA1`（残り16バイトはゼロ）、展開した `.text`、`.rodata`、`.data` の各SHA-256とヘッダー記載値が一致。[NSO]  
`MOD0` の `DT_HASH` による動的シンボル表エントリ数は **91,231**。以下のアドレスはすべて**このNSOのtext相対仮想アドレス**で、実行中の絶対ポインタ／他バージョンのオフセットではない。AArch64の `BL` は直接呼び出しのみ。仮想関数 `BLR` の参照先は呼び出し元一覧に現れない。

## 1. 結論：採用候補と不可の方式

| 方式 | 現時点の判断 | 根拠 |
| --- | --- | --- |
| `CameraDirector::update()` をTAS用とは別にもう1回呼ぶ | 不採用 | 共有ターゲット・衝突・切替リクエストまで再更新 [NSO/Decomp] |
| view 1の`CameraPoseUpdater`を普通にActive化 | 不採用 | `mIsMainView=1`から登録ビューの`isValid`変更、カリングへの波及 [NSO/Decomp] |
| 基底`CameraPoser::movement()`だけ使用 | 不十分 | `FollowLimit`派生処理とその独自状態が欠落 [NSO/Decomp] |
| 基底`CameraPoser::calcCameraPose()`だけ使用 | 不十分 | `FollowLimit`独自の補正と専用Collider適用が欠落 [NSO] |
| 未登録・未開始の純正`FollowLimit` cloneを独立可変状態で更新し、描画だけへ反映 | **有力な研究候補** | カメラ生成は既存の診断で成功。ただし所有権／共有副作用／表示を未検証 |
| 観賞用の独立`CameraPoserSceneInfo`＋専用入力 | **要調査** | 入力参照がsceneInfo経由。ただし`init()`後の単純な差し替えは未保証 |

## 2. 主要アドレス表

| 関数 | text VA | size |
| --- | ---: | ---: |
| `al::CameraDirector::init` | `0x83108C` | `0x404` |
| `al::CameraDirector::createCamera` | `0x831860` | `0x130` |
| `al::CameraDirector::update` | `0x831994` | `0x274` |
| `al::CameraDirector::setViewCameraInput` | `0x831F74` | `0x10` |
| `al::CameraPoseUpdater::update` | `0x83794C` | `0x13C` |
| `al::CameraPoseUpdater::trySwitchCamera` | `0x837A88` | `0x2EC` |
| `al::CameraPoseUpdater::exeActive` | `0x837F90` | `0x22C` |
| `al::CameraPoser::appear` | `0x833534` | `0xE4` |
| `al::CameraPoser::movement` | `0x833618` | `0x448` |
| `CameraPoserFollowLimit::init` | `0x0C7640` | `0x2D0` |
| `CameraPoserFollowLimit::start` | `0x0C7E80` | `0xCF4` |
| `CameraPoserFollowLimit::movement` | `0x0C8E08` | `0x18E8` |
| `CameraPoserFollowLimit::update` | `0x0CA8B0` | `0x1B0` |
| `CameraPoserFollowLimit::calcCameraPose` | `0x0CAA60` | `0x6C` |
| `CameraPoserFollowLimit::trySwitchLimitObj` | `0x0CAF88` | `0x144` |
| `al::CameraArrowCollider::start` | `0x972448` | `0x28` |
| `al::CameraArrowCollider::update` | `0x972470` | `0x96C` |
| `al::CameraArrowCollider::makeLookAtCamera` | `0x972E08` | `0xDC` |
| `al::CameraTargetHolder::update` | `0x83AF70` | `0xF4` |
| `al::CameraInputHolder::getInput` | `0x832530` | `0x18` |
| `alCameraPoserFunction::calcCameraRotateStick` | `0x837130` | `0x7C` |
| `al::ClippingJudge::update` | `0x842BC8` | `0x9C` |

[NSO] シンボルのmangled nameと関数サイズ、エントリを照合。

## 3. 新規に重要と判明したこと：FollowLimitには**別系統のCollider**がある

通常の基底 `CameraPoser` が持つ `mArrowCollider` と、`FollowLimit`固有のColliderは**同じメンバーではない**。[NSO]

- `CameraPoser`基底側のColliderポインタは `poser+0xD0`。基底`movement`は`0x83395C`でこのポインタを検査し、条件が通ると`0x833A30`で`CameraArrowCollider::update`を呼ぶ。
- `FollowLimit::init`は`0x0C76E0`付近でサイズ`0x490`の別オブジェクトを確保し、`0x0C7700`でColliderコンストラクタを呼び、**`0x0C7708`で`poser+0x190`へ格納**する。
- `FollowLimit::movement`末尾では`0x0CA580`で`poser+0x190`を読み、`0x0CA590`でそれを`CameraArrowCollider::update`の`this`として渡す。直前`0x0CA540`～`0x0CA564`には条件分岐がある。
- 基底`movement`と`FollowLimit::movement`の双方にCollider更新のコードがあるが、**異なるスロットであり、「同じColliderを毎フレーム二重更新する」とは言えない**。基底スロットがnullの場合は基底側は更新しない。
- `FollowLimit::start`も`0x0C88CC`で独自Colliderを開始する。基底`appear`は`poser+0xD0`を検査して別の`start`経路を持つ。

**実装含意**：独立cloneの状態監査では `+0xD0` と `+0x190` を混同しない。単純な基底Colliderの状態比較だけでは、実際のFollowLimit衝突器の隔離を確認できない。[推定]

また`FollowLimit::init`内では、`+0x150`に`CameraAngleVerticalCtrl`相当の新規ポインタを格納し、`+0x178`など派生領域にも状態を確保・初期化している。[NSO] これらをメモリコピーして共有する方式は避ける。

## 4. 正常な更新経路と「呼ばない方がよい関数」

[NSO + OdysseyDecomp CameraPoseUpdater.cpp/CameraPoser.cpp]

通常の起動と姿勢更新は、概念的に次の順序となる。

1. `CameraPoseUpdater::trySwitchCamera`（`0x837A88`）がswitcherからticketを得て、対象poserへ`CameraViewInfo`を渡し、`CameraPoser::appear`（`0x837D24`から呼ぶ）で開始する。続けて補間を開始する。
2. `CameraPoser::appear`（`0x833534`）はActive状態を設定し、角度制御を初期化し、**virtual `start(info)`**（`0x8335B0`の`BLR`）を呼ぶ。条件により基底Collider／吸収器等も開始する。
3. `CameraPoseUpdater::exeActive`（`0x837F90`）はvirtual `poser->movement()`（`0x838060`）、virtual `poser->calcCameraPose()`（`0x838074`）の後、補間／画角／updater姿勢を更新する。
4. `FollowLimit::movement`（`0x0C8E08`）はターゲット、スティック、カメラ角度・距離・補間、レール、水中、地形などの複雑な更新を含む。**`0x0C9A08`で基底`CameraPoser::movement`を呼ぶ。**
5. 基底`CameraPoser::movement`は`0x833754`にvirtual `update()`呼び出しを持つため、この経路で`FollowLimit::update`が呼ばれる。[NSO/Decomp]

**したがって、独立更新で派生`movement()`を呼んだあとさらに派生`update()`を手動で呼ぶと、通常の更新順から外れ二重更新になり得る。** [推定]

一方、updaterそのものを流用すると次の書き込みを行う：

- `exeActive`は最初のステップに `updater+0x38` の`mIsMainView`を`1`にする（`0x837FB4`）。
- `CameraPoseUpdater::update`は`0x8379C8`でそれを読み、登録された`CameraViewInfo+0x4` (`isValid`) へ`0x8379D0`で書く。
- 同メソッドはswitcher、Nerve、シェーカー、投影、ビュー状態まで更新する。[NSO/Decomp]

従って登録view1のupdater全体を起動せず、独立poserの`appear`、`movement`、`calcCameraPose`の前提条件と依存ポインタを調べる案が優先。ただし**この3関数を手動実行すれば安全と証明したわけではない**。

## 5. FollowLimit専用の姿勢計算：基底と同一ではない

`CameraPoserFollowLimit::calcCameraPose`（`0x0CAA60`）で直接確認できる呼び出し順：[NSO]

| VA | 呼び出し／意味 |
| --- | --- |
| `0x0CAA74` | 基底`makeLookAtCameraPrev` |
| `0x0CAA80` | 基底`makeLookAtCameraPost` |
| `0x0CAA8C` | 派生専用の内部補正関数 `0x0CA7E0`（シンボルなし、役割は要追跡） |
| `0x0CAAAC`～`0x0CAAB4` | 条件成立時、`poser+0x190`のColliderに`makeLookAtCamera`を依頼 |
| `0x0CAAC8` | 基底`makeLookAtCameraLast`へのtail branch |

基底`CameraPoser::calcCameraPose`（OdysseyDecomp）では`Prev → virtual makeLookAtCamera → Post → 基底Collider → Last`という別の組み合わせになっている。**派生メソッドの代わりに基底の姿勢計算を直接呼ぶと純正FollowLimitの状態を再現できない**。[NSO/Decomp]

`FollowLimit::start`（`0x0C7E80`、`0xCF4`）は前カメラ角度・前ポーズ、現在ターゲット、地形の初回衝突、レール／距離曲線、水中状態、各種補間に依存する。例：

- `0x0C7EE4`：`calcTargetTrans`
- `0x0C7F08`：`isExistNextPoseByPreCamera`
- `0x0C8118`：`checkFirstCameraCollisionArrow`
- `0x0C8588`：同じく初回衝突
- `0x0C88CC`：FollowLimit専用Colliderの`start`
- `0x0C89AC`：`tryStartWater`

**未開始cloneをそのまま`movement`することも、適当なゼロ初期値で`start`することも安全とみなせない**。正規の`CameraStartInfo`とビュー・シーン情報・ターゲットの一貫性を確認する必要がある。

### 5.1 内部補正 `0x0CA7E0` の追跡結果（追加確定）

`0x0CA7E0` は動的シンボル名を持たないが、AArch64命令から**FollowLimitの姿勢を補間する処理**と判明した。[NSO]

- `0x0CA7F8`で第1引数オブジェクトの`+0x64`（進行ステップ相当）を読み、`+0x68`（終端ステップ相当）と比較。進行ステップが1未満なら`0x0CA89C`へ分岐し、補間計算を飛ばす。
- `0x0CA814`で`al::normalize(int,int,int)`（`0x920A78`）、`0x0CA820`で`al::hermiteRate(float,float,float)`（`0x920DC8`）を呼び、補間率を計算する。
- `0x0CA854`と`0x0CA868`で`al::lerpVec`（`0x921228`）を呼ぶ。
- `0x0CA870`〜`0x0CA898`で第2引数の`sead::LookAtCamera`（姿勢出力）のベクトル領域へ書き戻す。出力メンバーの`+0x38`、`+0x44`が処理対象。
- `FollowLimit::calcCameraPose`から`0x0CAA8C`でこの処理が呼ばれ、`movement`中の一時カメラ計算からも`0x0CA570`で呼ばれる。[NSO]

**意味**：この内部補正を飛ばして基底クラスの`calcCameraPose`で代用すると、純正FollowLimit特有のスムーズな姿勢遷移を再現できない。ステップや保存ポーズの初期化条件は別途追跡が必要。[推定]

## 6. 入力分離の実際のロード経路（ポインタオフセット）

`alCameraPoserFunction::calcCameraRotateStick`（`0x837130`）は次の参照を行う。[NSO/Decomp]

```text
CameraPoser* p
  [p + 0xA0]          -> CameraPoserSceneInfo*
  [sceneInfo + 0x20]  -> CameraInputHolder*
  [p + 0xA8]          -> CameraViewInfo*
  [viewInfo + 0x00]   -> index (s32)
  [inputHolder + 0x08] -> per-view ICameraInput* array
  input[index] がnullなら [inputHolder + 0x00] のdefault入力
  ICameraInput vtable -> calcInputStick()
  sceneInfo->flagCtrl の反転設定を出力に適用
```

命令根拠：`0x83309C`の`ldr [x0,#0xA0]`と`ldr [x8,#0x20]`、`0x83714C`の`ldr [x20,#0xA8]`、`0x837150`の`ldr w1,[x8]`、`0x837154`の`bl 0x832530`、`0x837164`の`blr`。 `CameraInputHolder::getInput`（`0x832530`）は配列に対して**添字の範囲検査なし**。[NSO]

`CameraDirector::setViewCameraInput`（`0x831F74`）もスロットを直接上書きするのみで、登録先や寿命を検査しない。

設計上の帰結：[推定]
- 「view1のindexだけを使う」のは入力分離を意味しない。空のslot1ではdefault入力にフォールバックする。
- 専用`CameraPoserSceneInfo`を用意して`inputHolder`のみ観賞用に分ける方法は候補。ただし少なくともindex1を有効に持つholderと、その寿命管理が必要。
- `CameraPoserSceneInfo`は`sizeof=0x60`。`inputHolder+0x20`、`targetHolder+0x28`、`flagCtrl+0x30`、`requestParamHolder+0x38`、`targetCollideInfoHolder+0x40`の各フィールドは、**何を共有すると危険か**の確認対象となる。
- `createCamera`は初期化時に元のsceneInfoを設定して下位オブジェクトを作る。**生成後に`poser->mSceneInfo`だけ差し替えても、下位オブジェクトが旧ポインタを保持していない保証はない**。初期化時の参照キャッシュの調査が必要。

`PlayerCameraFunction::calcCameraMoveInput`（`0x57309C`）は別に存在するが、上の`calcCameraRotateStick`経路と混同しない。`BL`呼び出し元がないことは「使われていない」証拠にはならない（virtual/hook/アドレス参照の可能性）。

## 7. 衝突クエリ：専用Colliderでも共有サービスの可能性

`CameraArrowCollider::update`（`0x972470`）の末尾には次の呼び出しが存在する。[NSO]

| VA | 関数 |
| --- | --- |
| `0x972D7C` | `alCollisionUtil::searchCollisionParts` |
| `0x972D84` | `alCollisionUtil::getCollisionPartsPtrArray` |
| `0x972D94` | `alCollisionUtil::validateCollisionPartsPtrArray` |
| `0x972DB4` | 条件成立時、同`validateCollisionPartsPtrArray` |
| `0x972DBC` | 条件成立時、`invalidateCollisionPartsPtrArray` |
| `0x972D9C` | `NerveExecutor::updateNerve`（Collider内部状態の更新） |

`validate`と`invalidate`は、衝突対象配列の管理処理であり、**この場だけで読み取り専用・再入可能とは証明できない**。[推定]  
`FollowLimit::init`は専用Colliderへシーンの`CollisionDirector`ポインタを渡すため、Colliderインスタンスが独立でも、ワールド衝突サービス／参照先がすべて独立とは限らない。

絶対に必要な次の解析：`0x84758C`（検索処理の下流）、`0x8475C8`（validateの下流）、`0x8475DC`（invalidateの下流）、Colliderが持つ`CollisionDirector`経由の状態変更。**描画フックからの衝突計算（スレッド／更新順が不明）は、調査段階では避ける**。

### 7.1 `CollisionDirector` の**共有ポインタ書き換えを実命令で確認**（追加確定）

さらに`alCollisionUtil`の先にある`al::CollisionDirector`を追跡した結果、以下は**読み取り専用ではなく、`CollisionDirector`そのものに書き込む処理**だと確認できた。[NSO]

```asm
; CollisionDirector::validateCollisionPartsPtrArray (0x8475C8)
0x8475C8  ldr x8, [x0, #0x18]
0x8475CC  str x1, [x8, #0x08]
0x8475D0  ldr x8, [x0, #0x18]
0x8475D4  str x8, [x0, #0x08]
0x8475D8  ret

; CollisionDirector::invalidateCollisionPartsPtrArray (0x8475DC)
0x8475DC  ldr x8, [x0, #0x10]
0x8475E0  str x8, [x0, #0x08]
0x8475E4  ret
```

`validate`は`director+0x18`が指す領域の`+0x08`へ引数を書き、**`director+0x08`を切り替える**。`invalidate`は`director+0x08`へ`director+0x10`の値を戻す。この書き込みは仮説ではない。[NSO]

さらに`CameraArrowCollider::update`は`0x972D94`で`validate`し、`0x972DA4`で**Collider側の`+0x48D`を条件判定**して、`0x972DB4`の2回目の`validate`と`0x972DBC`の`invalidate`を通るかを選ぶ。したがって「必ず無条件に元へ戻す」とも断定できない。どの分岐が発火するか、戻すべき基準状態が何かを追跡する必要がある。[NSO]

**実装上の最重要リスク**：cloneのColliderを独立生成しても、共通の`CollisionDirector`を渡す限り、そのクエリはシーンの管理ポインタを書き換える。ゲーム本来の更新順・同時処理との干渉を排除する証明が必要であり、描画中／非ゲーム更新スレッドからの単独実行は現時点で採用しない。[推定]

## 8. ターゲット・ビュー・クリッピング・描画

- `CameraDirector::update`（`0x831994`）は`0x8319B8`で`CameraTargetHolder::update`、`0x831A74`でターゲット衝突データ更新、`0x831BD0`で各`CameraPoseUpdater::update`、`0x831BE8`でエリア切替を処理する。[NSO]
- `CameraTargetHolder::update`は各ターゲット自身の`update()`を呼ぶ。[Decomp] **主Director全体の2回目更新は共通可変状態も2回更新するため禁物。**
- `CameraPoseUpdater::exeActive`が`mIsMainView`を変更し、`update`が登録`CameraViewInfo::isValid`を変更する。[NSO] `ClippingJudge::update`は有効なビューをすべて使ってフラスタム判定する。[Decomp]
- `ClippingJudge::update`（`0x842BC8`）は`ClippingDirector::execute`から`0xA4CD6C`で直接呼ばれる。[NSO]
- `WindowFreecam.cpp`の`drawMainHook`は描画前に主ビューの姿勢と`Projection`を一時変更し、描画後に復元する。[LunaKit] 既存の`tests/test_freecam_isolation.py`はこの復元を模擬環境で確認できるが、ゲームの早期クリッピングや全ての描画経路の一致は保証しない。

**トレードオフ**：[推定] view1を有効にするとアクターのクリッピングに波及し得る。一方、表示時だけ主ビューを差し替えると、元の主カメラ側のクリッピングで除去されたアクターが観賞用視点で欠ける可能性がある。クリッピングとエフェクトまで含めた「観賞用だけの描画」には専用の検証が必要。

## 9. Codexの既存進捗と取り扱い

- `ObserverCameraClone.h`、`ObserverCameraPreflight.h`、`ObserverCloneRequest.h`、`ScopedObserverViewInfo.h`、入力関連ヘッダーなどは既存ブランチに存在。[LunaKit]
- 既存のYuzu診断ログは `creation=0; subsequent preflight=0; primary pose/registry unchanged=1; camera not started`。[既存計画書] **未登録・未開始cloneの生成検査であり、更新安全性の証明ではない。**
- `ScopedObserverViewInfo.h`はprivateViewへ差し替えるが、姿勢・投影・flag・正射影情報の**参照先が同一**であることを要求する。[LunaKit] よって単体では独立描画状態にならない。
- Codexの最後に未追跡だった`tests/test_freecam_isolation.py`は別途回収済み。描画フックの模擬テストであり、本資料は実行結果をゲーム実機の保証として扱わない。
- この調査でゲーム側関数の新たなフックやカメラの更新実験は**行っていない**。

## 10. 次の静的解析の具体的な順序と、実装ゲート

| 優先 | 対象 | 必要な証拠／成果 |
| --- | --- | --- |
| P0 | `FollowLimit::init` とsceneInfoの全参照 | subobjectが元のsceneInfo／input／targetをキャッシュするか。派生の`+0x190`Colliderと基底`+0xD0`の所有・寿命 |
| P0 | `FollowLimit::start`と`appear` | startInfo、前カメラ情報、初回衝突、レール／水中の初期化条件 |
| P0 | `CameraArrowCollider::update`の下流 | 共有衝突配列の変更、ネスト可能性、再入性、ゲーム本体への可観測副作用 |
| P0 | `FollowLimit::movement`の外部書き込み | `0x0C9A08`前後の基底更新、`0x0CA590`前後の衝突器更新とそのガードを追跡 |
| P1 | `FollowLimit::calcCameraPose`内の`0x0CA7E0` | 独自補正関数の入力・状態変更、`0x0CAA60`の再利用条件 |
| P1 | ターゲット／ターゲット衝突／LimitRailKeeper | 更新済み状態を読み取りで利用可能か、cloneが共有targetを更新しないか |
| P1 | DrawMain/Freecam/TAS高速描画フック | 描画分岐とフック順、視点によるカリング・エフェクト・背景欠落 |
| P2 | 水中・レール・2D・キャプチャ・演出 | 純正切替が独立できない場面を機能未対応として明記 |

**実装試験のゲート：**

1. ゲーム側関数のバージョン／build ID／実行アドレスとABIを再検証する（1.0.0以外は拒否）。
2. シーン更新スレッドのみで作業し、cloneの全可変状態・専用入力・view情報の寿命を確定する。
3. TAS停止中の限定テストを先に行い、元poser、主view、ticket、target、衝突データの差分を計測する。
4. 次に同一TASを「機能オフ」「オン無操作」「オン操作」で比較する。プレイヤー位置・姿勢だけでなく、主ビュー、入力、ステージ状態も検証する。
5. カリング／衝突／カメラ切替の制約が検証できない場面は**未対応として明記**し、完成済みとしない。


## 10.5 追加解析で確定した参照先と監査優先度

- `FollowLimit::init` (`0x0C7640`) で派生領域`+0x150`、`+0x178`、`+0x180`、`+0x188`、`+0x190`、`+0x198`、`+0x1A0`、`+0x1A8`、`+0x1B0`、`+0x1C8`、`+0x1D8`等に新規確保オブジェクトを格納。`+0x158`は`CameraDistanceCurve::getDefaultCurve`の返り値で、独立ヒープ確保とは限らない。サイズ・生成命令・既知型の一覧は[副作用監査の第1節](TAS_OBSERVER_CAMERA_SIDE_EFFECT_AUDIT.md)。
- `CameraPoser::movement`内`0x833754 blr x8`により仮想`update()`を呼ぶ。`FollowLimit::movement`は`0x0C9A08`でこれを呼ぶため、`update()`の手動追加呼び出しは二重更新のリスク。
- 衝突問い合わせの`0x972D94`→`0x84DB44`→`0x8475C8`で共有`CollisionDirector`へ`str`。`collider+0x48D`の分岐次第で`0x972DB4`の再validate／`0x972DBC`のinvalidateを通らず終わる経路がある。**クエリの終了時に無条件復旧するとの仮定は不可**。
- 同じ`alCollisionUtil::validateCollisionPartsPtrArray`にはカメラ以外に`TRex`、`Shibaken`、`PlayerCollisionCheckSphereMove`からも直接BLがある。**APIが共通**という観測であり、必ず同一directorインスタンスとは断定できない。
- `CameraDirector::createCamera`内`0x8318E4`は、仮想`init`の`0x831914`より前に`poser+0xA0`へ元の`CameraPoserSceneInfo`を注入。生成後にposerのsceneInfoを差し替えるだけでは下位オブジェクトの参照キャッシュを分離できると証明できない。
- `FollowLimit::calcCameraPose`は基底の単純な再利用ではなく、`0x0CA7E0`の姿勢補間と`+0x190`派生Colliderで最後の姿勢を補正。命令列の再取得は[オフライン検証手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)。

## 11. 参考ソース

- [LunaKit TAS_OBSERVER_CAMERA_PLAN.md](TAS_OBSERVER_CAMERA_PLAN.md)
- [OdysseyDecomp CameraPoser.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.cpp)
- [OdysseyDecomp CameraPoseUpdater.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp)
- [OdysseyDecomp CameraPoserFunction.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserFunction.cpp)
- [OdysseyDecomp CameraTargetHolder.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraTargetHolder.cpp)
- [OdysseyDecomp CameraInputHolder.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraInputHolder.cpp)
- [OdysseyDecomp CameraResourceHolder.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraResourceHolder.cpp)
- [OdysseyDecomp ClippingJudge.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingJudge.cpp)
- [OdysseyDecomp CameraPoserFollowLimit.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/src/Camera/CameraPoserFollowLimit.h)

付記：このファイルはゲームコードやNSOの再配布を含まない静的解析メモ。アドレスや構造体オフセットの使用は、必ず対象buildの検証後に行う。
