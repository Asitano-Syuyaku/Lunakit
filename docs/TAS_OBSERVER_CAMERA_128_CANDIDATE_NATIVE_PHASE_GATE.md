# TAS観賞用カメラ — 純正候補128件上限と、地形検索を追加する前の更新フェーズ条件

更新日: 2026-11-02。対象: LunaKit `feature/tas-observer-camera` HEAD確認時`3cd3150fc60de87b78373caef4ad039919414153`、SMO 1.0.0 `main-100`。**既存のNSO・固定OdysseyDecomp・接続済みLunaKitを静的解析。Yuzu/実機なし、ゲームの実行なし、C++本体の動作変更なし。** 検証スクリプトの追加命令ガードは別コミットで管理。

[実NSO REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)のSHA-256一致を確認した`main-100`/`text.bin`を使用。実NSO hash `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、text hash `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。一次根拠 [B]=NSO実命令、[D]=固定OdysseyDecompのソース、[C]=LunaKit現HEAD、[I]=設計上の推論/実行未確認。

## 1. 初めて数値まで確定した: 純正CameraArrowCollider候補は128件 [B]

`CameraArrowCollider::CameraArrowCollider` `0x97215C`は`this+0x20`に`sead::PtrArrayImpl`を埋め込み、**`this+0x30`から128個の`CollisionParts*`を格納するバッファ**を渡して初期化する。

~~~asm
9721a0: str xzr,[x0],#0x20    ; x0=this+0x20（count/容量をゼロ初期化）
9721a4: add x2,x19,#0x30      ; **埋込ポインタ格納先**
9721a8: mov w1,#0x80         ; **容量=128**
9721ac: bl 0x72e214         ; sead::PtrArrayImpl::setBuffer(128, this+0x30)

72e220: str x2,[x0,#0x8]   ; pointer buffer
72e224: stp wzr,w1,[x0]    ; count=0、capacity=128
~~~

`CameraArrowCollider::pushBackCollisionParts(0x972DDC,size 0x2C)`は:

~~~asm
972ddc: ldr x8,[x0,#0x20]  ; low32=count, high32=capacity
972de0: lsr x9,x8,#32
972de4: cmp w8,w9
972de8: b.ge 0x972e04    ; **128件以上なら、記録もエラーもなくreturn**
972dec: ldr x9,[x0,#0x28] ; buffer*
972df4: str x1,[x9,x8]    ; index=count * 8
972dfc: add w8,w8,#1
972e00: str w8,[x0,#0x20]
972e04: ret
~~~

**Native上限は実命令から128件で確定**。ただし**128件しか存在しない／128件で安全にすべて拾える**という意味ではない。129件目以降は黙って切り捨てるため、**「native結果と同じ128件」を得ても候補完全性の証拠にはならない**。一方、現LunaKit[ObserverCollisionCandidateCollector.h](../include/camera/ObserverCollisionCandidateCollector.h)は定数`Capacity`到達で`Failed`とし、部分集合を公開しないため、**nativeより明示的な失敗条件を持つ**。[C]

### 比較テストに必要な三つの別の判定 [I]

1. **native互換**: 同じ検索球・用途filter・valid flag・native Octree巡回順で得た`先頭128件`を、**順序と重複まで**照合する。重複除去やソートはしない。
2. **安全な完全性**: observer collectorが`Failed`なら**候補配列を公開せず、検索・カメラ衝突を不許可**。nativeも`count==128`なら**候補飽和の疑い**として別記録する（`count==128`だけでは実際の超過は断定できない）。
3. **レンダリング/TAS非干渉**: 候補集合が一致しても、Native KCollision scratch再入やGPU feedbackの安全性は**別のP0**。候補一致だけでqueryやカメラ開始を有効にしない。

容量を例えば256へ上げれば**候補を多く保持できるかもしれない**が、純正の候補数・順序・後段の処理負荷とは変わる。初回の互換性試験では128を基準とし、失敗/過密ケースと分ける。

## 2. 純正の候補算出は空間filterまで含めた連鎖 [B/D]

[純正候補検索・scope付きkeeper切替監査](TAS_OBSERVER_CAMERA_NATIVE_CANDIDATE_SWEEP_KEEPER_SCOPE_AUDIT.md)の`CameraArrowCollider::update 0x972B40–0x972DBC`で:

- 検索のskip flag `this+0x48D`がtrueなら**候補数リセット・検索・一時PtrArray切替をskip**。`0x972B40/44`から`0x972D98`へ飛ぶ。**前回候補の破棄/再使用タイミングも観賞用と合わせる必要がある**。
- 通常は`this+0x20`の`count`を0にして、`A=this+0x440`、`B=this+0x44C`を使い、中心`(A+B)/2`、半径`max(|A-B|/2,|center-(B+offset_i)| for i=0..3)`を作り、`0x972D7C`で`alCollisionUtil::searchCollisionParts`を呼ぶ。
- [CameraCollisionPartsFilter](../include/camera/ObserverCameraPartsFilter.h)は`CollisionParts+0x140`の特殊用途名がnullまたは`CameraMoveLimit`なら許容し、その他のspecial-purposeは除外。`alCollisionUtil::isInvalidParts(0x84D064)`は**user/system両方のvalid bit`+0x168/+0x169`**も検査する。
- Octree`searchWithSphereRecursive(0x84AF5C)`はnode listの`CollisionParts`ごとに`isInvalidParts→checkBoundingSphereRange→callback`の順に判定し、子8ノードの空間交差に応じて再帰する。
- 純正は以前のPtrArrayを保存して一時切替し、処理後に**前のPtrArrayを再validate、無い場合にinvalidate**。一時切替の対象は`CameraArrowCollider::getCollisionDirector`が返すDirector。観賞用private Directorなら元Directorへ触らずに済む可能性がある。**invalidate後のkeeper内のborrow pointer寿命は別管理**。

**上限128は、このfilterと検索球を通過してcallbackへ渡された件数**の上限であり、Stage全体の`CollisionParts`数や全KCL三角形数ではない。

## 3. 最重要: 現行RunTasHookSceneのclone診断は純正movementより前 [C/D]

[現在のsrc/main.cpp L93–118](../src/main.cpp#L93-L118):

~~~cpp
RunTasHookScene(scene) {
    traceScene(MovementBegin,...);
    // runTas(scene)、TAS/ghost処理
    ObserverCameraResearch::runCloneTest(scene);
    ObserverCameraResearch::runPrivateCloneTest(scene);
    ObserverCameraResearch::runPrivateCollisionCloneTest(scene);
    orig(scene);  // **純正Scene::movementはこの後**
    STAS::instance()->finishFrame();
    traceScene(MovementEnd,...);
}
~~~

これは**既存の未開始clone生成診断**の位置。ここへ**native地形検索を単純追加してはいけない**。[I] 純正`Scene::movement`は（[固定decomp Scene.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp)）:

~~~text
incrementDrawBufferCounter
SceneStop/ScreenCover update
waitUpdateDrawBuffer (以前の描画buffer worker完了待ち)
AudioDirector::updatePre
updateNerve
control (StageScene::control内にactor/Stageの更新がある)
AudioDirector::updatePost
waitUpdateCalcView
ModelDisplayListController::update
executeUpdateDrawBuffer (次の非同期worker起動)
ModelOcclusionCullingDirector::calc
return
~~~

元ゲームの`CollisionDirector::execute(0x847574)`はactive keeperに`movement`をvirtual dispatchし、`CollisionPartsKeeperOctree::movement(0x84B264)`は動的partsの所属listを再配置する。[動的Octree監査](TAS_OBSERVER_CAMERA_DYNAMIC_PARTS_OCTREE_MOVEMENT_AUDIT.md)。**これらが実Stageのどのexecute table順序に入るかは未復元**。したがって:
- `orig(scene)`**前**: そのフレームのcollision matrix/Octree更新が済んでいるとは言えない。
- `orig(scene)`**後**: Scene::movement内の更新は終わるが、**非同期モデル描画buffer workerが新規に始まっている**。GPU/collision全スレッドの静止点とは見なせず、次にSequence::updateNerveでScene削除準備へ移る可能性もある。
- どちらも**自動的に安全な参照地点ではない**。実Stageのcollision update順とStage削除のreader終了条件を別に確かめ、ステージ世代＋borrowのscopeを一回のmovement内に制限する。

Stage削除workは[worker完了ゲート](TAS_OBSERVER_CAMERA_WORKER_COMPLETION_PREDELETE_GATE_AUDIT.md)の通り別threadから始まり得る。**最後のmovement→削除worker開始まで過去Yuzuで約621–627msだったことを固定の安全猶予としない**。

## 4. 次にCodexを最小限だけ使うための実験ゲート [I]

| Gate | 作業内容 | 比較・合格条件 | 前提 |
| --- | --- | --- | --- |
| **G1b** | **native pointerの無いdummy lease**（epoch、state、activeReaderCount）をScene update中に取得→開放 | 通常退場/reload/E3の全観測経路でpre-delete/deleting destructor入口にreader=0、ログ欠落がない | 最優先。C++追加時も実際の地形には触れない |
| **G2a** | **純正の検索球(C,r)の値だけ**を診断記録。128件上限/skip flagを確認 | A/B/4offsetに基づく(C,r)が一致。過密Stageでnative候補128の飽和率を別観測 | G1b通過。observer native candidate searchはまだしない |
| **G2b** | 既存`ObserverCollisionCandidateCollector<128>`へ固定地形だけ球範囲検索 | **元Octreeの所属list・count・main active keeper不変**、順序と重複を含めnative先頭128件と一致。overflow時はFailedでquery禁止 | 地形更新完了地点とworker/Stage lifetime確認後 |
| **G3** | private Directorへprivate PtrArrayを**一時設定して戻すのみ** | 元Director不変、旧PtrArrayがあれば復元。Stage削除前に借用reader数0 | native query禁止 |
| **G4** | Native collisionの最小問い合わせ | 球・矢印・プレイヤー球・円盤系の共有ring `0x1DD9498`への**全形状**の再入なし、TAS状態差なし | G3と共有scratchの同期証明 |
| **G5/6** | observer camera start/update/render | input, velocity, player motion, Stage switches, actor executor集合、GPU occlusion→CPU feedbackをOFF/ONで比較 | G4以降 |

G2bでリストを増やす目的なら、**native-compatible 128 countの監査**と**observer-safe larger capacity**の二段モードは別に検証する。`Collector::Ready`は0件でも成立するので「正常に全部取得できた」と誤解しない。PtrArrayへ`CollisionParts* const*`をABI確認なしでreinterpretするのも禁止。

## 5. 検証の自動化（今回追加）

[`scripts/verify_observer_research.py`](../scripts/verify_observer_research.py)へ3ブロックの実命令チェックを追加：

- `native camera candidate buffer is 128 and silently saturates`：17命令。
- `native camera sweep and scoped keeper restoration`：16命令。
- `collision director executes active keeper movement`：11命令。

**計44命令・10直接BL/分岐先がローカルのtext.binに一致**（追加のローカルread-onlyチェックとSHA）。スクリプトは指定したローカルNSOからSHA・関数を検証するだけ。ゲーム本体のバイナリをGitHubに保存しない。**これはABI静的証拠の機械的再現であり、TASの実行一致やレース不存在の証明ではない**。

## 6. 判定

- **確定**：Native128上限、埋込PtrArray、無言の飽和、検索球と4offset、pure Octree候補callback、active keeperのmovementの差（PtrArrayはno-op）、LunaKit clone診断は`orig(scene)`前。
- **未確定**：ゲーム中のオブザーバー用「確実な地形更新完了」地点、Stage退役のexclusive borrow閉鎖、全readers/threadsの同期、動的地形の個別生存、raw`CollisionParts*`とnativePtrArrayのABIを満たす保持方法。
- **方針**：次のC++検証はG1bとG2aの値のみ。G2b(native pointer借用)やG4(native KCollision衝突)を先に有効化しない。今回の調査は実装・動作検証が未完了。
