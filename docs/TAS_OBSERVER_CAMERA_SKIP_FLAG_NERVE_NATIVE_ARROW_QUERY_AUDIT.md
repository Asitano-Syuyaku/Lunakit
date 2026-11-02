# TAS観賞用カメラ — 検索skip後のNerveとNative Arrow問い合わせ経路

調査: 2026-11-02。対象はLunaKit feature/tas-observer-camera、調査開始HEAD f4ab116d6a47f2db2232091bfbacc36420f1e153、添付SMO 1.0.0 main-100。ゲームへの実装・Yuzu/実機実行・native照会は実施していない。**実ARM64命令と.data vtableから検証した静的な到達可能経路**であり、実フレームでの競合発生やTAS非干渉を保証するものではない。

ハッシュ: NSO SHA-256 e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a、展開.text ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d、展開.data 761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586。

根拠: [B]実命令とvtable、[C]既存LunaKit監査、[I]未実行の設計判断。既存[衝突状態機械](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)の「検索skip時にはsearch/validateの明示的なDirector書込みはしない」を補完し、**下流Nerve経由の間接的な衝突副作用が別に存在する**ことを示す。

## 1. 新しい結論 [B]

**IsInvalidSearchCollisionParts（CameraArrowCollider+0x48D）=trueは、候補球検索とPtrArrayの一時validateを省略する条件にすぎず、Nerve側のNative Arrow衝突問い合わせを停止する条件ではない。**

~~~text
CameraArrowCollider::update(0x972470)
  0x972B40  +0x48D != 0
  0x972B4C  → 0x972D98（候補検索0x972D7Cとvalidate0x972D94を飛ぶ）
  0x972D9C  NerveExecutor::updateNerve(0x9595D4)
     ↓ 0x959640 → 0x959698/0x9596A0 active Nerve virtual execute
  Nerve A: 0x9739CC → 0x973A00 BL 0x972F80
  Nerve B: 0x973A60 → 0x973844 → 0x973884 BL 0x972F80
     ↓
  0x972F80 Arrow処理
  0x973130 BL 0x84BDE0（IUseCollisionからDirectorのactive keeper取得）
  0x973140 load [keeper vptr+0x38]
  0x97314C BLR checkStrikeArrow
     ├─ Octree 0x84B188 → 0x849CF0 → 0x849DA8 BL 0x848B98
     └─ PtrArray 0x84B798 → 0x84B800 BL 0x848B98
                                         ↓
                    CollisionParts::checkStrikeArrow
                          → 共有KCollision fixed ring
~~~

この到達図は、Nerve・Director・keeperが有効で、対象partsが存在する場合の**条件付き経路**。すべてのStage/フレームで必ず命中・ring更新が起こるという意味ではない。特に空のprivate keeperでは末端のCollisionPartsまで到達しない場合がある。[B/I]

## 2. skip条件とNerveの独立性 [B/C]

~~~asm
972b40: ldrb w8,[x19,#0x48d]  ; 候補検索skip
972b44: cbz w8,0x972b50
972b48: mov x21,xzr
972b4c: b 0x972d98           ; Nerveを飛ばしていない
...
972d94: bl 0x84db44          ; skip=false のみ一時validate
972d98: mov x0,x19
972d9c: bl 0x9595d4          ; Nerveへ
972da0: ldrb w8,[x19,#0x48d]
972da4: cbnz w8,0x972dc0     ; skip=trueならrestoreも飛ぶ
~~~

確認済みの2つのNerveは.data上で
- 0x1DFEFD8 → 0x1DFEEE8 → entry 0x9739CC
- 0x1DFEFE0 → 0x1DFEF28 → entry 0x973A60

を持つ。NerveExecutorの0x959698/0x9596A0はactive Nerveをvirtual dispatchし、双方とも0x972F80を呼ぶ。[B]

**+0x48Cと+0x48Dを混同しない。** +0x48Cは0x972448でNerve選択に使われ、0x972F80へw7で渡される別の制御フラグ。0xCCA08、0xCD0B8、0x835990等が+0x48Cへstoreする。一方+0x48DはBYML IsInvalidSearchCollisionParts由来であり、直接STRB 0xC7A1Cとupdate内の2件の直接LDRBは既存[衝突状態機械](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)で監査済み。+0x48Dの初期化は0x97222CのSTRHで+0x48Cと一緒にゼロ化する。今回の新規発見は**skip→Nerve→Native queryという下流連鎖**であり、既存フラグ参照一覧の再発見ではない。

## 3. active keeperから実際のArrow queryへ [B]

0x972F80はthis+0x10のIUseCollisionを渡して0x84BDE0を呼ぶ。0x84BDE0はvirtual getterで得たCollisionDirectorの+0x08（active keeper）を返し、そのvptr+0x38を0x97314CでBLRする。**base keeperを必ず選ぶ球候補検索0x84758Cとは異なる。**

~~~asm
84bde8: ldr x8,[x0]
84bdec: ldr x8,[x8]
84bdf0: blr x8             ; IUseCollision::getCollisionDirector
84bdf4: ldr x0,[x0,#0x08] ; active keeper
...
973130: bl 0x84bde0
973134: ldr x8,[x0]
973140: ldr x8,[x8,#0x38]
97314c: blr x8             ; keeper checkStrikeArrow
~~~

実.data vtable値:

| keeper | vptr | vptr+0x38 | CollisionPartsへ向かうcall |
| --- | --- | --- | --- |
| Octree | 0x1DDC588 | 0x84B188 | 0x849DA8 → 0x848B98 |
| PtrArray | 0x1DDC618 | 0x84B798 | 0x84B800 → 0x848B98 |

既存[固定KCollision ring監査](TAS_OBSERVER_CAMERA_KCOLLISION_RING_WRITE_AUDIT.md)のとおり0x848B98以降は共有.data 0x1DD9498を用いる。**専用CollisionDirectorを作ったこと自体も共有固定ringの隔離にはならない**。[B/C]

また0x9724FC/0x972514の**さらに前段の早期終了**ならNerveまで到達しないが、0x9724BC以降では既にCollider+0x440/+0x44C等の座標・方向へ書き込んでいるため「早期終了=完全read-only」でもない。[B]

## 4. 開発判断と最小検証 [I]

1. IsInvalidSearchCollisionParts=trueを「native queryしない安全ゲート」として使用しない。start/updateを安易に解禁しない。
2. **G1b最優先**：native parts pointerゼロのdummy reader/phase/delete診断。destructor内のブロック待機はしない。
3. **G2-PhaseTrace/G2a**：従来の0x972D7C純正検索球（float32生bit）に加え、必要なら0x972D9Cと0x973130の**通過数のみ**を別記録し、skipされたのにNerveのArrow側へ進むかを値だけで検証する。計測負荷のOFF対照群必須。native地形を増やして検索しない。
4. G2b以降はScene/parts寿命、Octree更新、候補128件順序と容量、Native KCollisionの全形状再入同期を確認するまで実行しない。
5. 最終TAS非干渉は同じ初期状態/同じ入力のOFF・ON無操作・ON操作を比較し、プレイヤー/actor/executor/RNG/Camera/GPUフィードバックの**最初の差分フレーム**を特定する。

本解析で証明したのは**実NSO内の静的な到達可能性**。実際のStageでどのNerveとkeeperが呼ばれるか、ringに書き込まれるか、TAS差分が発生するかは未検証。

## 5. 読み取り専用の機械的再現

~~~bash
# main-100をscripts/verify_observer_research.pyでハッシュ照合・展開したtext/dataを使う
llvm-objdump -d --start-address=0x972b40 --stop-address=0x972dc0 text.o
llvm-objdump -d --start-address=0x959640 --stop-address=0x9596b4 text.o
llvm-objdump -d --start-address=0x9739cc --stop-address=0x973a68 text.o
llvm-objdump -d --start-address=0x972f80 --stop-address=0x973170 text.o
llvm-objdump -d --start-address=0x84bde0 --stop-address=0x84be00 text.o
llvm-objdump -d --start-address=0x849cf0 --stop-address=0x849dc0 text.o
~~~

本ブランチの scripts/verify_observer_research.py に代表**26命令・6個の.data実ポインタ**の再照合ガードも追加する。これらは実行時の競合不存在を証明するものではない。
