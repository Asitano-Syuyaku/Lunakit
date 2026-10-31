# TAS観賞用カメラ — sceneInfo注入順とサブオブジェクトの共有ポインタキャッシュ監査

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100`、LunaKit `feature/tas-observer-camera`。静的逆アセンブルのみ。**C++変更・実機/Yuzu/ゲーム実行なし。**

既存の[副作用監査](TAS_OBSERVER_CAMERA_SIDE_EFFECT_AUDIT.md)が危険性を指摘した`FollowLimit::init`の「sceneInfo参照キャッシュ」を、**実際のコンストラクタ引数と保存命令まで**確定した。[B] NSO実命令、[D] 固定OdysseyDecomp、[I] 推論。ゲーム実行時のTAS非干渉は未証明。

## 1. 対象・同一性

- NSO SHA-256 `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`
- Build ID `3ca12dfaaf9c82da064d1698df79cda1`（後ろ16バイト0）。
- text VA=0、SHA-256 `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`
- [OdysseyDecomp固定コミット696db2ff](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。[CameraPoserSceneInfo.h L17–36](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserSceneInfo.h#L17-L36)が示すレイアウトのうち、`CollisionDirector*`は+`0x10`、`SnapShotCameraSceneInfo*`は+`0x48`。
- [REPRODUCE](TAS_OBSERVER_CAMERA_REPRODUCE.md)のハッシュ検査後のみ本VAを信用すること。別buildには非対応。

## 2. Director::createCameraのsceneInfo設定タイミング [B]

関数 `al::CameraDirector::createCamera` VA `0x831860`、size `0x130`。

~~~asm
8318dc: ldr x8, [x24, #0x30]    ; Directorが持つsceneInfo
8318e0: ldr x25,[x24, #0x80]
8318e4: str x8, [x19, #0xa0]    ; poser->sceneInfo
...
831908: ldr x8, [x19]            ; poser vptr
83190c: ldr x8, [x8, #0x8]     ; virtual init
831910: mov x0, x19
831914: blr x8                  ; FollowLimit::init (0xC7640)
~~~

**確定**：本来の`createCamera`は、poserにsceneInfoを格納して**から**派生`init`を実行する。`init`内の下位コンストラクタは、設定済みの参照を読める。[B] 未登録cloneの生成が成功したことと、後からsceneInfoを差し替える安全性とは無関係。[I]

## 3. FollowLimit専用ColliderがCollisionDirector*を直接キャッシュ [B]

`CameraPoserFollowLimit::init` VA `0xC7640`、size `0x2D0`。次の経路はオフセット・シンボル・命令の**全段階を確認**できる。

~~~asm
c76d8: mov w0, #0x490
c76e0: bl 0x72cbd8            ; operator new (0x490 bytes)
c76e4: ldr x8, [x19]          ; FollowLimit vtable
c76e8: ldr x8, [x8, #0x78]   ; getter slot
c76f0: mov x0, x19
c76f4: blr x8                 ; CameraPoser::getCollisionDirector
c76f8: mov x1, x0             ; returned CollisionDirector*
c76fc: mov x0, x20            ; newly allocated Collider
c7700: bl 0x97215c           ; CameraArrowCollider ctor
c7708: str x20,[x19,#0x190]  ; FollowLimit derived Collider
~~~

FollowLimit主vptr `0x1C7CF80` の`+0x78`スロット、すなわち.data `0x1C7CFF8`の8バイト値は`0x833084`（動的シンボル`al::CameraPoser::getCollisionDirector() const`）。実体：

~~~asm
833084: ldr x8, [x0, #0xa0]  ; poser->sceneInfo
833088: ldr x0, [x8, #0x10] ; sceneInfo->collisionDirector
83308c: ret
~~~

`al::CameraArrowCollider::CameraArrowCollider(al::CollisionDirector*)` の初期化：

~~~asm
97216c: mov x20, x1           ; constructor argument CollisionDirector*
...
972198: stp x8, x20, [x19,#0x10]
          ; Collider+0x10 = vptr/secondary interface pointer
          ; Collider+0x18 = cached CollisionDirector*
~~~

**確認された参照チェーン**：

`CameraDirector+0x30 → CameraPoserSceneInfo → +0x10 CollisionDirector* → FollowLimit vtable getter → CameraArrowCollider ctor → Collider+0x18`

この`Collider+0x18`への保持はコンストラクタの**直接store**であり、単なるgetterの使い捨てではない。`CollisionDirector::validateCollisionPartsPtrArray`（`0x8475C8`）の共有書き込みと`IsInvalidSearchCollisionParts` BYML gateについては[衝突状態遷移監査](TAS_OBSERVER_CAMERA_COLLISION_STATE_MACHINE.md)参照。

**重要な含意 [I]**：生成後に`poser+0xA0`のみを別`CameraPoserSceneInfo*`に変更しても、**既に作った`poser+0x190`のCollider+`0x18`は旧CollisionDirector*を保持する**。元ゲームのdirectorと新sceneInfoのdirectorが異なる設計なら不整合が生じる。共有CollisionDirectorを意図して維持する場合も、その共有可変状態の非干渉検証が必要。

## 4. Snapshot制御器もsceneInfo内の別ポインタをキャッシュ [B]

`FollowLimit::init`が呼ぶ`alCameraPoserFunction::initSnapShotCameraCtrlZoomRollMove(0x835EB8)`：

~~~asm
835ed0: ldr x8, [x19, #0xa0]  ; poser->sceneInfo
835ed4: ldr x20,[x8, #0x48]  ; sceneInfo->SnapShotCameraSceneInfo*
835ed8: bl 0x72cbd8          ; new 0x70
835edc: mov x1,x20
835ee0: mov x21,x0
835ee4: bl 0x840120         ; SnapShotCameraCtrl ctor
835ef8: str x21,[x19,#0x108] ; poser->SnapShotCameraCtrl*
~~~

`al::SnapShotCameraCtrl::SnapShotCameraCtrl(al::SnapShotCameraSceneInfo const*)` は：

~~~asm
84012c: mov x19,x1           ; scene snapshot pointer
...
84014c: stp x19,xzr,[x20,#0x18]
          ; SnapShotCameraCtrl+0x18 = cached SnapshotCameraSceneInfo*
~~~

**確定**：`poser+0x108`のSnapShot制御器には`sceneInfo+0x48`から取得したポインタが`SnapShotCameraCtrl+0x18`に直接保存される。[B/D] 新しいsceneInfoへ差し替えても、**この参照は自動では更新されない**。[B/I]

独立cloneで`SnapShotCameraSceneInfo`を元と共有すること自体が必ず危険なのではない。**何を読み、どこへ書くか、どのタイミングで更新されるか**で判定する必要がある。今の証拠だけでSnapshot全機能の危険性や安全性を断定しない。

## 5. その他の初期化の分類 [B]

| 初期化経路 | 関数VA | 今回確認できたオブジェクト関係 |
| --- | --- | --- |
| `initCameraVerticalAbsorber` | `0x835814` | `new 0x1B0` → `CameraVerticalAbsorber ctor(0x97FBF4)` → `poser+0xB8` |
| `CameraVerticalAbsorber ctor` | `0x97FBF4` | `0x97FC40 stp x21,x9,[x19,#0x10]`。`x21`は引数`x1`のposer*。少なくとも**poser自身への逆参照**を保持 |
| `initCameraOffsetCtrlPreset` | `0x835AA0` | `new 0x10`、ctor `0xA4BBC0`、`poser+0xD8`に保存。引数にはsceneInfoを渡していない |
| `initCameraMoveLimit` | `0x8359A8` | `CameraParamMoveLimit::create(0xA4BCD8)`の返り値を`poser+0xF0`へ保存。calleeは`poser+0x68`から複数の値をコピー（`0xA4BD54–0xA4BD70`） |
| 派生`CameraAngleVerticalCtrl` | `0x0C76CC–0x0C76DC` | `new 0xE0`＋ctor `0x0C56CC` → `poser+0x150`。独自サブオブジェクトは[角度監査](TAS_OBSERVER_CAMERA_RAIL_SWITCH_ANGLE_STATE_AUDIT.md)参照 |
| 派生`CameraArrowCollider` | `0x0C76D8–0x0C7708` | **sceneInfo経由のCollisionDirector*をその場で取得・保持** |
| `SnapShotCameraCtrl` | `0x835ECC–0x835EF8` | **sceneInfo経由のSnapshotCameraSceneInfo*をその場で取得・保持** |

注意：ここにない他のsubobjectや後段の`loadParam/start/movement`による別キャッシュの不存在は証明していない。`CameraVerticalAbsorber`が内部でposer以外のポインタを一切持たないという意味でもない。

## 6. 参照をどう分けるかの設計ゲート [I]

### 危険な最小ケース

1. 元sceneInfoを持つposerとして`createCamera`し、`FollowLimit::init`を実行。
2. その後、poserの`+0xA0`だけをobserver専用sceneInfoへ変更。
3. `calcCameraRotateStick`は新sceneInfo側の`inputHolder +0x20`を読める**可能性**がある一方、派生Colliderは旧`CollisionDirector`、Snapshot制御器は旧`SnapShotCameraSceneInfo`を保持している。
4. **オブジェクト内の共有境界が食い違った状態**となる。旧参照先がscene遷移で破棄されれば寿命問題も生じ得る。

このケースは命令から導かれる危険性の**反例**であり、実ゲームで破損を観測したと主張してはいない。

### 今後必要な静的解析

- **P0**: `createCamera`のsceneInfo注入前後に、**未登録cloneに専用sceneInfoを供給できる起動点**があるか、既存LunaKitのclone生成呼び出し側とABIを照合。現時点でC++を変更しない。
- **P0**: `CameraArrowCollider`の`CollisionDirector*`は同一シーンで共有される場合、`update`のvalidate/invalidateをどこまで読書きするか、同期と保存状態を追跡する。
- **P0**: `SnapShotCameraCtrl::start/update`が`SnapShotCameraSceneInfo`に書き込むか、分離が必要なのはポインタの所有と書き込みのどちらか特定。
- **P0**: `CameraTargetHolder`、`CameraRequestParamHolder`、`CameraTargetCollideInfoHolder`をさらに下位コンポーネントが初期化時にキャッシュするか、`init/loadParam/start`を通して探索。
- **P1**: `CameraVerticalAbsorber`が保持するposer逆参照とview index/sceneInfo依存を追跡。
- **P1**: 純正stage遷移と破棄の順番を静的に調べる。別scene間のsceneInfo再利用を安全とは見なさない。

**現在までの確定**：少なくとも`CollisionDirector*`と`SnapShotCameraSceneInfo*`は生成中に下位オブジェクトへコピーされる。従って`poser+0xA0`だけの事後差し替えを、独立性を満たす設計とみなせない。

## 7. オフライン再検証 [B]

[NSO展開手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)を実行し、ゲーム実行を伴わずに読む：

~~~bash
llvm-objdump -d --start-address=0x8318dc --stop-address=0x831918 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0xc76d4 --stop-address=0xc770c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x833078 --stop-address=0x83308c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x97215c --stop-address=0x9721a8 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x835eb8 --stop-address=0x835f0c /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x840120 --stop-address=0x8401cc /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x97fbf4 --stop-address=0x97fc50 /tmp/observer-nso-audit/text.o
~~~

関数の実測先頭16バイトとvtableからのgetterの照合：

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
root = Path("/tmp/observer-nso-audit")
t = (root/"text.bin").read_bytes()
d = (root/"data.bin").read_bytes()
assert sha256(t).hexdigest() == "ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d"
prefix = {
  0x831860:"ffc301d1fa6702a9f85f03a9f65704a9",
  0xc7640:"f44fbea9fd7b01a9fd430091a1dd00d0",
  0x833084:"085040f9000940f9c0035fd6084840f9",
  0x97215c:"f50f1df8f44f01a9fd7b02a9fd830091",
  0x835eb8:"f50f1df8f44f01a9fd7b02a9fd830091",
  0x840120:"f44fbea9fd7b01a9fd430091f30301aa",
}
for va,hx in prefix.items():
    assert t[va:va+16]==bytes.fromhex(hx),hex(va)
def u64(va):return unpack_from("<Q",d,va-0x1c4e000)[0]
assert u64(0x1c7cff8)==0x833084
print("PASS: 6 function prefixes + FollowLimit getCollisionDirector vtable slot")
~~~

静的な参照の一致と、実行中の寿命・再入性・TAS結果の同一性は別問題。実装や実機検証は行っていない。
