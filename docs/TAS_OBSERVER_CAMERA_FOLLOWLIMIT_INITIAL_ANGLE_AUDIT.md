# TAS観賞用カメラ — FollowLimit::startの初期角度選択とCameraViewInfo参照

調査日：2026-11-01。対象：SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。C++変更・ゲーム/実機/Yuzu実行**なし**。静的逆アセンブルのみ。

本資料は、[CameraStartInfo生成元監査](TAS_OBSERVER_CAMERA_STARTINFO_PROVENANCE_AUDIT.md)で確定した「旧ticketなし → default CameraStartInfoで`appear`を呼ぶ」と、[既存start・レール監査](TAS_OBSERVER_CAMERA_VTABLE_RAIL_START_AUDIT.md)で未解決だった**初回FollowLimit::startの角度選択**を接続する。特に**ViewInfo由来の開始時姿勢**を検証する。

**証拠**：[B] 本NSOの実命令・動的シンボル、[D] OdysseyDecomp固定コミット、[I] 設計判断。TAS非干渉の完成証明ではない。

## 1. 出典・対象アドレス

- NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`
- Build ID `3ca12dfaaf9c82da064d1698df79cda1`（以降0を16バイト）
- 展開text VA0／SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`
- OdysseyDecomp固定 [`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)
- [CameraPoseUpdater.cpp L115–205](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L115-L205)、[CameraPoser.cpp L230–251](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.cpp#L230-L251)、[CameraViewInfo.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraViewInfo.h)、[CameraPoserFlag.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserFlag.h)
- `FollowLimit::start` VA `0x0C7E80`、size `0xCF4`。この未復元関数の**中身**はOdysseyDecompのヘッダーではなくNSO命令が根拠。

## 2. start以前にViewInfoが設定される [B/D]

純正`CameraPoseUpdater::trySwitchCamera`は、旧ticketの有無にかかわらず：

~~~asm
837d0c: ldr x8, [x0]             ; next ticket -> poser
837d10: ldr x9, [x19,#0x28]     ; updater->CameraViewInfo*
837d14: str x9, [x8,#0xa8]      ; poser->ViewInfo
837d18: ldr x8, [x19,#0xa0]     ; next ticket
837d20: add x1, sp,#0x10       ; CameraStartInfo
837d24: bl 0x833534           ; CameraPoser::appear
~~~

`CameraPoser::appear`は`0x833570`で`alCameraPoserFunction::calcPreCameraDir(0x834688)`を呼び得る。その後`0x8335B0`でvtable`+0x20`の`FollowLimit::start(0x0C7E80)`を呼ぶ。[B/D]

**初期化順の保証**：ViewInfoは`appear`および派生`start`より前に格納される。これは`CameraStartInfo`がdefaultかどうかとは別の前提条件。cloneに`ViewInfo`を付けずに`appear`を直接呼ぶと、以下の`calcPreCameraDir`が参照を解決できない可能性。[B/I]

## 3. calcPreCameraDirの読み取り元と数式 [B/D]

`alCameraPoserFunction::calcPreCameraDir`: VA `0x834688`、size `0x3C`。実命令：

~~~asm
834688: ldr x8, [x1,#0xa8]    ; poser->CameraViewInfo*
83468c: ldr x8, [x8,#0x8]    ; ViewInfo->LookAtCamera
834690: ldr s0, [x8,#0x38]
834694: ldr s1, [x8,#0x44]
834698: fsub s0,s0,s1         ; pos.x - at.x
83469c: str s0,[x0]
8346a0: ldr s0,[x8,#0x3c]
8346a4: ldr s1,[x8,#0x48]
8346a8: fsub s0,s0,s1
8346ac: str s0,[x0,#0x4]
8346b0: ldr s0,[x8,#0x40]
8346b4: ldr s1,[x8,#0x4c]
8346b8: fsub s0,s0,s1
8346bc: str s0,[x0,#0x8]
8346c0: b 0x91fa1c           ; normalize
~~~

**実行する式は** `normalize(lookAtCamera.pos - lookAtCamera.at)`。戻り値をポインタとして保持するわけではなく、`x0`が指す出力Vector3fに値を書き込む。[B/D]

これは`sceneInfo::targetHolder`から求める**マリオ位置**ではない。**新poserに関連付けられたViewInfoのカメラ姿勢**から得た初期方向である。新ViewInfoがTASの主カメラを参照しているなら、この値がTASの姿勢になる（書き込みはローカル出力であり、この関数単体が主ViewInfoを変更するとの主張ではない）。[B/I]

### isSceneCameraFirstCalcの実体

`alCameraPoserFunction::isSceneCameraFirstCalc` VA `0x836130`：

~~~asm
836130: ldr x8, [x0,#0xa8]    ; poser->ViewInfo
836134: ldrb w0,[x8,#0x5]    ; ViewInfo::isFirstCalc
836138: ret
~~~

[CameraViewInfo.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraViewInfo.h)の`index:s32 +0x0 / isValid +0x4 / isFirstCalc +0x5 / isActiveInterpole +0x6 / lookAtCam +0x8`に一致。[B/D]

注意：**PoserFlag::isFirstCalc**とは別。`CameraPoser::isFirstCalc(0x833528)`は`poser+0xB0`のflagオブジェクト先頭byteを読む。`ViewInfo::isFirstCalc`と`PoserFlag::isFirstCalc`を同一視しない。

## 4. FollowLimit::startの初期角度優先順位 [B]

開始時`0xC7EAC–0xC7EE0`は`poser+0x21D/+0x284/+0x220/+0x1E4/+0x250/+0x244/+0x248`を初期化し、`poser+0x178`のサブオブジェクト`+0x60/+0x64`を-1にする。`0xC7EE4`で`calcTargetTrans`を呼ぶ。ここはclone自身の状態とtarget取得に依存。

角度決定の分岐（上から優先）：

| 順序 | チェック命令 / 先 | 角度の出所 / 処理 |
| --- | --- | --- |
| 1 | `0xC7F08` → `isExistNextPoseByPreCamera(0x8343C8)` | trueなら`0xC7F14` → `getNextAngleVByPreCamera(0x8343D8)`、`0xC7F7C`へ |
| 2 | `0xC7F20` → `isExistAreaAngleV(0x8343B0)` | trueなら`0xC7F2C` → `getAreaAngleV(0x8343C0)`、`0xC7F7C`へ |
| 3 | `0xC7F34` → `poser+0x213` | trueなら`poser+0x1E0`を角度として`0xC7F80`へ（明示された開始角度設定とみられる） |
| 4 | `0xC7F48` → `isSceneCameraFirstCalc(0x836130)` | trueなら`0xC7F74` → `CameraAngleVerticalCtrl::getDefaultAngleDegree(0xC5B78)` |
| 5 | `0xC7F54` → `isValidResetPreCameraPose(0x834378)` | trueなら同じdefault angle |
| 6 | `0xC7F60` → `isPrePriorityDemoAll(0x8342CC)` | trueなら同じdefault angle |
| 7 | `0xC7F6C` → `isPrePriorityEntranceAll(0x8342E0)` | trueなら同じdefault angle |
| 8 | `0xC7F70` → `0xC8A18` | 上の条件が**すべてfalse**の場合のpre-camera基準fallback |

その後`0xC7F80`は`CameraAngleVerticalCtrl::setAngleDegree(0xC5B94)`。`0xC7FBC`は`CameraAngleVerticalCtrl::start(0xC590C)`でtarget位置`poser+0x22C`を渡す。[B] よって「default StartInfoなら必ず一定の角度で始まる」は**誤り**。ViewInfo.isFirstCalcやposerFlagの状態に依存する。

## 5. fallbackではViewInfoの視線と保持条件が効く [B]

`0xC8A18`分岐の実命令：

~~~asm
c8a18: mov  x0,x19
c8a1c: bl   0x833528       ; CameraPoser::isFirstCalc
c8a20: tbnz w0,#0,0xc8a30
c8a24: mov  x0,x20
c8a28: bl   0x834380       ; isValidKeepPreSelfCameraPose
c8a2c: tbnz w0,#0,0xc7f84
c8a30: mov  x0,sp
c8a34: mov  x1,x19
c8a40: bl   0x834688       ; calcPreCameraDir(out, poser)
c8a50: add  x1,x19,#0x54  ; poser内部ベクトル
c8a60: bl   0x923fe0       ; 方向変換
...
c8b38: bl   0xbef128      ; radians-to-degree系
c8b70: b    0xc7f7c       ; AngleCtrl::setAngleDegreeへ
~~~

条件の意味：

- poserFlagの`isFirstCalc`がtrueなら`isValidKeepPreSelfCameraPose`の判定を通さず、`calcPreCameraDir`で**ViewInfoの現在視線方向**を取得する。
- poserFlagの`isFirstCalc`がfalseかつ`CameraStartInfo::isValidKeepPreSelfCameraPose`がtrueなら、既存のAngleCtrl値を保つ方向で`0xC7F84`へ進む。**startを全部飛ばすのではない**。
- 上記以外はViewInfo由来の方向をtargetの基準ベクトル`poser+0x54`と合わせて幾何学計算し、`0xC8B70`から`setAngleDegree`へ戻る。sin/asinやsign/clamp等の最終式は、この資料で完全な数学的仕様と断定しない。

**主要な差**：`CameraStartInfo`がdefaultでも、`ViewInfo.isFirstCalc`がfalse（ゲーム進行中など）、`poser+0x213`がfalse等なら**前カメラ向きのfallback**へ到達できる。観賞用の初期視線がTAS主ViewInfoと同一なら**初期値依存**が残る。[B/I] この依存自体はゲーム進行の書き換えではないが、純粋に独立した観賞用初期姿勢の再現には専用ViewInfoの値が必要となる。

## 6. 実装前の安全境界 [I]

- **順序**：正規経路では「ViewInfo注入 → CameraPoser::appear → 基底角度初期化 → virtual FollowLimit::start → 基底Collider/VerticalAbsorber開始」。`FollowLimit::start`だけの単独呼び出しは正規経路を再現しない。
- **ViewInfoの意味**：clone用に`CameraViewInfo*`だけ新規確保しても、その`lookAtCam`参照が主カメラなら初期方向は主カメラ由来になる。[CameraViewInfo.h]の参照メンバーの寿命まで確認が必要。
- **フラグ混同禁止**：`ViewInfo.isFirstCalc`（+0x5）と`PoserFlag.isFirstCalc`（flag +0x0）は別の状態で、それぞれ別の分岐に使われる。
- **初回と切替の違い**：前ticketがない`CameraPoseUpdater::trySwitchCamera`は`StartInfo`既定値を渡すが、ViewInfo.isFirstCalcの状態は別。TAS進行中にobserverを新規生成しても、ゲームの`ViewInfo.isFirstCalc`を勝手に初回状態へ書き換えない。
- **副作用は別途**：`calcPreCameraDir`の読み取り自体はViewInfoへのstoreをしないが、同じ`appear/start`全体にはほかにtarget/collision/Nerveへの更新がある。[既存共有状態監査](TAS_OBSERVER_CAMERA_SIDE_EFFECT_AUDIT.md)参照。

## 7. オフライン再検証

[REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)でハッシュ確認後、`text.o`から逆アセンブルする。

~~~bash
llvm-objdump -d --start-address=0x837d08 --stop-address=0x837d2c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x833534 --stop-address=0x833618 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x834688 --stop-address=0x8346c4 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x836130 --stop-address=0x83613c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc7e80 --stop-address=0xc7fd0 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc8a18 --stop-address=0xc8b74 /tmp/observer-nso-audit/text.o
~~~

主要エントリ/ロード/分岐の実命令ワードとcallターゲット（**読み取り専用**）：

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path("/tmp/observer-nso-audit/text.bin").read_bytes()
assert sha256(t).hexdigest()=="ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"
words={
  0x837d14:0xf9005509, # poser->ViewInfo
  0x833570:0x94000446, # calcPreCameraDir
  0x8335b0:0xd63f0100, # virtual start
  0x834688:0xf9405428, # poser+0xa8
  0x83468c:0xf9400508, # ViewInfo+0x8
  0x836130:0xf9405408, # poser+0xa8
  0x836134:0x39401500, # ViewInfo.isFirstCalc
  0xc7f08:0x941db130, # nextPose flag
  0xc7f20:0x941db124, # area flag
  0xc7f70:0x36005540, # fallback branch
  0xc8a1c:0x941daac3, # PoserFlag::isFirstCalc
  0xc8a28:0x941dae56, # keep-self flag
  0xc8a40:0x941daf12, # calcPreCameraDir
  0xc8b70:0x17fffd03, # branch to setAngleDegree
}
for va,w in words.items():assert unpack_from("<I",t,va)[0]==w,hex(va)
def branch_target(va):
    w=unpack_from("<I",t,va)[0]
    assert (w&0x7c000000)==0x14000000,hex(va)  # B or BL
    d=w&0x3ffffff
    if d&(1<<25):d-=1<<26
    return va+4*d
assert branch_target(0xc8b70)==0xc7f7c
assert branch_target(0xc8a40)==0x834688
assert branch_target(0x833570)==0x834688
print("PASS: 14 instruction words + 3 branch/call targets")
~~~

## 8. 継続すべきP0/P1

1. **P0**: `CameraViewInfo`と`LookAtCamera`の所有者・初期値・寿命。observer側で主poseを参照しない初期方向の要件を静的に整理。
2. **P0**: `FollowLimit::start`全体の外部store、初回collision・ターゲット・水中/レールサブオブジェクトの順序。既存`IsInvalidSearchCollisionParts`状態遷移と合わせる。
3. **P0**: 前カメラを持たない`CameraStartInfo`でも起こる`CameraAngleVerticalCtrl`内部Nerveの開始副作用を追う。
4. **P1**: `ViewInfo.isFirstCalc`をcamera更新時にfalseへ変える経路（`CameraPoseUpdater::update`等）の描画clippingへの波及を、主viewを触らずどう隔離するか整理。
5. **実行ゲート**: TAS結果の一致・描画クリッピング・targetの競合は静的資料のみでは証明不可。今回はC++を編集・実行していない。
