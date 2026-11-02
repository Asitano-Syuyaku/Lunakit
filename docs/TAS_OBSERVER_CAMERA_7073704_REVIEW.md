# TAS観賞用カメラ — 7073704レビューと検証ゲート

調査日: 2026-11-02。対象: [LunaKit 70737045f6170342e29e2e221e5235be501576c0](https://github.com/Asitano-Syuyaku/Lunakit-private/commit/70737045f6170342e29e2e221e5235be501576c0)、SMO 1.0.0 `main-100`。**静的解析・ソース監査のみ。C++変更、ビルド、Yuzu/実機実行なし。**

根拠区別: [B] 提供NSO実命令、[C] 7073704の新規実装・テスト、[D] 固定OdysseyDecomp、[I] 設計推論/未検証。実NSO `.text` SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`を照合し、**主要15命令ワードPASS**。Native Stage teardown、地形検索、TAS非干渉の実行観測は未実施。

## 0. 今回のコミット評価

- 新規 [ObserverCameraPartsFilter.h](../include/camera/ObserverCameraPartsFilter.h) は`mSpecialPurpose == nullptr`または`CameraMoveLimit`を許可し、他の特殊用途を除外。`CameraCollisionPartsFilter::isInvalidParts(0xA49C6C)`の**用途名の判定**と一致する[B/C]。`strcmp`には生存中かつnull終端された文字列が必要。
- 新規 [ObserverCollisionCandidateCollector.h](../include/camera/ObserverCollisionCandidateCollector.h) は`Empty→Collecting→Ready/Failed`を持ち、nullや容量超過でFail。`parts()`は失敗時null。**queryへ未接続**[C]。重複ポインタを許し、**0件でもReady**にする（追加テストで両方を明示）。つまり`Ready`は完全収集の証明でない。
- 新規 [Stage削除worker監査](TAS_OBSERVER_CAMERA_SCENE_DELETION_WORKER_AUDIT.md) で、Sceneの削除デストラクタがStageHeap破棄より先に走る、かつ非同期破棄が存在することを確認[B]。
- commitにホスト模擬テストとSwitch向け型/シンボル検査が追加されたが、**native query、Stageの実破棄同期、ゲーム中TAS replay同一性はまだ検証していない**[C]。既存Yuzu `collider=0`(Matched)はユーザー報告として記録された実績。地形未接続、カメラ未開始/未更新/未表示。

## 1. 破棄前に借用地形を安全に止める

### 1.1 実際に確認した削除経路[B]

通常経路: `HakoniwaStateDeleteScene::exeDeleteScene 0x511A60`が`0x511A7C`で`AsyncFunctorThread::start`、worker `0xA2BBCC`→functor `0x511B54`→`HakoniwaStateDeleteScene::deleteScene 0x5118C4`。後者の`0x5118E4`は`Scene vptr+0x10`を実行し、`0x5118F8`で`al::destroySceneHeap 0x937268`へ進む。`StageScene`の場合、同vtable slotは`0x4C85F8`（deleting destructor）、`0x4C8608`から実デストラクタ`0x4C8474`が始まる。

別経路: `E3Sequence::deleteScene 0x50BAFC`の`0x50BB1C`でも同じ仮想デストラクタslotに到達し、`0x50BB60`で`destroySceneHeap`。したがって**Hakoniwa側のworker開始だけをフックしても他経路に漏れがある**。実NSOで`destroySceneHeap(0x937268)`への直接分岐4件（`0x50B118`、`0x50BB60`、`0x50E6A4`、`0x5118F8`）を確認。ただし`0x50B118/0x50E6A4`は薄いheap解放wrapperであり、個々のScene破棄経路に自動的に対応付けない。間接callee・他NSO・stage途中のparts個別破棄は未網羅。

**重要**: `destroySceneHeap`の直前ではすでにStageSceneデストラクタが始まった後。`SceneEndInitHook`は初期化終了のフックで、破棄通知ではない。

### 1.2 推奨する停止モデル [I]

**mod管理のStageHeap外に、Stage epochと状態、短命reader lease/reader-countを保持**する。

~~~text
Active → Quiescing → Retired
 (新規reader可) (新規search/query/borrow不可) (全reader=0、借用ptr無効)
~~~

- Readerは`Active`と世代番号を確認してleaseを取得、**取得後に再確認**し、閉鎖中ならleaseを返して参照を中止。`CollisionParts*`や`CameraTicket*`を読み取る前から使用完了までleaseを維持。取得済み生ポインタへepochチェック後に無保護アクセスしない。
- **通常遷移の非同期削除workerを起動する前**、および`E3`など他経路の削除前に`Quiescing`を公開する。`StageScene deleting destructor(0x4C85F8)`の**先頭は最終的にreader=0か診断する候補**。その時点で初めてstopを要求し、長時間待つ方式は不採用寄り。
- 借用`PtrArray`・元`CollisionParts*`をStage間で共有しない。`ObserverDrawMailbox`はカメラposeの**値**だけを別threadへ転送する。`ObserverPreparedClone::get`のatomic世代照合は元SceneHeapの寿命保証にはならない。
- **フレーム完結の短命borrow**を先に研究する。ただしScene更新が1thread内で完結しても、**別threadでStageを破棄できる**ため、単独では十分でない。先にStage更新終了と削除worker開始の同期契約を静的/ログで確認する。
- 破棄threadがmutex/resource lockを保持してreader終了を待ち、readerがそのlock/イベントを待つと循環待ち。reader自身のthreadで自身のleaseを待つself-deadlockもある。**destructor内で無条件にmutex.lock/join/WaitEventしない**。readerがengine lockに依存せず終了する契約、待機場所とlock順を先に証明。
- タイムアウト後にreaderが残っているのにheap破棄を続けても安全ではない。安全な停止順序が解けない限りnative search/queryを解禁しない。

## 2. 純正CameraCollisionPartsFilterと候補収集

### 2.1 filterの正確な対応[B/C]

`CameraCollisionPartsFilter::isInvalidParts(0xA49C6C)`は`CollisionParts+0x140`のspecial purposeがnullならfalse、非nullなら`CameraMoveLimit`と完全一致しない時にtrue。新`ObserverCameraPartsFilter`の述語はこれと一致。**null filterのままOctree検索すると特別用途のpartsが落ち得る**（`alCollisionUtil::isInvalidParts 0x84D064`の`0x84D070–0x84D074`）。

**純正の候補条件はfilterだけではない**。`alCollisionUtil::isInvalidParts`は`CollisionParts+0x168/0x169`のuser/system**両方の有効フラグ**を確認し（`0x84D078–0x84D08C`）、filterがあれば`0x84D0AC`でvirtual predicateを呼ぶ。さらに`CollisionParts::checkBoundingSphereRange(0x84D0D0)`が座標/地形のbounding sphereとの距離を判定し、Octreeのnodeの空間条件も通過して`0x84AFD4`でcallbackへ候補を渡す。

`CameraArrowCollider::update`の`0x972D64–0x972D7C`は純正filter付きの範囲検索を呼び、`0x972D5C`で複数の距離を踏まえた検索半径を選んでいる。**観賞用カメラ位置だけを中心に固定半径で収集すると、カメラ移動軌道や衝突物の広がりによって欠落し得る**。まずnativeが使う位置・半径・filter/valid状態を同一フレームで測定し、**同一条件での候補差分**を取る。

### 2.2 新Collectorと検索結果の落とし穴[C/I]

- 容量超過時`Failed`で公開しない設計は適切。**0件でもReady**、重複ポインタ許容をテストが明示。`Ready`を「完全な地形集合」と扱わない。Native側の候補callback`0x972DDC–0x972E00`は容量いっぱいのとき**黙って追加を停止**するコードなので、native基準側の容量飽和も別に記録して比較する。
- 候補数だけでなく、**nativeとobserverのポインタ集合・順序・重複数**も比較する。勝手なsort/dedupは同距離のhit順位を変え得る。
- `Collector::parts()`はC++配列上の`CollisionParts* const*`。これを`sead::PtrArray<CollisionParts>`へ**reinterpret_castしない**。PtrArrayの件数・capacity・buffer/所有権をnative ABIに従って作る。両方の寿命をStageのownerに結び付ける。
- 初回は**固定地形だけ**を対象に`CollisionDirector::searchCollisionPartsWithSphere(0x84758C)`→observer私有配列に借用。元partsを別Octreeへ`addCollisionParts`すると`CollisionParts+0x18`の所属listを移動するため不採用。
- 動く地形は`mSyncCollisionMtx`・`mBaseMtx`・`mPrevBaseMtx`・validated flagをゲーム側と共有する。**ステージ全体の寿命が有効でも途中で個別partsが無効化/破棄され得る**。実フレームの地形更新終了点と借用使用終了点を確認し、まずフレーム内に収める。再取得・再構築はquery中に配列を書換えず次の安全な区間で行う。
- `CollisionDirector::validateCollisionPartsPtrArray(0x8475C8)`はkeeperへborrowed配列ポインタを保持。`invalidateCollisionPartsPtrArray(0x8475DC)`はactive keeperを戻すだけで配列ポインタを消さない。Stage ownerの解放順に注意。

## 3. 段階的検証とTAS比較

既存の[compare_tas_replays.py](../scripts/compare_tas_replays.py)は`ReplayFrame`のキャラクターアニメーション/位置/回転などだけを比較し、TAS入力、game camera、stage switch、RNG、executor、collision、worker/描画状態を含まない。**ReplayFrameが一致しても完全非干渉の証明ではない**。

| Gate | 実験 | 合格条件・停止条件 |
| --- | --- | --- |
| **G0** | 7073704のホスト模擬テスト・Switchビルド・NSO照合 | filter/collectorの境界やsymbolを確認。不一致なら停止。**本調査ではこれらの新テストは未実行** |
| **G1** | **native地形借用なし**でHakoniwa worker start/end、E3別削除、StageScene dtor entryのthread ID・generation・event順を記録 | 破棄前にstopできる経路を同定。各pathで全reader=0を確認。ハングする場合は全てのnative処理を未解禁のまま停止 |
| **G2** | 同一scene/同一同期区間で固定地形を範囲列挙。**collision queryしない** | nativeの検索中心/半径/filter/validと比較、candidate count/order/duplicate/overflow、元Octree/list/Director状態の前後差分が不変 |
| **G3** | 成功した候補を私有PtrArrayへ一時設定、queryなしで解除・Stage出入り | 旧stageでborrowed readerが全て終了。`invalidate`後もkeeperの配列ポインタが残ることを意識し寿命で保護 |
| **G4** | **KCollision固定scratch全形状の再入が起きない同期が証明できた後に**単発のnative衝突query | 元ゲームのCollisionDirector・結果・hit/scratchが予期せず変化しない。重なりなら即停止 |
| **G5** | 観賞用カメラstart/update（固定地形→動的地形） | TAS視点・入力・movement/velocity/nerve・stage switch・RNG・actor executor集合がbaselineと一致 |
| **G6** | 既存1回の描画Cameraだけ切替 | GPU Zpass→CPU ModelCtrl/effectへのfeedbackを区別し、視野外actor欠落を記録。gameplay stateが変わるなら中止 |

比較群は**A:機能OFF／B:ONだが操作なし／C:候補収集のみ／D:queryあり／E:観賞用操作・描画**。D/Eは前Gate合格後だけ。同一Stage・初期状態・TAS入力・フレーム番号で比較。冷起動して複数回、まず静的地形の単純な場面、次に移動地形・Stage退出と再入、2D/水中/演出。

- **Simulation hashをフレームごと**：TAS frame、適用されたPad入力、プレイヤー位置/速度/角度/Nerve、RNG、stage switch、actor movement executor集合、HitSensor、collision result。rawポインタをhashせず安定IDで正規化する。
- **Camera/render hashを分離**：元`SceneCameraInfo` view0 pos/at/FOV/isValid、GPU occlusion ZPass/ModelCtrl表示/effect、モデルdraw-buffer counter。見た目の差とgameplay差を混同しない。
- **Schedule log**：Stage世代、borrowed reader開始/終了、Quiescing・worker start/finish・Stage dtor entry、thread ID、frame CPU/GPU時間。低負荷の固定長in-memory記録を使い、**OFF群でも同じ計測負荷**を与える。
- 最初に変わったフレームの**最初に違った状態**を出す。デバッグログ出力そのものがフレーム速度と非同期順序を動かすため、同期計測とゲームplayback計測を分離する。

## 4. 危険Tier

| Tier | 危険 | 発生条件 |
| --- | --- | --- |
| **0** | Stage削除と借用読者が重なるUAF | destructor/heap破棄中に古い`CollisionParts*`やcamera ticketを参照 |
| **0** | 元partsを別Octreeに再登録 | nativeが所属listを移動しゲーム衝突管理に干渉 |
| **0（query解禁前）** | 全形状KCollision固定scratchの再入 | 球/矢印/プレイヤー球/円盤系が共通固定ringを使用 |
| **1** | filter/radius/valid flagsの欠落、candidate overflow | カメラの壁判定候補不足、壁抜け |
| **1** | Stage中の動的地形の更新・個別破棄 | 旧ポインタまたは旧行列、削除・移動と同時に参照 |
| **1（描画解禁時）** | GPU occlusion→CPU state feedback | 観賞用視点でZPassが変わりModelCtrl/effectの状態が変わり得る |
| **2** | 候補重複と並び順 | hit優先順位の不一致、部分集合の誤認 |
| **3** | 64bit generation周回 | 現実のStage切替回数では極めて低確率、対策後回し |

**次に実装すべき最小の診断はG1の破棄前停止点の観測**。未知のゲーム側mutexやEventの下で`StageScene`デストラクタから無条件に待つフックを追加しない。Stage消滅が別threadで進む契約が未確認のまま、G2の生ポインタ検索は有効化しない。

本資料の結論は「7073704の準備コードと静的根拠の評価」。**ゲーム内の問い合わせ・表示・TAS非干渉を実測済みという意味ではない**。
