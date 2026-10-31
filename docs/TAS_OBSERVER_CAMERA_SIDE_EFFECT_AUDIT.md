# TAS観賞用カメラ — 共有状態・副作用・初期化順の監査

調査日：2026-11-01。対象は`main-100`（SMO 1.0.0のみ）。参照：[検証可能な出典台帳](TAS_OBSERVER_CAMERA_PROVENANCE.md)、[オフライン再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)、[全体逆解析資料](TAS_OBSERVER_CAMERA_REVERSE_RESEARCH.md)。

## 結論

純正のFollowLimit cloneは未登録・未開始状態で生成できたが、その後を安全に動かす前提はまだ満たしていない。最重要点は：

1. `FollowLimit::init`は自分専用の可変オブジェクトを多数確保している。これらの**clone自身の状態**は流用可能な候補。ただし副オブジェクトの参照先は未監査。
2. `CameraArrowCollider::update`は、独立Colliderであっても`IUseCollision::getCollisionDirector`を通じて**共有Directorの管理ポインタ**を書き換え得る。
3. `CameraPoseUpdater::exeActive`と`CameraPoseUpdater::update`は、単なる姿勢計算以外に`mIsMainView`と公開`ViewInfo::isValid`などを変更する。
4. `FollowLimit::movement`から基底`CameraPoser::movement`へ進み、基底内の仮想`update()`が実行される。独立更新用に派生`update`を別途繰り返すのは通常経路を破壊する可能性がある。

根拠コードはOdysseyDecomp固定コミット`696db2ff5ed558b053c753de420504b8682f24b0`、命令は提供NSO。確認できた命令・ソース・推定を区別する。

## 1. FollowLimit::initで作られる内部部品（[B]直接確認）

`CameraPoserFollowLimit::init`は`0x0C7640`、サイズ`0x2d0`。`+0x140`以降は派生領域であり、基底`CameraPoser`のサイズは`0x140`（[OdysseyDecomp CameraPoser.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.h#L275-L308)）。対象関数`_ZN22CameraPoserFollowLimit4initEv`。

| poser側フィールド | 生成/格納命令 | 直前の確保量 | 観測された内容 | 状態 |
| --- | --- | --- | --- | --- |
| `+0x150` | `0x0C76DC str x20,[x19,#0x150]` | `0xe0` | `0x0C76D4 bl 0x0C56CC` は`CameraAngleVerticalCtrl`コンストラクタ | 型名確認 |
| `+0x190` | `0x0C7708 str x20,[x19,#0x190]` | `0x490` | `0x0C7700 bl 0x97215c` は`CameraArrowCollider`コンストラクタ | 型名確認 |
| `+0x178` | `0x0C7768 str x20,[x19,#0x178]` | `0x88` | `0x0CAA84`で姿勢補間helperに渡す | 用途一部確認、型名未確認 |
| `+0x198` | `0x0C777C str x0,[x19,#0x198]` | `0x20` | 初期化フィールド`+0x0/+0x8/+0x18` | 型名未確認 |
| `+0x1A0` | `0x0C7798 str x0,[x19,#0x1a0]` | `0x18` | 初期化フィールド`+0x0/+0x4/+0xC/+0x14` | 型名未確認 |
| `+0x180` | `0x0C77B4 str x0,[x19,#0x180]` | `0x10` | 初期化されたカウンタ/floatらしき値 | 型名未確認 |
| `+0x188` | `0x0C77D0 str x0,[x19,#0x188]` | `0x10` | 初期化フィールド`+0x0/+0x4/+0x8` | 型名未確認 |
| `+0x158` | `0x0C77E8 str x0,[x19,#0x158]` | 直接確保なし | `CameraDistanceCurve::getDefaultCurve` の返り値 | **共有される可能性** |
| `+0x168` | `0x0C782C str x0,[x19,#0x168]` | `0x0C` | 特定の`+0x140`分岐だけで初期化 | 条件つき、型名未確認 |
| `+0x1A8` | `0x0C7864 str x0,[x19,#0x1a8]` | `0x20` | `+0x140`の値で初期値と経路が変化 | 条件つき |
| `+0x1B0` | `0x0C7878 str x0,[x19,#0x1b0]` | `0x0C` | 3フィールド初期化 | 型名未確認 |
| `+0x1C8` | `0x0C78D0 str x0,[x19,#0x1c8]` | `0x28` | 最初のポインタに`poser`自身を保存 | 逆参照あり |
| `+0x1D8` | `0x0C7900 str x0,[x19,#0x1d8]` | `0x28` | 最初のポインタに`poser`自身を保存 | 逆参照あり |

`+0x150`と`+0x190`のコンストラクタ名は**NSOの動的シンボル**から確認した。`+0x158`は`0x0C77E4 bl 0x832224`（`CameraDistanceCurve::getDefaultCurve`）による参照であり、「clone専有のヒープ確保」と誤って分類しない。これら以外にも基底`CameraPoser`にoffset control／vertical absorber／snapshot control／move limitなどの部品がある。

`FollowLimit::init`の最初の直接呼び出しには次がある：

| VA | NSOシンボル | 意味 |
| --- | --- | --- |
| `0x0C765C` | `al::CameraPoser::initNerve` | Nerve状態機械 |
| `0x0C7664` | `alCameraPoserFunction::initCameraOffsetCtrlPreset` | offset preset |
| `0x0C766C` | `alCameraPoserFunction::initCameraVerticalAbsorber` | 縦方向吸収 |
| `0x0C769C` | `alCameraPoserFunction::initSnapShotCameraCtrlZoomRollMove` | snapshot control |
| `0x0C76BC` | `alCameraPoserFunction::initCameraMoveLimit` | 移動制限 |
| `0x0C76C4` | `alCameraPoserFunction::validateCollider` | 基底Collider有効化 |
| `0x0C76D4` | `CameraAngleVerticalCtrl::CameraAngleVerticalCtrl` | 派生角度制御 |

**独立性の課題**：poserに参照されるメモリが別々でも、そこから`CameraPoserSceneInfo`、`CollisionDirector`、`CameraTargetHolder`、`requestParamHolder`を参照する可能性がある。コンストラクタ／init中の`str`のポインタ起点を追跡し、clone所有／シーン共有／不明に分類する必要がある。共有がすべて悪いわけではなく、**共有先への書き込み**を特定することが重要。

## 2. 姿勢更新の正規経路（[B]＋[D]）

`CameraPoseUpdater::trySwitchCamera` (NSO`0x837A88`) は、`0x837D14`で選択されたposerへupdaterの`ViewInfo`を格納し、`0x837D24`から基底`CameraPoser::appear`を呼ぶ。[OdysseyDecomp 115–207行](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L115-L207)

`CameraPoser::appear` (NSO`0x833534`) は`0x8335B0 blr x8`で仮想`start`を呼ぶ。`FollowLimit::start` は`0x0C7E80`、3316バイト（`0xcf4`）あり、対象・前カメラ・初回衝突・水中・距離曲線・レール等に依存。専用Colliderの`start`は`0x0C88CC`。開始パラメータの一部を省略した独自呼び出しは危険。

通常Active中、`CameraPoseUpdater::exeActive`は`0x838060 blr x8`でvirtual`movement`、`0x838074 blr x8`でvirtual`calcCameraPose`を実行し、続けてカメラ補間、画角、表示姿勢を更新する。[OdysseyDecomp 208–250行](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L208-L250)

`FollowLimit::movement`は`0x0C9A08 bl 0x833618`で基底movementを呼ぶ。基底movement内部`0x833748 ldr x8,[x19]`、`0x83374C ldr x8,[x8,#0x28]`、`0x833754 blr x8`でvirtual`update()`へ進む。[OdysseyDecomp CameraPoser.cpp 280–334行](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.cpp#L280-L334)  
従って、別途`FollowLimit::update()`（`0x0CA8B0`）を無条件に呼べば二重更新になり得る。

`FollowLimit::calcCameraPose`（`0x0CAA60`）は基底版とは異なり、`Prev`→`Post`→派生補間`0x0CA7E0`→必要に応じて`CameraArrowCollider::makeLookAtCamera`→`Last`。派生補間helperには`normalize(int,int,int)`、`hermiteRate`、`lerpVec`が含まれる。Colliderが保持する長さ（`+0x438`）は`CameraArrowCollider::makeLookAtCamera`（`0x972E08`）で表示カメラへ反映される。

## 3. 最大のリスク：CollisionDirectorの共有ポインタ変更

### 3.1 実命令が示す経路

| 呼び出し元VA | 処理 | 呼び出し先VA |
| --- | --- | --- |
| `0x0CA590` | FollowLimit::movementの派生Collider更新 | `0x972470` |
| `0x972D7C` | CameraArrowCollider::updateのcollision search | `0x84DAF0` |
| `0x972D84` | collision parts arrayの取得 | `0x84DB8C` |
| `0x972D94` | 衝突配列validate | `0x84DB44` |
| `0x84DB6C` | CollisionDirector本体のvalidateへtail branch | `0x8475C8` |
| `0x972DA0` | Collider独自フラグ`+0x48D`の読み出し | 条件分岐 |
| `0x972DB4` | 必要時、再度validate | `0x84DB44` |
| `0x972DBC` | 必要時、invalidate | `0x84DB70`→`0x8475DC` |

`alCollisionUtil`の`0x84DB44/0x84DB70`は、それぞれ`IUseCollision::getCollisionDirector`を仮想呼び出しした後、`CollisionDirector`本体へtail branchする。`CollisionDirector::validateCollisionPartsPtrArray`は`0x8475CC/0x8475D4`で書き込みを行う。[NSO直接確認]

### 3.2 分岐の詳細（重要：BYMLキーまで確定）

**訂正・精密化**：`0x972D94`の最初のvalidateが必ず呼ばれるわけではない。派生Colliderの`+0x48D`は、`FollowLimit::loadParam`の`0x0C7A04`で読み込む`IsInvalidSearchCollisionParts`によりtrueになる（`0x0C7A1C strb w9,[x8,#0x48D]`）。設定文字列のNSO VAは`0x01824330`で、提供NSOのRODATAから確認した。コンストラクタは`0x97222C strh wzr,[x19,#0x48C]`でこのフラグをゼロ初期化する。

- フラグ1：`0x972B40`の検査から`0x972B4C b 0x972D98`へ進むため、**search/get/最初のvalidateを丸ごとスキップ**する。`updateNerve`後も`0x972DA4`から終了。この分岐ではDirectorのvalidate/invalidateを行わない。
- フラグ0、取得済み配列が非null：`0x972D94`でvalidateし、`0x972DB4`で再validateして終わる。
- フラグ0、取得済み配列がnull：最初にvalidateした後、`0x972DBC`でinvalidate（baseline contextへ復帰）する。

`CollisionDirector::getCollisionPartsPtrArray`（`0x8475E8`）は`director+0x08`が`director+0x10`と一致する場合nullを返し、それ以外は`director+0x18`が指す領域の`+0x08`を返す。`invalidate`は`director+0x08`を切り替えるが、プール内`+0x08`自体はクリアしない。

従って「Collider更新は毎回必ず共有Directorを書き換える」も「終われば必ず元の状態へ戻る」も、**両方とも誤り**。共有状態への具体的な書き込みが起きるのは呼び出し経路・フラグ・取得配列による。初期段階で姿勢が無効な場合の早期returnも存在する。

詳細な実命令、3分岐表、`+0x48D`のキー文字列検証は[衝突状態遷移とBYMLフラグの監査](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)参照。ゲーム実行時の非干渉は未検証。

### 3.3 他システムからの同じ汎用APIの呼び出し

同じ`alCollisionUtil::validateCollisionPartsPtrArray`（`0x84DB44`）へ直接BLするシンボルも存在：

| 呼び出し元VA | シンボル |
| --- | --- |
| `0x001916A4`, `0x001916D0` | `TRex::movement` |
| `0x00192C84`, `0x00192CA8` | `TRex::calcAnim` |
| `0x003C7230`, `0x003C7254` | `Shibaken::movement` |
| `0x00437C54`, `0x00437C8C` | `PlayerCollisionCheckSphereMove::checkSphereMove` |
| `0x00972D94`, `0x00972DB4` | `CameraArrowCollider::update` |

これは**同じ汎用メソッドをカメラ以外も利用している**という証拠。各呼び出しが同じ`CollisionDirector`インスタンスを使っていることまでは、これだけでは証明されない。しかし、観賞用カメラの衝突問い合わせを「どうせ画面表示だけ」と扱ってはいけない。

## 4. 公開view1とカリングの関係

`CameraPoseUpdater::exeActive` (NSO`0x837F90`) の最初のstepで`0x837FB4 strb w8,[x19,#0x38]`により`mIsMainView=1`。`CameraPoseUpdater::update`の`0x8379C8..0x8379D0`は、そのフラグを登録された`CameraViewInfo+0x4`（`isValid`）へ反映する。

OdysseyDecompの[ClippingJudge::update 18–32行](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingJudge.cpp#L18-L32)は、`isValid`のビューそれぞれからfrustumを構築する。`ClippingDirector::execute`から`0xA4CD6C bl 0x842BC8`で呼ばれることもNSOで直接確認。

従ってview1公開は描画用の視点設定に留まらず、アクターのクリップ状態を変える可能性がある。**view1非公開＋描画時だけ主ビュー差し替え**では逆に元ビュー側でクリップ済みのアクターが欠落する可能性がある。両方式とも未解決課題がある。

## 5. update順の独立性（元Directorを2回実行しない）

`CameraDirector::update` (NSO`0x831994`) 内：

| VA | 呼び出し／操作 |
| --- | --- |
| `0x8319B8` | `CameraTargetHolder::update` |
| `0x831A74` | `CameraTargetCollideInfoHolder::update` |
| `0x831BD0` | 各`CameraPoseUpdater::update` |
| `0x831BE8` | エリアカメラ切替の処理 |

[OdysseyDecomp CameraTargetHolder.cpp 49–73行](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraTargetHolder.cpp#L49-L73)で、更新が各target自身の`update()`を呼ぶことを確認できる。**元Director全体をもう1回回すのは、観賞用カメラだけの更新にならない**。

姿勢の生成を独立poser経由に限定した場合も、updaterの後処理（`CameraInterpole`、`CameraShaker`、投影、ビューflag）は別途評価しないと「純正と同じ挙動」にはならない。[OdysseyDecomp CameraPoseUpdater.cpp 83–112行](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L83-L112)

## 6. 実装前の検証ゲート

| ゲート | 必要な証拠 | 完了状態 |
| --- | --- | --- |
| G1. ゲーム版一致 | build ID、NSO全体と各セグメントハッシュ、関数prefix、アドレス | [B]解析側では確認済 |
| G2. cloneの全参照所有権 | `FollowLimit::init`で確保した全派生ポインタと基底状態の参照先一覧 | **未完了** |
| G3. 安全な正規start | `CameraStartInfo`、前カメラ、レール、水中、colliderを初期化する条件 | **未完了** |
| G4. 共有CollisionDirector影響 | `+0x08/+0x10/+0x18`の状態遷移と他queryとの再入関係 | **未完了** |
| G5. updaterの専用化 | mViewInfoだけでなくInterpole/Shaker/Projectionなどの独立性 | **未完了** |
| G6. 描画の観賞用分離 | フック順、TAS高速描画、カリング・エフェクト・画面外アクター | **未完了** |
| G7. 非干渉の証明 | オフ／オン無操作／オン操作のTAS同一条件比較、主カメラ・プレイヤー・入力等 | **未検証** |

**作業方針**：最初にG2/G3/G4の静的解析を追加する。G1が成立していても、G2–G6を検証する前にTAS中のclone更新を常時有効化しない。ユーザーの既存Yuzu生成ログは、G2–G7の代わりにはならない。

## 7. 追加追跡対象（次に見るアドレス）

- `0x0C7640–0x0C7910`：init全体と派生オブジェクト参照（上表の識別、共有ポインタのキャッシュ）。
- `0x0C7E80–0x0C8B74`：startの前提条件（特に`0x0C8118/0x0C8588`初回衝突、`0x0C88CC`衝突器start、`0x0C89AC`水中開始）。
- `0x0C8E08–0x0CA6F0`：movementの書き込み先。`0x0C9A08`基底movementと`0x0CA590`派生Collider更新の条件。
- `0x972470–0x972DDC`：Collider更新中の共有ポインタ選択／復元が他の衝突クエリに影響する条件。
- `0x837A88–0x837D74`：切替時のticket／poserの前カメラ情報、`0x837D14` view設定、`0x837D24` appear。
- `0x837F90–0x8381BC`：純正updaterの補間／画角／viewflag書き込みの要否。
- LunaKit `src/main.cpp`および`WindowFreecam.cpp`：DrawMainHookの直接orig、Freecam優先順位とカリングのタイミング。根拠リンクは[出典台帳](TAS_OBSERVER_CAMERA_PROVENANCE.md)参照。

この資料の数値／結論は`main-100` 1.0.0に固有。他版、未署名の関数位置、実ゲーム上の挙動を一律に一般化しない。
