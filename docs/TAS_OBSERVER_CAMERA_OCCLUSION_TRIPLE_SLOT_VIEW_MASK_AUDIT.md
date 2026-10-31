# TAS観賞用カメラ — occlusion三重スロット・全viewマスク・追加passの同一結果領域

調査日: 2026-11-01。対象: **SMO 1.0.0 `main-100`** / LunaKit `feature/tas-observer-camera`。**NSO静的解析のみ、C++実装変更・Yuzu/実機実行なし。**

[GPU occlusion→CPU効果フィードバック監査](TAS_OBSERVER_CAMERA_OCCLUSION_QUERY_EFFECT_FEEDBACK_AUDIT.md)の`getZPassCount`は「currentの1つ前のslotを読む」と確定していた。本資料ではその**current slotを実際に進める関数**、**追加viewを受け入れるmask**、**同じGPU結果領域を複数viewが利用し得る条件**を連続して復元する。未監査だったGPU commandの具体的な上書き/加算方式は断定しない。

## 1. 証拠

- [B] ユーザー提供NSOのARM64命令・動的シンボル、[D] OdysseyDecomp固定宣言、[I] 推論。**追加passの実行やTASの結果変化を観測したわけではない**。
- main-100 SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1` + 16ゼロ。
- text VA=0 SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、rodata `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`、data `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。
- OdysseyDecomp固定`696db2ff5ed558b053c753de420504b8682f24b0`：[ModelOcclusionQuery.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Model/ModelOcclusionQuery.h)、[ModelOcclusionCullingDirector.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Model/ModelOcclusionCullingDirector.h)、[Scene.cpp L65–74](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp#L65-L74)。`agl::cull::OcclusionQueryDrawer`実装はNSOの動的シンボルと逆アセンブルが根拠。

## 2. ModelOcclusionQueryはデフォルトで全8 viewを許容 [B]

`al::ModelOcclusionQuery::ModelOcclusionQuery` VA`0x94CF48`、size`0x94`。`0x94CFC0–0x94CFCC`は作成した`agl::cull::OcclusionQuery`へ:

~~~asm
94cfc0: ldr  x8,[x19,#0x8]   ; modelQuery->aglQuery
94cfc4: mov  w9,#0xff
94cfc8: strh w9,[x8,#0xa]    ; aglQuery->viewMask = 0x00ff
~~~

**全viewを必ず描画するという意味ではない**。Queryの`viewMask`が設定上はbit0..7を許容する、という限定的な事実。

一方、`agl::cull::OcclusionQueryDrawer::draw_` VA`0xBCA744`の1件ごとのループ:

~~~asm
bca7e8: mov  x22,xzr           ; query index=0
bca7ec: lsl  w25,w25,w23      ; w23=viewIndex; mask=(1 << viewIndex)
bca808: ldr  x0,[x24,x22,lsl #3] ; aglQuery*
bca80c: ldrh w8,[x0,#0xa]    ; view mask
bca810: and  w8,w8,w25
bca818: cbz  w8,0xbca9a4     ; nonparticipating viewはskip
...
bca984: ldrb w8,[x26,#0x8]    ; participating query's current slot
bca988: add  x2,x0,x8,lsl #5 ; slot*0x20（slot 32 bytes）
...
bca9a0: blr  x8               ; GPU側の間接query操作
~~~

**view1も通常のマスクで対象になる**。[B] 単に`SceneCameraInfo`へview1を登録しないだけでは、**描画を明示的にviewIndex=1で実行した場合のocclusion参加を排除できない**。[I] `draw_`のその先のGPUコマンドがどう処理されるかは未復元。

## 3. 三重スロットは`calc`で各queryごとに進む [B]

`agl::cull::OcclusionQueryDrawer::calc` VA`0xBCA420` size`0x130`。管理者有効フラグ`[drawer+0x8]&1`がtrueの場合:

~~~asm
bca448: ldrb w8,[drawer,#0xb0]
bca450: sub  w8,w9,w8        ; drawer double-buffer select toggles 0/1
bca454: strb w8,[drawer,#0xb0]
bca45c: strb w8,[drawer,#0x61]
...
bca4b8: ldr  x0,[queryArray,index]
bca4c0: ldr  x8,[queryVptr,#0x28]
bca4cc: blr  x8               ; query->calcGPU(...) 相当
bca4d0: ldr  x8,[queryArray,index]
bca4d4: ldrb w9,[x8,#0x8]   ; current query slot
bca4d8: add  w9,w9,#0x1
bca4dc: umull x10,w9,w24     ; compilerの3除算magic
bca4e0: lsr  x10,x10,#33
bca4e4: add  w10,w10,w10,lsl #1
bca4e8: sub  w9,w9,w10       ; **(slot+1)%3**
bca4ec: strb w9,[x8,#0x8]   ; **同じquery objectのslotを更新**
...
bca524: bl 0x7735d0         ; **agl::GPUMemAddrBase::flushCPUCache**
~~~

上記`(slot+1)%3`は通常の非負`u8` slot（0,1,2）に対する式。現current値が範囲外の場合にすべて正しく動くことまでは保証しない。`calc`はquery別のslotを進めるほか、drawerの`+0xB0/+0x61`を切替え、GPU upload用のバッファにデータを書いてcache flushする。[B]

`al::ModelOcclusionCullingDirector::calc(0x94CEE8)`は有効フラグを確認した場合、`0x94CF00`から`OcclusionQueryDrawer::calc(0xBCA420)`へtail branch。純正 [Scene.cpp L70–74](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp#L70-L74)の`ModelOcclusionCullingDirector::calc`呼出しに対応する。

**重要**: 追加の`drawView`だけでこの`calc`がもう1回起動されるとは確認していない。描画を重ねることと、3-slot indexを進める`calc`の二重実行を混同しない。

## 4. GPU描画側はcurrent slotを使い、CPU読取りはprevious slot [B]

GPU側`draw_`は`0xBCA984`で各query`+0x8`を読み、`0xBCA988`で`bufferBase + slot*0x20`を作り、`0xBCA9A0`の間接関数に渡す。**viewIndexに応じた別のslotを算出する処理はここにはない**（viewIndexは`1<<viewIndex`の参加判定で使用）。[B]

一方、`agl::cull::OcclusionQuery::getZPassCount(u64*)` `0xBC8E84`は:

~~~asm
bc8ea0: ldrb w8,[x20,#0x8]
bc8ea8: cmp  w8,#0
bc8eac: sub  x9,x8,#1
bc8eb0: mov  w8,#2
bc8eb4: csel x8,x8,x9,eq    ; previous = slot==0 ? 2 : slot-1
bc8eb8: lsl  x21,x8,#5      ; previous*0x20
bc8ed4: bl 0x773630        ; invalidateCPUCache(0x10)
...
bc8f04: ldr  x8,[x8,x21]   ; read u64 from previous slot
bc8f0c: str  x8,[x19]      ; out u64*
bc8f1c: bl 0x773630        ; another invalidateCPUCache(0x10)
~~~

これで**calcによるmod3更新→GPU current slotをdraw→CPU previous slotをread**という関係を実命令で接続できた。

### 観賞用passが同じslotを利用する問題

同一queryがview0とview1の両方でdrawされると仮定すると、`query+0x8`のindexがその間進まない限り**2つのpassは同じGPU slot addressへ照会操作を行う**。[B/I] ただしGPU側の`begin/end query`やresult resolveが2回呼ばれる場合、**同じ64-bit値へ「加算」「上書き」「最後の描画のみ」「不正な再利用」のどれになるかは、この命令だけでは断定不可**。

これをTAS非干渉の優先監査に追加する。少なくとも「view0から分離したview1ならGPU query結果も自動で分離される」との判断は誤り。

## 5. CPUへのフィードバックとの接続 [B/I]

[先行監査](TAS_OBSERVER_CAMERA_OCCLUSION_QUERY_EFFECT_FEEDBACK_AUDIT.md)では、`ModelOcclusionQuery::getZPassCount(0x94D214)`を`ModelCtrl::calcView(0x94152C)`と`MoonBasementFallObjFunction::updateOnOffCalcEffect(0x2BFA58)`が直接呼ぶことを確認した。後者は`onCalcAndDrawEffect/offCalcAndDrawEffect`へ到達する。[B]

**効果が生じるための条件**: 追加viewが実際に描画され、クエリが有効で対象view maskに入り、既存CPU処理が影響を受けたGPU resultを読み、その違いによって処理が分岐する必要がある。すべて未検証の実行条件。[I]

**GPU結果が後続CPU stateに反映され得る経路の存在**と、**TASの物理・RNG・入力に差が出た事実**は分けて評価する。ロックやGPU fenceの全契約は`0xBCA9A0`の間接calleeを含めて未確定。

## 6. 再現・ガード

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)で全hashが一致することを確認し、`text.o`を生成する。ゲームバイナリはGitHubに置かない。

~~~bash
llvm-objdump -d --start-address=0x94cf48 --stop-address=0x94cfdc /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xbca420 --stop-address=0xbca550 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xbca744 --stop-address=0xbca9fc /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xbc8e84 --stop-address=0xbc8f40 /tmp/observer-nso-audit/text.o
~~~

**読み取り専用Python guard**（このコードは照合実行済み）:

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
def w(a):return unpack_from('<I',t,a)[0]
for a,insn in {
  0x94cfc8:0x79001509, # view mask = 0xff
  0xbca4d4:0x39402109,0xbca4dc:0x9bb87d2a,
  0xbca4e8:0x4b0a0129,0xbca4ec:0x39002109, # increment modulo 3
  0xbca524:0x97eea42b, # CPU cache flush
  0xbca7ec:0x1ad72339,0xbca80c:0x79401408,
  0xbca810:0x0a190108, # view mask condition
  0xbca984:0x39402348,0xbca988:0x8b081402, # current slot
  0xbc8ea0:0x39402288,0xbc8eb4:0x9a890108,
  0xbc8eb8:0xd37be915,0xbc8ed4:0x97eea9d7, # previous slot
  0xbca9a0:0xd63f0100
}.items():assert w(a)==insn,hex(a)
print('PASS: view mask, triple ring and GPU query slot instruction guards')
~~~

ローカル拡張スクリプト`/tmp/observer-nso-audit/check_query_triple.py`も実行、**text SHA、22命令ワード、6 direct B/BL edgeがすべてPASS**。

## 7. 次のP0

1. **最優先**: `0xBCA9A0`の実`nn::gfx`/agl queryの動的call、result resourceへの2つのpassのresolve契約を遡り、**同一slotへの重複drawで値がどう定義されるか**を確認。
2. `OcclusionQueryDrawer::draw_`のmask`+0xA`を登録時に変更する他callerの有無。オブザーバー追加時にグローバルview maskを強制変更する実装はしない。
3. `Scene::movement`と追加render passのフレーム内順序・GPU fence/CPU cache invalidate・CPUへのフィードバックの時間差。
4. render-only viewへの明示カメラ行列がゲーム用`SceneCameraInfo`と画面外actor実行集合を変えずに済むかは[描画境界監査](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md)、[async clipping監査](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)の別P0。
5. TASの物理・入力の一致は**ゲーム実行比較が必要で今回の範囲外**。

**限定結論**: default queryの全view mask・3-slotリング・GPU current/CPU previousの使用関係は静的に確定。**同一queryの2つのviewが同一slotを使い得る**ので、描画を追加するだけでも結果の所有権を自動的には分離できない。副作用の実発生・GPU resolveの意味はなお未確定。
