# TAS観賞用カメラ — 先行表示・非同期読み込み・アクター実行カリングの非干渉監査

調査日: 2026-11-01。対象: LunaKit `feature/tas-observer-camera`、SMO 1.0.0 `main-100`。**ユーザーが提起した「観賞用カメラがTAS用カメラより先を映して先行読み込みや非同期処理が起こり、TASが非同期化するのでは？」という問題へのP0調査。** NSO逆アセンブルと固定OdysseyDecompの対応のみ。C++変更、ゲーム/Yuzu/実機実行なし。

## 1. 先に結論と証拠の強度

**[B/D] 明確に確認できる**: `SceneCameraInfo`に観賞用viewを`isValid=true`として登録すると、`ClippingJudge`の視錐台判定は**有効な全viewの和集合**を採用する。新viewに映ったアクターが従来のカメラから見えなくてもカリング解除され得る。`LiveActor::endClipped`は実際にアクターをmovement executorへ再登録し、ヒットセンサー・音・effectの活動状態も変更する。この経路は**ゲーム進行/TASの状態を変え得る**。

**[B/D] 既存の並列経路も確認できる**: `ClippingActorHolder`は3分割の`updateAsync` workerを動かし、sead::Eventで待機してから`ClippingRequestKeeper::executeRequest`を処理する。したがって「非同期」という心配に現実の接点がある。ただし**workerの計算結果の反映順をEventで待機しており、追加viewがあるだけで未同期raceが発生するとは証明できない**。

**[D] カメラ位置によるstage/world資源先読みは今回未発見**: `Scene::initAndLoadStageResource`は`stageName,scenarioNo`を受けてStageResourceKeeperへ委譲。`StageResourceKeeper::initAndLoadResource`はその2値からMap/Design/Soundを生成する。`WorldResourceLoader::requestLoadWorldResource`はworldId経由でAsyncFunctorThreadを開始する。**この確認範囲に「cameraPosが遠くへ動くとstage resourceを要求する」経路はない**。全ゲームに存在しないとの証明でもない。

区分: [B] 提供NSO実命令、[D] OdysseyDecomp固定ソース、[I] 設計判断/条件付きの危険。**「TASズレが実機で確認された」という意味ではない。**

## 2. バイナリ同定と根拠

- main-100 SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`。
- Build ID: `3ca12dfaaf9c82da064d1698df79cda1` + 16ゼロ。
- text SHA-256: `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、VA 0。
- rodata SHA-256: `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`。
- data SHA-256: `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。
- OdysseyDecomp固定コミット: [`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。

重要なソース: [ClippingDirector.cpp L14–22, 79–100](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Project/Clipping/ClippingDirector.cpp#L14-L101)、[ClippingJudge.cpp L10–61](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingJudge.cpp#L10-L61)、[ClippingActorInfo.cpp L29–76](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingActorInfo.cpp#L29-L76)、[LiveActor.cpp L225–293](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/LiveActor.cpp#L225-L293)、[ViewInfoCtrl.cpp L68–124](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Project/Clipping/ViewInfoCtrl.cpp#L68-L124)、[ClippingRequestKeeper.cpp L19–42](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingRequestKeeper.cpp#L19-L42)。

## 3. 発見した実際のTAS干渉経路 [B/D]

~~~text
追加observerのViewInfo.isValid = true（仮に本来view1=falseだったとき）
      |
      v
ClippingJudge::update (0x842BC8)
    SceneCameraInfoにある全有効viewのCamera/ProjectionでFrustumRadarを更新
      |
      v
ClippingJudge::isJudgedToClipFrustumCore (0x842CFCほか)
    **いずれか1つ**の有効viewに入るとclip=false
      |
      v
ClippingActorInfo::judgeClipping / updateClipping
    clip判定変更 → startClipped/endClipped, またはrequest keeperへ予約
      |
      v
LiveActor::endClipped (0x90DBB8)
    mFlags->isClipped = false
    + hit sensor validateBySystem, effect/audio/screen point 更新
    + alActorSystemFunction::addToExecutorMovement(this)
      |
      v
次のgameplay actor movement / hit sensor / 状態変化（アクター依存）
      |
      v
TAS replayの状態差が生じ得る
~~~

**最重要**: この経路では`CameraDirector::update()`を二度呼ぶ必要も、`resourceLoader`を直接呼ぶ必要もない。**観賞用viewを既存SceneCameraInfoに有効登録するだけ**で、純正`ClippingDirector`の実行時にカリング結果が変わり得る。[D/I]

### 3.1 ClippingJudgeは全有効viewを使う [B/D]

`ClippingJudge::update` (`0x842BC8`) の実命令:

~~~asm
842be0: ldr x8,[x19,#0x10]    ; SceneCameraInfo*
842c00: ldr x0,[x9,x22,lsl #3] ; view[i]
842c04: ldrb w9,[x0,#0x4]     ; CameraViewInfo.isValid
842c08: cbz w9,0x842c40
842c0c: ldr x8,[x19,#0x8]     ; FrustumRadar* array
842c38: bl 0x843858        ; FrustumRadar::calcFrustumArea
~~~

`ClippingJudge::isJudgedToClipFrustumCore` (`0x842CFC`) は同様の`isValid`チェック (`0x842D3C`) 後、視錐台内なら`false`（clipしない）を返す。固定ソースの[ClippingJudge.cpp L36–61](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingJudge.cpp#L36-L61)と一致。

これは描画用の単なるrender visibilityではなく、`ClippingActorInfo::updateClipping`に投入される**アクター状態判定**。[D]

### 3.2 カリング解除でmovement executorに再登録される [D/B]

[LiveActor.cpp L225–293](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/LiveActor.cpp#L225-L293):

- `startClipped`: `mFlags->isClipped=true`、描画非専用（`!isDrawClipped`）ならhit sensorを`invalidateBySystem`し、`removeFromExecutorMovement`する。effect、shadow、model visibility等も変更する。
- `endClipped`: `mFlags->isClipped=false`、描画非専用ならhit sensorを`validateBySystem`して`updateHitSensorsAll`、**`addToExecutorMovement`**。音/効果/描画も復帰。
- したがってアクターが`isDrawClipped==true`等の例外状態なら、**必ず物理更新が増えるとは限らない**。しかしデフォルトの移動カリング対象であればTAS側の実更新集合が変わる可能性がある。[D/I]

NSO `LiveActor::startClipped 0x90DA68`の`0x90DA80 strb`と`endClipped 0x90DBB8`の`0x90DBCC strb`はそれぞれisClipped=true/falseに対応。[B]

## 4. これが単なる描画差ではない理由：カリング判定が並列実行される [B/D]

`ClippingActorHolder` (`0x840C54` ctor) は3つのtask/thread/eventセットを初期化するループを持つ。worker: `ClippingActorHolder::updateAsync(0x840EA4)`、メイン集約: `ClippingActorHolder::update(0x84107C)`。

- `updateAsync`は現在core id (`al::getCurrentCoreId 0xA2BD9C`)に基づいて登録アクター集合を3分割し、`ClippingActorInfo::updateClipping(ClippingRequestKeeper*, ClippingJudge const*)` (`0x841E6C`)を呼ぶ。**worker側は直接`LiveActor::endClipped`するのではなく要求を記録**。[B]
- workerが終わる際に`sead::Event::setSignal(0xB644B4)` (`0x840F54`)で通知。
- `ClippingActorHolder::update`はイベント`resetSignal(0xB644BC)`とworker起動後、`sead::Event::wait(0xB64480)` を経由し、最後に3分割の`ClippingRequestKeeper::executeRequest(0x843458)`を処理する。[B]
- [ClippingRequestKeeper.cpp L24–42](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingRequestKeeper.cpp#L24-L42)は、予約した`IsClipped/IsNotClipped`を順に各actorへ適用し最後に件数を0へ戻す。[D]

この構造により、**カメラによるカリング差分**が実際の並列workerの判定入力になり、メインへの反映を通じてアクター状態へ到達する。[B/D/I]

一方、`Event::wait`の同期があるので、**観賞用カメラを追加しただけでraceが起きること自体は断定しない**。別スレッドから`SceneCameraInfo`の姿勢をworker実行中に書き換えるobserverなら、明示的同期なしのデータ競合リスクは残る。[I]

## 5. view制御エリアもすべての有効camera viewを見るモードがある [B/D]

`ClippingDirector::execute(0xA4CD48)`は`ClippingJudge::update`に加えて`ViewInfoCtrl::update(0xA4D27C)`を呼び、結果が変われば`ClippingActorHolder::updateFarClipLevel(0x841A50)`を実行する。

[ViewInfoCtrl.cpp L68–124](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Project/Clipping/ViewInfoCtrl.cpp#L68-L124):

- `mCheckType==PlayerPos`ならプレイヤーの位置で`ViewCtrlArea`を評価（通常のデフォルト値）。
- `mCheckType==CameraPos`または`LookAtPos`なら、**すべての有効viewのcamera position / at**を見て`ViewCtrlArea`に入っているかを評価。
- 変更時`ClippingActorInfo::updateFarClipLevel`でactor clipping distance設定`_4a`を更新。[ClippingActorInfo.cpp L105–109](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Clipping/ClippingActorInfo.cpp#L105-L109)。

NSOで`ClippingDirector::startCheckViewCtrlByCameraPos(0xA4CDB0)`は`ViewInfoCtrl+0x30`へ1、`...ByLookAtPos(0xA4CDB8)`は2、`...ByPlayerPos(0xA4CDC0)`は0を設定する（`0xA4D4D8/0xA4D4E4/0xA4D4F0`）。**view-based far clippingという二重目の波及経路**だが、常に有効なのではなく設定モードによる。[B/D]

## 6. 通常のstage / world resourceの非同期読み込みを区別する [D]

[Scene.cpp L81–96](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp#L81-L96): `Scene::initializeAsync`は`init(info)`を呼ぶ。`Scene::initAndLoadStageResource(stageName,scenarioNo)`は`StageResourceKeeper::initAndLoadResource`にそのまま渡す。[StageResourceKeeper.cpp L7–16](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Stage/StageResourceKeeper.cpp#L7-L16)は`Map,Design,Sound`の3`StageResourceList`を生成。

[WorldResourceLoader.cpp L15–22, 120–136, 179–216](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/src/Sequence/WorldResourceLoader.cpp#L15-L22)では:
- `AsyncFunctorThread("WorldResourceLoader",..., loadResource)`を作成し、world idの要求で`start`。
- 読み込むリソースは`SystemData/WorldList`の`WorldResource`または`Scenario%d`から、`Name/Ext`のByamlテーブルを列挙して`tryLoadResource`。
- **この確認経路にcamera positionや観賞用viewの直接引数はない**。

つまり「遠方へ飛んだ観賞用カメラがステージチャンクを勝手に先読みする」説は**この資料の範囲では未確認**。一方、カリング解除されたactorの`endClipped`から先に、actor専用のresource/audio/effect等が新規要求を発行する可能性は、そのactor実装の個別解析が必要。GPU表示だけでも描画側の遅延初期化・VRAM・負荷を変え得るが、今回その下流関数の実呼出し先は未監査。[I]

## 7. 観賞用カメラの設計境界 / 実装前ゲート [I]

| 方針 | 静的な判断 |
| --- | --- |
| 追加view1を`SceneCameraInfo.isValid=true`にして全ゲームシステムから見えるようにする | **P0不採用**。全view和集合でアクターのmovementカリングが変わり得る |
| 観賞用専用`LookAtCamera`/行列を**ゲーム用SceneCameraInfoから隔離**し、描画時だけ使用 | **最優先候補**。ただしrenderer/LOD/occlusion/光・音がその行列を読んで他状態を書き換えないか追加監査が必要 |
| 描画用だけだからと既存アクターを`endClipped`して映す | **P0不採用**。movement executorとhit sensorが変わる |
| 描画時に`CameraDirector::update`や`ClippingDirector::execute`を追加実行 | **P0不採用**。共有シーン更新の重複と本書のexecutor変更が起きる |
| TAS主camは物理/カリング/入力に使用し、observerは**既に存在・実行中のactorのrenderingだけ**を変更 | **安全候補だが表示制限あり**。TAS側のfar-clipped actorや未生成resourceを観賞用で完全表示する保証はない |
| observer先行表示でフレーム落ちが生じてもTAS決定論的 | **未証明**。フレーム/時間依存の非同期処理、資源要求、scheduler、GPU側の副作用を別途検証 |

**設計上のトレードオフ**: ゲーム世界の「どこに飛んでも純正同等にアクターを表示」したい場合、純正のactor clipping解除を使えばTASシミュレーションの更新集合が変わり得る。逆にTAS更新集合の不変性を最優先すると、observer視点に映したい遠方actorがすでにclipされ、表示されない可能性がある。これを**描画-onlyでどう解くか**が残る。

## 8. オフライン検証

`/tmp/observer-nso-audit/text.o`が[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)でSHAを照合したNSO textから生成されていること。

~~~bash
llvm-objdump -d --start-address=0x842bc8 --stop-address=0x842d90 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x840c54 --stop-address=0x841158 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x840ea4 --stop-address=0x840f58 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x90da68 --stop-address=0x90dd48 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xa4cd48 --stop-address=0xa4cdb0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xa4d27c --stop-address=0xa4d4f8 /tmp/observer-nso-audit/text.o
~~~

再検証用`/tmp/observer-nso-audit/check_async_clipping.py`は**提供NSOの2ハッシュ、23命令ワード、10件のB/BLターゲット一致でPASS**。ユーザー環境で再現するなら以下の短い独立スクリプトでも確認可能:

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
for va,word in {0x842c04:0x39401009,0x842ca4:0x39401129,
                0x8410b4:0xd63f0100,0x840f54:0x140c8d58,
                0x90da80:0x39000509,0x90dbcc:0x3900051f}.items():
    assert unpack_from('<I',t,va)[0]==word,hex(va)
print('PASS: valid-view checks, worker completion and actor clip-flag mutations')
~~~

## 9. 残すP0

1. `ClippingActorHolder::updateAsync`の全worker→メインevent同期タイミングと`SceneCameraInfo`読取り中のobserver書き換え可能性。
2. `LiveActor::endClipped`後の個別actorのresource要求、同じフレームのgameplay更新順、actorの`on/off clipping` override副作用。
3. 観賞用render passを`SceneCameraInfo`本体に登録せず実現する際、render culling/LOD/occlusion/effect/audioがゲーム側の状態を変更しないか。
4. 純正TASとobserverで、ゲーム用のactive movement executor集合、clip flags、hit sensor、RNG、collision state、resource loading event、物理状態が一致するかという**明示的な後続検証**。今回は実行しない。

**要旨**: 遠方のカメラによる先行resource streamingそのものは未確認だが、**追加有効view→actor clipping解除→movement executor変更**はsource・NSOの両方に根拠がある。カメラ設計のP0を「衝突共有」だけでなく「ゲーム用frustum/actor実行カリング隔離」へ引き上げるべき。
