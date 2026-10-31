# TAS観賞用カメラ — 出典・再検証台帳（Codex向け）

> 対象: LunaKit `feature/tas-observer-camera`。本台帳は [既存逆解析資料](TAS_OBSERVER_CAMERA_REVERSE_RESEARCH.md) の**出典対応表**。ゲーム実装を伴わない静的解析であり、実行時非干渉は未証明。

## 1. 再現性を固定する情報

| 対象 | 固定値・照合方法 |
| --- | --- |
| LunaKitの参照元 | [7489a59fe3c8](https://github.com/Asitano-Syuyaku/Lunakit-private/commit/7489a59fe3c8bc1d79a76a08c10af23fbabb9323)（この後に追加する本台帳のコミットは別） |
| OdysseyDecomp | [696db2ff5ed558b053c753de420504b8682f24b0](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)（master先端に依存しない） |
| ゲーム | Super Mario Odyssey 1.0.0 / ユーザー保有の `main-100`（NSO0） |
| `main-100` 全体 SHA-256 | `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a` |
| build ID (32bytes) | `3ca12dfaaf9c82da064d1698df79cda1` + 16ゼロバイト |
| .text (decompressed) SHA-256 | `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d` / size `0xbf1838` / VA base `0x0` |
| .rodata (decompressed) SHA-256 | `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58` / size `0x105b1f8` / VA base `0xbf2000` |
| .data (decompressed) SHA-256 | `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586` / size `0x213400` / VA base `0x1c4e000` |
| NSOの動的シンボル数 | `91,231` （MOD0→dynamic→DT_HASHのnchainによる） |

**重要**: 以下の `0x...` は**展開されたNSOの仮想アドレス（text基準）**。ファイル中の圧縮領域の位置ではない。実ゲーム中に関数を呼ぶ場合のruntimeアドレスはモジュールのロードベースを加える。バージョンやbuild IDが違う場合には全て無効扱い。

## 2. 根拠の階層

- **[B] バイナリで直接確認**：NSO内の関数シンボル／サイズ、AArch64の`ldr/str/bl/blr/b`などの命令。
- **[D] OdysseyDecompで確認**：上記固定コミットのソース行。マッチングが未確認なコードもあるので、ゲームそのものの保証にはしない。
- **[L] LunaKit既存実装**：固定したブランチコミットのコード行。
- **[I] 推定／実装方針**：上記の根拠から導いた設計判断。単独で安全性を保証しない。

## 3. ソース照合先（固定コミット＋行番号）

| ID | 照合した主張／コード | ソース | 参照先 | 注意点 |
| --- | --- | --- | --- | --- |
| S01 | 目標と既存の検証状況 | [L] | [TAS_OBSERVER_CAMERA_PLAN.md:1-45](https://github.com/Asitano-Syuyaku/Lunakit-private/blob/7489a59fe3c8bc1d79a76a08c10af23fbabb9323/docs/TAS_OBSERVER_CAMERA_PLAN.md#L1-L45)、[TAS_OBSERVER_CAMERA_PLAN.md:72-100](https://github.com/Asitano-Syuyaku/Lunakit-private/blob/7489a59fe3c8bc1d79a76a08c10af23fbabb9323/docs/TAS_OBSERVER_CAMERA_PLAN.md#L72-L100) | Yuzuの過去ログはclone生成・主カメラ姿勢／ticket保持の検査。独立更新の検証ではない |
| S02 | ネイティブ関数による未登録clone生成 | [L] | [ObserverCameraClone.h:33-79](https://github.com/Asitano-Syuyaku/Lunakit-private/blob/7489a59fe3c8bc1d79a76a08c10af23fbabb9323/include/camera/ObserverCameraClone.h#L33-L79) | createフラグfalseの渡し方、ticket/poserの保持は実コードを基準に確認 |
| S03 | view1未使用／target／request queueの事前検査 | [L] | [ObserverCameraPreflight.h:42-126](https://github.com/Asitano-Syuyaku/Lunakit-private/blob/7489a59fe3c8bc1d79a76a08c10af23fbabb9323/include/camera/ObserverCameraPreflight.h#L42-L126) | Readyは観測された初期条件だけを意味する |
| S04 | UI→シーン更新へclone要求を渡す処理 | [L] | [WindowTASTools.cpp:42-138](https://github.com/Asitano-Syuyaku/Lunakit-private/blob/7489a59fe3c8bc1d79a76a08c10af23fbabb9323/src/devgui/windows/WindowTASTools.cpp#L42-L138)、[main.cpp:99-123](https://github.com/Asitano-Syuyaku/Lunakit-private/blob/7489a59fe3c8bc1d79a76a08c10af23fbabb9323/src/main.cpp#L99-L123) | シーンヒープ・build ID・ネイティブ関数先頭バイトの検証範囲 |
| S05 | 描画時のみ差し替える既存Freecam | [L] | [WindowFreecam.cpp:200-245](https://github.com/Asitano-Syuyaku/Lunakit-private/blob/7489a59fe3c8bc1d79a76a08c10af23fbabb9323/src/devgui/windows/WindowFreecam.cpp#L200-L245) | 主ビューのLookAtCameraとProjectionを一時変更後に復元 |
| S06 | TAS高速再生時の描画経路 | [L] | [main.cpp:271-304](https://github.com/Asitano-Syuyaku/Lunakit-private/blob/7489a59fe3c8bc1d79a76a08c10af23fbabb9323/src/main.cpp#L271-L304) | RunTasHookにDrawMainHook.orig直呼びあり。フック順は静的解析だけでは未確定 |
| S07 | CameraPoseUpdater：切替・開始 | [D] | [CameraPoseUpdater.cpp:115-207](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L115-L207) | CameraStartInfo形成、ticket変更、poser->setViewInfo/appear |
| S08 | CameraPoseUpdater：Active更新と有効フラグ | [D] | [CameraPoseUpdater.cpp:83-112](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L83-L112)、[CameraPoseUpdater.cpp:208-250](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L208-L250) | switcher、Nerve、poser movement/calc、mIsMainView、projectionを書き換える |
| S09 | CameraPoser：開始・基底movement・衝突 | [D] | [CameraPoser.cpp:230-251](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.cpp#L230-L251)、[CameraPoser.cpp:280-350](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.cpp#L280-L350)、[CameraPoser.cpp:405-416](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.cpp#L405-L416) | 角度/gyro/target/補間/基底collider/virtual updateを確認 |
| S10 | CameraPoser構造・参照 | [D] | [CameraPoser.h:275-308](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.h#L275-L308) | sizeof=0x140、sceneInfo/viewInfo/Collider別ポインタ |
| S11 | FollowLimit宣言・サイズ | [D] | [CameraPoserFollowLimit.h:5-44](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/src/Camera/CameraPoserFollowLimit.h#L5-L44) | sizeof=0x2a0。派生側の実装cppはこのrepoにないため本体は[NSO]の根拠が必須 |
| S12 | カメラ入力の取得・反転 | [D] | [CameraPoserFunction.cpp:49-86](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserFunction.cpp#L49-L86)、[CameraPoserFunction.cpp:1134-1150](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserFunction.cpp#L1134-L1150)、[CameraPoserFunction.cpp:1203-1224](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserFunction.cpp#L1203-L1224) | view indexとsceneInfoからinputを引く。別入力APIへの経路もある |
| S13 | 入力holderのnull fallback | [D] | [CameraInputHolder.cpp:7-21](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraInputHolder.cpp#L7-L21)、[CameraInputHolder.h:5-22](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraInputHolder.h#L5-L22) | index境界なし、empty slotはdefault入力 |
| S14 | ゲーム標準の右スティック／reset／zoom | [D] | [SimpleCameraInput.cpp:12-33](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/SimpleCameraInput.cpp#L12-L33) | L/R trigger、ZL/ZR holdのnative意味 |
| S15 | ターゲット共有更新 | [D] | [CameraTargetHolder.cpp:38-72](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraTargetHolder.cpp#L38-L72) | holder更新はtarget->updateを呼ぶため、director二重更新は禁止候補 |
| S16 | シーン情報・有効ビュー・参照先 | [D] | [CameraPoserSceneInfo.h:17-36](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserSceneInfo.h#L17-L36)、[CameraViewInfo.h:12-32](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraViewInfo.h#L12-L32) | viewinfoのLookAt/Projectionは値ではなく参照、sceneinfoは共通サービス群を指す |
| S17 | 視錐台クリッピングに有効な全ビューを使う | [D] | [ClippingJudge.cpp:18-48](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingJudge.cpp#L18-L48) | ゲーム全体にview1を有効化することの可観測副作用 |
| S18 | Collider公開API・サイズ | [D] | [CameraArrowCollider.h:15-39](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraArrowCollider.h#L15-L39) | sizeof=0x490、start/update/makeLookAtCameraの宣言。具体処理は[NSO] |
| S19 | CameraTargetCollideInfoHolderの共有可変値 | [D] | [CameraTargetCollideInfoHolder.h:11-47](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraTargetCollideInfoHolder.h#L11-L47) | collision normal・target pos・slopeなどの状態を保持 |
| S20 | ticket登録の副作用 | [D] | [CameraTicketHolder.cpp:23-34](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraTicketHolder.cpp#L23-L34) | defaultTicketとticket配列の書き換えを分ける |
| S21 | LunaKitのprivateView制約 | [L] | [ScopedObserverViewInfo.h:13-47](https://github.com/Asitano-Syuyaku/Lunakit-private/blob/7489a59fe3c8bc1d79a76a08c10af23fbabb9323/include/camera/ScopedObserverViewInfo.h#L13-L47) | 同じLookAt/Projection/flag参照の一致を要求。独立したデータにはならない |
| S22 | LunaKitの未接続入力routeと物理サンプリング | [L] | [ObserverCameraInputRoute.h:9-67](https://github.com/Asitano-Syuyaku/Lunakit-private/blob/7489a59fe3c8bc1d79a76a08c10af23fbabb9323/include/camera/ObserverCameraInputRoute.h#L9-L67)、[ObserverPhysicalInput.h:4-22](https://github.com/Asitano-Syuyaku/Lunakit-private/blob/7489a59fe3c8bc1d79a76a08c10af23fbabb9323/include/camera/ObserverPhysicalInput.h#L4-L22) | thread/producerとターゲット側stepはまだ結線されていない |

**特記事項**：OdysseyDecompの`src/Camera/CameraPoserFollowLimit.h`には宣言しかなく、`FollowLimit::start/movement/update/calcCameraPose`のC++実装をそこから引用することはできない。以降の関数内挙動は必ず[B]の命令・シンボルで確認すること。

## 4. NSOの関数・直接呼び出し証跡

| ID | 関数・処理 | 実行アドレス／呼び出し元 | 命令による確認 | 区分 |
| --- | --- | --- | --- | --- |
| B01 | `CameraDirector::createCamera` | `0x831860` size `0x130` | `0x8318D0` registerフラグで分岐；`0x8318E4 str x8,[x19,#0xa0]` poser->sceneInfo設定；`0x831914 blr x8` virtual init | [B] |
| B02 | `CameraDirector::update` | `0x831994` size `0x274` | `0x8319B8 bl 0x83af70` target更新；`0x831A74 bl 0x83a924` target衝突更新；`0x831BD0 bl 0x83794c` 各viewのpose更新 | [B] |
| B03 | `CameraPoseUpdater::update` | `0x83794C` size `0x13c` | `0x8379C8 ldrb w8,[x19,#0x38]`→`0x8379D0 strb w8,[x9,#0x4]` 登録ViewInfo.isValidへ書く | [B] |
| B04 | `CameraPoseUpdater::exeActive` | `0x837F90` size `0x22c` | `0x837FB4 strb w8,[x19,#0x38]` mIsMainView=1; `0x838060 blr x8` movement; `0x838074 blr x8` calcCameraPose | [B] |
| B05 | `CameraPoseUpdater::trySwitchCamera` | `0x837A88` size `0x2ec` | `0x837D14 str x9,[x8,#0xa8]` poser->mViewInfo; `0x837D24 bl 0x833534` appear | [B] |
| B06 | `CameraPoser::appear` | `0x833534` size `0xe4` | `0x833550 str w8,[x19,#0x38]` active; `0x8335B0 blr x8` virtual start; `0x8335B4 ldr x0,[x19,#0xd0]` base collider | [B] |
| B07 | `FollowLimit::init` | `0x0C7640` size `0x2d0` | `0x0C76D8 mov w0,#0x490` collider size; `0x0C7700 bl 0x97215c` ctor; `0x0C7708 str x20,[x19,#0x190]` independent derived collider | [B] |
| B08 | `FollowLimit::movement` | `0x0C8E08` size `0x18e8` | `0x0C9A08 bl 0x833618` base movement; `0x0CA590 bl 0x972470` derived collider update, after guards | [B] |
| B09 | `FollowLimit::update` | `0x0CA8B0` size `0x1b0` | 複数のposer派生状態を書き換える。基底movementから`virtual update()`で呼ばれる経路は[D]。直接BLが無くてもvirtual経由で実行 | [B/D] |
| B10 | `FollowLimit::calcCameraPose` | `0x0CAA60` size `0x6c` | `0x0CAA74` Prev→`0x0CAA80` Post→`0x0CAA8C` internal 0xca7e0→`0x0CAAB4` derived collider pose clamp→`0x0CAAC8` Last | [B] |
| B11 | 追加補間helper（シンボルなし） | `0x0CA7E0` | `0x0CA814 bl 0x920a78` normalize(int,int,int); `0x0CA820` hermiteRate; `0x0CA854`/`0x0CA868` lerpVec; output `+0x38..+0x4c` | [B] |
| B12 | `CameraArrowCollider::update` | `0x972470` size `0x96c` | `0x972D7C` searchCollisionParts→`0x972D94` validate→`0x972D9C` updateNerve→条件つき再validate/invalidate | [B] |
| B13 | `alCollisionUtil::validate...` | `0x84DB44` | `0x84DB6C b 0x8475c8`。virtual getCollisionDirectorで対象を解決するラッパー | [B] |
| B14 | `CollisionDirector::validate...` | `0x8475C8` size `0x14` | `0x8475CC str x1,[x8,#0x8]`（+0x18が指す領域）; `0x8475D4 str x8,[x0,#0x8]`（Director自身） | [B] |
| B15 | `CollisionDirector::invalidate...` | `0x8475DC` size `0x0c` | `0x8475DC ldr x8,[x0,#0x10]`→`0x8475E0 str x8,[x0,#0x8]` | [B] |
| B16 | `CameraInputHolder::getInput` | `0x832530` size `0x18` | `0x832538 ldr x0,[x9,w1,sxtw #3]`; nullなら`0x832540 ldr x0,[x8]` default。添字チェックなし | [B] |
| B17 | `CameraDirector::setViewCameraInput` | `0x831F74` size `0x10` | `0x831F7C str x1,[x8,w2,sxtw #3]` slot直書き。添字チェックなし | [B] |
| B18 | `alCameraPoserFunction::calcCameraRotateStick` | `0x837130` size `0x7c` | `0x837148 bl 0x83309c` sceneInfo→inputHolder; `0x837150` index; `0x837154 bl 0x832530`; `0x837164 blr` input vfunc | [B] |
| B19 | `CameraTargetHolder::update` | `0x83AF70` size `0xf4` | 直接呼び出し元 `0x8319B8`。target自身のupdateは[D]のL49-L73 | [B/D] |
| B20 | `ClippingJudge::update` | `0x842BC8` size `0x9c` | `0x842C04 ldrb w9,[x0,#0x4]` isValidチェック。`0xA4CD6C` ClippingDirector::executeから直接呼び出し | [B/D] |
| B21 | `CameraArrowCollider::makeLookAtCamera` | `0x972E08` size `0xdc` | `0x972E7C ldr s8,[x20,#0x438]` collider側の現在長さを読み、`0x972EC8/CC` LookAtCamera.posへ書戻す | [B] |
| B22 | `CameraArrowCollider::start` | `0x972448` size `0x28` | `0x97244C str xzr,[x0,#0x438]` 毎回内部の押し戻し長さをクリア。衝突状態は可変 | [B] |

**仮想呼び出しに注意**：`FollowLimit::movement` / `FollowLimit::update` / `FollowLimit::calcCameraPose` への「直接BL数=0」は未使用を意味しない。`CameraPoseUpdater::exeActive`はVTableの`BLR`によって呼ぶ。逆解析で`BL`探索だけを行った結果を機能不存在の証拠に使わない。

## 5. 依存ポインタの監査表（NSOの特定命令で確認）

| オブジェクト | オフセット | 読み書きが見える場所 | 分離・監査の意味 |
| --- | --- | --- | --- |
| `CameraDirector` | `+0x30` poserSceneInfo | `createCamera 0x8318DC..E4` | clone生成時に元sceneInfoをposerへ設定 |
| `CameraDirector` | `+0x50` targetHolder | `update 0x8319B4..B8` | 本体更新の2回呼び出しは禁止 |
| `CameraDirector` | `+0x58` inputHolder | `setViewCameraInput 0x831F74..7C` | slot寿命と範囲保証 |
| `CameraPoser` | `+0xA0` sceneInfo | `0x8318E4`, `0x83309C` | 生成時にすでに元sceneInfoを捕捉 |
| `CameraPoser` | `+0xA8` viewInfo | `0x837D14`, `0x83714C` | indexと姿勢・投影参照の元 |
| `CameraPoser` | `+0xD0` baseCollider | `0x8335B4`, `0x833A30` | FollowLimit独自+0x190と別 |
| `FollowLimit` | `+0x150` 派生初期化オブジェクト | `0x0C76DC` | 型・所有権・sceneInfo参照のキャッシュは追加調査 |
| `FollowLimit` | `+0x178` 姿勢補間データへのポインタ | `0x0CAA84`, `0x0CA564` | 基底の補間と混同禁止 |
| `FollowLimit` | `+0x190` derivedCollider | `0x0C7708`, `0x0CA580` | 個別生成確認、衝突サービスは共有する可能性 |
| `CameraPoseUpdater` | `+0x28` viewInfo | `0x8379CC`, `0x837D10` | `isValid`公開を避ける必要 |
| `CameraPoseUpdater` | `+0x38` isMainView | `0x837FB4`, `0x8379C8` | Active化後の可視性副作用 |
| `CameraPoserSceneInfo` | `+0x20` inputHolder | `0x8330A0` | view1がnullならdefault入力を使う |
| `CameraPoserSceneInfo` | `+0x28` targetHolder | `0x8330AC` | マリオを読んでもtarget自体を重複更新しない |
| `CollisionDirector` | `+0x08` 選択中の参照 | `0x8475D4` / `0x8475E0` | 衝突問い合わせが共有状態へ書き込む |
| `CollisionDirector` | `+0x18` 配列ホルダー | `0x8475C8` | 共有Directorを直接書き替えることを確認 |

## 6. 再検証の実務ルール（Codex向け）

1. ファイル参照は`OdysseyDecomp@696db2ff`と`LunaKit@7489a59f`へ固定し、上表のGitHub URLの行番号・ソース内のメソッドを再確認する。フォーク/最新版との不一致は別途記録。
2. [B]については保有NSOの**全体SHA-256→build ID→各展開セグメントのSHA-256→dynamic symbol tableのmangled name・関数サイズ→該当VAの命令**の順に照合する。手順：[再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)。
3. ヘッダーのC++レイアウトとバイナリの`ldr/str`を照合する。`FollowLimit`はcpp未復元なので、**ヘッダーのメソッド宣言から振る舞いを推定しない**。
4. `BL`は直接呼び出し、`BLR`は間接/virtual呼び出し。VTableの内容を別途解析しない限り「呼び出し元なし」は「使用なし」ではない。
5. サイドエフェクトを主張する場合、`str/stp/stur`の書き込み先が**clone所有か共有Director/target/viewか**を分類する。共有状態が更新前後で一致しても、途中の観測・競合可能性は残る。
6. 既存の`creation=0`は枚挙値で、単独では全副作用の不存在を意味しない。新たな実機結果がなければ**未検証**として扱う。
7. 反証、build ID違い、関数サイズ違い、コード行変更があれば該当主張を暫定撤回し、本資料に新旧根拠と差分を記録する。

## 7. 特に危険な実装上の早合点

- `CameraDirector::update`を2回呼べば独立カメラになる：誤り。共有target情報やtarget collision等も更新する。[B02/S15]
- `FollowLimit`のColliderは基底`CameraPoser::mArrowCollider`と同一：誤り。`+0xD0`と`+0x190`は別のフィールド。[B06/B07/B08]
- 独立Colliderを新規生成したら衝突は読み取り専用：誤り。`CollisionDirector`の`+0x08`と`+0x18`側への書き込みを確認。[B12–B15]
- view1をActive化しても画面のみの変更：誤り。`isValid`はゲームのクリッピング対象。[B03/B04/S17]
- `CameraPoserSceneInfo`はposer生成後に差し替えても安全：未証明。`createCamera`は`init`前に参照を設定している。[B01]
- `ScopedObserverViewInfo`だけで独立姿勢/投影になる：誤り。元とprivateが同一の参照先であることを検査している。[S21]
- `movement`の後に`update`も呼ぶ必要がある：未証明。基底movementがvirtual updateを呼ぶ。[B08/S09]
- 描画hookが通ればすべて表示できる：未証明。カリングやTAS高速描画の別経路を考慮。[S05/S06/S17]

## 8. 次に実施すべき調査（作業単位に分解）

- **A：constructor／init参照追跡**：`0x8318DC..0x831914`後の`FollowLimit::init`全派生メンバーを調べ、各ポインタにsceneInfo/Input/Targetがキャッシュされるか書き込み先で判定。
- **B：起動パラメータ監査**：`FollowLimit::start 0x0C7E80`の分岐・必要な`CameraStartInfo`値・初回衝突・レール／水中の状態遷移を一覧化。
- **C：Collider問い合わせの復元保証**：`0x972D94–0x972DBC`の分岐のたびに`CollisionDirector +0x08/+0x18`のBefore/Afterを追跡。例外/早期return/ネストを区別。
- **D：下流の描画とカリング**：ゲーム全体の有効viewに影響させない方式と、view0側でクリップされたアクターの欠落に対する対策を検討。
- **E：所有権・破棄**：sceneHeapとclone subobjectsの破棄順、Scene終了・ステージ遷移・TAS停止/再開の参照寿命を検証。

この台帳は**コード実装許可を意味しない**。特にTAS実行中の完全な非干渉はゲーム実行比較を行って初めて評価可能。
