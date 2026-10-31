# TAS観賞用カメラ — render-only視点の可否、GraphicsSystemInfo共有状態、stage switch・LODの境界監査

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100` / LunaKit `feature/tas-observer-camera`。**静的逆アセンブルと固定OdysseyDecompのみ**。ゲーム/Yuzu/実機実行・C++修正なし。

本書は[観賞用viewの先行表示・async clipping監査](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)のP0「ゲーム用`SceneCameraInfo`にobserverを有効登録しない**render-only経路**があるか」を追跡する。得られた結論は、**カメラ・投影を引数で明示できる描画APIは存在するが、その先に共有GPU状態への書込・全view参照・draw list操作があるため、API呼出しだけではTAS非干渉と認定できない**というもの。

## 1. 証拠固定

- [B] 本NSOの実命令と動的シンボル、[D] OdysseyDecomp固定ソース、[I] 設計上の含意・未検証仮説。ソースが存在しない実装はNSO命令を優先し、**描画でTASズレが発生したという実機観測ではない**。
- NSO SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`。build ID: `3ca12dfaaf9c82da064d1698df79cda1` + 16ゼロ。
- text VA=`0`, size `0xBF1838`, SHA `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。
- rodata VA=`0xBF2000`, SHA `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`。data VA=`0x1C4E000`, SHA `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。
- OdysseyDecomp固定 [`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。
- [ViewRenderer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Draw/ViewRenderer.h)、[GraphicsSystemInfo.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Draw/GraphicsSystemInfo.h)、[SceneCameraInfo.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/SceneCameraInfo.h)、[ViewInfoCtrl.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Project/Clipping/ViewInfoCtrl.cpp)、[ClippingJudge.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingJudge.cpp)。

## 2. 描画入口にはcamera/projectionを明示するAPIがある [B/D]

| entry | VA / size | 引数・意味 |
| --- | --- | --- |
| `ViewRenderer::calcView(viewIndex,camera,projection)` | `0x87E480` / `0x7C` | renderer+`0x40`、+`0x48`の2コンポーネントがあればvirtual `+0x08`を呼び、index/camera/projectionを渡す |
| `ViewRenderer::drawView(viewIndex,drawSystem,projection,camera,framebuffer,viewport,flags)` | `0x87E504` / `0xD4` | 指定indexと明示の`Camera`/`Projection`から一時`ViewInfo`相当を組み立て、下記の重いdraw本体を呼ぶ |
| `ViewRenderer::drawView(ViewInfo const&,...)` | `0x87E5D8` / `0x1BD4` | 実描画・GPU向け状態更新・各draw table・一時テクスチャ操作 |
| `GraphicsSystemInfo::updateViewGpu(viewIndex,camera,projection)` | `0x879C98` / `0x17C` | 明示のcamera/projectionからview別レンダリング要素に転送 |
| `GraphicsSystemInfo::setDrawEnv(viewIndex,GBuffer,camera,projection)` | `0x87962C` / `0x14` | 引数を`GraphicsSystemInfo+0x2F0/+0x2D8/+0x2E0/+0x2E8`に**直接保存** |

[ViewRenderer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Draw/ViewRenderer.h)の2つの`drawView`宣言と一致。固定decompの[TitleMenuScene.cpp L175–187](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/src/Scene/TitleMenuScene.cpp#L175-L187)でも、renderViewを取得して`drawView(0,drawInfo,projection,lookAtCamera,frameBuffer,viewport,...)`を呼ぶ実例がある。[D]

`ViewRenderer::calcView`の`0x87E4A4–0x87E4BC`はrenderer+`0x40`にある任意のsubsystemのvirtual`+0x08`へ`viewIndex,camera,projection`を渡し、`0x87E4C0–0x87E4E8`はrenderer+`0x48`に同様の情報を渡す。これらに**SceneCameraInfoのview登録が必須という実命令上の根拠はない**。ただしsubsystem内部のwrite set未監査。[B/I]

**暫定的な可能性**: Observerの`LookAtCamera`/`Projection`を独立保持し、ゲーム側`CameraViewInfo.isValid`や`SceneCameraInfo`を変更せずにこの引数経由で描画する経路を検討できる。ただし`drawView`本体は単なる行列描画ではない（次節）。**安全な既成APIという認定ではない**。[I]

## 3. drawView本体は共有GraphicsSystemInfo::updateViewGpuを実行する [B]

`ViewRenderer::drawView(ViewInfo const&,...)`は`0x87E5D8`にあり、開始後の`0x87E634`で**GraphicsSystemInfo+0x9A0配下のflag+0x68を1にstore**している（ポインタ`[GraphicsSystemInfo+0x9A0]`が指すオブジェクトの`+0x68`、正式なフィールド名は未同定）。

より重要なのは`0x87E788`:

~~~asm
87e77c: mov w1,w21      ; viewIndex
87e780: mov x2,x28      ; camera
87e784: mov x3,x26      ; projection
87e788: bl 0x879c98     ; GraphicsSystemInfo::updateViewGpu
~~~

この`GraphicsSystemInfo::updateViewGpu`は、**明示camera/projectionを下流に渡しつつ、同一GraphicsSystemInfo配下の共有オブジェクトへ更新を行う**。[B] 直接BL先:

| graphics VA | 下流関数 | 性質 |
| --- | --- | --- |
| `0x879CFC` | `FlareFilterDirector::calcView` `0x9A7E10` | view frustum |
| `0x879D0C` | `FogDirector::updateViewGpu` `0x8A3B98` | camera参照 |
| `0x879D24` | `OccludedEffectDirector::calcView` `0x9B6B70` | view/camera/projection |
| `0x879D3C` | `SSIIKeeper::updateViewGPU` `0x8D23D0` | view GPU |
| `0x879D4C` | `HdrCompose::calcGPU` `0x9AF780` | view GPU |
| `0x879D64` | `PrimitiveOcclusion::calcContext` `0xA0F7F0` | view frustum/occlusion |
| `0x879D94` | `ShadowDirector::updateViewGpu` `0xA1E0D4` | shared shadow service |
| `0x879DAC` | `ModelOcclusionCullingDirector::updateViewGpu` `0x94CF08` | 条件付きのocclusion update |
| `0x879DDC` | `PostProcessingFilter::updateViewGpu` `0x9B3F38` | postprocess |
| `0x879DF4` | `ViewRenderer::calcView` `0x87E480` | subcomponent更新 |

さらに`drawView`は`0x87E740`で`RenderVariables`を生成し、`0x87E798`で`ViewRenderer::drawSystem`、`0x87E838`で`GraphicsSystemInfo::updateViewVolume`、`0x87EC34`等で`DynamicTextureAllocator::alloc`、`0x87EA50`等で`ExecuteDirector::draw`、多くのGBuffer/postprocess/effect描画を呼ぶ。[B]

**よって、明示camera引数を受けることは**「描画処理が読み取り専用」「CPU/GPU共有状態が完全分離」の証拠にはならない。追加drawでGPU環境、shadow、occlusion、effect、heap/texture要求のタイミングが変わり得る。[B/I] ただし実行時間の増加やTAS非同期化が実機で発生したわけではない。

`GraphicsSystemInfo::setDrawEnv`は以下の直接storeのみ（引数ポインタを保持するので**寿命**も必要）:

~~~asm
87962c: str w1,[x0,#0x2f0] ; view index
879630: str x2,[x0,#0x2d8] ; GBufferArray*
879634: str x3,[x0,#0x2e0] ; Camera*
879638: str x4,[x0,#0x2e8] ; Projection*
~~~

ローカルstack上のカメラ/投影をこの種の共有環境ポインタとして登録した場合、描画の終了時や次frameの参照まで有効か監査が必要。[I]

## 4. preDrawGraphicsはSceneCameraInfoの各viewを読む [B/D]

純正の`LiveActorKit::preDrawGraphics`は [LiveActorKit.cpp L223–225](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/LiveActorKit.cpp#L223-L225)で、`mCameraDirector->getSceneCameraInfo()`を`GraphicsSystemInfo::preDrawGraphics`へ渡す。

`GraphicsSystemInfo::preDrawGraphics`: `0x879A04`。`0x879A1C–0x879A74`はgraphics+`0x2A8`に登録されたview関連オブジェクトを列挙し、`0x879A68`で:

~~~asm
879a60: mov w1,w21        ; view index
879a64: mov x2,x20        ; SceneCameraInfo*
879a68: bl 0x9837e8      ; ViewInfo::setFromSceneCameraInfo
~~~

`ViewInfo::setFromSceneCameraInfo` (`0x9837E8`) は、SceneCameraInfoの`mViewArray[index]`を読み、`0x983814`で`CameraViewInfo+0x08`のLookAtCamera参照を読む。**このgetter内に`isValid`を見て処理を省略するガードは見えない**。[B] したがって「view1をisValid=falseにしておけば、すべての描画関連のview1アクセスがなくなる」とは断定できない。また`mViewArray`のエントリ自体をnullのままにしてよいかは、列挙数と使用インデックスを確認しないと判断できない。[I]

`preDrawGraphics`は他にも`CubeMapDirector`、`ShaderEnvTextureKeeper`、`ShadowDirector`、`HdrCompose`、`VastGridMeshDirector`、`BloomDirector`などを更新する。さらに`0x879AF0–0x879AFC`で`GraphicsSystemInfo+0x2D8/+0x2E0/+0x2E8`をnull、`+0x2F0`を-1へリセットする。[B]

**重要**: `SceneCameraInfo`を全く変更しない専用描画経路の検証では、`drawView`単体だけでなく、この`preDrawGraphics`のタイミング・共有view stateを**別途設計**する必要がある。

## 5. Model LODはview0のcamera position/FOVを読み、モデルごとの状態を書き換える [B/D]

[ModelLodCtrl.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Model/ModelLodCtrl.h)の宣言に対応するNSO:

- `ModelLodAllCtrl::update` `0x94CBCC`、`updateLodAll` `0x94CB54`。`GraphicsSystemInfo::updateGraphics` `0x8797BC`は`0x879994 BL 0x94CBCC`を呼ぶ。
- `updateLodAll` `0x94CB28–0x94CB38`は`ModelLodCtrl+0x61`へフラグを書き、`DistanceLevelParam`群を更新。
- `ModelLodCtrl::update` `0x94C914`内の`0x94C97C BL 0x83BBE4`は`al::getCameraPos(IUseCamera*, **view0**)`、`0x94C9F4 BL 0x83BCD4`は`al::getFovyDegree(IUseCamera*, **view0**)`。その結果`0x94CA54/+0x60/+0x6C`で3つの`DistanceLevelParam::update`へ渡される。
- actor個別LODは[ActorInitUtil.cpp L122–145, L190–196](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/ActorInitUtil.cpp#L122-L145)でactorへの`ModelLodCtrl`作成とグローバル`ModelLodAllCtrl`登録が行われる。[D]

**精度の区別**: `ModelLodCtrl::update`は現行NSOで**view0の姿勢**を読むので、観賞用view1を追加しただけで`LOD update`が必ずその姿勢を見るわけではない。しかし**view0を一時差し替え**たり`GraphicsSystemInfo::updateGraphics`を追加実行すると、LODの値や更新時刻が変わり得る。[B/I] `drawView`単体が`updateGraphics`を直接呼ぶとはこの監査では主張しない。

## 6. view0を書き換えることはstage switchの切替にもなる [B/D]

[SwitchAreaDirector.cpp L20–34](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Area/SwitchAreaDirector.cpp#L20-L34) は`mSwitchAreaTargetInfo->update(playerHolder, cameraDirector->getSceneCameraInfo())`を毎updateで呼ぶ（スイッチAreaがある場合）。[SwitchAreaTargetInfo.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Area/SwitchAreaTargetInfo.cpp)は**`getCameraAt(sceneCameraInfo,0)`だけ**を`mCameraLookAtPositions[0]`へコピーし、countを1にする。NSOでは`0x807A60 w1=0` → `0x807A64 BL 0x83BC70`、続いて`0x807A68–0x807A84`で3軸floatを書いてcount=1。

[SwitchKeepOnAreaGroup.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Area/SwitchKeepOnAreaGroup.cpp)の`selectTargetPosArray`はAreaObjのBYML`OnCondition=2`で**カメラ注視点**を判定対象とし、`SwitchKeepOnAreaGroup::update`は結果に応じて`tryOnStageSwitch`または`tryOffStageSwitch`で`SwitchAreaOn`を切り替える。[D]

したがって「observerをview0に一瞬設定してから戻す」の方式は、**stage switch判定がその間に走る可能性**まで除外できない。[I] 一方`view1`のみを変更し、`view0`を不変に保つなら、この**特定のSwitchAreaTargetInfoのview0サンプリング経路**は影響しない。ただしClippingJudgeは[前資料](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)の通り全valid viewの和集合を使うので、view1をvalidにすることの別リスクは残る。

## 7. Scene::movement内には既に描画・viewの並列更新待ちがある [D]

[Scene.cpp L48–75](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp#L48-L75)には`incrementDrawBufferCounter` → `waitUpdateDrawBuffer`、さらに`waitUpdateCalcView` → `ModelDisplayListController::update` → `executeUpdateDrawBuffer` → `ModelOcclusionCullingDirector::calc`の順が見える。`LiveActorKit::updateGraphics`は[LiveActorKit.cpp L215–221](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/LiveActorKit.cpp#L215-L221)でcore1/core2の`executeAsync`を呼んでからgraphics updateを行う。

このため**フレーム内の任意の位置でobserver描画を差し込む設計は不可**。カリングとGPU/view更新が既に他のparallel・非同期段階と連動し、操作する`GraphicsSystemInfo`は共有である。**どのフックが安全な描画境界かは未同定**。[I]

## 8. 設計上の推奨境界（実装提案であって実装済みではない） [I]

| 方式 | 現時点の評価 |
| --- | --- |
| TAS主`CameraViewInfo`（view0）のpos/atを観賞用に一時上書き | **不採用**：actor clipping・view0 LOD・camera look-at stage switch等が読める |
| 観賞用`CameraViewInfo`を`SceneCameraInfo`へ`isValid=true`登録 | **不採用**：全valid viewのfrustum和集合がgameplay actor movement clippingを変更 |
| 観賞用行列と`Projection`を独立保持、**ゲーム用SceneCameraInfo/active viewを変えず**描画入口に明示 | **要追加監査の第一候補**：APIはあるが`drawView`はGraphicsSystemInfoの共有GPU環境にwriteする |
| view1をisValid=falseにし、描画するときだけ別行列を渡す | **注意**：`preDrawGraphics`はview index登録配列を読む。null viewで安全かと、effect/occlusion/shadowのview index資源サイズが別途必要 |
| ゲームの`ClippingDirector::execute`を再実行・強制`endClipped` | **不採用**：movement executor/hit sensorとstage/gameplayへ干渉 |
| 描画-onlyを徹底し、現在TAS主視点で生きているactorだけを観賞用に描画 | **最小干渉候補だが表示欠落あり**。遠方actorがclipされていればobserverに描けない場合がある |
| 追加描画のrender state/texture/occlusionをゲーム側と分離し、定義済み同期点で実行 | **調査課題**：再入・フレーム負荷・GPU resource order・TAS非同期性は未証明 |

**残るP0**：`ViewRenderer::drawView`のグローバルrender stateの保存/復元、`setDrawEnv`とview indexの範囲・寿命、`ModelOcclusionCullingDirector::updateViewGpu`の結果利用時系列、`ExecuteDirector::draw`がgraphics以外へ波及する経路、`preDrawGraphics`の必要最小call、actor clippingを変更せず遠方描画するためのrender-only filter。**現時点で新しいC++実装には進まない**。

## 9. 読み取り専用再現

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)でNSO SHA/3展開セグメントSHAが一致することを確認してから`text.o`を使用:

~~~bash
llvm-objdump -d --start-address=0x87e434 --stop-address=0x87e5d8 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x87e5d8 --stop-address=0x87e850 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x87962c --stop-address=0x879640 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x879a04 --stop-address=0x879c48 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x879c98 --stop-address=0x879e14 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x9837e8 --stop-address=0x983850 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x94c914 --stop-address=0x94cc70 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x807a58 --stop-address=0x807a88 /tmp/observer-nso-audit/text.o
~~~

`/tmp/observer-nso-audit/check_render_isolation.py`（ローカル読取り専用の検証用スクリプト）で**text SHAと26件の命令ワード・9件の分岐先がPASS**。ローカルへの展開パスは実装の前提条件ではなく、他環境では[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)で生成する。

## 10. 現時点の限定結論

- **確定**：引数でcamera/projectionを渡す描画APIの存在、view別GPU更新時の複数の共有subsystem呼出し、`preDrawGraphics`の`SceneCameraInfo`読取、view0専用LOD・stage switch参照。
- **未確定**：専用passがrenderer全体の共有状態を復元できるか、画面外actorをTASのmovement clipを変えず描けるか、GPU/effectの非同期がTAS結果を変えるか。
- **保持すべき制約**：TAS主camera・カリング・actor movement・ゲーム用cameraAtは一切変更せず、追加passの呼出し順/再入/scene lifetimeを監査してから実装可否を判断する。
