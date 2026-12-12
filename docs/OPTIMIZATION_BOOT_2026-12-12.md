# LunaKit の起動時間と sail の版別シンボル解決

2026-12-12。対象は `port/smo130` の `b4cfdad`、Hakkun `bd608cc`。1 つの Debug ビルドで SMO 1.0.0 と 1.3.0 を扱う。**実機では未確認**。

## 結論

**499 ms の回は指定のログに残っておらず、原因は確定できない。** 版・モジュール・直前の処理もその回については不明。現存する 3 回はすべて 1.3.0 で、sail は 4.61〜6.96 ms だった。

一方、現ビルドで再現できる負荷が 2 つあった。

- **1.0.0 の sail** は 1.3.0 用の候補が外れるたびに診断を出し、同じ候補を再試行することもあった。実際の ELF と模擬したモジュールで、起動時の不要な診断が **566 件から 0 件**になった。1.3.0 の起動時は元から 0 件。
- **1.3.0 の `boot.log`** は 1 行ごとに開閉していた。既存ログと同じ成功経路で **49 組から 3 組**に減らした。これは sail の計測終了後の改善。どちらも短縮したミリ秒数は未測定。

## 残っていた Yuzu ログ

`%APPDATA%/yuzu/log/` の両ファイルを全件検索した。表の時刻はログ冒頭の秒、行番号は `loaded symbols in` の位置。「旧」は `yuzu_log.txt.old.txt` の別々の起動。

| ファイルと行 | `BootGame` | `loading module versions` | `nnSdk` | `RedStar.nss` | `loaded symbols in` | `hkMain` |
|---|---:|---:|---:|---:|---:|---:|
| `yuzu_log.txt:7092` | 4.697402 | 11.586339 | 11.590452 | 11.590467 | 11.618231 | 11.654134 |
| 旧 7092 | 7.634486 | 13.880372 | 13.883583 | 13.883592 | 13.910204 | 13.954553 |
| 旧 21174 | 355.468952 | 360.348642 | 360.352782 | 360.352799 | 360.374952 | 360.401081 |

以下は順に、共通の版表示と各回の計測メッセージ（Yuzu の接頭辞を除く）。

```text
hk::sail: Module[nnrtld] Version: Skipped
hk::sail: Module[nnSdk] Version: 130 (idx: 4)
hk::sail: Module[RedStar.nss] Version: 130 (idx: 4)
```

```text
hk::sail: loaded symbols in: 110634tix / 5.76ms / 5762us
hk::sail: loaded symbols in: 133545tix / 6.96ms / 6955us
hk::sail: loaded symbols in: 88571tix / 4.61ms / 4613us
```

3 回とも `BootGame` は 1.3.0、`nnSdk` の BuildId 先頭は `fcf93a41b08c5193a1410d262602dc62`。次の行も共通だった。MOD 自体の `smo-lunakit.nss` は `BuildId:  NotFound` なので、3 回の MOD が今回のビルドと同一かは分からない。

```text
[LunaKit] hkMain version=1.3.0 main=0x80004000 build_id=b424be150a8e7d78701cbe7a439d9ebf00000000000000000000000000000000 sail=130 index=4
```

`RedStar.nss` の版表示から計測行までの Yuzu 時刻差は順に 27.764 / 26.612 / 22.153 ms。sail の値はゲストの `cntpct_el0` の差を `cntfrq_el0` で換算しており、ログの時刻差とは一致しない。ログ上の約 0.5 秒の空白だけでは 499 ms の sail 計測を裏付けられない。

## 何を計測しているか

1. `sys/hakkun/src/hk/init/module.cpp` の `__module_entry__` がモジュールを列挙し、`sail::loadSymbols()`、静的初期化、`hkMain()` の順で進む。
2. `sys/hakkun/src/hk/sail/detail.cpp` の `VersionLoader::loadVersions` が `config/VersionList.sym` 由来の表と各モジュールの Build ID 先頭 16 バイトを照合する。main の 100 は index 0、130 は index 4。**タイマー開始はこの後**。LunaKit の `compat::detectGameVersion()` はさらに後の `hkMain` で一度だけ版名と ID を確認する。
3. `sys/hakkun/src/hk/sail/init.cpp` が `parseDynamic`、`forEachPltRelRela`、名前のあるシンボルの解決と再配置先への書き込みを計測する。タイマー停止後に時間を整形・出力する。候補を探している途中のログは計測に入る。SD のマウント、ヒープ、フック設置、フォント読み込みは入らない。

### 事前計算の範囲

- `sys/cmake/sail.cmake` の `usesail` がリンク前に `sys/sail/build/sail` を呼ぶ。`syms/*.sym`、`syms/nn/*.sym` と addon 側を走査し、`sys/sail/src/fakelib.cpp` が `symboldb.o`、`datablocks.o`、リンク用の `fakesymbols.so` を生成する。`senobi/build_npdm.py` は NPDM 生成用。
- **DB 側のハッシュは生成済み**。`.saildb` は 54,061 バイト。32 バイトの見出しレコードが MurmurHash3 の 32 bit 値順に 680 件あり、Dynamic 219 件と MultipleCandidate 461 件に分かれる。後者は別領域の候補列を相対位置と件数で参照する。Dynamic には ELF、DJB2、Murmur の検索値も入る。DataBlock は 0 件で、起動時にパターンを探してモジュール全体を走査する経路はない。
- **インポート名のハッシュは実行時に計算**。`config/config.cmake` は `USE_SAIL TRUE`、`BAKE_SYMBOLS FALSE`。現状は `lookupSymbolFromDb<false>` が `.dynstr` の名前から Murmur を求め、`detail.h` の二分探索でレコードを探す。`SymbolEntry::apply` は解決済みアドレスをキャッシュする。再配置が同名でも検索までの処理は残る。フック用の `hk::util::lookupSymbol<...>` には別途、名前ごとの静的キャッシュがある。
- `BAKE_SYMBOLS` を有効にすると `HK_USE_PRECALCULATED_SYMBOL_DB_HASHES` と `sys/tools/bake_hashes.py` が対になり、未定義名等の文字列を seed 0 の 4 バイト値に置き換えた `.nss.baked` が NSO の入力になる。候補選択、二分探索、動的検索は残る。現環境の `python` には `mmh3` がなく、名前での診断や通常の ELF と NSO の照合にも影響する。約 499 ms を名前の計算に帰せる証拠がないため、設定を維持した。
- `build/compile_commands.json` で sail も Debug の `-O2 -gdwarf-4` を確認した。Release は `-O3 -ffast-math -flto` と `HK_RELEASE` で、sail の通常ログも無効になる。挙動と診断を保つため切り替えていない。

## 版によって変わる処理と修正

`syms/main.sym` の旧版側は名前だけの Dynamic が中心。`parser.cpp` は Dynamic に版制限を付けない。`@smo:130` の 439 件は版ビット付き Immediate（うち 46 件は既存のオフセット 0）。同名の候補では Immediate を優先し、該当しなければ Dynamic が `ro::lookupSymbol` 経由でロード済みモジュールの ELF/GNU ハッシュ表を検索する。候補名の照合にも Murmur を使う。シンボルやオフセットは削除・変更していない。

今回の ELF には `.rela.plt` 377 件と `.rela.dyn` 5,390 件がある。名前のない RELATIVE 5,243 件を除くと、解決対象は 524 件（異なる名前は 423 件）。

| ホストでの再生結果 | 1.0.0 | 1.3.0 |
|---|---:|---:|
| 最初の解決が Immediate | 0 | 380 |
| 動的検索呼び出し、修正前後とも | 423 | 43 |
| `Immediate_WrongVersion` 診断、修正前 → 後 | 566 → 0 | 0 → 0 |
| 修正前後の解決結果が一致した再配置 | 524 / 524 | 524 / 524 |

1.0.0 では 380 件が 130 用 Immediate を試す。旧 `applyMultipleCandidateSymbol` は 2 周目にも Immediate を含めており、この DB の並びでは 186 件が再試行された。いずれも `apply(false, ...)` で想定内の版違いを整形し、Debug では `hkLogSink` から `OutputDebugString` へ送っていた。候補の順序やビルドにより件数は変わり得る。

[Hakkun パッチ](../tools/patches/hakkun-sail-candidates.patch) は非致命的な Immediate の版違いの出力を省き、2 周目は他の候補だけを順に試す。単独の必須シンボルのエラー、全候補失敗時の abort、版表示と時間表示は残る。起動後の同種の候補探索にも適用される。現行ログ 7955 行目の `$initMarioModelCommon` は 30.383523 秒時点であり、起動時の計測には含まれない。

CMake は `build/sail-patched/` にコピーした `detail.cpp` にだけ `git apply --no-index` を行い、`LibHakkun` の該当ソースを差し替える。`sys/` の変更は不要。比較用に `-DLUNAKIT_SAIL_SKIP_RETRIES=OFF` で元の実装に戻せる（既定 ON）。

**仮説**　遅い回が 1.0.0 なら、上記の大量出力と動的検索の多さが候補になる。1.3.0 で同じ DB なら、この版違いの大量出力は説明にならない。エミュレーターの初回 JIT、ページフォールト、ホストの負荷や時間の進み方も未計測。3 回とも Vulkan の `Total Pipeline Count: 6742` は sail より前に出ており、シェーダーキャッシュの有無や待ち時間との因果は判定できない。

## LunaKit の起動処理

既存の 1.3.0 ログで `hkMain` から `nvnBootstrapLoader installed` までの時刻差は順に 63.855 / 198.271 / 35.345 ms。`DisableSocketInit skipped: logger socket inactive` から `collision and execute hooks installed` までは 528.810 / 495.152 / 369.668 ms。後者には ImGui 初期化、フォント読み込み、テクスチャ作成、ヘルパー作成、フック設置、ログ I/O が混在する。個々の所要時間は分からない。

- `src/main.cpp` は `lk130:/lunakit130/boot.log` のハンドルを `hkMain`、`GameSystem::init` 原処理の前、原処理の後の 3 区間で各 1 回開く。既存の 49 行に計測 2 行を追加し、同じ成功経路なら OpenFile と CloseFile が各 46 回減り、Flush 付き WriteFile は 49 回から 51 回になる。各行のデバッグ出力と Flush、失敗時にデバッグ出力だけを続ける動作は維持した。Build ID の 32 回の `snprintf` は 16 進数字の直接変換にした。
- 10 MB の LunaKitHeap とその中の 8 MB の ImGuiHeap、設定やフォントの読み込み、ネットワーク初期化、フックの順序と安全確認は維持した。1.0.0 に SD ログを追加していない。毎フレームの追加処理はない。
- 1.3.0 の `[LunaKit] boot us` はゲスト tick から換算したマイクロ秒。1 行目の `logStart` はファイル作成と最初の出力まで、`bootHooks` はその後の設置。2 行目は `heap`、`logger`、`imgui`、`helpers`（衝突・実行フックを含む）、`gui`（STAS・GhostManager を含む）、`original`（ゲーム本体）、`guiHooks` の各区間。途中で初期化を断念した区間や未到達区間は 0 になり得る。`logWritesTotal` は当該行を出す直前までの OpenFile と WriteFile の累積で、各区間と重なるため合算しない。

## 検証と Yuzu での採取

`cmake --build build -j8` 成功。再構成時の既存の `git describe` は到達可能なタグがなく失敗し、`GIT_VER` は空。コンパイラーの警告もあるが NSO まで生成できた。`for t in tests/test_*.py; do python3 $t; done` は 60 件成功。`python3 scripts/verify_software_keyboard.py build` で ELF と展開した NSO の 3 セグメント、配置用 `subsdk4` の一致を確認した。変更前と `symboldb.o` はバイト単位で一致し、名前付き再配置の名前と順序も同じ。圧縮 NSO は 1,270,454 → 1,270,495 バイト。

`tests/test_sail_boot.py` は実際の `.saildb` と名前付き再配置を修正前後の Hakkun に渡す。モジュールと動的検索結果は模擬し、全候補失敗も確認した。実ゲームの export、アドレスの正しさ、Yuzu の速度はこの試験では検証できない。`tests/test_game_version.py` でログの順序、開閉、Flush、失敗時の動作、二重初期化の防止を確認した。

1. 同じ `subsdk4`、同じ設定で 1.0.0 と 1.3.0 をそれぞれ Yuzu 起動直後と同じプロセス内の再起動で比較する。キャッシュは消さず、初回か再起動か、ゲーム版、MOD のビルド、速度設定、起動中の一時停止の有無を記録する。
2. 各回の直後、ローテーション前に `yuzu_log.txt` を保存する。`BootGame`、`LoadDiskResources`、`Hakkun __module_entry__`、各モジュールの名前・BuildId、`hk::sail: loading module versions` から `loaded symbols in` までの全行（途中の診断と時刻を含む）を残す。遅い回と速い回を対にする。
3. 1.3.0 は `[LunaKit] hkMain` から 2 行目の `[LunaKit] boot us` までと `sdmc/lunakit130/boot.log` も保存する。次の 1.3.0 起動で上書きされる。1.0.0 は前回のファイルが残り得るので Yuzu ログを見る。両版で起動・GUI・TAS が従来どおり動くことを確認する。
4. 1.0.0 で差を切り分ける場合は、上記 CMake オプションだけを OFF / ON にした同条件のビルドで、版表示と計測行の間の `Immediate_WrongVersion` 件数、tix、ms、Yuzu 時刻差を比較する。
