# docs/ 索引

作成日：2026-11-03

**目的**：`docs/` 直下の資料（80本）から、どの資料を引けばよいかを素早く見つけるための索引。
各文書の内容は書き換えていない。要約は各文書の冒頭・見出し・結論部から作った1行の目安で、
詳細・根拠は必ず元の文書で確認すること。

> **現行の作業指示は [TAS_OBSERVER_CAMERA_OPUS_PLAN.md](TAS_OBSERVER_CAMERA_OPUS_PLAN.md) だけ。**
> 他の資料にある P0・停止条件・「次の作業」・実装ゲート（G1b/G2/G3 等）は、
> OPUS_PLAN.md の判断に置き換えられている。食い違う場合は OPUS_PLAN.md を優先する。

位置づけ（OPUS_PLAN から見た扱い）：

- **S3で参照**：OPUS_PLAN §6（S3：純正FollowLimitによる制約）で役立つ資料。clone の start/movement、
  clone が触る共有状態・衝突、FollowLimit のパラメータなど。
- **参考**：設計の経緯・根拠として残すが、当面の作業では引かない資料（描画方式の監査など。
  S0の実測で描画差替え・Arrow query の干渉は Tier 3 に下がった）。
- **中止**：OPUS_PLAN §1 で中止したテーマ（G1b、E3/Hakoniwa破棄経路、diagnostic lease、
  reader drain、合成プローブ拡張・専用ring経路の延長）の資料。

位置づけの判断のうち、OPUS_PLAN に名指しがないものは索引作成者の判断（推測を含む）。

## 1. 対象外（現行の作業指示/引き継ぎ）

| 文書 | 扱い |
| --- | --- |
| [TAS_OBSERVER_CAMERA_OPUS_PLAN.md](TAS_OBSERVER_CAMERA_OPUS_PLAN.md) | 対象外：現行の作業指示/引き継ぎ |
| [TAS_OBSERVER_CAMERA_OPUS_HANDOFF.md](TAS_OBSERVER_CAMERA_OPUS_HANDOFF.md) | 対象外：現行の作業指示/引き継ぎ |

## 2. 観賞用カメラ資料（TAS_OBSERVER_CAMERA_*、73本からOPUS 2本を除く71本）

表中の文書名は `TAS_OBSERVER_CAMERA_` を省略して表示している（リンク先は正式名）。

### 2.1 入口・要約・計画（6本）

| 文書 | 1行要約 | 位置づけ |
| --- | --- | --- |
| [PLAN](TAS_OBSERVER_CAMERA_PLAN.md) | 当初の実装計画。ユーザー要件（目的・目標の動作・検証項目）と初期の調査メモ・未確定事項 | S3で参照（OPUS_PLANが引く「目標3」等の要件の出典） |
| [CURRENT_STATUS_2026-11-01](TAS_OBSERVER_CAMERA_CURRENT_STATUS_2026-11-01.md) | 旧入口文書。静的解析の要約・設計判断と、11-02〜11-03の追補（G1b、E3、合成KCL等）の時系列 | 参考（「次の作業」はOPUS_PLANに置換） |
| [RESEARCH_INDEX](TAS_OBSERVER_CAMERA_RESEARCH_INDEX.md) | 旧・逆解析資料インデックス（Codex引継ぎ）。読む順、維持すべき設計境界、当時の解析ゲート | 参考 |
| [REVERSE_RESEARCH](TAS_OBSERVER_CAMERA_REVERSE_RESEARCH.md) | 初期の静的逆アセンブル総括。採用候補/不可の方式、主要アドレス表、FollowLimit専用姿勢計算、入力分離 | S3で参照 |
| [7073704_REVIEW](TAS_OBSERVER_CAMERA_7073704_REVIEW.md) | コミット7073704のレビュー。借用地形の停止モデル、CameraCollisionPartsFilterと候補収集、危険Tier | 参考 |
| [8CE69A_TEARDOWN_QUIESCE_GATE](TAS_OBSERVER_CAMERA_8CE69A_TEARDOWN_QUIESCE_GATE.md) | 8ce69a0時点の更新/破棄順を踏まえた地形borrow停止条件と、G1a〜G4の検証順序 | 中止（G1b・破棄経路） |

### 2.2 描画・表示（単一pass、GPU occlusion、カリング、draw buffer）（15本）

| 文書 | 1行要約 | 位置づけ |
| --- | --- | --- |
| [CULLING_ASYNC_STREAMING_AUDIT](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md) | 観賞用viewを有効登録するとClippingJudgeが全view和集合を使い、actor実行カリングが変わる経路の監査 | 参考 |
| [DRAW_CLIPPING_GAMEPLAY_GATE_AUDIT](TAS_OBSERVER_CAMERA_DRAW_CLIPPING_GAMEPLAY_GATE_AUDIT.md) | onDrawClipping/offDrawClippingは描画限定でなくmovement executor・sensorを変えることの確認 | 参考 |
| [DRAWBUFFER_ASYNC_DISPLAYLIST_AUDIT](TAS_OBSERVER_CAMERA_DRAWBUFFER_ASYNC_DISPLAYLIST_AUDIT.md) | draw buffer更新の専用worker、display list再作成、共有DrawBufferCounterとrender-onlyの境界 | 参考 |
| [MODELCTRL_DRAWBUFFER_MUTATION_AUDIT](TAS_OBSERVER_CAMERA_MODELCTRL_DRAWBUFFER_MUTATION_AUDIT.md) | ModelDrawerBufferUpdateからModelCtrl/G3Dへの実書込み。三重化counter、+0x15Cの生産者 | 参考 |
| [MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT](TAS_OBSERVER_CAMERA_MODELCTRL_CALCVIEW_STATE_FEEDBACK_AUDIT.md) | ModelCtrl::calcViewの表示判定がDisplayList失効・DrawBuffer再要求に波及する経路 | 参考 |
| [OCCLUSION_QUERY_EFFECT_FEEDBACK_AUDIT](TAS_OBSERVER_CAMERA_OCCLUSION_QUERY_EFFECT_FEEDBACK_AUDIT.md) | GPUオクルージョンのZ-pass結果がCPU側・effect状態へ戻る経路の特定 | 参考 |
| [OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md) | occlusion queryの三重スロット・全8viewマスク、追加passが同じ結果領域を使う問題 | 参考 |
| [OCCLUSION_GPU_VIEW_RECORD_ALIAS_AUDIT](TAS_OBSERVER_CAMERA_OCCLUSION_GPU_VIEW_RECORD_ALIAS_AUDIT.md) | 単一pass差替えでもocclusionのview0 GPU行列が観賞用になる点、容量超過時の先頭スロットalias | 参考 |
| [RENDER_VIEW_STATE_BOUNDARY_AUDIT](TAS_OBSERVER_CAMERA_RENDER_VIEW_STATE_BOUNDARY_AUDIT.md) | render-only視点の可否。GraphicsSystemInfo共有状態、LOD、stage switchとの境界 | 参考 |
| [RENDER_SLOT_CAPACITY_NULL_AUDIT](TAS_OBSERVER_CAMERA_RENDER_SLOT_CAPACITY_NULL_AUDIT.md) | SceneCameraInfoの固定view容量、null view参照、rendererのview0特別処理 | 参考 |
| [SUB_RENDERER_VIEW1_GATE_AUDIT](TAS_OBSERVER_CAMERA_SUB_RENDERER_VIEW1_GATE_AUDIT.md) | 純正SubCameraRendererはview1有効フラグ依存で、任意cameraを渡せる関数ではないことの確認 | 参考 |
| [STAGESCENE_DRAWMAIN_CALLSITE_AUDIT](TAS_OBSERVER_CAMERA_STAGESCENE_DRAWMAIN_CALLSITE_AUDIT.md) | StageScene::drawMainのview0描画実callsite（drawView）とcapture順、描画hook候補の制約 | 参考 |
| [SINGLE_PASS_RENDER_OVERRIDE_GATE](TAS_OBSERVER_CAMERA_SINGLE_PASS_RENDER_OVERRIDE_GATE.md) | 追加view/drawを避け主描画1回のCamera引数だけ差替える案と、残るP0・非干渉の評価基準 | 参考 |
| [SINGLE_PASS_STACK_CAMERA_CONSUMERS_AUDIT](TAS_OBSERVER_CAMERA_SINGLE_PASS_STACK_CAMERA_CONSUMERS_AUDIT.md) | 単一描画のスタックCamera/Projectionを主3DとChromakey描画の2者が共有することの確認 | 参考 |
| [LOOKAT_MATRIX_COHERENCE_AUDIT](TAS_OBSERVER_CAMERA_LOOKAT_MATRIX_COHERENCE_AUDIT.md) | LookAtCameraのvector/matrix二重保持。GPU更新はmatrixを直接使うため差替え時の整合が必要 | 参考 |

### 2.3 衝突（共有ring、keeper、CollisionDirector、候補検索、地形借用）（16本）

| 文書 | 1行要約 | 位置づけ |
| --- | --- | --- |
| [SIDE_EFFECT_AUDIT](TAS_OBSERVER_CAMERA_SIDE_EFFECT_AUDIT.md) | clone起動前提の全体監査。FollowLimit::initの内部部品、正規更新経路、CollisionDirector共有ポインタ変更 | S3で参照 |
| [COLLISION_STATE_MACHINE](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md) | 衝突配列の状態遷移。+0x48D＝IsInvalidSearchCollisionParts、CameraArrowCollider::updateの3経路 | S3で参照 |
| [START_COLLISION_SHARED_SCRATCH_AUDIT](TAS_OBSERVER_CAMERA_START_COLLISION_SHARED_SCRATCH_AUDIT.md) | FollowLimit::start初回衝突がCollisionDirectorの共有状態・フィルタ・ヒットバッファを書き換える経路 | S3で参照（OPUS_PLAN §4.4が名指し） |
| [KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT](TAS_OBSERVER_CAMERA_KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT.md) | CollisionDirectorの3 keeperスロットと実dispatch、CollisionParts::checkStrikeArrowの固定.data scratch | S3で参照（OPUS_PLAN §4.4が名指し） |
| [KCOLLISION_RING_WRITE_AUDIT](TAS_OBSERVER_CAMERA_KCOLLISION_RING_WRITE_AUDIT.md) | KCollisionServer::checkArrowが固定512件ring（.data 0x1DD9498）を書く経路と再入性の評価 | S3で参照 |
| [ARROW_HIT_RESULT_LIFETIME_AUDIT](TAS_OBSERVER_CAMERA_ARROW_HIT_RESULT_LIFETIME_AUDIT.md) | ArrowHitInfo結果ポインタの共有所有・寿命。getFirstPolyOnArrowはコピーせず後続queryで上書きされる | S3で参照 |
| [NATIVE_CANDIDATE_SWEEP_KEEPER_SCOPE_AUDIT](TAS_OBSERVER_CAMERA_NATIVE_CANDIDATE_SWEEP_KEEPER_SCOPE_AUDIT.md) | CameraArrowColliderの純正候補検索球と、一時PtrArray keeperの保存→切替→復元 | S3で参照 |
| [128_CANDIDATE_NATIVE_PHASE_GATE](TAS_OBSERVER_CAMERA_128_CANDIDATE_NATIVE_PHASE_GATE.md) | 純正候補上限128件の確定と、clone診断が純正movementより前に走っているという更新フェーズの指摘 | S3で参照 |
| [EXECUTE_TABLE_COLLISION_PHASE_AUDIT](TAS_OBSERVER_CAMERA_EXECUTE_TABLE_COLLISION_PHASE_AUDIT.md) | 通常更新テーブルのカメラ→地形→CollisionDirector順序と、安全な検索地点と純正一致地点のトレードオフ | S3で参照 |
| [SKIP_FLAG_NERVE_NATIVE_ARROW_QUERY_AUDIT](TAS_OBSERVER_CAMERA_SKIP_FLAG_NERVE_NATIVE_ARROW_QUERY_AUDIT.md) | 検索skip時もNerveからactive keeper経由でnative Arrow queryが走る経路 | S3で参照 |
| [ARROW_FOUR_OFFSETS_LIFETIME_SKIP_AUDIT](TAS_OBSERVER_CAMERA_ARROW_FOUR_OFFSETS_LIFETIME_SKIP_AUDIT.md) | CameraArrowColliderの4補助点がインスタンス専用48B領域に生成されること、早期終了と検索skipの別経路 | S3で参照 |
| [DYNAMIC_PARTS_OCTREE_MOVEMENT_AUDIT](TAS_OBSERVER_CAMERA_DYNAMIC_PARTS_OCTREE_MOVEMENT_AUDIT.md) | 動的CollisionPartsの行列更新・Octree再配置。private Directorは動く地形の更新から分離する役割も必要 | S3で参照 |
| [PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md) | 下位checkArrowの書込み先分類とObserver専用ring案。結果holderプール、Triangleの地形参照、KCL供給源 | S3で参照（専用ring要否の判断材料に限る。経路の延長は中止） |
| [BORROWED_COLLISION_GEOMETRY_AUDIT](TAS_OBSERVER_CAMERA_BORROWED_COLLISION_GEOMETRY_AUDIT.md) | 元CollisionPartsを再登録せず、元Octreeの範囲検索で借用参照を集めるPtrArray案と代替比較 | 参考 |
| [ACTOR_COLLISION_PARTS_LIFETIME_GATE_AUDIT](TAS_OBSERVER_CAMERA_ACTOR_COLLISION_PARTS_LIFETIME_GATE_AUDIT.md) | Actor個別partsの確保先と、Actor生死でStage破棄前にpartsの有効性が変わること（G2b寿命ゲート） | 参考 |
| [COLLISION_PARTS_ALLOCATION_HEAP_CONTEXT_AUDIT](TAS_OBSERVER_CAMERA_COLLISION_PARTS_ALLOCATION_HEAP_CONTEXT_AUDIT.md) | CollisionPartsの確保heapは固定でなくsead::HeapMgrのcurrent heapで決まること（G2b向け） | 参考 |

### 2.4 カメラ本体（FollowLimit、clone、start、角度Nerve、パラメータ、レール、switcher）（12本）

| 文書 | 1行要約 | 位置づけ |
| --- | --- | --- |
| [FOLLOWLIMIT_INITIAL_ANGLE_AUDIT](TAS_OBSERVER_CAMERA_FOLLOWLIMIT_INITIAL_ANGLE_AUDIT.md) | FollowLimit::startの初期角度の優先順位、start前に設定されるViewInfoとcalcPreCameraDir | S3で参照 |
| [VTABLE_RAIL_START_AUDIT](TAS_OBSERVER_CAMERA_VTABLE_RAIL_START_AUDIT.md) | FollowLimitの仮想呼出し先、startの前提と状態書込み、CameraStartInfoのレイアウト、レールRider | S3で参照 |
| [STARTINFO_PROVENANCE_AUDIT](TAS_OBSERVER_CAMERA_STARTINFO_PROVENANCE_AUDIT.md) | CameraStartInfo 0x40バイトの生成元と、共有CameraStartParamCtrlがエリア状態を書き換える副作用 | S3で参照 |
| [SCENEINFO_INIT_CACHE_AUDIT](TAS_OBSERVER_CAMERA_SCENEINFO_INIT_CACHE_AUDIT.md) | sceneInfo注入順と、FollowLimit専用Collider等がCollisionDirector*などを初期化時にキャッシュする問題 | S3で参照 |
| [PARAMETER_MAP](TAS_OBSERVER_CAMERA_PARAMETER_MAP.md) | FollowLimit/AngleVerticalCtrlが読むBYMLキー一覧（30＋7キー）と設定反映経路 | S3で参照 |
| [PARAM_TRANSFER_CALLBACK_AUDIT](TAS_OBSERVER_CAMERA_PARAM_TRANSFER_CALLBACK_AUDIT.md) | trySwitchCamera時のCameraParamTransfer登録テーブル（24B/entry）と間接callbackの境界 | S3で参照 |
| [ANGLE_UPDATE_INFO_ABI_AUDIT](TAS_OBSERVER_CAMERA_ANGLE_UPDATE_INFO_ABI_AUDIT.md) | CameraAngleUpdateInfoのABI・生成元・movementでの引数形成とAngleCtrl::updateへの渡し方 | S3で参照 |
| [ANGLE_NERVE_EFFECTS_AUDIT](TAS_OBSERVER_CAMERA_ANGLE_NERVE_EFFECTS_AUDIT.md) | CameraAngleVerticalCtrlの8 Nerveと主要4関数の呼出し先・書込み先、純正制限を省略できない理由 | S3で参照 |
| [ANGLE_NERVE_WRITE_SET_AUDIT](TAS_OBSERVER_CAMERA_ANGLE_NERVE_WRITE_SET_AUDIT.md) | 上記の続き。Nerve thunkの実体、7関数の直接/間接呼出し、Nerve本体の直接メモリ書込み | S3で参照 |
| [RAIL_SWITCH_ANGLE_STATE_AUDIT](TAS_OBSERVER_CAMERA_RAIL_SWITCH_ANGLE_STATE_AUDIT.md) | 最寄りレール選択、FollowLimit::trySwitchLimitObjの分岐とNerve遷移、AngleCtrl専用ヒープ | S3で参照（レール場面自体はS4） |
| [SWITCHER_AUDIT](TAS_OBSERVER_CAMERA_SWITCHER_AUDIT.md) | view別switcherは別生成だがターゲット・入力・ticket・sceneInfoはDirector単位で共有されること | S3で参照 |
| [2D_GALAXY_AUDIT](TAS_OBSERVER_CAMERA_2D_GALAXY_AUDIT.md) | IsValid2DGalaxy時に生成されるCameraVerticalAbsorber2DGalaxyの構築・更新経路 | 参考（2DはS4・当面passthrough） |

### 2.5 入力

入力分離だけを扱う独立した文書はない。FollowLimit cloneの入力ロード経路は
[REVERSE_RESEARCH](TAS_OBSERVER_CAMERA_REVERSE_RESEARCH.md) §6「入力分離の実際のロード経路」、
入力holderの共有は [SWITCHER_AUDIT](TAS_OBSERVER_CAMERA_SWITCHER_AUDIT.md) を参照
（S1の物理入力仕様は OPUS_PLAN §4.2/§4.4）。

### 2.6 シーン破棄・寿命（G1b、E3、Hakoniwa、lease）（19本）

| 文書 | 1行要約 | 位置づけ |
| --- | --- | --- |
| [DIAGNOSTIC_LEASE](TAS_OBSERVER_CAMERA_DIAGNOSTIC_LEASE.md) | （英語）G1b診断用reader counter（lease）の設計と、Yuzu観測・静的追補の記録 | 中止 |
| [G1B_COVERAGE_ACCEPTANCE_MATRIX](TAS_OBSERVER_CAMERA_G1B_COVERAGE_ACCEPTANCE_MATRIX.md) | G1b/G2b独立検証と破棄経路カバレッジの受け入れ条件、現traceの偽陽性条件 | 中止 |
| [G1B_LEASE_LINEARIZATION_COUNTEREXAMPLE](TAS_OBSERVER_CAMERA_G1B_LEASE_LINEARIZATION_COUNTEREXAMPLE.md) | G1bのQuiesce成功がreader drainを意味しないことの実行可能な反例（A-Q-D-R） | 中止 |
| [G1B_MISSING_PREDELETE_NERVE_DISPATCH_AUDIT](TAS_OBSERVER_CAMERA_G1B_MISSING_PREDELETE_NERVE_DISPATCH_AUDIT.md) | b8f7a27のYuzuで削除前イベントが出なかった理由（Nerve vtable dispatchの相違） | 中止 |
| [G1B_NERVE_OWNER_PENDING_SCENE_AUDIT](TAS_OBSERVER_CAMERA_G1B_NERVE_OWNER_PENDING_SCENE_AUDIT.md) | G1b Nerve ownerの同一性、二段階の更新順、pending Sceneの再公開とtraceの盲点 | 中止 |
| [G1B_STATIC_HOOK_COVERAGE_FAIL_AUDIT](TAS_OBSERVER_CAMERA_G1B_STATIC_HOOK_COVERAGE_FAIL_AUDIT.md) | 当時のG1b hook 6件が静的7条件で不合格であることと、実バイナリの指紋 | 中止 |
| [E3_ASYNC_DELETE_PRESTART_GATE_AUDIT](TAS_OBSERVER_CAMERA_E3_ASYNC_DELETE_PRESTART_GATE_AUDIT.md) | E3の第二AsyncFunctorThread削除経路とpre-start quiesce地点 | 中止 |
| [E3_DESTROY_NERVE_RTTI_RESOURCE_WORKERS_AUDIT](TAS_OBSERVER_CAMERA_E3_DESTROY_NERVE_RTTI_RESOURCE_WORKERS_AUDIT.md) | E3の5 NerveがすべてDestroy系であることのRTTI確認と、helper+0x1E0のリソースworker | 中止 |
| [E3_HELPER_WORKERS_READY_RETURN_EARLY_GATE_AUDIT](TAS_OBSERVER_CAMERA_E3_HELPER_WORKERS_READY_RETURN_EARLY_GATE_AUDIT.md) | E3の補助worker2本とStage削除worker、ready/戻り値の非同値、より早いNerve経路 | 中止 |
| [E3_PREDELETE_FIRST_STEP_AUDIO_ONLY_AUDIT](TAS_OBSERVER_CAMERA_E3_PREDELETE_FIRST_STEP_AUDIO_ONLY_AUDIT.md) | E3 Destroy共通入口から削除handler前までの直接呼出しが音声・GameData・Nerveに限られること | 中止 |
| [HAKONIWA_DELETE_STATE_DISPATCH_BRIDGE_AUDIT](TAS_OBSERVER_CAMERA_HAKONIWA_DELETE_STATE_DISPATCH_BRIDGE_AUDIT.md) | HakoniwaSequenceから削除state Nerveへの登録・実行の橋渡しと中間待機状態 | 中止 |
| [HAKONIWA_WAIT_NERVE_FLAG_READY_AUDIT](TAS_OBSERVER_CAMERA_HAKONIWA_WAIT_NERVE_FLAG_READY_AUDIT.md) | Hakoniwa中間Nerveが通常初期化で選ばれ、AudioDirectorのready条件でDeleteへ遷移すること | 中止 |
| [AUDIO_FINALIZE_STOPALLSE_LIFETIME_AUDIT](TAS_OBSERVER_CAMERA_AUDIO_FINALIZE_STOPALLSE_LIFETIME_AUDIT.md) | Scene+0xC0はAudioDirectorで、削除のready判定は音声finalize、0/75はstopAllSeの値 | 中止 |
| [SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT](TAS_OBSERVER_CAMERA_SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT.md) | E3/HakoniwaのSequenceデストラクタがDestroy Nerveを通らずStageを直接破棄する経路と全E3 Nerve分類 | 中止 |
| [SCENE_DELETION_WORKER_AUDIT](TAS_OBSERVER_CAMERA_SCENE_DELETION_WORKER_AUDIT.md) | HakoniwaStateDeleteSceneのステージ削除スレッドと破棄順序の実命令確認、Yuzu観測 | 中止 |
| [WORKER_COMPLETION_PREDELETE_GATE_AUDIT](TAS_OBSERVER_CAMERA_WORKER_COMPLETION_PREDELETE_GATE_AUDIT.md) | 削除worker完了フラグの意味、pre-delete停止点、自己デッドロック回避と借用の非干渉モデル | 中止 |
| [ASYNC_THREAD_JOIN_ORDER_VTABLE_AUDIT](TAS_OBSERVER_CAMERA_ASYNC_THREAD_JOIN_ORDER_VTABLE_AUDIT.md) | AsyncFunctorThread破棄時の停止要求+joinと、それが直接Stage破棄より後であること | 中止 |
| [VIRTUAL_DELETE_OPERAND_PROVENANCE_AUDIT](TAS_OBSERVER_CAMERA_VIRTUAL_DELETE_OPERAND_PROVENANCE_AUDIT.md) | 仮想destructorのx0出所から、Stage直接破棄3件と別コンポーネント破棄5件を区別 | 中止 |
| [SCENE_EPOCH_BORROWED_POINTER_LIFETIME_AUDIT](TAS_OBSERVER_CAMERA_SCENE_EPOCH_BORROWED_POINTER_LIFETIME_AUDIT.md) | clone要求のatomic世代管理と実オブジェクト寿命の差、borrowed地形ポインタの失効（TOCTOU） | 参考（生参照をフレームを越えて持たない設計で回避） |

（注：この節の19本のうち18本が「中止」、1本が「参考」。8CE69A_TEARDOWN_QUIESCE_GATE も内容は
破棄経路だが §2.1 に置いた。）

### 2.7 検証・再現手順・出典（3本）

| 文書 | 1行要約 | 位置づけ |
| --- | --- | --- |
| [PHASE_TRACE](TAS_OBSERVER_CAMERA_PHASE_TRACE.md) | （英語）Scene::movement・Camera/CollisionDirector実行順の値のみtrace、純正検索球・候補数の記録とYuzu観測 | S3で参照 |
| [PROVENANCE](TAS_OBSERVER_CAMERA_PROVENANCE.md) | 逆解析の出典・再検証台帳。固定ハッシュ、根拠の階層、ソース照合先、危険な早合点の一覧 | 参考（S3でアドレスを再照合する時に使う） |
| [REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md) | main-100のオフライン再検証手順。版・環境、期待出力、関数先頭バイト照合、Decomp行照合 | 参考（同上） |

## 3. S3で最初に読むべき資料（8本）

| 順 | 文書 | 理由 |
| --- | --- | --- |
| 1 | [SIDE_EFFECT_AUDIT](TAS_OBSERVER_CAMERA_SIDE_EFFECT_AUDIT.md) | clone を start/movement させる前提と共有状態リスクの全体像がまとまっている |
| 2 | [START_COLLISION_SHARED_SCRATCH_AUDIT](TAS_OBSERVER_CAMERA_START_COLLISION_SHARED_SCRATCH_AUDIT.md) | FollowLimit::start の初回衝突が書く共有状態を列挙しており、保存・復元範囲の判断に直結する |
| 3 | [KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT](TAS_OBSERVER_CAMERA_KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT.md) | 共有固定scratchとkeeper dispatchの範囲。「S1の保存・復元で足りるか」の判断材料 |
| 4 | [NATIVE_CANDIDATE_SWEEP_KEEPER_SCOPE_AUDIT](TAS_OBSERVER_CAMERA_NATIVE_CANDIDATE_SWEEP_KEEPER_SCOPE_AUDIT.md) | 純正colliderが毎フレーム行うkeeperの保存→切替→復元。movement時に触る状態が分かる |
| 5 | [FOLLOWLIMIT_INITIAL_ANGLE_AUDIT](TAS_OBSERVER_CAMERA_FOLLOWLIMIT_INITIAL_ANGLE_AUDIT.md) | clone start時の初期角度の決まり方。有効化時に画面が飛ばない仕様（§4.2）との整合に必要 |
| 6 | [VTABLE_RAIL_START_AUDIT](TAS_OBSERVER_CAMERA_VTABLE_RAIL_START_AUDIT.md) | start の前提・状態書込みと CameraStartInfo レイアウトの基準資料 |
| 7 | [SCENEINFO_INIT_CACHE_AUDIT](TAS_OBSERVER_CAMERA_SCENEINFO_INIT_CACHE_AUDIT.md) | clone 内部部品が CollisionDirector* 等をキャッシュする点。専用Director構成の妥当性確認に必要 |
| 8 | [EXECUTE_TABLE_COLLISION_PHASE_AUDIT](TAS_OBSERVER_CAMERA_EXECUTE_TABLE_COLLISION_PHASE_AUDIT.md) | `orig(scene)` 後に clone を動かす位置と純正更新順の差（トレードオフ）を扱っている |

次点：[STARTINFO_PROVENANCE_AUDIT](TAS_OBSERVER_CAMERA_STARTINFO_PROVENANCE_AUDIT.md)（StartInfo生成の副作用）、
[PARAMETER_MAP](TAS_OBSERVER_CAMERA_PARAMETER_MAP.md)（パラメータ）、
[PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT](TAS_OBSERVER_CAMERA_PRIVATE_KCOLLISION_RING_LOWERLEVEL_GATE_AUDIT.md)（専用ringが必要と判断した場合）。

## 4. 観賞用カメラ以外の資料（7本）

| 文書 | 1行要約 |
| --- | --- |
| [AUTOMATIC_FILE_DETECTION.md](AUTOMATIC_FILE_DETECTION.md) | TAS画面の `Detect File Changes` によるTASファイルの補助的な自動変更検知。操作・負荷・FTP時の限界 |
| [EFFICIENCY_CLEANUP.md](EFFICIENCY_CLEANUP.md) | LunaKitの構造（ヒープ、Scene::movementフック、Script）の確認と、機能を保った処理整理・検証範囲 |
| [JAPANESE_KEYBOARD_CRASH_FIX.md](JAPANESE_KEYBOARD_CRASH_FIX.md) | Japanese/System Keyboardボタン操作時のクラッシュ。経路、ログ照合、修正ファイル、実機確認 |
| [STARTUP_CRASH_FIX.md](STARTUP_CRASH_FIX.md) | 起動時UnresolvedSymbolクラッシュの原因帰属・修正・ビルドと静的検証・実機確認 |
| [TAS_DOWN_THROW_FOLLOWUP.md](TAS_DOWN_THROW_FOLLOWUP.md) | Joy-Conなしm-dd下投げの追加対応。TAS終了後のモーション解放と最終フレーム終了順の修正（実機確認済み） |
| [TAS_MOTION_CRASH_FIX.md](TAS_MOTION_CRASH_FIX.md) | TAS・未接続コントローラー時のクラッシュ調査（2026-10-17）と加速度/ジャイロAddon経路の修正 |
| [UPSTREAM_UPDATE_20261024.md](UPSTREAM_UPDATE_20261024.md) | 上流 smo-lunakit `hakkun`（1f042b2）の未取り込み25コミットのマージ。統合内容・検証・配布物 |
