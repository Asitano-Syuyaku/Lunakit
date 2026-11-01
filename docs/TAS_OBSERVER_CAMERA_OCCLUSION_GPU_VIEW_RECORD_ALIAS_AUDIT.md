# TAS観賞用カメラ — OcclusionQueryDrawerのview別GPU行列・容量超過時の先頭スロットalias

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100` / LunaKit `feature/tas-observer-camera`。**静的NSO解析のみ。C++・実行環境は変更しない。**

[単一pass・行列差替え案](TAS_OBSERVER_CAMERA_SINGLE_PASS_RENDER_OVERRIDE_GATE.md)を一段深く追跡した。**描画回数を増やさずview0のcamera引数だけ観賞用にしても、occlusionのGPU向けview0行列レコードを実際に上書きする**。さらに`OcclusionQueryDrawer::calcView`はview indexが事前確保数を超えた場合、エラーや独立領域ではなく**先頭のviewレコードを選択**する。従って「別view indexにしてTAS側のGPU queryを守る」方式はこの関数だけでは保証できない。

## 1. 同定

- [B] NSOのAArch64命令・動的シンボル、[D] OdysseyDecomp固定型宣言/ソース、[I] 設計判断。**実機でTAS非同期化が発生したことは未確認**。
- main-100 SHA256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1` +16ゼロ、text VA0 SHA256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、rodata SHA `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`、data SHA `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。
- OdysseyDecomp固定[commit `696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)の[ModelOcclusionCullingDirector.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Model/ModelOcclusionCullingDirector.h)に`updateViewGpu(int, Matrix34f const&, Matrix44f const&)`/`draw`/`calc`がある。`agl::cull::OcclusionQueryDrawer`内部はNSO実命令を根拠とする。

## 2. 純正描画引数からGPU行列更新までの連結 [B]

~~~text
StageScene::drawMain                     0x4CCAF8
  0x4CCEEC: BL ViewRenderer::drawView(index=0,Camera*,Projection*) 0x87E504
    0x87E5B4: BL ViewRenderer::drawView(ViewInfo const&,...) 0x87E5D8
      0x87E788: BL GraphicsSystemInfo::updateViewGpu 0x879C98
        0x879DAC: BL ModelOcclusionCullingDirector::updateViewGpu 0x94CF08
          +0x08 manager enable flag / +0x01 director enable flagが共に有効なら
          0x94CF20: tail B agl::cull::OcclusionQueryDrawer::calcView 0xBCA550
~~~

`GraphicsSystemInfo::updateViewGpu`の`0x879DA0–0x879DAC`は`w1=viewIndex`、`x2=Camera+0x08`相当のview Matrix34、`x3=projectionから組み立てたMatrix44`を渡す。動的シンボルも`OcclusionQueryDrawer::calcView(int,Matrix34f const&,Matrix44f const&)`。[B] ただしmanagerが無効化されていれば`0x94CF24`でreturnし、**常にGPU書き込みが起きるわけではない**。

## 3. calcViewはデータサイズ0xC8/viewのレコードへ保存する [B]

`agl::cull::OcclusionQueryDrawer::calcView` VA`0xBCA550` size`0x174`。

~~~asm
bca568: ldrb w8,[x19,#0x8]       ; enable flag
bca56c: tbz w8,#0,0xbca6b0      ; disabled -> skip
bca570: ldp q0,q1,[x3]          ; projection matrix
bca574: ldp q2,q3,[x2]          ; view matrix
...
bca57c: ldr x9,[x19,#0xa0]      ; **per-view record array base**
bca5d8: ldr w8,[x19,#0x98]     ; **per-view capacity / count**
bca5e4: smaddl x10,w1,w10,x9  ; candidate = base + index*0xC8 (w10=0xC8)
bca5e8: cmp w8,w1
bca5ec: csel x20,x10,x9,hi     ; **count > unsigned index ? entry[index] : entry[0]**
bca5f0: stp q1,q0,[x20]        ; result matrix rows
...
bca604: stp q5,q0,[x20,#0x20] ; additional matrix rows
bca61c: stp w8,w9,[x20,#0x40] ; derived matrix/transform fields
bca620: str w10,[x20,#0x48]
...
bca670: str x1,[x20,#0x60]    ; GPU buffer pointer/offset
bca674: bl 0x783f58         ; GPU memory setup/upload
...
bca6ac: bl 0x7735d0         ; agl::GPUMemAddrBase::flushCPUCache
~~~

`w10=0xC8`は`0xBCA5DC`で設定するので、`smaddl`のstepは**200 bytes**。[B] `viewIndex=0`なら`base`、したがって**主描画1回のCameraだけを差し替えて同じindex0を使うと、元のTAS camera用だったentry[0]が観賞用姿勢のデータで更新される**（enable条件を満たす場合）。[B/I]

`count <= unsigned viewIndex`なら上限外エントリを使用せず`entry[0]`を選ぶ。これはこの関数の**GPU行列保持側だけ**の挙動であり、他の`SceneCameraInfo`/GBuffer/Shadowなど全配列が同じ安全fallbackを持つ意味ではない。別indexへ逃げることが安全という根拠にはならない。

注意: CPU-side`+0x98`を単に「作成view数」と断定できるほど初期化元を追っていないため、文中では**本関数が比較するview record count**とする。レコード全メンバ名も未同定。

## 4. 実際にGPU query結果を読むのは別のデータフロー [B/I]

[GPU 3-slot/全view mask監査](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md):
- `ModelOcclusionQuery`生成時のview maskは`0xFF`。
- `OcclusionQueryDrawer::draw_(0xBCA744)`は`1 << viewIndex`がmaskに含まれるqueryを実行し、同queryの`current slot (index*0x20)`を使用。
- `OcclusionQueryDrawer::calc(0xBCA420)`は`(slot+1)%3`で進める。
- `OcclusionQuery::getZPassCount(0xBC8E84)`は**previous slotをCPU cache invalidate後に読取**。

[ModelCtrl::calcView状態監査](TAS_OBSERVER_CAMERA_MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT.md)では`getZPassCount`によりモデルのvisibility/displaylist状態が更新される。[MoonBasement effect監査](TAS_OBSERVER_CAMERA_OCCLUSION_QUERY_EFFECT_FEEDBACK_AUDIT.md)ではエフェクトON/OFFのCPU側利用者を確定。

**今回新たに確定したのは、実描画引数`Camera/Projection`から`OcclusionQueryDrawer`へ至る行列レコードの書き込み**。この変化が後続のGPU query結果をどう変えるかは描画形状/flags/該当アクター/結果鮮度に依存し、必ず違うZPassCountが出るとの証明ではない。

## 5. 単一描画・行列差替えの判定 [I]

| 方式 | 静的に言えること |
| --- | --- |
| 観賞用matrixを`drawView(0, ...)`へ入れるが`SceneCameraInfo`は不変 | アクターのgameplay clipping unionは原理上維持可能。ただし**occlusion GPU entry[0]は書き換わる** |
| GPU行列を分離するため存在しないview番号を使う | **不採用**。本関数では管理上限外の場合entry[0]を選ぶほか、[view配列監査](TAS_OBSERVER_CAMERA_RENDER_SLOT_CAPACITY_NULL_AUDIT.md)で他の配列アクセスは無検査の場合がある |
| `ModelOcclusionCullingDirector::updateViewGpu`をpass中だけskip | 書込を一部避けられる可能性はあるが、**その後の`draw`がどのGPU行列を読んでどうqueryするかは別問題**。安全策と断定しない |
| GPU query結果のみobserver専用に隔離し、TAS用のCPU-visible resultを維持 | 設計上の候補。ただしquery resource/3-slot/CPU cache/完了fence/Frame遅延の全所有権を解析してから |
| TAS用GPU query passを別に追加して結果を更新 | CPU-visible結果の維持候補になり得るが、**追加GPU仕事・async負荷・二重query**を持つので単一passの利点を失う。まだ不採用寄り |

**優先条件**: Observer表示でゲーム用`SceneCameraInfo`、主camera input、gameplay actor clipping、stage switch/LOD、ModelCtrl calc/drawBuffer/3段counterを変更しないだけでなく、**occlusionのGPU→CPUフィードバックをどう扱うか**を独立したP0とする。

## 6. 読み取り専用再現

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)でNSO/3セグメントのhashを照合後:

~~~bash
llvm-objdump -d --start-address=0x879d88 --stop-address=0x879db8 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x94cf08 --stop-address=0x94cf28 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xbca550 --stop-address=0xbca6c4 /tmp/observer-nso-audit/text.o
~~~

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
words={
  0x87E788:0x97FFED44,0x879DAC:0x94034C57,0x94CF20:0x1409F58C,
  0xBCA568:0x39402268,0xBCA570:0xAD400460,0xBCA574:0xAD400C42,
  0xBCA57C:0xF9405269,0xBCA5D8:0xB9409A68,
  0xBCA5E4:0x9B2A242A,0xBCA5E8:0x6B01011F,0xBCA5EC:0x9A898154,
  0xBCA5F0:0xAD000281,0xBCA604:0xAD010285,
  0xBCA61C:0x29082688,0xBCA620:0xB9004A8A,
  0xBCA670:0xF9003281,0xBCA674:0x97EEE639,0xBCA6AC:0x97EEA3C9
}
for a,w in words.items(): assert unpack_from('<I',t,a)[0]==w,hex(a)
print('PASS: per-view 0xC8 record selection, fallback and GPU upload')
~~~

**未解決**: `OcclusionQueryDrawer::calcView`のGPU内view count初期化、パス中のquery dispatch/resolveコマンド全体、view0への元TAS行列保持/復旧に伴うstale GPU result、非同期GPU fence、renderer内のshadow/effect視点整合。**TAS非干渉は未証明、実装はしない**。
