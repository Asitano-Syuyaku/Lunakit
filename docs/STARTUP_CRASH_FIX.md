# 起動時 UnresolvedSymbol 調査・修正

> 続報: ボタン押下時の例外とロガーの二次Abortについては [操作時クラッシュ調査](JAPANESE_KEYBOARD_CRASH_FIX.md) を参照。現在の任意検索は範囲検査付きの専用処理へ変更済み。

対象ブランチ: `hakkun`。調査開始時HEAD: `9e0523d`。
既存未コミット変更: `sys/tools/senobi/common.py` の `import sys` 追加。保持した。
commit・pushは実施していない。

## 原因と帰属

報告された `_ZN2nn5swkbd13GetExitReasonEv` は `nn::swkbd::GetExitReason()`。
この依存は上流LunaKitではなく、ローカルの `eaf468c` で追加した日本語システムキーボードに由来する。
`source/hakkun` の Moon Refresh にはこの呼出しも `syms/nn/swkbd.sym` もない。

`OdysseyHeaders/NintendoSDK/nn/swkbd/swkbd.h:164` に宣言があるが、対象ゲームがその関数を公開している証拠ではない。
前回はこの宣言を根拠に6関数を必須のDynamic参照として登録したことが誤り。

初期化経路:

1. `sys/hakkun/src/hk/init/module.cpp` の `__module_entry__()` が `RoUtil::initModuleList()` の後、`sail::loadSymbols()` を実行。アプリ側の `hkMain()` より前。
2. `sys/hakkun/src/hk/sail/init.cpp` がLunaKitのPLT再配置を列挙。`STB_WEAK` 以外は `abort=true` で解決。
3. `sys/sail/src/parser.cpp` は `.sym` の名前だけの行をDynamicとして扱う。`@sdk` はモジュール指定だが、Dynamic項目はアドレス・バージョン付きImmediate項目にはならない。
4. `sys/hakkun/src/hk/sail/detail.cpp:169` の `applyDynamicSymbol()` がハッシュで `hk::ro::lookupSymbol()` を呼ぶ。
5. `sys/hakkun/src/hk/ro/RoUtil.cpp` は登録された全ロード済みモジュールの公開dynsymを検索。特定のSDKモジュールだけを検索する動作ではない。`rtld/RoModule.cpp` は未定義シンボル・COMMONを定義として採用しない。
6. 結果が0かつ `abort=true` のため、`detail.cpp:175` の `HK_ABORT_UNLESS` に到達する。

したがって、キーボードを押していなくても起動時にAbortする。ヘッダー不足や通常のリンクエラーではない。
リンク時にはSailの `fakesymbols.so` が仮の定義を提供するため、コンパイル・リンク成功だけでは対象実機のexport有無を検証できない。

実機ログから確定するのは「対象実機で読み込み済みのモジュール集合から、この公開シンボルを見つけられなかった」こと。
ゲーム/FWのバージョン、非公開実装の有無、別名・別ABI、ゲームにリンクされていない実装かどうかは確定できない。

## 外部・バイナリ調査の範囲

- `MonsterDruide1` の [OdysseyDecomp](https://github.com/MonsterDruide1/OdysseyDecomp) を確認。
  公開 `data/file_list.yml` と `data/data_symbols.csv` に `swkbd` / `GetExitReason` の一致はなかった。ただしゲーム本体の一覧なのでSDK内の不在の証明ではない。
- [OdysseyHeadersのヘッダー](https://github.com/MonsterDruide1/OdysseyHeaders/blob/master/NintendoSDK/nn/swkbd/swkbd.h) の宣言元である [open-ead/nnheaders](https://github.com/open-ead/nnheaders/blob/master/include/nn/swkbd/swkbd.h) にも同じ宣言と `g_ExitReason` 宣言がある。対応する実機exportや検証済みアドレスは得られなかった。
- 利用可能なローカル生成物を検査。修正前LunaKitのdynsymにはGetExitReasonを含む6個の未定義swkbd参照が存在した。
- 対象実機から採取したSMOのmain/sdkバイナリやexport一覧はローカルに見つからず、それらの直接検査は未実施。
- `config/VersionList.sym` は100/101/110/120/130を記載するが、実機のバージョンを推定して適用先を選ぶ根拠にはしない。未知のBuild IDや既存の別シンボルによる起動失敗までは保証しない。

## 修正

- `include/helpers/SoftwareKeyboard.h`: 宣言と同じ関数ポインター型を使用し、6関数を全件解決してから利用可能とする。1つでも欠落すれば失敗を返す。
- `src/devgui/windows/WindowMoonRefresh.cpp`: ボタンを押した時だけ、未発見なら0を返す既存の `hk::ro::lookupSymbol()` を使用する。不足時はSDK関数を一切呼ばず、元のテキストを保持して利用不可を表示する。全関数がある場合は既存の入力・キャンセル・長さ検査経路を維持する。
- `syms/nn/swkbd.sym`: 任意機能を必須にしていた6登録を削除。GetExitReason以外の5関数も、次の起動時Abortにならないよう同時に対応。
- Hakkun本体、Abort条件、SDKヘッダー、その他のMOD機能、確認できていないアドレス・オフセットは変更していない。代替アドレスやダミー実装は使用していない。

影響: この実機ではGetExitReasonを解決できないため、システムキーボードは利用不可になる見込み。
従来のSet Text、保存済みUTF-8名の利用、色設定などは維持する。
この修正は起動と任意機能の分離であり、対象SDKに存在しない機能の実装を補うものではない。
日本語システムキーボードをこの構成でも使えるようにするには、main/sdkのexportとBuild ID、SDK ABI・呼出し仕様の追加検証が必要。`g_ExitReason`への置換やShowKeyboardの戻り値だけでのキャンセル判断は、公開・仕様を確認できないため採用していない。

## ビルドと静的検証

正式なMakefileのdebugターゲットはCMake+Ninjaの設定・ビルドに加えて全ソースをformatする。
無関係な整形を避け、同じCMakeのビルド経路を既存の専用ディレクトリに直接実行した。

```sh
PYTHONPATH="$PWD/build-hakkun/python" cmake -S . -B build-hakkun -G Ninja -DCMAKE_BUILD_TYPE=Debug -DDEBUGLOG=1
PYTHONPATH="$PWD/build-hakkun/python" cmake --build build-hakkun -j8
clang++ -std=c++17 -fsanitize=address,undefined -g -I include -I lib/OdysseyHeaders/NintendoSDK tests/software_keyboard_test.cpp -o build-hakkun/software_keyboard_test
build-hakkun/software_keyboard_test
PYTHONPATH="$PWD/build-hakkun/python" python3 scripts/verify_software_keyboard.py build-hakkun --before build-hakkun/diagnostics-before-swkbd
```

結果: すべて成功。

- NSO/main.npdmの生成成功。
- 全export欠落、6関数それぞれの欠落、全件成功、再試行を実ヘッダーとテスト用関数でASAN/UBSAN検証。解決失敗時にSDK呼出しなし。テスト用関数はMODにはリンクしない。
- 既存UTF-8境界テストもASAN/UBSANで成功。
- 修正後ELFのdynsym・fakesymbols.soのswkbd項目は0。修正前との差分は6参照の削除だけで、新規起動時importは0。
- Sail DBはDynamicレコード6個だけ削除され、残存項目のハッシュ・種類に変更なし。
- NSOの全3セグメントを展開し、検査したELFのPT_LOADと完全一致。配置用subsdk4もNSOと一致。
- lookup用の名前文字列はバイナリに残るが、起動時再配置対象のDynamic参照ではない。

実機起動、システムキーボードの実SDK ABI、実機上の変換・キャンセルは未検証。
ビルド時に既存の警告オプション等の警告は出るが、ビルドは成功している。

## 実機確認

配布物: `build-hakkun/LunaKit-hakkun-startup-fix.zip`。
展開してSDルートへ配置。既存の設定ファイルは削除しない。

- `build-hakkun/sd/atmosphere/contents/0100000000010000/exefs/subsdk4` → `sd:/atmosphere/contents/0100000000010000/exefs/subsdk4`
- 同じディレクトリの `main.npdm` → `sd:/atmosphere/contents/0100000000010000/exefs/main.npdm`
- ZIP内の `LunaKit/` → `sd:/LunaKit/`（フォント等の既存リソース）。

ゲームを終了してから配置し、起動して同じUnresolvedSymbolが消えるか確認。
GUI・Input Display・Moon Refreshの従来のSet Textも確認する。
Japanese / System Keyboardはexportが不足する構成なら利用不可表示となり、ゲームと既存の名前が維持されることを確認。
別のAbortが起きた場合は新しいシンボル名、SMO更新バージョン、FW、main/sdkのBuild IDを記録する。

### 🌐 Community Wisdom: [dlopen, dlsym, and how PHP loads extensions](https://dev.to/malusev998/dlopen-dlsym-and-how-php-loads-extensions-50i7)

> **Source**: [malusev998](https://dev.to/malusev998)
> **Tags**: `c23`, `libdl`, `dlopen`, `dynamiclibrary`
>
> ヘッダー上のAPIと実行時ABI・exportの確認は別という観点を参照。Switch固有の結論は上記Hakkunコードと実機ログによる。記事のPOSIX APIをSwitchへ流用していない。
>
> 🔗 [Read Full Discussion](https://dev.to/malusev998/dlopen-dlsym-and-how-php-loads-extensions-50i7)
