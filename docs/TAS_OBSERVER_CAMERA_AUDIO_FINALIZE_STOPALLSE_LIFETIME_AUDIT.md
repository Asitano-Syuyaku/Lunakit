# TAS観賞用カメラ — Scene+0xC0の正体：AudioDirectorの非同期終了とstopAllSe(0/75)の分離

調査日: 2026-11-02。LunaKit `feature/tas-observer-camera`、調査開始 HEAD `0932a14a391f8b69ac54596606fad8a006477f31`、ユーザー提供 SMO 1.0.0 `main-100`。SHA-256: NSO `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、展開.text `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`、.rodata `f55601eea545f1587cb906c269a74c482a3c30f0676d27733c07ae653ec83e58`、.data `761fa2b864f93c5f903c69506cd5790b60f0420acb63793d9fd718c2c8178586`。**NSOの動的シンボル91,231件とARM64命令を独立に検証**。今回の作業にゲーム変更、Yuzu実行、native地形borrow/queryは含まない。[B]実NSO、[C]既存LunaKit、[I]設計判断。

## 1. 結論：Scene+0xC0はAudioDirectorで、削除状態のready判定はaudio finalize [B]

`al::Scene::~Scene` の動的シンボルは `0x9CE52C`（D1/D2）。実ARM64:

~~~asm
9ce544: ldr x0,[x19,#0xc0]      ; owned AudioDirector*
9ce564: cbz x0,0x9ce56c
9ce568: bl 0x80c1dc           ; al::AudioDirector::finalize()
~~~

`0x80C1DC`はNSO動的シンボル `_ZN2al13AudioDirector8finalizeEv` と一致。この直接callとnative setter/利用側が一致するため、以前の文書で「Scene+0xC0の用途不明オブジェクト」とした対象を**AudioDirector**と確定できる。

| VA | 実NSOの動的シンボル（短縮） |
| --- | --- |
| `0x80C130` | `al::AudioDirector::startFinalizeUnsafeModuleInParallelThread()` |
| `0x80C178` | `al::AudioDirector::updateFinalizeUnsafeModuleInParallelThread()` |
| `0x80C1BC` | `al::AudioDirector::isFinalizedUnsafeModuleInParallelThread()` |
| `0x80C1DC` | `al::AudioDirector::finalize()` |
| `0x80D4C4` | `al::AudioEffectController::startAsyncFinalize(int)` |
| `0x80D518` | `al::AudioEffectController::updateAsyncFinalize()` |
| `0x80D528` | `al::AudioEffectController::finalize()` |

`AudioDirector::isFinalizedUnsafeModuleInParallelThread(0x80C1BC)`は`AudioDirector+0x68`がnullptrならtrue、そうでなければ`AudioEffectController+0x40`の完了byteを見る。start関数の`0x80C140→0x80C14C`とupdateの`0x80C188→0x80C190`は、この同じ`+0x68`の `AudioEffectController` のstart/updateへ接続される。[B]

~~~asm
80c1bc: ldr x8,[x0,#0x68]     ; AudioEffectController*
80c1c0: cbz x8,0x80c1d4
80c1c4: ldrb w8,[x8,#0x40]    ; audio finalize完了フラグ
80c1cc: cset w0,ne
80c1d4: orr w0,wzr,#1         ; controller未設定ならtrue
~~~

AudioEffectController側の名前付き内部状態は `exePrepareFinalize(0x80DE04)`、`exeFinalizeBusGroup(0x80DEAC)`、`exeFinalizeEffectUnit(0x80DF40)`、`exeEndFinalize(0x80DF90)`。これは**AudioEffectControllerの音声終了ステートマシン**に関する条件であり、Scene/Actor/CollisionParts readerの参照数ではない。[B/I]

## 2. Hakoniwa中間Nerve・E3削除状態・両Sequence destructorは音声finalizeを待つ [B]

| 呼出し元 | 音声関連call | 意味 |
| --- | --- | --- |
| Hakoniwa中間Nerve `0x5119F0` | `0x511A18 BL 0x80C130`、`0x511A20 BL 0x80C178`、`0x511A28 BL 0x80C1BC` | 音声並列終了start/update/finished |
| E3 Destroy共通 `0x50D13C` | `0x50D18C BL 0x80C130`、`0x50D174 BL 0x9D0F5C` | Stage用音声停止・非同期終了開始 |
| E3削除handler `0x50D330` | `0x50D37C BL 0x80C178`、`0x50D384 BL 0x80C1BC` | audio finalize更新・終了チェック |
| E3Sequence destructor `0x50AF7C` | `0x50AFC0/0x50AFE0 BL 0x80C1BC`、`0x50AFCC BL 0x80C130`、`0x50AFD8 BL 0x80C178` | audio終了まで更新/待機した後Scene destructorへ |
| HakoniwaSequence destructor `0x50E428` | `0x50E46C/0x50E494 BL 0x80C1BC`、`0x50E478 BL 0x80C130`、`0x50E484 BL 0x80C178` | 同様にaudio終了完了待ち |

**既知の「待機・ready」処理をCollisionParts寿命のための純正barrierと解釈するのは明確に誤り**。AudioEffectControllerの内部完了フラグが1でも、地形所有heap、reader drain、actor生死、Octree list再配置、別threadのNative queryが安全とは言えない。[B/I]

この事実は[Sequence destructor迂回監査](TAS_OBSERVER_CAMERA_SEQUENCE_DESTRUCTOR_DIRECT_SCENE_BYPASS_AUDIT.md)で同定した直接Stage破棄の存在を**変更しない**。先行するaudio完了待ちを、Observerが自由に使える猶予時間と考えることはできない。

## 3. state+0x34 の0/75は効果音停止制御の値 [B]

[Hakoniwa Wait Nerve監査](TAS_OBSERVER_CAMERA_HAKONIWA_WAIT_NERVE_FLAG_READY_AUDIT.md)で `0x510310→0x5119A8`に`w4=0または75`を渡し、`0x5119B8`に`state+0x34`として保存すると判明。さらに：

~~~asm
511a30: ldr x0,[state,#0x20]     ; Scene*
511a34: ldr w1,[state,#0x34]     ; 0 / 75
511a38: bl 0x9d0f5c              ; al::stopAllSe(Scene const*, unsigned int)
9d0f60: ldr x0,[x0,#0xc0]        ; Scene::AudioDirector*
9d0f68: b 0x9e2260              ; alSeFunction::stopAllSe(AudioDirector const*,unsigned int)
9e2260: ldr x8,[x0,#0x10]
9e2278: b 0x9eda18              ; SePlayerGroupKeeper::stopAll(...)
~~~

下流の実シンボルは `al::SePlayerGroup::stopAll` (`0xA83868`)、`al::SePlayer::stopAll(int,char const*)` (`0xA9615C`)、`al::SeRequest::stop(int)` (`0xA9798C`) である。**0/75は効果音（SE）停止へ渡す制御引数**。どの単位で音声fade/stopされるかはこの関数名だけから断言しない。少なくとも**Stage削除worker起動前の安全な75フレーム/75ms猶予ではない**。[B/I]

## 4. G1b設計への修正 [I]

1. `0x80C1BC`のreadyや`AudioEffectController+0x40`は**音声終了の進捗**に限る。Observer lease/地形borrowのQuiesce成功をこのbyteで推測しない。
2. E3 Destroy入口 `0x50D13C` は `stopAllSe` や音声終了開始より前の早期trace候補。Hakoniwa `0x511ABC` はbase Scene ptr null化より先の候補。**Scene destructor直行経路** `0x50AF7C/0x50E428`を別に残す。
3. Stage削除workerまたは両Sequence destructorの開始が、AudioDirector finalizeのready待ちにより遅れても**安全な猶予とは扱わない**。既存Game側音声処理を変更・抑制しない。G1bで非blocking reader停止・別threadの終了順・対象epochの0件を独立計測する。
4. `CollisionParts`はSceneとは別にActor死活とOctree更新によりvalidityが変わる。音声終了の証明が個別地形life/coherenceを保証しない点は[Actor parts監査](TAS_OBSERVER_CAMERA_ACTOR_COLLISION_PARTS_LIFETIME_GATE_AUDIT.md)を参照。

## 5. read-onlyオフライン再現

```bash
python scripts/verify_observer_research.py /path/to/main-100
llvm-objdump -d --start-address=0x9ce52c --stop-address=0x9ce56c text.o
llvm-objdump -d --start-address=0x80c130 --stop-address=0x80c1dc text.o
llvm-objdump -d --start-address=0x5119f0 --stop-address=0x511a60 text.o
llvm-objdump -d --start-address=0x9d0f5c --stop-address=0x9d0f70 text.o
```

今回の独立チェッカー（元NSOをLZ4展開しMOD0動的シンボルを読む）は**14個の実シンボル、35命令、21 B/BLターゲット**の一致を確認しPASS。静的同定は有効だが、Yuzu/実機の動的生存期間やTAS非干渉を実証したものではない。

### 2026-11-02: E3 Destroy共通入口の全9直接callを追加分類

[0x50D13C first-step前段監査](TAS_OBSERVER_CAMERA_E3_PREDELETE_FIRST_STEP_AUDIO_ONLY_AUDIT.md)により、旧E3 hook 0x50D330より前の全9直接BLはfirst-step/GameData/isNerveとAudio/SE/BGM/restartであると確認。rs::procForRestartも8件のAudio/BgmSituation/AudioDucking系直接callを持つ。この範囲に**native CollisionParts/Stageの直接delete呼出しは見つからない**。これを他スレッドやSequence本体destructor経由まで含めた全terrain lifetime保証には拡張しない。
