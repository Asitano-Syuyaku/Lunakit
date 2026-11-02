# TAS観賞用カメラ — Hakoniwa中間Nerveは通常初期化で選ばれ、ready条件でDeleteへ遷移する

調査: 2026-11-02、LunaKit `feature/tas-observer-camera`、開始HEAD `eee71ea3d3d35c30a209bbd1dcba81a4b844d749`。提供SMO 1.0.0 `main-100`を直接展開・逆アセンブルした静的調査。NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、展開.text SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。**C++変更、Yuzu・実機実行、native地形借用・衝突queryは今回行っていない。** [B]=NSO実命令、[C]=LunaKit現行ソース、[Y]=既存Yuzu結果、[I]=未検証の設計判断。

[前監査](TAS_OBSERVER_CAMERA_HAKONIWA_DELETE_STATE_DISPATCH_BRIDGE_AUDIT.md)では`state+0x31`でPrepareから`Delete`または`Wait`を選ぶことまで確定した。本調査は**そのフラグが通常のHakoniwaSequenceルートで何になるか**、待機中のゲーム本体処理、ready条件と実行時診断を独立に確認する。

## 1. 追加確定：HakoniwaSequence+0xF0の削除stateは初期化時`+0x31=1` [B]

`0x5101BC`（登録Sequence Nerveの共通実行本体）は、初回等の条件から`0x510310`へ進んだ場合、`x20 = [HakoniwaSequence+0xF0]`、`x21 = [HakoniwaSequence+0xB0]`（Scene*）として次を実行する：

~~~asm
51023c: orr w22,wzr,#1
510240: strb w22,[x19,#0x100]      ; 初回等のstate flag
510244: ldr x20,[x19,#0xf0]       ; HakoniwaStateDeleteScene*
510248: ldr x21,[x19,#0xb0]       ; Scene*
...
5102fc: cmp w22,#0
510300: cset w2,ne                 ; state+0x30へ
510304: orr w3,wzr,#1             ; **常に1**
510308: mov x0,x20                ; delete state
51030c: mov x1,x21                ; stage Scene
510310: bl 0x5119a8
~~~

`0x5119A8`の直接storeは次のとおり：

~~~asm
5119a8: and w8,w2,#1
5119ac: strb w8,[x0,#0x30]
5119b0: and w8,w3,#1
5119b4: str x1,[x0,#0x20]        ; StageScene*を保持
5119b8: str w4,[x0,#0x34]       ; 後段から使われる追加値
5119bc: strb w8,[x0,#0x31]      ; **このcallsiteでは1**
~~~

一方、同じ`0x5119A8`への**.text全体の直接B/BL呼出し10箇所**を列挙すると以下となる。9箇所では直前の`mov w3,wzr`を実命令で確認した。すなわち、`state+0x31`は「関数の既定値が1」ではなく、**このHakoniwaSequence呼出し経路だけが1を渡す**。

| w3 | B/BL caller VA |
| --- | --- |
| **1** | **`0x510310`** |
| 0 | `0x5116FC`, `0x5120B8`, `0x51236C`, `0x5123EC`, `0x512A30`, `0x512EA4`, `0x513780`, `0x513D64`, `0x513DD4` |

これは**直接B/BLについての網羅走査**であり、他の間接呼出し・他NSO・未知の後続storeを除外できない。また`0x5101BC`が初期化分岐をskipした呼出しでは、その回の`+0x31`再設定は行われない。従って「通常のこの初期化が済み、その後変更されていなければ1」を根拠付きで断言できるが、全ゲーム状態で永久に1とは主張しない。[B]

## 2. Prepareの分岐はこの経路では`Wait Nerve`を選ぶ [B/I]

~~~asm
511abc: ldr x0,[x1]             ; state* = NerveKeeper+0
511ac4: str xzr,[x8,#0x78]      ; base SequenceのScene ptrをnull化
511ac8: ldrb w8,[x0,#0x31]
511acc: cbz w8,0x511ae0
511ad8: add x1,x8,#0x8         ; flag 1なら中間Nerve key 0x1D97C20
511adc: b 0x959af4            ; request Nerve change
...
511ae0..511ae8:                ; flag 0なら直接Delete key 0x1D97C18
~~~

実.data `0x1D97C20→0x1D97B98→0x511B4C`。そのため**0x510310で準備した削除stateでは、Prepare実行後の選択先は中間Nerve**になる。選択先Nerveの実際のexecuteが次フレーム以降どのタイミングで呼ばれるか、途中のstate更新・再初期化によって値が変わるかは別問題。[B/I]

## 3. 中間Nerveは単なる時間待ちではなく、Scene+0xC0のオブジェクトに作用 [B]

中間Nerve`0x511B4C→0x5119F0`で、まず`state+0x20`からSceneポインタを取得し、**`Scene+0xC0`を無条件にread**する。元Sceneが既に破棄された場合はUAFとなり得るため、Observer側の`Quiescing`を理由に純正Sceneを独自に破棄してはならない。

~~~asm
511a00: ldr x8,[x19,#0x20]   ; state->Scene
511a04: ldr x20,[x8,#0xc0]   ; Sceneの別オブジェクト
511a08: bl 0x959cc8          ; first-step判定
511a0c: tbz w0,#0,0x511a1c
511a10: cbz x20,0x511a3c    ; first-stepかつnullはDelete遷移へ
511a14: mov x0,x20
511a18: bl 0x80c130         ; native側の初回処理
511a1c: mov x0,x20
511a20: bl 0x80c178         ; native側の更新（副作用あり）
511a24: mov x0,x20
511a28: bl 0x80c1bc         ; ready判定
511a2c: tbz w0,#0,0x511a54 ; ready=falseならまだ待つ
511a30: ldr x0,[x19,#0x20]
511a34: ldr w1,[x19,#0x34]
511a38: bl 0x9d0f5c       ; ready後のnative処理
511a3c..511a50: ...        ; Delete Nerveへ遷移
511a54..511a5c: ret       ; 未完了のままreturn
~~~

`0x80C130`は内部`+0x68`が非nullなら`0x80D4C4`を呼び、`+0x10`の先が有効なら`0x9EE058`へ進む。`0x80C178`も`+0x68`に対する`0x80D518`と`+0x10`の先に対する`0x9EE058`の分岐を持つ。よって**中間状態は純正のscene関連処理を進めながら完了を待つ状態**であり、Observer側が勝手に元Sceneを凍結したり破棄したりする設計は非干渉にならない。[B/I]

## 4. readyの具体的な条件と2種類の即時進行 [B]

`0x80C1BC`はこの呼出し形では簡単な検査：

~~~asm
80c1bc: ldr x8,[x0,#0x68]
80c1c0: cbz x8,0x80c1d4
80c1c4: ldrb w8,[x8,#0x40]
80c1c8: cmp w8,#0
80c1cc: cset w0,ne
80c1d0: ret
80c1d4: orr w0,wzr,#1      ; **+0x68がnullならready**
80c1d8: ret
~~~

`Scene+0xC0`がnon-nullで、その`+0x68`がnon-nullなら、下流`+0x40`フラグが非ゼロになるまで中間Nerve内でreturnする。**`+0x68`がnullならready=true**。また、最初の中間Nerve実行で`Scene+0xC0`自体がnullなら`0x511A10`で**0x80C178/0x80C1BCを呼ばず直接Deleteへ遷移する**。

したがって、**Wait Nerveを選んだこと＝必ず一定フレーム待機すること、ではない**。観察すべきイベントはNerve選択／入口／ready到達／worker起動であり、既存Yuzuで観測された約622.768msのreader解放→worker入口差を待機時間と同一視しない。[Y/I]

## 4.1 ready後の`state+0x34`は0/75のゲーム処理パラメータであり安全な猶予ではない [B/I]

通常`0x5101BC`の初期化経路では、条件次第で`w4=0`にする分岐と、`0x5102E8–0x5102F8`で`w4=0`または`75 (0x4B)`を選ぶ分岐がある。前者は複数のNerve/ゲーム状態を検査して`w4=0`へ進み、後者は`0x52B3FC`で`[context+0x20]+0x9FE`のbyteフラグを読み、そのbit0が0のとき`75`を選択する。

~~~asm
5102ec: bl 0x52b3fc
5102f0: tst w0,#1
5102f4: mov w8,#0x4b           ; 75
5102f8: csel w4,wzr,w8,ne     ; byte bit0 != 0: 0、それ以外: 75
...
5119b8: str w4,[state,#0x34]
...
511a34: ldr w1,[state,#0x34]  ; 中間Nerve ready後だけ参照
511a38: bl 0x9d0f5c
~~~

`0x9D0F5C`はScene null/`Scene+0xC0` nullなら何もせず、non-nullなら`0x9E2260`へtail branchする。後者は`+0x10`の関連一覧が存在すると`0x9EDA18`へ進み、複数要素に対する`0xA83868`（`0x9EDA8C/0x9EDABC`）を実行する。その下流の`0xA9615C→0xA9798C`へも**w1値は引き継がれる**。[B]

このことは、`75`が**中間Nerveでの待機フレーム数や、workerを遅らせるミリ秒値だと断定できない**ことを意味する。下流の実装全体から厳密な単位／意味は未同定。Observerがこの値を変えたり、`Quiescing`以降の純正ゲーム用処理を省略したりする設計はTAS非干渉条件と両立しない。[I]

診断は必要なら`state+0x34`を**値だけ**記録できるが、これをクールダウン時間やStage削除タイムアウトとして使用しない。[I]

## 5. G1bの費用最小な次の試験 [I]

- **修正すべき既存hookは変更なし**：Hakoniwa Prepare `0x511ABC`、Delete `0x511AEC`。新callbackのNerve ABI `(Nerve*,NerveKeeper*)`と`state=*(void**)keeper`を維持。trace-only、native terrain borrowなし、deleting destructor内のblock waitなし。
- 追加で必要なら`0x511B4C`の**初回通過だけ**を診断するが、既存2サイトの修正・Yuzu G1b再試験が先。全フレームの中間Nerveログで128件ringを再び上書きしない。
- `Quiescing`の後でも元ゲームは中間Nerve内で`Scene+0xC0`や関連オブジェクトに触れる。**Observerはその間、借用leaseを新規取得しないだけ**で、純正ゲームの状態変更やScene生存期間を制御しない。
- 以前からのpost-quiesce最初のmovement/rejectマーカー、readerのゼロ／thread順、trace dropped/overwrite、TAS OFF/ON対照を維持。中間待機の経過msだけでは安全判定しない。
- 全hookのイベント順序が確認でき、別thread・別破棄経路・個別parts寿命も解決するまでG2b/Native query/start/renderは未解禁。

## 6. オフライン再検証

~~~bash
python scripts/verify_observer_research.py /path/to/main-100
llvm-objdump -d --start-address=0x5101bc --stop-address=0x510350 text.o
llvm-objdump -d --start-address=0x5119a8 --stop-address=0x5119c4 text.o
llvm-objdump -d --start-address=0x5119f0 --stop-address=0x511a60 text.o
llvm-objdump -d --start-address=0x80c130 --stop-address=0x80c1dc text.o
~~~

新規ガードは代表命令と直接callsiteで構成。命令が一致しても実フレームでの全状態・同期・安全性の証明にはならない。

### 2026-11-02 続報：中間Nerveの対象はAudioDirectorと確定

[動的シンボル・Scene dtor連鎖監査](TAS_OBSERVER_CAMERA_AUDIO_FINALIZE_STOPALLSE_LIFETIME_AUDIT.md)で、上記の`Scene+0xC0`は**`al::AudioDirector`**と判明。`0x80C130/0x80C178/0x80C1BC`は実シンボルでそれぞれ`startFinalizeUnsafeModuleInParallelThread`／`updateFinalizeUnsafeModuleInParallelThread`／`isFinalizedUnsafeModuleInParallelThread`。内部`+0x68`はAudioEffectController、`+0x40`は音声finalize完了フラグ。`0x511A38→0x9D0F5C`の0/75は`al::stopAllSe(Scene const*, unsigned int)`へ伝播し、SePlayerGroupKeeper→SePlayer→SeRequest stop系へ至る。**75は音声停止制御の引数であり、Stage削除までの安全猶予ではない**。音声のfinished/readyはCollisionParts reader終了やActor側のvalidityを証明しない。
