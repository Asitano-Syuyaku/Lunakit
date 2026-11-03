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

27命令は提供NSO（SHA一致）の展開.textを直接読み、期待wordと一対一で照合して**全件一致を確認済み**。前回の別コミットで `scripts/verify_observer_research.py` に追加したチェックは、**Markdownのみ変更するという指定に従って `5397e1c` で撤回した**。現行スクリプトにはこの27件の独立ラベルは存在しない。別途§8にコードを変更しないread-only再検証手順を記載する。命令一致は静的な再現性だけで、実行時の排他・所有・非干渉は証明しない。

## 8. 追補：512件holderの完全な初期化、ring内の生ポインタ、段階的な安全契約（2026-11-03）

ユーザー提供 `./main-100` をローカルで再度展開し、`llvm-objdump` で `0x846950–0x846A40`、`0x847218–0x8473C0`、`0x848B98–0x848F80`、`0x85076C–0x8508B0`、`0x8539DC–0x853A50` を追った。NSO全体SHA `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、展開.text SHA `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d` は一致。実バイナリ命令を一次根拠[B]、[MonsterDruide1/OdysseyDecomp のmaster HEAD `696db2f`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0) を型の補助[D]、設計判断を[I]として区別する。**今回NSOを実行せず、repo内の非Markdownファイルは一切変更しない。**

### 8.1 誤って256件と解釈しやすいプールは512件 [B]

`CollisionDirector::CollisionDirector` `0x846950` のArrow holder生成は、`0x8469C0` で24/32B管理構造を確保して `0x8469E0` で `Director+0x30` に登録した後、ヒットプールの**単一連続領域**を別途確保する。

- `0x846990 mov w20,#0x10000` と `0x846998 movk w20,#0x4000` の合計は `0x14000` byte。`0x8469D4` は `x21=x20+0x1000=0x15000` とし、`0x8469EC` がこのサイズでのallocationを要求する。
- `0x846A08–0x846A18` の1回の反復では `x9=base+0x140*i`、`[x9]=x9+0xA0` とし、`0x846A00/04` は `[x9+0xA0]=x9+0x140` とする。つまり**0x140ごとに0xA0 byteの要素を2個接続**する。反復256回・計**512要素**となる。`0x846A2C` は最後の `base+0x13F60` にnullを書いて終端化する。
- `0x8469F8` はholder `+0x10` のfree-list headをbaseへ、`0x846A30` は `+0x18` の保存先もbaseへ設定。`0x846A28` の `base+0x14000` から残り `0x1000=512*8` byteを結果ポインタ配列として使い、`0x846A34` の `w1=0x200` と `0x72E214` により `holder+0/+4=(count=0,capacity=512)`、`+8=pointerArray` を初期化する。
- したがって**512件ringと512ポインタcapacityに対して、holder側の実hit要素プールも512件**。前節の `0x140` strideだけから256件と判断してはならない。これはConstructorの通常allocation成功経路の静的事実であり、特異なheap不足・再入時の整合や全バージョンのAPI保証ではない。

`CollisionDirector::checkStrikeArrow` `0x84722C–0x847268` は前回結果をfree-listへ戻し、countを0にしてからkeeperを呼ぶ。`CollisionParts::checkStrikeArrow` は `0x848D3C` でholder countとcapacityを比較し、`0x848D50/54` でfree-listから取り、`0x848D58–0x848D6C` でその領域を初期化し、`0x848D80–0x848D94` でpointer array/countを書き換える。もし同じholderをnested実行すれば、外側が完成前に再利用中のitemへ内側が書き得る。[B/I] 実際のnested実行が発生した証拠ではない。

### 8.2 ringの各24B entryも地形を指している [B/D]

[OdysseyDecomp KCollisionServer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/KCollisionServer.h) の `KCHitInfo` 型には `const KCPrismHeader* header`、`const KCPrismData* data`、`float _10`、`u8 _14` が含まれる（stride `0x18`）。実NSOの下位 `KCollisionServer::checkArrow` は `0x8539F0` で `x28=KCPrismHeader*` をstackへ保存し、成功時の `0x853A34/3C/44` で順にentryの `+0x10` の結果word、`+0x08` のprism pointer、`+0x00` のheader pointerをstore。`0x848E44` はまさにheader/dataの2ポインタを取り出し、`0x848E50` のTriangle::fillDataへ渡す。

これにより**private ringは固定scratchの書込先を分離するだけであり、内容は元KCLへのnon-owning参照**と確定する。さらに `Triangle::fillData` `0x850790/94` が `CollisionParts* / prism* / header*` をHitInfoに埋め込むので、単純な `memcpy` は寿命分離にならない。Filterが読むTriangleも `0x848E50` 後すぐにこの3ポインタを持つ。

### 8.3 filterは最終hit更新より前、復帰後にring再読 [B/D]

`0x848BF0–0x848BF4` で `x23=Arrow delta`、`x20=holder`、`0x848BEC` で `x19=triangleFilter` を保存する。`0x848E54` でnullでない場合だけ `x19` のvtable先頭を `blr`、`0x848E6C tbz w0,#0` でfalseならhit受理、trueなら `0x848E70–0x848E90` で直前追加itemをholderから削除する。これは[OdysseyDecomp PartsInterpolator.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/PartsInterpolator.h) の `TriangleFilterBase::isInvalidTriangle`（trueならinvalid）の意味に一致する。

**hitの後続float群は `0x848F2C/30`、collision locationは `0x848F3C` に書かれる**。従ってfilter呼出し時の `ArrowHitInfo` を「出力の全フィールド完成後の不変結果」と扱うのは誤り。filterは `CollisionParts` の参照先を辿り得る。callbackが通常gameplay queryを実際に再入するかは静的にまだ確定せず、**再入安全性を仮定してよいという意味ではない**。ringを占有するスコープは `0x848D10` から少なくとも `0x848F48`、holderはDirector `0x84722C` の旧hit resetからcallerが必要値をコピーし終わるまで。

### 8.4 バイナリから閉じる条件／閉じられない条件 [B/C/I]

| 事項 | 今回までに確定した事実 | 安全側の必須条件・未証明点 |
| --- | --- | --- |
| ringの値と参照 | 512×24B、各entryにKCL header/prismのraw pointer | 借用KCLがliveである期間しか解釈しない。再入・他形状ring利用と重ならない |
| holderの再利用 | Directorごとに512×0xA0プール、checkStrikeArrow入口で旧hitをfree-listへ戻す | observer専用holderを持つ。1 queryとその結果コピーを単一scopeとしてnested queryを拒否する |
| Filter | `isInvalidTriangle` virtualを呼び、trueでitem除去。完成前のhitを渡す | filter側の外部副作用・再入callee、地形参照寿命を別に監査。単純にfilterを外して純正CameraMoveLimit等を無視しない |
| 個別地形 | Actor `makeActorDead` → `invalidateCollisionPartsBySystem` はStage dtor不要。[Actor parts監査](TAS_OBSERVER_CAMERA_ACTOR_COLLISION_PARTS_LIFETIME_GATE_AUDIT.md) | 生存（heap owner）と有効性（user/system flags、Mtx/Octree）を**別々に保証**。固定地形限定でも全削除が否定されていない |
| Stage破棄 | [G1bのinterleaving反例](TAS_OBSERVER_CAMERA_G1B_LEASE_LINEARIZATION_COUNTEREXAMPLE.md) は `Acquire→Quiesce→Dtor→Release` を許す。Quiesceは新規reader拒否であってdrainではない | 全既存readerゼロ+新規入場拒否を破棄前に成立させる。worker/destructor入口でゲームthreadをblockする設計は採用しない |
| Camera動作・描画 | [通常execute順監査](TAS_OBSERVER_CAMERA_EXECUTE_TABLE_COLLISION_PHASE_AUDIT.md) はカメラ→地形→CollisionDirector→プレイヤー。 [GPU副作用監査](TAS_OBSERVER_CAMERA_OCCLUSION_QUERY_EFFECT_FEEDBACK_AUDIT.md) はCPUへのfeedback経路を示す | 安全なpost-geometry位置と純正カメラ同世代の結果は一致しない場合がある。gameplayのcamera/TAS状態を更新しない描画一回の差替えもGPU→CPU feedbackを別実測する |

**具体的な採用/非採用**：[I] G1bの非blocking診断leaseをそのままnative地形borrowの所有権管理へ昇格する案は**不採用**。`Quiescing`後にreaderが残っていてもworkerが進む反例があり、安全性を論理的に満たさない。private ringだけをhookで選ぶ案もこの欠陥を埋めない。元Director/Octreeのactive keeper切替はゲーム側の更新を変え得るため不採用。

[採用する段階的な境界] ゲーム側は元のStage/CollisionDirector/Cameraを変更しない。Stage update内の同一同期scopeでのみ必要な固定地形にアクセスし、結果をraw pointerなしの値にして持ち出す。ただし**別thread workerによるScene/個別parts破棄と競合しないことが証明されるまで、scopeを同一threadに置くだけでは解禁不可**。消去入口の前に全readerが終了するモデルを正式に組み込めない場合は、独立して所有するgeometry snapshot案へ設計を移す。snapshotの作成時も元地形との同期が必要であり、ゲームのKCLを無断コピーすれば自動的に安全になるわけではない。observer collisionが準備できない場合は**observer viewの適用を拒否し、元のゲーム描画をそのまま維持**する。壁判定なしのobserver viewへfail-openしてはならない。

### 8.5 次段階を解禁するための操作を一括化 [I]

以下は静的解析を理由に追加の旧TAS再生を要求するものではない。将来の診断・衝突・描画が**別途実装された時に限り**一回の実験セットにまとめる。

1. **native pointerなし**：Hakoniwa通常Stage離脱、Sequenceを直接破棄する経路、E3 Destroy系のうち試験環境で実際に到達可能な経路を同じログで明確に識別し、Quiesce成功と同epoch reader0、初回post-quiesce movement、異なるthread tokenを記録する。既存 `623117b` Yuzu記録を再実行する必要はない。
2. **query導入前**：固定地形の候補検索だけを1 movement内で収集→破棄し、元Director active keeper、validity、source owner、count/overflow、stage/parts更新と重ならないことを観察。元ActorのvalidityがStage存続中に変わる場合を別テストとして区別する。
3. **query許可後**：Arrow以外の球・プレイヤー球・円盤も含めた共有ringの実重複・callback再入を確認し、private結果を値で即時コピー。準備失敗時は元ringへのsilent fallbackをせずobserverを無効化。
4. **表示許可後**：同一STAS bytes/初期状態/seedで(A) observer OFF、(B) 候補のみ、(C) query、(D) renderの対照群を実施。全frameのTAS入力・player state/RNG・ゲーム用camera・GPU→CPU visibility/effect feedbackを採り、以前の終盤8frame同値を全体一致と読み替えない。

### 8.6 スクリプトを変更しない再現手順（read-only）

```bash
python3 - <<'PY'
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
from lz4.block import decompress
raw=Path("build-hakkun/main-100").read_bytes()
assert sha256(raw).hexdigest()=="e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a"
off=unpack_from("<I",raw,0x10)[0]
size=unpack_from("<I",raw,0x18)[0]
packed=unpack_from("<I",raw,0x60)[0]
t=decompress(raw[off:off+packed],uncompressed_size=size)
assert sha256(t).hexdigest()=="ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"
checks={
 0x846990:0x52A00034,0x846998:0x72880014,0x8469D4:0x91400695,
 0x8469F8:0xF9000AC0,0x846A00:0x9105012A,0x846A04:0xF900512A,
 0x846A10:0x9102812A,0x846A14:0xF900012A,
 0x846A2C:0xF828681F,0x846A34:0x321703E1,
 0x847268:0xB900011F,0x848D1C:0x4B080125,
 0x848E44:0xA9400B83,0x848E50:0x94001E47,
 0x848E68:0xD63F0100,0x848E6C:0x36000160,
 0x848E90:0x97FB951F,0x848F2C:0x2D0E0F21,
 0x848F3C:0x39026328,0x850790:0xA9005674,
 0x850794:0xF9000A63,0x853A24:0xB900118B,
 0x853A3C:0xF9000509,0x853A44:0xF9000109,
}
for address,w in checks.items():
 assert unpack_from("<I",t,address)[0]==w,hex(address)
print("PASS: 24 holder/ring/triangle instruction words, static only")
PY
```

上記のword照合は**このNSOの局所的・静的な同一性**に限る。異なるゲーム版でのhook使用やデータ寿命・再入・TAS非干渉の実証の代わりにはならない。

## 9. 追補：純正TriangleFilterの実call graphとholder満杯時の条件付き危険経路（2026-11-03）

対象は提供NSO `main-100`、全体SHA-256 `e21692d90f8fd2def2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、展開.text SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。ローカルの展開.textを`llvm-objdump`で直接再逆アセンブルし、NSOの動的symtab（91,231 entry）でcallee名を確認した。出典は[B]実命令・動的symtab、[D][MonsterDruide1/OdysseyDecompの固定master `696db2f`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)、[I]設計上の推論。**観測していない実機クラッシュやfilter再入を実発生と断定しない。**

### 9.1 純正CameraTriangleFilterの生参照範囲と間接dispatch [B/D]

`CameraTriangleFilter::isInvalidTriangle(Triangle const&)` は `0x83B710 size 0xA8`。全関数の直接BLを追うと、`0x83B72C/0x83B790` で `0x84BB88 al::isCameraCode(Triangle const&, char const*)`、`0x83B750` で `0x8477A8 CollisionParts::getConnectedHost`、`0x83B758` で `0x8DF670 isExistModel`、`0x83B764` で `0x8DF5D8 isHideModel`、`0x83B770` で `0x8E2574 isExistDitherAnimator`、`0x83B77C` で `0x8E258C isValidNearDitherAnim` に到達する。また `0x83B7AC` は `isCameraCode` へのtail branch。KCL属性だけでなく、Triangle→CollisionParts→connected host→Actor model/ditherという**元game stateの読取**が含まれる。

`isCameraCode` は `0x84B9E8` でKCLの属性を`ByamlIter`に読み出して文字列比較へ進む。`isValidNearDitherAnim` の `0x8E2598–0x8E25A0` は **dither vtable+0x28へ間接分岐**する。動的symtabに存在する同名virtual実装は `0x12DF38 DitherAnimator::isValidNearClip`（0を返す）と `0x9619CC ActorDitherAnimator::isValidNearClip`（`[x0+0x29]`のbyteを返す）の2個で、これら自身は直接Native queryを呼ばない。ただし別の未記号化virtual targetや他NSOまで排除したわけではない。

**限定的結論**：標準`CameraTriangleFilter`自身の直接BL/末尾branchには`CollisionDirector::checkStrikeArrow`または`CollisionParts::checkStrikeArrow`を呼ぶ場所がない。したがって既知の標準filterが直接Arrow queryを再入させるという仮説の根拠はない。一方、属性処理とdither仮想呼出しのtransitive side effects、元Actor/partsの生存、他filter実装は未閉鎖。抽象`TriangleFilterBase`への任意callbackを無条件read-onlyと扱ってはならない。[B/I]

`CameraTriangleFilterOnlyCeiling` は `0x83B7B8` で別の法線条件と標準filterへ進む。 `SubjectiveCameraTriangleFilter` は `0x83B814` に別関数を持つため、通常filterについての事実を全派生先に一般化しない。[B]

### 9.2 満杯holderにremaining=0を渡しても下位Arrow queryの停止保証はない [B]

上位wrapper `0x848B98` は次の構造を持つ。

```asm
848d0c: ldp w8,w9,[x20]       ; holder count / capacity
848d1c: sub w5,w9,w8          ; remaining slots
848d20: bl 0x85357c         ; native lower checkArrow
848d24: ldr w26,[x22,#0x10]  ; ring hit count
848d2c: cbz w26,0x848f4c    ; ring emptyなら終了
848d3c: ldp w8,w9,[x20]
848d40: cmp w8,w9
848d44: b.ge 0x848d9c       ; holder full
848d9c: mov x25,xzr         ; capacity reached -> no result item
...
848e48: mov x0,x25
848e50: bl 0x85076c        ; Triangle::fillData: [x0]へstore
```

`KCollisionServer::checkArrow(0x85357C)` の `0x8535AC` は入力`w5`をstack`+0x24`へ保存する。しかし最初に`w5==0`を調べて確実に終了する入口分岐はない。KCLで実際に最初のhitを検出した場合、`0x8539F4–0x853A44` で**ring自身**のcount/capacityを調べて1件保存でき、`0x853A5C–0x853A78` で受理hit数を1へ加算し、`cmp 1,w5; b.ne` の条件判定に進む。よって `w5=0` では`1 != 0`となり、その時点でreturnせず走査継続し得る。

条件として **holderのcount=capacity=512**、当該KCollisionServerに有効なKCL hitが1件以上、共有/専用ringの容量が空いていることが揃うと、上位wrapperは `w26>0`、しかしholderはfullなので `x25=0` として `Triangle::fillData` へ渡し得る。 `0x850790` は `stp x20,x21,[x19]` で結果先へ書くため、`x19=0`なら無効storeの条件となる。**これはバイナリの分岐から構成できる条件付き反例**であり、通常ゲームで512件に達した・実際にクラッシュしたという観測ではない。

観賞用のprivate queryでは、**holder残容量0の時点で次のNative part queryへ進まず、observerの衝突判定を不成立としてfail-closed**する必要がある。単に下位`w5=0`へ依存する方式は採用しない。「結果が取れない」を「衝突無し」に変換して壁越しの表示を許可してはいけない。ゲーム本体の元wrapperを任意hookで変更する提案でもない。[B/I]

### 9.3 判明した排他の境界と残る検証条件 [B/C/I]

- ringの占有は `0x848D10` のheader resetから、下位 `0x85357C` が戻る時点ではなく、filterを経た反復が完了する `0x848F48` まで必要。
- holderはさらに広い範囲、`CollisionDirector::checkStrikeArrow` `0x84722C` の旧hit free-list回収から、戻り後に必要な結果を**値としてコピーし終えるまで**専有する。同一private holderへの再入時はNative呼出し前に拒否。フィルタ内の再入だけを防ぐ不完全なガードは採用しない。
- KCHitInfo→Triangleには `CollisionParts*`、KCL prism/headerの生参照が入り、標準filterもActorの状態へ到達する。private holder/ringの所有と**元地形・Actor・KCLの所有・更新の排他**は独立したP0。個別partsのActor death/system invalidateとOctree movement、Stage破棄・Sequence直破棄が同時になるかは既存監査の結果を維持する。
- `G1b`でのQuiesce成功はreader drainではない（既存AQDR反例）。本物のNative読者の使用区間をgame破棄前に閉じる証拠がない限りobserver native queryは解禁しない。別threadの全native利用者・全virtual callee・全破棄経路の網羅は静的調査だけで実行時に保証できない。
- 実装方式は **(A) 安全な同期点と完全なreader drainを証明してから短期native query**、または **(B) 元ジオメトリへの参照を保持しないprivate immutable snapshot**。ただし(B)でもsnapshot採取時に元Actor/Octreeが同期している必要がある。いずれも準備できないときはobserver描画を拒否して通常カメラを残す。

### 9.4 ローカル再検証済みの代表word [B]

同じ.text SHAを確認した後、下記18件の実命令wordを読取り照合した。repository内のverifierは変更していない。

```text
83B710 A9BE4FF4  standard CameraTriangleFilter entry
83B72C 94004117  BL isCameraCode
83B750 94003016  BL getConnectedHost
83B770 94029B81  BL isExistDitherAnimator
83B77C 94029B84  BL isValidNearDitherAnim
8E259C F9401501  vtable+0x28
848D0C 29402688  holder count/capacity
848D1C 4B080125  remaining w5
848D3C 29402688  holder count/capacity before allocate
848D44 540002CA  holder full branch
848D9C AA1F03F9  result x25=null
848E50 94001E47  BL Triangle::fillData
8535AC B90027E5  store lower max count
8539F4 B9401109  ring count
853A00 5400024A  ring capacity branch
853A74 6B08013F  acceptedCount versus max
853A78 54000101  continue if unequal
850790 A9005674  Triangle source pointer stores
```

**適用範囲**：この条件付き到達と直接call graphはSMO 1.0.0の確認済みNSOの静的事実。Yuzu/実機の具体的スケジュール、unknown dither/filter virtual target、個別地形の実free時刻、GPU→CPU feedback、全TASフレーム非干渉は実行時の証拠が必要であり、完了済みと記載しない。

## 10. 追補：KCollisionServerはKCLを所有コピーしない — source資源寿命の別ゲート（2026-11-03）

`main-100`実ARM64 `0x847608–0x847710`、`0x851DE4–0x851F4C`を逆アセンブル。NSO/text SHAは§9と同じ値に一致。動的symtabで `CollisionParts::CollisionParts`、`KCollisionServer::KCollisionServer`、`initKCollisionServer`、`setData` を識別。[B]実命令、[D][OdysseyDecomp KCollisionServer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/KCollisionServer.h)、[I]設計上の含意。実Native queryは未実行。

### 10.1 partsが生成するserverの所有するもの・借用するもの [B/D]

- `CollisionParts::CollisionParts(0x847608)` は `0x84763C mov w0,#0x50` → `0x847694 BL operator new` で **0x50バイトのKCollisionServerオブジェクト**を確保する。`0x84769C BL 0x851DE4` でserverを初期化し、`0x8476AC str x23,[parts,#0x130]` でpointerをpartsへ格納。`0x8476B0 BL 0x851E14` に元のKCL data pointerとattribute pointerを渡す。operator newの個別free・heap owner・Scene破棄順は、このconstructorだけでは分からない。
- `KCollisionServer::initKCollisionServer(0x851E14)` は `0x851E2C BL 0x851E5C` で `setData` を実行し、attribute pointerがnonnullなら `0x851E34–0x851E48` で16Bの `ByamlIter` 用領域を確保して `server+0x18` に持たせる。**attribute byte列そのものが独立コピーされたことは、このallocationでは示されない**。
- `KCollisionServer::setData(0x851E5C)` は `0x851E6C str x1,[x19,#0x10]` で渡された**KCLデータ先頭へのraw pointer**を保存する。`0x851E70–0x851E78` はそのデータの相対offset `[x1+8]` を `x1` に足して `server+0x20` へ保存、`0x851E7C–0x851E84` は `[x1+4]` の相対offsetを足して `server+0x28` へ保存する。`0x851ED4` はKCLのcount/offset情報を読み、`0x851EE0` でserver内部のpointer arrayへ容量を与え、`0x851EF8–0x851F3C` のループは元KCL内の相対offsetから**元KCLを指す各header pointer**を生成する。

つまり **`CollisionParts*` → `KCollisionServer*` → 元KCL buffer/header/prism** の所有/借用連鎖がある。`KCollisionServer*` を別メモリへ `memcpy` したとしても、`+0x10` / `+0x20` / `+0x28` と内部PtrArray要素は元KCLのアドレスを参照する。独立したgeometry snapshotにはならない。[B/I]

### 10.2 以前のholder/ring問題と結びつけた最終的な生存契約 [B/C/I]

共有ringの`KCHitInfo`はKCL header/prism raw pointerを格納する（§8）。`Triangle::fillData` はこれらと `CollisionParts*` をHitInfoへ保存し、その後normal・位置を求める。標準CameraTriangleFilterはさらにActor/model/ditherを参照する（§9）。そのためNative問い合わせの間、単に `CollisionParts` メモリがまだfreeされていないだけでは不十分で、**serverが指すKCL buffer、attributes、Actor状態、matrix、Octree集合、filter引数が一貫した同一更新世代でlive**である必要がある。

所有者寿命を満たす選択肢は、(A) 完全なReader admission/drainおよび元Actor/Octree更新との排他を確立した**短時間の元地形借用**、(B) byte列・header/prism offset・相対/絶対pointer・属性・matrix・動的更新条件を独立再構築したprivate KCL snapshot、のいずれか。後者は単純な`KCollisionServer`コピーでは成立せず、snapshot作成時のsource側同期も必要。元gameの生ポインタをUI/描画workerへ持ち出す設計は引き続き不採用。

**静的解析で確定したこと**は「server自身はKCLの所有コピーではない」。**未証明**は、実行中のActor/StageでそのKCL byte列が最終的にいつどのheapから解放されるか、および別thread deleteとの時間的な排他。現行の観賞用cameraに安全にqueryを接続したという意味ではない。

### 10.3 再確認した代表命令 [B]

```text
84763C 52800A00   allocate 0x50-byte KCollisionServer
847694 97FB9551   BL operator new
84769C 940029D2   BL KCollisionServer ctor
8476AC F9009A77   parts+0x130 = KCollisionServer*
8476B0 940029D9   BL initKCollisionServer
851E2C 9400000C   BL setData
851E48 F9000E75   server+0x18 = ByamlIter*
851E6C F9000A61   server+0x10 = original KCL pointer
851E78 F9001268   server+0x20 = KCL-relative address
851E84 F9001668   server+0x28 = KCL-relative address
851EE0 97FB70D3   inner header pointer buffer setup
851F1C F82A6968   save pointer to data-derived header
```

出力ビット列はSMO 1.0.0の固定NSOについての証拠で、全ゲームバージョン・実時刻を網羅しない。

## 11. 追補：Actor collisionの2つのKCL供給源までbackward slice（2026-11-03）

NSO `main-100`（SHAは前節と同じ）で`CollisionParts::CollisionParts(0x847608)`の2直接callsite `0x8DB59C / 0x8DB6C8` の引数を逆方向へ追い、実シンボルと一致させた。[B]実命令・dynamic symbols、[I]寿命契約。

| 生成入口 | KCLデータ引数x1 | 属性引数x2 |
| --- | --- | --- |
| `al::initActorCollisionWithResource(0x8DB2B4)` | `0x8DB4E0 x0=Resource*, x1=resource path` → `0x8DB4E8 BL 0x9CAD78 al::Resource::tryGetKcl` → `0x8DB4EC mov x24,x0` → `0x8DB590 mov x1,x24` | `0x8DB4F4–0x8DB4FC` で `Resource::tryGetByml(0x9CA8A8)` → `x25` → `0x8DB594 mov x2,x25` |
| `al::initActorCollisionWithFilePtr(0x8DB674)` | 呼出時の`x1`を`0x8DB6B4`で`x25`へ保存し、そのまま`0x8DB6BC mov x1,x25` | 呼出時の`x2`を`0x8DB6B0`で`x24`へ保存し、`0x8DB6C0 mov x2,x24` |

両方が `0x847608` へBLし、そこで新しい`KCollisionServer`を生成するが、実`setData(0x851E5C)`が`server+0x10`に**受け取ったKCL pointerを直接保存**することは§10で確定している。よってActor collisionのKCLは、**(a) Resource APIが返したbyte列か(b) file-pointer callerが渡したbyte列に由来**する。Actor+0x80の`CollisionParts`と、そのserverを保持できても、供給側のResourceまたは任意callerが元byte列をいつ破棄・再利用するか分からない限り、参照安全性を閉じられない。

`Resource::tryGetKcl`の戻りは`Resource`に永続所属する所有バッファと確認したわけではない。API内部はファイル探索・virtual dispatchを含むため、**「Resource*がliveなら戻りKCLも同時にlive」とは断定できない**。一方、`WithFilePtr` はsource memoryを呼出元が指定するので、Scene heapの世代だけで全KCLの寿命を代替できないことが明瞭。

**設計への確定制約**：native borrow方式なら `CollisionParts* / KCollisionServer* / source KCL bytes / source attrs` の4層の参照期間をそれぞれ追い、scene actor updateとの排他も必要。独立snapshot方式では供給元から自前KCL byte列へdeep copyし、全内部offset/pointerを再構築してから利用する。ただし採取中の同期と動的地形の更新を解決することが別の必須条件。いずれの方式も現行の未実装observer cameraが既に安全だという意味ではない。

再現箇所（実textをread-onlyで逆アセンブル）：`0x8DB4E0–0x8DB500`、`0x8DB584–0x8DB5A0`、`0x8DB6B0–0x8DB6D0`、`0x84763C–0x8476B4`、`0x851E68–0x851E84`。KCL供給源の2系統は今回の直接callsiteの範囲で確定したのであって、外部モジュールの全参照者や全リソース解放経路の閉集合証明ではない。

## 12. 未接続のprivate scratch実装（2026-11-03）

§9–11の結論を受け、`ObserverArrowScratch`に512×24 byteの専用entryと観察した
headerの配置を用意した。`Access`は指定holderと一致する場合だけ非blockingで
取得でき、同一scratch上の同時利用・再入を拒否する。各part queryに対応する
`Part`は、holder一致、capacity 512、countがcapacity未満であることを確認し、
失敗すると当該Accessを失敗状態に固定する。`Part`が有効な間だけring pointerを
取得でき、Access終了時にentry内の参照値を消去する。

これは**未接続の部品**でありnative hook、parts列挙、query、描画は行わない。
holderの正当性や寿命、同一holderに別scratchを作らない所有契約、AccessとPartの
寿命、借用したKCL/Actorの同期、pointerをscope外に使わないことは呼出側の責任。
クラス自体はこれらを証明できず、失敗時のゲーム描画の制御も行わない。
外部から得たholderのcount/capacityが安全な時点の値であることも別途必要で、
このガードだけを理由にnative queryを有効化しない。

## 13. 空のprivate keeperを使うnative Arrow query診断（2026-11-03）

既存の`Test private collision camera creation`に、別途構築したprivate
CollisionDirector上でのnative Arrow query診断をまとめた。対象build IDと
`checkStrikeArrow`、PtrArray選択/復元関数、PtrArray keeperのArrow実装のコードを
確認し、keeperのvptrと実dispatch先も検査する。private holderのcountが0、capacityが
512、privateと元のholder・keeper・rootが異なることなどを前提にする。

private keeperへ**要素0個のPtrArray**を設定し、異なる2本のArrowを順にnativeの
`CollisionDirector::checkStrikeArrow`へ渡す。nativeの空keeperはpart処理へ入らず0を
返す想定。終了後はprivate directorのactive keeperを戻し、nativeのinvalidateだけでは
残る一時PtrArray参照も明示的に元のnullへ戻す。scratchの取得、容量チェック、
使用後の値消去もあわせて調べる。結果は`empty arrow=0`が成功、それ以外は拒否・失敗。
途中のselect/query/restoreは個別のdebug文字列で記録する。

**この試験は空配列の経路のみ**。scratchのリングをnative下位計算へ渡しておらず、
実際の地形・KCLや共有ringとの競合、壁判定、描画やTAS非干渉を試すものではない。
private objectの試験中の生存・排他は呼出側の前提で、scene generationの照合は
その保証ではない。YuzuではTASを停止し、通常ステージにとどまって操作する。
ホストのgame-doubleテストとtarget buildは実施するが、それはnative実行の代わりにならない。

Yuzu `d4481cd`では、select、2回のquery、restore、probe終了が順に記録され、
`collision=0; empty arrow=0; clone=0; input=0; camera=0; collider=0; primary unchanged=1; prepared=1`
だった。ユーザーも試験後のゲーム動作を報告。これらは空配列と検査した値に限り、
実地形・壁判定・TAS非干渉を保証しない。

## 14. 独立した三角形のnative判定診断（2026-11-03）

`d4481cd`のYuzu成功を受け、同じprivate collision camera testに
`ObserverSyntheticTriangleProbe`を追加。0x853D20–0x853F18のnative
`KCollisionServer::KCHitArrow`を、ゲーム地形からのborrowをせず呼ぶ。実NSOのこの
関数には他関数へのBL/BLRがなく、server引数を参照せず、与えたprism/header/位置・
法線、RO定数を読み、結果ポインタへ書く。build ID、関数全体のFNV、ROの0.01fを照合。

自前の水平三角形と独立した位置・法線配列を作り、垂直と斜めの命中について
距離比0.5・面判定を要求する。さらに三角形外、離れる方向、裏面からの3つの
不命中を確認し、fixtureが変更されなかったことを各call後に確認する。各段階を
debug logへ記録し、最終`synthetic triangle=0`を成功とする。

これは**単一の三角形に対する下位predicateのテスト**。元のKCL・Octree・shared ring・
filter・ArrowHitInfo・実地形の動的更新・ゲーム描画は使用しない。したがって、この
判定の成功だけで、マリオ追従カメラの壁判定・TAS非干渉・地形参照の寿命が成立
したとは言えない。Yuzuと実機での実行結果はまだない。

Yuzu `c2e9018`では、ユーザーがテストを試した時点でゲームのcameraが未対応の種類
だったため、GUI preflightで要求自体が拒否され、triangle testには到達しなかった。
そこでsynthetic triangleはstage update上でclone preflightより先に実施し、
`Observer synthetic triangle result: status=...`を独立に記録するよう変更した。
cloneの作成と実地形の問い合わせは引き続きそれぞれの条件を満たす必要がある。

Yuzu `4dcf436`では5ケースが全て実行され`Observer synthetic triangle result: status=0`、
同じ操作で空Arrow query、cloneの構築も`0`、`primary unchanged=1`、`prepared=1`だった。
実行条件は1回の観測であり、実stage地形の衝突やTAS全体の再現性は対象外。

## 15. 独立KCLと専用ringを使ったnative query診断（2026-11-03）

さらに自前の三角形1枚・1 leafのKCLデータと専用ringを用意し、
`KCollisionServer::checkArrow`（`0x85357C`）を呼ぶ試験を同じボタンにまとめた。
命中時は返されたprism、件数、ring entryの自前header/prism、位置比0.5とlocationを
照合。不命中とゼロ方向の経路、試験後のring内pointerの消去も確認する。
build ID、下位query・triangle本体、直接helperの先頭とRO定数を照合する。

使うserver、outer model情報、KCL、専用ringはこの診断専用であり、実ゲーム地形を
借りない。構築したKCLのlayoutと結果の期待はホストdoubleで検査したが、native関数の
実行結果はYuzu・実機でまだ未確認。これは元stageへの接続・壁制約・TAS非干渉を
意味せず、失敗しても衝突なしとしてobserver viewを表示してはならない。

Yuzu `37e2b99`ではhit and ring write、outside miss、zero delta、probe returnedが
順に記録され、`Observer synthetic KCL result: status=0`だった。triangleも`status=0`。
同じ操作でのprivate camera生成は、当時のcameraが`UnsupportedCamera`（preflight 9）で
拒否された。これは合成KCLが実stageやcameraの壁制約へ接続された証拠ではない。
