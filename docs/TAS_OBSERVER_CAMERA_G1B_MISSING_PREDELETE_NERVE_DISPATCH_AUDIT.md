# TAS観賞用カメラ — b8f7a27のYuzuで削除前イベントが出なかった理由（Nerve vtable dispatchの相違）

調査日: 2026-11-02。対象: LunaKit `feature/tas-observer-camera`、調査基準HEAD `b8f7a271541b30eca83cb5bcbb8c668783913f14`、SMO 1.0.0 `main-100`。**提供NSOのSHA-256・展開text/data一致を確認し、ARM64命令・Nerve vtable・最新C++フックを突き合わせた静的調査**。今回のC++機能実装、Yuzu/実機実行は行っていない。

ハッシュ: NSO `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、text `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、data `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。

出典: [B]提供NSO実命令・.data、[C]GitHub最新C++、[Y]既存[診断leaseのYuzu結果](TAS_OBSERVER_CAMERA_DIAGNOSTIC_LEASE.md#yuzu-observation-after-de0ad52)、[I]未実行の修正案。これは**バイナリ上の不一致原因の特定**であり、改修後のゲームで全削除経路が捕捉できるという実証ではない。

## 1. 結論：フック先の実関数は正しいが、実際のNerve dispatchは別entryを呼ぶ [B/C]

b8f7a27の `WindowTASTools.cpp` は6サイトをinstallし、事前Hookを次の場所に設定している:

| trace Event | 現行フック先（直接method） | 純正Nerve::executeがvtableから呼ぶentry |
| --- | --- | --- |
| `HakoniwaPrepare` | **0x5119C4** | **0x511ABC** |
| `HakoniwaDeleteState` | **0x511A60** | **0x511AEC** |
| `E3DeleteState` | 0x50D330 | E3用。今回Hakoniwaの削除workerが観測されたため、E3でなくても異常ではない |
| `DeleteWorkerBegin` | 0x5118C4 | worker hookは今回記録された |

重要なのは、`0x511ABC`が`0x5119C4`を`BL`で呼ぶ**thin wrapperではない**こと。内部に`exePrepare`相当の「base Scene ptrをnullにする」「Nerveを切替える」命令が**複製・インライン展開された独立した関数本体**として存在する。同様に`0x511AEC`は`0x511A60`を呼ばず、`AsyncFunctorThread::start/isFinished`へ自前で進む。[B]

従来の`ObserverSceneTraceSite::check`は0x5119C4/0x511A60の**正しいバイト署名**とhook reachabilityは確認するが、**実際にNerve vtableからdispatchされるかを確認していない**。したがってinstallは成功しても通常のNerve実行ではイベントを採れない。[B/C]

## 2. Nerve::executeへの制御フローは.textと.dataで接続できた [B]

```asm
9595d4: ldr x0,[x0,#0x08]   ; NerveKeeper*
9595dc: b 0x959640
...
959694: ldr x8,[x0]         ; current Nerve->vptr
959698: ldr x8,[x8]         ; vtable slot 0 = Nerve::execute
95969c: mov x1,x19          ; x1 = NerveKeeper*
9596a0: blr x8              ; dispatch
```

この2種類のNerveの実データ:

| .data VA | 内容 | 意味 |
| --- | --- | --- |
| 0x1D97B18 | `0x511ABC` | Prepare Nerve vptrの先頭実関数 |
| 0x1D97B58 | `0x511AEC` | Delete Nerve vptrの先頭実関数 |
| 0x1D97B98 | `0x511B4C` | 別Nerve実行先（`0x5119F0`へtail branch） |

通常実行先の抜粋:

```asm
511abc: ldr x0,[x1]           ; NerveKeeper先頭にあるowner state*
511ac0: ldr x8,[x0,#0x18]     ; state->Sequence*
511ac4: str xzr,[x8,#0x78]   ; Sequenceのbase Scene参照をnull
511ac8: ldrb w8,[x0,#0x31]    ; state flag
...
511adc/511ae8: b 0x959af4    ; changeNerveへtail branch（途中の条件で分岐）

511aec: str x19,[sp,#-0x20]!
511af8: ldr x19,[x1]         ; 同じくstate*
511b00: bl 0x959cc8         ; first-step
511b08: ldr x0,[x19,#0x28] ; state->delete AsyncFunctorThread*
511b0c: bl 0xa2bc4c        ; worker start
511b10: ldr x0,[x19,#0x28]
511b14: bl 0xa2bc84        ; worker isFinished
```

対してHook先の`0x5119C4`は`ldr x8,[x0,#0x18]`から始まり、`0x511A60`は`mov x19,x0`でstateを保持する。**引数ABIも異なる**。Nerve実行に渡る`x0`は`Nerve*`であって`HakoniwaStateDeleteScene*`ではなく、`x1`の`NerveKeeper*`先頭をdereferenceしてstateを得る。[B]

本text内で`0x5119C4`と`0x511A60`を対象にした**直接BLは両方0件**（text全体のB/BL走査ではなくBLのみ）。一方、.data Nerve vtable先頭には上記別entryが格納される。これは「ゲーム中に前者を絶対呼ばない」証明ではないが、**今回の通常Nerve経路が前者を経由する必要がないことの強い証拠**である。[B]

## 3. de0ad52 Yuzu観測との整合 [Y/B/C]

[Y] 記録: session `events=2534 / dropped=0 / suppressed=1806`。最後に残ったdummy release `#2531`は`Active / readers=0`、`#2532`はHakoniwa delete worker entry（`Quiescing / readers=0`）、`#2533`はStageScene deleting destructor（`Quiescing / readers=0`）。最後のdummy reader release→worker entryは約622.768ms、固定猶予ではない。

- **実際に記録されたworkerとdestructor**は、関係する後段hookが実際に通っている証拠。
- **未記録のPrepare/DeleteState**は、前節のNerve vtableがHook先と異なることで十分に説明できる。Hook導入時のコード一致検査は、dispatch先まで保証していなかった。
- `dropped=0`はリングに**試みられた書込の競合損失がない**という意味で、**呼び出されなかったhookを計数できない**。
- `suppressed=1806`はphase非Active後のMovement/Reject等のフィルタ抑制総数。今回の原因を示す根拠ではない。古い前段イベントが128枠で上書きされた可能性も一般論として残るが、今回のdispatch不一致はそれとは独立に静的確定。
- `E3DeleteState`が無いのはHakoniwa workerが実行された今回の経路では**当然あり得る**。E3 hookの正常性はこの一回の観測から判定できない。
- `Active→Quiescing`がworker `#2532`になっていたのは**pre-worker quiesceを今回確認できていない**ことを意味する。pre-worker hookが正しく動けば改善するかは再試験まで保留。

## 4. 次の最小修正（未実装・実行時要再証明） [I]

1. G1bの**Hakoniwa事前診断2サイトだけ**をNerve vtable実entry`0x511ABC`と`0x511AEC`に変更することが第一候補。元の純正method `0x5119C4/0x511A60`をhookしたままでは通常Nerveを捕捉しない。
2. **callback ABIも必ず変更**。両Nerve entryは`(Nerve* x0, NerveKeeper* x1)`として実行され、`state = *(void**)x1`を取得する。現コールバックと同様にそこから`state+0x20`のScene pointer**値のみ**読んで対象照合できる候補。型・vtable・pointerの実環境を検証し、`x0+0x20`をstateと誤認して読まない。
3. site hash/関数サイズの照合対象を`0x511ABC size0x30 digest0xE1D86060AC9E47F2`と`0x511AEC size0x60 digest0x401E99E89452EFB2`へ更新（または両サイトを新規gate）。Nerveの.data vptr値を検証スクリプト/target site checkに追加し、単に正しい関数本体へhookできることと**実dispatchから到達できることを別チェック**する。
4. **native Scene/CollisionParts dereference禁止、dummy leaseのみ**のYuzu再試験で、`HakoniwaPrepare→HakoniwaDeleteState→DeleteWorkerBegin→StageDestructorBegin`の有無・phase/readerCount・thread token・tickを確認。失敗時はG2b native借用を解禁せず、engine destructor内のwait/lockを追加しない。
5. state pointerが一致しなかった場合に限り、hook発火数・非一致数・生値（`[x1]`から得たstate、`state+0x20`のScene pointerの**値だけ**）の別カウンタを入れてフィルタ/epochと切り分ける。現時点でScene値不一致を主因と推定しない。

**補足**：Hook後の`orig`呼出しはNerve ABIとret/preserved registersを保持する必要があり、entry 0x511ABC/0x511AECの先頭2命令がPC-relativeでないことは確認できるが、trampoline修正が安全という結論はまだない。hookによるTASフレームへの負荷・再入は同一測定条件の対照群で比較する。

## 5. 読み取り専用の再現

~~~bash
python scripts/verify_observer_research.py /path/to/main-100
llvm-objdump -d --start-address=0x5119c4 --stop-address=0x511b4c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x9595d4 --stop-address=0x9596a4 /tmp/observer-nso-audit/text.o
~~~

今回`verify_observer_research.py`へ新しく加えたのは、vtable entry 2箇所、直接命令14箇所、2つのNerve functionの全体FNVハッシュの照合。**コード署名だけでなくvtableが示す実entryを確認する**ための静的ガード。実行時保証ではない。

**結論**：今回のYuzu欠落については単なるtrace不足より、**フック先とNerve実dispatch先の不一致**を優先的な原因として確定できる。まずこの2サイトとcallback ABIを修正する最小Codexタスクが合理的。G1bが実証されるまで地形借用・collision/start/renderを解禁しない。
