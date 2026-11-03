# TAS観賞用カメラ — 現状の要約・設計判断・次の作業

更新日: **2026-11-01**  
対象: LunaKit `feature/tas-observer-camera`、Super Mario Odyssey **1.0.0** (`main-100`)  
調査段階: **静的逆解析は進行中／観賞用カメラの独立動作・TAS非干渉は未証明**

> **この文書を最初に読む。** 多数の詳細な逆アセンブル監査を「何が分かった／何が危険／どの方式を進める／何を次に確認する」に整理した入口。正確な命令・オフセットの根拠は個別監査と[研究インデックス](TAS_OBSERVER_CAMERA_RESEARCH_INDEX.md)に残す。既存資料やコードは削除・書き換えない。

2026-11-03: Yuzu `37e2b99`で自前の1枚KCLに対するnative `checkArrow`が専用ringへ命中結果を書き、不命中・ゼロ方向・終了後のpointer消去も成功（`synthetic KCL result: status=0`）。triangleも成功。今回は通常camera種類が未対応で、その後のclone生成はpreflightで拒否された。実stageの壁判定・観賞用cameraは未接続。Opus向けの[引き継ぎ](TAS_OBSERVER_CAMERA_OPUS_HANDOFF.md)を参照。

2026-11-03: Yuzu `4dcf436`で自作三角形に対するnative hit/miss 5件が成功し、空private Arrow queryとcamera生成も成功。次に自前の1枚KCLを使い、native `checkArrow`が専用ringへhitを書き込む診断を追加。[対象と制限](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md#15-独立kclと専用ringを使ったnative-query診断2026-11-03)。新診断はYuzu・実機未確認、実stageの壁判定には未接続。

2026-11-03: 空の衝突問い合わせの成功に続き、同じ診断操作へ自前の1枚の三角形を使うnativeのhit/miss判定を追加。2種類の命中、3種類の不命中、geometryの値不変を確認する。実ゲームの地形・camera・scratch ringとは未接続。[詳細](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md#14-独立した三角形のnative判定診断2026-11-03)。Yuzu・実機未確認。

2026-11-03: Yuzu `d4481cd`で空private keeperへの2回のnative Arrow query、復元、private camera生成が成功（`empty arrow=0`、`primary unchanged=1`、`prepared=1`）。ユーザーも操作後の動作を確認した。[詳細と制限](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md#13-空のprivate-keeperを使うnative-arrow-query診断2026-11-03)。実地形の壁判定、観賞用カメラ、実機は未確認。

2026-11-03: 最新コミット`019c783`までの地形・holder調査を読み、代表命令を独立照合。未接続の[専用Arrow scratchと受付ガード](../include/camera/ObserverArrowScratch.h)を実装。1つのscratchに対する同時使用と再入、holder不一致・残容量0を拒否し、利用後にring内の参照値を消去する。ホストのASan/UBSanと対象アーキテクチャでコンパイル検証済み。**native hook/queryには接続しておらず、地形やholder寿命は保証しない**。1 holderに1 scratchという所有契約も実利用側で保証する必要がある。観賞用カメラはまだ使用不可。

2026-11-03: [KCL供給源の2系統 (§11)](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md#11-追補actor-collisionの2つのkcl供給源までbackward-slice2026-11-03)を実NSOで追跡。`initActorCollisionWithResource`のKCLは`Resource::tryGetKcl`戻りから、`WithFilePtr`は呼出元ポインタをそのまま`CollisionParts`へ渡し、下位serverが元アドレスを保持する。元KCL byte列の独立寿命を保障せず、Stage世代チェックだけでは不十分。Markdownのみ更新。

2026-11-03: [KCollisionServerのsource KCL借用関係 (§10)](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md#10-追補kcollisionserverはkclを所有コピーしない--source資源寿命の別ゲート2026-11-03)を実NSOで確定。CollisionParts+0x130のserverは0x50バイト確保されるが、server+0x10に元KCL先頭を保存し、+0x20/+0x28および内部PtrArrayに元KCL内の参照を保持する。serverの浅いコピーは独立geometryではなく、KCL byte列の実寿命は別条件。コード変更なし。

2026-11-03: [Arrow filterの直接calleeと満杯holderの条件付き不安全経路 (§9)](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md#9-追補純正trianglefilterの実call-graphとholder満杯時の条件付き危険経路2026-11-03)を実NSOから新たに確認。標準CameraTriangleFilterはTriangle→Actor model/ditherを参照し、仮想dispatchも含む。holder残容量0でもlower Arrow queryが必ず即終了する保証はなく、KCL hit次第で上位null result itemへ進み得る。実機クラッシュの観測ではない。observer側は容量不足を「衝突無し」とせずfail-closed。Markdown以外の変更なし。

2026-11-03: [Arrow結果の追加監査§8](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md#8-追補512件holderの完全な初期化ring内の生ポインタ段階的な安全契約2026-11-03)で、holderの512×0xA0=0x14000 Bプールと512×8=0x1000 Bのpointer tableが一連の確保に収まること、ring内のKCL header/prism参照、filter前後の結果生成順を実命令で照合。非blocking Quiesceだけでnative地形借用を安全にする案は採用しない。後段の実機検証は未実施。コードへの変更なし。

2026-11-03: Arrow結果の[プール再利用・Triangle内部の元地形ポインタ3本・後段filter](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md#7-追補結果holderのプール再利用とtriangleが保持する地形ポインタ2026-11-03)を実NSOで追補。private ring/holderだけで寿命は閉じず、取得中に値へ変換する必要がある。追加27命令は提供NSOで手元照合済み。ユーザー指定によりverifierの変更は `5397e1c` で撤回し、変更をMarkdown資料のみに限定。observer query/start/renderは未実装、Yuzu/実機は追加実行していない。

2026-11-03: 純正Arrow衝突wrapperの結果holder・固定ring・filter callbackを実NSOで追跡し、純正の変換を保ったまま観賞用だけ別ringを選ぶ[静的な候補と必要条件](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md#6-追補純正wrapperのままringを選択する候補と再入条件2026-11-03)を追加。holderとringは再入・寿命を別々に守る必要があり、未実装・未実行。

2026-11-03: `8667ed3`のYuzu記録では、保持された11組の通常衝突検索について中心・半径の検査が通った。続くYuzuの同一TAS 2回分で、保持された終盤8フレームの通常カメラ値が一致した。[結果と制限](TAS_OBSERVER_CAMERA_PHASE_TRACE.md#two-yuzu-tas-samples)を参照。導入したビルドには総フレーム数が記録されておらず、実機・全体の再現性も未確認。観賞用カメラ自体はまだ動作しない。

2026-11-03: 利用者の要望に合わせ、候補数・検索球・collider更新の開始と終了・開始時のflag・二つの入力位置を[同じPhase trace](TAS_OBSERVER_CAMERA_PHASE_TRACE.md#combined-collider-diagnostics)にまとめた。ログを一括整理するスクリプトも追加。新しい複合診断はビルド／ホスト検証済みで、Yuzu・実機・TAS非干渉は未確認。

2026-11-03: Yuzu `813cf64`で純正の検索球を記録できた。引き続き同じ純正検索の戻り直後に候補数・容量だけを記録する診断を追加。[結果と制限](TAS_OBSERVER_CAMERA_PHASE_TRACE.md#native-candidate-count-after-search)を参照。追加検索・候補ポインタの保持は行わない。新しい件数記録はYuzu未確認で、Sceneや個別地形の寿命・TAS非干渉も未証明。

2026-11-03: [Phase trace](TAS_OBSERVER_CAMERA_PHASE_TRACE.md#native-camera-search-sphere-trace)に、純正カメラがすでに計算した地形検索範囲の数値記録を追加。純正の検索は元の引数で一回だけ実行し、追加の地形検索は行わない。検証済み1.0.0以外はhookを拒否する。Yuzuでの新しい記録・TAS非干渉は未確認。

2026-11-03: 通常更新中のカメラと衝突管理の呼出し順を調べる[Phase trace](TAS_OBSERVER_CAMERA_PHASE_TRACE.md)を追加。地形ポインタには触れず、ステージ更新と同じthread上の呼出しを値だけ記録する。ビルドとホスト検証は成功、Yuzuでの動作は未確認。

2026-11-03: 最新調査を取り込み、実Nerve entryへのフックと引数を修正し、別のSequence/Stage破棄入口も診断対象に追加した。[実装と残る制限](TAS_OBSERVER_CAMERA_DIAGNOSTIC_LEASE.md#dispatch-correction-and-expanded-diagnostic-2026-11-03)を参照。静的検査とビルドは成功、Yuzuでの新しいフック動作は未検証。Quiesceは利用中readerの終了を保証しないため、地形借用は未解禁。

2026-11-02更新: [G1b診断lease](TAS_OBSERVER_CAMERA_DIAGNOSTIC_LEASE.md)は既にゲーム内hookへ接続済みで、Yuzuのa0098ca/de0ad52後のtraceを取得。後者ではworker入口までQuiescingが確認できず、Hakoniwaのhook先が実Nerve entryと異なることを特定した。native地形借用・Native衝突・観賞用描画の安全性はまだ未証明。

## 資料を取り込んだ後の独立確認と判断

手元の1.0.0 NSOの全体・textハッシュを照合し、カメラ生成時の共有scene info、viewの有効判定、衝突時の共有領域への書き込み、主描画とChromakeyの同じスタック引数、GPU query結果のeffect状態への経路を個別に逆アセンブルして確認した。選んだ命令の照合は `scripts/verify_observer_research.py /path/to/main-100`（Python `lz4` が必要）でも再実行できる。手元の1.0.0では対象命令が一致し、別バージョンのNSOは同一性検査で拒否した。**これらは一部の静的証拠の確認であり、資料全体の検証や実行時の安全性の証明ではない。**

この根拠に基づき、観賞用viewをゲームへ有効登録する方式、共有衝突状態の対策なしに複製カメラを開始・更新する方式、描画の追加実行は現段階では採用しない。主描画のローカルCamera/Projectionを使う方式は調査候補として採用するが、GPU→CPUのフィードバック、参照寿命と他の利用者を確認するまでゲームへの接続は行わない。未開始cloneの生成成功は、開始や更新の安全性を意味しない。

追加で分岐を追うと、`StageScene::drawMain` の `0x4CCE10` は条件によって `drawView` を飛ばして `0x4CCEF8` へ進み、別の条件が成立すればChromakey描画だけが後続する。そのため `drawView` の呼び出しだけをフックしてローカルカメラを差し替える方法では、その分岐を覆えない。実際にこの組み合わせへ到達する場面と表示影響は未確認。また終了経路では `0x4CD1AC/0x4CD1B4` でローカルProjection/Cameraを破棄する。描画側がポインタを保持する点と合わせ、破棄後に読まれないことの証明が引き続き必要。

### 2026-11-02 追補：検索skipでもNerveからNative Arrow queryへ

[追加監査](TAS_OBSERVER_CAMERA_SKIP_FLAG_NERVE_NATIVE_ARROW_QUERY_AUDIT.md)で、Collider+0x48DのIsInvalidSearchCollisionPartsが候補検索・PtrArrayの一時validateだけを飛ばし、Nerve更新→active keeperのcheckStrikeArrowを必ずしも停止しないことを実ARM64/実vtableで確認。partsが存在すれば共有KCollision ringへ波及し得る。**skipフラグをNative衝突停止策にしない**。Collider+0x48Cは別の制御フラグ。G1b/PhaseTrace/G2aを先行、Observer native query・start・renderは未解禁。

既存[衝突状態機械](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)のskip時Director非書込みはsearch/validate区間に限る。Nerve経由の間接書込や早期return前のCollider内部storeを含む完全read-onlyの意味ではない。

### 2026-11-02 追補：将来の専用KCollision scratch案

[下位KCollisionServerのwrite set監査](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md)で、固定.data ringは上位CollisionParts wrapperで選択され、下位checkArrow本体は渡されたring・任意の出力引数・stackに直接書くことを再確認。将来専用ringを渡す下位Native利用は**共有scratch競合を減らす代替候補**だが、行列変換・filter・ヒット結果の変換を再現する高コストな手段。現時点で推奨を切替えず、まずG1bとgameplay衝突との逐次・非再入同期を確認する。

### 2026-11-02 追補：E3にもdelete専用AsyncFunctorThreadが存在

[E3 worker・pre-start停止監査](TAS_OBSERVER_CAMERA_E3_ASYNC_DELETE_PRESTART_GATE_AUDIT.md)にて、実NSOから`E3Sequence+0x1D0`のAsyncFunctorThreadが`0x50BAFC E3Sequence::deleteScene`を実行し得ること、`0x50D3B4`でstartし`0x50D3D0`でisFinishedすることを確認。`+0x1C8`は別worker。E3の`deleteScene`が**内部でdestructorを直接BLRする**のは従来確認どおりだが、E3の削除が全体として同期的という意味ではない。

`0x50D330`のfirst-step分岐で`Sequence+0x78`を`0x50D358`でnull化して戻り、後続の条件成立時にworkerを起動する。**E3のG1b観測には0x50D350/0x50D3B4を追加**。既存の`0x50BAFC`入口traceはworkerが既に起動した後なので停止ゲートには遅すぎる。Scene null化・worker完了はborrow済みCollisionPartsの終了を保証せず、C++/Yuzuは今回未実施。

### 2026-11-02 / b8f7a27最新Yuzu G1b：削除前イベントのフック不一致

[今回のNerve dispatch監査](TAS_OBSERVER_CAMERA_G1B_MISSING_PREDELETE_NERVE_DISPATCH_AUDIT.md)で、Hakoniwaの既存Hook `0x5119C4/0x511A60`が通常Nerve実entry `0x511ABC/0x511AEC`を捕捉できないことを実NSOのvtableと命令から確認。Nerve実entryは`x1=NerveKeeper*`から`state=[x1]`を取り、元methodを呼ばず同じ本体を実行する。従来のHook関数byte hash・install成功だけでは起動を保証しない。Yuzu `de0ad52`後の記録では`#2531 Active/readers0`、`#2532 worker Quiescing/readers0`、`#2533 destructor Quiescing/readers0`で、pre-worker停止は未確認。**次のCodex最小修正は2サイトとcallback ABIの一致・G1b再試験**。E3未記録はHakoniwa遷移時には当然あり得る。Native地形/query/start/renderは未解禁。

### 2026-11-02 / G1b次の静的ゲート：Nerve owner・保留Scene・フィルタ盲点

[詳細](TAS_OBSERVER_CAMERA_G1B_NERVE_OWNER_PENDING_SCENE_AUDIT.md)。0x959600でNerveKeeper+0にstateを保存、実Nerve entryはx1経由でこれを読む。state+0x20はworkerが読むScene欄と一致。ただし0x50F044の更新対象はSequence+0x408（24B NerveExecutor）であり、削除stateは別のSequence+0xF0（64B）。**これを削除準備がScene movementより先に動く根拠としては使わない**。またbase Sequence+0x80にpending Sceneがあると0x9F2078で+0x78に再配置し、null化後でもmovementが起こり得る。現filterはQuiescing後のMovementBegin/End・DummyRejectを隠すため、**最初のpost-quiesce movement/rejectを保存してからG1b Yuzu判定**。E3は0x50D1EC→0x50D330の直接BL確認済み。C++実装・Yuzu試験は行っていない。

### 2026-11-02 / G1b削除stateの実行元と中間待機Nerveを追跡

[Sequence Nerveから削除stateへ至る橋渡し監査](TAS_OBSERVER_CAMERA_HAKONIWA_DELETE_STATE_DISPATCH_BRIDGE_AUDIT.md)で、HakoniwaSequence+0xF0の削除stateは0x50ED40/0x50ED58等でSequence Nerve表へ登録され、selected state virtual+0x30→0x9597D4→state更新0x9595D4→0x511ABC/0x511AECへ達することを実NSO/.dataで確定。`+0x408`の別Nerveと混同しない。**base Sequence::update(0x9F2060)内の通常経路ではScene::movement（0x9F2098）から戻った後のNerve更新（0x9F20AC）に連なる**。全thread/全entryを網羅した保証ではない。

Prepare `0x511ABC`の`state+0x31`がゼロなら直接Delete Nerve `0x511AEC`へ、非ゼロなら`0x511B4C→0x5119F0`の中間待機へ移る。固定622msや毎frame直接削除を仮定しない。CodexのG1b最小修正は**2 hook entry＋Nerve ABI＋停止後最初のmovement/reject記録**。G2b native地形borrow・query・renderは未解禁。

### 2026-11-02 / G1b中間Nerveの選択は通常初期化で確定

[中間Nerve flag/ready監査](TAS_OBSERVER_CAMERA_HAKONIWA_WAIT_NERVE_FLAG_READY_AUDIT.md)で、通常のSequence側削除state設定`0x510304`の`w3=1`が`0x5119BC`から`state+0x31=1`へ格納されることを確認。`0x5119A8`の直接呼出し先10件のうち他9件は`w3=0`。従って通常のこの初期化が行われた+0xF0 stateではPrepare後の中間Nerve `0x511B4C` が選ばれる（後続上書きや他NSOは未網羅）。

中間Nerveは`Scene+0xC0`を参照し、`0x80C130/0x80C178`で元ゲーム側の初期化/更新を行う。ready判定`0x80C1BC`は関連`+0x68`がnullならtrue、non-nullなら`+0x40`フラグで判定し、満たせなければreturn。中間状態を選んでも固定時間待つとは限らない。**Observer側はQuiescing後の借用だけを停止し、原ゲームのScene処理を凍結しない**。C++・Yuzuは今回変更/実行していない。

**同監査の追加追跡**：削除state`+0x34`へは通常経路で0/75が入り、Wait Nerveのready後`0x511A38→0x9D0F5C→0x9E2260→0x9EDA18→0xA83868→0xA9615C`と下位処理に渡される。厳密な単位は未確定で、**75をworker開始までの固定安全猶予と見なさない**。Observer側の停止で元ゲームのWait Nerve呼出しを止めない。

### 2026-11-02 / E3補助worker二重完了・返値・早期Nerve入口の注意

[新規実命令監査](TAS_OBSERVER_CAMERA_E3_HELPER_WORKERS_READY_RETURN_EARLY_GATE_AUDIT.md)：E3+0x1E0は内部+0x8/+0x10の別AsyncFunctorThreadを持つhelperで、`0x50D3B4`で**Stage削除worker +0x1D0を先にstart**してから`0x50D3C4`で2本の完了を検査、続いて削除worker自身のfinishedを見る。補助worker完了は削除開始を抑止するbarrierではない。また`0x50D330`のreturn falseは`E3+0xB0 Scene==null`、`Scene+0xC0==null`、worker finishedで発生し、削除完了の証拠に使えない。

現E3DeleteState hook`0x50D330`はworker前だが、caller`0x50D13C`ではそれより先に`0x9D0F5C/0x80C130`のScene関連処理があり得る。**追補訂正**：0x50D13Cを共有する5 NerveはいずれもDestroy系とRTTI確認済み。対象Scene値・epoch一致を確認した早期value-only観測候補へ格上げ。今回もC++変更／Yuzu実行なし、native借用は禁止継続。

### 2026-11-02 / E3 Destroy専用RTTIとresource workerを特定

[新規監査](TAS_OBSERVER_CAMERA_E3_DESTROY_NERVE_RTTI_RESOURCE_WORKERS_AUDIT.md)でE3の0x50D13Cを共有する5 Nerveは**すべてDestroyToReboot/Reset/Miss・Destroy・DestroyToReload**とtypeinfo+rodataから実証。『共用なので非削除Nerveまで止める』という懸念は、この5つに関して訂正。現0x50D330より前で、0x9D0F5C/0x80C130の元ゲーム処理にも先行する0x50D13C入口を、**対象Scene値のみによる早期G1b観測候補**とする。ただし別thread、間接caller、Scene寿命の保証は未証明。

E3+0x1E0の2 workerは実名LoadHomeStageResourceThread/WolrdResourceThread、callbacks 0x50A454/0x50A618。プレイヤーモデル・Sand/City home stage resources・SystemData/WorldList関連で、完了後にhelper経由で再startされ得る。直接のCollisionParts参照は確認されていないが、下位resource heapの副作用は未解明。今回もC++変更／Yuzu実行なし。

### 2026-11-02 / P0: E3とHakoniwaのSequence destructorが直接StageSceneを破棄

[新しい15 Nerve・Sequence destructor監査](TAS_OBSERVER_CAMERA_SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT.md)。E3Sequence::~（0x50AF7C、vtable 0x1D96430）はE3+0xB0 Sceneが残っていれば0x50AFF8でScene deleting destructorを直接呼ぶ。HakoniwaSequence::~（0x50E428、vtable 0x1D96FF8）も同様に0x50E4ACから直呼出し、かつready待機中に0x810E2Cの追加処理がある。**どちらも通常Delete Nerve / Stage削除workerのフックを通る必要がない**。既存Stage dtor入口0x4C85F8は観測点としては有効でも借用停止には遅い。

E3のRTTI名付きNerveは15種で、0x50D13Cへ直接分岐するDestroy系は5種。別のDestroyToRebootEndは0x50DEA4→0x50D3F0でStage+0xB0の直接deleteは持たない。**追加G1b候補はSequence destructor入口0x50AF7C/0x50E428のtarget Scene値のみの診断**。C++変更/Yuzu実行はしていない。四つの早期ゲートで全native parts寿命を証明したわけでもない。

**StageScene destructorの2入口**：vptr+0x08`0x4C8474`（通常destructor）、+0x10`0x4C85F8`（deleting destructor）。現traceは後者のみhookし、内部`0x4C8608`から通常dtorへ入る。今回のSequence dtorが用いるvirtual+0x10は捕捉するが、他virtual呼出しで通常dtorへ直接入る可能性のカバレッジは未証明。詳しくは[上記監査](TAS_OBSERVER_CAMERA_SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT.md)。

### 2026-11-02 / Actorの個別parts失効を確認・G1b合否条件を再整理

[個別CollisionParts監査](TAS_OBSERVER_CAMERA_ACTOR_COLLISION_PARTS_LIFETIME_GATE_AUDIT.md)で、native CollisionParts ctorの直接caller 2件がActor初期化`0x8DB59C/0x8DB6C8`と確定、0x170B確保してLiveActor+0x80に保存。`LiveActor::makeActorDead(0x90D6A8)`はこのpartsの`invalidateBySystem(0x847B4C)`を呼び、system有効flagを消してOctreeリスト更新へ進み得る。`makeActorAlive(0x90D53C)`は逆にvalidateする。**StageSceneが生存していることと個々のpartsの有効性は独立**。その場でfreeされたとは断定しない。

[G1b/G2b合否マトリクス](TAS_OBSERVER_CAMERA_G1B_COVERAGE_ACCEPTANCE_MATRIX.md)に、Hakoniwa/E3通常の削除Nerve・Sequence本体destructorの4前停止候補と、通常Stage destructor入口は既存hookの対象外という差を記録。現traceのpointer-only ABA、`tryQuiesce`CAS成功結果をイベントに保存しない曖昧さ、Quiescing後movement/reject完全抑制、ring上書きとdropped=0の解釈も明文化。これらをG1bで検査するまではNative借用/queryを許可しない。

### 2026-11-02 / Scene+0xC0の用途をAudioDirectorと同定

[Audio finalize/stopAllSe監査](TAS_OBSERVER_CAMERA_AUDIO_FINALIZE_STOPALLSE_LIFETIME_AUDIT.md)で、`al::Scene::~Scene(0x9CE52C)`がScene+0xC0を`AudioDirector::finalize(0x80C1DC)`へ渡すことを動的シンボル＋BLで確定。Hakoniwa中間Nerve・E3 handler・両Sequence destructorの`0x80C130/178/1BC`は**音声の非同期終了開始／更新／完了**で、`AudioDirector+0x68→AudioEffectController+0x40`のフラグを検査していた。**Native地形のreader・heap・Octreeの同期ではない**。

削除state+0x34の0/75は`al::stopAllSe(Scene const*,unsigned int)`の引数へ渡され、`SePlayerGroupKeeper/SePlayer/SeRequest`の停止操作に伝播する。したがって75は観賞用カメラの安全待機フレームではない。実NSO再検証は14シンボル・35命令・21分岐一致。C++変更/Yuzu実行なし。

### 2026-11-02 / E3 DeleteStateより前の処理を実シンボルで完全列挙

[新規0x50D13C前段監査](TAS_OBSERVER_CAMERA_E3_PREDELETE_FIRST_STEP_AUDIO_ONLY_AUDIT.md)で旧E3 hook 0x50D330より前（0x50D13C〜0x50D1E8）の直接BLを全列挙。9本の実ターゲットはfirst-step、WorldWarp、stopAllSe、AudioDirector finalize開始、isNerve(3本)、stopAllBgm、rs::procForRestart。restart処理内の8直接B/BLもAudio/BGM/Ducking系。**この直接call範囲からSceneやCollisionPartsの直接破棄へは進まない**。音声終了フラグは地形生存の同期ではないのでG1b独立検証は継続。Stageを直接破棄するSequence destructor 0x50AF7C/0x50E428の迂回経路は残る。

### 2026-11-02 / AsyncFunctorThread::~のOS WaitThreadとStage直破棄順序

[新しい実vtable/PLT監査](TAS_OBSERVER_CAMERA_ASYNC_THREAD_JOIN_ORDER_VTABLE_AUDIT.md)で、AsyncFunctorThread D1/D0`0xA2BBE4/0xA2BC08`が内部sead::Threadのvptr+0x50=`quitAndWaitDoneSingleThread(false)(0x75B120)`を呼び、quit→waitDone→OS WaitThreadへ接続されると確定。OS PLT GOT`0x1E4DA98`は実DT_JMPRELから`nn::os::WaitThread`と証明。

**しかしE3Sequence::~はStage virtual deleting`0x50AFF8`の後にhelper/AsyncFunctorThread dtor（Stage delete workerは`0x50B050`）、HakoniwaSequence::~もStage virtual deleting`0x50E4AC`の後に削除state dtor`0x50E52C`→worker dtor`0x51192C`**。よって「Sequence dtorのOS joinによって借用Scene寿命は安全」は明確に不可。先行G1bのQuiesce・reader drain/非blocking確認が必要。新しいYuzu/C++実装はしていない。

### 2026-11-02 / G1bの現在のCASはQuiesce後のReader drainまでは保証しない

[最小反例モデル](TAS_OBSERVER_CAMERA_G1B_LEASE_LINEARIZATION_COUNTEREXAMPLE.md)を実行。現`ObserverDiagnosticLease`の`tryQuiesce`はreaders>0でもCASが成功し、Observer側のhookはゲームのdestructorを待たせない。抽象スケジュール`A(Q前のReader取得)→Q(readers=1でQuiesce成功)→D(Stage破棄)→R(解放)`が成立し得る。有限モデルの6順序中1件の反例として再現し、同epochのQuiesce後取得成功は0件。**入場拒否が正しいことと、進行中Native borrowerが0であることは別**。DummyLeaseはpointerを借用しないため、これは実Yuzu UAFの主張ではない。Native pointerをborrowするG2bでは明確な早期drain契約またはowned snapshot設計が必須。

### 2026-11-02 / G1b hookの静的実装カバレッジはFAIL 7

[自動カバレッジ監査](TAS_OBSERVER_CAMERA_G1B_STATIC_HOOK_COVERAGE_FAIL_AUDIT.md)：現 `ObserverSceneTraceSite.h` には依然Hakoniwa standaloneの誤site2、Sequence本体直接Stage破棄2とStage normal dtorの未hook、両Callbackの単引数ABIが存在し、**5 site+2 ABI = 7不合格**。[fail-closed checker](../scripts/verify_observer_hook_coverage.py)を追加。NSOハッシュPASSはHookが正しいという意味ではない。C++ゲーム変更/Yuzu実行なし。

### 2026-11-02 / 似た仮想D0呼出しの誤同定を5件除外

[間接delete対象のx0出所監査](TAS_OBSERVER_CAMERA_VIRTUAL_DELETE_OPERAND_PROVENANCE_AUDIT.md)で、E3 SoftReset3件・E3 exeLoadStage1件・Hakoniwa exeLoadStage1件は**+0xB0 Stageではなく別コンポーネント**をvirtual D0へ渡していると実命令で確定。E3 exeLoadStageはStage load後にx0を+0x1B0の値へ明示的に上書きする。通常worker2件とSequence本体dtor2件は実SceneをD0へ渡す。別の9サイトread-only verifierを追加し局所プロビナンスをPASSで確認。静的に全間接呼出しを列挙したわけではない。

### 2026-11-02 / Actor CollisionPartsのメモリはcurrent heapから確保

[Actor parts allocator監査](TAS_OBSERVER_CAMERA_COLLISION_PARTS_ALLOCATION_HEAP_CONTEXT_AUDIT.md)で、生成2サイトとも`operator new(size=0x170)(0x72CBD8)`→native`sead::HeapMgr::getCurrentHeap(0x74608C)`→heap vptr+0x30のallocへ達することを実命令＋symtabで確認。Scene heapを直接指定するoverloadではない。これによって**Actor+0x80 pointerの存在は、対象heapやmemory lifetimeを保証しない**と確定。Actor invalidation、heap破棄、同時のOctree再配置が別々のG2b条件。追加実行時検証は未実施。

## 2026-11-02 更新：GitHub最新コードと地形借用の静的解析

この文書の下側は**2026-11-01までの静的研究の要約**。その後、GitHubで`ObserverPrivateClone`、`ObserverPrivateCollision`、独立入力、Stage世代管理、描画用mailbox等の**診断用C++実装が追加**された。ユーザーのYuzuでは未登録・未開始cloneと空の専用CollisionDirectorを構築し、その後もゲーム画面とマリオが動作した。後続の`ObserverPrivateColliderCheck`もYuzuで`collider=0`（Matched）を記録し、試験後にゲームが動いているとの報告を得た。実機では未実行。**地形は未接続、衝突・start・update・観賞用描画は未実行、TAS非干渉は未証明**。

**2026-11-02の新しいP0**：

1. [既存地形のborrowed PtrArray / Octree範囲収集監査](TAS_OBSERVER_CAMERA_BORROWED_COLLISION_GEOMETRY_AUDIT.md)：実NSOで**元`CollisionParts*`を別Octreeへ登録すると、元所属リストを動かす命令**を確認。代わりに`CollisionDirector::searchCollisionPartsWithSphere(0x84758C)`で元Octreeを範囲列挙し、観賞用だけが所有する`PtrArray<CollisionParts>`に**非所有のポインタを収集**する候補を導いた。`validateCollisionPartsPtrArray`は専用keeperへ借用配列ptrを設定するが、`invalidate`しても借用ptrは残る。初手は**地形参照だけ収集、native衝突queryなし**。
2. [Stage世代と借用ポインタ寿命の監査](TAS_OBSERVER_CAMERA_SCENE_EPOCH_BORROWED_POINTER_LIFETIME_AUDIT.md)：`ObserverCloneRequest`/`ObserverPreparedClone`のatomic世代管理は古い公開結果を拒否できる一方、`get`で返した`CameraTicket*`や借用`CollisionParts*`が破棄までliveである保証にはならない。Scene破棄に先立ち新規要求を止め、参照する処理を終了・待機し、同Stage所有の配列/Directorを安全に退役させる必要がある。

**共有scratchの追加確認**：[KCollisionリング監査](TAS_OBSERVER_CAMERA_KCOLLISION_RING_WRITE_AUDIT.md)の2026-11-02追補で、**球・矢印・プレイヤー用球・円盤の4経路**が同じ`.data 0x1DD9498`を使うと実命令で照合。**カメラの矢印queryだけを排他しても、他形状のゲーム側queryとの競合は除外できない**。本物のcollision queryは引き続き未解禁。

**直近の検証順**：①`ObserverPrivateColliderCheck`のYuzu試験は成功、実機は未確認。②固定地形の範囲列挙前にSceneとpartsの寿命・同期地点を確認し、元Director/list/parts所属が変わらないか検証する（まだnative collision queryしない）。③Stage出入りの参照失効と、④`KCollision`共有scratchの非再入/スレッド同期を確認してから最小衝突queryを検討する。観賞用描画のGPUフィードバックは別P0で、単一pass行列差替え方式が研究候補のまま。

この追記は**研究成果の更新のみ**で、C++・ゲーム実行・Yuzu実行を行っていない。

### 2026-11-02 追加解析：Codexを消費せず解決した静的仕様

- [純正CameraArrowCollider候補検索・一時keeper切替監査](TAS_OBSERVER_CAMERA_NATIVE_CANDIDATE_SWEEP_KEEPER_SCOPE_AUDIT.md)：`CameraArrowCollider::update`の検索範囲は**2点の中点・両点の半距離・4補助点までの最大距離**で決まる。元の`IUseCollision`→`CollisionDirector`を使って球範囲検索し、`getCollisionPartsPtrArray`で旧状態取得→`validate`で現在の候補配列を一時有効化→Nerve計算→以前のPtrArrayを`validate`し直す／存在しなければ`invalidate`。**純正にもこのスコープ付きパターンが実在**。ただし`invalidate`はkeeperに残るborrowed array pointerまで消さないので所有期間を守る。
- [AsyncFunctorThread完了フラグとpre-delete停止点監査](TAS_OBSERVER_CAMERA_WORKER_COMPLETION_PREDELETE_GATE_AUDIT.md)：`HakoniwaStateDeleteScene::exeDeleteScene`はfirst stepにworkerを起動し、`AsyncFunctorThread+0x18`の完了byteで次のSequence状態へ進む。ただし**native collision readerの完了ではない**。`exePrepare`はbase`Sequence+0x78`のScene参照を先にnullにするが、workerは別`state+0x20`のScene ptrを保持。E3は別の専用workerから削除関数が呼ばれ、その関数内でdestructorを直接呼び得る。
- **次にCodexへ渡す最小単位**：**地形ポインタを一切使わないG1b**（`observerReaderCount`、`epoch`、`Active/Quiescing/Retired`の診断用状態と、`exePrepare／worker start前／E3破棄入口／StageScene deleting destructor`での非ブロッキング記録）。**destructor内でjoin/Mutex/Event.waitは禁止**。観測した全経路でreader=0と停止順を確認するまで、native地形検索・query・観賞用カメラ開始は解禁しない。

本追補は**実NSOの命令照合とGitHubの静的解析のみ**。追加のYuzu/実機試験・C++変更を実施した意味ではない。

### 2026-11-02 追加解析：動的地形の更新経路を直接照合

[動く地形のMatrix・Octree所属更新監査](TAS_OBSERVER_CAMERA_DYNAMIC_PARTS_OCTREE_MOVEMENT_AUDIT.md)では、`CollisionDirector::execute(0x847574)`が**active keeperのvirtual movementを実行**すること、`CollisionPartsKeeperOctree::movement(0x84B264)`が動的partsのvalid状態・boundingによりOctreeリストを切離し／再配置すること、`CollisionPartsKeeperPtrArray::movement(0x84B9D8)`が**RETだけ**であることを実NSOから確認した。従って、**main CollisionDirectorをobserver用PtrArrayへ切替えたままゲームのexecuteが走れば、本来のOctree更新をskipし得る**。元Directorはbase Octreeの候補検索だけを使い、候補PtrArrayのactive切替はprivate Director側だけで行う。さらに`CollisionParts::syncMtx/updateMtx`も行列・半径・検証フラグと連動するため、**動く地形はStageが生存するだけでは安全な読取snapshotにならない**。

この追加監査も**静的解析のみ**。ステージ更新でOctree再配置の完了タイミング、collector callbackとの排他、実ゲームのreader/dtor順はまだ未検証で、Native query・観賞用カメラstart/renderを有効化する許可ではない。

### 2026-11-02：純正候補128件上限と現在の診断フックの順序

[128件の候補上限・検索フェーズ監査](TAS_OBSERVER_CAMERA_128_CANDIDATE_NATIVE_PHASE_GATE.md)で新たに確認：

- `CameraArrowCollider`生成時に`sead::PtrArrayImpl::setBuffer(128,this+0x30)`を実行。`pushBackCollisionParts(0x972DDC)`は候補件数が128以上なら**エラーを報告せずreturn**。nativeと「最大128件が一致」しても、**129件目が存在しなかったことは証明できない**。
- 現LunaKitの`RunTasHookScene`ではclone生成診断3種類は`orig(scene)`（純正`Scene::movement`）より**前**に動く。この場所へ地形検索を単純に追加すると、同フレームの動的地形/Octree更新完了が保証できない。`orig(scene)`の後も描画バッファの新しい非同期workerが始まっており、何でも安全に読める停止地点ではない。
- 既存[`scripts/verify_observer_research.py`](../scripts/verify_observer_research.py)に**44命令**の新しい読み取り専用チェックを追加（Native候補容量・検索球/keeper復元・動的Octreeのmovement）。ローカル`text.bin`では**44ワード/10分岐先PASS**。**これはruntime安全・TAS一致の証明ではない**。

**次の最小実装検証は依然G1b**（地形ポインタ無しのreader/破棄順診断）。その後は**G2a（純正が計算した検索球C/rを値として測定）→G2b（実Stageの地形更新が終わった安全地点を確認後、候補の照合のみ）**と進める。128件を超えたらnativeはsilent dropだがobserverは明示`Failed`にしてnative衝突を呼ばない。

### 2026-11-02：通常更新テーブルの衝突更新順と、二種類の候補収集テスト

[Execute更新テーブルと地形検索フェーズ監査](TAS_OBSERVER_CAMERA_EXECUTE_TABLE_COLLISION_PHASE_AUDIT.md)で、固定OdysseyDecompの`更新`テーブルには**カメラ→クリッピング/センサー→コリジョン地形→コリジョンディレクター→プレイヤー**という登録順序があることを確認。また実NSOの`CollisionDirector::CollisionDirector(0x846950)`から`registerExecutorUser(0x893A04)`へのBLと`"コリジョンディレクター"`というrodataが一致。`CameraDirector::execute(0x831990)`は`update(0x831994)`へ分岐し、`CameraPoser::movement`／`CameraPoserFollowLimit`は`CameraArrowCollider::update`を呼ぶ経路を持つ。

**重要：観賞用の地形検索を「CollisionDirector::execute完了後」に置くと、その場のOctree更新後を参照できる可能性があるが、早い段階の純正CameraArrowColliderと同一フレームの候補を比べても、参照する地形の更新世代が違い得る。** 従って、①post-CollisionDirectorの安全・元Director不変テストと、②純正と同じSnapshot世代での候補一致テストを別々に設計する。全stageの実行順・他スレッド排他は未証明。

`scripts/verify_observer_research.py`に**17命令・7 BL分岐先**の新たな機械的ガードを追加し、同一`main-100`で照合PASS。実機/Yuzuもnative地形検索も実行していない。次は**G1b（native pointerゼロのreader診断）→G2-PhaseTrace（Camera/CollisionDirectorの値のみのentry/exit trace）→G2a（検索球の値）→G2b（同一snapshotの候補収集）**を維持する。

## 1. 目的を一文で

**TASが使うカメラ・入力・プレイヤーの移動方向・物理・ゲーム進行はそのままに、物理コントローラーで操作できるマリオ追従の観賞用視点を画面に表示する。** 壁への衝突、角度・距離制限、ステージごとのレール／水中／2D／演出制限は、可能な限りSMOの純正カメラ処理を使いたい。

ゲーム内部で参照される「TAS用カメラ」と、プレイヤーが見る「観賞用カメラ」は**役割を分離**する。TASに影響を与えないことが最優先。全アクターの完全表示や純正制限の完全再現が両立しない場合は、未対応・制限として明記する。

## 2. 現在地（最初にこれだけ見ればよい）

| 項目 | 現在の判断 |
| --- | --- |
| SMO 1.0.0の主要カメラ関数・内部ABI | **多数のNSO命令・vtable・分岐先・BYMLパラメータを静的照合済み**。別バージョンへの流用不可 |
| 独立カメラcloneの生成 | 既存の**未登録・未開始clone生成**に限る診断実績はある。移動・描画・純正制限を含む独立動作は未確認 |
| 純正FollowLimit／角度・レール・水中・2D | 初期化、入力・角度Nerve、開始条件、パラメータ等を相当程度解析。**共有衝突状態や各ステージ特殊処理をまだ安全化できていない** |
| 観賞用view1を`SceneCameraInfo`で有効化 | **避ける**。純正`ClippingJudge`が全有効viewの視野を使い、アクターの移動更新集合が変わり得る |
| 本体モデルのカリングを解除して表示 | **避ける**。`endClipped`／`onDrawClipping`はmovement executor、hit sensor、effect等に触る |
| 描画passやGPU/モデル更新をもう1回実行 | **避ける**。occlusion結果、GPU共有状態、描画バッファ・DisplayList・カウンタを変更し得る |
| **現在の描画方式の第一候補** | **既存の主描画1回のCamera／Projectionだけ観賞用に差し替える。ゲーム用`SceneCameraInfo`は不変** |
| この第一候補の安全性 | **未証明**。GPU occlusion→CPUフィードバック、カメラ行列・特殊描画との整合、遠方アクターの欠落が残る |
| TASが実際にずれるか | **未検証**。静的には干渉経路を特定できたが、実動作での発生条件は測っていない |
| 現在の作業範囲 | **ドキュメント・静的解析のみ**。今回の整理でもC++編集、ゲーム/Yuzu/実機実行はしない |

## 3. 最も有力な構成

~~~text
                       通常のゲームフレーム
     ┌───────────────────────────────────────────────────┐
     │ TAS入力 → 純正CameraDirector / SceneCameraInfo    │
     │                ↓                                  │
     │ ゲーム用view0でプレイヤー入力・stage switch・LOD  │
     │ ゲーム用view0でactor clipping・物理・TAS状態更新  │
     │                │                                  │
     │                └── **絶対に変更しない**             │
     └───────────────────────────────────────────────────┘
                            ↓ 描画フェーズ
       観賞用カメラ状態（物理入力をTAS入力から分離）
                            ↓
       独立したLookAtCamera / Projection の整合する行列
                            ↓
       StageScene::drawMain の**既存1回の** drawView(0,...)
           に渡す描画用引数だけ変更する（研究候補）
                            ↓
                       観賞用視点を表示
~~~

この方式が有力なのは、**追加view登録によるゲームのカリング変更**と、**追加描画／追加モデル更新による二重実行**の両方を設計上避けられるから。ただし、「render-only」という名称だけでGPU／CPU共有状態から隔離されたことにはならない。

実描画の境界:

- `StageScene::drawMain`: `0x4CCAF8`。view0のカメラと投影を**スタックにコピー**。
- `0x4CCEEC`: `ViewRenderer::drawView(0,...)` 呼び出し。
- `0x4CD018`: 条件付き`ChromakeyDrawer::drawChromakey`も**同じスタックCamera/Projection**を使用する。`drawView`のレジスタ引数だけ差し替えると特殊描画と視点がずれる可能性。
- `sead::LookAtCamera`: 行列`+0x08`、eye`+0x38`、at`+0x44`、up`+0x50`。**位置・注視点だけ変更しても行列は自動更新されない**。ProjectionもFOVだけでなく内部行列を整合させる必要がある。

参照：[単一pass設計候補](TAS_OBSERVER_CAMERA_SINGLE_PASS_RENDER_OVERRIDE_GATE.md)／[StageScene呼び出し](TAS_OBSERVER_CAMERA_STAGESCENE_DRAWMAIN_CALLSITE_AUDIT.md)／[スタックCameraの利用者](TAS_OBSERVER_CAMERA_SINGLE_PASS_STACK_CAMERA_CONSUMERS_AUDIT.md)／[LookAtCamera行列ABI](TAS_OBSERVER_CAMERA_LOOKAT_MATRIX_COHERENCE_AUDIT.md)。

## 4. TASへの干渉は何が危険なのか

### A. 観賞用カメラが「先を映す」と非同期化する？

**カメラの移動だけで、遠方ステージ資源が必ず先読みされる証拠は未発見**。調べた標準のstage/world resource要求はstage名・scenario・world IDを基にしていた。だが、それだけで「読み込み順は絶対に変わらない」とは言えない。

**より直接的な危険が確認済み**：観賞用カメラをゲーム用の有効viewとして追加すると、`ClippingJudge`が全valid viewの視錐台の和集合を使う。その結果、TAS用カメラでは停止していた遠方アクターが`endClipped`され、**movement executor／hit sensor等が変更され得る**。`ClippingActorHolder`には実際に**3分割の非同期判定workerとEvent同期**がある。GPU負荷やリソース要求が変わる可能性は残るが、**非同期raceの発生そのものを観測したわけではない**。

根拠：[カリング・非同期・読み込み監査](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)。

### B. 描画のみの差替えでもGPU結果がゲーム側へ戻る

`ViewRenderer::drawView`は`GraphicsSystemInfo::updateViewGpu`を実行し、shadow／fog／occlusion／postprocessなど**共有描画状態**を更新する。

- `ModelOcclusionQuery`のデフォルトview maskは`0xFF`。query結果は**3スロット循環**で、CPU側は前スロットのZ-pass結果を参照する。
- `OcclusionQueryDrawer::calcView`はview番号ごとに`0xC8`バイトの行列レコードを書き換える。範囲外indexは先頭スロットへフォールバックするため、**「空いている高いview番号を使えば独立する」は誤り**。
- `ModelCtrl::calcView`がそのGPU結果を読み、モデル表示状態・DisplayList失効や描画バッファ再要求へ波及する。
- `MoonBasementFallObjFunction`にはZ-pass結果でCPU側のeffect ON/OFFを決める実例がある。

よって、**既存1回の描画引数だけを差し替えてもGPU→CPUの結果は変わり得る**。物理やTASが実際にずれるかは未証明。これが**描画方式の最大P0**。

根拠：[GPU query三重スロット](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md)／[GPU viewレコード書込](TAS_OBSERVER_CAMERA_OCCLUSION_GPU_VIEW_RECORD_ALIAS_AUDIT.md)／[GPU結果→CPU effect](TAS_OBSERVER_CAMERA_OCCLUSION_QUERY_EFFECT_FEEDBACK_AUDIT.md)／[ModelCtrl::calcView副作用](TAS_OBSERVER_CAMERA_MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT.md)。

### C. 純正FollowLimitの追加更新はシーン衝突管理へ触る

純正`CameraPoserFollowLimit`は壁・角度制限に有用だが、独立cloneを作れば自動で安全になるわけではない。

- `CameraDirector::createCamera`は`init`より先に共有scene infoを注入し、FollowLimit側は**共有CollisionDirectorへの参照をキャッシュ**する。
- 初期衝突・通常衝突queryは`CollisionDirector`のactive keeper、filter、ヒットバッファを変更する。
- `CollisionParts::checkStrikeArrow`から`KCollisionServer::checkArrow`に至ると、`.data 0x1DD9498`の**共有固定`FixedRingBuffer<KCHitInfo,512>`**へ書く。
- `ArrowHitInfo*`は共有結果領域を指すことがある。純正カメラwrapperは必要値をその場でコピーするが、他の利用者の寿命は全て未追跡。
- 純正`CameraDirector::update`を観賞用のために二度実行すると、target／switcher／衝突等も二重更新する可能性がある。

**描画を分離しても、純正カメラの「計算・衝突」をもう一つ安全に走らせる課題は別に残る。**

#### 追加調査：専用CollisionDirectorの構築候補

1.0.0の `CollisionDirector` コンストラクタ `0x846950` は独立した結果バッファ群を確保する一方、`0x847084` で `registerExecutorUser` を必ず呼ぶ。ここにnullのExecuteDirectorを渡すと、下流 `0x8916AC` でnullを参照する命令に到達する。元ゲームのExecuteDirectorを渡せば元の実行リストへの登録が発生し得るため、そのまま流用しない。

`ExecuteDirector(0)` のnativeコンストラクタ `0x891158` は更新・描画テーブル数を0に初期化し、`registerUser 0x891698` は両数が0なら登録ループを通らず戻る。**未接続の専用ExecuteDirectorと専用CollisionDirectorを組み合わせる案**は調査候補だが、下位コンストラクタの全副作用や寿命、共有geometry、固定ring bufferは未解決。`CollisionDirector` の初期化は `0x15000` バイトの領域を3回確保し、さらに少なくとも `0x2800` バイトの配列を2回確保するため、従来の複製試験よりメモリを使う。これらは静的命令上の確認であり、まだ生成や衝突照会を試していない。

#### 追加調査：固定scratchは矢印以外の衝突とも共用

1.0.0 text内で `.data 0x1DD9498` を `ADRP`＋`ADD` で参照する候補を走査したところ、既知の矢印照会に加え、`CollisionParts::checkStrikeSphereCore`（`0x848910`）、`checkStrikeSphereForPlayerCore`（`0x8492A4`）、`checkStrikeDiskCore`（`0x849694`）も同じ固定領域を取得し、`+0x0C`から8バイトをゼロにして各 `KCollisionServer` 関数へ渡していた。つまり矢印どうしだけでなく、**別の種類の壁・プレイヤー衝突と同時・再入した場合にも同じ領域を使う可能性がある**。競合自体はまだ観測していない。

この走査は直接の `ADRP`＋`ADD` の形に限り、間接参照や他NSOを網羅しない。矢印の呼出し箇所だけを隔離しても、観賞用更新中に球・円盤の照会が走る場合は残る共有scratchを無視できない。上記の命令は `scripts/verify_observer_research.py` で再照合できる。

根拠：[初期化キャッシュ](TAS_OBSERVER_CAMERA_SCENEINFO_INIT_CACHE_AUDIT.md)／[初回衝突の共有scratch](TAS_OBSERVER_CAMERA_START_COLLISION_SHARED_SCRATCH_AUDIT.md)／[keeper分岐と固定scratch](TAS_OBSERVER_CAMERA_KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT.md)／[リングバッファ実書込](TAS_OBSERVER_CAMERA_KCOLLISION_RING_WRITE_AUDIT.md)。

### D. 描画バッファやカリングの「見た目だけの解除」は存在しない

- `onDrawClipping/offDrawClipping`は**movement executor・hit sensor・effect等を変更**する。遠方アクターを観賞用だけで表示する手段として使わない。
- `ModelDrawBufferUpdater`は専用worker・Eventで動く。`ModelDrawerBase`は共有の`ModelDrawBufferCounter`（デフォルト3バッファ）のindexを読む。
- `ModelCtrl::calc`／`calcView`は`+0x15C`の更新回数を再設定し、`updateModelDrawBuffer`はG3D／UBOを更新し、同カウンタを消費する。
- よって「観賞用に`calcView`や描画バッファ更新をもう1回呼ぶ」は**read-onlyではない**。追加passをなくしても、カリング済み遠方モデルの表示欠落は残る。

根拠：[draw clipping副作用](TAS_OBSERVER_CAMERA_DRAW_CLIPPING_GAMEPLAY_GATE_AUDIT.md)／[非同期draw-buffer](TAS_OBSERVER_CAMERA_DRAWBUFFER_ASYNC_DISPLAYLIST_AUDIT.md)／[ModelCtrl実書込](TAS_OBSERVER_CAMERA_MODELCTRL_DRAWBUFFER_MUTATION_AUDIT.md)。

## 5. 方式の比較・暫定判断

| 方式 | 評価 | 理由 |
| --- | --- | --- |
| 観賞用view1を`isValid=true`で登録 | **現状不採用** | カリングの和集合がgameplay actor更新を変え得る |
| 純正`SubCameraRenderer`をそのまま流用 | **現状不採用** | `tryCapture`がview1実ポインタと`isValid`を要求 |
| 本体actorを`endClipped/onDrawClipping`で復活 | **不採用** | movement executor等を書き換える |
| 観賞用の`drawView`・モデルcalc・draw-buffer updateを追加 | **現状不採用** | GPU query・G3D・DisplayList・非同期workerの重複作用 |
| **主描画1回の描画用Camera/Projectionだけ差替え** | **第一候補（未証明）** | 追加valid view・描画pass増加を避けられる可能性。ただしGPU→CPU feedback等が残る |
| Observer専用の表示proxy／別レンダラ | **代替研究候補** | 遠方モデルを本体actorのclippingに触れず描ける可能性。リソース、アニメ、GPU状態、負荷の費用大 |

なお既存`WindowFreecam.cpp`には描画時に視点を一時差替え・復元する経路があるが、**Orbit Playerは純正の壁・ステージ制限を再現していない**。また主view姿勢の一時変更が早い段階の参照へ波及しないかは別に監査する必要がある。

## 6. 今後の優先順位（Codex等への引継ぎ）

**P0-1：単一描画引数差替えのABI／表示整合をさらに確認**
- `StageScene::drawMain`のstack`LookAtCamera`・`Projection`を正しく構築する純正API/状態、`Chromakey`等の全consumer、描画中の`GraphicsSystemInfo::setDrawEnv`のポインタ寿命を追う。
- **ゲーム用`SceneCameraInfo/view0`には書かない**。既存Freecam／TAS高速描画のフック順・分岐も監査。

**P0-2：GPU occlusionのCPUへのフィードバックを隔離**
- queryの共有`view0`レコード・3-slot結果・GPU fence／前frame参照を追い、観賞用表示によって本来の`ModelCtrl::calcView`／effect判定へ異なる結果が戻る条件を明確化。
- 単純なview番号変更、GPU機能の一時disable／restoreを**安全と推定しない**。

**P0-3：純正FollowLimitをTAS非干渉で計算**
- 専用poser／angle／input／start情報を保持し、衝突Director・static scratch・scene info cache・targetの再入と所有を検証。
- 水中、レール、2D、demo、camera切替の不足経路を個別に閉じる。まだ**C++実装に移らない**。

**P0-4：表示仕様のトレードオフを確定**
- TAS用のカリングを維持したまま観賞用視点で見える遠方actorが欠ける条件を特定。
- 必要なら本体actorの更新状態を変えないobserver-owned visual proxyを別設計。無理な場合は表示制限として明示。

**検証ゲート（現時点では実行していない）**：
同一初期状態・同一TASを **(a)機能OFF、(b)ONで無操作、(c)ONでカメラ操作** で比較。プレイヤー位置・速度・姿勢、入力解釈、主カメラ行列と`isValid`、stage switch、actor executor集合、sensor、collision、RNG、GPU query/LOD/effect状態、非同期worker、画面上の欠落を確認。既存`scripts/compare_tas_replays.py`だけではゲーム全状態を比較できず、リプレイ一致だけで完全非干渉とは断定しない。

## 7. 今回の成果物・リポジトリ境界

- 主要な証拠の一覧：[`TAS_OBSERVER_CAMERA_RESEARCH_INDEX.md`](TAS_OBSERVER_CAMERA_RESEARCH_INDEX.md)
- 元の仕様・完了条件：[`TAS_OBSERVER_CAMERA_PLAN.md`](TAS_OBSERVER_CAMERA_PLAN.md)
- 全体設計と根拠：[`TAS_OBSERVER_CAMERA_REVERSE_RESEARCH.md`](TAS_OBSERVER_CAMERA_REVERSE_RESEARCH.md)
- NSOと命令の検証：[`TAS_OBSERVER_CAMERA_REPRODUCE.md`](TAS_OBSERVER_CAMERA_REPRODUCE.md)
- 出典：[`TAS_OBSERVER_CAMERA_PROVENANCE.md`](TAS_OBSERVER_CAMERA_PROVENANCE.md)

解析対象のOdysseyDecomp固定commit: `696db2ff5ed558b053c753de420504b8682f24b0`。NSO全体SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`。

**この要約が示す「確認」は静的コード上の制御フローと書き込みの確認。実機/YuzuでのTASの同期／非干渉、観賞用カメラ完成は確認していない。** 旧資料は証拠として保持し、この要約は次回以降の作業入口として更新する。
