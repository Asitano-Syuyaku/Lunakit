# TAS観賞用カメラ — 追加view/追加drawを避ける「主描画1回のCamera引数差替え」候補

調査日: 2026-11-01。対象: LunaKit `feature/tas-observer-camera`、SMO 1.0.0 `main-100`。**設計判断用・静的解析のみ。C++変更、実機/Yuzu実行なし。**

## 0. 新たな候補の位置づけ

これまでの課題は2つの「観賞用描画」方式が本体TASへ副作用を持つこと。

1. **SceneCameraInfoに有効viewを追加**: [async clipping監査](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)で`ClippingJudge`が全valid viewの視錐台和集合を使い、遠方actorの`endClipped`から**movement executor再登録**へ到達し得ることが確定。
2. **通常の描画に観賞用描画をもう1 pass追加**: [GPU triple-slot監査](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md)で同一GPU queryのslot再利用、[描画バッファ監査](TAS_OBSERVER_CAMERA_MODELCTRL_DRAWBUFFER_MUTATION_AUDIT.md)と[calcView状態監査](TAS_OBSERVER_CAMERA_MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT.md)でModelCtrlのbuffer/display list状態更新、[view index容量監査](TAS_OBSERVER_CAMERA_RENDER_SLOT_CAPACITY_NULL_AUDIT.md)でview配列の固定容量を確認。

**第三の候補**: **ゲーム本体の`SceneCameraInfo/view0`を変更せず、通常の`StageScene::drawMain`内で1回だけ呼ぶ`ViewRenderer::drawView`の`Camera`／`Projection`引数に観賞用の独立した行列を渡す。** 観賞用カメラは論理状態として独立し、表示パスだけ観賞用になる一方、TASのカメラポーズ・入力・actor clippingの既存更新はそのままにする。

この方式は**導入可能性を調べる研究仮説**であり、現時点で動作・非干渉を証明できていない。

## 1. 正確な実命令の境界 [B]

- [StageScene.drawMain実callsite監査](TAS_OBSERVER_CAMERA_STAGESCENE_DRAWMAIN_CALLSITE_AUDIT.md): `StageScene::drawMain() const 0x4CCAF8`（size`0xA7C`）は、純正`getLookAtCamera(index=0)` `0x4CCB8C`、`getProjection(index=0)` `0x4CCBD0`から描画用一時Camera/Projectionを生成し、**`0x4CCEEC`で`ViewRenderer::drawView(0,drawSystem,projection,camera,renderBuffer,viewport,...)`を1回直接BL**。
- 本NSOの`0x4CCED8`は`mov w1,wzr`でview番号0を保持。`0x4CCEC8`は`Projection*`、`0x4CCECC`は`Camera*`をstack内一時オブジェクトへ設定、`0x4CCEE4`は主renderbufferを渡す。
- [ViewRenderer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Draw/ViewRenderer.h)には`drawView(index,...Projection const&,sead::Camera const&,...)`の明示ABIが存在する。
- この`drawView` wrapperが`SceneCameraInfo`へのstoreを行わないことは[view slot監査](TAS_OBSERVER_CAMERA_RENDER_SLOT_CAPACITY_NULL_AUDIT.md)の`0x87E504–0x87E5D8`で確認。ただし描画本体`0x87E5D8`の**共有GPU subsystem updateの副作用は依然存在**。

バイナリ同定は本NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1`＋16ゼロ、text SHA `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。

## 2. 何を回避できる可能性があるか [I]

| 干渉源 | 単一描画引数差替えなら |
| --- | --- |
| `SceneCameraInfo`の追加valid view | **変更しない**なら`ClippingJudge`は既存TAS view集合だけを見る |
| view0のゲーム用カメラPose / CameraAt | それらを**書き換えない**なら、StageSwitch/ModelLodCtrlが読む値はTAS用のまま |
| `CameraDirector::update()`の2回実行 | 追加のDirector updateは原理上不要 |
| `ModelDrawerBufferUpdate::draw()`の2回実行 | 純正workerをもう一回開始する必要はない |
| `ModelCtrl::calcView()`の2回実行 | 観賞用専用のモデルcalcViewを追加する必要はない |
| 2度目の`ViewRenderer::drawView` | **追加描画がなく、既存の1回を置換する**ため描画回数そのものは維持できる |
| view1の配列容量・null slot | 独立のview1登録が不要なら当該境界を使わない |

**これらは設計上の消極的な回避可能性**であり、既存callのレジスタ引数を適正に差し替えられるか、実際にゲームが同一描画状態になるかは未実装・未検証。

## 3. それでも残る具体的なP0 [B/I]

### 3.1 純正clip基準と観賞用視野が食い違う

`ClippingJudge::update`と`ClippingActorInfo`は従来の`SceneCameraInfo` view0に基づいてactorをクリップする。Observerが別のカメラ方向へ向くと、**本来clipされたactorは非表示・非更新**のまま。観賞用カメラから必要なモデルが見えない可能性がある。これを`onDrawClipping`で解除するとmovement executor/hit sensorが変更されるため、[既存監査](TAS_OBSERVER_CAMERA_DRAW_CLIPPING_GAMEPLAY_GATE_AUDIT.md)の通り不採用。

**TAS優先モードでは遠方actorの表示欠落を仕様上許容するか、主actorに触らないproxy描画を別に設ける必要がある**。

### 3.2 GPUオクルージョン結果が変わる

主`drawView(index=0)`に観賞用の`Camera`を渡せば、`GraphicsSystemInfo::updateViewGpu`は**観賞用camera行列**でシャドウ・オクルージョン・postprocessingを更新し得る。[GPU三重slot・mask監査](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md)で`ModelOcclusionQuery`のdefault mask`0xFF`とGPU current/CPU previous slot使用を確認済み。[ModelCtrl::calcView監査](TAS_OBSERVER_CAMERA_MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT.md)は`getZPassCount`の結果からdisplay list・可視性を更新することを確認した。

したがって**1描画にしても、GPU queryの結果が元のTASカメラと異なり、後続のmodel/effect CPU状態が変わり得る**。queryを何もせずにdisable/restoreできるとの仮定は置かない。GPU結果の分離、観賞用passでのquery mask/resolveの変更可否を別途解析する。

### 3.3 一部rendererはSceneCameraInfoを直接読む

`GraphicsSystemInfo::preDrawGraphics(0x879A04)`は`ViewInfo::setFromSceneCameraInfo`を呼び、`SceneCameraInfo`のカメラと投影を直接コピーする。[描画境界監査](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md)。したがって、`drawView`だけで行列を差替えても、**影・effect・texture/reflect/preset等の全subsystemが同一観賞用行列になる保証はない**。内部view mismatchと画面品質の問題が残る。

### 3.4 純正描画の特殊経路とアニメーション

`StageScene::drawMain`には`SubCameraRenderer::tryCapture`、chromakey、HUD、player/scene mode別の分岐、stackカメラ一時コピー・補正が存在する。[実callsite監査](TAS_OBSERVER_CAMERA_STAGESCENE_DRAWMAIN_CALLSITE_AUDIT.md)を参照。観賞用の引数差替えがそれらの機能・UI座標・ポストエフェクトに影響し得る。`Renderer::drawView`内部のglobal render stateも、すべてが元通りになると静的証明していない。

### 3.5 GPU負荷・resource request

描画の回数が1回でも、**観賞用視点でのGBuffer/shadow/GPU query対象の違い、texture/cacheの要求**が性能/非同期スケジュールに与える影響は未検証。ゲーム本体のasync resource streamingをcameraPosで直接起動する経路は調査範囲で未発見だが、純正gameplayがdeterministicであることの保証にはならない。

## 4. 非干渉の評価基準（未実施） [I]

静的研究から将来の受け入れ条件として次を分ける:

- **Simulation一致**: TAS player pose/velocity、RNG、Nerve、stage switch、actor movement executor集合、HitSensor、collision director状態がベースラインと同一。
- **Camera input一致**: game用`SceneCameraInfo`全viewのpos/at/FOV/isValid、CameraDirector tickets、Pad input、playerの進行方向がベースラインから不変。
- **GPU feedback**: occlusion Z-pass results / ModelCtrl visibility / effect計算flagが変わり得る。これをgameplayに波及させない仕組みまたはモデル状態を含む比較が必要。
- **Scheduling**: ModelDrawBufferCounter（3段循環）、ModelCtrl`+0x15C`、Async worker Event、GPU fence/texture requestの処理順が不変。
- **表示機能**: 観賞用cameraの追従、純正角度/壁/レール制限の使用、遠方clipped actorの表示欠落、UI/ポーズ/2D/デモ/水中の各ケース。

**数フレームの一致やクラッシュなしだけを「完全な非干渉」とみなさない**。TAS determinismの検証にはユーザー指定の実行ゲートが必要であり、ここでは実行しない。

## 5. 優先順位と次の具体的P0

1. **第一候補**: ゲーム用`SceneCameraInfo`を不変とし、`StageScene::drawMain`が渡す`Camera/Projection`だけを観賞用に置換する「単一draw・行列差替え」を、ABI・登録不要・frame timingの側面からさらに静的に研究。
2. **独立性の核心**: observerの見た目用行列が`GraphicsSystemInfo::updateViewGpu`に入った後、**GPU occlusion resultがModelCtrl::calcViewへ戻る**経路をどう分離するか。
3. **純正FollowLimit利用の副作用**: 観賞用`FollowLimit::start/movement`の[共有collision scratch](TAS_OBSERVER_CAMERA_KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT.md)と入力/areaObj/scene cacheを別ゲートで解く。描画分離だけでは不十分。
4. **UI/モデル欠落**: 画面外actorのmodel dataを**ゲーム本体のmovement clip flagを書き換えずに**renderする可否。許容できないならvisual proxyが必要となりコストが跳ね上がる。
5. **実行・実装は未着手**。C++フック、描画pass追加、無断GPU query改変、ゲーム実行はいずれもこの研究の対象外。

## 6. 読み取り専用検査

[NSO REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)と[StageScene callsite監査](TAS_OBSERVER_CAMERA_STAGESCENE_DRAWMAIN_CALLSITE_AUDIT.md)の実命令guard、[ViewRenderer監査](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md)の`0x87E504/0x87E5D8`、[ModelCtrl監査](TAS_OBSERVER_CAMERA_MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT.md)の`0x94152C`を確認する。特に直接BL`0x4CCEEC -> 0x87E504`、`0x4CCB8C -> 0x83BB00`、`0x4CCBD0 -> 0x83BB9C`が成立することが前提。

**限定結論**: 追加view/追加drawに伴う複数の大きな副作用を、**通常の描画引数だけを差し替える**ことで回避できる可能性がある。一方、GPU occlusion→CPU表示/effect状態の変化と、純正simulationカリング視野の不一致、共有collisionによる追加camera movementの副作用は未解決。**安全性未証明だが、追加view・追加passより先に検討する設計候補**。
