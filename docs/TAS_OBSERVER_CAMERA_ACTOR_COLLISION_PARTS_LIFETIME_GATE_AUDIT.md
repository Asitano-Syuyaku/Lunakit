# TAS観賞用カメラ — Actorの生死と個別CollisionPartsの有効性：Stage破棄以外のG2b寿命ゲート

調査日：2026-11-02。LunaKit `feature/tas-observer-camera` 開始HEAD `f00267cd5f67f9c22f747e8f2d85dc5ad51a987d`、ユーザー提供SMO 1.0.0 `main-100`（NSO SHA256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、.text SHA256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`）を展開して、動的シンボル名・全text直接callers・ARM64本体命令を照合。[B]は実バイナリ・[C]は現行LunaKit・[I]は安全性への推論。**C++ゲーム改造・Yuzu実機・Native地形borrow/queryなし**。

## 1. 個別partsはActor初期化で0x170B確保され、LiveActor+0x80に入る [B]

実NSOの`CollisionParts::CollisionParts` `0x847608`は直接B/BL callerが2件（全text 0xBF1838を走査）。名前もNSO動的シンボルで照合した。

| native実関数 | caller/命令 | 生成と公開 |
| --- | --- | --- |
| `al::initActorCollisionWithResource` `0x8DB2B4`（size `0x36C`） | `0x8DB588 mov w0,#0x170`→`0x8DB58C BL operator new`→`0x8DB59C BL 0x847608` | `0x8DB5F8 BL 0x847B4C`でinitial invalidation後、`0x8DB5FC STR parts,[LiveActor+0x80]` |
| `al::initActorCollisionWithFilePtr` `0x8DB674`（size `0xD8`） | `0x8DB698 mov w0,#0x170`→`0x8DB6B8 BL operator new`→`0x8DB6C8 BL 0x847608` | `0x8DB724 BL 0x847B4C`の後、`0x8DB728 STR parts,[LiveActor+0x80]` |

ここで確認したのは**Actorに依存するparts生成・所有ポインタ保存**であり、allocationされた領域がいつ個別freeされるか・StageHeapとactor heapの関係をこの呼出しだけで確定していない。明示的`CollisionPartsD0/D1/D2`シンボルは本NSOの91,231個の動的symbol集合では未検出（同クラスの23個のmethod symbolは存在）。**「Dシンボル無し＝個別freeが無い」ではない**。

## 2. 通常Actor生死変更でStage破棄前にpartsのsystem validityが変わる [B]

`al::LiveActor::makeActorAlive` `0x90D53C`（size `0x160`）:

~~~asm
90d5a8: ldr x8,[actor,#0x80]   ; ActorのCollisionParts*
90d5ac: cbz x8,0x90d5b8
90d5b0: mov x0,x19            ; actor
90d5b4: bl 0x8d7e50          ; al::validateCollisionPartsBySystem(actor)
8d7e64: ldr x19,[actor,#0x80]
8d7e6c: bl 0x847ab0          ; parts::validateBySystem
~~~

`al::LiveActor::makeActorDead` `0x90D6A8`（size `0x160`）:

~~~asm
90d70c: ldr x8,[actor,#0x80]
90d710: cbz x8,0x90d71c
90d714: mov x0,x19
90d718: bl 0x8d7eb4          ; al::invalidateCollisionPartsBySystem(actor)
8d7eb4: ldr x0,[actor,#0x80]
8d7eb8: b 0x847b4c           ; parts::invalidateBySystem
~~~

つまり**StageSceneのdestructorやDelete workerを一切通らず**、ゲーム内Actor死亡・復帰だけで個別`CollisionParts*`の有効性が変わるnativeルートが存在する。この経路は単なるScene epoch増分では観測できない。[B/I]

`CollisionParts::invalidateBySystem(0x847B4C)`では`0x847B5C`で`parts+0x169` byteを読む。nonzeroのとき`0x847B68`でそのflagをゼロにし、`0x847B6C`で`+0x16A`もゼロ化、別のflag条件成立時には`parts+0x18`の所属を調べてvirtual`disconnectToCollisionPartsList`へtail branchする（`0x847B94..0x847BC8`）。**元Octree・有効flagがStage存続中に変化**することが直接確認できる。

[動的Octree更新監査](TAS_OBSERVER_CAMERA_DYNAMIC_PARTS_OCTREE_MOVEMENT_AUDIT.md)ではOctree::movementもparts+0x18所属リストを再配置する。**Stage dtor開始より前にも地形状態の整合が崩れ得る**という別のP0。現時点で生メモリが自由に解放されるという断定はしない。

### 個別partsの確保heapの追補（2026-11-02）

[通常operator new・current heap追跡](TAS_OBSERVER_CAMERA_COLLISION_PARTS_ALLOCATION_HEAP_CONTEXT_AUDIT.md)で、上記2呼出しは`_Znwm(0x72CBD8)`を呼び、その内部は`sead::HeapMgr::getCurrentHeap(0x74608C)`→vptr+0x30のcurrent Heap allocatorへ進むと実命令で確定。Actor+0x80 raw pointerから当該メモリの所有heapが特定できるわけではない。**Actor system validity・partsメモリ寿命・Scene heap lifetimeは3つの別条件**として保持する。

## 3. Observer借用に必要な2種類の契約 [B/I]

1. **所有・生存（lifetime）**：Stage/Actorのheap、Sequence destructor直行経路、Actor/partsの個別削除・他threadについて、参照中のメモリがliveであること。G1bのScene/Sequence側の非blocking reader gateはこの一部しか覆わない。
2. **内容・有効性（coherence/semantic lifetime）**：Actorがdeadへ遷移してsystem invalidateされていないか、partsのuser/system validity flags、Matrix/Bounds/Octree membershipが一致した更新世代か、search delegate traversal中にrelinkしないか。**メモリがliveでもquery対象としては無効になり得る。**

元DirectorやOctreeをObserverが置換しない。借用するなら元Stage更新と同一安全区間でcandidateを収集し、更新済みflags・Matrix・node membershipの**同一瞬間のスナップショット**を確認する。また結果を他スレッドへ`CollisionParts*`として公開しない。現実装のDummyLeaseは**地形を触らない**ので、この契約はG1bのログだけでは実証されない。G2bではcandidateを得た後、**実Native query前にこの2条件を別々に通す**必要がある。[I]

## 4. 静的再検査・範囲

~~~bash
python scripts/verify_observer_research.py /path/to/main-100
llvm-objdump -d --start-address=0x8db580 --stop-address=0x8db610 text.o
llvm-objdump -d --start-address=0x8db690 --stop-address=0x8db734 text.o
llvm-objdump -d --start-address=0x90d53c --stop-address=0x90d808 text.o
llvm-objdump -d --start-address=0x8d7eb4 --stop-address=0x8d7ebc text.o
llvm-objdump -d --start-address=0x847b4c --stop-address=0x847bd8 text.o
~~~

SMO 1.0.0実textから以下の全体FNV-1a 64bit hashを再算出：`0x8DB2B4 size0x36C→0x9351574ABD10DCB8`、`0x8DB674 size0xD8→0x22C6A31B7AA28DCB`、`0x90D53C size0x160→0x8E3D605423EECC80`、`0x90D6A8 size0x160→0x36C2F13016AF6DE4`。直接`CollisionParts::CollisionParts(0x847608)`へのB/BL callerは`0x8DB59C/0x8DB6C8`の2つ。セグメントhash・代表命令・呼出し集合の一致は**この版の静的同一性のみ**を証明する。
