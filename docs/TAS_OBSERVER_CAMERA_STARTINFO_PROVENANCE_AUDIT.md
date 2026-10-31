# TAS観賞用カメラ — CameraStartInfo生成と共有CameraStartParamCtrl副作用の命令監査

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。**静的逆アセンブルのみ**。C++変更・ゲーム/実機/Yuzu実行は行っていない。

[研究インデックス](TAS_OBSERVER_CAMERA_RESEARCH_INDEX.md)、[CameraStartInfo ABI・レール監査](TAS_OBSERVER_CAMERA_VTABLE_RAIL_START_AUDIT.md)、[sceneInfoキャッシュ監査](TAS_OBSERVER_CAMERA_SCENEINFO_INIT_CACHE_AUDIT.md)を前提とする。従来未解決だった「正規`CameraStartInfo`の**どのフィールドをどこから、どの順で組み立てるか**」と、`CameraStartParamCtrl`が**共有のAreaObjを変更する副作用**を新規に追跡した。

**区分**: [B] 保有NSOの命令/静的データ、[D] OdysseyDecomp固定コミットのソース、[I] 設計上の含意。以下はTAS非干渉の証明ではない。

## 1. バイナリと出典の固定

- NSO SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`。
- Build ID: `3ca12dfaaf9c82da064d1698df79cda1` + 0を16バイト。
- text: VA `0`、SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。
- rodata: VA `0xBF2000`、SHA-256 `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`。
- data: VA `0x1C4E000`、SHA-256 `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。
- OdysseyDecomp [`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。
- [CameraPoseUpdater.cpp L115–205](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L115-L205)、[CameraStartInfo.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraStartInfo.h)、[CameraStartParamCtrl.h L14–31](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraStartParamCtrl.h#L14-L31)、[CameraPoseUpdater.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.h)。
- `CameraStartParamCtrl.cpp`は固定Decompの当該パスに存在しないため、`update`/`tryApplyParam`の実装は**NSOのみ**を根拠とする。
- 他buildではVAと関数先頭バイトを使わない。作業ファイルはリポジトリ外`/tmp/observer-nso-audit/`で展開。

## 2. trySwitchCameraは初回と切替で異なる [B/D]

`al::CameraPoseUpdater::trySwitchCamera`: text VA `0x837A88`、size `0x2EC`。

| パス | 重要なVA | 内容 |
| --- | --- | --- |
| updaterにswitcherなし | `0x837AA8–0x837AAC` | `updater+0xC8`がnullなら即false |
| switcher更新 | `0x837AB0` | `CameraSwitcher::update(0x839FC4)`：**読み取り専用ではない** |
| 「次のカメラがない」 | `0x837AC0–0x837B28` | `updater+0xA0`のticketをnull化（`0x837B1C`）、NerveをDeactiveへ変更し得る |
| 次のカメラがある | `0x837B30–0x837B50` | Active Nerveへ変更し得る。`x23`に旧ticket、`updater+0xA0`を新ticketへ書換（`0x837B50`） |
| `CameraStartInfo`構築 | `0x837B54–0x837B78` | `sp+0x10`のレコードを既定値で初期化。`prePriorityType=-1`、pointerやfloat/boolをゼロ化（一部paddingは不定） |
| **初回：旧ticket=null** | `0x837B78` → `0x837D0C` | **旧カメラ依存フィールド設定と`CameraStartParamCtrl::tryApplyParam`を全てスキップ** |
| **切替：旧ticketあり** | `0x837B7C–0x837D04` | 以下`3`の前カメラ・補間/エリア角度情報を組み立てる |
| 新poserへViewInfo注入 | `0x837D0C–0x837D14` | `updater+0x28`の`CameraViewInfo*`を、新ticketから取得した`CameraPoser+0xA8`へ**直接store** |
| 純正起動 | `0x837D18–0x837D24` | `CameraPoser::appear(0x833534)`を呼ぶ（内部でvirtual FollowLimit::start） |
| 切替のみ | `0x837D28–0x837D64` | `CameraInterpole::start(0xA49E24)`、`CameraParamTransfer::tryTransferParam(0x832D14)` |
| 初回のみ | `0x837D6C` | `CameraInterpole::setTicket`相当（interpole+`0x10`へ新ticket） |

**意味**：[D] `CameraPoseUpdater.cpp L142–205`の`if (currTicket)`と一致する。初回用の`CameraStartInfo`は**19フィールドの既定値**を引き渡す。これは`FollowLimit::start`や`loadParam`に別のステージ制限が存在しないことを意味しない。[B/D/I]

**戻り値に注意**：`trySwitchCamera`は各条件で`didActivate`を返す。次のticketを処理しても、既にActive Nerveだった場合はfalseを返し得る。[B/D] 戻り値=falseを「ticket変更・poser起動なし」と同一視しない。

## 3. CameraStartInfo 0x40バイトの書き込み元 [B/D]

`CameraStartInfo`の先頭は`sp+0x10`（`0x837D00`が渡す`x1`）。初回は下表の条件つき設定がない。サイズ/レイアウトは[既存の19フィールド表](TAS_OBSERVER_CAMERA_VTABLE_RAIL_START_AUDIT.md#31-camerastartinfoバイナリ互換レイアウト直接アクセサで追加検証)と[CameraStartInfo.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraStartInfo.h)で照合。

| info +offset | フィールド | 書き込み命令 / 由来 |
| --- | --- | --- |
| `0x00` | `prePriorityType` | `0x837B80`、旧CameraTicket`+0x10` |
| `0x08` | `preCameraName` | `0x837B94`、旧poserのvtable`+0x70`を呼んだ結果 |
| `0x10` | `preCameraSwingAngleH` | `0x837C48`、旧poser+`0xC8`が非nullなら、そのangleSwingInfo`+0x4` |
| `0x14` | `preCameraSwingAngleV` | `0x837C58`、同`+0x8` |
| `0x18` | `preCameraMaxSwingAngleH` | `0x837C68`、同`+0xC` |
| `0x1C` | `preCameraMaxSwingAngleV` | `0x837C78`、同`+0x10` |
| `0x20` | `isInvalidCollidePreCamera` | `0x837BA4`、旧poserのPoserFlag`+0x2` |
| `0x21` | `isInvalidKeepPreCameraDistance` | `0x837BB4`、旧PoserFlag`+0x7` |
| `0x22` | `isInvalidKeepPreCameraDistanceIfNoCollide` | `0x837BC4`、旧PoserFlag`+0x8` |
| `0x23` | `isValidResetPreCameraPose` | `0x837BD4`、旧PoserFlag`+0x3` |
| `0x24` | `isValidKeepPreSelfCameraPose` | `0x837BE4`で0、または`0x837C14–0x837C18`で1。Switcher::isNextKeepPoseがfalse、かつ旧poserの`isValidKeepPreSelfPoseNextCamera`がtrueの条件 |
| `0x25` | `_25` | `0x837C34`、旧poserのverticalAbsorber`+0xB8`が存在し`isAbsorbing(0x9811B8)`なら1 |
| `0x26` / `0x28` | `isExistAreaAngleH` / `areaAngleH` | `0x837D04`が呼ぶ`CameraStartParamCtrl::tryApplyParam`内部の`0x839C4C` / `0x839C50` |
| `0x2C` / `0x30` | `isExistAreaAngleV` / `areaAngleV` | 同`0x839C68` / `0x839C6C` |
| `0x34` | `isExistNextPoseByPreCamera` | `0x837CD4`、Switcher::isSetNextPoseInfoがtrueのとき1 |
| `0x38` | `nextAngleHByPreCamera` | `0x837CE8`、新PoseInfoのpos-atの正規化方向を`atan2`→度に変換 |
| `0x3C` | `nextAngleVByPreCamera` | `0x837CF8`、同方向のyを`asin`→度に変換 |

`0x837C80–0x837CFC`は次poseの存在判定、`getNextPoseInfo(0x83A458)`、方向ベクトルを正規化`0x91FA1C`、角度算出を含む。**「cameraAngleOffsetをゼロ固定すれば同じ」という単純化は不適切。**

## 4. CameraStartParamCtrlは共有のエリア状態を選択・消費 [B]

### 4.1 updateで候補選択を書き換える

`CameraStartParamCtrl::update(const Vector3f&)`: VA `0x839AF4`、size `0x140`。**直接BLの呼び出し元は`CameraDirector::update`内の`0x831A10`の1か所**（本text内のdirect BL走査）。

- `0x839B14`: `str xzr,[ctrl,#0x20]`により**今回選択のAreaObj*を毎回null初期化**。
- `0x839B0C`: `ctrl+0x10`のエリア集合を読む。`0x839B2C–0x839B90`で候補を走査し、位置等のvirtual条件が通ると`0x839B80`で`ctrl+0x20`を候補`x23`へ設定。
- `0x839B94–0x839C20`: `ctrl+0x28`のCameraFlagCtrlを使った条件判定後に`ctrl+0x18`の別集合も走査。`0x839C0C`でも`ctrl+0x20`を書き換え得る。
- `CameraDirector::update`は主ターゲットの位置を更新した後、`0x831A10`でこの`update`を呼ぶ。ターゲットがない経路では`0x831A8C–0x831A90`で**StartParamCtrl+0x20をnullに直接戻す**。つまりselected Areaは主ゲーム側の更新順に依存する。

`CameraStartParamCtrl::initAfterPlacement` `0x839AB4`が使うRODATAキーは以下の実文字列。[B]

| rodata VA | 文字列 |
| --- | --- |
| `0x0184A323` | `CameraStartParamArea` |
| `0x0184A398` | `CameraStartParamAreaKids` |

`CameraStartParamCtrl.h L14–31`には`initAfterPlacement`、`update`、`tryApplyParam`の宣言だけがある。詳細な状態遷移の根拠はNSO。

### 4.2 tryApplyParamでAreaObj自体へ書き込む

`CameraStartParamCtrl::tryApplyParam` VA `0x839C34`、size `0x50`。`ctrl+0x20`に選択済みAreaObj*がなければ即ret。

~~~asm
839c34: ldr  x8, [x0,#0x20]     ; selected AreaObj*
839c38: cbz  x8, 0x839c80
839c3c: ldr  x9, [x8,#0x70]     ; optional H angle*
839c40: cbz  x9, 0x839c58
839c44: ldr  w8, [x9]
839c4c: strb w9, [x1,#0x26]    ; CameraStartInfo.isExistAreaAngleH=1
839c50: str  w8, [x1,#0x28]    ; CameraStartInfo.areaAngleH
839c58: ldr  x9, [x8,#0x78]    ; optional V angle*
839c5c: cbz  x9, 0x839c74
839c60: ldr  w8, [x9]
839c68: strb w9, [x1,#0x2c]    ; isExistAreaAngleV=1
839c6c: str  w8, [x1,#0x30]    ; areaAngleV
839c74: ldrb w9, [x8,#0x6e]
839c78: cbz  w9, 0x839c80
839c7c: strb wzr,[x8,#0x6d]    ; **shared AreaObj flag write**
~~~

注：上のアセンブリは要点のみ抜粋。`w9`へ1を入れる命令`0x839C48`、`0x839C64`などは割愛している。`+0x70/+0x78`にはfloatの**値ではなくポインタ**がある（`ldr w8,[x9]`）。`+0x6E`がtrueの場合、`+0x6D`を0にする。これら2フラグの**正式な意味**はNSOから未復元なので「一度限り」「消費済み」等の仮称を確定名としない。

**直接確定できる副作用**：StartInfoへのwrite以外に、**sceneのselected AreaObj +0x6Dへstrb**がある。shared controllerをobserver側から繰り返し使用すると、TASが参照するAreaObjの将来の選択条件に影響し得る。[B/I] どのstageで`+0x6E`がtrueになるかは実データを分析していない。

## 5. 旧ticketがある場合の追加更新は純粋コピーではない [B/D]

`CameraPoseUpdater::trySwitchCamera`内の旧ticketありパス：

1. `0x837D14`: **新poser +0xA8**にupdaterの`CameraViewInfo*`を書き込む。old/current側を共有する場合、そのposerのviewInfoが変更される。
2. `0x837D24`: `CameraPoser::appear(0x833534)`を呼び、仮想startや基底Collider/vertical absorberの開始を実行。これは読み取り専用ではない。[CameraPoser.cpp L230–251](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoser.cpp#L230-L251)。
3. `0x837D50`: `CameraInterpole::start(0xA49E24)`。updaterのinterpole内部を変更する。
4. `0x837D64`: `CameraParamTransfer::tryTransferParam(0x832D14)`。**名前一致のfunction table callbackを呼び得る**。`0x832DEC–0x832DF4`ではtable entry`+0x10`の`BLR`で`x0=旧poser`、`x1=新poser`を渡す。設定によっては**両poserへの書き込みも可能**であり、calleeは未監査。メソッド名に反して純粋な値コピーである保証はない。
5. 初回パスでは`0x837D50`と`0x837D64`を通らず、`0x837D6C`でinterpoleの`+0x10`にticketポインタを保存する。

### 追加で確定した危険な仮定

- 「`trySwitchCamera`をclone用だけ呼べばTAS側は不変」：Switcher/StartParamCtrl/AreaObj、及びticket/poserへのstoreを無視しており**未証明**。
- 「初回に`CameraStartParamCtrl::tryApplyParam`を呼べば純正同等」：正規初回は**この呼出しをスキップ**し、しかもAreaObjに副作用があり不適切。
- 「`bool trySwitchCamera()==false`なら変更なし」：既にActive Nerveでも、新ticket/poserを処理したあとfalse返却する経路がある。[B/D]
- 「StartInfoの`areaAngleH/V`を使えば全ステージ制限再現」：このレコードの2パラメータだけで、FollowLimitのloadParam、レール/2D/水中の純正制限は代替できない。

## 6. 再検証手順（ゲーム実行なし）

必ず[NSO再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)でSHA-256を検証し、text.oを生成すること。

~~~bash
llvm-objdump -d --start-address=0x837a88 --stop-address=0x837d74 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x839aa8 --stop-address=0x839c84 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x831994 --stop-address=0x831aa8 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x832d14 --stop-address=0x832e00 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x833534 --stop-address=0x833618 /tmp/observer-nso-audit/text.o
~~~

`0x839AF4`、`0x839C34`、`0x837A88`などの名前はNSO動的シンボルから得た。BLターゲットと主要store命令ワードを再照合する読み取り専用Python:

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path("/tmp/observer-nso-audit/text.bin").read_bytes()
assert sha256(t).hexdigest()=="ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"
call_targets={
  0x831a10:0x839af4, # Director::update -> StartParamCtrl::update
  0x837ab0:0x839fc4, # Switcher::update
  0x837d04:0x839c34, # StartParamCtrl::tryApplyParam
  0x837d24:0x833534, # CameraPoser::appear
  0x837d50:0xa49e24, # Interpole::start
  0x837d64:0x832d14, # ParamTransfer::tryTransferParam
}
def bl_target(va):
    w=unpack_from("<I",t,va)[0]
    assert (w>>26)==0b100101,hex(va)
    n=w&0x3ffffff
    if n&(1<<25):n-=1<<26
    return va+4*n
for call,dest in call_targets.items():assert bl_target(call)==dest,(hex(call),hex(dest))
writes={
  0x837b50:0xf9005260, # updater->ticket
  0x837d14:0xf9005509, # nextPoser->viewInfo
  0x839b14:0xf900129f, # ctrl->selectedArea=null
  0x839b80:0xf9001297, # ctrl->selectedArea=AreaObj*
  0x839c0c:0xf9001297, # second group assignment
  0x839c4c:0x39009829, # info H flag
  0x839c50:0xb9002828, # info H float
  0x839c68:0x3900b029, # info V flag
  0x839c6c:0xb9003028, # info V float
  0x839c7c:0x3901b51f, # selectedArea+0x6d=0
}
for va,word in writes.items():assert unpack_from("<I",t,va)[0]==word,hex(va)
print("PASS: six BL targets, ten store instruction words")
~~~

文字列`CameraStartParamArea`と`CameraStartParamAreaKids`はrodataのVAから再取得する（固定オフセットを実ファイルオフセットと混同しない）。追加buildに使い回さない。

## 7. 実装前の未解決事項

1. **P0**: `CameraStartParamCtrl::update`が選択するAreaObjの`+0x6D/+0x6E`が具体的にどのステージ・どの条件で変化するか。候補AreaObjのクラスとvirtual`+0x20`を遡る。
2. **P0**: `CameraParamTransfer`のfunction tableに登録される`callback`と対象poserの書き込みを列挙し、TAS側への依存を監査。
3. **P0**: `FollowLimit::start`がdefault `CameraStartInfo`を受けた際に初回衝突・角度/距離・水中Nerveをどう初期化するか。前カメラ依存パスと比較する。
4. **P0**: observer専用`CameraViewInfo`・sceneInfo・入力holder・表示姿勢をどの寿命で供給するか。主CameraDirector::updateの追加呼出しは不可。
5. **P1**: 画面の早期clipping・effects・snapshot・レール／2Dに生じる表示差。実ゲーム同一TAS比較は**明示的な後続検証ゲート**であり、今回の対象外。

**限定結論**: 初回`CameraStartInfo`の正規既定値と、切替時に加えられる前カメラ・stage areaデータの由来は実命令で分離できた。しかし`trySwitchCamera`を流用することはSwitcher/Controller/AreaObj/Poserに触れるため、安全なclone起動APIと認定できない。実装は変更しない。
