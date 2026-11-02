# TAS Observer — 仮想destructorのx0出所からStage直接破棄と別コンポーネント破棄を区別

調査日2026-11-02。対象 `feature/tas-observer-camera`、基準HEAD `be3602e2d3ef20a9962503d19fe6fa66948e5310`、提供1.0.0 `main-100`。ARM64実コードのload/call、レジスタの値出所の対応を9サイトで検証する[再現可能なスクリプト](../scripts/verify_observer_virtual_delete_operand.py)を追加。**ローカルにある提供NSOで9サイト全PASS**、ゲーム改造・Yuzu試験なし。

## 1. Stageへの破棄と判定した3件、別対象と判定した5件

| 呼び出し・条件 | Sceneポインタの導入元／呼出し直前x0 | 結論 |
| --- | --- | --- |
| E3 Sequence destructor `0x50AFF8` | `0x50AFE8 ldr x0,[x19,#0xB0]` | Scene virtual deleting destructor |
| E3 asynchronous delete worker `0x50BB1C` | `0x50BB0C ldr x0,[x19,#0xB0]` | Scene virtual deleting destructor |
| Hakoniwa Sequence destructor `0x50E4AC` | `0x50E49C ldr x0,[x19,#0xB0]` | Scene virtual deleting destructor |
| Hakoniwa delete-state worker `0x5118E4` | `0x5118D4 ldr x0,[x19,#0x20]` — delete-stateが保持したStage Scene | Scene virtual deleting destructor |
| E3 SoftReset `0x50C8F0` | `E3+0x1A8` | Stage+0xB0ではない別コンポーネントのD0 |
| E3 SoftReset `0x50C908` | `E3+0x1B0` | Stage+0xB0ではない別コンポーネントのD0 |
| E3 SoftReset `0x50C920` | `E3+0x1B8` | Stage+0xB0ではない別コンポーネントのD0 |
| E3 exeLoadStage `0x50CE68` | `0x50CE58 ldr x0,[E3+0x1B0]` | Stage+0xB0ではない別コンポーネントのD0 |
| Hakoniwa exeLoadStage `0x50F89C` | `0x50F890 ldr x0,[Hakoniwa+0x1D0]` | Stage+0xB0ではない別コンポーネントのD0 |

表ではStage破棄が4件、別コンポーネントの仮想破棄が5件、計9件を検証。

## 2. 特にE3 exeLoadStageでの誤陽性を除外 [B]

~~~asm
50ce44: ldr x0,[x19,#0xB0]     ; Stage Scene
50ce48: ldr x8,[x0]
50ce4c: ldr x8,[x8,#0x20]     ; Stageのvptr+0x20、**destructorではない**
50ce50: blr x8
50ce54: ldr x8,[x19,#0xB0]   ; Stage Scene -> x8（別途保存）
50ce58: ldr x0,[x19,#0x1B0]  ; x0は別コンポーネントで**上書き**
50ce5c: str x8,[x19,#0x80]
50ce60: ldr x8,[x0]
50ce64: ldr x8,[x8,#0x10]    ; 呼び出すのはx0=E3+0x1B0のD0
50ce68: blr x8
~~~

近傍のStage Scene loadだけを見て`0x50CE68`をStage dtorと数えるのは間違い。Hakoniwa exeLoadStage`0x50F894`も`+0x1D0`の別コンポーネントへD0を呼ぶ。E3 SoftReset`0x50C8F0/0x50C908/0x50C920`も`+0x1A8/+0x1B0/+0x1B8`の各コンポーネントでありStageの直接D0とは異なる。[B]

## 3. カバレッジの境界

この検査は**9件の明示した間接D0らしいcallsiteのx0を局所的に確定**する。大きな.text中には多数の`ldr vptr; ldr method; blr`があり、**全件がStage dtorではない**。型・所有先を同定せず実デストラクタ総数を確定したとは扱わない。未調査の別Scene管理経路・間接呼出し・他モジュールまで網羅するclosed-world proofではない。

現在確定しているStage削除入口は、通常delete-state worker 2、Sequence本体直接破棄 2。G1bはそれぞれの上流入口を診断し、後段Stage D0/D1でreader0・epoch・threadを確認する。Native partsの個別寿命とGPU/TAS非干渉は別契約。
