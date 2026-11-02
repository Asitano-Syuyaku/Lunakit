# TAS観賞用カメラ — G1bのQuiesceがdrainを意味しないことの実行可能反例

調査日: 2026-11-02。対象LunaKit `feature/tas-observer-camera`、基準HEAD `296bc487e517a1456f53745f6d6781e54f786f2e`。この結論は**[ObserverDiagnosticLease.h](../include/camera/ObserverDiagnosticLease.h)と[WindowTASTools.cpp](../src/devgui/windows/WindowTASTools.cpp)の現C++から導いた線形化順序**。ゲーム内の実際のUAFを観測した主張ではない。構成した最小スケジュールを[実行可能なモデル](../scripts/verify_observer_lease_interleavings.py)で全列挙し、ホストで実行し`6 schedules, 1 destruction-while-reading`を確認。

## 1. 具体的な反例：A-Q-D-R [C/I]

`ObserverDiagnosticLease`は`(epoch,phase,readers)`を同一`atomic<uint64_t>`に格納し、以下をCASで行う。

- `tryAcquire(epoch)`: phase Activeのときreadersを1増やす。既にQuiescingなら失敗。
- `tryQuiesce(epoch)`: phase Activeなら**readersの数に関係なく**Quiescingへ移す（countは維持）。
- `release(epoch)`: Active/Quiescing状態でreadersを減らす。
- `tryRetire(epoch)`: phase Quiescingかつ**readers==0**のときだけRetiredへ遷移できる。

一方、Native E3/Hakoniwa workerとSequence destructorの`observerQuiesce`診断フックは、`tryQuiesce`のあとreaderがゼロになるまで**待たずに`orig(...)`へ進む**。したがって次の実行順はAPIが許してしまう。

~~~text
T0: Scene epoch=1 / phase=Active / readers=0
A : reader.tryAcquire(1) success    -> Active / 1
Q : hook.tryQuiesce(1) success      -> Quiescing / 1
D : native StageScene destructor    -> Quiescing / 1  【借用中なら不安全】
R : reader.release(1) success       -> Quiescing / 0
~~~

`A`より後に`R`、`Q`より後に`D`という条件で`A,Q,D,R`の全順列を列挙すると6通り。そのうち**`AQDR`という反例が1つ存在**する。モデルで`tryAcquire`がQuiesce成功後に成功するケースはゼロ。すなわち「**新規入場拒否は成立**」と「**既存readerのドレインは成立**」は別の性質。

これは既存G1bの**診断leaseが悪い**という結論ではない。そもそもDummyLeaseは**生Native pointerを持たない**ため、この反例を実ゲームでUAFと観測したわけではない。問題は「この非blocking診断だけでG2bの実Native借用が安全だと主張する」ことが論理的に不可能な点。

## 2. E3/Hakoniwaのゲーム破棄順との接続 [B/C]

[Native quit+join実証](TAS_OBSERVER_CAMERA_ASYNC_THREAD_JOIN_ORDER_VTABLE_AUDIT.md)では、E3/Hakoniwa Sequenceの本体destructorは**Stage削除より後にAsyncFunctorThread::quitAndWaitDoneSingleThread(false)**を実行すると証明。したがって、「Nativeの後段joinが上のDより前へ移動する」とは解釈できない。

標準削除Nerveの`0x511ABC/0x511AEC`やE3`0x50D13C`で事前Quiesceをかけても、**同時点のreadersが1以上なら**worker start・Stage dtor側がreaderを待つ契約は未証明。直接Sequence destructor `0x50E428/0x50AF7C`にも同じ問題が存在する。

## 3. 必要十分を混同しないG1b合格ルール [I]

**少なくとも**以下を別々に記録・検証する必要がある。

1. **観測されたQuiesceのCAS成功時刻とepoch**。すでにQuiescingだっただけのhookと明確に区別する。
2. **worker start / Sequence直破棄入口 / StageScene通常・deleting destructor入口時の同epoch reader数が0**。1以上ならG1bは不合格。CAS後の事後snapshotだけから「Quiesceに成功した入口」と推定しない。
3. **その間にreaderの再取得が成功していないこと**。同じatomic wordのCAS設計が理論上保証するのは同epoch/同phaseの取得拒否だが、address ABA/異なるepochとの混同を防ぐ観測が必要。
4. **別threadのnative borrowerが存在しないか、同じdrain契約に参加していること**。DummyLeaseだけ数えたreaders=0はnative engineが使う地形参照の全reader数ではない。
5. **native Scene/CollisionParts*をそもそも借用しないowned immutable snapshot方式**なら、Scene破棄に先行するobserver pointer drainが不要になる設計余地がある。ただしsnapshot採取時の同期・TAS非干渉・動的地形更新の検証は別途必要。

**結論**：現G1bの1ワードCASはアドミッション停止として有効だが、非blockingなフックだけでは既存reader終了を保証しない。この反例は追加解析ではなくロジックの**確定した限界**なので、Native借用解禁の根拠から除く。

## 4. 再現

~~~bash
python3 scripts/verify_observer_lease_interleavings.py
# COUNTEREXAMPLE AQDR ...
# PASS: 6 valid schedules, 1 allow destruction while reading
~~~

モデルは成功CASを線形化点とした**単一reader・単一Quiesce・単一destroyの有限抽象状態**。全thread/OSメモリモデル/Yuzu再現を網羅する形式証明ではないが、ひとつの反例だけで「QuiesceのCAS成功は必ず既存readerのドレインも保証する」という一般主張を反証するには十分。
