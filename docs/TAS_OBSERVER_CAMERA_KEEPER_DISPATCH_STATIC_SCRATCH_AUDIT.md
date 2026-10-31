# TAS観賞用カメラ — CollisionDirectorの実keeper dispatch・共有グローバルscratch追跡

調査日: 2026-11-01。対象: LunaKit `feature/tas-observer-camera`、SMO 1.0.0 `main-100`。**静的逆アセンブルのみ。C++編集・Yuzu/実機実行なし。**

この資料は [初回衝突の共有状態監査](TAS_OBSERVER_CAMERA_START_COLLISION_SHARED_SCRATCH_AUDIT.md) のP0「`CollisionDirector::checkStrikeArrow`の`0x8473AC`にある`BLR`の先」を追跡する。既存の [validate/invalidate 状態機械](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md) の単なる再掲ではなく、**実vtableの3候補、生成時の通常keeper、切替先keeperの処理、共通`CollisionParts::checkStrikeArrow`が使う`.data`固定アドレス**を追加する。

## 1. 証拠の固定と区分

- [B] 提供NSOの実命令・実データ／動的シンボル、[D] OdysseyDecomp固定ソース、[I] 設計上の推論。**現場での競合発生・TAS非干渉は未証明**。
- NSO SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`。build ID: `3ca12dfaaf9c82da064d1698df79cda1` + 16個の0バイト。
- 展開セグメント: text VA`0` SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、rodata VA`0xBF2000` SHA-256 `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`、data VA`0x1C4E000` SHA-256 `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。
- 固定OdysseyDecomp: [`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。
- [CollisionDirector.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionDirector.h)、[ICollisionPartsKeeper.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/ICollisionPartsKeeper.h)、[CollisionParts.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionParts.h) の宣言は確認。Octree/PtrArrayの完全な`.cpp`はこの固定コミットの該当パスで見つからないため、**関数内部の証拠はNSO命令**。

## 2. 共有CollisionDirector内の3つのkeeperスロット [B/D]

`al::CollisionDirector::CollisionDirector(ExecuteDirector*)`: `0x846950`。`CollisionDirector.h`の宣言上:

| Director offset | 静的命令が示す内容 | 状態 |
| --- | --- | --- |
| `+0x08` | `mActivePartsKeeper` | 実際の`checkStrikeArrow`が読む現在のkeeper |
| `+0x10` | `mRootOctree` | 通常のOctree、後から`setPartsKeeper`で別のkeeperに差し替え可能 |
| `+0x18` | `mCollisionPartsKeeperPtrArray` | subset検索用の独立したPtrArray keeper |
| `+0x20` | parts filter | [初回衝突監査](TAS_OBSERVER_CAMERA_START_COLLISION_SHARED_SCRATCH_AUDIT.md)の共有フィルタ |
| `+0x28` | triangle filter | 同上 |
| `+0x30` | Arrow hit result buffer | 命令は**このポインタ自体ではなく、指す先の件数・リンクを書き換える** |

生成フローの根拠:

~~~asm
8469a8: bl 0x84b628          ; CollisionPartsKeeperPtrArray::ctor
8469bc: stp x21,xzr,[x23,#0x10] ; x23=director+0x08 -> director+0x18=PtrArray*
...
8470a4: bl 0x84a6b0          ; CollisionPartsKeeperOctree::ctor
8470b0: str x20,[x19,#0x10] ; director->rootOctree
8470bc: str x20,[x23]       ; active keeper = Octree (normal path)
~~~

`0x8470BC`は`0x8470B4`でActiveとPtrArrayを比較し、両者が異なる場合のみ実行。**生成時の通常の選択はOctree**だが、stage初期化後ずっと不変とは言えない。[B]

`CollisionDirector::setPartsKeeper` (`0x8470E0`) は `director+0x10 = suppliedKeeper` とし、**現在activeがPtrArrayでない場合のみ**`director+0x08`も suppliedKeeperに変更する。PtrArray選択中はactiveを変えずに基底keeperだけ差し替える。[B] このため基底slotが将来も必ずOctreeだとは断定しない。

`validateCollisionPartsPtrArray(0x8475C8)`は`director+0x18`を`+0x08`へ入れる。`invalidate(0x8475DC)`は`director+0x10`を`+0x08`へ戻す。[B] **復元先は「生成時Octree」という固定値でなく、その時点の`+0x10`である**。

## 3. `checkStrikeArrow`のvptr +0x38を実データで解決 [B]

`CollisionDirector::checkStrikeArrow` (`0x847218`、size `0x1AC`) の`0x847398–0x8473AC`は:

~~~asm
847398: ldr x0,[x19,#0x08]   ; director->activeKeeper
84739c: ldr x8,[x0]          ; activeKeeper->vptr
8473a0: ldr x8,[x8,#0x38]   ; ICollisionPartsKeeper::checkStrikeArrow
8473a4: ldr x1,[x19,#0x30] ; ArrowHitResultBuffer*
8473a8: add x2,sp,#0x08     ; ArrowCheckInfo reference
8473ac: blr x8               ; **active instance-specific implementation**
8473b0: stp xzr,xzr,[x19,#0x20] ; filter 2種をnull化
~~~

対象3種の**.data vtable（動的`_ZTV`シンボル）**を直接読み、Itanium ABIの先頭`+0x10`を実vptrとして`+0x38`を見ると:

| keeper型 | `_ZTV`のVA | vptr VA | `vptr+0x38`が指す関数 |
| --- | --- | --- | --- |
| `al::CollisionPartsKeeperOctree` | `0x1DDC578` | `0x1DDC588` | `0x84B188` `checkStrikeArrow` |
| `al::CollisionPartsKeeperPtrArray` | `0x1DDC608` | `0x1DDC618` | `0x84B798` `checkStrikeArrow` |
| `DynamicCollisionKeeper` | `0x1D9A590` | `0x1D9A5A0` | `0x551B04` `checkStrikeArrow`（`mov w0,wzr; ret`） |

RTTIポインタも各`vtable+8`から`0x1DDC5F0`、`0x1DDC680`、`0x1D9A620`と一致。[B]

`DynamicCollisionKeeper`は本NSO内に実在するvtable候補で、`checkStrikeArrow`が0を返すことを命令で確認。**実ゲームのCameraDirectorがこれを使うという主張ではない**。本Directorコンストラクタが確保するのはPtrArrayとOctreeであり、外部`setPartsKeeper`から入る別型の利用条件は未確認。

## 4. 2つの実探索経路はどちらもCollisionParts::checkStrikeArrowへ到達 [B]

### Octree側

~~~text
vptr+0x38 -> CollisionPartsKeeperOctree::checkStrikeArrow    0x84B188
             (x3 = Octree+0x28; tail branch)
           -> CollisionPartsKeeperOctree::checkStrikeArrowRecursive 0x84B190
              ├─ al::checkStrikeArrowCore                     0x849CF0 (BL 0x84B1BC)
              │    └─ CollisionParts::checkStrikeArrow       0x848B98 (BL 0x849DA8)
              └─ 子OctNodeを最大8スロット探索して再帰          (BL 0x84B238)
~~~

`0x84B1CC–0x84B248`のchild traversalは、node boundsとクエリ範囲の比較でbranchし、各子に対する`checkStrikeArrowRecursive`を条件付きで再呼出し。`checkStrikeArrowCore`はcollision partsの連結リストを巡回して`CollisionParts::checkStrikeArrow`を呼ぶ。[B]

### PtrArray側

~~~text
vptr+0x38 -> CollisionPartsKeeperPtrArray::checkStrikeArrow  0x84B798
           -> keeper+0x08 で選ばれた sead::PtrArray<CollisionParts> を列挙
           -> CollisionParts::checkStrikeArrow              0x848B98 (BL 0x84B800)
~~~

`0x84B7B0`で`keeper+0x08`を取得、`0x84B7B4`で配列件数、`0x84B7E4–0x84B7E8`で`items[index]`を読み、`0x84B800`が要素ごとの`CollisionParts::checkStrikeArrow`。`0x84B804–0x84B828`でヒット数を加算し、結果配列が満杯なら中断する。[B]

**共通点**：どちらも`CollisionParts::checkStrikeArrow(0x848B98)`へ進む。ただし、探索対象の集合と順序は**Octreeと明示指定されたPtrArrayで異なる**。`validate/invalidate`による`director+0x08`切替は、**同じ方向・フィルタでもヒット対象が変わり得る**という直接的な意味を持つ。[B/I]

## 5. 追加発見：CollisionParts::checkStrikeArrowは.dataの固定scratchを共有 [B]

`CollisionParts::checkStrikeArrow(0x848B98)`本体の`0x848CA0–0x848D20`を追跡した結果:

~~~asm
848ca0: adrp x22,0x1dd9000
848ca4: add  x22,x22,#0x498  ; x22 = .data VA 0x1DD9498
...
848d10: stur xzr,[x22,#0x0C] ; **固定アドレスのバイト+0x0C..+0x13を書換**
848d18: ldr x0,[x21,#0x130]  ; CollisionParts->KCollisionServer*
848d20: bl 0x85357c        ; 下流のKCollisionServer問い合わせ
...
848d24: ldr w26,[x22,#0x10] ; 固定scratchの結果件数相当
848dc0: ldr x9,[x22]        ; scratchの配列ベース
~~~

静的.data内容も直接確認。さらに `0x848D20` のcalleeは**NSO動的シンボル**で `al::KCollisionServer::checkArrow(Vector3f const&, Vector3f const&, sead::FixedRingBuffer<al::KCHitInfo, 512>*, unsigned int*, unsigned int)` と明示される。`x3` に渡すのは `0x1DD9498` の固定領域であり、**512件容量の `KCHitInfo` 用 `FixedRingBuffer` が実際の引数型**であることまで名前と命令で照合できる。[B]

静的.data内容も直接確認:

| VA | 初期データ (LE u64) | 説明 |
| --- | --- | --- |
| `0x1DD9498` | `0x1DD94B0` | .data内のバッファ参照 |
| `0x1DD94A0` | `0x0000000000000200` | `FixedRingBuffer<KCHitInfo,512>` の容量512と整合する管理ワード。個々の32-bit member名までは未同定 |
| `0x1DD94B0` | `0x0000000000000000` | バッファ領域の先頭 |

`0x1DD9498`は**関数stackやCollisionPartsインスタンス内ではなく、NSOの.dataにある固定アドレス**。`CollisionParts::checkStrikeArrow`はOctree経由でもPtrArray経由でも同じこの関数へ到達するので、少なくともこのscratchの**静的共有**は直接確認できる。[B] 外部calleesがこのバッファをどのように埋めるか、その全てのwrite setは未追跡。

**再入性リスク [I]**：同一の`CollisionParts::checkStrikeArrow`呼出しが入れ子になる、または別スレッドで重なれば、外側の問い合わせが使っている固定scratchの結果を内側が更新し得る。**発生が確認されたわけではなく、また純正ゲームが必ずマルチスレッドで使用するという主張でもない**。Observerを既存の描画/入力タイミングから追加更新する設計は、当該共有scratchの同期契約を静的に確定するまで採用できない。

## 6. カメラ以外の利用者は存在するが、同じdirectorインスタンスとは未確定 [B]

textセグメント内のAArch64**直接BL**を全走査すると、`alCollisionUtil::getFirstPolyOnArrow(0x84C080)`への直接呼出し元は**77か所**。シンボル範囲を照合した例:

| caller VA | その関数 |
| --- | --- |
| `0x0055070` | `CapThrowerStateCapThrow::exeThrowStart` |
| `0x015802C` | `KuriboStateHack::control` |
| `0x038E6A0` | `FrogStateHack::isInvalidSurfaceApproach` |
| `0x04606FC` | `PlayerRecoverySafetyPoint::noticeRequestSafetyPoint` |
| `0x01A3958` | `Tsukkun::checkHitBeak` |

これらは**同じ問い合わせAPIを通るゲーム側処理**が複数あるという意味。引数`IUseCollision*`が**同一`CollisionDirector*`を返すかどうか**は個別に追跡が必要。[B/I] また直接BL数はvirtual/関数ポインタ/他NSOからの間接呼出しを含まないため、全利用者の数ではない。

## 7. 読み取り専用の再検証方法 [B]

まず[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)でNSO全体・展開3セグメントのSHA-256を照合し、`/tmp/observer-nso-audit/text.o`を生成する。ゲームは実行しない。

~~~bash
llvm-objdump -d --start-address=0x846950 --stop-address=0x846a00 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x847088 --stop-address=0x847110 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x847388 --stop-address=0x8473c4 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x8475c8 --stop-address=0x847608 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84b188 --stop-address=0x84b264 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84b798 --stop-address=0x84b840 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x848c90 --stop-address=0x848d40 /tmp/observer-nso-audit/text.o
~~~

3実vtable、主要命令、分岐先、カメラ以外の直接呼出し数を検証する最小Python（**read-only**、data.bin VA起点に注意）:

~~~python
from pathlib import Path
from struct import unpack_from
from hashlib import sha256
root=Path('/tmp/observer-nso-audit')
t=(root/'text.bin').read_bytes()
d=(root/'data.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
assert sha256(d).hexdigest()=='761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586'
def u64(va):return unpack_from('<Q',d,va-0x1C4E000)[0]
def w(va):return unpack_from('<I',t,va)[0]
for vt,rtti,entry in [(0x1DDC578,0x1DDC5F0,0x84B188),
                      (0x1DDC608,0x1DDC680,0x84B798),
                      (0x1D9A590,0x1D9A620,0x551B04)]:
    assert u64(vt)==0 and u64(vt+8)==rtti
    assert u64(vt+0x10+0x38)==entry
assert u64(0x1DD9498)==0x1DD94B0 and u64(0x1DD94A0)==0x200
words={0x847398:0xF9400660,0x8473A0:0xF9401D08,0x8473AC:0xD63F0100,
       0x8470B0:0xF9000A74,0x8470E8:0xF9000801,0x8470F4:0xF9000401,
       0x848CA0:0xB000AC96,0x848CA4:0x911262D6,0x848D10:0xF800C2DF,
       0x84B800:0x97FFF4E6,0x84B1BC:0x97FFFACD,0x551B04:0x2A1F03E0}
for va,insn in words.items():assert w(va)==insn,hex(va)
def branch(va):
    insn=w(va)
    assert insn&0x7C000000==0x14000000
    d=insn&0x3FFFFFF
    if d&(1<<25):d-=(1<<26)
    return va+4*d
for call,dest in [(0x8469A8,0x84B628),(0x8470A4,0x84A6B0),
                  (0x84B1BC,0x849CF0),(0x84B800,0x848B98),
                  (0x849DA8,0x848B98),(0x848D20,0x85357C)]:
    assert branch(call)==dest,hex(call)
callers=0
for va in range(0,len(t)-3,4):
    insn=w(va)
    if insn>>26 != 0b100101:continue
    delta=insn&0x3FFFFFF
    if delta & 0x2000000:delta-=0x4000000
    if va+4*delta==0x84C080:callers+=1
assert callers==77,callers
print('PASS 3 keeper vtables; 12 instruction words; 6 branches; 77 direct callers')
~~~

ローカルの拡張版チェックでは、**NSO/3セグメント4ハッシュ＋build ID、3実vtable、25命令ワード、8直接B/BL分岐先、77直接BL件数**が全てPASS。ドキュメントの縮約版は読み取り専用の再現用であり、ゲームバイナリをGitHubに含めない。

## 8. 次の解析ゲート

1. **P0**: `CollisionParts::checkStrikeArrow`の`0x85357C`（KCollisionServer下流）が**`0x1DD9498`の固定scratchをどう書き換えるか**。別スレッド・再入に対するガード（thread-local/ロック/非ネスト契約）があるか静的に追跡。
2. **P0**: `CollisionDirector+0x30`のArrowヒットバッファを読む側、`getStrikeArrowInfoNum`・`getStrikeArrowInfo`の実呼出し元と結果寿命。純正ゲームが追加queryの結果を観測する条件。
3. **P0**: `setPartsKeeper`でOctree以外が登録される経路、`validate`が有効な間の呼び出し順、共有Directorの独立化の実装可能性。
4. **P0**: `FollowLimit::start`の2回の初回衝突問い合わせはすでに[前資料](TAS_OBSERVER_CAMERA_START_COLLISION_SHARED_SCRATCH_AUDIT.md)で条件を分けた。純正Collider用`IsInvalidSearchCollisionParts`でこの全経路が回避されるという推定は不可。
5. **P1**: 初回衝突以外の水中/レール/2D/drawの実装依存と、TASフレームの不変性比較。

**判断**：現在の純正collision経路は`active keeper`、共有フィルタ、Arrowヒットバッファ、共通`.data` scratchに依存する。clone側だけにColliderオブジェクトを生成しても、この層は自動では分離されない。**C++はまだ変更しない。実行テストも行わない。**
