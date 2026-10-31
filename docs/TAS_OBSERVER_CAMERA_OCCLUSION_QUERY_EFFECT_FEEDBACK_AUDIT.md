# TAS観賞用カメラ — GPUオクルージョン結果のCPU/effectへのフィードバック

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100` / LunaKit `feature/tas-observer-camera`。**静的NSO解析のみ**。C++変更・Yuzu・実機・ゲーム実行なし。

[render-only描画境界監査](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md)で残った「ModelOcclusionCullingDirectorはdraw時のGPU状態だけか、CPU側へ結果を戻すか」を追跡した。**GPUのZ-passカウントをゲーム内のeffectのON/OFF判断へ使う具体的な実呼出し元を1件特定**した。ただし**この現象がTAS physicsを変えるか、observer追加で実際に結果が変わるかは未検証**。

## 1. 証拠固定

- [B] 提供NSOの実命令/動的シンボル、[D] OdysseyDecomp固定宣言、[I] 設計リスク。未実行の危険を実際の故障と混同しない。
- NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1` +16ゼロ。
- text VA=0 SHA `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。
- [OdysseyDecomp固定コミット`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。
- [ModelOcclusionCullingDirector.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Model/ModelOcclusionCullingDirector.h)と[ModelOcclusionQuery.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Model/ModelOcclusionQuery.h)には`update`、`calc`、`updateViewGpu`、`getZPassCount`等の宣言がある。下流の実コードは固定decompで未復元のため、ここではNSO命令が根拠。

## 2. 共有ModelOcclusionCullingDirectorのCPU更新 [B]

`GraphicsSystemInfo::updateGraphics(0x8797BC)`の`0x879970`は`ModelOcclusionCullingDirector::update(0x94CE3C)`を呼ぶ。後者の実命令:

~~~asm
94ce3c: ldr x8,[x0,#0x8]        ; underlying occlusion manager*
94ce58: str w9,[x8,#0x8]       ; enable bit0を書換
...
94ceb0: ldr x10,[x0,#0x8]      ; manager*
94ceb4: ldr x11,[x11,#0x8]     ; query record's internal pointer
94cebc: ldxr w13,[x10,#0x10]   ; atomic fetch/increment相当
94cec4: stxr w15,w14,[x12]
94cec8: cbnz w15,0x94cebc     ; exclusive storeに失敗ならretry
94cecc: ldr x10,[x10,#0x18]   ; queue array*
94ced4: str x11,[x10,x12]     ; current queryをqueueへ保存
~~~

※上記は関連命令の抜粋で、間に分岐/カウンタ処理を含む。`+0x10`はmanagerの実登録カウント、`+0x18`はqueue pointer配列に対応。[B]

**正確な意味**: 追加drawだけが直接`ModelOcclusionCullingDirector::update`を呼ぶと確認したわけではない。この`update`は**ゲーム側の`GraphicsSystemInfo::updateGraphics`経由**。しかし`drawView`は`updateViewGpu`へ進む（次節）。同じグラフィクスサブシステムのgameplay/update phaseとrender phaseが共有オブジェクトに作用することを区別して監査する必要がある。[B/I]

`ModelOcclusionQuery::update` VA`0x94D010`は、queryの頂点/境界を計算し、`0x94D200–0x94D20C`でqueryが保持する対象オブジェクト`[query+0x08]`の`+0x78/+0x80/+0x88`へ6つの32-bit値を書き込む（頂点境界AABBに相当する値と解釈できるが、正式フィールド名は不明）。**単なる描画中の読み取りではない**。[B]

## 3. drawViewからの同じocclusion managerのGPU更新 [B]

[描画監査](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md)の通り:

~~~text
ViewRenderer::drawView(ViewInfo const&,...) 0x87E5D8
  +0x1B0: BL GraphicsSystemInfo::updateViewGpu  0x879C98
    +0x114: BL ModelOcclusionCullingDirector::updateViewGpu 0x94CF08
      └─ enable条件を満たせば tail B 0xBCA550（下流aglのGPU環境）
~~~

さらに`ViewRenderer::drawHdr`の`0x880B94`は`ModelOcclusionCullingDirector::draw(0x94CF28)`に直接BL。[B] このため**表示用draw passは、既存のocclusion managerのGPU側状態に接続される**。

`ModelOcclusionCullingDirector::calc(0x94CEE8)`は、managerとflagを確認した場合`0xBCA420`へtail B。`Scene::movement`に相当する固定decompの[Scene.cpp L70–74](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp#L70-L74)は描画バッファ更新後に`modelOcclusionCullingDirector->calc()`を呼ぶ。[D]

**これは1つの共有サブシステムのCPU→GPU→照会の経路**を示す。[B/D] ただし追加drawPassと既存calcの重なり・順序や、この一連の呼出しが同じフレームでどのGPU結果を読むかは、フレームトレース未実施のため未確定。

## 4. GPUのZ-pass countをCPU側で読む関数を特定 [B]

`ModelOcclusionQuery::getZPassCount() const` VA`0x94D214`、size`0x2C`。実体:

~~~asm
94d220: str xzr,[sp,#0x8]   ; u64 count = 0
94d224: ldr x0,[x0,#0x8]   ; agl::cull::OcclusionQuery*
94d228: add x1,sp,#0x8
94d22c: bl 0xBC8E84      ; agl::cull::OcclusionQuery::getZPassCount(u64*)
94d230: ldr x0,[sp,#0x8] ; countをCPUへ返す
~~~

本text内の直接BL呼出し元は**2件**:

| caller VA | 関数・用途 |
| --- | --- |
| `0x941700` | `al::ModelCtrl::calcView`、モデルのオクルージョン表示判断 |
| `0x2BFA88` | `MoonBasementFallObjFunction::updateOnOffCalcEffect`、下記の**effect ON/OFF判断** |

`getZPassCount`の間接呼び出しや他NSOからの呼び出しはこの2件に含まない。メソッド名だけでなく`0xBC8E84`の実動的シンボルで`agl::cull::OcclusionQuery::getZPassCount`を確認。[B]

## 4.1 下流getZPassCountは「前スロット」をCPUキャッシュ無効化後に読む [B]

`agl::cull::OcclusionQuery::getZPassCount(u64*)` VA`0xBC8E84`、size`0xBC`の実命令をさらに追跡:

~~~asm
bc8ea0: ldrb w8,[x20,#0x8]   ; current query slot index
bc8ea8: cmp w8,#0
bc8eac: sub x9,x8,#0x1
bc8eb0: mov w8,#0x2
bc8eb4: csel x8,x8,x9,eq     ; slot = current==0 ? 2 : current-1
bc8eb8: lsl x21,x8,#5       ; slot * 0x20
bc8ebc: add x22,x20,#0x40  ; GPUMemBlockBase
...
bc8ec8: bl 0x773464       ; agl::GPUMemAddrBase ctor (block,slotOffset)
bc8ed4: bl 0x773630       ; agl::GPUMemAddrBase::invalidateCPUCache(0x10)
...
bc8ee8: blr x8             ; indirect function: pointer/address resolution（詳細未同定）
bc8ef4: bl 0x773b88       ; GPUMemBlockBase::getByteOffset()
bc8f04: ldr x8,[x8,x21]   ; computed slotのu64
bc8f0c: str x8,[x19]      ; caller-supplied u64*へ返す
bc8f1c: bl 0x773630       ; invalidateCPUCache(0x10) 再呼出し
bc8f2c: cmp x8,#0        ; nonzeroならbool=true
~~~

`0xBC8E84`は**現queryスロット番号と別の「1つ前」のスロットを選ぶ**。これはバッファ三重化に整合する実証であり、`currentIndex`が0..2の範囲で回るという外部契約はなお未確認。[B/I]

**GPU待機についての区別**: この関数の直接BLからは`GPUMemAddrBase::invalidateCPUCache`を確認できるが、**GPUのfence/waitを直接呼ぶ命令は確認されない**。しかし`0xBC8EE8`に間接呼び出しがあり、さらに上位のレンダリング同期契約が未監査であるため、**「絶対に待たない」「前フレームの確定結果を必ず返す」までは言えない**。キャッシュ無効化はそれ自体GPU完了の保証と同義ではない。[B/I]

引数にslotを明示する別overload `getZPassCount(u64*,int)` VA`0xBC8F40`は`0xBC8F58`で渡されたindexをそのまま`index*0x20`に変換し、同様に`invalidateCPUCache`→u64 readを実施。[B]

再検証:

~~~bash
llvm-objdump -d --start-address=0xbc8e84 --stop-address=0xbc8f40 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xbc8f40 --stop-address=0xbc8fe8 /tmp/observer-nso-audit/text.o
~~~

## 5. 実際の「GPU結果→アクターのeffect状態変更」 [B]

`MoonBasementFallObjFunction::updateOnOffCalcEffect(bool*, al::LiveActor*)`: VA`0x2BFA58`、size`0x178`。

- `0x2BFA6C–0x2BFA84`: actorの`ModelCtrl`内から`ModelOcclusionQuery*`を辿り、存在するなら`0x2BFA88`で`getZPassCount`を呼ぶ。
- `0x2BFA8C–0x2BFA94`: `count==0`を比較してbool`w8`を構成する。
- それ以外にも**view0のcameraPos** (`0x2BFAB8`、`0x2BFB44`: `al::getCameraPos(actor,0)`)、actor位置との距離条件が存在。**Z-passだけでeffectが決まるわけではない**。
- `0x2BFB10`は呼出側`bool*`を0へ、`0x2BFBB4`は1へ更新する。それぞれ以下へ遷移:

~~~asm
2bfb2c: b 0x887cdc ; al::onCalcAndDrawEffect(IUseEffectKeeper*)
2bfbcc: b 0x887cf8 ; al::offCalcAndDrawEffect(IUseEffectKeeper*)
~~~

**これにより**、モデル描画のGPUオクルージョン結果が、少なくともこのMoonBasement系アクターで**CPU側のeffect計算・描画有効状態**へ反映される直接経路は確定。[B] これは見た目だけのGPU内完結ではない。一方、本関数の命令から**プレイヤーの位置、物理、RNG、TAS入力が変更される事実は得られていない**。「同じ描画なのだからゲーム状態への影響ゼロ」も「必ずTASがズレる」も断言できない。[I]

## 6. 観賞用の実装境界 [I]

- **view0/ゲームのSceneCameraInfoは絶対に触らない**。LOD・stage switch・actor clippingへの既知の影響を防ぐ。[render監査](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md)参照。
- `ViewRenderer::drawView`を使う場合、**既存のModelOcclusionCullingDirector::updateViewGpu/draw`にも到達し得る**。任意の描画フックから連続呼び出ししても既存結果が不変だという保証はない。
- `ModelOcclusionQuery::getZPassCount`がCPUのeffect状態へ戻る経路があるため、描画onlyでも**CPU側へのフィードバック境界**を明示する。効果計算のON/OFFの変化と、TASの決定論性・入力/物理不変は異なる検証項目。
- GPUの描画負荷・texture/culling queue・scheduler・actor CPU effect状態について、主カメラ-onlyの同一TASと比較するには実行ゲートが必要。**今回の静的解析だけでは非同期ズレを証明しない**。

## 7. 再現手順・命令照合

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)によりbinary SHAと3セグメントを照合して、`text.o`を生成:

~~~bash
llvm-objdump -d --start-address=0x94ce3c --stop-address=0x94cf48 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x94d010 --stop-address=0x94d240 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x941690 --stop-address=0x941738 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x2bfa58 --stop-address=0x2bfbd0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x879c98 --stop-address=0x879e14 /tmp/observer-nso-audit/text.o
~~~

ローカル読取り専用検証`/tmp/observer-nso-audit/check_render_occlusion.py`を実行済み：**text SHA＋18件の命令ワードと6件の直接B/BL分岐先がPASS**。簡易独立再現例:

~~~python
from pathlib import Path
from struct import unpack_from
from hashlib import sha256
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
for va,word in {
  0x94CE58:0xB9000909, 0x94CEBC:0x885F7D8D, 0x94CEC4:0x880F7D8E,
  0x94CED4:0xF82C694B, 0x94D22C:0x9409EF16,
  0x2BFA88:0x941A35E3, 0x2BFB10:0x3900029F,
  0x2BFBB4:0x39000288, 0x2BFB2C:0x1417206C,
  0x2BFBCC:0x1417204B
}.items():assert unpack_from('<I',t,va)[0]==word,hex(va)
print('PASS: occlusion query and effect feedback instructions')
~~~

## 8. 未解決P0

1. `agl::cull::OcclusionQuery::getZPassCount(0xBC8E84)`が**current==0ならslot2、そうでなければcurrent-1**の32-byte間隔のslotを読み、`invalidateCPUCache(0x10)`を行うことは確認済み。ただし間接call・上流fenceによるGPU待機や何フレーム前の結果か、結果鮮度の保証は未解決。
2. `MoonBasementFallObjFunction`等の`on/offCalcAndDrawEffect`以外の直接/間接callerと、effect状態変更がgameplayやTAS結果へ波及するか。
3. observer描画におけるGPU queryの再利用・view index資源制約・結果の独立化可能性。
4. 既存のasync clipping更新と衝突fixed scratchの非干渉は別P0。GPUの安全化だけで全体の非干渉は成立しない。

**限定結論**: **描画結果がCPUのeffect状態を変える具体的な純正実装は存在する**。render-only view分離は有力な設計候補だが、GPU occlusionの持ち越し・同期契約を別途解かない限り、TAS結果不変は未証明。
