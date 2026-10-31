# TAS観賞用カメラ — FollowLimit初回衝突が書き換えるCollisionDirectorの別系統共有状態

調査日: 2026-11-01。対象: ユーザー保有SMO 1.0.0 `main-100`。LunaKit `feature/tas-observer-camera`。**静的逆アセンブルのみ**。実機・Yuzu・ゲーム実行・フック・C++変更なし。

## 1. 既存資料からの追加点

[既存の衝突状態機械監査](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)は`CameraArrowCollider::update(0x972470)`内で`CollisionDirector::validateCollisionPartsPtrArray`が`director+0x08`およびpool`+0x08`を書き換えることと、`IsInvalidSearchCollisionParts`の分岐を特定した。

**今回の新事実**：`CameraPoserFollowLimit::start(0xC7E80)`中の**初回カメラ衝突**が、その`validate/invalidate`とは**別の`CollisionDirector::checkStrikeArrow`**に到達し、`director+0x20/+0x28`のフィルタポインタと`director+0x30`の衝突結果バッファを更新する。[B]

**同一性・資料**：
- NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1`+16ゼロ。
- 展開text VA=0、SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。
- OdysseyDecomp固定コミット [`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。
- [FollowLimit.h start宣言](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/src/Camera/CameraPoserFollowLimit.h#L13-L20)、[CameraPoser.cpp L230–251](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.cpp#L230-L251)。`FollowLimit::start`はDecompで未復元なので**実行内容の根拠はNSO命令**。
- [B] NSO実命令、[D] 固定ソース、[I] 設計推論。静的調査でTAS非干渉・再入性は証明できない。

## 2. FollowLimit::startから共有Directorへの全経路 [B]

~~~text
CameraPoserFollowLimit::start        0x0C7E80
 ├─ [条件1] 0x0C8118 -- BL --> checkFirstCameraCollisionArrow  0x836168
 └─ [条件2] 0x0C8588 -- BL --> checkFirstCameraCollisionArrow  0x836168
                                        |
                                        | 0x8361AC BL
                                        v
                         alCollisionUtil::getFirstPolyOnArrow  0x84C080
                                        |
                           x0: IUseCollision* から
                           vtable+0x00で CollisionDirector*取得
                                        |
                       0x84C0C8 -> setPartsFilter  0x84710C
                       0x84C0D4 -> setTriFilter    0x847114
                       0x84C0E4 -> checkStrikeArrow 0x847218
                                        |
                       director+0x30 のヒットリスト/件数更新
                       director+0x20/+0x28 を終了時にnull化
~~~

**IUseCollisionのインスタンス**：`0xC80F4 add x8,x19,#0x10`、`0xC80FC csel x2,...`、`0xC8118 bl 0x836168`。第2の`0xC8570 add x2,x19,#0x10`でも同様。[B] `CameraPoser`のIUseCollisionインターフェイス経由で`CollisionDirector*`を取得する。`getFirstPolyOnArrow`の`0x84C0BC blr x8`はそのIUseCollision vtable getterである。実directorがclone専用かシーン共有かは、[sceneInfo初期化時のキャッシュ監査](TAS_OBSERVER_CAMERA_SCENEINFO_INIT_CACHE_AUDIT.md)の`sceneInfo+0x10`を参照。**clone専用にしていなければシーン共有になり得る**。[B/I]

### 2.1 第一の初回衝突には明示ガードがある

| VA | 実命令/状態 | 意味 |
| --- | --- | --- |
| `0xC80A4–0xC80A8` | `poser+0x168`を読んでnullなら`0xC81D8`へ | 特定条件で作成された内部オブジェクトが必要。常時ではない |
| `0xC80AC–0xC80C4` | `poser+0x148`のrailKeeper、`keeper+0x46` | `mIsInvalidCheckCollision`相当フラグがtrueなら`+0x168`の係数等を0へ初期化し問い合わせを迂回 |
| `0xC80CC–0xC80D8` | `alCameraPoserFunction::isInvalidCollider(0x8360AC)` | これがtrueなら初回衝突`0xC8118`を迂回 |
| `0xC80DC–0xC8118` | 距離係数5、視点候補をベクトル化→`checkFirstCameraCollisionArrow` | **条件成立時のみ**Director問い合わせへ |
| `0xC811C–0xC81B8` | ヒット時の距離・ベクトル計算 | 結果を`poser+0x168`のローカルサブオブジェクトへ反映 |

`CameraLimitRailKeeper.h`の`mIsInvalidCheckCollision`は[固定ソース L41–47](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraLimitRailKeeper.h#L41-L47)の宣言順に対応。`isInvalidCollider`本体`0x8360AC–0x8360B4`は`poser+0xB0`のPoserFlag`+0x2`を読み、[CameraPoserFlag.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserFlag.h)の`isInvalidCollider`と一致。[B/D]

**ここでの重要な区別**：`PoserFlag::isInvalidCollider`は`CameraArrowCollider+0x48D`のBYML `IsInvalidSearchCollisionParts`とは別のフラグ。後者の条件だけで`getFirstPolyOnArrow`を停止させられるという根拠はない。[B]

### 2.2 第二の衝突`0xC8588`

`0xC83A8`で`FollowLimit::calcDistanceRaw`により距離を得た後、`CameraStartInfo::isInvalidKeepPreCameraDistance` (`0x834368`)、poserのモード`+0x140`、`ViewInfo.isFirstCalc`、優先度、前カメラ距離保持可否、`CameraStartInfo::isInvalidKeepPreCameraDistanceIfNoCollide` (`0x834370`)、前姿勢・距離ベクトルなどを評価する`0xC83C0–0xC8588`の経路がある。[B]

`0xC8588`のcall setup:

~~~asm
c8570: add x2,x19,#0x10  ; IUseCollision (poser subobject)
c8574: add x3,sp,#0x80   ; one candidate Vector3f
c8578: add x4,sp,#0x60   ; another Vector3f
c857c: mov x0,xzr        ; optional result out: nullptr
c8580: mov x1,xzr        ; another optional result: nullptr
c8588: bl 0x836168
~~~

返り値がfalseなら`0xC85CC`、trueなら内部の距離/角度補間の状態を設定。**この呼出しを、「直前`0xC80CC`のflagに必ず従う」とは推測しない**。関数の別条件で到達し得るから、ガードは分岐全体の条件と合わせて判定すべき。[B/I]

## 3. alCollisionUtil::getFirstPolyOnArrowの共有フィルタ設定 [B]

`0x84C080`、size `0x16C`。`0x84C0BC`でIUseCollision virtual getter→`CollisionDirector*`。その後：

~~~asm
84c0c0: mov x1,x21        ; parts filter argument
84c0c4: mov x25,x0        ; CollisionDirector*
84c0c8: bl 0x84710c      ; setPartsFilter
84c0cc: mov x0,x25
84c0d0: mov x1,x23        ; triangle filter argument
84c0d4: bl 0x847114      ; setTriFilter
84c0d8: mov x0,x25
84c0e4: bl 0x847218      ; checkStrikeArrow
~~~

各setterの本体：

~~~asm
84710c: str x1,[x0,#0x20]  ; director->partsFilter
847110: ret
847114: str x1,[x0,#0x28]  ; director->triFilter
847118: ret
~~~

**観測結果**：`CollisionDirector+0x20/+0x28`には問い合わせ時のフィルタが実際に書き込まれる。`getFirstPolyOnArrow`が元のポインタを保存してから復元する命令は確認されない。[B] `checkStrikeArrow`側も末尾で単にnull化する（`4`参照）。

## 4. CollisionDirector::checkStrikeArrowはヒットバッファを書き換える [B]

`al::CollisionDirector::checkStrikeArrow`: VA `0x847218`、size `0x1AC`。

1. `0x84722C`：`ldr x8,[director,#0x30]`によりヒット配列管理オブジェクトのポインタを取得。**pointer `director+0x30`自身が更新されるとは言わない。**
2. `0x847230–0x847264`：以前のヒット件数が1以上なら、管理領域`+0x08`のポインタ配列をループし、各ヒットエントリのリンクを再構築する。`0x84724C str x10,[x11]`、`0x847260 str x11,[x8,#0x10]`が**共有バッファ内部へwrite**。
3. `0x847268`：`str wzr,[x8]`。`director+0x30`が指す管理オブジェクトの**ヒット件数を0へリセット**。件数のgetterは`CollisionDirector::getStrikeArrowInfoNum(0x847508)`で`[director+0x30]→[x8]`を返す。
4. `0x84739C–0x8473AC`：Directorの`+0x08`側サービス（collision keeper）に対しvtable`+0x38`の仮想関数で矢印衝突を計算。内部calleeの全write setはまだ未追跡。
5. `0x8473B0`：`stp xzr,xzr,[director,#0x20]`により**partsFilter と triFilter をともにnull化**。以前のfilter値の保存・復元は確認できない。

**重要**：これは`CollisionDirector+0x08/+0x10/+0x18`の`validate/invalidateCollisionPartsPtrArray`状態機械とは**別の書き込み先**である。`IsInvalidSearchCollisionParts`の真偽を使って`getFirstPolyOnArrow`をバイパスするコードも本関数群には見えない。[B] ただし全ステージ/全startで衝突が実行されるわけではなく`2`のガードを満たす場合に限る。

### 4.1 「終了時にnull＝元に復元」ではない

`checkStrikeArrow`の最後は、以前のfilter値を復元するのではなく**ゼロを上書き**する。通常の単一スレッド・非ネスト使用ならこれが純正APIの意図したプロトコルかもしれないが、observerの追加問い合わせが既存の処理と重なる（再入/別スレッド）条件では、**TAS側の一時フィルタを破壊する可能性**がある。[I]

`getStrikeArrowInfoNum`で公開される管理バッファの件数も新しい問い合わせでリセット・上書きされ得るため、同一フレームに以前の結果を参照する既存システムがいれば意味が変わり得る。[I] **同時更新の発生や破損を実ゲームで観測したという主張ではない**。

## 4.2 さらに重要：以前の`director+0x08`切替は今回のstrike先にも影響する [B/I]

`CollisionDirector::checkStrikeArrow`の最終dispatchを追跡すると：

~~~asm
847398: ldr x0,[x19,#0x8]    ; **director->active collision keeper**
84739c: ldr x8,[x0]         ; keeper vptr
8473a0: ldr x8,[x8,#0x38] ; virtual strike implementation
8473a4: ldr x1,[x19,#0x30] ; shared ArrowHitInfo array
8473a8: add x2,sp,#0x8    ; hit query record with filters
8473ac: blr x8             ; dispatch to current active keeper
~~~

[既存collision状態監査](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)の`validate/invalidateCollisionPartsPtrArray`は、**まさにこの`director+0x08`**を切り替える：

~~~asm
8475c8: ldr x8,[x0,#0x18] ; validate: pool keeper
8475cc: str x1,[x8,#0x8]  ; pool's selected CollisionParts*
8475d0: ldr x8,[x0,#0x18]
8475d4: str x8,[x0,#0x8]  ; active keeper := pool

8475dc: ldr x8,[x0,#0x10] ; invalidate: base keeper
8475e0: str x8,[x0,#0x8]  ; active keeper := base
~~~

従って**2系統は独立した安全領域ではない**。

- `CameraArrowCollider::update`のvalidateパスが`director+0x08`をpoolに切り替える。
- `FollowLimit::start`の初回衝突が同じDirectorの`checkStrikeArrow`に到達すると、**その時点の`+0x08`をvtableの対象**にして衝突計算をする。[B]
- 前のvalidateがベースへ復元されない状態なら、cloneの初回query（またはゲーム本来の別query）が異なるkeeperへdispatchされ得る。[B/I]
- 一方、`getFirstPolyOnArrow`の`+0x20/+0x28`フィルタ・`+0x30`ヒットバッファは、このactive keeper選択とは**別に共有可変**である。

**安全性への含意**：`IsInvalidSearchCollisionParts`の個別フラグだけで対処する案や、衝突問い合わせを任意の描画フック時点で追加する案は、`active keeper`とフィルタ・ヒットバッファの双方の順序を保証できない。再入し得るか、どの時点で基底keeperへ戻すべきかはゲーム実行を伴わない段階では未証明。[I]

実命令の再検証には`llvm-objdump -d --start-address=0x84738c --stop-address=0x8473b4`と`--start-address=0x8475c8 --stop-address=0x8475e8`を使用する。`0x847398`は`f9400660`、`0x8473A0`は`f9401d08`、`0x8473AC`は`d63f0100`、`0x8475D4`は`f9000408`、`0x8475E0`も`f9000408`。[B]

## 5. FollowLimit固有Collider::startは別経路 [B]

`FollowLimit::start`の`0xC88C8 ldr x0,[poser,#0x190]` → `0xC88CC bl 0x972448`は**派生`CameraArrowCollider::start`**。

実体`0x972448–0x97246C`ではCollider自身の`+0x438`をnull化し、`+0x48C`を読んで専用Nerveを`setNerve`する。**この短い`start`本体から、直接`CollisionDirector::checkStrikeArrow`や`validateCollisionPartsPtrArray`を呼ぶ命令はない。** したがって「初回衝突の共有書き込み」と「派生Collider::startのローカル状態変更」を混同しない。

後続の`CameraArrowCollider::update(0x972470)`は[既存監査](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)に示された別の共有書き込み経路を持つ。

## 6. 読み取り専用再検証

[NSO展開手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)で提供NSOのSHAと3展開セグメントSHAに一致することを確認し、`text.o`を作成。以下を逆アセンブル：

~~~bash
llvm-objdump -d --start-address=0xc80a4 --stop-address=0xc81d8 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc84dc --stop-address=0xc85d4 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc88a8 --stop-address=0xc88d4 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x836168 --stop-address=0x836240 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84c080 --stop-address=0x84c1ec /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84710c --stop-address=0x84711c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x847218 --stop-address=0x8473c4 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x8474f8 --stop-address=0x847514 /tmp/observer-nso-audit/text.o
~~~

実命令の一致チェック（文字列や関数名は動的シンボルから独立確認する）：

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
words={
  0xc80a8:0xb4000996, # +0x168 null branch
  0xc80cc:0x941db7f8, # isInvalidCollider
  0xc8118:0x941db814, # first collision call
  0xc8588:0x941db6f8, # second collision call
  0x84c0c8:0x97ffec11, # setPartsFilter
  0x84c0d4:0x97ffec10, # setTriFilter
  0x84c0e4:0x97ffec4d, # checkStrikeArrow
  0x84710c:0xf9001001, # director+0x20
  0x847114:0xf9001401, # director+0x28
  0x847248:0xf869796b, # hit ptr array read
  0x84724c:0xf900016a, # hit node link write
  0x847260:0xf900090b, # hit controller link
  0x847268:0xb900011f, # hit count = 0
  0x8473b0:0xa9027e7f, # two filters = null
}
for va,w in words.items():assert unpack_from('<I',t,va)[0]==w,hex(va)
def target(va):
    w=unpack_from('<I',t,va)[0]
    assert w&0x7c000000==0x14000000
    d=w&0x3ffffff
    if d&(1<<25):d-=1<<26
    return va+4*d
assert target(0xc8118)==target(0xc8588)==0x836168
assert target(0x8361ac)==0x84c080
assert target(0x84c0c8)==0x84710c
assert target(0x84c0d4)==0x847114
assert target(0x84c0e4)==0x847218
print('PASS: 14 exact instruction words; six direct calls')
~~~

## 7. 次の最重要ゲート

- **P0**: `CollisionDirector::checkStrikeArrow`の`0x8473AC BLR`以降、collision keeper側の実hitエントリ更新と、ゲーム本体側が`getStrikeArrowInfoNum`で**何フレームまで結果を読むか**を追跡。Direct BL以外（virtual, indirect）も対象。
- **P0**: `IsInvalidSearchCollisionParts`とは独立の`PoserFlag::isInvalidCollider`、stage rail`mIsInvalidCheckCollision`、`+0x168`生成条件の実ステージ値を区別。安全性のためのパラメータ強制上書きは行わない。
- **P0**: `CameraArrowCollider::update`の既知の`director+0x08`管理ポインタ変更と、今回の`+0x20/+0x28/+0x30`の相互作用・再入条件を調べる。**どちらか一方を無効化すれば全共有書き込みが止まるとの仮定は不可**。
- **P0**: cloned poserが保持する`CollisionDirector*`と`CameraViewInfo*`の初期化時注入・生存期間は別ゲート。
- **P1**: 2D/レール/水中/演出のstart時ブランチ、描画カリング、TAS同一実行結果の比較は今回未実施。

**結論**：ゲーム純正の初回衝突判定を使うだけでも、シーン共有の`CollisionDirector`へ別系統のstoreが存在する。`CameraArrowCollider::update`のBYML検索gateの回避と、`FollowLimit::start`の初回衝突副作用の隔離は**別々に解く必要がある**。C++や実行環境は変更していない。
