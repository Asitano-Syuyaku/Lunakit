# TAS観賞用カメラ — CameraParamTransfer登録テーブルと間接callback境界

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。**NSOの静的解析のみ**。ゲーム実行、Yuzu、C++変更はしていない。

## 1. 調査の差分と証拠基準

[研究インデックス](TAS_OBSERVER_CAMERA_RESEARCH_INDEX.md)と[開始情報の生成元](TAS_OBSERVER_CAMERA_STARTINFO_PROVENANCE_AUDIT.md)は`CameraPoseUpdater::trySwitchCamera`の`0x837D64`に`CameraParamTransfer::tryTransferParam`呼出しが存在し、間接callbackが未監査であることを記録している。本書は、その**登録テーブルのレイアウト、名前マッチ条件、callbackの引数、登録が空の挙動、main内の登録呼び出し有無**を実命令により確定する。

- [B] ユーザー提供NSOの実命令・動的シンボル、[D] 固定OdysseyDecompの宣言、[I] 静的事実からの設計推論。
- NSO SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1` + 16ゼロバイト。
- 展開.text VA=0、SHA-256: `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。
- OdysseyDecomp固定コミット [`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。
- [CameraParamTransfer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraParamTransfer.h)は`sizeof=0x10`、`mFunctions`と`mFunctionCount`、`setFuncTable`、`tryTransferParam`、`tryFindTransferFunc`を宣言。`NameToCameraParamTransferFunc`の具体的な定義・登録テーブルの初期値は同宣言のみからは判断しない。
- [CameraPoseUpdater.cpp L142–205](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L142-L205)の`if(currTicket)`がcallback経路を**初回起動では呼ばない**ことに対応。[CameraDirector.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraDirector.h)は外部登録APIを公開している。

## 2. 登録時の状態とAPI [B]

| 動的シンボル | VA / size | 直接確定した意味 |
| --- | --- | --- |
| `CameraParamTransfer::CameraParamTransfer()` | `0x832CFC` / `0xC` | `[this+0x0]=nullptr`、`[this+0x8]=0`に初期化 |
| `CameraParamTransfer::setFuncTable(ptr,count)` | `0x832D08` / `0xC` | `[this+0x0]=x1`、`[this+0x8]=w2`を保存、検証なし |
| `CameraParamTransfer::tryTransferParam(old,new) const` | `0x832D14` / `0xEC` | 前後のposer名が両方一致するtable entryがあればcallback |
| `CameraParamTransfer::tryFindTransferFunc(name1,name2) const` | `0x832E00` / `0xA8` | 同じ照合でcallback pointerを返すが自身では呼ばない |
| `CameraDirector::setCameraParamTransferFuncTable(ptr,count)` | `0x83200C` / `0x8` | `CameraDirector+0x78`のTransfer*をロードし、`0x832D08`へtail branch |

~~~asm
832cfc: str xzr,[x0]        ; table=nullptr
832d00: str wzr,[x0,#0x8] ; count=0
832d08: str x1,[x0]        ; setFuncTable: table
832d0c: str w2,[x0,#0x8] ; setFuncTable: count
83200c: ldr x0,[x0,#0x78]
832010: b 0x832d08      ; CameraDirector public setter
~~~

**契約**: setter本体に`count>=0`、table数・entryサイズ・callbackアドレスの妥当性チェックはない。[B] 引数と生存期間は呼び出す側が維持する必要がある。[I]

## 3. 1エントリは24バイト、2つの名前とcallback [B]

`tryTransferParam`のループ：

~~~asm
832d5c: ldr x8,[x21]            ; Transfer::mFunctions
832d64: cbz x8,0x832dc0        ; empty => false
832d68: ldr w9,[x21,#0x8]      ; count
832d70: b.lt 0x832dc0          ; count<1 => false
832d7c: b 0x832d88
832d80: ldr x8,[x21]           ; next iteration
832d84: add x24,x24,#0x18      ; entry stride 24
832d88: ldr x1,[x8,x24]        ; first name pointer
832d8c: mov x0,x22             ; old poser's name
832d90: bl 0x817a08            ; al::isEqualString
832d94: tbz w0,#0,0x832db0    ; no match => next
832d98: ldr x8,[x21]
832d9c: add x8,x8,x24
832da0: ldr x1,[x8,#0x8]      ; second name pointer
832da4: mov x0,x23             ; new poser's name
832da8: bl 0x817a08
832dac: tbnz w0,#0,0x832ddc   ; both match
832ddc: ldr x8,[x21]
832de0: add x8,x8,x24
832de4: ldr x8,[x8,#0x10]     ; callback pointer
832de8: cbz x8,0x832dc0       ; no callback => false
832dec: mov x0,x20            ; old CameraPoser*
832df0: mov x1,x19            ; new CameraPoser*
832df4: blr x8                 ; **call table callback**
832df8: mov w0,#1             ; method returns true
~~~

`0x832D30–0x832D58`はまず双方のposerのvtable`+0x70`を`blr`し、戻り値の名前を`x22`（旧）と`x23`（新）へ保存。`al::isEqualString`は`0x817A08`の動的シンボル。[B]

テーブル構造の**逆解析されたレイアウト**（正式なC++型定義の再現を主張しない）：

~~~cpp
// 解析用の説明でありLunaKit実装案ではない
struct InferredNameToCameraParamTransferFunc {
    const char* previousPoserName;  // +0x00
    const char* nextPoserName;      // +0x08
    void (*transfer)(CameraPoser* oldPoser, CameraPoser* newPoser); // +0x10
}; // observed stride 0x18
~~~

引数の順は`x0 = oldPoser`、`x1 = newPoser`、`callback(x0,x1)`。**旧poserと新poserの両ポインタを渡すため、間接calleeが旧poserを読むだけなのか、旧・新のいずれに書くのかは未確定**。単に「カメラパラメータ転送」という名前から書き込み方向を断定しない。[B/I]

### find版の差分

`tryFindTransferFunc` (`0x832E00`) も同じ`+0x0/+0x8/+0x10`の24-byte entryを、`al::isEqualString`で二段階照合する。ただし`0x832E98–0x832EA4`で`[entry+0x10]`を**返すだけ**で`blr`しない。無該当ならnull返却。[B]

## 4. 呼び出し経路と限界 [B/D]

- `CameraPoseUpdater::trySwitchCamera`の`0x837D64`が本NSOの`tryTransferParam(0x832D14)`の**直接BL呼び出し元1件**。旧ticketが存在する切替経路だけで起動。[B/D]
- 全.text内の`B/BL`相対分岐を走査したところ、`CameraDirector::setCameraParamTransferFuncTable(0x83200C)`への直接分岐は**0件**、`CameraParamTransfer::setFuncTable(0x832D08)`へは`0x832010`からのtail `B`だけ1件。[B]
- これは**本main内のdirect B/BLから登録を確認できない**という意味。exportされた関数を別NSO/サブモジュール、virtual/間接参照で呼ぶ可能性は排除できない。**「テーブルは常に空」や「callbacksは未使用」と断定しない。** [I]
- コンストラクタはnull/0をセットするため、**登録前**の`tryTransferParam`は`0x832D64`の分岐でfalseを返し、callbackは呼ばない。[B]
- matching entryでも`callback==nullptr`ならfalseを返す。複数matching entryがある場合、最初に一致した**callbackがnull**でもそこでfalseを返し、次のentryを探さない。[B]

## 5. TAS観賞用cloneへの判断 [I]

1. 独立未登録cloneで`CameraStartInfo`の初回デフォルト値を使う経路は[別資料](TAS_OBSERVER_CAMERA_STARTINFO_PROVENANCE_AUDIT.md)の通り、このパラメータ転送を行わない。**転送のために主CameraPoseUpdater::trySwitchCameraを流用しない**。
2. 切替パスではcallbackが**既存poserへのポインタ**を受け取るので、未知の転送テーブルを通すことを読み取り専用とは判定できない。原カメラとcloneの両ポインタの生存期間が必要。
3. 旧poserがTAS用の原オブジェクトだった場合、callbackの効果は少なくともtableの実体/定義を確認するまで安全性未確定。**どちらへ書くかは実登録テーブルのcallbackを個別に逆アセンブルして決める**。
4. 本調査だけで安全な新しい初回カメラ起動方法を認定したわけではない。ViewInfo、CollisionDirector、ターゲット、レールの参照は別ゲート。

## 6. 読み取り専用再現

[NSO再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)に従ってハッシュ検証・展開後、以下を実行：

~~~bash
llvm-objdump -d --start-address=0x832cfc --stop-address=0x832ea8 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x83200c --stop-address=0x832014 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x837d28 --stop-address=0x837d74 /tmp/observer-nso-audit/text.o
~~~

確認コード（.text.binはVA=0）：

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
words={
  0x832cfc:0xf900001f, 0x832d00:0xb900081f,
  0x832d08:0xf9000001, 0x832d0c:0xb9000802,
  0x832d84:0x91006318, 0x832d88:0xf8786901,
  0x832da0:0xf9400501, 0x832de4:0xf9400908,
  0x832df4:0xd63f0100, 0x832df8:0x320003e0,
}
for va,w in words.items(): assert unpack_from('<I',t,va)[0]==w,hex(va)
def target(va):
    w=unpack_from('<I',t,va)[0]
    assert w&0x7c000000==0x14000000
    imm=w&0x3ffffff
    if imm & (1<<25):imm-=1<<26
    return va+4*imm
assert target(0x832010)==0x832d08
assert target(0x837d64)==0x832d14
assert target(0x832d90)==0x817a08
assert target(0x832da8)==0x817a08
print('PASS: transfer table layout, 10 words and 4 B/BL targets')
~~~

### 未解決の確認項目

- main以外（subsdk等）からの登録元と、table実体・callbackアドレスの追跡。
- `al::CameraDirector+0x78`のTransfer*の生成・所有・破棄タイミング。
- callbackが実際に登録されていた場合の**read/write対象**（旧/新poser、sceneInfo、グローバル）および再入性。
- 初回collision・カメラ描画とゲーム本体の状態比較はこの資料の範囲外。

**結論**: 既定の未登録状態ではcallback無しだが、登録済みの状態で`tryTransferParam`は任意の旧/新poserを渡してcallbackを間接実行する。未知のcallbackを経由する切替を観賞用cloneの安全な起動手順とみなさない。
