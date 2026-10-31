# TAS観賞用カメラ — SceneCameraInfoの固定view容量、null参照、renderer view0特別処理

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。ユーザー提供NSOと固定OdysseyDecompでの**静的解析のみ**。C++の実装変更・実機/Yuzu実行なし。

[render-only描画・共有GPU状態監査](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md)の「view1を有効化せず直接`drawView`できるか」「rendererがSceneCameraInfoを何回読むか」をさらに掘り、**固定容量のview配列、無境界store、null検査なしのpreDrawビュー参照、view0だけの描画特別処理**を確認した。

## 1. 証拠・不確実性

- [B] 本NSOのARM64命令/動的シンボル、[D] OdysseyDecomp固定ソース、[I] 設計上の推論。**ゲームのクラッシュを実機で観測した主張ではない**。
- NSO SHA `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1` + 16ゼロ。
- 展開text SHA `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、rodata `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`、data `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。
- OdysseyDecomp固定`696db2ff5ed558b053c753de420504b8682f24b0`：[SceneCameraInfo.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/SceneCameraInfo.cpp)、[SceneCameraInfo.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/SceneCameraInfo.h)、[LiveActorKit.cpp L84–119](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/LiveActorKit.cpp#L84-L119)、[Scene.cpp L98–128](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp#L98-L128)、[ViewRenderer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Draw/ViewRenderer.h)。

## 2. SceneCameraInfo配列はCtorのmaxViewNumで固定 [B/D]

`al::CameraDirector::CameraDirector(int maxViewNum)`: `0x830EEC`。引数`w1`を`director+0x08`へ保存 (`0x830F04`)、`0x830F38`で`SceneCameraInfo::SceneCameraInfo(0x83FF08)`へそのまま渡す。生成されたSceneCameraInfo*を`director+0x10`に保存 (`0x830F40`)。また同じmaxを用いて`CameraPoseUpdater*`配列・インスタンスを確保する (`0x830F54–0x830FAC`)。

`SceneCameraInfo::SceneCameraInfo`:

~~~asm
83ff2c: str w20,[x19]        ; maxViewNum
83ff38: bl 0x72cc38        ; heap allocation: maxViewNum*8 bytes
83ff3c: str x0,[x19,#0x08]  ; CameraViewInfo** viewArray
83ff48: str xzr,[x0]        ; view[0]=null if max>=1
...
83ff60: str xzr,[x9,x8,lsl #3] ; view[1..max-1]=null
~~~

同じ[SceneCameraInfo.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/SceneCameraInfo.cpp)に一致。

`SceneCameraInfo::initViewInfo(CameraViewInfo*)`: `0x83FF80`、size`0x10`:

~~~asm
83ff80: ldrsw x8,[x1]         ; ViewInfo.index
83ff84: ldr   x9,[x0,#0x8]   ; viewArray
83ff88: str   x1,[x9,x8,lsl #3] ; **境界チェックなし**
83ff8c: ret
~~~

**絶対に行ってはいけない仮定**: 「view2が未使用に見えるので`index=2`を登録すればよい」。`maxViewNum<=2`であれば`viewArray[2]`は範囲外への書き込みとなる。`initViewInfo`は範囲チェックしないため、**登録前に容量とインデックスの正確な一致が必要**。[B/I]

[LiveActorKit.cpp L84–119](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/LiveActorKit.cpp#L84-L119)では`maxCameras`を`new CameraDirector(maxCameras)`へ渡し、graphicsにも`CameraDirector::getSceneCameraInfo()`を渡す。[Scene.cpp L98–128](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp#L98-L128)ではgraphicsのGraphicsInitArgにも`maxCameras`を使用。**カメラ上限と描画用資源配列はstage初期化時に結びつけられている**。[D] ただし各GPU subsystemの内部配列容量が完全同一であることまでは未証明。

## 3. GraphicsSystemInfo::preDrawGraphicsはnull viewを無条件で参照し得る [B]

`GraphicsSystemInfo::preDrawGraphics(SceneCameraInfo const*)`: `0x879A04`。`graphics+0x2A8`の描画用`ViewInfo*`配列のcountをループし、`0x879A68`で各ViewInfoへ`setFromSceneCameraInfo(i,sceneCameraInfo)`を呼ぶ:

~~~asm
879a1c: ldr x8,[graphics,#0x2a8]
879a20: ldr w9,[x8]         ; **graphics側に登録されたview count**
...
879a50: ldr x8,[x8,#0x8]    ; ViewInfo* array
879a54: ldr x0,[x8,x21,lsl #3] ; drawing-side ViewInfo*
879a60: mov w1,w21         ; index=i
879a64: mov x2,x20         ; SceneCameraInfo*
879a68: bl  0x9837e8       ; setFromSceneCameraInfo
~~~

`ViewInfo::setFromSceneCameraInfo` (`0x9837E8`、size`0x68`):

~~~asm
983804: ldr x8,[x19,#0x8]     ; SceneCameraInfo.viewArray
983808: sbfiz x21,x1,#3,#32   ; index*8
983810: ldr x8,[x8,x21]      ; CameraViewInfo* view[index]
983814: ldr x8,[x8,#0x8]     ; **unconditional dereference of view->lookAtCam**
...
983828: ldr x0,[x8,x21]      ; 同じview[index]からprojection側も取得
~~~

**このcall path上では`CameraViewInfo.isValid`を見てskipしない。** 未初期化`viewArray[i]==nullptr`をこのコードで参照すればnull derefになる。[B/I] ただし、純正ステージではdraw側view数と`SceneCameraInfo`の登録個数を揃える初期化契約がある可能性が高い。**通常起動時にバグが存在するとの主張ではない**。

`graphics+0x2A8`側のcountと`SceneCameraInfo::mViewNumMax`は別オブジェクトの値。**描画view indexとカメラ登録view indexの整合性**を実装側が保証しなければならない。

## 4. 明示drawViewはview0を特別扱いする [B/D]

[ViewRenderer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Draw/ViewRenderer.h)では2つの`drawView` overloadがあり、`ViewRenderer::drawView(index,...,Camera,Projection)` `0x87E504`は、一時`ViewInfo`相当をstackで構築して`0x87E5B4 BL 0x87E5D8`へ渡す。**この1つのwrapper自体にSceneCameraInfo.viewArrayへ新規登録するstoreは見つからない。**[B]

しかし、重い`ViewRenderer::drawView(ViewInfo const&,...)` `0x87E5D8`は、`0x87E788`で**共有`GraphicsSystemInfo::updateViewGpu`**を実行した後:

~~~asm
87e78c: cbnz w21,0x87e79c    ; viewIndex!=0 ならskip
87e790: sub  x1,x29,#0xa8    ; GraphicsRenderInfoなど
87e794: mov  x0,x22          ; ViewRenderer*
87e798: bl   0x8801ac       ; ViewRenderer::drawSystem（view0専用）
~~~

したがって、**view0のdrawパスとview1以上のdrawパスは同一ではない**。view1ならこの`drawSystem`段階が省略される。一方、view1でも`updateViewGpu`を実行し得る。view0を観賞用に再利用すると、[view0 stage switch/LOD監査](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md)の共有参照と混ざる。[B/I]

**重要な留保**: `drawSystem`の全内容と各view indexでの描画結果は未監査であり、「view1には特定のエフェクトが必ず欠ける」と断定しない。

## 5. 実装前に満たすべき3つの独立条件 [I]

1. **容量**: `SceneCameraInfo.maxViewNum`と、Graphicsの`ViewInfo`/GBuffer/Shadow/Occlusion/Effect各配列が同じview indexを受け付ける証拠。**index未使用＝容量あり**ではない。
2. **初期化・所有**: `SceneCameraInfo.viewArray[index]`に実物`CameraViewInfo*`が必要となる場所と、`isValid`フラグで純正カリングへ参加させない設計を区別。`isValid=false`でも`preDrawGraphics`から参照され得るので`nullptr`で放置しない。
3. **gameplay分離**: `SceneCameraInfo`へobserverを`isValid=true`で登録しないこと、view0のcameraPos/at/FOVを置換しないこと。前者はgameplay actor clippingのunion変更、後者はstage switch/LOD等に影響する。[async clipping監査](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)参照。

この調査だけでは`view1 + isValid=false`の描画方式を実装可能・安全とは判定しない。`SceneCameraInfo`に登録せず描画wrapperの一時`ViewInfo`だけ利用する道も、共有GPUサブシステムと`preDrawGraphics`の使用順を解決する必要がある。

## 6. 再検証 [B]

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)で提供NSOのSHA・展開3セグメントのSHAを照合した`text.o`を使用:

~~~bash
llvm-objdump -d --start-address=0x830eec --stop-address=0x830fc0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x83ff08 --stop-address=0x83ff90 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x879a04 --stop-address=0x879a78 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x9837e8 --stop-address=0x983850 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x87e504 --stop-address=0x87e5d8 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x87e75c --stop-address=0x87e7a0 /tmp/observer-nso-audit/text.o
~~~

ローカル読取り専用`/tmp/observer-nso-audit/check_render_slots.py`で**text SHA、16命令ワード、4 BLターゲットPASS**。簡易検証:

~~~python
from pathlib import Path
from struct import unpack_from
from hashlib import sha256
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
for a,word in {
  0x83ff80:0xb9800028,0x83ff88:0xf8287921, # unbounded registration
  0x879a54:0xf8757900,0x879a68:0x94042760, # indexed predraw
  0x983810:0xf8756908,0x983814:0xf9400508, # unguarded deref
  0x87e78c:0x35000095,0x87e798:0x94000685, # view0-only drawSystem
}.items(): assert unpack_from('<I',t,a)[0]==word,hex(a)
print('PASS: view capacity, preDraw deref, view0-only special draw')
~~~

## 7. P0の残り

- 各stageの`maxCameras`がどこで渡され、view1が実際にどのcamera特殊機能（分割/ポーズ）に使用されるか。**すべてのstageでview1を自由使用できるとの証明なし**。
- `graphics+0x2A8`に登録される`ViewInfo*`の数・生成元、`GBuffer/Shadow/Occlusion`のindex別容量、メモリの範囲と生存期間。
- `ViewRenderer::drawSystem(view0)`のsubsystem effectと、index1の描画で必要な純正要素・差分。
- `GPU query`は[三重slotとdefault全view mask](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md)が存在。index1を使うだけではGPU結果も自動分離されない。
- TAS非干渉の完成証明にはユーザー明示の後続検証が必要。今回はC++を編集しない。

**限定結論**: **固定容量、null検査なしの描画前view参照、view0専用draw段階**を実命令で確認。新規view番号の無条件登録や、view1を「未使用の自由なrender slot」として扱うのは不適切。
