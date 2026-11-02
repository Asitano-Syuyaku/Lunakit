# TAS Observer — 通常更新テーブルのカメラ→地形→CollisionDirector順序と、安全な候補収集フェーズ

調査日 2026-11-02。LunaKit `feature/tas-observer-camera`、SMO 1.0.0 `main-100`。**NSO静的逆解析と固定OdysseyDecompの照合のみ。C++本体変更・Yuzu/実機実行なし。**

根拠 [B]＝提供NSOのAArch64命令・動的シンボル／rodata、[D]＝[固定OdysseyDecomp ExecuteTablesImpl.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Execute/ExecuteTablesImpl.h#L293-L329)、[C]＝LunaKit、[I]＝未検証の設計推論。NSO SHA256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、text SHA256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。

## 1. 通常更新テーブルでの順序 [D]

`ExecuteTablesImpl.h` の `updateTableArr` (293行以降) の関連区間は次の順序。

~~~text
ステージ同期カウンタ
乗り物（カメラ前）[Movement]
カメラ前プレイヤー[Movement]
カメラ前プレイヤー
カメラ              Execute
クリッピング        Execute
センサー            Execute
... 試作用処理・空・波・遠景 ...
コリジョン地形
コリジョン地形[デモ]
コリジョン地形[Movement]
コリジョン地形装飾
コリジョン地形装飾[Movement]
コリジョン地形オブジェ
コリジョン地形オブジェ[Movement]
コリジョンディレクター Execute
地形オブジェ
地形オブジェ[Movement]
...乗り物など...
プレイヤー[Movement]
プレイヤー
~~~

`UpdateTable` (524行以降) では `createUpdateTable("更新", "ステージ同期カウンタ","エフェクト（後処理）")` により上記区間を含む。[D]

**これはテーブルの定義上の順序**。全Stage・demo・snapshotの毎フレームで全行が呼び出されるという証明ではない。`rs::updateNormalState` は部分listを実行する経路もある。

## 2. 実NSOでCollisionDirectorの登録先を裏付け [B]

`CollisionDirector::CollisionDirector(ExecuteDirector*)` VA`0x846950`。終盤は:

~~~asm
847074: ldr x1,[sp,#0x8]     ; 渡されたExecuteDirector*
847078: adrp x2,0x184b000
84707c: add x2,x2,#0xfd7     ; UTF-8 "コリジョンディレクター"
847080: mov x0,x19           ; CollisionDirector*
847084: bl 0x893a04         ; al::registerExecutorUser
~~~

`0x893A04` は `ExecuteDirector::registerUser(0x891698)` へtail branchする。つまりヘッダにある名前と実NSOの登録文字列が一致。[B]

`CollisionDirector::execute(0x847574)` は `director+0x08` の active keeperに対する `vtable+0x58` のvirtual `movement`に委譲する。Octree keeperの `movement(0x84B264)` は動く地形の所属リストを更新し、PtrArray keeperの `movement(0x84B9D8)` は `ret` だけ。[B] [動的地形監査](TAS_OBSERVER_CAMERA_DYNAMIC_PARTS_OCTREE_MOVEMENT_AUDIT.md)。

ゲーム側のDirectorをobserverのPtrArrayへ切り替えたままなら、純正Octree更新がskipされ得るので**主Directorのactive keeperは書き換えない**。[I]

## 3. カメラ処理との接続 [B/D]

`CameraDirector::execute(0x831990)` は `CameraDirector::update(0x831994)` へ直接分岐。`CameraPoser::movement(0x833618)` 内 `0x833A30` と `CameraPoserFollowLimit::movement(0xC8E08)` 内 `0xCA590` は `CameraArrowCollider::update(0x972470)` を直接呼ぶ。[B] 一方、GetMoonやWarpCheckpointのstartなどからも同calleeへ直接BLがあり、**すべてのCameraArrowCollider queryが通常Executeのカメラ行だけで走るとは限らない**。

`al::LiveActorKit::update(0x91057C)` は `0x9105B4` から `ExecuteDirector::execute(0x891894)` を実行。部分listは `al::updateKitList(0x9D0A6C)` → `al::executeUpdateList(0xA69AFC)` → `ExecuteDirector::executeList(0x891980)` の実call pathがある。[B]

## 4. 新たな重要なトレードオフ：安全な検索地点と純正一致地点は別 [I]

通常`更新`テーブルの順序が実行された場合:

~~~text
CameraDirector::update / camera poser / CameraArrowCollider候補検索
  ↓
地形Actor movement・calcAnim
  ↓
CollisionDirector::execute → Octree keeperの動的地形更新
  ↓
プレイヤー移動
~~~

- **G2b安全性優先**：CollisionDirectorのOctree更新完了直後なら、その時点の更新済み空間索引を検索できる可能性がある。ただし他thread／Stage破棄／個別parts破棄との競合回避は別P0。
- **G2b純正候補一致優先**：同じframeでも、純正CameraArrowColliderが前段、observerがpost-CollisionDirectorなら**両者が見たOctreeと行列の更新世代が異なり得る**。候補が異なるだけでフィルタ・半径計算が間違いだと断定しない。
- 実際のCameraArrowCollider query位置・対象Scene・stage epoch・検索球(C,r)、元Octree更新終了の時刻を値のみで記録し、**同一stateを比較した場合だけ候補差を判定**する。
- 現LunaKitの[RunTasHookScene](../src/main.cpp)ではclone生成診断3件は `orig(scene)` （純正Scene::movement）**前**。そこにNative地形列挙を追加しても当該フレームのOctree更新が完了した証拠にはならない。
- `orig(scene)`後はScene::movement自体が終わっても描画バッファの別workerが開始済み。**全CPU/GPUスレッドの静止点とみなさない**。

## 5. もっとも安価な次の検証 [I]

1. **G1b先行**：native pointerなしのdummy reader count／stage退役順。[破棄停止ゲート](TAS_OBSERVER_CAMERA_8CE69A_TEARDOWN_QUIESCE_GATE.md)に従う。
2. **G2-PhaseTrace（値のみ）**：通常更新シーンでCameraDirector::execute、CollisionDirector::executeの入口／出口、Scene::movementの前後を、固定長バッファにscene epoch・thread token・frame・tickとともに記録。削除workerとE3の入口も区別。未実装・未実行。
3. **G2a（値のみ）**：CameraArrowColliderの検索球(C,r)、skip flag、純正候補countをコピーする。純正最大128件・無言打切りは[128候補監査](TAS_OBSERVER_CAMERA_128_CANDIDATE_NATIVE_PHASE_GATE.md)で確認済み。
4. **G2b（借用解禁後）**：固定地形の小範囲列挙のみ、before/afterで元Octree所属・数・active keeper不変。候補の純正比較は**同一検索世代**で行う。
5. **その後**：private PtrArray一時切替→共有KCollision scratchの再入対策確認→Native query→Camera start→render。先走らない。

**注意**：テーブルの順序は実装候補を絞る強い資料だが、各Stage特有の実行path、async更新やScene破棄との排他を証明するものではない。

## 6. read-only検証

~~~bash
llvm-objdump -d --start-address=0x847070 --stop-address=0x84708c /tmp/observer-nso-audit/t2.o
llvm-objdump -d --start-address=0x831990 --stop-address=0x831a18 /tmp/observer-nso-audit/t2.o
llvm-objdump -d --start-address=0x9d0a6c --stop-address=0x9d0a84 /tmp/observer-nso-audit/t2.o
llvm-objdump -d --start-address=0xa69afc --stop-address=0xa69b04 /tmp/observer-nso-audit/t2.o
~~~

NSO展開textの次の11命令ワードを別途照合済み:

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path("/tmp/observer-nso-audit/text.bin").read_bytes()
assert sha256(t).hexdigest()=="ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"
for a,w in {
0x847074:0xF94007E1,0x84707C:0x913F5C42,
0x847080:0xAA1303E0,0x847084:0x94013260,
0x847574:0xF9400400,0x847580:0xF9402D01,
0x831990:0x14000001,0x9D0A6C:0xF9404800,
0xA69AFC:0xF9401000,0x4D1834:0x940F0018,
0x9105B4:0x97FE04B8
}.items():
 assert unpack_from("<I",t,a)[0]==w,hex(a)
print("PASS collision execute registration and partial/full table paths")
~~~

**限定結論**：通常更新テーブル上はカメラ→地形→CollisionDirector→プレイヤーで、CollisionDirectorの登録名・execute動作は実NSOと対応。**安全な候補収集と純正候補一致には異なる時間軸があり得る**。G1bとG2-PhaseTraceで時間・スレッドを裏付けるまでG2bへ進めない。
