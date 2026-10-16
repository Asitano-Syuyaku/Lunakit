# Japanese / System Keyboard 操作時クラッシュ

作業ブランチ `hakkun`、HEAD `9e0523d` を維持。commit/pushなし。
前回の未コミット起動時修正、テスト、文書を保持して追加修正した。
既存の `sys/tools/senobi/common.py` の変更も保持。

## ボタンと経路

ユーザー確認済みの表示名は **Japanese / System Keyboard**。
`src/devgui/windows/WindowMoonRefresh.cpp` のMoon Refresh画面にある。

修正前の操作経路:

`DevGuiManager::updateDisplay → WindowMoonRefresh::tryUpdateWinDisplay → SoftwareKeyboard::tryResolve → hk::ro::lookupSymbol(const char*) → RoModule::GetSymbolByName`

6関数がすべて見つかると、作業バッファを確保して `MakePreset → SetInitialTextUtf8 → ShowKeyboard → GetExitReason` を実行し、確定・長さ条件を満たす文字列だけ保存する。
フォント切り替えのボタンではない。日本語フォントは起動時の `include/Imgui.hpp::setupFont()` で読み込まれる。
従来のSet Textは `src/devgui/popups/PopupKeyboard.cpp` の独自キーボードを開く別経路。

依頼に挙がった `src/program/ExceptionHandler.cpp`、`src/program/imgui_nvn.cpp`、`src/imgui_backend/imgui_impl_nvn.cpp` は現在の作業対象にはない。
別の旧チェックアウト `~/smo-lunakit` には存在するが、変更していない。
現行の `src/main.cpp` はゲームのsead::system::Printを `seadPrint()` に置換する。独自ExceptionHandlerはインストールしていない。

## ログA

前回の [起動時調査](STARTUP_CRASH_FIX.md) のとおり、GetExitReasonを必須Dynamic参照にしたローカル追加が原因。
`eaf468c` で導入。上流 `source/hakkun` のMoon Refreshにはswkbd呼出しも専用のsym登録もない。
Hakkunは `__module_entry__ → sail::loadSymbols → applyDynamicSymbol` でPLTの非weak参照を先行解決するため、ボタンを押さなくても起動を止める。

修正後の生成物ではswkbdの必須Dynamic参照は0。名前文字列は任意検索用に残るが、起動時importではない。
対象実機のmain/sdkのexport一覧・Build ID・更新バージョン・FWはUNKNOWN。
ヘッダー宣言は存在するが、実機でその公開exportがない理由が非公開実装・リンク省略・別ABIのどれかまでは未確定。未確認の別名・アドレスに置換していない。

## ログBの照合と原因

作業開始時の `build-hakkun/smo-lunakit.nss` に対し、`llvm-addr2line` と逆アセンブルで照合した。

| ログBのoffset | 作業開始時ELFの対応 |
| --- | --- |
| `.nss + 0x1d560` | `Logger::log(const char*, va_list)` のSend呼出し付近 |
| `.nss + 0x1d704` | `seadPrint` |
| `.nss + 0x23f60` | `hk::ro::lookupSymbol(const char*)` のGetSymbolByName呼出し直後 |
| `.nss + 0x17e20` | キーボードボタンの検索コールバック |
| `.nss + 0x41d0` | `DevGuiManager::updateDisplay` |

全5箇所が対応し、ボタンからの検索中に例外が発生し、ゲーム側のUserExceptionHandlerがsead::system::Printで診断し、それをロガーが送信して二次Abortした経路と整合する。
ただしログにBuild IDがないため、同一バイナリと断定はしない。

**コードで確定したロガーの欠陥**:

- 無効化時は `mIsDisabled=true`、`mState=CONNECTED` になる一方、va_list版は無効化フラグを見ずにSendする。
- `mSocketFd` に明示的な無効値がなく、静的インスタンスでは0。ソケット未初期化のままSendへ到達できる。
- 通常の可変長引数版とva_list版で無効時の出力先が異なる。
- Initialize失敗を確認せず続行する。
- 設定内IPのポインターを取得後、その所有バッファをdeleteしてからInetAtonへ渡すuse-after-freeがある。
- hkLogSinkが、整形済みの診断文字列を再びformat stringとしてLoggerへ渡す。

これらのロガー実装は上流にも存在する。
ログB時点のmIsDisabled値やソケット初期化状態そのものはUNKNOWNだが、既存コードだけで二次Abortに至る条件を再現できる。

**最初の例外はUNKNOWN**。ログBには、検索中の元例外の種類・レジスター・fault addressが残っていない。
GetSymbolByName内部のどの読み取りが不正だったか、SDK私有構造のABI不一致か、メタデータ破損かは断定しない。
ただしロガーだけを直して同じ検索経路を残すことはせず、下記の範囲検査付き検索へ置換した。

ログAとBは、起動時の必須解決と、起動後の任意検索という別段階の障害。ログAで起動をAbortしたプロセスで続けてボタンを操作することはできない。
両者を同じ例外・同じビルドとは扱わない。

## 修正ファイルと影響

- `include/helpers/ModuleExportLookup.h`（追加）: ELF64のDynamic/SysV・GNUテーブルを範囲検査して検索。動的タグの終端、シンボルサイズ・数、文字列長、オーバーフロー、関数の定義・公開属性、実行領域内のアドレスを確認。不足・不正・非対応データは0を返す。
- `src/devgui/windows/WindowMoonRefresh.cpp`: 任意検索を新ヘルパーへ変更。従来の未検査なGetSymbolByName/hash-chain走査を呼ばない。全6関数を解決できた場合だけ既存のキーボード経路を実行。
- `include/logger/Logger.hpp`: 明示的な初期値、ソケット初期化状態、再入ガード、診断専用logDebugを追加。
- `src/logger/Logger.cpp`: 両logを共通処理へ統一。無効・未初期化・未接続・無効fdではSendをせずOutputDebugStringへ。初期化・接続・送信失敗を処理し、再入時は送信しない。IPの所有バッファ解放前にコピー。診断sinkは長さ付き生データを直接出力する。
- `src/main.cpp`: 例外診断を含むseadPrintは診断専用出力へ。ロガーがソケット初期化を成功させた場合だけ、ゲーム側の二重初期化を抑止する。
- 前回からの `SoftwareKeyboard.h` と `syms/nn/swkbd.sym` 削除は維持。

Hakkun本体、Abort/アサーション、TAS本体、他のMOD機能は変更していない。
数値はELFフォーマットの構造・タグ定義であり、未確認の関数アドレスではない。
通常の明示的Logger::logによるTCP出力は維持するが、ゲームのseadPrintとHakkun診断はTCPに流さずdebug出力へ変更した。
デバッグ出力が実機でどう収集されるかは環境依存。元の例外を握りつぶす独自ハンドラーは追加していない。

日本語の保存形式・23バイト上限・確定/キャンセル・過長時の既存名保持は維持。
APIが公開されていない構成ではシステムキーボードを利用不可とし、従来Set Textと保存済みUTF-8名を利用できる。
exportが見つかってもSDK ABIまで実機検証できたわけではない。

## 検証

正式MakefileのCMake+Ninjaビルド経路を使い、全ファイルformatの副作用を避けて専用ディレクトリで `cmake --build build-hakkun -j8` を実行。成功。

```sh
python3 tests/test_logger.py
clang++ -std=c++17 -fsanitize=address,undefined -g -I include tests/module_export_lookup_test.cpp -o build-hakkun/module_export_lookup_test
build-hakkun/module_export_lookup_test
build-hakkun/software_keyboard_test
build-hakkun/utf8-verification
PYTHONPATH="$PWD/build-hakkun/python" python3 scripts/verify_software_keyboard.py build-hakkun --before build-hakkun/diagnostics-before-swkbd
```

すべて成功。

- Loggerの本番ソース・ヘッダーから実メソッドを抽出し、SDK/ファイル操作だけホスト用ダブルに差し替えてASAN/UBSAN検証。テスト用実装はMODには含まれない。
- 両logオーバーロード、設定なし/無効、設定読込失敗、Initialize失敗、ネットワーク不可、Socket失敗、Connect失敗、無効fd、Send失敗、再入、診断sinkの`%`/長さ、実際のseadPrintが送信しないこと、長いログ、設定保存後の無効化を検証。
- ELF/SysV・GNUで正常/欠落検索、終端欠落、不正ポインター/文字列/数/タグ値、未定義・データシンボル・コード領域外、壊れたGNU chainを検証。
- 前回の6関数の欠落テスト・UTF-8境界テストも成功。
- ELF/fakesymbols.soのswkbd項目は0、起動時importは修正前から6削除のみで追加0、Sail DBの既存レコードも維持。
- NSO全3セグメントが検査済みELFと一致、配置用subsdk4も一致。

実機の元例外の再現、ゲーム/SDKバージョンごとのABI、日本語変換・キャンセル実動作は未確認。
既知の未確定事項を「実機で直った」とは報告しない。

## 実機確認

`build-hakkun/LunaKit-hakkun-japanese-fix.zip` を使用する。
ゲームを完全終了してからSDルートへ展開する。配置先は `atmosphere/contents/0100000000010000/exefs/subsdk4` と同じディレクトリの `main.npdm`。
LunaKitのリソースは `sd:/LunaKit/`。既存 `LKData` の設定を削除しない。

1. 起動時にログAのUnresolvedSymbolが出ないことを確認。
2. ロガー設定なし/無効でMoon Refreshを開き、Japanese / System Keyboardを押す。API不足なら利用不可表示となり、ゲーム・既存名が維持されることを確認。
3. Set Text、入力表示、TASの通常操作も確認。
4. ネットワークログを使う場合、未接続/到達不能なサーバーで起動・操作してもロガーがAbortしないか確認。接続成功時は明示的なLunaKitログが送信されることを確認。
5. APIがすべて解決できる構成なら、日本語の確定・キャンセル・長すぎる名前の再入力案内を確認。
6. 再クラッシュ時は新しいcrash reportと、対応するELF/NSO、Build ID、SMO更新バージョン、FW、ロガー設定の有効/無効を記録する。これにより残っている一次例外を隠さず追跡する。

### 🌐 Community Wisdom: [dlopen, dlsym, and how PHP loads extensions](https://dev.to/malusev998/dlopen-dlsym-and-how-php-loads-extensions-50i7)

> **Source**: [malusev998](https://dev.to/malusev998)
> **Tags**: `c23`, `libdl`, `dlopen`, `dynamiclibrary`
>
> API宣言と実行時export/ABIの区別を確認する参考。今回のSwitch固有の判断は実ソース・ELF照合・提供ログによる。
>
> 🔗 [Read Full Discussion](https://dev.to/malusev998/dlopen-dlsym-and-how-php-loads-extensions-50i7)
