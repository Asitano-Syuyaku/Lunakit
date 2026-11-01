# TAS観賞用カメラ — ModelDrawerBufferUpdateからModelCtrl/G3Dへの実書き込み境界

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。**NSO静的逆アセンブルのみ、C++実装変更・ゲーム/Yuzu/実機実行なし**。

[非同期描画バッファ・display list監査](TAS_OBSERVER_CAMERA_DRAWBUFFER_ASYNC_DISPLAYLIST_AUDIT.md)は、`ModelDrawerBase::getDrawBufferIndex`が共有counterを読むこと、およびworkerが共有`ExecuteDirector::draw("モデル描画バッファ更新")`を実行することを確認した。本書は**その描画tableからModelCtrlに到達した後、何を計算・変更するか**をNSO命令と動的シンボルで確認する。

## 1. 証拠固定

- [B] 本NSO ARM64命令・動的シンボル、[D] OdysseyDecomp固定ソース、[I] 設計推論。**実ゲームでの非同期race/TASズレは未観測**。
- main-100 SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID: `3ca12dfaaf9c82da064d1698df79cda1` + 16ゼロ。
- 展開text VA`0` size`0xBF1838` SHA-256: `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。rodata SHA`f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`、data SHA`761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。
- [OdysseyDecomp固定commit`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)、[ActorExecuteFunction.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Project/LiveActor/ActorExecuteFunction.cpp)、[ModelDrawBufferUpdater.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Model/ModelDrawBufferUpdater.h)、[Scene.cpp L48–75](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Scene/Scene.cpp#L48-L75)。
- `ModelDrawerBufferUpdate::draw`、`ModelCtrl::updateModelDrawBuffer`の完全な.decomp実装は固定版に見つからないため、**内部動作はNSO実命令を優先**。

## 2. 専用draw tableからModelCtrlへ [B]

~~~text
ModelDrawBufferUpdater::executeUpdateAsync    0x941D64
 └─ ExecuteDirector::draw("モデル描画バッファ更新")   BL 0x891A28 at 0x941D80
     └─ ModelDrawerBufferUpdate::draw()       0x9425A4 (vtable dispatch、上記からの直BLなし)
         ├─ ModelDrawerBase::isDraw           BL 0x942564 at 0x9425B8
         ├─ ModelDrawerBase::getDrawBufferIndex   BL 0x942508 at 0x9425C4
         └─ for each registered ModelCtrl* in this+0x40 / count +0x3C
             └─ ModelCtrl::updateModelDrawBuffer(int)   BL 0x93FE7C at 0x9425E8
~~~

`ModelDrawerBufferUpdate::draw`は自身`+0x3C`のlist件数が1以上の場合、`+0x40`のModelCtrl*の配列を走査する。`ModelDrawerBase::getDrawBufferIndex`は`drawer+0x28`の`ModelDrawBufferCounter*`の`+0x04`を読み`w0`に返す。したがって、対象ModelCtrlに渡す`w1`は**observer専用のbuffer番号でなく、純正のcurrentDrawBuffer値**。[B]

`ModelCtrl::updateModelDrawBuffer(0x93FE7C)`を直接BLするのは、本.textの全BLスキャンでは`0x9425E8`の1件。virtual等を含めると全呼出し元の数ではない。

### 2.1 共有DrawBufferCounterは三重化、初期値0 [D/B]

[LiveActorKit.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/LiveActor/LiveActorKit.h)の型宣言:

~~~cpp
struct ModelDrawBufferCounter {
    s32 maxDrawBuffer = 3;
    s32 currentDrawBuffer = 0;
};
~~~

[ActorExecuteFunction.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Project/LiveActor/ActorExecuteFunction.cpp)は:

~~~cpp
counter->currentDrawBuffer =
    (counter->currentDrawBuffer + 1) % counter->maxDrawBuffer;
~~~

[ModelDrawerBase.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Model/ModelDrawerBase.h)は`const ModelDrawBufferCounter* mModelDrawBufferCounter`をメンバーとして保持。実NSO`getDrawBufferIndex(0x942508)`は`[drawer+0x28]→[counter+0x04]`を読む（固定ヘッダの`void getDrawBufferIndex()`宣言とは戻り値型が一致しないため**実ABIはNSOを採用**）。[B/D]

**3バッファであることと、各GPUモデルが常に3本の同一形式のバッファを持つことは別**。各モデル内の`ModelCtrl+0x158`の意味/初期値や、GPU側のbuffer ownershipは引き続き監査が必要。観賞用描画のため共有counterを進めない。[I]

## 3. ModelCtrl::updateModelDrawBufferはread-onlyではない [B]

`al::ModelCtrl::updateModelDrawBuffer(int)` VA`0x93FE7C`、size`0x150`。関数内:

| VA | 対象 / 条件 | 動的シンボル・意味 |
| --- | --- | --- |
| `0x93FE9C` | `al::isUsingPrepassCullingModelCtrlClear` | prepass cullingのflagを照会 |
| `0x93FED0` | 各`ModelShapeCtrl` | `tryClearPrepassCullingIndirectData(0x94EFD8)` |
| `0x93FEE4` | `ModelCtrl+0x15C` | 0なら骨格等の再計算経路をスキップ |
| `0x93FF64` | `nn::g3d::ModelObj::CalculateView` | `0xB1A1FC`、buffer index=引数を渡す |
| `0x93FF80` | `nn::g3d::ModelObj::CalculateSkeleton` | `0xB1A1F4` |
| `0x93FF8C` | `nn::g3d::ModelObj::CalculateShape` | `0xB1A3A8` |
| `0x93FF98` | `nn::g3d::ModelObj::CalculateMaterial` | `0xB1A44C` |
| `0x93FFA4` | `al::ModelCtrl::tryUpdateModelAdditionalInfoUbo` | `0x93F848`、追加情報をGPU向けに更新 |
| `0x93FFB0` | `str w8,[ModelCtrl+0x15C]` | **元の値から1減算したものを保存** |

`0x93FF64`へ入るループは`ModelObj+0x18`に保持されたview数に応じて`CalculateView`を繰り返す。`CalculateSkeleton/Shape/Material`には`w1=bufferIndex`を与える。[B] `ModelCtrl+0x15C`は**再計算回数に関係する整数**と読むのが妥当だが、正式なフィールド名・どこで増加するかは別監査。名前や単位を勝手に確定しない。

~~~asm
93fee4: ldr w8,[x19,#0x15c] ; remaining update counter?
93fee8: cbz w8,0x93ffb4
...
93ff5c: stp q5,q2,[sp,#0x10]
93ff60: stp q0,q3,[sp,#0x30]
93ff64: bl  0xb1a1fc      ; nn::g3d::ModelObj::CalculateView
...
93ff80: bl  0xb1a1f4      ; CalculateSkeleton
93ff8c: bl  0xb1a3a8      ; CalculateShape
93ff98: bl  0xb1a44c      ; CalculateMaterial
93ffa4: bl  0x93f848      ; tryUpdateModelAdditionalInfoUbo
93ffa8: ldr w8,[x19,#0x15c]
93ffac: sub w8,w8,#1
93ffb0: str w8,[x19,#0x15c] ; **ModelCtrl自体の状態を変更**
~~~

この通り、**同一buffer indexに対して追加で`updateModelDrawBuffer`を呼べば、`ModelCtrl+0x15C`の値が余分に減算され得る**。[B/I] 再計算がguardedであるため、毎回必ず変更されるとは言わない。

## 3.1 `ModelCtrl+0x15C`の生産者はModelCtrl::calc [B]

後続の追跡で`ModelCtrl+0x15C`がどこで再設定されるかを確定した。

~~~text
al::ModelKeeper::calc(Matrix34f const&,Vector3f const&)  0x94C428
  0x94C514: BL al::ModelCtrl::calc(Matrix34f const&,Vector3f const&) 0x9413F8
      ├─ モデルワールド行列等を更新し、必要ならOcclusionQuery::update
      └─ 0x941510: ldr w8,[ModelCtrl,#0x158]
         0x941514: str w8,[ModelCtrl,#0x15C]  ← **再初期化**
                             ↓
al::ModelDrawerBufferUpdate::draw()   0x9425A4
  0x9425E8: BL al::ModelCtrl::updateModelDrawBuffer(int) 0x93FE7C
      └─ 0x93FFA8–0x93FFB0: count > 0なら[ModelCtrl+0x15C]--  ← **消費**
~~~

`ModelCtrl::calc`の`0x941504–0x94150C`は、`ModelCtrl+0x430`に`ModelOcclusionQuery`が存在すれば`ModelOcclusionQuery::update(0x94D010)`も呼び得る。同じ`ModelKeeper::calc`の入力からカメラ/描画判定に使うデータにも更新が波及する。[B]

`+0x158`のフィールド名と「何回分を意図した値か」は未同定。ただし`+0x15C`は`calc`でコピーされ、その後`updateModelDrawBuffer`で0まで消費される**明確な生産/消費関係**。[B] これにより、追加パスで同じModelCtrlを更新すると、**正規のG3D描画buffer更新のために用意された回数を余分に消費する可能性**がある。[I]

さらに固定モデルの別経路も存在する:

~~~text
al::tryInitFixedModelGpuBuffer(LiveActor*) 0x8DFE0C
  ...
  0x8DFE70: BL al::ModelCtrl::updateGpuBufferAll() 0x93FFCC
      0x93FFE4: ldr w8,[ModelCtrl,#0x158]
      └─ [0,+0x158) の各buffer indexに対し
           nn::g3d::ModelObj::CalculateView/Skeleton/Shape/Material
           al::ModelCtrl::tryUpdateModelAdditionalInfoUbo
~~~

これは`updateModelDrawBuffer(int)`の単なる別名ではなく、`ModelCtrl+0x158`の**全indexを走査する別関数**。[B] 任意のobserver draw passからこの初期化用関数を呼ぶと、独立したread-onlyレンダリングにはならない。

再検証:

~~~bash
llvm-objdump -d --start-address=0x94c4f8 --stop-address=0x94c528 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x941504 --stop-address=0x941528 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x8dfe50 --stop-address=0x8dfe78 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x93ffcc --stop-address=0x9400d4 /tmp/observer-nso-audit/text.o
~~~

次の実ワードもNSOから一致: `0x94C514=0x97FFD3B9`、`0x941510=0xB9415A68`、`0x941514=0xB9015E68`、`0x8DFE70=0x94018057`、`0x93FFE4=0xB9415A68`、`0x94006C=0x94076864`、`0x9400AC=0x97FFFDE7`。[B]

## 4. 追加情報用UBO更新にもCPU側のstoreがある [B]

`ModelCtrl::tryUpdateModelAdditionalInfoUbo(int)` VA`0x93F848`、size`0x254`。`ModelCtrl+0x150`がnonnullなら:

~~~asm
93f888: strb w1,[x20,#0x41] ; indexed UBO state内のcurrent view/buffer byte
93f8a4: str x8,[x20,#0x10] ; linked buffer pointer/offset
...
93fa78: bl 0x7735d0      ; agl::GPUMemAddrBase::flushCPUCache
~~~

間に`0x783F58`への複数BLがあり、UBOへの追加情報（整数や行列を含む）を準備する。`0x93FA78`のcache flushの存在から**CPU→GPU用bufferの書込を確実に伴う**と判断できるが、下流の`0x783F58`の全write setは未確認。[B/I]

つまり`ModelDrawBufferUpdater`のテーブルが再実行されると、**本体`ModelCtrl`のカウンタだけでなく、G3DとUBO側の状態も再計算され得る**。これは全actorのNerve・物理を必ず更新するという意味ではないが、共有のGPU/CPU model bufferの時系列を変える。

## 5. 追加drawパスを設計する場合に区別する3操作 [I]

1. **描画データの更新**: `ModelDrawerBufferUpdate::draw` / `ModelCtrl::updateModelDrawBuffer`。ゲーム用共有state・カウンタ・UBOに書くため、**observer用に二重実行しない**。
2. **既存draw listの実行**: `ViewRenderer::drawView` → `ExecuteDirector::draw` 等。ゲーム用listの再実行でも、GPU occlusion結果やshadow/effect stateを変え得る。**上記1を呼ばなければ安全という証明にはならない**。[GPU triple slot監査](TAS_OBSERVER_CAMERA_OCCLUSION_TRIPLE_SLOT_VIEW_MASK_AUDIT.md)参照。
3. **完成済みモデルデータの参照/複製**: observer専用render list / visual proxyに必要な最小dataを取り込む設計候補。現状どのCPU buffer/GPU resourceを借用・複製するか未確定。**本体`ModelCtrl`、表示clip flag、共有counterを変えない**ことが前提。

**TAS不変性への示唆**: 画面外actorに対して独自描画を行う必要があるなら、`onDrawClipping`や`endClipped`も本体のmovement executor/sensorに副作用があるため使わない。[draw clipping監査](TAS_OBSERVER_CAMERA_DRAW_CLIPPING_GAMEPLAY_GATE_AUDIT.md)を参照。

## 6. オフライン再現

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)に従い提供NSOをハッシュ確認・LZ4展開し、`text.o`を作る。ゲームは実行しない。

~~~bash
llvm-objdump -d --start-address=0x9425a4 --stop-address=0x94260c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x93fe7c --stop-address=0x93ffcc /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x93f848 --stop-address=0x93fa9c /tmp/observer-nso-audit/text.o
~~~

短縮したread-only instruction / BL guard:

~~~python
from pathlib import Path
from struct import unpack_from
from hashlib import sha256
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
words={
  0x9425c4:0x97ffffd1,0x9425e8:0x97fff625,
  0x93fee4:0xb9415e68,0x93fee8:0x34000668,
  0x93ff64:0x940768a6,0x93ff80:0x9407689d,
  0x93ff8c:0x94076907,0x93ff98:0x9407692d,
  0x93ffa4:0x97fffe29,0x93ffb0:0xb9015e68,
  0x93f888:0x39010681,0x93f8a4:0xf9000a88,
  0x93fa78:0x97f8ced6}
for va,word in words.items():assert unpack_from('<I',t,va)[0]==word,hex(va)
def branch(va):
 w=unpack_from('<I',t,va)[0]
 assert w&0x7c000000==0x14000000
 d=w&0x3ffffff
 if d&(1<<25):d-=1<<26
 return va+4*d
for source,target in {0x9425e8:0x93fe7c,0x93ff64:0xb1a1fc,
                      0x93ff80:0xb1a1f4,0x93ff8c:0xb1a3a8,
                      0x93ff98:0xb1a44c,0x93ffa4:0x93f848,
                      0x93fa78:0x7735d0}.items():
 assert branch(source)==target,hex(source)
print('PASS ModelCtrl buffer index, G3D/UBO calls, mutable update counter')
~~~

**未解決**: `ModelCtrl+0x15C`のセット元とライフサイクル、`nn::g3d`内部で計算済みbufferがいつGPU描画側に使われるか、GPU/CPUキャッシュの非同期な使用区間、viewごとの独立引数による完全分離可否。**非干渉成立は未証明**。
