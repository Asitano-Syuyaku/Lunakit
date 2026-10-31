# TAS観賞用カメラ — ArrowHitInfo結果ポインタの共有所有・寿命監査

調査日: 2026-11-01。対象: LunaKit `feature/tas-observer-camera`、SMO 1.0.0 `main-100`。静的解析のみ。**ゲーム実行・C++編集なし**。

本資料は[CollisionDirectorのactive keeperと共有リングバッファ監査](TAS_OBSERVER_CAMERA_KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT.md)および[初回衝突の共有scratch監査](TAS_OBSERVER_CAMERA_START_COLLISION_SHARED_SCRATCH_AUDIT.md)の次のゲートである「`CollisionDirector+0x30`の結果を**誰がどの形式で受け取るか**」を、`getFirstPolyOnArrow`とカメラ専用wrapperから検査する。結果ポインタの再利用による**潜在的な寿命問題**と、既存カメラwrapperが実際に値コピーする点を分けて記録する。

証拠: [B] NSO命令、[D] OdysseyDecomp固定ソース、[I] 推論。**TASへの競合・実行破損を観測したわけではない**。

## 1. バイナリと参照元

- NSO SHA-256: `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、build ID `3ca12dfaaf9c82da064d1698df79cda1` + 16ゼロバイト。
- text SHA-256: `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、VA=0。
- OdysseyDecomp commit [`696db2ff5ed558b053c753de420504b8682f24b0`](https://github.com/MonsterDruide1/OdysseyDecomp/tree/696db2ff5ed558b053c753de420504b8682f24b0)。
- [CollisionDirector.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionDirector.h)、[CollisionPartsKeeperUtil.h L93–101](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionPartsKeeperUtil.h#L93-L101)、[CollisionPartsTriangle.h L94–104](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionPartsTriangle.h#L94-L104)。
- [CameraPoserFunction.cpp L972–1008](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserFunction.cpp#L972-L1008)。固定ソースで実装がある部分はNSOの関数名・命令と照合。

## 2. Director+0x30の中身を返すgetter [B/D]

`CollisionDirector::getStrikeArrowInfo(u32)`: `0x8474F8`、size`0x10`。

~~~asm
8474f8: ldr x8,[x0,#0x30]       ; Director->mStrikeArrowHitInfos
8474fc: ldr x8,[x8,#0x8]       ; sead::PtrArray<ArrowHitInfo> の内部pointer array
847500: ldr x0,[x8,w1,sxtw #3] ; pointerArray[index]（ArrowHitInfo*）
847504: ret
~~~

`getStrikeArrowInfoNum`: `0x847508`、size`0x0C`。

~~~asm
847508: ldr x8,[x0,#0x30]       ; same result holder
84750c: ldr w0,[x8]             ; count
847510: ret
~~~

**両getterはDirectorが保持する同一の`+0x30`結果ホルダーに依存**し、`getStrikeArrowInfo`の内部にindex境界チェックはない。[B] C++の[CollisionDirector.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionDirector.h)でも`sead::PtrArray<ArrowHitInfo>*`がメンバーであり、呼出しごとに新しい`ArrowHitInfo`を作るAPIではない。[D]

## 3. getFirstPolyOnArrowはArrowHitInfoをコピーしない [B/D]

`alCollisionUtil::getFirstPolyOnArrow(const IUseCollision*, const ArrowHitInfo**, ...)`: `0x84C080`。

- `0x84C0BC`: `IUseCollision::getCollisionDirector`をvirtual dispatchしてDirectorを取得。
- `0x84C0C8/0x84C0D4`: Directorのparts/triangleフィルタをセット。
- `0x84C0E4`: `CollisionDirector::checkStrikeArrow(0x847218)`を呼び、**結果数**を`w22`へ。
- `0x84C118`（filterあり）、`0x84C17C`（filterなし）、`0x84C1BC`（最終選択）の3経路から`getStrikeArrowInfo(0x8474F8)`を呼ぶ。
- `0x84C138–0x84C148`等で`ArrowHitInfo+0x70`（距離関連のfloatと解釈できる値）を比較し、最小を選ぶ。型メンバーの厳密名称はここでは断定しない。
- 選択されたヒットが存在し、出力`ArrowHitInfo**`が非nullなら:

~~~asm
84c1a4: cbz x19,0x84c1c4   ; out pointer がnullなら書かない
84c1bc: bl 0x8474f8       ; Directorが保持する ArrowHitInfo*
84c1c0: str x0,[x19]      ; **ポインタ自体をcallerへ渡す**
84c1c4: mov w0,#1         ; 成功
84c1cc: mov w0,wzr        ; 失敗
~~~

`ArrowHitInfo`の型宣言は[CollisionPartsTriangle.h L94–104](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Collision/CollisionPartsTriangle.h#L94-L104)にあり、`HitInfo`を内包する。`getFirstPolyOnArrow`が`ArrowHitInfo`全体をcallerの別領域へコピーするわけではない。[B/D]

**失敗時の注意**: この実装で`out`へのstoreは`0x84C1C0`のみ。ヒットなしではbool=falseを返すが、**out pointerを必ずnullptrへ初期化するAPIではない**。[B] 呼び出し側はboolを確認し、必要ならoutを事前にnull初期化する必要がある。[I]

## 4. checkStrikeArrowによる結果ホルダーの上書き [B]

`CollisionDirector::checkStrikeArrow(0x847218)`は:

~~~asm
84722c: ldr x8,[director,#0x30]
847230: ldr w9,[x8]          ; old count
...
84724c: str x10,[x11]       ; 以前のhit itemにリンクを戻す
847260: str x11,[x8,#0x10]  ; holderのfree-list headを更新
847268: str wzr,[x8]        ; **countを0にリセット**
...
847398: ldr x0,[director,#0x08]
8473ac: blr x8              ; active keeperのstrike結果を同じholderへ書く
~~~

**重要**：次のarrow queryが同じDirectorで行われた場合、前回結果のPtrArray要素・`HitInfo`が再利用・上書きされ得る。[B/I] `getFirstPolyOnArrow`の返した生`ArrowHitInfo*`を**次の問い合わせ以降も不変なスナップショット**とみなしてはいけない。どの時点で上書きされるか、別スレッドで競合し得るかは未検証。

## 5. 純正カメラwrapperは必要な結果をその場でコピー [B/D]

`alCameraPoserFunction::checkFirstCameraCollisionArrow`: `0x836168`（FollowLimit::startから`0xC8118/0xC8588`で呼ぶ）。[CameraPoserFunction.cpp L987–1008](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoserFunction.cpp#L987-L1008)の実体は:

1. ローカル`const ArrowHitInfo* hitInfo = nullptr`を用意。
2. `alCollisionUtil::getFirstPolyOnArrow`を呼び、結果がfalseならすぐfalse。
3. trueなら`hitInfo->hitInfo->collisionHitPos`と`hitInfo->hitInfo->triangle.getNormal(0)`を、callerが渡した`CameraCollisionHitResult`の**別のベクトル**へ値コピー。
4. face/edgeなどのcollision locationも値として保存し、戻る。

この関数自体は**取得した`ArrowHitInfo*`をcallerへ返して長期保持する実装ではない**。[D] したがって「FollowLimitの初回衝突が過去のHitInfoポインタを長期保持する」とは言えない。

ただし、**このwrapが呼ぶ`getFirstPolyOnArrow`自体が共有Directorの結果領域を更新する副作用**は残る。[B] 他のゲーム処理が`ArrowHitInfo*`を別フレーム・別問い合わせまで保持しているかは、各callerの寿命追跡が必要。[I] また、同じquery途中への再入が安全との保証もない。

## 6. 読み取り専用での実命令再現

[NSOの再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)でバイナリのhashを照合した後、text.oを逆アセンブル:

~~~bash
llvm-objdump -d --start-address=0x847218 --stop-address=0x847275 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x847388 --stop-address=0x8473c4 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x8474f8 --stop-address=0x847514 /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x84c080 --stop-address=0x84c1ec /tmp/observer-nso-audit/text.o
llvm-objdump -d --start-address=0x836168 --stop-address=0x836240 /tmp/observer-nso-audit/text.o
~~~

下記は`text.bin`のみの読み取り専用ガード（全callへの証明ではない）:

~~~python
from pathlib import Path
from hashlib import sha256
from struct import unpack_from
t=Path('/tmp/observer-nso-audit/text.bin').read_bytes()
assert sha256(t).hexdigest()=='ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d'
words={
  0x8474f8:0xf9401808,0x8474fc:0xf9400508,0x847500:0xf861d900,
  0x847508:0xf9401808,0x84750c:0xb9400100,
  0x847268:0xb900011f,0x8473b0:0xa9027e7f,
  0x84c0e4:0x97ffec4d,0x84c118:0x97ffecf8,
  0x84c1bc:0x97ffeccf,0x84c1c0:0xf9000260,
}
for va,expected in words.items():
    assert unpack_from('<I',t,va)[0]==expected,hex(va)
print('PASS: 11 getter/query/reset/output instructions')
~~~

この11件は提供NSOで一致確認済み。[Keeper監査](TAS_OBSERVER_CAMERA_KEEPER_DISPATCH_STATIC_SCRATCH_AUDIT.md)には実vtableと`KCollisionServer::checkArrow`の固定ring bufferの別検証も掲載。

## 7. 残存P0

- **P0**: main/他NSOの`getFirstPolyOnArrow`各callerが**返り値の`ArrowHitInfo*`を保持する寿命**を監査。純正wrapperが即コピーしていることと、すべてのcallerがそうすることは別。
- **P0**: `CollisionDirector+0x30`のヒットバッファがいつどこで追加書込されるか、`KCollisionServer`静的ring bufferから`HitInfo`へ変換する処理のwrite set。
- **P0**: `0x8473AC`の仮想dispatchに加え、`CollisionDirector+0x08`の切替状態が別問い合わせの結果に影響する際の実利用順序を追跡する。
- **P1**: TASの同一フレーム判定・カメラ表示の差分は、ユーザーが後に実行検証を指示するまで行わない。

**判断**: 純正カメラwrapperは結果をローカルへコピーするが、**Director管理のArrowHitInfo*を返す一般APIの寿命と共有バッファの変更**は別の問題。cloneから追加の衝突queryを呼ぶ安全性は未確定。C++は編集しない。
