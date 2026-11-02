# TAS Observer — 削除worker完了フラグの正確な意味、pre-delete停止点と自己デッドロック回避

調査: 2026-11-02。LunaKit `feature/tas-observer-camera`、SMO 1.0.0 `main-100` NSO・固定OdysseyDecomp。**NSO静的命令監査、GitHubソース確認のみ。ゲーム/Yuzu/実機の追加実行なし、C++編集なし。** 実NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、.text SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。

[B]=NSO命令、[C]=現在のLunaKit C++、[Y]=リポジトリ内の既存Yuzu計測、[I]=設計仮説／未証明。

## 1. 追加で確定したworker完了通知 [B]

`HakoniwaStateDeleteScene::exeDeleteScene(0x511A60)`:

~~~asm
511a70: bl   0x959cc8     ; first-step判定
511a74: tbz  w0,#0,0x511a80
511a78: ldr  x0,[state,#0x28]    ; AsyncFunctorThread*
511a7c: bl   0xa2bc4c           ; AsyncFunctorThread::start
511a80: ldr  x0,[state,#0x28]
511a84: bl   0xa2bc84           ; **workerの完了フラグを取得**
511a88: tbz  w0,#0,0x511ab0    ; 未完了ならこのフレームは復帰
511a8c: ldr  x0,[state,#0x38]
511a90: bl   0x5146f8
511a94: tbz  w0,#0,0x511ab0    ; 追加条件を満たすまで待つ
511a98: ldr  x8,[state]
511a9c: ldr  x1,[x8,#0x28]
511aa4: ...                    ; 仮想状態遷移へ進む
~~~

`AsyncFunctorThread::threadFunction(0xA2BBA0付近)`はfunctorを呼んだ**後**に`0xA2BBD4`で`[worker+0x18]=1`を書込む。`AsyncFunctorThread::isFinished(0xA2BC84)`は**`ldrb w0,[x0,#0x18]`だけ**。よって**このworker完了フラグが立ったのを確認してから、Sequenceの削除stateが次の段階へ進む**ことは静的に言える。[B]

**しかし**、この`+0x18`フラグは`ObserverSceneTrace::writers`とも、将来の`observerReaderCount`とも**独立**。worker完了を見ても、他スレッドに保持したborrowed`CollisionParts*`の利用が終わったことにはならない。[B/I] `isFinished`のロード自体にacquire barrierやreader待機のBLはなく、当該1命令のみから一般的なメモリ順序・全スレッドの同期保証を証明することはできない（OS/sead側の追加同期経路は別問題）。

注意点: `AsyncFunctorThread::start(0xA2BC4C)`は`0xA2BC70`でunderlying threadのvirtual callをした後、`0xA2BC74`で`worker+0x18=0`へリセットする。[B] 起動とworker完了の全happens-before関係をこの2関数の見た目だけから推論しない。**純正のデータ競合バグが実際にあると断定するものでもない**。

## 2. 削除を止めるなら、デストラクタでは遅い [B/I]

### 通常Hakoniwa

~~~text
al::Sequence::update(0x9F2060)
   Scene::movement virtual call 0x9F2098
   [movementからreturn]
   updateNerve 0x9F20AC
        |
HakoniwaStateDeleteScene::exePrepare(0x5119C4)
   0x5119C4: ldr x8,[state,#0x18] ; owner Sequence
   0x5119C8: str xzr,[seq,#0x78] ; **base Scene ptrを先にnull化**
   state transition...
        |
exeDeleteScene(0x511A60)
   0x511A7C: worker start（first step）
        |
worker: deleteScene(0x5118C4)
   0x5118D4: ldr x0,[state,#0x20]; 対象Scene
   0x5118E4: BLR Scene deleting destructor
   0x5118F8: B   destroySceneHeap
        |
exeDeleteScene
   worker isFinished後に次の状態へ移行
        |
HakoniwaSequence::exeDestroy(0x510330等)
   削除完了確認の後に 0x510348: [HakoniwaSequence+0xB0]=null
~~~

**追加の発見**: `exePrepare`は`state+0x18`からbase Sequenceを取得して`+0x78`をnull化するが、`deleteScene`は別に保持する`state+0x20`から対象`Scene*`を取る。**現在のbase getterがnullになっても、削除workerは別のScene raw pointerを所有し、後で破棄する**。[B] Stageの生存判定やUI getterを「base ptrがnullになるまで安全」とは判断しない。[C/I]

**本当に使えるpre-worker停止点の候補**は、`exePrepare`の前後／`exeDeleteScene`のstart前である。しかし削除状態への遷移自体が完了後のcleanupと依存し、**ここにblocking waitを足すとゲーム側Event/Lockとの循環待ちが発生し得る**。最低限同じ`Sequence::update`でObserver側のnative readerをすでに全終了させておき、`exePrepare`の段階で`quiescent&&readerCount==0`を非blocking確認できる必要。[I]

### 別経路E3

`E3Sequence::deleteScene(0x50BAFC)`は`x19+0xB0`のScene*を`0x50BB0C`で取り、`0x50BB1C`からScene deleting destructorへ直接`BLR`し、`0x50BB60`で`destroySceneHeap`へ進む。**HakoniwaのexePrepare／workerの停止機構を必ず通るとは限らない**。[B]

→ 最初の段階では`E3`破棄入口にread-only traceと`readerCount`観測を置く。observerのnative borrowをE3で使う設計に拡張する場合は、**E3用の前停止**が確定してから。E3のdestructor先頭で無条件wait/returnを追加してgameplay制御を変えない。

## 3. 借用と全経路破棄の非干渉モデル [I]

**第一候補：同一Scene movementで短命borrowを完結**：

- `RunTasHookScene`にObserver用の`MovementBegin/End` traceがあるが、現状それは**hook全体**の範囲。StageNativeの`CollisionParts*`を使う処理を追加するときは、Scene内の地形更新と純正衝突queryの順序を静的に確認してから、**1回のscene更新の安全な区間のみ**でborrowを開始・終了する。
- ObserverのUI/描画workerへ`Scene*`、`CollisionParts*`、`CameraTicket*`を渡さず、値コピーのみ。`ObserverPreparedClone::get`はraw ptr寿命を延ばさない。
- Readerが同一threadでno-yieldで自然に終了するなら、独立した`readerCount`は主に**契約検査**へ利用できる。ただし別threadがScene destructorをmovement中に起動可能という可能性を潰すには、**削除開始側のpre-worker／E3 gateとの合意**が必要。

**第二候補：StageHeap外epoch＋reader lease＋非blocking quiesce**：

~~~text
ownerState (StageHeap外)
  epoch             (Stageごとに別)
  state             Active→Quiescing→Retired
  activeReaderCount (trace writersとは別)
  published pointers: **UI/描画へは無し**

borrow begin:
  state Activeかつepoch一致ならreader数+1
  state/epochを再チェックし、閉鎖済ならreader数を戻して不参照
  成功時のみnative pointerをdereference

borrow end:
  native lookup/query/callbackを終了
  reader数--、scene-owned collectionは次の安全な状態へ

before destructive worker start (またはE3 delete):
  state→Quiescingし、次のreader取得を拒否
  reader数が0となったことを確認する
  →ゼロでないなら**blocking destructor waitではなく、新規native機能をfail-closed**
    （実際にworker startを延期できるgame Sequence契約は別途証明が必要）

Stage destructor enter:
  (state != Active) && (readerCount==0) を読み取り診断
  **ここでMutex/Join/Event.waitしない**
~~~

`Quiescing`とreader取得の競合で「countが0と見えた直後、遅れてreaderが+1」になっても、readerは+1の後のstate再確認で閉鎖を検知し**native pointerを触らずに離脱する**構成とする。そのためStageHeap外のstateはreaderの取得失敗が終了するまでliveでなければならず、単なるplain boolではなくrelease/acquireのatomicプロトコルが必要。**未実装であり、この文面だけでC++レースフリーを証明してはいない**。

**避けるべき手段**: deleting destructor内のunconditional lock/wait、TLS thread tokenをOS thread IDと同一視、`ObserverSceneTrace.writers==0`をnative reader0と誤解、完了したworkerをobserved gameplay native readersの停止と誤解、E3を無視してHakoniwa経路だけをstopする。

## 4. 後回しにしてよい事項との区別

| Tier | 項目 | 根拠・発生条件 |
| --- | --- | --- |
| 0 | deleting destructor開始後のborrowed native ptr使用 | SceneHeap/CollisionPartsの破棄と重なればUAF、Stage切替・別threadで発生し得る |
| 0 | E3等の未保護削除入口 | pre-worker停止のない経路からdestructorへ入れる |
| 1 | 観測だけのno-op leaseを追加しても読者数0にできない | 観測順・設計上のphase選択が誤っている可能性 |
| 1 | 動く地形のindividual lifetime | Stageがliveでも個別partsが更新・無効化・破棄され得る |
| 2 | traceの128件リング上書き・観測フック負荷 | ログ断片・計測自体のタイミング影響。TAS比較時に対照群が必要 |
| 3 | 64bit epoch周回 | 通常のStage切替回数では極めて非現実的。追加対策コストを優先しない |

## 5. Codexを使う前にできる次の最小実験

1. **G1a: 現HEADのYuzu現行trace**。atomic化後の現HEADでStage退出／reloadを試す（この文書では実行していない）。元traceの3回はworkerがmovement終了から約621–627ms後に動いたが、**常時安全な待機猶予ではない**。
2. **G1b: trace-only dummy lease**。Scene更新中に`readerCount++/--`だけ行い、地形・cameraは取得しない。`exePrepare`、worker start前、E3 delete entry、StageScene dtor entryでcount/epoch/stateとtickを記録。**ログ内で全readerCount=0を確認**。同じtokenのthread上のイベントと、別tokenのworkerの順序を分ける。
3. Stage戻り／同ステージreload／異なるstage／E3に該当する場面を段階的に収集。**イベント欠落=未通過とは断定しない**。trace`dropped`と128件ringのoverrunも計測。
4. これらに合格後のみ、[純正CameraArrowCollider候補検索・一時keeper切替監査](TAS_OBSERVER_CAMERA_NATIVE_CANDIDATE_SWEEP_KEEPER_SCOPE_AUDIT.md)のG2/G3へ進む。**G1が成立していない状態でnative`searchCollisionPartsWithSphere`やnative衝突queryは解禁しない**。

## 6. 静的再現

~~~bash
llvm-objdump -d --start-address=0x5119c4 --stop-address=0x511ae0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x5118c4 --stop-address=0x5118fc /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xa2bbac --stop-address=0xa2bc8c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x50bafc --stop-address=0x50bb78 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x9f2060 --stop-address=0x9f20c8 /tmp/observer-nso-audit/text.o
~~~

Python最小チェック:

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
for a,w in {
  0x5119C4:0xF9400C08,0x5119C8:0xF9003D1F,
  0x511A7C:0x94146874,0x511A84:0x94146880,
  0x5118D4:0xF9401260,0x5118E4:0xD63F0100,
  0x5118F8:0x1410965C,0xA2BBD4:0x39006268,
  0xA2BC74:0x3900627F,0xA2BC84:0x39406000,
  0x50BB1C:0xD63F0100,0x50BB60:0x1410ADC2,
  0x9F2098:0xD63F0100,0x9F20AC:0x97FD9D4A
}.items():
    assert unpack_from('<I',t,a)[0]==w,hex(a)
print('PASS worker completion flag and pre-delete state schedule')
~~~

上の14命令ワードは本NSOの展開.textから再照合済み。\n\n**限定結論**：更新内完結borrowが一番安価。worker isFinished・Scene pointer null・trace writer0は**observer readerが停止した証明ではない**。削除worker起動前とE3入口でreader0を保証できる同期設計をG1bで確認してから地形を参照する。
