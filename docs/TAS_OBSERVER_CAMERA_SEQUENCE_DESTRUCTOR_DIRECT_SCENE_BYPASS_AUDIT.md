# TAS観賞用カメラ — E3/HakoniwaのSequence本体デストラクタによる直接Stage破棄と全E3 Nerve分類

調査日: **2026-11-02**。対象 `feature/tas-observer-camera` 開始HEAD `27a11e35d250d67ea837447805f0b57758955d84`、提供SMO 1.0.0 `main-100`。SHA256: NSO `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、text `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、rodata `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`、data `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`を再確認。実.textの逆アセンブル・.data vtable/typeinfo・rodata RTTIの直接照合。**C++修正・新しいYuzu実行・Native地形借用なし。** [B]はバイナリ確認、[I]は実装設計への推論、[Y]は既存Yuzu結果。

## 1. 重大：E3Sequenceの通常/削除デストラクタはDestroy Nerveを通らずSceneを直接破棄できる [B]

E3Sequenceの本体vtable（GOT `.data 0x1E54DC0→0x1D96418`、実vptr `0x1D96428`）には `vptr+0x08→0x50AF7C`（通常 destructor）、`vptr+0x10→0x50B0C0`（deleting destructor）がある。`0x50B0D0 BL 0x50AF7C`からも接続できる。

~~~asm
50af7c: sub sp,sp,#0x30              ; E3Sequence::~E3Sequence
50afa8: ldr x8,[x19,#0xb0]          ; まだ所有するScene*
50afb0: cbz x8,0x50b000             ; nullptrならskip
50afb4: ldr x20,[x8,#0xc0]          ; Scene関連object
50afc0: bl 0x80c1bc                 ; ready判定
50afcc: bl 0x80c130                 ; readyでなければ初期処理
50afd8: bl 0x80c178                 ; 必要なら更新ループ
50afe0: bl 0x80c1bc                 ; readyに至るまで継続
50afe8: ldr x0,[x19,#0xb0]
50aff0: ldr x8,[x0]                ; Sceneの動的vptr
50aff4: ldr x8,[x8,#0x10]          ; deleting destructor slot
50aff8: blr x8                     ; **Sceneを直接破棄**
50affc: str xzr,[x19,#0xb0]
~~~

ここには `0x50D13C`（5 Destroy Nerve共通入口）、`0x50D330`、`0x50D3B4`（E3削除worker start）を経由する必須条件が**ない**。従来の早期Destroy Nerve候補`0x50D13C`のみでは、E3Sequence自体が解体されるときに`+0xB0`へSceneがまだあれば、Stage破棄より先にObserver借用を停止する契約にならない。[B/I]

また destructor内でScene+0xC0の完了を**ループで待ちつつnative更新**する。Observer側がここにmutex/join/無条件waitを加えることは、純正デッドロック・フレーム停止・TAS干渉の危険を増やす。追加するなら入口value-only G1b trace＋reader数/phaseの**非blocking観測**だけが第一段階。[B/I]

## 2. HakoniwaSequenceにも**独立の直接Scene destructor**がある [B]

GOT `.data 0x1E54DE0→0x1D96FE0`、実vptr `0x1D96FF0`。`vptr+0x08→0x50E428`、`vptr+0x10→0x50E5B8`、`0x50E5C8 BL 0x50E428`を照合。

~~~asm
50e428: sub sp,sp,#0x30             ; HakoniwaSequence::~HakoniwaSequence
50e454: ldr x8,[x19,#0xb0]         ; StageScene*
50e45c: cbz x8,0x50e4b4
50e460: ldr x20,[x8,#0xc0]         ; related object
50e46c: bl 0x80c1bc               ; ready?
50e478: bl 0x80c130               ; initial step when not ready
50e484: bl 0x80c178               ; loop update
50e488: ldr x0,[x19,#0x200]       ; Sequence側の別object
50e48c: bl 0x810e2c               ; ループ中に別の更新も行う
50e494: bl 0x80c1bc               ; ready再検査
50e49c: ldr x0,[x19,#0xb0]
50e4a4: ldr x8,[x0]               ; Scene vptr
50e4a8: ldr x8,[x8,#0x10]
50e4ac: blr x8                    ; **Scene deleting destructor**
50e4b0: str xzr,[x19,#0xb0]
...
50e51c: ldr x0,[x19,#0xf0]        ; それから削除state自体を破棄
50e52c: blr x8
~~~

Hakoniwaの通常のdelete-state経路`0x511ABC→0x511AEC→0x5118C4`は必要ない。**Stage所有Sceneがこの時点で残っている場合**に限った代替パスだが、事前にG1bのQuiescing成功を実証するには独立して計上する。[B/I]

E3/Hakoniwa両方に、native `Scene+0xC0` readyループと直接Stage destructorが存在する。**Sceneアドレスが同一なら、既存StageScene deleting-destructor hook `0x4C85F8`は後段を検出できても、ネイティブ読者を止めるには遅い**。[B/I]

## 3. E3 Nerveは15種類。Destroyという名前でも共通入口を通らない6番目がある [B]

rodataの`E3SequenceNrv*` RTTIをすべて列挙し、.data vptrとexecute wrapperを復元した結果：

| Nerve | vptr | execute | 直接tail先 |
| --- | --- | --- | --- |
| LoadStationedResource | `0x1D96B68` | `0x50DDF4` | — |
| PlayStage | `0x1D96BA8` | `0x50DE4C` | `0x50CE98` |
| EndCard | `0x1D96BE8` | `0x50DE54` | `0x50C744` |
| StageSelect | `0x1D96C28` | `0x50DE5C` | `0x50C344` |
| Title | `0x1D96C68` | `0x50DE64` | `0x50C190` |
| LoadStage | `0x1D96CA8` | `0x50DE6C` | `0x50CAE8` |
| DestroyToReboot | `0x1D96CE8` | `0x50DE74` | `0x50D13C` |
| DestroyToReset | `0x1D96D28` | `0x50DE7C` | `0x50D13C` |
| DestroyToMiss | `0x1D96D68` | `0x50DE84` | `0x50D13C` |
| Destroy | `0x1D96DA8` | `0x50DE8C` | `0x50D13C` |
| DestroyToReload | `0x1D96DE8` | `0x50DE94` | `0x50D13C` |
| Miss | `0x1D96E28` | `0x50DE9C` | `0x50D4EC` |
| DestroyToRebootEnd | `0x1D96E68` | `0x50DEA4` | `0x50D3F0` |
| MissCoinSub | `0x1D96EA8` | `0x50DEAC` | `0x50D738` |
| MissEnd | `0x1D96EE8` | `0x50DEB4` | `0x50D83C` |

**共通`0x50D13C`へ進むDestroy系は5種類**。もう1種類`E3SequenceNrvDestroyToRebootEnd` はvptr `0x1D96E68`の`0x50DEA4→0x50D3F0`へ進む。体内`0x50D3F0–0x50D4EC`（size `0xFC`）を全体走査すると、`E3+0x1B8`や各種遷移関数はあるが**E3+0xB0を直接ロードしてScene deleting destructorへ進む命令はない**。したがってこの特定Nerveを6番目の削除worker開始経路とみなさない。[B]

ただし「RTTIにDestroyを含むもの全部が0x50D13Cへ進む」とだけ言うのは誤り。前回資料の「**0x50D13Cを共有する5 Nerveの名前がすべてDestroy系**」は維持し、これを**全Destroy名のNerveを網羅した**意味には拡大しない。15種は**このdata/rodataの型名付きE3 Nerve群**の列挙であり、未知の関数ポインタ/別モジュール/ライフサイクル呼出しを完全に証明するものではない。[B/I]

## 4. 破棄ゲートの分類と今すぐ取るべき診断設計 [B/I]

| 種別 | 最速で候補になる入口 | 既存Stage dtor hookより先に観測できる条件 |
| --- | --- | --- |
| Hakoniwa通常の削除Nerve | `0x511ABC`、後で`0x511AEC` | delete-state自身のNerve ABI（`Nerve*,NerveKeeper*`）でstate+0x20の値が対象Sceneに一致 |
| HakoniwaSequence自体の解体 | **`0x50E428`** | `HakoniwaSequence* x0`、`seq+0xB0`の値だけ読み対象照合 |
| E3通常のDestroy系Nerve | **`0x50D13C`** | `E3Sequence* x0`、`E3+0xB0`の値だけ読み対象照合 |
| E3Sequence自体の解体 | **`0x50AF7C`** | `E3Sequence* x0`、`E3+0xB0`の値だけ読み対象照合 |
| 下流Stage deleting destructor | `0x4C85F8`（既存hook） | 既に遅い。漏れを反証する観測点 |

この4つの入口は**現時点で静的に立証した明確な破棄ゲート**。ゲームのSceneを破棄する時刻を変更せず、診断leaseはQuiescingをnonblockingで記録、Stage dtor入口では成功したreader drainを**推定せず必ず検査**する。dtor側にobserver reader数が残っていたら、純正destructorが進むので**G2b native borrowingは不合格**。Observerのhookがゲームを停止・延期できるとは証明しておらず、失敗時にデストラクタwaitを足して解決したことにしない。[I]

上記2つのSequence dtor entry hookはいずれも冒頭8Bが`sub sp,sp,#0x30; stp x20,x19,[sp,#0x10]`でPC-relative命令なし。とはいえC++ trampolineの分岐距離・保存レジスタ・ABI・実スケジュールを別途検証してから接続する。[B/I]

## 5. 検証用バイト指紋（SMO 1.0.0固定） [B]

FNV-1a 64bit を実textから独立再計算した：

| 関数 | 開始 | size | hash |
| --- | --- | --- | --- |
| E3 Sequence destructor | `0x50AF7C` | `0x13C` | `0xB12D2CF5389E2924` |
| Hakoniwa Sequence destructor | `0x50E428` | `0x188` | `0x92FA2FB290E31AED` |
| E3 DestroyToRebootEnd Nerve body | `0x50D3F0` | `0xFC` | `0x4F4256999447923D` |

全text identity/hashおよび3関数fingerprint、vptr、代表ARM64命令はoffline verifierへ追加する。**静的条件に限った完成であり、今回のYuzuがこれらSequence本体dtorを通ったと断定しない。** 実行時にはtraceと誤判定防止のepochが必要。

## 5.1 StageScene本体にも通常/destruct-and-deleteの2入口があり、現在は後者だけhookされる [B/C]

SMO 1.0.0 StageScene primary vptrの実データ：

| ptr VA | 実値 |
| --- | --- |
| `0x1D8BB88` (vptr+0x08) | **`0x4C8474`** 通常destructor |
| `0x1D8BB90` (vptr+0x10) | **`0x4C85F8`** deleting destructor |

~~~asm
4c85f8: str x19,[sp,#-0x20]!
...
4c8608: bl 0x4c8474         ; StageScene native destructor本体
4c8618: b 0x72d198        ; heap delete/free
~~~

実text全域の直接B/BLターゲット`0x4C8474`は`0x4C8608`の**1件**。通常のゲーム側destroy actorがこのvirtual+0x08を直接呼ぶpathはこの直接走査だけでは除外できない。現`WindowTASTools.cpp`は`0x4C85F8`の入口をtrace hookしており、**今回のE3/Hakoniwa Sequence dtorによるvirtual+0x10破棄はそこで観測できる**。一方、直接`0x4C8474`へ進む別仮想呼出しはそのhookを通らない。[B/C]

従ってG1bの実装診断は、実Scene所有者の先行4ゲートを主とし、後段の`0x4C85F8`は「deleting destructorに到達」の記録と扱う。**独立の通常destructor `0x4C8474`も将来計測できる候補**だが、二重イベントの区別と先行のquiescence成功検証なしにnative borrowを解禁しない。[I]

## 6. 残る独立証明の要件

E3資源helper再起動やStageHeap内CollisionParts個別破棄が、Scene自体のデストラクタ開始より先に起こるかはこの15 Nerve列挙だけでは証明できない。ObserverがStage更新中だけ借用する場合でも、同じthreadのスコープと**他threadのScene破棄の順序関係**が必要。最初に安全性を試すのは地形を触らないdummy lease。G1bは破棄前の`readers=0`を反証可能な形式で確認し、G2b/native query/start/renderは未解禁。

### 2026-11-02 続報：Sequence destructor内のnative ready-loopは音声終了待ち

[AudioDirectorシンボル追跡](TAS_OBSERVER_CAMERA_AUDIO_FINALIZE_STOPALLSE_LIFETIME_AUDIT.md)で、`0x50AF7C`（E3）と`0x50E428`（Hakoniwa）の`Scene+0xC0`が`al::AudioDirector`と確認された。ループの`0x80C1BC`は**音声エフェクト側finalize**の完了確認であり、CollisionPartsやObserverの参照終了を待つものではない。両Sequence destructorがStageSceneを直接仮想deleteできる別経路である事実は変わらない。音声完了待ちの所要時間を安全なborrow猶予として使わない。
