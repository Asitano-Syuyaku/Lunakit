# SMO 1.3.0 の再実装

既存経路には未接続。統合時は呼び出し側で一度だけ版を判定し、1.3.0 の場合だけ使用する。
main 相対アドレスと仮想呼び出しは GameFunctions.h に集約した。sail の追加登録はない。

- n0 単独の +0x38 は low の暫定値。SettingsHooks で clearWallAirLimit と連続する場合のみ、別途用意した clearCapJumpAndWallAirLimit を1回使う。
- n3 は両文字列の仮想枠3を順に呼び、部分一致をローカルで検索する。
- n5 の重み設定と再計算、n11 のレイアウト座標変換、n21 のデバイス行列取得、n32 の部品採点は関数ポインタを引数に取る。N3 で high でも L1-final の high にないため接続保留。特に n32 は L1 で medium。
- n17 は Drawer を受け取る。描画管理本体は B-draw に従い [main+0x14ade08] から取得する。仮想枠3の宣言や旧版から引き継いだ内部配置には未確定箇所がある。実機未確認。

## 静的命令数

指定の Debug ビルド（AArch64、-O2）で
`llvm-nm -SC build/CMakeFiles/smo-lunakit.dir/src/compat/v130/Reimpl.cpp.obj`
の各 T シンボルのバイト数を4で割った。旧版は N3-reimpl/compare.tsv の entry100 と oldExpanded。
展開後は check.py 同様、旧版の Drawer と線処理を含め、新版の n27 に n29 を3回加算する。
その他の呼び先本体と n0 の併用専用関数は集計外。新版には main 基点取得や間接呼び出しの準備、n3 の検索本体を含む。
分岐の両側も数えるため、実行時間の比較には使えない。

|ID|関数|1.0.0 入口|1.3.0 入口|1.0.0 展開後|1.3.0 展開後|
|---|---|---:|---:|---:|---:|
|n0|clearCapJump|3|3|3|3|
|n1|addFloat|40|51|40|51|
|n2|findStateInfo|17|12|17|12|
|n3|isEqualSubString|21|38|21|38|
|n4|getSceneResourceHeap|7|11|7|11|
|n5|setSklAnimBlendWeight|12|14|12|14|
|n6|Draw::registerExecutorListActor|8|7|8|7|
|n7|Draw::registerExecutorListLayout|8|7|8|7|
|n8|Draw::registerExecutorListActorModel|8|7|8|7|
|n9|Update::registerExecutorListActor|8|6|8|6|
|n10|Update::registerExecutorListLayout|8|6|8|6|
|n11|calcWorldPosFromScreenPos|17|17|17|17|
|n12|getFar|13|18|13|18|
|n13|powerIn|1|14|1|14|
|n14|setMoveGoingEnd|3|3|3|3|
|n15|setMoveGoingStart|2|2|2|2|
|n16|tryAllocBuffer|24|35|24|35|
|n17|setDrawContext|2|2|2|2|
|n18|drawCircle32|2|63|54|63|
|n19|drawWireCube|2|59|56|59|
|n20|drawSphere4x8|2|64|55|64|
|n21|setProjection|19|15|19|15|
|n22|drawCylinder32|2|64|55|64|
|n23|drawSphere8x16|2|64|55|64|
|n24|setModelMatrix|10|7|10|7|
|n25|end|2|15|10|15|
|n26|begin|2|16|11|16|
|n27|drawAxis|2|45|626|480|
|n28|drawCube|2|59|56|59|
|n29|drawLine|2|145|192|145|
|n30|setCamera|10|8|10|8|
|n31|subtract|9|7|9|7|
|n32|calcTotalScore|46|43|46|43|
|n33|calcScoreAngleRate|40|50|40|50|
|n34|judgeInArea|2|23|2|23|
|n35|judgeInAreaObb|2|23|2|23|
|n36|getPrismData|5|5|5|5|
|n37|getVertexData|5|5|5|5|
|n38|getTriangleNum|7|7|7|7|
|n39|getAddonByOrder|22|21|22|21|
|合計|40件|399|1061|1549|1496|
