# TAS観賞用カメラ：バグ走査の依頼（Terra向け）

2026-11-03。基点 `0fb4080`（`feature/tas-observer-camera`、SMO 1.0.0）。

## 共通ルール

- **読むだけ**。コードの変更、コミット、ビルド成果物の配置、Yuzu実行はしない。
- 報告は日本語。1件ごとに「`ファイル:行`、重大度（高・中・低）、起きる条件、起きること、根拠」を書く。
  推測は推測と明記する。根拠のない一般論や好みの指摘は書かない。
- 最優先は **TASのずれ**（入力・カメラ・進行・乱数への影響）、次にクラッシュ・メモリ破壊、最後に表示の不具合。
- 前提：Opusの計画は `docs/TAS_OBSERVER_CAMERA_OPUS_PLAN.md`（§8の表が最新）。ゲーム関数のアドレスは
  `build-hakkun/research/OdysseyDecomp-data_file_list.yml`、逆アセンブルは
  `build-hakkun/research/disassemble_game_camera.py`（capstoneが必要）か `aarch64-linux-gnu-objdump`。

## 担当A：純正カメラの複製

`src/camera/ObserverCamera.cpp` の `updateNative`、`makeStartInfo`、`prepareNativeClone`、`prepareInterpole`、
`SharedCollisionScope`、`include/camera/ObserverCloneRegistry.h`、`ObserverPrivateView.h`、`ObserverPrivateClone.h`。

- ゲーム側の共有状態を書き換えたまま戻らない経路（早期return、`viewTarget1` の一時差し替え、衝突領域の退避・復元）。
- scene切替・cloneの失敗・上限32を超えた時に、古いポインタ（clone、`sInterpole`、前のticket）を使う経路。
- `CameraPoseUpdater::trySwitchCamera`(0x837a88) と `exeActive`(0x837f90) の再現が純正と違う点のうち、
  TASか表示に実害があるもの。
- `CameraInterpole` が前のposerを動かす経路（interpole+0x20）が、TAS側のposerやviewに触れないか。

## 担当B：描画・カリング・スレッド

`src/main.cpp`（`DrawMainHook`、`RunTasHookScene`、`ObserverProjectionOverride`）、
`ObserverCamera.cpp` の `prepareDraw`、`publishCullingView`、`sUpdateSubMeshHook`、
`include/camera/ObserverDrawMailbox.h`、`ObserverDrawCopy.h`。

- 描画中に差し替えたカメラ・Projectionが、例外的な経路（早期return、高速再生、2P、ポーズ、scene破棄）で戻らない可能性。
- `updateSubMesh` hook：calcViewが別スレッドで並列に走る場合の安全性、ModelCtrl+1040/+1056の差し替えが
  他の読み手に見える可能性、submeshの表示結果がゲーム進行に使われる経路の有無。
- scene更新スレッドと描画スレッドの間のデータ受け渡し（mailbox、atomic、double buffer）の競合。

## 担当C：TASまわりとLunaKit本体の変更

`src/smo-tas/STAS.cpp`（`.stas` だけの一覧）、`src/devgui/savedata/DevGuiSaveData.cpp`（保存の延期）、
`src/ghost/GhostManager.cpp`、`scripts/collect_observer_testb.sh`、`scripts/compare_tas_replays.py`、
`src/camera/ObserverCamera.cpp` の入力（`sampleObserverPhysicalInput`、メニュー表示中の操作）。

- 一覧の絞り込みで、選択中・記録中のスクリプトの指す位置がずれる、replayの名前と食い違う等。
- 保存の延期が無限に繰り返される、`mIsQueueSave` の状態が崩れる、別の場所で同じ1.5MB確保が残っている等。
- LunaKitHeap（10MB）が長いTASと記録で枯渇・断片化する他の経路。
- 観賞用カメラの物理入力がTASの入力（TAS controller）に混ざる経路。
