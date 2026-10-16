# Joy-Conなしのm-dd下投げ：追加対応

再現条件はJoy-Conなし・地上で静止。前回の修正後はクラッシュせず、下投げではなく通常の振り投げになったとの実機報告。

## 確認と今回の小さな変更

TSV-TAS-2の実際の変換器で `60\tls(0) / 1\tm-dd / 119` をSTAS化し、frame 60の左右それぞれに加速度(0,3,0)・角速度(2,0,0)が入ることを確認した。これは変換器単体の確認で、利用者の実際のスクリプトを検査したものではない。

[OdysseyDecompのPlayerInput.cpp](https://github.com/MonsterDruide1/OdysseyDecomp/blob/master/src/Player/PlayerInput.cpp) では、通常の振りはisSwingAnyHand、両手振りはisSwingDoubleHandSameDirと異なる判定になる。[JoyPadAccelPoseAnalyzer.h](https://github.com/MonsterDruide1/OdysseyDecomp/blob/master/lib/al/Library/Controller/JoyPadAccelPoseAnalyzer.h) と[OdysseyHeadersのNpadController.h](https://github.com/MonsterDruide1/OdysseyHeaders/blob/master/al/Library/Controller/NpadController.h) も照合した。ただし両手方向判定の中心部分とisEnableConsiderCapThrowDoubleSwingの本体は未逆コンパイルで、接続種別が今回の根本原因だと確定できたわけではない。

前回はセンサー数を合成入力に合わせたが、コントローラー種別は物理機器由来のままだった。今回は左右の有効な加速度・ジャイロAddonが2組あるときだけ、既存のNpadControllerの種別をTAS中はJoyDualにする。終了時には保存しておいた元の種別とセンサー数を復元する。2組ない場合は種別を偽装せず、前回の安全なスキップと警告を維持する。

変更は `include/smo-tas/STAS.h` の保存用フィールド1つと `src/smo-tas/STAS.cpp` の小さな処理追加。OS/HID仮想デバイス、Addonの新規生成、接続済みフラグの変更、判定関数の強制フックは追加していない。途中で追加した診断表示も取り除いた。

これはコントローラー種別不一致への修正候補。左右2組のAddonがない構成や、別のゲーム内判定が原因の場合は下投げまで直らない可能性がある。

## 検証と配置

- `python3 tests/test_mdd_export.py`: 実際のTSV-TAS-2変換器が左右へm-ddを出すことを確認（変換器は変更しない）。
- `python3 tests/test_tas_safety.py`: ASan/UBSanで左右別コマンド、未接続相当、1P/2P、Addon欠落、元の種別・センサー数への復元を確認。
- 既存のparser・directory・loggerのASan/UBSanテストも通過。
- `cmake --build build-hakkun -j8` 成功。ELF/Sail DBに新しい起動時依存なし、NSO/ELF/配置用subsdk4の一致を確認。

実機用は `build-hakkun/LunaKit-hakkun-virtual-joycon-fix.zip`。中のatmosphereをSDルートへ配置する。同梱の `smo/tas/scripts/m-dd-check.stas` は1Pで60フレーム待機後に1フレームのm-ddを入れる。地上で静止してStartし、下投げになるか確認する。

subsdk4 SHA-256: `222185d6a40ea1705db65aa372957d9e82c965994006b48d979d0241353afc65`

実機の下投げ成功は未確認。引き続き通常投げの場合は「Motion input unavailable…」の有無と、利用したSTASを確認して次の判断をする。成功確認前に根本原因確定・完全対応済みとは扱わない。

### 🌐 Community Wisdom: [Testing a deterministic browser game: seeds, replay and invalid state](https://dev.to/yulingg_zhang_dfbce7a345a/testing-a-deterministic-browser-game-seeds-replay-and-invalid-state-12ob)
> **Source**: [yulingg_zhang_dfbce7a345a](https://dev.to/yulingg_zhang_dfbce7a345a)
> **Tags**: `debugging`, `gamedev`, `testing`
>
> 再生入力の検証と、実際の結果が正しいことは分けて確認する。本件のSwitch固有の根拠には使わない。
>
> 🔗 [Read Full Discussion](https://dev.to/yulingg_zhang_dfbce7a345a/testing-a-deterministic-browser-game-seeds-replay-and-invalid-state-12ob)
