# TAS Observer — 現在のG1b Hook coverageは静的7条件で不合格

調査日: 2026-11-02。対象 `feature/tas-observer-camera`、基準HEAD `4ee3a9ec76d0984c51de4b7ef0b0db56491ae635`。既存のゲーム実行ファイルで確認した関数指紋と、現C++のサイト定義を突合した。**C++機能変更・Yuzu実行はしていない。**

## 現HEADの確定した不足

現 `ObserverSceneTraceSite.h` のsitesは `0x5118C4` worker、`0x50BAFC` E3 worker、`0x4C85F8` Stage deleting dtor、`0x5119C4` Prepare standalone、`0x511A60` Delete standalone、`0x50D330` E3 handlerの6件。**通常Nerveが呼ぶ実関数は `0x511ABC/0x511AEC` であり、現状の2箇所は誤site**。

追加でE3/Hakoniwa Sequence本体のStage直接削除を捕捉する `0x50AF7C/0x50E428` と、Stage通常destructor `0x4C8474` が未監視。さらにHakoniwa Prepare/Delete callbackは今も単引数 `(void* state)` で、実Nerve executeの `(Nerve* x0, NerveKeeper* x1)` とABI不一致。計 **5 site + 2 callback = 7件の静的不合格**。

今回作った [fail-closed checker](../scripts/verify_observer_hook_coverage.py) はこの7条件を検査し、現HEADのsiteとcallback signatureを使った実行ではFAIL 7、必要site・2引数の対照fixtureでは構造PASSを確認した。これは**構造の必要条件**だけであり、callback本体が `state=*(void**)keeper` を正しく扱い、trampolineが実際に動くかは別。StageのD0とD1は連続して両方出ることがあり、2回の独立破棄と誤計数しない。

## 実バイナリから独立計算した指紋

| Hook候補 | size | FNV-1a 64 |
| --- | --- | --- |
| `0x511ABC` | `0x30` | `0xE1D86060AC9E47F2` |
| `0x511AEC` | `0x60` | `0x401E99E89452EFB2` |
| `0x50AF7C` | `0x13C` | `0xB12D2CF5389E2924` |
| `0x50E428` | `0x188` | `0x92FA2FB290E31AED` |
| `0x4C8474` | `0x184` | `0xDEB411F857C40599` |
| `0x50D13C` | `0x1F4` | `0xFDC4A1D218D92B67` |

実行: `python3 scripts/verify_observer_hook_coverage.py .`。現ブランチでは**FAILが正しい出力**。単に既存 `verify_observer_research.py` がNSOのハッシュについてPASSしても、C++フックの実到達性は一切保証しない。

このchecker自体も `sites[]` のアドレスとcallbackの引数**個数**を調べる保守的なlint。Hook installの成功・rollback、Native ABIの型/フィールド参照、CAS成功とReader drain、別スレッド破棄、Yuzu全経路は必ず後続検証する。
