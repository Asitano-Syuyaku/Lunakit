# hakkun 上流更新（2026-10-24）

更新前: `6d9e0e8`。取り込み元: `MrKatzenGaming/smo-lunakit` の
`hakkun`、`1f042b2`（fix tas name display）。未取り込み25コミット
（マージコミットを含む）を履歴を維持してマージした。
更新前の参照は `backup/hakkun-before-upstream-20261024`。

## 統合内容

- Freecam、当たり判定の描画とシェーダー、入力情報ビューアー、
  Mario/Cappy 別の TAS 作者表示、LunaKit フォルダーからのリソース読み込みを導入。
- 競合5ファイルを解消: `STAS.h`、`STAS.cpp`、`Script.cpp`、
  `WindowInput.cpp`、`WindowStagePause.cpp`。
- ローカルの入力表示色と保存設定、日本語ムーン名、任意キーボードの安全な
  export 検索、ロガーの診断保護、TAS 読み込み境界検査とリソース解放、
  Joy-Con なしのモーション注入、最終フレーム消費後の解放処理を保持。
- 自動マージで生じた Logger 無効時の二重解放を既存 ASan テストで検出して除去。
- 上流の SD リダイレクトを補正: 返すファイルパスに `LunaKit/` を含め、
  呼び出し元のパスをローカル文字列で書き換えない。
  ファイル/アーカイブの存在確認は各々専用の trampoline を使う。
- GO/SECTION の文字列終端・境界検査を補い、SECTION の player は0/1を検証。
  追加された非整列の文字列長を `memcpy` で読む。

## 検証

以下すべて成功。既知のコンパイラー警告と CMake の NX 警告は残る。

```sh
PYTHONPATH="$PWD/build-hakkun/python" cmake -S . -B build-hakkun -G Ninja -DCMAKE_BUILD_TYPE=Debug -DDEBUGLOG=1
PYTHONPATH="$PWD/build-hakkun/python" cmake --build build-hakkun -j8
python3 tests/test_stas_parser.py
python3 tests/test_tas_safety.py
python3 tests/test_tas_directory.py
python3 tests/test_tas_commands.py
python3 tests/test_logger.py
python3 tests/test_mdd_export.py
clang++ -std=c++17 -fsanitize=address,undefined -g -I include -I lib/OdysseyHeaders/NintendoSDK tests/software_keyboard_test.cpp -o build-hakkun/software_keyboard_test
build-hakkun/software_keyboard_test
clang++ -std=c++17 -fsanitize=address,undefined -g -I include tests/module_export_lookup_test.cpp -o build-hakkun/module_export_lookup_test
build-hakkun/module_export_lookup_test
PYTHONPATH="$PWD/build-hakkun/python" python3 scripts/verify_software_keyboard.py build-hakkun
```

TAS の切り詰めデータ、GO/SECTION の不正な長さ・終端・player、
1P/2P とモーション終了、ロガー、キーボード検索を ASan/UBSan で確認。
必須 swkbd import は0、NSO の3セグメントと ELF、配置用 subsdk4 の一致を確認。
既存の `sys/tools/senobi/common.py` の未コミット変更は更新前パッチと完全一致。
`temp/` のファイルとサブモジュールの参照は変更していない。

## 配布物と実機確認

`build-hakkun/LunaKit-hakkun-updated-20261024.zip` を作成。
ZIP の CRC、同梱 subsdk4 と生成 NSO、シェーダーリソースの一致を確認。
ZIP 内の `atmosphere/` と `LunaKit/` を SD ルートに配置する。
今回追加された `LunaKit/ShaderData/lkRenderCollision.szs` も必要。

実機動作は未検証。README の対象は SMO 1.0.0。
起動、Freecam、Hitboxes、SD リソースのロード、入力色の保存、
TAS 作者表示と末尾 m-dd を実機で確認する必要がある。
旧 SECTION と新しい player 付き SECTION はペイロード形式が異なるため、
作者情報を含むスクリプトは更新後の形式を使用する。
GitHub への push は実施していない。
