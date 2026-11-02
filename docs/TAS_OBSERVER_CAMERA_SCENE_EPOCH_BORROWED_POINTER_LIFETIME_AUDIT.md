# TAS観賞用カメラ — stage世代番号とシーン寿命のギャップ・borrowed地形ポインタの失効

更新: 2026-11-02。調査対象: LunaKit `feature/tas-observer-camera` のHEAD `388fb921df8c9b60e0693acad8f0ed13ce8f372f`。**接続済みソースの読取り監査。C++変更・ゲーム/Yuzu/実機実行なし**。

焦点は、既存`ObserverCloneRequest`のatomic世代管理・`ObserverPreparedClone`のpublicationと、**実オブジェクトの生存期間**の違い。結論：**古いgenerationの要求を拒否できることは確認できるが、取得済み`CameraTicket*`/`CollisionParts*`が利用終了までliveである保証にはならない**。地形を私有PtrArrayにborrowする案ではここがP0。

## 1. 現在の実装が既に提供する保護 [C]

- [ObserverCloneRequest.h L13–22](../include/camera/ObserverCloneRequest.h#L13-L22) の`resetForScene`はglobal generationをatomicで増やし、`mExpectedScene`と`mExpectedGeneration`をセットする。`request/consume`はgenerationとscene pointerが合うことを検査。
- [ObserverPreparedClone.h L16–43](../include/camera/ObserverPreparedClone.h#L16-L43) は`std::atomic<Scene*>`、`std::atomic<CameraTicket*>`、`generation`でticketを公開。`get`はscene/generationを複数回照合し、失効した古い結果を取り違えにくくする。
- [src/devgui/windows/WindowTASTools.cpp L76–101](../src/devgui/windows/WindowTASTools.cpp#L76-L101) は`resetForScene`時に3種類のrequestをリセットし、3つの`PreparedClone`をinvalidateする。`runPrivateCollisionCloneTest`は`consume`を使い、診断用専用scene/CollisionDirector/カメラを生成して`publish`する。
- [src/main.cpp L93–114](../src/main.cpp#L93-L114) は`RunTasHookScene`で3種類の`run*Test(scene)`を`orig(scene)`の前に呼ぶ。[src/main.cpp L116–128](../src/main.cpp#L116-L128) の`SceneEndInitHook`は`StageScene`なら`orig(scene,info)`の**前**に`resetForScene(scene)`を呼ぶ。
- [ObserverPrivateScene.h](../include/camera/ObserverPrivateScene.h) はprivate scene情報を`*privateScene = *primary->mPoserSceneInfo`で**浅くコピー**し、専用inputと専用collision ptrだけ明示上書き。**ターゲット・CameraResourceHolder・SnapshotSceneInfo等が全部privateになるわけではない**。
- [ObserverPrivateCollision.h](../include/camera/ObserverPrivateCollision.h) は専用の空`ExecuteDirector`/`CollisionDirector`を構築するだけ。既存地形は登録せず、Game側のネイティブ`CollisionParts`の寿命にも関与しない。

これらは**現状の未開始cloneに対する良いfail-closedの基礎**。[C] ただし`SceneEndInitHook`は**シーン破棄フックではなく初期化完了経路**であること、生成診断後のメモリ所有・解放を自動管理するものではないことに注意。

## 2. Atomicが保証すること／しないこと

| 項目 | 静的に確認できる | まだ保証されない |
| --- | --- | --- |
| UIからScene更新スレッドへの要求 | `request`がatomicでgeneration付きpublishし、`consume`が必要条件を再照合する | `Scene*`がcompare後の全時間生存していること |
| 生成済みcloneの公開 | `ObserverPreparedClone::publish/get`がscene＋generationで一致判定し、公開書込をreleaseする | `get`が返した`CameraTicket*`を後続で参照する間の**scene heap寿命** |
| Scene入替の通知 | `resetForScene`がgenerationを増やし、`PreparedClone.invalidate`を実行する | **旧sceneの読者処理を止めてjoinするbarrier**、旧heap破棄との順序 |
| 観賞用collisionの私有Director | manager/keeper/ArrowHitInfo配列を独立確保する | [Native固定scratch](TAS_OBSERVER_CAMERA_KCOLLISION_RING_WRITE_AUDIT.md)および**元`CollisionParts*`の寿命** |
| Draw mailbox | 描画姿勢の**値**をゲームポインタから切り離して運ぶよう設計 | Rendererから参照するGBuffer/shadow/query等のGPU共有資源寿命 |

### TOCTOUを具体化 [I]

~~~text
Scene更新/描画 worker A             Scene初期化・破棄側 B
  ticket = prepared.get(oldScene)
  ※ generationは一致
                                    new stage resetForScene()
                                    old stage/old heapを解放
  ticket->...  ← oldSceneの領域を参照し、use-after-free可能
~~~

`PreparedClone::get`が何度generationを照合しても、**returnしたraw pointerのdereferenceとheap破棄の間には別の同期が必要**。[C/I] `mScene`はポインタ値として比較されるだけで、参照カウントもhazard pointerも発行しない。

**重要な現在地の区別**: まだカメラをstart/update/renderしておらず、外部スレッドへticketを持って処理する実コードも確認していないので、**このraceが現状の試験で実際に起きたとの主張ではない**。将来query・描画を解禁した場合のP0設計制約。

## 3. 実装コストの小さい所有・寿命モデル [I]

**第一候補は「native pointerをScene更新スレッドから外へ持ち出さない」**。

1. `ObserverCloneRequest`やUIは**generation付きの操作要求と姿勢値**だけを交換し、`CollisionParts*`、`CameraTicket*`、`CollisionDirector*`を別スレッドへ渡さない。
2. scene update上の**明示的に安全な同期地点**で、元Octreeの範囲検索から`CollisionParts*`を収集し、**同じstage寿命で私有`PtrArray`とprivate Directorを所有**。
3. `StageScene`切替開始時に`Quiescing`へ入り**新規要求・native queryを停止**。現場で動作中の照会を完了・joinしたのを確認してから旧資源を`Retired`。`resetForScene`はその状態遷移の代用でなく、既存epoch markerとして継続利用。
4. 描画側には`ObserverDrawMailbox`のような**値のスナップショット**だけ公開する。観賞用cameraの生ポインタ・borrowed collision partsを描画workerへ渡さない。
5. 直前にscene/generationが有効であることを再検証するが、**epoch checkだけでrelease/freeとの排他を保証したと見なさない**。同じ所有者・同じthreadでframe完結する契約か、短時間の借用lease/reader-count/lockで破棄待ちを明示する。

**ステージのnative APIが明示的な終了待機を提供しない場合**は、早期解放しない安全設計または同一スレッドで完結する逐次処理を先に選ぶ。独自に「ヒープアドレスが範囲内だから生存中」と判断しない。

## 4. 地形借用のP0ゲート [B/C/I]

[Borrowed PtrArray監査](TAS_OBSERVER_CAMERA_BORROWED_COLLISION_GEOMETRY_AUDIT.md)で次を確定:

- `CollisionDirector::validateCollisionPartsPtrArray(0x8475C8)`は`keeper+0x08`に借用`PtrArray*`を保存。`invalidate(0x8475DC)`はactive keeperを戻すだけで、借用ptrは消さない。
- `PtrArrayKeeper::checkStrikeArrow(0x84B798)`は配列のcount/itemsを読みながら、**各元`CollisionParts*`をそのまま使用**。
- `CollisionPartsKeeperOctree::addCollisionParts`からは元partsの所属リストを切り離す経路が存在するため、元partsを観賞用Octreeへ再登録しない。

**結論**: Stage世代が変わっただけで旧PtrArrayの全要素が安全に解放できるわけではない。**「元地形のOwner = Stage」「Borrowed PtrArrayのOwner = 観賞用Stage state」「借用の最終使用 = Stageの退役前」**という所有関係を明示する。

## 5. 優先順位・発生条件・影響

| 優先 | 状況 | 発生条件と影響 | 対処の優先 |
| --- | --- | --- | --- |
| **P0/Tier0** | `CollisionParts*`使用中にStage破棄 | 旧Stageヒープが解放され、observer range-search/問い合わせが旧partsを参照 → UAF/クラッシュ/破損 | 借用停止→全読者終了→破棄を同期 |
| **P0/Tier0** | 初期化未完のSceneにnative cameraをstart/query | 依存するCollisionDirector/Target/ResourceHolder等が未完成 → 不正参照やstage不正 | 完全初期化・scene update同期地点を確認するまで禁止 |
| **P1/Tier1** | 同Stageで動く地形が更新される間に観賞用PtrArray作成 | 失効・移動・list更新中の一時状態を参照 → 欠落/不正な衝突対象 | 元Octree更新終了後に借用snapshotを取得、同フレーム内使用 |
| **P1/Tier1** | `PreparedClone.get`が別スレッドにticketを渡す | getter直後にgeneration変化・古いheap解放 → TOCTOU | **今はまだこの処理を追加しない**。native ptrはscene thread外に持ち出さない |
| **P2/Tier2** | 同Scene内で遠方cameraへ移動 | PtrArrayの取得半径が小さいと必要地形が不足し、壁を通る等 | 観賞用poseに応じて再取得、精度と収集コストを評価 |
| **P3/Tier3** | 64bit世代カウンタの周回 | 理論上可能でも現実的なStage切替回数では極めて非現実的 | 対策不要、直接P0にしない |

上表は**危険が現実に発生した頻度の順位ではなく、導入した場合の影響度＋発生条件＋対応コストの優先順位**。現状cloneが未開始・未queryである限り、未来のUAFを「現状バグ」として扱わない。

## 6. 次に行う小さな検証（未実施）

1. **最初**: 最新HEADに追加された`ObserverPrivateColliderCheck`が実機/Yuzuで`Matched`になるか。専用Directorへの参照が正しいことを検査。失敗なら次へ進まない。read-only checkerが`Matched`でも**実生存の保証ではない**。
2. **次**: Native queryなしで、Scene更新スレッドの安全な地点に限り`searchCollisionPartsWithSphere`から少量の固定地形`CollisionParts*`を収集し、before/afterの元リストcount、`CollisionParts+0x18`所属、元Director active keeperが不変か確認。
3. **次**: 同じStage中に借用PtrArrayをprivate keeperへ渡すだけの試験。**queryしない**。active切替・戻し、borrowed PtrArray寿命、元Director不変を確認。
4. **次**: 借用したままStageを出入りする試験。新sceneの生成が開始される前に旧borrowを未使用・退役させ、解放中に元partsへアクセスしないことを確認。
5. **その後**: 共有Native KCollision scratchに対する再入・他スレッドのschedule確認が完了してから、固定地形へ最小の衝突問い合わせ。**今は行わない**。
6. **別P0**: 描画専用Camera引数差替えでGPU occlusion→CPU ModelCtrl/effectへのフィードバックとgameplay clippingを分離。[単一pass設計](TAS_OBSERVER_CAMERA_SINGLE_PASS_RENDER_OVERRIDE_GATE.md)参照。

## 7. 現在の制約と評価

- 初期化終了を通知する`SceneEndInitHook`と、Scene heapの**破棄開始を同期できる専用end/destroy hook**は別。**どの純正終了フックに対してquiesceすべきかは今後の静的解析**。
- 既存Yuzuで「空のprivate CollisionDirectorを生成してゲームが動いた」は貴重な診断結果だが、**将来のborrowed地形・collision query・stage切替の保証ではない**。
- Stage世代・request controlの現在実装は**変更せず**、ライフタイム制約をドキュメント化した。Native pointerの本体利用は次ゲートで。

**結論**: Atomic publication/generationは**公開・失効判定**。Stageの所有権・生存区間・reader終了待機は**別の問題**で、borrowed地形を導入する前に解く。TAS非干渉と実機安全性は未証明。
