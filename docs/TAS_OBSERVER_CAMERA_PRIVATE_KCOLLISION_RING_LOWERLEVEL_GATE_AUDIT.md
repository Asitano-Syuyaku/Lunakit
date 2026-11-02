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

## 6. 追補：純正wrapperのままringを選択する候補と再入条件（2026-11-03）

上記と同一のNSO/textハッシュを再確認し、`0x848B98–0x848F80`と
2種類のkeeper呼出しを逆アセンブルした。**静的調査のみで、この候補のhookや
native queryは実装・実行していない。**

### 実命令から確認できたこと [B]

- `CollisionDirector::checkStrikeArrow`の`0x8473A4`はdirectorの`+0x30`結果
  holderをkeeperへ渡す。PtrArray keeperの`0x84B7BC/0x84B7FC/0x84B800`と
  Octree経路の`0x849DA4/0x849DA8`では、この引数を`CollisionParts::checkStrikeArrow`
  の`x1`へ転送する。wrapperは`0x848BF4`で`x20=x1`として保持する。
- wrapperは`0x848CA0/0x848CA4`で固定ring headerを`x22`に構築し、
  `0x848CA8`で`x3=x22`にする。`0x848D10`でheaderの`+0x0c`から8 byteを
  zero化し、`0x848D20`で下位queryを呼ぶ。結果後も`0x848DA0/0x848DAC/0x848DC0`で
  同じheaderのcount・capacity/start・配列を読み、`0x848E44`等でhitを使う。
  **下位関数の引数x3だけを置き換えても、wrapperの初期化・読戻しは元のringを使う。**
- 検証したNSOの展開data上のheaderは`+0x00`に配列先頭`0x1DD94B0`、`+0x08`に
  32-bit値512、`+0x0c/+0x10`に初期値0を持つ。要素領域はheaderから`0x18`後。
  これは**ファイル上の初期状態**であり実行中のポインタ値ではない。専用ringを
  作る場合に元headerを丸ごとコピーすると元配列を指し得るため、自身の配列への
  正しい実行時pointer・整列・初期化が必要。構造体ABIの完全な証明ではない。
- `0x848E68`に条件付きの仮想filter呼出しがあり、その後も`0x848F44`まで
  既存ringのhitを処理する。callback先が実際にqueryを再入するかは未確認だが、
  **下位queryから戻った時点でringを再利用できるとは言えない。**
- この位置では浮動小数点レジスタや引数レジスタの値が引き続き使われる。
  通常のC++関数呼出しへの単純な置換では、それらの保持が保証されない。

### 設計候補 [I]

下位演算を再実装する代わりに、**観賞用の結果holderに対応するwrapper呼出しだけ**
`x22`と`x3`を専用ringへ向ければ、純正の座標変換・hit生成を使いつつ、少なくとも
このArrow経路の固定ring競合を減らせる可能性がある。`x20`のholder値は振り分け
候補となるが、それだけで所有権・一意性・pointer寿命が証明されるわけではない。
通常のgameplay呼出しは元のringを使う必要がある。

同一threadかどうかだけで判定すると、観賞用処理内で呼ばれた通常queryまで
巻き込む可能性がある。callbackによる同じholderへの再入はringだけを分けても
結果holderを上書きし得る。**再入を入口で安全に拒否するか、階層ごとにringと
結果holderを分ける設計が必要**であり、準備失敗時に通常用の共有ringへ無条件に
戻すことは隔離策にならない。これらは可能性であって、実際の再入観測ではない。

実装判断前に必要なもの:

1. holderの生成・所属・pointer再利用とScene破棄を含む寿命の証明。
2. 全レジスタ・flags・stack整列・元命令・分岐範囲の保持、正常系と対象外の
   動作が同じであることの検証。特定バージョン以外では変更しない。
3. `KCHitInfo`配列・headerの正しい初期化、nested queryと結果holderへの再入対策。
4. Arrow以外のobserver問い合わせ経路があるかの調査。4形状すべてが共有ringを
   使うので、Arrowだけを隔離してもobserver全体が安全とは限らない。
5. geometryの更新・寿命・filter、描画のGPU結果による影響、TAS非干渉を別途検証。

代表18命令と展開dataの初期headerは
`python3 scripts/verify_observer_research.py build-hakkun/main-100`に追加した。
一致はstaticな再現確認であり、候補を実行して安全と認定するものではない。

## 7. 追補：結果holderのプール再利用とTriangleが保持する地形ポインタ（2026-11-03）

前節の「専用ring」と独立のP0として、**wrapperが受け取る結果holderの再利用と、生成されたHitInfoの参照先の寿命**を追跡した。指定HEAD `a97d8c2fcc5cc7cd39e0c0f3459bcfe5315176b2`、手元の同じ1.0.0 `main-100` を使用。NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、展開.text SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。実命令はread-only逆アセンブルし、以下の代表命令を既存verifierへ追加した。**hook・Native collision query・Yuzu・実機は実行していない。**

### 7.1 結果holderはDirector所有のプールを使う [B/D]

- `CollisionDirector` ctor `0x846950` の `0x8469E0` は新しく構築した結果holderを `Director+0x30` へstore。`0x8469F8` ではholderの `+0x10` を初期化する。確保領域を `0x140` strideで初期化し、`0x846A14` に個別要素 `+0xA0` のpointerを格納する処理が存在する。`0x846A34–0x846A3C` はholder管理関数へ進む。このalloc/初期化経路は既存のprivate Director constructorにも使われるが、プール容量・例外・解放ABIの完全な仕様確認ではない。
- `CollisionDirector::checkStrikeArrow` `0x84722C–0x847268` は、Director+0x30を取り、旧hitをfree listへ戻してcountを0にした**後**にkeeperへdispatchする。`0x8473A4` の `x1` がholder。
- `CollisionParts::checkStrikeArrow` `0x848BF4` で `x20=holder`、`0x848D48–0x848D54` でholderのfree-list headを参照・更新、`0x848D68–0x848D6C` で再利用要素のHitInfoを初期化し、`0x848D80–0x848D94` でholderのpointer arrayへ格納してcountを加算する。`0x848E70–0x848E90` では後段filterの結果によりholder側から要素を取り除く経路もある。
- よって**private Directorの `+0x30` holderがmain Directorと別**（現 `ObserverPrivateCollision.h` がctor後に検査している）ことは共有結果領域の削減に役立つが、**同じprivate Directorへのnested query**は開始時点でそのholderの既存hitを解放・再利用し得る。ringだけ階層分離しても同一holderへの再入は安全にできない。

[OdysseyDecomp の最新master（今回確認したHEADも `696db2ff5ed558b053c753de420504b8682f24b0`）の CollisionDirector.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionDirector.h) は `mStrikeArrowHitInfos` をDirectorメンバーとして宣言する。ただし所有・ヒープ破棄の完全な挙動はこの宣言だけでは確定しない。

### 7.2 HitInfo内のTriangleは地形への参照を**保持**する [B/D]

純正 wrapper で下位ringのhitを読む `0x848E44` は `ldp x3,x2,[x28]`、`0x848E48/0x848E4C` は `x0=新規または再利用されたHitInfo, x1=CollisionParts*` に設定し、`0x848E50` から `0x85076C` を呼ぶ。`0x85076C` は [OdysseyDecomp CollisionPartsTriangle.h の Triangle::fillData 宣言](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionPartsTriangle.h) と整合する。

```asm
850784: mov x21,x2
850788: mov x20,x1
85078c: mov x19,x0
850790: stp x20,x21,[x19]   ; Triangle+0x00 CollisionParts*, +0x08 KCPrismData*
850794: str x3,[x19,#0x10] ; Triangle+0x10 KCPrismHeader*
```

これは単なる座標スナップショットではない。以降の `Triangle::getNormal/getPos` や関連メソッドは、借用した `CollisionParts` / prism / header を参照し得る。**HitInfo/Triangle全体をmemcpyして独立所有したことにはならない**。必要な座標・法線・距離・locationは元parts/KCLが確実に生きている同一の同期スコープ内で計算し、observerのdraw mailboxへはpointerのない値だけを渡す。既存[ArrowHitInfo寿命監査](TAS_OBSERVER_CAMERA_ARROW_HIT_RESULT_LIFETIME_AUDIT.md)の「純正カメラwrapperはその場で値コピー」と整合する。

### 7.3 callback・完了前hit・再入の境界 [B/I]

`0x848E50` のTriangle構築後、`0x848E68` で任意のvirtual filterが呼ばれ得る。受理hitの位置・距離・locationに関するstoreは `0x848F2C–0x848F3C` にも存在し、**callback時点でholderのhitが最終完成したとは見なせない**。callbackが実際に再入したという実測はない。再入検査を「下位`0x85357C` callの区間」だけで解除してはならず、Director入口でのholder resetからwrapperのring反復とfilter終了まで同一問い合わせを占有する必要がある。

Observer自身の処理が実行中なら、nested observer queryは**純正queryへfall backせず安全に拒否**する。通常gameplay呼出しは別のholder/ringを選択すべきだが、同じ `CollisionParts*` など元地形への書込／破棄との重なりは依然として別P0である。C++ callbackに単純branchして `x22/x3` を書き換えるhookは、現時点ではreg/FP/SIMD/flags/stack契約を保ったものと証明できない。

### 7.4 参照を閉じる条件と対応する試験ゲート [B/C/I]

| 資源 | native側で利用される期間 | Observer側の安全条件 |
| --- | --- | --- |
| ringと `KCHitInfo`配列 | `0x848D10` リセットから `0x848F44` の最終反復まで | capacity/stride/自前bufferを正しく初期化し、問い合わせ単位の非再入を保つ。準備失敗は問い合わせせず終了。4形状の共有ringの通常経路を改変しない |
| `Director+0x30` holder | `0x84722C` の旧hit回収から後段filter/結果読取まで | private Directorに一意のholderを持たせ、同holderへの重複実行を阻止。戻り後の `ArrowHitInfo*` を次queryへ持ち越さない |
| `CollisionParts/KCPrism*` | Triangle::fillDataで値を計算する間、および出力を必要な値へ落とすまで | 同一stage epochである**だけでは不足**。各partsの個別invalid/deleteとOctree/matrix更新からも守られた同期点で完結する |
| Sceneと観賞用private Director | private holderとborrowed PtrArrayを参照する全区間 | destroy workerを走らせる前に新規reader admission停止と全既存reader終了が両立すること。Stage destructor入口でwaitしない |

借用PtrArrayの内部pointerは `invalidateCollisionPartsPtrArray` 後にも残るという既存監査を維持し、native queryを始めない限り即時失効で済むとも断定しない。[G1b value-only diagnostic](TAS_OBSERVER_CAMERA_DIAGNOSTIC_LEASE.md) ではYuzuでHakoniwaのpre-delete Quiesceが一度観測されたが、別thread/経路と各parts寿命を網羅しない。既存の終盤TAS 8フレーム同値比較は再実施しない。

**優先順と決定**: (a) 実装済みvalue-only・静的証拠は保持、(b) private ring選択hookの実装前にholderスコープの非再入／per-parts寿命／Scene破棄全経路を閉じる、(c) 次に純正の値だけを観察する最小診断、(d) 初めてprivate Native query・Camera制約／TAS非干渉・draw feedback比較へ進む。条件が満たせない間は**native query/start/renderを有効化しない**。単にcollisionなしとみなすfail-openは壁制約を破るため採用しない。

### 7.5 再現可能な静的照合

追加した27命令を既存 `scripts/verify_observer_research.py` の独立ラベル `arrow holder pool and triangle source-pointer retention` で、NSO全体・展開segment SHA検査後に照合する。命令一致は参照関係を追跡する再現手段であり、動作するring override / constructorのヒープ所有 / callbackの全callee / 生存排他を証明しない。
