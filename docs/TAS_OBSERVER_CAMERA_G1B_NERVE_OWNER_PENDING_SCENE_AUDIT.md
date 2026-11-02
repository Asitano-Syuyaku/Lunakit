# TAS観賞用カメラ — G1b Nerve ownerの同一性・二段階の更新順・pending Scene再公開

調査日: 2026-11-02。LunaKit `feature/tas-observer-camera`、読取時HEAD `28fe5a7df03b72b94302a92964cf0874524013d1`、添付SMO 1.0.0 `main-100`。NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、展開.text `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、.data `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。**提供NSOの実ARM64を逆アセンブルして照合した静的研究のみ。C++フック・ゲーム・Yuzu/実機は今回変更・実行していない。**

前提：[b8f7a27の事前イベント欠落原因](TAS_OBSERVER_CAMERA_G1B_MISSING_PREDELETE_NERVE_DISPATCH_AUDIT.md)では、Hakoniwaの実Nerve entryが`0x511ABC/0x511AEC`で、既存hook`0x5119C4/0x511A60`を迂回すると実vtableで確認済み。本資料は**修正時のABI・stateポインタの由来とScene更新側の反例条件**を追加する。[B]=命令/data、[C]=現行LunaKit、[Y]=既存Yuzu記録、[I]=静的解析からの設計判断。

## 1. Nerve entryへ渡るstateと削除workerのstateは同じ構造のownerを参照 [B]

`HakoniwaStateDeleteScene`生成`0x5117F0–0x5118C0`で、`x21`がstate。次の命令を連鎖させた:

~~~asm
511814: bl 0x95979c            ; NerveExecutor基底ctor
51182c: str x20,[x21,#0x18]   ; state->Sequence*
511830: stp xzr,xzr,[x21,#0x20] ; state->scene etc初期化
511838: mov x0,x21
51184c: bl 0x959588            ; NerveExecutor::initNerve相当
...
959598: mov x21,x0            ; owner state*
9595ac: mov x1,x21            ; new NerveKeeper( owner state* )
9595bc: bl 0x9595e4           ; Keeper ctor
9595c0: str x22,[x21,#0x08]  ; state->NerveKeeper*
...
959600: stp x1,xzr,[x20]     ; Keeper+0x00=owner state, +0x08=null
...
959694: ldr x8,[x0]
959698: ldr x8,[x8]          ; current Nerve execute
95969c: mov x1,x19           ; NerveKeeper*
9596a0: blr x8
...
511abc: ldr x0,[x1]         ; Prepare Nerve: owner state = Keeper+0
511aec: ... 
511af8: ldr x19,[x1]        ; Delete Nerve: owner state = Keeper+0
~~~

つまり両Nerve entryの第1引数`x0`はNerve本体であって**stateではない**。第2引数`x1`はNerveKeeperであり、`*(void**)x1`がstate。stateの`+0x20`は`0x5119B4 str x1,[x0,#0x20]`で設定されるScene pointer欄で、workerの`0x5118D4 ldr x0,[x19,#0x20]`も同じ欄を読む。このため、**entry hookが`state+0x20`の生ポインタ値だけを取る候補は、従来worker hookの照合元と整合する**。[B]

ただし当該stateが実行中のsceneと一致するかは実測条件で検査すべきであり、pointer値が一致してもScene/CollisionPartsの生存・所有は証明できない。HookはNerve ABIに沿い`orig(nerve,keeper)`へ両引数をそのまま通し、`x0`を誤ってstateと見なさない。[I]

## 2. 新しく確認した区別：+0x408と削除state+0xF0は**別のオブジェクト** [B]

前節のNerve owner追跡に加えて、`HakoniwaSequence`の実コンストラクタを照合した。

| Sequenceの格納先 | 確保・生成（NSO命令） | 意味 |
| --- | --- | --- |
| `+0x408` | `0x50E984` 24B確保 → `0x50E994 BL 0x1EE714` → `0x50E998 STR` | `HakoniwaSequence::update`で先に更新される**別のNerveExecutor** |
| **`+0xF0`** | `0x50EB98` 64B確保 → `0x50EBAC BL 0x5117EC` → `0x50EBB4 STR` | **今回の`HakoniwaStateDeleteScene`の実体**。自身のNerveKeeperを持つ |

~~~asm
50f040: ldr x0,[x19,#0x408]   ; 24B側
50f044: bl 0x9595d4         ; +0x408のNerve更新
50f048: mov x0,x19
50f04c: bl 0x9f2060         ; base Sequence::update
...
9f2098: blr x8              ; 条件付きScene::movement
9f20ac: bl 0x9595d4        ; base Sequence側の別Nerve更新
~~~

**重要な訂正**：`+0x408`のNerveがScene movementより前に更新されるのは実命令で確定。しかし`+0x408`は`+0xF0`の削除stateとは別物であり、**削除stateのPrepare/Delete NerveがScene movementより前に動くことは、この順序だけでは証明できない**。削除stateの呼出し元を別途追跡し、実G1bのepoch/thread/tick traceで相対順序を確認する必要がある。[B/I]

削除state内部の確定事項は維持する。`0x511ABC`のPrepare Nerveは`0x511AC4`でbase Sceneポインタをnull化し、次状態へ切り替える。`0x511AEC`のDelete Nerveは`0x511B0C`でworker start、`0x511B14`で完了判定を行う。両entryの先頭Hookは**当該entry内部の副作用より前**に入れるが、全thread・全Scene更新との前後はまだ未証明。NerveKeeperの`0x9596A4–0x9596D8`はpending Nerve反映の命令を含むが、具体的な実フレーム間隔の証明にはならない。[B/I]

## 3. 新しい注意点：base +0x78をnull化しても、保留+0x80から再公開され得る [B/I]

`al::Sequence::update`の冒頭は**base Scene+0x78より先に`Sequence+0x80`**を読む:

~~~asm
9f2070: ldr x0,[x19,#0x80]     ; pending Scene pointer
9f2074: cbz x0,0x9f2080
9f2078: stp x0,xzr,[x19,#0x78] ; nonnullなら+0x78へ移し+0x80を0へ
9f207c: b 0x9f2088
9f2080: ldr x0,[x19,#0x78]
9f2084: cbz x0,0x9f209c      ; nullならmovementをskip
...
9f2098: blr x8               ; Scene::movement
~~~

したがって、削除準備で`Sequence+0x78=null`が成功しても、base update時点で`+0x80`がnonnullなら**Sceneポインタが+0x78へ書き戻され、条件次第でmovementが走る**。これは実命令からの明確な条件分岐。ただし、そのpending pointerが古いStageなのか別Sceneなのか、この遷移でnonnullになった実例があるかは不明。[B/I]

G1bがすべきなのは「null化後にはmovementが絶対にない」という想定ではなく、`Quiescing`したScene epochへの新規dummy lease拒否、および削除開始時に当該epochのreader数0を**別々に確認**すること。単にポインタ値比較するとaddress reuseを見分けられないため、epoch識別と同時に扱う。[I]

## 4. 現行traceフィルタの観測盲点：停止後movementと拒否は全部隠れる [C]

`include/camera/ObserverSceneTraceFilter.h`の`accept`は、`phase != Active`の場合、`MovementBegin`・`MovementEnd`・`DummyReject`を一律抑制する。Yuzu [de0ad52結果](TAS_OBSERVER_CAMERA_DIAGNOSTIC_LEASE.md#yuzu-observation-after-de0ad52)にある`suppressed=1806`はこの等の抑制を含むが、その内訳が不明で、どのSceneのmovementか分からない。[C/Y]

修正後のYuzu G1bでは、大量の繰返しを再び128件ringへ流さずに**「そのepochで最初のQuiescing後のMovementBegin」と「最初のDummyReject」だけを保持**するか、distinctなカウンタを別保持するとよい。単なる`suppressed`総数だけでは`+0x80`の反例を否定できない。記録時にはthread token、scene pointer値、epoch、phase、reader数、tickと**計数の重複/取りこぼし**を明示。[I]

## 5. E3についての経路照合 [B]

E3は今回のHakoniwaとは別の削除状態。`0x50D1E8 mov x0,x19`の直後、`0x50D1EC BL 0x50D330`が存在し、`0x50D330`の**direct BL callerは展開.text内に1件（0x50D1EC）**。E3既存事前hookは`0x50D330`の実関数entryを対象としており、Hakoniwaのように「vtableが別の同等inline entryを呼ぶ」問題はこの直接callerには当てはまらない。[B] ただしこの1経路で全E3ステージ削除が起きると証明したわけではない。現YuzuログがHakoniwa workerを記録したことから、E3削除state eventの欠落を独立障害と判定しない。[Y/I]

## 6. Codex実装時の最小順序（C++変更は今回行わない） [I]

1. **Hakoniwaのpre-delete hook 2サイトだけをNerve entryへ修正**（`0x511ABC`, `0x511AEC`）。新しいcallbackは`(Nerve*, NerveKeeper*)`相当、`state=*(void**)keeper`、`state+0x20`から**Sceneポインタ値のみ**。元のNerve ABIと`orig`の引数・戻り型を一致させる。
2. **フックの入口2命令**がtrampolineで安全に退避できるかを再検査。Prepareの最初は`ldr x0,[x1]`と`ldr x8,[x0,#0x18]`、Deleteは`str x19,[sp,#-0x20]!`と`stp x29,x30,[sp,#0x10]`。後段の`ADRP`/tail branchを入口8Bへ含めないこと。関数ハッシュ・vtable dispatch・branch reachabilityを独立に確認。
3. **さらにG1bのvalue-only記録を追加**：一度だけのpost-quiesce movement/rejectマーカー、worker/destructor入口でreaderゼロ、Quiescing以前に最後に成功したrelease。フィルタの`dropped/overwritten`を区別。
4. Yuzuは同一初期条件のtrace ON/OFFを比較し、**pre-worker Quiescing達成、同一epoch reader0、Stage deleting destructor前の生参照停止を診断レベルで確認**。デストラクタにwaitを足さず、native terrain pointerを借用せず、TAS gameplay更新や描画機能を接続しない。
5. E3は0x50D330のdirect caller検査が通っているため当面変更せず、別途E3経路を実際に発生させたときだけtrace妥当性を確認。

**結論**：Nerve実entryと`state+0x20`の同一性は静的に強まった。しかしpre-deleteフックが正しくても`Scene+0x80` pending経路およびtrace suppressionのため、**「Sceneがもう更新されない」と言うには不足**。G1bは停止後の入場拒否を独立に計測してからG2bへ進む。
