# TAS観賞用カメラ — HakoniwaSequenceから削除state Nerveへの登録・実行橋渡しと中間待機状態

調査: 2026-11-02、LunaKit `feature/tas-observer-camera` HEAD `11bd7db61b7a75347f2964ce4ceacdd3daf3fc4c` を基準とし、保有SMO 1.0.0 `main-100` を実際にLZ4展開してARM64・.dataを照合した。NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、.text SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、.data SHA-256 `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。**静的調査のみ：C++実装・Yuzu・実機・native地形問い合わせは今回実施しない。**

[B]=当該NSO実命令/.data、[C]=GitHub現行C++、[Y]=既存Yuzu記録、[I]=未検証の設計推論。[前回のNerve owner/別オブジェクト監査](TAS_OBSERVER_CAMERA_G1B_NERVE_OWNER_PENDING_SCENE_AUDIT.md)に残した「削除stateの呼出元を追う」課題を解消するための追加解析。前回の`Sequence+0x408`と削除state`+0xF0`が異なるという訂正は維持する。

## 1. 新しく確認した実際の橋渡し [B]

削除stateは`HakoniwaSequence+0xF0`に単に保管されるだけではない。**Sequence本体のNerve選択表へ同じ削除stateが複数エントリ登録される**。

~~~asm
50eb98: orr w0,wzr,#0x40          ; 64B delete state
50ebac: bl 0x5117ec               ; HakoniwaStateDeleteScene constructor
50ebb4: str x23,[x19,#0xf0]
...
50ed2c: ldr x1,[x19,#0xf0]        ; state*
50ed34: add x2,x25,#0x38         ; Sequence Nerve key
50ed40: bl 0x95b148              ; state登録
50ed44: ldr x1,[x19,#0xf0]        ; same state*
50ed4c: add x2,x25,#0x40         ; 次のSequence Nerve
50ed58: bl 0x95b1a8              ; state登録
50ed5c..50ee00: same +0xf0 stateを他のNerveへ登録
~~~

`0x95B148/0x95B1A8`はSequenceのvirtual getterからNerveKeeper内の登録表を得て、`0x959940`に渡す。`0x959940`は1件0x18 byteの`{state*, Nerve-key, label}`を登録し、件数を増やす。[B] ヘッダー上の厳密な型名をこの実命令だけで断定しない。

.dataで登録したSequence Nerve keyと実executeを接続：

| key/関数 | .data内容 |
| --- | --- |
| `0x1D97808`（`x25+0x38`） | `0x1D97288` → `0x510D7C` |
| `0x1D97810`（`x25+0x40`） | `0x1D972C8` → `0x510D84` |

`0x510D7C/0x510D84`は`ldr x0,[x1]`から`0x5101BC`へtail branchする独立したSequence側Nerve execute。`0x5101BC`は特定のfirst-step/状態条件の下で`0x510330 BL 0x95B1F0`へ到達する。[B] 全登録Nerveが全フレームで`0x95B1F0`を呼ぶとは主張しない。

`0x95B1F0`の下流：

~~~asm
95b1f0:  ...                     ; Sequence* x0
95b1f8:  ldr x8,[x0]
95b1fc:  ldr x8,[x8]
95b200:  blr x8                  ; Sequence virtual getter
95b204:  ldr x0,[x0,#0x20]      ; registered-state holder
95b20c:  b 0x959968
959968:  ldr x8,[x0,#0x10]      ; currently selected entry
95996c:  cbz x8,0x959980       ; state未選択ならfalse
959970:  ldr x0,[x8]           ; selected state*
959974:  ldr x8,[x0]
959978:  ldr x1,[x8,#0x30]     ; state virtual update
95997c:  br x1
~~~

削除stateのvptrは`.data 0x1E54E00→0x1D97A78`から生成され、実vptr`0x1D97A88+0x30=0x1D97AB8`には**`0x9597D4`**が入る。

~~~asm
9597d4: ...                      ; state virtual update
9597e4: bl 0x9595d4             ; NerveExecutor::updateNerve(state)
          ...
959694..9596a0: active state Nerveのvptr先頭をBLR
~~~

従って**登録したSequence側Nerveが`0x95B1F0`に到達し、そのselected entryが削除stateだったとき**、`0x9597D4→0x9595D4→0x511ABC/0x511AEC`へ進む実経路がある。[B] 前回の「`+0x408` Nerveが削除stateと直結する」という誤推論ではなく、**Sequence Nerve登録表→state virtual update**という別ルートの実証。

## 2. この経路ではmovementの「後」に削除stateを更新する [B/I]

`HakoniwaSequence::update(0x50F030)`の`0x50F044`は**別の`+0x408` NerveExecutor**を更新し、その後`0x50F04C`でbase`al::Sequence::update(0x9F2060)`を呼ぶ。[B]

base updateの実順序:

~~~asm
9f2070..9f2084: pending +0x80を+0x78へ反映、またはcurrent +0x78取得
9f2088..9f2098: aliveならScene::movementを仮想呼出し
9f209c..9f20a4: その他状態更新
9f20ac: bl 0x9595d4        ; base Sequence Nerve更新
~~~

上記登録されたSequence Nerve（`0x510D7C→0x5101BC`など）が**このbase updateのNerve実行から起動する場合**、その内部で呼ばれる削除stateの`0x9597D4→0x511ABC/0x511AEC`も同じbase update呼出し内の**Scene movement return後**に実行される。[B/I]

これは従来資料で「削除state自身の更新タイミング未確定」とした部分の**通常経路を限定して解決**するもので、**全経路で必ずmovement後、常に同一thread、全Scene ptr読者終了**などは意味しない。`+0x408`の別Nerveと混同しない。Yuzuの最後のdummy reader解放→worker entry約622.768msはこの実行可能性と整合するが、毎回の固定猶予として使わない。[Y/I]

G1bの改善条件：`Scene::movement` hookのdummy readerは同スコープで必ずreleaseしてから、通常のbase Sequence NerveのPrepare entryで`Quiescing`になれるか。**別threadでの並列Scene破棄はこれだけでは除外できない**。[I]

## 3. Prepare後は2経路：直ちにDelete Nerve、または中間状態で待つ [B]

`0x511ABC`のPrepare:

~~~asm
511abc: ldr x0,[x1]         ; state*
511ac4: str xzr,[x8,#0x78] ; base Sceneをnull
511ac8: ldrb w8,[x0,#0x31] ; state flag
511acc: cbz w8,0x511ae0    ; flag 0
511ad8: add x1,x8,#0x8     ; state flag!=0: key 0x1D97C20
511adc: b 0x959af4
511ae0..511ae8:           ; flag 0: key 0x1D97C18
~~~

.data pointers:

| flag | pending Nerve pointer key | 実Nerve execute |
| --- | --- | --- |
| `state+0x31 == 0` | `0x1D97C18→0x1D97B58` | **`0x511AEC`**、worker start/check |
| `state+0x31 != 0` | `0x1D97C20→0x1D97B98` | **`0x511B4C`**、中間状態 |

中間Nerve `0x511B4C`は`ldr x0,[x1]`→`0x5119F0`へtail branch。`0x5119F0`は`state+0x20`のSceneから`scene+0xC0`を読み、first-step初期化`0x80C130`、`0x80C178`・`0x80C1BC`の条件に従って**同じDelete key `0x1D97C18`へ遷移**するか、まだ未完了ならreturnする。[B] `scene+0xC0`のオブジェクト種別・全内部副作用は未解析。「実際に毎回待つ」「必ず短時間でDeleteへ進む」とは断言しない。

**重要**：G1bでPrepare入口の`Quiescing`を観測しても、次のframeで必ずDelete / worker startが続くわけではない。Prepare、optional中間状態、Delete、worker、Stage dtorを区別して記録する。該当場面では`+0x31`を**pointer値・bool値だけ**で確認できるが、未知native pointer先を調べる新しい借用操作をG1bに混ぜない。[I]

### 3.1 通常Hakoniwa初期化での分岐はWait側と判明（2026-11-02追補）

[直接callsiteとready判定の追加監査](TAS_OBSERVER_CAMERA_HAKONIWA_WAIT_NERVE_FLAG_READY_AUDIT.md)で、`Sequence+0xF0`の削除stateを初期化する`0x510310`の直前`0x510304`は**`w3=1`**を設定し、`0x5119BC`が`state+0x31=1`へ書くことを実命令で確認した。`0x5119A8`のほかの直接B/BL caller 9箇所は`w3=0`。よって本節の2経路は関数の一般形であり、**このHakoniwa通常初期化からのPrepareは中間Nerve側を選ぶ**。実際の待ち時間は`Scene+0xC0`と下流`+0x68/+0x40`のready条件次第で、0フレーム相当ですぐ遷移する場合もある。未知の後続storeと他経路は未網羅。

## 4. G1bの最小修正・検証への具体的な影響 [I]

1. 既存の誤site `0x5119C4/0x511A60`を通常Nerve実entry `0x511ABC/0x511AEC`へ変更し、callbackを`(Nerve* x0,NerveKeeper* x1)`に合わせる。stateは`*(void**)x1`、Scene値はstate+0x20から読む。非blocking、value-only、地形pointer借用なし。
2. **Prepare entryが最初のQuiescing候補**。ただし中間Nerve`0x511B4C`が挟まるケースはDeleteへの単純な1frame到達を期待しない。必要ならそのentry**通過回数のみ**を追加（別hookにする場合はABI/byte hash/分岐到達性を再検査）。
3. base Sequence更新内の`Scene movement return→Nerve prepare`という通常経路を、G1bログのtick/thread/epochで検証する。独立・非同期のstage破棄経路を網羅したと仮定しない。
4. `Sequence+0x80` pending Sceneからの再公開と、現traceフィルタがQuiescing後Movement/Rejectを隠す問題は[前監査](TAS_OBSERVER_CAMERA_G1B_NERVE_OWNER_PENDING_SCENE_AUDIT.md)のとおり残る。最初のpost-quiesce movement/rejectだけ記録するcounter/markerが必要。
5. スコープ内dummy leaseはゼロ地形参照なのでQuiescing後もgameplay movementはそのまま呼ぶ。**診断の成功をnative地形borrowの安全性やTAS非干渉の証明にしない**。destructor内wait・Scene heap blocking・Native queryは引続き不採用。

## 5. 再現（read-only）

~~~bash
python scripts/verify_observer_research.py /path/to/main-100
llvm-objdump -d --start-address=0x50eb90 --stop-address=0x50ebbc text.o
llvm-objdump -d --start-address=0x50ed28 --stop-address=0x50ed68 text.o
llvm-objdump -d --start-address=0x95b148 --stop-address=0x95b210 text.o
llvm-objdump -d --start-address=0x959940 --stop-address=0x959988 text.o
llvm-objdump -d --start-address=0x9597d4 --stop-address=0x959818 text.o
llvm-objdump -d --start-address=0x510d7c --stop-address=0x510d9c text.o
llvm-objdump -d --start-address=0x5101bc --stop-address=0x510350 text.o
llvm-objdump -d --start-address=0x5119f0 --stop-address=0x511b54 text.o
llvm-objdump -d --start-address=0x9f2060 --stop-address=0x9f20b0 text.o
~~~

`scripts/verify_observer_research.py`に**37命令ワードと9個の.data参照**を新規ガードとして追加。確認済みの分岐targetとregister/field関係を組み合わせて解釈する。静的ガードは実行時の全スケジュール保証ではない。

**結論**：削除stateへの標準的なSeq Nerve登録・virtual update経路を実証でき、**通常base update経路ではmovement後にPrepare/Deleteが実行され得る**ことを限定付きで確定した。中間待機Nerve・pending Scene・他thread/別pathはなおG1bの反証対象。

### 2026-11-02: HakoniwaSequence本体destructorの迂回パス

[本体デストラクタ監査](TAS_OBSERVER_CAMERA_SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT.md)で、HakoniwaSequence::~`0x50E428`は`+0xB0`にSceneが残ると`0x50E4AC`で直接Scene deleting destructorを呼び、`0x50E4B0`でポインタをクリアする。削除state`+0xF0`はさらに後で解体される。従って`0x511ABC/0x511AEC`に修正しても**すべてのStage破棄前イベントを観測できるわけではない**。別のG1b候補0x50E428をvalue-only診断し、native地形borrowは安全性検証まで禁止。
