# TAS観賞用カメラ — 衝突配列の状態遷移とBYMLフラグの逆解析

調査日 2026-11-01。実ゲームへ変更なし。対象は保有 `main-100`（NSO0 / build ID `3ca12dfaaf9c82da064d1698df79cda1`）のみ。全体ハッシュと再現手順は[検証手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)を参照。

**本資料は[前の副作用監査](TAS_OBSERVER_CAMERA_SIDE_EFFECT_AUDIT.md)の「無条件の復元ではない」を分岐単位で精密化するもの。**

## 1. `+0x48D`の正体は`IsInvalidSearchCollisionParts` [B]

`CameraPoserFollowLimit::loadParam`（`0x0C7934`、サイズ`0x54C`）内の`0x0C79F0–0x0C7A20`を確認：

```asm
c79f0: add  x21, x19, #0x215       ; FollowLimit::parameter flag
c79f4: adrp x2, 0x1824000
c79f8: add  x2, x2, #0x330        ; 0x01824330
c79fc: mov  x0, x21
c7a00: mov  x1, x20
c7a04: bl   0xa2f10c               ; al::tryGetByamlBool
c7a08: tbz  w0, #0, 0xc7a20       ; key absent => bypass
c7a0c: ldrb w8, [x21]
c7a10: cbz  w8, 0xc7a20           ; value false => bypass
c7a14: ldr  x8, [x19, #0x190]     ; FollowLimit's derived Collider
c7a18: mov  w9, #1
c7a1c: strb w9, [x8, #0x48d]      ; Collider flag
```

このときNSOの`.rodata` VA `0x01824330` のnull終端文字列は **`IsInvalidSearchCollisionParts`**。単なる数値の推定ではなく、バイナリ内のパラメータキーが根拠。呼出し先 `0xA2F10C` の動的シンボルは `al::tryGetByamlBool(bool*, const ByamlIter&, const char*)`。

- Colliderコンストラクタ`0x97222C strh wzr,[x19,#0x48C]`は`+0x48C`および`+0x48D`を両方ゼロ初期化。[B]
- 上記のBYML値が真の場合だけ`+0x48D=1`になる。`CameraArrowCollider::update`は`+0x48D`を読むが、自身では変更していない。[B]
- したがって、`+0x48D=1`は**意図的にCollisionParts検索を無効化するカメラパラメータ**と解釈できる。ただし別の衝突処理の全停止を意味するわけではない。[B/推定]

OdysseyDecompの[CameraPoserFollowLimit.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/src/Camera/CameraPoserFollowLimit.h)は宣言のみで、この`loadParam`の本体は提供NSOから直接確認した。

## 2. `CameraArrowCollider::update` の3経路 [B]

関数`0x972470`、`+0x48D`に関する分岐：

```asm
972b40: ldrb w8, [x19, #0x48d]
972b44: cbz  w8, 0x972b50
972b48: mov  x21, xzr
972b4c: b    0x972d98           ; 重要：search/初回validateも飛ばす

972d7c: bl   0x84daf0           ; alCollisionUtil::searchCollisionParts
972d84: bl   0x84db8c           ; alCollisionUtil::getCollisionPartsPtrArray
972d88: mov  x21, x0
972d94: bl   0x84db44           ; alCollisionUtil::validateCollisionPartsPtrArray
972d9c: bl   0x9595d4           ; NerveExecutor::updateNerve
972da0: ldrb w8, [x19, #0x48d]
972da4: cbnz w8, 0x972dc0
972dac: cbz  x21, 0x972dbc
972db4: bl   0x84db44           ; non-null result => validate again
972dbc: bl   0x84db70           ; null result => invalidate
```

| 条件 | 衝突配列操作 | 関数末尾の分岐 |
| --- | --- | --- |
| `IsInvalidSearchCollisionParts=1` | `0x972D7C–0x972D94`の`search/get/validate`をスキップ | `updateNerve`後、`0x972DA4`から終了。**この経路からはDirectorを書かない** |
| フラグ0、検索結果配列非null | `search`→`get`→`validate`、その後もう一度`validate(result)` | **必ずしもbaselineの`invalidate`へ戻さない** |
| フラグ0、検索結果配列null | `search`→`get`→`validate`、最後に`invalidate` | Directorをbaselineポインタへ戻す |

**注意**：上の3経路は`0x972B40`以降に到達した場合の分岐。関数冒頭にはゼロ長・無効な上方向などで終了する早期分岐もあるので、全呼び出しが必ずこの3経路のいずれかで共有状態を更新するとは言わない。

## 3. 共有 `CollisionDirector` 自身の実装 [B]

`alCollisionUtil`のラッパーは`IUseCollision::getCollisionDirector`を仮想呼出ししてから、次の`CollisionDirector`本体を呼ぶ。

```asm
8475c8: ldr x8, [x0, #0x18]       ; director->pool
8475cc: str x1, [x8, #0x08]       ; pool->selectedParts = input
8475d0: ldr x8, [x0, #0x18]
8475d4: str x8, [x0, #0x08]       ; director->activeContext = pool
8475d8: ret

8475dc: ldr x8, [x0, #0x10]       ; director->baseContext
8475e0: str x8, [x0, #0x08]       ; director->activeContext = baseContext
8475e4: ret
```

`CollisionDirector::getCollisionPartsPtrArray`（`0x8475E8`）も直接調査した：

```asm
8475e8: ldp x8, x9, [x0, #0x08]  ; activeContext, baseContext
8475ec: cmp x8, x9
8475f0: b.eq 0x847600
8475f4: ldr x8, [x0, #0x18]      ; pool
8475f8: ldr x0, [x8, #0x08]      ; pool->selectedParts
8475fc: ret
847600: mov x0, xzr
847604: ret
```

これで**validateは二箇所のポインタを書き換え、invalidateはactiveContextだけをbaseContextへ戻す**ことが明確になった。特に`pool->selectedParts`自体はinvalidateではゼロクリアされない（ただしactiveContextがbaseContextなら`get...`はnullを返す）。

一般的なクエリの「一時的な書き換え」ではなく、Director内の選択状態を切り替えるAPIであることに注意。**cloneの衝突判定がTASと同じDirectorを使う場合、Nerve更新などの間に別の衝突クエリがこの状態を参照する危険性はまだ未検証**。

## 4. Codex用の高速再検証

[再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)で展開した`text.bin`と`rodata.bin`がある前提：

```python
from pathlib import Path
import struct

text = Path("/tmp/observer-nso-audit/text.bin").read_bytes()
ro = Path("/tmp/observer-nso-audit/rodata.bin").read_bytes()

# key VA 0x01824330 - rodata base 0x00BF2000
o = 0x01824330 - 0x00BF2000
assert ro[o:ro.index(b"\0", o)] == b"IsInvalidSearchCollisionParts"

# AArch64 STRB unsigned-offset encoding for +0x48D.
# Scan entire text for direct byte loads/stores with that offset.
refs=[]
for va in range(0, len(text)//4*4, 4):
    insn = struct.unpack_from("<I", text, va)[0]
    op = insn & 0xFFC00000
    if op in (0x39000000, 0x39400000) and (insn >> 10) & 0xFFF == 0x48D:
        refs.append((va, "STRB" if op == 0x39000000 else "LDRB"))
assert refs == [(0x0C7A1C, "STRB"), (0x972B40, "LDRB"),
                (0x972DA0, "LDRB")], refs
print("PASS: BYML flag, one direct STRB and two direct LDRB xrefs")
```

この探索で拾うのは`unsigned immediate`形式の`LDRB/STRB`だけ。レジスタ間接、別命令幅のストア、その他のポインタからの更新は**探索対象外**。従って「このフラグの書込箇所がゲーム全体に1箇所しか存在しない」との一般化はしない。

## 5. 実装の判断条件

- BYMLで無効化された場合も、「純正カメラの衝突がない」と決めつけない。地形への初回チェック、移動制限など別機構がある。
- 観賞用だけの都合で`IsInvalidSearchCollisionParts`の値を変更してはならない。ゲーム純正のステージ設定から読み込むことが目的。
- フラグ0のとき共有Directorの選択状態が変わるため、ゲーム更新スレッド／frame内順序と、cloneに与えられるCollisionDirectorの所有・復元方法を調査する。
- 実ゲームの書き込み監視、TAS同一フレーム比較、カリングとの整合性が終わるまでは、**安全にcloneを更新できると判定しない**。
