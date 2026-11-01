# TAS観賞用カメラ — ModelCtrl::calcViewの表示判定、DisplayList失効とDrawBuffer再要求

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。NSO逆アセンブルと固定OdysseyDecomp宣言のみ。**C++実装修正、実機・Yuzu・ゲーム実行はしていない**。

[ModelCtrl描画バッファの実mutation監査](TAS_OBSERVER_CAMERA_MODELCTRL_DRAWBUFFER_MUTATION_AUDIT.md)では`ModelCtrl::calc`が`+0x15C`更新カウンタを再設定し、buffer workerが消費することを確認した。続けて`ModelCtrl::calcView`の内容を追うと、**このView計算自体も`+0x15C`を再設定し、display listの失効、オクルージョン結果の読取り、内部表示状態flagの変更を行う**ことが判明した。「描画準備のcalcViewだけを観賞用に再実行する」という案もread-onlyではない。

## 1. 出典

- [B] 提供NSOの実命令/動的シンボル、[D] OdysseyDecomp固定ソース、[I] 設計上の推論。
- NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1`＋16ゼロ。
- 展開.text VA0 SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、rodata `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`、data `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。
- OdysseyDecomp固定commit [`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。[ActorModelFunction.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/ActorModelFunction.h)に`calcViewModelSystem(LiveActor*)`、`calcViewModel(LiveActor*)`の宣言。[LiveActor.cpp L208–223](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/LiveActor.cpp#L208-L223)はcalcAnimの純正実行経路を示す。
- `ModelCtrl::calcView`の完全な.decomp本体は見つからず、内部はNSO命令を優先する。TASズレの発生は未実行なので未証明。

## 2. calcViewは単なるフラスタムの読み込みでない [B]

~~~text
al::calcViewModelSystem(LiveActor*)         0x8DF7AC
   0x8DF7C4: BL al::ModelCtrl::calcView() 0x94152C
        ├─ LOD更新と必要時のDisplayList無効化
        ├─ Bounding/Submesh/DitherAnimator等の状態更新
        ├─ ModelOcclusionQuery::getZPassCount(0x94D214)でGPU結果をCPUへ読戻し
        ├─ 可視性/遮蔽関連flagを複数store
        └─ [ModelCtrl+0x15C] = [ModelCtrl+0x158]  ← **buffer再要求**
~~~

`0x94152C–0x9417A0`の具体的なストアと直接callee:

| VA | 命令・call | 実際の影響 |
| --- | --- | --- |
| `0x941548` | `strb wzr,[ModelCtrl,#0x168]` | 表示更新系flagのリセット |
| `0x941554` | BL `ModelCtrl::updateLodCtrl(0x940430)` | ModelCtrlのLOD選択の更新 |
| `0x941564` | `strb 1,[ModelCtrl,#0x162]` | LOD/描画切替flagをset |
| `0x941568` | BL `ModelDisplayListHolder::invalidateDisplayListAll(0x941B34)` | 現行display listの失効 |
| `0x941578` | BL `ModelCtrl::calcBounding(0x93FCA0)` | model bounding値更新 |
| `0x94159C` | BL `ModelCtrl::updateSubMesh(0x940740)` | SubMesh state更新 |
| `0x9415A4` | BL `ModelCtrl::updateDitherAnimator(0x940558)` | dithering update |
| `0x941670` | BL `ShadowDirector関連の計算(0xA1E560)` | 値によって`ModelCtrl+0x391`を書換 |
| `0x941700` | BL `ModelOcclusionQuery::getZPassCount(0x94D214)` | GPU query結果のCPU読戻し |
| `0x941750/0x94176C` | `ModelCtrl+0x166` store | visibility related flag変更 |
| `0x941774/0x941778` | `ModelCtrl+0x168/+0x169` store | display-list invalidation要求などを記録 |
| `0x94177C` | BL `ModelDisplayListHolder::invalidateDisplayListAll(0x941B34)` | 表示判定変化に伴う失効 |
| `0x941780–0x941784` | `ldr w8,[ModelCtrl,#0x158]; str w8,[ModelCtrl,#0x15C]` | **描画バッファの更新カウンタを再設定** |

※`0x941670`の正式な意味を「特定の物理処理」とはみなさない。`0x9415FC–0x941670`にはモデル/カメラ/陰影のベクトル計算があり、`+0x391`へその判定結果を書き込むが、厳密なフィールド名は未同定。

`ModelDisplayListHolder::invalidateDisplayListAll`は、すべてのmodelに対して再作成命令を必ず同期実行するという意味ではない。**既存display listを無効化する共有状態への操作**。どの場面で再生成されるかは[drawbuffer/displaylist監査](TAS_OBSERVER_CAMERA_DRAWBUFFER_ASYNC_DISPLAYLIST_AUDIT.md)を参照。

## 3. 直前のG3D更新カウンタ監査との接続 [B/I]

[ModelCtrl描画バッファ監査](TAS_OBSERVER_CAMERA_MODELCTRL_DRAWBUFFER_MUTATION_AUDIT.md)で確定したproducer/consumerにもう1つproducerが存在する:

~~~text
ModelKeeper::calc → ModelCtrl::calc               0x9413F8
     [ModelCtrl+0x15C] = [ModelCtrl+0x158]

calcViewModelSystem → ModelCtrl::calcView          0x94152C
     GPU occlusion / LOD / display list stateを書換
     [ModelCtrl+0x15C] = [ModelCtrl+0x158]

ModelDrawerBufferUpdate::draw → updateModelDrawBuffer   0x93FE7C
     if counter>0: nn::g3d::ModelObj::Calculate* / UBO
     [ModelCtrl+0x15C] -= 1
~~~

**観賞用passから`calcViewModelSystem`を二度呼べば、+0x15Cを再設定し、正規のdrawing workerが処理すべき残り回数を変更し得る**。さらにLOD/display-list/occlusionの可視性・materialが変更される可能性。これは物理Nerveを直接二度更新するという意味ではないが、純正draw pipelineのstate不変を破る。[B/I]

**特に注意**: `0x941784`はreturn直前の非条件的ストア。早期returnなど本体末端を迂回するケースがない範囲で、関数に到達すれば`+0x15C`が再設定される。

## 4. GPU QueryとDisplayListの関係 [B/I]

`ModelCtrl::calcView`内の`0x9416F8–0x941720`は[GPU occlusion/CPU feedback監査](TAS_OBSERVER_CAMERA_OCCLUSION_QUERY_EFFECT_FEEDBACK_AUDIT.md)で既に特定した`getZPassCount`を使用。結果に応じて`ModelCtrl+0x166`等のflagを変更し、`0x94177C`でdisplay listを失効させるパスがある。[B] さらに[GPU triple slot監査](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md)では、default queryはviewmask`0xFF`、query slotは3段循環を示す。

このため、**2つのcamera用draw passがGPU occlusion query結果を共有し、次のcalcViewでそのGPU結果が表示flagとdisplay listの再生成に影響する可能性**がある。[I] ただし同じGPU slotに対する複数queryの実際のresolve方法、GPU fence、前frame resultの鮮度は未確定。

## 5. 観賞用描画設計への判断 [I]

- **不採用**: observer用にゲーム本体の`calcViewModelSystem`、`ModelCtrl::calcView`を追加実行。共通ModelCtrlを変更し、LOD/display list/occlusion counterを更新する。
- **不採用**: observer用に`ModelDrawerBufferUpdate::draw`を追加実行。`+0x15C`を消費し、モデルbufferを再計算する。
- **慎重に検討**: 正規calcViewとdraw-buffer workerが完了してから**既存モデルデータを観賞用renderへ参照**。CPU/GPU側のどの時点なら安定スナップショットとみなせるか、display listやGPU queryが次frameまで有効か、独立オフスクリーン描画でeffect/shadow/LODのstateに波及しないかは未証明。
- **別案**: observer専用の`ModelCtrl`/pose/animation visual proxyを設ける。ただしメモリ、リソース要求、GPU pipelineや描画時間の影響は残る。ゲーム用actorの実行・clipping flagsは変更しない。

## 6. 再現（read-only）

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)を参照し、提供NSOと.text/.rodata/.data SHA-256を検査、`text.o`を生成する。

~~~bash
llvm-objdump -d --start-address=0x8df7ac --stop-address=0x8df800 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x94152c --stop-address=0x9417a0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x941508 --stop-address=0x941528 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x93ffa4 --stop-address=0x93ffb8 /tmp/observer-nso-audit/text.o
~~~

最小命令ワード検証:

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
words={
  0x8DF7C4:0x9401875A,0x941548:0x3905A27F,
  0x941554:0x97FFFBB7,0x941564:0x39058A68,
  0x941568:0x94000173,0x9415A4:0x97FFFBF3,
  0x941700:0x94002EC5,0x941750:0x39059A7F,
  0x941774:0x3905A274,0x941778:0x3905A674,
  0x94177C:0x940000EE,0x941780:0xB9415A68,
  0x941784:0xB9015E68}
for va,word in words.items():
 assert unpack_from('<I',t,va)[0]==word,hex(va)
print('PASS: calcView flags, GPU query, display-list invalidation, update-buffer counter rearm')
~~~

## 7. 残るP0

1. `ModelCtrl::calcView`のGPU visibility flagsと`ModelDisplayListHolder::invalidateDisplayListAll`の参照先を、正規render passとフレームの前後で比較可能な**静的なタイミング**に結びつける。
2. GPU query結果共有（デフォルト全view mask）が次`calcView`の結果を変える条件の実装側の回避策。
3. 観賞用の既存`ModelCtrl`データ参照はいつどこまでread-onlyか、正規draw workerがbufferを更新中のraceを避ける同期点。
4. 実行比較によるTAS deterministic state確認は今回未実施。**C++は編集していない**。

**結論**: `ModelCtrl::calcView`は「観賞用のカメラに合わせて視点行列を計算するだけのread-only helper」ではない。**表示判定/DisplayList/occlusion結果を扱うCPU側のstate machineであり、draw-buffer再計算counterを再設定する**。
