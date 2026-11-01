# TAS観賞用カメラ — StageScene::drawMainのview0描画実callsiteとcapture順

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。**ユーザー提供NSOの静的解析のみ。C++実装は変更せず、実機/Yuzu/ゲーム実行なし**。

[ViewRenderer明示カメラAPI・共有GPU状態監査](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md)と[SubCameraRenderer view1 gate](TAS_OBSERVER_CAMERA_SUB_RENDERER_VIEW1_GATE_AUDIT.md)に対し、**実際のStageSceneがViewRendererをいつ、どの引数で呼ぶか**を解決する。Hook候補の命令位置は確認できたが、同時にGPU状態や描画バッファを変更しない「安全フック」の証明はまだない。

## 証拠

- [B] 本NSO実命令と動的シンボル、[D] OdysseyDecomp固定ソース、[I] 設計推論。
- main-100 SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1` +16ゼロ、展開text SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。
- 固定[OdysseyDecompコミット`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。[StageScene.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/src/Scene/StageScene.cpp)はdrawMainの全実装を復元していないので、**ここでの本体はNSOを一次資料にする**。
- [ViewRenderer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Draw/ViewRenderer.h)、[SubCameraRenderer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Draw/SubCameraRenderer.h)、[Scene.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp)。

## 1. 実際のStageScene::drawMain [B]

`StageScene::drawMain() const`: VA`0x4CCAF8` size`0xA7C`（終端`0x4CD574`）。

| VA | 命令 / callee | 意味 |
| --- | --- | --- |
| `0x4CCB20` | BL `al::getSceneDrawContext` `0x9CF300` | 描画context取得 |
| `0x4CCB2C` | BL `LayoutTextureRenderer::drawToTexture` `0x8B73C4` | 別のtexture描画が先行 |
| `0x4CCB50` | BL `getSceneFrameBufferMain` `0x9CF2E4` | main render target取得 |
| `0x4CCB60/0x4CCB70` | `Viewport::Viewport / apply` | viewportの準備 |
| `0x4CCB8C` | BL `getLookAtCamera(..., index=0)` `0x83BB00` | **TAS主カメラview0**を取得 |
| `0x4CCBA4/0x4CCBC4` | BL `0xBEF088`（memcpy相当） | LookAtCameraの行列/パラメータをstack側の描画用一時領域へコピー |
| `0x4CCBD0` | BL `getProjection(..., index=0)` `0x83BB9C` | **view0投影** |
| `0x4CCBDC` | BL `Projectionコピーコンストラクタ` `0x9C0060` | stack投影を用意 |
| `0x4CCC28` | BL `SubCameraRenderer::tryCapture` `0x87CA30` | 非nullのsubrendererがあればmain draw前にcapture試行 |
| `0x4CCEEC` | BL `ViewRenderer::drawView(index,...)` `0x87E504` | **主3D描画をindex=0で実行** |
| `0x4CCF08/0x4CCF14` | `Viewport::apply / FrameBuffer::bind` | 以後のchromakey/layout描画等でrender target再設定 |
| `0x4CCFC8/0x4CCFD8` | `drawKitList / drawKit` | HUDなど追加描画経路 |
| `0x4CD018` | BL `ChromakeyDrawer::drawChromakey` `0x982BD8` | 状態によるchromakey描画 |

描画構成は単に`drawView`を呼ぶだけではない。SubCamera capture、viewport、rendererの主3D、別draw list、HUDや特殊なcharacter/chromakey描画が`StageScene::drawMain`に組み込まれている。[B]

## 2. ViewRenderer::drawViewの実引数設定 [B]

`0x4CCEC4–0x4CCEEC`:

~~~asm
4ccec4: ldur x0,[x29,#-0x58] ; ViewRenderer*
4ccec8: add  x3,sp,#0x40   ; copy-constructed Projection*（stack）
4ccecc: sub  x4,x29,#0xe0  ; copy-constructed Camera*（stack）
4cced0: sub  x6,x29,#0x80  ; viewport（stack）
4cced4: mov  w7,#1
4cced8: mov  w1,wzr        ; **viewIndex=0**
4ccedc: mov  x2,x27        ; DrawSystemInfo*
4ccee4: mov  x5,x21        ; main framebuffer
4cceec: bl   0x87e504     ; ViewRenderer::drawView(0,...)
~~~

この関数にはindexを独立カメラへ変えることなく、**描画用Camera/Projectionを引数で渡すというABI上の境界**が存在する。ただし`StageScene`内では純正view0からコピーした一時オブジェクトを渡す。[B] mode別のstack上の修正をすべて分析していないため、単にLookAtCameraの値をそのまま書く実装に置換してよいとの意味ではない。

## 3. Main renderの前後には独立した処理がある [B/I]

`0x4CCC28`の`SubCameraRenderer::tryCapture`は[別監査](TAS_OBSERVER_CAMERA_SUB_RENDERER_VIEW1_GATE_AUDIT.md)の通り`SceneCameraInfo.viewArray[1].isValid`を要求。**view1の純正captureがmain drawより先に走り得る**構造である。これはユーザーの「観賞用cameraが先行してTAS側が非同期化するのでは？」という懸念を考える際、正規のサブ描画がそもそも存在することを示す。ただし純正のsub-camera運用と勝手なobserver追加描画は同じ契約ではない。

`0x4CCEEC`の直後、`0x4CCEF4`は描画側にある一時flagをzeroし、`0x4CCF08/0x4CCF14`はviewport/framebufferを明示的に再設定する。その後、Stage scene特有の3D/2D/特殊描画が続く。[B] **したがって「drawViewの直後ならglobal GPU stateが自動的に全部戻った」という証拠はない**。[I]

## 4. TASを壊さない描画hookの候補を絞る際の制約 [I]

1. **StageScene::drawMain内の命令は具体的に同定したが、安全なhookは未確定**。ゲーム本来のdrawView呼出し元に影響を与えず観賞用drawを追加するには、GPU context・framebuffer・viewport・shader/renderer・view indexの保存復元、draw timing、次のchromakey/layout passとの順序を検証する。
2. **主view0/SceneCameraInfoを変更しない**。ClippingJudgeのall-valid-view union、view0のSwitchArea lookAt、LOD更新への副作用を防ぐ。[非同期clip監査](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)参照。
3. **純正モデル計算を二度呼ばない**。`ModelCtrl::calcView`はdisplay list/occlusionとbuffer counterを再設定し、`ModelDrawerBufferUpdate::draw`はG3DとUBO更新+カウンタ消費をする。[calcView監査](TAS_OBSERVER_CAMERA_MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT.md)、[drawBuffer監査](TAS_OBSERVER_CAMERA_MODELCTRL_DRAWBUFFER_MUTATION_AUDIT.md)。
4. **GPU occlusion結果はview間で自動分離されない**。クエリのdefault mask`0xFF`、三重slotの同一query結果の使用条件が残る。[GPU三重slot監査](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md)参照。
5. **遠方actorはrender-onlyで表示欠落する可能性**。純正`onDrawClipping`はmovement executorとsensorを変更するため使わない。[draw clipping監査](TAS_OBSERVER_CAMERA_DRAW_CLIPPING_GAMEPLAY_GATE_AUDIT.md)。

## 5. 再現 [B]

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)に従い同一NSO・text hashを確認。主要範囲:

~~~bash
llvm-objdump -d --start-address=0x4ccaf8 --stop-address=0x4ccc4c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x4ccebc --stop-address=0x4cd040 /tmp/observer-nso-audit/text.o
~~~

主要命令ワードはNSO実体と一致:

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
words={0x4CCB88:0x2A1F03E1,0x4CCB8C:0x940DBBDD,
       0x4CCBCC:0x2A1F03E1,0x4CCBD0:0x940DBBF3,
       0x4CCC28:0x940EBF82,0x4CCED8:0x2A1F03E1,
       0x4CCEE4:0xAA1503E5,0x4CCEEC:0x940EC586,
       0x4CCF08:0x940A5285,0x4CCF14:0x940A4435}
for va,word in words.items():assert unpack_from('<I',t,va)[0]==word,hex(va)
def bl_target(va):
 w=unpack_from('<I',t,va)[0]
 assert w>>26==0b100101
 delta=w&0x3ffffff
 if delta&(1<<25): delta-=1<<26
 return va+4*delta
assert bl_target(0x4CCEEC)==0x87E504
assert bl_target(0x4CCC28)==0x87CA30
print('PASS StageScene main renderer callsite and subcapture ordering')
~~~

**限定結論**: `StageScene::drawMain`で主view0の明示Camera/Projectionを渡す実命令`0x4CCEEC`を特定、SubCamera captureはその前。**これはhook候補の特定であって、非干渉/再入安全なhookの認定ではない**。次に必要なのは個別renderer state writeの完全な保存・復元と、正規draw-buffer worker/Graphics GPU resourceの寿命検証である。
