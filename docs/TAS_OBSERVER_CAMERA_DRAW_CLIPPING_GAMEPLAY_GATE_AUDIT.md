# TAS観賞用カメラ — onDrawClippingは描画限定ではなくmovement executor・sensorを変更する

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100` / LunaKit `feature/tas-observer-camera`。**NSO静的解析と固定OdysseyDecompの比較のみ**。ゲーム/実機/Yuzu実行・C++編集なし。

[先行表示がasync actor clippingへ与える影響](TAS_OBSERVER_CAMERA_CULLING_ASYNC_STREAMING_AUDIT.md)の新たな実装候補「遠方アクターを描画専用フラグ`isDrawClipped`で復活させれば、TAS gameplay movementを変更せず表示できるのでは」を検査した。**答えは否**。実際には`onDrawClipping`はクリップ済みactorを**movement executorへ再登録**し、ヒットセンサー・effects等も変更する。[B]

## 1. 証拠と対象

- [B] 本NSOのARM64動的シンボル・逆アセンブル、[D] 固定OdysseyDecomp宣言/ソース、[I] 設計上の結論。**今回アクターが実際に動いたと観測したわけではない**。
- NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1` +16ゼロ。
- text SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。
- OdysseyDecomp commit [`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。
- [LiveActor.cpp L158–205](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/LiveActor.cpp#L158-L205)、[L225–293](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/LiveActor.cpp#L225-L293)、[LiveActorFlag.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/LiveActorFlag.h)、[ActorClippingFunction.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/ActorClippingFunction.h)は宣言あり。`onDrawClipping/offDrawClipping`の内部はNSO命令で検証。
- [ConveyerMapParts.cpp start/endClipped](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/MapObj/ConveyerMapParts.cpp)は、親のクリップ状態に応じて子の`offDrawClipping/onDrawClipping`を呼ぶ実例。

## 2. LiveActorのフラグ定義とmovement gate [B/D]

`LiveActorFlag`は`LiveActor+0x100`にある別オブジェクトを参照。先頭byte:

| flag offset | decomp名 | 内容 |
| --- | --- | --- |
| `+0x00` | `isDead` | 死亡/非生存 |
| `+0x01` | `isClipped` | クリップ対象 |
| `+0x02` | `isClippingInvalid` | clipping判定自体の無効化 |
| `+0x03` | `isDrawClipped` | 描画clip特殊状態。**TAS用simulationを停止するフラグではない** |

`LiveActor::movement` VA`0x90D808` size`0x19C`の先頭:

~~~asm
90d81c: ldr x8,[actor,#0x100] ; LiveActorFlag*
90d820: ldrb w9,[x8]          ; isDead
90d824: cbnz w9,0x90d994      ; dead => return
90d828: ldrb w9,[x8,#0x1]    ; isClipped
90d82c: cbz  w9,0x90d838      ; not clipped => movement continues
90d830: ldrb w8,[x8,#0x3]    ; isDrawClipped
90d834: cbz  w8,0x90d994      ; clipped AND NOT drawClipped => return
90d838: ...                  ; action / model / hit sensor / Nerve / control / collider
~~~

**したがって`isClipped=true`でも`isDrawClipped=true`ならmovement関数の内部処理が継続する**。[B/D] これだけで「描画clipをONにすれば見た目だけでgameplay更新なし」は成立しない。

## 3. onDrawClippingはクリップ中のactorをmovementに再登録 [B]

`al::onDrawClipping(al::LiveActor*)` VA`0x8D7A94`、size`0xA8`:

~~~asm
8d7aa4: ldr x8,[actor,#0x100]
8d7aac: strb w9,[x8,#0x3]     ; isDrawClipped=true
8d7ab4: ldrb w8,[x8,#0x1]    ; isClipped
8d7ab8: cbz  w8,0x8d7b30     ; not currently clipped => return
8d7ac0: bl 0x893a3c        ; **alActorSystemFunction::addToExecutorMovement(actor)**
8d7acc: bl 0x8a75b0        ; HitSensorKeeper::validateBySystem
8d7ad4: bl 0xa61a7c        ; alSensorFunction::updateHitSensorsAll(actor)
...
8d7afc: bl 0x883b8c        ; EffectKeeper::onCalcAndDraw
...
8d7b2c: b  0x808484       ; AudioKeeper::startClipped への条件付きtail B
~~~

**実命令で確認された条件**は`isClipped=true`のときだけ後続処理へ入ること。[B] AudioKeeperの末尾の動作は、メソッド名から「音声を必ず再生させる」等と推定しない。ただし純粋なdraw flag変更**だけではない**ことは確定する。

## 4. offDrawClippingも逆方向にmovementを変更 [B]

`al::offDrawClipping(al::LiveActor*)` VA`0x8D7B3C`、size`0x9C`:

~~~asm
8d7b4c: ldr x8,[actor,#0x100]
8d7b50: strb wzr,[x8,#0x3]  ; isDrawClipped=false
8d7b58: ldrb w8,[x8,#0x1]  ; isClipped
8d7b5c: cbz w8,0x8d7bcc   ; not currently clipped => return
8d7b64: bl 0x893a6c      ; **removeFromExecutorMovement(actor)**
8d7b70: bl 0x8a75f8      ; HitSensorKeeper::invalidateBySystem
...
8d7b98: bl 0x883be0      ; EffectKeeper::offCalcAndDraw
...
8d7bc8: b 0x808494      ; AudioKeeper::endClipped への条件付きtail B
~~~

**単純な表示切替はTAS側のexecutor・sensorと無関係ではない**。flagを元に戻せばすべてのstateが完全復元されるとも断定できない。間に1フレームでも移動が進んだなら物理/神経Nerveなどの時間発展は一般に逆操作で戻らない。[B/I]

### on/offClippingとの関係

`LiveActor::startClipped(0x90DA68)`は`flag+0x01=true`にし、`flag+0x03==false`の経路でmovement executor削除やsensorの無効化を行う。`endClipped(0x90DBB8)`は`flag+0x01=false`で再登録し、effect等を戻す。既存資料は、この通常のカリング解除もgameplay更新集合を変えることを確認済み。

**この資料の追加点**は`onDrawClipping/offDrawClipping`が**「描画限定API」ではなく、通常カリング時のmovement停止gateを変更するための別ルート**であること。

## 5. 例：ConveyerMapPartsは子actorに副作用を伝播 [D/I]

[ConveyerMapParts.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/MapObj/ConveyerMapParts.cpp)で:
- 親`startClipped`: `LiveActor::startClipped`後、子`ConveyerStep`すべてに`offDrawClipping`。
- 親`endClipped`: `LiveActor::endClipped`後、子全体に`onDrawClipping`。
- 親の`exeMove`は子`ConveyerStep`の位置を更新する処理を持つ。

これは**カリング/描画状態の変更が親子のmovementやモデル状態と関連している**実例。[D] ただし当該ステージの具体的なTASズレは未確認。

## 6. 実装上の非干渉境界 [I]

| 方式 | 結論 |
| --- | --- |
| Observer画面に映る遠方actorへ`onDrawClipping`を呼ぶ | **P0不採用**：clip中のactorをmovement executorへ登録しhit sensorsも変更 |
| 描画終了時に`offDrawClipping`で元に戻す | **P0不採用**：その間のmovement・副作用を必ず復元する操作ではない |
| Observerのため`LiveActor::endClipped`を呼ぶ | **P0不採用**：同じくmovement/sensor/effect/音を変更する |
| Model/DrawBufferを別扱いで描画しても、主actorの`isClipped/isDrawClipped`を不変にする | **優先研究候補**。ただし既存のmodel hidden、draw executor、LOD、GPU query、animation updateから表示が欠け得る |
| データ・モデルだけ別で表示するobserver-owned visual proxyを検討 | **未実装・要監査**。モデル寿命、アニメーション、material、resource request、同一TAS負荷まで確認が必要 |

**重要なトレードオフ**: TAS gameplayを不変に保ち、遠方cameraが映す**全アクターを純正と完全同様に表示する**ことは、既存のclipping APIだけでは達成が確認できない。表示を限定するか、main actorの実行フラグを触らないrender-only proxy等の別設計が必要。

## 7. 読み取り専用再現

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)でSHA検証後:

~~~bash
llvm-objdump -d --start-address=0x90d808 --stop-address=0x90d850 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x90da68 --stop-address=0x90db04 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x90dbb8 --stop-address=0x90dc44 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x8d7a94 --stop-address=0x8d7bd8 /tmp/observer-nso-audit/text.o
~~~

ローカルの`/tmp/observer-nso-audit/check_drawclip_gameplay.py`で**text SHAと17命令ワード、6 direct BL edgeを照合してPASS**。最小再現:

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
for a,w in {0x90d828:0x39400509,0x90d830:0x39400d08,
            0x8d7aac:0x39000d09,0x8d7ac0:0x97feefdf,
            0x8d7b50:0x39000d1f,0x8d7b64:0x97feefc2,
            0x90da80:0x39000509,0x90dbcc:0x3900051f}.items():
    assert unpack_from('<I',t,a)[0]==w,hex(a)
print('PASS draw clipping movement flag and executor transfer')
~~~

## 8. 残存P0

1. main actorの`isClipped/isDrawClipped`を不変にしたまま、遠方モデルを描画対象リストへ一時追加できるかを**model draw buffer**とrendererから追う。ゲームplaybackの実行変数は変えない。
2. 遠方actorのモデル/animation情報が存在しない・更新されていない場合に、visual proxyが適切な初期姿勢を構築できるか。
3. 追加GPU draw passで[三重occlusion ring＋全view mask](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md)と別[renderer view slotの容量問題](TAS_OBSERVER_CAMERA_RENDER_SLOT_CAPACITY_NULL_AUDIT.md)を回避できるか。
4. セーフフック・純正drawableリソース・フレーム内同期・TAS状態比較は未証明。**今回もC++は編集していない**。

**限定結論**: `onDrawClipping/offDrawClipping`と`isDrawClipped`を「render only」と呼ぶのは誤り。**movement executorとhit sensor/effectを変えるので、Observerの遠方描画用の非干渉手段として採用しない**。
