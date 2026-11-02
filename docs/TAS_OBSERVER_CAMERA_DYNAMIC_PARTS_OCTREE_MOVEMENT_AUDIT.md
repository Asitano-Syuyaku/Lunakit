# TAS Observer — 動的CollisionPartsの行列更新・Octree所属の再配置・active keeperの副作用

調査日: 2026-11-02。対象: SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。**NSOの静的命令・動的symtab 90,530件・固定OdysseyDecompヘッダの突合。C++変更／ゲーム・Yuzu・実機実行なし。** 実NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、.text SHA `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。一次情報[B] = 実命令、[D] = [固定OdysseyDecomp CollisionParts.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionParts.h)／[CollisionDirector.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionDirector.h)、[I] = 設計推論。

## 0. 新たな結論

**private CollisionDirectorは単に「別のヒット配列」ではなく、ゲーム本体の動く地形のOctree更新処理からobserver側を分離する役割も必要**。[B]

`CollisionDirector::execute(0x847574)`は現在の`director+0x08 active keeper`のvirtual`movement`に直接委譲する。一方:
- `CollisionPartsKeeperOctree::movement(0x84B264)`は子ノードを走査し、動く`CollisionParts`を処理、valid flagとbounding状態によって**所属リストの切離し・Octreeノード再配置**を行う。
- `CollisionPartsKeeperPtrArray::movement(0x84B9D8)`は**単一のRET**で何もしない。

従って、**ゲーム本体のDirectorでPtrArrayが有効なまま`execute`が走ると、通常Octree keeperのmovementが実行されない**。[B/I] Observerが主Directorのkeeperを操作する方式を避け、**元Directorではbase Octreeを読み取り検索するだけ、専用Director側で候補PtrArrayを扱う**という責務分離を徹底すべき。

この条件は**observerが主Directorのactive keeperを変えたとき**のリスクであり、現在の「空のprivate Directorを作っただけ」の実装が既に地形更新を壊しているという意味ではない。また純正CameraArrowColliderもPtrArrayを一時的に有効化するが、それは既存の描画・更新順に含まれており、同じ操作をobserverが任意時点で追加して安全だとは言えない。

## 1. 実行先がactive keeper次第 [B]

`al::CollisionDirector::execute` VA`0x847574` size`0x18`:

~~~asm
847574: ldr x0,[x0,#0x08] ; **director->mActivePartsKeeper**
847578: cbz x0,0x847588
84757c: ldr x8,[x0]       ; vtable
847580: ldr x1,[x8,#0x58]; virtual movement
847584: br x1
~~~

`CollisionPartsKeeperPtrArray::movement` VA`0x84B9D8` size`4`:

~~~asm
84b9d8: ret               ; no-op
~~~

**影響**: main Directorを観賞用PtrArrayへ切替したままにすると、次にmain Directorの`execute`が呼ばれた時`Octree::movement`でなく何もしない関数へ到達し得る。元ゲームの動く足場の空間索引が古いままになる原因になり得る。[B/I] 同時呼出しやフレームの実順序は未実行なので、実際に不一致が出たとは主張しない。

## 2. Octree::movementは動的partsの所属リストを更新する [B]

`CollisionPartsKeeperOctree::movement` VA`0x84B264` size`0xA4`:

~~~asm
84b27c: add x20,x19,#0x28  ; root Node
84b284: bl 0x84b308       ; updateOctNodeCollisionPartsRecursive
84b288: ldr x22,[x19,#0xe0]; movingParts list
...
84b2a4: ldrh w8,[parts,#0x168]; user/system valid flags
84b2b8: ldr x23,[parts,#0x18]; 所属list*
84b2c4: str xzr,[parts,#0x18]; 有効でない条件の切離し
84b2c8: bl 0x72d740       ; linked list removal
84b2d4: str w8,[oldList,#0x10]; old list count--
...
84b2e4: bl 0x84aa7c       ; insertLooseOctree
~~~

`updateOctNodeCollisionPartsRecursive(0x84B308)` size`0x180`はnodeごとにpartsを走査し、`0x84B348 BL 0x849F50`（partsの更新判定/準備）後に、`parts+0x15C`と`+0x16D`の状態を参照。bounding半径`parts+0x160`とcenter`+0x64/+0x74/+0x84`をnode境界と比較し、収まらない場合`0x84B3D4 BL 0x849FFC`で所属ノードのリストを変更する。[B] この`0x849FFC`は[借用地形監査](TAS_OBSERVER_CAMERA_BORROWED_COLLISION_GEOMETRY_AUDIT.md)で以前から特定した**既存リスト解除→新リストへ入れる**関数。

**大事な含意**：たとえStageScene自体がまだ生存中でも、**各`CollisionParts*`の`+0x18`所属listとOctree nodeはフレーム中に変わり得る**。検索Callbackがlinked listを反復中に`Octree::movement`が別threadで走ると、callbackが保持するnode/next pointerが変化し、不正参照の危険がある。[B/I] Observerが範囲収集する時は**元Octree movementとの間に実際の同期順序**が必要。Stage世代だけでは不足。

## 3. CollisionParts::syncMtx/updateMtxが共有Matrixを変更 [B/D]

`CollisionParts::syncMtx(Matrix34f const&)` `0x8480C4`は入力Matrix34の3×4要素を`parts+0x28..+0x57`へコピーし、scaleなどを再計算する`0x847BDC`へ進む。引数無し`syncMtx() 0x8480E8`は`parts+0x20`の外部`mSyncCollisionMtx*`を読み、同じ`+0x28..+0x57`を書き換える。[B/D]

`CollisionParts::updateMtx(0x84810C)` size`0x22C`は`+0x28`と`+0x58`の2種類のMatrix34を比較し、条件によって:
- `parts+0x15C`の更新カウンタ／flagを変更（`0x848218–0x848254`）。
- `+0x58..+0x87`、`+0xB8..+0xE7`等のmatrixフィールドをコピー・交換（`0x8482A8–0x8482F0`）。
- scaleベクトルと`parts+0x160`のbounding半径を計算（`0x848260–0x848298`）。

固定[D]ヘッダでは`mSyncMtx, mBaseMtx, mBaseInvMtx, mPrevBaseMtx, mPrevBaseInvMtx`等が`CollisionParts`内部に存在。**CPU上で動的に更新される元ゲームの地形情報をobserverが直接借用**する方式は、「参照先オブジェクトがlive」だけでなく、**matrix＋bounding＋validation＋Octree membershipが同じ更新世代を表す**状態で読む必要がある。[B/I] 生の`CollisionParts*`に対する読取が自動的にatomic snapshotになることはない。

さらに`validateByUser(0x847988)`/`invalidateByUser(0x847A24)`、`validateBySystem(0x847AB0)`/`invalidateBySystem(0x847B4C)`は`+0x168/+0x169/+0x16A`等のflagをstoreし、状態遷移に応じてkeeper側のリスト変更virtualへ分岐する。[B] これもStage存続中のcandidate集合変化の原因となる。

## 4. 候補を集めるときの順序制約 [I]

**固定地形から小さく確認**：

1. 元Directorに`validateCollisionPartsPtrArray`しない。元Directorの**base keeper**を使う`searchCollisionPartsWithSphere(0x84758C)`から、Observer自身が所有する小さな`PtrArray`へ候補`CollisionParts*`を非所有で記録。
2. `CollisionDirector::execute`/`Octree::movement`/`CollisionParts::updateMtx`/`validate/invalidate`と、同一対象の候補列挙が**同時に起きない順序**をStage更新テーブルで調べる。スレッドの違いがある場合は対象の全read/modify/write区間を含む同期契約が必要。
3. 検索callback内で`CollisionParts`のvalidate、所属ノード操作、native衝突query、他threadへのptr publishをしない。**純粋にポインタを収集**。候補配列に対する追加はcapacity超過でfail-closedし、query中には変更しない。
4. Scene end/deletionへの対処は[worker完了/借用停止監査](TAS_OBSERVER_CAMERA_WORKER_COMPLETION_PREDELETE_GATE_AUDIT.md)のG1bで別に確認。**StageHeap生存 ≠ partsの内部stateが不変**。
5. 動的地形は`mSyncCollisionMtx`の指すActor由来matrixが更新され、且つOctreeの再配置が完了した区間に限定して次段階で検証。**G2の固定地形テスト結果を動く床へそのまま一般化しない**。

### リスクの優先度

| Tier | 事象 | 発生条件 |
| --- | --- | --- |
| **0（元Directorを切替える設計なら）** | main CollisionDirector::executeがPtrArray keeperのno-op movementを実行 | 一時切替が元ゲームの更新と重なり、動く地形の索引再配置が欠落し得る。**元Directorを切り替えなければ回避** |
| **0（同時実行なら）** | Octree linked list走査とrelinkが競合 | Observer search callback中にOctree::movementが同nodeを変更すると不正参照が生じ得る |
| **1（動く地形を使うなら）** | Matrix/valid flagの更新中にObserverが読む | matrix・bounding・Octree membershipが異なる世代になり得る |
| **2** | 観賞用候補配列の容量不足 | 元のカメラ用filter/radius/overrunを確認し、fail-closedで候補不完全を報告 |
| **3** | すべてのKCL資源を完全複製 | 高コスト、現状のprivate Director＋借用方式が成立するか先に確認 |

## 5. 読み取り専用再現

~~~bash
llvm-objdump -d --start-address=0x847574 --stop-address=0x84758c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84b264 --stop-address=0x84b488 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84b9d8 --stop-address=0x84b9dc /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x8480c4 --stop-address=0x848338 /tmp/observer-nso-audit/text.o
~~~

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
for a,w in {
0x847574:0xF9400400,0x847580:0xF9402D01,0x847584:0xD61F0020,
0x84B284:0x94000021,0x84B2A4:0x7942D048,0x84B2C4:0xF9000C5F,
0x84B2D4:0xB90012E8,0x84B2E4:0x97FFFDE6,
0x84B348:0x97FFFB02,0x84B34C:0xB9415EC8,0x84B3D4:0x97FFFB0A,
0x848210:0x36000108,0x848254:0xB9015E68,
0x84B9D8:0xD65F03C0
}.items():
    assert unpack_from('<I',t,a)[0]==w,hex(a)
print('PASS live collision matrix and octree movement linkage')
~~~

**上の14命令ワードは今回展開したmain-100と照合済み。** ただしStage更新内の実行テーブル・全スレッドスケジュール・Yuzu実験は未実施。この静的確認だけでnative borrowを解禁しない。
