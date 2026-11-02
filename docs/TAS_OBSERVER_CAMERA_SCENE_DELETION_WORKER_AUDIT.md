# 観賞用カメラ：ステージ削除スレッドと破棄順序の実命令確認

対象はユーザーが提供した SMO 1.0.0 `main-100`（SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`）。実NSOの静的解析であり、ゲームを実行した検証ではない。アドレスはこのビルドに限定する。

## 確認した通常経路

`HakoniwaStateDeleteScene` の生成時、`0x511874` は GOT `0x1e54e10` から `0x5118c4`（同クラスの `deleteScene`）を読み、functorに保存する。GOT `0x1e54e08` は `FunctorV0M` のvtable `0x1d97bc8` を指し、その呼出演算子は `0x511b54`。`0x5118a8` で `AsyncFunctorThread` を構築する。

`exeDeleteScene` の `0x511a7c` は条件付きでそのworkerの `start` を呼び、`AsyncFunctorThread::threadFunction` の `0xa2bbcc` は保存functorを呼び出す。functorの `0x511b54–0x511b6c` は保存先のメンバー関数へ分岐する。したがって、この経路には **`deleteScene` が別のworkerで呼ばれる**仕組みがある。ただし、すべての遷移でこの経路が通ることや他のスレッドとの完全な順序は証明していない。

`deleteScene` は `0x5118d4–0x5118e4` で対象Sceneのvptr `+0x10` を呼び、`0x5118e8` で自分のScene参照を消してから `0x5118f8` で `al::destroySceneHeap` に分岐する。`StageScene` のvtable `0x1d8bb70` ではprimary vptr `+0x10` が `0x4c85f8`、これは `StageScene` の削除デストラクタである。デストラクタは `0x4c8608` で本体を実行し、その後対象オブジェクトを解放する。`al::destroySceneHeap` は `0x9372b8` または `0x9372ec` から `MemorySystem::destroySceneHeap(0xa6b570)` に至り、Sceneヒープを破棄する。

つまり **ヒープ破棄直前だけを通知点にすると、Sceneデストラクタとオブジェクト解放は既に始まっている**。また `exePrepare` の `0x5119c8` はSequenceのScene参照を消すが、これは借用readerの停止・待機ではない。

## 通常Sequence更新内の順序

`HakoniwaSequence::update(0x50f030)`は`0x50f04c`で`al::Sequence::update(0x9f2060)`を呼ぶ。後者はbase `Sequence+0x78`の現在Sceneを取り、aliveなら`0x9f2098`で仮想`movement`を呼ぶ。`StageScene`の該当vtable slotは`al::Scene::movement(0x9ce604)`。この呼出しから戻って**後**、`0x9f20ac`でSequenceの`updateNerve`を呼ぶ。したがって、この通常経路に限ればscene movementと同一呼出し内のSequenceの状態更新は直列。

削除状態の`exePrepare(0x5119c4)`は、base `Sequence+0x78`をnull化する。一方、`HakoniwaSequence`が別に保持する`+0xb0`のScene参照は、`exeDestroy`が削除状態の完了を受けた後の`0x510348`でnull化される。LunaKitの`tryGetScene()`はbase側を使い、`tryGetScene(HakoniwaSequence*)`は派生側を使うため、両者を同じ失効タイミングだと仮定しない。

この順序は上述のYuzu観測と整合するが、**他のScene movementの呼出し、Sequence以外のreader、別スレッドで取得済みの参照、個々の地形の寿命を網羅するものではない**。base参照のnull化も、既に取得した生ポインタのreader終了待機ではない。`scripts/verify_observer_research.py`はこれらの主要命令とmovement slotを照合する。

## 他経路と設計上の制限

- `E3Sequence::deleteScene` の `0x50bb0c–0x50bb1c` もSceneの同じ仮想slotを呼び、`0x50bb60` から `al::destroySceneHeap` へ進む。通常経路の `HakoniwaStateDeleteScene::deleteScene` だけを監視すれば全破棄を覆えるとは言えない。
- 上記はmain NSOの直接命令・確認したvtableを対象とする。間接呼び出し、他のNSO、別のScene型、個々の動的地形のScene生存中の解放は網羅していない。
- 借用処理には、**新規利用の停止と、進行中の利用の完了をSceneデストラクタより前に保証する契約**が必要。世代番号やheap範囲検査だけでは不十分。排他のためにworkerを待たせる場合は、再入・同一スレッド待ち・ゲーム側が必要とするlockとの循環待ちを防ぐ必要がある。
- フック候補、全破棄経路の捕捉、workerとScene更新・描画の同期、実機/Yuzuでの動作は未検証。この資料を理由にデストラクタへのフックや待機処理を有効化しない。

## 再検証

`scripts/verify_observer_research.py build-hakkun/main-100` は完全なNSO・text・dataの識別後、上記の主要命令とvtable/GOTを照合する。命令一致は実行時の同期や安全性を保証しない。

## Yuzuでの観測（2026-11-02）

ユーザーがClaude作成のdiagnostic buildを使い、2回ステージ切替のtraceを収集した。Yuzuに配置されていたモジュールと当時のbuildのSHA-256はどちらも`26a1cdcd7682bf97ca2335849622f0def19db426c5f0cec63f5906182fc2bbc1`。ログ出力は両回とも`dropped 0, writers 0, stopped`だった。

| 試験 | 最後に記録されたmovement終了→削除開始 | movementのthread token | 削除とStageScene destructorのthread token |
| --- | --- | --- | --- |
| 1 | 約620.956 ms | `84004200` | `8400e200` |
| 2 | 約627.200 ms | `84004200` | `8400e200` |

この2回は**別スレッドで削除が始まり、記録対象の最後のmovementは先に終了**した。これは他の遷移・実機・全スケジュールで重なりが発生しない証明ではない。元の診断のmovement記録範囲は既存Hook内の`orig(scene)`の前後だけで、その前のTASやclone実験は含まない。またデストラクタ開始でtraceを止めるため、その後のイベントは記録しない。thread tokenはTLSの値であり、OSのthread IDではない。

以降の変更ではmovement記録範囲をHook全体へ広げ、フック対象のbuild ID・関数全体のhash・分岐距離を照合するようにした。その診断build（モジュールSHA-256 `e2cf2fcb14df593bd5700f4ed2bdc0f37f34a2188297c9a006f7108c3de6286d`）を使った3回目のYuzu試験でも、記録した最後のmovement終了から約625.053 ms後に別threadで削除が始まり、`dropped 0, writers 0, stopped`だった。ユーザーからゲームが動作していると報告を得た。その後、診断フック準備状態の共有をatomicに変更しており、この後続変更はYuzu未試験。実機も未試験。traceはゲーム進行を同期しないため、地形借用・衝突queryの安全性を証明しない。

traceバッファのホスト並列テストはASan/UBSanで通過。ThreadSanitizerも試したが、この環境では`unexpected memory mapping`でテスト開始前に停止したため、TSanによる競合検査は未実施。
