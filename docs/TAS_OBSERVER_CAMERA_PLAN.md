# TAS実行中の観賞用カメラ：実装計画

## 目的

TASの実行中、スクリプトによるカメラ操作とゲームの進行を維持しながら、表示用カメラを手動で操作できるようにする。表示用カメラはマリオを追従し、壁やステージごとの制限など、通常のカメラに適用される制約をできる限りゲーム本来の処理で守る。

既存の Freecam の Orbit Player は壁などを考慮していないため、この機能の完成形とはしない。通常の制限を再現できない場面が判明した場合は、対応済みとみなさず、実機での挙動とともに記録する。

## 確認済みの現状

- `src/devgui/windows/WindowFreecam.cpp` は描画時にカメラの姿勢と投影設定を一時的に差し替え、描画後に戻している。Orbit Player はプレイヤー位置を追うが、通常カメラの衝突判定や場所ごとの制限は使っていない。
- `src/devgui/windows/WindowTASTools.cpp` の `getPlayerViewMtxHook` は、Absolute Joystick が無効な場合、プレイヤーのビュー行列を返す。ゲーム側のカメラへの変更は、移動入力の解釈やTAS結果に影響しうる。
- `CameraDirector`、`CameraPoseUpdater` や `CameraPoserFollowLimit` の宣言には、ビュー別入力や追従カメラに関連する機能がある。ただし、独立したカメラ状態を安全に追加・更新できることは確認できていない。

## 目標の動作

1. TAS用カメラはスクリプトの入力で通常どおり更新し、移動方向の計算を含むゲーム進行に使う。
2. 別の観賞用カメラ状態を用意し、手動入力で向きを操作しながらマリオを追従する。操作方法や入力デバイスの割り当ては、TAS入力との分離を検証したうえで決める。
3. 壁の衝突、角度・距離の制限、ステージ固有のカメラ切り替えなどについて、可能な限りゲーム本来の処理・設定を使用する。単純な壁へのレイ判定だけで通常カメラを再現したとは扱わない。
4. 有効時は観賞用カメラの結果を表示に使い、無効時はTAS用カメラの表示に戻す。シーン切り替え、プレイヤー消失、TAS開始・停止時も安全に初期化・終了する。

## 実装前の調査と判断

- ゲームが複数ビューをどう初期化し、カメラの対象・入力・切り替え・補間・衝突判定をどう管理するか調べる。`CameraDirector` のビュー別入力の存在だけをもって、二重化が可能とは判断しない。
- 同じステージ情報とマリオを参照しつつ、TAS用と共有してはいけない可変状態を洗い出す。カメラ切り替え、演出、キャプチャー、水中、2Dエリア等も対象とする。
- 既存処理を独立して再利用できるか、小さな検証で確認する。共有状態を破壊する場合は設計を見直し、通常の制約を再現できないまま機能を完成扱いにしない。
- 描画だけの差し替えで必要な表示に反映されるか調べる。描画前に行われるカリング、エフェクトや画面依存処理などが本来のカメラを参照する可能性があるため、描画フックだけで完全に隔離できると仮定しない。
- 利用するゲーム側関数のシンボルと対応バージョンを確認する。未検証の新しい必須シンボルを導入し、機能を使っていなくても起動できなくなることを避ける。

## 実装手順案

1. 通常カメラの生成・更新・入力・衝突・カメラ切り替えの経路を調査し、独立した状態を持たせられる方式を決める。
2. 選んだ方式で観賞用カメラを初期化・更新・破棄する。ゲーム側のカメラ、TAS入力、プレイヤー向けビュー行列を変更しないよう境界を設ける。
3. 手動入力と有効／無効操作を追加する。操作中の入力がTASに混入しないことを確認する。
4. 描画への適用と復元、シーン遷移時の後片付け、既存 Freecam との同時使用時の優先順位を実装する。
5. 以下の比較テストを行い、確認できた制限と未対応の場面を記録する。

## 検証項目

- 同じTASを機能オフ、オンで無操作、オンでカメラ操作の3通りで実行し、フレームごとのプレイヤー位置・姿勢、入力、TAS側カメラなどを比較する。Absolute Joystick のオン／オフ両方で確認する。
- スクリプトのカメラ操作中もTAS側カメラが同じように動き、観賞用の操作がスクリプトや実行結果を変えないことを確認する。
- 壁際、狭い場所、崖、移動する障害物、天井の低い場所で、通常カメラと比較しながら壁抜けや異常な位置移動がないことを確認する。
- カメラ制限のあるエリア、2D、水中、キャプチャー、イベントやデモ、シーン遷移、死亡・復帰、TAS停止・再開を確認する。観賞用の操作を受け付けない場面の扱いも確認する。
- 起動直後、機能オフ、機能の切り替え、既存 Freecam との切り替えでクラッシュや表示異常がないことを確認する。カリングやエフェクトの欠落にも注意する。
- 自動テストとビルドに加え、実機または実行環境で検証する。ビルド成功のみでカメラの制約やTASの再現性を保証しない。

### 既存リプレイによる比較

同じ初期状態・TASでリプレイを記録し、機能オフの結果を別名で退避してから、機能オンの結果と比較する。リプレイは `sd:/smo/tas/replay` にスクリプト名で保存され、同じ名前の記録は上書きされるため、先にコピーが必要。

```sh
python3 scripts/compare_tas_replays.py baseline.replay candidate.replay
```

記録済みのプレイヤーと帽子の位置・姿勢、アニメーションなどをバイト単位で比較し、差のある記録フレームの先頭5件と全件数を出す。フレーム番号は記録内の0始まりの添字。終了コードは一致 `0`、差あり `1`、ファイル不正などのエラー `2`。この形式はバージョン情報を持たないため、現行の `ReplayFrame` と異なる形式には使用できない。

リプレイにはカメラ、入力、すべてのゲーム内部状態は含まれない。一致してもTASの完全な再現性の証明にはならず、別途それらの比較と実機での検証が必要。レイアウトの検証用に `tests/replay_frame_layout.cpp` がある。

### 調査メモ

- `CameraPoseUpdater::trySwitchCamera` は選択された `CameraTicket` の `CameraPoser` にビュー情報を設定し、`appear` を呼ぶ。`exeActive` はその poser の `movement` を呼んで姿勢を計算する。updater だけを複製して同じ ticket / poser を共有すると、同じ可変状態を更新することになる。参照：[OdysseyDecomp の CameraPoseUpdater.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp)。
- `CameraPoser` は入力・追従対象・衝突・エリア情報への参照に加え、補間や角度制御などの状態を持つ。単純なメモリコピーではポインタ先が共有されるため、独立動作の根拠にならない。参照：[CameraPoser.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.cpp) と `lib/OdysseyHeaders/al/Library/Camera/CameraPoser.h`。
- 手元の OdysseyDecomp 関数一覧では `CameraDirector`、`CameraSwitcher`、`CameraPoserFollowLimit` の主要な生成・更新処理が未解析。既存ビューの数と初期化方法、チケットとステージ固有パラメータの独立生成、入力と切り替え要求の分離が次の調査対象。
- `SimpleCameraInput` は右スティック、L/Rの押下、ZL/ZRの長押しを通常カメラに渡す。既存の `InputHelper` は物理コントローラーの状態を描画時に取得するが、TASの高速再生時には1回の描画に対してゲーム更新が複数回走る。押下イベントを複数更新で繰り返さず、更新の間に取得した押下も取りこぼさない必要がある。
- `CameraResourceHolder::tryFindParamResource` はチケットIDと種別からステージのカメラ設定を探せる可能性がある。実際に別 poser に正しく適用する方法、および配置情報の再取得は未確認。参照：[CameraResourceHolder.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraResourceHolder.cpp)。
- `CameraTargetHolder::update` は対象の `update()` を呼ぶ。観賞用の更新で既存 target holder をそのまま二重更新すると副作用が起こりうる。マリオを参照することと target オブジェクトを再更新することを区別して検証する。参照：[CameraTargetHolder.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraTargetHolder.cpp)。
- `CameraInputHolder` のヘッダー上の格納型は `SimpleCameraInput*` だが、解析済みのカメラ関数は `ICameraInput` の仮想関数を呼ぶ。これだけでは任意の `ICameraInput` の安全な登録を保証できないため、setterの実装・所有権・他の呼び出し元を確認する。
- `ICameraInput` 以外の入力経路もある可能性がある。[OdysseyLocalCoop の実装](https://github.com/Gudui/OdysseyLocalCoop/blob/main/patch_src/exlaunch/source/program/main.cpp) は `PlayerCameraFunction::calcCameraMoveInput` をカメラ操作の入力経路としてフックしている。ヘッダーにはリセット・ズームなど別の入力関数も宣言されている。観賞用の独立更新でこれらが呼ばれる場合は、観賞用の更新中だけ入力を分岐し、TAS側の更新では本来の結果を維持する必要がある。現時点では各関数の呼び出し元と適用範囲を未確認。
- `Scene::initLiveActorKit` はカメラ数を `LiveActorKit` の初期化とグラフィックス設定の両方に使い、`initLiveActorKitWithGraphics` は別に渡されたグラフィックス設定を使う。カメラ数を増やすだけではビュー・描画バッファの整合性が保証されない。参照：[Scene.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp)。
- `GameSystem::drawMain` には `src/main.cpp` の `DrawMainHook` と既存 Freecam のフックが入る。高速TAS中には `DrawMainHook.orig` を直接使う経路もある。観賞用の差し替え位置を決める際はフック順・直接呼び出し・Freecam併用時を実測し、すべての描画が同じ経路を通ると仮定しない。

### 1.0.0実行ファイルからの追加調査

ユーザーのNSPから実行部分のみを抽出し、ビルドID `3CA12DFAAF9C82DA064D1698DF79CDA1` を確認。以下はこの1.0.0実行ファイルでの解析で、他バージョンへアドレスを流用しない。

- `CameraDirector::init`（`0x83108c`）は各ビューのループ内で、それぞれ別の開始・終了リクエスト配列と `CameraSwitcher` を生成している。診断で空だった view 1 には、独立した切り替え経路を持たせられる可能性がある。
- `al::startCameraSub`（`0x83c430`）は `startCamera` と異なり、2番目のビュー用リクエスタを選ぶ。いずれも対象の ticket の状態を書き換えるため、既存の ticket を再利用せず別に生成する必要がある。
- `CameraDirector::createCamera`（`0x831860`）は引数の登録フラグが false のとき共有 `CameraTicketHolder` への登録を飛ばす一方、poserの初期化と対象IDに基づくパラメータ読み込みを行う。別 ticket の候補だが、配置初期化・所有権・リソースの生存期間は未確認。
- `CameraDirector::setViewCameraInput`（`0x831f74`）は指定スロットへ入力ポインタを直接書く。範囲チェックも以前のポインタの保存も行わないため、呼び出し側で入力枠と寿命を保証し、終了・シーン遷移時に元に戻す必要がある。
- `CameraDirector::update`（`0x831994`）はビューごとに姿勢更新を行う。一方、対象や衝突など共通データはビュー更新の前に処理する。view 1 を有効化したときに描画・クリッピング・ゲームロジックへ副作用がないか、実機での検証が必要。
- [ClippingJudge.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingJudge.cpp) では、有効なすべてのビューをオブジェクトのクリッピング判定に使用し、[ClippingActorInfo.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingActorInfo.cpp) はその判定に基づきアクターのクリップ状態を切り替える。観賞用の view 1 を `isValid` のままゲーム全体へ公開すると、オブジェクトのクリップ状態を変えることがあり、TASの隔離条件を満たすとは言えない。一方で描画時だけ視点を変えると、本来のカメラでクリップされた物体は観賞用視点で欠ける可能性がある。
- 代替案として、view 1 をゲーム全体に有効化せず、別 poser を独立したビュー情報で明示的に更新する方法も調査する。`CameraPoser::movement` は角度制御・衝突・補間などの状態を更新するため、poser本体だけでなく関連する内部オブジェクトも独立している必要がある。`CameraViewInfo`・入力ホルダー・ターゲットや共有サービスの参照方法と副作用は未確認。
- 別案として、`CameraPoseUpdater::mViewInfo` を既存情報からコピーした専用 `CameraViewInfo` に切り替え、`SceneCameraInfo` が持つ本来のview 1情報は無効のまま保つ方式を検討する。`CameraViewInfo` は姿勢・投影などを参照するため、コピーしてもその参照先は共有される。ビュー1の姿勢を他のコードが `isValid` を見ずに参照する可能性、poserがコピーを保持した状態での解放、同時処理・シーン破棄時の復元を解決するまでは使わない。
- `CameraSwitchRequestInfo` のコンストラクタ（`0x83a570`）は優先度ごとに4件の要求領域を確保するが、`addRequest`（`0x83a5cc`）は範囲を確認せず書き込む。未使用ビュー・独立したキュー・空き状況を検証せずに要求してはならない。
- `CameraPoserFollowLimit::init`（`0x0c7640`）は独自の補間・角度制御・衝突関係のオブジェクトを確保し、`CameraArrowCollider` をシーンの `CollisionDirector` から生成する。poserを正規の初期化経路で新規生成すれば、衝突用オブジェクトを共有せず同じ地形を参照できる可能性がある。衝突クエリやその他の共有オブジェクトに副作用がないことは未検証。

`include/camera/ObserverCameraPreflight.h` は、1.0.0・未使用のview 1・未使用の入力・独立した空の要求キュー・衝突が有効な「制限付きフォロー」等を読み取りで検査する部品。view 0とview 1の追従対象が解決でき、同じ対象を指していることも確認する。`tests/test_observer_camera_preflight.py` は占有・異常時に拒否することを検証する。まだゲームには接続されておらず、成功してもカメラの作成や更新の安全性までは証明しない。

ユーザーのYuzuで更新版の事前検査を実行し、`ready for further investigation` と記録された。これは上記の読み取り条件に一致したという観測であり、二重カメラの動作やTAS結果への影響を検証したものではない。

`include/camera/ScopedObserverViewInfo.h` は、1回の同期的な更新中だけupdaterの参照先を別の `CameraViewInfo` に差し替え、シーンに登録されたview 1情報の `isValid` を変更しないための未接続部品。コピーした情報は姿勢・投影などを共有する。`tests/test_observer_view_info.py` は登録ビューの有効状態を変えずに更新・復元できることを模擬環境で検証し、ターゲット向けコンパイルではコピーと差し替えが新しいゲームシンボルを要求しないことを確認する。実用化には、poserがコピーを保持している間の寿命、シーン遷移時の復元、ゲームによる共有参照の副作用の検証が必要。

`include/camera/ObserverCameraClone.h` は、検査を通過した通常の追従カメラから、同じ設定IDで未登録・未開始の別カメラを生成するための部品。診断用の生成テストに接続している。1.0.0の生成関数とシーンヒープを呼び出し側で安全に用意する必要がある。専用Directorと入力を渡す経路では、それらが元の入力と共有されていないことを再確認したうえで、native初期化に専用scene infoを渡す。この専用Directorを使う経路は模擬テストのみで、ゲーム未接続。いずれの経路も衝突サービス等は共有され得るため、このままでは更新してはならない。`tests/test_observer_camera_clone.py` は登録フラグ、元カメラの情報、拒否条件を模擬環境で検証する。Yuzuで元の共有scene infoを使う未開始cloneの生成と保持は確認済みで、シーン破棄時の詳細なメモリ管理は未検証。

`include/camera/ObserverCloneRequest.h` は、UIからの実験要求をシーン更新スレッドに渡す部品。ステージ初期化で世代と対象シーンを更新し、古いシーンからの要求や遅れて届いた生成試行を拒否する。`include/camera/ObserverPreparedClone.h` は生成結果の参照をatomicな世代付きで保持し、古いシーンの参照が復活しないようにする。1.0.0の `HakoniwaSequence::exeLoadStage` は初期化スレッドを使う経路を呼ぶため、初期化と更新が同一スレッドとは仮定しない。`tests/test_observer_clone_request.cpp` と `tests/test_observer_prepared_clone.cpp` でシーン遷移・同じアドレスの再利用・並行する古い書き込みを検証する。ただしチェックとnative生成の実行中にシーンが破棄されないことや、取得した参照の寿命は、この部品だけでは保証しない。実ゲームでのスレッド動作は未検証。

TAS Tools の実験ボタン `Test inactive camera creation` は、TASとFreecamが停止中の1.0.0通常ステージで、上記の未登録カメラを1シーンにつき最大1回作る。UIから要求を渡し、シーン更新中に再検査して実行する。native関数の先頭バイト、シーンヒープの空き容量と連続空き領域を検査し、シーンヒープを現在の割当先に設定する。作ったカメラは開始・更新・表示せず、生成後の検査に成功した場合のみシーン更新スレッドで参照を保持し、次のステージ初期化時に破棄する。生成後の事前検査、元のカメラ姿勢とチケット数・デフォルトチケットを比較し、結果をYuzuなどのデバッグログに出す。生成にはメモリを使い、ゲーム本体への副作用が完全にない保証はまだない。`tests/test_observer_clone_dispatch.py` は拒否条件・関数の識別・ヒープ選択・1シーン1回の制限を模擬環境で検証する。

ユーザーのYuzuで上記生成テストを実行したところ、ログは `creation=0; subsequent preflight=0; primary pose/registry unchanged=1; camera not started`。未登録・未開始のカメラを作り、指定した元カメラの姿勢とチケット登録状態が変わらないことを確認できた。ゲーム状態全体や、作成後にカメラを更新した場合の影響までは検証していない。

### 実装途中の部品

`include/camera/ObserverCameraInput.h` は、外部から渡された物理入力のスナップショットを `ICameraInput` として保持する部品。L/Rの押下を次のカメラ更新まで保持し、その更新でのみ通知する。コントローラーの取得、TAS側への接続、観賞用カメラの生成は行わない。まだゲーム内には接続されておらず、この部品だけでは機能を利用できない。`tests/test_observer_camera_input.py` は入力保持・押下判定・解除を検証する。

実際の接続前に、入力取得失敗・切断を検出して `clear()` を呼ぶこと、入力のサンプル時刻とカメラ更新時刻、高速再生中の操作速度、入力オブジェクトの所有権とゲーム側ABIを確認する。ジャイロやスナップショットモードの操作は未対応であり、通常カメラとして使う条件の確認が必要。

`include/camera/ObserverPhysicalInput.h` は既存 `InputHelper` の物理パッドの状態を上記入力部品に渡す。対応するパッド状態を取得できなかった場合は観賞用入力をクリアし、古いスティックやボタンの入力を使わない。既存のパッド状態自体は書き換えない。`tests/test_observer_physical_input.py` と `tests/test_physical_input_status.py` が取得成功・失敗と切断を検証する。実際の接続時は、TAS停止後や2人プレイで物理入力がゲームへ流れる条件、および描画スレッドとゲーム更新スレッドの安全な受け渡しを確認する。

デフォルトのジャイロ姿勢は単位軸で返す。入力部品をSwitch向けのコンパイル設定で実体化したオブジェクトに、静的な軸ベクトルのゲーム側シンボルへの参照が生じていないことを `tests/test_observer_camera_target_symbols.py` で確認できる。ただし最終バイナリ全体のシンボル解決や実機起動を保証するものではない。

`include/camera/ScopedObserverCameraDraw.h` は、描画用の姿勢と投影を一時的に差し替え、スコープ終了時に元の位置・注視点・上方向・ビュー行列・投影を戻す部品。ネストした利用と早期終了時の復元を `tests/test_observer_camera_draw.py` で確認している。バックアップ用の投影領域は呼び出し側から渡し、使用中の領域を重複利用しない。さらに登録済みの2ビューについて、有効・無効を問わず、ゲーム用カメラ・投影またはその投影をバックアップ先として渡す呼び出しは拒否する。ただし呼び出し側には有効なシーン情報と寿命の保証が必要で、この検査だけで共有状態への全経路は防げない。Switch向けコンパイル時に新たな `PerspectiveProjection` デストラクタ参照が出ないこともシンボルテストで確認している。これも未接続で、描画の中でゲーム状態を参照する処理やカリングを隔離できることまでは保証しない。使用前に描画順序とオブジェクト寿命、通常カメラの更新中に呼ばれないことを実機で検証する。

`include/camera/ObserverDrawCopy.h` は、既に生成された描画専用のカメラコピーにのみ姿勢を設定する別の部品。ゲームに登録されたカメラ、非有限・過大な値、注視方向と上方向が退化した姿勢を拒否し、受け入れた場合のみ行列を再計算する。投影や登録viewには書き込まない。`tests/test_observer_draw_copy.py` とSwitch向けのシンボル検査で動作・依存関係を検証しているが、実ゲームには未接続であり、対象が本当に描画専用であること、スレッドと寿命、GPUからゲームへのフィードバックは呼び出し側で別に検証する必要がある。

`include/camera/ObserverDrawMailbox.h` は将来のカメラ更新側から描画側へ姿勢の値を渡すための部品。シーン所有ポインタを保存せず、コピー中の競合時は待たずにその回の受け渡しを見送る。シーン世代が合わない古い値も返さない。`tests/test_observer_draw_mailbox.py` で並行アクセス時の値の整合と世代違いを検査している。世代番号の発行と利用直前の再確認、ゲーム側フレーム順序への接続は未実装。

`include/camera/ObserverDrawSite.h` は将来の描画フック候補について、1.0.0のbuild ID、`StageScene::drawMain` 全体の照合値、投影コピーコンストラクタとLookAt行列更新の先頭、AArch64のbranch到達範囲を検査する部品。FNV照合値はコード変更の検出用であり暗号学的な認証ではない。`tests/test_observer_draw_site.cpp` が版違い・コード変更・範囲外などの拒否を模擬し、実NSOの照合値は `scripts/verify_observer_research.py` で確認できる。この部品もフックを導入せず、コード一致は実行時の安全性を証明しない。

TAS Tools の `Check native draw code` ボタンはこの照合を実行し、結果をデバッグログへ出す。読み取り専用で、仮のbranch先を使っているため実際にフック先へ到達可能かどうかは検査しない。ゲームへの描画フックはまだ追加していない。

2026-11-01、ユーザーのYuzuでこのボタンを実行し、`Observer native draw code: matched` を確認した。同じ時点のカメラ種別は `current camera type unsupported` だったため、複製テストは事前検査で拒否された。描画コードの一致は確認できたが、フックや観賞用視点の動作、TAS非干渉は確認していない。

同じYuzuセッションでユーザーが通常の追従カメラに切り替えて再試行し、`ready for further investigation` と `creation=0; subsequent preflight=0; primary pose/registry unchanged=1; prepared=1; camera not started` を確認。事前検査が通り、未登録・未開始の複製を生成、保持できた。確認した元カメラの姿勢とチケット登録状態に変化はないが、複製の開始・更新や全ゲーム状態への非干渉は未検証。

なお、1.0.0の `StageScene::drawMain` 先頭のフレーム確保命令とローカル配置を照合すると、投影のコピー先 `sp+0x40` とLookAtカメラ `x29-0xe0` は当該呼び出し時点で `0x1f0` バイト離れる。これは解析上の候補であり、未検証のポインタ演算をゲームに接続する根拠にはしない。特に両コピーの寿命、追加modによる書換、特殊描画、GPU結果の処理を先に確認する。

`include/camera/ObserverCameraInputRoute.h` は、将来の観賞用更新区間に限ってカメラ用入力を渡し、区間外では元の入力を変更せず呼び出し元に処理を戻すための部品。ネストと早期終了後の復元を `tests/test_observer_camera_input_route.py` で確認している。現時点では未接続であり、実際の入力関数を横取りしていない。スレッド安全性とゲーム側の入力関数を適用する時点・条件は使用前に検証が必要。特に、同じ更新区間にゲーム本体が入力を読む場合や別スレッドが関数を呼ぶ場合は、区間だけで判別してはならない。

`include/camera/ObserverPrivateInput.h` は、別途正しく構築された専用Director・scene info・入力ホルダーを前提に、バージョン照合済みのnative setter経由で観賞用入力を両スロットに登録する部品。元のDirector・scene info・入力ホルダーや配列との共有、既存入力、元入力オブジェクトの使い回しを拒否する。宣言上の `SimpleCameraInput**` への危険な派生型キャストを避け、格納結果はポインタ表現のみ照合する。登録途中の失敗時はスロットが変更済みの可能性があるため、入力オブジェクトを生かして後始末する必要がある。`tests/test_observer_private_input.py` とSwitch向けのシンボル検査で模擬検証済みだが、専用Director等の生成・解放、game内での登録は未実装。

`include/camera/ObserverPrivateScene.h` は、別途構築された未使用Directorと入力ホルダーに、元scene infoのコピーと専用入力を設定する部品。これにより後から参照先だけ差し替えるのではなく、カメラ生成時に専用入力を渡せる形を用意する。任意の専用CollisionDirectorも生成前に渡せるが、target等のサービスや衝突scratchは共有され得るため、これをもってカメラを開始・更新してよいわけではない。専用CollisionDirectorを渡す経路は模擬試験のみ。

`include/camera/ObserverPrivateNative.h` は、1.0.0のbuild IDと実命令の先頭を照合してから、専用Director・入力ホルダーのnativeコンストラクタ、入力のsetter/getter、カメラ生成関数を取得する。異なる版や書換を検出したら全関数ポインタを空にして拒否する。`tests/test_observer_private_native.py` は異常条件を、`scripts/verify_observer_research.py` は手元の1.0.0本体を検査する。未開始カメラの生成試験にのみ接続しており、コンストラクタ呼出し時のABI・メモリ所有・副作用はゲーム上で別途検証する必要がある。

`include/camera/ObserverPrivateCollisionNative.h` は、専用CollisionDirector生成前の読み取り専用コード検査。1.0.0のbuild IDと、CollisionDirector・ExecuteDirectorのコンストラクタおよび登録処理の関数全体を照合する。コンストラクタ呼出しの試験には接続するが、衝突照会には接続しない。空のExecuteDirectorでも下位処理全体の副作用が消えること、共有衝突scratchを分離できることはまだ保証できない。`tests/test_observer_private_collision_native.py` と実NSO照合、Switch向けの型・オフセット・シンボル検査で準備部分を確認している。

`include/camera/ObserverPrivateCollision.h` は、空の専用ExecuteDirectorと、元とは別の結果バッファ等を持つ空のCollisionDirectorを構築する部品。世界の衝突地形は接続せず、問い合わせも実行しない。`tests/test_observer_private_collision.py` で登録先や元バッファの共有、確保失敗などを模擬検査している。native構築時のメモリ量と副作用、シーン生存期間、世界の動的な地形との同期、固定scratchの分離は未解決のため、この部品だけではカメラの壁判定に使用できない。

TAS Tools の `Test private collision camera creation` は、この空の専用CollisionDirectorを未開始の専用入力カメラへ**生成前に**渡す実験。TAS停止・Freecam無効・1.0.0のbuild IDと複数native関数全体の照合・事前検査・3 MiB以上のシーンヒープ空き等を確認する。専用executorが空であること、生成後の元カメラ・入力・衝突管理の一部ポインタが変化しないことも確認し、生成前後の段階をログへ直接出す。地形は接続せず、衝突問い合わせやカメラの開始・更新は行わない。`tests/test_observer_private_collision.py` と `tests/test_observer_clone_dispatch.py` で模擬し、Yuzuでも後述の一度の生成を確認した。実機での動作、メモリ消費やゲーム状態全体への影響は未証明。

2026-11-02、ユーザーのYuzuで試験を実行し、各コンストラクタとカメラ生成からの復帰、および `collision=0; clone=0; input=0; camera=0; subsequent preflight=0; primary unchanged=1; prepared=1; no geometry, query, or camera start` を確認した。専用の空CollisionDirectorと未開始カメラの生成に成功し、検査対象の元カメラ・入力・衝突管理ポインタは変化しなかった。ユーザーから、試験後もゲーム画面とマリオが普段どおり動くとの報告を得た。実機、実際の衝突判定、カメラ更新やTAS実行時の非干渉は未検証。

その後、生成したFollowLimit内部のColliderが専用CollisionDirectorを保持するかを読み取り専用で検査し、一致しない場合は準備済みにしない処理を追加した。1.0.0の命令とposerの型、シーンヒープ内の範囲を確認し、異常値は拒否する。`tests/test_observer_private_collider_check.py` とディスパッチャの模擬テストで検証した。2026-11-02にはYuzuで`collider=0`（Matched）、`primary unchanged=1; prepared=1`を確認し、試験後にゲームが動いているとユーザーから報告を得た。地形接続、native衝突問い合わせ、カメラの開始・更新・表示、実機でのこの検査は未検証。ヒープの範囲検査だけでオブジェクトの生存期間を保証するものではない。

地形候補の収集に向け、範囲検索の純正カメラfilterの判定を模擬する `ObserverCameraPartsFilter` と、容量超過・null候補を検出すると結果を公開しない `ObserverCollisionCandidateCollector` を追加した。純正filterは特殊用途名`CameraMoveLimit`を許可するため、filterなしでは同じ結果にならない。[地形借用の追加検証](TAS_OBSERVER_CAMERA_BORROWED_COLLISION_GEOMETRY_AUDIT.md)参照。両部品は模擬テストとSwitch向けコンパイルのみで、ゲームへ未接続。地形・文字列の寿命、ステージ終了前の同期、検索と衝突queryの安全性は別途解決する必要がある。

`include/camera/ObserverPrivateClone.h` と TAS Tools の `Test private input camera creation` は、専用Director・入力ホルダー・scene info・入力オブジェクトと未登録・未開始カメラをシーンヒープ内に作る試験。TAS停止、Freecam無効、1.0.0のbuild ID・native命令、事前検査、ヒープ空き領域を確認し、実行はシーン更新スレッド・1ステージ1回に限る。専用の2入力枠がテスト値を返すことと、生成後も元カメラの姿勢、チケット、入力枠が変わらないことを確認する。成功した参照は次のステージ初期化まで保持する。`tests/test_observer_private_clone.py` と `tests/test_observer_clone_dispatch.py` で割当失敗・共有・検査失敗などを模擬し、Switch向けリンクで新たな未解決シンボルが生じないことを確認した。native初期化による全ての副作用やシーン破棄時の完全な安全性は不明。カメラは開始・更新・表示せず、衝突やtargetサービスも共有されるため、TASへの非干渉が証明されたわけではない。

2026-11-02、ユーザーのYuzuでこの試験を実行した。すべての進捗ログが出て、`creation=0; input=0; clone=0; subsequent preflight=0; primary unchanged=1; prepared=1; camera not started` を確認。ユーザーからも試験後にゲーム画面とマリオが動いているとの報告を得た。実機、カメラの開始・更新、ステージ切替時やTAS実行時の影響は未検証。

ゲーム画面だけが停止し、Yuzu本体は操作できる場合も想定して、割当・各コンストラクタ・入力設定・入力検査・カメラ生成の**直前**に進捗をデバッグ出力する。ソケットを経由しない。ただしフリーズ時のログ出力・書き出しは保証できない。停止時は再起動前のログと、その時点でゲーム画面が動いているかを確認する。

1.0.0の `CameraInputHolder::getInput` への直接B/BLを再走査すると15箇所あり、うち1箇所は `CameraDirector::getCameraInput` のtail call、14箇所はカメラ側からのBLだった。14箇所のうち13箇所は戻り値から仮想関数を呼び、1箇所は `SnapShotCameraCtrl::update` へ `ICameraInput*` として渡す。間接呼び出し・配列への直接アクセスや他モジュールまでは網羅していないため、これだけで任意の入力実装の全経路での安全性は保証しない。

TAS Tools の `Observer camera diagnostics (read-only)` には、現在のビュー数、入力スロット数、各ビューのカメラ名・有効状態・チケット優先度・衝突無効フラグ・入力種別と、観賞用カメラの事前検査結果を表示する。複数ビューが存在する場合は、view 0 と poser を共有しているかも表示する。`Write camera check to log` で事前検査結果をデバッグログに出せる。表示と記録は現在の状態を読み取るだけで、カメラや入力の更新・変更は行わない。`tests/test_observer_camera_diagnostics.py` は画面表示処理を模擬オブジェクトで検証する。事前検査結果の実ゲーム上での正しさは未検証。

2026-11-01、ユーザーのエミュレーターで通常ステージを診断した結果：ビュー2枠、入力2枠。view 0 は「制限付きフォロー」、有効、チケット優先度1、switcherあり、collision disabled flag は no、入力は default。view 1 はチケットなし・無効・switcherあり・入力は default。これは1つの観測時点の結果であり、他のステージやデモ中も同じとは限らない。view 1 の枠を使用できる可能性はあるが、既存のチケットや poser を共有せずに作成・切り替え・更新できることは未検証。

ユーザーへ提示した `build-hakkun/LunaKit-observer-camera-diagnostics.zip` は診断追加時点の `ed2dc77` 相当の試験ビルド。既存インストール向けに `subsdk4` と必要な衝突描画シェーダーを含むが、実機・エミュレーター起動は未検証。後続の入力部品は未接続で、このZIPには含まれない。

## 未確定事項

- 独立した通常カメラの生成・更新が既存のゲーム機能で可能か。
- 手動操作の入力デバイスと操作方法。
- 固定カメラやデモ中など、通常カメラ側が操作を制限する場面の正確な扱い。
- 実装規模と対応可能な制限の範囲。最初の調査結果に応じて見積もりを更新する。

## 2026-11-01：静的逆解析の引き継ぎ資料

**初回の入口**：[逆解析資料インデックス（Codex向け）](TAS_OBSERVER_CAMERA_RESEARCH_INDEX.md) — 出典、実装ゲート、未解決条件と各資料の読み順を一覧化。

以下はSMO 1.0.0のユーザー保有`main-100`と[OdysseyDecomp固定コミット](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)を照合した**調査結果**。実装の成功やTAS非干渉の保証ではない。Codex等の次の担当者は、既存の推測や`master`へのリンクだけに依存せず、各証拠を再取得すること。

1. [逆解析の全体整理](TAS_OBSERVER_CAMERA_REVERSE_RESEARCH.md)：候補方式、主要関数、根拠区分、未解決ゲート。
2. [Codex用の出典・命令アドレス台帳](TAS_OBSERVER_CAMERA_PROVENANCE.md)：OdysseyDecomp/LunaKitの**コミット固定・行番号付き**出典22箇所と、NSO命令の証跡22件。
3. [`main-100`再検証手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)：NSO SHA-256／build ID／3セグメントSHA-256／動的シンボル表／直接BLの取り出し、LLVM逆アセンブルの**実行済みコマンド**。
4. [共有状態・衝突副作用監査](TAS_OBSERVER_CAMERA_SIDE_EFFECT_AUDIT.md)：FollowLimitの派生メンバー確保、init/start/movement/calcの呼び出し順、CollisionDirectorへの書き込み、カリング・描画分離のリスク。
5. [view切替器／request queue監査](TAS_OBSERVER_CAMERA_SWITCHER_AUDIT.md)：viewごとの13優先度×start/end要求、容量と書き込みガード、共有poserを別viewで使う危険。
6. [VTable・起動・レール共有状態監査](TAS_OBSERVER_CAMERA_VTABLE_RAIL_START_AUDIT.md)：本体の仮想関数テーブル、`CameraStartInfo`の19フィールド、view別RailRiderの更新先。
7. [衝突状態遷移の検証](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)：`IsInvalidSearchCollisionParts`による衝突検索スキップ、shared `CollisionDirector`のvalidate/invalidate分岐。
8. [カメラ純正設定37キー](TAS_OBSERVER_CAMERA_PARAMETER_MAP.md)：FollowLimitのBYMLキー30個、角度制御器7個、読み込み命令VA・RODATA文字列VA。
9. [2D Galaxyカメラ専用制限器](TAS_OBSERVER_CAMERA_2D_GALAXY_AUDIT.md)：専用吸収器の生成・start・update・applyLimitとターゲット依存。

**主要新情報**：`FollowLimit +0x190`の派生Colliderと`CameraPoser +0xD0`の基底Colliderは別物。`CameraArrowCollider::update`下流の`CollisionDirector::validateCollisionPartsPtrArray`はシーン管理ポインタに実際に書き込む。カメラ専用の独立cloneでも共有CollisionDirectorの副作用は未解決。`FollowLimit::movement`は基底movementへ進み、基底がvirtual`update()`を呼ぶ。安易な追加updateは二重実行の危険がある。

この段階の調査ではゲーム側の新しい更新実験やコードの実装を行っていない。`main-100`のバイナリそのものはリポジトリへ登録していない。
