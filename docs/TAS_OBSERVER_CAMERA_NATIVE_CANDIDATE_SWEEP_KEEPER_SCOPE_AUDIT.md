# TAS Observer — CameraArrowColliderの純正候補検索球・一時PtrArray keeper切替の実装解析

最終調査: 2026-11-02。SMO 1.0.0 `main-100` のNSO命令・OdysseyDecomp固定`696db2ff5ed558b053c753de420504b8682f24b0`。LunaKit `feature/tas-observer-camera`。**ゲーム/Yuzu/実機実行なし、C++変更なし**。NSO SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、展開.text SHA-256: `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。

[B]=実命令、[D]=固定OdysseyDecompの宣言、[C]=LunaKit現実装、[I]=未検証の設計推論。

## 1. 重要な新結論

**純正`al::CameraArrowCollider::update`の中に、観賞用で必要な仕組みの先例がそのままある。** 元`CollisionParts`を別Octreeに再登録するのではなく、純正Octreeから候補を球検索し、`CameraArrowCollider`所有の候補配列で`CollisionDirector`のactive keeperを**一時的に差替え**、元状態を戻す。さらに、検索球は単なる「観賞用カメラposを中心とした固定半径」ではない。**カメラ衝突区間の両端と4点の補助オフセット**を包むように半径を算出する。[B]

[OdysseyDecomp CameraArrowCollider.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraArrowCollider.h) は`CameraArrowCollider : NerveExecutor, IUseCollision`、`getCollisionDirector() const override`、`update(Vector3f const&,Vector3f const&,Vector3f const&)`、`pushBackCollisionParts(CollisionParts*)`を宣言。`+0x10`は**IUseCollisionサブオブジェクト**であり、直接`CollisionDirector*`へreinterpretしない。[D/B]

## 2. 純正候補検索球の構成 [B]

`CameraArrowCollider::update`の候補探索は`0x972B50–0x972D7C`:

~~~asm
972b50: mov   x20,x19
972b54: fmov  s6,#0.5
972b58: str   wzr,[x20,#0x20]! ; countを0にしてx20=this+0x20
972b5c: ldr   s0,[x20,#0x420] ; A.x = this+0x440
972b60: ldr   s1,[x20,#0x42c] ; B.x = this+0x44c
...
972b80: fmul  s9,s0,s6        ; center.x=(A.x+B.x)/2
972b84: fmul  s10,s2,s6       ; center.y
972b88: fmul  s11,s4,s6       ; center.z
972b8c: fsub  s0,s9,s1
...
972bac: fsqrt s8,s0          ; radius0=norm(center-B)
972bb0: stp   s9,s10,[sp,#0x20]
972bb4: str   s11,[sp,#0x28]
...
972bc8: ldr   x8,[this,#0x480] ; 補助点配列のポインタ
972bcc: ldr   s0,[this,#0x44c]; B.x
972bd0: ldr   s3,[x8,#0x08]  ; offset0.z
972bd4: ldp   s1,s2,[x8]     ; offset0.x/y
...                         ; P0=B+offset0 をcenterから測る
972c20/972c80/972ce0/...  ; 後続補助点1–3も同様
972d5c: fcsel s0,s8,s0,gt    ; radius=max(radius0,最後の補助点距離)
972d68: add x1,sp,#0x20      ; center
972d6c: mov x2,sp            ; callback/filter
972d7c: bl  0x84daf0        ; alCollisionUtil::searchCollisionParts
~~~

より正確には`s8`が途中の各補助点距離の`max`として更新される（`0x972C24/84、`0x972CE4、`0x972D48`のfcmp/fcsel）。B+off_i（i=0,1,2,3）の点群の各距離と初期`|A-B|/2`を比較する。[B] `+0x480`の内部ポインタは有効な4つのVector3fが連続していると**この読み取り経路では仮定**している。配列自体の所有・更新時期は別に解析する必要がある。

式の形（フィールド名A/Bは本資料のラベルで、正式なsemantic名は未復元）:

~~~text
A = *(this + 0x440) as vec3
B = *(this + 0x44C) as vec3
C = (A+B)/2
r = |A-B| / 2
for i in 0..3:
    Pi = B + *(pointer[this+0x480] + 12*i)
    r = max(r, |C-Pi|)
search(center=C, radius=r, native CameraCollisionPartsFilter)
~~~

`0x972B40`は`this+0x48D`の条件を調べ、非ゼロなら`0x972D98`へ飛び**空間検索・keeper切替をスキップ**する。全フレームで必ず収集が走るわけではない。[B] `0x972B58`では候補countをクリアし、さらに`this+0x430`の別リスト群も初期化される。observerは**前フレームの候補を再利用し続けない**、かつ無効条件では収集をしない仕様を比較するべき。[I]

`0x972D54–0x972D78`で純正`CameraCollisionPartsFilter`のvtableとCallbackのdelegateを局所スタックにセットする。新[ObserverCameraPartsFilter.h](../include/camera/ObserverCameraPartsFilter.h)のspecial-purpose判定は[7073704監査](TAS_OBSERVER_CAMERA_7073704_REVIEW.md)で一致済み。ただし**有効flag、Octree node、CollisionPartsのbounding sphere判定、中心/半径、順序、容量**まで揃えて初めて候補が一致する。

## 3. 純正は「保存→一時切替→復元」を行う [B/D]

`0x972D80–0x972DBC`:

~~~asm
972d80: mov x0,x22           ; IUseCollision* (this+0x10)
972d84: bl  0x84db8c        ; alCollisionUtil::getCollisionPartsPtrArray
972d88: mov x21,x0           ; 以前のPtrArray* (無効ならnull)
972d8c: mov x0,x22
972d90: mov x1,x20           ; this+0x20: 現フレームの候補PtrArray
972d94: bl  0x84db44        ; alCollisionUtil::validateCollisionPartsPtrArray
...
972da0: ldrb w8,[this,#0x48d]
972da4: cbnz w8,0x972dc0
972da8: add x0,this,#0x10
972dac: cbz x21,0x972dbc
972db0: mov x1,x21
972db4: bl  0x84db44        ; 旧PtrArrayを再有効化
972db8: b   0x972dc0
972dbc: bl  0x84db70        ; 旧PtrArrayなし→base keeperに戻す
~~~

`0x84DB44`は`IUseCollision::getCollisionDirector`のvirtual getterを通し`CollisionDirector::validateCollisionPartsPtrArray(0x8475C8)`へtail-branchする。`0x84DB70`は同様に`invalidateCollisionPartsPtrArray(0x8475DC)`。`0x84DB8C`は`getCollisionPartsPtrArray(0x8475E8)`へ進む。[B/D]

Directorの状態:

~~~asm
8475c8: ldr x8,[director,#0x18] ; PtrArray keeper
8475cc: str x1,[x8,#0x08]      ; 借用PtrArray*をstore
8475d4: str x8,[director,#0x08]; active keeper切替

8475dc: ldr x8,[director,#0x10] ; base keeper
8475e0: str x8,[director,#0x08] ; active keeperを戻す
                                ; **keeper+0x08の借用PtrArray*は消さない**

8475e8: ldp x8,x9,[director,#0x08]
8475ec: cmp x8,x9              ; active==baseならnull
8475f4: ldr x8,[director,#0x18]
8475f8: ldr x0,[x8,#0x08]      ; active==PtrArrayのとき旧ptrを返す
847600: mov x0,xzr
~~~

**重要**:
- 純正は`getCollisionPartsPtrArray`の返値を保存して復元している。observerのprivate Directorでも他機能がkeeperを使う可能性があるなら、**単に最後にinvalidateするだけでは、以前の一時PtrArray状態を保持できない**。[B/I]
- `invalidate`はPtrArray keeper内のborrowed ptrをnull化しない。**解放済み配列のポインタが非active keeperに残る**。private Director・配列のscene所有関係を強制するか、全readerの排他と破棄順序を証明する。[B/I]
- `0x84DAF0`はまず`IUseCollision::getCollisionDirector`を呼び、その後base keeperから球検索する`CollisionDirector::searchCollisionPartsWithSphere(0x84758C)`へbranchする。**検索はactive keeperに依存しない**。[B/D]
- Octreeの検索callbackは`CollisionParts*`を呼出元へ渡す。callback中に元Octree/地形リストを操作すると、次リンクの参照と競合し得る。[Octree借用監査](TAS_OBSERVER_CAMERA_BORROWED_COLLISION_GEOMETRY_AUDIT.md)参照。

## 4. 観賞用の推奨ステップと非干渉基準 [I]

1. **G2以前**：地形やcamera queryを動かさず、既存[破棄停止のG1ゲート](TAS_OBSERVER_CAMERA_8CE69A_TEARDOWN_QUIESCE_GATE.md)を成立させる。
2. **G2a**：純正`CameraArrowCollider`がそのフレームで実際に使った`C/r`およびskip flagを値として記録する（計測Hookは副作用・負荷監査が必要）。初回は**静的情報のオフライン導出**だけでもよい。
3. **G2b**：同じC/r、用途filter、CollisionPartsのuser/system valid flags、Octree状態で、固定地形だけを別の`Collector`に列挙。**native衝突queryを呼ばない**。nativeとobserverの**候補順・重複・件数・飽和の有無**を同一frameで比較。Observer側がoverrunならfail-closed。native側は満杯でも黙ってcallbackが追加を止める。
4. **G3**：元の`CollisionParts`を別Octreeへ`addCollisionParts`しない。private Directorにprivate PtrArrayを渡すだけの試験。**before/afterで元Directorのactive keeper・各parts所属ポインタ・件数を記録**。元のPtrArray状態があれば復元、なければinvalidate。配列はDirectorがliveの間所有。
5. **G4**：純正`KCollision`固定`KCHitInfo`ringへの**球・矢印・プレイヤー用球・円盤全形状の再入・スケジュール不一致がないと検証できてから**queryを許可。query中は候補配列を不変とし、フレームまたぎの生ポインタ保持をしない。
6. **G5/6**：ゲーム用TAS camera、更新actor集合、RNG/入力/物理、GPU occlusion→CPU ModelCtrl/effectを別軸で比較。candidate一致だけでTAS非干渉は証明されない。

**限定結論**：純正は実際に`Sphere range search → PtrArray keeperのスコープ付き差替え→以前の状態への復元`を実装している。observerのprivate Directorはこれを**参照設計**にできる。ただし完全に同じ候補を取得するには中心・半径・4つの補助点・skip分岐・容量・有効flag・callback順を揃える必要がある。実機・Yuzuの再現なしで「一致した」とは判断しない。

## 5. オフライン再検証

[NSO再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)に従いtext hashを照合後:

~~~bash
llvm-objdump -d --start-address=0x972b40 --stop-address=0x972e10 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84daf0 --stop-address=0x84dba8 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84758c --stop-address=0x847608 /tmp/observer-nso-audit/text.o
~~~

検査対象例（`.text` offsetはVAと等しい）:

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
for va,word in {
  0x972B54:0x1E2C1006, 0x972B58:0xB8002400,
  0x972B80:0x1E260009, 0x972B84:0x1E26004A,
  0x972B88:0x1E26008B, 0x972D5C:0x1E200D00,
  0x972D7C:0x97FB6B5D, 0x972D84:0x97FB6F82,
  0x972D94:0x97FB6B6C, 0x972DB4:0x97FB6B64,
  0x972DBC:0x97FB6B6D,
  0x8475CC:0xF9000501, 0x8475D4:0xF9000408,
  0x8475E0:0xF9000408
}.items():
    assert unpack_from('<I',t,va)[0]==word,hex(va)
print('PASS native camera sweep and keeper restore')
~~~

上の命令ワードは**ファイルの指定VAで再照合が必須**（作業時は該当生NSOのopcodeを取り直すこと）。一致しない場合は調査先とバイナリ版を再点検する。GPU・collisionの正しさの証明ではない。
