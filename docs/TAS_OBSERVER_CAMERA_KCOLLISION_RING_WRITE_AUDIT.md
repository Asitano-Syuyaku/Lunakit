# TAS観賞用カメラ — KCollisionServer::checkArrowの固定512件ring buffer書き込み

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。静的解析のみ、**C++変更・ゲーム/Yuzu/実機実行なし**。

[Collision keeper実vtableと固定scratch](TAS_OBSERVER_CAMERA_KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT.md)で、`CollisionParts::checkStrikeArrow(0x848B98)`が`KCollisionServer::checkArrow(0x85357C)`へ固定.data VA`0x1DD9498`を渡すことを確認した。本資料では**callee内の具体的な書き込みオフセット、スロット割当、停止条件、callerへの読み戻し**を追加確定する。

## 1. 出典 [B/D]

- NSO SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID: `3ca12dfaaf9c82da064d1698df79cda1` +16ゼロ。
- 展開text VA=0、SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、data VA`0x1C4E000` SHA-256 `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。
- [OdysseyDecomp固定コミット`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。[CollisionParts.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionParts.h)で`CollisionParts::checkStrikeArrow`を宣言。下流のKCollisionServer実装は**NSO命令と動的シンボル**で検証。
- [B] 保有NSO実命令、[I] 再入性への含意。**実際に複数スレッドが同時使用したと断定しない**。

## 2. callerから固定.data領域を引き渡す [B]

`CollisionParts::checkStrikeArrow` (`0x848B98`) の核心:

~~~asm
848ca0: adrp x22,0x1dd9000
848ca4: add  x22,x22,#0x498  ; x22 = fixed .data VA 0x1DD9498
848ca8: mov  x3,x22          ; KCollisionServer::checkArrow引数3 = ring pointer
...
848d10: stur xzr,[x22,#0x0c] ; ringの+0x0C..+0x13を0にする
848d18: ldr  x0,[x21,#0x130] ; CollisionParts->KCollisionServer*
848d1c: sub  w5,w9,w8        ; 呼出最大数などに影響する第6引数
848d20: bl   0x85357c      ; KCollisionServer::checkArrow
848d24: ldr  w26,[x22,#0x10] ; **ring内の件数**をcallerで読戻す
~~~

動的シンボル`_ZNK2al16KCollisionServer10checkArrowERKN4sead7Vector3IfEES5_PNS1_15FixedRingBufferINS_9KCHitInfoELi512EEEPjj`により、第4引数は`sead::FixedRingBuffer<al::KCHitInfo,512>*`と同定できる。`x0`はKCollisionServer、`x1/x2`は2つのVector3参照、`x3`はring、`x4`はオプションの`unsigned*`、`w5`は上限整数。[B]

**固定scratch自体がposer/Director/keeper単位で分離されていない**点が重要。NSOの.data内の同一アドレスに固定される。[B]

## 3. calleeが件数と要素配列を直接変更する [B]

`KCollisionServer::checkArrow` VA `0x85357C` size `0x738`。`x3`が指すringを`0x8535B0`で`[sp+0x58]`へ保存。

`0x8539E4`／`0x853B28`の`BL 0x853D20`は動的シンボル上`KCollisionServer::KCHitArrow`であり、各候補prismとの衝突判定を行う。[B] 成功時には`0x8539F0`以降で要素の格納を開始する:

~~~asm
8539f4: ldr  w9,[x8,#0x10]       ; ring->count
8539f8: ldr  x8,[x8,#0x8]        ; ring management word (capacity/wrap)
8539fc: cmp  w9,w8               ; count vs capacity
853a00: b.ge 0x853a48           ; capacity以上なら格納を迂回
...
853a20: ldr  x9,[x12]           ; ringのバッファ先頭
853a24: str  w11,[x12,#0x10]   ; **ring->count = count+1**
853a28: mov  w10,#0x18         ; **entry stride 24 bytes**
853a2c: smaddl x8,w8,w10,x9    ; buffer[index] のアドレス
853a30: ldr  x9,[sp,#0x78]     ; collision value
853a34: str  x9,[x8,#0x10]     ; **entry+0x10を更新**
853a38: ldr  x9,[sp,#0x70]
853a3c: str  x9,[x8,#0x8]      ; **entry+0x08を更新**
853a40: ldr  x9,[sp,#0x68]
853a44: str  x9,[x8]          ; **entry+0x00を更新**
~~~

またoptional `x4`が非nullなら`0x853A88`または`0x853C70`で`*outCount`へ更新。ring自体には`0x853A24`のcount書込、`0x853A34–0x853A44`の3フィールド書込がある。

**重要な区別**:
- `ring+0x10`は直接更新されるcount。[B]
- `ring+0x08`全64bitが単なるcapacityとは限らず、`0x853A04–0x853A1C`で上位32bitを取る処理がある。リングの開始位置・長さのbitfieldを含む構造として扱い、正式な構造体定義をここで断定しない。
- 書き込み先要素は1件`0x18` byte。内容を`KCHitInfo`の厳密な3メンバー名とは断定しない。
- ring初期状態の`[0x1DD9498]=0x1DD94B0`、`[+8]=0x200`は固定.dataからの実読取りであり、後者の低位512が宣言のテンプレート容量`512`と整合する。[B]
- `0x853A48`は満杯の際のentry格納をskipするが、まだ関数内部で他の選択・count出力があり得るため「満杯で無条件return」とは言わない。

## 4. callerは件数を読みHitInfo生成に利用 [B]

calleeから戻った`CollisionParts::checkStrikeArrow`は、`0x848D24`で固定ring`+0x10`を読んで`w26`に保持。その後`0x848D2C`は`count==0`なら結果処理を迂回。`0x848D34`以降、Directorから渡されたArrowHitResultBuffer*へ新しいhitを構築する処理が続く。この時点でも固定ring内容を使うので、**同じringへの別問い合わせが入れ子で走る場合は読み出す結果が書き換わり得る**。[B/I]

他方、同じスレッドで一回ずつ問い合わせ、結果を使い終わってから次を呼ぶだけなら、同じscratchの再利用自体は純正実装の通常手順と整合する。**「静的scratchがある＝必ずTAS非同期化する」は誤り**。[I]

## 5. 再入性・非同期の評価 [B/I]

`KCollisionServer::checkArrow`の本体は主に`KCHitArrow(0x853D20)`への直接BL、構造体read/write、計算ループ。**本関数内にmutex lock / unlockへの直接BLを確認していない**が、すべての間接calleeや呼び出し上流の同期契約が未解明のため、**無ロックの競合が現実に起きるとの断定も不可**。

実装上の条件:
1. 追加observer衝突を**純正フレーム処理や描画処理と同時・再入**させない保証が必要。
2. `CollisionDirector+0x08/+0x20/+0x28/+0x30`の共有状態と、固定.data ringの**全使用区間**を評価する必要がある（[keeper dispatch監査](TAS_OBSERVER_CAMERA_KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT.md)、[ArrowHitInfo結果寿命監査](TAS_OBSERVER_CAMERA_ARROW_HIT_RESULT_LIFETIME_AUDIT.md)）。
3. `0x848D10`でcallerがring一部をzeroした直後から`0x848D24`で件数を読み、残りhitを処理するまでが最低限の影響区間。具体的なアクセス範囲は`0x848B98–0x848F80`の後半も必要。
4. KCollisionServer内部のring scratch問題と、[先行カメラによるactor clipping非干渉問題](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)は**それぞれ別々のP0**。カメラcloneの同一性はどちらか一方だけ解決しても証明できない。

## 6. 再現可能な命令検査

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)でバイナリSHA・3セグメントを確認後：

~~~bash
llvm-objdump -d --start-address=0x848c90 --stop-address=0x848d60 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x85357c --stop-address=0x853c90 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x853d20 --stop-address=0x853f18 /tmp/observer-nso-audit/text.o
~~~

抜粋の実ワード検査:

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
words={0x848D10:0xF800C2DF,0x848D24:0xB94012DA,
       0x8535B0:0xF9002FE3,0x853A24:0xB900118B,
       0x853A34:0xF9000909,0x853A3C:0xF9000509,
       0x853A44:0xF9000109,0x853A88:0xB9000109,
       0x853C70:0xB9000109}
for va,w in words.items():
    assert unpack_from('<I',t,va)[0]==w,hex(va)
print('PASS fixed ring writes')
~~~

上記9命令は[非同期・カリング監査](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)に付随したローカル統合検査`check_async_clipping.py`でも一致している。

## 7. 継続ゲート

- **P0**: 固定ringの`KCHitInfo`から最終`ArrowHitResultBuffer`へ変換する`CollisionParts::checkStrikeArrow`後半全write setと、共有Director側の再利用時系列。
- **P0**: 追加observer queryの実呼出しを想定したとき、同時/再入呼出しが起きない**engine schedule / thread**の根拠。現状は実装しない。
- **P0**: actor clippingの非干渉を優先し、Camera/SceneCameraInfoの参照先を描画時のみ切り替える設計の可否を静的検証する。
- **P1**: gameplay/async/resource/drawを合わせたTAS比較はユーザー明示ゲート以降。

**結論**: `KCollisionServer::checkArrow`は**固定.data ringの件数と24-byte要素を実際に書き換える**。専用cloneのColliderやDirectorだけを独立化しても、同一NSOコードを通る限りこの共通ringには依存する。一方、非同期競合の**発生**は静的解析のみで立証できない。
