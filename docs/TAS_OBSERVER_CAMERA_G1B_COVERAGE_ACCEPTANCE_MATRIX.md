# TAS観賞用カメラ — G1b/G2b独立検証・破棄経路カバレッジの受け入れ条件

調査日2026-11-02、LunaKit `feature/tas-observer-camera`、SMO 1.0.0 `main-100`。目的は**「静的に特定した呼出し経路」と「Yuzuで実証すべき時間順・読み取り終了」を混同しない受け入れ台帳**である。C++実装/Yuzuを今回新規実行したものではない。詳しいNSO命令は[両Sequence破棄監査](TAS_OBSERVER_CAMERA_SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT.md)と[個別parts監査](TAS_OBSERVER_CAMERA_ACTOR_COLLISION_PARTS_LIFETIME_GATE_AUDIT.md)を参照。

## 1. 削除前の停止/後段の確認は別ゲート

| ケース | 前段の実関数とNative ABI | Stage dtorより前に可能なvalue-only観測 | 後段の確認 |
| --- | --- | --- | --- |
| Hakoniwa通常削除state | `0x511ABC`（Prepare）、`0x511AEC`（Delete）— `(Nerve* x0,NerveKeeper* x1)`, state=`[x1]`, scene=`state+0x20` | PrepareのQuiesceとreader 0。Wait Nerve `0x511B4C`を通る通常初期化では元Scene作業が続く | worker `0x5118C4` → Stage deleting `0x4C85F8` |
| E3 Destroy系Nerve | `0x50D13C` — `E3Sequence* x0`, scene=`E3+0xB0` | 0x9D0F5C/0x80C130のScene関連処理以前に記録。5 vtableは全てDestroy系 | `0x50D330` → worker `0x50BAFC` → Stage dtor |
| **HakoniwaSequence自体の破棄** | **`0x50E428` — `HakoniwaSequence* x0`, scene=`seq+0xB0`** | Delete Nerveを**一切通らず**元Stageをvirtual deleteできるため別の早期Quiesce | 内部`0x50E4AC` → Stage dtor |
| **E3Sequence自体の破棄** | **`0x50AF7C` — `E3Sequence* x0`, scene=`seq+0xB0`** | E3 Destroy Nerveとworkerを**通らず**元Stageをvirtual delete可能 | 内部`0x50AFF8` → Stage dtor |
| Stage normal dtorのみを仮想呼び出す未知caller | `0x4C8474`（通常destructor） | **既存hookはdeleting `0x4C85F8`のみ**。通常destructor入口にも計測を検討 | ここからのmemory free/ownerを別に検証 |

この表は**上記既知の経路を分類**したもので、全actor/Scene/他module由来の破棄を網羅した形式的なclosed world proofではない。Stage destructor `0x4C85F8`で`Quiesce`しただけでは、その直前から進行中のNative読者を止めたことにはならない。

### Thread joinは既知4破棄ゲートの代替ではない

[AsyncFunctorThreadのjoin順序監査](TAS_OBSERVER_CAMERA_ASYNC_THREAD_JOIN_ORDER_VTABLE_AUDIT.md)により、削除worker wrapperのdestructorは`sead::Thread::quitAndWaitDoneSingleThread(false)`を通じ`nn::os::WaitThread`へ至ると確認。ただしSequence本体の**直接Scene削除が先に起こり**、Thread終了待ちはその後にしか始まらない。従ってworker joinの実装が存在しても、`0x50AF7C/0x50E428`の早期G1b診断と安全なreader終了は省略できない。

[Stage破棄と似たD0の誤同定を除外する監査](TAS_OBSERVER_CAMERA_VIRTUAL_DELETE_OPERAND_PROVENANCE_AUDIT.md)で、E3 SoftReset・exeLoadStage、Hakoniwa exeLoadStageでの別コンポーネントD0計5件を実レジスタ出所で区別。上表の4既知Scene実破棄callsite以外をStageとして勝手に追加しない。未調査の間接D0については別の型/所有先の証明が必要。

## 2. 現実装のtraceが偽陽性を生む5条件 [C]

- **フック誤site**：現HEADのHakoniwa pre-delete hookは依然`0x5119C4/0x511A60`で、Nerve vptr実entry`0x511ABC/0x511AEC`と異なる。正しい関数hash/フックインストール成功は実Nerve到達の保証でない。
- **観測対象のABA**：`sObserverDiagnosticTarget`は`uintptr_t`のScene**アドレス値のみ**を保持する。古いhookが実行された後に同じアドレスが新Stage/epochで再利用されれば、`observerQuiesce`が**新epochのmWordをQuiesce**し得る。比較だけで旧/新オブジェクト同一性を証明しない。
- **CAS結果の曖昧さ**：`observerQuiesce`はActiveでのみ`tryQuiesce`し、すでにQuiescing/Retiredなら`failed=false`でイベントを記録する。イベントは**この入口がActive→Quiescingへ成功遷移させた**ことと、単に以前から閉じていたことを区別できない。さらに記録する`state`は`snapshot()`でCAS**後に別途取得**するため、別threadの遷移を含む可能性がある。
- **フィルタ抑制**：Quiescing後の`MovementBegin/End`と`DummyReject`は`ObserverSceneTraceFilter`がすべて捨てる。`suppressed`合計だけでは、後続Scene movementの有無・対象epochを区別できない。
- **リング/セッション**：ring容量128で`mNext`・`mDropped`はtrace session間でもリセットされず、臨界イベントが**overwriteされた数は`mDropped`に加算されない**。したがって`dropped=0`も「前段イベントを一切失っていない」という証明ではない。Stage destructor後もarmしたままだとアドレス再利用を観測し得る。

これらは現行C++の読み取りで直接確認できる事実。必ずゲームで起きるという主張ではない。新機能の受け入れ条件に含める。

### G1bのQuiesce成功はreader完了と同値でない（実行可能反例）

[単一epochのinterleavingモデル](TAS_OBSERVER_CAMERA_G1B_LEASE_LINEARIZATION_COUNTEREXAMPLE.md)は、現状のCAS許可条件に対して`Acquire→Quiesce成功(readers1)→Stage destructor→Release`が可能であると実行で反証する。observerQuiesceのhookはネイティブ破棄をblockせず、`tryRetire`だけがreaders==0を要求する。したがってworker/dtor入口で`Quiescing`だけを見る合格判定は不可。**同epochのdrain=0をタイムスタンプ/成功CASと独立に確認**し、それでも他のNative borrowerがカウントに含まれていないことを区別する。

### 先にCLIでFail-closed構造検査

`python3 scripts/verify_observer_hook_coverage.py .` は現HEADのG1bサイト定義・Nerve callback ABIに対して**7件FAIL**。Siteのbyte一致だけではdispatch到達を保証しない。コード修正後もtrace値照合、Hook install成功、Quiesce CAS成功/同epoch reader数0、Yuzu全経路を別ゲートとして扱う。

[Actor CollisionParts allocator追跡](TAS_OBSERVER_CAMERA_COLLISION_PARTS_ALLOCATION_HEAP_CONTEXT_AUDIT.md)ではActorの2つのparts生成が通常new→HeapMgr current heapへ進むと実命令で確定。参照中のheap破棄を防げる証拠にはならない。**Actor system validity/parts memory lifetime/current heapの生存契約を個別に検査**する。

## 3. 安全性を判定できる実験条件（まだ未合格）

1. **フック到達性**：各Native entryの2命令・全体hash・vtable/RTTI・trampoline ABIを検査。設置後のYuzuで対象epochに実際のPrepare/Sequence dtor entryが出ること。対象Scene mismatch件数もvalue-onlyカウンタで残す。
2. **閉鎖の線形化**：`Active→Quiescing`へ成功した**CAS結果・epoch・tick**と入口名を同一イベントで記録（他thread snapshotの事後取得を混ぜない）。CAS失敗／既にQuiescing／別epochを個別に区別。**非blocking**かつgame処理そのまま継続。
3. **reader drain**：worker/Sequence dtorによる最初のScene関連処理/Stage normal or deleting dtor入口**より前**に、同一epochがQuiescingかつreader数0。成功した全dummy acquireに1 release、失敗・未記録も明示。後段デストラクタで待ちを挿入しない。
4. **停止後の動作**：最初のpost-quiesce movement/rejectのmarker/カウンタ、必ず出るべきworker/dtorシーケンス、E3/Hakoniwa alternate path、同Sceneアドレス再利用、別thread tokenの比較。純正Scene自体のmovementをObserverが止めない。
5. **G2b地形は別ゲート**：Stage生存とは別に、Actorの`+0x80`から作られた`CollisionParts`が`makeActorDead`でsystem invalidationされ、`makeActorAlive`で再validateされる。元Octreeの検索・mutationと**同一phaseで非再入の同期**を証明する。Native queryはさらに共有KCollision scratchの全4形状pathとの排他とTAS観測比較が必要。

**結論**：静的に確定した破棄pathと実装の観測欠陥は具体的に列挙できたが、同時破棄の全スケジュールや借用地形のmemory/coherence安全性は今のtraceでは**判定不能**。G1bでのYuzu再試験／全Stage遷移・Stage直破棄のテストが必要。完了していない実証を「可能性がある」だけで採用しない。未合格のままG2bやNative query/start/renderへ進まない。
