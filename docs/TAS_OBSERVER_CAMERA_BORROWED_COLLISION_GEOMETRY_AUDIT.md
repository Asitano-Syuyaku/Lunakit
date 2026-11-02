# TAS観賞用カメラ — 既存地形を移動させない借用型PtrArrayとOctree範囲列挙

更新: 2026-11-02。対象: Super Mario Odyssey 1.0.0 `main-100` / LunaKit `feature/tas-observer-camera`、調査時のHEAD `388fb921df8c9b60e0693acad8f0ed13ce8f372f`。**実機/Yuzu/ゲーム実行なし、C++変更なし**。

この資料は、現在の「空の専用CollisionDirectorを持つ未開始clone」から、**元ゲームのCollisionPartsを移動・再登録せず地形を参照する**道筋を調べる。結論は、元Octreeに対する範囲検索で`CollisionParts*`を列挙し、**観賞用に所有する`sead::PtrArray<CollisionParts>`に非所有参照だけ保存**し、専用DirectorのPtrArray keeperへその配列を渡す方式が**静的に有望**。ただし元`CollisionParts`とKCollision scratchは引き続き共有される。**現段階で衝突問い合わせを有効化してはならない**。

## 1. 証拠の区別

- [B] 添付NSO実命令・.data実vtable、[D] 固定OdysseyDecomp宣言、[C] 2026-11-02時点のLunaKitブランチ実装、[I] 設計推論・リスク。実験でTAS非干渉が証明されたという意味ではない。
- NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`。text VA=`0`、SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。rodata `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`、data `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。3セグメントはNSOヘッダーのSHAと再照合済み。
- [CollisionDirector.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionDirector.h)、[CollisionParts.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionParts.h)、[ICollisionPartsKeeper.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/ICollisionPartsKeeper.h) は固定OdysseyDecomp commit `696db2ff5ed558b053c753de420504b8682f24b0`。
- [ObserverPrivateCollision.h](../include/camera/ObserverPrivateCollision.h) は別`ExecuteDirector`、空の`CollisionDirector`を作り、元Directorのkeeper/ヒットバッファとポインタが異なることを検査する[C]。**地形はまだ接続していない**。

## 2. Octreeへ元CollisionPartsを再登録するのは危険 [B/D]

`CollisionPartsKeeperOctree`のvtableは`0x1DDC578`、vptrは`0x1DDC588`。`vptr+0x08 = 0x84A9C4`が`addCollisionParts`。下流の`0x849FFC`はlist membershipを操作する（引数`x20=CollisionParts*`）:

~~~asm
849ffc: ...                 ; 所属リスト変更ヘルパ
84a010: ldr x21,[x20,#0x18] ; CollisionParts.mPartsList（旧所属）
84a018: cbz x21,0x84a034
84a020: str xzr,[x20,#0x18] ; 旧所属を消去
84a024: bl 0x72d740       ; linked listからremove
84a030: str w8,[x21,#0x10]; 旧list countを減算
84a03c: str x19,[x20,#0x18]; 新listを所属先へ保存
84a040: bl 0x72d728       ; linked listへinsert
84a050: str w8,[x19,#0x10]; 新list countを増算
~~~

元世界の`CollisionParts`を別Octreeへ入れれば、**元の所属リストから切り離す経路が存在する**。[B/I] 元のOctree/ゲーム側のcollision更新へ干渉する危険が具体的。新しいDirectorの結果バッファが別でも、この問題は解決しない。

`0x84A058–0x84A088`にはflagsによって新listから再び外す条件分岐もある。**どのpartsでも必ず新listに残るとは言わない**が、少なくともリスト状態に対する書込みは明白。**元CollisionPartsのOctree再登録はP0不採用**。

## 3. 専用PtrArray keeperは配列の所有者ではなく参照者 [B]

`CollisionDirector::validateCollisionPartsPtrArray` `0x8475C8`:

~~~asm
8475c8: ldr x8,[director,#0x18] ; directorの専用PtrArray keeper*
8475cc: str x1,[x8,#0x8]       ; keeperのsource PtrArray* = caller提供配列
8475d0: ldr x8,[director,#0x18]
8475d4: str x8,[director,#0x8] ; activeKeeper = PtrArray keeper
8475d8: ret
~~~

`invalidateCollisionPartsPtrArray` `0x8475DC`:

~~~asm
8475dc: ldr x8,[director,#0x10] ; base keeper
8475e0: str x8,[director,#0x08] ; activeKeeper = base keeper
8475e4: ret
~~~

**重要な寿命上の発見**: `invalidate`はactive keeperを戻すだけで、**PtrArray keeperが保持する`keeper+0x08`の borrowed `PtrArray*`をnull化しない**。一時的なstack配列や旧ステージの配列を渡すと、inactiveでも**参照がkeeperに残る**。[B/I] 後から`validate`が新配列で上書きされることはあっても、**「invalidateしたから借用ポインタが消える」と仮定しない**。専用Directorと配列をシーン単位で共に所有し、次ステージで参照を使い回さないこと。

`CollisionPartsKeeperPtrArray`のvtableは`0x1DDC608`、vptrは`0x1DDC618`。`vptr+0x08`が`0x84B9C8`、`vptr+0x10`が`0x84B9CC`で、**両方とも単一`ret`**。この型の`addCollisionParts`を呼んでも**リスト登録にはならない**。[B] **PtrArrayの内容は呼出元が自分で構築する必要**がある。

`PtrArrayKeeper::checkStrikeArrow` `0x84B798`は`keeper+0x08`から`PtrArray*`を取り、`count`/`array`/`items[i]`を読み、`0x84B800 BL 0x848B98`で各`CollisionParts::checkStrikeArrow`へ渡す。**この列挙本体では`CollisionParts+0x18`の所属リストを変更しない**。[B] ただしその下流の衝突問い合わせ自体は共有固定`KCollision` scratchに依存する。

**配列の変更は禁止**: ループ先頭`0x84B7B4`でcountを取り、`0x84B7D8`でもcurrent countを読み直す。別スレッドでarray/countを更新すると、nullや失効ポインタを下流へ渡す条件が生じ得る。[B/I] **問い合わせ全区間でPtrArrayの実体・件数・各ポインタを固定する**必要がある。

## 4. 新発見：元Octreeの範囲検索から借用参照を収集できる [B/D]

`CollisionDirector::searchCollisionPartsWithSphere` `0x84758C` は`director+0x10`の**base keeper**を使う。`active keeper`を切り替えない:

~~~asm
8475a4: ldr x0,[director,#0x10] ; baseKeeper*
8475ac: ldr x8,[x0]            ; keeper vptr
8475b0: ldr x8,[x8,#0x50]      ; ICollisionPartsKeeper::searchWithSphere
8475b4: mov x1,sp              ; local SphereCheckInfo
8475b8: blr x8
~~~

Octreeの実vtable `vptr+0x50` は`0x84AF54`。その先`0x84AF5C`はnode内部の`CollisionParts`を読み、範囲判定が通れば`0x84AFD4 BLR`で**callerの`IDelegate1<CollisionParts*>`**を呼ぶ。最大8子を空間範囲に応じて再帰探索する。**Octree所属を移動せず、候補`CollisionParts*`を列挙するread-oriented入口**として有望。[B/D/I]

ただし`searchCollisionPartsWithSphere`は**地形全件列挙ではなく、指定中心・半径の空間範囲問い合わせ**。カメラの移動先、障害物の大きさ、Octree bounds/フィルタにより候補が足りない可能性がある。Callbackが純粋にポインタだけを収集すること、元Octreeの更新と重ならないタイミングで走ることが安全候補の条件。

なお**この「範囲列挙」は`KCollisionServer::checkArrow`を呼ばない**ので、[KCollision fixed scratch監査](TAS_OBSERVER_CAMERA_KCOLLISION_RING_WRITE_AUDIT.md)の共有ringをこの関数自体が使う証拠はない。ただしOctree/CollisionPartsの更新との競合やdelegate副作用まで読取り専用と証明したわけではない。

### 追加検証：null filterでは特殊用途の衝突物を省く

SMO 1.0.0の実命令を追加確認。`searchCollisionPartsWithSphere`は`0x847598`で引数のfilterを検索情報の`+0x08`に保存する。Octreeの各候補は`0x84afa8`から`alCollisionUtil::isInvalidParts(0x84d064)`に渡され、**partsの`+0x140`が非nullかつfilterがnullなら、`0x84d074 → 0x84d0c8`でinvalid扱い**となりcallbackに渡らない。ビルドで実際に使うvendorヘッダーでは`+0x140`は`mSpecialPurpose`。`mConnectedSensor`は`+0x138`で、ゲーム本体の`getConnectedHost(0x8477a8)`も`+0x138`をsensor host取得へ渡す。

そのため、**filterをnullにするだけでは、特殊用途が設定された衝突物を収集できない**。それらがどの実ステージでカメラの壁判定に必要かは未検証。filterを渡すと`0x84d0ac`でその仮想関数が呼ばれるので、適切なfilterの意味・共有状態・副作用を別途確認する必要がある。既存filterを無条件に使ったり、候補収集成功を完全な地形集合の証明としたりしない。`scripts/verify_observer_research.py`に関連命令の再検証を追加した。

さらに同じ版の純正`CameraArrowCollider::update`では、`0x973b10–0x973b18`で`CameraCollisionPartsFilter`を構築する静的オブジェクトを、`0x9725b4–0x9725b8`で取得し、`0x972d64–0x972d7c`から地形収集のfilter引数へ渡すことを確認した。このfilterの`isInvalidParts(0xa49c6c)`は、特殊用途名がnullならinvalidにせず、nullでなければ`CameraMoveLimit`との文字列比較が一致するものだけをinvalidにしない。文字列と比較関数も実NSOで確認済み。

つまり、**null filterでは純正カメラが対象にする`CameraMoveLimit`付きの衝突物が候補から落ち得る**。今後の候補は純正と同じ意味の専用filterを使うことだが、純正filterの構築・呼び出し、元partsと文字列の生存期間、ステージ固有の挙動は未検証。filter単体がこの実装どおりであっても、検索全体の非干渉を保証するものではない。

## 5. 具体的な段階的実装・検証案 [I]

**Gate A: 現段階では衝突問い合わせをしない**
1. 既存[ObserverPrivateColliderCheck.h](../include/camera/ObserverPrivateColliderCheck.h)の読取り専用checkerをYuzuで試験し、`collider=0`（Matched）とゲーム継続を確認済み。実機・衝突queryの安全性は未検証。
2. scene更新スレッドの**地形管理が落ち着いた時点**で、元Directorの`searchCollisionPartsWithSphere`に**副作用のない収集callback**を渡して、ステージ世代付きの`CollisionParts*`一覧を観賞用の**別所有配列**に構築。最初は固定地形、限られた半径。繰返し取得する場合は元Octreeや配列を並行変更しない。
3. 収集したポインタの数、アドレス、元`CollisionParts+0x18`所属リスト、元Octreeの管理件数、元Directorの`activeKeeper+0x08`等の**前後差分を取得**。元ゲームの同じポインタを別Octreeに`addCollisionParts`する操作はしない。
4. 私有Directorに`validateCollisionPartsPtrArray`で私有配列を一度セットし、**問い合わせを一切しないまま`invalidate`でactiveだけ戻す**。borrowed配列・Directorは**同じシーン寿命で所有**。単純に`invalidate`だけでは借用ポインタがクリアされないので解放順は別に保証。
5. シーン切替前に採取を停止し、全読者を終了してから旧世代配列を破棄。**生成・取得成功だけで生存期間の安全証明にはならない**。

**Gate B: Native衝突問い合わせは別許可段階**。元ゲームの衝突利用者と`0x1DD9498`のringに再入・同時使用が起こらないフレーム区間が確認できた後に限る。[共有scratch監査](TAS_OBSERVER_CAMERA_KCOLLISION_RING_WRITE_AUDIT.md)を参照。違うDirectorでも同じNSOの`CollisionParts::checkStrikeArrow`が固定ringへ到達する。

## 6. 代替実装の比較

| 方式 | 元世界への書込み | 動く地形の扱い | 実装費用・評価 |
| --- | --- | --- | --- |
| 元`CollisionParts*`を専用Octreeへ再登録 | **実命令で所属リスト移動が確認** | 元状態破損を誘発し得る | **不採用** |
| **元Octreeの範囲検索→私有PtrArrayにborrow** | 収集callbackを純粋にすれば元partsの再登録なし | 元のpartsの行列・有効flagはそのまま共有。**寿命と同期が必要** | **第一候補、未実行** |
| 元の`CollisionParts`自体を独立複製 | 元への登録副作用は避け得る | KCL/センサー/ホスト/行列の所有権まで正しく複製する必要 | 高コスト、現時点で優先しない |
| 衝突判定を新規ロジックで再実装 | 固定native scratchを回避できる | 床・壁フィルタ、特殊当たり判定との一致が必要 | 高コスト、逐次実行不可と判明するまで保留 |

## 7. 読み取り専用で再現できる命令ガード

~~~bash
llvm-objdump -d --start-address=0x849ffc --stop-address=0x84a098 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84758c --stop-address=0x847608 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84af54 --stop-address=0x84b188 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84b798 --stop-address=0x84b840 /tmp/observer-nso-audit/text.o
~~~

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
words={
0x8475a4:0xf9400800,0x8475b0:0xf9402908,0x8475b8:0xd63f0100,
0x8475c8:0xf9400c08,0x8475cc:0xf9000501,0x8475d4:0xf9000408,
0x8475dc:0xf9400808,0x8475e0:0xf9000408,
0x849ffc:0xf81d0ff5,0x84a010:0xf9400e95,
0x84a020:0xf9000e9f,0x84a024:0x97fb8dc7,0x84a030:0xb90012a8,
0x84a03c:0xf9000e93,0x84a040:0x97fb8dba,0x84a050:0xb9001268,
0x84b7b0:0xf94006a8,0x84b7b4:0xb9800117,
0x84b7d8:0xb9400109,0x84b7e4:0xf9400508,
0x84b7e8:0xf8787900,0x84b800:0x97fff4e6,
0x84af54:0x9100a003,0x84afc4:0xf9400268,0x84afd4:0xd63f0100,
0x84b9c8:0xd65f03c0,0x84b9cc:0xd65f03c0
}
for a,w in words.items(): assert unpack_from('<I',t,a)[0]==w,hex(a)
# Octree vtable search slot is 0x84af54; PtrArray vtable add method is one RET.
data=Path('/tmp/observer-nso-audit/data.bin').read_bytes()
assert unpack_from('<Q',data,0x1ddc588+0x50-0x1c4e000)[0]==0x84af54
assert unpack_from('<Q',data,0x1ddc618+0x08-0x1c4e000)[0]==0x84b9c8
print('PASS: borrowed PtrArray, Octree sphere search, membership mutation')
~~~

本調査は実NSOの**27命令ワード**・2 vtable entry・3 direct BLターゲットを別途照合済み。

## 8. 未解決

- `searchCollisionPartsWithSphere`で「必要な地形集合」を落とさず収集できるか、対象/半径とコスト、動的地形更新順。
- game側Octree/list更新とobserver側range searchが同時になるか。PtrArrayと各`CollisionParts`の**生存期間**。
- `KCollisionServer::checkArrow`が使う全NSO共通scratchへの再入・他Shape query・同期契約。
- scene切替のendInit/resetは**解放前のreader drain**の代わりにならない（[scene世代/寿命監査](TAS_OBSERVER_CAMERA_SCENE_EPOCH_BORROWED_POINTER_LIFETIME_AUDIT.md)）。
- TAS非干渉も、当たり判定の純正一致も、ゲーム実行による確認はしていない。
