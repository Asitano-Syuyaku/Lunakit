# TAS観賞用カメラ — AsyncFunctorThread破棄時の真のOS待機先と、直接Stage破棄より後という順序

調査日: 2026-11-02。LunaKit `feature/tas-observer-camera` 調査基準HEAD `0471281806d42fd213ed1bafa6510783fb222c42`。入力はユーザー提供SMO 1.0.0 `main-100`（SHA256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、展開.text `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、.data `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`）。提供NSOの命令・実vtable・JMPREL再配置・MOD0シンボルを独立再計算。**C++ゲームフック/Yuzu/実機/native借用を新しく実行したものではない**。

## 1. AsyncFunctorThread::~は「完了フラグを読むだけ」ではなくThreadの停止要求+joinを行う [B]

実NSOの`al::AsyncFunctorThread`通常dtor `0xA2BBE4` およびdeleting dtor `0xA2BC08`は、内部`AsyncFunctorThread+0x08`の`sead::Thread*`からvptrを取り、**vptr+0x50**を呼ぶ。前者は`w1=0`でtail branch、後者は`w1=0`でBLRする。

~~~asm
a2bbf4: ldr x0,[x0,#0x8]      ; inner sead::Thread*
a2bbfc: ldr x2,[x8,#0x50]     ; vtable method
a2bc00: mov w1,wzr
a2bc04: br x2
...
a2bc20: ldr x0,[x19,#0x8]
a2bc24: mov w1,wzr
a2bc34: ldr x8,[x8,#0x50]
a2bc38: blr x8
~~~

`sead::Thread`の実vtableは `_ZTVN4sead6ThreadE` が`.data 0x1DCCED8`。active vptr=`0x1DCCEE8`、**active vptr+0x50 = data VA`0x1DCCF38` に `0x75B120`**（動的シンボル`sead::Thread::quitAndWaitDoneSingleThread(bool)`）が入る。**単なる`waitDone()`ではない**ことを確認。

`0x75B120`は`vptr+0x38`の`quit(bool)`を先に呼び、`vptr+0x40`の`waitDone()`へtail branch。`sead::Thread::waitDone(0x75AC08)`は対象Threadが既に状態4でなければ`0x75AC2C BL 0xBEF7B8`を実行、OS待機後`state+0xD4=4`を格納する。0xBEF7B8はPLT/GOT `0x1E4DA98`へ進み、**DT_JMPREL relocation index119、GOT `0x1E4DA98`に対する動的シンボル`nn::os::WaitThread(nn::os::ThreadType*)`**と照合した。

~~~text
AsyncFunctorThread::~ (0xA2BBE4 / 0xA2BC08)
  -> sead::Thread::quitAndWaitDoneSingleThread(false) (0x75B120)
     -> sead::Thread::quit(false) (vptr+0x38; 0x75B0D4)
     -> sead::Thread::waitDone()   (vptr+0x40; 0x75AC08)
        -> nn::os::WaitThread()    (PLT 0xBEF7B8 -> GOT 0x1E4DA98)
~~~

この経路は**実際にブロックする可能性のあるOSスレッド終了待ち**。進行中のgame workerを自然に解体する仕組みであるが、Observerの独立reader終了を待つ仕組みではない。

## 2. そのjoinがStageSceneの直接削除より**後**である [B]

[前のSequence本体破棄監査](TAS_OBSERVER_CAMERA_SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT.md)で2つのNerve迂回経路を特定した。今回はスレッドdtor内部まで実証したうえで命令順序を結んだ。

**E3Sequence::~（`0x50AF7C`）**：

1. `0x50AFA8`で`E3+0xB0`のStageSceneを取得。nonnullならAudioDirector音声finalizeを実行してから、
2. `0x50AFF8`でStageSceneのvirtual deleting destructorを実行し、`0x50AFFC`で`E3+0xB0`をnullへ。
3. **その後**`0x50B018`でhelper `E3+0x1E0`を取得し、`0x50B028`のdeleting destructorへ。
4. `0x50B02C`の別AsyncFunctorThread `E3+0x1C8`のdeleting dtorへ`0x50B03C`から。
5. **最後に`E3+0x1D0`のStage削除worker AsyncFunctorThreadを取り、`0x50B050`からdeleting dtorへ**。その下流にOS joinがある。

**HakoniwaSequence::~（`0x50E428`）**：

1. `0x50E454`で`Hakoniwa+0xB0`のStageSceneを取得し、音声finalizeを経て、`0x50E4AC`でSceneのvirtual deleting destructorを実行。
2. その後`0x50E51C`で削除state `Hakoniwa+0xF0`を取り、`0x50E52C`でそのvirtual deleting destructorを呼ぶ。
3. `HakoniwaStateDeleteScene::~(0x5118FC)`では`0x511914`で`state+0x28`のAsyncFunctorThreadを取得し、`0x51192C`でそのdeleting destructorを呼ぶ。つまりここに至って初めてThreadのquit+waitDoneに入る。

**重要**：どちらも**Stageが残っている場合のSequence直接破棄経路では、Stageを先にdeleteしてからThread終了待ち**。これは元ゲームが必ずダブルフリーする証拠ではない（outer ownerの実行順序/他thread開始状況が未検証）が、**「Sequence destructor内のjoinが先行しているからObserverのScene借用が安全」という設計根拠は明確に偽**。

## 3. 完了フラグとjoinの区別 [B/I]

`AsyncFunctorThread::threadFunction(0xA2BBB0)`はfunctor実行から戻ると`0xA2BBD4 STRB 1,[this+0x18]`。`isDone(0xA2BC84)`は単に`LDRB [this+0x18]`の2命令であり、OS joinやObserver readerCountとは独立。trueはゲームworkerのfunctor終了を示し得るが、**ObserverがScene/CollisionParts*を触り終わったことの証明ではない**。

同じ理由で`E3::exeDestroy`がhelper2本のisDoneを削除worker startの**後**に読む事実とも矛盾しない。workerの完了判定・OS Thread join・Observer reader lease drainはそれぞれ別の時間境界。

## 4. 実装への確定的な結論 [I]

1. **StageScene deleting destructor入口`0x4C85F8`でのQuiesceは遅い**。Sequence直破棄でもworker開始前削除でも、native借用者の停止を保証しない。
2. **Sequence destructor入口`0x50AF7C/0x50E428`での非blocking停止診断は必要**だが、すでにactive readerがいる状態ならdtorは直後にSceneを破棄できる。entry hookでCASを成功させることだけではReader drain（readers==0）を成立させない。
3. 解決には、**native borrowed pointerをScene更新の安全な同期スコープから外へ持ち出さない設計**か、これより早いowner-levelのquiesce+drain barrierが必要。未証明の待機/lockをStage/Sequence dtorへ追加するのは回避する。
4. OS WaitThreadはgame worker自身の終了待ちであってObserver Readerのjoinではない。Game Yuzuで同一epochの`Quiescing/readers0`、全既知破棄パス到達、別threadとアドレス再利用を検査するまでG2b/native query/start/renderを解禁しない。

## 5. 直接再現

添付`main-100`に対し、NSO 4セグメントハッシュ、**23代表命令・4vtable値・DT_JMPRELの1 OS WaitThreadシンボル**を独立検証してPASS。追加の関数全体FNV-1a 64bitは`AsyncFunctorThread D1 0xA2BBE4/0x24 = 0x594128BC2E57797E`、`D0 0xA2BC08/0x44 = 0x3225975155CE8A72`、`sead::Thread::quitAndWaitDoneSingleThread 0x75B120/0x38 = 0x2A79A79B81E5AA77`、`waitDone 0x75AC08/0x3C = 0x791412546E9915E1`。`scripts/verify_observer_research.py`へ同一ガードを追加。

静的binary identity/hashは**同1.0.0版の実命令一致**を保証するだけ。実ゲーム全パスの相互排他やObserver/TASの非干渉を保証しない。
