# TAS・未接続コントローラーのクラッシュ調査（2026-10-17）

Joy-Conなしの下投げは、ゲーム内に左右の加速度・ジャイロAddonが存在する構成なら、小規模な変更で再現できる見込み。今回その経路を修正した。ただし実機でAddonが生成される条件と、下投げの成立は未検証。存在しないAddonを捏造したり、接続状態を偽装する変更はしていない。

## 今回のログから分かったこと

対象は `temp/01792164589_0100000000010000.log`。SMO本体のBuild IDはVersionList100の定義と一致し、このログのゲームはv1.0.0。FWはUNKNOWN。もう一方の `37011348892_010000000000100d.log` は別プロセスのhbloader/NX-Shellであり、SMOの根本原因と混同しない。

旧起動修正相当のソースを、作業ツリーを変更せず `build-hakkun/repro-startup-src` に再構成してビルドした。結果は `build-hakkun/repro-startup-build/smo-lunakit.nss`。

| ログの.nssリターン位置 | 呼び出し命令位置（-4） | 再構成ELFで一致した処理 |
|---|---|---|
| 0x2045c | 0x20458 | STAS::updateDir: DirectoryEntry配列のnew[] |
| 0x20654 | 0x20650 | STAS::tryLoadScript: updateDir呼び出し |
| 0x204f8 | 0x204f4 | STAS::tryStartScript: tryLoadScript呼び出し |
| 0x19a8c | 0x19a88 | WindowTAS: Startボタン |
| 0x1d560 | 0x1d55c | Logger::log(va_list): Send呼び出し |
| 0x1d704 | 0x1d700 | seadPrint: Logger呼び出し |

複数のアドレスと呼び出し命令が一致するため、提示された例外はStart時の一覧更新・ヒープ確保経路で発生した可能性が非常に高い。m-dd適用箇所の直接NULL参照を示すスタックではない。MODのModule IDは0なので、同一バイナリだとIDで証明できたわけではない。

`sead::ExpHeap::tryAlloc + 0xf8` 内部のどの読み書きが失敗したか、ヒープ破損・メモリ不足・その他のどれかは、二次Abort後のログだけでは確定できない。特に以下の確実な不備を発見したが、実機で今回の例外を起こした原因と断定はしない。

- endScriptがdelete後にmScriptをNULLに戻さない。ロード失敗後の再試行、End All連打、終了後の再開で二重解放や解放済み参照が可能。同じホストハーネスでNULL代入を除くとASanがdouble-freeを検出し、修正後は通過。
- updateDirが成功時にDirectoryHandleを閉じない。反復Start/Refreshでリソースを漏らす。
- コントローラーのポート範囲とAddonの有無・所有者を検証しない。
- 1P用の変換器出力にも2Pの初期化CONTROLLER/MOTIONが含まれる。LunaKit側で参加プレイヤーを区別しない。
- コマンドヘッダーの48bitサイズをu64で読むため、最短のPAUSEで2バイト先まで読み得る。ペイロード長の検証も不足。

これらの元のSTAS実装は、ローカルで照合した上流 `MrKatzenGaming/smo-lunakit` のhakkun（a552313978f3e905b2ea2a80a4f7473e04b3bd77）にも存在する。以前のキーボードの必須swkbd依存はローカル追加由来であり、今回のSTAS不備とは分けて扱う。

## 修正

- `src/smo-tas/STAS.cpp`、`include/smo-tas/STAS.h`: 解放後NULL化、選択エントリー初期化、ディレクトリ全経路Close、件数・乗算・空き領域確認、1～2プレイヤー制限。1Pでは2P命令を無視し、2Pはスクリプトとシーンの両方が2Pのときに処理する。
- `include/helpers/TasController.h`: Manager、ポート範囲、NULL、Npad IDを確認してからキャスト。未接続という理由だけでは排除しない。
- MOTIONでは加速度・ジャイロの連続した有効ペア数を確認し、その数だけsensor countに設定。Addonの種別・所有者を確認し、存在する側に値と有効フラグを設定。元のsensor countは終了時に現在のコントローラーと同じオブジェクトであることを確認して復元。非参加コントローラーの通常入力処理をTASフックで止めない。
- `src/devgui/windows/WindowTAS.cpp`: 非ゼロのモーションを渡せない側がある場合に警告。通常のゼロ初期化だけでは警告しない。
- `src/devgui/windows/WindowStagePause.cpp`: 入力バッファ処理の未使用Addon取得と無条件sensor count=2を除去。存在する参加コントローラーのスティック・ボタンだけをリセット。
- `src/devgui/windows/WindowInput.cpp`: コントローラーがない場合の表示更新をスキップ。
- `src/smo-tas/Script.cpp`、`include/smo-tas/Script.h`: ヘッダー・メタデータ・ペイロード境界と固定長コマンドの最小長を確認。48bitサイズは6バイトだけ読み、非整列読み出しはmemcpyへ。文字列の終端も確認。

ロガーの前回の未コミット修正は維持。両logオーバーロードを統一し、無効・未初期化・未接続・無効fdではSendを呼ばない。初期化・接続失敗、IPバッファの寿命、再入も処理する。例外出力のseadPrintとHakkun診断sinkはソケットを使わずOutputDebugStringへ送るため、元例外の診断でSendアサーションを重ねない。元の例外を握り潰す処理は追加していない。

## 物理Joy-Conがない場合

MonsterDruide1の[JoyPadAccelerometerAddon.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/master/src/Library/Controller/JoyPadAccelerometerAddon.cpp) では通常のcalcが接続状態・sensor countを確認して加速度と有効フラグを更新する。[PadGyroAddon.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/master/src/Library/Controller/PadGyroAddon.cpp) も有効状態を更新する。TASは既存オブジェクトへの書き込みを行い、参加コントローラーの通常calcを抑止するので、そのAddonがあれば接続なしで合成値を保持できる設計。

ただし、未接続・Proコントローラーで左右2ペアが必ず生成されることは、利用可能なコンストラクター情報だけでは確認できない。現在のID/所有者チェックはNULL・別種・別所有者へのアクセスを防ぐもので、壊れた任意アドレスを有効なメモリだと証明するものではない。

Addonが不足する構成では、その側をスキップして警告する。両側m-ddの完全再現や下投げ成功は保証しない。追加の仮想Addon/入力経路が必要かは、実機確認後に判断する。未確認のコンストラクターアドレス、ダミー、mIsConnected偽装は使っていない。

## ビルド・検証

正式Makefileが使用するCMake/Ninja経路で `cmake --build build-hakkun -j8` を実行し成功。既存のコンパイラー警告はあるがビルドエラーなし。ホストのテストダブルはMODにはリンクしない。

```sh
python3 tests/test_tas_safety.py
python3 tests/test_tas_directory.py
python3 tests/test_stas_parser.py
python3 tests/test_logger.py
build-hakkun/module_export_lookup_test
build-hakkun/software_keyboard_test
PYTHONPATH=build-hakkun/python python3 scripts/verify_software_keyboard.py build-hakkun --before build-hakkun/diagnostics-before-swkbd
```

- 実際のMOTION/endScript本体を抽出してASan/UBSan: 接続/未接続相当、1P/2P、シーン不一致、NULL Manager、無効ポート、NULL Controller、Addon欠落・種別/所有者不一致、1ペア、連続Endを通過。
- 実際のupdateDir本体: 1000回の更新、成功/失敗すべてのClose、負数/過大件数、空き領域不足、空ディレクトリを通過。
- 実際のScript loader/reader: TSV-TAS-2生成の2496バイトサンプル、その全短縮プレフィックス、8バイトPAUSE、過大/短小MOTIONをASan/UBSanで通過。テストはサンプルがない環境では内蔵の最小STASを使う。
- ロガー: 実際の両オーバーロード、無効/未初期化、各失敗、再入、診断出力をASan/UBSanで通過。
- 任意キーボード・範囲検査付きexport検索の既存テストを通過。
- ELF・Sail DB: 起動前の必須swkbd 6依存が除去され、新しい起動時import/解決レコードを追加していない。NSOの3セグメントとELFの対応、配置用subsdk4との一致を確認。

ホストテストの「未接続」「Pro相当」はSDK/コントローラーダブルによる状態の検証。実機でAddonがどう生成されるか、SMOが下投げを成立させるか、2P切替アプレットの挙動は未検証。任意の他のDynamic Symbolがすべて実機で存在すると確認したわけでもない。実機テストは利用者側で実施。

## 配置と実機確認

`build-hakkun/LunaKit-hakkun-motion-fix.zip` 内の `atmosphere` をSDルートに配置する。配置先は `atmosphere/contents/0100000000010000/exefs/subsdk4` と `main.npdm`。以前のlocal/startup-fix/japanese-fix ZIPも同じ最新生成物へ更新した。

旧LunaKit binary形式ではなく、現在の変換器のSTAS形式を使用する。

| 実機条件 | 確認内容 |
|---|---|
| Joy-Conなし・通常TAS | Start/終了/再StartとEnd All連打で落ちず、通常入力が再生される |
| Joy-Conなし・m-dd | 下投げが成立するか。Motion input unavailable警告の有無を記録 |
| Joy-Con接続・m-dd | 下投げと既存モーションが維持されるか |
| Pro・m-dd | 警告の有無、片側しかない場合の安全性、下投げ成立の可否 |
| 各条件の1P/2P | 1Pで2Pを操作せず、2Pは両プレイヤーを再生するか |
| 旧形式/壊れたSTAS→正常STAS | 失敗後の再試行で二重解放しないか |

まだ落ちる場合は新しい.log、使用したsubsdk4、STAS、接続構成、押した操作と警告の有無を対応付ける。ログ中のアドレスはビルドで変わるので、旧オフセットを新ELFへそのまま当てはめない。ネットワーク二次Abortが消えた後の元例外を改めて解析する。

調査開始時のブランチはhakkun、HEADは9e0523dd0ca3b3df8f50e87ee96c5718292a83be。調査・修正時には既存の未コミット変更を保持し、commit/pushは実行しなかった。その後の利用者の依頼により、同じブランチで実装単位にcommitした。pushと、別の `~/smo-lunakit` の変更は行っていない。

## Community Wisdom

LegacyCPPの[S2 — Heap Corruption Crashes: How to Diagnose and Fix Them](https://dev.to/legacycpp/s2-heap-corruption-crashes-how-to-diagnose-and-fix-them-5gll) は、ヒープ破損が後の確保で発覚し得る点と、ASanで寿命/境界違反を検出する手法を説明している。今回は調査手法の参考とし、Switch固有の原因の根拠にはしていない。

最終subsdk4 SHA-256: `14354d7e71506a9d0453d0488c4e96dc18f9731f99c251feac845e667558d6a6`
