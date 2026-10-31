# TAS観賞用カメラ — 描画バッファの非同期更新・display list再生成とrender-onlyの境界

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。**NSOとOdysseyDecomp固定コミットの静的解析のみ、C++変更・ゲーム/Yuzu/実機実行なし**。

[遠方Actorのdraw clippingとmovement副作用](TAS_OBSERVER_CAMERA_DRAW_CLIPPING_GAMEPLAY_GATE_AUDIT.md)の次のP0「メインactorの移動フラグを触らずに既存model draw bufferだけ流用できるか」を調べた。**描画buffer自体が独立の非同期更新プロトコルを持ち、display listもグローバル状態によって再生成される**ことを特定した。既存のupdate関数の再呼出しは観賞用render-only APIではない。

## 1. 証拠・対象

- [B] 実NSO命令・動的シンボル・rodata文字列、[D] OdysseyDecomp固定ソース、[I] 非干渉設計上の含意。**実行中にレース/非同期ズレが発生したことの証明ではない**。
- main-100 SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1`＋16ゼロ。
- text SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、rodata SHA-256 `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`、data SHA-256 `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。
- [OdysseyDecomp固定コミット`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)
- [ModelDrawBufferUpdater.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Model/ModelDrawBufferUpdater.h)、[ModelDisplayListController.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Model/ModelDisplayListController.h)、[ActorExecuteFunction.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Project/LiveActor/ActorExecuteFunction.cpp)、[Scene.cpp L48–75](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp#L48-L75)、[ExecutorListActorModelDraw.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Execute/ExecutorListActorModelDraw.h)、[LiveActorKit.cpp L84–112](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/LiveActorKit.cpp#L84-L112)。

## 2. draw-buffer更新は専用workerを起動・Eventで待つ [B/D]

| NSO関数 | VA / size | 実体 |
| --- | --- | --- |
| `ModelDrawBufferUpdater::ModelDrawBufferUpdater` | `0x941C54` / `0x110` | EventとDelegateThreadを生成、ExecuteDirector*を`this+0x10`に保存 |
| `ModelDrawBufferUpdater::executeUpdateAsync` | `0x941D64` / `0x30` | 共有ExecuteDirectorで`draw("モデル描画バッファ更新")`を実行し、Eventをsignal |
| `ModelDrawBufferUpdater::tryUpdateAsync` | `0x941E04` / `0x40` | Event reset → DelegateThreadのvirtual executeAsync、trueを返す |
| `ModelDrawBufferUpdater::waitAsync` | `0x941E44` / `0x8` | Event::waitへtail branch |
| `ModelDisplayListController::update` | `0x941878` / `0x188` | graphics/model groupの状態差で内部再生成カウンタを設定、モデルを巡りrecreateDisplayList可能 |

`executeUpdateAsync`:

~~~asm
941d74: ldr x0,[x19,#0x10]  ; shared ExecuteDirector*
941d78: adrp x1,0x1868000
941d7c: add x1,x1,#0xf89  ; rodata = "モデル描画バッファ更新"
941d80: bl 0x891a28       ; ExecuteDirector::draw(char const*)
941d84: ldr x0,[x19]     ; Event*
941d90: b 0xb644b4       ; sead::Event::setSignal()
~~~

rodata VA`0x1868F89`のUTF-8文字列はバイナリそのものから確認。`tryUpdateAsync`は`0x941E18 BL 0xB644BC`でEvent::resetSignalした後、`0x941E30`の**DelegateThread仮想関数**を呼ぶ。`waitAsync`は`0x941E48 B 0xB64480`、Event::wait。[B]

[ActorExecuteFunction.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Project/LiveActor/ActorExecuteFunction.cpp)の`executeUpdateDrawBuffer`は`tryUpdateAsync`、`waitUpdateDrawBuffer`は`waitAsync`に対応する。[D]

### 純正Scene::movementの順序 [D]

[Scene.cpp L48–75](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp#L48-L75)の一部:

~~~text
Scene::movement:
  incrementDrawBufferCounter
  SceneStopCtrl/ScreenCoverCtrl updates
  waitUpdateDrawBuffer              ← 既存worker待ち
  AudioDirector::updatePre
  updateNerve / control             ← scene/actor gameplay
  AudioDirector::updatePost
  waitUpdateCalcView                ← 他coreのview更新を待つ
  ModelDisplayListController::update
  executeUpdateDrawBuffer           ← 次draw-buffer worker起動
  ModelOcclusionCullingDirector::calc
~~~

この更新は**描画要求の同期契約の一部**であり、scene gameplayの前後に跨っている。[D] observer用に`tryUpdateAsync`を追加すると、**共有ExecuteDirector**で同じdraw tableを再実行しEventをresetする。[B/I] 追加呼出しが常にraceになるとは言えないが、重複更新がread-onlyではないことは明確。

## 3. display list再作成はModelGroupを通じ複数modelに作用 [B]

`ModelDisplayListController::update` `0x941878`は`GraphicsSystemInfo`の状態を参照。GPU shader/shadow/occlusionの複数条件が変わると、`controller+0x20`の内部カウンタ/要求段階を1～3以上に設定し得る (`0x9418B4–0x941990`)。その後`0x941994–0x9419F0`:

~~~asm
9419a4: ldr x8,[controller]      ; ModelGroup*
9419a8: ldr w20,[x8,#0x8]       ; ModelGroup の対象数
9419b4: ldr x8,[x8,#0x10]      ; actor/model entry array
9419bc: ldr x0,[x8,#0x10]      ; ModelCtrl*
9419c0: bl 0x940184           ; ModelCtrl::recreateDisplayList
...                           ; 他モデルにも同じ呼出し
~~~

`ModelCtrl::recreateDisplayList(0x940184)`は`ModelCtrl+0x388`のオブジェクトを取得して`0x941B34`へtail Bする。**全モデルのdisplay list作成契約をさらに辿らなければ、観賞用描画で再生成を安全に行えるとは言えない**。[B/I]

特にグラフィックス環境やカメラを変えてから`ModelDisplayListController::update`を**余分に呼ぶ案**は、共有モデルすべてに作用する可能性がある。

## 4. ExecutorDrawは登録済みactorのvirtual drawを呼ぶ [B/D]

`ExecutorActorDraw::execute` `0xA5E6F4`は自身`+0x18`の登録済みactor配列を走査し、各actorのvtable`+0x48`を`blr`する (`0xA5E714–0xA5E728`)。この関数には**観賞用render専用の独立actorリストを組み立てるコードはない**。[B]

また`ExecutorListActorModelDrawBase::executeList` `0x89426C`は自身の`+0x18`に登録された`ModelDrawerBase*`を巡り、各ModelDrawerのvptr`+0x18`へ`blr` (`0x8942B8–0x8942C8`)する。こちらも登録済みの純正listを使用する。[B/D]

`ExecutorListActorModelDrawBase::registerActorModel` `0x8940FC`では、同名entryを探して再利用し、なければmodel drawerを新規生成してlistに登録するなど、**登録に伴うlistの書き換え**がある。[B]

したがって「既存model drawerのリストをもう一度描画する」「追加registerActorModelする」は、それだけで**主TASの描画・更新リストが不変**という保証にはならない。[I] 一方、これらは描画データの構成に関わる関数であり、すべてがgameplayのmovementを直接変更すると主張するわけではない。

## 4.1 ModelDrawerBaseは共有ModelDrawBufferCounterの現在値を直接読む [B/D]

さらに`ModelDrawerBase::setDrawInfo` (`0x9420C4`、size`0xC`) の引数登録を追跡：

~~~asm
9420c4: stp x2,x3,[x0,#0x20] ; x2=GraphicsSystemInfo*、x3=ModelDrawBufferCounter*
9420c8: stp x1,x4,[x0,#0x10] ; x1=DrawContext*、x4=ModelKeeper*
~~~

`ModelDrawerBase::getDrawBufferIndex` (`0x942508`、size`0xC`):

~~~asm
942508: ldr x8,[x0,#0x28] ; drawerに保存したModelDrawBufferCounter*
94250c: ldr w0,[x8,#0x4]  ; **counter->currentDrawBuffer**
942510: ret
~~~

[ActorExecuteFunction.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Project/LiveActor/ActorExecuteFunction.cpp)の`incrementDrawBufferCounter`は:

~~~cpp
counter->currentDrawBuffer =
    (counter->currentDrawBuffer + 1) % counter->maxDrawBuffer;
~~~

これで**renderer側`ModelDrawerBase`は独立のindexを持たず、共有`ModelDrawBufferCounter`の現在値を直接読む**ことが確定。[B/D] Observer用の描画でcounterを進める方式は本来の描画bufferの順序を変更し得る。[I] 逆に「counterを触らずに再描画する」場合でも、直前のdraw-buffer workerが参照先を更新中でないこと・GPUの読取り先寿命が適正であることを別途保証する必要がある。

再現:

~~~bash
llvm-objdump -d --start-address=0x9420c4 --stop-address=0x9420d0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x942508 --stop-address=0x942514 /tmp/observer-nso-audit/text.o
~~~

`0x9420C4=0xA9020C02`、`0x9420C8=0xA9011001`、`0x942508=0xF9401408`、`0x94250C=0xB9400500`も提供.textのワードと一致。[B]

## 5. TAS非干渉への設計判断 [I]

- **不採用**: observerの描画のため`ModelDrawBufferUpdater::tryUpdateAsync`を余分に呼ぶ。Event、共有thread、draw table、モデルのbuffer更新タイミングが変わる。
- **不採用**: `ModelDisplayListController::update`をobserver cameraで再実行。main ModelGroupとdisplay-list再生成要求を触る。
- **不採用**: 遠方アクターの表示復活を`onDrawClipping`で行う。[draw clip監査](TAS_OBSERVER_CAMERA_DRAW_CLIPPING_GAMEPLAY_GATE_AUDIT.md)の通り、movement executorとhit sensorsを更新する。
- **候補（安全性未証明）**: 正規updateが完了した時点で、observer独自のrecord済みModelCtrl/poseと独自draw listを参照する追加描画。ただし**カリング済みactorの最新animation/pose/リソースが存在する保証はない**。GPU occlusion・shadow・uniform/pipelineも共有され得る。
- **候補（安全性未証明）**: main actorのsimulationを触らないobserver-owned visual proxy。ただしメモリ、モデル・material、モーション複製コスト、GPUリソース要求やフレーム時間は別P0。

**補足**: `Scene::movement`の`incrementDrawBufferCounter`は専用`ModelDrawBufferCounter`のcurrentを`(current+1)%maxDrawBuffer`で進める[D]。observer側が同じcounterをもう1回進めれば既存のGPU/CPU buffer ping-pongの時系列が変わる恐れ。[I] 追加描画でどのbufferを読めばよいかは別監査が必要。

## 6. 再現（ゲーム非実行）

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)で全ハッシュを照合してから`text.o`を使用:

~~~bash
llvm-objdump -d --start-address=0x941c54 --stop-address=0x941e4c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x941878 --stop-address=0x941a00 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xa5e6f4 --stop-address=0xa5e744 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x89426c --stop-address=0x8942e8 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x8940fc --stop-address=0x89421c /tmp/observer-nso-audit/text.o
~~~

`/tmp/observer-nso-audit/check_drawbuffer_async.py`で**text SHA、13命令ワード、5 direct B/BL target、rodata内文字列「モデル描画バッファ更新」一致がすべてPASS**。短縮チェック:

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
for a,w in {0x941d80:0x97fd3f2a,0x941d90:0x140889c9,
            0x941e18:0x940889a9,0x941e48:0x1408898e,
            0x9419c0:0x97fff9f1,0xa5e724:0xd63f0100}.items():
    assert unpack_from('<I',t,a)[0]==w,hex(a)
print('PASS: shared draw table async/event/display list')
~~~

## 7. 残存P0

1. `ModelDrawBufferCounter`の実更新箇所、描画コマンドがcurrent/previous bufferを参照するタイミング、observer追加passがどちらを読めるか。
2. `ModelCtrl::recreateDisplayList`の下流`0x941B34`の全write setと、GPU resourceの再生存期間。
3. 完全に別のrender-only draw listが既存`ExecuteDirector`を変更せず構成できるか。動的actorのアニメーション、clip済みactorのデータ不鮮明さとの折合い。
4. [GPU occlusion triple slot/view mask監査](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md)、[render view slot容量監査](TAS_OBSERVER_CAMERA_RENDER_SLOT_CAPACITY_NULL_AUDIT.md)と連続的に検証。TAS再生一致は未実行。

**限定結論**: draw-buffer/モデルdisplay-listもグローバルの非同期状態機械。純正更新関数の二度呼びではrender-only分離は達成できない。C++変更は行わない。
