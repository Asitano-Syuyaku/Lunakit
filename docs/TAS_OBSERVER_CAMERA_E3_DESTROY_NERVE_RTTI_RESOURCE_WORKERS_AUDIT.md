# E3のDestroy系Nerveとリソースworkerの実体・より早いG1b停止候補

調査: 2026-11-02。対象LunaKit feature/tas-observer-camera、開始HEAD 58945336d7073ff1d31cfd32f4d72c0ef7afa86a。添付SMO 1.0.0 main-100のNSO/text/rodata/data SHA-256を再照合してから実ARM64/.data/.rodataを独立解析。NSO e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a、text ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d、rodata f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58、data 761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586。**C++変更・追加Yuzu/実機実行・native地形借用なし**。静的証拠は全経路・runtime安全の証明ではない。

## 1. 5つのE3 Nerveは全部Destroy系である（実RTTIとvptr）

前監査では0x50D13Cが5つのE3 Nerveから共用されるため非削除Nerveが混入する可能性を挙げた。今回、**各vptrの直前のtypeinfo参照→typeinfo+8のname pointer→rodataのmangled名**を実際にたどり、5つがすべてDestroy系であることを確認した。

| Nerve vptr／execute wrapper | RTTI typeinfo／name文字列 | 名前（mangled名から復元） |
| --- | --- | --- |
| 0x1D96CE8 → 0x50DE74 | 0x1D96D00 → 0x18E83C0 | E3SequenceNrvDestroyToReboot |
| 0x1D96D28 → 0x50DE7C | 0x1D96D40 → 0x18E83F0 | E3SequenceNrvDestroyToReset |
| 0x1D96D68 → 0x50DE84 | 0x1D96D80 → 0x18E8420 | E3SequenceNrvDestroyToMiss |
| 0x1D96DA8 → 0x50DE8C | 0x1D96DC0 → 0x18E8450 | E3SequenceNrvDestroy |
| 0x1D96DE8 → 0x50DE94 | 0x1D96E00 → 0x18E8480 | E3SequenceNrvDestroyToReload |

各wrapper先頭は **ldr x0,[x1]（x1はNerveKeeper、x0にowner E3Sequenceを取得）**、次が0x50D13Cへの無条件B。展開text全体の直接B/BL走査でも0x50D13Cへの5本と一致。名前推測だけでなく、実アドレス同士を連結している。ただし未観測の間接呼出し・別バージョンまでは含めない。

**訂正**：共用入口だから非削除Nerveを止めるという従来の疑念は、この5種類には当てはまらない。追跡対象Sceneとepochが一致するとき、**0x50D13CをE3削除系に共通する早期・非blocking G1b診断候補**とすることは合理的。ただし実際のworker開始・Scene破棄は後続条件次第であり、名字だけでQuiescingの全安全性を確定しない。

## 2. 0x50D13Cは現行hookよりゲーム処理の前

0x50D13CのABIは **E3Sequence* x0**。0x50D150でfirst-stepを調べ、その分岐内では0x50D16CでE3+0xB0のScene値を取り、0x50D174で0x9D0F5C（Scene+0xC0を使用し得る）、0x50D180でScene+0xC0を取得、0x50D18Cで0x80C130を呼ぶ。さらに0x50D1ECから現行の0x50D330削除状態handlerへ進む。つまり**0x50D13Cは旧hookより早く、上記のゲーム処理にも先行する**。後段0x50D358がbase Sequence+0x78をクリアし、0x50D3B4がworkerを起動する。

0x50D330入口の0x50D340 BL 0x5BF9D8は、calleeが単にmov w0,wzr; retを実行するため直接のScene副作用はない。ただし共通0x50D13C側のゲーム処理は残る。Hook案は0x50D13C入口でE3+0xB0の**ポインタ値のみ**取得し、同じtarget Sceneかを照合したうえでepoch/thread/tick/phase/readerCountを記録すること。元のE3/Nerveの機能を短絡させたり、Stage destructor内で待ったりしない。初回はtrace-only、次の実機能接続は禁止。

## 3. 以前用途不明だったE3 helper+0x1E0の2 workerの正体

0x50A340のhelper ctorが生成したfunctorの実method pointerは、.dataの0x1E54DB0=0x50A454と0x1E54DB8=0x50A618と照合できた。

| helper field | method | thread名 | 同一callback内の関連リソース名 |
| --- | --- | --- | --- |
| +0x08 | 0x50A454 | LoadHomeStageResourceThread | プレイヤーモデル、SandWorldHomeStageResource、CityWorldHomeStageResource |
| +0x10 | 0x50A618 | WolrdResourceThread（元バイナリの綴り） | SystemData/WorldList、WorldResource |

スレッド名のローカル文字列はrodata 0x184F248 / 0x184F264、関連リソース文字列は0x184F2D9、0x184F2F2、0x184F30D、0x184F328、0x184F33D。0x50A454はhelper+0x30の既存オブジェクトをvirtual releaseする分岐を持ち、+0x20/+0x28に資源関連の結果を保持する。0x50A618はWorldList系データを扱い、終了時にhelper+0x39=1を書き得る。

直接のhelper callback本体にE3+0xB0またはCollisionPartsへの読み取りは確認していない。ただし下位resource APIの共有heap・資源失効とCollisionPartsの個別寿命の関係は未解析。**『リソースworkerだから地形とは無関係』は未証明**。

## 4. helper workerのfinishedは永続停止ではない

0x50A9D0はhelper+0x10と+0x08のisFinishedを読む。別のhelper API 0x50A8F0は条件成立時に0x50A93Cから+0x08 workerを再startし、0x50A960は0x50A9B4から+0x10 workerを再startする。helper+0x38の停止要求フラグは0x50A8C4から書けるが、後段の0x50A73Cが読む単独byteであり、これだけでjoinやhappens-beforeを証明しない。

従来どおり、E3削除handlerは0x50D3B4でStage削除workerを先にstartし、0x50D3C4でhelperの2本がfinishedかを見る。これらの値をObserver readerCountやTerrain lifetimeの代用にしない。

## 5. G1b次の検証順位

**先に**Hakoniwaの誤hook 0x5119C4/0x511A60→実Nerve 0x511ABC/0x511AECのABI修正・Yuzuのpre-worker Quiesce実測。E3にはその次に共通Destroy entry 0x50D13Cへの値のみ記録を追加できる。対象Scene一致を検査し、旧0x50D330、worker入口、Stage deleting destructorの順序、readerCount、再movement、アドレス再利用を比較する。

実stage/partsの借用・native collision query/start/renderは引続き未解禁。E3のresource workerの再起動経路と共有資源失効は別P0として残る。

## 6. 検証

添付の実NSOで全セグメントSHA、**5 vptr→RTTI名→wrapper→同一B先、2つのGOT callback、7つの文字列、22命令**をオフライン再確認済み。静的ガードの追加でも同じ対象を検査する。


### 6.1 新しいhook候補とリソースcallbackの全関数fingerprint

展開.textをFNV-1a 64bitで検査した結果、次の3関数全体のfingerprintが一致。Hook site checkを新設する際の関数単位ガードになる。

| 対象 | text開始 / 大きさ | FNV-1a 64bit |
| --- | --- | --- |
| E3 Destroy系共通entry | 0x50D13C / 0x1F4 | 0xFDC4A1D218D92B67 |
| helper resource worker A | 0x50A454 / 0x1C4 | 0xB7F68825FEE4D947 |
| helper WorldList worker B | 0x50A618 / 0x15C | 0x2A521E4D8A9A2663 |

0x50D13Cの入口8Bは **F5 0F 1D F8 F4 4F 01 A9**（str x21,[sp,#-0x30]!; stp x20,x19,[sp,#0x10]）で、どちらもPC相対命令ではない。ただし実際のtrampolineやbranch reachabilityは既存ObserverSceneTraceSiteの別検査が必要。関数ハッシュは同バージョンでの一致検証であって安全性の証明ではない。

### 2026-11-02: Destroy Nerveとは独立のSequenceデストラクタに注意

[本体デストラクタによる直接Stage破棄の新監査](TAS_OBSERVER_CAMERA_SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT.md)で、E3Sequence::~ `0x50AF7C`がE3+0xB0 Sceneを`0x50AFF8`から仮想削除するパスを確認。これは共通Destroy Nerve `0x50D13C`、削除worker `0x50D3B4`を通過しない。HakoniwaSequence::~にも`0x50E428→0x50E4AC`の同形がある。さらにE3には6番目のDestroy名`DestroyToRebootEnd`があるが、これは`0x50DEA4→0x50D3F0`の別ルーチンに進む。**5つの共通Destroy Nerveが全E3 Nerve/全破棄経路を網羅するという解釈を禁止**。G1bにはSequence destructorの別観測が必要。

### 2026-11-02: 削除handlerに入る前の直接呼出し集合を確定

[前段のB/BL全列挙監査](TAS_OBSERVER_CAMERA_E3_PREDELETE_FIRST_STEP_AUDIO_ONLY_AUDIT.md)で、0x50D13C→0x50D330の間はfirst-step/WorldWarp/isNerve/Audio stop・finalize開始・Bgm stop/restartの9直接BL。rs::procForRestart自体も8直接B/BLがAudio/BGM/Ducking系と一致。**早期0x50D13Cを選ぶ理由は監査しやすい前段ゲートであり、この既知直接経路で地形破棄が先行するという新事実ではない**。Sequence本体destructorは別ルートでStageをdeleteし得る。
