# Joy-Conなしのm-dd下投げ：追加対応（利用者実機確認済み）

再現条件はJoy-Conなし・地上で静止。前回の修正後はクラッシュせず、下投げではなく通常の振り投げになったとの実機報告。

## 最新の実機結果

利用者から、8a54aa6の変更でJoy-Conなしでも下投げができたとの確認を得た。途中の「変わらない」という報告は利用者によって訂正された。種別変更を取り消す作業と診断表示の追加はキャンセルし、8a54aa6の実装を維持する。こちらから実機を操作して確認したものではない。

## 最終フレームの終了順序の修正

追加の実機情報では、m-ddをスクリプト末尾に置くと通常投げになり、後ろに数フレーム足すと下投げになった。したがって、先の成功報告だけではJoyDual種別変更の効果を単独では証明できない。

現行の順序を追うと `RunTasHookScene -> runTas -> STAS::exeUpdate -> orig(scene)`。以前はexeUpdate内で最終コマンドを適用した直後にendScriptし、センサー数・種別を復元していた。その後でorig(scene)がゲームを更新するため、最後の合成入力をゲームが処理するときにはTASの状態が解除されていた。

最終フレームでは終了予約だけを立て、orig(scene)の後のfinishFrameで終了処理するよう変更した。手動End・失敗時は引き続き即時終了し、予約も消す。既存のフレーム番号・入力値・物理接続フラグ・Ghost記録終了の指定は変更していない。

ホストテストでは実際のexeUpdate/finishFrame/endScript/MOTION本体を使い、「TAS更新→ゲームが読む位置で状態を検査→後処理」の順で確認する。変更前のexeUpdateに戻すと状態検査が失敗し、変更後は1P/2P・末尾待機なし/あり・手動End・後処理の重複呼び出しで通過する。ASan/UBSan、既存logger/parser/directoryテストも通過。変換器の実出力でも末尾m-ddの最終フレーム番号と左右のペイロードを確認した。

`cmake --build build-hakkun -j8`成功。静的検証では新しい起動時importなし、ELF/NSO/配置用subsdk4の一致を確認する。実機で「末尾m-ddでも下投げになる」ことはこの変更後にはまだ未確認。ゲーム内の認識が複数フレームを要する場合までホストテストで保証するものではない。

新しいZIPは `build-hakkun/LunaKit-hakkun-final-frame-fix.zip`。同梱の `smo/tas/scripts/m-dd-last-frame.stas` は60フレーム待機後のm-ddで終了し、比較用 `m-dd-check.stas` はその後に119フレームある。地上静止状態から両者を比較する。以前のZIP名も同じ最新生成物に更新する。

## 確認と今回の小さな変更

TSV-TAS-2の実際の変換器で `60\tls(0) / 1\tm-dd / 119` をSTAS化し、frame 60の左右それぞれに加速度(0,3,0)・角速度(2,0,0)が入ることを確認した。これは変換器単体の確認で、利用者の実際のスクリプトを検査したものではない。

[OdysseyDecompのPlayerInput.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/master/src/Player/PlayerInput.cpp) では、通常の振りはisSwingAnyHand、両手振りはisSwingDoubleHandSameDirと異なる判定になる。[JoyPadAccelPoseAnalyzer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/master/lib/al/Library/Controller/JoyPadAccelPoseAnalyzer.h) と[OdysseyHeadersのNpadController.h](https://github.com/MonsterDruide1/OdysseyHeaders/blob/master/al/Library/Controller/NpadController.h) も照合した。ただし両手方向判定の中心部分とisEnableConsiderCapThrowDoubleSwingの本体は未逆コンパイルで、接続種別が今回の根本原因だと確定できたわけではない。

前回はセンサー数を合成入力に合わせたが、コントローラー種別は物理機器由来のままだった。今回は左右の有効な加速度・ジャイロAddonが2組あるときだけ、既存のNpadControllerの種別をTAS中はJoyDualにする。終了時には保存しておいた元の種別とセンサー数を復元する。2組ない場合は種別を偽装せず、前回の安全なスキップと警告を維持する。

変更は `include/smo-tas/STAS.h` の保存用フィールド1つと `src/smo-tas/STAS.cpp` の小さな処理追加。OS/HID仮想デバイス、Addonの新規生成、接続済みフラグの変更、判定関数の強制フックは追加していない。途中で追加した診断表示も取り除いた。

この変更で下投げ成功の実機報告を得た。ただし、左右2組のAddonがない構成まで対応できたことを意味しない。

## 検証と配置

- `python3 tests/test_mdd_export.py`: 実際のTSV-TAS-2変換器が左右へm-ddを出すことを確認（変換器は変更しない）。
- `python3 tests/test_tas_safety.py`: ASan/UBSanで左右別コマンド、未接続相当、1P/2P、Addon欠落、元の種別・センサー数への復元を確認。
- 既存のparser・directory・loggerのASan/UBSanテストも通過。
- `cmake --build build-hakkun -j8` 成功。ELF/Sail DBに新しい起動時依存なし、NSO/ELF/配置用subsdk4の一致を確認。

実機用は `build-hakkun/LunaKit-hakkun-virtual-joycon-fix.zip`。中のatmosphereをSDルートへ配置する。同梱の `smo/tas/scripts/m-dd-check.stas` は1Pで60フレーム待機後に1フレームのm-ddを入れる。地上で静止してStartし、下投げになるか確認する。

8a54aa6時点のsubsdk4 SHA-256: `222185d6a40ea1705db65aa372957d9e82c965994006b48d979d0241353afc65`

利用者の実機では下投げ成功を確認。今後ほかの条件で通常投げになる場合は「Motion input unavailable…」の有無と、利用したSTASを確認して次の判断をする。全コントローラー構成での完全対応や、ゲーム内の判定本体まで確認できたとは扱わない。

### 🌐 Community Wisdom: [Testing a deterministic browser game: seeds, replay and invalid state](https://dev.to/yulingg_zhang_dfbce7a345a/testing-a-deterministic-browser-game-seeds-replay-and-invalid-state-12ob)
> **Source**: [yulingg_zhang_dfbce7a345a](https://dev.to/yulingg_zhang_dfbce7a345a)
> **Tags**: `debugging`, `gamedev`, `testing`
>
> 再生入力の検証と、実際の結果が正しいことは分けて確認する。本件のSwitch固有の根拠には使わない。
>
> 🔗 [Read Full Discussion](https://dev.to/yulingg_zhang_dfbce7a345a/testing-a-deterministic-browser-game-seeds-replay-and-invalid-state-12ob)

最終フレーム修正版subsdk4 SHA-256: `9e847bc6002cca5f7e96b481c0e25c7f75595bd1a70f5840514713b14ab4282d`
