# TAS観賞用カメラ — CameraArrowColliderの4補助オフセット生成・skip分岐・G2a取得位置の追加監査

調査: 2026-11-02。対象LunaKit `feature/tas-observer-camera`、読取時HEAD `1748e9168f66bad862eb4afff75e7bf826f84c43`、SMO 1.0.0 `main-100`。**添付NSOの展開.textを実際にAArch64逆アセンブルした静的結果のみ**。C++機能実装・Yuzu・実機・native衝突照会は行っていない。下記は既存[候補検索と一時keeper監査](TAS_OBSERVER_CAMERA_NATIVE_CANDIDATE_SWEEP_KEEPER_SCOPE_AUDIT.md)の、特に未確定だった「+0x480の4点の生成・所有・更新時刻」を補完する。

根拠の区別: [B]＝本NSOの命令で直接確認、[C]＝現LunaKit研究仕様、[I]＝実行未検証の設計含意。NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、展開.text SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。不一致バイナリでは全オフセットを無効扱いとする。

## 1. 新規確定：4つの補助点は固定定数ではなくcolliderインスタンス専用の48B領域に生成される [B]

`CameraArrowCollider::CameraArrowCollider(0x97215C)`の内部:

```asm
972214: str xzr,[x19,#0x480]       ; 初期はnull
972234: mov w0,#0x30              ; 48 bytes = 4 * Vec3f(12)
972238: bl 0x72cc38               ; heap allocation
97223c: str x0,[x19,#0x480]       ; this+0x480へ格納
972240..97226c: ...              ; 0x00..0x2fをゼロ初期化
```

よって、`this+0x480`は静的定数のアドレスではなく**コンストラクタ時に確保された4×12Bの配列ポインタ**。呼び出し側のCamera/Stageと無関係に長期保持してよいポインタという意味ではない。解放・StageHeapとの具体的な所有関係は本監査の範囲外。[B/I]

`CameraArrowCollider::update(0x972470)`では、まず入力座標を`this+0x440`（A）、`this+0x44C`（B）へコピーし、A-B、方向ベクトル`+0x464`と`+0x470`等を構築する。その後、**同じ関数の中で**`this+0x480`の全4要素を書換える。[B]

| offset | native store位置 | 概要 |
| --- | --- | --- |
| 0x00..0x0B | `0x972654/0x972658` | 動的に生成したoffset 0を記録 |
| 0x0C..0x17 | `0x9726A8/0x9726AC` | offset 1 |
| 0x18..0x23 | `0x9726FC/0x972700` | offset 2 |
| 0x24..0x2F | `0x972750/0x972754` | offset 3 |

さらに`0x972798–0x972A40`で各offsetのノルムを求め、ゼロ除算を避ける分岐のもとで**配列内のoffset成分自体を再スケールして書戻す**（例：`0x9727E0 fdiv`→`0x9727F0 stp`、`0x97286C fadd`→`0x972880 stp`）。この再スケール後の配列を`0x972BC8–0x972D40`が読み、検索球の最大距離を計算する。[B]

**実装含意** [I]: A/Bだけや「固定の4つのオフセット」からobserver側で検索球を組み立てる案は純正一致を保証しない。observerが自分で同じ計算を再現する場合も、正規化・float演算・特殊値分岐と更新時系列を一致させる必要がある。**最初のG2aではnativeで確定した検索球の値を直接記録する方が最小**。

## 2. 新規確定：updateの「早期終了」と「検索skip」は別経路 [B]

```asm
9724fc: tbz  w0,#0,0x972dc0      ; 条件を満たさなければ後続全体をskip
972514: tbnz w0,#0,0x972dc0      ; もう1つの条件による早期終了
 ...                              ; 4点作成/正規化、4個の内部リストの初期化
972b40: ldrb w8,[this,#0x48d]
972b44: cbz  w8,0x972b50         ; 通常の候補収集へ
972b48: mov  x21,xzr
972b4c: b    0x972d98           ; **候補検索をskipしてNerve処理へ**
972b58: str  wzr,[this,#0x20]    ; skipしない場合にのみcandidate count=0
 ...
972d7c: bl   0x84daf0           ; native候補検索
972d94: bl   0x84db44           ; 一時PtrArrayをvalidate
972d98: mov  x0,this
972d9c: bl   0x9595d4           ; Nerve実行/更新側
972da0: ldrb w8,[this,#0x48d]   ; **再びskipフラグを見る**
972da4: cbnz w8,0x972dc0       ; 非zeroなら元keeper復元をskip
972db4: bl   0x84db44           ; 旧PtrArrayを再validate
972dbc: bl   0x84db70           ; 旧がなければbaseに戻す
```

`+0x48D`が関数後半で立っている場合の帰結:

- **入口からskip=true**：`+0x480`の4offset生成等を経たあとで`0x972D98`へ進む。候補検索も`this+0x20`の件数resetも実施しない。しかし`0x9595D4`のNerve側を実行する。**検索しない≠update全体が無作用**。[B]
- **早期終了**：`0x9724FC`/ `0x972514`から`0x972DC0`へ行く場合は、その後の補助点生成・candidate探索・Nerveの処理も実行しない。[B]
- **同一呼び出し中にskip flagがfalse→trueへ変化する場合**：nativeは一時PtrArrayを有効化した後、後段の再読で元keeperへの復元をskipする制御経路を持つ。[B] **実際にNerveがこのフラグを変えるか、意図的にkeeperを維持する仕様かは未証明**。この条件は追加監査対象であり、直ちに不具合・レースと断定しない。[I]

なお`0xC7A1C`の`strb w9,[x8,#0x48d]`という設定系の直接storeも確認したが、全間接書き込みや他NSOを網羅していない。現段階で「フラグはupdate中に絶対に変わらない」とはしない。[B/I]

## 3. G2aの最小観測点を具体化 [B/I]

nativeの検索直前`0x972D7C`は次のレジスタを備える:

- `x0=this+0x10`：`IUseCollision*`（**read-only診断でこれを公開・後でdereferenceしない**）。
- `x1=sp+0x20`：スタック上の**検索球中心float3**。
- `s0`：4補助点を反映した**検索半径float32**。
- `x2=sp`：スタック上のcallback情報、`x3=静的camera collision context+8`（`0x9725B4/0x9725B8`で`x21=0x2476DB0`をADRP+ADDで構築し、`0x972D64`で`x3=x21+8`）。**これはthisのフィールドではなく静的領域のポインタ**。本段階でその領域を変更・再初期化しない。

`0x84DAF0`は`x1/x2/x3`と`s0`を保存してvirtual `getCollisionDirector`経由で`0x84758C`へ委譲、後者は`[sp]`に中心/フィルタ、`[sp+0x18]`に半径を設定したうえでbase keeperのsearchを呼ぶ（`0x84DB14/0x84DB38/0x84DB40`、`0x847598/0x8475A0/0x8475A4`）。[B]

**G2aはG1bを通過した後に**、この呼出し直前の`center3`と`radius`の**float32生ビット（各4B）**、stage epoch、frame/thread tokenを固定長traceへコピーするのが最小。少なくともnative検索関数に**到達したフレーム/呼出し**だけで値を比較し、入口skip・早期終了では「検索呼出しなし」を明示する。[I]

追記：`0x972D80`以降で候補countを観測する場合、`0x972D98`のNerve処理や他threadの実行を区別し、値の寿命とhookのABI・保存すべきFP/整数レジスタを確認する。値のみのtraceであってもhookの時間負荷がゲーム進行を変え得るため、**同じtrace負荷のOFF対照群**を用いる。まだhook/C++変更はしない。

この方法では**observerによる新規Octree検索やKCollision queryを一切増やさず**、nativeカメラが既に算出した数値だけを記録する。一方、`0x972D7C`へ実際に到達するStage/フレーム、その呼出しのthread/時間、計測hookの安全な配置は未検証。観測した検索球が安全なborrow permissionを与えるわけではない。

## 4. 次段階の位置づけ

1. **G1b先行**：geometryに触らないreader/phase計測でdelete-worker/E3前停止を観測。destructorでwaitを追加しない。
2. **G2-PhaseTrace→G2a**：CameraDirector/CollisionDirector phaseと`0x972D7C`で検索球float bitsだけ収集。skip・早期終了と区別。
3. **G2b以降は保留**：Octree/CollisionParts借用・Callback候補収集は、同一更新世代・個別parts寿命・Stage quiesce確認後。native比較は先頭128件・順序・重複・overflowを含む。
4. 共有`KCollision`固定ring（球/矢印/プレイヤー球/円盤）やGPU occlusion→CPU feedbackは**未解決P0のまま**。候補球の値一致や短命の4offset配列を見つけたことからnative query/start/renderを解禁しない。

## 5. 再現（read-only）

```bash
# NSOの展開は scripts/verify_observer_research.py のSHA/segment手順による
llvm-objdump -d --start-address=0x97215c --stop-address=0x972274 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x972470 --stop-address=0x972b50 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x972b40 --stop-address=0x972dc0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84daf0 --stop-address=0x84db44 /tmp/observer-nso-audit/text.o
```

実NSO展開.text（VA=0）に対する追加命令ワード:

```python
from pathlib import Path
from struct import unpack_from
from hashlib import sha256
text = Path("/tmp/observer-nso-audit/text.bin").read_bytes()
assert sha256(text).hexdigest() == "ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"
for addr, word in {
    0x972214: 0xF902427F, 0x972234: 0x321C07E0,
    0x972238: 0x97F6EA80, 0x97223C: 0xF9024260,
    0x9724FC: 0x36004620, 0x972514: 0x37004560,
    0x972654: 0x2D000D02, 0x9726A8: 0x2D018901,
    0x9726FC: 0x2D030901, 0x972750: 0x2D048901,
    0x9727E0: 0x1E201920, 0x9727F0: 0x2D048A81,
    0x97286C: 0x1E282921, 0x972880: 0x2D000A81,
    0x972B40: 0x39523668, 0x972B4C: 0x14000093,
    0x972B58: 0xB8020E9F, 0x972D7C: 0x97FB6B5D,
    0x972D94: 0x97FB6B6C, 0x972DA0: 0x39523668,
    0x972DA4: 0x350000E8, 0x972DB4: 0x97FB6B64,
    0xC7A1C: 0x39123509,
}.items():
    assert unpack_from("<I", text, addr)[0] == word, hex(addr)
print("PASS: 4 offset storage / update control flow / G2a call boundary")
```

**結論**：4補助点の所有と更新が静的に絞れ、G2aは幾何計算の再実装より`0x972D7C`でnative結果の数値観測を先に行うのが妥当。これは既存のG1b→PhaseTrace→G2a→G2b順序を変更せず、純正一致検証のノイズ源（オフセット計算の世代・skip分岐）を減らす成果である。