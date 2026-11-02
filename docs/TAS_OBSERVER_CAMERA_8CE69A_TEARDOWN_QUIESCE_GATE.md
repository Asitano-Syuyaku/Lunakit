# TAS観賞用カメラ — 8ce69a0の更新／破棄順を踏まえた地形borrow停止条件と次の検証

更新: 2026-11-02。比較基準: LunaKit `feature/tas-observer-camera` HEAD [`8ce69a00365ea07952eac7ab2fbc79c4830f04b6`](https://github.com/Asitano-Syuyaku/Lunakit-private/commit/8ce69a00365ea07952eac7ab2fbc79c4830f04b6)。SMO 1.0.0 `main-100`（build ID `3ca12dfaaf9c82da064d1698df79cda1`）。**GitHubソース・既存NSO検証資料の解析のみ。今回のYuzu／実機実行・C++変更なし。** 本資料が示す停止方法は未実装の設計ゲートである。

根拠記号: **[C]** 最新ソース、**[B]** 既存NSO静的命令監査、**[Y]** リポジトリに記録されたユーザーYuzu観測、**[I]** 設計推論／未検証。

## 0. 結論

**最小コストの第一候補は「Scene更新中にしか生`CollisionParts*`を借用せず、当該Scene movementを抜ける前に借用を終了する」方式。** 通常の`Sequence::update`ではScene movementの呼出しから戻った**後**、Sequenceの`updateNerve`が実行される[B]。この順序を使えば、借用作業をフレーム内で完結させ、別threadの削除workerに借用readerを持ち越さない設計が可能[I]。ただし、**他スレッドからの非同期破棄・E3別経路・動的`CollisionParts`の個別破棄**がまだ網羅できていないため、これだけでは安全証明にならない。

**絶対条件**：StageSceneの削除デストラクタ**開始前**に、当該Stage世代の新規borrowが禁止され、borrow済みの`CollisionParts*`／PtrArrayに触れる全利用者が完了していること。`StageScene deleting destructor(0x4C85F8)`や`destroySceneHeap`の直前だけで停止を開始するのは遅すぎる。デストラクタ入口は初期には**検証用assert／記録地点**とし、未知のロック下で待たせない。

## 1. 最新コミットが追加した事実

### 1.1 通常Sequence更新は、この呼出し内では直列 [B]

[Scene deletion worker監査・更新順追補](TAS_OBSERVER_CAMERA_SCENE_DELETION_WORKER_AUDIT.md)と[verify_observer_research.py](../scripts/verify_observer_research.py)から:

~~~text
HakoniwaSequence::update            0x50F030
  └─ al::Sequence::update          0x9F2060     (0x50F04C BL)
       ├─ [base Sequence+0x78] 現Sceneを取得
       ├─ Scene::movement         0x9CE604     (0x9F2098 virtual call)
       │    └─ 元のmovement処理から戻る
       └─ Sequence::updateNerve               (0x9F20AC BL)
             └─ Scene削除状態遷移があり得る
~~~

したがって**同一`Sequence::update`呼出し内**でmovement→updateNerveは順序付けられる。[B] **別のScene movement呼出し・描画スレッド・Sequence外のnative readerまで全部停止している証拠ではない**。

### 1.2 Scene削除は別worker、最終参照のnull化は非同期の前後に分かれる [B]

~~~text
HakoniwaStateDeleteScene::exePrepare 0x5119C4
    base Sequence+0x78 のScene pointerをnull    (0x5119C8)
           ↓
HakoniwaStateDeleteScene::exeDeleteScene
    AsyncFunctorThread::start                   (0x511A7C)
           ↓  別threadで実行可能
HakoniwaStateDeleteScene::deleteScene 0x5118C4
    Scene deleting destructor 0x4C85F8        (0x5118E4 dispatch)
    Scene参照消去                           (0x5118E8)
    destroySceneHeap                           (0x5118F8)
           ↓
HakoniwaSequence::exeDestroy
    削除状態の完了を確認                       (0x510330/0x510334)
    派生 HakoniwaSequence+0xB0のScene ptrをnull (0x510348)
~~~

**base`+0x78`と派生`+0xB0`のnull化は同時ではない**。LunaKitの[GetHelper.cpp](../src/helpers/GetHelper.cpp)では`tryGetScene()`がbase側、`tryGetScene(HakoniwaSequence*)`等は派生側の`Scene*`を読む。両者を**安全にdereferenceできる時間区間の証明に使用しない**。派生側は削除完了後まで旧Sceneのraw pointer値を保持し得る。[B/C]

`E3Sequence::deleteScene(0x50BAFC)`も別の破棄入口。その他の間接経路・個別動的parts破棄は未網羅。

### 1.3 Yuzuで既に3回観測されたもの [Y]

[既存の観測ログ要約](TAS_OBSERVER_CAMERA_SCENE_DELETION_WORKER_AUDIT.md#yuzuでの観測2026-11-02):
- 最後の記録対象movement終了→削除worker開始: **620.956ms、627.200ms、625.053ms**。
- movementのthread token `84004200`、worker/dtorのthread token `8400e200`（別token。これはTLS由来の識別子でOS正式thread IDではない）。
- 3試験とも`dropped=0, writers=0, stopped`、試験後もゲーム動作とのユーザー報告。
- 第3回の改良trace後、`sObserverSceneTraceHooksReady`をatomicに変更しており、**現HEADのその変更はYuzu未試験**。実機も未試験。

**誤解禁止**: 625msの「安全な待機猶予」が常にあるわけではない。3回のScene削除はmovementより後だったという観測に限られる。**削除時点で借用readerがゼロだった証明ではない**。そもそもnative geometry readerは未実装。

## 2. 現在のtraceの射程を明示 [C]

[ObserverSceneTrace.h](../include/camera/ObserverSceneTrace.h)はロック競合時に`dropped`へ計上するbounded ring。`Record`には`sequence/session/scene pointer value/thread token/tick/event`を保存するがSceneオブジェクトをdereferenceしない。`StageDestructorBegin`時に`stopAfter=true`でtraceを止める。

[WindowTASTools.cpp](../src/devgui/windows/WindowTASTools.cpp)の3つのトランポリンは、`HakoniwaStateDeleteScene::deleteScene`、`E3Sequence::deleteScene`、`StageScene deleting destructor`の**入口**を記録する。`RunTasHookScene`の`MovementBegin/End`は既存scene movementフック内で記録する。[ObserverSceneTraceSite.h](../include/camera/ObserverSceneTraceSite.h)はbuild ID・3関数全体のhash・branch reachを照合してからhookをinstallする。

**現在記録していない重要な点**：`exePrepare`／base pointerをnull化した時刻、`AsyncFunctorThread::start`直前、worker完了、`destroySceneHeap`のentry/exit、native borrowの利用開始/終了・利用者数、動的`CollisionParts`の個別破棄。`InitBegin/InitEnd`はenumにあるが現在のtrace hookから発行する経路は未確認。StageScene dtor開始時にtraceを止めるため、dtor後の順序は現在のログに出ない。

**`writers=0`はtrace内部のevent記録writer数であって、`CollisionParts*`を保持しているobserver native reader数ではない。** `dropped=0`もトレースに入れなかったスレッドや別削除経路を証明しない。長期traceは128レコードを循環上書きする。hook観測自体にもCPU負荷と時間順への影響がある。

## 3. 地形borrowを安全に停止するための条件 [I]

すべてを満たすまで`searchCollisionPartsWithSphere`によるnative ptr取得をゲームへ接続しない。

1. **使用開始**：`Scene`の完全初期化後にのみ、**scene update側の識別された単一safe phase**でborrowを始める。`Stage epoch`と`state=Active`を確認、borrow利用中に移行する`Quiescing`があれば直ちに中止する。`mIsAlive`やヒープアドレス範囲だけでは生存保証しない。
2. **scope**：当面は固定地形のみ、`CollisionParts*`の参照・Callbackによる収集・配列登録試験・後片付けを**同一movement区間内で完了**。UI/描画worker/非同期処理へnative pointerを渡さず、値の姿勢や件数だけ渡す。
3. **利用中のreader**：将来Scene更新スレッド以外でも使う設計なら、StageHeap外で`state(Active/Quiescing/Retired)`・`epoch`・`activeReaderCount`を保持。Acquireで`Active`を確認→reader数加算→`state/epoch`を再確認→使用、失敗なら数を戻して不参照。**「readers==0」と「その後にActiveの借用者が入り込めない」ことを同時に保証する**。
4. **停止要求**：通常経路は、`Sequence::updateNerve`から削除準備へ進む**前／少なくともAsyncFunctorThreadのstart前**に`Quiescing`へ移す。E3など**別経路も削除デストラクタ前**に停止が通ることを証明する。`SceneEndInitHook`やbase pointerのnull化はreader終了待機ではない。
5. **完成**：`Quiescing`後に新規native readerが入れず、既存のreader数がゼロとなり、借用PtrArray/`CollisionParts*`が誰にも使用されない。**その後にのみ**`Retired`とし削除開始を許す。`CollisionDirector::invalidateCollisionPartsPtrArray`はactive keeperを戻すだけで、`keeper+0x08`の借用`PtrArray*`は残るため、同Stage ownerの退役順が必要。[borrowed geometry監査](TAS_OBSERVER_CAMERA_BORROWED_COLLISION_GEOMETRY_AUDIT.md)
6. **個別parts**：動く床などはScene存続中にもvalid flag・Octree所属・行列が更新され、個別に破棄・入替され得る。**Stage全体のreader leaseだけでは個別`CollisionParts`の寿命を保証しない**。動的地形は別P1で所有者・update完了時刻を確認後に解禁。

### 優先する実装案の比較

| 案 | 利点 | 問題・結論 |
| --- | --- | --- |
| **A. Scene更新中のみの短命borrow** | 追加の待機／排他が最少。描画へ生ポインタを渡さない | **第一候補**。別thread削除がmovement中に重ならない契約と、個別partsの寿命を要確認 |
| **B. StageHeap外epoch＋reader lease＋pre-worker quiesce** | 他thread readerを導入しても破棄前に利用者数を確認可能 | 第二候補。適切な事前停止・全経路対応・lock順を証明してから |
| C. StageScene deleting destructor内でmutex/Eventを待つ | 実装箇所は少ない | **現時点で不採用**。既にdestructor開始、game engine lockの循環待ち、同thread自身のreader待ち、自身がworkerを必要とするself-deadlockの恐れ |
| D. 借用CollisionPartsをstage跨ぎで保持 | コピー・再検索の手間が少ない | **不採用**。raw pointerはstageまたぎで失効 |
| E. 個別geometryを独立複製 | 元partsへの参照を減らせる | 高コスト。KCL・matrix・resource・更新契約が別P0、最後の手段 |

**停止ポイントを「単にカメラを無効化するフラグ」にしない**。既に実行中のCallback/問い合わせが返り終えるまでは借用先を解放しない。破棄threadがengine lockを保持してreaderをjoinし、そのreaderが同lockやScene更新threadを待つ設計はdeadlock。待つ必要があるなら**削除worker起動前のロック未保持地点**で待機契約を別途検証し、no-waitで完結させる経路を優先する。

## 4. 次の小さい検証の順序

### G1a — **現HEAD診断を再検証**（geometry、native queryを一切使わない）

- `8ce69a0`ビルドで`Start teardown trace`を起動し、通常のStage退出・再入を複数回観測。第3回後にatomic化された`hooksReady`はYuzu未検証。
- `dropped=0 / writers=0`に加え、**traceに必要なMovementBegin/End、Hakoniwa削除、Stage destructorの全eventが残っているか／128レコード上書きがないか**確認。対象Sceneポインタが一致しているかも確認。
- 「最後のmovement終了→削除開始」のtick差／thread token／scene identityをログに記録。**固定ms差を安全条件にしない**。
- E3削除経路やStage reload等が通る場合は別シナリオで確認。あるシナリオに別イベントが出ないことを「パスが存在しない」と断定しない。

**合格の意味**：今回のtrace機構が現HEADでも想定どおり動く。**reader停止の保証はまだない**。

### G1b — **副作用のないphase／reader診断**（これを実装する場合もまだ地形をborrowしない）

- StageHeap外に`epoch/state/observerReaderCount`の**診断用状態**だけを準備し、作業なしの短命leaseをScene update hookで1回取得・返却。描画・UIへnative Scene/parts pointerを公開しない。
- 追加eventとして`Sequence::updateNerve開始`、`exePrepare`、`削除worker start直前`、`deleteScene worker entry/finish`、`StageScene dtor entry`を可能な範囲で記録。**現在のtraceはこの区間を覆わない**。
- 破棄時には**observerReaderCount=0 / state=QuiescingまたはRetired**を**非ブロッキングに記録／assert**。**デストラクタ内に待ち操作を追加しない**。
- ゲームを停止・巻戻しするのではなく、失敗時は次のnative borrow試験を拒否するfail-closed gate。**失敗を検出したまま既にborrowed raw pointerを使う設計にしてはいけない**。

**合格の意味**：フレーム内readerを破棄前に閉じる順序を各観測パスで把握し、同期契約を追加設計する材料が得られる。3試験でOKでも他の非同期パスは未網羅。

### G2 — **固定地形を範囲収集するだけ**（G1bの順序が確認できた後）

- 元`CollisionDirector::searchCollisionPartsWithSphere(0x84758C)`へ[純正カメラ相当のfilter](../include/camera/ObserverCameraPartsFilter.h)と[容量付きcollector](../include/camera/ObserverCollisionCandidateCollector.h)を接続。ただしStage更新後の安全な同thread区間に限定。**native衝突query・カメラstart・renderを呼ばない**。
- `candidate count`、ポインタ集合と順序・重複、`CameraMoveLimit`有無、元Octree/List所属・`CollisionDirector` active keeperのbefore/after、overflow/空候補を比較。
- `Collector::Ready`は0件でも成立するし、重複を許す。`Failed`時は部分集合を配列として公開しない。`sead::PtrArray`へ`CollisionParts* const*`の裸配列を`reinterpret_cast`しない。
- 候補の利用／解放はmovement内完結。Stage遷移、reload、失敗時に旧epochの`PtrArray`を使わない。

### G3 — **専用PtrArrayを短時間だけ設定し、即失効**（衝突queryなし）

- private`CollisionDirector::validateCollisionPartsPtrArray` → 元Director不変チェック → private`invalidateCollisionPartsPtrArray`。active keeperは戻るが**keeper内の借用PtrArrayポインタは残る**。`PtrArray`の寿命はprivate Director/Stage ownerの退役までカバーし、他readerから参照させない。
- normal exit/reload、可能なら別削除経路で、reader終了・退役・destructor開始を対照ログ。

### G4以降 — 共有KCollision scratchを考慮した最小query、TAS比較、描画

- `0x1DD9498`の固定`KCHitInfo`ringは球・矢印・プレイヤー球・円盤系と共有。[KCollision監査](TAS_OBSERVER_CAMERA_KCOLLISION_RING_WRITE_AUDIT.md)。**全形状queryの再入無しとframe内同期が証明できるまでquery禁止**。
- TAS比較は(A)機能OFF、(B)診断だけ、(C)候補収集だけ、(D)query、(E)観賞用描画を**同じTAS入力・初期状態・frame番号**で比較。**A/Bの測定負荷差**を別途評価し、TAS入力・position/velocity/nerve・RNG・stage switch・actor executor・collision result・game用cameraを記録。GPU occlusion/ModelCtrl effectは別軸。リプレイ一致だけでgameplay全状態一致とは断定しない。
- 記録は固定長メモリバッファで負荷を限定し、ログ文字列化は実験後。hook追加の有無自体がscheduleへ影響するため、未計測baseと同じトレースを付けた対照群を分ける。

## 5. 危険ティア（導入した場合の発生条件と影響）

| Tier | 危険 | 条件／影響 |
| --- | --- | --- |
| **0（borrow解禁前）** | Stage dtor開始時に旧borrowed readerが残る | 別thread削除と重なり生`CollisionParts*`使用→UAF／クラッシュ。`mIsAlive`／epoch一致では防げない |
| **0（borrow解禁前）** | `E3`など停止対象外の削除 | 早期`Quiescing`を迂回してdestructor開始→旧readerが保護されない |
| **0（query解禁前）** | 共有KCollision固定ringへの再入 | native camera queryと他形状queryが重なり結果破損し得る |
| **1（動く地形解禁前）** | 同Sceneでの`CollisionParts`個別破棄／行列更新 | Scene生存中でもraw pointer失効・旧変換行列 |
| **1（診断のみ）** | trace buffer上書き／記録範囲不足 | `writers=0`、`dropped=0`をnative reader=0の根拠に誤用 |
| **1（Stage遷移時）** | engine lockを保持した削除threadがreaderを待つ | readerが同lock・main thread・worker eventを待つとdeadlock |
| **2** | 追加計測の負荷差 | 描画・async timingを動かすので厳密TAS比較に対照群が必要 |
| **3** | 64bit Stage epoch周回 | 現実的Stage切替回数では極めて低リスク。追加対策コストを優先しない |

## 6. 現時点の実装判断

**今すぐ許せるのはG1aの診断継続まで。** 次に小さくC++で追加するなら、**native pointerを全く借用しないG1bのphase/reader記録**。`ObserverSceneTrace::writers`と`observerReaderCount`は別物にし、Stageデストラクタやheap destroyを止めるhookは入れず、観測した全経路で**デストラクタ入場時にreader0**となる条件を先に確かめる。

**純正Stage内部の全readerと全削除pathの同期は未証明**。したがって、G1a/G1bが成功してもG2以降は独立した許可が必要。今回の解析とドキュメント更新はC++未変更・ゲーム未実行。
