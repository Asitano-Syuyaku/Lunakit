# TAS観賞用カメラ — 止まった（クリップされた）アクターを、ゲームの判定を変えずに描く

調査日: 2026-12-12。対象: SMO 1.0.0（`main-100`）と 1.3.0（`main`）、LunaKit `port/smo130`。根拠は NSO の命令（手元の展開イメージ）と Ghidra の逆コンパイル・参照元（1.0.0、`port130/ghidra/obs_draw100.c`、`obs_draw_xrefs100.tsv`）。**実機では未確認。**

## 要望

- ゲームのカメラ（マリオの視界）の外にあるものが、ObserverCamera から見ても消える。見えるようにしたい。
- ただし、カメラに映っているかどうかで TAS の動きが変わってはいけない（ObserverCamera に敵が映っても、本来のゲームのカメラに映るまでは敵は動き出さない）。

## 消える仕組み（1.0.0 で確認）

`al::LiveActor::startClipped`（1.0.0 `0x90da68`、336 バイト）は、次を呼ぶ。

| 呼ぶもの | 影響 |
| --- | --- |
| `ModelKeeper::hide` → `ModelCtrl::hide` | **何もしない**（`ModelCtrl::hide` は `ret` だけ） |
| `HitSensorKeeper::invalidateBySystem`、`AudioKeeper::startClipped`、`EffectKeeper::offCalcAndDraw`、`ShadowKeeper::hide`、`ScreenPointKeeper::invalidateBySystem`、`ActorPrePassLightKeeper::hideModel`、`ActorOcclusionKeeper::hideModel` | 当たり判定、音、エフェクト、影、光、遮蔽の判定を止める |
| `alActorSystemFunction::removeFromExecutorMovement` | 動きの処理から外す（**ゲームの判定。変えない**） |
| `alActorSystemFunction::removeFromExecutorDraw`（`0x90db6c` の `bl`） | **描画の一覧から外す。消える原因はこれ** |
| `setNeedSetBaseMtxAndCalcAnimFlag` | 位置とアニメーションの計算を止める |

`removeFromExecutorDraw` は `ExecuteRequestKeeper::request(actor, 3)` で「外す」を予約するだけで、あとで `executeRequestActorDrawAllOff` が、アクターの実行の情報（`actor+0x58`）の描画の担当（`+0x30` 個、`+0x38` 配列）ごとに、仮想関数 `+0x30`（`ModelDrawerBase::removeModel`）を呼ぶ。描画の担当は、モデルの一覧（`+0x40`）の先頭から `+0x3c` 個だけを描き、外すときは有効な範囲の外へ入れ替えて数を減らすだけ（モデルは一覧に残る）。`addModelToTable` は、すでに有効な範囲にあるモデルを足そうとすると何もしない。

## ゲームの進行が描画の一覧を読んでいないこと

- `ModelDrawerBase::addModel`／`removeModel` を呼んでいるのは、描画の担当（`ModelDrawerDeferred`、`ModelDrawerForward`、`ModelDrawerStaticDepthShadow`、`ModelDrawerWorldAo` など）だけ。敵や仕掛けのコードからの参照はない（`obs_draw_xrefs100.tsv`）。
- ゲームの進行が大量に読む「隠れている」印 `al::isHideModel`（`LiveActorFlag +5`、92 か所）は、`startClipped` では書き換わらない。今回の方針でも触らない。
- 注意：描画の一覧に残ったモデルは、描画バッファの更新（`ModelDrawBufferUpdater`、別スレッド）と `calcView` の対象になり続ける。`calcView` は GPU の遮蔽の結果からモデルの表示の印を書き換える（[calcView の監査](TAS_OBSERVER_CAMERA_MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT.md)）。止まったアクターの遮蔽の判定（`ActorOcclusionKeeper`）とエフェクトは止まったままなので、ゲームの進行への影響は見つかっていないが、実機で TAS の比較をして確かめる。

## 方針

**止まるときの「描画の一覧から外す」1か所だけを、ObserverCamera を使っている間は飛ばす。** それ以外（動きの処理から外す、当たり判定・音・エフェクト・影・光・遮蔽を止める、位置とアニメーションの計算を止める）は今までどおり。止まった敵は止まったときの姿勢のまま描かれ、ゲームの判定は変わらない。

| | 1.0.0 | 1.3.0 |
| --- | --- | --- |
| `startClipped` | `0x90da68` | `0x67f7d0`（呼び出しと読み出しの並びが 1.0.0 と 97% 一致） |
| 書き換える `bl`（描画の一覧から外す） | `0x90db6c`（`bl 0x893a84`） | `0x67f8d4`（`bl 0x610920`） |
| `removeFromExecutorDraw` | `0x893a84` | `0x610920`（`ExecuteRequestKeeper::request` `0x60ea70` を引数 3 で呼ぶ） |
| `ExecuteRequestKeeper::request` | `0x892070` | `0x60ea70` |

前後の命令（描画の担当が 1 つ以上いるときだけ外す）は両版で同じ形。

### 作り

1. 上の `bl` を、LunaKit の関数を呼ぶ `bl` に書き換える（元の命令を確かめてから書く。`compat::PatchSites` と同じやり方）。
2. その関数は、ObserverCamera が有効なときは何もせず（描画の一覧に残す）、そのアクターを記録する。有効でないときは、元の `removeFromExecutorDraw` を呼ぶ。
3. 記録したアクターについて、次のときに元の `removeFromExecutorDraw` を呼んで、ゲームの元の状態に戻す。
   - ObserverCamera を切ったとき（まだ止まったままで、生きていて、隠されていないアクター）
   - シーンが終わるとき（記録を捨てる）
4. 止まったアクターが動き出したとき（`endClipped`）は、記録から外すだけ（`endClipped` の `addToExecutorDraw` は、すでに一覧にあるので何もしない）。アクターが死んだとき・隠されたとき（`makeActorDead`、`hideModel`）は、ゲームが自分で外すので、記録から外すだけ。
5. 記録の数には上限を設け、あふれたら、それ以上は元どおり外す（落ちないことを優先）。

### 決まっていないこと・実機で確かめること

- 最初から止まっていたアクター（シーンの始まりで一度も動かずに止まったもの）が、どんな姿勢で描かれるか。
- 描画の量が増えることでの、フレームの重さ（ObserverCamera を使っている間だけ）。
- **TAS の動きが変わらないこと**：同じ TAS を ObserverCamera を切った状態と入れた状態で流し、毎フレームのプレイヤーの位置・速さ、乱数、シーンの Nerve を比べる（`docs/NEXT_TAS_REWIND_AND_OPTIMIZE.md` の 3）。

## 演出中の操作（実装済み、`f683903`）

演出中（`rs::isActiveDemo`）に ObserverCamera が入力を捨てていた1行を外した。動かすのは ObserverCamera 専用に複製したカメラだけなので、演出と TAS は変わらない。ObserverCamera の視界がまだない演出（ステージの始まりなど）は、今までどおり TAS のカメラを映す。
