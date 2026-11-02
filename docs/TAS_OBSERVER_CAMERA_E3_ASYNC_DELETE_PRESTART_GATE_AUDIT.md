# TAS観賞用カメラ — E3の第二AsyncFunctorThread削除経路とpre-start quiesce地点

更新: 2026-11-02。対象SMO 1.0.0 `main-100` / LunaKit `feature/tas-observer-camera`、調査開始HEAD `f3c96385f908a65bf049e272606aa782747296d8`。**添付NSOのtext/dataを実際に展開し、ARM64命令と.data指示先を直接検証した静的解析**。C++実装・Yuzu/実機・native CollisionParts参照は行っていない。NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、text SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、data SHA-256 `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。[B]=バイナリ直接確認、[C]=LunaKit現行ソース、[I]=設計推論。動的スケジュールや他NSOの全経路まで保証するものではない。

## 1. 新規重要事項：E3 deleteSceneは「呼出先で直接BLR破棄」だが、今回見つかった呼出元は別worker [B]

従来[worker完了ゲート](TAS_OBSERVER_CAMERA_WORKER_COMPLETION_PREDELETE_GATE_AUDIT.md)では`E3Sequence::deleteScene(0x50BAFC)`が`0x50BB1C`でScene deleting destructorを**直接BLR**することが根拠となっていた。これは正しい。ただし、**そのE3::deleteSceneの呼出し元がメインスレッド上で同期呼出しされる、という根拠にはならない**。

E3初期化の`0x50B344–0x50B364`:

~~~asm
50b344: adrp x8,0x1e54000
50b348: ldr  x8,[x8,#0xdd8]   ; .data GOT 0x1E54DD8 → 0x50BAFC
50b35c: stp  x8,xzr,[sp,#0x38] ; 第二functorにdeleteScene method pointer
50b360: bl   0xa2ba90         ; AsyncFunctorThread constructor
50b364: str  x21,[x19,#0x1d0] ; E3Sequence+0x1D0に保存
~~~

.dataの8B値`*(u64*)0x1E54DD8=0x50BAFC`を照合。AsyncFunctorThread`0xA2BBB0/0xA2BBCC`はfunctor virtual operatorを呼び、functorが保存した対象メソッドへ進む。**E3のこの削除経路はworker上でE3Sequence::deleteSceneに到達し得る**。[B]

破棄本体:
~~~asm
50bb0c: ldr x0,[x19,#0xb0]   ; E3SequenceのScene*
50bb10: cbz x0,0x50bb64
50bb14: ldr x8,[x0]           ; Scene vptr
50bb18: ldr x8,[x8,#0x10]    ; deleting destructor
50bb1c: blr x8               ; Sceneを破棄
50bb24: str xzr,[x19,#0xb0]
50bb60: b 0x937268          ; heap destroy
~~~

**結論**：E3の「direct destructor」は`deleteScene`内部の手順についての記述であり、E3全体が**非worker同期破棄**という意味ではない。既存のE3 deleteScene入口trace hookは削除がすでにworkerで開始された段階を観測するだけ。ここを最初のborrow停止ゲートにはできない。[B/C/I]

## 2. E3の削除workerは+0x1D0、別の+0x1C8 workerとは異なる [B]

E3生成では二つの`AsyncFunctorThread`が存在し、callbackと格納先が別:

| 管理フィールド | ctor / 保存 | callback（.data GOT実値） | start / isFinished |
| --- | --- | --- | --- |
| `E3Sequence+0x1C8` | `0x50B31C / 0x50B324` | `0x1E54DD0 → 0x50B988` | `0x50C974 / 0x50C97C` |
| **`E3Sequence+0x1D0`** | **`0x50B360 / 0x50B364`** | **`0x1E54DD8 → 0x50BAFC`** | **`0x50D3B4 / 0x50D3D0`** |

上の`+0x1C8`は別のcallbackを呼ぶことまで確認。役割の全transitive副作用は未解析だが、**少なくとも`+0x1C8`の完了確認だけをE3 Stage削除workerの完了として使うことは不適切**。[B]

`AsyncFunctorThread::isFinished(0xA2BC84)`は`ldrb w0,[x0,#0x18]`のみ。worker内部はfunctor終了後`0xA2BBD4`でそのflagを1へ書く。このflagは**Scene利用者の終了**でも**observerReaderCount==0**でもなく、別workerの完了を保証しない。[B/I]

## 3. E3でも「null化 → 条件待ち → 別worker開始」というpre-delete地点が存在 [B]

`0x50D330`の実命令（ここでは**E3削除workerを起動するstate handler**と呼ぶ。全vtable/entryのdispatch条件は別途検証）:

~~~asm
50d348: bl   0x959cc8        ; first step?
50d34c: tbz  w0,#0,0x50d360
50d350: strb wzr,[x19,#0x32a] ; worker起動済みflagをリセット
50d358: str  xzr,[x19,#0x78]  ; base Sequence Scene*をnull化
50d35c: b    0x50d3e0        ; **この呼出しではstartしない**
...
50d360..50d3a8: E3+0x340、E3+0xB0のScene、Scene+0xC0等の条件確認
50d3a8: ldrb w8,[x19,#0x32a] ; 既にstart済み?
50d3ac: cbnz w8,0x50d3c0
50d3b0: ldr  x0,[x19,#0x1d0]
50d3b4: bl   0xa2bc4c        ; **削除worker start**
50d3bc: strb w8,[x19,#0x32a] ; started=true
...
50d3cc: ldr x0,[x19,#0x1d0]
50d3d0: bl  0xa2bc84        ; **当該削除worker完了判定**
50d3d4: eor w8,w0,#0x1    ; 完了まで戻り値が反転
~~~

通常Hakoniwa `exePrepare(0x5119C4)`のbase Scene null化と同様に、E3にも**worker startより前に観測できる段階が存在する**。ただし、`+0x78=null`は**新規getScene参照の扱いに影響するだけ**で、すでに手元にある生`CollisionParts*`のreader終了とは無関係。`+0xB0`の削除対象はこの時点でなお保持され得る。[B/I]

フローを短く記す:

~~~text
E3の削除状態 handler 0x50D330
  ├─ first-step: +0x32A=0、base Scene +0x78=null、今回はreturn
  └─ 以降の条件成立時: +0x1D0 AsyncFunctorThread::start
               ├─ worker: Functor→0x50BAFC
               │        → Scene deleting destructor→destroySceneHeap
               └─ owner側: +0x1D0 AsyncFunctorThread::isFinished
~~~

**同一frame中の猶予や固定msを仮定しない**。分岐条件とゲームスケジュールは動的に確認が必要。また`E3Sequence::deleteScene`への他の間接利用者が絶対存在しないという証明ではない。[I]

## 4. G1bの最小観測点を修正 [C/I]

現在`WindowTASTools.cpp`の`observerE3DeleteSceneCallback`は**`E3Sequence::deleteScene(0x50BAFC)`入口**を記録する。これはworker開始済みの地点なので、**E3でQuiescingを最初に実施する場所としては遅い**。同関数内でjoin/mutex待機せず、従来どおりtrace-onlyのdestructor観測に限定する。

次にC++の診断実装を明示依頼された際に計測したいもの:

1. `0x50D330` first-step直後の`+0x78=null`を**ポインタ値のみ**記録。対応するscene epoch、thread token、tickと`state`を取得。
2. `0x50D3B0`～`0x50D3B4`の**delete worker start直前**にobserver dummy readerCountと`Active/Quiescing/Retired`を非ブロッキングで記録。
3. 既存`0x50BAFC` worker entry、`StageScene deleting destructor(0x4C85F8)`で同じカウンタを記録。**どちらのentryでもreader=0であること**を照合。workerは`+0x1D0`であることを明示。
4. Hakoniwa側は別に`exePrepare`と`0x511A7C` worker start直前を記録。Stageの両経路を混同しない。
5. observerのdummy leaseは当面一回の`Scene::movement` hook内で完結させる。native Scene/parts ptrを別thread/UIへ公開しない。trace収集はbounded; dropped/overrunを計測。

**failed gateは次段階のnative borrowを「解禁しない」こと**。既にborrow中のreaderが破棄worker起動と重なる場合、単にflagをOFFにしてもUAFを回避できない。デストラクタ内で待機を追加しゲーム側の破棄を止める案は引き続き不採用。非同期の所有者と同一更新thread内にpre-start停止を用意できるかを最小観測で確認する。

独立epoch/reader-countが必要になる将来設計では、`Active確認→count増加→Active/epoch再確認→dereference`と、削除側の`Quiescing→reader drain`が順序的に整合しなければならない。**2つの独立atomicの値だけを漫然と読むことは原子的なlease取得ではない**。初期G1bはraw pointerゼロの短命ダミーleaseを使い、過剰なロック設計を先行させない。

## 5. 本調査で変わる判断

- [確定] **E3にも+0x1D0の独立したAsyncFunctorThread削除経路**があり、`0x50BAFC`内でdestructorへ直接BLRする。
- [確定] `+0x1C8`は別callback/別完了検査。二者は同一workerではない。
- [確定] `0x50D330`には`+0x78=null`をworker startより前に実行し、その呼出しでは戻るbranchがある。
- [未確定] E3の全stage/全分岐で必ずこのstate handlerを通ること、OS thread間のhappens-beforeとobserver readerとの契約、対象partsの個別寿命。
- [結論] **E3 delete entryは遅すぎるという従来の制約は維持**しつつ、より前のE3停止観測点を`0x50D330/0x50D3B4`に絞った。C++機能実装はまだ行わず、G1bを第一優先とする。

## 5.1 E3補助helperと戻り値の追加監査（2026-11-02追補）

[追加詳細](TAS_OBSERVER_CAMERA_E3_HELPER_WORKERS_READY_RETURN_EARLY_GATE_AUDIT.md)。`E3Sequence+0x1E0`には`0x50A340`で作られる**独立した2 worker（helper+0x8/+0x10）**があり、E3 handlerでは**`0x50D3B4`削除worker起動後**に`0x50D3C4 BL 0x50A9D0`で両方の完了を確認する。これは削除前の安全barrierではない。E3 handler`0x50D330`がfalseを返すのは削除worker完了時だけでなくStageScene pointer null／Scene+0xC0 null時も含む。

さらに`0x50D13C`のcaller側では、`0x50D330`より先に`Scene+0xC0`関連のゲーム処理が行われ得る。ただし`0x50D13C`は5つのE3 Nerveから共通利用されるので、**その入口で無条件にObserver Quiesceを発動しない**。当面のE3 hookは診断に限定し、将来の実地形借用許可の前に早期副作用／識別ゲートを別途確認する。

## 6. 再現（read-only）

~~~bash
# hash照合済みmain-100から展開したtext.o（AArch64）を使う
llvm-objdump -d --start-address=0x50b2c0 --stop-address=0x50b370 text.o
llvm-objdump -d --start-address=0x50c958 --stop-address=0x50c9c0 text.o
llvm-objdump -d --start-address=0x50d330 --stop-address=0x50d3f0 text.o
llvm-objdump -d --start-address=0x50bafc --stop-address=0x50bb78 text.o
llvm-objdump -d --start-address=0xa2bbb0 --stop-address=0xa2bc8c text.o
~~~

`scripts/verify_observer_research.py`に代表命令と2つのGOT指示先のread-onlyガードを追加。**実行時のStage破棄競合やreader終了の実証ではない**。
