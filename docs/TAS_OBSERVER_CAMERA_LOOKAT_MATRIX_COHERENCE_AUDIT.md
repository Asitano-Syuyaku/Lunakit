# TAS観賞用カメラ — LookAtCameraのvector/matrix二重保持と描画前の整合性

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100` / LunaKit `feature/tas-observer-camera`。**NSO静的解析のみ。C++変更・ゲーム/Yuzu/実機実行なし。**

[StageScene stack Cameraの二重consumer](TAS_OBSERVER_CAMERA_SINGLE_PASS_STACK_CAMERA_CONSUMERS_AUDIT.md)で主描画`ViewRenderer::drawView`と後続`ChromakeyDrawer`が同じ一時Cameraを使うことを確認した。本資料では、**そのカメラオブジェクトのどのフィールドがGPU行列として読み取られるか**を追跡する。結果、`sead::LookAtCamera`はベクトル三組と計算済み3x4 view行列を**別領域に持つ**。単にpos/at/upだけ変えても、描画側が読むmatrixが同時に再計算されるとは限らない。

## 1. バイナリ固定と根拠

- [B] ユーザー提供NSOの実ARM64命令・動的シンボル、[D] OdysseyDecomp固定ソース、[I] 実装前の条件付き設計判断。TASズレ・表示破綻は実行観測していない。
- NSO SHA256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1` +16ゼロ、text VA0 SHA256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。
- [OdysseyDecomp固定コミット `696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)の[ViewRenderer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Draw/ViewRenderer.h)と[StageScene.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/src/Scene/StageScene.cpp)。`sead::LookAtCamera`内部のfield layoutは**本NSOの実命令**から取得。

## 2. LookAtCameraのレイアウトをコンストラクタから確定 [B]

`sead::LookAtCamera::LookAtCamera(Vector3f const& eye, Vector3f const& at, Vector3f const& up)` VA`0x75C144`、size`0xF0`。

| `LookAtCamera` offset | コンストラクタ`0x75C144`が示す内容 | 検証 |
| --- | --- | --- |
| `+0x00` | polymorphic vptr | `0x75C194`で`_ZTV... +0x10` |
| `+0x08..+0x37` | 基底`sead::Camera`の3x4 matrix保存領域（48 bytes） | `0x75C160–0x75C184`の`memcpy(0x30)`、`StageScene::drawMain`の同範囲コピー |
| `+0x38..+0x43` | camera位置/eyeの`Vector3f` | 引数`x1`から`0x75C198–0x75C1A4`で12-byte copy |
| `+0x44..+0x4F` | 注視点/at`Vector3f` | 引数`x2`から`0x75C1A8–0x75C1B4`で12-byte copy |
| `+0x50..+0x5B` | up`Vector3f` | 引数`x3`から`0x75C1B8–0x75C1C4`でcopyし、`0x75C1C8–0x75C220`で長さを計算・非ゼロなら正規化 |

`+0x38,+0x44,+0x50`は推測のみでなく、関数の引数`x1/x2/x3`を各12バイトへstoreする実装で裏付けられる。[B]

`StageScene::drawMain`はこのレイアウトと対応し、純正view0`LookAtCamera`の`+0x08から0x30 bytes`、次いで`+0x38から0x24 bytes`をそれぞれstackコピーする`0x4CCBA4/0x4CCBC4`を持つ。[stack consumer監査](TAS_OBSERVER_CAMERA_SINGLE_PASS_STACK_CAMERA_CONSUMERS_AUDIT.md)。**つまりmatrixも3ベクトルもコピー済み**。[B]

## 3. doUpdateMatrixは3ベクトルを読む別の計算メソッド [B]

`sead::LookAtCamera::doUpdateMatrix(Matrix34f* out) const` VA`0x75C238`、size`0x1B0`。

~~~asm
75c250: mov x20,x0              ; this
75c254: ldp s0,s1,[this,#0x38] ; eye.x,eye.y
75c258: ldp s3,s2,[this,#0x44] ; at.x,at.y
...
75c26c: ldr s4,[this,#0x40]    ; eye.z
75c270: ldr s5,[this,#0x4c]    ; at.z
75c278: b.eq 0x75c3d0         ; **eye==atなら早期にreturn**
...
75c2d4: ldr s3,[this,#0x58]    ; up.z
75c2d8: ldp s0,s1,[this,#0x50] ; up.x,up.y
...
75c364: stp s12,s13,[out]     ; **Matrix34f*出力**
75c368: stp s9,s10,[out,#0x20]
...
75c3cc: stp s8,s0,[out,#0x28]
~~~

このメソッドは`x1=Matrix34f* out`を受けるので、**変えたベクトルから計算済みmatrixを別領域へ書き込む処理**。[B] また`eye==at`なら早期returnする。観賞用カメラが注視点と完全一致するケースに対する独自の有効なフォールバック設計が必要。[I]

注視方向とupが平行に近いケースも正規化条件を監査する必要がある。`up`そのものはコンストラクタで長さを正規化するが、`doUpdateMatrix`が作るcross方向がゼロに近いときの実数値は別途検証する。[B/I]

## 4. GPU view更新はvectorを再計算せずmatrix+0x08を直接渡す [B]

`ViewRenderer::drawView`の`0x87E788`は`GraphicsSystemInfo::updateViewGpu(0x879C98)`へ`Camera*`を渡す。

~~~asm
879cb4: mov x19,x3     ; Projection const*
879cb8: mov x20,x2     ; Camera const*
879cc8: add x23,x20,#0x08 ; **Camera+0x08 のmatrixへのポインタ**
...
879ce0: mov x1,x23
879ce4: mov x2,x19
879ce8: bl 0xbcabd8    ; view/projection related matrix setup
...
879da0: mov w1,w21      ; view index
879da4: mov x2,x23      ; **その同じCamera+0x08 matrix**
879da8: mov x3,x24      ; projection-derived matrix
879dac: bl 0x94cf08     ; ModelOcclusionCullingDirector::updateViewGpu
~~~

`OcclusionQueryDrawer::calcView(0xBCA550)`は、そこから渡された2つのmatrixを直接読み、[GPU view record監査](TAS_OBSERVER_CAMERA_OCCLUSION_GPU_VIEW_RECORD_ALIAS_AUDIT.md)の`0xC8/view`の保存領域にwrite/flushする。[B]

**重要**：`GraphicsSystemInfo::updateViewGpu`のこの経路に`LookAtCamera::doUpdateMatrix`を呼ぶ命令はない。したがって、`StageScene::drawMain`内のstack`LookAtCamera`に対して**`+0x38/+0x44/+0x50`のベクトルだけ書き換え、`+0x08`のmatrixを更新しない**と、少なくともこのGPU subsystemは**元のTAS視点由来の行列**を読むことになる。[B/I] ゲーム本体のCameraがフレーム中に常に自動で再計算してくれるとの前提は置かない。

## 5. Projectionも単なる4 floatではない [B]

`StageScene::drawMain`は`0x4CCBDC`で`al::Projection::Projection(al::Projection const&)` VA`0x9C0060`を呼び、元のview0投影から**別のstack Projectionオブジェクトを構築**する。[B]

`0x9C0060–0x9C01F4`のコピーコンストラクタでは、元projectionの`getTop/getBottom/getLeft/getRight/getNear/getFar`を読み`0x9C0308 al::Projection::setProjTBLRNF`で再設定し、`0x75F4E0 sead::Projection::getDeviceProjectionMatrix`によりmatrix類を生成・コピーする。[B] 単にFOVの単独floatだけを差し替えても、**投影行列・device projection・内部キャッシュが一致するとは保証できない**。[I]

したがって観賞用独自FOVやnear/farを採用する場合、`Camera`側のview matrixと`Projection`側のperspective/depth/device matrixを**別々に正しく構築・更新する必要**がある。

## 6. 実装前ゲート [I]

- **不採用**：`SceneCameraInfo.view0`のeye/at/upを書換。gameplay cameraのStageSwitch/LOD/Clipping/入力へ影響し得る。
- **不採用**：stack側の`LookAtCamera+0x38/+0x44`だけを書換え、`Camera+0x08`のmatrixを元のまま使う。少なくともGPU subsystemは旧行列を読み得る。
- **候補**：ゲーム用のview0をコピーし、observer専用のeye/at/upから**整合するview matrix**を計算してstack Cameraに設定。Projectionが異なるならstack Projectionの全行列も整合させる。ただし方法・ABI・寿命・更新中の再入/描画時のGPU feedbackは未証明。
- **描画範囲**：同じstack Camera/Projectionは後続の`ChromakeyDrawer`も読むことを[二重consumer監査](TAS_OBSERVER_CAMERA_SINGLE_PASS_STACK_CAMERA_CONSUMERS_AUDIT.md)で確定。複数consumer全体で視点を一致させる。
- **GPU結果**：整合行列を供給したとしても、共有occlusion entry/view0は観賞用へ上書きされ、CPU-side ModelCtrlの表示/effectにフィードバックし得る。表示正確性とTAS非干渉は別の未解決P0。

## 7. 読み取り専用再現

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)でhash一致を確認した`text.o`を使用:

~~~bash
llvm-objdump -d --start-address=0x75c144 --stop-address=0x75c234 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x75c238 --stop-address=0x75c3e8 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x879cb4 --stop-address=0x879db0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x9c0060 --stop-address=0x9c01f4 /tmp/observer-nso-audit/text.o
~~~

以下のread-only命令チェックは本NSO上で実施:

~~~python
from pathlib import Path
from struct import unpack_from
from hashlib import sha256
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
words={
  0x75C198:0xB9400AC8,0x75C19C:0xB9004268,
  0x75C1A8:0xB9400AA8,0x75C1AC:0xB9004E68,
  0x75C1B8:0xB9400A88,0x75C1BC:0xB9005A68,
  0x75C254:0x2D470680,0x75C258:0x2D488A83,
  0x75C364:0x2D00366C,0x75C368:0x2D042A69,
  0x879CC8:0x91002297,0x879DA4:0xAA1703E2,
  0x879DAC:0x94034C57,0x4CCBDC:0x9413CD21
}
for a,w in words.items():assert unpack_from('<I',t,a)[0]==w,hex(a)
print('PASS: eye/at/up separate from Camera matrix, GPU reads matrix+0x08')
~~~

**限定結論**：単一描画方式に必要なのは単純な`pos/at`差替えでなく、**sead::LookAtCameraの3ベクトル・3×4行列とProjection行列の整合性**。これはTAS非干渉の前に解決すべき**描画機能の正当性**のP0であり、現時点で動作確認済みのコードはない。
