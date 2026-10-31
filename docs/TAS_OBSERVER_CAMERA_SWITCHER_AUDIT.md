# TAS観賞用カメラ — view切替器／request queueの静的監査

2026-11-01。対象：`main-100` 1.0.0、OdysseyDecomp固定コミット`696db2ff5ed558b053c753de420504b8682f24b0`。詳細のsource URLと検証スクリプトは[出典台帳](TAS_OBSERVER_CAMERA_PROVENANCE.md)、[再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)を参照。

## 1. 主要な結論

**ビューごとのswitcher自体は別生成される。しかし、それだけでは独立カメラにならない。** ターゲット、入力の所有者、ticketholder、sceneInfoはDirector単位で共有され、さらに`CameraPoseUpdater::trySwitchCamera`が選択したposerの`mViewInfo`へ直接書き込む。view0とview1が同じticket/poserを共有した場合、他方のposer状態を壊す可能性がある。

バイナリ上で観測した事実：

- `CameraDirector::init` `0x83108C` は、ビュー数`director+0x08`に応じて`0x8312DC–0x831424`を繰り返す。
- ループごとに`0x1A0`（`13 * 0x20`）の`CameraSwitchRequestInfo`配列を**開始用**と**終了用**にそれぞれ確保する。両方を`0x83A570`で各13個初期化する。
- ループごとに`CameraSwitchRequester`と`CameraSwitcher`を別途生成し、`0x831404 bl 0x839D70`で新しいswitcherを初期化する。
- `0x831410 str x23,[x8,#0xc8]`で各`CameraPoseUpdater`の`mSwitcher`へ格納する。
- 一方、共有`CameraTargetHolder`は`0x831184 bl 0x83ACB4`→`0x83118C str x22,[x19,#0x50]`、共有`CameraInputHolder`は`0x83119C bl 0x832478`→`0x8311A4 str x22,[x19,#0x58]`で**ループの前に一度だけ**生成される。
- `0x831438–0x831474`で個々の`CameraPoseUpdater::init`が行われ、共通の初期化用`CameraParamTransfer`、`CameraStopJudge`、`CameraStartParamCtrl`などを渡す。

この構成は[OdysseyDecomp CameraDirector.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraDirector.h#L48-L111)、[CameraSwitcher.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraSwitcher.h)、[CameraSwitchRequester.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraSwitchRequester.h)の宣言と照合できるが、**Director::init本体の処理はNSO命令が根拠**。

## 2. viewループの主要命令（検証用）

| text VA | 命令／呼出し | 分かること |
| --- | --- | --- |
| `0x8312C4` | `ldr w8,[x19,#0x8]` | Directorのビュー数を読む |
| `0x8312DC` | `mov x0,#0x1a0` | 13個のrequest infoの配列サイズ |
| `0x8312E8–0x831348` | `bl 0x83a570`×13 | start用info初期化 |
| `0x83134C–0x8313B8` | `bl 0x83a570`×13 | end用info初期化 |
| `0x8313C8` | `bl 0x83a464` | requester構築 |
| `0x8313D8` | `bl 0x83a46c` | requesterにstart/endポインタ設定 |
| `0x8313F4` | `bl 0x839d54` | switcher構築 |
| `0x831404` | `bl 0x839d70` | switcherを個別配列で初期化 |
| `0x831410` | `str x23,[x8,#0xc8]` | viewのPoseUpdaterへswitcher格納 |
| `0x831420–0x831424` | `cmp x25,x8; b.lt 0x8312DC` | 次ビューも別生成 |
| `0x831448` | `bl 0x837898` | 各CameraPoseUpdater::init |

**結論の範囲**：初期化時に別々の配列が確保されることは確定。ただし、後から別の機能がこの領域にrequestやticketを登録しない、という保証ではない。既存の`ObserverCameraPreflight`がview1の空きと複数領域の非共有を検査するのは妥当な初期ガードである。

## 3. 配列サイズと範囲チェック（重要）

`CameraSwitchRequestInfo::CameraSwitchRequestInfo`は`0x83A570`（size`0x5c`）。内部`mRequests`のために`0x20`バイトを確保し、初期化時には4ポインタ分をゼロクリアする。

`CameraSwitchRequestInfo::addRequest`は`0x83A5CC`（size`0x28`）。

~~~asm
83a5cc: ldrsw x8, [x0, #0x8]      ; mNumRequests
83a5d0: ldr   x9, [x0]            ; mRequests
83a5d4: str   x1, [x9, x8, lsl #3]  ; mRequests[mNumRequests] = ticket
83a5e4: add   w8, w8, #0x1
~~~

この関数自体には`mNumRequests < 4`の比較がなく、満杯の配列に対して追加を呼べば範囲外書き込みの可能性がある。ゲーム全体が必ず範囲外になるという意味ではないが、**観賞用カメラのrequest追加を実装する前に、優先度ごとの上限と追加元を確認する必要がある**。

さらに`CameraSwitcher::init`（`0x839D70`）は、内部の優先度別キュー13個を作る。`0x839DE0–0x839DEC`を見ると`index==4`の容量は`4`、それ以外は`1`になっている（こちらは`CameraSwitchRequestInfo`の4件配列とは別の内部キュー）。名称や所有を混同しない。

| 対象 | 個数 | 1要素の容量（NSO確認） |
| --- | ---: | --- |
| Directorのviewごとのstart/end`CameraSwitchRequestInfo`配列 | 各13 | それぞれの`mRequests`は4ポインタ |
| 各switcherの内部優先度別キュー | 13 | index 4だけ4件、他は1件 |
| switcherインスタンス | 各viewに1 | targetなどの共有を解決するものではない |

[OdysseyDecomp CameraSwitchRequestInfo.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraSwitchRequestInfo.h)でフィールド名`mRequests` / `mNumRequests`と`sizeof=0x20`を確認できる。

## 4. 同じticket/poserを別viewへ渡す危険

`CameraPoseUpdater::trySwitchCamera`（`0x837A88`）の`0x837D0C–0x837D24`：

~~~asm
837d0c: ldr x8, [x0]            ; ticket->mPoser相当
837d10: ldr x9, [x19, #0x28]    ; updater->mViewInfo
837d14: str x9, [x8, #0xa8]     ; poser->mViewInfo = updater view
837d18: ldr x8, [x19, #0xa0]   ; ticket
837d1c: ldr x0, [x8]           ; poser
837d24: bl 0x833534           ; CameraPoser::appear
~~~

この更新はviewに固有の入出力データへ書くのではなく、**ticketが指すposer自身のメンバー**を書き換える。view0とview1が共通poserを指す場合、view0側のposer->mViewInfoがview1を指すことになる。[OdysseyDecomp CameraPoseUpdater.cpp 185–207行](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L185-L207)と対応。

これは**既存ticket共有による二重更新を禁止する明確な根拠**。未登録cloneを別ticket/poserとして用意する方向性を支持するが、cloneだけで共有`sceneInfo`の問題が解決するわけではない。

## 5. カメラ更新を再利用する場合の不足分

仮にview1だけの`CameraPoseUpdater::update`を起動できたとしても、`exeActive`が`mIsMainView`を立て、`update`が`mViewInfo->isValid`に書く。`ClippingJudge`は有効viewの双方からfrustumを作るため、描画以外のゲーム状態へ影響し得る。[出典台帳 S08/S17](TAS_OBSERVER_CAMERA_PROVENANCE.md)

逆にupdaterを使わず`FollowLimit::movement / calcCameraPose`だけを実行すると、updaterの`CameraInterpole`、`CameraShaker`、`Projection`、`ViewFlag`、視点切替で扱う`CameraStartInfo`との整合性が欠け得る。**純正カメラの完璧な再現は未達**。[OdysseyDecomp CameraPoseUpdater.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Camera/CameraPoseUpdater.cpp#L83-L112)

## 6. 次にCodexが実装前に証明すること

1. 観賞用ticket・poser・poserサブオブジェクトの専有と生存期間。view0のticket/poserと全ポインタが別であることを確認する。
2. 自前`CameraPoserSceneInfo`を生成する場合、`CameraDirector::createCamera`が`init`前に元sceneInfoを設定する点を考慮して、どの段階で注入するか調査する。生成後の単純なsetterだけでは不十分な可能性がある。
3. view1の独立request領域が現在未使用かだけでなく、シーン・デモ・ステージの進行中に再利用されないか監視する。キューは満杯時に安全なaddができるとは限らない。
4. view1を`isValid`でグローバル公開しないまま、observerの姿勢補間・衝突・クリッピング・描画を処理できる設計を検証する。
5. TASオフ／オン無操作／オン操作で、元カメラ・プレイヤー入力・フレーム状態を比較する。静的解析で副作用の可能性を絞れても、最終的な実行時保証は別途必要。

**未実施**：実ゲームでの独立switcher運用、cloneのstart/movement、TAS中の描画試験。既存の「未登録clone生成成功」を上記の安全性の証明として扱わない。
