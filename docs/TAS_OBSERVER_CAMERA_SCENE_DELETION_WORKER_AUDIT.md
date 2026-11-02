# 観賞用カメラ：ステージ削除スレッドと破棄順序の実命令確認

対象はユーザーが提供した SMO 1.0.0 `main-100`（SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`）。実NSOの静的解析であり、ゲームを実行した検証ではない。アドレスはこのビルドに限定する。

## 確認した通常経路

`HakoniwaStateDeleteScene` の生成時、`0x511874` は GOT `0x1e54e10` から `0x5118c4`（同クラスの `deleteScene`）を読み、functorに保存する。GOT `0x1e54e08` は `FunctorV0M` のvtable `0x1d97bc8` を指し、その呼出演算子は `0x511b54`。`0x5118a8` で `AsyncFunctorThread` を構築する。

`exeDeleteScene` の `0x511a7c` は条件付きでそのworkerの `start` を呼び、`AsyncFunctorThread::threadFunction` の `0xa2bbcc` は保存functorを呼び出す。functorの `0x511b54–0x511b6c` は保存先のメンバー関数へ分岐する。したがって、この経路には **`deleteScene` が別のworkerで呼ばれる**仕組みがある。ただし、すべての遷移でこの経路が通ることや他のスレッドとの完全な順序は証明していない。

`deleteScene` は `0x5118d4–0x5118e4` で対象Sceneのvptr `+0x10` を呼び、`0x5118e8` で自分のScene参照を消してから `0x5118f8` で `al::destroySceneHeap` に分岐する。`StageScene` のvtable `0x1d8bb70` ではprimary vptr `+0x10` が `0x4c85f8`、これは `StageScene` の削除デストラクタである。デストラクタは `0x4c8608` で本体を実行し、その後対象オブジェクトを解放する。`al::destroySceneHeap` は `0x9372b8` または `0x9372ec` から `MemorySystem::destroySceneHeap(0xa6b570)` に至り、Sceneヒープを破棄する。

つまり **ヒープ破棄直前だけを通知点にすると、Sceneデストラクタとオブジェクト解放は既に始まっている**。また `exePrepare` の `0x5119c8` はSequenceのScene参照を消すが、これは借用readerの停止・待機ではない。

## 他経路と設計上の制限

- `E3Sequence::deleteScene` の `0x50bb0c–0x50bb1c` もSceneの同じ仮想slotを呼び、`0x50bb60` から `al::destroySceneHeap` へ進む。通常経路の `HakoniwaStateDeleteScene::deleteScene` だけを監視すれば全破棄を覆えるとは言えない。
- 上記はmain NSOの直接命令・確認したvtableを対象とする。間接呼び出し、他のNSO、別のScene型、個々の動的地形のScene生存中の解放は網羅していない。
- 借用処理には、**新規利用の停止と、進行中の利用の完了をSceneデストラクタより前に保証する契約**が必要。世代番号やheap範囲検査だけでは不十分。排他のためにworkerを待たせる場合は、再入・同一スレッド待ち・ゲーム側が必要とするlockとの循環待ちを防ぐ必要がある。
- フック候補、全破棄経路の捕捉、workerとScene更新・描画の同期、実機/Yuzuでの動作は未検証。この資料を理由にデストラクタへのフックや待機処理を有効化しない。

## 再検証

`scripts/verify_observer_research.py build-hakkun/main-100` は完全なNSO・text・dataの識別後、上記の主要命令とvtable/GOTを照合する。命令一致は実行時の同期や安全性を保証しない。
