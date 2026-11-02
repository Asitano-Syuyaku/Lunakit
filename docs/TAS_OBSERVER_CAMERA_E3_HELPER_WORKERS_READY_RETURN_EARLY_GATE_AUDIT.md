# TAS観賞用カメラ — E3の補助worker 2本とStage削除worker、ready/returnの非同値、より早いNerve経路

調査日: **2026-11-02**。対象 Lunakit `feature/tas-observer-camera`、開始HEAD `492e4aceafe4ac8b4fe01b308fa18b8f8d191e79`、添付SMO 1.0.0 `main-100`。実際のNSO（SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`）をLZ4展開し、text `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`／data `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`を照合してARM64命令・.dataポインタから直接検証した。**新しいC++接続、Yuzu/実機、Native地形borrow・queryは行っていない。**

[B]=静的NSO実命令/.data確認、[C]=最新GitHubソース、[Y]=既存資料のYuzu観測、[I]=設計判断・未検証。以前の[E3 workerおよびpre-start gate監査](TAS_OBSERVER_CAMERA_E3_ASYNC_DELETE_PRESTART_GATE_AUDIT.md)は削除worker `E3Sequence+0x1D0`を特定。本資料は**そのworker起動が他workerの完了検査より前であること、E3削除handlerのfalseがworker完了を意味しないこと、事前handlerがどこから呼ばれるか**を追跡する。

## 1. E3には別々のworkerレイヤが存在する [B]

E3生成`0x50B2A4–0x50B364`を追った結果：

| 保存先 | 内容・生成根拠 |
| --- | --- |
| `E3Sequence+0x1C8` | 独立の`AsyncFunctorThread`、`0x50B31C`生成、`0x50B324`格納（従来確認） |
| `E3Sequence+0x1D0` | **Stage削除worker**、`0x50B360`生成、`0x50B364`格納、functor対象`0x50BAFC`（従来確認） |
| **`E3Sequence+0x1E0`** | **40h byte helper object**、`0x50B2A4`確保→`0x50B2B0 BL 0x50A340`構築→`0x50B2B8`格納。helper内部に**別々の2 worker** |

helper `0x50A340`:

~~~asm
50a3e0: bl 0xa2ba90       ; helper worker Aを構築
50a3e8: str x20,[x19,#0x8]
...
50a424: bl 0xa2ba90       ; helper worker Bを構築
50a42c: str x20,[x19,#0x10]
~~~

**+0x1C8、+0x1D0、+0x1E0、helper+0x8、helper+0x10はそれぞれ別の保存先。** helperの2本を`+0x1C8`や削除workerと同一視しない。各helper workerのタスク内容とnative Sceneへの作用範囲は本監査だけでは未確定。[B]

## 2. E3の判定順：delete worker start → helperの2本が終了か → delete worker終了か [B]

E3の削除handler `0x50D330` の実分岐：

~~~asm
50d350: strb wzr,[E3+#0x32a] ; first-step: started=false
50d358: str xzr,[E3+#0x78]  ; base Sceneをnull
50d35c: b 0x50d3e0         ; first-stepはそこでreturn(true)
...
50d368: ldr x8,[E3+#0xb0] ; 所有Scene
50d36c: cbz x8,0x50d3e0   ; NULLなら後述のfalse
50d370: ldr x20,[x8,#0xc0]; Scene関連object
50d374: cbz x20,0x50d398  ; NULLなら後述のfalse
50d37c: bl 0x80c178       ; ゲーム側更新
50d384: bl 0x80c1bc       ; ready
50d388: tbz w0,#0,0x50d3a0
50d390: strb w8,[E3+#0x340] ; ready=true(1)
...
50d3a8: ldrb w8,[E3+#0x32a]
50d3ac: cbnz w8,0x50d3c0
50d3b0: ldr x0,[E3+#0x1d0]
50d3b4: bl 0xa2bc4c       ; **Stage削除workerを先にstart**
50d3bc: strb w8,[E3+#0x32a]
50d3c0: ldr x0,[E3+#0x1e0]
50d3c4: bl 0x50a9d0       ; **helperの2 workerが両方finishedか**
50d3c8: tbz w0,#0,0x50d3dc ; falseならbusy(true)でreturn
50d3cc: ldr x0,[E3+#0x1d0]
50d3d0: bl 0xa2bc84       ; **Stage削除worker finished flagを確認**
50d3d4: eor w8,w0,#1      ; finished=true -> false、未完了ならtrue
~~~

`0x50A9D0`の中身：

~~~asm
50a9e0: ldr x0,[helper+#0x10]
50a9e4: bl 0xa2bc84       ; helper worker B finished?
50a9e8: tbz w0,#0,0x50a9fc
50a9ec: ldr x0,[helper+#0x8]
50a9f8: b 0xa2bc84        ; helper worker A finished? この値を返す
50a9fc: ... mov w0,wzr; ret ; B未完了ならfalse
~~~

**従ってhelper 2本の完了は、Stage削除worker起動を止めるpre-start barrierではない。** helper未完了でも既にworkerが動いている可能性がある。このhelper検査は、E3の次状態へ進むかを判定する段階で働く。[B/I]

同様に`AsyncFunctorThread::isFinished(0xA2BC84)`はworkerの内部完了フラグしか見ないため、**Observerのdummy/native readerCount、Scene所有者間の全同期やparts寿命の保証ではない**。[B/I]

## 3. `E3::deleteHandler`の戻りfalseは「Stage削除済み」ではない [B]

`0x50D330`は戻り値を`w8&1`に整える。少なくとも次の分岐で**false(0)**になる：

| 分岐 | 条件 | falseを返す根拠 |
| --- | --- | --- |
| Sceneなし | `E3+0xB0==0` | `0x50D368`の`ldr x8`と`0x50D36C cbz x8→0x50D3E0`; w8=0 |
| Stage内関連objectなし | `Scene+0xC0==0` | `0x50D374 cbz`→`0x50D398 mov w8,wzr`→return |
| worker完了 | helper 2本完了後に削除workerも`isFinished()==1` | `0x50D3D0`→`0x50D3D4 eor w8,w0,#1`→0 |

逆にfirst-stepは`0x50D354 w8=1`でtrue、内部ready待ちなどでもtrue、helper未完了時もtrue。**戻りfalseは「削除workerを起動し、完了した」と同値ではない。**`0x50D1EC`から`BL 0x50D330`したcallerは`0x50D1F0`でこの値を見て後続処理を分岐する。外側の遷移結果をもって`Scene/CollisionParts`の実寿命を推定しない。[B/I]

特に **E3で`Scene+0xC0`がnullの場合は、HakoniwaのWait Nerveと同じ処理にはならない**。Hakoniwaの`0x511A10`では`Scene+0xC0==null`のfirst-stepにDeleteへ遷移するが、E3`0x50D398`はfalseで外側へ戻る。それぞれ別の状態機械を持つ。[B]

## 4. E3現行G1b hook `0x50D330`はworker起動前だが、Scene側準備処理より後 [B/C]

`0x50D330`のcallerは`0x50D1EC`の直接BL 1か所。caller関数`0x50D13C`はその**手前のfirst-step分岐**で次を実行し得る：

~~~asm
50d16c: ldr x0,[E3+#0xb0]    ; StageScene pointer
50d174: bl 0x9d0f5c        ; ゲーム側Scene関連処理（w1=0）
50d178: ldr x8,[E3+#0xb0]
50d17c: cbz x8,0x50d1e8    ; Stageなしならskip
50d180: ldr x20,[x8,#0xc0]
50d184: cbz x20,0x50d1e8   ; innerなしならskip
50d188: mov x0,x20
50d18c: bl 0x80c130        ; ゲーム側関連object初期化
...
50d1e8: mov x0,E3
50d1ec: bl 0x50d330       ; **現行E3DeleteState hook位置**
~~~

この前段処理は`0x50D330`入口より前に実行可能。したがって**E3の現在のpre-worker hookは「ゲーム側Scene関連処理の開始前」とは同じ境界ではない**。ただし、`0x9D0F5C/0x80C130`がnative `CollisionParts`を個別解放するという証拠は本監査で得ていない。UAFを実証したという意味ではない。[B/I]

さらに`0x50D13C`は**5つのE3 Nerve実entry**から同一関数にtail branchされる：

| E3 Nerve execute vptr slot（.data） | wrapper.text | 接続 |
| --- | --- | --- |
| `0x1D96CE8` | `0x50DE74` | `0x50DE78 B 0x50D13C` |
| `0x1D96D28` | `0x50DE7C` | `0x50DE80 B 0x50D13C` |
| `0x1D96D68` | `0x50DE84` | `0x50DE88 B 0x50D13C` |
| `0x1D96DA8` | `0x50DE8C` | `0x50DE90 B 0x50D13C` |
| `0x1D96DE8` | `0x50DE94` | `0x50DE98 B 0x50D13C` |

どのwrapperも`ldr x0,[x1]`でNerveKeeperのowner E3Sequenceを取り`0x50D13C`へbranch。**G1bの早期value-only trace**ならこの共通関数入口で「Scene関連処理より前のイベント」を観測できる候補になるが、**後続RTTI調査で5つすべてDestroy系と確定**。追跡対象Sceneを照合する早期Quiescing候補は成立し得るが、Yuzuでの順序・他経路・reader検証は別途必要。[B/I] state/Nerve識別とready段階は必ず別途計測・識別してから。

## 4.1 2026-11-02追補：5つの共用NerveはすべてDestroy系と確定

[追加監査](TAS_OBSERVER_CAMERA_E3_DESTROY_NERVE_RTTI_RESOURCE_WORKERS_AUDIT.md)で、5つのvtable実entryのRTTIを逆参照した結果、DestroyToReboot・DestroyToReset・DestroyToMiss・Destroy・DestroyToReloadというすべて削除系と判明した。上の『5つから共有されるため必ず非削除Nerveも混ざる』という**一般的懸念は、この5つに限れば撤回**。0x50D13C入口は**対象Scene値が一致する場合の早期G1b観測・Quiescing候補**に格上げできる。ただし全削除経路／worker起動／reader寿命をこれだけで証明できない。

同調査でhelper+0x08のcallbackが0x50A454（LoadHomeStageResourceThread）、helper+0x10が0x50A618（WolrdResourceThread）と分かった。両者はホームステージ／WorldList資源関連の処理であり、0x50A8F0/0x50A960から完了後の再start経路を持つ。Stage削除workerとの同時実行・共有resource失効はなお別ゲート。

## 5. 次の実装・実験ゲート [I]

- 直近Codex作業の最小範囲は引続き**Hakoniwa Nerve hook誤site 0x5119C4/0x511A60→0x511ABC/0x511AEC＋ABI修正**と、Quiescing後の最初のmovement/rejectの計数。Yuzuでpre-worker停止を検証するまでnative地形借用をしない。
- E3は`0x50D330`の事前フックをいきなり破棄フックへ変える必要はない。**今は現位置でworker前quiesceが観測できるかの診断を先行**。将来native parts借用時には、`0x50D13C`前処理がparts寿命に干渉するかと、最も早く削除を一意に判別できる点を別に調べる。
- 必要なら`0x50D13C`の**value-only早期マーカー**を非blockingで追加するが、Scene ptr dereference・追加native query・デストラクタ待機は禁止。5 NerveはいずれもDestroy系と確認したが、target Scene一致・epoch・初回イベントを照合してから閉鎖を判断する。
- E3`0x50A9D0`の2 worker完了もE3 handler戻りfalseも、**Observer reader=0の代用にしない**。`E3+0x32A`開始flag、`+0x340`ready flag、個別worker完了、Observer phase/countは独立した測定値として記録。
- E3の全破棄経路、個々のparts寿命、gpu/render非干渉は未証明。Stage dtor入口にblocking waitを置かない。

## 6. 再現可能な静的ガード

`scripts/verify_observer_research.py`に本監査の代表ARM64ワードおよび5つのE3 Nerve vptrを追加し、**0x50D13Cへのdirect B/BLが5本、0x50D330へのdirect B/BLが1本、0x50A9D0へのdirect B/BLが1本**であることも全text走査で検査。これらは当該1.0.0バイナリの局所的なcallgraph/byte一致であり、間接callerや全scene lifetimeを証明するものではない。

### 2026-11-02 続報：`Scene+0xC0`とready/stopAllSeの正体

[Audio finalization監査](TAS_OBSERVER_CAMERA_AUDIO_FINALIZE_STOPALLSE_LIFETIME_AUDIT.md)により、E3の`0x50D174 BL 0x9D0F5C`は`al::stopAllSe`、`0x50D18C BL 0x80C130`は`AudioDirector::startFinalizeUnsafeModuleInParallelThread`、`0x50D37C/0x50D384`はそのupdate/finished判定と動的シンボルで確定した。**音声finalize完了とScene/CollisionPartsの生存を同値に扱わない**。0x50D13Cが音声停止より前のG1b観測候補である点は変わらない。
