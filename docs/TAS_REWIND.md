# TAS のシーン別巻き戻し

2026-12-12 に利用者の判断で、プレイヤーだけを戻す `Quick Rewind` とその記録機能を削除した。以下はシーンを読み直す `Rewind` の仕様。

## 保存と復元の順序

1. `StageScene::init` からの `GameDataHolder::startStage` 呼び出しで、引数のステージ名とシナリオ、入場時の要求・初訪問状態を控える。呼び出し後の実効 ID も記録する。ステージの途中で TAS を開始する場合にも使えるよう、現在のシーンの入口情報は固定領域に残す。
2. `Scene::endInit` は新しいシーンを通知する。実際にそのシーンが動く直前、または即時開始・保留開始の最初の入力を処理する直前に、`mCurFrame + 1` をキーとして保存する。入力を消費する前のカーソル、次のコマンド時刻、左右の入力とモーション、速度と区間名、乱数 4 語を含む。区間名が参照するスクリプトは同じものを保持する。
3. セーブはゲームの `tryWriteByByaml` で作り、`RamWriteStream` に詰める。書き出す間だけ `ImGuiHeap` の空きに 2 MiB の `FrameHeap` を作る。`LunaKitHeap` に置く履歴は状態込みで最大 2 MiB。割り当て時はさらに 64 KiB の余裕を確認する。履歴の容量不足時はフレーム 0 を残し、古い順に解放する。`endScript` で全履歴を破棄する。通常再生では保留フラグの確認とシーン開始通知の確認を同じ 1 バイトにまとめている。
4. 目標以下で最新の記録を選び、同じプレイ中のファイル、保存終了、BYAML を確認する。ネイティブのポーズや SkipDemo は既存のリロード判定で拒否する。LunaKit のステージ停止中は解除後まで待つ。リロードを受理してから再生を止める。
5. `exeDestroy` の最初の国間移動判定で旧ステージの資源を破棄する経路を選ぶ。シーン削除の完了後、次の判定でファイル・保存状態を再確認し、プレイ中の 1 ファイルだけを初期化して BYAML を読み、同じスロットを再選択する。通常の変更は `ChangeStageInfo` に配置 ID とワイプも渡す。飛行は `tryChangeNextStageWithDemoWorldWarp` を通し、前後の国、初訪問、`HomeStatus`、飛行済みの印、会話と Tips を補う。
6. 再入場中は別シーンが動いてもスクリプトを進めない。新しい StageScene の最初の移動で入口を照合し、入力・カーソル・乱数を戻す。目標の入力をゲームが処理した直後に停止する。`End All` は復元待ちと早送りを取り消す。受理済みのシーン破棄や適用済みのセーブ状態は取り消せない。

## 両版の根拠

数値は 16 進。関数と呼び出し位置は main の先頭から、フィールドはオブジェクトの先頭からのオフセット。1.0.0 は RedStar の動的シンボル、1.3.0 は smop3 の `ResetStageSave.cpp`、`ObserveSave.cpp`、`docs/re/reset_stage_*.md` と port130 の抽出イメージを照合した。`tests/test_tas_checkpoint_images.py` は両イメージがある環境で巻き戻し用の 10 シンボルの先頭命令、3 つの BL の行き先、入場時の分岐、書き出し用のサイズ定数とキーを検査する。

| 項目 | 1.0.0 | 1.3.0 |
| --- | --- | --- |
| StageScene の startStage 呼び出し → GameDataHolder | 4c88a4 → 52f8c0 | 46ea78 → 4db250 |
| StageScene::init 先頭 | 4c861c | 46e7a0 |
| GameDataHolder の作業ヒープサイズ指定（2 MiB） | 52d2e4 | 4d8a44 |
| IsPlayDemoOpening 読み出し → addBool 呼び出し | 527610 → 527620 | 4d24ac → 4d24bc |
| GameDataHolder のプレイ中ファイル / 予約ファイル / 変更中 | 20 / 28 / 49 | 20 / 28 / 49 |
| GameDataFile の現在ステージ / 開始 ID / 保存用開始 ID | 328 / 30 / c8 | 328 / 30 / c8 |
| 再開地点 / 中間地点 / getPlayerStartId | 908 / 1f8 / 51e364 | 950 / 1f8 / 4c90b0 |
| シナリオ配列 / 配置番号 / 上書き番号 / ChangeStageInfo ポインタ | 7d8 / a24 / a28 / a30 | 7e0 / a6c / a70 / a78 |
| GameProgressData / 現在の国 / 飛行要求 / 次の国 / 前の国 | 6a8 / 9f0 / 9f8 / 810 / 814 | 6a0 / a38 / a40 / 81c / 820 |
| StartedObj / 飛行済み / WorldWarpTalkData | 5c0 / 691 / 698 | 5c0 / 689 / 690 |
| writeToStream → tryWriteByByaml | 521118 → 526ae0 | 4cc300 → 4d1960 |
| readFromStream → initializeData / tryReadByamlData | 521074 → 5184a0 / 518f28 | 4cc290 → 4c2ef0 / 4c3bf0 |
| exeDestroy の資源判定 / 削除完了後の判定 | 5101e0 / 510474 | 4b6094 / 4b62c8 |
| GlobalRandom の GOT 参照 | 1e5b258 | 136aad8 |
| Controller::calc → updateDerivativeParams_ | 770bb0 → 771150 | 964fc0 → 9655a0 |

`tryGetRestartPointIdString` は再開地点、中間地点の順に探し、空ならステージ側が開始 ID を使う。保存用 ID だけではこの判定を再現できない。`ChangeStageInfo` の配置 ID は +130、ワイプは +1d8。滝の国の電線なら実際の要求から `obj711` と `WipeCircle` を取り出す。個別の国名や配置 ID は固定していない。

## 取得に失敗していた理由

`deee396` は親の `LunaKitHeap` に 2 MiB + 4096 バイトの連続空きを要求していた。両版とも親の 10 MiB のうち 8 MiB は起動時に子の `ImGuiHeap` に確保済み。ほかの割り当てを無視しても上限は 2,097,152 バイトで、必要な 2,101,248 バイトに届かない。旧ログだけでは、これより前の条件でも失敗したかは判別できない。

両版の `StageScene::init` は途中の分岐をたどってもフック位置の `startStage` を通る。この初期化を通るリロードやワープも同じ。両版の `tryWriteByByaml` はファイルの +5f8 の値を `IsPlayDemoOpening` として書く。true のデータはゲームが読み込み時に初期化するため、保存対象から外す。

smop3 の `docs/re/reset_stage_save_load_130.md` にはパック後の実例として 0x22d9c バイトがある。書き出し中はノードや文字列も保持するため、作業領域はゲームと同じ 2 MiB とした。オートセーブの領域は共有しない。子ヒープの連続空きが足りないときは取得を見送り、必要量と最大連続空きを記録する。成功・失敗ともに描画前に作業領域を解放する。

## 早送りと制約

従来は `HakoniwaSequence::update` だけを反復していた。STAS はシーン移動ごとに入力を書き、`al::isPadTrigger` はトリガービットを読む。一方、方向・長押し・リピート・アドオンの更新は外側の ControllerMgr にある。追加更新の直前に TAS が所有する各パッドの仮想 `calc` を 1 回呼び、実機のサンプルは既存のフックで抑止する。1 倍ではゲーム側の 1 回だけで、早送り用の時間判定も実行しない。ボタン解放は既存スクリプトに合わせ、全倍率で `mPadRelease = buttons & mPrevButtons[c.player]` を維持する。

通常の Play が継続する場合に限り、巻き戻しは表示ごとに約 14 ms を目安に更新する。通常の倍速は指定倍率を使う。デモ、遷移、ポーズ、入力機器不足、移動のない更新などでは追加更新を止める。ゲームの drawMain は画面キャプチャやカメラ描画を通り、シーケンスの描画には GUI 更新もある。描画の完全省略が安全という根拠が得られず、表示ごとに通常描画を 1 回残した。追加更新からの drawMain 再呼び出しは行わない。

BYAML はゲーム内のセーブ範囲を戻す。ディスクへの直接の読み書きは行わないが、復元後の通常オートセーブは有効。進行中のアクター、物理、シーン初期化中に消費した乱数、マップ・飛行の途中位置、スキップやワイプ、セーブ対象外の一時状態は一致を保証できない。飛行前の会話履歴は通常の exeDestroy を通ったときだけ取得できる。シーン途中の開始では `mid-scene start, best effort` を記録する。別スロット、保存処理中、空のセーブ、有効な記録がない実行中の TAS は復元を拒否する。

## 1 倍再生の処理

`7df4670` と `deee396` の差分、両版のコードとホストテストで確認した範囲を示す。フレーム落ちの主因と各処理の所要時間は未測定。

| 処理 | 通常再生での動作と削減量 |
| --- | --- |
| `RunTasHook`、`DrawMainHook` | `deee396` でも 1 倍では追加更新、時間予算の計算、追加のパッド更新は 0 回。描画回数も同じ。 |
| `RunTasHookScene`、`runTas` | 1 movement ごとの RTTI 名の復号とメモリ確保・解放を省略。停止フレーム未指定時は `isRunning()` を 1 回省略。開始通知の有無は 1 バイトの relaxed load で判定し、通知時に acquire で読む。 |
| `prepareFrame`、`exeUpdate`、`finishFrame` | モーション解除と終了の判定を維持。コマンドごとのヒープ切り替えを 2 組省略。ボタン走査は 64 から 16 ビットに絞り、2P の参加判定はループ外で 1 回行う。 |
| 入力フック、`WindowStagePause` | TAS 所有入力では元の取得処理を呼ばず、ほかは 1 回呼ぶ。加速度・ジャイロは戻り値を保つ。ポーズ側の所有判定は入力バッファ有効時のみ。 |
| チェックポイント、乱数 | `startStage` は入場時、`exeDestroy` の 2 か所はシーン破棄時。通常ビルドでの乱数の保存・復元は取得・再開時のみ。 |
| ファイル監視、録画 | スクリプト保持中の監視上限は 1 描画あたり 8 から 2 ステップ。待機中は巡回処理を省略。ゴースト録画併用時のデバッグ出力を最大 8 行／フレーム削除。どちらも `7df4670` 以前からの処理。 |

## ログと負荷の切り分け

- 取得失敗は 1 回につき 1 行の `TAS checkpoint failed frame=%u reason=%s`。入口を記録できなかった場合は `no-startStage`、ステージ名が違えば `stage-mismatch entry=%s live=%s`。
- メモリ関連は `scratch-space need=%u max=%zu`、`scratch-create`、`history-alloc bytes=%zu max=%zu`。サイズの単位はバイト。
- 書き出し関連は `byaml-write`、`pack-size`、`stream-size`、`byaml-root`、`byaml-opening-key`、`opening-save`。パッド関連は `no-pad1`、`no-pad2`、`shared-pad`。
- 選択時の `Rewind: select failed target=%u reason=no-checkpoint` は候補なし、`reason=save-busy` は保存中。以降の失敗は `Rewind: reload failed`、`Rewind: restore failed`、`Rewind: resume failed` で区別する。
- `build-prof` は 120 描画ごとに `[LK] draw=%u %s ticks/frame avg=%llu max=%llu` を出す。集計は子処理を含み、合計が 0 の項目は出ない。120 描画すべてが通常の 1 倍再生なら `runTasUpdates`、`STAS_advanceControllers` は出ない。`STAS_resolvePendingStart` と `STAS_captureCheckpoint` は開始・遷移時、`WindowTAS_fileMonitor` はファイル監視が動いたときに注目する。

## Yuzu での確認

- セーブの複製を使い、両版で起動を確認する。1.3.0 の boot.log では `TAS checkpoint hooks installed` を確認する。
- 滝の国のロード中に開始し、ログの `TAS checkpoint frame=0` に `first=1` があることを確認する。ムーンとコインを取って出航中に `-1 s` を押す。`Rewind: checkpoint=` と `Rewind: resume` の入口、シナリオ、電線の場合は配置 ID を照合する。フレーム 0 にも戻し、所持数、取得フラグ、出航前の状態を確認する。デモ途中からの開始も別に試す。
- サブエリアと他国へ移動し、各記録の直前・同じフレーム・直後を指定する。直前は前の記録、同じフレーム以降は新しい記録が選ばれ、目標で停止することを確認する。飛行、雲・失われた国・奪われし国の到着演出、ObserverCamera の有無も比較する。
- ネイティブポーズ・SkipDemo 中の拒否、ステージ停止からの巻き戻し、ロード中と早送り中の `End All` を確認する。
- `build-det` で同じ版、同じ開始状態と乱数、同じスクリプトを 1 倍と 10 倍で最後まで走らせる。1 フレーム押下、連打、長押し、左右スティック、モーション、2P を含める。各回の `sd:/LunaKit/tas-determinism.log` は次の実行前に別名で保存し、`python3 tools/compare_tas_determinism.py 1x.log 10x.log` を実行する。入力 2 人分、位置・速度、乱数 4 語、シーンの Nerve が各行で一致することを確認する。トレースは StageScene のみ。検証ビルドは毎フレーム書き出すため、速度測定には通常ビルドを使う。
