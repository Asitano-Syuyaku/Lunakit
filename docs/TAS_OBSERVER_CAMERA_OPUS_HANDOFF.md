# TAS観賞用カメラ：評価・計画向け引き継ぎ

2026-11-03。対象は `feature/tas-observer-camera`、SMO **1.0.0**、YuzuとSwitch実機。
この文書の基点は `37e2b99`。評価開始時にはリモートを確認し、その後の変更も読む。

**担当分担：Opusは独立した評価と実装計画のみを行う。コードや設定の実装、コミット、
push、ビルド、Yuzuへの配置は行わない。計画を受け取ったTerraが実装と検証を進める。**

## ユーザーが求めるもの

TAS再生中に、**実際の通常カメラの制約を守りながらマリオを追従する観賞用カメラ**を
物理コントローラーで操作したい。壁の裏に抜けるOrbit Playerではない。TASスクリプトの
カメラ操作、入力、ゲーム進行を変えないことが重要。特に、別カメラが先に遠方を表示する
ことで読み込み・カリングなどを変え、TASがずれる可能性をユーザーは懸念している。

ユーザーは過剰に細分化した診断と度重なるYuzu試験に不満を明示した。**リスクの大きさと
確率、修正費用を区別し、実際に使える試作品へ進む具体的な計画**を優先する。検証項目は
関連性のあるものをまとめ、既に成功したテストを理由なく繰り返さない。不要な作業領域は
作らない。仮説と実測を区別し、推測を証明済みと記載しない。

## 現状：機能はまだ使えない

- 未登録・未開始のFollowLimit clone、独立した入力holder、空の専用CollisionDirectorの
  構築は実装され、Yuzuで成功した。カメラの`start`、連続`movement`、ゲーム画面への
  観賞用表示、実ステージの壁判定は**未接続・未実装**。
- `ObserverArrowScratch`は専用の512件ringと同時利用・再入・容量のガードを持つ。
  それ自体は実stageの`CollisionParts`やKCLの寿命を管理しない。
- `ObserverSyntheticTriangleProbe`は自前の三角形に対するゲームの下位衝突判定を検証し、
  Yuzu `4dcf436`では命中2・不命中3がすべて成功した。
- `ObserverSyntheticKclProbe`は自前の1枚KCLと専用ringを使い、ゲームの
  `KCollisionServer::checkArrow`で命中・不命中・ゼロ方向・ring参照消去を検証する。
  Yuzu `37e2b99`のログでは順に実行され、`synthetic KCL result: status=0`だった。
  **nativeの専用ringへの書込みが自作データ上で動いた**ことを示すが、実stageの
  地形、フィルタ、表示、TASへの非干渉は検証していない。
- 同じ `37e2b99` 実行では、実行時の主cameraが未対応（preflight 9）で、clone生成は
  行われなかった。以前の `d4481cd` および `4dcf436` では、適合するcameraで
  `collision=0; empty arrow=0; clone=0; input=0; camera=0; collider=0; primary unchanged=1; prepared=1`。
- 同じTASスクリプトの複数回実行で、ログに残った終盤8フレームの主camera値は一致。
  初期状態と全frame、observer ON/OFF、物理・RNGなどの一致は未検証。

## 確認済みの主な制約と、評価してほしい判断

1. **壁判定**：ゲームの`CollisionParts::checkStrikeArrow`は複数の衝突形状が使う固定
   ringを参照する。clone専用Directorだけでは分離できない。下位の`checkArrow`に専用
   ringを渡せることはsynthetic KCLで実測済みだが、world/local変換、候補収集、
   CameraMoveLimitやtriangle filterの意味、可動地形を組み合わせる必要がある。
2. **参照寿命**：候補・hitには元の`CollisionParts`、KCollisionServer、KCL/属性、Actorへの
   生参照が含まれる。Stage破棄が別threadへ進む経路があり、現行の診断leaseは
   新規readerを拒否しても既存readerの終了待ちを保証しない。安全な短期参照、同期点、
   深いsnapshotなどを比較し、実用的な実装順と必要な根拠を示してほしい。
3. **カメラ本体**：private cloneの開始にはprivate `CameraViewInfo`と`CameraStartInfo`、
   target、入力ルーティング、movement、poser状態の処理が必要。`FollowLimit`以外や
   2D、レール、水中、デモ等は対象範囲・段階を明示する。現在のpreflightは通常cameraが
   `制限付きフォロー`の時だけcloneを許可する。
4. **表示とTAS**：viewをゲームへvalid登録すると通常のカリング結果が変わり得る。
   `StageScene::drawMain`内部の一時Camera/Projectionを使う単一描画が候補だが、GPU
   occlusionからCPU/effectへのfeedbackや描画時の参照寿命は別に評価する。机上の可能性と
   実際に観測されたずれを区別し、操作可能な試作品と検証の順序を決めてほしい。

**評価依頼**：既存実装・最近の調査を独立に確認し、不要に厳しすぎる停止条件や、
逆に見落としている実害のある問題を指摘する。そのうえで、実用的な最小試作品から
ユーザーの目標までの実装計画を作る。問題をtier分けする場合、理論上は起こり得ても
確率が極めて低く修正費用が大きいものは最下位に置く。テストは関連項目をまとめ、
各回で何が判定できるか明記する。**評価・計画を先に提示し、既存方針を無条件に追認しない。**

## 入口・作業環境

- 最新状況と詳しい根拠: `docs/TAS_OBSERVER_CAMERA_CURRENT_STATUS_2026-11-01.md`。
  先頭の追記が新しく、下方には古い時点の記述も残る。
- KCL、holder、Yuzu観測: `docs/TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md` §6–15。
- camera clone: `include/camera/ObserverPrivateClone.h`、`ObserverPrivateScene.h`、
  `ObserverCameraPreflight.h`、`src/devgui/windows/WindowTASTools.cpp`。
- collision: `include/camera/ObserverArrowScratch.h`、`ObserverSyntheticKclProbe.h`、
  `ObserverCollisionCandidateCollector.h`、`ObserverCameraPartsFilter.h`。
- 描画候補: `docs/TAS_OBSERVER_CAMERA_SINGLE_PASS_RENDER_OVERRIDE_GATE.md`、
  `ObserverDrawCopy.h`、`ObserverDrawMailbox.h`、`ObserverDrawSite.h`。
- 入力: `ObserverPhysicalInput.h`、`ObserverCameraInput.h`。scene更新と物理入力の更新は
  別のタイミングであり、実際のthreadとTAS controllerとの分離を要確認。
- ビルド: `cmake --build build-hakkun -j8`。ゲーム本体 `build-hakkun/main-100` は
  1.0.0 build ID `3ca12dfaaf9c82da064d1698df79cda1`。
- ユーザーが許可したYuzu test MODは
  `$YUZU_DATA_DIR/load/0100000000010000/test/exefs/subsdk4`。
  ログは同ユーザーの `AppData/Roaming/yuzu/log/yuzu_log.txt`。
- 作業前からある `m sys`、`?? temp/`、`?? tests/test_freecam_isolation.py` はユーザー側の
  既存変更。勝手に削除・復元・コミットしない。
