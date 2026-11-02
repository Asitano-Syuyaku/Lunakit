# E3 Destroy共通入口から削除handler前までの全直接呼出し：音声・GameData・Nerveに限定

調査: 2026-11-02。LunaKit `feature/tas-observer-camera` 開始HEAD `ce24096849db76963d8c33fa6e9963dc9dffd472`。提供SMO 1.0.0 `main-100`、NSO SHA `e21692d90f8fd2def2d2d22d983d62ac81df3b8b3c762d1f2dca9d9ab7b3053a`、.text SHA `ff4af676e05f1b54ce5d558df1acca8d74a6e7558efa73c80348cf085804de6d`。静的ARM64・動的シンボルから直接照合した結果。[B]実命令/シンボル、[I]設計推論。C++/Yuzu/実機実行なし。

## 1. 旧E3フック0x50D330より手前で何を実行するかを確定 [B]

5つのE3 Destroy系Nerveのwrapperは `E3Sequence* x0` を取り、共通の `0x50D13C` へ入る。**entry 0x50D13C〜0x50D1E8まで**の直接B/BL対象を、実.text `0x50D13C≤pc<0x50D1EC` を全4バイト走査して列挙した。

| caller VA | 実BL先 | 動的シンボル |
| --- | --- | --- |
| `0x50D150` | `0x959CC8` | `al::isFirstStep(IUseNerve const*)` |
| `0x50D15C` | `0x52B3E8` | `GameDataFunction::isPlayDemoWorldWarp(GameDataHolderAccessor)` |
| `0x50D174` | `0x9D0F5C` | `al::stopAllSe(al::Scene const*, unsigned int)` |
| `0x50D18C` | `0x80C130` | `AudioDirector::startFinalizeUnsafeModuleInParallelThread()` |
| `0x50D1A4/0x50D1B4/0x50D1C4` | `0x959C58` | `al::isNerve(IUseNerve const*,Nerve const*)` |
| `0x50D1D4` | `0x8257A0` | `al::stopAllBgm(IUseAudioKeeper const*, int)` |
| `0x50D1E4` | `0x7258` | `rs::procForRestart(AudioDirector const*,AudioDirector const*,bool)` |

**計9本すべての直接BL**で、Scene/CollisionParts destructorまたはCollisionDirector/Octreeに直接進むcallは存在しない。これにより、以前曖昧だった「E3 0x50D330より前にScene+0xC0の何かが危険な破棄をする」という懸念の**Scene+0xC0直接処理は音声finalize**と特定できた。ただし`procForRestart`やaudio APIのすべての間接呼出し・共有heapを完全に監査した証明ではない。[B/I]

`0x50D13C`のfirst-stepは `0x50D150 BL isFirstStep` で選別し、非first-stepなら `0x50D154 TBZ→0x50D1E8` を通って、すぐ `0x50D1EC BL 0x50D330` へ進む。first-stepでSceneがnullなら `0x50D17C` から同じ `0x50D1E8` へ迂回できる。

## 2. rs::procForRestartは音声/BGM側の再起動準備 [B]

`0x7258` は動的シンボル `_ZN2rs14procForRestartEPKN2al13AudioDirectorES3_b`。この関数内部のdirect B/BLは次の8本：

| caller VA | target | 下流の動的シンボル |
| --- | --- | --- |
| `0x7284` | `0x809DA0` | alAudioSystemFunction::stopAllSound |
| `0x728C` | `0x809EE8` | alAudioSystemFunction::clearBgmDataForStepOverScene |
| `0x72A0` | `0x82CFC0` | BgmSituationDirector::clear |
| `0x72AC` | `0x82F954` | Bgm3DParamsController::start3D |
| `0x72BC/0x72D8` | `0x812020` | AudioDuckingDirector::finalize |
| `0x72C4/0x72EC` | `0x8120E8` | AudioDuckingDirector::startDucking |

これらは実シンボル・引数の両方でAudio/Bgm系。**従来0x50D13Cと0x50D330の間にあることが分かっていたrestart処理は、少なくとも明示直接呼出し経路では音声・BGM再始動関連**。その中でgameplay/CollisionPartsを更新・破棄する直接callは確認されない。[B]

## 3. 早期停止フックへの影響 [I]

- E3通常Destroy系Nerveでは、従来の`0x50D330`も**既知のnative Stage削除worker start（0x50D3B4）より前**で、そこまでの`Scene+0xC0`処理はAudioDirector。今後`0x50D13C`へ早期value-only hookを追加する理由は、native Terrainそのものの先行破棄が実証されたからではなく、**より早い境界で診断すること**と、別経路の反証を容易にするため。
- `0x50D13C`は5 Destroy Nerve共通で、`E3+0xB0` target Scene値が一致する場合だけ診断対象にする。別の`E3Sequence::~E3Sequence(0x50AF7C)`はDelete Nerveを通らずStageを仮想deleteできるので、**独立の4番目のG1b early gate**（Hakoniwa 2/E3 2）は残る。
- 音声のisFinishedとObserver dummy readerCountは別のアトミック／所有系。ゲーム音声処理を止めず、Stage destructor内に追加lock/waitを入れず、G1bの線形化とworker/dtor前reader=0を実測する。

## 4. オフライン再検証

```bash
python scripts/verify_observer_research.py /path/to/main-100
llvm-objdump -d --start-address=0x50d13c --stop-address=0x50d1f0 text.o
llvm-objdump -d --start-address=0x7258 --stop-address=0x72f0 text.o
```

今回対象範囲の**直接B/BL集合9+8本**を実NSOの4バイト境界で独立走査済み。動的シンボルの名前はMOD0のdynsymから抽出し、実アドレスと照合。間接BLR・別のthread/path・Actorの個別parts有効性はこの監査外。
