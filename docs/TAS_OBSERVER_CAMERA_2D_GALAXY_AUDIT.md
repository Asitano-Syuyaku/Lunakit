# TAS観賞用カメラ — 2D Galaxy専用制限器の構築・更新経路

調査日: 2026-11-01。対象: SMO 1.0.0 `main-100`。NSO展開・build ID検証は[再現手順](TAS_OBSERVER_CAMERA_REPRODUCE.md)、BYMLフラグ一覧は[パラメータ対応表](TAS_OBSERVER_CAMERA_PARAMETER_MAP.md)参照。

## 確認できた独立モジュール

`CameraPoserFollowLimit::loadParam`（`0x0C7934`）はBYMLの`IsValid2DGalaxy`を`0x0C7DA4`で読み取り、値がtrueの場合、**サイズ`0x70`の`al::CameraVerticalAbsorber2DGalaxy`**を生成し、`poser+0x170`へ保存する。続いて`alCameraPoserFunction::offVerticalAbsorb`を呼ぶ。このパスは[FollowLimitの通常VerticalAbsorber](https://github.com/MonsterDruide1/OdysseyDecomp/blob/696db2ff5ed558b053c753de420504b8682f24b0/lib/al/Library/Play/Camera/CameraVerticalAbsorber.cpp)とは別系統である。[NSO、リンク先は通常版との比較]

| 段階 | 元関数 | 正確なcaller VA | callee VA | 状態 |
| --- | --- | --- | --- | --- |
| BYML判定 | `FollowLimit::loadParam` | `0x0C7DA4` | `0xA2F10C` | `IsValid2DGalaxy`が存在しtrueか |
| オブジェクト生成 | `FollowLimit::loadParam` | `0x0C7DC0` | `0x9813E0` | 専用制限器コンストラクタ |
| 通常吸収器の制御 | `FollowLimit::loadParam` | `0x0C7DCC` | `0x83603C` | `offVerticalAbsorb` |
| 初期化 | `FollowLimit::start` | `0x0C8698` | `0x981444` | `+0x170`非null時だけ`start(poser)` |
| 継続更新 | `FollowLimit::movement` | `0x0C9580` | `0x9814B4` | `+0x170`非null時だけ`update(poser)` |
| 姿勢への制限反映 | `FollowLimit::movement` | `0x0C958C` | `0x981530` | `applyLimit(Vector3f*)` |

**`CameraVerticalAbsorber2DGalaxy`の動的シンボル（本NSO由来）**:

| メソッド | VA | サイズ |
| --- | ---: | ---: |
| constructor | `0x9813E0` | `0x64` |
| `start(const CameraPoser*)` | `0x981444` | `0x70` |
| `update(const CameraPoser*)` | `0x9814B4` | `0x7C` |
| `applyLimit(sead::Vector3f*) const` | `0x981530` | `0x34` |
| `exeNone` | `0x981564` | `0x80` |
| `exeGround` | `0x9815E4` | `0xC8` |
| `exeLimit` | `0x9816AC` | `0xF0` |
| `exeLimitOver` | `0x98179C` | `0x70` |
| `exeLimitAfter` | `0x98180C` | `0x90` |

`exe*`にはこの関数自身への直接BL呼び出しが見当たらないが、**Nerve状態機械から呼ばれ得る**ので未使用とは解釈しない。[NSO]

## 内部動作で確認できたもの

- `start`（`0x98145C / 0x981468 / 0x981474 / 0x98147C`）は、poserの`calcTargetTrans`、`calcTargetGravity`、`calcTargetUp`、`isTargetCollideGround`を取得し、`+0x34`へ接地状態を保存後、Nerveを設定。[NSO]
- `update`（`0x9814F0 / 0x9814FC / 0x981508 / 0x981510`）も同じ4種のターゲット情報を読み、`0x98152C`で内部の`NerveExecutor::updateNerve`へtail-call。[NSO]
- `applyLimit`（`0x981530–0x981560`）は**引数として渡されたベクトルのx/y/zへ書き込む**。`0x981530`の`ldp s0,s1,[x0,#0x50]`から内部の制限量を読み、`0x98154C/0x981550/0x98155C`で出力に反映。[NSO]
- `FollowLimit::movement`は`0x0C9564 ldr x0,[poser,#0x170]`で存在を検査し、`0x0C9580`でupdate、`0x0C958C`でapplyLimitを呼ぶ。ここを経由せず基底`CameraPoser::movement`だけ呼ぶと2D専用補正が欠落する。[NSO]

## 逆解析上の制限

OdysseyDecompの固定コミットには`CameraVerticalAbsorber2DGalaxy`の完全なcpp実装が見つからなかったため、上表のメソッド位置・内部状態・呼び出し先は**提供NSOのシンボルと実命令から**抽出した。一般`CameraVerticalAbsorber`のcppを2D用の実装として扱わない。

## 実装ゲート

1. cloneの`+0x170`は専用ヒープオブジェクトか、シーンの制御器を直接共有していないかを確認する。
2. 専用モジュールの`start/update`が読む`target`および`CameraTargetCollideInfoHolder`の参照寿命・更新順を調べる。
3. `IsValid2DGalaxy`がfalseならこの特別モジュールを作らない、trueなら純正生成順を守る。実行中に手動でtrueへ上書きして「再現」しない。
4. `exeLimit*`のNerve遷移と初期状態の条件を別途解析し、2Dでの純正挙動の再現率を検証する。
5. 実ゲームでのレール・2D・水中・ステージ遷移・TAS再現性の比較は未実施。静的逆解析だけで安全とは断定しない。
