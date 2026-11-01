# TAS観賞用カメラ — 純正SubCameraRendererはview1有効フラグに依存

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。**NSO静的解析のみ。ゲーム/実機/Yuzuは未実行、C++未変更**。

[view slot・null参照監査](TAS_OBSERVER_CAMERA_RENDER_SLOT_CAPACITY_NULL_AUDIT.md)と[観賞用viewの非同期actor clipping監査](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)の解決候補「純正`SubCameraRenderer`なら既存ゲーム状態を変えずに独立描画できるのでは」を検査。**SubCameraRenderer::tryCaptureは`SceneCameraInfo.viewArray[1]`の実ポインタと`CameraViewInfo.isValid`を直接確認し、無効なら捕捉処理を早期に終了する**ため、純正の既存サブカメラ機構をそのまま観賞用の独立viewとして流用する案は未成立。

## 証拠

- [B] main-100の実命令、[D] OdysseyDecomp固定ソース、[I] 設計判断。
- NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1` +16ゼロ。展開text SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。
- 固定OdysseyDecompコミット`696db2ff5ed558b053c753de420504b8682f24b0`：[SubCameraRenderer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Draw/SubCameraRenderer.h)、[SceneCameraInfo.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/SceneCameraInfo.cpp)、[ClippingJudge.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingJudge.cpp)。後者は**すべてのvalid view**を判定に含める。

## 1. 実際のcapture gate [B]

`SubCameraRenderer::tryCapture()` VA`0x87CA30`、size`0x370`は次のように開始:

~~~asm
87ca54: ldr w8,[x19,#0x238] ; mNumCameraSub
87ca58: cmp w8,#1
87ca5c: b.lt 0x87cd80       ; capture対象のsub camera数が0なら帰る
...
87ca78: ldr x8,[x19,#0x230] ; mSceneCameraInfo*
87ca7c: ldr x8,[x8,#0x8]   ; SceneCameraInfo->mViewArray
87ca80: ldr x8,[x8,#0x8]   ; **viewArray[1]**
87ca84: cbz x8,0x87cd80     ; nullなら早期終了
87ca88: ldrb w8,[x8,#0x4]  ; CameraViewInfo.isValid
87ca8c: cbz w8,0x87cd80     ; **invalidなら早期終了**
...
87ca90: ldr x21,[x19,#0x10]  ; render/capture作業へ
~~~

`SubCameraRenderer.h`に`mSceneCameraInfo`、`mNumCameraSub`があり、それぞれ`+0x230/+0x238`と一致。[B/D] `0x87CA84`はnullチェックを含むため、以前の`GraphicsSystemInfo::preDrawGraphics`のview参照**null非検査経路とは別**。ただし`viewArray[1]`の配列境界はここで検査されないので、`SceneCameraInfo.maxViewNum>=2`という生成契約は必要。[B/I]

## 2. SubCameraRenderer::drawは任意cameraを受け取る関数ではない [D/B]

[SubCameraRenderer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Draw/SubCameraRenderer.h)の宣言:

~~~cpp
void draw(agl::DrawContext*,
          const agl::TextureData*, const agl::TextureData*,
          const agl::TextureData*, const agl::TextureData*,
          const agl::RenderTargetDepth*, bool);
void tryCapture();
~~~

`SubCameraRenderer::draw` VA`0x87C784`、size`0x2AC`はdraw contextと複数テクスチャを受け、`0x87C7F0`で`0x87B6AC`へ描画コンポーネント初期化/合成用データを渡す。**API引数には独立した`Camera*`/`Projection*`がない**。[B/D] このAPI単体を「自由カメラ行列を直接受ける純正レンダラ」とは評価できない。

`SubCameraRenderer`が内部で何をcaptureし、どのtextureを処理するかの全副作用は未監査。**純正captureを追加すれば必ずTASがずれる**という証拠でもない。

## 3. 設計上の意味 [I]

- `view1.isValid=true`を強制して`SubCameraRenderer::tryCapture`を成立させる方式は、[カリング監査](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)で確定した`ClippingJudge`の全valid view和集合に観賞用視錐台を混入させる。アクターmovement executorが変わり得るので**P0不採用**。
- `view1.isValid=false`なら本関数は`0x87CA8C`でreturnする。**invalid viewのまま純正SubCameraRendererに観賞用captureを任せることは、そのままでは実現しない**。
- `SubCameraRenderer::draw`はテクスチャを受ける合成用の入口であり、独立カメラ姿勢を引数で受ける[ViewRenderer::drawView](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md)とは役割が異なる。
- 既存フック・純正view・texture ownershipを変えない専用観賞用render passを考える際、`SubCameraRenderer`の一部処理を参照できるかは別問題。既存APIをそのまま使うだけでgameplay/viewを完全に隔離できるとは判断しない。

## 4. 再現と未解決

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)に従ってNSOのhashを照合し、.textから読む:

~~~bash
llvm-objdump -d --start-address=0x87ca30 --stop-address=0x87caa0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x87c784 --stop-address=0x87c804 /tmp/observer-nso-audit/text.o
~~~

オフライン一致:

~~~python
from pathlib import Path
from struct import unpack_from
from hashlib import sha256
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
for a,w in {0x87CA54:0xB9423A68,0x87CA5C:0x5400192B,
            0x87CA78:0xF9411A68,0x87CA7C:0xF9400508,
            0x87CA80:0xF9400508,0x87CA84:0xB40017E8,
            0x87CA88:0x39401108,0x87CA8C:0x340017A8}.items():
    assert unpack_from('<I',t,a)[0]==w,hex(a)
print('PASS SubCameraRenderer capture valid-view1 gate')
~~~

**残りP0**: Render-only専用camera matrixとGPU resourceの独立保持、view0/SceneCameraInfo/ClippingJudgeの不変性、frame-sync、モデルdraw-bufferの三重化共有を解決する。[ModelCtrl実mutation監査](TAS_OBSERVER_CAMERA_MODELCTRL_DRAWBUFFER_MUTATION_AUDIT.md)と[calcView副作用監査](TAS_OBSERVER_CAMERA_MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT.md)を参照。実行比較は未実施。
