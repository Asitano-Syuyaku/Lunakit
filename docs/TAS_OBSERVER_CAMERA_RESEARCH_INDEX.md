# TAS観賞用カメラ — 逆解析資料インデックス／Codex引継ぎ

最終更新: 2026-11-02。対象: LunaKit `feature/tas-observer-camera`、SMO 1.0.0 `main-100`（build ID `3ca12dfaaf9c82da064d1698df79cda1`）。**このフォルダの逆解析資料はユーザー保有ゲーム実行ファイルと公開OdysseyDecompの比較に基づく静的調査結果であり、TAS非干渉の完成証明ではない。**

## 最初に読む順番

**まずは[現状の要約・設計判断・次の作業](TAS_OBSERVER_CAMERA_CURRENT_STATUS_2026-11-01.md)を読む。** 詳細な命令・オフセット・反証の確認には以下の個別監査を使用する。

| 読む資料 | 使い道 | 主要内容 |
| --- | --- | --- |
| [TAS_OBSERVER_CAMERA_COLLISION_PARTS_ALLOCATION_HEAP_CONTEXT_AUDIT.md](TAS_OBSERVER_CAMERA_COLLISION_PARTS_ALLOCATION_HEAP_CONTEXT_AUDIT.md) | **CollisionPartsのallocはcurrent heap依存** | Actorの2つの0x170 newは通常_Znwm→HeapMgr::getCurrentHeap→heap vptr+0x30。Actor+0x80参照だけではheap lifetimeが不明 |
| [TAS_OBSERVER_CAMERA_VIRTUAL_DELETE_OPERAND_PROVENANCE_AUDIT.md](TAS_OBSERVER_CAMERA_VIRTUAL_DELETE_OPERAND_PROVENANCE_AUDIT.md) | **似たBLRからStage破棄と別コンポーネント破棄を識別** | E3 SoftReset3・exeLoadStage1、Hakoniwa exeLoadStage1は+0xB0 Stage以外がx0。9サイトの実命令/レジスタ出所を機械照合 |
| [TAS_OBSERVER_CAMERA_G1B_STATIC_HOOK_COVERAGE_FAIL_AUDIT.md](TAS_OBSERVER_CAMERA_G1B_STATIC_HOOK_COVERAGE_FAIL_AUDIT.md) | **G1b静的hook構成FAIL 7** | 正規Hakoniwa Nerve2、両Sequence直接破棄2、Stage normal dtor1、Nerve ABI2の未修正をCLI checkerでfail-closed検査 |
| [TAS_OBSERVER_CAMERA_G1B_LEASE_LINEARIZATION_COUNTEREXAMPLE.md](TAS_OBSERVER_CAMERA_G1B_LEASE_LINEARIZATION_COUNTEREXAMPLE.md) | **現行G1b CASが既存readerの終了を保証しない反例** | A(取得)→Q(Quiesce成功、readers1)→D(Stage破棄)→R(解放)が許可される。モデル6順列中1反例。CAS入場拒否とdrainは別検証 |
| [TAS_OBSERVER_CAMERA_ASYNC_THREAD_JOIN_ORDER_VTABLE_AUDIT.md](TAS_OBSERVER_CAMERA_ASYNC_THREAD_JOIN_ORDER_VTABLE_AUDIT.md) | **AsyncFunctorThreadはquit+waitDoneするがStage直接削除より後** | Thread vptr+0x50→quitAndWaitDoneSingleThread→nn::os::WaitThread。E3/Hak Sequence dtorはStageを先に削除し、その後worker/thread終了待ち。G1b pre-deleteは別ゲート |
| [TAS_OBSERVER_CAMERA_E3_PREDELETE_FIRST_STEP_AUDIO_ONLY_AUDIT.md](TAS_OBSERVER_CAMERA_E3_PREDELETE_FIRST_STEP_AUDIO_ONLY_AUDIT.md) | **E3 0x50D330より前の全9 BLを分類** | isFirstStep/WorldWarp/stopAllSe/AudioDirector/isNerve/stopAllBgm/procForRestart。restart側8 B/BLも音声・BGM系と実シンボル照合、地形破棄への直接callなし |
| [TAS_OBSERVER_CAMERA_AUDIO_FINALIZE_STOPALLSE_LIFETIME_AUDIT.md](TAS_OBSERVER_CAMERA_AUDIO_FINALIZE_STOPALLSE_LIFETIME_AUDIT.md) | **Scene+0xC0の正体：AudioDirector** | 0x80C130/178/1BCは音声並列終了、+0x68のAudioEffectController+0x40は音声完了。0/75はstopAllSe引数で地形借用の安全猶予ではない |
| [TAS_OBSERVER_CAMERA_ACTOR_COLLISION_PARTS_LIFETIME_GATE_AUDIT.md](TAS_OBSERVER_CAMERA_ACTOR_COLLISION_PARTS_LIFETIME_GATE_AUDIT.md) | **Actor生死が個別CollisionPartsのvalidityを変更** | 0x170B生成、Actor+0x80格納、makeActorAlive/Dead→system validate/invalidate→Octree接続変更、Stage寿命とは別のG2b coherence gate |
| [TAS_OBSERVER_CAMERA_G1B_COVERAGE_ACCEPTANCE_MATRIX.md](TAS_OBSERVER_CAMERA_G1B_COVERAGE_ACCEPTANCE_MATRIX.md) | **G1bとG2bの検証合否・静的カバレッジ** | Hakoniwa/E3 Nerve＋Sequence本体destructorの4先行ゲート、Stage通常/deleting destructor差、ABA/CASフィルタ/ringの誤判定条件、Native借用解禁条件 |
| [TAS_OBSERVER_CAMERA_SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT.md](TAS_OBSERVER_CAMERA_SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT.md) | **E3/Hakoniwaの本体デストラクタもStageを直接破棄する** | 0x50AF7C・0x50E428による2つのNerve迂回破棄、E3全15種のRTTI対応、DestroyToRebootEndは別関数、StageScene通常/destructor2入口、早期G1b破棄ゲート4種 |
| [TAS_OBSERVER_CAMERA_E3_DESTROY_NERVE_RTTI_RESOURCE_WORKERS_AUDIT.md](TAS_OBSERVER_CAMERA_E3_DESTROY_NERVE_RTTI_RESOURCE_WORKERS_AUDIT.md) | **E3共有5 Nerveは全てDestroy系、早期G1b候補を再評価** | 5つのRTTI→0x50D13C、2つのリソースworkerの関数・実名・再start、対象Scene限定で早期traceを試す条件 |
| [TAS_OBSERVER_CAMERA_E3_HELPER_WORKERS_READY_RETURN_EARLY_GATE_AUDIT.md](TAS_OBSERVER_CAMERA_E3_HELPER_WORKERS_READY_RETURN_EARLY_GATE_AUDIT.md) | **E3削除workerより先に補助worker完了を待つとは限らない** | +0x1E0 helper内部2 workerはStage削除worker start後に完了確認。E3 handler falseはScene/inner nullでも起こる。0x50D13Cの5 Nerve共用入口では無条件quiesce禁止 |
| [TAS_OBSERVER_CAMERA_HAKONIWA_WAIT_NERVE_FLAG_READY_AUDIT.md](TAS_OBSERVER_CAMERA_HAKONIWA_WAIT_NERVE_FLAG_READY_AUDIT.md) | **通常Hakoniwaは中間Nerveを選ぶ** | +0xF0 state初期化でw3=1→+0x31=1、他9 direct callersは0。Wait NerveのScene+0xC0処理、ready=+0x68/+0x40、即時Delete条件、+0x34の0/75はゲーム処理引数 |
| [TAS_OBSERVER_CAMERA_HAKONIWA_DELETE_STATE_DISPATCH_BRIDGE_AUDIT.md](TAS_OBSERVER_CAMERA_HAKONIWA_DELETE_STATE_DISPATCH_BRIDGE_AUDIT.md) | **Sequenceから削除stateの実Nerveへ至る呼出し連鎖** | +0xF0 stateをSequence Nerve表に登録→selected state virtual+0x30→0x9597D4→Prepare/Delete。通常base update内ならmovement後、+0x31で中間待機Nerveへ分岐 |
| [TAS_OBSERVER_CAMERA_G1B_NERVE_OWNER_PENDING_SCENE_AUDIT.md](TAS_OBSERVER_CAMERA_G1B_NERVE_OWNER_PENDING_SCENE_AUDIT.md) | **Nerve callbackのstate由来と更新順、停止後movementの検証** | state=*(NerveKeeper**)x1・state+0x20はworker同一Scene欄、Sequence+0x408と削除state+0xF0は別物、+0x80 pending Scene再公開、traceのQuiescing後movement抑制盲点、E3 direct caller |
| [TAS_OBSERVER_CAMERA_G1B_MISSING_PREDELETE_NERVE_DISPATCH_AUDIT.md](TAS_OBSERVER_CAMERA_G1B_MISSING_PREDELETE_NERVE_DISPATCH_AUDIT.md) | **b8f7a27のYuzu事前イベント欠落の根本原因** | Hakoniwaのhook 0x5119C4/0x511A60と実Nerve vtable entry 0x511ABC/0x511AECが異なる。Nerve ABI x1→state、G1b最小修正と再試験ゲート |
| [TAS_OBSERVER_CAMERA_E3_ASYNC_DELETE_PRESTART_GATE_AUDIT.md](TAS_OBSERVER_CAMERA_E3_ASYNC_DELETE_PRESTART_GATE_AUDIT.md) | **E3にも独立した削除worker・pre-start停止地点** | +0x1D0 AsyncFunctorThread、+0x1C8は別worker。0x50D358でbase Scene null化、0x50D3B4 start、0x50BAFC worker内でdeleting destructor |
| [TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md) | **専用ringでKCollisionServerを利用する代替案** | 下位checkArrowの直接write setは渡されたring・任意output・stack中心。上位CollisionParts wrapper再現は高コスト、逐次Native queryが第一候補 |
| [TAS_OBSERVER_CAMERA_SKIP_FLAG_NERVE_NATIVE_ARROW_QUERY_AUDIT.md](TAS_OBSERVER_CAMERA_SKIP_FLAG_NERVE_NATIVE_ARROW_QUERY_AUDIT.md) | **検索skipの後段もNative Arrow衝突へ到達** | +0x48Dのskip後に2 Nerve→active keeper vtable+0x38→CollisionParts::checkStrikeArrow、共有ringへの条件付き副作用 |
| [TAS_OBSERVER_CAMERA_ARROW_FOUR_OFFSETS_LIFETIME_SKIP_AUDIT.md](TAS_OBSERVER_CAMERA_ARROW_FOUR_OFFSETS_LIFETIME_SKIP_AUDIT.md) | **4補助点の専用48B領域・再計算とG2a取得位置** | +0x480配列のctor確保→update時の4点生成/正規化、早期終了/検索skipの分離、0x972D7Cでfloat bitsを値のみ記録する案 |
| [TAS_OBSERVER_CAMERA_BORROWED_COLLISION_GEOMETRY_AUDIT.md](TAS_OBSERVER_CAMERA_BORROWED_COLLISION_GEOMETRY_AUDIT.md) | **元地形を移動させない借用PtrArray** | 元Octreeの範囲列挙→専用PtrArray、Octreeへの再登録は元リストを書換、invalidate後も配列参照が残る、native queryは禁止 |
| [TAS_OBSERVER_CAMERA_SCENE_EPOCH_BORROWED_POINTER_LIFETIME_AUDIT.md](TAS_OBSERVER_CAMERA_SCENE_EPOCH_BORROWED_POINTER_LIFETIME_AUDIT.md) | **scene世代と本物のポインタ寿命** | Request/PreparedCloneのatomic世代管理、借用地形・ticketのTOCTOU、stage切替で全読者終了待ちが必要 |
| [TAS_OBSERVER_CAMERA_EXECUTE_TABLE_COLLISION_PHASE_AUDIT.md](TAS_OBSERVER_CAMERA_EXECUTE_TABLE_COLLISION_PHASE_AUDIT.md) | **カメラ→地形→CollisionDirector→プレイヤーの更新順** | OdysseyDecomp更新テーブル順序と実NSO登録名を照合。純正カメラ候補とpost-Octree観賞用候補は同フレームでも参照世代が異なり得る |
| [TAS_OBSERVER_CAMERA_128_CANDIDATE_NATIVE_PHASE_GATE.md](TAS_OBSERVER_CAMERA_128_CANDIDATE_NATIVE_PHASE_GATE.md) | **純正候補128件上限・実行フェーズの判断** | CameraArrowColliderのin-object PtrArray(128)、pushBackは無言打ち切り、現行clone試験はorig(scene)前、G1b→G2a→G2bの許可条件 |
| [TAS_OBSERVER_CAMERA_NATIVE_CANDIDATE_SWEEP_KEEPER_SCOPE_AUDIT.md](TAS_OBSERVER_CAMERA_NATIVE_CANDIDATE_SWEEP_KEEPER_SCOPE_AUDIT.md) | **純正カメラの候補検索・keeper差替えを命令復元** | CameraArrowCollider::updateの中心／半径（区間中点＋4補助点）、PtrArrayの旧状態保存→一時切替→復元、skip flagと容量を再現するための条件 |
| [TAS_OBSERVER_CAMERA_DYNAMIC_PARTS_OCTREE_MOVEMENT_AUDIT.md](TAS_OBSERVER_CAMERA_DYNAMIC_PARTS_OCTREE_MOVEMENT_AUDIT.md) | **動く地形のMatrix更新とOctree所属再配置** | CollisionDirector::executeはactive keeperのmovementを呼ぶ。Octreeはリスト再配置、PtrArrayのmovementはret。元Directorを借用側で切替るのは不可 |
| [TAS_OBSERVER_CAMERA_WORKER_COMPLETION_PREDELETE_GATE_AUDIT.md](TAS_OBSERVER_CAMERA_WORKER_COMPLETION_PREDELETE_GATE_AUDIT.md) | **削除worker完了判定・pre-delete reader停止** | AsyncFunctorThread::start/isFinished、exePrepareでbase Scene pointerを先にnull、E3別経路、trace writerとobserver readerを区別、G1bを先行 |
| [TAS_OBSERVER_CAMERA_8CE69A_TEARDOWN_QUIESCE_GATE.md](TAS_OBSERVER_CAMERA_8CE69A_TEARDOWN_QUIESCE_GATE.md) | **最新Yuzu破棄順とborrow停止契約** | 3回のmovement終了→別worker削除、Sequence::movement→updateNerve、base/派生Scene pointer失効差、native reader0とG1a/G1bの非ブロッキング検証 |
| [TAS_OBSERVER_CAMERA_7073704_REVIEW.md](TAS_OBSERVER_CAMERA_7073704_REVIEW.md) | **7073704の実装レビュー・次の検証ゲート** | Stage削除worker/E3別経路とreader停止、純正CameraMoveLimitフィルタと検索valid/radius、CandidateCollectorのoverflow、G0–G6 TAS比較 | 
| [TAS_OBSERVER_CAMERA_CURRENT_STATUS_2026-11-01.md](TAS_OBSERVER_CAMERA_CURRENT_STATUS_2026-11-01.md) | **まず読む・現状総まとめ** | 目的／現在の第一候補（主描画1回の行列差替え）／確定した危険／未解決P0／次の作業順 |
| [TAS_OBSERVER_CAMERA_PLAN.md](TAS_OBSERVER_CAMERA_PLAN.md) | **最終目的と完了条件** | TAS内部カメラを変えず、観賞用は独立入力で純正のマリオ追従制約を可能な限り使用 |
| [TAS_OBSERVER_CAMERA_REVERSE_RESEARCH.md](TAS_OBSERVER_CAMERA_REVERSE_RESEARCH.md) | **全体の実装設計判断** | 不採用候補・主要NSO関数・共有状態の危険 |
| [TAS_OBSERVER_CAMERA_PROVENANCE.md](TAS_OBSERVER_CAMERA_PROVENANCE.md) | **出典監査** | NSO命令、OdysseyDecomp固定コミット行、LunaKit既存コードの対応表 |
| [TAS_OBSERVER_CAMERA_REPRODUCE.md](TAS_OBSERVER_CAMERA_REPRODUCE.md) | **実証・再実行手順** | NSO SHA-256、LZ4展開、全セグメントSHA、91,231シンボル、12関数バイト署名、BL解析 |
| [TAS_OBSERVER_CAMERA_SIDE_EFFECT_AUDIT.md](TAS_OBSERVER_CAMERA_SIDE_EFFECT_AUDIT.md) | **共有状態監査** | FollowLimitの派生オブジェクト、Directorの書き込み、更新順 |
| [TAS_OBSERVER_CAMERA_SWITCHER_AUDIT.md](TAS_OBSERVER_CAMERA_SWITCHER_AUDIT.md) | **switcher / ticketの独立性** | viewごとに13優先度×start/endの要求領域、容量チェックとposerの共有リスク |
| [TAS_OBSERVER_CAMERA_VTABLE_RAIL_START_AUDIT.md](TAS_OBSERVER_CAMERA_VTABLE_RAIL_START_AUDIT.md) | **起動・ABI・レール** | 実vtable・BLR呼び先、`CameraStartInfo`19フィールド、view別RailRider |
| [TAS_OBSERVER_CAMERA_RAIL_SWITCH_ANGLE_STATE_AUDIT.md](TAS_OBSERVER_CAMERA_RAIL_SWITCH_ANGLE_STATE_AUDIT.md) | **レール切替・角度Nerveの詳細** | Keeper変更時のフラグとNerve7オブジェクト、AngleCtrlの4つの専用確保領域、オフライン再検証 |
| [TAS_OBSERVER_CAMERA_ANGLE_UPDATE_INFO_ABI_AUDIT.md](TAS_OBSERVER_CAMERA_ANGLE_UPDATE_INFO_ABI_AUDIT.md) | **角度更新ABI・入力の出所** | UpdateInfoの0x64バイト配置、スタック上生成、感度/スナップショット/ターゲット判定の実呼出し |
| [TAS_OBSERVER_CAMERA_ANGLE_NERVE_WRITE_SET_AUDIT.md](TAS_OBSERVER_CAMERA_ANGLE_NERVE_WRITE_SET_AUDIT.md) | **角度制御Nerveの副作用監査** | 8個のNerveオブジェクト、7 exe*の直接書込先とBLR検査、専用Nerve contextの生成・更新 |
| [TAS_OBSERVER_CAMERA_FOLLOWLIMIT_INITIAL_ANGLE_AUDIT.md](TAS_OBSERVER_CAMERA_FOLLOWLIMIT_INITIAL_ANGLE_AUDIT.md) | **FollowLimit初回角度とViewInfo依存** | 8段階の初期角度優先順位、視線ベクトルの参照先、2つのisFirstCalc、初回startのfallback分岐 |
| [TAS_OBSERVER_CAMERA_PARAM_TRANSFER_CALLBACK_AUDIT.md](TAS_OBSERVER_CAMERA_PARAM_TRANSFER_CALLBACK_AUDIT.md) | **パラメータ転送callback監査** | 名前2段照合、24Bテーブル、旧/新poser引数、登録なしと未解明の間接calleeを分離 |
| [TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md) | **GPU occlusion triple slotと全viewマスク** | 新規Query mask=0xFF、calcでslot mod3更新、draw_はviewMaskで選びcurrent slotを使用、CPUはprevious slotを読む |
| [TAS_OBSERVER_CAMERA_RENDER_SLOT_CAPACITY_NULL_AUDIT.md](TAS_OBSERVER_CAMERA_RENDER_SLOT_CAPACITY_NULL_AUDIT.md) | **view配列境界・preDraw null参照** | CameraDirectorの固定maxViewNum、SceneCameraInfo::initViewInfo無境界store、preDrawはisValid=falseでもCameraViewInfoを無条件参照、view0専用drawSystem |
| [TAS_OBSERVER_CAMERA_SUB_RENDERER_VIEW1_GATE_AUDIT.md](TAS_OBSERVER_CAMERA_SUB_RENDERER_VIEW1_GATE_AUDIT.md) | **純正SubCameraRendererのview1依存** | tryCaptureがSceneCameraInfo.viewArray[1]とisValidを直接確認、無効viewではcaptureをskip、同機構直接流用は非干渉を満たさない |
| [TAS_OBSERVER_CAMERA_STAGESCENE_DRAWMAIN_CALLSITE_AUDIT.md](TAS_OBSERVER_CAMERA_STAGESCENE_DRAWMAIN_CALLSITE_AUDIT.md) | **StageScene実描画の呼出し位置** | view0カメラ／投影のstackコピー、SubCameraRenderer先行試行、0x4CCEECの単一drawView、HUD/特殊描画の順序 |
| [TAS_OBSERVER_CAMERA_LOOKAT_MATRIX_COHERENCE_AUDIT.md](TAS_OBSERVER_CAMERA_LOOKAT_MATRIX_COHERENCE_AUDIT.md) | **LookAtCameraの位置/注視点とview行列の整合性** | eye+0x38/at+0x44/up+0x50、matrix+0x08、StageSceneが両領域コピー、GPUはmatrixを直接読む、Projectionも独立構築 |
| [TAS_OBSERVER_CAMERA_SINGLE_PASS_STACK_CAMERA_CONSUMERS_AUDIT.md](TAS_OBSERVER_CAMERA_SINGLE_PASS_STACK_CAMERA_CONSUMERS_AUDIT.md) | **StageScene単一描画の二重consumer** | 主drawViewと後続Chromakeyが同一stack Camera/Projectionを使用、GraphicsSystemInfoはCamera*を保持しpreDrawでclear |
| [TAS_OBSERVER_CAMERA_OCCLUSION_GPU_VIEW_RECORD_ALIAS_AUDIT.md](TAS_OBSERVER_CAMERA_OCCLUSION_GPU_VIEW_RECORD_ALIAS_AUDIT.md) | **occlusion GPU viewレコードの上書きとalias** | calcViewは0xC8/viewの行列を書換、範囲外indexは先頭entryへfallback、共有GPU bufferへupload/flush |
| [TAS_OBSERVER_CAMERA_SINGLE_PASS_RENDER_OVERRIDE_GATE.md](TAS_OBSERVER_CAMERA_SINGLE_PASS_RENDER_OVERRIDE_GATE.md) | **単一描画・観賞用行列差替え候補** | 追加valid view／追加drawを避ける設計、GPU feedback/純正clipとの視野差/FollowLimit副作用はP0未解決 |
| [TAS_OBSERVER_CAMERA_MODELCTRL_DRAWBUFFER_MUTATION_AUDIT.md](TAS_OBSERVER_CAMERA_MODELCTRL_DRAWBUFFER_MUTATION_AUDIT.md) | **描画バッファ更新の実書き込み** | ModelDrawerBufferUpdate→ModelCtrl/G3D/UBO、+0x15Cの生産消費と3バッファ共有、追加実行不採用 |
| [TAS_OBSERVER_CAMERA_MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT.md](TAS_OBSERVER_CAMERA_MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT.md) | **calcViewはread-onlyでない** | GPU Zpass結果からModelCtrlの表示flag・DisplayList失効、+0x15C描画バッファ再要求へ波及 |
| [TAS_OBSERVER_CAMERA_DRAWBUFFER_ASYNC_DISPLAYLIST_AUDIT.md](TAS_OBSERVER_CAMERA_DRAWBUFFER_ASYNC_DISPLAYLIST_AUDIT.md) | **モデル描画bufferの非同期時系列** | ModelDrawBufferUpdaterのdraw table worker・Event、display list再生成、共有ExecuteDirector、二度呼びの危険 |
| [TAS_OBSERVER_CAMERA_DRAW_CLIPPING_GAMEPLAY_GATE_AUDIT.md](TAS_OBSERVER_CAMERA_DRAW_CLIPPING_GAMEPLAY_GATE_AUDIT.md) | **描画用clip APIはgameplayも変更** | onDrawClipping/offDrawClippingがmovement executor・hit sensors・effectsを切替、LiveActor::movementはisDrawClipped=trueで続行 |
| [TAS_OBSERVER_CAMERA_OCCLUSION_QUERY_EFFECT_FEEDBACK_AUDIT.md](TAS_OBSERVER_CAMERA_OCCLUSION_QUERY_EFFECT_FEEDBACK_AUDIT.md) | **GPU occlusionからCPUエフェクトへのフィードバック** | ModelOcclusionCullingDirector共有queue/atomic更新、getZPassCount→MoonBasementのeffect ON/OFF、結果鮮度未証明 |
| [TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md) | **render-only描画の共有状態境界** | ViewRendererの明示camera API、drawView→GraphicsSystemInfo::updateViewGpu、preDrawの全view参照、view0 LOD・stage switch |
| [TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md) | **観賞用カメラの先行表示・非同期・TAS干渉** | 有効viewのunion→actor clipping解除→movement executor変更、3並列worker/event、stage/worldロードと区別 |
| [TAS_OBSERVER_CAMERA_KCOLLISION_RING_WRITE_AUDIT.md](TAS_OBSERVER_CAMERA_KCOLLISION_RING_WRITE_AUDIT.md) | **KCollisionServer実書き込み** | 固定FixedRingBuffer<KCHitInfo,512>の+0x10件数・24B要素を書換、caller読戻し、再入性未証明 |
| [TAS_OBSERVER_CAMERA_KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT.md](TAS_OBSERVER_CAMERA_KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT.md) | **Collision keeper vtableと共通固定scratch** | Octree/PtrArray/Dynamicの実関数先、選択時のactiveKeeper、KCHitInfo 512件リングバッファへの共通参照、77直接BL |
| [TAS_OBSERVER_CAMERA_ARROW_HIT_RESULT_LIFETIME_AUDIT.md](TAS_OBSERVER_CAMERA_ARROW_HIT_RESULT_LIFETIME_AUDIT.md) | **ArrowHitInfoの参照寿命** | Director+0x30結果配列の再利用、getFirstPolyOnArrowの生ポインタ返却、カメラwrapperでの値コピー |
| [TAS_OBSERVER_CAMERA_START_COLLISION_SHARED_SCRATCH_AUDIT.md](TAS_OBSERVER_CAMERA_START_COLLISION_SHARED_SCRATCH_AUDIT.md) | **初回衝突の新しい共有書き込み** | start→getFirstPolyOnArrow→checkStrikeArrow、Director+0x20/+0x28フィルタと+0x30ヒットバッファの変化 |
| [TAS_OBSERVER_CAMERA_STARTINFO_PROVENANCE_AUDIT.md](TAS_OBSERVER_CAMERA_STARTINFO_PROVENANCE_AUDIT.md) | **初回CameraStartInfoの生成経路** | 初回/切替の全フィールド出所、StartParamCtrl/AreaObjへの書き込み、switcher/poser/param転送の副作用、再検証コード |
| [TAS_OBSERVER_CAMERA_SCENEINFO_INIT_CACHE_AUDIT.md](TAS_OBSERVER_CAMERA_SCENEINFO_INIT_CACHE_AUDIT.md) | **初期化時の共有参照キャッシュ** | createCameraのsceneInfo注入順、FollowLimit ColliderのCollisionDirector*キャッシュ、Snapshot sceneInfo*キャッシュの命令証拠 |
| [TAS_OBSERVER_CAMERA_ANGLE_NERVE_EFFECTS_AUDIT.md](TAS_OBSERVER_CAMERA_ANGLE_NERVE_EFFECTS_AUDIT.md) | **角度Nerve8件と副作用境界** | Nerve静的オブジェクト→vptr→thunkの実証、User/Water/Flyer/Interpの直接書き込み先、再検証手順 |
| [TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md) | **衝突副作用の条件** | `IsInvalidSearchCollisionParts` とCollider `+0x48D`、Director`+0x08/+0x10/+0x18`の書き込みと復帰 |
| [TAS_OBSERVER_CAMERA_PARAMETER_MAP.md](TAS_OBSERVER_CAMERA_PARAMETER_MAP.md) | **純正カメラ制限のキー** | FollowLimitの30個、CameraAngleVerticalCtrlの7個、キー文字列VAと読み取り命令 |
| [TAS_OBSERVER_CAMERA_2D_GALAXY_AUDIT.md](TAS_OBSERVER_CAMERA_2D_GALAXY_AUDIT.md) | **2D専用処理** | `CameraVerticalAbsorber2DGalaxy`の生成→start→update→applyLimitとtarget依存 |


- **2026-11-02 / 4補助点の動的生成（追加）**：[4offset・skip分岐・G2a観測監査](TAS_OBSERVER_CAMERA_ARROW_FOUR_OFFSETS_LIFETIME_SKIP_AUDIT.md)で、CameraArrowCollider+0x480の48B領域はconstructor時に確保され、4点は同update内で作成・再スケールされることを確認。skipフラグが立ってもNerve更新は走る。**G2aは0x972D7C直前の検索球float32生ビットだけ記録**し、入口skip/早期終了を区別する。G1b→PhaseTraceの先行条件は維持。

- **2026-11-02 / 検索skipの条件を再評価**：[Native Arrow query追跡](TAS_OBSERVER_CAMERA_SKIP_FLAG_NERVE_NATIVE_ARROW_QUERY_AUDIT.md)で、IsInvalidSearchCollisionParts=trueでもskip先がNerve更新で、確認済み2 Nerveからactive keeperのcheckStrikeArrow経由で共有KCollision ringへ至り得ることを実命令/data vtableで確認。**skip=trueをNative queryの安全停止ゲートにしない**。G1b→PhaseTrace/G2aの値のみ診断先行。

- **2026-11-02 / 共有ringを避ける別設計の費用監査**：[下位KCollisionServer write setと専用ring案](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md)で0x85357Cの直接書込がcaller提供ring、optional出力、stack中心であり、KCHitArrowの出力も本callsiteではstackと確認。**専用ringを直接渡す方法は技術的代替候補**だが、CollisionParts wrapper（行列変換・filter・結果変換）の再現が必要で安全性は未証明。第一候補は同期した逐次Native queryを維持し、実行はまだ禁止。

- **2026-11-02 / E3削除経路の重要な修正**：[E3の削除workerとpre-start gate監査](TAS_OBSERVER_CAMERA_E3_ASYNC_DELETE_PRESTART_GATE_AUDIT.md)で、E3 deleteScene(0x50BAFC)が+0x1D0の別AsyncFunctorThreadに登録され、0x50D3B4でstart、0x50D3D0でisFinishedする経路をNSO/dataから確定。**E3の「直接破棄」はdeleteScene内部のBLRを意味し、削除全体が同期的という意味ではない**。+0x1C8は別worker。0x50D358のbase Scene null化と0x50D3B4の間をG1b非blocking記録候補に追加。

- **2026-11-02 / b8f7a27 Yuzu G1b診断の未記録原因を特定**：[Nerve vtableとhook入口の不一致監査](TAS_OBSERVER_CAMERA_G1B_MISSING_PREDELETE_NERVE_DISPATCH_AUDIT.md)で、Hakoniwaの既存pre-delete hookは0x5119C4/0x511A60だが通常Nerve dispatchは0x511ABC/0x511AECへ進み、元methodを呼ばず同等処理をインラインで実行するとNSO/dataで確認。**callback ABIも異なり、x1=NerveKeeper*の先頭にstate***。Yuzu #2531 Active/#2532 worker Quiescingと一致。C++をまだ変更せず、まず2サイト+ABIを修正する最小Codex G1bが次。G2bは未解禁。

- **2026-11-02 / G1b Hook修正前の追補**：[Nerve owner・pending Scene・E3 caller監査](TAS_OBSERVER_CAMERA_G1B_NERVE_OWNER_PENDING_SCENE_AUDIT.md)で、`x1=NerveKeeper*`の`+0`にstateが入り、`state+0x20`は削除workerと同じScene欄と命令で確認。`HakoniwaSequence+0x408`の24B NerveExecutorは削除state`+0xF0`の64Bオブジェクトとは別。**pre-deleteとmovementの前後順は未確定**。一方、base`Sequence+0x80`にpending Sceneがあると`+0x78`null後でもScene movementを再開し得る。現traceは**Quiescing後のMovement/Rejectを全抑制**するため最初の1件だけ保持する追加診断を推奨。E3の`0x50D330`は0x50D1ECから直接BLあり。

- **2026-11-02 / G1b通常経路の未解決リンクを接続**：[Hakoniwa削除stateへのSequence Nerve登録・中間待機監査](TAS_OBSERVER_CAMERA_HAKONIWA_DELETE_STATE_DISPATCH_BRIDGE_AUDIT.md)で、+0xF0 stateは0x50ED40/0x50ED58等でSequence Nerve表へ登録、0x95B1F0→0x959968のselected state virtual+0x30→0x9597D4→state updateNerveを実データで連結。**base Sequence::updateのこの経路ならScene movementから戻った後にPrepare/Delete**。+0x408別Executorの誤同一視は不要。Prepareの+0x31で直接Deleteと0x511B4C中間待機に分岐、workerまでの間隔を固定しない。G1bはpre-quiesceとpost-quiesce movementを観測。

- **2026-11-02 / Prepare後の中間Nerveを絞り込み**：[Hakoniwa Wait Nerveのflag・ready監査](TAS_OBSERVER_CAMERA_HAKONIWA_WAIT_NERVE_FLAG_READY_AUDIT.md)で、通常+0xF0削除stateの初期化0x510310はw3=1→state+0x31=1、ほか9件の直接0x5119A8 callersはw3=0と実NSO全走査で確認。この通常経路はPrepare後に**中間Nerve 0x511B4Cを選ぶ**が、Scene+0xC0とその+0x68がnull等の場合はすぐDeleteへ進み得る。中間Nerveは純正Scene関連処理を実行するため、ObserverだけQuiescingしてもゲームSceneはまだ使用中。静的調査、G1b未再試験。

- **2026-11-02 / E3補助workerとpre-worker hookの限界**：[E3二重helper完了・false返値・早期共通Nerve監査](TAS_OBSERVER_CAMERA_E3_HELPER_WORKERS_READY_RETURN_EARLY_GATE_AUDIT.md)で、E3+0x1E0 helperの内部2本は`0x50D3B4` **Stage削除worker起動後**の`0x50D3C4`で完了検査されることを確認。E3 handler falseはScene/Scene+0xC0 null時にも起こり、削除完了の証拠にできない。さらに0x50D13Cは5つのE3 Nerve実entryが共用し、0x50D330より前にScene側初期化/更新がある。5つはいずれもDestroy系とRTTIで確定。target Scene限定の早期G1b候補、直近はHakoniwa G1b再試験が先。

- **2026-11-02 / E3早期停止候補を更新**：[Destroy Nerve RTTI・resource helper監査](TAS_OBSERVER_CAMERA_E3_DESTROY_NERVE_RTTI_RESOURCE_WORKERS_AUDIT.md)で0x50D13Cへ進む5種類がDestroyToReboot/Reset/Miss・Destroy・DestroyToReloadであることを実RTTIから確定。『5共有だから非削除状態が混入する』という先行懸念を訂正し、**target Scene限定の早期G1b観測候補**とする。E3+0x1E0 helperはホームステージ/WorldListのリソースworker、再start経路あり。worker finishedをparts lifetimeと同一視しない。

- **2026-11-02 / P0: Sequence本体destructorからの直接Stage破棄**：[E3/Hakoniwa destructorとE3全15 Nerve監査](TAS_OBSERVER_CAMERA_SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT.md)。E3+0xB0がnon-nullのままE3Sequenceを解体すると0x50AF7C→Scene virtual deleting dtor、Hakoniwaでは0x50E428→同様。**双方ともDelete Nerve/worker startフックを通る必要がない**。G1bには本体destructor入口の2追加候補と従来Hakoniwa Nerve/E3 0x50D13Cを区別した4ゲートが必要。E3 NerveはRTTIで15種、5種が0x50D13C、DestroyToRebootEndは別0x50D3F0。静的同定のみで実行時順序・native terrain寿命未証明。

- **2026-11-02 / 追加P0・個別CollisionPartsの有効性とG1b誤判定**：[Actor生死・parts生存監査](TAS_OBSERVER_CAMERA_ACTOR_COLLISION_PARTS_LIFETIME_GATE_AUDIT.md)で、partsはActor側0x170B生成・Actor+0x80保存され、makeActorDeadでsystem invalidateされOctree所属にも影響。Scene自体がまだliveでもborrowしたcandidate集合が失効し得る。[G1b合否マトリクス](TAS_OBSERVER_CAMERA_G1B_COVERAGE_ACCEPTANCE_MATRIX.md)に、4種の早期破棄ゲートと現traceのABA・Quiesce CAS結果曖昧さ・停止後Movement/Reject抑制・ring session上書きを整理。Native地形borrowは未解禁。

- **2026-11-02 / Scene+0xC0をAudioDirectorと特定**：[Audio finalize・stopAllSe実シンボル監査](TAS_OBSERVER_CAMERA_AUDIO_FINALIZE_STOPALLSE_LIFETIME_AUDIT.md)で、al::Scene::~→AudioDirector::finalize、Hakoniwa中間/E3 handler/両Sequence destructorのreadyはAudioEffectController非同期終了であることを実命令から確定。削除state+0x34の0/75はstopAllSe(Scene,unsigned int)引数で安全待機時間でない。14シンボル・35命令・21分岐を実NSOで再検証PASS。**Audio終了とborrowed terrainの生存・有効性は独立**。

- **2026-11-02 / E3 0x50D13C前段の全直接callを確認**：[E3第一段音声/WorldWarp監査](TAS_OBSERVER_CAMERA_E3_PREDELETE_FIRST_STEP_AUDIO_ONLY_AUDIT.md)で旧hook 0x50D330より前の9直接BLを列挙。GameData/first-step/Nerve判定のほかはstopAllSe・Audio finalize・stopAllBgm・procForRestartに接続。後者の8直接B/BLもAudio/BGM/Ducking系と実NSOシンボル一致。**前段でCollisionPartsやStage Sceneを直接deleteする実命令はない**。間接call・別経路は別立証。E3 Sequence destructor直deleteは引き続き独立ゲート。

- **2026-11-02 / native Thread joinの厳密な位置**：[AsyncFunctorThread vptr・OS WaitThread再配置とSequence破棄順監査](TAS_OBSERVER_CAMERA_ASYNC_THREAD_JOIN_ORDER_VTABLE_AUDIT.md)で、AsyncFunctorThread::~はvptr+0x50のsead::Thread::quitAndWaitDoneSingleThread(false)→quit→waitDone→nn::os::WaitThreadへ進むと実NSOで確定。しかしE3/Hakoniwa本体destructorは**Stage virtual deleting destructorを先に呼び、その後にworker/thread dtor**。このjoinはObserver reader drainの代用ではなく、G1bの先行停止と同epoch reader0を独立測定。

- **2026-11-02 / G1b CASの安全性限界を反例で確定**：[Quiesceとdrainの線形化反例](TAS_OBSERVER_CAMERA_G1B_LEASE_LINEARIZATION_COUNTEREXAMPLE.md)に`Acquire→Quiesce成功(readers1)→Native Stage破棄→Release`という許可スケジュールを構成。[モデル](../scripts/verify_observer_lease_interleavings.py)で全6順列中1件のdestroy-while-readerを再現。新規reader拒否は保証されるが、既存readerの完了は別契約。G2b native借用の安全証明には使えない。

- **2026-11-02 / G1b実装の静的カバレッジFAILを明示**：[自動hook coverage監査](TAS_OBSERVER_CAMERA_G1B_STATIC_HOOK_COVERAGE_FAIL_AUDIT.md)で現サイト6件を確認、通常Nerve実entry2・Sequence直接Stage破棄2・Stage normal dtor1・callbackのNerve ABI2の**7不足**を検出。[CLI](../scripts/verify_observer_hook_coverage.py)を同梱して、NSO関数hash PASSだけで実装済みと誤判定しない。

- **2026-11-02 / CollisionPartsの確保heap選択を実命令で確定**：[current Heap監査](TAS_OBSERVER_CAMERA_COLLISION_PARTS_ALLOCATION_HEAP_CONTEXT_AUDIT.md)。Actor parts生成2経路とも通常operator new`0x72CBD8`→`sead::HeapMgr::getCurrentHeap(0x74608C)`→Heap vptr+0x30のalloc。Actor+0x80のpointer値だけでalloc heap/メモリfreeを証明できない。Actor system validity、個別parts memory lifetime、Stage heap lifetimeは独立条件。

## 1. 絶対に維持する設計境界
- **2026-11-02 / 7073704確認**：[最新実装の寿命・filter・TAS検証レビュー](TAS_OBSERVER_CAMERA_7073704_REVIEW.md)を追加。Stage削除はHakoniwaのAsyncFunctorThreadとE3の別経路があり、世代照合ではnative pointerの生存を保証しない。ObserverCameraPartsFilterの特殊用途名一致に加え、**native検索のuser/system有効フラグ、bounds radius、collectorの0件Ready/overflow/重複、native側の容量切捨て**を確認する。まずquery不要のStage破棄順診断G1を優先。


- **2026-11-02地形取得ゲート（新規）**：実NSOでは元`CollisionParts*`を別Octreeへ登録すると`CollisionParts+0x18`の所属リストを解除・移動する。[借用PtrArray・Octree範囲列挙監査](TAS_OBSERVER_CAMERA_BORROWED_COLLISION_GEOMETRY_AUDIT.md)では`CollisionDirector::searchCollisionPartsWithSphere(0x84758C)`が**base keeper（Octree）を空間範囲検索し、callbackへ`CollisionParts*`を渡す**経路を特定。専用PtrArrayを作って**衝突queryなし**で参照登録を試すのが次の小さなP0。**native queryは`.data`共有ringに依存するので未解禁**。
- **2026-11-02寿命ゲート（新規）**：[scene epochとborrowed pointer監査](TAS_OBSERVER_CAMERA_SCENE_EPOCH_BORROWED_POINTER_LIFETIME_AUDIT.md)で`ObserverPreparedClone::get`の世代照合は生ポインタを保護しないこと、`SceneEndInitHook`でのresetは破棄前のreader joinではないことを区別。**stage破棄前にborrowされた参照を退役**させるまでnative collision/view処理を有効化しない。

- **新たな最優先の調査候補**：ゲーム用`SceneCameraInfo`/view0を変更せず、`StageScene::drawMain`の既存1回の`ViewRenderer::drawView(0,...Camera,Projection)`に渡す描画用行列だけを観賞用にする。[単一描画行列差替えが第一候補として有望だが安全性未証明](TAS_OBSERVER_CAMERA_SINGLE_PASS_RENDER_OVERRIDE_GATE.md)。GPU occlusion→CPU結果、画面外actorの表示欠落、FollowLimit衝突共有は別P0として残す。


- **新規P0（先行表示/非同期）**：観賞用ViewInfoを`SceneCameraInfo.isValid=true`でゲーム用viewとして有効化すると、ClippingJudgeは有効viewの和集合を使い、遠方actorの`endClipped`→movement executor再登録を起こし得る。ステージのcamera-dependent async resource streamingは未確認だが、**カリング経由のTAS非干渉リスクは実コードで確認**。[先行表示・非同期監査](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)参照。


- TASのカメラ入力・player移動方向・物理シミュレーション・game progressを変えない。描画だけの変化もTAS実行結果へ波及しないか検証する。
- 無登録cloneの生成成功（従来のYuzu診断）は**更新成功を意味しない**。実機・エミュレーターでcloneを動かした安全性は未検証。
- 全`CameraDirector::update()`の二度呼び禁止（target / target collision / switcher等を共有更新）。
- `CameraPoseUpdater::exeActive()`をそのままview1に走らせると`mIsMainView`や`ViewInfo.isValid`が変わり、ゲーム全体のfrustum clippingへ影響する。
- `FollowLimit::movement()`はvirtual`update()`を含む基底`CameraPoser::movement()`を呼ぶ。外側から`FollowLimit::update()`も呼んではいけない可能性。
- 通常poserの`+0xD0`ColliderとFollowLimit独自の`+0x190`Colliderは別。さらに`CameraLimitRailKeeper`のRiderもビュー番号ごとに可変。
- ColliderのBYML`IsInvalidSearchCollisionParts`はtrueならshared Directorの衝突配列検索をバイパスし、falseなら検索結果次第で`CollisionDirector`を書き換える。**「常に書く」「常に戻す」のどちらも誤り**。

## 2. Codexが根拠を再検証する順序

1. `main-100`のSHA-256、build ID、3セグメントSHA-256に一致することを確認。他版は**明確にunsupported**として処理。
2. [REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)でtext / data / rodataを一時領域へ展開し、12関数の署名を照合。ゲームバイナリはGitHubへ入れない。
3. [PROVENANCE](TAS_OBSERVER_CAMERA_PROVENANCE.md)のOdysseyDecomp固定コミット `696db2ff5ed558b053c753de420504b8682f24b0` を参照し、ソース行とNSO命令が同じ内容か自分で確認。
4. [VTABLE_RAIL_START_AUDIT](TAS_OBSERVER_CAMERA_VTABLE_RAIL_START_AUDIT.md)のvtableデータ`0x1C7CF70`とアクセサ命令を検証。単に`BL`の呼び出し元が見つからないことを「メソッドは未使用」の証拠にしない。
5. [COLLISION_STATE_MACHINE](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)で`+0x48D`のBYML文字列と3分岐を確認し、[PARAMETER_MAP](TAS_OBSERVER_CAMERA_PARAMETER_MAP.md)でパラメータの実命令からの取得を検証。
6. **まだ実装しないでよい/安全性未解決**の項目について、静的に確定できる部分と仮説を分け、反証があればそのまま記録。

## 3. 現在の解析ゲート

| ゲート | 静的解析状態 | 不足する根拠 |
| --- | --- | --- |
| NSO 1.0.0同一性・主要関数 | 確認済み | 実行環境でのversion gate |
| Cloneの生成 | 既存Yuzu診断成功 | 更新後の状態比較 |
| FollowLimitのVTable dispatch | **NSOデータ＋BLRで照合済み** | オブジェクト生存期間 |
| `CameraStartInfo`のバイナリ配置と生成元 | **19フィールド照合、初回/切替の構築分岐と値の出所を確認** | FollowLimit::startの残りの衝突/水中/レール処理 |
| ステージBYMLキー | **37個の直参照を抽出済み** | 各ステージでの実際の値・分岐 |
| 2D Galaxy処理 | **生成／起動／更新／適用を特定** | Nerve遷移と他状態の分離 |
| レール制限 | **view別RailRider更新を特定** | view1が他機能に使われない条件 |
| レール切替Nerve・垂直角度制御 | **Keeperフラグ／Nerve配列／専用AngleCtrl確保を静的に追跡** | keeper寿命と全角度制御経路の下流副作用 |
| CameraAngleUpdateInfoの生成・受渡し | **5つのVector3 / stick / boolの出所、ABI・値コピーを追跡** | 共有入力の選択・target collisionの更新時系列 |
| CameraAngleVerticalCtrlのNerve | **8静的Nerveと4主要exeの直接storeを追跡** | transitive call、start/snap処理、setNerve経由の副作用 |
| FollowLimit初回角度 | **8条件の優先度とViewInfo初期姿勢へのfallbackを静的に確認** | observer独立LookAtCamera初期値、後続衝突・水中start |
| sceneInfo初期化時の参照キャッシュ | **Collider+0x18にCollisionDirector*、SnapshotCtrl+0x18にSnapshotSceneInfo*を直接保持** | 更新時の共有書き込みとscene破棄時の寿命 |
| Collision keeper dispatch | **Octree/PtrArray/Dynamicのvtable+0x38実体を確認、+0x08の切替先を特定** | 他NSOによる外部keeper登録と再入契約 |
| 衝突の固定KCHitInfo ring buffer | **.data 0x1DD9498のFixedRingBuffer<KCHitInfo,512>参照を確認** | 下流checkArrowによる全write set・同期/スレッド契約 |
| ArrowHitInfo結果ポインタ寿命 | **Director+0x30へ再利用、一般APIはborrowed pointer、カメラwrapperは即値コピー** | 他callerのポインタ保持寿命、追加queryでの上書き時系列 |
| GPU occlusion view mask / ring slot | **ModelOcclusionQuery ctorのmask=0xFF、全view許容。GPU drawは同一queryのcurrent slot、CPU getterはprevious slot、calcは%3更新** | 複数viewのGPU result resolve挙動と時間差 |
| 純正SubCameraRendererの直接流用 | **tryCaptureはviewArray[1]のnonnull/CameraViewInfo.isValidを確認しinvalidなら早期終了** | 独立camera/texture compositingへの転用範囲、gameplay viewを有効化しない方法 |
| SceneCameraInfo view index境界 | **Ctor固定容量、initViewInfoが無検査store、preDrawがnull viewを無条件参照** | 各stageのmaxViewNumとGPU各配列容量の整合 |
| StageScene主描画の実callsite | **0x4CCEECにViewRenderer::drawView(view0)、純正view0のstack Camera/Projectionを引数で渡す** | hook安全性、GPU state保存/復元、UIやcapture分岐の継続 |
| LookAtCamera matrix/3vector二重保持 | **sead::LookAtCameraはCamera+0x08の3×4行列とeye+0x38/at+0x44/up+0x50を別領域に持ち、GPUはmatrixを直接読む** | observer poseのmatrix再計算、Projection/device行列の整合、eye=at退化 | 
| StageScene描画stackの複数利用者 | **drawView(0x4CCEEC)とChromakeyDrawer(0x4CD018)は同じCamera/Projection stack addressesを渡す** | 両描画の姿勢一致、Camera型内部キャッシュ、borrowed pointer寿命 |
| GPU occlusion view matrix record | **OcclusionQueryDrawer::calcViewがview index*0xC8の領域を書換、範囲外viewならentry0へfallback** | GPU query resolve/CPUへの結果反映、元TAS視点のGPU state保存・分離 |
| 単一描画・観賞用行列差替え候補 | **追加valid viewと追加drawを避ける可能性、game用SceneCameraInfoを変更しない** | GPU occlusion feedback、クリップ済みactorの非表示、renderer各passの行列不一致 |
| ModelCtrl描画bufferの生産・消費 | **ModelKeeper::calc/ModelCtrl::calcViewが+0x15Cへ+0x158をコピーし、ModelDrawerBufferUpdateがCalculate*して+0x15Cを減算** | 3バッファ時系列、GPU/UBOへの描画完了・読取り同期 |
| calcViewのGPU→CPU→DisplayListフィードバック | **ModelCtrl::calcViewがgetZPassCountを読み、表示flag・DisplayList無効化・描画buffer更新counterを再設定** | occlusionの追加passによる結果差分・別frameへの影響 |
| 非同期ModelDrawBuffer・display list | **Scene::movementのEvent待ち/worker起動、ModelGroup再生成、ModelDrawerBaseが共有Counter+0x4のcurrentDrawBufferを直接読む** | 共有bufferのGPU/CPU寿命、observer専用draw listの可否 |
| draw clippingによるgameplay変更 | **onDrawClippingでclip中actorをmovement executor再登録、センサー有効化；offで逆操作** | render-onlyな遠方actor表示・visual proxyの可否 |
| GPU occlusion→CPU effect状態 | **GPU ZPassCountをMoonBasementFallObjFunctionが取得しeffect ON/OFFに使用。getterは前スロットをCPU cache invalidation後に読む** | GPU fence/何frame前か、追加描画の影響と物理/TASへの波及 |
| render-only描画の分離 | **明示Camera/Projection引数を持つViewRenderer入口、内部で共有GPU subsystemへupdateを確認** | drawView保存/復元、index寿命・view GPU/texture、ゲーム用SceneCameraInfoからの分離 |
| view0由来のLOD・stage switch | **ModelLodCtrlがview0 CameraPos/FOV、SwitchAreaTargetInfoがview0 CameraAtを読む** | 観賞用描画がview0を一瞬でも変えないこと、カリング/スイッチ/LOD不変 |
| 観賞用有効viewによるactor更新集合変更 | **ClippingJudgeが全有効viewのfrustum union、LiveActor::endClippedがmovement executorへ再登録** | Observer専用render viewによるTAS gameplay clip集合隔離 |
| ClippingActorHolderの並列更新 | **3 worker、Event待機、ClippingRequestKeeper反映を確認** | observer書換時のdata race・スレッド更新順・frame-synchronized phase |
| Camera依存のstage/world先行ロード | **通常stageName/scenarioNo・worldIdによる資源要求を確認。cameraPos直接トリガは未発見** | actor個別resource要求/LOD/描画遅延初期化のcaller検証 |
| 固定KCHitInfo ringへの実書き込み | **KCollisionServer::checkArrowが+0x10件数と24-byte hit要素を書換。さらに球・矢印・プレイヤー球・円盤の4経路が同じ.data 0x1DD9498を使用** | 全形状を含む衝突queryの再入・スレッド競合条件、hitからArrowInfo変換区間 |
| 初回衝突の共有scratch | **CollisionDirectorの+0x20/+0x28フィルタと+0x30配下ヒット管理をstart経路が書く** | virtual keeper下流、他使用者・再入性、無条件復元ではない条件 |
| Collider共有状態 | **BYML gateと3経路を特定** | フレーム内の他使用者・同期・復元前後 |
| CameraParamTransfer callback | **24B table、二段名前一致、旧/新poserへの間接callback引数を確定** | 他NSOからの登録テーブル/実callbackのwrite set |
| StartParamCtrlの共有副作用 | **選択AreaObj+0x6Dへの条件付き書き込みを確認** | エリア判定の条件と書込がTASへ波及する経路 |
| 通常カメラへの影響ゼロ | **未証明** | TAS同一実行条件での状態比較 |
| 描画・カリング分離 | **未完了** | draw hook順とviewport、被クリップアクターの欠落 |

## 4. 次の静的解析の優先順位

**P0（単一描画・行列差替え）**：[StageScene実draw callsite](TAS_OBSERVER_CAMERA_STAGESCENE_DRAWMAIN_CALLSITE_AUDIT.md)で`StageScene::drawMain(0x4CCAF8)`がview0 Camera/Projectionをstackコピーして`0x4CCEEC`から`ViewRenderer::drawView(0,...)`を1回呼ぶこと、SubCameraRendererのcaptureはそれ以前であることを確認。[単一pass差替え設計ゲート](TAS_OBSERVER_CAMERA_SINGLE_PASS_RENDER_OVERRIDE_GATE.md)では**追加valid view／追加drawを避け、本体`SceneCameraInfo`を不変にできる可能性**を整理。現時点の優先候補。[stack Camera/Chromakey二重consumer監査](TAS_OBSERVER_CAMERA_SINGLE_PASS_STACK_CAMERA_CONSUMERS_AUDIT.md)では、主drawViewの`0x4CCEEC`だけでなく条件付き`ChromakeyDrawer::drawChromakey(0x4CD018)`にも**同じstack Camera/Projection**を渡すと確定し、局所的な描画行列差替えでも複数consumerを整合させる必要があると判明。[GPU view record alias監査](TAS_OBSERVER_CAMERA_OCCLUSION_GPU_VIEW_RECORD_ALIAS_AUDIT.md)では、`OcclusionQueryDrawer::calcView(0xBCA550)`が`0xC8/view`の行列レコードへ直接書き、範囲外view indexなら先頭entryへfallbackする。**単一描画でもGPU query inputの共有状態は変更される**。[LookAtCamera ABI/行列整合監査](TAS_OBSERVER_CAMERA_LOOKAT_MATRIX_COHERENCE_AUDIT.md)では`sead::LookAtCamera`が3x4 matrix (`+0x08`)とeye (`+0x38`)/at (`+0x44`)/up (`+0x50`)を別に保持し、`GraphicsSystemInfo::updateViewGpu`はvectorから再計算せずmatrixを直接読むことを確認。**observer用stackのpos/atだけ変更する方式も不採用**。GPU→CPUのModelCtrl/effect状態、純正clipとの画面外actor表示欠落、純正FollowLimit起動/衝突の共有状態は**未解決**。安全フック/実装認定ではない。

**P0（表示用viewの独立性）**：[view配列容量/null参照監査](TAS_OBSERVER_CAMERA_RENDER_SLOT_CAPACITY_NULL_AUDIT.md)で、SceneCameraInfo固定view数・initViewInfoの無境界store・GraphicsSystemInfo::preDrawGraphicsからのnull非検査参照・drawViewのview0専用処理を確定。追加view番号の任意確保や、isValid=falseなら全処理がskipするとみなす方式は危険。[純正SubCameraRenderer監査](TAS_OBSERVER_CAMERA_SUB_RENDERER_VIEW1_GATE_AUDIT.md)でも、`tryCapture(0x87CA30)`が`SceneCameraInfo.viewArray[1]`の実ポインタと`isValid`を検査し、invalidならcaptureを行わないことを確認。**純正SubCameraRendererの直接流用だけではvalid viewのgameplay clipping混入を回避できない**。[描画共有状態境界監査](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md)の明示camera/projection APIも共有GPU状態更新を行う。**view0のCameraPos/At/FOV、SceneCameraInfo有効view集合は不変**を最優先する。

**P0（GPU occlusionの追加描画副作用）**：[3-slot/query mask監査](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md)で、ModelOcclusionQueryのデフォルトview mask=0xFF、OcclusionQueryDrawer::calcでquery slotを(slot+1)%3、draw_でviewMaskを確認してcurrent slotを使用、getZPassCountでprevious slotを読むことを命令で連結。**追加view1も通常maskでGPU queryに参加し、同一queryの同一slotを使い得る**。GPU queryを2回発行したときのGPU側結果resolve/上書き/加算は未解析。[CPU effectフィードバック監査](TAS_OBSERVER_CAMERA_OCCLUSION_QUERY_EFFECT_FEEDBACK_AUDIT.md)のModelCtrl/MoonBasementの結果利用も考慮。

**P0（遠方actorのrender-only実現）**：[draw clipping gameplay監査](TAS_OBSERVER_CAMERA_DRAW_CLIPPING_GAMEPLAY_GATE_AUDIT.md)で、onDrawClipping/offDrawClippingが**movement executor・hit sensor・effect**を更新し、LiveActor::movementがisClipped=trueでもisDrawClipped=trueなら続行する実命令を確定。**描画復帰用にこのAPIを使う方式は不採用**。[async clipping監査](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)に示した有効viewのfrustum unionもgameplayへ波及する。[非同期ModelDrawBuffer/display list監査](TAS_OBSERVER_CAMERA_DRAWBUFFER_ASYNC_DISPLAYLIST_AUDIT.md)では、`ModelDrawBufferUpdater::executeUpdateAsync`が共有`ExecuteDirector::draw("モデル描画バッファ更新")`を専用workerで実行し`Event::setSignal`、`ModelDisplayListController::update`が`ModelGroup`各`ModelCtrl::recreateDisplayList`へ波及することを確認。**draw-buffer更新やdisplay list生成の二度呼びは不採用**。[ModelCtrl描画バッファ実mutation監査](TAS_OBSERVER_CAMERA_MODELCTRL_DRAWBUFFER_MUTATION_AUDIT.md)では共有3-buffer counter→ModelCtrl::updateModelDrawBuffer→G3D Calculate*・UBO/cache flush・+0x15C減算まで確認。+0x15CはModelCtrl::calcや[calcView状態監査](TAS_OBSERVER_CAMERA_MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT.md)のcalcViewで+0x158から再設定される。**calcViewはGPU occlusion/LOD/display list失効に触れるため、observer用の二度呼びも不採用**。次はread-onlyな既存GPUバッファ/record済みdraw listの同期・所有と、表示proxyの可能性を追う。stage/world resourceのcameraPos直接先読みとTASズレの実発生は未確認。

**P0（2026-11-02追加・動的Octree更新とactive keeper）**：[動的CollisionParts/Octree movement監査](TAS_OBSERVER_CAMERA_DYNAMIC_PARTS_OCTREE_MOVEMENT_AUDIT.md)で`CollisionDirector::execute(0x847574)`が現在のactive keeperへ仮想movementをdispatch、Octree keeperの`movement(0x84B264)`が動く地形のmatrix/valid/boundingに応じたリスト再配置、PtrArray keeperのmovementは**単一RET**と実命令で確認。**元ゲームのDirectorのactive keeperを観賞用へ切替えた状態で本来のexecuteが走ると、動く地形の索引更新をskipし得る**。元Directorはbase Octreeの範囲検索だけ、private DirectorでのみPtrArray切替とする。Octree linked listの再配置中とObserver callback探索は並列にしない。Stage生存＝個々のparts行列・所属が不変、ではない。

**P0（2026-11-02追加・通常Execute更新内の衝突タイミング）**：[更新テーブルと実NSO登録の突合](TAS_OBSERVER_CAMERA_EXECUTE_TABLE_COLLISION_PHASE_AUDIT.md)で固定OdysseyDecompの通常`更新`に**カメラ→クリッピング/センサー→コリジョン地形各Actor→コリジョンディレクター→プレイヤー**の順序があり、実NSO`CollisionDirector::CollisionDirector(0x846950)`が`0x847084`で`registerExecutorUser`へ日本語の同名listを登録、`CameraDirector::execute(0x831990)`は`update(0x831994)`へ分岐することを照合。**post-CollisionDirectorは更新済みOctreeを検索する候補だが、同一frameで早期に実行された純正CameraArrowColliderとの候補集合一致検査には時間差・地形世代差が混ざり得る**。G1b完了後、G2-PhaseTrace（Camera/CollisionDirectorのentry/exitとframe/tick/thread、実地形なし）を優先。スクリプトに17命令・7直接分岐先のガードを追加。全sceneでの実順序／排他はまだ未証明。

**P0（2026-11-02追加・純正候補128件の無言打ち切りと更新フェーズ）**：[128候補上限／native検索フェーズ監査](TAS_OBSERVER_CAMERA_128_CANDIDATE_NATIVE_PHASE_GATE.md)で`CameraArrowCollider`が`this+0x20`の`sead::PtrArrayImpl`に**128個のCollisionParts*を内部確保**し、`pushBackCollisionParts(0x972DDC)`が満杯なら**エラーなしreturn**すると実命令で確定。候補128件一致でも完全性は不明（native自体が追加候補を捨てる）。さらに現在の`RunTasHookScene`では全clone診断が**`orig(scene)`より前**であり、衝突/Octreeがそのフレームの更新を終えている証拠はない。`orig(scene)`後もdraw-buffer workerが新規起動済みなので全worker停止保証にはならない。**G1b（native ptrを使わないreader診断）→G2a（純正検索球の値だけ記録）→G2b（安全フェーズで候補収集）**の順に限定。静的検証スクリプトへ合計44命令のガードを追加済み。

**P0（2026-11-02追加・純正候補検索半径とkeeper復元）**：[CameraArrowCollider純正候補検索・一時keeper監査](TAS_OBSERVER_CAMERA_NATIVE_CANDIDATE_SWEEP_KEEPER_SCOPE_AUDIT.md)で、`CameraArrowCollider::update(0x972B50–0x972DBC)`が**衝突区間中点と四補助点で範囲検索球を計算**し、`getCollisionPartsPtrArray→validate→Nerve更新→restore/invalidate`で**既存PtrArray状態を保存・復元**する実装を確認。Observer側は元Octreeへの再登録を避け、private Directorとprivate PtrArrayでこのパターンを参照する。ただし保存・復元と、`invalidate`後もkeeperに残るPtrArray*の寿命管理は別。candidate一致には位置・radius・filter・valid flags・callback順・overflow条件を合わせる。

**P0（2026-11-02追加・worker完了はobserver reader終了を意味しない）**：[worker完了フラグ／pre-delete停止監査](TAS_OBSERVER_CAMERA_WORKER_COMPLETION_PREDELETE_GATE_AUDIT.md)では`HakoniwaStateDeleteScene::exeDeleteScene(0x511A60)`の`0x511A7C AsyncFunctorThread::start`、`0x511A84 isFinished`、`AsyncFunctorThread+0x18`の完了byteを実命令で連結。Sequence状態進行はworker完了後だが、**別threadの借用readerを終了させる機構ではない**。`exePrepare(0x5119C4)`がbase Scene ptrを先にnull化してもworkerは`state+0x20`のsceneを後で破棄する。E3別経路も対象。最初はG1bの**地形参照ゼロのdummy lease/reader-count診断**でデストラクタ入場時にreader=0を確認する。

**P0（最新8ce69a0・破棄停止契約）**：[8ce69a0更新／破棄順とQuiesceゲート](TAS_OBSERVER_CAMERA_8CE69A_TEARDOWN_QUIESCE_GATE.md)を入口とする。通常`Sequence::update`では`Scene::movement`から戻ってから`updateNerve`、3回のYuzu観測では最後のmovement終了から約621～627ms後に別threadの削除workerが始まった。ただし**この間隔を保証された待機猶予と見なさない**。`HakoniwaStateDeleteScene`と`E3Sequence`の削除入口、base`Sequence+0x78`と派生`HakoniwaSequence+0xB0`の失効時差、StageScene dtor前の**observerNativeReaderCount=0**が必須。現`ObserverSceneTrace::writers=0`はtrace writer数でありborrowed地形のreader数ではない。**次はG1a: 現HEADの診断再試験→G1b: native ptr借用なしのphase/reader観測**。デストラクタ内の無条件waitは禁止。G2の地形borrowは停止契約が確認できるまで行わない。

**P0（新規・元地形の安全な参照）**：[地形borrow監査](TAS_OBSERVER_CAMERA_BORROWED_COLLISION_GEOMETRY_AUDIT.md)で元Octreeへの`addCollisionParts`は所属リスト移動が発生すると実命令で確認、観賞用への再登録を不採用。`CollisionDirector::searchCollisionPartsWithSphere(0x84758C)`のbase Octree範囲列挙で元`CollisionParts*`を集め、私有のPtrArray keeperで**非所有参照を持つ方式**を優先する。`validateCollisionPartsPtrArray`で借用配列をセットし、`invalidate`では**配列ptr自体が消されない**のでscene寿命まで保持する。[scene epoch/借用寿命監査](TAS_OBSERVER_CAMERA_SCENE_EPOCH_BORROWED_POINTER_LIFETIME_AUDIT.md)では既存世代チェックはreaderとStage破棄との排他・生存保証にならないと確認。最初は**固定地形、少数のポインタ、ネイティブ衝突queryなし**。主Director所属・件数・active Keeperが不変かを観察する。次にStage出入りの失効を検証し、**その後に**共有scratchとフレーム内同期を解く。

**P0（衝突の共有状態）**：[keeper dispatch/固定scratch監査](TAS_OBSERVER_CAMERA_KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT.md)、[ring書込監査](TAS_OBSERVER_CAMERA_KCOLLISION_RING_WRITE_AUDIT.md)、[ArrowHitInfo寿命監査](TAS_OBSERVER_CAMERA_ARROW_HIT_RESULT_LIFETIME_AUDIT.md)を維持。共有directorと.data固定FixedRingBuffer<KCHitInfo,512>の再入・同期は未証明。**2026-11-02追補でこの固定ringを球・矢印・プレイヤー球・円盤の4経路が参照する実命令を照合済み**。カメラのArrow queryだけを排他しても不十分。C++は編集しない。

**P1**：`trySwitchLimitObj`の切替とAngleCtrl専有ヒープは[レール詳細監査](TAS_OBSERVER_CAMERA_RAIL_SWITCH_ANGLE_STATE_AUDIT.md)、`CameraAngleUpdateInfo`の出所・値コピーは[ABI監査](TAS_OBSERVER_CAMERA_ANGLE_UPDATE_INFO_ABI_AUDIT.md)、8つのAngleCtrl Nerveと主要4関数の直接書き込みは[副作用監査](TAS_OBSERVER_CAMERA_ANGLE_NERVE_EFFECTS_AUDIT.md)を参照。残るのはAngleCtrlの全callee、sceneInfo/targetの実共有経路。続けて`CameraAngleVerticalCtrl::update`、`FollowLimit::trySwitchLimitObj`、`CameraVerticalAbsorber2DGalaxy::exe*`、水中・キャプチャ・デモ、描画前カリング。

**P2**：追加ビルドでのシンボル不整合への対応、将来バージョンの互換性。

「実装可能」と「安全性が検証済み」は区別すること。C++の実装を編集する場合、ユーザーの明示的な実装指示および実機／実行環境の検証方針に従うこと。
