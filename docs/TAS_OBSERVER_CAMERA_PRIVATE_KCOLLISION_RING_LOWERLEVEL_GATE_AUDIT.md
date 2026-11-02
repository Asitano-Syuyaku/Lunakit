# TAS観賞用カメラ — 下位KCollisionServerの呼出元ringとObserver専用scratch案

調査日: 2026-11-02。対象LunaKit feature/tas-observer-camera、調査開始HEAD ee724627e21cfecc8cdf36a1104979ece14c15a5、保有SMO 1.0.0 main-100。**実NSOのAArch64命令を静的解析。C++実装、Yuzu/実機、native queryの実行は行っていない。**

NSO SHA-256 e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a、展開.text SHA-256 ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d。一次根拠[B]＝この実NSOのARM64命令、[C]＝既存監査・シンボル、[I]＝未検証設計推論。

これは[固定512件ring監査](TAS_OBSERVER_CAMERA_KCOLLISION_RING_WRITE_AUDIT.md)の既知の引数ABIを出発点に、下位calleeの直接write setを分類し、**固定.dataへのアクセスを避けた別の将来案**が成り立つか限定的に評価する。既存方式を置き換える実装判断ではない。

## 1. 重要な境界：グローバルringの選択は上位CollisionParts wrapper [B/C]

CollisionParts::checkStrikeArrow（0x848B98）の0x848CA0で共有.data VA 0x1DD9498を生成し、0x848CA8でx3へ渡してから0x848D20でKCollisionServer::checkArrow（0x85357C）を呼ぶ。

~~~asm
848ca0: adrp x22,0x1dd9000
848ca4: add  x22,x22,#0x498  ; fixed .data 0x1DD9498
848ca8: mov  x3,x22          ; ring*
848d20: bl   0x85357c       ; KCollisionServer::checkArrow
~~~

下位0x85357Cは**渡されたx3を**0x8535B0でスタックに保存して利用する。既存監査で確認した動的シンボル名はFixedRingBuffer<KCHitInfo,512>*を第4引数に持つ。実装内部で0x1DD9498を直接構築する命令はこの関数範囲では確認されなかった。[B/C]

## 2. 下位checkArrow（0x85357C–0x853CB4）の直接書込先を分類 [B]

| 位置 | 書込先 | 確認した内容 |
| --- | --- | --- |
| 0x8535B0 | stack+0x58 | 呼び出し元のx3 ringポインタを保存 |
| 0x8539A4以降 | ringがnon-nullの場合の経路 | nullのときはhit保存分岐を迂回 |
| 0x853A24 | ring+0x10 | countを更新 |
| 0x853A34/3C/44 | ringが指すentry配列 | stride=0x18（24B）で3つの8B値を書込 |
| 0x853A88 / 0x853C70 | optional x4引数のunsigned* | 引数が非nullの条件で結果を格納 |
| 0x853968 / 0x85397C / 0x853990 | stackの別領域 | x27/x22/x24は0x853864–0x8538A0でsp+0x84..0x98から選ばれる |
| その他 | stack上の一時値 | 算術・候補・hit一時格納 |

関数入口0x8535C0はx21=x0（KCollisionServer*）を保存する。**この関数本体の直接storeの対象にx21を基底とするメンバー書込は見当たらず**、x21経由ではKCL等の参照を読む。対象を正しく区別するため、スタック内アドレスを計算したx27/x22/x24への0x853968/97C/990を「serverへの書込」と誤分類しない。[B]

内側のKCollisionServer::KCHitArrow（0x853D20–0x853F18）は**直接BL/BLRを持たず**、確認した非スタックstoreは0x853EB4のstr s0,[x5]のみ。checkArrowの0x8539D4（もう一箇所は0x853B18）でx5は事前にsp+0x78として設定されたローカル値であり、**この呼出し形ではローカルへのhit計算値書戻し**である。[B]

checkArrowの他の直接BLは0x923DA8（ベクトル長算出、stackへの出力）、0x91DF0C（ベクトル閾値比較）、0x91F49C（絶対値/閾値比較）であり、これらも確認した入口についてはゲーム用CollisionDirectorへの直接書込を行わない。ただし全transitive callee・alias・他NSO・外部threadの共有資源までread-onlyと立証したわけではない。[B/I]

## 3. 将来案：専用ringを渡す下位Native呼出し [I]

**仮説**：Observer固有のFixedRingBuffer<KCHitInfo,512>とその要素バッファを用意し、共有.dataの0x1DD9498を渡さず、KCollisionServer::checkArrowを直接呼ぶなら、少なくとも同関数における**固定ringの書込衝突**を避けられる余地がある。

ABIに沿う容量の概算は1要素24B×512=12,288B（0x3000）のデータ領域と、実.dataの先頭バッファとの差0x18に相当する管理領域。ただしこれはメモリ配置の観察値であって、**構造体のアラインメント、初期化、ring内部の全メンバー、終了条件まで独立実装可能だと証明するものではない**。

最大の未解決点は**上位CollisionParts::checkStrikeArrowの置換コスト**である。上位wrapperはCollisionPartsの行列変換・valid/filter・triangles・KCollision結果をArrowHitInfoへ変換し、CollisionDirectorの結果管理にも関与する。下位のcheckArrowだけを呼んでも純正FollowLimitの候補一致・実ヒット結果が再現されるわけではない。native C++に誤った引数や生存の切れたKCollisionServer*を渡せばクラッシュ・TAS干渉になり得る。

| 方式 | 共有scratch | 残る条件 | 暫定順位 |
| --- | --- | --- | --- |
| 既存CollisionParts::checkStrikeArrowを**逐次**使用 | 共有.data ring | 全4形状queryのスレッド/再入排他、scene/parts寿命 | **第一候補を維持**（未解禁） |
| 下位KCollisionServerを専用ringで利用 | 上位固定ring依存を避け得る | wrapper再現、matrix/triangle filter、結果変換、ABI、server寿命 | **代替候補・P1** |
| 元ゲーム用ringやDirectorを差替え/大域hook | 高い | 元gameplayへの影響・復元・他利用者との競合 | 不採用 |
| KCL/KCollisionServerを完全複製 | 原理上分離可能 | 時間・メモリ、更新・所有者、完全互換性 | 高コスト・後回し |

**重要**：専用ringであっても、元Octreeから借用するCollisionParts/KCLサーバーの生存や更新フェーズは解決しない。描画のGPU→CPUフィードバックも無関係な別P0である。[I]

## 4. 次にやるべき最小の静的解析・検証 [I]

1. まず既定G1b（native pointer不使用のreader/phase/deletion診断）とG2-PhaseTrace→G2a（純正検索球の値）を優先。下位queryを試験しない。
2. 逐次Native衝突の非再入・スレッド同期を確認する。**同期が証明できるなら専用ring実装は不要**であり、むしろ変更範囲を最小化できる。
3. 同期が成立しない場合だけ、0x848B98の**座標変換・フィルタ・KCHitInfo→ArrowHitInfoの変換**を独立に分解し、下位calleeへリングを別渡しする方式の実装費用を測る。
4. いずれもG1b/G2bの借用寿命ゲート、元Director不変、同一TAS OFF/ON内部状態比較を迂回しない。

静的に確認できたことは「下位calleeがringポインタを引数として受け、直接storeはそのring、任意の出力引数、stackに集中する」。**専用ringを使えば観賞用カメラ全体が安全になると判断しない。**

## 5. 再現方法（read-only）

~~~bash
llvm-objdump -d --start-address=0x848ca0 --stop-address=0x848d28 text.o
llvm-objdump -d --start-address=0x85357c --stop-address=0x853cb4 text.o
llvm-objdump -d --start-address=0x853d20 --stop-address=0x853f18 text.o
~~~

実NSO.textの以下の代表命令はSHA一致のもとすべて照合した。

~~~python
from pathlib import Path
from struct import unpack_from
from hashlib import sha256
text=Path("text.bin").read_bytes()
assert sha256(text).hexdigest()=="ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"
words={
 0x848CA0:0xB000AC96,0x848CA4:0x911262D6,
 0x848CA8:0xAA1603E3,0x848D20:0x94002A17,
 0x8535B0:0xF9002FE3,0x8535C0:0xAA0003F5,
 0x853864:0x910263EB,0x853868:0x910233EC,
 0x85386C:0x9A8B419B,0x853888:0x9A8C41B6,0x8538A0:0x9A8C41B8,
 0x8539E4:0x940000CF,0x853A24:0xB900118B,
 0x853A34:0xF9000909,0x853A3C:0xF9000509,0x853A44:0xF9000109,
 0x853A80:0xB4000128,0x853A88:0xB9000109,
 0x853B28:0x9400007E,0x853C68:0xB4000068,
 0x853C70:0xB9000109,0x853EB4:0xBD0000A0,
}
for a,w in words.items(): assert unpack_from("<I",text,a)[0]==w,hex(a)
print("PASS: caller-supplied ring / local pointers / optional outputs")
~~~
