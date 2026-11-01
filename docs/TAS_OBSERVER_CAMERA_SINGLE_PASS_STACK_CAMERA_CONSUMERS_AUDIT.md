# TAS観賞用カメラ — StageScene単一描画のスタックCamera/Projection共有利用者

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100` / LunaKit `feature/tas-observer-camera`。**NSO実命令の静的解析のみ。C++の変更・ゲーム/Yuzu/実機実行なし。**

[StageScene実描画callsite監査](TAS_OBSERVER_CAMERA_STAGESCENE_DRAWMAIN_CALLSITE_AUDIT.md)で`0x4CCEEC`の`ViewRenderer::drawView(0,...)`を特定した。本資料の追加発見は**同じ関数が後続の`ChromakeyDrawer::drawChromakey`にも同一スタックCamera/Projectionを渡す**こと。単に`drawView`呼出しの`x3/x4`を差し替えると、主3Dと後続特殊描画の**視点の不一致**が起こり得る。

## 1. 同定と分類

- [B] NSO実命令と動的シンボル、[D] OdysseyDecomp固定宣言/ソース、[I] 設計推論。**画面の不一致・TASズレを実行観測したわけではない**。
- NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1` +16ゼロ。展開text VA0 SHA `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。
- 固定[OdysseyDecomp commit `696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)の[ViewRenderer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Draw/ViewRenderer.h)、[StageScene.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/src/Scene/StageScene.cpp)。`StageScene::drawMain`の完全な.cppは未復元なのでNSOを一次資料とする。

## 2. 描画カメラは純正view0から作った**スタック上の値** [B]

`StageScene::drawMain() const` VA`0x4CCAF8` size`0xA7C` の最初:

~~~asm
4ccb88: mov w1,wzr
4ccb8c: bl 0x83bb00          ; al::getLookAtCamera(scene, 0)
4ccb94: sub x23,x29,#0xe0    ; **描画用のsead::LookAtCamera stack object**
4ccb98: add x0,x23,#0x8
4ccb9c: add x1,x25,#0x8
4ccba0: mov w2,#0x30
4ccba4: bl 0xbef088          ; state部の0x30-byteコピー
...
4ccbb4: add x0,x23,#0x38
4ccbb8: add x1,x25,#0x38
4ccbbc: mov w2,#0x24
4ccbc4: bl 0xbef088          ; 残りの0x24-byteコピー
4ccbcc: mov w1,wzr
4ccbd0: bl 0x83bb9c          ; al::getProjection(scene, 0)
4ccbd8: add x0,sp,#0x40
4ccbdc: bl 0x9c0060         ; 描画用Projection stack copy
~~~

コピー前後に`LookAtCamera`のvtableをstack側で指定する`0x4CCBA8–0x4CCBC0`の命令もある。**元の`SceneCameraInfo`を直接上書きするのではなく、通常描画の一時的なカメラ/投影を構成する処理**。[B] ただし全virtual関数・行列キャッシュを含む`sead::Camera`型契約を確認せず、生メモリのpos/atだけを変更する設計は不可。[I]

## 3. 同じstackカメラには少なくとも2つの主要consumerがある [B]

### Consumer A：主3DのViewRenderer

~~~asm
4ccec8: add x3,sp,#0x40      ; Projection copy
4ccecc: sub x4,x29,#0xe0     ; Camera copy
4cced8: mov w1,wzr          ; viewIndex=0
4ccee0: strb w23,[sp,#0x8]  ; extra draw flag
4ccee8: strb w8,[sp]        ; extra draw flag
4cceec: bl 0x87e504        ; ViewRenderer::drawView(view=0, ...)
~~~

`0x87E504` overloadはstack上に`ViewInfo`を作り、`0x87E5B4`で重い本体`0x87E5D8`を呼ぶ。そこでは`0x87E788`から`GraphicsSystemInfo::updateViewGpu`が動く。[B]

### Consumer B：後続のChromakey描画

`0x4CCEF8`はflagにより`0x4CD020`へ飛ぶ条件分岐を持つので、**Chromakeyは常時実行ではない**。その分岐が有効な場合:

~~~asm
4ccff8: add x2,sp,#0x40      ; **同じProjection copy**
4ccffc: sub x3,x29,#0xe0     ; **同じCamera copy**
4cd000: sub x5,x29,#0x80     ; Viewport copy
4cd008: mov x4,x21           ; framebuffer
4cd018: bl 0x982bd8        ; ChromakeyDrawer::drawChromakey(...)
~~~

動的シンボルで`al::ChromakeyDrawer::drawChromakey(agl::DrawContext*, al::Projection const&, sead::Camera const&, agl::RenderBuffer const*, sead::Viewport const&, char const*, char const*, char const*) const`を確認。[B] したがって主描画にだけ観賞用の別引数を渡すと、`ChromakeyDrawer`側は**元のTASカメラに由来するstackデータ**を引き続き受ける。[B/I]

逆に、`StageScene::drawMain`の**コピー済みCamera/Projectionを両consumerより前に適切に更新**できるなら、少なくともこの2callsiteには同じ描画姿勢が渡る。ただしこの方法でも`GraphicsSystemInfo`側の共有GPU状態の書き込み、他の描画関数によるSceneCameraInfo直接参照、モデルのview0 LOD/clip制約は未解決。[I]

## 4. 注意：描画中のGraphicsSystemInfoはCamera*を保持する [B]

`ViewRenderer::drawHdr(0x8806EC)`は`0x8808F4 BL 0x87962C`で`GraphicsSystemInfo::setDrawEnv`を呼ぶ:

~~~asm
8808e0: ldr x0,[x19]        ; GraphicsSystemInfo*
8808e4: ldr x2,[x22,#0xc8] ; GBuffer*
8808e8: mov w1,w20          ; view index
8808ec: ldr x3,[x22,#0xbd0] ; Camera*
8808f0: ldr x4,[x22,#0xbd8] ; Projection*
8808f4: bl 0x87962c        ; setDrawEnv(view,GBuffer,Camera,Projection)

87962c: str w1,[x0,#0x2f0]
879630: str x2,[x0,#0x2d8]
879634: str x3,[x0,#0x2e0]
879638: str x4,[x0,#0x2e8]
~~~

これらは**値コピーではなくポインタの保持**。[B] `GraphicsSystemInfo::preDrawGraphics(0x879A04)`は`0x879AF0–0x879AFC`で`+0x2D8/+0x2E0/+0x2E8`をnull、indexを-1へ戻す。ただし本命令だけでは`drawHdr`終了直後に必ずnullptrとなるとは言えない。**drawMainの一時Cameraの寿命を超えて参照する他処理がないか**が追加ゲート。[B/I] これは純正描画でもstackコピーが使われる事実と矛盾しないが、外部observerから独立のさらに短命なstack参照を登録する設計では注意を要する。

## 5. 単一pass差替えを採用する前の判断 [I]

| 位置・方式 | 問題 |
| --- | --- |
| `0x4CCEEC`の`x3/x4`だけ別のCamera/Projectionへ差替え | 主drawとChromakeyが**別視点**になる条件がある |
| `0x4CCB8C`の元`SceneCameraInfo.view0`のposeを上書き | **不採用**：カリング、stage switch、LOD等のgameplay参照先 |
| 純正view0をコピーした後の**描画用stackの値だけを変更** | 有望な研究候補。ただし`sead::LookAtCamera`内部整合、2consumer以外、GPU feedbackを監査する |
| 観賞用`drawView`を2回追加 | **不採用**：共有GPU query・model draw bufferへの二重作用 |
| 既存コピーを保持しつつrenderer側の観賞用専用行列を渡す | Chromakey等の後続consumerに同じ行列を渡す仕組みが別途必要 |

どの方式でも純正`FollowLimit::start/movement`を観賞用に走らせる場合の共有CollisionDirector/固定KCHitInfo scratchの再入問題は独立して残る。**hook/実装はここでは行わない**。

## 6. read-only再現

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)に従い全hash一致を確認した`text.o`で:

~~~bash
llvm-objdump -d --start-address=0x4ccb80 --stop-address=0x4ccbe0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x4ccec0 --stop-address=0x4cd028 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x8808e0 --stop-address=0x8808f8 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x87962c --stop-address=0x879640 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x879ae0 --stop-address=0x879b04 /tmp/observer-nso-audit/text.o
~~~

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
words={
  0x4CCB8C:0x940DBBDD,0x4CCBD0:0x940DBBF3,
  0x4CCEC8:0x910103E3,0x4CCECC:0xD10383A4,0x4CCEEC:0x940EC586,
  0x4CCEF8:0x36000956,0x4CCFF8:0x910103E2,0x4CCFFC:0xD10383A3,
  0x4CD018:0x9412D6F0,0x8808F4:0x97FFE34E,
  0x87962C:0xB902F001,0x879630:0xF9016C02,
  0x879634:0xF9017003,0x879638:0xF9017404,
  0x879AF0:0xF901767F,0x879AF4:0xF901727F,
  0x879AF8:0xF9016E7F,0x879AFC:0xB902F268
}
for va,word in words.items():
 assert unpack_from('<I',t,va)[0]==word,hex(va)
print('PASS: stage consumer stack addresses and borrowed render environment')
~~~

**残るP0**: (1) stack Camera/Projectionを正しく生成するAPIとmatrix cacheの整合、(2) Chromakey以外のconsumer、(3) GPU occlusionのview stateへの変更（[別監査](TAS_OBSERVER_CAMERA_OCCLUSION_GPU_VIEW_RECORD_ALIAS_AUDIT.md)）、(4) GPU/CPUフレーム同期と描画終了時の参照寿命、(5) クリップされた遠方actorの欠落。TAS非干渉と表示一致は未証明。
