# progress — 進捗と注意点

作成日時: 2026-08-31 05:46
更新日時: 2026-12-26 04:59

## 残り 8 シーンの本体を植生グラフのモデルへ差し替え（段階 5。2026-12-26 04:59）

赤岳・天狗岳・sea-study（各 16 モデル）、白馬岳・アルブラ峠・ユリア峠（各 15）、ルンゲルン湖（13）、空木岳（12）のモデルの参照を変えた。ほかの値は変えていない（JSON を比べて確認）。**これで既存のシーンはすべて植生グラフ版になった。** 比較は [vegetation-graph.md](../design/vegetation-graph.md)。

- 変更前: `data/Test/<シーン名>-before-vegetation-graph-20261226-0451xx.zip`。Blender 版のモデルは残してある。
- ドイツトウヒ（`Fichte.tgvegetation` と `data/` の `Spruce`）を直した。シード 27、LOD2 の葉を半分、葉の「透ける光」を 0、インポスターの焼き直し。変更前は `data/Test/Spruce-model-before-lod-fix-20261226.zip`。
- **直した不具合: 無効なノードのマスクを使うと、地形がいつまでも表示されなかった。** ルンゲルン湖は River が無効で、その Water を使っているため、平らな面のまま評価が毎フレームやり直されていた（以前からの不具合）。River・Sediment・Crumbling・Scatter・Snow・水滴侵食のマスクは、出どころが無効なら 0 にする（`MaterialEvaluator::RunMaskOp`。Lake などは元からこの動き）。
- 同じ地形を参照する `data/Test/{albura-road,julia-road,lungern}-qa/` の検証用シーンも、開くと新しい植生になる。

検証: 各シーンの 2 視点以上（アルブラ峠は 5）を複製で Blender 版と並べて撮影。本体を Release と Debug で開き、警告・エラーが無いこと、旧モデルを読まないことを確認（画像は `data/screenshots/<シーン名>_vegetation_graph.png`）。Debug / Release をビルドし、CTest 8 本が合格。
**未確認**: 他の GPU 負荷が無い状態でのフレーム時間、移動中の LOD の切り替わり、逆光。River 以外のノードを無効にしたときのマスク。無効にしたノードを有効へ戻す操作。
**注意**: 空木岳の複製の撮影で、アプリを 2 本同時に起動していたときに GPU のデバイスが 1 度失われた（初回の地形評価の途中、0x887A0006）。1 本ずつの 5 回では起きていない。ほかの GPU 負荷との重なりとみているが、原因は確定していない。

次: 段階 6（デカールの移行、改名、goals.md の書き直し）。

## 木曽駒ヶ岳のシーン本体を植生グラフのモデルへ差し替え（段階 5。2026-12-26 04:23）

複製で確かめてから、`data/Scenes/kiso-komagatake/kiso-komagatake_terrain.tgterrain` の 16 モデル（シラビソと立ち枯れ、オオシラビソ、ダケカンバ、ミヤマハンノキ、ハイマツのマット）の参照を変えた。ほかの値は変えていない（JSON を比べて確認）。比較は [vegetation-graph.md](../design/vegetation-graph.md)。

- 変更前: `data/Test/kiso-komagatake-before-vegetation-graph-20261226-042226.zip`。
- 新しいモデル（`VeitchFir`、`MariesFir`、`ErmansBirch`、`MiyamaAlder`）に、元のモデルの `lodScreenSizes` を引き継いだ。同じ樹種を使うほかのシーンを差し替えるときも、このまま使える。
- 同じ地形を参照する `data/Test/kiso-komagatake-qa/`・`senjojiki-qa/` の検証用シーンも、開くと新しい植生になる。

検証: 既定の視点・ブックマーク 2 つ・寄った視点 7 つを Blender 版と並べて撮影。描いた三角形は既定の視点で 35%、谷の眺めで 20% 減り、俯瞰は同じ。本体を Release と Debug で開き、警告・エラーが無いことを確認。画像は `data/screenshots/kiso-komagatake_vegetation_graph.png`。
**未確認**: 他の GPU 負荷が無い状態でのフレーム時間、移動中の LOD の切り替わり、ダケカンバの大きな株の近景。

## 西伊豆のシーン本体を植生グラフのモデルへ差し替え（段階 5。2026-12-26 04:16）

`data/Scenes/nishiizu/nishiizu_terrain.tgterrain` の 15 モデル（イヌツゲ、スギ、ブナ、低いハコネダケ、ススキ）の参照を植生グラフ版に変え、イヌツゲの Model Scatter（ノード 462）の倍率を 0.80〜1.15 から 0.88〜1.265 にした。ほかの値は変えていない（JSON を比べて確認）。

- 変更前: `data/Test/nishiizu-before-vegetation-graph-20261226-041518.zip`（`data/` からの相対パスで入っている）。Blender 版のモデルも残してあるので、このファイルを戻せば元の見た目になる。
- 同じ地形を参照する `data/Test/nishiizu-{color,shrub,summer}-qa/` の検証用シーンも、開くと新しい植生になる。

検証: Release と Debug で本体を開き、警告・エラーが無いことを確認。撮った画像は `data/screenshots/nishiizu_vegetation_graph.png`。
**未確認**: 複製のときと同じ（ブナの近景、移動中の LOD の切り替わり、他の GPU 負荷が無い状態でのフレーム時間）。

## 西伊豆の複製で植生を差し替えて比べる（段階 5。2026-12-26 03:43）

結果は [vegetation-graph.md](../design/vegetation-graph.md) の「シーンで差し替えた比較（西伊豆の複製）」。**`data/Scenes/nishiizu/` は変えていない。** 差し替えたシーンは `build/swap-root/Scenes/nishiizu/graph_saved.tgscene`（`--root build/swap-root` で開く）。

- 西伊豆の笹は高さ 0.48 倍の専用版なので、低いハコネダケ `HakoneBambooLow`（グラフ、3 変種、インポスター、色を合わせたマテリアル）を作り、`assets/vegetation/` と `data/` に置いた。LOD の切り替え（`lodScreenSizes`）も専用版から引き継いだ。
- スギ（`Cedar`）の葉の「明るさ」を 0.6 にし、インポスターを焼き直した（`data/` のモデル。まだどのシーンも使っていない）。
- シーン本体を差し替えるときは、イヌツゲの Model Scatter の倍率を 0.80〜1.15 から 0.88〜1.265 へ変える。

検証: 保存済みの視点 4 つと、寄った視点 6 つを Blender 版と並べて撮影し、参考写真とも並べた。描いた三角形は既定の視点で 12%、近景で 19% 減り、俯瞰は同じ。Debug で差し替えたシーンを開き、警告・エラーが無いことを確認。Debug / Release をビルドし、CTest 8 本が合格。
**未確認**: 他の GPU 負荷が無い状態でのフレーム時間。ブナを近くから見た様子（撮った視点では目立つ所に写っていない）。移動中の LOD の切り替わり。

## ササ・ハコネダケ・ススキを植生グラフで作る（段階 5。2026-12-26 03:28）

比較と作り方は [vegetation-graph.md](../design/vegetation-graph.md)。**これで樹種はすべて揃った。**

- 新しいノード「帯の葉」（`leaf.blades`）。幹と茂みに「しなり」、葉カードに「1 枚目の傾き」を追加。幹の「本数」の上限を 128 にした。既定値では今までと同じ形になる。
- `assets/vegetation/{DwarfBamboo,HakoneBamboo,JapaneseSilvergrass}.*` と、`data/Models/Vegetation/`・`data/MaterialGraphs/` の同じ名前のもの。**既存の `Sasa`・`Hakonedake`・`Susuki` と、それを使うシーン（西伊豆など）は変えていない。**
- 同梱の樹種のテスト（`TestBundled`）は、幹の筒を「角数」が 3 以上の段にだけ求めるようにした。3 種は LOD2 で稈の筒を省くため。

検証: Debug / Release をビルドし、CTest 8 本が合格（`TestBlades` を追加、`TestPatch` にしなりを追加）。既存の 14 グラフの全段のハッシュは変更前と同じ。3 種のハッシュは Debug と Release で一致。Release で Blender 版と並べて LOD0〜2・インポスター・近景・上からの眺めと、225 株の群落を撮影。Debug で `data/` のグラフを 1 つずつエディタで開き、警告・エラーが無いことを確認。
**未確認**: 実際のシーン（斜面）で差し替えたときの見た目と負荷（ササとハコネダケの LOD2 は Blender 版より重い）。逆光の見た目。Debug のアプリを 3 本同時に起動すると、読み込みの後に進まなくなった（1 本ずつなら 22 秒で終わる。原因は調べていない）。

次: シーンの複製での差し替え確認、または段階 6。

## ハイマツのマットを植生グラフで作る（段階 5。2026-12-26 03:05）

比較と作り方は [vegetation-graph.md](../design/vegetation-graph.md)。群落と草の 1 つ目。

- 新しいノード「茂み」（`stem.patch`）。広がりの中に軸を敷き詰める。ササなどのために、地面から伸ばす設定もある。
- 葉カードに「使う軸の割合」（段ごと）と「横の向きのばらつき」、樹冠の法線と芯に「下を埋める」を追加。既定値では今までと同じ形になる。
- `assets/vegetation/DwarfPineMat.*`、`data/Models/Vegetation/DwarfPineMat/`、`data/MaterialGraphs/DwarfPineMat_Needles.sgraph`。樹皮は `DwarfPine_Bark` を共用。**既存の `HaimatsuMat` と、それを使うシーン（木曽駒ヶ岳、白馬岳、空木岳）は変えていない。**
- 直した問題: 葉カードの乱数を 1 つの式で 2 回以上引いていて、順番がコンパイラしだいだった。今回の変更で既存の樹種の形がわずかに変わったので、前と同じ順番に固定した。`--stats` に形のハッシュを足した。

検証: Debug / Release をビルドし、CTest 8 本が合格（茂みのテスト `TestPatch` を追加）。既存の 13 グラフの LOD0 の三角形数は変更前と同じで、全段のハッシュは Debug と Release で一致。Release で Blender 版と並べて LOD0〜2・インポスター・近景・上からの眺めと、225 株の群落を撮影。Debug で `data/` のグラフをエディタで開き、警告・エラーが無いことを確認。
**未確認**: 実際のシーン（斜面）で差し替えたときの見た目と負荷。逆光の見た目。

次: ササ → ハコネダケ → ススキ。稈のしなりが要る。

## ハイマツを植生グラフで作る（段階 5。2026-12-26 02:50）

比較と作り方は [vegetation-graph.md](../design/vegetation-graph.md)。**低木はこれで揃った。**

- 新しいノードは足していない。根元の傾きを 90° 近くにした株立ちの幹に、上を向く枝と針葉を付けた。
- `assets/vegetation/DwarfPine.*`、`data/Models/Vegetation/DwarfPine/`、`data/MaterialGraphs/DwarfPine_*.sgraph`。**既存の `Haimatsu` と、それを使うシーン（赤岳、アルブラ峠、ユリア峠、ルンゲルン湖、sea-study、天狗岳）は変えていない。**

検証: Debug / Release をビルドし、CTest 8 本が合格。Release で Blender 版と並べて LOD0〜2・インポスター・近景・上からの眺めを撮影。既存の 12 グラフは寸法と三角形数が変わらない。Debug で `data/` のグラフをエディタで開き、警告・エラーが無いことを確認。
**未確認**: 実際のシーンで差し替えたときの群落の見た目と負荷。逆光の見た目。

次: 群落と草（ハイマツのマット → ササ → ハコネダケ → ススキ）。専用のノードが要る。

## イヌツゲを植生グラフで作る（段階 5。2026-12-26 02:40）

比較と作り方は [vegetation-graph.md](../design/vegetation-graph.md)。

- 新しいノードは足していない。Blender 版の「だ円の殻に葉を貼る」作り方はやめ、株立ちの幹に細かい枝を密に付けた。
- `assets/vegetation/JapaneseHolly.*`、`data/Models/Vegetation/JapaneseHolly/`、`data/MaterialGraphs/JapaneseHolly_*.sgraph`。**既存の `Inutsuge` と、それを使う西伊豆のシーンは変えていない。**

検証: Debug / Release をビルドし、CTest 8 本が合格。Release で Blender 版と並べて LOD0〜2・インポスター・逆光・近景を撮影。Debug で `data/` のグラフをエディタで開き、警告・エラーが無いことを確認。
**未確認**: 西伊豆のシーンで差し替えたときの群落の見た目（参考写真との見比べ）と負荷。

次: ハイマツ。

## ミヤマハンノキを植生グラフで作る（段階 5。2026-12-26 02:34）

低木の最初。比較と作り方は [vegetation-graph.md](../design/vegetation-graph.md)。

- 幹に「周りへの開き」（`stemFan`）を足した。株立ちの幹を、株の周りへ均等に開ける。既定は 0 で、既存の樹種には影響しない。
- `assets/vegetation/MiyamaAlder.*`、`data/Models/Vegetation/MiyamaAlder/`、`data/MaterialGraphs/MiyamaAlder_*.sgraph`。**既存の `Miyamahannoki` と、それを使うシーン（9 つ）は変えていない。**

検証: Debug / Release をビルドし、CTest 8 本が合格（「周りへの開き」のテストを追加）。Release で Blender 版と並べて LOD0〜2・インポスター・逆光・近景を撮影。既存の 10 グラフは寸法と三角形数が変わらない。Debug で `data/` のグラフをエディタで開き、警告・エラーが無いことを確認。
**未確認**: 実際のシーンで差し替えたときの群落の見た目と負荷。

次: イヌツゲ。

## ブナを植生グラフで作る（段階 5。2026-12-26 02:27）

比較と作り方は [vegetation-graph.md](../design/vegetation-graph.md)。**高木はこれで揃った。**

- 新しいノードは足していない。幹の「分かれ」を低い位置に置き、らせんの枝と互生の小枝を付けた。
- `assets/vegetation/Beech.*`、`data/Models/Vegetation/Beech/`、`data/MaterialGraphs/Beech_*.sgraph`。**既存の `Buna` と、それを使うシーン（ルンゲルン湖、西伊豆、白馬岳）は変えていない。**
- 前回は専用のテストが無かった、枝の「らせん」のテストを足した（全部の向きへ広がること）。

検証: Debug / Release をビルドし、CTest 8 本が合格。Release で Blender 版と並べて LOD0〜2・インポスター・逆光・近景を撮影。既存の 9 グラフは寸法と三角形数が変わらない。Debug で `data/` のグラフをエディタで開き、警告・エラーが無いことを確認。
**未確認**: 実際のシーンで差し替えたときの群落の見た目と負荷。

次: 低木（ミヤマハンノキから）。

## ダケカンバを植生グラフで作る（段階 5。2026-12-26 02:21）

広葉樹の最初。比較と作り方は [vegetation-graph.md](../design/vegetation-graph.md)。

- 植生グラフの幹に、株立ち（「本数」「広がり」など）と根曲がり（「根元の傾き」）を足した。枝の並び方に「らせん」を足した。どれも既存の樹種には影響しない。
- `assets/vegetation/ErmansBirch.*`、`data/Models/Vegetation/ErmansBirch/`、`data/MaterialGraphs/ErmansBirch_*.sgraph`。**既存の `Dakekamba` と、それを使うシーンは変えていない。**

検証: Debug / Release をビルドし、CTest 8 本が合格（株立ちと根曲がりのテストを追加。らせんは同梱のグラフの読み込みで通るだけ）。Release で Blender 版と並べて LOD0〜2・インポスター・逆光・近景を撮影。既存の 8 グラフは寸法と三角形数が変わらない。Debug で `data/` のグラフをエディタで開き、警告・エラーが無いことを確認。
**未確認**: 実際のシーンで差し替えたときの群落の見た目と負荷。

次: ブナ。幹の分かれ（`stem.fork`）とらせんの枝で組める見込み。

## アロラマツを植生グラフで作る（段階 5。2026-12-26 02:09）

比較と作り方は [vegetation-graph.md](../design/vegetation-graph.md)。**針葉樹はこれで揃った。**

- 植生グラフに「分かれ」（`stem.fork`）と、枝の「先への縮み方」を足した。`Needles` に「針葉の付き始め」を足した。どれも既存の樹種には影響しない。
- `assets/vegetation/ArollaPine.*`、`data/Models/Vegetation/ArollaPine/`、`data/MaterialGraphs/ArollaPine_*.sgraph`。**既存の `Arve` と、それを使うアルブラ峠・ユリア峠のシーンは変えていない。**

検証: Debug / Release をビルドし、CTest 8 本が合格（「分かれ」のテストを追加）。Release で Blender 版と並べて LOD0〜2・インポスター・逆光・近景を撮影。既存の 7 グラフは寸法と三角形数が変わらず、近景が画素まで一致。Debug で `data/` のグラフをエディタで開き、警告・エラーが無いことを確認。
**未確認**: 実際のシーンで差し替えたときの群落の見た目と負荷。

次: ダケカンバ（広葉樹の最初）。

## カラマツ類を植生グラフで作る（段階 5。2026-12-26 02:03）

比較と作り方は [vegetation-graph.md](../design/vegetation-graph.md)。

- マテリアルの `Needles` に「房の数」、植生グラフの「枝」に「折れた枝」を足した。どちらも既定は 0 で、既存の樹種は変わらない。
- `assets/vegetation/{JapaneseLarch,EuropeanLarch}.*`、`data/Models/Vegetation/{JapaneseLarch,EuropeanLarch}/`、`data/MaterialGraphs/{JapaneseLarch,EuropeanLarch}_*.sgraph`。**既存の `Karamatsu`・`Laerche` と、それを使う sea-study は変えていない。**
- 最初のインポスターは葉が抜けて茶色くなった。針葉を少し太くして、Blender 版と揃えた。

検証: Debug / Release をビルドし、CTest 8 本が合格。Release で Blender 版と並べて LOD0〜2・インポスター・逆光・近景を撮影。`Needles` の変更の前後で、既存の 5 グラフの近景が画素まで一致。Debug で `data/` の 2 つのグラフをエディタで開き、警告・エラーが無いことを確認。
**未確認**: 実際のシーンで差し替えたときの群落の見た目と負荷。

次: アロラマツ。幹が途中で分かれる木は今のノードでは作れないので、幹のノードの拡張が要る。

## 木曽駒ヶ岳の複製で、植生グラフの針葉樹へ差し替えて比べる（段階 5。2026-12-26 01:54）

結果の表は [vegetation-graph.md](../design/vegetation-graph.md) の「シーンで差し替えた比較」。`build/forest-root` に複製して行い、**`data/` のシーンは変えていない。**

- 差し替えただけでは、負荷が 7〜15% 増え、森が明るい青緑になった。オオシラビソとスギの LOD2 の葉を減らし、オオシラビソ・シラビソ・スギの「透ける光」を 0 にして、どちらも Blender 版と揃った。
- `data/Models/Vegetation/{MariesFir,VeitchFir,Cedar}/` と `assets/vegetation/` へ反映した。インポスターは LOD0 から焼くので、焼き直していない。

検証: CTest 8 本が合格。差し替えたシーンを Debug で開き、デバッグレイヤーの警告・エラーが無いことを確認。
**未確認**: 雲を出した状態での負荷、スギを使う西伊豆のシーン、ドイツトウヒ（`Spruce`。透ける光は 0.5 のまま）。

## スギを植生グラフで作る（段階 5。2026-12-26 01:39）

比較と作り方は [vegetation-graph.md](../design/vegetation-graph.md)。

- マテリアルの `Needles` ノードに「小枝の数・長さ・開き」を足した（側枝からさらに枝分かれする房のため）。既定は 0 で、既存の樹種の見た目は変わらない。
- `assets/vegetation/Cedar.*`、`data/Models/Vegetation/Cedar/`（グラフ、3 変種、インポスター、マテリアル）、`data/MaterialGraphs/Cedar_*.sgraph`。**既存の `Sugi` と、それを使う西伊豆のシーンは変えていない。**

検証: Debug / Release をビルドし、CTest 8 本が合格。Release で Blender 版と並べて LOD0〜2・インポスター・逆光・近景を撮影。オオシラビソの近景と LOD0 が、ノードの変更の前後で画素まで一致。Debug で `data/` のグラフをエディタで開いて表示を確認。
**未確認**: 実際のシーンで差し替えたときの群落の見た目と負荷。

次: カラマツ類（カラマツ、ヨーロッパカラマツ）。

## シラビソと立ち枯れを植生グラフで作る（段階 5。2026-12-26 01:25）

「はい、コミットしてシラビソの作成に進めてください」。比較と作り方は [vegetation-graph.md](../design/vegetation-graph.md)。

- `assets/vegetation/` に `VeitchFir`（3 変種）と `VeitchFir_Dead`（2 変種）、葉・樹皮・枯れた樹皮のマテリアルグラフ。
- `data/Models/Vegetation/VeitchFir/`（グラフ、モデル、インポスター、マテリアル）と `data/MaterialGraphs/VeitchFir_*.sgraph`。**既存の `Shirabiso` と、それを使う 4 つのシーン（赤岳、木曽駒ヶ岳、sea-study、天狗岳）は変えていない。**
- **オオシラビソの葉の色を直した。** 元のマテリアルにある色相 -22・明るさ 1.5・ラフネス 0.8 を引き継いでおらず、青白かった。`data/` のマテリアルとインポスター、`assets/vegetation/MariesFir_Needles.sgraph` を差し替えた。
- `vegetation` のテストは、葉・芯のスロットを、そのノードがあるグラフにだけ求める（立ち枯れには無い）。

検証: Debug / Release をビルドし、CTest 8 本が合格。Release で Blender 版と並べて LOD0〜2・インポスター・逆光・近景を撮影。Debug で `data/` の 2 つのグラフをエディタで開いて表示を確認。
**未確認**: 実際のシーンで差し替えたときの群落の見た目と負荷。

## オオシラビソを植生グラフで作る（段階 5。2026-12-26 01:19）

「はい、コミットしてオオシラビソの作成に進めてください」。比較と作り方は [vegetation-graph.md](../design/vegetation-graph.md)。

- ノードは足さず、既定のグラフの値だけで作れた。葉（`Needles` の「平たさ」）と灰色でなめらかな樹皮も、今のマテリアルのノードで作った。
- `data/Models/Vegetation/MariesFir/`（グラフ、3 変種、インポスター、マテリアル）と `data/MaterialGraphs/MariesFir_*.sgraph`。**既存の `Oshirabiso` と、それを使う 4 つのシーン（木曽駒ヶ岳、ルンゲルン、白馬岳、空木岳）は変えていない。**
- `assets/vegetation/`: 樹種のグラフを Git に残す置き場。テストで全部を評価する。

検証: CTest 8 本成功。検証用のルートで、Blender 版と並べて LOD0〜2・逆光・インポスター・近景を目視。`data/` のグラフをエディタで開けること（Debug）。

未確認: 実際のシーンで差し替えたときの群落の見た目と負荷。

次: シラビソ。

## 植生グラフエディタ（段階 5 の前半。2026-12-26 01:06）

「はい、コミットして段階 5 に進めてください」。仕様は [vegetation-graph.md](../design/vegetation-graph.md) の「植生グラフエディタ」。

- `app/ApplicationVegetationGraphEditor.cpp`: 別ウィンドウのエディタ。キャンバスの操作は `app/GraphCanvasEditor.h` へ切り出し、マテリアルグラフエディタも移した。履歴は `app/GraphHistory.h`（`MaterialGraphHistory.h` を改名）。
- 「モデルを作る」「インポスターを作り直す」、モデル欄の「編集」、アセットブラウザの「植生グラフを作成」。`.tgvegetation` のダブルクリックは、モデルを作る代わりにエディタを開く。
- ノードの名前（`name`）、表示名の日英、既定のグラフの並び。
- 直した不具合: 別のシーンへ切り替えた後、前のシーンでも使っていたアセットを開くと、編集していないのに未保存になっていた（`RememberAssetStates` が前のシーンの控えを残していた）。未保存の確認が窓の上寄りに出ていた（マテリアルグラフエディタも）。

検証: Debug / Release ビルド警告なし。CTest 8 本成功。検証用のルートで、選択・追加・接続・削除・複製・コピー・元に戻す・保存、ドラッグ中と離した後の反映、変種と LOD、空のグラフ、外での書き換え、モデルの作成、インポスターの作り直し、閉じる・終了の確認、シーンの切り替え、日英の表示を画面操作で確かめた。マテリアルグラフエディタも、デバッグレイヤー付きで同じ操作を流して警告なし。

未確認: 窓を別のモニタへ出した状態、本物のシーンでの群落と負荷。

残りの樹種: ブナとアロラマツには途中で分かれる幹が、低木には株立ちが要る。

## 植生グラフ（段階 4。2026-12-26 00:28）

「コミットして段階 4 に進めてください」。仕様は [vegetation-graph.md](../design/vegetation-graph.md)。

- `src/vegetation/`: 植生グラフのモデル、ファイル（`.tgvegetation`）、評価器（幹・枝・筒・葉カード・樹冠の法線・芯・出力）。GPU にも UI にも依存しない。
- `.tgmodel` の `source` が植生グラフを指せる。`variant` が株の番号。取り込み、書き換えたときの作り直し、モデル欄の「変種」と「形の元を選ぶ...」。
- ドイツトウヒの一式を `data/Models/Vegetation/Spruce/` に置いた（グラフ、3 変種のモデル、インポスター、マテリアル）。既存の `Fichte` とシーンは変えていない。

検証: Debug / Release ビルド警告なし。CTest 8 本成功（植生のテストを追加）。デバッグレイヤーの警告なし。検証用のルート（`build/leaf-root`）で次を確かめた。

- Blender 版と並べて、LOD0〜2、インポスター、近景、逆光、170 本の林。寸法と三角形数の比較は仕様の表。
- グラフの取り込みで 3 変種のモデルができること、保存して `variant` とインポスターが残ること。
- 起動中にグラフを壊すと前の形が残り、直すと作り直されること。
- ユリア峠が警告なしで開くこと（直前のコミットとの画素の比較はしていない）。

未確認: 「形の元を選ぶ...」と「変種」の画面操作、そのアンドゥ、本物のシーンでの群落と負荷。

## 葉のテクスチャ（段階 3。2026-12-25 23:55）

「はい、段階 3 に進めてください」。仕様は [material-graph.md](../design/material-graph.md) の「葉のカードを作る」。

- `material/pattern_needles.hlsl` と `Needles` ノード: 針葉の付いた小枝 1 本。
- `MaterialGraphBake.hlsl` / `MaterialGraphs`: 抜けた画素の色埋め、不透明度で重み付けしたミップ、覆い率の計測。
- 透ける光: `MaterialAsset::translucency` / `translucencyColor`、`ModelPreview.hlsl`、`ImpostorBake.hlsl`（色むらの画像の G）。
- ドイツトウヒの針葉と樹皮のグラフを `data/MaterialGraphs/Fichte_Needles.sgraph`・`Fichte_Bark.sgraph` に置いた。既存の `Fichte` のマテリアルは PNG のまま。

検証: Debug / Release ビルド警告なし。CTest 7 本成功。デバッグレイヤーの警告なし。検証用のルート（`build/leaf-root`）で次を確かめた。

- ドイツトウヒの樹皮と針葉をグラフに替え、PNG 版と並べて見た目が近いこと。覆い率は 19.3%（PNG は 19.5%）。
- 逆光で、透ける光を入れた木だけが透けること。メッシュ、インポスター、ブナ（イチョウの葉のグラフ）で確認。保存と読み直しも確認。
- 透ける光が 0 の既存シーンは変わらないこと（ユリア峠・ルンゲルン湖を直前のコミットと比べ、差は撮り直しの揺れの範囲内）。

**注意点**: ドイツトウヒの LOD0 は、近くで見ると芯の大きな三角形が葉の外に見える（PNG 版でも同じで、元のモデルの問題）。植生グラフの版（段階 4）では出ない。

## マテリアルグラフエディタ（段階 2。2026-12-25 23:00）

段階 2 を進める提案に「はい、お願いします」。仕様は [material-graph.md](../design/material-graph.md)、画面は [design-guide.md](../design/design-guide.md)。

- `app/ApplicationMaterialGraphEditor.cpp`: 別ウィンドウのエディタ。`app/GraphCanvas` は city-graph から写した。履歴は `app/MaterialGraphHistory.h`。
- `compositor/MaterialGraphs`: 編集中のグラフをメモリの中身から焼く（`SetEditing`）。
- `io/MaterialGraphIo`: 新しいグラフの作成。マテリアルに今ある画像と値から組む。
- 保存・終了・シーン切り替えの確認、アセットブラウザ（ダブルクリック、「マテリアルグラフを作成」、改名と移動の追従）に繋いだ。

検証: Debug / Release ビルド警告なし。CTest 7 本成功。デバッグレイヤーの警告なし。確認の間だけ入力を流す仮の処理を入れて操作し、終わってから外した。

- ノードの追加・リンク・複製・削除・貼り付け、ドラッグ 1 回 = 履歴 1 段、保存と元に戻す。
- 編集がシーンに出ること、「保存しない」で元の見た目へ戻りファイルが変わらないこと、終了時の「保存して終了」。
- 未保存のまま別のグラフを開く・シーンを切り替える、外部での書き換え、Material Output を消した状態。
- 重さ: Release で 2K のレンガのシードをドラッグし続けて 8.3 ms / フレーム（上限の 120 fps のまま）。
- 既存のシーン: ユリア峠とルンゲルン湖を 171eae8 のビルドと比べ、差は同じビルドを撮り直したときの揺れの範囲内。

**未確認**: OS の別ウィンドウとしての表示と操作（検証は撮影用にメインウィンドウの中で行った）、画像を選ぶダイアログ、アセットブラウザの右クリック「マテリアルグラフを作成」、4K 以上のグラフでの重さとメモリ。

## マテリアルグラフの取り込み（段階 1。2026-12-25 22:30）

ユーザー依頼「surface-graph を移植してテクスチャとマテリアルを作れるようにし、そのテクスチャで植生のグラフも移植して、Blender を使わずエディタの中で完結させたい」。
順番をマテリアル → 植生へ入れ替える提案に「進めてください」。計画は [integration.md](integration.md)、仕様は [material-graph.md](../design/material-graph.md)。

- `src/material/`・`shaders/material/`: city-graph から写した（名前空間とコメントの参照先だけ変更）。
- `compositor/MaterialGraphs`: 使われている `.sgraph` を焼いて、マテリアルのマップへ割り当てる。ファイルが変われば焼き直す。
- `compositor/TextureLibrary`: 一覧と保存に出ない生成テクスチャ。中身が変わったことを `version` で伝え、ハイトの評価のハッシュに混ぜる。
- `rhi`: シェーダの defines、コンパイルエラーの本文の取得。
- `io`: `.tgmat` の `graph`、参照関係、ルートの外のグラフと画像の取り込み。
- `app`: マテリアルの編集欄の「グラフ」、アセットブラウザの `.sgraph`、アンドゥ、評価レポート。`--focus-window MaterialPreview` でマテリアルの窓を開く。

検証: Debug / Release ビルド警告なし。CTest 7 本成功（`material-graph` を追加）。検証用のルート（`build/matgraph-root`）で次を確かめた。

- 地形のレンガと、ブナのモデルに貼った樹皮・葉（イチョウのグラフ、アルファ抜き）を目視。全ノードを使うグラフも含め、デバッグレイヤーの警告なし。
- 法線の向き: 法線を繋いだものと、アプリがハイトから作ったものの陰影が揃う。わざと逆にすると手前の側面が黒くなる。
- 起動中の書き換え: 焼き直した結果が、最初からそのグラフで開いた場合と画素まで一致。壊れたファイルにすると前の結果が残り、エラーが出る。
- 保存すると `.tgmat` に `graph` が残り、`maps` は書かれない。
- 既存のシーン: ユリア峠とアルブラ峠を変更前（171eae8）のビルドと比べ、差は同じビルドを 2 回撮ったときの揺れの範囲内。他のシーンは比べていない。

**未確認**: 「選ぶ...」のダイアログからの取り込み操作（取り込みの処理は単体テストだけ）、「外す」とアンドゥの画面操作、グラフの素材を使った木のインポスター。

**注意点**: 地形のレイヤーのハイトは `height: {"source": "texture", "gain": …}`。キーを間違えると黙って既定値になり、ハイト抜きのまま気づきにくい（検証で一度間違えた）。
`--screenshot` での起動も「最近使ったルート」に残る。

## ジャンプ姿勢と着地からの歩行サイクル接続の改善（2026-12-22 05:25）

ユーザー依頼「ジャンプモーションを入れたら、また歩行サイクルが崩れたように見えるので見直してほしいです。またジャンプモーションも改善してほしいです」。

- `character/Locomotion`:
  - **ジャンプから歩行・走行への着地接続**: 移動中のジャンプでは、空中の下降で両足を体の真下へ閉じず前足を着地点（`ahead`）へ伸ばして後ろ足を残し、着地した瞬間に**前足だけを接地させ、後ろ足は地面へ瞬間移動させず空中の位置からそのまま次の遊脚へつなぐ**ようにした（今までは空中で両足を揃えてから両足とも地面へ落として位相を 0 に戻していたため、着地後の数歩の歩幅と位相が崩れていた）。着地の沈み込みと空中の腕の減衰も速め、着地後に中腰や両腕の前出しが残らないようにした。
  - **ジャンプ中の腕と脚の姿勢**: 移動中は両腕を揃えて前へ突き出さず、前の足と逆の腕を前上へ振り上げて反対の腕を後ろへ引く非対称の姿勢にした。後ろ足の開きは歩幅ではなく接地移動距離（`travel`）を基準にして過剰な突っ張りを防いだ。その場ジャンプでは頂点で踵を少し後ろへ畳み、膝だけが前へ出る空気椅子姿勢を抑えた。
  - **通常歩行の遊脚**: 歩きの遊脚中盤で足裏が水平のまま止まって平行移動して見える区間をなくし、離地から踵着地まで足首が連続で起きるようにした。
- 確認: Debug / Release ビルド警告なし。CTest 全 6 本成功（`WalkModeTests` に歩き・走りそれぞれのジャンプ中の反対腕の振り出し、着地時の遊脚引き継ぎ、着地後の交互歩容への復帰テストを追加）。実シーン（`data/Test/walk-qa/jump-fix/jump_sheet.png`、`test_apex.png`）で上昇・頂点・下降・着地の姿勢を目視確認、Debug 実行時の D3D12 警告・エラー 0 件。

## 歩行モードのジャンプと高速移動の歩調（2026-12-22 04:48）

ユーザー依頼「キャラクターにジャンプモードを入れてほしい（プロパティでジャンプのあり・なし）」「スペースの超人的な速さに、走りのサイクルも合わせて速くしてほしい」。相談のうえ、プリセットではなく個別のオン / オフと高さにし、**Space をジャンプ、高速移動を Ctrl** にした。設計は [design/walk-mode.md](../design/walk-mode.md) の「ジャンプ」と「上半身」の高速移動の項。

- `character/WalkController`: `WalkInput::jump` / `jumpHeight`、`Airborne()` / `VelocityY()` / `Height()`。踏み切りは初速 √(2gh)、空中は放物線で吸着と傾斜の倍率を外し、水平の速度は保つ（入力で 2 / 秒だけ寄せる）。`SnapToGround` は空中では潜らないことだけ確かめる。
- `character/Locomotion`: `BodyState` に `height` / `velocityY` / `airborne`（末尾に足したので既存の初期化はそのまま）。空中の足・腕・骨盤、着地の沈み込みと歩容の位相。高速移動は歩容の速さ 9 m/s・1 周 0.4 秒へ寄せ、接地した足を一定の速さで滑らせる。
- `app`: Space（押した瞬間）と A でジャンプ（0.15 秒の先行入力）、Ctrl で高速移動。歩行中は Ctrl のショートカットを拾わない（`ApplicationFileWork.cpp`）。キャラクタータブに「ジャンプ」「ジャンプの高さ」（`settings.json` の `character.jump` / `jumpHeight`）。操作案内とツールチップを更新。開発用に `--walk-jump <frames>` と `--walk-gait fast`、`walk-freeze` のログに高さと上向きの速度。

検証: Debug ビルド（警告 0）、CTest 6 本成功（`WalkModeTests` に「ジャンプ」「高速移動の歩調」を追加、コントローラーの A）。アルブラ峠の路上で、走りながらのジャンプの上昇・頂点・下降・着地・着地後（`data/Test/walk-qa/jump/jump_sheet.png`）と高速移動の 4 コマ（`fast_sheet.png`）、キャラクタータブ（`character-tab.png`）を撮って目視。ログに警告・エラーなし。

**未確認**: キー操作そのもの（Space / Ctrl / A、先行入力、歩行中に Ctrl + S が保存にならないこと。非表示の起動では確かめられない）、その場でのジャンプと高いジャンプ（1 m 超）の見た目（テストだけ）、動いている状態での高速移動の足の滑りの見え方、Release ビルド。

**注意点**: 歩行中は Ctrl + S で保存できない（Esc で抜けてから）。テストでは、最初に道路の外の法面へ跳び出して着地が遅れ、姿勢の判断を誤りかけた。跳躍の撮影は平らな路上（`--walk-at -4.4 608.9`）で行う。

## 歩行モードの足の運びの改善（2026-12-22 04:22）

ユーザー依頼「キャラクターの歩きモーションがちょっとぎこちない（足の運びあたりが）のですが、改善することはできますか？」。

- `character/Locomotion`:
  - **遊脚の足首起こしと踵の軌道**: 歩きでは離地後に素早く足首を起こして支持脚の横を低く通し（今までは蹴り出しの踵上げが中盤まで残り、膝が深く折れて行進のように高く上がっていた）、遊脚終盤で爪先を上げるぶん爪先の軌道も持ち上げて、着地の瞬間に踵が接地するようにした（今までは終盤の 1/4 で踵が先に地面へ当たって滑っていた）。
  - **遊脚の前後補間と接地のバランス**: 歩きでの接地割合（0.62 → 0.59）と接地中心（登りの補正つき）を調整して後ろ足の取り残しを減らし、着地側のエルミート接線を弱めて着地前に空中で止まりすぎないようにした。
  - **斜面のクリアランスと低速の腰高さ**: 段差の引き上げを上り中心に変え、下り坂で遊脚を過剰に高く持ち上げないようにした。低速歩行でも歩きの腰高さへ早めに移る。
- 確認: Debug / Release ビルド警告なし。CTest 全 6 本成功（`WalkModeTests` に遊脚中盤の踵高さと着地前の踵擦り防止、下り坂の足運びの検証を追加）。アルブラ峠で歩行の連続コマを撮影して目視確認（`data/Test/walk-qa/gait-fix/walk_sheet.png`）、Debug 実行時の D3D12 警告・エラー 0 件。

## グラフエディタのビューポートに配置モデルと道路メッシュ（2026-12-22 03:42）

ユーザー報告「グラフエディタでインスタンスモデルが描画されていないように見える」。不具合ではなく未実装（エディタのビューは地形だけだった）。続けて「インスタンスのビューポートでの表示・非表示もできるように」。

- `PreviewRenderer::RenderEditorView` に `drawPlaced` を足し、影（シーン全域の 1 枚）と本描画で、本体と同じ `drawInstances` / `drawMeshes` を呼ぶ。**出力ノードの結果（本体の評価）を出しているときだけ**（`Application.cpp` が `!ownResult` を渡す）。途中のノードのプレビューと単独で開いた地形には描かない（シーンの最終の地形で求めた配置が合わない）。
- コールバックが引く視点は `PreviewRenderer::CurrentInstancePass()`（カメラの位置・画角、光、一様な環境光、表示モード、エディタかどうか）。エディタを描く間は `InstanceShadows()` / `InstanceClouds()` もエディタのもの（影は 1 枚方式、雲影なし）へ差し替え、関数を抜けるときに戻す。`DrawModelScatters` / `DrawGeneratedMeshes` はこれを使う。歩行モードの人形はエディタには描かない。
- スタジオ / フラットの一様な環境光を配置モデルと生成メッシュにも渡す。定数の大きさは変えず、`ModelConstants` は `variationHigh.w`、`GeneratedMeshConstants` は `cutoutPadding` の片方を `uniformAmbient` にした（正なら環境マップの代わりに使う。`ModelPreview.hlsl` / `GeneratedMesh.hlsl`）。
- Stats はメインのビューポートの量のまま。エディタへ描いたぶんは `ModelInstanceDraw::countStats = false` で集計（CsAccumulate と読み戻し）を飛ばし、`RecordInstanceDrawCalls` / `RecordInstanceStats` も足さない。
- 表示・非表示: `PreviewRenderer::EditorShowInstances()`（保存しない）。エディタのビューポートのボタン列に「インスタンス: 表示 / 非表示」（押すたびに切り替え、隠している間は警告色）。影も一緒に消える。道路メッシュは従わない。開発用の起動オプション `--editor-hide-instances`。

検証: Debug ビルド。天狗岳を Debug・別名パイプ（`terrain-graph-test`）・非表示で起動し、遠隔操作でエディタのビューポートを撮影（`data/Test/graph-editor/instances_studio.png` / `instances_scene.png` / `instances_hidden.png`）: スタジオとシーンの光で木と木の影が出る、非表示では地形だけ。その間の警告・エラーは 0 件。`--screenshot-ui --focus-window Graph` でボタンの並びを目視（`instances_ui.png`）。シェーダはアプリの起動時のコンパイルで通った（DXC の単体コンパイルは別には回していない）。

**未確認**: ボタンのクリックそのもの（起動オプションで代えた）、フラット、道路メッシュがエディタに出ている所の近景、Model Place、CTest、Release ビルド（ユーザーの Release が起動中）。エディタを開いている間は配置モデルをもう 1 視点ぶん（影 1 枚 + 本描画）描くので、その負荷は測っていない。

**制限**: 途中のノードをプレビューしている間は配置モデルが出ない。エディタの地形はテッセレーションなしなので、地面すれすれの視点ではメインと地表の高さが少しずれ、カメラが地面の下に入ることがある。

## 歩行モードの方向転換（2026-12-22 03:29）

- 旋回時に歩幅を縮め、遊脚の軌道を体の向きに追従させた。接地中は爪先の横位置と踵の向きを制限する。
- 歩行・走行それぞれで踏み出すタイミングを変え、平地での左右への直角旋回・反転から停止まで、靴・足首・膝の間隔を検証するテストを追加。

## 歩行モードのマネキン造形（2026-12-22 03:21）

- `Mannequin.cpp` の全 16 パーツを断面から作る閉じた面に変更。顔は目鼻を省き頭部全体を本体色で統一。胸は左右に分けない曲面にした。肩甲骨と太もも・ふくらはぎの内外の張りを調整。骨格、脚の IK、パーツ数は維持。
- Debug ビルドと `terrain_graph_tests` が成功。法線、三角形の面積、辺の共有と向き、パーツごとのオイラー標数を確認。
  アルブラ峠での近景は `data/Test/walk-qa/plain-front.png`。

## 歩行・走行の腕振りと斜面での重心移動（2026-12-22 03:01）

- `Locomotion` の遊脚の軌道、腕と膝の位相、腰の傾き、登り・下り・横断時の姿勢を調整。既存の剛体と脚の IK を維持。
- Debug ビルドと `terrain_graph_tests` が成功。腕を引く距離、膝との連動、下りと横断時の姿勢をテストに追加。
  `data/Test/walk-qa/` に走行の横姿（`motion-run.png`）と定速時の関節座標から作った確認用の図（`gait-preview.gif`）を保存した。

## 歩行モードの Xbox コントローラー対応（2026-12-22 02:48）

- XInput で移動・見回し・走行・高速移動・カメラ距離・終了に対応（ジャンプの A は 04:48 に追加）。スティックの倒し具合と RT の引き具合で速度を調整する。
- Debug ビルド、模擬入力 7 項目を含む `terrain_graph_tests` が成功。キーボードの案内は `data/Test/walk-qa/xbox-walk.png` で確認。コントローラー実機の操作と案内表示は未確認。

## 歩行モードの操作と腰の上下動、キャラクタータブ（2026-12-22 02:43）

- 加減速と切り返しの応答を分け、腰の下降と踵を上げるタイミングを調整。歩きと走りの間で接地が長引く問題を修正。
- 「プレビュー設定」「ライティング」と同じ枠に「キャラクター」を追加。移動・外見・カメラの値をアプリ側に保存する。
- Debug ビルドと `terrain_graph_tests` が成功。平地の 8 速度で腰の急変と接地を確認。60 FPS での腰の振れ幅は歩き約 1.6 cm、走り約 4.2 cm。タブの画像は `data/Test/walk-qa/character-tab.png`。

## 歩行モードの影: 近景の段を足す（2026-12-22 02:25）

ユーザー依頼「キャラクターに寄っても影の解像度を保ちたいので、カスケードシャドウマップを自動で調整したい」。歩行モードだけに入れる、で合意。設計は [design/walk-mode.md](../design/walk-mode.md) の「影」。

- `BuildShadowCascades` に近景の段（`nearCascadeEnd` / `nearCascadeAdded`）を足した。段を足すときは残りの段を今までどおりに割って後ろへ並べ、上限のときは 1 段目の終わりを縮める。
- `PreviewRenderer::SetNearShadowCascade`: 影の段の数を「設定の数 + 1」（上限 4）にする。足した段のテクスチャが揃うまでは今までどおり。
- 歩行中は、カメラの腕の長さ × 2.5（1.25 倍刻みに丸める。6〜60 m）を毎フレーム渡し、抜けたら 0 に戻す。

確認: Debug ビルド警告なし。`terrain_graph_tests` にカスケードの 7 項目を足して全部 OK。アルブラ峠（カスケード数 3、2048 px）の道路の上で、同じ姿勢を前後で撮って比べた（`data/Test/walk-qa/csm/compare.png`）: ブロック状だった足元の影が、脚 1 本ずつ分かれて見える。ログに警告・エラーなし。

**未確認**: Release のリンク（ユーザーが Release のアプリを起動中）。負荷の実測（Debug で 2 本同時に起動した状態の数字しか無い。ドローコール +188、三角形 +207 万）。カスケード数 4 のシーン（1 段目を縮める経路。テストだけ）、歩きながらの影のちらつき、ホイールで腕の長さを変えたときの切り替わり、人形の表面の影のむら（近景の段は 1 画素が小さく、バイアスも小さい）。

## 歩行モード 段階 4: 道路の上を歩く（2026-12-22 02:15）

ユーザー依頼「段階 4 に進めてください」。設計は [design/walk-mode.md](../design/walk-mode.md) の「道路の上を歩く」。

- `character/WalkSurface`（新規）: メッシュの三角形を水平の格子に振り分け、(x, z) の面の高さを返す。立った三角形は入れない。
- `Application::UpdateWalkSurface`: `PrepareRoadMeshes` の終わりで、見えている路面と路肩のメッシュから歩ける面を作り直す（形が変わったときだけ。歩行中だけ持つ）。`WalkGroundHeight` は地形の面から 1 m 下〜2 m 上にある道路の面を重ねる。
- 敷地（Model Place の Pad）は Grading が地形そのものを均すので、地形の高さで足りる（追加の処理なし）。
- 段差の受け方: 足元の高さが急に変わったぶんを骨盤の高さで打ち消してから戻す（`Locomotion`）。カメラの軸の高さも足元をなめらかに追う。

確認: Debug ビルド警告なし。`terrain_graph_tests` の歩行モードは 62 項目（歩ける面 8、段差 2 を追加）で全部 OK。アルブラ峠の道路の上で撮影（`data/Test/walk-qa/s4a/sheet.png`）: 足元の高さが 16 cm 上がり（−204.93 → −204.77 m）、接地した足が舗装の上に全部見える。ログに警告・エラーなし。

**未確認**: Release のリンク（ユーザーが Release のアプリを起動中。コンパイルは通った）。路面の縁をまたぐときの見え方（段差の受け方はテストだけ）、路肩のある道路、歩行中に道路を編集したときの作り直し、敷地の上（地形の高さで歩けるはずだが撮っていない）、ほかのシーン。

注意:

- 配置したモデル（建物・岩・木）と水面には当たらない（すり抜ける / 水底を歩く）。
- 橋のように地形から 2 m より離れた路面には乗らない（下の地形を歩く）。

## 歩行モード 段階 3: 上半身と仕上げ（2026-12-22 02:10）

ユーザー依頼「段階 3 に進めてください」。設計は [design/walk-mode.md](../design/walk-mode.md) の「歩容」「上半身」。

- `character/Mannequin`: 姿勢（`Pose`）にパーツごとの「ねじれの向き」（`hints`）を足した。骨の向きだけでは決まらない回り方（骨盤と胸のひねり、足の裏の横の傾き）を表す。
- `character/Locomotion`: 前傾（速さと傾斜。頭は起こす）、骨盤の左右の揺れとひねり、肩の逆ひねり、肘を曲げた腕振り（走りで直角近く）、足の裏の横の傾き、踵からの着地（歩きだけ）、膝を足の向きへ寄せる。股関節が骨盤と一緒に動くので、脚の IK と骨盤の高さはその位置から計算する。

確認: Debug ビルド警告なし。`terrain_graph_tests` の歩行モードは 52 項目（上半身と足の 8 項目を追加）で全部 OK。アルブラ峠を Debug・非表示で起動して撮影（`data/Test/walk-qa/s3a/walk_sheet.png`、`run_sheet.png`: 道路の上の 1 周 4 コマ、`misc_sheet.png`: 登り・下り・正面）。歩きは軽い前傾と軽い肘、走りは前傾と直角近い肘、下りは上体が起きる。ログに警告・エラーなし。

**未確認**: Release のリンク（ユーザーが Release のアプリを起動中で exe を書き換えられない。コンパイルは通った）。マウスとキーで動かしたときの連続した動き（揺れやひねりの大きさ、踵からの着地の見え方、向きを変えたとき）。斜面を横切る足の傾きは、テストでは確認したが画面では撮れていない（撮影地点で横切る向きを作れなかった）。

注意:

- 道路の上で足が舗装に沈むのは変わらない（段階 4 で直した）。
- 体は斜面の横の傾きや曲がる向きへは倒さない。

## ビューポートの右クリックのメニュー「ここから歩く」「ここを注視」（2026-12-22 02:05）

ユーザー依頼「ビューポート上で右クリックを押すとメニューが出て、ここから歩く、のようなものが選べるといい」。

- `Application::HandleViewportContextMenu`（ApplicationViewport.cpp）: 右ボタンを動かさずに放したとき（フライにならなかったとき）、カーソルの下が地形ならメニューを開く。「ここから歩く」はその場所に人形を置いて歩行モードへ（`RequestWalkModeAt`）、「ここを注視」は注視点をそこへ移す。
- ブラシ・パスの編集中（右ボタンを使う）、Alt を押している間、歩行中は出さない。地形グラフの単独編集では「ここから歩く」を無効にする。
- 左上の「歩く」（注視点に置く）は残した。ツールチップに右クリックの案内を足した。

確認: Debug / Release ビルド警告なし。メニューを一時的な行（除去済み）で開いて `--screenshot-ui` で目視（`data/Test/walk-qa/menu/menu.png`）。指定した場所に置く経路は `--walk-at` と同じ。

**未確認**: 実際の右クリックでの開閉（動かさずに放す / 少し動かしてフライになる、の切り分け）、メニューから入った直後のカーソルの取り込み、「ここを注視」の動き。

## 歩行モード 段階 2: 足の配置と脚の IK（2026-12-22 01:40）

ユーザー依頼「段階 2 に進めてください」。設計は [design/walk-mode.md](../design/walk-mode.md) の「移動」「歩容」。

- `character/Locomotion`（新規）: 位相で刻む接地と遊脚、接地した爪先のワールド固定、遊脚の運び（地形の高さ・踵の引き上げ・着地点の傾き）、接地した脚が届く高さへ下げる骨盤、2 ボーン IK（膝は正面）、蹴り出しの踵上げ、止まったときの踏み替え、脚と逆の腕振り。歩きと走り（両足が離れる時間あり）は同じ仕組みで、速さ 2.2〜3.6 m/s の間で連続に移る。
- `character/WalkController`: 進む向きの勾配で速さを変える（Tobler のハイキング関数を平地の値で割った倍率）。35° から落とし、40° で進めない（登りも下りも）。高速移動には掛けない。
- 操作案内に進む向きの傾斜（度）を出す。
- 開発用の `--walk-at <x> <z>` / `--walk-heading <degrees>` / `--walk-gait walk` / `--walk-freeze`。

確認: Debug / Release ビルド警告なし。`terrain_graph_tests` の歩行モードは 44 項目（傾斜と速さ 8、歩容 20 を追加）で全部 OK（接地した足が滑らない、腿と脛の長さが変わらない、足が地面に潜らない、歩数、両足が着く / 離れる時間、止まると足を揃える）。アルブラ峠を Debug・非表示で起動し、歩いている途中で止めて横から撮影（`data/Test/walk-qa/s2f/walk_sheet.png`、`run_sheet.png`: 道路の上で 1 周を 4 コマ。`s2d/sheet.png`: 勾配 0.33 の登りと 0.39 の下り）。注視点の既定の場所（約 37° の斜面）では、どの向きでも 0.1 m/s 前後まで落ちることをログで確認（`s2c/`）。ログに警告・エラーなし。

**未確認**: マウスとキーで実際に操作したときの感触（歩き ↔ 走りの切り替わり、向きを急に変えたとき、止まったときの踏み替えの見え方。非表示の起動では連続した動きを見られない）、テセレーションを使うシーン、ほかのシーン、`--gpu-validation`。

注意:

- **道路の上では、接地した足が舗装に 10 cm ほど沈む**（道路のメッシュは地形の高さより上にあり、足は地形の面に置くため。段階 4）。
- 上半身は直立のまま（前傾なし、肘は曲げない）。走りは歩幅が大きく見える。段階 3 で整える。
- 斜面を横切るとき、足の裏は横には傾かない。向きを急に変えると、接地した足は置いた向きのまま残る（次の 1 歩で直る）。
- Debug のアプリを同時に何本も起動しない（アルブラ峠で 1 本 15 GB の VRAM。6 本でデバイスが失われた）。

## 歩行モード 段階 1: 土台（2026-12-22 00:55）

ユーザー依頼「段階 1 から進めてください」（計画は [plan.md](plan.md) の「歩行モード」、設計は [design/walk-mode.md](../design/walk-mode.md)）。

- `src/character/`（新規）: `Mannequin`（関節 23 個の直立の姿勢、剛体のパーツ 16 個のメッシュ、関節 → パーツの行列）、`WalkController`（歩き 1.4 / 走り 5 / 高速移動 30 m/s、速度の追従、進む向きへ回る、地形への吸着、端で止まる）。
- `renderer/CharacterRenderer` + `shaders/Character.hlsl`: 全パーツを 1 回で描く（頂点の `uv.x` でパーツの行列を選ぶ）。影の段と本描画（`drawMeshes` の所で、道路のメッシュの後）。
- `app/ApplicationWalkMode.cpp`: 出入り、入力（カーソルの取り込み、WASD、Shift、Space、ホイール、Esc）、三人称カメラ（地形に潜る手前まで腕を縮める）、下の中央の操作案内。ビューポート左上に「歩く」ボタン。
- **足元の高さ**: 合成のハイトを合成の解像度のまま読み戻し（`PreviewRenderer::ReadbackTerrainHeight`）、**地形のメッシュの格子と三角形の割り方で読む**（ハイトを直接読むと、格子より細かい凹凸のぶん足が浮き沈みする）。
- 開発用の `--walk` / `--walk-forward <frames>` / `--walk-orbit <degrees>`。

確認: Debug / Release ビルド警告なし。`terrain_graph_tests` に歩行モードの 16 項目を足して全部 OK。アルブラ峠を Debug・非表示で起動して撮影（`data/Test/walk-qa/`）: 立ち姿（`w2_stand.png`）、600 フレーム走った後（`w3_run600.png`。50 m 先の地面に立つ）、90° / 180° / 270° 回り込み（`w4_sheet.png`。斜面に足が着き、影が落ち、山側ではカメラが地形に潜らずに縮む）、UI 込み（`ui_walking.png`。「歩行中」のボタンと操作案内）。ログに警告・エラーなし。

**未確認**: マウスとキーの操作そのもの（カーソルの取り込み、WASD、Shift / Space、ホイール、Esc での復帰。非表示の起動では確かめられない）、テセレーションを使うシーン、歩行中に地形を評価し直したときの読み直し、ほかのシーン、`--gpu-validation`。

注意:

- 道路のメッシュ・配置したモデル・水面には当たらない（地形の面だけ）。Grading は路面の下の地形をわずかに下げるので、道路の上では足が路面に少し沈む。
- 急な崖でも同じ速さで登る（段階 2 で傾斜の速度と制限を入れた）。
- 合成の解像度ぶんのハイトを CPU に持つ（4096 で 64 MB、8192 で 256 MB。抜けたら手放す）。

## グラフエディタのビューポートの操作とタスクバーのボタン（2026-12-20 06:59）

ユーザー依頼「グラフエディタのビューポートはメインのビューポートの操作と同じに（ズーム等）」「グラフエディタのウィンドウが奥へ行くと見つけにくい。タスクバーにアイコンが増えれば選べる」。

- `HandleFlyCamera` をカメラ・フライの状態・基準の速度を受け取る形にし、メインは薄いラッパから呼ぶ。エディタは `m_editorFly` を持つ。
- `DrawEditorViewport` の入力をメインと同じ割り当てにした（Alt + ドラッグ、カーソルの下へのホイールズーム、右ドラッグのフライ、F / A）。ホイールの的は高さ 0 の水平面。
- グラフエディタの WindowClass でタスクバーのボタンを出す。`ウィンドウ > グラフエディタ` はトグルをやめて `ShowGraphEditor()`（前へ出す）、Ctrl+G を `HandleShortcuts` に足した。

確認: Debug ビルド警告なし、`--screenshot-ui --focus-window Graph` exit 0 で目視、対話モード（非表示・遠隔操作）でシーンのグラフと単独の地形を開いて撮影、警告・エラー 0 件、CTest 6/6。

追加（2026-12-20 07:06、ユーザー依頼）:

- エディタのビューポートの左下に座標軸ギズモ（メインと同じ `DrawAxisGizmo`）。
- ビューポートとグラフの境界を線 1 本にした（`ui::OverlaySplitter`。掴む帯は子領域として両隣に重ねる。当たり判定の幅は同じ）。
- **ホイールのズームと F / A が効いていなかった**（ユーザー報告）。「ボタンの上では動かさない」の条件に `IsAnyItemHovered` を使っていて、ビューポート自身に載っているときも真になっていた。`SetNextItemAllowOverlap` の項目は上に別の項目が載ると `IsItemHovered` が偽になるので、それだけで判定する。

**未確認**: マウスとキーの操作そのもの（Alt ドラッグ、フライ、ホイール、F / A、Ctrl+G、境界のドラッグ）、タスクバーにボタンが出ること（非表示の起動では見られない）。Release ビルドは `terrain_graph.exe` が起動中でリンクできなかった。

## グラフエディタの配置とチャンネルのタブ（2026-12-20 06:47）

ユーザー依頼「右サイドバーがプロパティ、左のエリアの上がビューポート、下にノードグラフ。ビューポート上にボタンメニュー（メインのビューポートのように）」「メインのタブ（チャンネル）はグラフエディタ上にあるべき」。

- `DrawGraphPanel`: 左の列（`graphLeftColumn`）に `viewArea`（`DrawEditorViewArea` + `ui::FlushSplitter`）とグラフ、右にプロパティ。高さは `ui.graphViewportHeight`。縦長の枠では縦に 3 段。
- `DrawEditorViewArea`: 「ビューポート」「チャンネル」のタブ。どちらのタブでも `m_editorViewVisible` を立てる（エディタの評価を続ける）。
- `DrawEditorViewportOverlay`: ライティング / 表示 / プレビューのボタン。プロパティにあった「プレビュー」「ライティング」「表示」の行と「出力へ戻す」は外した。
- チャンネル: `DrawChannelPreviewPanel`（メインのドックの窓）をやめ、`DrawChannelPreviewContent` をタブの中に描く。絵と実寸・レイヤー名は `EditorPreviewActive()` ならエディタの評価器とスタックから引く。既定レイアウトの `###Channels` を外した。`--channel-preview` はグラフエディタを開いてタブを前に出す。
- **はまった所**: ビューポートに重ねたボタンの後、`SetCursorScreenPos` だけでカーソルを戻して子領域を終えると、ImGui のアサート（「項目を置かずに領域を広げた」）で止まる。Debug の非表示の起動ではダイアログが見えず、撮影が終わらない形で出た。同じ大きさの `Dummy` を置いて戻す。

検証: Debug でアルブラ峠を `--screenshot-ui --focus-window Graph --select-node 3`（`data/Test/graph-editor/ui_layout.png`）と `--channel-preview 5`（`ui_channel.png`）で撮影して目視。対話モード（別ウィンドウ）で単独の地形を開き、遠隔操作でエディタとメインを撮影、警告・エラー 0 件。CTest 6 件成功、Release ビルド成功（起動はしていない）。

**未確認**: 境界のドラッグ、ボタンのポップアップの操作、チャンネルの絵の拡大・パン（マウス操作全般）、縦長の枠へドッキングしたときの見た目。

## グラフエディタのビューポートのライティングを分ける（2026-12-20 02:27）

ユーザー依頼「エディタとメインのビューポートのライティングは共有しないほうがよい。エディタはフラットなライティングで編集したい」。

- `PreviewRenderer::EditorLighting`（Studio / Flat / Scene。既定 Studio）と `EditorDebug()`（エディタ専用の表示モード）。`RenderEditorView` が、写したシーンの定数のうち太陽の向き・色・強さ、環境光、表示モード、影の有無を差し替える。
- `MeshPbr.hlsl` の `MeshConstants` の空き（`nearStagePad`）を `uniformAmbient` にした。正なら環境マップの代わりに一様な環境光で照らす（映り込みは付けない）。本体の描画では 0 のまま。
- 明るさはシーンの露出の逆数で決める（トーンマップはシーンと同じ露出を掛けるので、露出が変わっても同じに見える）。スタジオとフラットは大気のモードを切り、背景の空も描かない（黒）。
- UI: プロパティの一番上の表に「ライティング」「表示」の行（`ui::PropertyCombo`）。保存はしない。
- 開発用の起動オプション `--editor-lighting studio|flat|scene`。
- 撮影（`Headless()`）のとき、グラフエディタの窓は `ImGuiWindowFlags_NoSavedSettings` にした（別のモニタへ動かした位置が ini に残っていると、`--screenshot-ui` に写らなかった）。

検証: Debug でアルブラ峠を 3 つのライティングで起動し、遠隔操作でエディタのビューポートを撮影（`data/Test/graph-editor/light_*.png`）。スタジオは影つきでシーンの光に近い明るさ、フラットは影なし、シーンの光は空の背景つきで今までと同じ。メインのビューポートは変わらない。`--screenshot-ui` で「ライティング」「表示」の行を目視。デバッグレイヤーの警告・エラー 0 件、CTest 6 件成功、Release ビルド成功（起動はしていない）。

**未確認**: コンボでの切り替えの操作そのもの、スタジオ / フラット以外の表示モード（ベースカラーなど）の見た目、水面のあるグラフでの見え方。

## 置いていない地形グラフを単独で開く（2026-12-19 20:38）

ユーザー依頼「メインのビューポートとエディタの地形は別の処理に。tgterrain を開いてもメインのシーンは何もおこらないように」。シーンに置いてあるグラフは「編集のたびに反映」（ユーザー指定）。

方式: **凍結**。グラフを 2 つ同時に動かす作りにはせず、今までの一時プレビュー（`m_componentPreview`。`m_graph` の地形の部品を開いたアセットへ差し替え、元は `m_previewOriginalGraph` に控える）を土台に、地形のとき（`Application::DetachedTerrain()`）はシーン側の処理を止める。

- 止めるもの: `SyncGraphStack` の本体側（スタック・地形の実寸・マスクのプレビュー）、`SyncOutputDisplay`、`PrepareModelScatters`、`PrepareRoadBaseTerrain`、`PrepareRoadMeshes`、`PrepareSnowPlumes`、`PrepareWater`、`ProcessPendingPathRoutes`。本体の評価器・配置・道路・水は、開く前に作った結果のまま描き続ける。雲は部品が別なので動かしたまま。
- エディタ側: `EditorPreviewSlot` が開いたグラフを評価する（プレビュー対象が 0 でも。`CompileLayers`）。地形の実寸はそのグラフの Heightmap のものを `RenderEditorView(…, planeSize, displacementScale)` へ渡す。サムネイルは本体の評価から引かない（ノードの ID が重なる）。開いたときに、エディタのカメラを地形の中心を見下ろす位置へ置き直す。
- シーンの見え方を保つもの: シーン階層は `SceneGraph()` / `SceneComponents()`（控えてある元）を出す。`RefreshSceneDirty` はシーンの印を元のグラフで決める。シーンのアンドゥ履歴は `m_previewOriginalUndo` へ控え、戻るときに返す。メインのビューポートのペイントとパス編集は、開いた地形のノードには効かせない。
- 終わり方: 別のグラフを開く（`LeaveCleanComponentPreview`）、グラフエディタを閉じる、別のシーンやルートを開く。未保存の編集があれば終えずに警告する。戻るとき、グラフの版は開いていた間の版より先へ進める（`NodeGraph::AdvanceRevisionsPast`。版で控えた結果の使い回しを防ぐ）。
- 遠隔操作に `open_graph` を足した（`m_pendingAssetOpen` へ積むだけ。[remote-control.md](../reference/remote-control.md)）。

検証（Debug、アルブラ峠のシーンで赤岳の `.tgterrain` を開く。別名パイプの遠隔操作、非表示）:
- 開いた後: メインの撮影は木・道路・雪のあるアルブラ峠のまま、エディタの撮影は赤岳の地形（一辺 5,900 m。シーンは 6,720 m）。`--screenshot-ui` でもメインとシーン階層がアルブラ峠のままであることを目視。
- シーン側で 1 つ編集（アンドゥ 1 段、未保存「地形グラフ」）→ 赤岳を開く → 未保存の表示は変わらず、アンドゥは 0 段 → 赤岳のノードをバイパス（エディタの絵が変わり、メインは変わらない）→ 別のグラフを開こうとすると警告で止まる → アンドゥで戻すと開ける → シーンへ戻るとアンドゥ 1 段が残っていて、戻すと未保存が消える。
- その間のデバッグレイヤーの警告・エラーは 0 件（警告は上の「未保存の編集があります」だけ）。CTest 6 件成功。Release ビルド成功（起動はしていない）。

**未確認**: グラフエディタの × で閉じたときの動き（遠隔操作から押せない）、「保存」「元を保存して配置」のボタン、単独で開いた地形のペイント、マウスでの操作全般。

**残り / 制限**: 雲グラフは今までどおり一時プレビュー（エディタに雲のビューが無い）。単独で開いた地形ではパスをビューポートで編集できない（数値の編集はできる）。エディタのビューは地形だけ。影の範囲と環境はシーンのものを使う。単独で開いている間、シーン階層の行は無効（表示だけ）。遠隔操作の get_graph / apply_ops は開いているグラフが対象になる。

## グラフエディタ専用のビューポート（2026-12-19 19:06）

ユーザー依頼「進めてください」（[integration.md](integration.md) の編集ウィンドウの第 2 段階）。メインのビューポートをシーン全体（常に最終出力）にし、途中のノードのプレビューはグラフエディタの中で見る。

実装:
- `PreviewRenderer` に 2 つ目のビューを足した（`ResizeEditorView` / `RenderEditorView` / `EditorCamera` / `EditorOutputHandle` / `SaveEditorOutputToPng`）。本体のフレームの定数（`m_sceneConstants`）を写し、視点・描画先・材質テクスチャだけ差し替えて地形を描く。影はカスケードを使わず、シーン全域の 1 枚を地形だけで描き直す。背景は環境のぼかし、雲と大気の合成は無し。PIX マーカーは EditorView*。
- `Application::EditorPreviewSlot`（2 つ目の `MaterialEvaluator`。解像度は 2048 まで、非同期）。`SyncGraphStack` は、エディタのビューポートが見えている間（`m_editorViewSplit`）、本体へは出力ノードのチェーンを、プレビュー対象は `SyncEditorPreviewStack` でこの評価器へ渡す。プレビュー対象が出力ノードのときは評価器を作らず、本体の結果を描く。
- 評価の順番: エディタのプレビューを本体より先に通す（`PreviewRenderer::SetEvaluationHold`）。本体や点・ロードの評価器が走っている間は始めない。
- UI: `DrawEditorViewport`（プロパティの上。回転・移動・ズーム、ダブルクリックでメインの視点へ）。サムネイルはプレビュー評価器の結果へもフォールバックする。
- グラフエディタを閉じたら、プレビューを出力ノードへ戻し、評価器を破棄する。
- 遠隔操作の screenshot に `target: "editor"`（`ApplicationRemote.cpp` / `McpMain.cpp`）。

**注意（デバイス消失）**: 最初の版は、エディタのビューでもテッセレーションを使い、グラフエディタを開くと `DXGI_ERROR_DEVICE_HUNG` で落ちた。シーン全域の影 1 枚をライトから描くと、カメラの視錐台で間引かれず分割が爆発する。エディタのビューはテッセレーションを使わない（`RenderEditorView` の `useTessellation = false`）。

検証: Debug ビルド（警告 0）。Debug でアルブラ峠を `--screenshot-ui --focus-window Graph` で撮影（`data/Test/graph-editor/ui_view2.png`、exit 0、警告・エラー 0 件）: グラフエディタの右上にビューポート、下に「プレビュー: Output」とプロパティ。Debug を別名パイプ（`terrain-graph-test`）の遠隔操作で非表示起動し、Mask のノード（196）と Surface の Rock（3）を `select` + `preview: true` で選んで `screenshot` の `editor` と `viewport` を撮影（`split_*.png`）: エディタはマスクの白黒 / 岩だけの地形、メインは木・道路・雪のある最終出力のまま。その間の警告・エラーは 0 件。CTest 6 件成功。Release は `terrain_graph.exe` のビルドまで（`terrain_graph_mcp.exe` は、起動中の MCP サーバが掴んでいてリンクできなかった。起動もしていない）。

**追記（2026-12-19 19:46）— 一度開くと他のファイルを開けない**: ユーザー報告。シーンに置いていない `.tgterrain` を開くと一時プレビュー（`m_componentPreview`）に入り、その間は別のグラフを開く操作を警告で断っていた（終了のボタンは別ウィンドウのグラフエディタにあり、気づきにくい）。`Application::LeaveCleanComponentPreview` を足し、プレビュー中のグラフに未保存の編集が無ければ `FinishComponentPreview(false)` で戻してから次を開く。同じアセットをもう一度開いたときはグラフエディタを前に出すだけ。未保存の編集があるときはグラフエディタを前に出して警告する。Debug ビルドは成功。**続けて 2 つ開く操作は起動して確かめていない**（ダブルクリックを自動で再現する手段が無い）。

**未確認**: エディタのビューポートのマウス操作（回転・移動・ズーム・ダブルクリック）、別ウィンドウに出した状態での見た目、グラフエディタを閉じたときの戻り方の目視。

**残り**: シーンに置いていない地形を、シーンを差し替えずに単独で開く仕組み（今は一時プレビューのまま）。グラフ・評価・配置の一式をもう 1 組持つ必要があり、`Application` / `PreviewRenderer` の分割が前提。エディタのビューは地形だけ（モデル・道路メッシュ・雲なし）、プレビュー対象の実寸は出力チェーンのものを使う。

## グラフのパネルを別ウィンドウのグラフエディタへ（2026-12-19 18:44）

ユーザー依頼「`.tgterrain` をダブルクリックしたら別ウィンドウでグラフエディタが開くように。もとのビューポートはシーン全体の場所に。グラフのパネルは廃止」。[integration.md](integration.md) の編集ウィンドウの第 1 段階（city-graph の建物エディタと同じ仕組み）。

- ImGui のマルチビューポートを有効にした（`ImGuiLayer::Initialize`）。別ウィンドウは、メインのコマンドリストを投入した後、Present の前に描く（`Device::EndFrame` の `afterSubmit` → `ImGuiLayer::RenderPlatformWindows`）。デバイス消失で ImGui を描かなかったフレームでは呼ばない。
- 右カラムの「グラフ」パネル（`###Graph`）をやめ、「グラフエディタ」（`###GraphEditor`、`Application::DrawGraphPanel`）にした。`ImGuiViewportFlags_NoAutoMerge` で常に OS の別ウィンドウに出す。中身（タブ・キャンバス・プロパティ）とグラフのモデル・評価は変えていない。
- 開き方: アセットブラウザの `.tgterrain` / `.tgcloud` のダブルクリック（配置も）、シーン階層のグラフの行のダブルクリック、`ウィンドウ > グラフエディタ`（`ShowGraphEditor`）。起動時は閉じている。
- 既定のドックレイアウトからグラフを外し、ドックスペースの版を v22 に上げた（**既存の配置は一度だけ既定へ戻る**）。前面タブを押さえる `m_focusDefaultTabs` は使う所が無くなったので消した。
- `Window::IsForeground` は、同じプロセスの別ウィンドウが前面のときも真を返す（背面用のフレームレート上限が掛からないように）。
- 撮影のとき（`Headless()`）はメインウィンドウの中に描く。`--focus-window Graph`（旧名。`GraphEditor` と同じ扱い）か `--select-node` があるときだけ最初から開く。
- 遠隔操作の apply_ops は、選択・並べ直し・新しいノードの配置があるとグラフエディタを開く（前面には出さない）。

検証: Debug ビルド（警告 0）。Debug でアルブラ峠を `--screenshot-ui --focus-window Graph` で撮影（`data/Test/graph-editor/ui_headless.png`）: グラフエディタがメインウィンドウの中に浮いた窓で出て、右カラムはシーン階層とプレビュー設定 / ライティングになった。Debug を対話モードで非表示起動し `--open-graph` で地形グラフを開いて、「グラフエディタを別ウィンドウで表示しました」のログと、その後 20 秒間デバッグレイヤーの警告・エラーが 0 件であることを確認（`live.err`）。
**未確認**: 別ウィンドウでのマウス・キーボード操作（ノードの移動、リンク、右クリックのメニュー、Ctrl+C / V、プロパティの入力）、別モニタへの移動と DPI の違うモニタ、メインウィンドウへのドッキングと引き出し、最小化・復帰、遠隔操作で開く経路。Release はビルドのみ（起動していない）。CTest 6 件は成功。
**残り**: シーン階層の出力ノードのクリックは、グラフエディタが閉じていると選択が保留になる（開いたときに選ばれる）。グラフエディタ専用のビューポート、シーンに置いていない地形を差し替えずに開く仕組み（今は一時プレビューのまま）は次の段階。

## 全体のレビューと手直し 2 回目（2026-11-15 21:10）

ユーザー依頼「プロジェクトをレビューし、重複している関数をまとめてクリーンナップ・最適化、処理速度を上げる工夫を」。サブシステムごとに 8 本（rhi/core/ui、compositor、graph+tests、io、renderer、app のグラフ・プロパティ UI、app 本体・遠隔操作・MCP、shaders）を並列に走らせ、各担当が自分の範囲だけを直し、まとめてビルド・検証した。親が差分を読んだのは io・shaders の全部と、app のキャッシュ（道路の中心線・足跡・Application.h）、compositor の `Update` の待ちの部分まで。compositor の残り・renderer・graph・rhi/core/ui・app の残りの差分は担当の報告とビルド・テスト・起動での確認に頼っている。59 ファイル、+1,820 / −1,390 行。ユーザー向けの変更は [CHANGELOG.md](../../CHANGELOG.md)。シェーダの担当は利用上限で途中終了した（入った変更は下のとおりで、全シェーダのコンパイルは親が確かめた。残りの所見は未調査）。

直した不具合:
- graph: `MaskDependsOnHeight` に Sea（Liquid）と Grading が無く、マスクのプレビューが平らな板で評価されていた（`IsLayerMaskSourceKind` に寄せて一覧を 1 つに）。`FitClothoidControlPoints` の `source` が重複を除いた後の番号だった。`RoadProfileCurve::At` の NaN で範囲外を読む。
- compositor: `PaintMaskStore::ProcessPendingWork` の解像度変更後の遷移漏れ、捨てる履歴への `Capture` が残って早く解放され得た、`ApplyRiver` / `ApplyMultiScaleErosion` / `ApplyDroplet` / `RunMaskOp` の失敗経路で状態を戻していなかった。
- io: `WriteJsonFile` が閉じる前に成否を見ていた、`ExpandSceneComponents` / `MigrateSceneComponents` / `DuplicateScene` の手書きファイルでの例外、`directory_iterator` の range-for（++ が投げる）、`ReadUInt` の切り詰め。
- app: `ui::HintText(x.c_str())` を書式として渡していた 4 か所、遠隔操作の `save_scene` が失敗を返さない。
- renderer: `Ephemeris` の `asin` の引数の丸め。
- shaders: `CompositeDroplet` / `CompositeMultiScaleErosion` の Resolve がマスクを `Load` で読んでいた（解像度が違うとずれる。UV で読む）。

まとめた重複: `MaterialEvaluator` の単発マスク焼き 6 つ → `RunMaskDispatch`、定数の確保と転送 21 か所 → `UploadConstants`、フェンスの選び方 → `RecordingFence`、読み戻し → `ReadbackTextureNow`、足跡の三角形の詰め込み → `PackFootprintTriangles`、7 チャンネルの遷移 → `TransitionTextureSet`。シェーダのカスケード影（ModelPreview / GeneratedMesh / SnowPlume）→ `SceneShadow.hlsli`、IBL の分割和 4 か所 → `Brdf.hlsli` の `ShadeIblSplitSum`。`NodeGraph` の Model Output → Merge の走査、`PathInputLinked` / `MeshInputLinked`。Probe と Remote の `DottedPath`・範囲の検査・見えないウィンドウ、`OfferedGraphs`、`ApplyPathPointValues`。グラフの枠の幾何・並べ直しのメニュー・雲の濃さと散乱の行。`FileDialog` の 3 つの定型、`ImageIo` の読み込み 3 つ、`GpuResource` の SRV の記述、`UiStyle` のツールチップとアイコンのトグル。未使用の `ProjectFileFilters` / `MaterialFileFilters` / `SkyLibrary::Duplicate` を削除。

速くしたもの: 道路のバンク角をまとめて引く（`EvaluateBankAnglesRadians`）、区画線の行の二分探索、経路探索の細かい地形を一括で 1 回だけ作る、`SegmentGrid::Nearest` の周だけの走査、`CompileCloudShapes` の複製、多段侵食の読み戻し待ちの間の記録し直しをやめる（`WaitingForPostprocess`）、Fluvial Erosion の定数（1 ステップ 6 → 2）、Flowline のテクスチャを伸ばすだけに、テクスチャ読み込みの `ExecuteImmediate` を 1 回に、`ProjectWorkspace::Scan` の uid の控え（更新日時と大きさ。2 秒以内に書かれたものは控えない）、`InspectAssetRelations` の正規化、`FingerprintScene` / `ExpandSceneComponents` の JSON の複製、インスタンス描画の定数を `Render` ごとに 1 回詰める、`EffectiveLight` のメモ、天球サムネイルの HDR の控え、フォルダ階層の子の控え（1 秒）、`AssetThumbnailHandle`、`CompiledCloudNow` / `HasCloudOutput`、道路中心線の同じフレームの中の控え、Mask Mesh の足跡を鍵が同じなら作り直さない、雲の形状の要約の控え、アンドゥのスナップショットの移動、プロパティ行の既定値の文字列を載せたときだけ作る、アセット名の折り返しの控え。

検証: Debug ビルド（警告 0）、CTest 6 件（graph の修正と高速化それぞれにテストを追加）、全シェーダ 231 エントリポイントの DXC コンパイル（警告 0）。Debug で albura-pass と kiso-komagatake を `--screenshot-ui` で開き、ログの警告・エラー 0、道路・均し・影・配置・IBL を目視（`data/Test/review-1115/`）。Release で変更前のバイナリと比べ、西伊豆の既定カメラのビューポートは実質同じ絵（差のある画素 0.002%）、`--dump-catalog` は一致、tengudake（`build/review-root`）の `--evaluate-report` は秒数以外一致。同じ複製で `--save-project` → 開き直してノード数・配置数・エラー 0 が同じ。
**フレーム時間は変わっていない**（西伊豆の既定カメラ 600 フレーム: 変更前 11.10 / 11.20 ms、変更後 11.05 / 11.55 ms）。描画は GPU が律速で、今回減らしたのは CPU 側と編集・読み込み・評価の経路。
**未確認**: 対話の操作全般（Road Path のドラッグ、Sea / Grading のプレビューの見え方、アセットのフォルダ木、ペイントのアンドゥ、ファイルダイアログ、天球の輝度のつまみ、雲のノードのプロパティ）、遠隔操作（MCP）の実行、`--gpu-validation`、Fluvial Erosion / Flowline / Multi-Scale Erosion を使うシーンでの結果の一致、経路探索とクロソイドの実シーンでの結果。Release の `terrain_graph_mcp.exe` は使用中で差し替えられなかった（古いまま。中身はツール一覧の使い回しだけ）。

持ち越した所見（設計判断や見た目の変化を伴うもの）:
- 影: 配置を影の段ごとに毎フレーム描き直している。カメラと中身が変わらない間は段を描き直さない（app から「影の中身の版」を渡す）。`ModelAsset` の頂点の溶接（法線マップの陰影とインポスターがわずかに変わる）。
- `PipelineCache` に世代を持たせて PSO のポインタを控える。マテリアル / テクスチャのライブラリに改版番号（`SurfaceMaterialGpu` の毎フレームのコンパイル、`CopyMaterialValues`、パーツごとの検索）。`CpuHeightfield` に版（道路の中心線をフレームをまたいで控える）。
- `MultiScaleBreach` が UI スレッドで走る（数秒止まり得る）。`Device::ExecuteImmediate` が補助フェンスまで待つ。経路探索の `Upsample` が地形全体を細かくする（メモリ）。
- ペイントが保存ごとに 2 回書かれる、同じ名前の `.assets` の衝突、アトミックな JSON の書き込みが 3 つある。
- アセットの一覧が見えていないタイルまで毎フレーム処理する、サムネイルの控えが 128 個まで、`CompileCloudShapes` が雲の形状ノードの選択中に毎フレーム走る（ビューポートのガイド）、遠隔の `recompute_routes` がドラッグ中でも走る。
- マスクだけの上流を差し込む位置が最初の Mask 入力しか見ていない疑い（`CompileChainFrom`。未確認）。`ApplicationLayerMaterial.cpp` の空のレイヤー列での `clamp`。
- シェーダの残り（ガウスぼかし 5 か所、河川と流水の方向の表、`EvaluateLayerMaterial` の基底の評価、`CompositeThumbnail` のボックスフィルタ、地形の PCF の共通化）は未着手。

## 西伊豆の中低木を濃い群落へ調整（2026-10-31 19:16）

ユーザーが提示した写真（笹原の中の濃い中低木の塊）に合わせ、前回の開けた草地を保ちながらイヌツゲの分布と大きさだけを調整。

- 群落ノイズは周波数36・6オクターブ。Levelsは0.545〜0.63、内部密度は0.035〜0.30。大きく広がりすぎた初案を絞り、斜面とカーブ周辺にまとまりを残した。
- 配置間隔4.2→3.5 m、coverage 0.95、倍率0.8〜1.15。密度マスクをScaleにも接続し、外縁の最小倍率0.55で笹原へ低くつなぐ。共有素材は変更せず、樹冠の重なりと陰影で濃さを出す。中低木に置き換わる範囲は既存の接続で笹を除く。
- 変更は地形グラフの5ノードとScaleへの1接続のみ。道路・地形・照明・露出・カメラ設定は前回と一致。

検証: Releaseの既定カメラと俯瞰を目視、Debug保存のログおよび保存後の評価は警告・エラー0件。既定カメラ600フレーム計測は11.553 ms/frame（前回10.544から約1.0 ms増、最初の15.285から約24%短縮）。総配置数は1,820,298→1,734,190。小さい笹が減って中低木が増えるため、総数の減少と描画時間の増加は両立する。移動中のLOD切り替えは未確認。

画像・計測: `data/Test/nishiizu-shrub-qa/` の `final_current.png` / `final_overview.png` / `benchmark.err` / `evaluation.json`。変更前は `data/Test/nishiizu-before-shrubs-20261031-191140.zip`。C++/HLSL変更なし、再ビルドなし。

## 西伊豆の夏景色と描画負荷の調整（2026-10-31 19:04）

ユーザー依頼。参考写真5枚（`docs/references/nishiizu/`）と既定カメラ・ブックマーク2/3を比較し、`data/Scenes/nishiizu/nishiizu.tgscene` と専用アセットを更新した。

- 笹原の裸地状の隙間を減らし、低木・ススキは小群落へ絞った。標高184〜924 m、草原約618 m〜（尾根約528 m〜）の基準は維持。
- 西伊豆専用の低い笹FBXを3種追加。既存ハコネダケの横幅と全LODを保ち、高さだけ0.48倍（LOD0約0.85〜0.87 m）。専用素材の黄味を抑え、インポスターを再焼成。共有アセットは維持。
- 笹は間隔2→2.6 m、描画6000→2400 m。旧距離指定LOD 12/35/90 mをアプリの画面占有率へ変換して保存。1000〜1400 m案は俯瞰の境界が目立つため採用しなかった。ススキ650 m、低木3500 m、ブナ5500 m、スギ5000 m。
- 草地素材はタイル長24 m、地面の色も調整。岩・土・砂礫素材の過大な起伏を抑制。路肩2→0.65 m、植生除外余白1.8 m。植生の高さはGrading後へ接続。
- 雲・大気・天空光・露出を夏の写真に合わせた。カメラ、全ブックマーク、Path/Road Pathの制御点とエッジ、DEMの実寸・位置・標高はバックアップと一致。
- 範囲外だったノイズオフセット等を調整。孤立株は白点65などの範囲外指定を使わず、同じマスク同士の減算を強度64/65で混ぜる。

検証: Releaseで3視点を目視、Debug保存はログ警告・エラー0件。保存後の評価も`ok: true`、警告・エラー0件。既定カメラ2128×1064・VSync無効で、変更前300フレーム15.285 ms/frame → 変更後300フレーム10.486、単独再計測600フレーム10.544（約31%短縮）。配置数2,014,013→1,820,298、道路メッシュ三角形140,582→117,982。全視点の性能保証ではない。C++/HLSL変更なし、再ビルドなし。

成果・計測・モデル変形スクリプト: `data/Test/nishiizu-summer-qa/`（`before_*`、`v5_*`、`final_current.png`、`after_evaluation.json`、`low_bamboo.py`）。BlenderでLOD0/2も確認。変更前のシーン一式は`data/Test/nishiizu-backup-20261031-185413.zip`。診断アセットはQAフォルダ内のZIPへ退避。シーンとアセットはGit管理外。

未確認・残り: 実写と同一地点・画角の厳密な再現、運転目線で移動した際のLOD連続性。遠方の群落の粒状感と道路法面の段差は残る。

## 起動中のアプリを LLM から操作する口（MCP。2026-10-21 13:20）

ユーザー依頼「リリース版を起動しているが、LLM に修正作業をリアルタイムでしてほしい。計画を進めてほしい」。
plan.md の「LLM がアプリを動かしてノードを組める仕組み」の段階 5 を、段階 3（操作の実行）と一緒に先に作った。仕様は
[remote-control.md](../reference/remote-control.md)。

- **口**: `RemoteServer`（`src/app/RemoteServer.*`）。名前付きパイプ `\\.\pipe\terrain-graph` を別スレッドで待ち受け、
  1 行 1 つの JSON を受けてキューへ積み、ウィンドウを WM_NULL で起こす。ローカルだけ・1 接続。設定の「遠隔操作 > 有効」
  （`settings.json` の `remote`）か起動引数 `--remote-control` / `--remote-pipe <name>` で開く。既定は閉じている。
- **処理**: `ApplicationRemote.cpp` の `RemoteCommands`（Application の friend）。要求はフレームの前 / 中 / 後の 3 か所で進める。
  編集（`apply_ops`）はフレームの中、UI の描画の後・アンドゥの段を畳む前に行うので、1 回が 1 段になり、未保存になる。
  ウィジェットを掴んでいる間は待つ。最小化中は断る。
- **操作**: ノードの作成（初期値は追加メニューと同じ。`NodeKindOffered` / `ApplyNewNodeDefaults` を UI と共通にした）・削除・
  設定（保存と同じ書き出しへ Merge Patch で重ねて `io::ReadNodeJson` で読み、書き戻して比べる。知らないキー・使えない列挙名・
  丸めた値・UI の範囲の外は失敗）・接続（`CheckLink`）・切断・バイパス・メモ・位置・パスの点とエッジ（`AddPathPoint` /
  `ApplyPathEdgeStyle` など）・選択・並べ直し。失敗したらグラフを操作列の前の写しへ戻す。
- **読む・確かめる**: 状態、グラフ、ノードの詳細（UI の行の範囲と今の値。設定の行の調べ `RecordNodeProperties` を使う）、
  種類の一覧とカタログ項目、評価のレポート（`BuildEvaluationReport` に切り出して `--evaluate-report` と共通。落ち着くまで待つ）、
  スクリーンショット（ビューポート / ウィンドウ）、カメラ、地形の標高と傾斜、ログ、読み込み済みのアセット。経路の再計算、
  アンドゥ / リドゥ、保存も頼める。
- **MCP サーバ**: `terrain_graph_mcp.exe`（`src/mcp/McpMain.cpp`、stdio の JSON-RPC）。ツールはパイプの method と同じ 17 個。
  スクリーンショットは長辺 1568 の JPEG にして返す（ウィンドウ全体の PNG は base64 で 8.6 MB になったため）。リポジトリの
  `.mcp.json` に Release の EXE を登録した。
- パスの点とエッジは数千になる（天狗岳の登山道は 2,345 点）ので、`get_node` は既定で鎖ごとの要約にし（627 KB → 39 KB）、
  `path_region` で範囲の点とエッジ、`full_settings` で全部を出す。経路の内部点は数だけ。
- 設定ウィンドウの既定の高さを 500 → 620 にした（遠隔操作の節が入るように。ini に大きさが残っていればそちら）。

検証: Debug ビルド（警告 0）。天狗岳の複製（`build/review-root`）を `--remote-pipe terrain-graph-test` で非表示に起動し、
Python から MCP サーバを stdio で動かして確かめた。範囲外の値・知らないキー・使えない列挙名・無いピン・型違いがそれぞれ
理由付きで失敗し、ノード数・アンドゥの段数・未保存が変わらないこと。ノード 2 個の追加と 3 本の接続（置き換えを含む）が
1 段で入り、評価が落ち着いてエラー 0、Ctrl+Z 1 回で元の数へ戻ること。登山道のパスに折れ線を足して経路を計算し、
カメラを寄せたビューポートの画像で道が描かれていること。設定・メモ・切断・バイパス・位置を 1 回で変えられること。
設定ウィンドウの「遠隔操作」節を `--screenshot-ui` で目視。Release は使う人が起動中のためビルドしていない。

途中で 1 回、`patch.flatten().items()`（一時オブジェクトの items()）を range-for で回してアクセス違反を起こした（10-01 と同じ）。

追記（14:40）: 実際に MCP で海の派生マップ（sea-study）を直したときに見つかった 2 つを直した。
`get_graph` が 155 ノードで 53 KB あり LLM が一度に読めなかったので、既定を短い形（ノードは id・種類・名前・メモの先頭、
リンクは 1 行の配列）にした（約 18 KB。詳しい形は `detail`）。選択・表示だけの `apply_ops` が空のアンドゥの段と未保存を
作っていたので、文書を変える操作が無ければ積まない（返事の `undoStep`）。Debug で確かめた。

残り: 段階 3 の CLI（`--apply`）、段階 2 の地理データの取り込み、未読み込みのアセットの読み込みと割り当て、
マテリアル・ライティングの編集。

## UI の日本語 / English 切り替え — 段階 1（2026-10-15 08:48）

ユーザー依頼「ビューポートだけ英語にしたのをやめ、設定に言語（日本語 / English）を作って各 UI 要素に日本語と英語を割り当てて切り替えたい。英語が自然なものは英語のままでよい」。方針はユーザーと合意済み（呼ぶ場所で対を並べる `ui::Tr`、ログは日本語のまま、既定は日本語、4 段階で進める）。仕様は [design-guide.md](../design/design-guide.md) の「表示言語」。

段階 1（済）:
- 仕組み: `ui/Localization.h`（`ui::Language`、`SetLanguage`、`Tr(ja, en)`、`LocalizedText` と配列版の `Tr`）。`UiStyle.h` から読み込むので UI のファイルはどこでも使える。
- 設定: `io::UiSettings::language`（`settings.json` の `ui.language` = `"ja"` / `"en"`）、設定ウィンドウの「言語」行、`Application::ApplyUiLanguage`（ウィンドウのタイトルも書き直す）。
- **ウィンドウ名の ID を固定**（`"ビューポート###Viewport"` など 16 個）。ドッキング・`HiddenWithAssetBand` は `"###Id"` で引く。ドックスペースを v21 に上げたので、**この版の最初の起動で配置が既定に戻る**。
- 切り替えたもの: メニューバー（ファイル・最近使ったもの・編集・ウィンドウ）、ステータスバーの状態表示、設定・情報ウィンドウ、ビューポート（表示モード、「表示」メニュー、統計、風の凡例、ライトのギズモ、フライの速さ）、共通部品のツールチップ（既定値に戻す、Ctrl + クリック、オン / オフ、絞り込み）。ビューポートは日本語モードでは英語化前の日本語に戻した（解像度・インスタンスは新しく訳した）。
- 開発用: `--language ja|en`（その起動だけ）、`--show-settings`。ヘッドレス（`--screenshot-ui`・カタログ・レポート）は設定によらず日本語。

段階 2（済、2026-10-15 09:14）: サブエージェント 3 本で並行に訳し、ビルドと確認はまとめて行った。
- シーン階層（`DrawSceneHierarchy`）とグラフのタブ名（`###TerrainGraphTab` / `###CloudGraphTab`）。
- アセット（`ApplicationAssetBrowser.cpp` 全体と `ApplicationAssetSaving.cpp` のトースト）。確認ダイアログの名前を固定 ID に（`###AssetRevert` / `###SceneDuplicate` / `###AssetDelete` / `###WorkIblPicker` / `###ReplacementPicker` / `###ExitConfirm` / `###SceneSwitch`）。
- プレビュー設定・ライティング（`ApplicationPreviewPanels.cpp`）、作業用IBL（`ApplicationSkyPanel.cpp`）。選択肢の表は `ui::LocalizedText` に。
- 未保存の項目名（`UnsavedItemNames`）。
- 英語のときのラベル列を 144 に広げた（`kLabelColumnWidthEnglish`）。開発用に `--focus-window <固定ID>` を追加。
- 訳していないもの: ファイルダイアログの題とフィルタ名（ワイド文字列）、`ApplicationUiHelpers.h` の共有の表示（「参照元がありません」「（未指定）」など。段階 3 で）、`io::DuplicateScene` の失敗理由、新規アセットの既定の名前とファイル名（保存データ。ユーザーの判断待ち）。
- 検証: Debug ビルド（警告 0）、CTest 6 件。tengudake を `--focus-window PreviewSettings / Lighting --language ja / en` で撮り、英語でラベルが列に収まること、日本語の見た目が変わっていないことを目視（`data/screenshots/p2-*.png`）。アセットのダイアログ・右クリックメニュー・タイルの種類名（84px の枠に「Layered Material」が収まるか）は未目視。

段階 3（済、2026-10-15 09:41）: サブエージェント 5 本で並行に訳した（ファイルが重ならないように分担。担当をまたぐ表 kRockStyleLabels / kValueSourceLabels / kMaskSourceLabels は先に親が変換）。訳語は共通の用語集でそろえた（design-guide の「表示言語」に載せた）。
- グラフの画面（`ApplicationGraphPanel.cpp`。ノードエディタ、追加メニュー、グループ、DrawNodeProperties）、ノードのプロパティ（`ApplicationLayerPanel.cpp`）、共有のヘルパー（`ApplicationUiHelpers.h`。Draw*Rows、アセットのスロット、選択肢の表）、レイヤーマテリアル・マテリアルの窓、Path / Road Path（ビューポートの操作案内・右クリックメニューを含む）、Road Mesh・境界マテリアル・モデル・テクスチャ・チャンネル・参照ビューア・書き出しの窓。合わせて約 2,000 の対。
- 積雪の節見出し（CollapsingHeader）を `###snowCover0`〜`5` / `###snowLineCurve` に。開閉の状態は一度だけ既定に戻る。インポスターの削除確認を `###DeleteImpostor` に。
- 訳していないもの: ノードの定義（表示名・説明・ピンのラベル。`NodeDefinitions.cpp`。追加メニューの説明やピンのツールチップに出る）、graph / compositor 側で作るエラー文（`BuildRoadBaseline` の `fail`、`ValidateShoulderSection`、`CompileLayerMaterial`、`ExtractPresetLayers`、モデル読み込みの `asset.error`）、新しく置くノードの既定の名前（`DefaultLayerFor` など。保存データ）。
- 検証: Debug ビルド（警告 0）、CTest 6 件。tengudake で Snow Cover / Model Scatter / Path / Surface を `--select-node` で選び、英語でラベルが列に収まること、日本語の見た目が変わっていないことを目視（`data/screenshots/p3-*.png`）。「流量補正」「侵食履歴の影響」の誤訳（どちらも Flow Volume）を直した。ほかのノード（雲・道路・湖など）の英語の画面は未目視。

段階 4（済、2026-10-15 10:32）: サブエージェント 3 本で並行に訳した。
- ノードの定義: `PinDefinition::description` / `NodeDefinition::description` を `ui::LocalizedText` にし（`NodeGraph.h` が `ui/Localization.h` を読む）、説明 128 個を日英の対に。`PinDescription()` は今の言語の方を返す。カタログ（`ProjectIo.cpp`）は `.japanese`。
- ライブラリ側で作る画面に出る文: `RoadMesh` / `RoadMarking` / `RoadPath` / `SurfacePresetGraph` のエラー、`MaterialLibrary` の layerError、`DuplicateScene` の失敗理由、`ModelAsset` の読み込みエラー、`Environment` の空の名前、トーストの「クリックで保存先を開く」。ログにだけ渡る文（インポスターの焼き込み、画像のデコード、`ReadLayerMaterial` など）は訳していない。
- ファイルダイアログ: ワイド文字列版の `ui::Tr(L"…", L"…")` を足し、題とフィルタ名（`FileDialog.cpp` の既定のフィルタを含む）を訳した。GPU のデバイス消失のメッセージボックスも。
- スクリーンショット・書き出しのトースト（`Application.cpp` / `ApplicationFileWork.cpp`）。
- 言語の変数を `std::atomic` に（モデルの読み込みが別スレッドで `ui::Tr` を呼ぶため）。
- 英語でボタンからはみ出す訳を短くした（Recompute Routes、Split Components…、Discard & Return、To Clothoid、Auto Profile、Clone）。
- 検証: Debug ビルド（警告 0）、CTest 6 件。tengudake の Road Mesh / Road Path を英語で撮って目視（`data/screenshots/p4-*.png`）。追加メニューの説明・ピンのツールチップ・ファイルダイアログは未目視（ヘッドレスで開けない）。

段階 5（済、2026-10-15 10:45）: ユーザー指定「ステータスバーの通知と既定の名前も英語に」。
- ログ: `TG_LOG_*` 約 290 か所をすべて `ui::Tr` に（サブエージェント 3 本、src/app・io/compositor/graph・rhi/renderer/core/ui に分担）。ログにだけ渡っていた文（インポスターの焼き込み、画像のデコード、`ReadLayerMaterial`、`ReadScene` の reason、`PinLabels`）も訳した。訳していないのはデバイス消失の記録（device-removed-*.txt の本文）と `--report` の指摘（GraphReadIssue、ApplicationReport の addIssue）。
- 既定の名前（親が直した）: アセットの新規作成（シーン・レイヤーマテリアル・マテリアル・作業用IBL・大気散乱スカイ）、複製の「 コピー」「 のコピー」、「既定の空」、読み込み時の仮の名前（「天球」「マテリアル」）、部品への分離の「 スカイ / 雲 / 地形」、新規の雲 / 地形グラフ、グループの既定の名前（`NodeGroup::name`）。作った時点の言語で付く。
- 検証: Debug ビルド（警告 0）、CTest 6 件。空のシーンを `--language en` で撮り、ステータスバーが英語になることを目視（`data/screenshots/p5-en-empty.png`）。
- **注意**: tengudake と kiso-komagatake を `--screenshot-ui` で開くと DEVICE_HUNG（MaskOpThumbnails の付近）で落ちた。変更前の Release ビルドでも同じ。このとき別に起動中のアプリ（everest）が GPU を 99%・VRAM 40 GB 使っていたので、GPU の取り合いと思われる（09:40 ごろまでは同じシーンで撮れていた）。

検証: Debug ビルド（警告 0）。`--screenshot-ui --show-settings --language ja / en` で tengudake を開き、メニュー・タブ・設定・統計が両方の言語で出ること、ドッキングの配置が保たれることを目視（`data/screenshots/lang-ja.png` / `lang-en.png`）。英語でボタンからはみ出した「Reset to Default Size」は「Reset Size」にした。
**注意（今回の変更とは無関係）**: kiso-komagatake を `--screenshot-ui` で開くと DEVICE_HUNG（0x887A0006、MaskOpThumbnails の付近）で落ちる。変更前の Release ビルド（08:28）でも同じだったので既存の問題。未調査。

## 全体のレビューと手直し（2026-10-09 08:50）

ユーザー依頼「アプリをレビューして、直すべきところは直し、クリーンアップ・リファクタリング・最適化を」。サブシステムごとに 9 本のレビューを並列に走らせ、所見を実コードで確かめてから、8 本の修正を並列に当てた。87 ファイル、+1,500 / −1,840 行。ユーザー向けの変更は [CHANGELOG.md](../../CHANGELOG.md) の「全体のレビューと手直し」に書いた。

直した不具合（主なもの）:
- rhi: 補助フェンスが 1 本しかなく、非同期の評価器が 2 つ以上（ビューポート + Road Path のスロット）走ると、先の仕事が読んでいるテクスチャを解放し得た。`DeletionQueue` / `Device` がフェンスごとに条件を持つ形にした。`ComputeQueue` の作りかけを有効扱いしない、`Allocate` のアライメント検査、Signal 失敗時にキューを止める。
- compositor: `ApplyWindMask` / `ApplyLiquidMask` / `ApplyRoadGradingMask` の状態遷移漏れ、`ReadbackHeight` の COPY_SOURCE 残り、マテリアルのハイトマップと `liquid.paintWater` がマスクのハッシュに入っていなかった、同期評価が多段侵食の後処理待ちの途中結果を表に出していた、`ApplyWaterDistance` の JFA+1 抜け、Scatter の点の上限超えで毎フレーム失敗していた。`PaintMaskStore` が Restore の op を捨てるときにテクスチャを即時解放していた。
- graph: `InsertPathPointOnEdge` の設定の引き継ぎ漏れ、`CompileRoadMeshes` の Mesh Output の重複（Road Mesh 単位にまとめる。**Mask Mesh は鎖の形が同じときだけ合流**し、Road Mesh に直接繋いだ Mask Mesh が路肩なしの足跡になる既存の仕様は維持。最初の修正案がこれを壊して `RoadPathTests` が落ちたので直した）、下地の無い鎖で `layerSources` が空、Scatter の Variation / Scale の splice、NaN のソート。
- io: `value()` の型違いで投げる箇所（手書きグラフの `kind`、`paintResolution`、`lightingMode`、大気の `name`）を `io/JsonRead.h` の型検査付き読み取りへ、`--report` の `json_pointer` が `~` で投げる、ペイント PNG と `settings.json` の非アトミック書き込み、共有アセットの二重書き込み、`flipNormalGreen` が `maps` の無いマテリアルで読まれない、`FindIdenticalAsset` が種類の違うファイル（3 MB の地形）まで読む、`WriteLayer` が全種類のブロックを書く。`ReadScene` / `Expand` の無言の失敗にログを足した。
- renderer: `Resize` の 3 回の GPU 待機を 1 回に、大気の作り直しの遷移だけの `ExecuteImmediate` を畳んだ、`ModelPreview` のパーツごとの文字列キーの PSO 検索を `Render` ごとの表に、`m_yaw` の発散、`_LOD` の桁の検査、雲のループ幅 0 で NaN。
- app: グループがアンドゥのスナップショットに入っていなかった、書き出し名の `%`（printf の書式に渡していた）、ドラッグ中の毎フレーム `RefreshSceneDirty`、目のトグルと大気切替の幽霊アンドゥ、ID の再利用で古くなるキャッシュ、Ctrl+N / O の文字入力中、テクスチャの削除モーダルの ID 不一致、`m_boundaries` のパス付け替えと `ResetProject` での破棄、`Shoulder` の切替位置の毎フレームのソート、風向きの既定値がラジアンのまま。
- shaders: `CompositeWaterPaint` が Surface のアルファ（1 − 水面）を書かず近景マテリアルが水面に重なる、Shape が水面のアルファを消す、`LocalCloudDensity` の 0 除算、`half` という変数名、`CompositeLayer` でパス UV のレイヤーと層付きマテリアルの無駄な評価（丸ごと捨てていた）、`ChannelPreview` の sRGB 往復、`CompositeFlattenBorders` の半テクセルのずれ。
- core / ui: `ImGuiLayer` の初期化失敗時のリーク、SRV の即時解放、`DragQueryFileW` の終端書き込み、2 GB 超の画像、保存ダイアログのフォルダ、`TextureLibrary::FindByPath` の O(n²) の `weakly_canonical`。

削除したもの: 到達不能だった `DrawMaterialLibraryPanel` / `DrawModelLibraryPanel` / `DrawTextureLibraryPanel` と、そこからしか立たなかったテクスチャ / マテリアルの削除の予約（`m_pendingTextureRemove` / `m_pendingMaterialRemove` とその処理）、未使用のアイコン・定数・アクセサ・関数（`ReversePathStrand`、`DeletePresetNode`、`TileSize`、`CurrentMesh`、`ResetCloudHistory` など）。

整理したもの: バッファ生成 3 連 → `CreateBuffer`、ディスクリプタ走査 3 連 → `GpuTexture::ForEachDescriptor`、フェンス待ち 4 連 → `rhi::WaitForFence`、UAV バリアの各所の lambda → `rhi::UavBarrier`、`PipelineCache::GetCompute` のキー文字列の使い回し、`ProjectIo.cpp` の重複した enum 名の表、`JsonRead.h`。

検証: Debug ビルド（警告 0）、CTest 6 件（`NodeGraphTests` に鎖の合流・`layerSources`・辺の分割の引き継ぎのテストを追加）、全シェーダの DXC 単体コンパイル（警告 0）。`--screenshot-ui` で木曽駒ヶ岳とアルブラ峠を開き、デバッグレイヤーのエラー・警告 0（`data/Test/review/ui_kiso.png`, `ui_albura.png`）。保存は、ワークスペースを `build/review-root` へ複製して `--root` で開き `--save-project` → 再読み込み → `--screenshot-ui` で、元と同じ描画（頂点数・インスタンス数が一致）になることを確認。地形ファイルは 1,194,499 → 991,554 バイト。
**未確認**: Release ビルド、`--gpu-validation`（数分かかるので省略。`MaterialThumbnail` の件はコードに Discard の対策が入っているが再現確認はしていない）、水面のアルファ・`FlattenBorders` の半テクセル・`ChannelPreview` の見た目の差、`--report` が既存ファイルの種類違いのブロックを「知らないキー」として並べるようになった件の見え方。

注意点: 検証用にシーンを複製するときは **`data/` の中に置かない**。ワークスペースの走査でアセット ID が重複し、本番のシーンまで開けなくなる（今回 `data/Test/review/` に置いて一度はまった）。`build/review-root` のように外へ置き、`--root` で指す。ジャンクションは走査されないので、テクスチャもコピーする。

レビューで見つけたが今回は手を付けなかった所見（規模が大きい、または設計判断が要る）:
- `Device::ExecuteImmediate` が補助フェンス（非同期の評価）の完了まで待つので、評価中の読み込みが UI を止める。描画キューだけ待つ版に分けるには、既存のテクスチャへ書き込む呼び出し側の競合を全部見る必要がある。
- `MaterialEvaluator.cpp`（6,500 行）の 9 つの単発マスク焼きと定数アップロード・読み戻しの定型を共通化する（`RunMaskDispatch` / `UploadConstants` / `PendingReadback`）。多段侵食の後処理待ちの間、毎フレーム評価を記録し直している。`Flowline` が粒子数ごとにテクスチャを作り直す。`FluvialErosion` が反復ごとに定数を確保する。
- `ApplicationGraphPanel.cpp`（4,000 行）の枠の幾何・ピンの行・雲のプロパティの重複、`GraphEditorState` などへの分割、グラフの配色を `ApplyTheme()` へ集める。
- アセットの一覧のフォルダ木が毎フレーム `directory_iterator` を回す（`Application.h` にキャッシュのメンバを足す）。`CopyMaterialValues` が窓を開いている間毎フレーム深いコピーをする（`MaterialLibrary` に改版番号が要る）。道路の中心線が選択中に 1 フレーム 4 回作られる。
- `ProjectIo.cpp` の書き読みの対（約 900 行）をフィールドの表にする。`ProjectWorkspace::Scan()` がサムネイルごとに全アセットを読む（mtime でのキャッシュ）。ペイントマスクが保存ごとに 2 回書かれて複製される。同じ名前の `.assets` フォルダの衝突。
- シェーダの共通化: カスケード影の PCF が 5 か所、ガウスぼかしが 5 か所、河川と流水の方向の表、IBL の split-sum が 4 か所。`EvaluateLayerMaterial` の 5 回の基底評価。`CompositeThumbnail` の 6 回のボックスフィルタ。
- `ModelAsset` の頂点の重複排除なし、`SkyLibrary` のサムネイルが輝度のつまみで HDR を読み直す、`Environment` ごとに BRDF LUT を焼く、`Atmosphere.h` の `union` による型のすり替え。
- `PrefetchImages` が画像ごとにスレッドを作る、`SplitCaptionLines` の毎フレームの計測、Window のクラスの背景色が `ApplyTheme()` の外。

## 枠どうしの重なりを解く（2026-10-06 10:10）

ユーザー依頼「グループの枠同士が重ならないように並べ直す機能を」。「ノードの重なりを解消」に、枠がある場合の版（`Application::ResolveGraphOverlapsWithGroups`）を足した。枠の中の重なりを解いてから、枠・畳んだグループ・枠の外のノードを箱として `graph::ResolveOverlaps` に掛け、枠は中身ごと動かす。仕様は [design-guide.md](../design/design-guide.md)。

検証: Debug ビルド、CTest 6 件。確かめるために開発用の `--resolve-graph-overlaps <frame>`（そのフレームで「ノードの重なりを解消」を 1 回実行する）を足し、木曽駒ヶ岳のグラフで実行して `--screenshot-ui` で撮影（`data/Test/kiso-komagatake-qa/ui_spread_crop.png`。ImGui のエラー・警告 0）。枠が中身に合わせて縦に伸び、下の枠が押し下げられて、写っている範囲では枠どうしが重なっていないことを確認。シーンのファイルは保存していない（本番のグラフは変えていない）。**未確認**: 画面の下に切れた枠（針葉樹林より下）、アンドゥ、Release ビルド。
既知の制限: 下へずらすだけなので、重なりが多いと縦に長くなる。横に並んだ枠の順は変えない。

## 引いたときのグループの名前（2026-10-06 09:30）

ユーザー依頼「グループにも、ズームアウトしたらタイトルを大きくするように」。`DrawGraphNodeTitles` で、ノードの名前より先にグループの名前を置く（1.25 倍の文字、枠と同じ色の地と縁）。検証: Debug / Release ビルド、CTest 6 件、Debug の `--screenshot-ui` で木曽駒ヶ岳のグラフを撮り、枠の名前が大きく読めることを確認（`data/Test/kiso-komagatake-qa/ui_group_titles_crop.png`）。全体を収めた表示では 12 個のうち 8 個が出て、残り（共通のマスク、ミヤマハンノキ、千畳敷駅、モデルの出力）は、先に置いた名前と重なるので出ていない（ノードの名前と同じ決まり）。

## モデルの欄にサムネイル（2026-10-06 09:10）

ユーザー依頼「Model Scatter のアセットの所に、モデルのサムネールも入れてほしい」。Model Scatter と Model Place で別々に書いてあったモデルのプルダウンを `Application::DrawModelSlotRow` にまとめ、割り当て済みのサムネイル（40 px）と、プルダウンの中のサムネイル付きの行を足した。絵は `AssetThumbnailHandle`（アセットブラウザと同じ）。

検証: Debug ビルド、CTest 6 件。Debug で Model Scatter を選んで起動し、ImGui のエラーと警告が 0 件であることを確認（最初の版は行の高さを SetCursorPos で伸ばして ImGui のエラーになり、直した）。**未確認**: 見た目（撮影ではモデルの行が画面の下に隠れて写らなかった）。プルダウンを開いたときの行の並び、未読み込みのモデルのサムネイル。Release はアプリが起動中でリンクできず未確認。

## プルダウンに未読み込みのアセットを出す（2026-10-06 08:40）

ユーザー依頼「プルダウンに、ロードされていないアセットも表示してほしい。選んだ時点でロードが始まる形で」。調べると、マテリアルとテクスチャは既にその動き（開いた瞬間にディスクを探し、選ぶと読み込む）。モデルと境界マテリアルは、ID の表（`ProjectWorkspace::AssetsWithExtension`。ルートを開いたときと「更新」でしか作り直さない）から並べていたので、アプリを開いたまま外で作ったファイル（今回の HaimatsuMat など）が出なかった。`Application::DropdownFiles` を足し、開いた瞬間にディスクから拡張子で探すように揃えた。

検証: Debug ビルド、CTest 6 件。**未確認**: 実際のプルダウンでの表示（開いたプルダウンは撮影できない）。Release はアプリが起動中でリンクできず未確認。ユーザーが見ていたのがどのプルダウンかは未確認（別のものなら追加で対応する）。

## グループを畳む（2026-10-06 08:00）

ユーザー指摘「グループの中にグループが重なったりして大変。畳める UI が必要」。`NodeGroup::collapsed` を足し、畳んだグループは中のノードを描かずに、外と繋がるピンだけを本物のピンの ID で並べた 1 個のノードとして描く（`DrawCollapsedGraphGroup`）。中身は位置で決める（`GraphGroupMembers`。モデルの位置と、最後に描いたときの大きさ）。隠したノードは、描画・メモ・名前・位置の書き戻し・並べ直しの箱から外す（`m_graphHiddenNodes`）。仕様は [design-guide.md](../design/design-guide.md)。

- 検証: Debug ビルド、CTest 6 件。木曽駒ヶ岳の複製で 7 つの枠を畳んだ状態にして Debug で開き、小さなノード 7 個になって線が繋がったまま描かれることを撮影で確認（`data/Test/kiso-komagatake-qa/ui_collapse_crop.png`。警告・エラー 0）。Release はアプリが起動中でリンクできず未確認。
- **未確認**: ダブルクリックでの切り替え、畳んだノードのドラッグで中身が付いてくること、開いたときの位置、畳んだ状態での並べ直し、アンドゥ。操作を伴うのでアプリで見てもらう必要がある。
- 既知の制限: 枠どうしの重なり自体は直していない（並べ直しは枠を箱として見ていない。畳んだものだけ箱になる）。引いた表示では畳んだノードの名前が読めない。

## グループを整理に追従させる、木曽駒ヶ岳のグループ分け（2026-10-06 07:00）

- ユーザー依頼「kiso-komagatake のノードをグループ分けして」。地形グラフ 188 ノードを 12 の枠へ並べ直した（本流 21、地面の塗り分けのマスク 26、共通のマスク 34、登山道と道の脇 8、千畳敷駅 2、岩屑の石 2、ハイマツ 29、ダケカンバ 20、シラビソ 14、ミヤマハンノキ 18、麓の針葉樹林 10、モデルの出力 4）。持ち主は「その Scatter だけが遡って届くマスク」→ メモの樹種名 → 使い手が全部同じ枠、の順で決めた。ノードの大きさは見積もりで並べたので、枠の中で重なる所がありうる。評価は不変（千畳敷の視点の前後で差は平均 0.01 階調未満、株数 95.2 万のまま、評価レポートは警告 10 件で同じ）。Debug で保存し直して警告・エラー 0。バックアップは `data/Test/kiso-komagatake-before-groups-20261006.zip`。
- ユーザー依頼「グラフを整理したらグループの大きさも追従するように」。`Application::RefitGraphGroups` を足し、整列・並べ直し・重なりの解消でノードを動かす直前に、枠を動かした後の中身へ合わせ直す。仕様は [design-guide.md](../design/design-guide.md)。検証: Debug ビルド、CTest 6 件。**未確認**: 実際の操作（整理の後に枠が合うか、アンドゥで枠も戻るか）。

## ノードのグループ（枠。2026-10-06 06:10）

ユーザー依頼「サブグラフのようなものを作ったほうがよいか」→ 相談の結果、先にグループ（枠）を入れる。サブグラフ（アセットとして再利用できる部品）は次の段で、設計から始める。

- `graph::NodeGroup`（ID・component・名前・位置・内側の大きさ）を `NodeGraph` に持たせた。ID はノードとは別の番号。エディタへは `0x40000000 + ID` で渡し、選択・削除・ダブルクリックでノードと取り違えないようにした。
- 描画は imgui-node-editor のグループノード（`ed::Group`）。位置と大きさは毎フレーム読み戻し、モデルの値が変わったとき（アンドゥ、読み込み）だけエディタへ流し込む。
- 保存の経路 4 つに通した: `WriteGraph` / `ReadGraph`、シーン部品への分割（`SaveSceneComponents`）と結合（`ExpandSceneComponents`）、部品の差し替え（`LoadSharedAsset`）、未保存の判定（`FingerprintScene`）。
- 操作: G と右クリックのメニューで作る、プロパティで名前、Delete で枠だけ消す。仕様は [design-guide.md](../design/design-guide.md)。
- 検証: Debug / Release ビルド、CTest 6 件。木曽駒ヶ岳の複製の地形ファイルにグループを 2 つ書き、Debug で開いて保存し直して、名前・位置・大きさが保たれることを確認（警告・エラー 0）。ユーザーがアプリで動作を確認（「上手くいっています。ちょっと暗い」）。枠の色を明るくした（背景 0.26、縁 0.85）。明るくした後の見え方は未確認。
- 未対応: 畳む、色、入れ子、コピーと貼り付けで枠を運ぶこと。`tools/scene/tgscene.py` は枠を作らない（スクリプトで足したノードは枠の外に出る）。

## ノードの重なりを解消（2026-10-06 05:20）

ユーザー依頼「ノードが重なりまくって見えない。重なりを解消する整理コマンドを」。原因はスクリプトで足したノード（群生・色むら・道の脇など）の位置を計算で置いたこと。`graph::ResolveOverlaps`（重なる箱だけを下へずらす。横は動かさない）を足し、右クリックのメニューの「ノードの重なりを解消」から呼ぶ（`ArrangeGraphLeftToRight(true)`）。仕様は [design-guide.md](../design/design-guide.md)。

検証: Debug ビルド、CTest 6 件（GraphLayoutTests に、重なった箱を離す・横は動かさない・二度目は動かない・固定した箱を避ける、を追加）。Release はアプリが起動中でリンクできず未確認。**未確認**: 実際のグラフでの結果（ノードの大きさはエディタが描いた後でないと取れないので、アプリを操作しないと試せない）。

## アセットのプルダウンの絞り込み（2026-10-06 03:00）

ユーザー依頼「プルダウンからのアセットの選択で、hai と入れたらそれを含むファイル名だけ並ぶように」。`ui::ComboFilterInput` / `ComboFilterPass` / `ComboFilterActive` を足し、マテリアル（`DrawMaterialSlotRow`）、テクスチャ（`DrawTextureCombo`）、未読み込みの候補（`DrawUnloadedAssetChoices`）、Model Scatter / Model Place のモデル、境界マテリアルの 5 か所に入れた。仕様は [design-guide.md](../design/design-guide.md)。

検証: Debug / Release ビルド、CTest 6 件。**未確認**: 実際の操作（開いたプルダウンは撮影できない）。開いた瞬間に欄へフォーカスが入るか、打ちながら一覧が絞られるか、絞った項目をクリックで選べるかを見てもらう必要がある。

## ハイマツの茂みのモデル HaimatsuMat（2026-10-06 02:10）

ユーザー指摘「ハイマツがスカスカに見える。実際は集まって一つの植物のように見える」「アセットそのものに隙間があるかもしれない」。既存の Haimatsu は幹と枝に沿って房を並べた骨組みで、上から見ると枝の間が空いていた（インポスターの枠で葉と枝が占めるのは 1 割前後）。配置で補う（塊の中は隙間なく置く、群生の子を 6 つ）のは試したが、細い枝が重なるだけで茂みにならなかった。

- **別のアセットとして追加**（ユーザー判断「前のモデルも良かったので残す。新しいほうは遠景モデルとして見栄えが良い」）。`tools/blender/make_haimatsu_mat.py` → `data/Models/Vegetation/HaimatsuMat/`（3 変種、LOD0 で 1.2〜1.6 万三角形、インポスター焼き済み）。`make_haimatsu.py` と既存のモデルは変えていない。作り分けの要点は [vegetation-assets.md](../design/vegetation-assets.md)。
- 途中で直したもの: 芯が房より上に出てのっぺりした塊になった（芯を沈めた）、遠くが青灰色に白けた（ラフネス 0.6 → 0.9）、色が青い（ユーザー指摘と参考写真で黄緑へ）。
- 検証: 木曽駒ヶ岳の確認用シーンの**複製**（`data/Test/*/dbg_hai_*.tgscene`）でハイマツを HaimatsuMat に差し替え、間隔 2 m（ユーザーが試して決めた値）、塊のマスクあり・群生の子なしで撮影（`h6_*.png`。警告・エラー 0）。山頂の視点で 10.7 ms。
- **本番のシーンへ適用（2026-10-06 02:40）**: ハイマツの Model Scatter を HaimatsuMat の 3 変種へ、間隔 2 m、群生の子なし、塊の外は空・塊の中は隙間なく（Mask Levels を 1 つ追加）。株数 106.8 万（うちハイマツ 90.1 万）、森 6.7 ms、千畳敷 9.0 ms、遠景 13.8 ms、山頂 10.5 ms。評価レポートはエラー 0、警告 10 件（作業前と同じ）。Debug で保存し直して警告・エラー 0、その後に 5 視点を撮影（`r8_*.png`。警告・エラー 0）。バックアップは `data/Test/kiso-komagatake-before-haimatsu-mat-20261006.zip`。複製のシーン（`dbg_*`）は消した。
- **色むら（2026-10-06 03:30）**: HaimatsuMat の針葉のマテリアルには色むらの設定が無かった（生成スクリプトは書かない。前の Haimatsu には手で入れてあった）。`MI_HaimatsuMat_Needles.tgmat` に追加: 値 0 の端は色相 +6°・彩度 0.95・明度 0.72、値 1 の端は色相 −22°（黄緑寄り）・彩度 1.15・明度 1.35、株ごとの乱数 0.22。Scatter の Variation には既存の色むらのマスク（約 400 m のまとまり）が繋がっている。極端な値で効くことを確かめてから上の値にし、インポスターを焼き直して撮影（`r10_*.png`）。効き方は控えめ。作り直すとマテリアルは上書きされないので設定は残るが、新しい場所へ作るときは入れ直すこと。
- **細かいむら（2026-10-06 04:00）**: ユーザー指摘「色むらを細かく」「塊は大きくてもよいが、細かいノイズが足りない」。塊のノイズを周波数 60・オクターブ 2 から周波数 28・オクターブ 6 へ（大きな形は約 141 m、数 m の細かさまで重ねて縁が入り組む）。色むらはハイマツ専用のマスクを足した（周波数 40・オクターブ 5 → Mask Levels 0.32〜0.68。ほかの樹種は数百 m のむらのまま）。撮影は `r11_*.png`。塊が広がって斜面の大半を覆うようになり、砂礫は稜線と沢筋に残った（写真に近づいた）。バックアップは `data/Test/kiso-komagatake-before-haimatsu-noise-20261006.zip`。
- **量と砂礫（2026-10-06 04:40）**: ユーザー指摘「全体量が多い」「山頂も土ではなく砂礫に。地形をボコボコにしない。道の脇に置くのも良い」。(1) ハイマツの塊を縮めた（黒点 0.49・白点 0.55）。(2) 11° より緩い所（カールの底、平らな尾根）と道の脇にはハイマツを置かない（Mask Slope と、登山道の足跡を広げた帯）。(3) 稜線の砂礫（Scoria）を戻した。色だけを塗り、起伏の強さ 0・1 周 60 m。**このレイヤーはアプリで「有効」を切ってあった**（前回のバイパスは二重だった。バイパスを外しただけでは出ず、複製との画素の比較で気づいた）。(4) 道の脇の砂礫の Surface（Trail Gravel）を Road の手前に足した（登山道の足跡をぼかして広げた帯 × むら）。撮影は `r13_*.png`、Debug で保存し直して警告・エラー 0。バックアップは `data/Test/kiso-komagatake-before-gravel-20261006.zip`。
- 残り: カールの底はまだハイマツが広い（傾斜が 19° を超える所が多く、傾斜だけでは除けない）。手前の尾根の岩の凹凸（岩と土の Surface の起伏）は変えていない。
- 参考写真（ユーザー提供。斜面のほぼ全面をハイマツが覆い、砂礫は尾根筋と登山道沿い）と比べると、色はまだ暗く、砂礫が多すぎ、塊の境目が地形に沿っていない。
- 未確認: 近景での見え方（株ごとの丸い塊が並んで見える）、LOD の切り替え、Debug での警告。

## Scatter の群生（親の点の周りに子を置く。2026-10-06 00:10）

ユーザー判断「マスクだけでは限界。Scatter に機能を足すほうが良い」。`ScatterSettings` に `clusterCount` / `clusterRadiusMeters` / `clusterScale` を足し、点を作るパス（`CompositeScatter.hlsl` の `CsPoints`）で、マスごとに親 1 + 子 N の点を作る。点の番号は「マス × （1 + 子の数）」。子の大きさは点の直径と属性の w に書き、`InstanceCulling.hlsl` / `ModelPreview.hlsl` が倍率に掛ける。形のパス（地面の形と Mask 出力）は変えていない。仕様は [nodes.md](../reference/nodes.md) の Scatter。

- 検証: Debug ビルド、CTest 6 件。木曽駒ヶ岳の確認用シーンの**複製**に群生の設定を入れ、Debug で撮影（`data/Test/kiso-komagatake-qa/c1_dbg_cluster.png`）。森の視点で、3〜6 本ずつ固まった木立ちと隙間になることを確認。警告・エラー 0。
- **本番のシーンへ適用（2026-10-06 00:40）**: ダケカンバ 間隔 9 m・子 4・広がり 2.5 m、シラビソ 間隔 7 m・子 5・広がり 4 m、麓の針葉樹 間隔 9 m・子 4・広がり 4.5 m、ミヤマハンノキ 間隔 6 m・子 4・広がり 2.2 m（ハイマツは群落なので入れていない）。Release をビルドし直して計測: 株数 48.4 万、森 6.1 ms、千畳敷 7.8 ms、遠景 12.3 ms、山頂 9.1 ms。評価レポートはエラー 0、警告 10 件（作業前と同じ）。森・千畳敷・山頂・駅の正面と遠景を撮影（`r7_*.png`。警告・エラー 0）。森の視点で、数本ずつ固まった木立ちと隙間になった。
- **Scoria の Surface をバイパスにした**（ユーザー判断「消したらすっきりして良い。マスクが大まかで、凹凸が一様に掛かっていた」。アプリでの操作が保存されていなかったので、ファイルにも反映した。ノードは残してある）。
- 見た目の評価: 群生にはなったが、森林限界の近くは全体にまばら。駅の周りはハイマツが薄く、地面のなだらかな起伏（土と草の Surface の 1 周 369 m）が目立つ。参考写真との見比べはしていない。
- バックアップは `data/Test/kiso-komagatake-before-cluster-20261006.zip`。
- **未確認**: プロパティの「群生」の節の見た目、Debug での保存と読み直し、影とインポスターでの子の大きさ。

## 木曽駒ヶ岳の植生に木立ちのむら（群生）を足す（2026-10-05 23:20）

ユーザー依頼「群生のような分布はつくれますか。群生感が足りない」。樹種ごとの分布のマスクには 150〜220 m の大きなむらが 1 段あるだけで、その中は均等だった。樹種ごとに 60 m 前後のむら（Mask Noise → Mask Levels）を足し、分布（Mask Blend 乗算）と、シラビソ・ダケカンバ・ハイマツでは Scale にも掛けた。値と手順は [scene-authoring.md](../design/scene-authoring.md) の 5.3。アプリのコードは変えていない。

- 1 回目は黒点と白点の幅が広く（0.2 前後）、塊にならず全体が薄くなっただけだった。幅を 0.08 に狭めて境目をはっきりさせた。周波数とオフセットが設定範囲（64 まで）を超えていたのも直した。
- 株数は 79.9 万 → 49.2 万（隙間のぶん減った。間隔は詰めてある）。描画は森 6.4 ms、遠景 12.1 ms。評価レポートはエラー 0、警告 10 件（作業前と同じ）。
- 検証: Release で森・千畳敷・山頂・駅の正面を撮って前後を見比べた（`r3_*` / `r4_*` → `r6_*`）。**見た目の評価**: 森の視点では数十 m の木立ちと隙間が見えるようになったが、効き方は控えめで、全体としては前よりまばらに見える。ハイマツ帯は地面の見える斑になった。参考写真との見比べはしていない。
- **限界**: 作れる塊は 60 m 前後より大きいものだけ。数本が寄り添うような小さな群生（5〜20 m）は、Scatter が 1 マスに 1 本しか置けないので作れない。必要なら Scatter に「親の点の周りに子を数本置く」置き方を足す。
- バックアップは `data/Test/kiso-komagatake-before-clumps-20261005.zip`。

## モデルのサムネイルをプレビューの視点から分ける（2026-10-05 22:55）

ユーザー依頼「回転をリアルタイムにサムネールへ反映しなくてよい」。読み込み済みのモデルは、プレビュー用の画像 1 枚をウィンドウと一覧の両方に出していたので、回すとサムネイルも回っていた（ファイルへの書き込みは元から無い）。`ModelPreview` にサムネイル用の画像（`m_thumbnail`）を足し、`Render(..., thumbnail = true)` で既定の視点（Reset + 全体を収める）から描く。メッシュと深度は共有し、増えるのは 512² の画像 1 枚。`RenderModelPreviews` はサムネイルを 1 回だけ描き（`m_renderedModelThumbnails`）、プレビューのウィンドウに出している間だけ操作中の視点で毎フレーム描く。一覧は `ThumbnailHandle` を読む。

検証: Debug ビルド、CTest 6 件、Debug で `--preview-model` を付けて起動し、プレビューが今までどおり描けること・警告とエラーが 0 件であることを確認。**未確認**: 回した後に一覧のサムネイルが変わらないこと（操作を伴うので撮影では確かめられない）、Release ビルド（アプリが起動中）。

## モデルのサムネイルの背景を透明に（2026-10-05 22:35）

ユーザー依頼「メッシュのサムネールの背景を透過させられますか」。`ModelPreview` の描画先の消去色のアルファを 0 にした（モデルの画素はシェーダが 1 を書く）。同じ画像を使うモデルプレビューのウィンドウは、下に `ImGuiCol_FrameBg` の地を敷く。保存するサムネイルの版をモデルだけ上げた（`thumbnail-model-v2`）ので、前の画像は「古いもの」として出て、クリックか「更新」で作り直る。

検証: Debug ビルド、CTest 6 件（Release はアプリが起動中でリンクできず未確認）。`--screenshot-ui` でモデルプレビューを開き、画像の背景が透けて下の地が見えることを目視（`data/Test/senjojiki-qa/ui_model_thumb.png`）。**未確認**: アセットの一覧のサムネイルそのもの（撮影ではフォルダを移動できない）、保存して読み直したサムネイル、葉のカード（アルファ抜き）のモデルの縁の見え方。

## グラフのパネルの余白をなくす（2026-10-05 22:20）

ユーザー依頼「グラフウインドウのパディングを消して、ノードエディタとプロパティをラインを隔てて繋がった感じの UI に」。パネルの WindowPadding を 0 にし、境界を余白なしの線（`ui::FlushSplitter` を追加）に替え、プロパティの区画の内側で元の余白を取る。仕様は [design-guide.md](../design/design-guide.md) の「余白なしで、線で区切って繋げる」。

検証: Debug / Release ビルド、CTest 6 件、`--screenshot-ui`（Debug）で上下に割った配置（既定の右カラム）を目視（`data/Test/senjojiki-qa/ui_graph_flush.png`。キャンバスが左右の端とタブの下まで届き、線の下にプロパティが元の余白で並ぶ）。**未確認**: 左右に割った配置（下の帯へ置いたとき。撮影ではドックの配置を変えられない）、境界を掴んで動かす操作。

## ピンのツールチップ（2026-10-05 22:05）

ユーザー依頼「ツールチップをピンの上にも表示できますか」。`PinDefinition` に `description` を足し、ノードビューでピンに 0.35 秒載せるとツールチップを出す（名前・型・入出力、説明、入力の接続先。出力は「クリックでビューポートに出す」）。説明は定義テーブル（`NodeDefinitions.cpp`）に書き、`graph::PinDescription` が向きごとの順番で引く。描くのはメモのツールチップと同じく `ed::End` の後。

- 説明を書いたのは 20 のピン構成（合成・Sea・Surface・加工・マスク・積雪・堆積・崩落・河川・水滴侵食・散布・Mask Path / Area・Mask Mesh・Grading・Output・Model Scatter / Place / Merge / Output）。道路・雲・風・湖・Snow Cover・Fluvial Erosion などは未記入で、名前と型と接続だけが出る。
- 検証: Debug ビルド、CTest 6 件（説明を向きと順番で引くこと、増えた入力は説明なしを追加）。Release はアプリが起動中でリンクできず未確認。**未確認**: 実際にカーソルを載せたときの表示（自動では操作できない）。待ち時間 0.35 秒が合っているか、リンクを引くときに邪魔にならないかも見てもらう必要がある。

## 散布の「サイズ」の文言の統一（2026-10-05 21:50）

ユーザー指摘「Size が間隔なのかアセットのスケールなのか分からない。最小サイズ・最大サイズは直径と言うほうが分かりやすい。Size の 0 が 0.4 倍というのもどこにも書いていない」。表示名だけを変えた（保存名・識別子・挙動はそのまま）。

- Scatter / Crumbling の「最小サイズ」「最大サイズ」→「最小の直径」「最大の直径」。Model Scatter の「ポイントの大きさ」→「点の直径に合わせる」。
- Scatter の入力 Size → **Scale**、Model Scatter の「Size が 0 の倍率」→「**Scale マスクの最小倍率**」。
- Scatter と Model Scatter の両方に「Scale マスク」の行を足し、今の効き方（黒 0.40 倍 → 白 等倍 / 未接続 / 使わない）を出す。Scatter 側は、点を受ける Model Scatter の値を引いて出す。
- 木曽駒ヶ岳のノードのメモも新しい言い方へ直した。
- 検証: Debug / Release ビルド、CTest 6 件。`--screenshot-ui` で Model Scatter と Scatter のプロパティの上半分（「点の直径に合わせる」まで）を目視。**未確認**: その下の行（「Scale マスクの最小倍率」「Scale マスク」「最小の直径」「最大の直径」）は画面の外で、撮影では見えなかった。
- **決めていないこと**: マスクが縮めるのはモデルの倍率だけで、Scatter の直径（地面の形と Mask 出力）は変わらない。マスクで直径そのものを縮める形へ作り直すかはユーザーの返事待ち。

## Output ノードの選択でプレビューを出力へ戻す（2026-10-05 21:35）

ユーザー依頼「Output ノードを選択したら描画を切り替える。出力ピンが無いので選択時でよい」。グラフパネルの選択の更新で、選択が Output（地形グラフの出力。`NodeKind::Output`）1 つへ変わった瞬間に `SetPreviewGraphNode(0)` を呼ぶ。毎フレームではなく選び替えたときだけなので、Output を選んだまま別のピンを押したプレビューは奪わない。Model Output / Mesh Output / Cloud Output は表示フラグの出口で、プレビューの切り替えとは別なので対象外。

検証: Debug / Release ビルド、CTest 6 件。**未確認**: 実際のクリック操作（自動では操作できない）。

## メモの欄を文字の高さに合わせる（2026-10-05 21:25）

ユーザー依頼「プロパティのメモを、スクロールしなくて済むようにテキストの縦幅に合わせて」。`ui::PropertyTextMultiline` の高さを、折り返した後の文字の高さから決めるようにした（`lines` は最低の行数になった）。入力中の文字列は ImGui が内部で持つので、描いた後に測った高さを ImGui の状態の置き場に覚え、次のフレームで使う。折り返す幅は欄の内側より少し狭く見積もる（測り方の差で 1 行足りず、スクロールバーが出るのを避ける）。呼び出しはノードのメモだけ。

検証: Debug ビルド、`--screenshot-ui` で 5 行に折り返す長いメモ（千畳敷駅の Model Place）が欄に全部収まり、欄の中にスクロールバーが出ないことを確認（`data/Test/senjojiki-qa/ui_note.png`。同じ画像で Model Place のプロパティの上半分も初めて確認できた）。**未確認**: 入力しながら行が増減するときの伸び縮み、Release ビルド（アプリが起動中で実行ファイルを書き換えられなかった）。

## 株の大きさの勾配と、木曽駒ヶ岳の岩の大きさ（2026-10-05 21:15）

ユーザー依頼「分布のグラデーションはあったほうが良い。岩の塊の大きさも修正してほしい」。

- **機能**: Scatter の Size 入力（Mask）と、Model Scatter の「Size が 0 の倍率」（`sizeAtZero`）。点の属性の z に大きさを書き（`CompositeScatter.hlsl`）、カリングと描画の両方で倍率に掛ける（`InstanceCulling.hlsl` / `ModelPreview.hlsl`。定数は `CullConstants` を 256 B へ、描画側は `variationLow.w` を使う）。仕様は [nodes.md](../reference/nodes.md)。
- **木曽駒ヶ岳**: シラビソ・ダケカンバ・ハイマツに Mask Height を足して Size へ繋いだ（値は [scene-authoring.md](../design/scene-authoring.md) の 5.3）。
- **岩の塊の正体**: 侵食でも Crumbling でもなく、岩の Surface を 1 周 662 m で貼っていたこと（素材の石が 30 m 級になる）。Fluvial Erosion と Sediment を外した複製では変わらず、1 周の長さを変えた複製で塊が縮むことで確かめた。110 m にし、凹凸が尖るので起伏の強さを 0.02 → 0.01 にした。土に覆われる範囲が増え、岩が出るのはカールの壁と沢筋になった。
- **石のモデル**: Crumbling の岩屑を 10〜15 m → 2〜6 m。ハイマツの地面の盛り上げを 3 m → 1 m。
- **検証**: Debug / Release ビルド、CTest 6 件（Scatter の入力に Size が付くこと、繋ぐと大きさのマスクを読むことを追加）。Release で森・千畳敷・山頂・駅の正面と遠景を撮って前後を見比べた（`r1_*` → `r4_*`。警告・エラー 0）。評価レポートはエラー 0、警告 10 件（作業前と同じ）。株数 79.9 万、千畳敷 8.2 ms、遠景 12.9 ms。Debug で保存し直し、Size の接続と倍率が保たれることを確認（その後に変えたのは岩の 1 周の長さと起伏の強さの数値だけ）。バックアップは `data/Test/kiso-komagatake-before-size-gradient-20261005.zip`。
- **未確認・残り**: 「Size が 0 の倍率」のプロパティ行を画面で見ていない。参考写真との見比べはしていない。土・草の Surface は 1 周 369 m のままで、近くで見ると 10 m 級のなだらかな起伏が残る。稜線の近景は凹凸が細かく尖って見える所がある（合成の解像度の限界。近景マテリアルの対象）。

## 木曽駒ヶ岳の植生を実寸へ（2026-10-05 21:05）

ユーザー依頼「実寸の建物が入ったので、植生もリアルな大きさと配置に」。負荷を抑えるために株を大きく・間隔を広くしていたのを、モデルの実寸に近い倍率へ戻し、そのぶん間隔を詰めた。標高帯やマスク（どこに生えるか）は変えていない。

| 樹種 | 倍率（前 → 後） | 間隔（前 → 後） | 株数（前 → 後） |
| --- | --- | --- | --- |
| ハイマツ | 1.5〜2.0 → 0.8〜1.25 | 3 m → 2.4 m | 29.6 万 → 46.3 万 |
| 針葉樹林（シラビソ） | 1.0〜1.5 → 0.85〜1.2 | 6 m → 4 m | 8.8 万 → 19.7 万 |
| ミヤマハンノキ | 1.0〜1.5 → 0.9〜1.2 | 4 m → 3.2 m | 2.7 万 → 4.3 万 |
| 麓の針葉樹林（オオシラビソで代用） | 1.0〜1.5 → 1.0〜1.4 | 8 m → 5.5 m | 1.3 万 → 2.7 万 |
| ダケカンバ | 1.0〜1.5 → 0.85〜1.25 | 7 m → 5.5 m | 1.3 万 → 2.1 万 |

- 合計 44.0 万 → 75.4 万株（1.7 倍）。描画時間（Release、2880 x 1584、300 フレームの平均）は、森 7.7 → 9.1 ms、千畳敷 8.7 → 8.9 ms、遠景 11.9 → 13.0 ms、山頂 10.6 → 10.4 ms。**株数を 1.7 倍にしても 1 ms 前後しか増えなかった。**
- 検証: Release で森・千畳敷・山頂・駅の正面と遠景を前後で撮って見比べた（`data/Test/kiso-komagatake-qa/r0_*.png` / `r1_*.png`、`data/Test/senjojiki-qa/r0_*.png` / `r1_*.png`。警告・エラー 0）。評価レポートはエラー 0、警告 10 件は作業前と同じ。作業前のバックアップは `data/Test/kiso-komagatake-before-real-size-20261005.zip`。
- **残り**: 森林限界へ向かって木が低くなる変化は付けられない（倍率は Model Scatter ごとに一様）。地形の岩の起伏（20〜40 m の塊）と合成テクスチャの粗さ（1 テクセル約 1.9 m）は、実寸の建物・植生と並ぶと大きく見える。参考写真との見比べはしていない。

## Model Place と Grading、木曽駒ヶ岳の整理（2026-10-05 20:41）

ユーザー依頼「ユニークなモデルを置くノードが必要。Grading に名前を変える。新しくノードを作り、kiso-komagatake も整理してほしい」。方針と残りは [plan.md](plan.md) の「ユニークなモデルの配置」、仕様は [nodes.md](../reference/nodes.md)。

- **Model Place**（NodeKind 61、保存名 `modelPlace`）。入力なし、出力は Instances と Pad（Mesh）。配置は地形の UV・標高・方位・倍率のリスト。`NodeGraph::CompileModelPlaces` が Model Output へ届くものと Pad の読み手（Mask Mesh / Grading）を集める。
- **描画**は Model Scatter のインスタンス描画に乗せた。点を CPU で組んで 1024 x 2 のテクスチャへ上げ（`Application::PrepareModelPlaces`）、シェーダは `usePointSize == 2` のとき点の向きと倍率をそのまま使う（`ModelPreview.hlsl` / `InstanceCulling.hlsl`）。
- **敷地**は `MeshFootprintStore` に読み手の ID で置く（`UpdateModelPlacePads`。道路の足跡と同じ置き場）。評価器とシェーダは変えていない。
- **Road Grading → Grading**。表示名・既定の名前・説明だけ。保存名と識別子はそのまま。
- **木曽駒ヶ岳**: `tools/scene/place_senjojiki.py` を書き直して実行。千畳敷駅のノードが 13 → 9（Scatter の固定シード・1 点用の Path と Mask Area・敷地の Path と Mask Area・Height Levels・Model Scatter の 7 個を、Model Place・Grading・Mask Mesh の 3 個へ）。植生から敷地を引く Mask Blend 5 個と Model Output はそのまま。作業前のバックアップは `data/Test/kiso-komagatake-before-model-place-20261005.zip`。
- **見た目の違い**: 建物の位置・向き・高さは前と同じ（位置は 5 cm 以内）。敷地の縁は「12 m のぼかし」から「平らな幅 2 m + 切土 1:1 / 盛土 1:1.5 の法面」に変わった。急斜面で盛土が長く伸びたので、法面の長さを 12 m で止めてある（その先は段）。
- **検証**: Debug / Release ビルド、CTest 6 件（NodeGraphTests に Model Place の接続とコンパイルを追加）。Release で正面・背面・遠景を撮り、前の版（`data/Test/senjojiki-qa/v5_*.png`）と並べて確認（`v7_*.png`。ログの警告・エラー 0）。Debug で開いて保存し直し、Model Place・Grading・Mask Mesh の設定が保たれることを確認（警告・エラー 0）。
- **途中で直した不具合**: 終了時に点のテクスチャを解放しておらず、終了でアクセス違反になっていた（`Application` の後片付けに追加）。
- **未確認**: Model Place のプロパティ画面（`--select-node` で選べず、撮影できなかった）。「配置を追加」「注視点へ」「地形の高さへ」のボタン、モデルの選び直し、複数の配置、倍率と方位を変えたときの敷地の向き。アンドゥ、ノードのコピーと貼り付け。

## フォルダのドラッグ移動（2026-10-05 20:16）

ユーザー依頼「フォルダをドラッグして他のフォルダに移動する処理。リンクなども切れないように」。

- `io::MoveAssetFolder` を追加。中身ごと 1 回の改名で動かし、ID の参照は再スキャンで追従。ID を持たない参照（旧形式の素のパス、ID が空の参照）はルート内の文書を走査し、指す先が変わるものだけ移動後に書き換える。保存済みサムネイル（`io::CarryAssetThumbnail`）と ID の無い旧シーンのサムネイルも引き継ぐ。フォルダの改名（`io::RenameAsset`）も同じ `RelocateFolder` を通す。
- 拒否するもの: 自分自身の中、同名のフォルダ、ルート、ドットで始まる内部フォルダ、ルートの外、本体のあるペイントデータのフォルダ（`<名前>.assets`）。
- アセットブラウザ: 格子のフォルダと左のフォルダ階層の行をドラッグ元にした（複数選択にフォルダを含められる）。`RelinkAssetPaths` で、フォルダごと動いたシーンの履歴、部品プレビューのパス、参照ビューアの中心を付け替える。
- 検証: Debug ビルド、CTest 6 件（HistoryThumbnailTests にフォルダ移動を追加: 中身と .meta、ID の参照、内→外・外→内の相対パス、ルート相対、ID が空の参照、サムネイルの引き継ぎ、開き直し後の解決、拒否の各条件）。`--screenshot-ui` で起動とアセットブラウザの表示を確認（`data/Test/folder-move-qa/ui.png`）。**未確認**: 実際のドラッグ操作（自動では操作できない）、シーンを開いたままそのフォルダを動かす操作、Release ビルド。
- 制限: 書き換えの途中で文書の書き込みに失敗した場合、移動は戻さずエラーを出す。ルートの外の文書からの参照は追えない。

設計は [project-workspace.md](../design/project-workspace.md)。

## 木曽駒ヶ岳に千畳敷駅を配置（2026-10-05 19:35）

ユーザー依頼で、千畳敷駅と一体のホテル外観を Blender で作り、既存シーンへ配置した。公開資料からの推定寸法で進める了承あり。

- OpenStreetMap の建物外周を m へ換算し、屋根・窓・テラス・庇などは写真から近似。`data/Models/Senjojiki/` に blend / FBX / tgmodel / tgmat、2 段階の LOD。
- `tools/blender/make_senjojiki.py` と `tools/scene/place_senjojiki.py` で再生成可能。既存の Scatter と Mask Area で 1 棟だけ置き、敷地を局所的に均して植生を除く。
- **標高の制約**: 公称 2,612 m と、同じ緯度経度の加工後の地形約 2,636 m に差がある。床はシーンに合わせて 2,637 m。実測通りの再現ではない。
- Release で正面・背面・遠景を確認（`data/Test/senjojiki-qa/v5_*.png`、ログの警告・エラー 0）。Debug 評価レポートはエラー 0・駅 1 棟。設定範囲の警告 10 件は作業前と同一。
- Debug 保存と Release 再読込も完了（`final_front.png`、ログの警告・エラー 0）。雲の部品は保存時に ID が再採番されたが設定は同一。空・カメラは維持。
- 元の地形ノード 147 個の設定と UID を維持。作業前のバックアップは `data/Test/kiso-komagatake-before-station-20261005.zip`。

出典・推定寸法・配置の仕組み・未再現部分は [千畳敷駅モデル](../reference/senjojiki-model.md)。

## 木曽駒ヶ岳のシーン（2026-10-05 19:07）

ユーザー依頼「scenes/kiso-komagatake を新しく作った。木曽駒ヶ岳の地形に沿ってノードネットワークを作り直してほしい」。ユーザーが用意したのは、ハイトマップ（1024²）、登山道の GeoJSON、空木岳の複製のグラフ（最初の骨組み）。[scene-authoring.md](../design/scene-authoring.md) の手順で組み直した。参考写真は無い。

- **実寸**: 一辺 3,960 m、標高 1,665〜2,941 m（山頂 2,956 m。DEM では 2,941 m）、中心 35.7822, 137.8125。GeoJSON との標高差は中央値 0.7 m で位置は合っている。
- **複製元は赤岳**（標高の幅と、針葉樹林 → ダケカンバ → ハイマツの並びが一番近い）。グラフ・モデルを赤岳から移し、uid・名前・ハイトマップ・実寸は元のまま。
- **標高帯**（実際の標高。森林限界は約 2,520 m とした）: 麓の暗い針葉樹林（コメツガ・トウヒ。オオシラビソで代用）〜2,050、針葉樹林（シラビソ）〜2,520、ダケカンバ 2,150〜2,580（沢 〜2,680）、ミヤマハンノキ 2,450〜、ハイマツ 2,520〜（尾根 2,430〜）、ササの林床 〜2,200、草は 2,780 まで（カールの底の草原を残す）、稜線の白い砂礫 2,650〜。赤岳にあったカラマツの植林は無いので、その枠を麓の針葉樹林に当てた。
- **マテリアル**: 八ヶ岳の赤茶をやめ、中央アルプスの花崗岩に。岩は `MI_Rock` を複製した `MI_Rock_kiso`（明るい灰色。色味 0.74、彩度 0.35）、土は `MI_Mud`、砂礫は `Beach Gravel`（空木岳と同じ白いザレ）。
- **土の被り**: 赤岳の値（土が少なく岩が多い）のままだと稜線一面がごつごつした岩になったので、空木岳の値（量 2.34、細かさ 8、動く勾配 30°）へ戻した。岩が出るのはカールの壁や岩峰などの急な所。
- **雪**: 空の日付が 9 月 21 日なので雪は無しにした（降雪線を山頂より上へ）。
- **登山道**: GeoJSON の 52 本から Path を引き直した（点 773）。自動車道路は範囲にほぼ無いので引いていない。
- 空と雲はユーザーが作ったファイルのまま（触っていない）。

検証: Release で `data/Test/kiso-komagatake-qa/` の 5 視点（遠景・真上・千畳敷カール・山頂・森林）を撮影。`v1_*.png` が最初、`v2_*.png` が岩の色と土の被りを直した後（並べたものは `v12_sheet.png`）。地形全体に植生が乗り、山頂の稜線はハイマツと草に岩と砂礫が点在、麓は針葉樹林になった。Debug で開いて保存し直し、警告・エラー 0 件、登山道の点が保たれていることを確認。**参考写真が無いので、実際の景色との見比べはしていない。季節（初秋・雪なし）は空の日付からの仮定。森林の近景（樹種の混ざり方）と真上の構図は `v1` のまま見直していない。**

残り:

- 写真をもらって、森林限界の高さ、ハイマツと砂礫の割合、岩の色を合わせる。
- 千畳敷カールの底の草原（お花畑）や、宝剣岳の岩峰の見え方は個別には作っていない。
- ロープウェイの駅・ホテルなどの建物は無い。
- バックアップ: `data/Test/kiso-komagatake-backup-20261005.zip`（組み直す前の、空木岳の複製のグラフ）。

## ビューポートのホイールを、カーソルの下の点へのズームに（2026-10-05 16:37）

ユーザー依頼「Google マップのようにカーソル位置でズームイン・アウトできるように（そこがフォーカス位置にもなる）」。相談で、注視点は「その点と同じ奥行き」へ移す案にし、地形に当たらないときは高さ 0 の平面を対象にした（ユーザー案）。

- `Camera::ZoomAbout(点, 量)`: 点を中心に目までの距離を伸び縮みさせ、向きは保つ。注視点は視線上で点と同じ奥行きへ。点が目の後ろなら `Zoom`。
- `Application::PickZoomPoint`: 地形（`PickTerrainUv`）→ 高さ 0 の水平面 → 無し、の順。
- `ApplicationViewport.cpp` のホイールの処理を差し替えた。
- 仕様は [design-guide.md](../design/design-guide.md) の「ビューポートのホイール」。

検証: Debug ビルド（警告 0）、CTest 6 件。`ShadowCascadeTests.cpp` にテストを足した（カーソルの下の点が寄っても画面上で動かない、向きが変わらない、注視点がその点の奥行きへ移る、同じだけ戻すと元に戻る、目の後ろの点は注視点へ寄る）。**実際のホイール操作（地形の上、地形の外、空）、寄ったあとの回転の中心とピントの感触は、起動引数で再現できないので未確認。Release ビルドは未実施。**

## アセットのサムネイル: 古いものは作り直さず出す（2026-10-05 08:45）

ユーザー依頼「アセットウィンドウでフォルダを開いたらマテリアルのロードが始まって止まる。サムネイルだけ取得して表示し、クリックしたらロードするように」。相談のうえ「無ければ作る、古ければ古いものを出してクリックで作り直す」にした。

- **調べたこと**: 保存済みのサムネイル（128 px）を読む仕組みは既にあった。止まるのは、保存済みのものが無いか古いアセットだけで、作り直しにマテリアルのテクスチャを全部読み込むため 1 つ 3〜4 秒かかる。マテリアルのフォルダを開いた状態の起動で、作り直し 5 つのとき 45 秒、作り直し無しで 23 秒（`data/screenshots/asset_open_1.err` / `asset_open_2.err`）。
- `AssetThumbnailCache::Process`: 保存済みの画像があれば、古くても出す（`Entry::stale`）。作り直すのは、保存済みのものが無いときと、`Refresh`（アセットのクリック）で頼まれたときだけ。
- `Application::SyncLoadedMaterialThumbnails`: 読み込み済みのマテリアルのサムネイルを、保存などのあとに保存済みのサムネイルとして書く（保存のたびに古くなるのを防ぐ）。
- ツールチップに、古い画像であることを添えた。
- 仕様は [design-guide.md](../design/design-guide.md) の「アセットのサムネイルを作るとき」。

検証: Debug ビルド（警告 0）、CTest 6 件。複製したマテリアル 2 つのフォルダを開いた状態で起動し、ログで数えた。保存済みのサムネイルが無いとき: 2 つ作る。ファイルを書き換えて古くしたあと: 作り直し 0、古い画像 2 つを読むだけ（`data/screenshots/thumb_1_missing.err` / `thumb_2_stale.err`。複製は消した）。**クリックでの作り直し、読み込み済みのマテリアルを保存したときの書き出し、ツールチップの表示は、起動引数で操作を再現できないので未確認。Release ビルドは未実施。**

残り:

- 初めて開くフォルダは今までどおり 1 つずつ作るので止まる（Models 以下はモデル 27・FBX 36 にまだ無い）。
- 作るのに失敗したアセットは保存済みの画像が残らないので、起動のたびに作り直しを試みる。
- モデル・天球・レイヤーマテリアルは、保存時の書き出しの対象外（マテリアルだけ）。

## 近景マテリアル 段階 2: 近景の描画（2026-10-05 07:19）

ユーザー依頼「進めてください」。カメラの近くで、Surface のマテリアルを人間のスケールで貼り直す（仮仕様: 同じマテリアルを別の 1 周の長さで）。

- Surface に「近景の 1 周の長さ」（`nearTileMeters`。0 で無し、新規は 2 m）。
- 評価器が Surface の ID ごとの表（`NearLayerTable`）を作り、描画の定数（`MeshConstants::nearLayers`）へ渡す。Layered Material と UV Path の Surface は対象外。
- `MeshPbr.hlsl` の `SampleNearMaterial`: 重みを自前で双線形にし、色は「合成結果 × 近景のテクスチャ ÷ 平均色」、法線は RNM で重ね、距離で入れ替える。水面の下には出さない。
- プレビュー設定に「近景マテリアル」の節（入切、近景だけの距離 40 m、合成結果へ戻る距離 120 m。シーンに保存）。
- 仕様は [design/near-material.md](../design/near-material.md) の 3.6。

検証: Debug ビルド（警告 0）。確認用のシーン `data/Test/near-qa/`（ユリア峠の複製。全部の Surface に近景 2 m）を、近景の入と切で撮影（`n1_close.png` / `n1_close_off.png`、並べたものは `cmp_close.png`、足元の等倍は `cmp_close_crop.png`）。距離 25 m の視点で、切ではぼけた色面だった草地に草の葉の模様が出て、色むらと全体の色は切と同じに保たれることを確認。距離 120 m の視点（`cmp_mid.png`）では入と切がほぼ同じ（帯の外）。ログに警告・エラーなし。**岩・砂礫・雪の Surface の近景、切り替わる帯の見え方（40〜120 m の中間の距離）、カメラを動かしたときのちらつき、プロパティとプレビュー設定の行の見た目、保存と読み込み、Release ビルド、CTest は未確認。** `rock` の視点はカメラが地形に埋まり、使えなかった。

残り・注意:

- 既存のシーンの Surface は近景なし（0）のまま。使うには Surface ごとに値を入れる。
- 「近景の 1 周の長さ」を変えると合成をやり直す（表を評価のときに作るため。重いシーンでスライダが重い）。
- 1 画素あたり最大 6 つの Surface × 色 2 回 + 法線 1 回のテクスチャ読みが増える（近景の距離の中だけ）。負荷は測っていない。
- テクスチャの繰り返しが目立つ対策は入れていない。

## 近景マテリアル 段階 1: Surface ごとの重みを記録する（2026-10-05 07:09）

ユーザー依頼「第一段階へ進んでください」。見た目は変えず、合成結果に「どの Surface がどれだけ塗ったか」を足した。

- `MaterialTextureSet::layers`（R32_UINT）。上位 3 つの Surface の ID（6 ビット）と重み（7 ビット × 2、3 つ目は残り）。詰め方と重ね方は新しい `shaders/LayerWeights.hlsli`（`DecodeLayerWeights` / `EncodeLayerWeights` / `BlendLayerWeights`）。
- `CompositeLayer.hlsl` の末尾で、一番下のレイヤーが埋め、色を塗る Surface が自分の重みを積む。UAV は `mountain2.w`、ID は `noiseTypes.z`（どちらも空いていた欄）。ID は Surface を下から数えた番号（`MaterialEvaluator` が数える。上限 63）。
- テクスチャの生成・解放・状態遷移・レイヤー間の UAV バリアは、流れの場（`flow`）と同じ箇所に足した。
- 「チャンネル」パネルに「Surface ごとの重み」を足した（`ChannelPreview.hlsl` の `TG_CHANNEL_LAYERS`）。
- 仕様は [design/near-material.md](../design/near-material.md) の 3.1。

検証: Debug ビルド（警告 0）。ユリア峠（`data/Test/julia-road-qa/west.tgscene`）を前後の Debug で撮り、平均差 0.03 / 255・差のある画素 0% で一致（`v5_west.png` / `v8_west.png`）。ログに警告・エラーなし。`--channel-preview 12` で「Surface ごとの重み」を撮影（`data/screenshots/ui_channel_layers.png`）。岩・草・砂礫などの範囲が色分けされ、川と道の線が出ることを確認。**カーソルの位置の読み取り（番号・名前・割合）、重みの数値が合成の重みと合っているかの検算、Release ビルド、CTest は未確認。**

残り・注意:

- メモリが増える（4096² で表と裏を合わせて約 128 MB）。
- River / Lake の水の色（`CompositeWaterPaint.hlsl`）や、色を書く加工ノードは重みを触らない。水の下は、描画の段階で水面の被覆を見て近景を出さないようにする。
- Surface の順番を入れ替えると ID が変わる（毎回積み直すので実害は無いが、段階 2 で ID ごとの表を作るときは同じ数え方にする）。

## Surface の UV スケールを「1 周の長さ（m）」へ（2026-10-05 07:00）

ユーザーとの相談（近景マテリアルの準備。「今のスケールも m 単位のほうがいいか」）。近景と単位を揃え、地形の大きさによらず模様の大きさを言えるようにした。

- `MaterialLayer::uvScale` をやめ、`tileMeters`（0 = 地形全体に 1 枚）と `UvScale(一辺)` にした。合成へ渡す値は今までと同じ意味（並べる回数）で、シェーダは変えていない。プロパティは「1 周の長さ」（0〜50,000 m、対数）。
- **移行は読み込みで行う**: 古い `uvScale` は `ReadGraph` の最後で「鎖の根のソースの実寸 ÷ uvScale」へ換算（1 倍は 0）。保存すれば新しい形式。換算できなかった値は `legacyUvScale` に残して書き戻す。`data/` の一括書き換えはしていない。
- 詳細は [design/near-material.md](../design/near-material.md) の 3.5。

検証: Debug ビルド（警告 0）、CTest 6 件。ユリア峠（`data/Test/julia-road-qa/west.tgscene`）を、変更前のコードの Debug（`v7_west.png`）と変更後の Debug（`v5_west.png`）で撮り、平均差 0.03 / 255・差のある画素 0% で一致。読み込みのログで、UV スケール 16 / 12 / 8 が 315.6 m / 420.8 m / 631.3 m（一辺 5,050 m）へ換算され、合成へ渡る値が 16 / 12 / 8 に戻ることを確認（ログは外した）。**プロパティの行の見た目、保存し直したファイルの中身、Release ビルドは未確認**（Release の exe は起動中のアプリが掴んでいてビルドできなかった）。

注意:

- **新しいビルドで保存したシーンを、古いビルドで開くと模様が 1 倍になる**（古いビルドは `tileMeters` を知らない）。
- **Debug と Release で地形の絵が違う**（今回の変更とは無関係。同じファイル・同じ視点で、変更前のコードどうしでも平均差 24 / 255、岩の出方や尾根の形が違う。同じビルドどうしは一致する）。原因は未調査。

## 近景マテリアルの方針をまとめた（2026-10-05 06:40）

ユーザーとの相談（「形作り用のテクスチャは粗すぎる。人間スケールのテクスチャへ再割り当てしたいが、どの段でやるべきか」「大事なことなので文書に」）。実装はしていない。

- [design/near-material.md](../design/near-material.md) を作った。前提（書き出さずこのアプリで描く、焼いた合成結果には入らない）、方針（合成で Surface ごとの重みを積む、Surface に近景マテリアルと 1 周の長さ、描画が距離で入れ替えて色は遠景に合わせる）、割り当ての置き場所の案、段階、未決の点。
- ユーザーの 2 案の扱い: 「近づくと UV スケールが細かくなる」は近景マテリアルを空にした場合として含める。「最終段でマスクの差分から範囲を割り出す」は、求めるものは同じなので、合成しながら重みを積む方法で実現する。
- 機能の呼び名は「近景マテリアル」（ユーザーと決めた。`.tglayer` の「レイヤーマテリアル」と紛らわしいため）。
- [plan.md](plan.md) の先頭に項目を足した。
- **未決**: 割り当ての置き場所（Surface か Output か）ほか（文書の 6 章）。

## アセットの帯を畳むと、同じ枠のタブも隠す（2026-10-05 06:16）

ユーザー依頼「ウィンドウメニューのアセットの帯をオフにしたとき、画面左下にあるタブ全部が消えてほしい。今はアセットウィンドウだけ決め打ちで消えている」。グラフを帯の枠へ移した配置では、帯を畳んでもグラフのタブが残り、ビューポートが広がらなかった。

- `Application::HiddenWithAssetBand(名前)`（`Application.cpp`）: 帯を畳んでいて、その名前のウィンドウのドック先が「アセット」と同じドックノードなら真。まだ出していないウィンドウは ini のドック先で判定する。
- 掛けたパネル: チャンネル、シーン階層、グラフ、プレビュー設定、ライティング、参照ビューア、各プレビュー窓（マテリアル・モデル・テクスチャ・境界マテリアル・作業用 IBL）。**ビューポートには掛けていない。**
- メニューの呼び名を「アセットの帯」から「下のパネル」へ変えた（ユーザーとの相談。中身をアセットに限らないので）。ツールチップを付けた。設定の保存名 `showAssetBand` はそのまま。どの枠を畳むかは「アセット」が入っている枠で決まる（アセットを別の場所へ移すと、その枠が畳まれる）。
- 仕様は [design-guide.md](../design/design-guide.md) の「下のパネルを畳む（アセットと同じ枠のタブごと）」。

検証: Debug ビルド（警告 0）。グラフを帯の枠へ置いた配置で、帯を出した状態と畳んだ状態を `--screenshot-ui` で撮影（`data/screenshots/ui_band_shown.png` / `ui_band_hidden.png`）。畳むとアセットとグラフの両方が消え、ビューポートが下まで広がることを確認。配置と「畳んだ状態」は、確認の間だけ書き換えたビルドで作った（戻し済み）。**メニューと Ctrl+B での切り替え、戻したときにタブの並びと前面のタブが保たれること、グラフを隠している間の動作（ショートカットなど）は未確認。**

## ユリア峠に Road Grading を入れる（2026-10-05 05:56）

ユーザー依頼「julia-pass.tgscene も同じように Road Grading を入れてほしい」。下のアルブラ峠と同じ手順。

- **グラフ**（`data/Scenes/julia-pass/julia-pass_terrain.tgterrain`）: Surface「Grass」（#47）の直後へ Road Grading（#862）。Base = Grass、Mesh = Shoulder（#611）。Grass を読んでいた 26 本の接続を Result へ付け替え、Road Path の Base は Grass のまま。設定は既定値。

検証: Release で `data/Test/julia-road-qa/` の 4 視点（西のつづら折り、峠の手前のヘアピン、東の直線、中景）を前後で撮影（`v0_*.png` / `v1_*.png`、並べたものは `cmp_a.png` / `cmp_b.png`）。前はつづら折りとヘアピンで路面が短い区間しか見えず（残りは土の帯だけ）、後は 4 視点とも路面が途切れずに出て、山側に切土・谷側に盛土の法面ができた。Debug で開いて保存し直し、警告・エラー 0 件、Road Grading と Path の点（峠道 583 点、登山道 664 点）が保たれていることを確認。**参考写真との見比べはしていない。**

残り:

- つづら折りの上下の道が近い所で、法面どうしがぶつかる段（Road Grading の既知の制約）が出ていないかは、近景では見ていない。
- 法面の塗り分けと、路肩脇の植生の除外は未設定（アルブラと同じ）。
- バックアップ: `data/Test/julia-pass-backup-20261005.zip`。

## アルブラ峠に Road Grading を入れる（2026-10-05 05:50）

ユーザー依頼「albura-pass.tgscene で、Road Grading ノードを使って道路と地面をくっつけたい」。峠道（Road Path 1 本）は、路面が大半の区間で地形に埋もれていた。

- **グラフ**（`data/Scenes/albura-pass/albura-pass_terrain.tgterrain`）: Road Path の Base になっている Surface「Grass」（#47）の直後へ Road Grading（#852）を挿した。Base = Grass、Mesh = Shoulder（#611）。Grass を読んでいた 26 本の接続（本流の次の Grass、標高・勾配・曲率のマスク、Scatter、登山道の Path）を Road Grading の Result へ付け替えた。**Road Path の Base は Grass のまま**（循環を避ける）。設定は既定値（路面下の余裕 0.15 m、平らな幅 1 m、切土 1 : 1、盛土 1 : 1.5、法面の長さ無制限）。
- **シーンの参照パス**: `albura-pass.tgscene` の部品のパスが古いフォルダ名（`Scenes/albura/…`）のままで、`tools/scene` のスクリプトがシーンから地形を読めなかった（アプリは uid で引くので開けていた）。今のパスへ直した（uid は同じ）。
- 手順を [scene-authoring.md](../design/scene-authoring.md) の 8 章に足した。

検証: Release で `data/Test/albura-road-qa/` の 4 視点を前後で撮影（`v0_*.png` が前、`v1_*.png` が後）。`west`（西の森林帯）では、前は路面が約 40 m しか見えず残りは地形の下、後は全区間で路面が出て山側に切土の法面ができた。`wide`（峠の中景）でも道路が途切れずに続く。Debug で開いて保存し直し、警告・エラー 0 件、Road Grading と Path の点（峠道 674 点、登山道 3387 点）が保たれていることを確認。**`mid` と `east` のカメラは狙いが外れていて（道路が遠いか写っていない）、その区間の近景は見ていない。参考写真との見比べもしていない。**

残り:

- 法面は元の素材（草・岩）が引き伸ばされて縞に見える。Cut / Fill のマスクで土や砂礫を塗っていない。
- 路肩のすぐ脇に木が立つ所がある（植生の除外は中心線の Path の幅 9 m のまま。Road のマスクでは除いていない）。
- River が道路を横切る所で、河床が路面の下を掘っていないかは見ていない（River は Road Grading より下流）。
- バックアップ: `data/Test/albura-pass-backup-20261005.zip`。

## グラフを選ぶタブ、メモの表示を右クリックへ（2026-10-05 05:38）

ユーザーとの相談。最初の問いは「地形グラフと雲グラフを分けるのはどうか」。別のドックパネルに分ける案は、選択・プレビュー対象・キャンバスを 2 組持つ作り替えになり、ドックスペースの版も上がるので見送り、ユーザー案の「グラフウィンドウの中のタブ」にした。あわせて「メモを表示の行は、ほとんど触らないのに 1 行使うので移したい」。

- `Application::DrawGraphPanel`: 「地形グラフ」「雲グラフ」のボタンを `ImGui::BeginTabBar` のタブに置き換えた。クリックで `OpenComponentEditor`、外から編集対象が変わったら `ImGuiTabItemFlags_SetSelected` で選び直す（`m_graphTabShown`）。
- **タブごとの表示位置とズーム**（`m_graphViewStates`）。imgui-node-editor の `Config::SaveSettings` / `LoadSettings` を使い、設定 JSON から `"view"` だけを残してメモリに持つ（ノードの位置と選択はアプリが持つので渡さない）。`OpenComponentEditor` は**編集対象を変える前に**エディタを壊す（壊すときの保存が今のタブの分になるように）。作り直しは `DrawGraphEditor` で、覚えた位置が無いときだけ全体を画面へ収める。`RequestGraphNodePlacement(true)`（グラフが丸ごと入れ替わる）で捨てる。
- 「メモを表示」の行を外し、背景の右クリックメニューの一番下に「ノードのメモを表示」（チェック付き）を置いた。
- 仕様は [design-guide.md](../design/design-guide.md) の「グラフを選ぶタブ」。

検証: Debug ビルド（警告 0）。`--screenshot-ui` でタブが出ること、地形のタブが選ばれていること、上部がタブ 1 行になったことを確認（`data/screenshots/ui_graph_tabs_default.png`）。**タブのクリックでの切り替え、シーン階層からの切り替えでタブが追従すること、戻ったときに表示位置が残ること、右クリックの「ノードのメモを表示」は、起動引数で操作を再現できないので未確認。**

## グラフのパネルを左右に割る（2026-10-05 05:27）

ユーザー依頼「グラフの規模が大きくなってきたので左下のエリアに移す。グラフとプロパティを左右分割に」「プロパティ側が短め」「『編集中：地形』『出力ノードへ繋いだチェーンが…』は場所を取るので要らない」。

- `Application::DrawGraphPanel`（`ApplicationGraphPanel.cpp`）。枠が横に広いとき（幅 > 高さ × 1.2 で、グラフ 320 + プロパティ 280 が入る）は左右に割り、左がグラフ、右がプロパティ。縦長の枠（既定の右カラム）は上下のまま。**常に左右にはしていない**（右カラムに置いたままだと成立しないため）。
- プロパティの幅は `AppSettings` の `ui.graphPropertyWidth`（既定 420）。離したときに保存。
- 「編集中：地形 / 雲」と、プレビュー範囲の案内文 2 種を外した。
- 既定のドックレイアウトとドックスペースの版は変えていない。
- 仕様は [design-guide.md](../design/design-guide.md) の「グラフのパネルの割り方」。

検証: Debug ビルド（警告 0）。既定の配置（右カラム、上下）と、グラフを下の帯へ置いた配置（左右）を `--screenshot-ui` で撮影（`data/screenshots/ui_graph_stacked.png` / `ui_graph_side_by_side.png`）。下の帯の配置は、確認の間だけ既定レイアウトを書き換えたビルドで作った（戻し済み）。**境界のドラッグ、幅の保存と復元、ノード数の多いグラフでの見え方は未確認。**

## Sea の「向きの揃い」（2026-10-05 05:20）

ユーザーとの相談（「外洋ならわかるが、湾では岸に向かっていろんな方向に流れる」）。案は 2 つ出した: (1) Sea に向きの揃い方を選ばせる、(2) 岸の近くで波を岸向きへ曲げる（屈折）。まず (1) を入れた（ユーザー指定）。

- `LiquidSettings::waveDirectional`（プロパティ「波 / 向きの揃い」、0〜1）。構造体の既定は 1（これを持たない古いファイルは今までどおり）。保存は `layer.liquid.waveDirectional`。
- `Application::PrepareWater` が、Sea ならこの値を、Lake なら 0 を `waveDirectional` へ渡す（シェーダは下の「湖の波は向きを持たせない」のまま）。

検証: Debug ビルド（警告 0）、CTest。`data/Test/sea/sea_beach.tgscene`（値なし = 1）と、0 を入れた複製 `sea_nodir.tgscene` を撮影（`data/screenshots/sea_dir1.png` / `sea_dir0.png`）。どちらも波が出て崩れが無いこと、値が読まれて模様が変わることを確認。**動きの違い、プロパティの行の見た目は未確認**（`--screenshot-ui` では行がスクロールの外。`ui_wave_directional.png`）。

残り:

- (2) の屈折は未着手。0 にしても岸へ向かうわけではない。場所ごとに向きを変えるには、River と同じ「2 つの位相を流しては戻す」方式が要る。

## 湖の波は向きを持たせない（2026-10-05 05:05）

ユーザー指摘「Lake の波に流れがある感じが違和感」「流れと言うか、方向」。

- **原因**: `MeshPbr.hlsl` の `WaveHeight` は、全部の段の模様を「向き」の前後 45° 以内へ平行移動させている。海のうねりには合うが、湖では水面全体が一方向へ運ばれて見える。Lake には「向き」の設定も無く、常に +X へ進んでいた。
- **直し方**: `MeshConstants` の `shorePad` を `waveDirectional`（向きの揃い方。1 = 今までどおり、0 = 向きなし）に当てた（大きさは変えていない）。0 では、段ごとの向きを黄金角ずつ回して一周へ散らし、各段に逆向きへ進む模様を同じ重みで重ねる（傾きの大きさは二乗和で正規化して保つ）。`Application::PrepareWater` が、波の設定の出どころが Lake なら 0、Sea なら 1 を渡す。保存する値は足していない。
- 1 のときの式は今までと同じ（Sea の見た目は変わらない）。

検証: Debug ビルド、起動時の DXC。`data/Test/lungern-qa/lake.tgscene` を 3 枚撮影（`data/screenshots/lake_wave_nodir_0〜2.png`）し、波が出ていること、縞や崩れが無いことを確認。**動き（一方向へ運ばれて見えないか）は静止画では判断できず未確認。Release ビルド、CTest、Sea のシーンの撮り比べは未実施。**

残り:

- Sea と Lake が両方あるシーンでは、波の設定は Sea のもの（向きあり）が湖にも掛かる（シーンに 1 組のため）。
- 向きなしのときは水面の画素の勾配ノイズが 2 倍になる（最大 24 → 48 回）。

## 引いたときのノードの名前、メモを下へ（2026-10-04 23:40）

ユーザー依頼「ノードのタイトルを、ズームアウトしても上に大きく表示して読めるように」「コメントはノードの下に配置してほしい」。

- `Application::DrawGraphNodeTitles`（`ApplicationGraphPanel.cpp`）。画面上の倍率（`ed::CanvasToScreen` の差）が 0.75 未満のとき、表示名をノードの上にキャンバス座標で「フォントの大きさ / 倍率」で描く（画面上で等倍）。重なる名前は出さない（選択 → レイヤーのノード → そのほかの順に場所を取る）。最初は全部出したが、ルンゲルンのグラフ（約 170 個）を全体表示にすると重なって読めなかった。
- メモの吹き出し（`DrawGraphNodeNotes`）をノードの下へ。整列（`AlignSelectedGraphNodes`）と並べ直し（`ArrangeGraphLeftToRight`）は、メモの高さを箱の下へ足すように直した。
- 仕様は [design-guide.md](../design/design-guide.md) の「引いたときのノードの名前」「ノードのメモ」。

検証: Debug / Release ビルド（警告 0）、CTest 6 件。`--screenshot-ui` でルンゲルンのシーンを撮り、全体表示のグラフに名前が重ならずに出ることを確認（`data/screenshots/ui_node_titles.png`、切り出しは `ui_node_titles_crop.png`）。**寄ったときに名前が消えること、0.75 付近の濃さの変わり方、メモが下に出た見た目、整列・並べ直しの結果は、起動引数で倍率と操作を再現できないので未確認。** 途中、撮影用に起動したアプリが 1 回デバイスロスト（0x887A0005）で落ちた（ユーザーのアプリと同時に動かしていた。撮り直しでは再現せず）。

## Surface の「下地に沿わせる」の既定（2026-10-04 23:14）

ユーザーとの相談（「入れないと大変なことになりますよね」）で、新しく置く Surface の既定を入にした。`kDefaultSurfaceLayer`（`ApplicationUiHelpers.h`）を足し、`DefaultLayerFor(LayerKind::Surface)` がそれを返す。**構造体の既定（`MaterialLayer::wrapToUnderlying = false`）は変えていない**（この値を持たない古いファイルの読み方を変えないため）。プロパティの既定値マーカーも入が基準になる。検証: Debug ビルド（警告 0）、CTest 6 件。新しく置いた Surface のチェックが入っていることの目視は未確認（ノードの追加は起動引数で再現できない）。

## Lake の「範囲を湖面にする」（2026-10-04 22:42）

ユーザー依頼「Lake で試してほしい。足りない機能があれば追加してほしい」。ルンゲルン湖は Sea（マスク付き）+ Shape（湖底）で張っていた。

- **既存の Lake では岸が崖になった。** Shape で掘った後ろに Lake を置き、掘った量と同じだけ給水した（Water Mask = 掘る量のマスク、水量 40 m）。水は張れたが、Lake は溜めた水を一番低い水面へ平らにするので、River が湖の中に掘った河床の高さまで水位が下がり、岸が数 m の崖になった（`data/Test/lungern-qa/` で確認。画像は消した）。
- **足した機能**: `LakeSettings::areaMode`（プロパティ「範囲を湖面にする」）と `areaDepthMeters`（「最大水深」）。Water Mask の範囲をそのまま湖にし、水位は範囲の中の地面の平均の高さ、湖底は水位から「マスク × 最大水深」だけ掘る。`CompositeLake.hlsl` に `CsAreaSum` / `CsAreaReduce` / `CsAreaApply` を足し、`ApplyLake` は輸送と平坦化の代わりにこれを走らせる。水位の延長と Mask 出力は共通。保存は `layer.lake` の `areaMode` / `areaDepthMeters`（無ければ切）。詳細は [design/lake.md](../design/lake.md)。
- **ルンゲルンのグラフ**: Shape と Sea を外し、Lake 1 つにした（範囲を湖面にする、最大水深 40 m）。Water Mask は「深さの割合（広いぼかしから）× 湖の範囲（汀線で切る）」。最初は深さの割合だけを繋いだところ、入り江で汀線が陸へはみ出し、岸の木が水に浸かった。水位を撮影で合わせる手間は無くなった。

検証: Debug / Release ビルド（警告 0）、CTest 6 件、起動時の DXC。ルンゲルンを撮影（`data/Test/lungern-qa/k3_shore.png`、`k4_far / lake / valley / top.png`）し、水面が岸と揃うこと、北の谷に水が出ないことを確認。Debug で保存し直して警告・エラー 0 件。既存の Lake（`data/Test/sea/river_lake.tgscene`）が今までどおり描かれることを確認。作業前のバックアップは `data/Test/lungern-backup-20261004-v2.zip`。

未確認・残り:
- プロパティの行の見た目（`--screenshot-ui`）。
- 湖が複数あるとき、水位は全部の範囲の平均 1 つになる（高さの違う湖は Lake を分ける）。
- 汀線は硬い（Sea のフェザーに当たるものが無い）。
- 下の「ルンゲルン湖のシーン」の節の湖の説明（Shape + Sea、水位 203.5 m）は、この変更で古くなった。

## ルンゲルン湖のシーン（2026-10-04 22:23）

ユーザー依頼「scenes/lungern にスイスのルンゲルン湖のマップを置いた。現地の地形に合わせてノードネットワークを更新してほしい。最初は道路なしで」。`data/Scenes/lungern` はアルブラ峠の複製で、Heightmap がアルブラの画像と実寸を指したままだった。`docs/design/scene-authoring.md` の手順で組み直した。参考写真は無い（その土地の一般的な姿で作った）。

- **実寸**: 一辺 6,690 m（シーンのプレビューにユーザーが入れていた値）、標高 480〜2,032 m（標高差 1,552 m）、中心 46.80004, 8.151855。最低標高と中心は GeoJSON（`lungern_routes.geojson`）の標高とハイトマップの最小二乗で求めた（標高差 1,552.0・底 480.2・誤差の中央値 0.4 m。上端が北）。`routes_from_geojson.py check` は中央値 +0.3 m。
- **Height Levels のガンマを 0.96 → 1.0**。ガンマを掛けると湖面と標高帯が実際の標高からずれる。
- **標高帯（実際の標高）**: 山地帯の混交林 〜1,250 m（ブナ + オオシラビソ〔ヨーロッパモミの代用〕+ ドイツトウヒ）、亜高山のトウヒ林 1,150〜1,750、森林限界の縁のまばらなトウヒ 1,650〜1,850（尾根 〜1,900。曲率を谷 → 尾根に変えた）、ミドリハンノキ 1,400〜1,900、ハイマツ 1,750〜（尾根 1,600〜）、矮性低木 1,750〜、稜線の礫 1,950〜。植生の上限は全域。アロラマツとカラマツは外した（北部プレアルプスには無い）。
- **牧草地**: 「緩い斜面（8〜18° より緩い）には森が立たない」Mask Slope を足し、混交林とトウヒ林に掛けた。谷底と緩い段が牧草地、急な斜面が森になる。崖のしきい値は 38〜48°（森）/ 40〜50°（岩の露出）へ上げた。
- **湖**: ハイトマップの湖面は 675 m の平面（窪みが無い）。元の Heightmap で「標高の帯 675 ± 0.45 m × 傾斜 1.5° 未満」を取り、ぼかし → レベルで数十 m の小さな平地（湖の北の斜面）を落として湖面のマスクにする。雪の層の後ろで Shape（定数・持ち上げ 0.474 = −40 m）がマスクのぼかしに沿って湖底を掘り、Sea（水位 相対 203.5 m、湖の範囲のマスク付き）が水を張る。植生の範囲からも湖を除く。
  - **水位は撮影で合わせた。** 湖面は侵食・土・堆積の層を経ると元（相対 195 m）より約 9 m 高くなる。相対 194 / 197 / 200 では岸が崖になり、204 で地面と揃った。
  - **River の Water 出力は、平らな湖面と湖岸・平らな谷底を丸ごと水面とみなす**（窪み埋め）。そのままだと湖の周り 100 m と谷底が砂礫になり植生も抜ける。Water に「湖の周りではない」と細い流れの Mask Fluvial を掛けてから使う（川の Surface、最後のぼかし、植生の除外の 3 か所）。
- **雪**: 降雪線を最高点より上（約 2,250 m）に置き、雪なし（空の日付は 6 月 25 日）。
- **道路なし**: Road Path / Road Mesh / Lane Marking / Shoulder / Mesh Output を外し、Path の点を空にした（登山道も入れていない）。道路のマテリアルは一覧に残してある。
- **マテリアル**: `MI_Rock_lungern` / `MI_Gravel_lungern`（白馬岳の灰色の複製）、`MI_Grass_lungern`（アルブラの草の複製）。値は複製元のまま。谷筋の砂礫の感度 25 → 60（緑の斜面に砂礫の筋が多すぎた）。
- 空は位置（経度・緯度）と地表の基準標高（700 m）だけ直した。雲は触っていない。

検証: Release で撮影（`data/Test/lungern-qa/`。遠景・真上・湖・湖岸・西の稜線・北の谷。最終は `v5_*` / `v6_*`）、Debug で開いて保存し直し（警告・エラー 0 件、標高帯と湖のノードが保たれていること）。作業前のバックアップは `data/Test/lungern-backup-20261004.zip`。

未確認・残り:
- 参考写真との見比べ（写真が無い）。岩・草・水の色、森と牧草地の割合は一般的な姿のまま。
- 道路・登山道・鉄道、村（建物）、ダム。
- 湖岸の地形は River と堆積で少し波打っている。湖底は一律に最大 40 m で、実際の湖盆の形ではない。
- 水位は層の構成（土・堆積の量）を変えるとずれる。岸が崖になったり水が盛り上がったら Sea の水位を合わせ直す。
- 雲の雲底（基準面から +600 m = 約 1,856 m）は稜線より低い。

## Sea の太陽のきらめき（2026-10-04 18:45）

ユーザー依頼「海のスペキュラーの煌めきがほしい。フェイクな感じにはしたくない」。画素より細かい波はラフネスへ畳んでいたので（`WaveFilteredFraction`）、太陽の反射が滑らかな帯になり、粒が出なかった。

- **方式**（`MeshPbr.hlsl` の `SunGlint`）: 画素の中の波面を数える。波面の数 N = 画素が水面で覆う面積 / 波面の大きさ²。1 つが太陽を目へ返す確率 p = D(h) × (n·h) × 太陽の立体角（6.8e-5 sr）/ (4 v·h)。光っている数 k を二項分布 (N, p) から引き、太陽の鏡面項へ k / (N p) を掛ける（`Brdf.hlsli` に `ShadeDirectionalLightScaled` を足した）。平均は 1 なので、帯の位置・広がり・全体の明るさは変わらない。近くは粒、遠くは N が増えて元の帯へ収束する。演出用の強さは持たない。IBL の反射には掛けない。
- **数え方**: ワールドの XZ に 2 の累乗のセルを置き、セルごとの整数ハッシュで乱数を引く（float の `Hash21` はセル番号が 100 万を超えると桁が足りない）。セルは画素の短いほうの幅に合わせ、浅い角度で細長く伸びる向きへは最大 6 点を並べて数える。隣り合う 2 段のセルと、前後 2 つの時刻を混ぜる。二項分布は、平均 8 未満でポアソンの逆関数法、それ以上で正規近似。明滅の周期は波面の 4 倍の波長の深水波の周期（2 cm で約 0.23 秒）× 波の「速さ」。
- **設定**: `LiquidSettings::waveFacetSizeMeters`（プロパティ「波 / 波面の大きさ」）。構造体の既定は 0（古いファイルは粒なし）、新しく置く Sea は 0.02 m。`MeshConstants` の `shorePad` の 1 つを `waveFacetSize` に当てた（大きさは変えていない）。Lake の既定には入れていない。

検証: Debug ビルド（警告 0）、起動時の DXC。`data/Test/sea/sea_glint.tgscene`（粒なし）と、波面 0.02 m を入れた複製 `sea_glint2.tgscene` を同じ視点で撮り比べた（`data/screenshots/glint3_before.png` / `glint3_after_0〜1.png`、切り出しは `*_crop.png`）。太陽の帯の白いにじみが、波の頂に乗った点の粒に変わること、帯の範囲の平均の明るさ（リニア換算）が 0.209 → 0.182 / 0.201 でほぼ保たれることを確認。**動き（明滅）、カメラを動かしたときのちらつき、プロパティの行の見た目、CTest は未確認。**

残り・気になる所:
- ブルームが無いので、粒は 1 画素の鋭い点で、にじまない。トーンマップで粒の明るさが頭打ちになるぶん、帯はわずかに暗く見える。
- 傾きの分布は GGX のまま（裾が長い）。実測の海面（Cox–Munk）は正規分布に近い。分布の幅も `0.45 × 波の強さ` の目分量のまま。
- 細長い画素で 6 点を超える分は間引くので、カメラを動かすと水平線近くの粒が入れ替わる。
- 環境の映り込みの等値線のような模様（既知）は残っている。

## グラフを左から右へ並べ直すボタン（2026-10-04 21:00）

ユーザー依頼。先に西伊豆の地形グラフ（`data/Scenes/nishiizu/nishiizu_terrain.tgterrain`）を Python で並べ直し（158 個のうち 90 個を横へ。左向き・真下向きの 15 本と、間隔がノードの幅より狭い 11 本を直した。変更前は `data/Test/nishiizu-terrain-before-layout-20261004-071948.zip`）、その後「ボタン 1 個でできるか」と聞かれて、同じ方法をアプリに入れた。

- `src/graph/GraphLayout.h/.cpp` の `graph::ArrangeLeftToRight`（UI に依らない。箱と接続だけを受ける）。条件は「to の左端 >= from の右端」（線は出力の右端から入力の左端へ引くので、同じ列に縦に並んだ接続も戻りになる）。破っている接続を戻りの大きい順に 1 本ずつ直し、直すたびに「上流を左へ寄せる（連鎖で上流も）」か「下流を右へ押す（連鎖で下流も）」の、動く箱が少ないほう（同じなら移動量が小さいほう）を選ぶ。動かした箱がほかと重なったら、元の高さに一番近い空きへ 20 刻みで縦にずらす。循環していても回数の上限で止まる。
- 検討した別の方法: 下流を右へ押すだけ（西伊豆で 77 個、移動量 167,151）、上流を左へ引くだけ（112 個、275,997）。接続ごとに安いほうを選ぶ今の方法は、移動量がおよそ半分になった。全体を列に整列し直す方法は、利用者の縦の並びやまとまりを壊すので採らなかった。
- アプリ側は `Application::ArrangeGraphLeftToRight`（`ApplicationGraphPanel.cpp`）。位置と大きさはエディタの実寸を使い、メモの吹き出しを出しているときはその高さも箱に含める。要求（`m_pendingGraphArrange`）だけ置いて、`DrawGraphEditor` の中（ノードを描いた後）で実行する。
- **置き場所（21:40 に変更）**: 最初はパネルのボタンにしたが、ユーザー指定でノードの右クリックのメニューへ移した（「何も選択していなくても実行できるように」）。ノードの右クリックは、押したノードを選び直す作りなので「何も選んでいない」状態では開けない。そこで背景の右クリックのメニュー（ノードを追加）の末尾にも同じ項目を置いた。どちらから選んでもグラフ全体が対象。パネルのボタンは無くした。アンドゥは選択の整列と同じ扱い（並べ直す前を 1 段）。
- はまった所: Bash のヒアドキュメントに書いた Python の中の `\n` が改行そのものに化け、C++ の文字列の途中で行が切れた。C++ の文字列に `
` を入れる編集は Edit ツールで行う。

- **間隔（22:10 に変更）**: ユーザーから「少しだけノードの間隔は空けてほしい」。直した接続の間を 40 → 80、縦にずらすときの間を 16 → 32 にした。あわせて「間が 40 より狭い接続」も直す対象にした（`minGap`。右向きでも、ぴったり隣り合った箱は線が見えず詰まって見えるため）。

検証: Debug ビルド（警告 0）、CTest（`tests/GraphLayoutTests.cpp` を追加。動かさない配置、戻りの修正、少ないほうを選ぶ、間隔、同じ列の縦並び、繋がっていない箱、重なり、枝分かれと合流、循環）。**メニューの項目と、選んだ結果は、起動引数で再現できないので未確認**（計算はテストで、同じ考え方の Python 版は西伊豆のファイルで確かめた）。

## Road Grading（道路の切土・盛土。2026-10-04 19:30）

ユーザー依頼「道路メッシュを元に切土盛り土の形へ変形する Height 系ノードを作りたい。まず結果を見て修正を考えたい」。plan.md の段階 3 の最初の版。

- **ノード**: `NodeKind::RoadGrading`（60）、`LayerKind::RoadGrading`（17）、保存名 `roadGrading`。ピンは Base / Mesh → Result / Road / Cut / Fill。レイヤーのノード（加工）で、Mask の出どころでもある（`MaskOpKind::RoadGrading` = 25）。定義表は固定長の配列なので要素数を 57 にした。
- **道路メッシュの受け渡し**: Mask Mesh の仕組み（`MeshFootprintStore`）をそのまま使う。`CompileRoadMeshes` が Road Grading も足跡の読み手（`maskNodes`）として拾い（メッシュは 2 番目の入力なので `compileChain` に入力の番号を渡す）、アプリが Road Grading の ID をキーに足跡を置く。レイヤーは `MaterialLayer::meshSource`（コンパイル時に設定）で引く。
- **評価**（`MaterialEvaluator::ApplyRoadGrading`、`shaders/CompositeRoadGrading.hlsl`）: ① `CsRasterize` が三角形の内側のテクセルへ路面の高さ（重心座標の補間。重なりは高いほう）と種を置く（三角形の間引きは Mask Mesh と同じ共有メモリの一覧）。② `CsJump` のジャンプフラッディング（合成解像度、R32_UINT に座標を詰める。最後に歩幅 1 をもう 1 回）。③ `CsApply` が `clamp(元の地形, 路面 − 余裕 − 勾配 × 距離, 路面 − 余裕 + 勾配 × 距離)`（距離は平らな幅を引いたもの）で Height を書き換え、マスク（RGBA8）を書く。④ 法線を作り直す。作業用は合成解像度で 4 枚（R32F + R32_UINT × 2 + RGBA8。4096² で約 256 MB）、Road Grading があるときだけ作る。
- **焼き直し**: `HashHeightState` に設定と `meshSource` を混ぜ、評価器の `heightStateUpTo` で足跡のハッシュも混ぜる（道路の形が変わったら、後ろの高さ由来のマスクも焼き直す）。足跡が変わるとアプリがスタックを改版するのは Mask Mesh と同じ。
- **循環に注意**: 道路の中心線は Road Path の Base までの地形を読む。Base を Road Grading の後ろに繋ぐと循環する（プロパティのヒントとリファレンスに書いた。検出はしていない）。

検証: Debug ビルド（警告 0）、CTest 6 件、起動時の DXC。西伊豆の複製（`data/Test/grading/nishiizu_grading.tgscene`。Road Path の Base になっている Surface「Grass」の直後へ Road Grading を挿し、Mesh に Shoulder を繋いだ）を、元のシーンと同じ視点で撮り比べた（`data/screenshots/grading_before.png` / `grading_after.png`）。均す前は道路が地形に埋もれて途切れて見える区間（画面の上のほう）があり、均した後は全区間で路面が出て、道路の両側に法面ができている。起動時のログにエラー・警告なし。

未確認・残り:
- Road / Cut / Fill のマスクの中身（「チャンネル」パネルには出ない。繋いで使う確認もしていない）。
- プロパティの見た目（`--screenshot-ui`）、ノードのピンとサムネイル。
- つづら折りの段、法面の上の植生（均した後の傾斜でマスクが変わるので、周りの植生の並びが変わる）、評価時間の増え方。
- 既存の西伊豆のシーン本体には入れていない（複製だけ）。

## Liquid の表示名を Sea にする（2026-10-04 17:00）

ユーザー指定（候補は Ocean / Sea / Sea Shore。Lake・River と並びが揃い、岸も沖も含む Sea にした）。変えたのは表示だけ: ノードの定義の表示名と説明（`NodeDefinitions.cpp`）、新しく置くときの既定の名前（`kDefaultLiquidLayer`）、プロパティとパネルの説明文。**保存名（`liquid`）、`NodeKind::Liquid` / `LayerKind::Liquid`、`LiquidSettings`、シェーダのフラグは変えていない**（既存のファイルを開けるように。識別子まで変えると差分が大きい割に得るものが無い）。この文書の過去の記録に出てくる「Liquid」は、このノードのこと。検証: Debug ビルド（警告 0）。メニューとノードの見出しの目視は未実施。

## Liquid の Mask 出力（2026-10-04 16:30）

ユーザー依頼「liquid ノードに mask のアウトプットがあるといい。水と陸地を分けたマスク」。River（Water / Bank / Depth）と同じ並びで Water / Depth / Shore の 3 つにした。

- ピン: `kLiquidPins`（Result の後ろに Mask を 3 つ）。古いファイルは出力 1 本で保存されているが、欠けたピンは採番し直される（Surface の UV Path と同じ仕組み）。
- `MaskOpKind::Liquid`（24）と `LiquidMaskParams`（チャンネル、Depth の深さ、Shore の幅）。`IsLayerMaskSourceKind` に Liquid を足し、`EmitMaskOps` が出力ピンの番号からチャンネルを決める。評価器は「レイヤーの作業用テクスチャを読む op」の列に足した（足さないと、前回の評価の水の場を読み、設定を触っても焼き直されない）。
- 焼くのは `CompositeWater.hlsl` の `CsMask`（`ApplyLiquidMask`）。Liquid の合成と水際からの距離（`ApplyWaterDistance`）が終わった直後の水の場から読む。Water = `smoothstep(0, 5 cm, 水深)`、Depth = 水深 / 基準、Shore = 1 − |距離| / 幅（smoothstep）。
- 目盛りは `LiquidSettings::maskDepthMeters` / `maskShoreMeters`（保存は `layer.liquid`）。

検証: Debug ビルド（警告 0）、CTest 6 件、起動時の DXC。浜の検証地形に Surface（赤、マスクに Shore）を繋いだシーン（`data/Test/sea/sea_mask.tgscene`）で、汀線に沿って赤い帯が出ることを確認（`data/screenshots/mask_01.png`）。出力 1 本で保存された Liquid のシーン（`river_sea.tgscene`）がエラーなく開けることも確認。**Water と Depth の出力は絵では確かめていない**（Shore と同じ経路で、チャンネルの分岐だけが違う）。プロパティの「マスク出力」節とノードのピンの見た目も未確認。

## 「チャンネル」パネル（2026-10-04 15:10）

ユーザー依頼「ビューポートの横に新しくタブをつくり、各チャンネルの画像をプレビューできるようにしたい」。まず「チャンネルを選んで 1 枚で見る + カーソルの位置の値」まで。

- `src/app/ApplicationChannelPreview.cpp`（新規）と `shaders/ChannelPreview.hlsl`（新規）。UI（`DrawChannelPreviewPanel`）が要求（チャンネル、表示する UV の範囲、カーソルの UV）を `ChannelPreviewState` に置き、同じフレームの描画（`PrepareChannelPreview`。`m_renderer.Render` の直後）が 1024² の RGBA8 へ焼いて、ImGui が同じフレームで読む。パネルが見えているフレームだけ焼く。
- 拡大・パンは UV の範囲として渡すので、寄ってもぼけない。流れ・水深・距離は点で読む（補間すると向きが平均されて消える）。
- カーソルの位置の値は、同じパスが float 4 つのバッファへ書き、フレームの枠ごとの読み戻しバッファへ写して数フレーム後に読む（測光と同じ流儀）。定数はルート定数（16 個。上限 20）。
- 配置: 既定レイアウトに足したが、ドックスペースの版（`_v20`）は上げていない。保存済みの配置では、初回だけビューポートのドック ID へ入れる（`m_viewportDockId`）。`NoFocusOnAppearing` で前面を奪わない。
- 開発用の起動引数 `--channel-preview <番号>`（このパネルを前面にしてチャンネルを選ぶ。`--screenshot-ui` で確かめるため）。
- はまった所: HLSL で `point` は予約語（変数名に使えない）。`kChannelLabels` は `ApplicationUiHelpers.h` に既にある。

検証: Debug ビルド（警告 0）、起動時の DXC。`river_sea.tgscene` で `--screenshot-ui`。既定の起動でタブがビューポートの隣に入り、前面はビューポートのまま（`ui_channel_01.png`）。`--channel-preview 10` で流れ（川ごとに向きで色が変わる）、`8` で水際からの距離（海が青、陸が橙。`ui_channel_flow.png` / `ui_channel_distance.png`）。距離の等値線は 25 m 固定だと全体表示で縞になったので、見えている範囲から間隔を決めるようにした（全体表示で 100 m。撮り直して縞が消えたことを確認。`ui_channel_distance2.png`）。**ホイール・ドラッグ・カーソルの値の読み戻しは、起動引数で再現できないので未確認。**

残り（相談で後回しにしたもの）: 選んだノードまでの途中結果を映す、3D のビューポートにカーソルの位置の印を出す。

## 水チャンネル（2026-10-04 13:30）

ユーザーとの相談で決めた。発端は「Liquid を繋いだら水面に川の流れが出る」「River の後に Lake や Liquid を繋いでもつながるようにしたい」。Flow の出力ピンを Surface に繋ぐ案は、後ろへ継承されないので採らなかった。呼び名は「水チャンネル（water チャンネル）」（ユーザー指定）。

- **水チャンネル = 水の場 + 流れの場**（`MaterialTextureSet::water` / `flow`。どちらも RGBA16F）。水の場は x = 水際からの符号付き距離、y = 符号付きの水深、z = 波の強さ、w = 波打ち際の度合い（今は 1 固定）。流れの場は xy = 速度、**z = 水面の被覆（どの水でも）**、w = 早瀬。描画は被覆を流れの場の z から読む（Surface のアルファは書いているが、もう読まない）。
- **引き継ぎの規則**: 後の水は、被覆 = max、水深 = max、流れ（xy と早瀬）×= `exp(−水深 / 1.5 m)`。陸のレイヤー（`CompositeLayer.hlsl` のシェイプ以外で、ベースカラーを書くもの）は被覆 ×= (1 − 重み)。加工ノードは触らない。
- **Liquid**: `CompositeLayer.hlsl` で上の規則どおり書く。波の強さは `liquid1.z` で渡す。
- **River / Lake**: 新しい `CompositeWaterPaint.hlsl` の `CsPaint`（`MaterialEvaluator::ApplyWaterPaint`）。River は色だけ（被覆と流れは `CsFlow`）。Lake は湖の出力（範囲・水深・延長した水位）から、色・被覆・水深（陸は延長した水位からの高さ）・波の強さを書き、前の流れを弱め、その後に `ApplyWaterDistance` を呼び直す（前の水と合わせた汀線で距離を取り直す）。
- **設定**: `LiquidSettings`（色・波・波打ち際）を Lake / River でも使い、`paintWater`（Lake / River が水を描くか）を足した。深い所の色はレイヤーの `baseColor`。保存は `layer.liquid`（Liquid / Lake / River のとき書く）。構造体の既定は `paintWater = false`（古いファイルは今までどおり）、新規の既定は真（`kDefaultLakeLayer` / `kDefaultRiverLayer`）。
- **シーンに 1 組の値**（`PrepareWater`）: 波の大きさ・速さ・向きと波打ち際は、最初の有効な Liquid、無ければ「水を描く」が入の最初の Lake から。`waveStrength` は有無（0 / 1）だけを渡し、強さは水の場の z。
- **波打ち際の陸側を、水際からの距離で切る**（`max(6 m, 寄せる高さ × 60)`）。Lake の「延長した水位」は地形と無関係に遠くまで伸びるので、高さだけで決めると遠くの低い土地に泡と濡れが出た（検証の 1 枚目で、陸に四角い白い面が出て気づいた）。

検証: Debug ビルド（警告 0）、CTest 6 件、起動時の DXC。検証シーン（どれも西伊豆のハイトマップから）:
- `data/Test/sea/river_sea.tgscene`（Heightmap → Blur → River〔水を描く〕→ Liquid → Output）。川が River 自身の色で出ること、河口で川の白波が海の浅い所へ伸びて消えること、沖に沈んだ川の流れが出ないことを確認（`data/screenshots/rsea_01.png` / `rsea_02.png`）。
- `data/Test/sea/river_lake.tgscene`（… → River → Lake〔水を描く〕→ Output）。2 本の川が合流して湖へ注ぎ、湖は穏やかな波で、縁が明るく透けること、陸に泡が出ないことを確認（`rlake_02.png`）。

未確認・残り:
- 動いている画面での見え方（河口や注ぎ口のつながり方）。静止画でしか見ていない。
- 既存のシーン（Lake / River を Surface で色付けしているもの）が今までと同じ見た目で開くこと。作りとしては「水を描く」が切で読まれるが、実際に開いての確認はしていない。
- プロパティの「水」の節の `--screenshot-ui`。
- River → Lake → Liquid の 3 つ重ね、Liquid → Lake の順、マスクで範囲を絞った Liquid。
- Lake の波打ち際は、シーンの値（Liquid があればそれ）で出る。湖だけ弱くする手段が無い（水の場の w を使えばできる）。
- River は水の場を書かないので、川岸に波打ち際は出ない（意図どおり）。

## River の流れ（2026-10-04 11:00）

ユーザー依頼「river も方向を持ったアニメーションができるか」。Liquid の波・波打ち際と同じく、合成には焼かず地形の描画で動かす。

- **流れの場**: `MaterialTextureSet::flow`（R16G16B16A16_FLOAT、合成解像度）。xy = 速度（m/s。+U / +V = ワールドの +X / +Z。`PathWorldPosition` と同じ対応で、反転は無い）、z = 川の水面の被覆、w = 早瀬の度合い。一番下のレイヤーが 0 で埋め（UAV の番号は `LayerConstants::mountain2.z`）、River の `CsFlow`（`CompositeRiver.hlsl`）が水のある所にだけ書く。`ApplyRiver` で水面の法線の後、`fillWater` かつ `maskOnly` でないときに走る。UAV はマスクの出力の枠（`indices5.y`）を借りて渡す。
- 向き = 水面高（解析グリッド）の下り勾配。差分は解析グリッドの 1 セルぶん離して取る。速さ = `min(20 × √勾配, 4)` m/s × 断面の係数（水際 0.35 〜 中央 1）。早瀬 = `smoothstep(3%, 20%, 勾配)`。
- **水面の被覆を Surface のアルファに載せなかった理由**: River の水の色は、後ろの Surface（Water マスク）で付ける運用。その Surface はアルファを 1（水なし）へ寄せるので、River が書いても消える。流れの場の z に持たせた。
- **描画**（`MeshPbr.hlsl` の `SampleRiverFlow`）: 半周期ずらした 2 つの位相で、模様を「位置 − 速度 × 経過」へずらして 3 秒流しては戻し、三角波で混ぜる（フローマップ）。戻る瞬間は勾配ノイズで場所ごとにずらす。波は勾配ノイズ 3 段（中心差分）、白波も同じ流れに乗せる。`MeshConstants` の末尾に 16 バイト（`materialFlowIndex` と波の 3 値）、`shorePad` の 1 つを `riverFoam` にした。
- 設定は `RiverSettings` の `flowWaveStrength` / `flowWaveScaleMeters` / `flowSpeed` / `flowFoam`。構造体の既定は強さ・白波 0（古いファイルは流れなし）、新規の既定は 0.5 / 0.5。`PrepareWater` が最初の有効な River から写す。

検証: Debug ビルド（警告 0）、CTest 6 件、起動時の DXC。西伊豆の River は「水を張る」が切（涸れ川）で試せなかったので、検証用の地形を作った（`data/Test/sea/river.tgscene`。西伊豆のハイトマップ → Heightmap Blur → River〔水を張る、主流 45 m〕→ Surface〔Water マスクで水の色〕→ Output）。合流点に寄って 2 枚（`data/screenshots/river_02_0〜1.png`）。川の帯にだけ波と白波が乗ること、急な支流のほうが白いこと、2 枚の差分が川の帯で 14.2・陸で 0.5 であること（動いている）を確認。**下流の向きへ流れていることそのものは静止画では未確認。** プロパティの `--screenshot-ui` も未実施。

残り・気になる所:
- 検証の地形は山の沢ばかりで、ほとんどの区間が早瀬（白波）になる。緩い大きな川での見え方は見ていない。
- 水際の縁がぎざぎざに見える（被覆の縁。流れとは別の、もとからの見え方かは未確認）。
- 流れの速い所では、3 秒の周期の間に模様が流れ方向へ伸びる。
- 川と海（Liquid）が重なる河口では、両方の波が足される。

## Liquid を海にする（2026-10-04 04:10〜。進行中）

ユーザー依頼。参考は `docs/references/sea/blender-nation-hearder.jpg`（沖は深い青、岸は明るい青緑、汀線に白い縁、細かいきらめき）。相談して決めた方針:

- **半透明のメッシュは重ねない。地面は今までどおり水位で平らにし、水は地形の描画で描く。** 半透明の経路が無く、雲・雪煙・大気との前後を決める作業が大きいため。失うのは、水中に沈んだモデルの透け、屈折、水面の形の盛り上がり。
- 波は動かす。波打ち際（寄せ返し、岸へ進む泡の筋、濡れた砂）も描画シェーダで描く（雪煙のような別メッシュにしない。地面に貼り付いた現象なので）。泡の向きは「水際からの距離」の傾きから取る。
- 段階: (1) 水深による色と透け（合成だけ） → (2) 動く波の法線 → (3) 波打ち際。

**段階 1（済）**: `MaterialLayer::LiquidSettings`（浅瀬の色、色の変わる深さ、透ける深さ）。`CompositeLayer.hlsl` の Liquid の分岐で、水深（m）= (水位 − 下地) × ハイトの全幅 から、色を `exp(-深さ / 色の変わる深さ)` で浅瀬の色へ寄せ、ベースカラーの合成の重みに `1 − exp(-深さ / 透ける深さ)` を掛ける。`LayerConstants` に `liquid0` / `liquid1` を足した（C++ 側と揃える）。保存は `layer.liquid`（Liquid のときだけ書く）。構造体の既定は 0 / 0 で、古いファイルは今までと同じ見た目。新規の既定は `kDefaultLiquidLayer`（8 m / 2 m、ベースカラーも深い青へ）。

検証: Debug ビルド（警告 0）、起動時の DXC（`CompositeLayer.hlsl`）。西伊豆の地形の出口の手前へ Liquid を差した複製（`data/Test/sea/`。水位 0.33）を撮り、汀線に明るい青緑の帯が出て沖が青くなることを確認（`data/screenshots/sea_05.png`）。西伊豆は岸が急なので帯は細い。プロパティの行の `--screenshot-ui` は未実施。

**段階 2（済、2026-10-04 05:20）**: 動く波。

- 水面の範囲は **Surface のアルファ = 1 − 水面の被覆**で持つ（`CompositeLayer.hlsl`。今までは常に 1 を書いていて未使用だった）。既定の 1 が「水なし」なので、アルファを 1 で書くパスがあっても水を消す側に倒れる。Liquid は 0 へ、上に重なるレイヤーは 1 へ、重みで寄せる。新しいテクスチャは足していない。
- 波の設定は `LiquidSettings`（`waveStrength` / `waveScaleMeters` / `waveSpeed` / `waveDirectionDegrees`）。合成には使わず、`Application::PrepareWater` が毎フレーム最初の有効な Liquid から `PreviewRenderer::SetWater` へ写す。`MeshConstants` の空き（pad0 / 1 / 2 / 5 / 7）を `waterTime` と波の 4 値に当てた（大きさは変えていない。HLSL と C++ を揃える）。
- `MeshPbr.hlsl` の `WaveHeight` / `WaveSlope`: 波長を 0.37 倍ずつ小さくした勾配ノイズ 4 段を、向きを振りながら流す。速さは `1.25 × √波長`（深水波）。1 画素の幅より細かい段は消す。傾きは中心差分（水面の画素で勾配ノイズ 16 回）。強さ 1 で傾き 0.3 前後。
- 注意: 波の値を動かしても合成に効かないが、プロパティの変更はグラフの版を上げるので合成はやり直す（重いシーンでスライダが重い。縦断・バンクと同じく版を上げない経路に分ける余地がある）。時刻は 1 時間で巻く（その瞬間だけ模様が跳ぶ）。

検証: Debug ビルド（警告 0）、起動時の DXC（`MeshPbr.hlsl` / `CompositeLayer.hlsl`）。`data/Test/sea/` を撮り、波が水面にだけ乗り、陸には出ないこと、太陽のきらめきが出ることを確認（`data/screenshots/sea_07.png`）。**動いていること自体は静止画なので未確認**。プロパティの「波」節の `--screenshot-ui` も未実施。

**色の既定の見直し（2026-10-04 05:40）**: ユーザーから「緑っぽい」。最初の浅瀬の色 (0.03, 0.14, 0.15) は参考画像から測らずに「青緑」として目分量で置いたもので、G と B がほぼ同じだった。参考画像の海を測ると、沖は sRGB (13, 28, 47)〜(16, 37, 71)、岸の近くは (61, 87, 104)〜(68, 96, 113) で、どこも青が一番強い。浅瀬の色を (0.04, 0.10, 0.15)、ベースカラーを (0.005, 0.015, 0.035) に変えた。画面の色には空の映り込みが乗るので、測った値そのままではなく色相だけを合わせている。

**既定は「澄んだ外洋」（2026-10-04 06:10、ユーザー指定）**: ベースカラー (0.003, 0.012, 0.04)、浅瀬の色 (0.03, 0.09, 0.15)。水の種類ごとの目安は [nodes.md](../reference/nodes.md) の Liquid。プリセットとして選べるようにする案は出したが、未実装。

**段階 3（済、2026-10-04 08:30）**: 波打ち際。

- **水の場**: `MaterialTextureSet::water`（R16G16_FLOAT、合成解像度）。x = 水際からの符号付き距離（m。水の中が正）、y = 符号付きの水深（m。陸は −水位からの高さ）。一番下のレイヤーが「水なし」（−10000）で埋め、Liquid がマスクの中に y を書く（`CompositeLayer.hlsl`。UAV の番号は `mountain2.y`）。作成・解放・状態遷移は他の 4 チャンネルと同じ所へ足した。
- **水際からの距離**: `MaterialEvaluator::ApplyWaterDistance`（`CompositeWater.hlsl`）。Liquid の合成の直後に走る。作業用の格子（合成解像度以下、上限 2048、R32G32_FLOAT 2 枚。Liquid があるときだけ作る）でジャンプフラッディング（CsSeed → CsJump × log2 → CsResolve）。種は格子の中心ではなく、隣との水深の線形補間で求めた符号の変わる点。全部 UAV のまま読み書きし、パスの間を UAV バリアで区切る。距離の上限は 2000 m。
- **描画**（`MeshPbr.hlsl` の `SampleShore`）: 位相 = 距離 / 間隔 + 時刻 × 3 m/s / 間隔 + 岸に沿った揺らぎ（勾配ノイズ）。水の中は位相の前縁が切り立つ泡の筋（岸へ近いほど濃い）と、水深 0.25 m 未満の縁の泡。陸の側は、同じ位相で「着いてすぐ上がり、ゆっくり引く」高さまで水の膜（ラフネス 0.08）と先端の泡、届く範囲の濡れ（色 × 0.55、ラフネス 0.35 へ）。`MeshConstants` の末尾に `materialWaterIndex` と波打ち際の 4 値（32 バイト）を足した。
- 設定は `LiquidSettings` の `shoreFoam` / `shoreRunupMeters` / `shoreSpacingMeters` / `shoreWidthMeters`。構造体の既定は泡 0・高さ 0（古いファイルは波打ち際なし）、新規の既定は 0.6 / 0.4 m。
- **波の見直し**: 段を 4 → 6 に増やし、画素より細かくて消した段の割合からラフネスを広げる（`WaveFilteredFraction`）。遠くの水面が鏡になって太陽の反射が細い線になるのを和らげる。

検証: Debug ビルド（警告 0）、CTest 6 件、起動時の DXC（`CompositeWater.hlsl` の 3 つ、`MeshPbr.hlsl`、`CompositeLayer.hlsl`）。**遠浅の浜の検証地形**を作った（`data/Test/sea/sea_beach.tgscene`。西伊豆のハイトマップを標高差 60 m に潰し、Heightmap Blur〔14 m × 3〕→ Liquid〔水位 0.45〕→ Output。元のハイトが整数 m の階段なので、ぼかさないと汀線が段になる）。泡の筋が岸の形に沿って数本並ぶこと、浜に濡れた帯と先端の白い線が出ること、浅瀬の透けを確認（`data/screenshots/beach_03_1.png`）。約 1 秒空けた 2 枚で、水面だけが変わり陸は変わらないこと（差分の平均 16.7 対 1.4）を確かめ、動いていることを確認。プロパティの `--screenshot-ui`、GPU ベースバリデーション、既存シーン（Liquid を持つエベレストなど）の見た目が変わらないことの確認は未実施。

**ばらばらに寄せる波と引く波（2026-10-04 09:30、ユーザー依頼「波の幅が一様ではなく場所によってばらばらに押し寄せるのは難しいか。引く波も欲しい」）**: `SampleShore` を書き直した。

- 位相の整数部を「波の番号」として、番号ごとにずらした勾配ノイズ（`ShoreWaveStrength`。区間の大きさは間隔 × 2.5）で岸に沿った強さを決める。水の中の筋は強さの 2 乗を掛け（弱い区間で途切れる）、寄せ返しは同じ強さで届く高さを 0.25〜1.25 倍にする。位相のずれも 1.5 周期まで広げ、筋が岸に対して斜めになり間隔がばらつく。
- 沖の向きは、距離の画面微分（`ddx` / `ddy`）をワールドの XZ の傾きへ直して取る（UV とワールドの対応に依らない）。水の膜の泡の模様（`lace`）を、這い上がる間は陸へ 2.5 m、引く間は沖へ 6 m 流す。浅い水（水深 0.6 m 未満）にも同じ模様を乗せる。
- 引いた跡（この波が届いた高さまで）は `sheen` としてラフネスを 0.14 へ寄せ、引くにつれて戻す。
- プロパティは増やしていない（ばらつきの量は固定）。

検証: Debug ビルド（警告 0）、起動時の DXC。浜の検証シーンを寄りで 3 枚（約 1.3 秒おき。`data/screenshots/beach_04_0〜2.png`）。泡の筋が輪ではなく途切れた弧になり、区間ごとに位置が違うこと、コマの間で筋が岸へ進み、岬の先に寄せた波が出ることを確認。**引く波の泡が沖へ流れる動きそのものは、静止画では判断できず未確認。**

残り・気になる所:
- 水面に、細い線で囲んだような反射の模様が残る（太陽の点のきらめきではなく、環境の明るい帯の映り込みが等値線になっている様子）。原因は未特定。
- 沖の波（段階 2）の向きは一様のまま。岸へ近づくにつれて岸へ向ける処理（距離の傾きとの混合）は入れていない。泡の筋だけが岸へ向かう。
- 寄せた波の水の膜は色を変えず、ラフネスだけを下げている。波の法線も乗らない。
- 波・波打ち際の値を動かすと合成をやり直す（版を上げない経路に分ける余地）。
- Lake / River の水面には波も波打ち際も乗らない（Surface のアルファと水の場を書くのは Liquid だけ）。

## Liquid を「水」セクションへ（2026-10-04 02:50）

ユーザー指定。「ノードを追加」のメニューの並び（`ApplicationGraphPanel.cpp` の `section`）だけを変え、Liquid を「合成」から「水」の先頭へ移した。ノードの定義・保存形式・色は変えていない。検証: Debug ビルド（警告 0）。メニューは右クリックで開くので目視は未実施。

## 出口ノードの表示の切り替えをシーン階層へ移す（2026-10-04 02:35）

ユーザーとの相談（「シーン階層に地形の各 output を子階層として出して表示・非表示するのはどうか」「ノードの目は使わないので消してよいのでは」）で決めた。

- `DrawSceneHierarchy`（`ApplicationGraphPanel.cpp`）: グラフの行の下に、そのコンポーネントの出口ノード（`IsDisplayOutputKind`）の行を並べる。目は `ToggleOutputDisplay`（Ctrl で単独表示）、網は `ToggleOutputReference`。状態は今までと同じ `m_hiddenOutputs` / `m_referenceOutputs` で、描画側は変えていない。保存しないのも同じ（ユーザー了承）。
- 行のクリックは `OpenComponentEditor` + `m_pendingSelectGraphNode`。今までの保留の選択は「すでに何か選ばれていれば譲る」だったので、`m_pendingSelectReplace` を足して選択を外してから選ぶ。グラフのパネルが前面に無いフレームでは選択が付かず、要求は残る。
- 畳む三角は `m_hierarchyOutputsOpen[2]`（保存しない）。
- ノードの見出しの目と網は削除。隠している出口の名前を落とす表示は残した。Display メニューの「Show All」と警告色もそのまま。

検証: Debug ビルド（警告 0）。西伊豆のシーンで `--screenshot-ui`（`data/screenshots/ui_hierarchy_outputs.png`）を撮り、地形グラフの下に Output / Model Output / Mesh Output、雲グラフの下に Cloud Output が並び、目・網・名前の列が揃うことを確認。目や行のクリック、畳む操作は起動引数で再現できないので未確認。

## 縦断ポイントをビューポートで挿入するショートカット（2026-10-03 20:48）

ユーザー依頼。`HandleRoadProfileInput` に V キーを足した（`ApplicationRoadPath.cpp`）。

- カーソルに一番近い中心線上の位置（ドラッグと同じ画面上の最寄り）へ `AddVerticalPoint` し、選ぶ。高さのずれは `centerline − base`（今の設計の高さ）にして、置いた瞬間に道路が地形の高さへ跳ばないようにした（縦断曲線長は既定の 50 m なので、近くの形は少し変わる）。
- キーは V（Vertical）。Ctrl + V はパスの貼り付けなので修飾キーなしのときだけ。菱形の上（重ねない）、ドラッグ中、フライ中（右ボタン）、テキスト入力中は受けない。カーソルと中心線の距離の上限は付けていない（寄ると路面が画面上で広く、画素の閾値が合わないため）。
- 右下の操作案内（`ApplicationPathEdit.cpp`）に、Road Path のときだけ V の行を足した。
- **挿入の印（21:20、ユーザー依頼「挿入前にここに点が入る、という印がほしい」）**: V は、押している間（`viewportInsertArmed`。ユーザー指摘「V も押している間表示のほうがいい」で 2026-10-04 00:10 に変更。最初の版は中心線の近くで常に出していた）のフレームに入る位置を `RoadProfileEditState::viewportInsertFrame / viewportInsertDistance` へ控え、`DrawRoadPathOverlay` が同じフレームのときだけ中を透かした菱形を描く（入力が呼ばれないフレーム〔Alt 中など〕に残さないためフレーム番号で持つ）。挿入は V を離したとき、Esc でやめる。構えの間は真を返してパスの編集に渡さない（Esc がパスの選択を外さないように）。Ctrl（パスの点の追加・挿入）は `DrawPathOverlay` で、線の上なら `hoverEdgeT` の位置、空いた所ならカーソルの下の地形に中を透かした点を描く。起点からの仮の線も、線の上ではカーソルではなく印へ引くようにした。

検証: Debug ビルド（警告 0）。キーとカーソルの操作は起動引数で再現できないので実機の目視は未実施。

## 縦断ポイントをビューポートで動かす（2026-10-03 09:10）

ユーザー依頼。plan.md の「残り」にあった縦断ポイントのビューポート操作のうち、移動を実装した（追加は縦断図かボタンのまま）。

- `Application::HandleRoadProfileInput`（`ApplicationRoadPath.cpp`）。ビューポートのパス編集（`HandlePathInput`）より先に呼び、菱形の上にいる / 掴んでいる間は真を返してパスにクリックを渡さない（パスの点やギズモをドラッグ中は逆に横取りしない）。状態は `RoadProfileEditState` の `viewport*`（縦断図の `dragging` とは別。図は自分のボタンが非アクティブだと dragging を戻すため）。
- 操作は相談のうえ「ドラッグで道なり、Shift + ドラッグで高さ」。3D の点なので位置と高さを同時に割り当てると意図と違う方へ動くため。道なりは中心線を 2 m ごとに投影した線分列の最寄り、高さはポイントを通る鉛直線とカーソルのレイの最近接（`ViewportMouseRay` を `ApplicationUiHelpers.h` に足した）。
- アンドゥはビューポートの画像がアクティブな間 1 段に畳まれる（パスの点のドラッグと同じ仕組み）。Road Path を選んでいる間は下流の路面を作らないので、ドラッグ中の重さは中心線の評価だけ。

ユーザーから「縦断ポイントの移動が重い」。原因は曲線の計算ではなく、縦断・バンクの編集が `m_graph.MarkDirty()` でグラフの版を上げていたこと。版が上がると Model Scatter の点の評価器（`ApplicationModelPanel.cpp` は TerrainRevision が変わると無条件に組み直す）と本体のスタックが毎フレーム組み直される。縦断・バンクは路面（`PrepareRoadMeshes` が毎フレーム読む）にしか効かないので、プロパティ側もビューポート側も `MarkDocumentChanged(false)` だけにした（平面の点の編集は従来どおり版を上げる）。中心線の計算自体は 1 フレームに 3 回（入力・重ね描き・縦断図）走るが、5.6 km で 1 ms に満たない。

検証: Debug ビルド（警告 0）。マウス操作は起動引数で再現できないので実機の目視は未実施。

残り: バンクポイントのビューポート操作、菱形の右クリックからの追加。

## 取り込んだ点列をクロソイドの制御点へ変換（2026-10-03 07:45）

ユーザー依頼「西伊豆の道路は JSON から取り込んだので点が多い。クロソイドの制御点に変換できるか、ボタンでできるか」。「選択した鎖」に `変換の許容誤差`（m）と `クロソイドの制御点に変換` のボタンを足した。

- `graph/PathFit.h/.cpp`: `FitClothoidControlPoints`（実寸の折れ線 → 制御点。位置だけ、テスト用）と `FitStrandToClothoid`（鎖の置き換え）。進め方は [path.md](../design/path.md) の「クロソイドの制御点への変換」。IP を探す閾値は持たず、Douglas–Peucker → 角の押し出し → 誤差で足す → 余りを減らす、の 4 段。
- 鎖の 1 本のエッジだけを選んでいても、置き換えるのはそのエッジが属する鎖全体。両端の点は残し、内側は作り直す。属性は元の最寄りの点から、エッジの設定は先頭のエッジから引き継ぎ、クロソイド・丸め 1.0・経路探索なし。置き換え後はその鎖を選び直し、トーストに点の数と最大のずれを出す。
- 速さ: 最初の版は元の点 × 標本の総当たりで 1 回 1〜3 秒かかった。線分を格子に入れ、間引きの判定を消した角の周りだけで行うようにして 473 点で 0.1 秒以下。
- 「この鎖を再計算」はユーザーが見つけられなかった。鎖（線）を選び、かつ経路探索が「なし」以外のときだけ出るため。今回のボタンは鎖を選べば常に出す。

検証: Debug ビルド（警告 0）、CTest（`tests/PathFitTests.cpp`: 直線 → 円弧 → 直線で数点に収まり誤差が許容内、鎖の置き換えで両端と分岐が残る、閉じた輪は拒む）。西伊豆の道路（473 点）を Release の確認プログラムで変換し、許容誤差 2 m で 90 点（最大 1.94 m）、3 m で 71 点、5 m で 62 点。2 m の結果で道路を置き換えた地形（`data/Test/road-select/nishiizu_fit.tgterrain`）を開いて、路面の形と中心線を目視。ボタン自体のクリックは起動引数で鎖を選べないので実機では未確認（同じ関数をテストが呼ぶ）。

続けてユーザー依頼「Road Path で点を選んでいるとき F でそこへフォーカスしてほしい」。`HandleCameraShortcuts` の F で `SelectedPathWorldCenter`（選んだ点、鎖なら両端と内側の点の重心）があればそこへ `Camera::Focus`、無ければ地形の中心。右下の案内に F を足した。キー操作は起動引数で再現できないので実機では未確認（ビルドのみ）。
さらに「F で寄せたあと近くまでズームできない」。軌道の距離の下限（`kMinDistance × SceneScale`、4km の地形で 200m）と近クリップ（40m）が原因。下限を倍率の 1/200（1m）にし、`AutoNearZ` を「距離 × 5%」を比例値と 0.02m で挟む形にした（[rendering.md](../design/rendering.md) の表）。遠くにいるときの見え方は変わらない。寄ると遠景の深度の刻みが粗くなる（逆 Z ではない）ので、気になる場面が出たら逆 Z 化を検討する。

残り: 直線 → 円弧 → 直線で理論上の最小は 5 点だが 7 点になる（接線長を作る補助点の置き方が最適でない）。元の点列の GPS のゆれが残るので、取り込み時に先に軽く平滑化する余地がある。

## 道路の鎖の途中を選んだら下流を作らない（2026-10-03 06:45）

ユーザー指摘「Road Path を選んだときはカーブだけ見えていてほしく、Road Mesh は出ていてほしくない（再計算も重い）。けれど Mesh Output があるので難しい」。Mesh Output の表示フラグを自動で下ろすのではなく、**選択したノードより下流の帯は作らず描かない**規則にした（相談のうえ、トグルは置かず常時）。

- `CompiledRoadMesh::chain` に鎖の順（Road Path → Road Mesh → 路肩と区画線を繋いだ順。終端は含めない）を足した。shoulders / markings は種類ごとに分けてあるので、どちらが先かはここでしか分からない。
- `Application::PrepareRoadMeshes` で、`m_selectedGraphNode` が鎖の中にあればその次以降を省く。Road Path なら鎖全体（カーブはビューポートの重ね描きがそのまま出す）、Road Mesh なら区画線と路肩、Shoulder ならその外側。省いたノードのキャッシュ・状態（`m_roadNodeStatus` は前のフレームの値を残す）・Mask Mesh の足跡は触らず、足跡の読み手は生かしたまま更新だけ止める。選択を外すとキーの比較で 1 回だけ作り直す。
- 表示フラグ（`m_hiddenOutputs`）とリファレンス表示には触れない。他の Road Path の鎖には影響しない。

検証: Debug ビルド（警告 0）、CTest（鎖の順のテストを追加）。実アプリは下の「検証」参照。

残り・注意: Road Mesh や Shoulder を選んで幅・断面を触っている間は、選んだノードまでの帯は毎フレーム作り直す（ドラッグ中だけ止めて離したら作る案は、必要になったら足す）。

## Mask Mesh と Road Path の Base（2026-10-02 20:25）

ユーザー依頼「道路メッシュをマスクにして植生を生やさない」。将来は車線数の変化や駐車場で幅が一様でなくなる、地形の均し（切土・盛土）のノードも作る、という前提で相談して決めた。

- **Road Path が最終出力の高さを読んでいた**（`m_renderer.Evaluator().Heightfield()`。移植時に表示用の `PathWorldPosition` と同じ換算を借りたもの）。Base を持つノードが最終出力を読むとグラフの順序が壊れ、均しが入ると中心線が路面の高さを読み直して浮いていく循環になる。最終出力を読む 5 か所を洗い出し、問題なのはここだけだった（表示・クリックの投影・レポートは最終出力でよく、Path の経路探索は既に Base を別評価器で読んでいた）。
- **直し方**: Road Path ごとに `RoadBaseSlot`（512² の非同期評価器）を持ち、`CompileLayersTo(roadPathId)`（Base までのレイヤー列。未接続なら変位 0 の平面）を評価して、その CPU 側のハイトを中心線が読む（`Application::PrepareRoadBaseTerrain` / `RoadBaseHeightfield`）。レイヤー列のハッシュ（`HashStackHeightState`）が同じなら点を動かしても評価し直さない。評価は配置の点の評価器と同じ列（本体の後、1 フレームに 1 本）。高さが届くまでは `BuildRoadCenterline` が `pending` を返し、前の形を保つ。
- **Mask Mesh**（NodeKind 59 / `maskMesh`、Mesh 入力 → Mask 出力、`MaskOpKind::Mesh`）: 中心線＋幅の近似ではなく、アプリが組み立てた路面と路肩の三角形を地形平面の UV へ写して焼く。置き場は `compositor::MeshFootprintStore`（Mask Mesh の ID がキー。ハッシュが変わったときだけ世代が進む。頂点に正規化ハイトも持たせてあり、均しノードが使う）。評価器は `SetMeshFootprints` で置き場を指し、op のハッシュに足跡のハッシュを混ぜる。アプリは世代が変わったら本体のスタックを改版し、配置の点の評価器は `footprintRevision` で追う。`CompileRoadMeshes` は Mesh Output に加えて Mask Mesh も終端として鎖を作る（`drawn` / `maskNodes`）。シェーダ `CompositeMaskMesh.hlsl` は Mask Path と同じ 8×8 ごとの間引き。
- **評価レポート**の「落ち着いた」判定に、Road Path の Base の評価器と足跡の世代を足した。

検証: Debug ビルド（警告 0）、DXC `cs_6_6`、CTest 6 件（Mask Mesh の鎖・op・置き場、Road Path の Base のコンパイルを追加）。西伊豆の実データで、(1) 既存シーンの評価レポートが `ok: true`、道路 5,663 m・三角形 140,594 で変わらず、(2) Shoulder に Mask Mesh（反転、余白 1 m）を繋いで 5 つの Scatter の分布に乗算したグラフ（`--open-graph`）で、インスタンスが 2,004,725 → 2,003,393（既存の Mask Path で既に道路沿いを除いているので差は小さい）、(3) 余白 3 m の Mask Mesh で赤い Surface を塗ったサムネイルで、足跡が路肩に沿って出ることを目視。`--screenshot-ui` でプロパティ（余白・フェザー・ガンマ・反転、状態の三角形数）を目視。検証データは `data/Test/mask-mesh/`。手で書くテストの地形ファイルは `uid` を元と変え、ノードの `component` は整数（文字列だと開けない）。

残り・注意: 足跡の三角形が多い（11 万枚）と 8×8 ごとの間引きでも全三角形を舐めるので、更に長い道路や複数の道路では CPU 側で格子に振り分けてから渡す方式に替える余地がある。Road Path の点の表示（`PathWorldPosition`）は最終出力の高さのままなので、均しを入れると点と中心線の高さが見かけ上ずれる（表示を Base に合わせるかは均しの実装時に決める）。雲・雪煙のマスクの評価器は足跡の世代を見ていない（Mask Mesh を雲の分布に使うことは想定していない）。法面のマスクは段階 3 の均しノードで。

## Mountain — 画像なしの山岳ソース（2026-10-02 18:33）

ユーザー依頼で、Heightmap のノイズ設定を知らなくても山岳地形を始められる専用ソースを追加した。

- Mountain（NodeKind 58 / 保存名 `mountain`）。入力なし、Result は既存の Material 型。既定は一辺 4000 m、換算幅 1200 m。寸法の伝播・プレビュー・バイパスは Heightmap と共通。
- シード付き非周期勾配ノイズに座標の歪み・方向への伸長・多段の尾根を重ねる。山の間隔、尾根、尖り、方向、長さ、うねり、細部、シードを調整する。侵食は後段の既存ノードに分ける。
- 既存の CompositeLayer のタイル評価に統合。GPU 定数とキャッシュキーに生成設定を追加し、法線の評価・RNM 合成・フレーム資源管理を共用。通常の画像とノイズは従来の分岐を通る。
- 保存はノード直下の `mountain` と既存の `scale`。新規追加、設定省略時の読み込み、カタログの初期値を共通化した。仕様は [file-format.md](../reference/file-format.md)、UI は [design-guide.md](../design/design-guide.md)。

検証: `cmake --preset x64` / Debug ビルド（警告 0）、DXC `cs_6_6`、CTest 6 件成功。Mountain → Droplet Erosion → Output のコンパイル・寸法伝播・バイパスを単体テストに追加。実アプリで初期値（起伏約 849 m）、別の形（約 1081 m）、侵食後（約 780 m）を描画・目視し、評価レポートはいずれもエラー・警告 0。保存後の再読み込みでハイトの最小・最大・平均が完全一致。`--screenshot-ui` でノードとプロパティ先頭を目視（下部の全設定をマウス操作する確認は未実施）。ノードカタログで生成設定 8 項目の範囲・既定値・単位と Result ピンを確認。検証データは `data/Test/mountain/`。

残り: 山頂や尾根を位置指定する機能は今回の範囲外。

## AI から扱いやすくする: 範囲と書き間違いの検出（2026-10-01 04:04）

「LLM が自分で書いて自分で直せる」まで進めた。残っていた (a) 書き間違いを知らせる、(b) 値の範囲と単位をカタログに出して入力チェックと同じ元にする、の 2 つ。

- (a) 読み込みの検査: `ReadGraph` で、読んだ設定を `WriteGraph` で書き戻してファイルの値と比べる（`DiffReadGraphJson`）。参照（テクスチャ等）は読んだときの JSON を覚えて書き戻す。`io::SetGraphReadIssueSink` を設定したとき（評価のレポートだけ）比べる。アルブラ峠で誤検出 0。
- (b) 範囲: 約 360 か所の `Property*` を記述表へ移す代わりに、`ui::SetPropertyRecorder` でヘルパーに渡った範囲・既定値・書式を記録する。ノードの設定の描画を `Application::DrawNodeProperties` に切り出し（中身は変えていない）、画面外のウィンドウでノードの複製を描く（`ApplicationProbe.cpp`）。行と保存のキーは値を少し動かして `io::WriteNodeJson` の差で対応づける。UI が局所変数に写して描く行（列挙のコンボ）はポインタが描画後に無効なので、ノードの中かスタックの外を指す行だけ動かす（`CanTouchProperty`）。条件付きの行はオン・オフと列挙（JSON を書き換えて `io::ReadNodeJson` で読み戻す）を切り替えた状態を 2 段・80 状態まで辿って拾う。
- カタログは 53 種類・523 設定に範囲が付く。対応づかない行は `unmappedRows`（列挙のコンボと解像度の選択肢など）。出力は UI を描くためアプリの起動が要るようになった（Debug で約 100 秒）。
- レポートは、落ち着いてから 1 フレームで全ノードの行を描き、UI の範囲の外の値を警告する。
- ついでに、ノードの定義表の宣言数（57）が要素数（54）より多く、名前の空の定義が混ざっていたのを直した（`static_assert` で再発を防ぐ）。
- 途中で 2 回、nlohmann::json の一時オブジェクトの `items()` を range-for で回してアクセス違反を起こした（`flatten().items()` と `EnumFieldsOf(...).items()`）。変数に受ける。

検証: Debug ビルド（警告 0）、CTest 6 件。誤りを混ぜたグラフで、知らないキー・型違い・使えない列挙名・範囲外（フェザー -50）をノード ID とキー付きで検出。**アルブラ峠の実データで UI の範囲の外の値が 9 件見つかった**（Mask Levels の白点 2 / 1.25、Mask Height の最低標高 -200、Mask Noise のオフセット 71〜131）。エディタでそのノードを選ぶと値が丸まり見た目が変わりうる。データを直すか UI の範囲を広げるかは未判断（触っていない）。

未対応: 数値の選択肢（解像度など）の取りうる値。範囲が状態で変わる行は最初の状態の値。ウィンドウなしの起動。

### 試用（2026-10-01 04:17）

この会話の経緯を知らないエージェントに、カタログとファイル形式の説明だけを渡して、ノイズから山の地形（4 km・起伏約 1000 m、侵食、傾斜と標高のマスクで岩・草・雪を塗り分け）を書かせた。**2 回の評価で完成**（1 回目から `ok: true`、2 回目で警告 0、起伏 959 m）。`data/Test/dogfood/`。挙がった引っかかりのうち、次を直した。

- 既定値のとき保存しないキー（`scale.baseElevation` が 0）を「知らないキー」と誤検出していた。書き戻しに無いキーは、値を変えて読み直して結果が変わるかで確かめる。
- ノードの説明が無い → 追加メニューの説明を定義表（`NodeDefinition::description`）へ移し、メニューとカタログが同じ文を読む。
- 標高差の上限が既定のサイズでの値（512 m）で出ていた → `rangeDependsOn`（数値の行を 1 つずつ端の値にして描き直して求める）。
- レイヤー / マスクのノードの既定値が全種類ぶんの設定で長すぎる → UI の行が無い設定の塊を除く（408 KB → 215 KB）。`layer.kind` は出さない。
- `parameters[].default`（UI のリセット値）と `defaults` の食い違い → `default` を実際の既定値にし、違うときだけ `uiResetValue`。
- `layer.channels.2` を列挙と取り違えていた → 配列の要素は列挙とみなさず、`channels` は選択肢の部分集合として出す。
- 何が効くかわからない（`geometry` と `scale`、Mask ピンと `layer.mask.source`、`channels`、Mask Height の基準）→ file-format.md に書いた。
- `counts` に雲のノードが混ざる → `terrainNodes` / `cloudNodes`。

残した指摘: マスクの被覆率などノードごとの評価結果（マスクが効いていないことに気づけない）、列挙のコンボの行の表示名と保存のキーの対応、ノードの種類の選び方（侵食ノードの重さなど）の手引き。

## AI から扱いやすくする: ノードカタログ（2026-10-01 03:34）

3 段のうち (3) の第 1 段。`--dump-catalog <out.json>` で、種類ごとの保存名・表示名・ピン（名前と型）・既定の設定・列挙のキーの取れる値を書く。形式は `docs/reference/file-format.md` の「ノードカタログ」。

- `io::NodeCatalog()`（`ProjectIo.cpp`）。既定の設定は、種類ごとにノードを 1 つだけ置いたグラフを `WriteGraph` に通して作る（保存形式とずれない）。
- 列挙は、カタログを作る間だけ `EnumName` に渡った表と書いた値を記録し、既定値の JSON の文字列と一致して表が 1 つに決まるキーを出す。最初は「表に含まれるか」で判定して、`layer.channels` の `"surface"` をレイヤーの種類と取り違えたので、書いた値との一致に改めた。
- `Main.cpp` でアプリの初期化より前に処理して終了する（ウィンドウ・GPU なし）。

検証: Debug ビルド（警告 0）。56 種類を出力（約 300 KB）。全種類で「列挙のキーの既定値がその選択肢に含まれる」ことを確かめ、不一致 0。Lake のピン（Base / Water Mask → Result / Lake / Depth / Water Level）と Shoulder の `shoulder.side` / `shoulder.shape` を目視。カタログ自体の単体テストは無い（`ProjectIo.cpp` は GPU に依存するのでテスト用ライブラリに入らない）。

未対応: 値の範囲と単位（プロパティ UI の `Property*` の中にしか無い。記述表を作って UI と共有するのが次の段）。`EnumName` を通さずに書く設定（Road Path の曲線の種類、Lane Marking の線の種類など）と、既定で書かれない値は列挙として出ない。

## AI から扱いやすくする: 評価のレポート（2026-10-01 03:17）

3 段のうち (2)。`--evaluate-report <out.json>`（と `--report-thumbnail <out.png>`）で、シーンを開いて評価が落ち着くまで待ち、結果を JSON に書いて終了する。形式は `docs/reference/file-format.md` の「評価レポート」。

- 実装は `src/app/ApplicationReport.cpp`（`EvaluationSettled` / `WriteEvaluationReport`）。フレームループの `--screenshot` の後で判定する。
- 落ち着いた判定: 本体の評価の版がグラフスタックに追いつき、`IsEvaluating` / `HasPendingPostprocess` が偽、雲・雪煙のマスクが Idle、全配置の点が `Ready` で数の読み戻し済み、が 10 フレーム続く。これまでの `evaluationIdle` は版の一致と配置を見ていなかった。600 秒で打ち切る。
- 警告とエラーは `PushStatus`（ログのシンク）で読み込みの前から溜める。ノードごとの問題は、扱えない種類・循環・道路の状態（`m_roadNodeStatus`）から作る。テクスチャのリンク切れ、マテリアル / モデルのエラーも拾う。
- シーンの部品の展開（`ExpandSceneComponents`）で、ID を先頭から振り直すのをやめ、重ならない限りファイルの値を使うようにした。これまでは手で書いた ID（例: 9001）がレポートでは別の番号になり、ファイルと突き合わせられなかった。アプリで保存したファイルはもともと振り直し後の番号なので、既存シーンの ID は変わらない（赤岳の地形 147 ノード・雲 2 ノードで確認）。グラフをシーンに重ねて開く `LoadSharedAsset` の付け替えも同じ方針にした。

検証: Debug ビルド（警告 0）、CTest 6 件（`scene-components` に ID を保つテストを追加）。アルブラ峠で `ok: true`、インスタンス 69,527、道路・路肩・区画線の三角形 200,528、標高 1,799〜3,324 m、サムネイルを目視。17 フレーム目で書いたものと 69 フレーム目まで待ったもので、ハイトの統計・数・配置が完全に一致した（判定が早すぎない）。ピン名の誤りと未知の種類を混ぜたグラフで、終了コード 2、ファイルと同じノード ID のエラー、ピン名の一覧付きの警告を確認。赤岳のシーンに `--open-graph` で同じグラフを重ねても、同じ数とファイルと同じノード ID が出ることを確認。

未対応: ウィンドウは開く（D3D12 のスワップチェーンを外す改修は未着手）。`--open-graph` 単体（シーン無し）では開けない（グラフの一時プレビューはシーンを要る）。ノードごとのエラーは今ある状態だけで、ノードに結び付いていないログはノード ID を持たない。

次: (3) ノードカタログ（`--dump-catalog`）。

## AI から扱いやすくする: リンクをピン名で書く（2026-10-01 03:07）

ユーザーと相談し、アプリを AI（LLM・スクリプト）から扱いやすくする作業を 3 段で進めることにした。(1) ファイル形式でピンを名前で指せるようにする、(2) UI なしでグラフを評価して結果を JSON で返す CLI（`--evaluate` 相当、エラー・寸法・メッシュ数・三角形数、サムネイル）、(3) コードから生成するノードカタログ（ピン・enum・既定値、後で範囲と単位）。enum の文字列化と省略値の既定値埋めは既にできていたので、(1) はピンの指定だけが残りだった。今回は (1)。

- `io::NormalizeGraphJson`（`src/io/GraphJson.cpp`）を新設。`from` / `to` の `[ノード ID, ピン名 か 番号]` を `start` / `end` のピン ID に直し、省いた `inputs` / `outputs` とリンクの `id` を振る。可変入力（Cloud Merge / Model Merge）は番号付きの名前で足す。解決できないリンクはピン名の一覧付きで警告して捨てる。
- シーンの部品の展開（`ExpandSceneComponents`、ID を付け替える前）と `ReadGraph`（`.tgproj` と部品の取り込み）の両方の入口で呼ぶ。保存は従来の形のまま。
- ノードの定義表（ピン表と `kNodeDefinitions`、`FindNodeDefinition*`）を `NodeGraph.cpp` から `src/graph/NodeDefinitions.cpp` へ移した。評価や GPU に依存しないので、io のテスト用ライブラリにも入れられる。ピン名の照合は `graph::FindPinDefinitionIndex`。
- `NodeGraph::Replace` で捨てたリンクの本数を警告するようにした（これまで黙って消えていた）。

検証: Debug ビルド（警告 0）、CTest 6 件（`unit` に全ノードのピンがラベルで一意に引けるテスト、`scene-components` に正規化のテストを追加）。アルブラ峠の地形（165 ノード・236 リンク）を、ピン ID を消してピン名のリンクに書き換えたコピー（`data/Test/pinname/`）をアプリで開いて保存し直し、元のファイルとノードの並び順で突き合わせて、リンク 236 本と全ノードの設定が一致することを確認した（警告 0）。グラフが同一なので描画の目視はしていない。

次: (2) の評価 CLI。読み込みの警告（今回のリンクの警告を含む）も、ログではなくレポートの JSON に構造化して入れる。

## 起動直後のデバイスロストの原因を直す（2026-09-30 16:23）

ユーザーから「ファイルを開くとデバイスが失われることがある。続けて開くと起きやすい」と報告（2026-09-29 の件と同じ。DRED の記録は空）。Release でアルブラ峠を 8 回起動して 4 回再現（どれも 4〜5 秒、境界マテリアルの画像を読んだ直後）。

- 一時的に、`TG_CHECK_HR` と投入・PSO 作成の後でデバイスの状態を確かめる計測を入れた。最後の `ExecuteImmediate` の後までは正常で、次の `CreateDefaultBuffer`（名前 `GeneratedMesh`）で失われていた。大きさが 13628934286525582288 などのでたらめな値だった。
- 原因は `ApplicationRoadMesh.cpp` の路肩のループ。`cache.shoulders.emplace_back()` で vector が付け替わり、先に作った項目の `item.geometry` と `edges[side].strip` が解放済みのメモリを指していた。Debug では解放済みが 0xDD で埋まり、大きさが 0 になって飛ばされるので起きなかった。
- ループの前に `cache.shoulders.reserve(compiled.shoulders.size() * 2)` を入れた（路肩 1 つにつき帯は左右 2 本まで）。計測は外した。

検証: Release でアルブラ峠・西伊豆を各 12 回起動し、デバイスロスト 0 回（修正前はアルブラ峠 8 回中 4 回、計測入りで 8 回中 3 回）。西伊豆の撮影で路肩が描かれていることを確認。Debug ビルド（警告 0）、CTest 6 件。**未確認**: アプリの中でシーンを続けて開く操作での確認（起動の繰り返しで確かめた）。

## LOD を画面に映る大きさで切り替える（2026-09-30 07:53）

ユーザーと相談し、配置モデルの LOD の切り替えをカメラからの距離から画面サイズへ変えた。これまでも距離をモデルの寸法と株の倍率で伸縮させていたので、画角が一定なら画面サイズと同じ。抜けていたのは画角（0.2〜1.5 rad で tan が最大約 7.5 倍変わる）で、望遠で遠景を写すとインポスターのまま大きく映っていた。

- `ModelAsset::lodScreenSizes`（画面の高さに対する最大寸法の割合）に置き換えた。`LodStartDistance(asset, lod, fovY)` で等倍の切り替え距離へ直し、`InstanceCulling.hlsl` はこれまでどおり距離で比べる（シェーダは変えていない）。影のカリングも本描画のカメラの位置と画角で選ぶ。
- 既定値は、基準の画角 45°（`kLodReferenceFovY`）で以前と同じ距離（最大寸法の 4 倍から 3 倍ずつ、300 m で頭打ち）になる画面サイズ。
- 旧形式の `lodDistances` は読み込むときに 45° で換算する。`data/` の `.tgmodel` 24 件（ごみ箱の 1 件を含む）は、FBX の寸法をアプリと同じ読み込み処理で測る一時ツールで書き換えた。変換前は `data/Test/lod-distances-backup-20260930.zip`。`.tgscene` には距離が入っていなかった。
- 解像度は含めていない（撮影の解像度で LOD を変えない）。必要になったら選べるようにする。

検証: Debug ビルド（警告 0）、CTest 6 件（`model-import` に画角を狭めると切り替え距離が伸びるテストを追加）。アルブラ峠のシーンを撮影して描画を確認し、`--screenshot-ui` でモデルのプロパティの「LOD1 の画面サイズ 30.18 %」の行を確認した。**未確認**: 変更前後の LOD の色分け表示の比較と、焦点距離を変えたときの切り替わり方の目視。

## GPU のデバイスロストで落ちないようにする（2026-09-29 06:41）

ユーザーから「nishiizu.tgscene を開くとクラッシュする」と報告。イベントログでは Release の同じ場所（0x2b1907）のアクセス違反。Release に一時的に PDB を付けて dbghelp で引くと `imgui_impl_dx12.cpp` 573 行（フォントのテクスチャの一時バッファの Map）だった。その直前に GPU のデバイスが失われていて（0x887A0020 = DRIVER_INTERNAL_ERROR）、作れなかったバッファ（Release では IM_ASSERT が無効）を Map して落ちていた。

- `Device::CheckDeviceRemoved`: フレームの初めと ImGui を描く前に確かめ、失われていれば理由と DRED（実行途中のコマンドリストの命令の履歴と PIX マーカー、ページフォールト）をログと `%LOCALAPPDATA%\terrain-graph\device-removed-*.txt` に書き、描画を止める。ImGui は描かない（落ちない）。
- DRED（auto-breadcrumbs・ページフォールト・breadcrumb の文脈）を常に有効にした（デバイスを作る前）。
- アプリは一度だけメッセージで「起動し直してください」と記録のパスを知らせ、以降は CPU を回し続けないよう休む。撮影・書き出しのモードではメッセージを出さず、終了コード 1 で終える（待ち続けないように）。

原因は未解決（plan.md の「見つけている課題」に記録）。頻度は 12 回中 1〜10 回と揺れ、今日の作業の前のコミットでも起きた。DRED の記録には実行途中のコマンドリストもページフォールトも無い。

検証: Debug / Release ビルド（警告 0）、CTest 6 件。Release で西伊豆 12 回・アルブラ峠 12 回を起動し、デバイスロストが起きても異常終了 0 回、記録ファイルが書かれることを確認。一時コードで `ID3D12Device5::RemoveDevice` を呼び、撮影モードで終了コード 1 で終わり、異常終了しないことを確認（一時コードは外した）。Release の PDB の設定も元に戻した。**未確認**: 通常の起動でのメッセージの表示（窓を隠して動かしたため見ていない）。

## イヌツゲの樹形を自然にする（2026-09-29 05:10）

ユーザーから「イヌツゲのモデルがちょっと丸すぎる」と指摘。`render_preview.py` で見ると、房を 3 段の輪に等間隔で並べていて（下 9・中 7・上 3、大きさのばらつき ±10 %）、左右対称のお椀形になり、各房がカードを球面に並べた殻なので泡のように見えていた。参考写真（`docs/references/nishiizu/190628_Abarth_drive_02m.jpg`）の低木は、大小の房がでこぼこに寄り集まり、輪郭が不揃いで非対称。

- `crown` を書き直した: 主な房 24 個を β 分布で中段に集め、上ほど細く小さく、上段を風下へ傾け、風上側を詰める。房は扁平（高さ 0.62〜0.82 倍）で大きさ 0.42〜0.88 m。縁に小房 8 個で輪郭を崩し、裾の房 4 個を風下と横の側の低い房の真下に付ける。葉のカードは殻からの出入りを 0.84〜1.08 倍にし、12 % 間引く。
- 途中の試し: 裾の房を全周 7 個にすると塊に戻り、離して置くと球が転がって見えたので、上の形にした（`data/Test/inutsuge/after1.png`〜`after4.png`）。
- `data/Models/Inutsuge/` を作り直した（`.tgmodel`・`.tgmat`・`.meta` は上書きせず uid を保つ）。変更前は `data/Test/inutsuge-backup-20260929.zip`（最初はフォルダのまま `data/` に置き、アセット ID の重複でアプリが止まったので zip にした）。インポスターを西伊豆のシーンで 3 変種とも焼き直した。

検証: `render_preview.py` で前後を比較（`data/Test/inutsuge/before.png` → `after4.png`）。高さ 2.8〜3.0 m・幅 3.3〜4.5 m（元は幅 5.0〜5.3 m）、LOD0 は 10,600〜13,300 三角形（元は約 15,300）。西伊豆の既定の視点を撮影（`nishiizu_after.png`）: 群落は樹冠が重なる林冠のまま。**未確認**: 1 本ずつの形が分かる近景での見え方、幅が細くなったことで群落（間隔 3.3 m）に隙間が増えていないか。

## 西伊豆のイヌツゲと密生群落（2026-09-29 04:55）

- Blender で `tools/blender/make_inutsuge.py` を追加。小さい丸葉・凹凸のある丸い樹冠の3変種、LOD0〜2、葉・樹皮・芯の材質、インポスターを `data/Models/Inutsuge/` に生成した。
- ユーザーの保存・終了後、`nishiizu_terrain.tgterrain` の代用ミヤマハンノキをイヌツゲに変更。道路除外・標高帯を保ち、幅のある群落の内部を3.3 m間隔で密生させ、笹の開口部を残した。カメラ・道路・他のモデル参照は維持。
- 変更直前の保存状態は `data/Test/nishiizu-before-inutsuge-20260929-045406.zip`。確認画像は `data/Test/inutsuge-qa/dense.jpg`、本シーンの保存カメラは `data/Test/inutsuge-qa/saved_scene.jpg`。

検証: Blender の9メッシュの寸法・有限座標・3材質スロット、LODのプレビューを確認。アプリのインポスター3モデル生成と全景・近景描画が成功。本シーンをDebug版で開いて描画し、警告・エラー0件。C++・HLSLの変更はないためビルドは行っていない。写真の厳密な樹種同定ではなく、依頼に合わせたイヌツゲの造形・配置。

## 材質の一覧の未読み込みの候補にサムネイル（2026-09-29 04:47）

ユーザーから「Shoulder で材質を選ぶとき、レイヤーマテリアルのサムネイルが出ない（途中からテキストだけになる）」と指摘。一覧の後半は、ワークスペースにあってまだシーンに読み込んでいない候補（`DrawUnloadedAssetChoices`）で、レイヤーマテリアルに限らず、ルート相対パスの文字だけで出していた（このシーンでは未読み込みの分がレイヤーマテリアルだった）。

- `AssetSelectionContext` に候補のサムネイルを返す `thumbnail`（アプリが `AssetThumbnailHandle` を渡す。アセットブラウザと同じ絵で、ディスクのキャッシュがあれば読み込まずに出る）を足し、マテリアルのコンボでは未読み込みの行も読み込み済みと同じ形（サムネイル + ファイル名、フォルダは TextDisabled）で描く。テクスチャのコンボは読み込み済みも名前だけなので変えていない。

検証: Debug ビルド（警告 0）。アルブラ峠の路肩の材質のコンボを一時コードで開き、未読み込みの行までスクロールして撮影（`data/Test/shoulder-span/combo_ui3_crop.png`）: rock_and_gravel・仮歩道・仮歩道_1 にサムネイルとフォルダ名が出る（最初はフォルダ名が名前より上にずれたので揃えた）。一時コードは外した。**未確認**: 未読み込みの行を選んで読み込み・割り当てる実操作、サムネイルがまだ無い候補が生成されて出てくる様子。

## 境界マテリアルのサムネイル（2026-09-29 04:34）

ユーザー指定により、境界マテリアル（.tgboundary）のサムネイルを作った。境界マテリアルは材質ではなく境目の形（マスクとハイト）なので、球ではなく「路肩の端を真上から見た絵」にした（ユーザー了承）。

- `AssetThumbnailCache::BuildBoundary`: `.tgboundary` を読み、マスクとハイトの画像を CPU で読んで 128 角を作る。左 1/4 が路面、真ん中 1/2 が境界の幅、右 1/4 が路肩（横と縦は同じ縮尺）。マスクで固定色（アスファルト / 砂利）を塗り分け、ハイトの勾配から陰影（平らな所は 1。外側 3 割で弱める）。GPU へ上げる部分は画像のサムネイルと共通の `UploadPixels` に切り出した。
- ディスクのキャッシュ（`io::AssetThumbnailRecord`）に境界マテリアル用の版 `thumbnail-boundary-v2` を足し、参照先のマスク・ハイトの画像の更新でも作り直す。
- 路肩のプロパティの要約（`DrawBoundarySummary`）も、マスクの R からこのサムネイルに替えた。

検証: Debug ビルド（警告 0）。`--reveal-asset` で BoundaryMaterials を開いて撮影（`data/Test/shoulder-span/boundary_thumbs2_zoom.png`）: asphalt-boundary はギザギザの境目と縁の陰影、gradation_boundary は砂粒が混ざって移る境目。最初は平らな所まで暗くなり、帯の両端に段差が出たので、平らな所が 1 になる式に直した。路肩のプロパティの要約（`boundary_ui3_crop.png`、一時コードでスクロールし撮影後に外した）にも同じサムネイルが出る。**未確認**: 境界マテリアルの窓で編集・保存したあとの作り直し。

## 路肩の境界マテリアルの欄を選ぶだけにする（2026-09-29 04:27）

ユーザーから「Shoulder の境界マテリアルを選ぶ所で、なぜハイトとマスクも選ぶのか。境界マテリアルのマスクとハイトを使うべき」と指摘。描画は元から境界マテリアルのマスクとハイトを使っていたが、プロパティに境界マテリアルの窓と共通の編集の行（`DrawBoundaryAssetRows`）を出していたため、路肩ごとの設定に見えていた（実際はファイルの中身の編集で、すべての路肩に効く）。路肩のプロパティ（最初の区間と各区間）では選ぶコンボと読むだけの要約（`DrawBoundarySummary`: マスクの R のサムネイル、幅・繰り返し長、「窓で開く」）だけにし、編集は境界マテリアルの窓だけで行う。

検証: Debug ビルド（警告 0）。アルブラ峠の路肩を選んで「内側の境界」の欄を撮影（`data/Test/shoulder-span/boundary_ui2_crop.png`。一時コードでスクロールし、撮影後に外した）: asphalt-boundary のマスクのサムネイル、「幅 1.00 m・繰り返し 1.00 m」、「窓で開く」が収まる（最初は「境界マテリアルの窓で開く」がサムネイルの横で切れたので縮めた）。**未確認**: 「窓で開く」の実操作。

## カスケードシャドウの分割の偏りと影の解像度（2026-09-29 04:16）

ユーザーから「地面近くにカメラがあるとき、カスケードシャドウがかなり荒い」と指摘。分割は均等割りと対数割りを 0.7 で混ぜていて（`BuildShadowCascades`）、均等割りの 3 割が 1 段目を広げていた（ニア数 m・ファー 10 km で 1 段目が約 760〜780 m。2048 画素で 1 画素 0.5 m 以上）。

- 混ぜる割合を「分割の偏り」（`PreviewRenderer::ShadowSplitLambda`、既定 `kDefaultShadowSplitLambda` = 0.97）にし、`BuildShadowCascades` の引数にした。最後の段はいつもシーン全体の奥まで覆う（遠景の山の影は変わらない）。
- 「影の解像度」（`ShadowResolution`、2048 / 4096）。変えたら `ProcessPendingWork` で 1 枚方式の影とカスケードを作り直す（古いものは遅延解放）。影の 1 画素の大きさは、地形の定数に加え、インスタンスと生成メッシュの影の参照（`SceneShadowData::texel`。これまで 1/2048 の既定値のままだった）にも渡す。
- どちらもプレビュー設定に保存（`shadowSplitLambda` / `shadowResolution`）。UI はライティングの「カスケード数」の下。

検証: Debug ビルド（警告 0）、CTest 6 件（ShadowCascadeTests に 3 項目: 偏りを上げるほど 1 段目が短い、最後の段は変わらない、1 画素が小さい）。アルブラ峠で一時コードからカメラを林の上（道路の頂点から 90 m）に置いて撮り比べ（`data/Test/shadow-split/old_crop.png`・`new_crop.png`・`new4k_crop.png`）: 0.7 では地面の木の影が大きな四角のブロック、0.97 では枝葉の形が出る、4096 は縁がさらに滑らか。2 km 離れた視点（`far_cmp.png`。上が 0.7、下が 0.97）では見た目はほぼ同じで、山の影も残る。一時コードは外した。**未確認**: UI での「影の解像度」の切り替え（作り直し）の実操作、4096 の描画負荷の計測。

## 路肩の区間ごとの材質の切り替え — SurfaceLayout の移植 ②（2026-09-29 03:32）

ユーザー指定により、Shoulder に道のりの区間ごとの材質・境界マテリアルの切り替えを足した。road-material-editor は区間の重みを CPU で道路に沿ったマスクに焼いてシェーダで読むが、こちらは路肩の UV の y が道のり（m）なので、**区間の表を定数で渡してシェーダで重みを出す**（テクスチャを作らず、境目の鋭さが解像度に依らない）。データは元の沿道の編集（「切替位置」と対称の「移行距離」）に合わせ、切り替えの点の列で持つ（隙間・重なりが起きない）。左右で違う区間にしたいときは、左と右の Shoulder を続けて繋ぐ（今までの材質・幅と同じ）。

- データ: `RoadShoulderSettings::switches`（`RoadShoulderSwitch{atMeters, transitionMeters, material, uvRepeatMeters, boundaryPath/Uid}`、7 個まで）。`graph::ShoulderSpans` が道のりの順に並べ、0〜道路の長さに収め、同じ位置は後のものを使い、移行距離を前後の区間の長さまでに抑える。保存は `shoulder.switches`（`at` / `transition` / `material` / `uvRepeat` / `boundary`）。貼り付けの材質の付け替えとアンドゥの材質の確認にも足した。
- 描画: `GeneratedMeshItem` の材質を「区間の表（`Track`）＋材質の枠＋境界の枠」に組み直した（路面・区画線は区間 1 つ）。定数は区間の表 2 つ（この帯と内側の帯。各 8 区間）、境界の枠 4、材質の枠 8（この帯 0〜3、内側の帯 4〜7）で 1 回の描画あたり約 6.7 KB。`GeneratedMesh.hlsl` の `TrackAt` が道のりから前後の区間と重み（smoothstep）を出し、`SampleTrack` が 2 つの枠を混ぜる（法線は RNM）。境界も同じ重みで混ぜる（「なし」への切り替えも）。内側の帯（内側の路肩）が区間で替わるなら、境界の中の内側の材質も同じ道のりで替わる。
- UI: 路肩のプロパティの「区間」（切替位置・移行距離・材質・繰り返し長・境界マテリアル・削除、「区間を追加」）。境界マテリアルのコンボは最初の区間と共通の `DrawBoundaryCombo` に切り出した。

検証: Debug ビルド（警告 0）、`GeneratedMesh.hlsl` を DXC でコンパイル（VS / PS）、CTest 6 件（RoadPathTests に区間の計算 8 項目）。アルブラ峠の路肩に一時コードでメモリ上だけ区間を足して撮影（`data/Test/shoulder-span/spans5.png`・`spans5_crop.png`。路肩の幅 3.5 m・外向きに上がる勾配、雪の材質と元の砂利を交互に）: 移行距離 0 m の所はくっきり、60 m の所はなめらかに替わる。プロパティの「区間」の欄も撮影（`spans_ui2_crop.png`）。一時コードは外し、シーンは変えていない。途中で、幅 12 m にすると「幅に対してカーブが急すぎて路肩が裏返ります」で路肩が作られないことに気付いた（既存の検査どおり）。**未確認**: UI からの実操作（追加・削除・並べ替え・アンドゥ）、境界マテリアルの区間での切り替えの見た目、内側の路肩が区間を持つときの境界の見た目、保存と読み直し。
メモ: 撮影の出力先にしていた `data/Test/display-flag/` が見当たらなくなっていて（前回までの撮影はそこにあった）、その間の撮影がドライブ直下へ書かれた（`D:\spans.png`、`D:\spans_log.txt` が残っている。削除は保護されていて行えなかった）。

## ミヤマハンノキの芯の露出を修正（2026-09-29 03:08）

ユーザーのモデルプレビュー画像で、葉の内側を埋めるCoreが大きな滑らかな面として露出していた。Blenderを使う指定に従い、`make_miyamahannoki.py` の芯の半径を房の1.6倍から0.8倍へ、格子8 cmから4 cmへ、縮み10 cmから2.5 cmへ変更し、Blender 5.2で3バリエーション・各LOD0〜2を再生成した。葉の法線用の外形、葉の枚数、枝の生成、色は変更していない。

- 更新: `data/Models/Miyamahannoki/` のFBX3種と `.blend`。アプリでインポスター3種も焼き直した。共有モデルなので、このモデルを使う他シーンにも形状の修正が反映される。
- 保持: 再生成直後に `.tgmat` / `.tgmodel` / `.meta` と葉・樹皮のテクスチャがバックアップとバイト単位で同じことを確認。インポスターの焼き直しでは `.tgmodel` の焼き込み情報のみ更新される。
- 検証: Blenderの変更前後と全LODをレンダリングし、大きな芯の露出が減って葉の隙間が見えることを確認（`data/Test/miyamahannoki-core-qa/`）。Debugのモデルプレビュー（`app_model.png`）と西伊豆のRelease撮影（`data/Test/nishiizu-color-qa/core_fixed_current.png`）も確認し、警告・エラー0件。LOD2は近くで拡大すると疎に見えるため、実際の距離での切り替わりの連続性は未確認。
- バックアップ: `data/Test/miyamahannoki-backup-20260929-030439.zip`。起動中のユーザーのアプリは閉じていないため、表示の更新にはモデルを読み込み直す必要がある。

## 西伊豆の笹を黄色寄りにし、地面との色差と埋まりを修正（2026-09-29 01:48）

`docs/references/nishiizu/` の写真3枚と、現在のカメラ・ブックマーク3の撮影を比較。ユーザー指定の黄色寄りの笹へ調整した。変更前は `data/Test/nishiizu-backup-20260929-013854.zip`。

- **専用素材**: `data/Scenes/nishiizu/Vegetation/` に草・乾いた草・湿った草・笹の下地と株の下の素材を複製。共有の素材は変更しない。茶色い下地と白みのある青緑の葉の色差を抑え、草の UV スケールを16から32にした。
- **笹の葉**: ハコネダケのモデル3種を専用の `.tgmodel` として複製（FBX・葉のテクスチャは共有）。葉の色相 −16°、彩度1.12、明るさ0.92、粗さ0.82。色むらは明るさ0.9〜1.04、色相−4〜+2°、株ごとの揺れ0.07に縮めた。芯も黄緑側に寄せ、専用のインポスター3種を焼き直した。
- **群落**: ススキの斑の Levels を0.56〜0.60から0.66〜0.74へ絞る。笹の配置の Levels は0.005〜0.10、斜面の除外は35〜48°、直径3.6〜4.0 m（間隔2 mのまま）。写真の連続した笹原へ寄せた。
- **埋まり**: 草のSurface4層の高さのゲイン0.01を0へ。配置が参照するGrassより後のSurfaceでも地面に高さを加算しており、笹が埋もれ、群落に大きな隙間が出ていた。草の凹凸は法線で表す。

検証: Debug / Release ビルド、Release撮影（`data/Test/nishiizu-color-qa/` の `baseline_*` → `v1_*` → `v2_*`、保存後の `final_current` / `final_detail`）。モデルを外した診断画像で笹とススキを切り分けた。Debugで本番シーンを保存し直し、警告・エラー0件。Path / Road Pathの点、Heightmapの実寸・位置、カメラと露出の保持、共有素材・モデル等が変更されていないことを確認。撮影は制限環境内だと一部既存テクスチャが読めず白い地面になったため、承認済みの制限環境外の実行で比較し直した（`before_*` は比較に使わない）。

残り: 写真と完全に同じ構図での一致、至近距離の葉の形状。群落の境界や地面の大きな模様はまだ写真より強く、既存の道路が地形に埋まる箇所も残る。今回は空・露出・道路の設定は変更していない。

## 参照ビューア（2026-09-28 20:06）

ユーザー指定により、「関連を表示…」のモーダルを UE5 の Reference Viewer に倣ったドッキングできる窓「参照ビューア」に置き換えた（`ApplicationReferenceViewer.cpp`）。ファイルの変更への追従は、相談のうえ「開いたとき」と「更新」ボタンだけ（保存のたびに作り直すと大きなシーンで重くなるため）。

- 対応表: `io::BuildAssetReferenceIndex` がワークスペースの文書を 1 回ずつ読み、参照先・参照元の両向きを持つ（`AssetReferenceIndex`）。参照先の集め方は削除の窓と共通の `CollectReferences` に切り出した（削除の窓の判定は変えていない）。作るのは `ProcessAssetWork`（フレームの外）。
- 配置: 中心から左右へ幅優先で段ごとの列に並べる（`LayoutReferenceViewer`）。同じアセットは 1 箱にまとめ、置いた箱どうしの参照すべてに線を引く。箱の上限は 240。キャンバスは imgui-node-editor（別のエディタ文脈）で、背景はグラフと共通にした `DrawGraphDots`（ApplicationUiHelpers.h に宣言）。
- 操作: 箱のダブルクリックで中心を移す。右クリックで中心にする / アセットブラウザで表示 / エクスプローラで表示。「選択に追従」でアセットブラウザの選択を中心にする。`--inspect-asset-relations <path>` はこの窓を開くオプションにした。
- 踏んだ所: サムネイルがまだ無いときに `ImGui::Image` へ空のテクスチャを渡すと D3D12 のデバッグレイヤーが例外（0x87D）で落とす。`ui::ThumbnailImage` を使う。全体へ視点を合わせるのは、箱の大きさとキャンバスの大きさが落ち着いてから（グラフと同じ）。

検証: Debug ビルド（警告 0）。`MI_Grass_julier.tgmat` を中心に撮影（`data/Test/display-flag/refviewer_crop3.png`）: 左に地形グラフ → その先のシーン 6 件（ユリア峠と QA の複製）、右にテクスチャ 5 件。**未確認**: ダブルクリック・右クリック・選択に追従・更新の実操作、ドッキング、大きなワークスペースでの対応表の作成時間。

## アセットの関連の窓（2026-09-28 19:48）

ユーザー指定により、アセットの右クリックに「関連を表示…」を足した。削除の確認窓と同じ `io::InspectAssetRelations` を使い、`referencers`（このアセットを参照しているもの）と `related`（このアセットが参照しているもの）を見るだけのモーダルに並べる（`DrawAssetRelationsDialog`）。行の描き方は削除の窓と共通の `DrawAssetRow` に切り出した。行のダブルクリックでアセットブラウザのそのファイルへ移る。調べるのはワークスペース全体を読むので、削除の確認と同じくフレームの外（`m_pendingAssetRelationsInspect`）で行う。間接の関係（木の形）はユーザーと相談のうえ後回し。開発用に `--inspect-asset-relations <path>` を足した。

検証: Debug ビルド（警告 0）。`MI_Grass_julier.tgmat` で窓を撮影（`data/Test/display-flag/relations_ui.png`）: 参照元 1 件（ユリア峠の地形グラフ）、参照先 5 件（テクスチャ、サムネイル付き）。地形グラフの行はサムネイルが無く空の枠になる。**未確認**: 右クリックからの実操作と、行のダブルクリックでの移動。

## ノードのバイパス（2026-09-28 19:09）

ユーザー指定により、Houdini のバイパスフラグに倣ってノードの左上の角（種類色の四角）をバイパスのボタンにした。保存し、アンドゥが効く（ユーザーと確認済み）。

- 状態: レイヤーと Cloud / Cloud Layer は既存の「有効」（`layer.enabled` / `cloud.enabled`）をそのまま使う。それ以外は `graph::Node::bypass`（`"bypass": true` で保存、クリップボードでも引き継ぐ）。入口は `graph::IsBypassed` / `SetBypassed` / `CanBypass`。
- マスク以外の評価: `NodeGraph::ResolveSourcePin` がバイパスしたノードを読み替える（その型の最初の出力 → 同じ型の最初の入力。Mask Blend は Background。`BypassInputFor`）。`FindUpstreamNodeForPin` と、雪煙・Cloud Layer・Weather Layer のマスクのピンの探索がこれを通るので、道路・配置・雲の鎖はそのまま効く。
- マスク: `EmitMaskOps` の入口で、バイパスしたマスクのノードを入力へ読み替えるか、全面 0 の op（`EmitEmptyMaskOp`。入力の無い Levels を反転したもの。シェーダは変えていない）にする。Mask Path / Mask Area は、繋いだ Path をバイパスしていれば全面 0。
- 出口ノード・Terrain・扱えないノードはバイパスを持たない。
- 見た目（ユーザーの「もう少しバイパス感が欲しい」への対応）: 地を透かし（アルファ 0.4 倍）、中身を `ImGuiStyleVar_Alpha` で 0.4 倍に薄くし、枠を警告色の太さ 2 にし、通している入力から出力へ警告色の破線を引く（`bypass_crop2.png`）。破線は同じ行のピンのラベル（Base / Result）の上を横切る。

検証: Debug ビルド（警告 0）、CTest 6 件（NodeGraphTests に 8 項目: Levels を飛ばすと Noise を通す、ソースは全面 0、レイヤーは「有効」を切り替える、路肩を飛ばす、Road Mesh を飛ばすと道路を描かない、出口は持たない）。既定のグラフで Surface をバイパスした見た目を撮影（`data/Test/display-flag/bypass_crop.png`）。**未確認**: 四角のクリックの実操作（ノードの選択・ドラッグとの干渉）、実際のシーンでのバイパスの描画結果、レイヤーをバイパスしたときの追加のマスク出力（既存の「有効」の動きのまま）。

## 出口ノードのリファレンス表示（2026-09-28 18:52）

ユーザー指定により、表示フラグの隣に Houdini のテンプレートフラグにあたる「リファレンス表示」を足した（Output / Mesh Output のみ。見た目は相談のうえワイヤーフレームに決定。インスタンスは線が画面を埋めて参照にならず重いので見送り、雪煙・雲は面が無いので付けない）。状態は `Application::m_referenceOutputs`（保存しない）。

- 地形: レンダラの `WorkHide::terrainReference`。ラスタライザを WIREFRAME にし、陰影を付ける表示ならその描画だけ `debugView` をクレイにする（露出とトーンマップが掛かる灰色の線）。影の段では描かない。見えている Output がどれもリファレンス表示のときに効く。
- 道路: `GeneratedMeshItem::reference`。WIREFRAME のパイプラインで、材質・境界・切り抜きを外した単色（0.5 の灰色）で描く。区画線（デカール）と影は描かない。
- Ctrl+クリックの単独表示は、リファレンス表示の出口を隠さない。

検証: Debug ビルド（警告 0）。アルブラ峠で一時コードからフラグを立てて撮影（`data/Test/display-flag/ref_terrain_solo_road.png`、`ref_road.png`）: 地形をリファレンス表示 + 道路を単独表示で、地形が線になり道路が実体で描かれる。道路だけをリファレンス表示にすると、道路のメッシュが長さ方向に細かいため、中景では線が詰まって明るい灰色の帯に見える（近くで線になるかは未確認）。既定のグラフで Output の見出しに「網（オフは補助文字の色）・目」の順で並ぶことを確認（`default_icons.png`）。**未確認**: 網のトグルの実操作。

## 出口ノードの表示フラグ（2026-09-28 18:33）

ユーザーから「道路ノードを触っているとき、道路・地形・岩のインスタンス・雲が同時に描かれてわかりにくい」と指摘。Houdini の表示フラグに倣い、出口ノード（Output / Mesh Output / Model Output / Snow Plume / Cloud Output）の見出しに目のアイコンを付けた。Ctrl+クリックでその出口だけを表示・もう一度で全部の表示。保存しない作業状態（`Application::m_hiddenOutputs`。シーンを開き直すと戻る）。ユーザーと相談のうえ、Display メニューの Hide（Instances / Clouds / Snow Plumes）は削り、代わりに「Show All」を置いた。

- 地形の面と雲はレンダラの `WorkHide`（`terrain` / `clouds`）で止める。地形の面を隠しても、配置したモデルと道路は描く。
- 配置したモデルは `CompiledModelScatter::outputs`（届く Model Output）がどれも隠れていれば描かない。道路は `GeneratedMeshItem::visible` で描くかだけを切り替え、GPU のメッシュは持ち続ける。雪煙は `SubmitSnowPlumes` で除く。どれも評価は続ける。

検証: Debug ビルド（警告 0）、CTest 6 件。アルブラ峠で Mesh Output だけを表示した状態を一時コードで作って撮影（`data/Test/display-flag/solo_mesh.png`、`solo_ui.png`）: 地形・インスタンス・雲・雪煙が消えて道路だけが描かれ、Display ボタンが警告色になる。既定のグラフで Output の見出しの右端に目が出ることを確認（`default_graph_crop.png`）。**未確認**: ノードエディタ上での目のクリック・Ctrl+クリックの実操作（ノードの選択やドラッグと干渉しないか）、Show All の操作。同じ道路の鎖を 2 つの Mesh Output へ繋いだときは、先に見つかった Mesh Output のフラグだけが効く。

## カメラのブックマークでクリップの設定を上書きしない（2026-09-28 16:08）

ユーザーから「プレビュー設定のクリップ自動・ニア・ファーを毎回入れ直している」と指摘。値はシーンの `preview.camera`（`autoClip` / `nearZ` / `farZ`）に保存・復元されていたが、**カメラのブックマーク（数字キー）の呼び出しが、ブックマークを保存したときのクリップの設定ごと戻していた**（`HandleCameraShortcuts` → `Camera::SetState`）。例: 西伊豆は「自動オフ、ニア 1 m、ファー 15,331 m」で保存されているが、ブックマーク 1・2 は自動オンのまま保存されていて、押すと自動へ戻っていた。ブックマークの呼び出しは視点（注視点・距離・向き・画角）だけを戻し、クリップは今の設定を保つようにした。ブックマークの保存形式は変えていない（クリップの値も書くが、呼び出しでは使わない）。

検証: Debug ビルド（警告 0）、CTest 6 件。Release はアプリが起動中でリンクできず未確認。**未確認**: アプリでの数字キーの操作。

## 西伊豆の道路と、写真に合わせた植生の見直し（2026-09-28 15:53）

ユーザーが `data/Scenes/nishiizu/nishiizu_routes.geojson` と参考写真（`docs/references/nishiizu/`、夏の昼の西天城高原道路 3 枚）を置いた。変更前は `data/Test/nishiizu-backup-20260928.zip`。

写真の特徴: 尾根の上は急な斜面までハコネダケの明るい黄緑の草原で、丸い低木が点在し、所々に藪の塊。尾根のすぐ下の斜面からスギ・ヒノキの植林。

- **道**: ユーザーの方針どおり自動車道路は南北 1 本（OSM の西天城高原線を北端から、合流した伊東西伊豆線で南端まで。473 点、5.7 km。使わなかった東向きの線など 9 本は入れていない）。登山道 49 本（点 543）と道路の中心線を Path に入れた（Path はこれまで空）。GeoJSON の標高とハイトマップの差は中央値 −35 m だった。ユーザーに確かめると最低標高は 184 m（148 m は誤り）だったので直し、差は中央値 +0.6 m になった。標高マスクは底からの高さなので、メモの実際の標高（草原 約 620 m〜など）を保つよう相対値を 36 m 下げた。
- **Height Levels**: 浸食（Fluvial Erosion）の後に、白馬岳と同じ Height Levels（自動の範囲、ガンマ 0.96）を差し込んだ（ユーザー指摘。西伊豆は Height Levels ができる前の複製で入っていなかった）。
- **植生**: 草原の中に木が多かったのはブナ（Model Merge の入力を外して特定）。谷の林を深い沢の底だけにし（曲率の感度 3 → 10 m、谷の Levels 0.35〜0.55 → 0.55〜0.75、覆い 0.85 → 0.7）、ブナ林の島を小さく少なく（Levels 0.58〜0.62 → 0.68〜0.72）した。草原を急な斜面まで広げ（傾斜で落とす所 18〜30° → 28〜40°）、塊をほぼ全面に（Levels 0.25〜0.45 → 0.15〜0.35）した。
- **空**: 写真の夏の昼に合わせ、手動で 7 月 31 日 11:00 の太陽（高度 70°、方位 142°）にした（前は 9 月 15 時の日時モード、高度 32°）。
- `tools/scene/tgscene.py`: 元ファイルのパスが古いとき（ハイトマップを動かした）、アプリと同じく uid で .meta を探すようにした（西伊豆のハイトマップは `textures/Heightmap/` からシーンのフォルダへ移されていた）。

検証: Release で遠景・北の尾根・南の尾根・中景を撮影（`data/Test/nishiizu-qa2/v1`〜`v4`）。Debug で開いて保存し直し、警告・エラー 0 件、道路が保たれることを確認。撮影の途中で 1 回、起動直後に GPU のデバイスが外れた（0x887A0005、DEVICE_REMOVED）。同じシーンを撮り直すと正常だったので一時的なものとみなした。**残り**: 北の尾根の上の草原にもスギが少し立つ（最低標高の修正でかなり減った。`v5_ridge_n`）、写真と同じ構図での見比べ、ススキ（写真ではほとんど見えない）は今のまま。

## ユリア峠のシーン（2026-09-28 15:28）

ユーザーがアルブラ峠を複製して `data/Scenes/julia-pass/`（スイス、ユリア峠。一辺 5,050 m、標高 1,975〜3,135 m、中心 46.4757, 9.7229）を作り、参考写真（`docs/references/julia-pass/`、6 月の朝 7 時ごろのドローン動画のキャプチャ 10 枚）を置いた。`docs/design/scene-authoring.md` の手順で組み直した。変更前は `data/Test/julia-pass-backup-20260928.zip`。

写真の特徴: 峠（2,284 m）の周りとつづら折りに木は無い。鮮やかな黄緑の草地に、氷河に削られた岩のこぶ（羊背岩）と、その上の暗い緑の低木。石が点在し、小川は幅数 m（滝もある）。雪は遠くの高い峰だけ。朝の低い日差しと谷のもや。

- **標高帯**はアルブラの底（1,797 m）のままだったので、実際の標高から決め直した: 林（アロラマツ・カラマツ）は南西の角の 〜1,990 m だけ、カラマツ 〜2,040 m（沢 〜2,060 m、覆い 0.3）、ミドリハンノキ 2,000〜2,200 m、低木の塊 2,150〜2,650 m（尾根 2,100 m〜、斑を増やして株を大きく）、矮性低木 2,150〜2,700 m、草地 〜2,750 m、山頂部の崖錐 2,800 m〜。岩の露出を崖に絞る傾斜を 35〜45° → 40〜50° に。
- **雪**: 降雪線 約 2,750 m、融雪 0.9（高い峰の北面と窪みだけ）。
- **地面のマテリアル**: `MI_Rock_julier`（暗い灰色の花崗岩）、`MI_Gravel_julier`、`MI_Grass_julier`（鮮やかな黄緑）、`MI_Heath_julier`（暗い緑）。アルブラのものの複製。
- **空**: 6 月 21 日 7:00（UTC+2）。太陽は高度 13.1°・方位 69.6°（東北東、NOAA の簡易式）。手動の向きで `azimuth = 180° − 方位`（ライトは azimuth 0 が +z = 南）。日時モードは北が上の DEM で南北が反転するので使わない。朝のもやに Mie 0.6・大気 0.75。雲は Weather Layer の被覆 0.42 → 0.2。
- **道**: `julia-pass_routes.geojson`（標高の差の中央値 1.8 m）。ユーザーの方針どおり自動車道路は東西 1 本（OSM の 3 号線 + Via dal Güglia、583 点、7.0 km、残った線 0 本）。登山道は trail の 62 本（点 664）に峠道の中心線を入れた Path。
- **川**: 水面のマスクが平らな谷底に幅 50〜80 m で広がり、淡い水色の帯になっていた（窪み埋めで谷底が浅い水面になる。主流の幅・しきい値・最小勾配を変えても広さは変わらなかった）。細い流れの筋だけを取る Mask Fluvial（しきい値 0.004、ガンマ 1、縁 3）を足し、水面と掛けて塗る。深い水（湖）を残す分岐も試したが、ハイトマップの窪みの位置が写真の湖と合わず、谷底に大きな水面が出たので外した。
- **谷筋の砂礫**: 斜面の灰色の筋は「水が通る所」（曲率の谷）の砂礫。写真の斜面は大半が草地なので感度を 25 → 40 m に（**感度は m で、小さいほど谷を多く拾う**。10 にしたら筋が大幅に増えた）。

検証: Release で遠景・真上・つづら折り・峠から西・東の低い視点を撮影（`data/Test/julia-pass-qa/v1`〜`v6`）。つづら折りの一帯（`v6_hairpin.png`）は、木の無い草地に岩のこぶと細い流れで写真に近い。切り分けは `mask_debug.py paint`（川の水面 137.1・砂礫 577）。Debug で開いて保存し直し、警告・エラー 0 件、道と登山道が保たれることを確認。**残り**: 峠の東の湖（ハイトマップに対応する窪みが無い）、峠の建物・電線、谷の朝霧（雲を低く置く）、写真と同じ構図での見比べ。

## 縦断ポイントの自動作成（2026-09-28 14:44）

ユーザー指定により、Road Path の縦断に「縦断ポイントを自動で作成」を足した。計算は `graph::GenerateVerticalPoints`（UI に依らない）、置き換えは `ReplaceVerticalPoints`。

1. 地形の縦断（1 m ごと）を道のり 40 m の移動平均でならす（両端は地形の高さのまま）。
2. Douglas-Peucker で特徴点を取る（縦の差で測る。許容差 = 折れ線がならした地形から離れてよい量）。
3. 縦断曲線長より近い点を、抜いても形が崩れない順に間引く（両端とは半分の間隔）。
4. 勾配を上限に収める。各交点を「両端から上限の勾配で届く範囲」に入れてから、前後 1 回ずつ隣との勾配で詰める（範囲に入れておけば必ず収まる。交互に詰めるだけでは 50 回でも収まらなかった）。勾配は水平距離で測る（道のりは地形の凹凸を含む 3D の長さ）。
5. 上限の勾配で一直線に並んだ交点など、抜いても折れ線が許容差以内しか変わらない交点を間引く（アルブラの峠道で 39 → 18 点）。

UI は許容差・最大勾配・縦断曲線長（既定 5 m / 10 % / 80 m）とボタン、結果の報告（点の数・最大勾配・盛土と切土の最大）。

検証: Debug / Release ビルド（警告 0）、CTest 6 件（RoadPathTests に合成の山の縦断で 8 項目: 細かい凹凸を拾わない、間隔、勾配の上限、山の位置、上限が効かないとき地形の上、置き換えの ID、空の中心線）。アルブラの峠道（8.1 km、地形のまま最大 76 %）で一時コードからボタンの処理を呼び、図を撮影（`data/Test/tools-qa/ui_auto2_crop.png`）: 18 点、登りは 10 % の直線で地形より最大 40 m ほど低い（切土）。**注意**: 地形の評価が終わる前（高さがすべて 0）に押すと点を作らない（平らな縦断）。**未確認**: 実際のボタン操作とアンドゥ、報告の文言の見え方。

## Road Path の縦断図で縦断ポイントを編集する（2026-09-28 14:21）

ユーザー指定により、Road Path のプロパティの縦断図に縦断ポイントを直接打ち、選び、ドラッグで動かせるようにし、プロパティには選んでいるポイントだけを出すようにした（`ApplicationRoadPath.cpp`、状態は `Application::RoadProfileEditState`）。

- 空いた所のクリックで、その道のり・高さ（地形からの高さのずれ）にポイントを置いて選ぶ。菱形のクリックで選び、ドラッグで位置と高さを動かす（掴んだ点とのずれを保ち、ドラッグ中は図の縦の範囲を固定）。Delete で削除、Esc で選択を外す。ドラッグは 1 段のアンドゥに畳まれる（図の InvisibleButton が掴んでいる間は同じ ID）。
- 菱形は縦断曲線の交点（地形 + 高さのずれ）に描き、勾配線（始点・交点・終点の折れ線）を細線で重ねた。以前は曲線上に描いていたので、曲線長があると菱形が交点からずれ、掴んで動かす対象として分かりにくかった。
- ビューポートでも選んでいるポイントの菱形を大きく描く。
- `tools/scene/tgscene.py` に `Terrain.loaded_id`（シーンとして開いたときのノード ID。部品を読むと 1 から振り直されるので、`--select-node` にはこの値を渡す）を足した。

検証: Debug / Release ビルド（警告 0）、CTest 6 件。アルブラの複製（`data/Test/tools-qa/road.tgscene`、縦断ポイント 2 つを置いた）で Road Path を選んで `--screenshot-ui` を撮り、縦断図の交点の菱形と勾配線、選んだポイントだけのプロパティが出ることを確認（`ui_profile2_crop.png`。図までスクロールするための一時コードは外した）。**未確認**: マウスでのクリック・ドラッグ・Delete の操作（起動引数では注入できない）、アンドゥの段の畳まれ方。

## シーン作りの手順書と補助スクリプト（2026-09-28 14:08）

ハイトマップだけを用意して残りを LLM に任せる作業が増えるので、6 シーン（空木岳・天狗岳・赤岳・西伊豆・白馬岳・アルブラ）で
progress.md に散らばっていた手順と落とし穴を `docs/design/scene-authoring.md` にまとめた。CLAUDE.md / AGENTS.md に「シーン作り」の節を足し、
vegetation-assets.md と plan.md（GeoJSON の取り込み）から案内した。

作業のたびに一時フォルダで書き捨てていたスクリプトを、どのシーンでも使える形にして `tools/scene/` に入れた。
- `tgscene.py`（共通部品: data/ の見つけ方、グラフの ID の払い出しと繋ぎ替え、本流の Heightmap、緯度経度 ⇔ UV、標高・降雪線・ワールドの y の換算、ハイトマップの標高）
- `dump_graph.py`（グラフの書き出し。標高マスクに実際の標高を併記）
- `qa_cameras.py`（確認用カメラ。見る方位で指定し、目が地形に埋まると警告。雲の動きを止める）
- `shoot.py`（非表示で撮影・保存し直し・インポスターの焼き直し。ログの警告を数える）
- `mask_debug.py`（マスクを赤く塗る / 繋ぎを 1 本外す複製）
- `routes_from_geojson.py`（位置の確認、登山道の Path、道路を端点で繋いだ 1 本の Road Path と路面の鎖）
- `tools/blender/render_preview.py`（植生モデルの LOD を並べて描く。出力先は絶対パスに直す。相対のままだと Blender が別の場所へ保存した）

分かったこと: オービットカメラのヨー 0° は南から北を見る（ワールドの +z が南）。アルブラの確認用の「low_w」（ヨー 270°）は実際には東を向いていた。
天狗岳の地形には使われていない Heightmap ノードが先頭に残っているので、本流（Output から入力 0 をたどる）の Heightmap を使う。

検証: アルブラの複製（`data/Test/tools-qa/`）で `check`（標高の差の中央値 1.5 m）、`trails`（区間 87、点 1,114）、`road`（Veja Alvra と Via d'Alvra を自動で繋いで 676 点・8.1 km、残った線 0 本）、
確認用カメラ（埋まる視点の警告）、撮影 4 枚（警告 0 件）、マスクを赤く塗る版と Model Merge の入力を外す版を撮り、狙いどおりの絵になることを確認。
`render_preview.py` でヨーロッパカラマツを描いた。全シーンで `dump_graph.py` の Heightmap の読み取り（天狗岳は本流の 7,910 m / 1,247〜2,646 m）を確認。

## アルブラ峠の峠道と登山道（2026-09-28 14:00）

ユーザーが `data/Scenes/albura/albura_pass_routes.geojson`（OSM、153 本: road 104 / trail 47 / foot 2）を置いた。Road Path は分岐を持てないので、ユーザーの提案どおり自動車道路は東西を通る峠道 1 本にした。変更前は `data/Test/albura-backup-20260928-v2.zip`。

- **位置の確認**: Heightmap の位置（46.5891, 9.8438）で GeoJSON の標高との差は中央値 1.5 m（90% 8.4 m）。
- **峠道（Road Path）**: OSM の Veja Alvra（西、Preda 側）→ Via d'Alvra（東、La Punt 側）の 13 区間を西端から東端まで繋ぎ、12 m ごとに打ち直した（674 点、8.1 km、12 m で最大 53° 曲がるヘアピンあり）。Road Mesh（幅 6 m、片側 1 車線、材質は道路材質）→ Lane Marking（写真に合わせて中央の破線だけ。外側線なし）→ Shoulder（砂利の路肩、左右 1 m、勾配形）→ Mesh Output。そのほかの細い道路（農道・駐車場など）は入れていない。
- **Path（マスク）**: trail / foot の 63 本（地形の外で切れた分を含む）を 15 m ごとに打ち直し、端点が 3 m 以内なら同じ点にした（幅 2 m）。峠道の中心線も幅 9 m で入れた（Road Path は Mask Path に繋げないので、道沿いの土の塗りと道の上の植生の除外はこちらで行う）。点 3,387 / エッジ 3,353。

検証: Release で峠付近・真上・東のヘアピン付近を撮影（`data/Test/albura-qa/v11_*.png`）。路面と中央の破線、道沿いの土の帯、登山道が出ることを確認。Debug で開いて保存し直し、警告・エラーなし。**既知**: 路面が所々で地形に埋もれる（中心線を CPU 側のハイト 512² から引くため。地形の均しは未実装）。**未確認**: 近くからの路肩・破線の見え方、描画時間。

## アルブラ峠を写真に合わせる・ヨーロッパカラマツ・空の Path のマスク（2026-09-28 13:45）

ユーザーが参考写真（`docs/references/albura/`、峠周辺のドローン動画のキャプチャ 9 枚、初夏）を置いた。写真から読み取った特徴: 峠の周りはほぼ木が無い、鮮やかな黄緑の放牧地（斜面に家畜の踏み跡の段）、暗い青灰色の岩と崖錐、窪みと北面に雪渓が点在、平坦地は湿地と網状の流れ、斜面に暗い低木の小さな塊が点々。

- **空の Path / 閉じた鎖の無い Path のマスクを 0 にした**（`NodeGraph.cpp` の Mask Path / Mask Area のコンパイル、`MaterialEvaluator::ApplyPathMask`）。以前は「未接続」の扱い（op を作らない）で、読み手の Surface が自分の定数マスクで全面を塗っていた（アルブラで道の層が地形全体を土で塗った原因）。線分 0 本の op を作り、シェーダは足跡・面の無い値（0。反転なら 1）を返す。線分バッファは空では作れないので、読まれない 1 本を置く。アルブラの道の層と「登山道も除く」は元の繋ぎへ戻した。
- **ヨーロッパカラマツ**（`tools/blender/make_laerche.py`、出力は `data/Models/Laerche/`）: カラマツ（植林の木）のスクリプトが元。開けた場所の木として枝を低い所（高さの 8〜20%）から付け、幹を 0.5〜4° 傾け、枝は付け根で下がって先が反り、2 割ほどを折れた短い枝にして樹冠を不規則に透けさせた。小枝は垂れ下がる。樹皮は灰褐色で割れ目の奥が赤褐色。LOD0 2.4〜3.4 万三角形。インポスターを焼き、アルブラのカラマツ 3 か所を差し替えた。
- **写真に合わせたシーンの調整**:
  - 季節を初夏に（空の日付 6/25。太陽は手動の向きのまま）。雪は降雪線 約 2,450 m・融雪 0.9 で、窪みと北面に雪渓が斑に残る（2,350 m では峠の谷底に雪原が残った）。
  - 岩 `MI_Rock_albula`・砂礫 `MI_Gravel_albula` を暗い青灰色に、草 `MI_Grass_albula` を鮮やかな黄緑に、矮性低木 `MI_Heath_albula` を明るくして斑に（峠一帯が暗い茶緑になっていた）。
  - 森林限界を下げた（林 〜2,150 m、カラマツの疎林 〜2,200 m、沢 〜2,250 m）。
  - 峠に多かった暗い藪は**ミドリハンノキ**だった（ハイマツを減らしても変わらず、Model Merge の入力を 1 本ずつ外して特定）。上限を 2,250 m に下げて塊を疎らにした。ハイマツは小さめ（1.2〜2.2 倍）の暗い塊として疎らに残した。

検証: Debug / Release ビルド（警告 0）、CTest 6 件（NodeGraphTests に「点の無い Mask Path は線分 0 本の op」を追加し、「閉じた鎖が無い Mask Area」の期待を op を作る側へ直した）。空の Path のまま道の層を繋いだアルブラが土一色にならないことを撮影で確認（`data/Test/albura-qa/v6_far.png`）。調整の前後を Release で撮影（`v7`〜`v10`。峠の低い視点 `low_w` を追加）。Debug で開いて保存し直し、警告・エラーなし。**未確認**: 写真の同じ構図での見比べ（カメラを写真の位置に合わせていない）、草地の踏み跡の段（テラセット）と湿地の網状の流れ（地形の細かさが足りない）、峠道。

## アルブラ峠のシーンとスイスの植生（2026-09-28 13:15）

ユーザーが作った `data/Scenes/albura/`（スイス、アルブラ峠。一辺 6,720 m、標高 1,797〜3,327 m、中心 46.5891, 9.8438）はハイトマップだけだったので、白馬岳の地形グラフを複製して、エンガディンの植生と明るい岩に組み直した。変更前は `data/Test/albura-backup-20260928.zip`。

- **新しい植生アセット**: `tools/blender/make_arve.py`（アロラマツ、*Pinus cembra*。シラビソが元で、低い所から枝のある太い円柱〜卵形の樹冠、上へ反る枝、枝先に集まる 5 本 1 束の長い青緑の針葉。18 × 24 cm のカード、覆い率 19.4%。4 割ほどは頂が分かれた燭台形。LOD0 2.5〜4.8 万三角形）と `tools/blender/make_fichte.py`（ドイツトウヒ、*Picea abies*。細く尖った円錐、垂れてから先が反る枝、全周に短い針葉が付くブラシ状の小枝、赤褐色の鱗状の樹皮。LOD0 3.5〜4.8 万三角形）。インポスターは 6 モデルとも焼いた。
- **流用**: ヨーロッパハイマツ（Legföhre）はハイマツ、ミドリハンノキ（Grünerle）はミヤマハンノキ（同じ種の仲間）、ヨーロッパカラマツはカラマツのモデルで代用。
- **標高帯**（相対は −1,797 m）: ドイツトウヒ 〜1,950 m（カラマツを 4 本に 1 本混ぜる）、カラマツ・アロラマツ林 〜2,250 m（カラマツを 3 本に 1 本）、カラマツの疎林 1,900〜2,300 m（沢 〜2,350 m）、ミドリハンノキ 1,950〜2,400 m、ハイマツ 2,200〜2,450 m（尾根 2,050 m〜、斑に点在）。草地・矮性低木は 2,600 m まで崖と沢以外を覆い、2,700 m より上は崖錐。ササの層は矮性低木（アルペンローゼ・コケモモ類）に替え、林床と森林限界の上（2,200〜2,500 m、標高マスクを 1 つ追加）を覆う。
- **地面のマテリアル**（`data/Materials/`、テクスチャは既存のものを流用）: 岩 `MI_Rock_albula`（明るい灰色）、砂礫 `MI_Gravel_albula`、草地 `MI_Grass_albula`（9 月の少し黄ばんだ草）、矮性低木 `MI_Heath_albula`（暗く赤みを帯びた緑）。
- **雪**: 晩夏（9 月）なので、Snow Cover に降雪線（約 2,850 m。Height 0.5 = 2,562 m が 0）を入れ、融雪を 0.85 にした。北東の高い斜面に筋が残る程度。
- **Path**: 白馬岳の登山道が入っていたので空にした。**空の Path はマスクが全面 1 になり**、道の層（土）が地形全体を塗り、木も全部除かれた。Path・Mask Path・道の層は残したまま、River の下地を Trees（67）へ、低い植生と背の高い木の範囲を「植生を置ける範囲」（179）へ繋ぎ替えた（峠道を引いたら繋ぎ直す）。
- **雲とライティング**（ユーザーの依頼、13:30）: 雲のグラフ（Weather Layer 1 枚、雲底は基準面から −325 m）、空の設定（太陽の向き・明るさ・夜空・大気）、プレビューの大気の設定を白馬岳からコピーした。空の位置・時差・日付はアルブラのまま。雲底は Height 0.5 の基準面からの相対なので、白馬岳と同じく山の中腹（標高 約 2,240 m）に雲が浮き、峠付近は雲に入る。
- シーンの部品のパスが「新規シーン_*」のままだったのでファイル名に合わせ、表示の設定（露出・解像度・影の段）と空の見た目を白馬岳に揃えた。空の位置と時差はアルブラ（東経 9.84°、北緯 46.59°、UTC+2）にした。太陽の向きはユーザーの設定のまま。

検証: Blender 5.2 で生成し、Cycles で LOD0 を目視。Release で遠景・真上・峠・Val Bever・稜線を撮影（`data/Test/albura-qa/`、`v1`〜`v3`。`v1` は Path の問題で土一色、`v2` は谷底に雪が帯状に残った）。Debug で開いて保存し直し、デバッグレイヤーの警告・エラーが無いこと、保存後の遠景が同じこと（`v4_far`）を確認。**残り**: 峠道と登山道（GeoJSON が無い）、ヨーロッパカラマツ専用のモデル（今は植林のカラマツで、森林限界の木としては整いすぎ）、矮性低木のモデル、写真との見比べ。ミドリハンノキの明るい藪が峠の草地に多めに見える。描画時間は測っていない。

## 空木岳（utsugidake6）の登山道の引き直し（2026-09-27 05:33）

ユーザーが置いた `utsugidake_routes.geojson`（OSM、trail 16 本）から Path を作り直した（点 341 / エッジ 342。自動経路の仮の 6 点を置き換え）。Heightmap に位置が無かったので、ユーザー指定の 35.7109, 137.8125 を入れた（GeoJSON の範囲の中心と一致し、標高の差は中央値 1.0 m）。変更前は `data/Test/utsugidake6-backup-20260927.zip`。

検証: 陰影図に重ねて尾根に沿うことを確認し、Release でシーンのカメラと真上を撮影（`data/Test/utsugidake6-qa/`）。Debug で開いて保存し直し、警告・エラーが無いことを確認。

## 区画線（Lane Marking）（2026-09-28 07:17）

ユーザー指定で、沿道の帯の区間の切り替えより先に移した。

- `graph/RoadMarking.h/.cpp`: `RoadMarkingSettings`（線の種類ごとの `RoadMarkingLine{enabled, dashed, widthMeters, material}` と、外側線の位置・破線・浮かせる量・繰り返し長・`uvAlongU`）、`ComputeRoadLaneLayout`（左端からの横位置で中央線と車線境界線。轍のマスクと同じ並び）、`BuildRoadMarkings`（路面の行の左右の端を補って帯を作る。破線は道のりで区切り、間の路面の行でも刻む。UV は横が 0〜繰り返し長、長さの向きが道のり）。元の検査（線の重なり、道路の外、車線幅、外側線が中心を越える）も移した。
- ノード `LaneMarking = 57`（入力 Road の Mesh、出力 Mesh）。`CompileRoadMeshes` は Shoulder と Lane Marking を区別して遡り、`CompiledRoadMesh::markings` に入れる。保存は `laneMarking`。材質の参照の付け替え（`RemapNodeReferences`、アンドゥの復元）にも足した。
- 描画: `GeneratedMeshItem::decal`（深度バイアス -2000 / 傾き -2、影の段では描かない）と `Cutout`（不透明度のマップの channel、無ければベースカラーの A、どちらも無ければ値。しきい値は `AlphaCutoff`）。パイプラインの記述に `depthBias` / `slopeScaledDepthBias` を足した。`GeneratedMesh.hlsl` で `clip`。
- アプリ: `RoadChainCache::markings`（種類ごとのメッシュ。路面の形・車線の並び・区画線の設定のハッシュで作り直す）、`MaterialCutout`、`DrawLaneMarkingSettings`。

検証: Debug ビルド（警告 0）、`GeneratedMesh.hlsl` を DXC でコンパイル、CTest 6 件（区画線: 車線の並び、中央線の位置と幅、浮かせる量、横の UV、外側線の位置、一方通行の破線、不正な設定を断る、ノードの鎖を追加）。確認用シーン（`data/Test/roadpath-qa/`。Road Mesh → Lane Marking → Shoulder に挟み、sample_road3 と同じ設定: 中央線は破線 3 m / 6 m、外側線 0.12 m・端から 0.3 m、材質 WhiteLine、長さの向きを U、繰り返し 1.2 m）で、真上（`road_top2_lm.png`）と、植生を外し路面を浮かせた一時の状態の近景・中景（`lm_near.png`、`lm_mid.png`）を撮り、路面の起伏に沿った破線と外側線がちらつかずに出ることを確認。プロパティの上の方（中央線の節）は `ui_lanemarking_crop.png`。**未確認**: WhiteLine のかすれ（不透明度の画像で抜けるのは縁の 1 行と約 8% の 1 mm ほどの点で、画面では見分けられない。切り抜きの経路そのものは画面で確かめていない）、プロパティの全体（欄が低い）。

## レイヤーマテリアルのサムネイルの道路系マスク（2026-09-28 06:58）

ユーザー報告「プレビューのマスクは直ったが、サムネイルは更新されていない」。サムネイル（`MaterialLibrary` の `MaterialThumbnail.hlsl`）には道路の文脈（`road`）を入れておらず、道路系のマスクは常に 0 だった（プレビューを直したときに見落とした）。道路系のマスクを持つ Layered Material のサムネイルでは、`road` に幅 7 m・片側 1 車線・左側通行を入れ、シェーダで 8 m 角の平面の中央に置く（x を 0.5 m ずらす。テクスチャの座標はずらさない）。ディスクのサムネイルの版を `thumbnail-layer-quarter-v3` に上げて作り直させる。

検証: `MaterialThumbnail.hlsl` を DXC でコンパイル、Debug ビルド（警告 0）。アセットブラウザを撮り、`road-mask-test.tglayer` に轍 4 本と両端の道路端、`grass_and_gravel.tglayer` に片側の砂利の帯が出ることを確認（`data/Test/roadpath-qa/thumb_test_crop.png`、`thumb_layers_crop.png`）。

## フライのカメラ（2026-09-28 06:54）

ユーザー要望「UE5 のような WASD とマウス回転の FPS 視点も欲しい」。モードを作らず、右ボタンを押している間だけフライにする案 A（UE5 と同じ）で実装した（ユーザー選択）。

- `Camera::Look`（目の位置を保って向きを変え、注視点を付け直す）と `Camera::Translate`（目と注視点を一緒に動かす）を足した。フライの後に Alt で回すと、今見ている先の注視点の距離で回る。
- `Application::HandleFlyCamera`（ビューポートの不可視ボタンの直後）。押してから 3 px 動かすか移動のキーでフライになり、見回す量は Win32 のカーソル位置（`GetCursorPos`）で測って押した位置へ戻す（`SetCursorPos`、カーソルは `ImGuiMouseCursor_None` で隠す）。速さは `FlySpeed`（被写体の半径の 1 %、下限 0.5 m/s）× ホイールの倍率、Shift で 4 倍。
- 右ボタンの競合: ペイント中（消しゴム）はフライを出さない。パスの右クリックメニューは押したときではなく、フライにならずに放したときに開く（`m_fly.flew`）。フライ中は視点のショートカット（F / A / 数字）とホイールのズームを止める。
- ホイールで速さを変えた直後の 1.5 秒、ビューポートの下に速さを出す。

検証: Debug ビルド（警告 0）、CTest 6 件（カメラのテストに、見回しても目の位置が変わらない・右へ動かすと右を向く・上へで上を向く・平行移動で目と注視点が一緒に動き向きは変わらない、を追加）。**未確認**: 実際のマウスとキーでの操作感、カーソルを戻す動き、速さの表示、パスの右クリックメニューが放したときに開くこと（起動引数ではマウスを操作できないため、手元での確認が必要）。

## レイヤーマテリアルのプレビューの道路系マスク（2026-09-28 06:48）

ユーザー報告「プレビューでマスクを道路端にしてもマスク結果が出ない」。プレビューは平面の中央に仮の道路（既定 7 m）を置くが、平面の一辺が既定の 2 m だと道路の真ん中 2 m しか映らず、道路端（中央から ±3.5 m）は平面の外だった。`MaterialSphere::PreviewLengthMeters` で、平面かつ道路系のマスクがあるときは一辺を「道路の幅 + 2 m」まで広げて映す（設定の値は変えない。広げている間はプロパティに HintText）。マスクの横の座標だけを縮める案は、端の幅などが実寸と違って見えるので採らなかった。

検証: Debug ビルド（警告 0）。一時的に起動時に `road-mask-test.tglayer` を平面・一辺 2 m で開くようにして撮り、両端の道路端と 4 本の轍が映ることを確認（`data/Test/roadpath-qa/ui_layer_preview2.png`。一時の変更は戻した）。**未確認**: 広げている旨の HintText の見た目（プロパティ欄の下で写っていない）。

## 境界マテリアルの窓（2026-09-28 06:28）

ユーザー報告「境界マテリアルが開けない」。アセットブラウザの開く処理に `.tgboundary` が無く、ダブルクリックしても何も起きなかった（設定は路肩のプロパティからしか触れなかった）。

- 「境界マテリアル」の窓（`DrawBoundaryPreviewWindow`）を足した。上にマスクとハイトの R、下に設定の行。設定の行は路肩のプロパティと共通の `DrawBoundaryAssetRows` へ切り出した（`m_boundaries` の同じ実体を編集するので、窓と路肩のどちらで変えても両方に効く）。
- 開く入口: アセットブラウザのダブルクリック（`OpenBoundaryPreview`）、ウィンドウメニュー、路肩のプロパティの「境界マテリアルの窓で開く」。
- 保存ボタンは「ファイルへ保存」（「境界マテリアルを保存」は幅 148 px で切れていた）。

- ユーザー指摘「マスクが wrap になっていて、境界の反対側が見えている」。シェーダ（`GeneratedMesh.hlsl`）がマスクとハイトを `g_samplerLinearWrap` で読んでいて、座標を 0.002〜0.998 に抑えても、粗いミップや線形補間で横切る向きの反対側の端が混ざっていた（内側の端に路肩の材質が細い線で出る）。静的サンプラーを 2 つ足し（s6: U クランプ・V ラップ、s7: U ラップ・V クランプ。どちらも異方性 16）、「繰り返しの向き」で使い分ける（`SampleBoundary`）。座標の 0.002〜0.998 の抑えはやめた。
  検証: DXC で VS / PS をコンパイル。確認用シーン（植生を外し、路面を 2 m 浮かせ、路肩を勾配 2 m にした一時の状態）の近景と中景を、同じビルドでシェーダだけ差し替えて撮り比べ、直す前に路面の両端の内側に出ていた細い明るい線が消えたことを確認（`data/Test/roadpath-qa/wrap_near_cmp.png`、`wrap_far_cmp.png`。上が前、下が後）。

検証: Debug ビルド（警告 0）。一時的に起動時に窓を開くようにして撮り（`data/Test/roadpath-qa/ui_boundary2.png`）、マスクとハイトの画像、設定の行、ボタンの名前が収まることを確認（一時の変更は戻した）。**未確認**: アセットブラウザのダブルクリックから開く操作そのもの（起動引数で操作できないため）、窓での編集と保存。

## 路肩の断面の点 — SurfaceLayout の移植 ①（2026-09-28 06:17）

SurfaceLayout は別の文書にせず、今のノードに機能を足す形で移す方針にした（ユーザー了承）。その最初として、Shoulder に「形」（勾配 / 断面の点）を足した。

- `RoadShoulderSettings` に `shape` と `section`（`RoadSectionPoint{acrossMeters, heightMeters}`。(0, 0) は含めない）。`ShoulderSectionPoints`（勾配の形も点にする）、`ValidateShoulderSection`、`ShoulderSectionLength`（UV の x の範囲）、`ShoulderSectionTemplate`（歩道・側溝・土の路肩）。
- `BuildRoadShoulder` を断面の点から作るよう書き直した。区間を約 1 m ごと（5 cm の余裕）に割り、約 20° より大きく向きが変わる点は列を 2 つ重ねて面をつながない（稜線）。面の向きは帯ごとの並び（平らなら上向き）で決め、区間の向きから求めた向き（縁石の立ち上がりは道路側）と逆なら裏返りとして断る（縦の面があるので、前の「法線の y が正」の判定は使えない）。接線は断面に沿う向き。内側の帯の端が縦の面なら、外向きを水平に離れた列まで辿る。
- UV の x を断面に沿った長さにした（勾配の路肩でも、横断勾配の分だけ前と変わる）。帯の幅（材質の道路の文脈・境界の幅の上限）も断面に沿った長さ。
- 保存は `shape` / `section`（`[[across, height], ...]`）。プロパティは「形」「ひな形」と断面図・点の行（`DrawShoulderSection`）。

検証: Debug ビルド（警告 0）、CTest 6 件（路肩のテストに、縁石の列・立ち上がりの法線の向き・UV・側溝・不正な断面・歩道の外への重ねを追加し、段差の列数を 5 に直した）。確認用シーンの路肩を縁石 + U 字溝 + 土の断面にし、路面を 2 m 浮かせた一時の状態（植生を外す）で、左右に縁石の立ち上がりと溝の影が出ることを確認（`data/Test/roadpath-qa/road_sec7.png`。確認用の変更は戻し、断面の点の路肩は残した）。プロパティの「形」「ひな形」の行は `ui_section2.png` で確認。**未確認**: 断面図と点の行の全体（プロパティ欄が低く、図の上端までしか写らない。文字の余白の修正後は撮っていない）、縦の面の模様の見え方（近景でわずかに縞が見えた。材質の世界座標のノイズが縦に伸びているとみられる）。なお `--select-node` の ID はシーンの読み込み時に詰め直された後の値（ファイルの ID とは違う）。

## 境界マテリアル — 路肩の内側の境目（2026-09-28 05:40）

おすすめの順（ユーザーに一任）として、SurfaceLayout より先に、今ある Shoulder の内側の境目へ境界マテリアルを割り当てた（後で SurfaceLayout の区間にも同じ処理を使う）。

- Shoulder の設定に `boundaryPath` / `boundaryUid`（`.tgboundary` への参照）。アプリは `m_boundaries`（ID で引く）に読み込み、マスクとハイトの画像はテクスチャライブラリへ（`AcquireBoundary`、フレームの外）。路肩のプロパティで設定を変え、「ファイルへ保存」（当初の名前は「境界マテリアルを保存」）で `SaveAsset` する。
- 描画は `GeneratedMesh.hlsl` の路肩の画素で、内側の帯（路面か内側の路肩）の材質を**内側の帯の座標**（`innerOrigin + innerSign × 内側の端からの距離`。路面の左端は 0 から負へ、右端は幅から正へ、路肩の外側の端は幅から正へ）で評価し、マスクで混ぜる。法線は RNM で混ぜ、内側の帯の x の向きが逆なら法線の x を返す。ハイトは差分で勾配を取り、陰影に足す（外側の端の 3 割で弱める）。定数は内側の材質（672 B）と境界の設定（64 B）を足した。
- ワークスペースが `.tgboundary` を索引していなかったので、ID で引けずに読めなかった。`IsNative` に足し、アセットの参照元の探索とアセットブラウザの表示にも足した。

検証: Debug ビルド（警告 0）、CTest 6 件、`GeneratedMesh.hlsl` を DXC でコンパイル。確認用シーンの路肩（2 m）に `asphalt-boundary`（幅 1 m、マスクは横の半分が白）を割り当て、近景で路面のアスファルトが路肩へ約 0.5 m ギザギザにはみ出すことを、割り当て前と並べて確認（`data/Test/roadpath-qa/road_near_bd3.png`）。**未確認**: 路肩のプロパティの「内側の境界」の見た目と、保存ボタン（UI を撮っていない）。ハイトの陰影は近景でもわずか（深さ 5.8 cm）。

## 路肩（Shoulder）— 段階 4 の一部を先に（2026-09-28 05:12）

ユーザー指定で、地形の均し（段階 3）より先に路肩を作った（路肩の材質を確かめるため。均しも路肩の外端を基準にする）。

- `graph/RoadMesh` の `BuildRoadShoulder`（road-material-editor の `BuildShoulder` の移植）: 端の列と隣の列から外向きを決め、列 0 は端の頂点をそのまま写す（水密）。約 1 m ごと、段差があれば面取りの列を 1 つ挟む。三角形は法線が上を向く順に並べ、接線の w は従法線が道のりの増える向きになるよう決める（左の路肩は -1）。
- Shoulder ノード（NodeKind 56、Mesh を受けて Mesh を出す）。`CompileRoadMeshes` は Mesh Output から Shoulder を遡って Road Mesh まで辿り、Road Mesh に近い順に並べる。アプリは鎖ごと（Mesh Output ごと）に形を持ち、左右それぞれ今の外側の端から順に張り出す（`RoadChainCache`）。ノードごとの状態（理由・延長・メッシュの量）は `m_roadNodeStatus`。
- 材質は Road Mesh と共通の `SurfaceMaterialGpu`。材質が無いときの色を帯ごとに持たせた（路肩は砂利色）。

検証: Debug ビルド（警告 0）、CTest 6 件（路肩の頂点数、端との共有、張り出す向き、横断勾配、UV、法線、左の路肩の従法線、段差、重ね、鎖の辿り方を追加）。確認用シーンに「道路材質」の路面と「路肩（石と泥）」の路肩（左右 1.5 m）を置き、近くのカメラ（自動の近クリップを切って 0.3 m）で撮影し、アスファルトの細かい模様と路肩の砂利が出ることを確認（`data/Test/roadpath-qa/road_near_sh.png` など）。**気づいた点**: 自動の近クリップは地形の大きさに比例し（一辺 4 km で約 100 m）、道路に寄れない。坂道の山側の路肩は横断勾配で下がるので地形に埋もれる（段階 3 の均しで解消する想定）。路面の上にもハイマツが生える（植生を道路から除くマスクも段階 3）。

## Road Mesh と Mesh Output、マテリアルの不透明度 — 道路の移植の段階 2（2026-09-28 04:28）

- **Road Mesh / Mesh Output**: Road Path の中心線（1 m ごと、縦断を反映）から断面を約 1 m ごとに張る（`graph/RoadMesh.cpp`。road-material-editor の `BuildRoad` の移植。右 = (-dz, 0, dx)、列 0 が左端、UV は実寸の道路座標）。`NodeGraph::CompileRoadMeshes` が Mesh Output → Road Mesh → Road Path を辿る。形は中心線・バンク・幅・持ち上げのハッシュが変わったときだけ作り直す（`ApplicationRoadMesh.cpp`、フレームの外で `GeneratedMeshes::Update`）。描くのはモデルの配置と同じ `drawInstances` のコールバックの中（影の段と本描画）。
- **材質は画素ごと**: `GeneratedMesh.hlsl` が `EvaluateLayerMaterial` を道路座標で呼ぶ。陰影は `ModelPreview.hlsl` の `ShadeModel` と同じ式（写した）。road-material-editor はスロットごとに 1024² へ焼いていたが、terrain-graph の評価器は重いので焼かない。通常の Material は `PresetMaterial` 1 層の `LayerMaterial` として `CompileLayerMaterial` に通す。
- **法線の向き**: 最初は `SV_IsFrontFace` で裏なら返していたが、三角形の巻き順とパイプラインの表の定義が合わず上面が「裏」になって暗く写った。視線との内積で返すようにした（巻き順に頼らない）。
- **轍・道路端**: `LayerMaterialGpu` に道路の文脈（幅・車線数・走行側、幅 0 なら道路でない）と層ごとの設定（road0 / road1）を足し、`LayerMaterial.hlsli` の `RoadShapeMask` で road-material-editor の `EvaluateRoadMask` と同じ式を評価する（車線は右端から並べ、走行側で進行方向の車線の側を決める）。`CompileLayerMaterial` の拒否をやめ、Surface では覆わない（注意書き）。
- **不透明度**: `MaterialAsset` の `alphaCutoff` を `blendMode` / `maskThreshold` / `opacity`（MapSlot）/ `opacityValue` に置き換えた。保存キーは road-material-editor と同じ。モデル（`ModelConstants` の予備 2 つを `opacityIndex, opacityChannel` に）とインポスターの焼き込み（`BakeConstants` の予備）で、不透明度マップがあればそれで抜く。半透明はモデルでは切り抜き。

検証: Debug / Release ビルド（警告 0）、CTest 6 件（Road Mesh の頂点・UV・向き・法線・バンク・急な角の拒否、ノードの接続を追加）、変更したシェーダを DXC でコンパイル。確認用シーン（`data/Test/roadpath-qa/`）で、Road Mesh の路面が地形に沿って描かれること、Material（草）と Layered Material が貼られること、色で塗り分けた確認用の Layered Material（`road-mask-test.tglayer`: 赤の下地、青の轍、白の道路端）で 2 車線の轍 4 本と端が出ることを撮影で確認。白馬岳の稜線でハイマツの葉の切り抜きが変わらないことを確認（旧 `alphaCutoff` の読み替え）。**未確認**: 近くからの見え方（確認用シーンの近クリップが約 100 m で、近寄れなかった）、UI の見た目（不透明度の節、Road Mesh のプロパティ）、半透明。**既知**: 中心線は CPU 側のハイト（512²）から引くので、描いた地形と数 m ずれて路面が隠れる所がある（段階 3 の地形の均しで解消する想定）。

## Road Path — 道路の移植の段階 1（2026-09-28 02:48）

road-material-editor の道路ノードの移植（plan.md「道路」）の段階 1。道路の線形を引く Road Path ノード（`roadPath`、NodeKind 53、出力は新しい型 RoadPath = 9）を足した。

- **平面は Path と共通。** `RoadPathSettings` は `PathSettings`（UV + 地形からのずれ）を持ち、縦断ポイント・バンクポイントと線形全体の値（設計速度・摩擦係数・平滑化）を足したもの。`EditablePathSettings(Node&)` が Path / Road Path の点とエッジを返し、ApplicationPathEdit.cpp の編集・表示・経路探索（`CurrentPathNode`、`HandlePathInput`、`DrawPathOverlay`、`DrawPathSettings`、`RecomputePathRoutes`、`CompilePathRouteInputs`）はこれを通して両方を扱う。Road Path では蛇行の行を出さず、経路探索は「なし / 道路」だけ。新しい点の幅 7 m・フェザー 0 m。
- **縦断とバンク角**（`graph/RoadPath.cpp`）は road-material-editor の `RoadProfile.cpp` の式をそのまま使う。中心線は鎖 1 本（分岐・閉ループ・孤立点なし）を平面の道のりで 1 m ごとに割り直し（曲線の標本は制御点の区間ごとで、長い区間では地形を拾い損ねるため）、高さを地形 + 点のずれにしてから掛ける。縦断ポイントが無ければ地形に沿う。
- **表示**（`app/ApplicationRoadPath.cpp`）: プロパティの「縦断」（延長・標高・最大勾配、縦断図、ポイントの一覧）と「バンク角」。ビューポートに設計の中心線、切土・盛土の目安、縦断ポイント、バンクの横棒。
- 保存は `path`（Path と同じ）と `roadProfile`。ポイントの ID は `path.nextId` の空間から振る。
- 停止線は移植していない（仕様は後で決める）。縦断・バンクのポイントはビューポートでは動かせない（プロパティで編集）。

検証: Debug ビルド（警告 0）、CTest 6 件（`tests/RoadPathTests.cpp` を追加: 地形に沿う中心線、点のずれ、縦断曲線長 0 / 200 m の高さと勾配、右カーブで正のバンク、手動の角度、分岐の拒否、ノードの型と Mask Path へ繋がらないこと）。空木岳の複製に Road Path（曲線 3 本、縦断ポイント 1、バンク有効）を置いた確認用シーン（`data/Test/roadpath-qa/`）で、プロパティ（縦断図）とビューポートの表示を `--screenshot-ui` で確認し、保存し直して `roadProfile` が保たれることを確認。既存の Path（登山道 341 点）の編集表示も変わらないことを確認。デバッグレイヤーの警告なし。**未確認**: マウスでの点の追加・移動（Path と同じ処理を通るが、Road Path では手で操作していない）。

## 白馬岳の残雪期の雪と植生（2026-09-27 04:40）

白馬岳を残雪期（5〜6 月ごろ）の景色にする。ユーザーが Snow Cover（融雪 0.398、特徴サイズ 4）を谷筋に雪が残るように調整したので、それを使って植生を雪から除いた。変更前の地形は Snow Cover がチェーンの最後（River の後）にあり、Output には繋がっていなかった。

- **Snow Cover を植生より上流へ移した**（砂礫 Gravel → Snow Cover → 草 Grass）。最後に置いたままでは、Cover を植生のマスクに繋ぐと循環する（植生の層が River の上流にあるため）。雪の色は Cover をマスクにした Surface（Snow）をチェーンの最後（River の後、Blur 46 の前）で塗る。川・登山道・草の上から雪が塗られる。
- **木は雪面に接地する。** Scatter は入力の地形の高さに接地し、Scatter の入力（Grass の層）が Snow Cover より下流になったため。雪に埋まる木は出ない。
- **植生の除き方を背の高さで分けた**。
  - 低い植生（ハイマツ・ミヤマハンノキ）: Cover を少しぼかし（半径 3、2 回）、Levels 0.02〜0.2 で縁まで広げて除く。残雪期は雪の下にある。
  - 背の高い木（ダケカンバ・オオシラビソ・ブナ）: Cover の芯（Levels 0.4〜0.8）だけを除き、縁の浅い所では雪から立つ。
  - 草・ササの地面のマテリアルは除いていない（最後に雪で塗り直すため）。
- 前回の沢筋のマスクで塗っていた仮の雪渓（Snow Patch と東面の Mask Area）は外した。
- 樹冠に雪は載せていない（残雪期は降雪から日が経ち、樹冠の雪は落ちている）。

検証: Release で遠景・真上・東面・森林限界付近を撮影（`data/Test/shiroumadake-qa/v5_*.png`）。雪の中に木が立たず、縁にダケカンバやオオシラビソが並ぶことを確認。Debug で開いて保存し直し、警告・エラーが無いことを確認。**注意**: Snow Cover の Base が River の後から砂礫の後へ変わったので、河床の掘り込みと最後の Blur を経ない地形で雪を積もらせている。ユーザーが調整したときの見え方と少し違う可能性がある。雪の縁が低い角度から見るとのこぎり状に見える所がある。River は雪の上から河床を掘るので、谷底の雪に溝ができうる（未確認）。

## 白馬岳の植生と岩の作り直し（2026-09-27 04:20）

ユーザーが空木岳（`utsugidake6`）の地形グラフを複製して `data/Scenes/shiroumadake/`（北アルプス、標高 1,051〜2,920 m、一辺 7,830 m）を作った。空木岳の標高帯と花崗岩の色のままだったので、多雪の北アルプスの植生と灰色の岩・砂礫に組み直した。変更前は `data/Test/shiroumadake-backup-20260927.zip`。

- **開くと地形が真っ黒だった**: ハイマツ（間隔 2.5 m）とミヤマハンノキ（3.5 m）の Scatter が GPU の配置上限（一辺 7,830 m では 3.83 m）を超え、評価が止まっていた。どちらも 4 m にし、ハイマツは株を大きく（2.4〜4.0 倍）した（赤岳と同じ）。
- **登山道**: `shirouma-dake_routes.geojson`（OSM）の trail から Path を作り直した（点 1,081 / エッジ 1,087、道路 12 本は入れていない）。Heightmap の位置（36.7565, 137.7686）で GeoJSON の標高との差は中央値 1.5 m。
- **標高帯**（実際の標高 → 相対は −1,051 m）: ブナ 〜1,500 m（新規、ブナのモデルを追加）、オオシラビソ 1,450〜2,300 m、ダケカンバ 1,550〜2,400 m（沢 〜2,500 m）、ミヤマハンノキ 1,750 m〜、ハイマツ 2,350 m〜（尾根 2,200 m〜）。ササはダケカンバ帯に加えてブナ帯の林床も覆う。オオシラビソは広い谷底（雪崩の走路、曲率の detail 160）を避けて尾根と斜面に置く。
- **森林限界より下の岩の露出**: 赤岳・天狗岳と同じく、植生の範囲（「境界のコントラストを引き締める」Levels）の読み手 6 か所の前に「森林限界より下（〜2,350 m）× 崖ではない（35〜45°）× 沢ではない」を max で足した。
- **山頂部の砂礫地**: 標高 約 2,650 m より上の窪み以外（ノイズで斑に）は植生を除き、砂礫のマテリアルで塗る（植生を除くだけでは下の土が見えた）。窪み（雪田）は草地のまま。
- **大雪渓**: 主稜線の東側（風下）を Mask Area で囲い、その中の大きな沢の谷底（標高 1,550〜2,600 m、傾斜 38° まで）に雪のマテリアルを塗る Surface（Snow Patch）を足した。木は雪渓に置かない。西面は雪が吹き払われる側なので付けない。
- **地面のマテリアル**（`data/Materials/`、テクスチャは既存のものを流用）: 岩 `MI_Rock_shirouma`（Icelandic Rock Cliff を明るく、彩度を落とす）、砂礫 `MI_Gravel_shirouma`（Gravel Ground xdusfjy、彩度 0.25 の灰色。空木岳の白いザレの Beach Gravel から替えた）、土 `MI_Soil_shirouma`（MI_Mud をこげ茶に）。

検証: Release で遠景・真上・東面・西面・稜線・森林限界付近・麓を撮影（`data/Test/shiroumadake-qa/`、`v1`〜`v4`）。変更前は地形が評価されず黒いので、変更前の比較画像は無い。Debug で開いて保存し直し、デバッグレイヤーの警告・エラーが無いことを確認。**残り**: 大雪渓の幅（今は 50 m 前後で、実物より細い）、雪田の高山草原（お花畑）専用のマテリアル、崖下の岩塊のモデル（Crumbling の点の石は空木岳の複製から Model Output に繋がっていないまま）、コメツガのモデル（オオシラビソで代用）。描画時間は測っていない。

## 天狗岳の森林限界より下の岩の露出（2026-09-26 16:30）

赤岳と同じく、植生の範囲の大元（「境界のコントラストを引き締める」Levels）の読み手 6 か所の前に max を挟み、「森林限界より下（相対 〜1,150 m = 標高 約 2,400 m、針葉樹林帯の上限と同じ。100 m でぼかす）× 崖ではない（35〜45°）× 沢ではない」を足した。あわせて Heightmap の最低標高を 1,403 → 1,247 m に直した（表示だけの値。ノードのメモと山頂 2,646 m に合わせる）。変更前は `data/Test/tengudake-backup-20260926.zip`。

検証: Debug で遠景と森林帯（標高 約 2,140 m）を変更前と並べて撮影（`data/Test/tengudake-qa/`）。森林帯の岩塊と尾根の点々とした岩の露出が消えて林が続く。保存し直して警告が無いことを確認。

## 赤岳のハイトマップの差し替え（2026-09-26 16:02）

ユーザーが赤岳のハイトマップを広い範囲のもの（`akadake_1536x1536.png`、一辺 5,900 m、標高 1,628〜2,875 m）に差し替えた。変更前は `data/Test/akadake-backup-20260926-v2.zip`。

- Heightmap の位置（中心の緯度経度）が前のまま（35.978, 138.362）で、新しい GeoJSON（`akadake_routes_1536x1536.geojson`）の標高と中央値 389 m ずれていた。ユーザー指定の 35.9691, 138.3728 に直した（GeoJSON の範囲の中心と一致し、標高の差は中央値 1.6 m / 90% 5.3 m）。
- 登山道を作り直した（trail / foot、点 863 / エッジ 862。道路 9 本は入れていない）。
- 標高帯は前回決めた実際の標高のまま、マスクの値を新しい底（1,628 m）に合わせて +272 m ずらした（ハイマツ 852 m〜、針葉樹林 〜872 m など）。範囲が低い所（1,628 m〜）まで広がったので、カラマツの植林（〜2,000 m）の面積が増えた。
- **森林限界より下の岩の露出**: 森林帯（2,100 m 前後）でも尾根の上に岩が露出し、遠景では木が抜けて明るく見えていた（岩の露出は土の被覆 = Snow ノードで決まり、天狗岳の複製のまま）。植生の範囲の大元（「境界のコントラストを引き締める」Levels）の読み手 6 か所の前に max を挟み、「森林限界より下（〜2,450 m、100 m でぼかす）× 崖ではない（35〜45° で落とす）× 沢ではない」を足した。高さと傾斜は Fluvial Erosion 直後の岩の層で測る（草の層で測ると循環する）。森林限界より上と崖・沢は岩のまま。

検証: Debug で遠景・真上・森林限界付近・森林帯を撮影し、岩の露出を絞る前（`v2_*.png`、`forest_all.png`）と後（`v3_*.png`）を比較（`data/Test/akadake-qa/`）。変更前のシーンは `data/Test/akadake-backup-20260926-v3.zip`。保存し直して、位置・登山道・標高帯が保たれ、警告が無いことを確認。

## Height Levels ノード（2026-09-26 15:36）

侵食の後で高さの範囲を元に戻す手段が無かった（Fluvial Erosion の Mask / 硬度は変化量を減らすだけで、縮んだ範囲を伸ばし直せない）ので、Height Levels（`heightLevels`、LayerKind 16 / NodeKind 52）を足した。シェーダは `CompositeHeightLevels.hlsl`（範囲のクリア → InterlockedMin/Max で集計 → 写し直し）。自動の範囲の集計用テクスチャ（R32_UINT 2×1）は標高マスクのものとは別に持つ（マスクの評価と順番が入れ替わっても取り違えないように）。設定はこの種類のレイヤーにだけ保存する（ほかのレイヤーの保存内容を変えない）。

検証: Debug ビルド（警告 0）、CTest 6 件（入力のない加工ノードのテストに追加）、DXC で 3 エントリをコンパイル。赤岳の地形を複製し、Output を Fluvial Erosion の直後（Levels なし / 既定 / 手動 100〜600 m）に付け替えてハイトを EXR で書き出し、範囲を測った（`data/Test/levels-qa/`）: 侵食後 1,933〜2,794 m → 既定で 1,900〜2,874 m、手動で 2,017〜2,459 m。どちらも期待した式との差は 0。保存と読み込みで設定が保たれること、プロパティの表示を `--screenshot-ui` で確認。**未確認**: Mask を繋いだときの見た目（式は Flatten Borders と同じ lerp）。

## 赤岳のシーン（2026-09-26 15:16）

ユーザーが天狗岳の地形グラフを複製して `data/Scenes/akadake/`（南八ヶ岳、標高 1,900〜2,874 m、一辺 3,950 m）を作った。変更前は `data/Test/akadake-backup-20260926.zip`。

- **登山道**: `akadake_routes.geojson`（location-viewer の書き出し、OSM）の trail / foot から Path を作り直した（点 692 / エッジ 697。天狗岳の登山道が残っていたのを置き換え）。範囲は Heightmap の位置（中心とサイズ）から出し、画像の上端を北とする。GeoJSON の標高とハイトマップの差は中央値 4.7 m（上下を逆にすると 160 m ずれる）。道路（road）は入れていない。変換は天狗岳の `build_trails.py` と同じ手順（端で切る、分岐でつなぐ、4 m で間引く、幅 2 m・フェザー 4 m）。
- **標高帯**: Mask Height は地形の底（Heightmap の最低標高）からの高さなので、底が 1,403 m の天狗岳の値を底 1,900 m の赤岳へ持ち込むと 497 m 上にずれる（森林限界が山頂を越え、標高 2,450 m にカラマツの植林が生えていた）。赤岳の実際に合わせて組み直した: 針葉樹林 〜2,500 m、ハイマツ 2,480 m〜（尾根 2,400 m〜）、ダケカンバ 2,100〜2,550 m（沢 〜2,650 m）、ミヤマハンノキ 2,450 m〜、スコリア 2,480 m〜、カラマツ 〜2,000 m、ササ 〜2,050 m。ノードのメモも標高と相対値を併記して書き直した。
- **訂正（2026-09-26 16:30）**: 当初「天狗岳のメモの標高は古く、実際の森林限界は約 2,580 m」と書いたが誤り。天狗岳の Heightmap のメモは「一番低い所を約 1,247 m」としており（1,247 + 1,399 = 山頂 2,646 m で整合）、メモの標高（森林限界 約 2,450 m ≒ 相対 1,200 m）が正しい。誤っていたのは Heightmap の最低標高の欄（1,403 m、最低標高の確認用シーンの値が紛れ込んだとみられる）で、1,247 m に直した。赤岳の標高帯は実際の標高から決め直したので影響しない。

検証: Release で遠景・中景・近景を変更前と並べて撮影（`data/Test/akadake-qa/`）。描画時間は中景で 6.5 → 6.7 ms/フレーム。Debug で開いて保存し直し、警告が無いことを確認。

## 西伊豆の植生の手直し — 写真に合わせる（2026-09-26 04:57）

西天城高原の写真（ササ原、道路脇のススキ、草原に点々と立つ低木）と比べて手直しした。元のファイルは `data/Test/nishiizu-backup-20260926-v2.zip`。

- **ハコネダケ**（`tools/blender/make_hakonedake.py`、出力は `data/Models/Hakonedake/`）: ササ（伊豆スカイライン型、上面が平らなクッション）の代わり。ササのスクリプトが元で、葉を細く（幅は長さの 12〜17%）、扇とカードを上へ立て、稈を 1.0〜1.5 m に高くし、色を鮮やかな黄緑に、艶を 0.62 に抑えた（0.45 では空を映して白っぽく浮いた）。芯は小さく深く沈める（カードを立てたので、ササと同じ大きさでは葉の間から突き出した）。LOD0 1.0〜1.2 万三角形。
- **ススキ**（`tools/blender/make_susuki.py`、出力は `data/Models/Susuki/`）: 夏の穂の出ていない株。幅 20 cm × 長さ 1.2 m の曲げたカード（葉 8〜11 枚を描く）を 60〜76 枚、外側ほど寝て垂れる噴水形。高さ約 1.3 m、広がり約 2 m。去年の枯れた稈が少し残る。LOD0 約 1,300 三角形。草原の 3 割ほどの斑に置く（間隔 2 m）。
- **地面のマテリアル**（`data/Materials/`、テクスチャは既存のものを流用）: 岩 `MI_Rock_nishiizu`（Icelandic Rock Cliff、暗い灰色の火山岩）、土 `MI_Soil_nishiizu`（Rocky Soil uhomdjolw、黒っぽい火山灰土）、砂礫 `MI_Gravel_nishiizu`（Rocky Soil vl4jecgg、灰色の火山性砂礫）、ササ原の地面 `MI_Sasa_nishiizu`（Wild Mossy Grass を鮮やかな黄緑に）。
- 草原に低木をまばらに散らす（草原のマスクを 0.06 まで薄めて低木の分布へ max）。
- ハコネダケとススキの配置マスクは、掛け算で 1 に届かないので Levels で持ち上げる（持ち上げないと株がまばらで地面が透けた）。
- 崩落の点に置いていた石（直径 10〜15 m）は伊豆の草原に合わないので Model Output から外した。

- **色の釣り合い（追記）**: ハコネダケの葉のアルベドが G 0.35（ブナの 3 倍）で、草原だけ蛍光色のように浮いていた。葉の色をスクリプトで 0.18、ススキを 0.23 → 0.16 に下げ、どちらも色むら（colorVariation）を入れた。遠景の地面 `MI_Sasa_nishiizu` も彩度 1.35 → 1.0、色相 +14 → +6、明るさ 0.62 → 0.55 に戻した。

検証: Release で近景・目線・中景を撮影（`data/Test/nishiizu-veg-qa/`、今回からウィンドウを出さずに起動）。描画時間は中景で 9.4 ms/フレーム（前回 7.5 ms）。Debug で開いて保存し直し、警告が無いことを確認。**残り**: ススキの穂（秋）、常緑広葉樹・ヒノキ・アセビ・マメザクラのモデル。

## 西伊豆の植生の作り直し（2026-09-26 04:04）

`data/Scenes/nishiizu/`（西天城高原道路、標高 148〜888 m、相対 0〜740 m）の植生を、天狗岳（八ヶ岳）の設定の複製から伊豆の植生へ組み替えた。元のファイルは `data/Test/nishiizu-backup-20260926.zip`。

- **草原（ササ原・牧草地）**: 元のハイマツの枠組み。上部（標高 約 620 m〜、尾根沿いは 約 530 m〜）の緩い斜面（18〜30°で切る）。木は置かない。ササのモデルを間隔 2 m・直径 3.2〜3.6 m で置く（描画距離 800 m）。草原の帯では岩・土の凸部も草の地面で覆う（林で隠れていた茶色のこぶが目立った）。
- **ブナ林**: 元のダケカンバの枠組み。上部（約 600 m〜、沢沿いは 約 550 m〜）の谷筋と、斑のノイズの林の島。**草原より優先する**（草原を優先するとまばらになった）。谷とノイズのマスクは Levels で境目を締める（なだらかだと草原に 1 本ずつ散らばった）。間隔 8 m。
- **スギの植林**: 元のシラビソの枠組み。麓〜中腹（約 670 m まで、上へ 120 m でブナ林と草原へ移る）。ブナと草原の所は除く。間隔 6 m。
- **低木の藪**: 元のミヤマハンノキの枠組み（アセビ・マメザクラの代わり）。上部の沢頭と急斜面。
- 削除: カラマツの植林、森林限界より上のスコリアと、森林限界で草を止めるマスク（最高点が 888 m なので効かない）。
- 草の層（Grass）のマスクに、草の層の地形で測った標高マスクを繋ぐと接続が循環する。上流（Sediment）の地形で測る標高マスクを別に置いた。

検証: Release で遠景・真上・中景・近景を撮影（`data/Test/nishiizu-veg-qa/`）。描画時間は中景で 7.5 ms/フレーム（RTX PRO 5000）。ササの描画距離を 1,500 m にすると 16.3 ms になり、遠くのササが白っぽく浮いたので 800 m のまま。Debug で開いて保存し直し、デバッグレイヤーの警告が無いこと、設定が保たれることを確認（保存でノードとモデルの ID は振り直される）。**残り**: 麓の常緑広葉樹（シイ・カシ）、ヒノキ、ススキ、アセビ・マメザクラのモデル。岩・土・砂礫のマテリアルは八ヶ岳のものを流用。ササの描画距離の境目（800 m）は中景で少し見える。

## スギとブナの植生アセット（2026-09-26 03:49）

西伊豆（西天城高原道路）の植生を作り直すために、`tools/blender/make_sugi.py`（出力は `data/Models/Sugi/`）と `tools/blender/make_buna.py`（出力は `data/Models/Buna/`）を追加した。

- **スギ**: カラマツのスクリプトが元。植林の木で高さ 18〜26 m、枝の付き始めは高さの 4.5〜5.5 割、細い円錐の樹冠。枝は 0.15〜0.3 m ごとに 1〜3 本（間隔が広いとモミのような水平な棚になった）。針葉のカードは 50 × 25 cm で、短い鎌形の針葉が前へ密着した縄のような小枝が枝分かれした房（最初は針葉が長く刺々しく、トウヒのように見えた）。暗い緑、覆い率 20.7%。樹冠が密なので芯を入れる。樹皮は赤褐色で縦に繊維状に裂ける。Var1〜3 は LOD0 2.5〜2.9 万、LOD1 約 1 万、LOD2 約 0.4 万三角形。
- **ブナ**: ダケカンバのスクリプトが元。高さ 14〜20 m、幹 1 本が高さの 3〜4 割で 2〜4 本の大枝に分かれ（1 本は主幹のように立つ）、丸いドーム形の樹冠（大枝を外へ倒すと花瓶形になり、上が空いた）。葉はブナ用に描く（`draw_buna_leaf`。卵形、縁は側脈の先で浅く波打ち、8〜10 対のまっすぐな側脈）。カードは 50 cm 角で、ジグザグの小枝に 2 列で付く葉と側枝 3〜4 本、覆い率 21%。樹皮は灰白色でなめらか、地衣類のまだら。三角形を枝の筒から葉へ回した（最初は筒の節が細かく、葉がまばらだった）。Var1〜3 は LOD0 2.1〜4.1 万、LOD1 0.7〜1.3 万、LOD2 0.3〜0.5 万三角形。
- 葉のマテリアルの色むらはスギをシラビソ、ブナをダケカンバに寄せて手で入れた。インポスターは 6 モデルとも焼いた（`--bake-impostors`）。

検証: Blender 5.2 で生成し、Cycles で LOD0 を目視（同じ光の条件では既存のダケカンバも同じくらい暗く写るので、明るさはアプリで確認）。確認用に西伊豆のシーンを `data/Test/sugi-buna-qa/` に複製し、シラビソをスギ、カラマツをブナに差し替えたもの（ブナだけの版も）を Release で撮影。スギは細い円錐の植林、ブナは明るい緑の丸い樹冠の林に見えることを確認。**未確認**: LOD の切り替わりとインポスターの境目の見え方（中景で遠くの尾根ほど白っぽく見えるのが、空気遠近と日向の斜面によるものかインポスターの明るさか）、負荷、本番のシーン（`data/Scenes/nishiizu/`）への組み込み。

## Heightmap の位置（2026-09-26 02:46）

Heightmap ノードの `TerrainScale` に、地形の中心の緯度・経度（`hasLocation` / `latitude` / `longitude`、double）を足した。目的は、LLM などに場所の手がかりを渡すこと（OSM から道路を取る、ランドマークを探すなど）。形や評価には効かない。

- **持つのは中心だけ。** 範囲は中心と正方形の `sizeMeters` で決まるので、東西南北の端は入力にも表示にも出さない（計算は読む側に任せる）。
- 保存は `scale.location` の `latitude` / `longitude`（持っていなければ書かない）。
- 緯度・経度の行はスライダーではなく文字入力。float のスライダーだと経度 138 度で刻みが約 1.5 m になり、打った値が保存で崩れるため（`PropertyFloat` の直接入力の控えは ImGui の状態置き場を使っていて、double を持てない）。
- **注意（未対応）**: DEM の画像は普通「上端が北、右端が東」。一方、ワールドでは画像の上端（v = 0）が -Z に来て、太陽の方位（`Ephemeris` の北 0 度 → `LightSettings::Direction` で +Z）では北が +Z。つまり、北が上の DEM を読み込むと、太陽から見て南北が反転した地形になる。天体モードで太陽の位置を合わせるなら、どちらかを揃える必要がある。

検証: Debug ビルド（警告 0）、CTest 6 件。天狗岳のテストシーンに位置を入れて開き、`--screenshot-ui` で表示を確認し、`--save-project` で書き戻しの値が崩れないことを確認（`data/Test/geo-qa/`）。

## シーンを開く時間の短縮（2026-09-25 23:17）

起動が遅いという指摘を受けて内訳を測った。ログに起動からの経過秒を付けて（`core/Log.cpp`）Release で天狗岳を開くと、15.5 秒のうちシーンの読み込みが 7.9 秒、その後のインポスターの画像読み込みが 4.0 秒で、いずれも画像のデコードを 1 枚ずつメインスレッドで行っていたのが原因（4K の EXR が 1 枚 1.1 秒、2K が 0.27 秒、3072² の PNG が 0.1 秒）。変更前のコミットと比べても同じ時間で、レビューの変更が原因ではない。

`core/ImageIo` に `PrefetchImages` / `DiscardPrefetchedImages` を足した。渡したパスを裏でデコード（同時にコア数まで）し、後の `LoadLdrImage` / `LoadHdrImage` / `LoadExrImage` が同じパスなら結果を受け取る。ログは受け取った側（メインスレッド）で出すので、ログのシンク（ステータスバー）を別スレッドから触らない。使う場所は `io::LoadProject` のテクスチャ一覧と、`Application` のインポスターの `Sync` の前。

結果（Release、天狗岳、`--screenshot-frame 2`）: 全体 15.5 → 5.5 秒、シーンの読み込み 7.9 → 2.2 秒、インポスター 4.0 → 0.8 秒。残りの大きなものは HDRI を 2 回読んでいる（較正とサムネイル、0.4 秒）のと、ヘッドレス時のスクリーンショットの PNG 書き出し（1.7 秒）。

検証: Debug / Release ビルド、CTest 6 件。変更前後のスクリーンショットを比較し、差は雲の時間変化の範囲内（同じビルドを 2 回撮ったときと同程度）であることを確認。

## コードレビューに基づく修正と整理（2026-09-25 20:06）

全体を領域ごと（rhi / renderer、compositor / graph、app / ui / io、shaders / tests / CMake）にレビューし、検証できた指摘を直した。直したものは changelog の「コードレビューに基づく修正と整理」を参照。主なもの:

- **PaintMask**: 同じマスクへ続けてディスパッチするとき UAV バリアが無かった（ブラシは read-modify-write）。
- **CompositeScatter**: 配置 / 色むらマスクをテクセル添字で読んでいたが、マスク op のテクスチャは合成解像度と違いうる（Fluvial）。UV で読むようにした。
- **法線**: River の水面と Blur の法線合成を lerp から RNM へ。`FlattenNormal` の z に下限（NaN の伝播止め）。
- **SceneComponents**: 保存のたびにペイントのコピーとバックアップが増え続けていた。整理はシーン本体の書き込みが成功した後に行う（ロールバックの前に消すと戻した本体が無いファイルを指す。テストで発覚）。
- **ProjectWorkspace**: `m_knownUids` が移動前のパスを持ち続け、同じパスへ保存した新アセットが古い ID に付け替わる。`SaveAsset` で更新し、`Scan` で消えた ID の対応を捨てる。
- **MaterialEvaluator**: 読み手の無いマスクサムネイルを削除、配置点セットの解放漏れ、op 0 個のときの作業テクスチャ、積雪の集計テクスチャの大きさ、キュー作り直し時のフェンスの生ポインタ。
- **テスト / CMake**: 一時ディレクトリの増殖を止めた。共通コンパイル設定を `tg_common_options` に集約し `/MP` を足した。

**見送ったもの（レビューで挙がったが今回は直していない）**:

- `NodeGraph::CompileCloud` / `CompileCloudShapes` の版ごとのメモ化。試したが、`FindMutableNode` で設定を書き換えて版を上げずに再コンパイルする使い方（テストが実際にそうしている）があり、古い結果を返す危険があるので戻した。やるなら設定の書き換え経路を版に結びつけてから。
- `Atmosphere::Update` の環境マップ再構築で `ExecuteImmediate`（GPU 待ち）が 5〜9 回走る件、`PreviewRenderer::Resize` の 3 回の同期。構造の変更になるので別作業。
- Fluvial Erosion の反復ごとの定数バッファ確保（反復 × 5 パス）。ルート定数へ移す案。
- MultiScaleBreach の CPU 処理が UI スレッドで同期に走る件。
- Droplet の流量カウンタ（int32、4096 刻み）が 52 万回以上の到達で溢れる件。
- シェーダの重複ヘルパ（MapLod / SampleMap の 3 重定義、InstanceHash の 2 重定義、Fluvial と River の共通関数、IBL の split-sum ブロック）。まとめる価値はあるが描画結果に関わるので別作業。
- `.gitignore` の `docs/reference/*` が CLAUDE.md の運用（設計資料は docs/reference へ）と食い違っている件。意図（再配布できない資料を外す）があるはずなので判断待ち。
- ノードエディタと各オーバーレイの直書きの色（`ApplyTheme()` 集約のルールから外れている）。

検証: Debug ビルド（警告 0）、CTest 6 件、変更したシェーダは DXC で単体コンパイル。天狗岳とベルニナのシーンを `--screenshot` で撮り、描画が崩れていないこととデバッグレイヤーの警告が無いことを確認（`data/screenshots/review/`）。River の水面法線と Blur の法線は変更前との比較はしていない（合成式の違いは部分被覆の所だけ）。

## 最低標高と Height Range の実寸（2026-09-25 19:34）

`graph::TerrainScale` に `baseElevationMeters`（ハイト 0 の所の標高、既定 0）を足した。保存は Heightmap ノードの `scale.baseElevation`（0 なら書かない。古いファイルを開いただけで変更扱いにしないため）。Heightmap ノードのスケール節に「最低標高」と読み取り専用の「最高標高」、プレビュー設定の実寸の表示に「最低標高」を並べた。表示にだけ使い、評価には効かない（plan の「地形の位置情報」の最初の一歩）。

Height Range（`Application::DrawHeightGuide`）は、高さのラベルを「正規化値  標高」に、底の枠の手前の 2 辺に一辺の長さを出すようにした。ラベルを置く角は、画面に収まる角（高さ 0 と 1 の点が両方ビューポート内）のうちカメラに一番近いもの（一番近い角は寄ると画面外に出やすい）。文字に 1 px の暗い影を敷いた。Mask Height の最低 / 最高標高は底からの高さのままで、名前が同じなので nodes.md に注記した。

検証: Debug / Release ビルド、CTest 6 件。天狗岳の地形のコピーに最低標高 1,403.4 m を入れた確認用シーン（`data/Test/elev-qa/`）で、`1.0  2,802 m` / `0.5  2,103 m` / `0.0  1,403 m` と `7,910 m` が出ることを確認（`elev-ui3.png`）。`--save-project` で保存し直しても値が残り、最低標高 0 の Heightmap には書かれないことを確認。デバッグレイヤーの警告なし。**未確認**: Heightmap ノードのプロパティ欄の見た目（`--screenshot-ui` で選んだノードの欄は撮っていない）。

## 作業中だけ隠すもの（2026-09-25 17:48）

ハイトマップの編集中にインスタンスが邪魔になるので、ビューポートの Display メニューに「Hide」の Instances / Clouds / Snow Plumes を足した。`renderer::PreviewRenderer::WorkHide`（`WorkHidden()`）に持ち、保存しない。インスタンスは影パスと本描画の `drawInstances`、雲は大気に渡す `effective.clouds`、雪煙は描画の条件で、シーンの表示（`ShowTerrain` / `ShowClouds`）に加えて見る。隠している間は Display ボタンを警告色にし、シーン階層の目のツールチップに一時的に隠していることを添える。

検証: Debug / Release ビルド。天狗岳の確認用シーン（`data/Test/backlit-qa/frontlit.tgscene`）を、既定値を一時的に「隠す」にしたビルドと通常のビルドで撮り比べ、木と雲・雲影が消えること、Display ボタンが警告色になること、GPU 10.9 → 1.6 ms、デバッグレイヤーの警告なしを確認（`hide-compare.png`。既定値は戻した）。**未確認**: メニューの開いた見た目と、ツールチップ（マウス操作が要る）。

## ノードの循環の警告（2026-09-25 15:53）

接続は以前から `CanCreateLink` が循環を弾いていたが、断った理由は出ず（線が赤くなるだけ）、読み込んだファイルが循環していても黙って読んでいた（評価は深さ 32 で打ち切るだけ）。

- `graph::LinkCheck` と `NodeGraph::CheckLink`（繋げない理由を返す。`CanCreateLink` はこれが Ok か）を追加。グラフエディタで断ったとき、循環と型違いはツールチップで理由を出す。
- `NodeGraph::FindCycleNodes`（循環に入っているノード、ID 昇順）を追加。`Replace`（読み込みとアンドゥ）の後に循環があればログに警告する。
- グラフパネルは `Application::GraphCycleNodes`（グラフの版ごとに求め直す）で、循環に入っているノードをエラー色の枠（太さ 2）で囲み、パネル上部に外し方を出す。

検証: Debug ビルド、CTest 6 件（NodeGraphTests に、Cycle / TypeMismatch / Ok の判定と、循環したリンクを Replace で流し込むと FindCycleNodes が輪の中のノードだけを返すことを追加）。確認用のプロジェクト（`data/Test/cycle-qa/`、Surface 2 つを輪に繋いだもの）を Debug で開き、警告のログ、赤枠、パネルの文を確認し、評価が止まらないことも確かめた（`cycle-ui.png`）。**未確認**: 繋ごうとして断られたときのツールチップ（マウス操作が要る）。

## 点の多いパスの編集表示を軽くする（2026-09-25 14:48）

天狗岳の登山道を OSM 由来のデータ（点 2,345 / エッジ 2,334）で組んだところ、Path ノードを選んでいる間の編集表示が 1 フレーム約 78 ms（入力 28 ms + オーバーレイ 49 ms）かかっていた。ImGui の描画ではなく、毎フレームの全件探索が原因（点・エッジの ID 検索、エッジが属する鎖の検索、鎖の曲線の種類の判定、`BuildPathStrands` の `EdgeCount`。いずれも点やエッジの数の 2 乗）。

- `PathSettings::FindPoint` / `FindEdge` を二分探索にした（ID を振った順に足すので通常は昇順。外れたら全件探索に戻る）。
- `BuildPathStrands` は最初に点 → エッジの表を作ってから辿る（辿る順は従来と同じ）。
- 画面用キャッシュ（`PathScreenCache`）に、点の ID → 添字、エッジ → 鎖、鎖が曲線かの表を持たせた。
- 入力処理と描画で同じフレームにキャッシュを 2 回作っていたので、同じフレームで中身（点・エッジ・経路の内部点）とカメラ・ビューポートのハッシュが一致すれば使い回す。

結果（Release、天狗岳、パスを選んだ状態、60 フレーム平均）: 入力 28.4 → 2.0 ms、オーバーレイ 49.4 → 1.3 ms。改善前後のスクリーンショットでオーバーレイの表示が変わらないことを確認（`data/screenshots/tengu-trails/before.png`、`after2.png`）。計測用のログは一時的に入れて取り除いた。

検証: Debug / Release ビルド、CTest 6 件（NodeGraphTests に、並びが ID 順でなくても FindPoint / FindEdge が引けること、BuildPathStrands が並びに依らず同じ本数の鎖を作ることを追加）。**未確認**: 点のドラッグやギズモでの移動など、編集操作中の手応え（起動引数では操作できない）。GPU で描く案（深度で隠れた線を隠せる）は未着手。

## パスの鎖の設定のコピーと貼り付け（2026-09-25 13:22）

`graph::PathEdgeStyle`（エッジの設定のうち、曲線 / 丸め / クロソイド比、幅の上書き、蛇行、経路探索の種類とパラメータ）と `GetPathEdgeStyle` / `ApplyPathEdgeStyle` を追加した。つながり・向き・経路の結果（内部点）は含まない。貼るときに経路探索の設定が変わったエッジは `routed = false`（なしなら内部点も捨てる）にして計算し直す。クリップボードは `Application::m_pathStyleClipboard`（アプリ内。別の Path ノードへも貼れる）。入口はビューポートでエッジを右クリックしたメニューの「鎖の設定をコピー」「鎖の設定を貼り付け」と、プロパティの「選択した鎖」の「設定をコピー」「設定を貼り付け」。貼る先は選んでいる鎖のエッジ全部。

検証: Debug ビルド、CTest 6 件（NodeGraphTests に、設定だけを写すこと・同じ設定では変更にならないこと・経路探索が同じなら経路を保つこと・なしを貼ると内部点を捨てることを追加）。**未確認**: アプリでの操作と `--screenshot-ui` での UI の目視（鎖を選んだ状態を起動引数で作れないため）。

## インポスターを起動引数で焼き直す（2026-09-25 06:58）

`--bake-impostors <モデル.tgmodel | all>`（繰り返し可）を足した（`Application::BakeRequestedImpostors`）。`--project` のシーンを開いて数フレーム描いた後、指定したモデルを「作成」ボタン（`ProcessImpostorWork`）と同じ `ImpostorLibrary::Bake` と置き場所で焼き、`SaveSharedAssets(only = .tgmodel)` でモデルだけを保存して終了する。シーンに無いモデルは `LoadSharedAsset` で読み込む。あわせてシラビソとカラマツの葉（と芯）のマテリアルに色むらを設定し、カラマツの葉の法線をほかの針葉樹と同じ値（外形 2.4、上へ 0.3）に戻した。

検証: Debug ビルド。天狗岳のシーンで Shirabiso_Var1〜3・Shirabiso_Dead_Var1・Karamatsu_Var1〜3 を焼き直し（約 1 分）、画像の更新と .tgmodel の LOD 距離・マテリアルの並び・variation の保持、シーンのファイルに手が入らないことを確認。**未確認**: 焼き直したインポスターのアプリでの見え方。

## LOD の既定の距離と RTV の枠（2026-09-25 06:44）

- `renderer::LodStartDistance` の既定（`.tgmodel` に `lodDistances` が無い段）を、最大寸法の 10 倍・以降 3 倍から、**4 倍・以降 3 倍・どの段も 300 m で頭打ち**にした（描画効率を優先）。天狗岳でカラマツ（高さ 16〜24 m、距離未設定）を植林として置いたところ、インポスターへの切り替えが約 2.2 km 先になり、LOD0〜2 のまま大量に描かれて重かった。ユーザーが距離を設定したら速くなったので、既定そのものを見直した。設定済みの値は変わらない。
- `rhi::Device` の RTV ヒープを 64 → 1,024 枠、DSV を 32 → 64 枠にした。マテリアルのサムネイルが 1 枚ずつ RTV を持ち続けるので、植生のマテリアルを足しただけで尽き（「ディスクリプタヒープが枯渇しました (capacity=64)」）、その後の描画先が作れず地形が出なかった。

検証: Debug ビルド、CTest 6 件（ModelImportTests の既定値の確認を新しい式にし、背の高いモデルが 300 m で頭打ちになることを追加）。RTV の枠を増やした後、天狗岳のシーンで枯渇のエラーが出ないことを確認。**未確認**: 新しい既定値での天狗岳の負荷（ユーザーはカラマツの距離を手で設定済み）。

## 天狗岳の植生（シラビソ・カラマツ・赤茶の砂礫）（2026-09-25 06:44）

`tools/blender/make_shirabiso.py`（シラビソと立ち枯れ、`data/Models/Shirabiso/`）と `tools/blender/make_karamatsu.py`（カラマツ、`data/Models/Karamatsu/`）を追加。どちらもオオシラビソのスクリプトを元にした。シラビソは高さ 8〜14 m、枝の付き始め 3〜4 割、櫛の歯のように左右へ開く針葉（気孔帯は控えめ。多いと青白く見えた）、灰白色の樹皮。立ち枯れは葉が無く、枝が折れて短い。カラマツは高さ 16〜24 m の植林の木で、不規則に 2〜4 本ずつ出て先が反る枝、短枝の房（20〜40 本）のカード、赤褐色の鱗状の樹皮。透けた樹冠から暗い塊が見えるので芯は入れない。砂礫は `Materials/MI_Gravel_yatsugatake.tgmat`（赤茶の Gravel Ground を少し暗く赤寄りに）。天狗岳（`data/Scenes/tengudake/`）では実寸を 7,910 m / 1,399 m にし、標高帯を森林限界 約 2,450 m で分け直し、針葉樹林をシラビソ主体（立ち枯れを少し）、麓にカラマツの植林、森林限界より上に赤茶の砂礫を置いた。一辺 7.9 km では Scatter の間隔を 3.87 m より細かくできないので、ハイマツとミヤマハンノキは 4 m にして株を大きくした。

その後、カラマツのインポスターが明るい塊になって浮いたので、針葉の色を下げた（テクスチャの葉の G をリニア 0.157 → 0.081、焼いたインポスターの平均 0.106 → 0.062。シラビソは 0.038）。明るすぎたうえ、インポスターでは透けた隙間の暗さと芯の暗さが無くなり、手前の葉だけの塊になるため。

検証: Blender 5.2 で生成し、Cycles で並べて目視。天狗岳を Debug で開いて針葉樹林帯を目視。**未確認**: 山頂付近の赤茶の砂礫と、低い所（カラマツ）の見え方（撮影が評価の途中で終わっていた）。**注意**: Model Scatter は置くモデルの種類ごとに全点をカリングし直すので、種類を増やすと重くなる（針葉樹林は 4 種類に絞った）。

## シーンの複製（2026-09-25 05:04）

`io::DuplicateScene`（`SceneComponents`）を追加し、アセットブラウザの `.tgscene` の右クリックに「シーンを複製…」を足した。シーンのフォルダと同じ階層に新しい名前のフォルダを作り、シーンと同じフォルダにある部品（地形・雲・空）を `ReadAsset` → uid を消して `SaveAsset`（新しい ID）でコピーし、シーンの参照を付け替える。部品のペイント（`paintMasks[].source`）は `<部品名>.assets/` へコピーして `.meta` ごと新しい ID にする。別のフォルダの部品、マテリアル・モデル・テクスチャは共有のまま。シーンの `sceneUid` も振り直す（サムネイルを ID で持ち分けるため。`ProjectWorkspace::NewId` を足した）。ファイル名は元のシーン名で始まる部分を置き換え、それ以外は「新しい名前_」を頭に付ける。同名のフォルダがある・フォルダ名に使えない名前・古い形式（部品を持たない）のシーンは断る。途中で失敗したら作りかけのフォルダを消して ID を読み直す。同じ作業を手で行い、`data/Scenes/tengudake/` を `utsugidake6` から作った。

検証: Debug ビルド、CTest 6 件（SceneComponentsTests に、同じフォルダの部品はコピー・別のフォルダは共有、新しい sceneUid、ペイントのコピー、名前の置き換え、複製が開けること、同名フォルダと不正な名前を断ることを追加）。`tengudake` のシーンを開き、シーン階層に新しい部品が並ぶことを確認。**未確認**: アプリの画面からのメニューとモーダルの操作（起動引数では開けない）。

## ササの植生アセット（2026-09-25 04:34）

`tools/blender/make_sasa.py` を追加（伊豆スカイラインのような背丈ほどのササの群落、出力は `data/Models/Sasa/`）。1 本ずつではなく約 2 m のまとまりを 1 モデルにし、隣と重ねて絨毯にする。稈 58〜74 本（高さ 0.9〜1.3 m、上面はほぼ平ら）の上 4 割に、扇状に葉の開いた小枝のカード（32 cm 角。主軸の先と左右の横枝の先の 3 つの扇、葉は長さ 15〜25 cm の披針形で縁は滑らか、平行脈）を付ける。葉はササ用に描く（`draw_sasa_leaf`、広葉樹の `LeafCanvas.leaf` は卵形で鋸歯があるため）。覆い率 14.9%（細い葉なので、カードの枚数で樹冠を閉じる）。樹冠の法線は高さの場を上へ半分寄せ、まとまりの縁で倒しすぎない。芯は高い房だけから作って 20 cm 沈める（縁で暗い塊が垂れて見えた）。Var1〜3 は LOD0 0.8〜1.0 万、LOD1 約 0.4 万、LOD2 約 0.1 万三角形。

検証: Blender 5.2 で生成し、1 まとまりと 9 × 9 の群落を Cycles で目視（`data/screenshots/sasa_blender_field.png`）。確認用シーン `data/Scenes/utsugidake6/sample_utsugidake_6_sasa_demo.tgscene`（色むらの例の複製に、緩い斜面 × パッチのマスク、間隔 2 m・直径 3.2〜3.6 m の Scatter、Model Scatter を足した）を Debug で開き、近景と中景を撮影（`data/screenshots/sasa_demo_near_far.png`）。最初は株が丸いクッションの並びに見えたので、上面を平らにし、重なりを広げ、LOD2 のカードを細かくした。**負荷**: 中景で約 3.5 万株が LOD2 のまま影の各段にも描かれ、GPU 16 → 53 ms（Debug）、三角形 1.7 → 6.1 億。**未確認**: インポスター（アプリで焼く必要がある）、描画距離と LOD 距離の調整、Release での負荷、ササのマテリアルの色むら。

## 植生の色むら（2026-09-25 00:56）

配置した株の色に、地形に沿ったまとまりのある色むらを付けられるようにした。方針は plan.md の「植生の色むらと季節」。「どこで」をグラフ、「何色に」を樹種のマテリアルが持つ。

- **点の属性**: `PlacementPointSet::attributes`（RGBA16F、候補と同じ番号で 1 行 1 点。x = 色むら、yzw は予約）。散布の `CsPoints` が株の中心で Variation のマスクを 1 回引いて書く（未接続は中立の 0.5）。崩落の点は属性を持たない（描画で中立）。
- **Scatter の Variation 入力**: Mask の後ろに 3 つ目の入力として足した（古いファイルはピンが足される）。`MaterialLayer::variationMaskOp` へコンパイルし、点だけのレイヤーは分布マスクと Variation の両方の依存の後ろに差し込む（Variation だけがチェーン外に依るときは縛らず、中立へ落ちる）。
- **マテリアルの色むら**: `ColorVariation`（値 0 / 1 の端の色相・彩度・明度と、株ごとの個体差 ±）。0.5 から離れるほど端の調整へ線形に寄せる。式はベースカラーの調整（`AdjustBaseColor`）と同じ。既定は何もしないので、葉のマテリアルにだけ設定する。保存は `colorVariation`（既定なら書かない）。
- **描画**: 頂点シェーダで株の値（属性 + 個体差）を求め、`ApplyColorVariation` をメッシュとインポスターで共有する。
- **インポスター**: 色むらは焼かず、3 枚目のアトラス（`_Impostor_V.png`、r = 色むらを受ける割合。色むらを持つマテリアルの画素で 1）を焼いて、描画時に株ごとに掛ける。応え方はモデルに 1 つ（LOD0 で先に現れる、色むらを持つマテリアル）。作り直す前のインポスターは全画素が受ける（モデルのプロパティで案内）。焼き込みのため `GraphicsPipelineDesc::rtvFormat2`（3 枚目の MRT）を足した。

検証: Debug ビルド、CTest 6 件（NodeGraphTests に Variation のピン・op の解決・差し込み位置を追加）。DXC で CompositeScatter（CsPoints / CsScatter）、ImpostorBake（VsBake / PsBake / CsDilate）、ModelPreview の全エントリをコンパイル。確認用シーン（`data/Scenes/utsugidake6/`）を Debug で開き、デバッグレイヤーの警告なく、株が従来どおり（中立で）描かれることを確認。**未確認**: 色むらを実際に設定したときの見え方（マテリアルの設定と Variation の接続、インポスターの作り直し）、UI の画面（`--screenshot-ui` 未撮影）。

## 登山道のつづら折りと蛇行（2026-09-25 00:18）

登山道の線形をじぐざぐにした。

- **つづら折り**: 登山道の経路探索は、探索の格子を地形より細かくする（`PathRouteQuery::refine`。自動では 1 セルが 2 m 前後になるまで、最大 4 倍。地形とAvoid は双一次で引き伸ばす）。つづら折りの脚は 10〜30 m と短く、経路探索の地形（512²、この地形で 1 セル約 7.8 m）では表せなかった。間引きの許容差は、登山道では細かい格子の 1 セル（またはエッジの幅の 1/4）にした（これまでは点の既定の幅 24 m の 1/4 で、6 m 以内の折り返しが消えていた）。行き先のセルごとに決まる値（勾配・谷らしさ・避ける所）は探索の箱の中で先に求め、探索中は向きに依る横断勾配だけを計算する。
- **蛇行**: エッジ（鎖）に「蛇行」（振れ幅 m、既定 0）と「蛇行の波長」（既定 20 m）を足した。`SamplePathStrand` で標本を弧長で打ち直し（1 波長を 8 分割）、進む向きと直角に 2 オクターブの 1 次元ノイズでずらす。鎖の両端では波長の半分で 0 へ絞り、つなぎ目はずらさない。m で持つので、地形の一辺を `BuildPathSegments` / `SamplePathStrand` へ渡す（Mask Path と Surface の UV Path はパスの Base のチェーンの実寸、ビューポートの表示はプレビューの一辺）。
- **Mask Path の間引き**: 線分が数千本になっても重くならないよう、`CsPath` を 8×8 テクセルのまとまりごとに線分を 64 本ずつ読み、幅 + フェザーの範囲が届くものだけを共有メモリの一覧に集めてから比べる形にした（結果は全部と比べたときと同じ）。Mask Area と Surface の UV Path は総当たりのまま。

検証: Debug / Release ビルド、CTest 6 件（NodeGraphTests に、60% の斜面を許容 15% で登ると左右に 2 回以上折り返すこと、蛇行 3 m で横へ 1〜3.5 m 振れて両端は動かないこと、蛇行 0 では振れないことを追加。既存の稜線・避ける所のテストは細かい格子でも通る）。DXC で CsPath / CsArea をコンパイル。同じデータで書き換え前後のシェーダの画を比べ、差が 2 を超える画素 0.00%。**未確認**: アプリでの操作（登山道・蛇行の設定と再計算）と、実際の地形での見え方、細かい格子での経路探索の所要時間。

## 経路探索に「登山道」を足す（2026-09-24 23:28）

パスの経路探索に `PathRoute::Trail`（登山道）を足した。道路（許容勾配の超過だけがコスト）に加えて、1 歩の係数へ次を足す（どれも 1 以上なので A* の見積もりはそのまま使える）。

- 勾配の超過（許容の既定 25%。道路の 10% では直登を嫌いすぎる）。
- 横断勾配: 進む向きと直交する斜面の傾きが約 24°（tan 0.45）を超えた分の 2 乗。急な斜面を横切る区間を嫌う。
- 稜線の好み: 周り（半径 40 m、積分画像で平均）より低いほど 1、平らで 0.5、稜線で 0 の「谷らしさ」に重み（既定 1）を掛ける。
- 避ける所: Path ノードに足した `Avoid`（Mask）入力のマスク × 避ける強さ（既定 4）。
- 曲がりのペナルティは 12 m（道路は 30 m）。細かめのつづら折りを許す。

Avoid のマスクは `NodeGraph::CompilePathRouteInputs` で Base のチェーンと一緒にコンパイルし、経路探索用の評価器（512²）で焼いて `MaterialEvaluator::ReadbackMaskOp` で CPU へ読み戻す。**Avoid のマスクが読むレイヤー由来のマスク（川・積雪など）は、Base のチェーンに居るものだけ効く**（居なければ繋いでいないのと同じ）。エッジの設定（稜線の好み・避ける強さ）は保存する（`ridgeWeight` / `avoidWeight`、登山道のときだけ書く）。

検証: Debug ビルド、CTest 6 件（NodeGraphTests に合成地形のテストを追加: 半円の尾根の両端を結ぶと、稜線の好み 0 では間の谷をまっすぐ、5 では尾根を回る。避ける四角は、強さ 0 では突っ切り、20 では回り込む）。Path を含む既存のシーン（`data/Scenes/utsugidake6/`）がエラーなく読めることを確認（古いファイルの Path には Avoid のピンが足される）。**未確認**: アプリでの操作（登山道への切り替え、Avoid の接続、再計算）と、実際の地形での経路の見え方。

## ミヤマハンノキの植生アセット（2026-09-24 22:14）

`tools/blender/make_miyamahannoki.py` を追加（森林限界付近の株立ちの広葉樹の低木、出力は `data/Models/Miyamahannoki/`）。根元から幹が 8〜14 本、雪に押されて寝てから 40〜62° へ立ち上がり、高さ 2〜3.5 m・幅 3〜5 m の丸い藪になる。最初は幹が立ちすぎて花瓶形（V 字）で葉が上に偏ったので、幹を寝かせ、枝を低い位置から長めに出し、幹の途中からも葉を付けた。葉は幅の広い卵形で縁が二重のギザギザ（30 cm 角のカードに 9〜12 枚、覆い率 29%）、ハイマツと見分けがつくよう明るく艶のある黄緑（ラフネス 0.45）。法線と芯はダケカンバと同じ外形から（房の半径の 2.2 倍）。Var1〜3 は LOD0 2.2〜3.0 万三角形。広葉樹の葉を描く `LeafCanvas` をダケカンバのスクリプトから `vegetation.py` へ移し、葉の幅の範囲を引数にした（ダケカンバのテクスチャ 4 枚と三角形数が移す前と一致することを確認）。モデルのフォルダが `Models` に改名されたので、スクリプトと vegetation-assets.md の出力先の表記を揃えた。

検証: Blender 5.2 で生成し、葉のテクスチャと 3 種の LOD0 を Blender のレンダーで目視。確認用シーン（`data/Scenes/utsugidake6/`）に分布（ハイマツ帯の沢筋と急斜面、藪の塊。ハイマツとダケカンバの分布から除く）を組み、エラーなく開けることと、ハイマツが沢筋で抜けることを確認。**未確認**: インポスター、Model Merge への接続とアプリでの見え方。

## 大文字・小文字だけの改名（2026-09-24 21:48）

アセット欄でフォルダやファイルの名前を大文字・小文字だけ変えても（`models` → `Models`）何も起こらなかった。`io::RenameAsset` / `RelocateAsset` が改名前後を大文字・小文字を区別せずに比べ（`SamePath`）、同じ場所として何もせず戻っていた（ファイルは「移動先が既にある」でも止まる）。綴りが違えば改名するようにし、Windows で綴りが変わらないことがあるので一時的な名前を経由して改名する（`RenamePath`）。.meta とペイントデータも同じく揃う。

検証: Debug ビルド、CTest 6 件（HistoryThumbnailTests にフォルダとファイルの大文字・小文字だけの改名を追加し、ディスク上の綴りと参照の解決を確認）。Release はアプリが起動中でリンクできず未確認。**未確認**: アプリの画面からの改名操作。

## 配置の点をプレビューの評価で作る（2026-09-24 18:22）

Model Scatter の点を、点の元（散布 / 崩落）ごとの評価器ではなく、プレビューの評価器 1 本で作るようにした。点の元ごとの評価器は上流を丸ごと評価し直すので、4096² の合成で 1 本約 2.5 GB を持っていた（点の元 2 つの植生シーンで評価器まわり 7.6 GB、全体 10.5 GB）。

- `NodeGraph::CompileLayersWithPoints`: 出力のチェーンをプレビューしているときだけ使う。Model Output へ繋がる点の元に `MaterialLayer::pointsId` を付ける。チェーンに居てマスクの依存がその手前に揃っていればその場で、居なければ（または揃っていなければ）**マスクが依存するレイヤーすべての後**へ「点だけ」のレイヤー（`pointsOnly`、形は描かない、Height へ書かない）を差し込む。崩落は形を作らないと点が出ないので、チェーンに居て依存が揃っているときだけ。下地が本流から分かれた加工を挟む元と、途中のノードをプレビューしている間は、従来どおり元ごとの評価器で作る。
- `MaterialEvaluator`: 点の組を `pointsId` ごとに持つ（`PlacementPointSet`）。評価のたびに作り直し、作らなかった組は 0 点にする。`Application::PlacementPointsOf` が本体と元ごとの評価器のどちらかから引く。
- **Mask だけの差し込み（堆積 / 崩落 / 散布など）も、出どころ自身のマスクが読むレイヤーの後ろへ置く**ようにした。合流点の直後に置くと、後ろにある川などのマスクを川が走る前の中身（初回は空）で読んでいた（評価器が循環として断ち切っていた）。植生シーンでは低木の下の地面（Moss_2）で川の除外が効いていなかった。
- マスクの op の共有: Base を繋いだ高さマスクだけでできた木は、使う側の位置に依らず同じ結果なので、位置が違っても共有する（同じ木を位置ごとに焼き直していた）。

検証: Debug / Release ビルド、CTest 6 件（NodeGraphTests に差し込み位置のテストを追加）。確認用シーン（`data/Scenes/utsugidake6/`、点の元 2 つ）で、確保の内訳を一時コードで書き出して **10.5 GB → 5.8 GB**（評価器まわり 7.6 → 2.8 GB、マスクの op 153 → 45 枚）。近景を元ごとの評価器の版と比べ、ハイマツとダケカンバの分布が一致（差は画素の 4%）。点の元の解像度だけを 2048² に下げる案は、合成解像度で地形の高さが変わる（平均 3 m、上位 1% で 12.7 m）ため不採用（別途、解像度依存の原因を調べる価値がある）。**未確認**: 途中のノードをプレビューしている間（元ごとの評価器へ戻る経路）、グラフ編集中の再評価。

## オオシラビソの植生アセット（2026-09-24 17:25）

`tools/blender/make_oshirabiso.py` を追加（亜高山帯の針葉樹林、出力は `data/models/Oshirabiso/`）。真っすぐな幹 1 本（高さ 9〜16 m）に、ほぼ水平な枝が 0.35〜0.55 m ごとに 4〜6 本輪生し、細い円錐形の樹冠。林の中の木なので下の 2〜3 割は枝がない。枝の両脇へ水平に小枝を出し、扁平な針葉の付いた小枝のカード（40 × 20 cm、ほぼ水平の面と傾けた面の 2 枚）を並べる。上の枝ほど短く、カードも小さくして先を尖らせる（大きいまま先端に集まると樹冠の先が平らな塊になった）。葉のテクスチャは針葉を 1 cm に 10 本、覆い率 29%（最初の 13% ではトウヒの小枝のようにまばらだった）。法線はダケカンバと同じ外形（房の半径の 2.4 倍、0.75、上へ 0.3）、芯は 1.6 倍を 15 cm 縮める。Var1〜3 は LOD0 2.3〜2.9 万、LOD1 0.9〜1.1 万、LOD2 0.4〜0.5 万三角形（枝と小枝の筒の節を粗くして、最初の 4.1〜5.9 万から減らした）。

検証: Blender 5.2 で生成し、葉のテクスチャと 3 種の LOD0 を Blender のレンダーで目視。**未確認**: アプリでの見え方、インポスター、配置（`data/Scenes/utsugidake6/` にノードは組んだが Model Output へは未接続。インポスターが保存できない不具合を直した後に焼き直してからつなぐ）。

## モデルのインポスターと LOD 距離を未保存として扱う（2026-09-24 17:25）

未保存の判定に使うモデルの指紋（`io::FingerprintAssets`）が名前・元ファイル・マテリアルの並びだけで作られていて、インポスターを焼いても LOD 距離を変えても「変更なし」のままだった（未保存の印が出ず、保存でも飛ばされる）。保存と同じ `WriteModelLodDistances` / `WriteModelImpostor` を指紋にも通すようにした。

検証: Debug / Release ビルド、CTest 6 件。**未確認**: アプリで焼いて未保存の印が出て、保存で .tgmodel に記録されること（起動引数では焼けないため）。

## 点の評価器を 1 本ずつ始める（2026-09-24 16:56）

Model Scatter の点の元（Scatter / Crumbling）ごとに持つ評価器（`m_modelPoints`）は、それぞれ上流のレイヤーを丸ごと評価し直し、初回はそのフレームのグラフィックスのリストで同期評価する。点の元を 2 つにしたシーン（ハイマツとダケカンバを別の Scatter で置く）を開くと、本体と 2 本の評価が同じフレームに積まれて GPU がハングした（`DXGI_ERROR_DEVICE_HUNG`）。`MaterialEvaluator::WillRecordEvaluation`（このフレームの Update が評価を記録するか）を足し、`Application` の毎フレームの更新で、点の評価器は本体の評価が済んでから、1 フレームに 1 本だけ新しい評価を始めるようにした。途中（非同期で走行中、後処理の続きあり）の評価器があればそれだけを進める。雲のマスクと雪煙のマスクの評価器は従来どおり（同じ問題を持ちうる）。

検証: Debug / Release ビルド、CTest 6 件。点の元が 2 つのシーン（手元の `data/Scenes/utsugidake6/`）を Debug で 4 視点開き、デバイスロストもエラーもなく、ハイマツとダケカンバが両方描かれることを確認（各 35 秒前後）。**未確認**: グラフ編集中の再評価の体感（点が出そろうまでの時間は点の元の数だけ延びる）。

## ダケカンバの樹冠の法線と幹の色（2026-09-24 16:20）

`make_dakekamba.py` の樹冠の外形を、房の半径の 3 倍から 1.8 倍へ小さくした（寄せる割合 0.75、上へ 0.3 は据え置き）。樹冠全体を 1 つの塊として丸めず、房のこぶごとに陰影が付く。寄せる割合を 0.5 に下げる案も試したが、カードの法線がもともと上寄りのため全体が上を向き（下向きの法線 約 15% → 0%）、平板で下面の暗さも消えたので採らなかった。経緯は vegetation-assets.md の 5 章に追記。樹皮は白〜淡い桃色から灰褐色〜桃褐色へ下げ、はがれた茶色の部分を増やした（乱数の使い方は同じなので模様の配置は変わらない）。

検証: Blender 5.2 で生成し、三角形数と葉のテクスチャが変わらないことを確認。確認用シーン（`data/Test/dakekamba-qa/scene/`）で変更前・割合 0.5・採用案を撮り比べ（`data/Test/dakekamba-normal-qa/`）、近景の LOD0 / LOD1 で房ごとの陰影と下面の暗さ、幹の色を目視。**未対応**: インポスターは焼き直していない（中景から遠景の株は古い法線と白い幹のまま）。アプリでインポスターを焼き直して保存する必要がある。

## ノードのメモ（2026-09-24 15:31）

`graph::Node::note`（UTF-8、評価には使わない）を追加し、グラフの保存（空なら書かない）とコピー＆ペースト（`GraphClipboardNode::note`）へ通した。アンドゥはノードの丸ごとの写しに乗る。プロパティ欄の先頭に `ui::PropertyTextMultiline`（`imgui_stdlib` と `ImGuiInputTextFlags_WordWrap`、欄外のクリックで確定）で「メモ」を置く。ノードビューはメモの印（見出しの右）と、`DrawGraphNodeNotes` によるノードの上端の上の吹き出し（ノードと同じ幅、最大 3 行、「…」で省略、ツールチップで全文）。最初はノードの中に描いたが、ノードの高さが変わって配置が崩れるので外へ出した（ユーザーの提案）。ImGui の折り返しは日本語の長い文で見積もりと描画が食い違ったため、`NoteExcerpt` で文字ごとに幅を測って折り返す。表示の切り替え「メモを表示」は `DisplaySettings::showNodeNotes`（既定オン）。

検証: Debug / Release ビルド（警告なし）、CTest 6 件。確認用シーンのコピー（`data/Test/note-qa/`）で 3 ノードにメモを入れ、`--screenshot-ui` で吹き出し・印・プロパティ欄の折り返しを確認（選択へ寄せる・ノードビューを高くする一時的な行、除去済み）。`.tgproj` への保存・再読み込み・再保存でメモが元の文と完全一致。**未確認**: 実際の入力操作（日本語入力、Enter での改行、欄外クリックでの確定とアンドゥ）、吹き出しが他のノードに重なるときの見え方、ツールチップの表示。

## ダケカンバの植生アセット（2026-09-24 15:12）

`tools/blender/vegetation.py` に共通部品（引数、PNG、`finish_cutout` / `tiling_noise` / `height_to_normal`、`Geometry`、筒、`grow`、`along_polyline`、`CanopyField`、`EnvelopeField`、`transfer_field_normals`、`build_hull`、`add_core`、マテリアル、FBX、アセット）を切り出し、`make_haimatsu.py` をそれを使う形にした。切り出しの前後で、這い松のテクスチャのハッシュ・三角形数・FBX を読んだ寸法が一致することを確認。`make_dakekamba.py` を追加: 幹 2〜5 本（根元 12〜32° で寝てから 68〜84° へ立ち上がる根曲がり、長さ 4.5〜7.8 m）、1 次枝は幹の 45% より上から斜め上（22〜42° + 上ほど立つ）へ、樹冠は中ほどが最も広い。小枝に 32 cm 角の葉の房（ほぼ水平の面と傾けた面の 2 枚）。樹冠を包む外形（房の半径 × 3 のメタボール、強くならす）の法線へ 0.75、上へ 0.3。芯は房の半径 × 1.6 のメタボールを 12 cm 縮める。LOD1 は小枝の筒を省いて房を残し、枝先の房を 1 つに（`tips` / `twig_leaves`）。Var1〜3 は LOD0 1.9〜4.1 万、LOD1 0.47〜0.94 万、LOD2 0.17〜0.32 万三角形。最初は葉が枝に沿って一列に並び針葉樹のような樹冠だったので、枝を斜め上へ長く曲げ、小枝と房を増やした。

検証: Blender 5.2 で生成し、テクスチャ（葉、樹皮）とモデルプレビュー（3 種）を目視。確認用シーンのコピー（`data/Test/dakekamba-qa/scene/`、見やすさのため株を 4〜6 倍）で 3 種のインポスターを焼いて保存（一時的な行、除去済み）、通常表示と LOD の色分け表示を撮影し、根曲がりの白い幹・丸い樹冠・影・LOD1 / LOD2 / インポスターの切り替えを確認（2,930 株、8.0 ms）。成果物は `data/Test/dakekamba-qa/`。Debug / Release ビルド、CTest 6 件（アプリのコードは変更なし）。**未確認**: 実寸で配置したシーンでの見え方、近景での葉の房の見え方、インポスターとメッシュの見比べ。

## 這い松の樹冠の法線と芯、植生アセットのルール（2026-09-24 15:00）

遠目に苔のような一塊の群落に見せるため、地形は変えず（地面は地面として描く）モデル側で対応した。最初はメタボールの外形の最寄りの面から法線を写したが、低いカードが底面の下向きの法線を拾って株全体が暗くなったため、枝先の上端を上から見た格子（5 cm）へ書いてガウス（0.25 m）でぼかした「樹冠の高さの場」の勾配の法線へ 0.8 の割合で寄せる方式にした（`CanopyField`）。芯は枝先の半径と同じメタボールを溶け合わせ、4 cm 内側へ縮めて LOD ごとに 1,600 / 700 / 300 三角形へ減らし、Core のマテリアル（リニア 0.02 / 0.04 / 0.016、ラフネス 0.9）で入れた。樹冠の場と芯は LOD0 の枝先から 1 度だけ作り全 LOD で共有。`write_model` は既存の .tgmodel のマテリアルの並びだけを書き足す。這い松 3 種を作り直し（Var1 は 17,476 / 6,406 / 2,532 三角形）、インポスターを焼き直して保存した（一時的な行、除去済み）。

検証: Blender 5.2 で生成。直前のコミットのスクリプトで旧モデルを `data/Test/haimatsu-old/` に作り、確認用シーンのコピー（`data/Test/haimatsu-qa/scene-old/`）で同じカメラ・全 LOD0 の比較画像を撮った（`data/Test/haimatsu-qa/canopy-*.png`）。新モデルはカードの青白いザラつきが消え、暗い塊として地面になじむ。確認用シーンは株がまばらで夕方の光のため群落としての評価には向かず、ユーザーが別途確認して良好との判断。確認用シーンのスケールはスケール範囲の変更で 10 倍に収まって保存された。植生アセットのルールを `docs/design/vegetation-assets.md` にまとめた。**未確認**: 株を詰めて置いた日中のシーンでの調整（樹冠へ寄せる割合、芯の色、ぼかし幅）。

## カメラのクリップ面の設定（2026-09-24 14:22）

`CameraState` に `autoClip / nearZ / farZ` を追加し、`Camera::NearZ / FarZ` は自動なら従来の被写体比例（`AutoNearZ / AutoFarZ`）、手動なら指定値を返す。`SetClip` でニアを 0.001〜10000 m、ファーをニアの 10 倍〜1000 万 m に丸める。シーンのプレビューの `camera` に保存し、キーの無い既存ファイルは自動のまま。影のカスケード・被写界深度・配置のカリング（ビュー行列の視錐台）も同じ値を使う。確認用シーン（3970 m 角）では自動のニアが約 102 m、ファーが約 102 万 m だった。

検証: Debug / Release ビルド（警告なし）、CTest 6 件。確認用シーンのコピー（`data/Test/clip-qa/`）で自動とファー 800 m を撮り、800 m より遠くの地形と株が切れることを確認（Instances 2,422 → 25）。プレビュー設定のタブを前面に出す一時的な行（除去済み）で `--screenshot-ui` を撮り、カメラ節の表示を確認。保存の往復で `autoClip / nearZ / farZ` を保持。**未確認**: ニアを極端に小さくしたときの遠景の深度のちらつき、実際のスライダー操作。

## Model Scatter のスケールの範囲（2026-09-24 14:13）

スケールの行が 0.001〜1000 の直線スライダーで、少しのドラッグで数百倍になり処理落ちしやすかった。`graph::kModelScatterScaleMin / Max`（0.1 / 10）を追加し、UI（対数スライダー、負荷のツールチップ）と読み込みの制限で共有した。確認用シーン（25〜35 倍）は読み込み時に 10 倍へ収まる（保存するまでファイルは変わらない）。

検証: Debug ビルド（警告なし）、CTest 6 件。Debug で確認用シーンの Model Scatter を選び `--screenshot-ui` で 10.00 に収まることを確認し、シーンのファイルが変わらないことも確認（`data/Test/haimatsu-qa/scatter-scale-ui*.png`）。**未確認**: Release ビルド（アプリが起動中で実行ファイルがロックされ、リンクできなかった）、対数スライダーの実際のドラッグ操作。

## インポスターの影（段階 3、2026-09-24 13:45）

`PsImpostor` の画像を引く部分を `SampleImpostor(eye, ray, toViewer)`（モデル空間、3 マスを覆いで混ぜ、焼いた深度から表面の位置も戻す）に切り出した。影パス（`PsImpostorShadow`、SV_Depth）は `impostorShadow` の定数で `VsImpostor` の板を光源へ向け（正射影なので半径ぶんだけ）、光の向きの平行な視線で引いて、戻した表面をライトの行列で投影した深度を書く。本描画の `PsImpostor` も影と環境光の判定に戻した表面を使う。`drawImpostor` は影パスで `PsImpostorShadow`（描画先なし）を使う。影パスは切り替え中の区画を持たないので、メッシュ段との境目は硬く切り替わる。

検証: Debug / Release ビルド（警告なし）、CTest 6 件、DXC で ModelPreview の全 8 エントリ。確認用シーンで全株メッシュ（倍率 100）、ほぼ全インポスター（倍率 0.0005）、同じ設定で影対応前（直前のコミットを `git stash` で一時的にビルド、戻して再ビルド済み）を撮り、インポスターの株が地面と自分の下側の枝へ影を落とし、メッシュと同じ位置・形になること、対応前は影がなく明るく浮くことを確認（`data/Test/haimatsu-qa/impshadow-*.png`）。Debug のデバッグレイヤー警告なし。**未確認**: カメラ・太陽を動かしたときのちらつき、実寸での影の細かさ（影のマップの解像度に対して株が小さい）。

## 這い松の枝先の大きさ（2026-09-24 13:34）

全体の寸法（高さ約 1.1 m、広がり約 3.4 × 4.2 m）は実物の範囲だが、枝先の房のカード（24 × 12 cm）が実物（針葉 3〜8 cm、房の長さ 10〜15 cm）の 1.5〜2 倍で、粗く大きく見えていた。`CARD_LENGTH / CARD_WIDTH` を 0.14 / 0.07 m にし、房の間隔を `STEM_SHOOT_SPACING = 0.23 × CARD_LENGTH`、`BRANCH_SHOOT_SPACING = 0.19 × CARD_LENGTH` とした。房は枝の節（5 cm 間隔）ごとにしか置けず間隔を詰めても頭打ちになっていたので、枝の長さに沿って連続に置くようにした。Var1 の LOD0 は 3,117 枚（1.65 倍）、15,878 三角形。房の数は増えたが面積が 1/3 程度になったので、葉の覆う面積は以前の 6 割弱で少し透けて見える。這い松 3 種を Blender 5.2 で作り直し、インポスターも焼き直して .tgmodel を保存した（一時的な行、除去済み）。モデルプレビューで以前との比較と、焼いた画像の横・斜め上のマスを確認（`data/Test/haimatsu-qa/small-shoots-*.png`）。**未確認**: 配置したシーンでの見え方。

## 配置でインポスターを使う（段階 2、2026-09-24 13:30）

`ModelPreview::Prepare` に `impostorLevel` を追加し、自動 LOD でインポスターを焼いたモデルは、メッシュ段（合計 4 段に収まるよう先頭から詰める）の後ろにインポスター段を足す。インポスター段は `m_parts` の末尾の疑似パーツ（`kImpostorSlot`）で、6 インデックスのアップロードバッファだけを持ち、既存の DRAW_INDEXED の間接描画で四角形を描く（頂点は SV_VertexID から）。カリング・区画・ディザ・統計（`PartIndexCount`）は段が 1 つ増えるだけで共通。切り替え距離はモデルの最後のメッシュ段の次（`LodStartDistance(model, lods.size())`、`lodDistances` の続き）。シェーダは `VsMain` の株の置き方を `LoadInstance` / `PlacePoint` / `PlaceDirection` に切り出し、`VsImpostor` と共有。`PsImpostor` はカメラとピクセルを株のモデル空間へ戻して画像を選び、法線を株の軸でワールドへ戻す。切り替え中は `PsImpostorDither`。影パスではインポスター段を描かない。モデルの LOD 節に「インポスターの距離」を追加。

検証: Debug / Release ビルド（警告なし）、CTest 6 件、DXC で ModelPreview の全 7 エントリ。這い松 3 種のインポスターを焼いて .tgmodel に保存（確認用の一時的な行、除去済み）。確認用シーン（25〜35 倍）で全 LOD0（21.7 ms、1,413 株）、倍率 0.05（7.1 ms、LOD2 28 / インポスター 1,385）、ほぼ全インポスター（6.8 ms、1,413 株）を撮り、遠景の形・色・分布が全 LOD0 と揃うこと、LOD 色分けでインポスター段が 4 段目の色になることを確認。Debug のデバッグレイヤー警告なし。`--screenshot-ui` で「インポスターの距離」の行を確認（一時的なスクロール、除去済み）。成果物は `data/Test/haimatsu-qa/impscene-*.png`、`lod-impostor-ui*.png`。**未確認**: カメラ移動中の切り替え、実寸（1〜4 m）での既定距離の妥当性、影（段階 3）、LOD が 4 段あるモデル（メッシュの LOD3 を使わなくなる）での見え方。

## インポスターの作成（段階 1、2026-09-24 13:13）

`ModelAsset::impostor`（`ImpostorSettings` = 方向数・1 方向の解像度・全球か、と焼いた結果 = 設定・中心・半径・画像のパス）を追加し、.tgmodel の `impostor`（画像は参照、文書内は相対パス、ワークスペースで相互変換）へ通した。`renderer::ImpostorLibrary`（`src/renderer/Impostor.*`）がモデルごとの GPU テクスチャを持つ（テクスチャライブラリとは分け、一覧や文書のテクスチャに混ぜない）。焼き込み（`ImpostorBake.hlsl`）は LOD0 をマスごとに正射影で描き（色 = sRGB 符号化 + 覆い、法線 = 8 面体 + 深度 + ラフネス）、抜けた画素へ同じマス内の近い色を広げ（CsDilate、1 px 刻み 8 px → 4 px 刻み 64 px）、ミップを作って PNG に保存する。アルファ抜きは描画と同じミップ補正で焼く（無いと斜め上からのマスで葉が消えた）。方向とマスの対応は `ImpostorCommon.hlsli` に一本化し、焼き込みはマス番号だけを渡す（半球は上半球を正方形全体へ、全球は 8 面体の展開）。表示（`ModelPreview.hlsl` の VsImpostor / PsImpostor）はカメラを向く四角形で、視線に近い 3 マスそれぞれの平面へ視線を当てて覆いで重み付けして混ぜる。陰影は `ShadeModel` に切り出してメッシュと共有した。作成・削除・画像の読み込みはフレームの外（`ProcessImpostorWork`）。削除は `RetireAsset` で画像と .meta を退避フォルダへ移す。`TextureLibrary::GenerateMips` を公開の static にした。メタルネスと AO は焼かない（植生では影響が小さい）。

検証: Debug / Release ビルド（警告なし）、CTest 6 件、DXC で ImpostorBake（VsBake / PsBake / CsDilate）と ModelPreview の全エントリ。起動時に焼く・表示を切り替える・カメラを回す一時的な行（除去済み）で、這い松 Var1 を Debug で焼いてデバッグレイヤー警告なし（3072 px 四方の 2 枚）。半球で横・斜め上・真上の 3 角度、全球で下から・真上をメッシュと見比べ、形と葉の密度が揃うことを確認。保存（`--save-project`）で .tgmodel に参照と .meta が付き、開き直して PNG から読んだ表示は焼いた直後と画素一致。削除は画像と .meta が `restore.json` 付きで退避され、保存した .tgmodel は元と一致。`--screenshot-ui` で「インポスター」節を確認（見出しへスクロールする一時的な行を使用）。成果物は `data/Test/haimatsu-qa/imp-*.png`、`impostor-*.png`。**未確認**: 配置での使用（段階 2）、影（段階 3）、実際のマウスによる作成・削除の操作、16×16・512 px（8192 px 四方）の焼き込み時間とメモリ、アンドゥで焼いた結果を戻したとき（画像が退避済みなら読み込めない旨を表示する）。

## LOD の色分け表示（2026-09-24 12:47）

`DebugView::Lod`（11）を追加し、陰影を付ける表示（`IsShadedView`）に含めた。配置モデルは `ModelInstanceDraw::lodView` を受け、ModelConstants の `lodView` が真なら、ベースカラーのマップを色に使わず（アルファ抜きには使う）ティントを `kLodDebugColors`（UE5 の LOD Coloration の 8 色、リニア）の段の色にする。色相・彩度・明度は中立に戻す。段は用意した段の中の番号に先頭の段を足した、モデル全体での番号。地形（MeshPbr）は `TG_VIEW_LOD` をクレイと同じ扱いにする。凡例は `Display` ボタンの右に、Stats と同じ下地で描く（下地と文字色を定数へまとめた）。

検証: Debug / Release ビルド（警告なし）、CTest 6 件、DXC で ModelPreview（VsMain / PsMain / PsDither）と MeshPbr の PsMain。確認用シーンで、起動時に LOD 表示へ切り替える一時的な行（除去済み）を入れて Release で撮影した。倍率 1 で近くが白・遠くが赤、境目がディザで混ざる。倍率 0.3 で白・赤・緑の 3 段と切り替え帯を確認。凡例と Stats の段ごとの株数も表示された（`data/Test/haimatsu-qa/lodview-*.png`）。**未確認**: LOD 表示での Debug のデバッグレイヤー（シェーダ定数の追加のみで、リソースの扱いは通常表示と同じ）、メニューからの実際の切り替え操作。

## 配置モデルの描画量を実数で表示（2026-09-24 12:40）

Stats の配置モデルは「LOD0 のインデックス数 × 候補点の総数」の上限で数えていた（LOD・カリング・出現比率を反映せず、描画回数もパーツ数だけ）。配置用メッシュは影の各段・本描画・複数の配置で使い回し、描画引数はパスごとに上書きされるので、InstanceCulling に CsAccumulate を追加し、カリングの後で区画ごとの件数を 16 要素の UAV（本描画 8 + 影 8）へ足し込む。フレームの最初の使用で 0 に戻し、使うたびにフレームごとの読み戻しバッファへ写す（最後の写しが合計）。`BeginFrame` の直後に `CollectModelScatterStats` で完了したフレームを読み、区画の件数 × 段のインデックス数で頂点・三角形を出す。本描画で使ったメッシュごとに 1 回だけ Stats へ足す。描画回数は `ModelPreview::Render` が返す発行数を足す。`RenderStats::instanceUpperBounds` と「(max)」表示を削除し、段ごとの株数（本描画）を「Instances」行に出す。

検証: Debug / Release ビルド（警告なし）、CTest 6 件、DXC で CsCull / CsFinish / CsAccumulate。確認用シーンで一時的なログ（除去済み）により、固定 LOD0 と自動・倍率 100 の頂点・三角形・株数（1,413）が完全一致、倍率 0.01 でも株数 1,413（全て LOD2）、倍率 1 は LOD0 385 / LOD1 1,125（切り替え中の 97 株を両段に計上）。LOD0 と LOD2 の頂点差から逆算した配置以外の頂点数が、地形 1024² × 6 インデックスの 5 パス分（31,457,280）とほぼ一致。Release の `--screenshot-ui` で Stats の表示を確認（`data/Test/haimatsu-qa/stats-ui*.png`）。Debug のデバッグレイヤー警告なし。自動 LOD では空の区画にも間接描画を発行するので、Draw calls は固定 LOD より多い（35 → 113）。**未確認**: 表示の遅れ（1〜2 フレーム）がカメラ移動中にどう見えるか。

## Model Scatter の距離による LOD（2026-09-24 12:25）

Model Scatter に `autoLod`（新規ノードは真、キーの無い既存ファイルは偽で固定 LOD のまま）と `lodBias` を追加。切り替え距離は `ModelAsset::lodDistances`（.tgmodel の `lodDistances`、等倍のときの m）に持ち、未設定の段は最大寸法の 10 倍・以降 3 倍（`LodStartDistance`）。ModelPreview は `kAllLods` で先頭 4 段までを用意する。InstanceCulling の CsCull が距離とインスタンス倍率×倍率から段を選び、可視リストを「段ごとの通常の区画」と「切り替え中の区画」（計 2L 区画、要素は元 ID と進み具合）へ詰める。切り替え距離から 15% の幅では去る段と来る段の両方へ入れ、ModelPreview.hlsl の PsDither が 4x4 Bayer の相補的なディザで画素を分け合う。影は硬く切り替える。SV_InstanceID は StartInstance を含まないので、区画の先頭は定数（visibleOffset）で渡す。FBX は LODGroup に加えて、ノード名の末尾 `_LOD<n>` でも段を分け、番号の飛びは詰める。這い松のスクリプトは骨格と枝先の乱数を分け、LOD0〜2（Var1 で 13,424 / 5,012 / 1,914 三角形）を 1 つの FBX に入れる。

検証: Debug / Release ビルド（警告なし）、CTest 6 件（`_LOD` 命名と既定距離のテストを追加）、DXC で ModelPreview（VsMain / PsMain / PsShadow / PsDither）と InstanceCulling（CsCull / CsFinish）。確認用シーン（這い松を 25〜35 倍）で、倍率 100 の自動と固定 LOD0 が最大差 1、倍率 0.01 の自動と固定 LOD2 が 8 を超える差 1 画素で一致。倍率 1 は近くが LOD0、遠くが簡略な段になり、穴や欠けは見当たらない。Release の 300 フレーム計測で 20.9 ms（全 LOD0）→ 14.5 ms（倍率 1）→ 7.1 ms（全 LOD2）。Debug のデバッグレイヤー警告なし。`.tgproj` への保存・再読み込み・再保存で `autoLod` / `lodBias`、モデルの `lodDistances` を保持。`--screenshot-ui` で Model Scatter と「LOD」節を確認（一時的に最下部へスクロールする行を入れ、撮影後に除去して再ビルド）。Model Scatter の表は最長ラベルに列幅を合わせ、既存の「ポイントの大きさ」「接地オフセット」の切れも直った。成果物は `data/Test/haimatsu-qa/lod-*.png`、`scatter-ui*.png`、`model-lod-ui*.png`、`roundtrip/`。**未確認**: カメラを動かしたときの切り替えの見え方（静止画のみ）、実寸での切り替え距離の妥当性、5 段以上の LOD を持つモデル（先頭 4 段だけ使う）、描画距離の外を地形のマテリアルへ引き継ぐ設定例。

## モデルのアルファ抜きと這い松（2026-09-24 11:57）

`MaterialAsset` に `alphaCutoff`（0 で無効）と `twoSided` を追加し、.tgmat・履歴・編集の下書きへ通した。ModelPreview はパーツのマテリアルごとに PSO を選ぶ。アルファ抜きは clip 付きの PS、両面はカリングなし（配置は従来からカリングなし）。影パスは不透明なら PS なし、アルファ抜きだけ `PsShadow` で clip する。裏面は法線を面に対して鏡映して陰影を付ける（曲げた法線の上向き成分を残すため、単純な反転にしない）。ミップでアルファが平均されて遠景の葉が痩せる対策として、ミップ 1 段ごとにアルファを 0.25 倍ずつ持ち上げる（テクスチャのミップ生成は変えていない）。マテリアルのサムネイルと素材プレビューには抜きを反映していない。

`tools/blender/make_haimatsu.py`（Blender 5.2 で確認）で `data/models/Haimatsu/` に這い松 3 種（約 1.6〜2.3 万三角形、LOD なし）、枝先カードと樹皮の PNG、.tgmat / .tgmodel / .meta を作る。既存の .tgmat / .tgmodel / .meta は上書きせず UID を保つ。

検証: Debug ビルド（警告なし）、CTest 6 件成功、DXC で VsMain / PsMain / PsShadow。モデルプレビューでカードの抜けと 2 スロットの割り当てを確認。utsugidake5 のコピー（`data/Test/haimatsu-qa/scene/`、這い松を 25〜35 倍に拡大）で配置・枝先形の影・遠景の被覆を目視し、デバッグレイヤーの警告なし。`--screenshot-ui` で「モデル」節を確認（撮影のため一時的に最下部へスクロールする行を入れ、撮影後に除去して再ビルド）。成果物は `data/Test/haimatsu-qa/`。**未確認**: 実寸（1〜4 m）での近景の見え方、Release ビルド、保存の往復（読み込みは確認済み）、MSAA がないための遠景のちらつきの程度、実際のマウス操作。

## 不要ファイルとビルド構成の整理

旧アプリの `material_mixer_imgui.ini` と、ファイルが残っていない `component-test-data/` を削除した（ともに Git 管理外）。
現行の `terrain_graph_imgui.ini` はレイアウト保存に使用中なので維持する。
`MaterialStack` はノードグラフの評価に必要なため維持し、呼び出しのない旧編集 API（Add / Remove / Move / MoveTo）だけを削除。

4 個の入出力テストで共有する 5 ソースを静的ライブラリへまとめ、重複コンパイルを削減した。
テストの生成物は起動ディレクトリに依存せず `build/test-data/<構成>/<テスト実行ファイル名>/` に集約する。

検証: `cmake --preset x64`、Debug ビルド（警告なし）、CTest 6 件成功。
リポジトリ直下から scene_components_tests.exe を直接実行し、生成物が直下に再作成されないことを確認。
C++ の CMake 登録とヘッダ・シェーダの参照も確認した。Release ビルドとアプリの起動確認は未実施。

## マテリアルプレビューの影

焼いたハイトへ光源方向のレイを飛ばして遮蔽を調べる（48 歩、二分探索なし）。交差判定の範囲取りは `HeightFieldRange` として一次レイと共有する。
始点は面から 1 テクセルぶん浮かせ、かすめた所は `距離 / 進んだ長さ` で半影として薄める。幾何法線と光源が裏向きの画素は歩かない。
太陽光にだけ掛ける。環境光の遮蔽は素材の AO が受け持つ（IBL を遮る実装は入れていない）。

検証: Debug ビルド成功（警告なし）、CTest 6 件成功、DXC で CsMain / CsHeight / CsMasks を単体コンパイル。
変位量 0.08 m を一時的に与えた QA ビルドで影あり・なしを撮って差分を確認し、砂利の粒ごとに影が出て平滑部には出ないことを確認（`data/.displace-qa/shadow_diff.png`）。
球での見え方、低い太陽での半影の質、実操作でのチェックボックス切り替えは未確認。

## Surface の UV パスの重なり

UV Path に含まれる別の鎖を個別に評価し、被覆率とマスクを重みに素材を合成するように変更。色・ハイト・表面特性は重みを正規化して合成し、地形の座標系へ回した法線は RNM で合成する。帯の被覆率は最大値を使い、マスクサムネールも揃えた。保存形式の変更はない。

曲線を分割した隣接線分同士は混ぜない。1 本の鎖の自己交差は従来どおり最寄りの線分を選ぶ。

検証: DXC で CompositeLayer の CsMain / CsMaskThumbnail と CompositeMaskPath の CsPath / CsArea をコンパイル成功。Release 起動で直交する 2 本の帯の模様が重なり部分で混ざることを目視確認（`data/.path-overlap-qa/result.png`）。既存 CTest 6 件成功。変更は HLSL と文書のみ。

## マテリアル編集のちらつき

レイヤーマテリアルのスライダーを離したときのちらつきには原因が 2 つあった。
1. `CommitMaterialEdit` は値を本体へ書くだけで、描画に使う `layerGpu` はフレーム前の `ProcessPendingWork` でしか組み直していなかった。確定したフレームは組み直し前の合成結果で描かれ、1 枚だけ編集前の見た目に戻っていた。確定時にその場で組み直して解消（CPU だけの処理なのでフレームの中で呼べる）。
2. サムネイルの作り直しが `Device::ExecuteImmediate`（内部で `WaitForGpu`）だったため、離すたびに GPU の完了待ちが入っていた。`MaterialLibrary::RenderPendingThumbnails` を足してフレームのコマンドリストへ積み、`ProcessPendingWork` は第 4 引数で組み直しだけに絞れるようにした。アセットサムネイル生成側（別インスタンス、フレーム外）は従来の即時実行のまま。

サムネイルの生成要求はフレームの後半で処理されるので、初回だけ表示が 1 フレーム遅れる。

検証: Debug ビルド成功（警告なし）、CTest 6 件成功。`--open-graph <.tglayer> --screenshot-ui` でレイヤー行・割り当て欄・変位表示が従来どおり出ることを確認（`data/.displace-qa/flicker.png`）。
ドラッグして離す実操作でのちらつき解消は未確認（対話操作が必要）。

## マテリアルプレビューのハイト変位

合成ハイトをGPUのR32_FLOATテクスチャへ焼き、平面・球のレイ交差に用いる。陰影だけでなく輪郭と表面の重なりも変位する。プレビューに「変位を表示」と通常素材用の「変位量」を追加。レイヤー素材は既存の保存対象の変位量を使う。交差は192ステップと7回の二分探索による近似で、非常に細かな凹凸や極端な変位では取りこぼしがあり得る。自己シャドウは追加していない。

検証: DebugのクリーンビルドとReleaseビルド成功。ReleaseのCTest 6件、DXCのCsMain/CsHeight/CsMasks成功。`--screenshot-ui` で平面の変位0 mと1 mの輪郭・起伏を比較確認（`data/.displacement-qa/flat.png`、`raised.png`）。球の表示とスライダーの連続操作は未目視。初回Debug起動時のクラッシュは全再ビルド後に再現しない。

## アセットの変更を戻す

サムネイルの右クリックに「変更前に戻す」を追加。確認モーダルを経て、フレームの外で `RevertAsset` が実行する。
`io::LoadSharedAsset` に reload 引数を足し、同じ uid の素材・モデル・天球を ID を保ったまま上書きできるようにした（参照を切らないため）。
地形・雲グラフは部品の入れ替えなので履歴を捨て、シーン本体は開き直しへ回す。

検証: Debug ビルド成功（警告なし）、CTest 6 件成功、`--screenshot-ui` で既定レイアウトに影響がないことを確認（`data/.revert-qa/ui.png`）。
右クリックメニューと確認モーダル、各種アセットを実際に戻す操作は未確認（対話操作が必要なため）。

## アセット選択保存とクオータービューのサムネイル

選択したアセットの Ctrl+S、空白クリックでの選択解除、未保存マークを実装。共有アセットを個別に比較・保存し、新規作成時に他の素材の編集を保存しない。IBLアセットの編集も明示保存へ変更（作業環境の選択などは従来どおり保存）。
実操作でレイヤーマテリアルだけの保存と印の解除、他素材・シーンのファイル更新がないことを確認。空白クリックと他種アセットの実操作確認は Computer Use のユーザー停止により未完了。

レイヤーマテリアルのサムネイルを照明付きのクオータービューへ変更し、ディスクキャッシュの描画版を更新。Debug・Releaseビルド、ReleaseのCTest 6件、DXCのCsMainコンパイル成功。Releaseの `--screenshot-ui` で読み込み済み／未オープン両方の表示を目視確認（`data/.asset-selection-qa/quarter-ui.png`）。

## Release 起動の復旧

通常起動のルートは data/。検証用に複製した asset-selection-qa のアセットIDが元素材と重複し、ワークスペースの読み込みが失敗していた。検証フォルダを走査対象外の data/.asset-selection-qa/ へ移動して復旧。アプリのコード変更は不要。Release ビルド成功、ルート指定なしの起動とスクリーンショット出力を確認。今後、UIDを維持する複製による検証は隠しフォルダ内を明示的なルートとして使う。

## 未読み込みアセットの割り当て

素材・テクスチャのコンボへルート内の未読み込みファイルを追加。単一ファイルのパスペイロードも受け、フレーム外で読み込んで同じ選択欄へIDを返す。
失敗、選択対象・元の値の変更では割り当てを変更しない。読み込み後に選択欄が描かれなくなった場合は結果を破棄する。
ImGui の素材コンボ末尾のカーソル移動警告を修正。

検証: Debug ビルド成功、CTest 6 件成功。`--screenshot-ui` の画像を目視し、実操作で未オープンの素材の候補表示・選択・プレビューへの反映とコンボ警告の解消を確認。未オープンの画像の選択とファイルの直接ドロップは実操作未確認。

## レイヤーマテリアルの編集UI変更

上下ボタンを撤去。GPU のマスク画像、編集ドラフトによるライブプレビュー、球／平面切り替え、L＋左ドラッグでのプレビュー専用光源操作を追加。

プレビューを平面既定・実寸（m）指定へ変更（平面は一辺、球は直径。赤道の模様が平面と揃う）。L＋左ドラッグにはビューポートと同じライトのギズモを重ねる（`DrawLightGizmoOverlay` を共有）。マテリアル選択コンボの一覧はサムネイル高さの行にして名前を中央へ揃えた。

実寸化・ギズモ・コンボ整列: Debug ビルド成功、CTest 6 件成功、DXC で `MaterialSphere.hlsl` の CsMain / CsMasks を単体コンパイル。`--screenshot-ui` は既定レイアウトにマテリアルプレビューの窓が出ないため、実寸の見え方と L＋ドラッグのギズモは未目視。

ユーザー指定により左プレビュー／右パラメータへ変更。素材割り当て欄を移植元と同じサムネイル付き選択・ドロップに修正。

左右配置と素材割り当て欄: Debug ビルド・CTest 6 件成功。`--screenshot-ui` の `data/Test/layer-material-qa/side-by-side.png` で表示確認。Computer Use による選択・ドロップの実操作確認はアプリ承認のタイムアウトで未完了。

ノードキャンバスを層一覧へ変更。追加・複製・削除・表示切り替え・並べ替えと選択層の設定を実装。
旧ノード形式は明示的にレイヤー形式へ変換する。変換時は非表示の素材・マスクも保持する。

検証: Debug ビルドと CTest 6 件が成功。非表示設定を保持した変換・描画用設定の一致・保存往復を追加検証。
`--screenshot-ui` でレイヤー一覧と旧ノード形式の変換案内を目視確認（`data/Test/layer-material-qa/layer-stack-ui.png`、`layer-legacy-ui.png`）。
ドラッグ・Undo の実操作と Release ビルドは未確認。


## レイヤーマテリアル（2026-09-20）

road-material-editor の `.tglayer` を共有材質として移植。内部グラフの編集、通常 PBR 素材への固定 UID 参照、保存／再読み込み、Surface での GPU 合成、プレビューとサムネイルに対応した。
検証: Debug ビルド、CTest 6 件、DXC 4 エントリ成功。実ファイル読み込み、保存往復、Surface の色・ハイト合成と UI を確認。
詳細・上限・検証の制約は [layer-material.md](../design/layer-material.md)。道路ノード／メッシュは未着手。

## Wind Field の矢印表示（2026-09-20）

風を取得した高さと矢印の表示位置が異なっていたため、読み戻しの w 成分を取得高さ（m）へ変更し、
取得した水平格子点と高さを根元にして描くようにした。矢じりは風向に直交する 2 軸で立体化。
空中の風であることと根元・向き・長さの意味を凡例とノード説明へ記載した。
風のソルバーは変更していない。地形境界の扱いと、選択した Wind ノードへの結果の個別対応付けは継続課題。

検証: Debug ビルド、Wind の DXC 6 エントリ、CTest 5 件成功。
`data/Test/terrain-node-qa/everest.tgscene` を読み込み、`--select-node 254` と `--screenshot-ui` で
取得位置と立体矢印を確認。画像は `data/Test/wind-visualization-qa/`。
Release ビルド、風の数値精度と境界条件の検証は未実施。

## 雲と環境光（継続課題）

環境マップは原点（高さ 0）から 1 回だけ撮るので、雲海の上の山頂まで雲の下の環境光で照らされていた。雲を抜いた空の環境（irradiance だけ）をもう 1 つ持ち、地点の高さで混ぜる第 1 段階を入れた。地形・配置モデル・雪煙が `SampleAmbientIrradiance()` を使う。調整は「プレビュー設定 > 雲と環境光」。**今後も改善を続ける課題**で、方針・現在の実装・残っている課題（雲海からの照り返し、水平方向の違い、鏡面、撮る位置など）は [cloud-ambient-light.md](../reference/cloud-ambient-light.md) にまとめてある。

検証: Debug ビルド、DXC（MeshPbr / ModelPreview / SnowPlume の PsMain ほか）、テスト。`data/Scenes/everest` を読み込みだけで開き、雲ありの環境だけの絵と撮り比べた（`data/Test/snow-plume-qa/vp-20-ambient-compare.png`）。**未確認**: UI の表示（`--screenshot-ui` 未実施）、保存と読み込みの往復、配置モデルでの見え方、単独の雲（楕円体・プリミティブ）のシーン、太陽を動かしたとき（日時モード）の作り直しの重さ、Release ビルド。

## Snow Plume ノード（稜線の雪煙）

2026-09-19 の追加: 板の向きを帯 1 本で 1 つに決めてねじれの筋を消し、板の端へ必ず透明に落とした。稜線の風上から立ち上がり、稜線でいちばん濃くなって風下の谷へ覆いかぶさる形にした（「風上の助走」「斜面に沿う」）。帯を軸に近い向きから見るときの毛羽を、ノイズを引く位置を軸の向きに縮めて消した。雲の向こう側にある雪煙を、大気の合成が残した雲の透過率で薄めるようにした。詳細は [nodes.md](../reference/nodes.md) の Snow Plume。動きとループの継ぎ目は引き続き未確認。

ユーザー判断により、稜線の雪煙はボリュームのシミュレーションではなく**帯メッシュで描く方式**へ切り替えた（[plan.md](plan.md)）。Snow Plume ノード（`NodeKind::SnowPlume`、`snowPlume`）を追加した。Source（Mask）だけを受け、出力を持たない。`CompileSnowPlumes` が Source の接続先と、上流の Wind Field の風向・風速を集める。Application はノードごとに Source を 512² で評価し（`SnowPlumeSlot`。雲のマスクと同じ `PrepareCloudMask`）、`SnowPlumeDraw` としてレンダラへ渡す。描画は `renderer/SnowPlume.cpp` と `SnowPlume.hlsl`。頂点バッファを使わず、種の格子 × シートの数だけインスタンス描画し、頂点シェーダが中心線を組み立てる。大気の合成の後に、深度を SRV として読んで重ねる。パラメータは [nodes.md](../reference/nodes.md) の Snow Plume を参照。

検証: Debug ビルド、DXC（VsMain / PsMain）、テスト（新規 5 件、全件成功）。`data/Test/snow-plume-qa`（terrain-node-qa の複製。Spindrift → Snow Plume、Output は地形に戻した）で撮影した。種を 1 点で引くと細い Spindrift をほぼ取りこぼしたため、マスの中を 4 × 4 で探すよう直した。直したあとは主峰と周囲の稜線の風下に雪煙が出ることを確認した（`vp-3.png`）。**未確認**: 動き（撮影は静止画）、ループの継ぎ目、逆光時の見え方、プロパティ欄の表示（`--select-node 1000` では選ばれなかった）、保存と読み込みの往復、Release ビルド。検証シーンの読み込みで「地形と雲をまたぐ接続」のエラーと `volumeSim`（未対応の種類）の警告が出る。これは雲グラフに以前からあるもので、今回の変更とは関係なさそう（元のシーンでは確かめていない）。

### 雪煙をつながって見せる（2026-09-19）

ユーザー指摘「独立した煙が別々の場所から出ているように見える」への対応。(1) 濃さを帯の局所座標ではなくワールド座標で引く（重なった帯で模様が続く）、(2) 根元の幅を種の間隔の 1.3 倍以上にする、(3) 突風・蛇行の位相を稜線に沿った位置から決める、(4) 長さのばらつきを ±10%、発生の割合の既定を 1 にした。途中で、時間を高さの軸に混ぜた 3D ノイズでは、ループを閉じる格子の巻き方のせいで高さ方向が風下方向のずらした写しになり、刷毛目のような筋が出た。そのため時間を 4 本目の軸に分けた 4D の値ノイズにした（空間の周期も無くなった）。帯の局所の幅方向の輪郭は弱め、形はノイズに任せた。

検証: DXC（VsMain / PsMain）、Debug ビルド、テスト全件成功。`data/Test/snow-plume-qa` を同じ視点で撮り比べ、稜線ごとに 1 つながりの雪煙になることを確認した（`vp-3-crop.png` → `vp-6-crop.png`）。動きとループの継ぎ目は未確認（静止画のみ）。

## Wind Field ノード（局所ボリューム計画の第 2 段階）

地形全体の風の場を作る Wind Field ノードを追加した（マスク op `MaskOpKind::Wind`、`CompositeWind.hlsl`）。水平 res²、鉛直 layers 層の絶対高さの格子に一様な風を置き、地形の高さで固体セルを決め、発散 → 圧力のヤコビ反復（偶数回）→ 投影で発散のない流れに直す。速度・圧力・発散は構造化バッファ（1 組を使い回す）。マスクは地表から半セル上を 8 近傍で補間した風速から作る（最初の流体層をそのまま読むと層の境目が等高線状の縞になった）。出力は Speed / Spindrift（Mask）と Wind（3D の速度場。繋ぐ先は次段階の Volume Sim）。パラメータは [nodes.md](../reference/nodes.md) の Wind Field を参照。

検証: Debug ビルド、DXC 5 エントリ、テスト（新規 6 件）。`data/Test/terrain-node-qa` の地形グラフで Speed / Spindrift を赤 / 緑の Surface のマスクにして撮影し、Speed が稜線と山頂で強く谷で弱いこと、Spindrift が山頂付近の風下斜面に出ることを確認（`ui-speed.png` / `ui-spindrift.png`）。ノードを選んでいる間は地表の風を橙の矢印（28 × 28、深度付きガイド線、64² の読み戻し）で描く。everest で矢印が風向に揃い、稜線でわずかに傾くことを確認（`ui-wind-arrows.png`）。雲グラフ側（Terrain → Wind Field）での実行は未確認。`--select-node` は部品構成のシーンで結合後の ID を指す。Release は未ビルド。次は Volume Sim（局所格子の密度を雲のレイマーチで描く所から）。

## 雲グラフの Terrain ノード（局所ボリューム計画の第 1 段階）

[plan.md](plan.md) の「局所ボリュームのシミュレーション記録とループ再生」に向けた最初の区切り。雲グラフが地形グラフの結果を読む口として Terrain ノード（入力なし、Result を出す）を追加した。評価では `FindUpstreamNodeForPin` が Terrain を地形チェーンの先頭に読み替えるので、雲グラフの Mask Slope / Mask Height などの Base に繋ぐと実際の地形からマスクが作れる（これまでは平らな下地だった）。シーン部品の自動分離（`AssignGraphComponents`）では `terrain` をマスク・パスと同じ中立扱いにした。

検証: Debug ビルド、テスト（新規 7 件）。`data/Test/terrain-node-qa`（everest の複製）の雲グラフに Terrain → Mask Height → Cloud Weather Layer の Coverage を繋ぎ、雲が高い地形のまわりにだけ出ることを確認。Terrain ノードの選択プレビューと追加メニューの表示は実操作では未確認。次は Wind Field（地形全体の風の場）。

## Surface のパス UV（パスに沿って模様を貼る）

ユーザー依頼により Surface ノードに `UV Path` 入力を追加した。Path を繋ぐと、帯メッシュを作らずにテクセルごとに最寄りの線分から (弧長, 横距離, 進行方向) を求め、進行方向を V・幅方向を U とする座標で素材を貼る。V は `繰り返し長`（m）ごとにループする。帯の外はマスク 0、法線は進行方向で回してから RNM。線分の弧長は `BuildPathSegments` が積み、線分の未使用 2 スロットに入れる。線分読み込みは `CompositePath.hlsli` に共通化。設計は [path.md](../design/path.md) の「Surface のパス UV」、パラメータは [nodes.md](../reference/nodes.md) の Surface を参照。

検証: Debug／Release ビルド、DXC 単体コンパイル（CompositeLayer 2 エントリ、CompositeMaskPath 2 エントリ）、Debug テスト（新規 6 件を含め失敗なし）。`data/Test/path-uv-qa/path-uv.tgscene`（矢印模様のテクスチャ + S 字のパス）を Debug で撮影し、矢印が進行方向へ向いてループし、左右の縁色（青 / 緑）が帯の左右に出ることを確認（`data/Test/path-uv-qa/ui.png`）。法線マップ付き素材での陰影の向き、急カーブ内側の折れ、Mask 入力との掛け合わせは目視未確認。

## 自動露出

ユーザー依頼により「プレビュー設定 > 露出 > 方式」に「自動」を追加した。シーンカラーの輝度ヒストグラムから暗い側 50%・明るい側 2% を捨てた平均対数輝度で EV100 を測り、露出補正・下限・上限・順応の速さで調整する。測光値はフレーム枠ごとの読み戻しで 2〜3 フレーム遅れて CPU へ入り、既存の `Exposure()` 経由で全消費者に効く。詳細は [rendering.md](../design/rendering.md) の「自動露出」を参照。

検証: Debug／Release ビルド、DXC 単体コンパイル、Debug CTest 5 件。Release 実アプリで夜景（満月）と日中のシーンに自動露出を適用して撮影し、手動 EV 15 のままでは黒くなる夜景が見える明るさに、日中が飛ばない明るさに収まることを確認（`data/Test/night-qa/auto-*.png`）。順応の時間変化と UI 実操作は未検証。

## 観測地と日時から太陽・月・星空を計算するモード

ユーザー提案により「ライティング > 観測地と日時」を追加し、「天体の位置」で手動と「緯度経度と日時」を切り替えられるようにした。日時モードでは緯度・経度・年月日・地方時・UTC オフセットから太陽・月の位置、月相、星空の回転（地方恒星時）を毎フレーム計算して既存の設定項目へ書き込む。手動へ戻すと計算値が残る。緯度の行は「月と星空」からこのセクションへ移した。計算は Montenbruck & Pfleger の簡略式で、章動・屈折は含めない。詳細は [大気散乱スカイの設計](../design/atmospheric-sky.md) の「観測地と日時」を参照。

検証: Debug／Release ビルド、Debug CTest 5 件（J2000 の太陽位置・恒星時、2000 年 1 月の新月・満月、東京の夏至の正午・真夜中の太陽、地平座標変換のテストを追加）。Release 実アプリで 2026-06-30 00:00 JST・東京の日時モードを撮影し、満月が南の空高くに描かれることを確認（`data/Test/night-qa/stars-date.png`）。UI の実操作でのモード切り替え・Undo は未検証。

## 星空を星表による実在配置へ変更

手続き生成の星は明るさの上限が実際より 2〜3 等級暗く、分布も平坦だったため、Yale Bright Star Catalog（9096 星）を `assets/stars/bsc5.csv` に同梱し、実在の配置と等級・色で描くよう変更した。「ライティング > 月と星空」に「観測緯度」（既定 35 度）を追加し、「星空の回転」は地方恒星時の意味に変えた。星の輝度は等級から求めた照度を目の点像相当の基準幅（約 1.4 分角）でピークに換算し、画素幅以上のガウスで描く。薄明のフェードは外し、空の輝度と露出で見え方が決まる。「星の明るさ」は倍率（既定 1）。設定はスカイ保存・Undo／Redo・未保存判定へ反映済み。詳細は [大気散乱スカイの設計](../design/atmospheric-sky.md) を参照。

検証: Debug／Release ビルド、DXC 単体コンパイル、Debug CTest 5 件（星表の等級・色・格子・座標変換のテストを追加）。Release 実アプリで新月・満月のシーンを天頂向きに撮影し、等級差のある星の配置・色と、月明かりの空で暗い星が沈むこと、太陽高度 -8 度の薄明で明るい星から見え始めることを確認（`data/Test/night-qa/stars-*.png`）。ライティングタブを開いた状態の設定行の撮影、Undo／Redo の実操作、GPU 負荷の比較は未実施。

## 月と星空の初期対応

雲の局所環境光の予定を `d7cb052` にコミットした後、ユーザー指定の夜空対応を追加した。「ライティング > 月と星空」で有効化し、月の方向・月相・満月時照度、手続き星空の明るさ・回転を設定する。月明かりを地形・雲・影と大気散乱による環境光へ反映し、月と星の背景は雲の透過率で遮蔽する。設定はスカイへ保存し、Undo／Redoと未保存判定にも反映する。既定・旧ファイルとも夜空はオフで、露出は利用者が既存のEV100で調整する。

太陽の散乱は日没後も維持し、月明かりは太陽高度0〜-6度で立ち上げる。昼夜で主光源・影バッファを共有する近似のため、昼間の月と太陽・月の同時直射照明は未対応。星の照明・反射、夜光、実在星座・日時連動も対象外。月円盤の陰影と照明の月相倍率には同じLambert球モデルを使う。詳細は [大気散乱スカイの設計](../design/atmospheric-sky.md) を参照。雲の位置ごとの拡散環境光は未着手のまま。

Debug／Releaseビルド、Debug／ReleaseのCTest各5件、関連HLSLのDXC単体コンパイルが成功。月円盤の数値積分と照明倍率の一致、日没境界の月光の連続性、スカイへの夜空設定の分離保存をテストした。Release実アプリで満月・半月・新月・月が地平線下・雲あり・昼・薄明の画像を撮影し、月明かりと星・雲の合成を確認した。昼の夜空オン／オフ、夜景の保存・再読み込み、新月／月が地平線下はそれぞれ全画素一致。`--screenshot-ui` で設定行の表示を目視した。検証データは `data/Test/night-qa/`。Debug実アプリは環境生成シェーダのコンパイル後に待ちが長く、撮影完了前に停止した。描画完了の確認はReleaseで実施。GPU負荷の比較計測、UIの実操作によるUndo／Redoは未検証。

## 雲量で雲より上の地形が明るくなる問題の調査と予定

`AtmosphereEnvironment.hlsl` が原点から見た雲入り環境マップを生成し、`MeshPbr.hlsl` が地形の位置を使わず法線方向だけで拡散環境光を参照することを確認。太陽の雲影は別途ワールド位置から評価するため、環境光側の位置依存が欠けている。実シーンの比較撮影は未実施で、描画コードは変更していない。

ユーザー指定により、照明プローブによる位置ごとの拡散環境光評価を [plan.md](plan.md) に追加した。雲の遮蔽・散乱光と面の向き、地形の遮蔽を考慮し、雲からの照り返しを残す方針。光沢反射は後続。予定への追加のみで実装は未着手。

## シーンと部品の作成・入れ替えの入口

シーンを作る入口はメニューの「新規シーン」（保存するまでファイルにならない）しか無く、グラフの入れ替えはブラウザのダブルクリックからの一時プレビューだけだった。アセットブラウザの空白部分の右クリックに「シーンを作成」を足し、現在のフォルダに空のシーンを作って開く。実装は「新規シーンへ切り替えてすぐその場所へ保存する」だけで、部品（地形・雲・スカイ）はシーン本体の保存が「まだ無い部品は作る」規則で同じフォルダに作る。未保存の変更があれば通常のシーン切り替えの確認を経由し、キャンセルすれば作成しない。

グラフ・スカイのファイルの右クリックに「シーンに配置（入れ替え）」「シーンの空に設定」、シーン階層の行の右クリックに「新規作成して配置」「入れ替え…／読み込む…」「アセットブラウザで表示」を足した。配置要求（m_pendingComponentPlace）は、差し替える部品に未保存の編集が無ければ一時プレビューを挟まずに LoadSharedAsset で差し替え、履歴を捨てて部品を保存済み・シーン本体を未保存とする。未保存の編集があれば従来の一時プレビュー（元を保存して配置／破棄して戻る）へ回す。スカイは既存の「開く」経路がそのまま差し替える。新しい部品はシーンと同じフォルダ（未保存のシーンなら Scenes/）に作る。

Debug／Release ビルドと CTest 全 5 件が成功。Release で bernina を開き --screenshot-ui でシーン階層の表示が変わらないことを確認（data/Test/scene-create-qa/ui.png）。「シーンを作成」が通る空シーンの保存は --save-project で data/Test/scene-create-qa/ に実行し、.tgscene と _terrain／_clouds／_sky の 3 部品が同じフォルダに作られることを確認した。右クリックメニューの実操作と、未保存時にプレビューへ回る分岐は実アプリでは未検証。

シーン階層の各行の左に ui::EyeToggle を置いた。地形はレンダラに ShowTerrain を追加し、オフでは本描画のメッシュと Model Scatter のインスタンス、影パスの両方を描かない（UV バッファは 0 クリアのままなのでペイントの当たり判定も外れる）。空は ShowSkybox（背景を表示）、雲は ShowClouds（雲を描画）と同じ値で、いずれも preview に保存する（showTerrain を追加、既定 true）。切り替えは MarkDocumentChanged(false) で文書変更として扱う。Release で bernina と、preview.showTerrain=false にしたコピーを --screenshot-ui で撮り、目の開閉と地形だけが消えて空・雲が残ることを確認した（data/Test/scene-create-qa/eyes.png、hidden.png）。ファイル名行の字下げは Release の exe が使用中で再撮影できず、Debug ビルドのみで確認。

目のアイコンは ui::Scaled(14) に縮め、行の高さは文字のままで縦中央に揃えた。アセットブラウザの「複製」を .tgmat（material-asset）にも広げ、名前が無いアセットはファイル名を元に「コピー」を付ける。

## シーン階層の未保存表示と項目単位の保存

自動保存の実態は「Ctrl+S で地形・雲・大気散乱スカイの全部品を毎回書き直す」ことだった（パラメータ変更そのものはアンドゥ履歴に積むだけ）。保存時と同じ書き出しを通した部品ごとの指紋（io::FingerprintScene）を読み込み・保存の直後に控え、編集の確定・ドラッグの終わり・アンドゥの後に比べて未保存の項目を出す。シーン階層では変更のある行の右端に丸印と「保存」ボタンを出し、地形・雲・大気散乱スカイはその部品のファイルだけ、シーンの行はシーン本体だけ（まだ無い部品は作る）を書く。Ctrl+S は変更のある部品だけ書き直すようにし、共有アセットへの余計な上書きと component-backups の増殖を止めた。ペイントの筆跡は指紋に映らないので、塗ったグラフを別に未保存として覚える。マテリアル・モデルの変更は階層に行が無いので注記だけ出し、Ctrl+S でまとめて書く。

シーン切り替えの確認は未保存の変更があるときだけ出し、未保存の項目名を列挙する。ウィンドウを閉じるときも同じダイアログで確認する（一時プレビュー中とヘッドレスは従来どおり）。タイトルバーの名前に * を付ける。作業用 IBL・作業用ライトの自動保存は作業者の状態なので従来どおり。ノードの移動だけの編集はドラッグを離した時点で判定へ映るが、指紋の更新はその時点まで遅れる。

Debug／Release ビルドと CTest 全 5 件が成功。scene-components に「書き込み範囲 0 で部品とバックアップが不変」「地形だけの書き直し」「参照順の固定」「スカイ単体の保存」を追加した。Release 実アプリで utsugidake5 を開き、--show-unsaved で 4 行の印と保存ボタンの配置、通常読み込み直後に印が出ないことを --screenshot-ui で目視した（data/.unsaved-ui.png、data/.clean-ui.png）。保存ボタンのクリック、終了確認ダイアログ、Ctrl+S で変更の無い部品が書かれないことの実アプリ上の操作は未検証（io 層の回帰テストで確認）。

## 雲の多重散乱のエネルギー整合

Indirect Light を 0〜1 の反射率に改め、「多重散乱の広がり」（0.05〜0.9、既定 0.5）を追加。次数 n の消散を (1-広がり)^n、寄与を ((1-広がり)×反射率)^n に縮め、各次数の光路積分が反射率^n で単散乱を超えないようにした。5 次目は等方で残りの高次を代表し、天候層の減衰しない等方項は廃止。Cloud / Cloud Noise / Cloud Weather Layer / 従来の大気設定に保存・UI を追加。共有定数は 320 bytes。既存シーンの互換は取らない。

雲の密度（消散係数、1/m）の上限を 0.03 から 0.2 へ広げた。UI 4 箇所と読み込み 4 箇所の範囲を揃え、密度の行にも単位と目安のツールチップを付けた。光学的厚さキャッシュは R16 浮動小数で、0.2 /m × 数 km でも桁は足りる。最小刻み 8 m では密度 1 の場所で 1 ステップあたり約 8 割減衰するため、濃い雲の内部で刻みの粗さが出る可能性はある。

## Model Scatterのモデル参照の復元

utsugidake5の地形グラフ（.tgterrain）で、Model Scatter 2ノードの割り当てとmodelsテーブルが空になりインスタンスが描かれなかった。data/.terrain-graph/component-backupsの13:41版と比較し、差分がモデル参照の欠落だけであることを確認してVar1／Var3／Var4の3モデルを書き戻した。符号付きIDを捨てる修正前のビルドで開いて保存したことが原因で、現在のコードでは同じシーンを保存し直しても参照が維持される。復元前後のビューポート比較で小石のインスタンス描画を確認した（data/.scatter-empty.png、data/.scatter-restored.png）。コード変更なし。

## アセット種類のアイコン

大気散乱スカイは地平線と太陽、地形グラフは山並み、雲グラフは雲の輪郭をサムネイル枠に表示する。既存フォルダと同じテーマ色・線幅の線画とし、サイズに追従する。ファイル名と選択・ダブルクリック操作は維持する。

Debug／Releaseビルドとui-interactionテストが成功。--screenshot-uiで3種類の輪郭、線の継ぎ目、ファイル名表示を目視確認した（data/.asset-icons-ui.png）。

## シーンの大気散乱スカイと作業用IBL

シーン版3に.tgatmosphereへの参照を追加。太陽と大気を独立保存し、IBLの参照・表示環境・作業用ライトはproject.tgprojのworkEnvironmentへ分離する。旧シーンの読み込みを維持し、部品分離済みシーンの保存時に引き継ぐ。シーン保存が失敗した場合はスカイと作業設定も復元する。シーン階層は地形と「空（スカイ・雲）」へ整理し、アセット作成・読み込み・参照元表示に対応。

太陽・大気の編集とスカイ参照の変更はUndo／Redoに対応。DebugビルドとCTest全5件が成功。Release確認用実行ファイルで旧v2と新v3の描画（2128×1064）が全画素一致し、--screenshot-uiで階層と設定画面を目視確認した。作業用IBLでのシーン保存でも太陽・大気・露出が維持され、読み込みだけではスカイとIBLのファイルが変更されないことを確認。

## Model Scatterのモデル参照

コンポーネント展開で符号付き整数になったモデルIDも読み込めるよう修正。モデル選択にはルート内の未読み込み.tgmodelも表示し、選択時に読み込んで割り当てる。未指定と参照欠落の表示を区別する。DebugビルドとCTest全5件が成功。ルート内のサブフォルダにある未読み込みモデルの列挙と、他種類のアセットの除外を回帰テストで確認した。実アプリで単体グラフとシーンの両方を開き、--screenshot-uiで地形グラフ・Model Scatterの表示を確認した。

## サムネイル名の文字サイズ

サムネイル名の縮小表示を外し、標準UIフォントと同じサイズに統一。既存の2行表示・中央省略を維持する。Debugビルドとui-interactionテストが成功し、--screenshot-uiで文字サイズと一覧の表示を目視確認した。

## アセットの新規作成と空フォルダ削除

アセットエリアの空白部分の右クリックから地形・雲グラフを作成。出力ノードだけの独立ファイルを現在のフォルダに保存し、選択する。フォルダの右クリックとDeleteキーは空フォルダのみ削除でき、実行時にも内容を再確認する。

DebugビルドとCTest全5件が成功。新規グラフのID独立性・出力ノード・シーンへの展開、非表示ファイル／サブフォルダのあるフォルダの削除拒否、ルート内外と管理フォルダの保護を確認した。実アプリの --screenshot-ui で新規地形・雲グラフの表示とアセット選択を目視確認した。

## シーン階層と地形・雲グラフの分離

シーン版2から.tgterrainと.tgcloudをID参照する保存・読み込みを追加。実行時はIDを再配置して1つの評価グラフに合成し、エディタ表示だけ地形／雲へ切り替える。天球は既存.tgskyを維持する。右側にシーン階層（dock v20）を設け、ダブルクリックで編集。未配置のグラフは一時プレビューし、元グラフを保存してから差し替えるか、破棄して元へ戻せる。ブラウザの複製は新しい固定IDを発行する。現時点では地形・雲・天球各1組で、複数配置や部品間接続は未対応。

旧シーンの移行は保存済みJSONから同じフォルダに新しい名前で作成する。元ファイル、未接続ノード、天球参照、ペイントを保持し、地形と雲をまたぐ接続は切断せず中止する。ペイントをコンポーネント側へコピーし、グラフの保存前バックアップと書き込み失敗時の復元を追加した。CLIは --root と --migrate-scene、編集確認は --open-graph。

Debug/ReleaseビルドとCTest各5件が成功。回帰テストはノード・接続の保持、共有素材番号の再配置、参照重複防止、ペイントの独立コピー、連続保存、シーン保存失敗時のグラフ復元、移動・再読み込み、欠落アセット・不正接続の拒否を確認した。Release実アプリでBerninaの移行前後のRGB全ピクセルが一致（2128×1064）。シーン階層と地形・雲グラフのUIを撮影して目視し、保存・再読み込みでも地形62ノード／87接続と雲3ノード／1接続を保持した。未配置の雲だけの保存では、元シーンと配置済みの地形・雲のハッシュが不変で、一時シーンを作成しないことも実アプリで確認した。プレビューの退避元グラフとペイントも、読み込み中アセットとして削除を保護する。

data/Scenesの5シーンをそれぞれ *_migrated.tgscene と同フォルダの地形・雲へ移行済み。元シーン5件のSHA-256が不変で、全ノード設定・接続・preview・天球参照の一致を確認した。元データを読み直す場合は従来名、分離版は_migrated付きのシーンを開く。検証成果物はdata/.component-migration-qa/。マウスのダブルクリック、配置・破棄ボタンとドラッグの実操作は未検証。プロセス中断を含む共有素材全体のトランザクション化は未対応。

## 素材移動時の参照保護

未登録の素材を移動・改名する前にIDを確定し、移動後も旧パスから参照できるようにした。未知の欠落パスへのReferenceは失敗させ、孤立した.metaを作らない。複数ファイルの連続移動・旧パスからの参照・ルート再読み込み後のID解決を回帰テストへ追加した。

Berninaは旧フォルダの.metaを実画像の隣へ移し、元のUIDを維持して復旧した。シーン・画像・メタデータの内容はハッシュで不変を確認。現在の移動処理は既存.metaを同行させるため、今回の実データが分離した操作経路は未特定。Debug/ReleaseビルドとCTest各4件が成功。Berninaのシーン内テクスチャID 32が、元のUIDから移動先の実画像へ一意に解決できることも確認した。UI上のドラッグ実操作は未検証。

## プロパティから参照元へ移動

参照欄へ共通の矢印アイコンを追加。テクスチャ、マテリアル、モデル候補／割り当て、HDRIと元ファイルの表示に適用した。UIからパスを保留し、フレーム外でルート内の実ファイルを確認して親フォルダを開く。左の祖先階層を展開し、対象ファイルを選択してスクロールする。未指定・未保存は無効、欠落・ルート外は通知する。確認用CLIは--reveal-asset。

Debug/ReleaseビルドとCTest各4件が成功。--screenshot-uiで参照アイコンと既存コンボ／チャンネルの配置を目視確認し、--reveal-assetで2階層下の90件中最後の画像まで祖先展開・単独選択・スクロールできることを確認した。確認画像はdata/asset-reveal-qa/reference-icon.png。アイコンのマウスクリックそのものは未検証。

## Cloud Weather Layerのループ位置

0〜1の位置とループ秒数（既定60秒）をノードに保存し、描画側にCPU専用の再生時計を追加。スライダーは同じ時計を参照し、手動移動後もその位置から続ける。停止時は現在位置を保存し、自動再生中は文書を毎フレーム変更しない。手動シーク・ループ境界で時間方向の蓄積画像を捨てる。GPU定数の配置は変更していない。

既存の風移動を指定秒数の区間として循環させる実装。0と1は同じ状態だが、任意の風向・速度比で終端直前から先頭への継ぎ目が消えるわけではない。完全なシームレスループは移動方式の変更が必要。

Debug/ReleaseのクリーンビルドとCTest各4件が成功。CPUテストで位置の進行・停止・シーク後の再開・終端の折り返しを確認。実アプリの--screenshot-uiで停止中0.500と再生中0.348（開始0.250）の表示を目視し、RGB画像比較で位置0と1の完全一致、0.5での描画変化を確認した。実アプリの保存結果でも位置0.5・時間60秒が保持された。検証用データはdata/weather-loop-qa/。マウスによるドラッグの実操作は未検証。Debug実アプリはGPU検証付きの初回環境生成が約3分経過しても終わらず、検証用プロセスだけを終了した。描画の目視確認はReleaseで実施。終了時点までのDebugログに警告・エラーなし。

## 削除確認クラッシュの調査

2026-09-13 23:21のクラッシュダンプで、ProcessAssetWorkが削除確認データを置き換える際にcompanionVersionsの解放でアクセス違反となっていた。Release実行ファイルを逆アセンブルし、InspectAssetRelations側が旧構造（更新日時がオフセット0x68）、呼び出し側が新構造（同位置が文字列配列）のまま混在していることを確認。削除ロジックの変更ではなくクリーンビルドで古いオブジェクトを排除する。構造体のメンバ変更時には全利用ターゲットを再ビルドし、ビルド中に関連ソースを変更しない。起動直後の1回だけの確認では見逃すため、確認画面を開いてキャンセルし、再度開く操作も確認する。確認データを.meta付き／なしで繰り返し置き換える回帰テストを追加した。対象の実アセットは削除していない。

ReleaseのクリーンビルドとCTest全4件が成功。再構築した実アプリで対象モデルの削除確認を表示し、--screenshot-uiで関連マテリアルとFBXの表示、正常終了を確認した。確認データの反復更新はCPU回帰テストで確認し、実UIでのキャンセル・再オープン操作は未検証。成果物はdata/delete-crash-qa/。起動中の旧Releaseは強制終了せず、exeを退避して新しい実行ファイルを配置したため、利用にはアプリの再起動が必要。

## シーン画像の集約と削除前確認

シーンサムネイルをルートのscene-thumbnailsへ集約し、保存時にsceneUidを付ける。旧サイドカー画像はルートを開くと移行し、ペイントは残す。ブラウザに削除確認を追加し、直接参照元・関連素材・.metaを一覧表示する。確定すると対象と.metaをルート内へ退避し、関連素材は残す。読み込み中、検査不完全、確認後の状態変化は削除を止める。

Debug/ReleaseビルドとCTest各4件が成功。ID維持・別名保存・改名・旧画像の移行とペイント保護、参照元と関連素材の検出、確認後の参照/.meta変更、退避と連鎖削除防止、検査不完全時の拒否をテストした。実アプリで旧画像2件の移行とID付き保存を確認し、--inspect-asset-deleteと--screenshot-uiで参照元・関連素材の確認画面を目視した。実データのsample_utsugidake_5_meshの画像もdata/.terrain-graph/scene-thumbnailsへ移行し、シーンJSONと画像のハッシュが不変であることを確認。実データのアセット削除は行っていない。成果物はdata/history-thumbnail-qa/.checks/。

## ルート履歴・永続サムネイル

ルート別に最大10件のシーン履歴を保存する版2を追加し、ファイルメニューからルートと所属シーンを選べるようにした。ルートだけを開いたときは新規シーン。未読み込みアセットのサムネイルをルート内の隠しフォルダへ保存し、元ファイル・参照素材の更新日時とサイズで再利用を判定する。シーン保存時には表示中のビューポートを最大256pxに縮小し、.assets/thumbnail.pngへ保存する。

Debug/ReleaseビルドとCTest各4件が成功。追加テストで履歴の分離・重複・件数上限・再読み込み・旧履歴移行・クリア、参照素材の変更と欠落によるキャッシュ無効化を検証。Debug実アプリでアセット5件のキャッシュ生成とシーン画像保存、Release再起動で5件のキャッシュ再利用とシーン画像保存を確認した。--screenshot-uiでシーン画像を含む一覧を目視確認。Computer Useのアプリ操作承認がタイムアウトし、メニューの実操作と保存確認経由のルート切り替えは未検証。成果物はdata/history-thumbnail-qa/。

## 起動時の新規シーン

通常起動で開始シーンを自動読み込みする処理を撤去した。ルートの読み込みと`--project`による明示指定は維持する。Debug/Releaseビルドに成功。開始シーンが存在しないルートで新規シーンとして起動でき、明示指定したシーンの色設定が読み込まれることを実アプリの保存結果で確認した。

## アセットのサムネイル

未読み込みの画像・共有マテリアル・共有天球・共有モデル・FBXを、表示範囲から順に生成する。閲覧専用のライブラリを使い、シーンへの登録や適用中の天球を変更しない。最大128件をメモリに保持し、「更新」で破棄・再試行する。

Debug/Releaseビルドと各CTest 3件が成功。両構成で--screenshot-uiを撮影し、画像の縦横比、マテリアルの球、天球、FBXのメッシュ、破損画像の失敗表示を目視確認した。Releaseで20フレーム閲覧した前後の保存JSONが完全一致し、入力アセットのハッシュも不変。成果物はdata/asset-thumbnail-qa/。大量ファイルのスクロール、キャッシュの上限到達、外部変更後の手動更新は未検証。

## プロジェクトルートと共有アセット

初期ルートをdata/とし、project.tgproj（workspace版1）と.tgscene（scene版1）へ分離した。共有.tgmat/.tgsky/.tgmodelと元画像・FBXの.metaを固定IDで参照する。旧.tgprojは読み込みを維持し、通常保存では元ファイルを残して新シーンへ移行する。下部の種類別タブを実フォルダツリーとアセット格子へ統合し、作成・取り込み・既存プレビュー・読み込み済みテクスチャ/マテリアルのドラッグに対応。シーン/ルート切り替え前に保存・破棄・キャンセルを選べる。

Debug/ReleaseビルドとCTest 3件に成功。新しいCPUテストは共有マテリアルの再利用・変更の反映、IDでの改名/移動、元ファイルと.metaの移動、ルート全体の移動、ID重複・欠落・不正な参照表の検出、シーン保存往復を確認する。実アプリでsample_utsugidake_5_mesh.tgprojをdata/Scenes/sample_utsugidake_5_mesh.tgsceneへ変換した。33テクスチャ・10マテリアル・6モデル・5天球を保持し、グラフ・プレビュー設定・マテリアル値・モデルIDとスロットが元データと一致。再読み込み・同一シーンへの再保存も成功。読み込み直後の保存で適用待ちの解像度を失う既存問題も修正した。

軽量シーンのDebug起動で--screenshot-uiを撮影し、フォルダツリー・格子・配置を目視確認した。ログに警告・エラーなし。モデル付きの大規模シーンはDebug GPU検証の処理が長いため中断し、Releaseの描画前保存経路で移行・再読み込みを検証した。大規模シーンの描画比較、実際のマウスでの操作、ペイント付きシーンの移行は未検証。成果物はdata/project-workspace-qa/。

未読み込みの画像・マテリアル・天球・モデルにも、表示範囲から順にサムネイルを生成する。シーンから独立した読み込み領域と最大128件のキャッシュを使用する。外部ファイル変更は「更新」で反映する。検索・ファイル監視・ブラウザ内の改名/移動/削除は後続。共有アセットの保存はファイル単位で保護し、複数ファイル全体のトランザクションは未対応。[設計](../design/project-workspace.md)を参照。


## Model Merge（2026-09-13 19:58）

可変長のInstances入力を持つModel Mergeを追加。Cloud Mergeと空き入力の整理処理を共用し、接続すると末尾に空きを1つ増やす。CompileModelScattersはマージを入力順に辿り、各配置の設定を保持する。入れ子と複数出力に対応し、同じModel Scatterは一度だけ描画。保存・読み込みで可変入力IDを維持し、コピー時も空きピンへ順に接続する。

Debug / ReleaseビルドとCTest 2件に成功。3入力・入力増減・描画距離保持・入れ子・重複経路・循環拒否・削除・Replace復元をテストした。ScatterとCrumblingの2配置を統合した画像は、個別のModel Outputで描いた参照画像と完全一致。保存後も入力301/302/303、出力304と3リンクを維持。再読み込みの--screenshot-uiで2接続＋空き1ピン・説明・岩と影を目視確認。DebugのGPU検証は警告・エラーなし。成果物はdata/model-scatter-qa/merge-*.png。実際のマウスによるコピー操作は未確認。

## ScatterのPoints出力（2026-09-13 19:50）

Scatterの既存3出力の末尾へPointsを追加し、Model Scatter → Model Outputへ接続可能にした。CompositeScatterのCsPointsで既存と同じセル・乱数を使い、地形範囲内の中心を出力する。位置・直径・地表法線・回転を既存のGPU点群経路で渡し、間引きなしで有効数を集計する。Pointsの枝は形状ラスタライズを省き、入力地形を変更しない。公開API名をPlacementPointsへ一般化。プロパティの基本節へ生成数を表示する。

Debug / Releaseビルド、CTest 2件、DXCのScatter全4エントリに成功。DebugのGPU検証は警告・エラーなし。岩の描画・影とPointsピン・32件の表示を--screenshot-uiで目視確認。被覆0と無効はPoints未接続と画像一致。保存往復も画像一致。旧3出力は103/104/105を保持しPointsだけ新規採番。200m四方・間隔25m・被覆50%の32点はCPUの同一ハッシュによる集計と一致。半面マスクで片側にのみ配置されることも確認。成果物はdata/model-scatter-qa/scatter-*.png。連続操作と大規模配置の性能測定は未実施。

## カスケード数を減らすと影が消える不具合（2026-09-13 19:15）

CPUの距離分割は段数に追従していたが、MeshPbr / ModelPreviewの受影処理に4段固定の最遠距離・選択・境界ブレンドが残っていた。2〜3段では未使用のsplits.w（0）を読み、全画素を範囲外としていた。地形の1段も同様。実際の最終段を参照し、1段の地形はモデルと同じくシーン全域の影を直接読むよう修正した。

両ピクセルシェーダのDXCコンパイルとCTest 2件に成功。同一シーンの影オフ・1〜4段をReleaseで撮影し、1〜3段で地形と岩の投影影が復旧したことを目視確認。4段は修正前の画像と完全一致。成果物はdata/model-scatter-qa/cascade-fix-*.png。前項の検証はGPU可視IDと設定保存の確認に偏り、段数ごとの受影の欠落を見落としていた。

## インスタンスカリング・カスケード数・雲の表示（2026-09-13 19:10）

Model ScatterにGPUの視錐台・距離カリングを追加。可視ポイントの元IDを圧縮し、サブメッシュごとのExecuteIndirectで描画する。モデル全体を囲む球で判定し、ランダム配置を維持する。影は各ライトの視錐台で別に判定。「描画距離」は0で無制限。頂点・三角形の統計は間接描画を含む場合に上限と明記する。

ライティングの「カスケード数」で1〜4（既定4）を選択可能。プレビュー設定の「ボリューム雲」に「雲を描画」（既定オン）を追加し、ノード設定を残したまま雲と雲の影を非表示にできる。3項目とも保存・読み込み・リセットに対応する。

Debug / Releaseビルド、CTest 2件、DXCコンパイルに成功。DebugのGPU検証は複数マテリアルのモデルを含め警告・エラーなし。検証専用の一時読み戻しで、全表示・部分視野・距離制限・全除外のGPU可視IDをCPU参照と照合し、全件一致。通常表示の画像は変更前と一致、全除外は地形のみと一致した。計測コードは除去して再ビルド済み。雲オフはCloud Output切断時の画像と一致。--screenshot-uiでチェックボックスとカスケード数を目視確認。保存後の3設定と雲接続の維持、旧ファイルの既定値も確認した。成果物はdata/model-scatter-qa/。

地形による遮蔽カリング、自動LOD、距離フェードは対象外。連続的なカメラ操作と大規模配置の性能測定は未実施。

ポイント数の表示場所をプロパティの「崩落」節の先頭へ移動。PropertyValueによる読み取り専用の行とし、ノードカードの表示を削除。Debug / Releaseビルド成功、data/model-scatter-qa/point-properties-ui.pngで37件の表示とレイアウトを目視確認。

## Crumblingのポイント数と重なり回避（2026-09-13 18:27）

プロパティ欄へ間引き後のPoints件数・未評価・計算中を読み取り専用表示。新規ノードの「重なり回避」はオン、キーのない既存ファイルはオフで配置を維持する。停止位置のXZ距離と半径の和で候補を除外。GPU空間ハッシュとID優先の判定を使い、集計した4バイトだけをフェンス完了後に回収する。Result・Mask・Uniqueは変更しない。後段のモデル倍率や実メッシュの交差判定は含まない。Model Outputへ接続していないPointsは評価せず「未評価」とする。

Debug / Releaseビルド、既存テスト2件、DXCの3エントリに成功。DebugのGPU検証はエラー・警告なし。--screenshot-uiで37件と0件の表示、設定欄を目視確認。検証専用に一時読み戻しを追加してGPU点群を全点比較と照合し、停止後322→37点、歩数0で322→20点、最小サイズ322→322点、大きなサイズ差8,056→24点の全ケースで一致・残存点の重なり0件を確認。計測コードは除去して再ビルド済み。保存往復で設定と画像が一致。成果物はdata/model-scatter-qa/overlap-*.png、points-*.bin。実際のマウス操作と20万点の性能測定は未実施。

保守的な間引きのため密集域では点数が大きく減る。最大密度へ詰める方式ではない。Model Scatterは引き続きメッシュの最大寸法をポイントの直径へ合わせ、その後にサイズ倍率を掛ける。

## Crumbling Pointsとモデル配置（2026-09-13 17:56）

Crumbling末尾へPointsを追加し、Model Scatter → Model Outputでハイト出力と独立したインスタンス配置を実装。複数モデルの出現比率・シード・サイズ・法線追従・接地オフセット・既存LODを設定できる。接続元ごとにGPU評価器を共有し、停止位置をGPUテクスチャへ保持。モデル／LODごとにメッシュを共有してインスタンス描画し、モデルのマテリアルスロット、通常影とCSMの投影／受影に対応。モデルIDを保存するよう変更し、削除後の参照ずれを防ぐ。

Debug / Releaseビルド、既存テスト2件（接続型、独立出力、ソース削除のテストを追加）、DXCに成功。岩2種類を配置し、--screenshot-uiで設定欄、メッシュ、影を目視確認。DebugのGPU検証でエラー・警告なし。保存往復は画像が完全一致、モデルID11/29と候補参照を維持。Crumbling無効／比率すべて0はModel Output切断時の地形画像と完全一致。シード変更で配置モデルが変化。旧3出力Crumblingの保存往復で既存ピン103/104/105とリンクを保ち、Pointsだけ新規採番。マテリアル付き岩も描画確認（data/model-scatter-qa/textured.png）。

自動LOD、距離カリング、点群の描画前圧縮は後続。現在は候補ごとに全試行数をインスタンスとして送り、頂点シェーダで無効点を除外するため、候補数・モデル頂点数に比例して負荷が増える。実際のマウスによる接続・設定操作と、大規模な配置の性能測定は未実施。

## モデルプレビューのパン・フォーカス（2026-09-13 17:27）

中ボタン・Shift＋左ドラッグのパンと、ホバー中のF（中心へ移動）/A（全体表示）を追加。文字入力中や修飾キー付きの入力は除外。既存CameraのPan/Focus/Frameを再利用し、モデルの包囲箱・包囲球から中心と距離を求める。操作説明も更新。Debug / Releaseビルド、既存テスト2件成功。Releaseの--screenshot-uiでメッシュと操作案内を目視確認（data/model-navigation-qa/ui.png）。実際のマウス・キー操作は未確認。

## FBXのドロップ読み込み（2026-09-13 17:19）

HandleDroppedFilesで.fbxをモデル読み込みキューへ追加。大文字小文字を区別せず複数ファイルを受け付ける。既存の読み込み・サムネイル・プレビュー経路を共有し、モデル一覧の空状態の案内も更新。開発用--import-modelも同じ振り分け経路へ統一。Debug / Releaseビルド、既存テスト2件に成功。手元の岩.FBXを同経路で読み込み、--screenshot-uiで一覧とメッシュを目視確認（data/model-drop-qa/import.png）。エクスプローラからの実際のドラッグ操作は未確認。

## マテリアル編集の確定後更新（2026-09-13 17:16）

名前とパラメータを作業用コピーへ分離。ウィジェットが非アクティブになった時点で反映し、地形の再評価・マテリアルサムネイル生成・モデルサムネイルの無効化をまとめる。プレビュー球も確定した値を読む。改名のみなら文書・履歴を更新して描画再計算を省く。保存時は確定、新規作成・読み込み・アンドゥ時は保留を破棄する。色相・彩度・法線反転の履歴保存漏れも補完。Debug / Releaseビルドと既存テスト2件に成功。Releaseでプロジェクトを開き、`--screenshot-ui`の画面を目視確認（`data/material-edit-qa/ui.png`）。実際の文字入力・ドラッグによる反映タイミングは未確認。

## カスケードシャドウ（2026-09-13 13:55）

road-material-editorの方式を参考に4分割CSMを追加。ライティングでオン・オフでき、プロジェクトへ保存する。分割境界10%のブレンド、テクセルへの投影中心の固定、カスケード別バイアスを採用。ゴッドレイの遮蔽には従来の広域マップを併用。Debug / Releaseビルド、CSMの分割・包囲範囲・安定化のテスト、MeshPbrの5エントリのDXCコンパイルに成功。Releaseでオン・オフ・影なしを描画し、オフ画像が変更前と画素単位で一致すること、保存と旧形式読み込みを確認。テッセレーション・大気散乱との併用、および`--screenshot-ui`でライティングの設定欄も目視確認（`data/csm-qa/tess-ui.png`）。DebugのGPU検証でカスケードSRVの非一様インデックス指定漏れを検出し、NonUniformResourceIndexで修正。再撮影ではエラー・警告なし。カメラ操作中の連続映像は未確認。

## 現在の状況

**モデルプレビューの回転修正（2026-09-13 13:33）。** `Camera::Orbit`へマウス移動量を直接渡していたため1pxで1rad回っていた。ビューポートと同じ0.006 rad/pxへ変換する。Debug / Releaseビルド・既存テスト成功。ReleaseのUI画像で表示を確認（`data/model-import-qa/orbit-fixed-ui.png`）。マウスの直接ドラッグ操作は未確認。

**モデルアセットの読み込み（2026-09-13 13:20）。** FBXをufbx 0.17.1で読み、メートル・右手系Y-upへ変換。モデル一覧のクリックでメッシュプレビュー、名前・寸法・表示LOD・マテリアルスロットのプロパティを開く。頂点・法線・UV0を保持し、接線を生成する。LODGroupの各段階を個別保持し、最初はLOD0を表示。モデルの参照パス・名前・マテリアル参照をプロジェクトへ保存し、CPU形状を共有してアンドゥに対応。配置、スキニング、LOD自動生成、テクスチャ自動登録は未対応。 Debug / Releaseビルド、既存テストと新規FBXテスト、DXCのVS/PSコンパイル成功。単位・軸・ノード移動・UVのV変換・同名の別マテリアルスロット・不正ファイルをテスト。ユーザーのFBX全6種（各4LOD）を読み、Debugで単色マテリアル、Releaseで同梱EXRのベースカラー・法線を描画確認。Var4はLOD0の1,224三角形からLOD3の152三角形へ切替確認。全6モデルのサムネイル・プロパティを目視確認（`data/model-import-qa/lod3-ui.png`）。モデル参照とマテリアル・テクスチャ割り当ての保存往復も成功（`data/model-import-qa/roundtrip.tgproj`）。マウスの直接操作による回転・ズーム・メニュー操作は未確認。

**モデルアセットのエリア（2026-09-13 12:56）。** 下部アセット帯に「モデル」タブを追加。テクスチャ・マテリアル・モデル・天球の順で並べ、帯の表示切替に連動する。空の一覧と読み込み未対応の案内を表示。今回はエリアのみで、メッシュ読み込み・スロット割り当て・配置・自動LODは後続。ドック配置をv18へ更新するため旧版から初回は既定配置へ戻る。Debug / Releaseビルド、既存テスト成功。ReleaseのUI画像でタブの順序・下部への配置を確認（`data/model-area-qa/initial-ui.png`）。タブの直接クリック操作は未確認。


**実験ノードの整理（2026-09-12 18:50）。** Cloud Line / Cloud Spheres / Cloud Ellipsoid / Cloud Replicate を廃止（Cloud Shape Generate / Map Generate と二次形状で置き換わったため）。Cloud Transform / Cloud Merge / Cloud Map Generate は残す。`ValueType::CloudLine`（4）と `NodeKind` 34〜36・39 の番号は再利用しない。読み込み時に定義が見つからない `kind` は捨てずに `NodeKind::Missing`（ピンなし、`MissingNodeSettings` に保存名を保持）として残し、ノードカードはエラー色の枠と保存名、プロパティは説明文を出す。保存時は元の `kind` 名で書き戻すので、対応する版で開けば復元できる。繋がっていたリンクはピンが無いので消える。テストは楕円体を使っていた箇所を Cloud Shape Generate に置き換え、球数は生成結果から導く形にした（複製のテスト 3 節は削除）。Debug / Release ビルド、テスト成功。Release で `data/procedural-cloud-qa/tower.tgproj`（廃止ノード 3 個を含む）の保存往復で種類名が保たれること、`--screenshot-ui --select-node 105` でエラー表示とプロパティの説明を確認（`data/cloud-temporal-qa/missing-ui.png`）。手元の `data/` には廃止ノードを含むプロジェクトが 28〜39 件あり、それらの雲は表示されなくなる。

**雲のプレビュー品質トグル追加（2026-09-12 18:05）。** プレビュー設定「ボリューム雲」に「地球の曲率」（保存名 `cloudCurvature`）と「遠景の別パス」（`cloudFarPass`）を追加。いずれも既定オン。曲率は `weatherCurvature`（実行時のみ、旧 `weatherPadding`）として `WeatherCurvedHeight` の沈み量に掛け、遠景パスはオフのとき描画側で `weatherFar` を 0 にする。ノードの「遠景の開始距離」は変更しない。Debug / Release ビルド・テスト・DXC 成功。Release で `data/cloud-weather-qa/wide.tgproj` を曲率オフ・遠景パスオフで描画し、曲率オフでは地平線付近の雲が沈まず帯のまま残ること（既定との平均差 0.77）、遠景パスオフの差分が地平線付近のみ（0.12）であることを確認（`data/cloud-temporal-qa/curvature-compare.png`）。プレビュー設定タブの行は目視未確認。

**雲の時間方向の再投影（2026-09-12 17:45）。** 半解像度の雲描画に時間方向の蓄積を追加。(1) `CsCloudHalf` の代表画素を 2x2 の中で 4 フレーム周期で巡回させ、レイマーチの刻み内のサンプル位置を interleaved gradient noise で毎フレームずらす。(2) `IntegrateCloudEx` が散乱の寄与で重み付けした雲の平均距離を返し、`CsCloudTemporal` がその距離で前フレームの視点へ再投影して履歴（RGBA16F 2枚の入れ替え）を 0.9 の重みで混ぜる。履歴は今フレームの 3x3 近傍へクランプし、画面外・カメラ背後は捨てる。(3) 雲の設定（風の移流量を除く）・マスクや形状の版・画面サイズ・ゴッドレイ・空表示のいずれかが変わると履歴を破棄する。合成側は蓄積結果を 2x2 の中心を代表点として補間する。プレビュー設定「時間方向の再投影」（既定オン、保存名 `temporalClouds`、全解像度では無効）と比較用の `--cloud-no-temporal` を追加。Debug / Release ビルド、テスト、DXC（Composite 5 エントリ + Environment）成功。Release で `data/cloud-temporal-qa/cumulus-half.tgproj` を比較: 全解像度との平均差は再投影あり 0.29、なし 0.16（255 階調。差は雲の縁のみで内部の偏りは 0.1 未満）。連続する 2 フレームの差は平均 0.075、最大 4 でちらつきなし。GPU 時間は再投影あり 3.19 ms、なし 3.03 ms、全解像度 10.26 ms。Debug は GPU ベースバリデーションで最初のフレームが終わらず未確認。プレビュー設定タブの新しい行は `--screenshot-ui` で開いた状態にできず目視未確認。カメラ移動時の残像は動画で未確認。

**Cloud Weather Layer の遠景（2026-09-12 23:10）。** Cloud Weather Layer の遠景対応。(1) 層を地球（半径 6360 km）と同心の球殻として扱い、原点からの水平距離 d に対して層を d²/(2R) 沈める（100 km で約 790 m）。密度評価と in-scatter の高さは沈みを足した高さで計算し、包囲箱は範囲の対角端での沈み分だけ下へ広げる。地形は平らのまま。(2) 「遠景の開始距離」（既定 20 km、0 で無効、保存名 `farDistance`）より先の雲を 1/4 解像度の別パス（`CsCloudFar`）で描き、手前の積分をその距離で打ち切って後ろに合成する。半解像度モードとも併用できる。`AtmosphereSettings` は 304 バイト（weatherBottom / weatherThickness / weatherFar）。 Debug / Releaseビルド、テスト（包囲箱の拡張と既定距離の検証を追加）、DXC 8エントリ成功。Releaseで 160 km の層を地上から描画し雲の帯が地平線へ沈むことを確認（`data/cloud-weather-qa/wide.png`）。既定シーンで遠景パスのオン／オフを比較し、差分は地平線付近の帯のみ（平均0.12、`far-diff.png`）。GPU時間は約18ms→約17ms。遠景テクスチャの解放を Update 内に入れてしまい終了時にクラッシュした不具合は Shutdown へ移して修正。

**Cloud Weather Layer の雲底の明るさ（2026-09-12 22:00）。** 厚い雲の底が黒に近く落ちる原因は、太陽光の高次散乱がすべて急な減衰で消え、下半球の弱い光しか残らないこと。等方項を減衰の異なる2項（0.22×exp(−d×0.5)＋0.12×exp(−d×0.12)）にして厚い内部まで拡散する光を残し、in-scatter の雲底下限を 0.1→0.4、混合を 0.75→0.6、天空光の比重を 0.6→0.75、下からの光は in-scatter で半分だけ削る。下半球の設定（空の延長／地面反射・地面アルベド）も雲底の明るさに影響する。DXC成功。Releaseで厚い雲の地上視点と真上視点を比較（`data/cloud-weather-qa/thick-below-before.png` / `thick-below-after.png` / `topdown-after2.png`）。雲底は黒から中間の灰色になり、上面の白さは維持。

**Cloud Weather Layer の照明ボクセル（2026-09-12 21:10、取り消し）。** ボクセル寸法のパラメータを追加したが、効果が小さいためユーザー判断で取り消した（revert c698539）。

**Cloud Weather Layer の距離 LOD 切替（2026-09-12 20:40）。** Cloud Weather Layer に「距離 LOD」（既定オン、保存名 `distanceLod`）を追加。オフでは全距離を近景の最小刻み（細部の大きさ×0.03）で評価し、帯域制限と遠景の細部省略も行わない。既定シーンの GPU 時間はオン約18ms、オフ約20ms（サンプル上限2048のため差は小さい）。 Debug / Releaseビルド、テスト、DXC成功。オフの描画と保存往復を確認（`data/cloud-weather-qa/lod-off.png`）。

**Cloud Weather Layer の照明調整（2026-09-12 20:10）。** Cloud Weather Layer の照明調整。太陽を背にした視点で厚い雲頂が薄い縁より暗く見える逆転を修正。原因は4次で打ち切った前方寄りの位相では逆散乱の反射が不足し、天空光の平坦な明るさが支配していたこと。対策: (1) 高次散乱の残りを等方項 `sunlight × 0.3 × Indirect Light × exp(−sunDepth×0.5)` で補う、(2) 高次散乱の太陽光の減衰係数を 0.5^order → 0.8^order にして陰の側を暗くする、(3) 天空光の比重を 0.6 に下げる、(4) in-scatter の密度指数の高さ依存を 0.5〜2.0 → 0.5〜1.0 に緩め、密度は3倍で評価して雲頂の表面層を暗くしない。天候層のみに適用。 DXC成功。Releaseで真上からの視点（`data/cloud-weather-qa/topdown-before.png` / `topdown-after.png`）と積乱雲の上空視点（`cb-light2.png`）を比較し、厚い部分が白く、薄い部分が灰色になる関係へ戻ったことを確認。

**Cloud Weather Layer の LOD 切り替え距離（2026-09-12 19:40）。** Cloud Weather Layer の距離 LOD の切り替えを遠く・緩やかに変更。細部の省略は 12〜30km → 25〜60km、刻みの伸びは距離×0.003 → ×0.002（30km で 60m）、帯域制限の移行は最小構造の 1/2 倍〜1.5 倍の刻みにかけて行う。既定シーンの GPU 時間は約12ms → 約18ms。 DXC成功、Releaseで既定の積雲を描画確認（`data/cloud-weather-qa/cumulus-lod2.png`）。

**Cloud Weather Layer の模様の変化（2026-09-12 19:00）。** Cloud Weather Layer に「模様を変化」（既定オフ）と「模様の速度比」（既定0.75、0〜1）を追加。オフでは雲量の場と形状・細部ノイズが同じ量だけ動き、形を保って移動する。オンでは雲量の場（本体）は移動量で、形状・細部ノイズは相対移動を引いた量で進むため、移動に伴って形が変わる。速度比 1 で形を維持、0 で模様を空間に固定。Cloud Animation と同じ積算方式で、比率の変更やオン／オフで位相を飛ばさない。照明キャッシュの格子は本体の移動量に追従する。保存名は `evolveNoise` / `noiseSpeedRatio`。 Debug / Releaseビルド、テスト成功（速度比の受け渡しを2件追加）、DXC成功。Releaseで風300m/sの連続フレームを比較し、オフでは全体が移動（隣接差分平均4.5）、オン・比率0では模様が固定され分布だけがゆっくり動く（平均0.26）ことを確認。保存往復で `evolveNoise` / `noiseSpeedRatio` を確認。UIの動きの項目はスクロール外で撮影未確認。修正（2026-09-12 19:20）: 1オクターブ目の形状ノイズは雲の本体なので移動量で進め、2オクターブ目と細部ノイズだけを相対移動で進めるようにした。以前は本体も相対移動側だったため、速度比 0 で雲全体が止まって見えた。風300m/sの隣接フレーム差分は比率0で 0.26→2.89（オフは 4.5）。

**Cloud Weather Layer の陰影の揺らぎ対策（2026-09-12 18:20）。** Cloud Weather Layer の風による陰影の揺らぎ対策。定点でも風で雲が動くと陰影が泳いでいた原因は、世界に固定した照明キャッシュ格子（30km で 156m）を雲が横切るたびに三線形補間の形が変わることだった。対策として、格子を風のオフセットの端数分（1ボクセル未満）だけずらして雲と一緒に動かす（`CloudCacheShift`、ベイクとサンプリングの両方に適用）。あわせて格子数を範囲に応じて決め、ボクセルを約80mに保つ（XZ 64〜256、8の倍数、Y 64。30km で 256）。他の雲経路は従来の 64×32×64。 Debug / Releaseビルド、テスト成功、DXC成功。Releaseで既定の積雲を描画し破綻がないことを確認（`data/cloud-weather-qa/cumulus-cache.png`）。ヘッドレスでは揺らぎ自体を数値化できず（風300m/sの連続フレームの位置合わせ後残差は視差が支配的で前後差なし）、対話操作での確認待ち。キャッシュ格子の吸着による世界固定サンプリングも試したが回転残差が悪化したため採用しない。

**Cloud Weather Layer のカメラ移動時のちらつき対策（2026-09-12 17:30）。** Cloud Weather Layer のカメラ移動時のちらつき対策。形状ノイズの2オクターブ目と細部ノイズを刻み幅（距離適応）に対して帯域制限し、刻みが最小構造（周期/16）の半分を超える距離では平均へ寄せる。遠景の刻みの伸びを 0.004→0.003 に緩め、近景の最小刻みを細部の大きさ×0.03、細部の大きさの既定を 800m に変更。調査: 静止カメラ・風停止で6フレーム画素一致、雲内部で風30m/s再生の6フレームも平均差0.4以下で、ヘッドレスでは明滅を再現できない。カメラを0.0015rad回転した2枚の位置合わせ後の残差は平均1.61→1.12、24超の画素11165→6352に減少（`data/cloud-weather-qa/frames/`）。 Debug / Releaseビルド、テスト成功、DXC成功。対話操作での明滅は未再現で、条件（実行ファイル・半解像度・カメラ操作・風）の確認待ち。

**Cloud Weather Layer のちらつき対策（2026-09-12 16:45）。** 細部ノイズのちらつき対策。細部に使うチャンネルを侵食用（Worley 8/16/32 セル、最小構造 周期/32）から Perlin-Worley（セル 4/8/16、最小 周期/16）へ替え、刻み幅が周期の 1/8 を超える距離では細部を平均へ寄せる帯域制限を追加。近景の最小刻みは細部の大きさ×0.06。ノイズテクスチャにミップがないため、サンプリング側で帯域を制限する。 DXC 成功。Release で積雲・積乱雲を再描画し、粒状のちらつきが消え細部が残ることを確認（`data/cloud-weather-qa/*-lod.png` を更新）。

**Cloud Weather Layer の細部と距離 LOD（2026-09-12 16:20）。** Cloud Weather Layer の細部と距離 LOD。「細部の大きさ」（既定400m、20〜5000m、保存名 `detailScale`）で細部ノイズの周期を形状ノイズから独立させた（従来は模様の大きさ÷3.1＝約1290m）。主視線のレイマーチを距離適応にし、刻み幅は `max(細部の大きさ×0.08, 距離×0.004×64/サンプル数)`（近景約32m、10kmで40m、30kmで120m、最大2048サンプル）。12〜30km より遠くでは細部ノイズの参照を省き、平均値相当の薄い削りへ置き換える。照明キャッシュの格子数は下位16bitをXZ、上位16bitをYに分け、天候層は192×64×192（他は64×32×64）。他の雲経路の刻みは変えない。 Debug / Releaseビルド、テスト成功、DXC 7エントリ成功。Releaseで積雲（地上）・積乱雲（上空）を描画し、縁の細部が細かくなったことを確認（`data/cloud-weather-qa/cumulus-lod.png` / `cumulonimbus-above-lod.png`）。GPU時間は約7ms→約10ms（2128×1064、この環境）。マウス操作とDebug GPU実行は未確認。

**Cloud Weather Layer の照明（2026-09-12 15:40）。** Cloud Weather Layer の照明に Nubis の in-scatter 確率を追加。雲底からの正規化高さ（雲種の最大高さで正規化）と局所密度から `depthProbability = 0.05 + pow(saturate(density×2), remap(h,0.3,0.85,0.5,2))`、`verticalProbability = pow(remap(h,0.07,0.14,0.1,1),0.8)` を求め、高次散乱と天空光へ `lerp(1, depth×vertical, 0.75)` を掛ける。単散乱は変えない。雲底と薄い縁が暗くなり、厚い塊の上面は明るいまま。天候層（`localCloud=4`）のみに適用し、他の雲の見た目は変えない。 DXC 成功（C++ 変更なし）。Release で積雲（地上）と積乱雲（上空）を比較し、雲底の灰色と上面の白を確認（`data/cloud-weather-qa/cumulus-lit.png` / `cumulonimbus-above-lit.png`）。

**Cloud Weather Layer の分布改善（2026-09-12 15:10）。** Cloud Weather Layer の分布を改善。Nubis 方式の密度式（雲量の閾値で切った後に √雲量 を掛け、雲量が低い場所ほど薄くする。細部の削りは雲底で筋状、上部で丸い膨らみを残す remap）へ変更。「帯状の伸び」（風向に沿って雲量の場を引き伸ばし、列状の並びを作る）と「塊の密度差」（塊ごとに厚い雲と薄い雲を混ぜる）を追加。雲種が高いほど雲量の場のスケールを大きく、コントラストを強くし、少数の大きな塔と広い晴れ間を作る。積乱雲の頂上高さの幅も広げた。既定の雲量は0.4。保存名は `streets` / `variation`。 `AtmosphereSettings` は288バイト。Debug / Releaseビルド、テスト成功、DXC成功。Releaseで空を表示した状態の積雲（地上）、積乱雲（地上・上空）を確認（`data/cloud-weather-qa/cumulus.png` / `cumulonimbus*.png`）。照明は未改善で、雲が白く平板に見える点は次の課題。

**Cloud Weather Layer（2026-09-12 14:30）。** Cloud Weather Layer (Experimental) を追加。RDR2 / Nubis 方式の天候マップ駆動の雲層で、Coverage / Type の Mask 入力と Volume 出力を持つ。雲量（0〜1）と雲種（0: 層雲、0.5: 積雲、1: 積乱雲）をスライダーで指定し、マスクを接続すると場所ごとに掛ける。雲種は3本の高さプロファイル（層雲 0〜0.2、積雲 0〜0.5、積乱雲 0〜1.0 の正規化高さ）を連続的に補間し、塊ごとに頂上の高さを低周波ノイズで変える。積乱雲の広がり（かなとこ雲）、雲底のほつれ、中心XZ・範囲幅／奥行き・雲底高度・最大厚さ・端のフェード、ノイズの種類・模様の大きさ・細部の削り・密度・Indirect / Ambient Light・シード、再生・風速・風向を持つ。雲量は低周波の場（平均が指定値）で地域差を付け、形状ノイズは2オクターブで繰り返しを崩す。描画は `localCloud=4` の新経路で、雲層の照明キャッシュ・雲影・ゴッドレイ・環境光は共通。照明キャッシュの XZ 格子は天候層で 192（他は従来の 64）、カメラのクリップ範囲は層の包囲箱へ広げる。保存名は `cloudWeatherLayer`、設定は `cloudWeather` 節。 実装は AtmosphereCommon.hlsli の `WeatherCloudDensity`、Application の雲マスク評価を2スロット（雲量・雲種）へ一般化、`AtmosphereSettings` を272バイトへ拡張（typeMask / weatherType / weatherAnvil / weatherWisp / opticalCacheSize）。Debug / Releaseビルド、テスト成功（天候層のピン・接続・既定値・マスク元・雲種変更の検証を追加）、DXC 7エントリ成功。Releaseで層雲・積雲・積乱雲（地上と上空）、Mask Noise を Type に接続した構成、保存・再読み込みを確認（`data/cloud-weather-qa/`）。当初30kmの層でクリップ範囲不足による位置再構成の量子化がブロック状に出たため、クリップ範囲を層の包囲箱へ広げて解消。更新版は `build/cloud-shape/Release/terrain_graph.exe`（通常版が起動中のため分離）。未対応: 多重散乱の段階近似・powder 効果の見直し、時間方向の再投影、天候遷移。Debug GPU実行とマウス操作は未確認。

**Cloud Shape Generate の滑らかさを比率へ（2026-09-12 13:10）。** Cloud Shape Generate の「つなぎの滑らかさ」を球の半径（サイズ×球の間隔）に対する比率へ変更（既定1.0、範囲0〜3）。実際の値（m）はプロパティに表示し、上限500mは維持。サイズや間隔を変えても球のくびれの埋まり方が保たれる。保存名は `smoothnessRatio`。旧形式の `smoothness`（m）は球の半径で割って比率へ換算して読み込む。 密度は距離場の深さから作るため、重なった球のくびれは滑らかさで埋める必要があり、絶対値60mでは半径180mの球に対して不足していた。Debug / Releaseビルド、テスト成功（比例の検証2件追加）。起動中の通常版と分けて `build/cloud-shape/Release/terrain_graph.exe` へビルドし、既定設定の描画と保存（`smoothnessRatio`）を確認（`data/cloud-shape-generate-qa/ui.png`）。旧形式の換算はコードで確認、実ファイルでは未確認。

**Cloud Shape Generate の詰め方改善（2026-09-12 12:45）。** Cloud Shape Generate の球の詰め方を Houdini に近づけた。土台の格子間隔を半径の1.1倍、乱れの移動を格子間隔の±0.3倍、外縁の縮小を最大15%に抑え、隣接する球が必ず重なるようにした。塔は半径の0.8倍刻みで段ごとに半径と横位置を揺らし、整いすぎた円錐を避ける。二次形状は表面の球だけを親にし、親と重なる距離へ子球を置く。新規ノードは二次形状を既定でオンにする（保存済みの値は維持）。 Debug / Releaseビルド、テスト成功（全球が他の球と重なる検証を3構成で追加）。Releaseで既定のMediocrisとCongestus＋半径ランダム化を描画し、輪郭が連続することを確認（`data/cloud-shape-generate-qa/ui.png` / `congestus-ui.png`）。マウス操作とDebug GPU実行は未確認。

**Cloud Shape Generate（2026-09-12 12:20）。** Cloud Shape Generate (Experimental) を追加。入力なしで単独の積雲を球の集合として生成し、Shape を Cloud Replicate / Cloud Merge / Cloud Noise へ接続できる。雲種（Humilis / Mediocris / Congestus）で土台の厚さと塔の高さ・本数を切り替え、中心XYZ・サイズ（基本半径）・長さ／幅の倍率・球の間隔・乱れ・下側の切り取り・回転・半径のランダム化・二次形状（繰り返し1〜3、押し出し、広がり）・つなぎの滑らかさ・シードを持つ。土台は楕円体内の乱した格子、塔は先端へ細くなる球列、二次形状は上半球方向へ積む子球。Houdini の Cloud Shape Generate を参考にした構成で、Bend と Fuse は未対応。保存識別子は `cloudShapeGenerate`、設定は `proceduralCloud` 節。 ノードごとの生成結果をキャッシュし設定が変わった時だけ再生成。Debug / Releaseビルド、テスト成功（追加9件：生成・切り取り平面・再利用・雲種の高さ差・二次形状・シード・回転・Replicate接続・作業予算）。Releaseで既定のMediocris（28球）と Congestus＋二次形状＋半径ランダム化の描画とプロパティUI、保存・再読み込みを確認（`data/cloud-shape-generate-qa/ui.png` / `congestus-ui.png`、`saved.tgproj`）。塔は円錐状に整いすぎる傾向があり、乱れや二次形状で崩す前提。メニューの直接操作・マウス編集・Debug GPU実行は未確認。

**Cloud Merge の膨張抑制（2026-09-12 11:05）。** log-sum-expのsmooth minimumで近接形状が多いほど輪郭が`k*log(N)`膨らんでいた問題を修正。最も近い2距離の多項式smooth minimumへ置き換え、膨張を最大`k/4`へ固定。BVH除外を`min(d2, d1+k)`の厳密判定に変更し、包囲箱と空白スキップの余白も`k/4`へ縮小。テストに膨張上限の確認を追加。Debug / Releaseビルド（本体exeは起動中のためリンクできず、テストexeのみ更新）、テスト360件成功、AtmosphereCommonを含む7エントリのDXC成功。旧シェーダを`TG_SHADER_DIR`で差し替えて比較し、半径60〜90mの球列＋滑らかさ80mでは旧方式が半径の約3倍に膨らみ、新方式では球列の輪郭を維持（`data/cloud-merge-inflation-qa/chain-before.png` / `chain-after.png`）。サンプルプロジェクトでは雲の画素数の変化0.4%。デバッグレイヤーでのGPU実行は未確認。

**Cloud Layerの新規作成廃止（2026-09-12 10:02）。** 新規追加メニューからCloud Layerを撤去し、既存ノードはCloud Layer (Legacy)と表示する。保存識別子・読み込み・編集・描画・既存ノードのコピーを維持。Cloud Outputの案内をCloud Noise / Cloud Animation中心へ更新。Debug / Releaseビルド、既存テスト成功。保存済み雲層の読み込み、Legacy見出し、プロパティと雲・影をRelease UIで確認（`data/cloud-layer-legacy-qa/ui.png`）。メニューの撤去はコードで確認、メニューの直接操作は未確認。


**サムネイルの全方向アンビエント光（2026-09-12 06:22）。** 既存の2灯と半球光に加えて、無彩色の全方向アンビエント光を強さ0.08で追加。拡散色＋F0へAOを掛けて簡易的な環境反射を補い、金属も含めた暗部を持ち上げる。DXC成功、Releaseで8素材を目視確認（`data/material-lighting-qa/ambient-ui.png`）。C++変更なし。Debug GPU検証は未実施。


**サムネイルの逆光キー（2026-09-12 06:18）。** カメラ正面を0°としてキーライトを方位−120°・仰角27°へ変更。キーの色と強さ4.8は維持。補助光は1.2から2.0へ増光し、正面と右側を明るくした。左斜め後ろから輪郭を照らす。DXC成功、Releaseで8素材のサムネイルを目視確認（`data/material-lighting-qa/strong-fill-ui.png`）。HLSLのみ変更、Debug GPU検証は未実施。


**マテリアルサムネイルの照明（2026-09-11 19:28）。** 参考画像に合わせ、左上の横寄りの暖色キー（方向−0.86,0.45,0.24、RGB1,0.90,0.78、強さ4.8）と右上手前の弱い中性色フィル（方向0.72,0.58,0.38、RGB0.94,0.97,1、強さ1.2）へ変更。半球光を0.012〜0.065に設定し、正面下部に陰を残す。サムネイルの透明背景を維持。変更はMaterialThumbnail.hlslのみで、本体とマテリアルプレビューの照明には影響しない。DXC単体コンパイル成功。Releaseで岩・土・草・雪など8素材のUIを確認（`data/material-lighting-qa/strong-key-ui.png`）。C++変更なし。Debug GPU検証は未実施。


**Cloud Animation の模様変化（2026-09-11 18:10）。** 「模様を変化」（既定オフ）とオン時の「模様の速度比」（既定0.75、0〜1）を追加。オフでは現在の模様を維持し、オンでは移動量との差分を積算してノイズのみを流す。速度比の変更・オンオフで位相を飛ばさない。停止・リセットは形状移動と模様の両方に適用する。既存の相対移動計算とGPUパラメータを使い、形状ベイクの再生成は不要。保存・既存ファイルの既定値に対応。Debug / Releaseビルドとテスト、DXC成功。Release連続画像で模様変化、UIのチェックと速度比、保存値を確認（`data/cloud-animation-noise-qa/`）。マウス操作は未確認。Debug GPU実行は既知の大気初期化停滞のため行わず、描画確認はReleaseを使用した。


**Cloud Animation（2026-09-11 17:53）。** Volumeの後段に接続し、中心X/Z・幅・奥行き・速度・方向で水平循環させるノードを追加。再生／一時停止・開始位置へ戻す・選択時の範囲枠・設定保存に対応。入力の指定範囲を切り出し、端を越えた部分を反対側へ戻す。形状ベイクの範囲は固定し、密度参照座標のみ循環。照明・雲影の範囲を分離し、継ぎ目で空間スキップを制限する。Debug / Releaseビルド・テストと影を含むDXCコンパイル成功。Release連続8画像で境界での分割・反対側への再出現を目視、UIの全設定と範囲枠、保存設定を確認（`data/cloud-animation-qa/`）。マウスによる再生・リセット操作とDebug GPU実行は未確認。リセット・停止はCPUテストで確認。実行ファイルは `build/cloud-buffer/Release/terrain_graph.exe`。


**雲底の厚さ比率（2026-09-11 17:29）。** Cloud Map Generate に「厚さ／横幅の上限」を追加（既定0.5、範囲0.01〜1）。実際の雲底厚さは min(指定厚さ, 水平直径×比率) とし、描画の最小半径に合わせて厚さ2mを下限とする。直径40mでは厚さ20mとなる。土台ごとに中心高度を雲底高度＋実厚さ/2へ調整し、底面を揃える。成長ラインの開始高度と根元球の半径も追従する。孤立点を残す場合も同じ制限を適用。分布ガイドの点と接続線は共通の雲底高度に表示する。項目のない既存データには既定0.5を適用する。Debug / Releaseビルド・テスト成功。直径40mの厚さ20m、指定厚さの維持、底面高度と成長ライン根元の追従、孤立点と最小厚さを確認。設定の保存・再読み込みとRelease UIを確認（`data/cloud-map-qa/thickness-ui.png`）。

**横幅に比例した成長制限（2026-09-11 17:20）。** Cloud Map Generate に「高さ／横幅の上限」を追加。既定0.5、範囲0〜1。ランダムな成長高さを「接続線の長さ×比率」以下に抑える。成長高さの最小値よりこの上限を優先し、0では雲底のみを生成する。比率を変えても散布点・接続線・成長ラインの根元位置は維持する。対象は成長ラインの長さで、雲底の厚さや球の半径を含めた最終輪郭の高さではない。保存対応し、項目のない既存データも既定0.5を適用する。Debug / Releaseビルド・テスト成功。比率0・0.5・1、最小成長高さより優先する上限、上限未満の高さ維持、根元位置の再現性を確認。保存・再読み込みとRelease UIを確認（`data/cloud-map-qa/height-ui.png`）。

**Cloud Map Generate の孤立点除外（2026-09-11 17:01）。** Cloud Map Generate に「孤立点を除外」を追加し、既定でオンにした。他の点と接続しない点の雲底と分布ガイドを除外する。オフにすると従来の孤立点の土台を作り、「孤立点の半径」を編集できる。切り替えても散布位置・接続線・成長ラインは変わらない。設定を保存し、この項目のない既存データでも既定のオンを適用する。Debug / Releaseビルド・テスト成功。孤立点除外の切替と接続形状の維持、既存データへの既定値適用、設定の保存・再読み込みとUI表示を確認（`data/cloud-map-qa/filtered-ui.png`）。

**Cloud Map Generate（2026-09-11 16:47）。** Cloud Map Generate (Experimental) を追加。10km四方・400点・接続距離500m・雲底厚さ200mを既定とし、範囲内の一様ランダム点から近傍接続、扁平な雲底、上向きの球列を生成する。Shape を Cloud Replicate / Cloud Noise へ接続できる。Debug / Releaseビルド・テスト成功。近傍セル検索と全ペア比較の一致、再現性、キャッシュ再利用、雲底のみ、垂直成長、孤立点・0点・作業予算超過、Cloud Replicate接続を確認。10km四方・400点から576接続線・366成長ラインを生成し、Releaseの描画・UI・保存再読み込みを確認した。実行ファイルは `build/cloud-buffer/Release/terrain_graph.exe`、サンプルは `data/cloud-map-qa/saved.tgproj`。

**Cloud Merge の可変入力（2026-09-11 16:10）。** Cloud Merge の入力を可変長に変更。新規作成時は Shape 1 のみを表示し、接続すると末尾に次の空き入力を1つ追加する。接続削除や入力元ノード削除時は空きを1つに整理する。接続済みピンのIDと相対順序を維持し、表示名は Shape 1、Shape 2…と振り直す。保存・読み込み・コピー＆ペーストに対応し、旧A/B形式も読み込める。 Debug / Releaseビルド・テスト成功。8入力の追加・削除・置換・復元とID維持を検証し、5接続＋空き1入力の保存・再読み込みとUI画像を確認（`data/cloud-merge-inputs-qa/saved-ui.png`）。

**雲ノード名の英語化（2026-09-11 15:38）。** 雲系ノードの表示名を英語へ統一。Cloud Layer / Cloud Line / Cloud Spheres / Cloud Ellipsoid / Cloud Merge / Cloud Transform / Cloud Replicate / Cloud Noise / Cloud Output とする。実験用ノードは (Experimental)、旧雲塊は Cloud (Legacy) と表示。追加メニュー・ノード見出し・接続先の案内で同じ名前を使い、パラメータ名と説明文は日本語を維持する。保存形式の識別子は変更しない。Debug / Releaseビルドと既存プロジェクトのUI表示を確認。

**雲塊ノードの新規追加を廃止（2026-09-11 15:30）。** 雲塊ノードを新規追加メニューから撤去した。新規の雲は基本形状・雲ノイズ、または雲層で作成する。保存済みプロジェクトの読み込み・編集・描画は互換性のため維持し、既存ノードは「雲塊（旧形式）」と表示する。Debug / Releaseビルド・既存テスト成功。雲出力の説明とRelease UI画像を確認。

**雲トランスフォームと移動ギズモ（2026-09-11 15:25）。** 「雲トランスフォーム（実験）」を追加。Shape → Shape の間に挟み、入力形状全体をX・Y・Zへ移動する。今回は移動のみ（回転・拡縮は未対応）。移動量は各軸±10,000 m、既定0。選択すると形状の包囲箱中心に軸ギズモを表示し、左ドラッグで移動、Escでドラッグ開始時へ戻す。Altは視点操作を優先。視線と重なる軸は非表示になり、数値入力または視点回転で操作する。 Debug / Releaseビルド・テスト成功。連結・再マージと入力処理、保存・再読み込み、ReleaseのUI画像を確認。Windows操作接続が利用できず、実マウスでのドラッグは未確認。更新版は `build/cloud-buffer/Release/terrain_graph.exe`。

**複製球の中心を元形状に拘束（2026-09-11 15:11）。** 雲形状複製は、位置のばらつき適用後も子球の中心を親の球・楕円体の表面または内側に保つ。外側へ出た中心だけを親中心からの方向に沿って表面へ戻し、内側の中心は維持する。個数指定・表面密度・体積密度の全方式に適用。既存データも外側へずれていた球の配置は変わる。元形状を残さない場合、子球同士の接続までは保証しない。 Debug / Releaseビルド・テスト成功。3,964個のRelease描画を目視確認。更新版は `build/cloud-buffer/Release/terrain_graph.exe`。

**雲形状の256個上限を撤去。** 可変長GPUバッファと編集時更新に移行済み。ノード単位の形状データ32 MiBの作業予算を設定。4万個のRelease描画と1,024個の保存・再読み込みを確認済み。

**雲形状複製の配置密度と平らな雲底を追加（2026-09-11 14:39）。** 表面密度（個/km²）・体積密度（個/km³）から球数を決定し、旧データは個数指定を維持。雲ノイズで雲底の高さとぼかし幅を指定し、密度フィールドを切り取る。雲底のみの編集では形状ベイク不要。Debug / Releaseビルド・テスト・DXC・Release描画とUI・保存再読み込みを確認。旧個数指定シーンと保存往復は全画素一致。Debug GPU実行は未確認。更新版は `build/cloud-density/Release/terrain_graph.exe`、サンプルは `data/cloud-density-qa/saved.tgproj`。詳細は [手続き雲](../design/procedural-clouds.md)。

**手続き雲の自動3Dベイクを追加（2026-09-11 14:20）。** 球の合成形状を格子へ保存し、ノイズは描画時に適用。形状と包囲箱の変更時のみ再ベイク。最大54 MiB、各軸8〜512点を配置の縦横比に合わせる。91形状の120フレーム平均は20.619 → 2.386 ms/frame。Debug / Releaseビルド・テスト・DXC・91/104/256形状のRelease描画、空白スキップの画像一致を確認。格子補間による輪郭の近似差はある。Debug GPU検証は環境生成で未完了。更新版は `build/cloud-bake/Release/terrain_graph.exe`。詳細は [手続き雲](../design/procedural-clouds.md)。

**雲形状複製とBVHを追加（2026-09-11 13:30）。** 元形状の表面に小球を追加し、個数・倍率・ばらつき・シード・元形状保持・接合を設定。17形状以上で遠方群を除外、256個上限は維持。Debug / Releaseビルド・テスト・DXC・Release描画とUI・保存再読み込みを確認。91形状の確認シーンは31.188 → 20.470 ms/frame、BVH有無で画像一致。Debug GPU実行は未確認。更新版は `build/cloud-replicate/Release/terrain_graph.exe`、サンプルは `data/cloud-replicate-qa/saved.tgproj`。詳細は [手続き雲](../design/procedural-clouds.md)。

**手続き雲の上限を256個へ拡張（2026-09-11 13:11）。** 球配置単体とマージ後の合計を32→256個へ。Debug / Releaseビルド・テスト・DXC・256形状のRelease描画とUI・保存再読み込みを確認。既存7形状の画像は全画素一致。Debug GPU実行は未確認。空間分割・複製ノードは未実装。更新版は `build/cloud-limit/Release/terrain_graph.exe`、検証用データは `data/cloud-limit-qa/`。詳細は [手続き雲](../design/procedural-clouds.md)。

**実験用「雲ノイズ」に種類の選択を追加（2026-09-11 12:28）。** Perlin（従来）/ Perlin fBM / Perlin-Worleyの3種類。省略時の互換性・保存対応。Debug / Releaseビルド・テスト・DXC・Releaseの3種類の描画・UI・保存再読み込みを確認し、従来設定は全画素一致。Debug GPU実行は未確認。起動中の通常版を保持し、更新版は `build/cloud-opt/Release/terrain_graph.exe` に配置。詳細は [手続き雲](../design/procedural-clouds.md)。

**手続き雲のマージ最適化と配置ガイドを追加（2026-09-11 11:44）。** 包囲範囲の縮小、空白スキップ、smooth minimumのlog削減。同一シーンの240フレーム平均25.070 → 4.215 ms。選択中のライン・球・楕円体・マージをワイヤー表示（直接ドラッグ未対応）。Debug / Releaseビルド・テスト・DXC・Release描画とUIを確認。空白スキップの有無で画像一致。Debug GPU実行検証は未完了。実行ファイルは `build/bin/Release/terrain_graph.exe`。詳細は [手続き雲](../design/procedural-clouds.md)。

**手続き雲の実験ノードを追加（2026-09-11 11:24）。** 雲ライン・球配置・楕円体・形状マージ・雲ノイズで一つの密度フィールドを構築。最大32個、保存対応。Debug / Release・テスト・DXC・Release描画・保存再読み込み・UIを確認。既存雲の画像は画素一致。Debug GPU検証は環境生成で未完了。サンプルは `data/procedural-cloud-qa/saved.tgproj`、実行ファイルは `build/bin/Release/terrain_graph.exe`。仕様と制限は [手続き雲](../design/procedural-clouds.md)。


**雲なしのゴッドレイと地形の遮蔽に対応（2026-09-11 10:42）。** 雲なしでも空気を積分し、既存シャドウマップによる地形の遮蔽を追加。影の有効設定に連動。雲ありの雲底での分離は維持。Debug / Release ビルド、既存テスト、DXC、Release の雲なし地形で有効・無効・影なしの比較とUIを確認。Debug GPU検証は前回同様に環境生成で進まず未完了。画像は `data/godray-terrain-qa/`、実行ファイルは `build/bin/Release/terrain_graph.exe`。


**ゴッドレイを追加（2026-09-11 10:09）。** プレビュー設定で有効・濃さ・表示距離を編集・保存可能。大気散乱スカイの雲底より下で雲の影を使った単散乱を描く。既定はオフ。Debug / Release ビルド、既存テスト、DXC、Release のオン・オフ画像・保存再読み込み・追加UIの目視を確認。Debug GPU検証は大気環境生成で数分進まず打ち切り、未完了。地形の空中影は未対応。実行ファイルは `build/bin/Release/terrain_graph.exe`、画像は `data/godray-qa/`。詳細は [雲の仕様](../design/volumetric-clouds.md#ゴッドレイ)。

**雲層のセル数とプレビュー品質を設定可能に（2026-09-11 09:04）。** 雲層に繰り返しセル数1〜32（既定10）、プレビュー設定に「ボリューム雲」を追加。半／全解像度・32／64／128サンプル・キャッシュ／直接計算を保存可能。Debug / Releaseビルド・テスト・DXC・Release描画・保存再読み込みを確認。10セルは変更前の画像と一致。UI全体は撮影済み、追加項目の直接操作とDebug GPU実行は未確認。詳細は [雲の仕様](../design/volumetric-clouds.md)。ビルドは `build/cloud-noise/Release/terrain_graph.exe`。

**雲のノイズ選択を追加（2026-09-11 08:19）。** 雲塊・雲層と旧形式の大気設定で Perlin fBM / Perlin-Worley を選択可能。旧設定の見た目を維持し、保存に対応。Debug / Release ビルド・グラフテスト・DXC 12 エントリ・Release 描画・保存再読み込みを確認。UI 撮影済みだが選択欄がスクロール範囲外で、直接操作は Computer Use のアプリ承認が得られず未確認。Debug GPU 検証は起動処理に時間がかかり未完了。詳細は [雲の仕様](../design/volumetric-clouds.md)。確認用ビルドは `build/cloud-noise/Release/terrain_graph.exe`。

**Meandering Rivers を追加（2026-09-11 06:31）。** 地形と Path を入力に、GPU で蛇行・流域整形・河床掘削を行う。
Result と River マスクに対応。独立した開いた Path が対象で、蛇行後の Path 出力・三日月湖・履歴は未対応。
Debug / Release、テスト、DXC、GPU 検証、UI・描画、保存再読み込み、2048² 書き出しを確認。
仕様は [Meandering Rivers](../design/meandering-rivers.md)。更新版は `build/meandering/Release/terrain_graph.exe`。

**Mask Flowline を追加（2026-09-10 22:12）。** 斜面に沿う流跡をマスクとして出力。
Source / Outflow、密度・長さ・摩擦・傾斜制限に対応し、地形は変更しない。
Debug / Release、グラフテスト、DXC、Debug GPU 検証、描画・UI、保存・再読み込みを確認。
仕様と制限は [Mask Flowline](../design/mask-flowline.md)。更新版は `build/flowline/Release/terrain_graph.exe`。

**Lake ノードを追加（2026-09-10 17:46）。** 湖の水移動・水面平坦化・水位延長を実装。
水量・給水マスク・流出を調整し、湖の範囲・水深・水位を独立して出力する。
Debug / Release、グラフテスト、DXC、Debug GPU 検証と描画・UI を確認。
更新版は `build/lake/Release/terrain_graph.exe`。仕様と制限は [Lake](../design/lake.md)。

**ボリューム雲の仕様と方向性を整理（2026-09-10 15:15）。** [仕様書](../design/volumetric-clouds.md) に現行の形状・照明・動き・キャッシュ・性能と、懸念点・未検証事項・今後の候補を集約。実装変更はなし。

**雲の描画を軽量化（2026-09-10 12:24）。** セル形状の事前計算と、深度を確認する半解像度合成を追加。
同じ検証シーンの GPU 処理表示は 3.94 → 1.39 ms。細部は少し柔らかくなる。
Debug / Release ビルド、対象 HLSL の DXC コンパイル、既存テスト、地形との交差を含む描画を確認。
Debug の GPU ベース検証は起動が約 5 分で完了せず打ち切ったため、実行確認は未完了。描画の目視確認は Release。
更新版は `build/cloud-performance/Release/terrain_graph.exe`。詳細は [雲ノード](../design/cloud-nodes.md)。

**統計に GPU 処理時間を追加（2026-09-10 12:04）。** GPU タイムスタンプでフレーム描画の実行時間を計測し、「表示 → 統計」に ms 表示。VSync 等の待機は除外。別キューの評価・CPU 処理は対象外。

**雲層の輪郭と塊のばらつきを改善（2026-09-10 11:48）。** 大小・縦横比・向き・高さの独立変化、膨らみの合成、大きな輪郭の変形を追加。既存の雲層にも適用。詳細は [雲ノード](../design/cloud-nodes.md)。

**雲の Ambient Light を追加（2026-09-10 11:41）。** 雲だけの天空照明を 0〜5 で調整。既定 1 は現在の見た目を維持。Indirect Light の直下に配置し、保存・読み込みに対応。詳細は [大気散乱スカイ](../design/atmospheric-sky.md)。

**雲の Indirect Light を追加（2026-09-10 11:32）。** 雲塊・雲層と従来の雲の太陽光の多重散乱を 0〜5 で調整。既定 1 は従来の明るさ。保存・読み込み対応。詳細は [大気散乱スカイ](../design/atmospheric-sky.md)。

**雲底の平らさをパラメータ化（2026-09-10 11:03）。** 雲塊・雲層の丸い底から平らな底まで 0〜1 で調整。
既定 1 は従来形状を維持。Debug / Release、DXC、既存テスト、描画・UI・保存を確認。
更新版は `build/cloud-flatness/Release/terrain_graph.exe`。

**雲層の速度比を有効化（2026-09-10 10:50）。** 範囲内の移流でも塊と表面の速度を分離。
雲塊・雲層の配置と寸法の項目順も統一。Debug / Release と UI を確認。

**雲層を塊の集合へ変更（2026-09-10 10:32）。** 密度のある塊を並べ、表面をノイズで削る方式。
雲量とマスクは塊の広がりを制御する。詳細は [雲ノード](../design/cloud-nodes.md)。

**雲の太陽光の多重散乱を調整（2026-09-10 09:53）。** 順光上面の灰色化を緩和。
寄与と消散の係数を分離し、雲底と逆光の陰影を残す。詳細は [大気散乱スカイ](../design/atmospheric-sky.md)。

**スカイライト強度を雲へ共通適用（2026-09-10 09:29）。** 雲の天空照明を地形と同じ倍率で調整。
太陽光と密度は独立し、環境マップにも反映する。

**アセットの帯を統合（2026-09-10 09:20）。** 下部のテクスチャ・マテリアル・天球を同一のタブ列へ変更。
旧配置は初回起動時に再構成する。Debug / Release ビルドと旧 ini からの `--screenshot-ui` を確認。
画像は `data/asset-tabs-qa/ui.png`。更新した Release は `build/asset-tabs/Release/`。

**平らな雲底を追加（2026-09-10 09:03）。** 雲塊・雲層で底の高さをおおむねそろえ、浅い起伏と柔らかな下端を残す。
新規ノードは有効、既存ファイルは従来形状を維持。詳細は [雲ノード](../design/cloud-nodes.md)。

**雲層の照明・影を高速化（2026-09-10）。** 1 MiB の光学的厚さキャッシュを共有し、多重レイマーチを削減。
12 km の比較計測で停止中 24.4 → 2.9 ms、再生中 24.2 → 3.1 ms。照明・影は補間による近似。
Debug / Release と描画を検証。詳細は [雲ノード](../design/cloud-nodes.md)。

**分布マスクを入力できる雲層を追加（2026-09-10）。** 12 km を既定に最大 20 km の範囲を指定し、高度・厚さ・雲量を編集する。
512×512 の分布をキャッシュし、動きの更新では再生成しない。広い濃雲の描画負荷と複数 Volume の合成は今後の課題。

**雲の移動と形の変化に対応（2026-09-10）。** 「流れながら変化」で範囲とノイズを異なる速度で動かす。
「模様の速度比」で変化の速さを調整可能。再生中の比率変更でも位相を維持する。
追加サンプル・ノイズ再生成なし。雲編集は地形再評価から分離し、再生中の環境光・反射は固定する。
詳細は [雲ノード](../design/cloud-nodes.md)。

**雲ノードの第1段階を追加（2026-09-10）。** 「雲塊 → 雲出力」で局所的な雲を作成。
位置・寸法・密度・輪郭を編集し、Volume 型で地形の出力と分離する。
旧プロジェクトの雲は維持。Debug / Release ビルド・グラフテスト・UI と山腹の画像・保存往復を確認。
詳細と制限は [雲ノード](../design/cloud-nodes.md)。

**山岳地形向けの雲配置を追加（2026-09-10）。** 雲底・厚さ・模様の最小値を拡張し、既定寸法を縮小。
「地形に合わせる」で地形寸法に応じた低い雲層と、四隅より少し広い範囲を設定できる。既存の保存値は保持。


**下半球の表現切替を追加（2026-09-09）。** 「空の延長」で初期の青空の折り返しを選択可能。
背景・環境光・反射・雲照明へ共通適用。既定と未指定ファイルは「地面反射」を維持。

**地形の間接光を改善（2026-09-09）。** 大気の区間積分と地面反射を修正。
大気散乱モードに「スカイライト強度」を追加し、既定 1 の計算から環境光のみを調整できる。
ビルド・数値テスト・空木岳の画像比較・保存・既存 IBL の画素一致を確認。局所 GI は未対応。
遠景の地面反射に原点 1 点の雲影を適用していた問題を修正し、雲移流による下半球全体の明滅を除去。

**雲の有限範囲と風アニメーションを追加（2026-09-09）。** terrain-editor の雲形状・範囲に寄せ、
自己遮蔽と雲影の光路を統一。アニメーションの環境光・反射は最大 1 Hz 更新。
雲の多重散乱は 4 オクターブ、天空光は上下半球平均で近似。後方散乱と密度正規化を追加し、
反太陽方向の暗化と雲影を改善。風速の上限は 1000 m/s。

**大気散乱スカイと雲を追加（2026-09-09）。** ライティングのモード切替で有効にする。
従来の天球・ライトは独立して保持し、旧プロジェクトは従来モードで開く。
太陽・環境光・反射・雲影が連動する。詳細は [大気散乱スカイ](../design/atmospheric-sky.md)。

**Snow Cover を追加（2026-09-09）。** 旧 Snow とは独立した
厚い積雪・薄雪・降雪分布と薄雪の移流を GPU に実装。
Result / Cover / Depth / Flows を出力。仕様と原典との差は [Snow Cover](../reference/snow-cover.md)。

**Fluvial Erosion / Flatten Borders を追加（2026-09-09）。** GPU に実装。多段解像度の粒子侵食、侵食・硬度マスク、侵食量・堆積量・Age 出力と、
外周を指定標高へならす前処理に対応。粒子の変更量は集計してから地形へ反映する。
使い方は [reference/nodes.md](../reference/nodes.md) を参照。

**Multi-Scale Erosion の仕上げ工程を追加（2026-09-09）。** 稜線・山頂の高さ復元と、
広い幅から狭い幅へ掘る排水路補正を追加。個別の無効化、保存、プレビュー、書き出し、
Path の経路探索に対応。GPU の読み戻しをフェンスで待ち、CPU 補正後の結果を再利用する。

**Multi-Scale Erosion の既定値を再調整（2026-09-09）。** 集水上限とセル面積の不整合を直し、
128² → 1024² で谷筋が育つ深さ・反復数へ変更。同じ入力の侵食前後で目視確認した。

**Multi-Scale Erosion の侵食本体を追加（2026-09-09）。** SIGGRAPH 2024 の論文から
GPU 実装した。多段解像度の河川侵食 → 斜面安定化 → 堆積。Base / Mask → Result。
保存・読み込み・プロパティに対応。高さ復元と多段 breaching は上記の追加で対応済み。
詳細は [reference/multi-scale-erosion.md](../reference/multi-scale-erosion.md)。

**見つからないテクスチャは「リンク切れ」として一覧に残す（2026-09-06）。**
プロジェクトを開いて画像が読めなくても項目を捨てず、パスと名前だけ保って
マテリアル / ノードの参照をそのまま繋いでおく（`LibraryTexture::missing`）。
一覧では警告色のタイル、マテリアルのサムネイルには右下の目印。繋ぎ直しは
テクスチャ一覧の右クリック（ファイル指定 / 元の場所から / フォルダ指定でまとめて）。
ID を保ったまま中身が入るので、合成側は SRV インデックスをハッシュに混ぜて焼き直す。

**ハイト加工ノードまたは Path の Base を外すと、高さ 0 の平面へ戻る。** Blur /
Sediment / Crumbling / Snow / River / Droplet だけが残るチェーンは加工を評価せず、
中立平面へ置き換える。Path も Output 側の別チェーンへフォールバックしない。
Mask Fluvial / Mask Height / Mask Slope / Mask Curvature のプレビューも、Base 未接続なら
中立平面を使う。評価器へ書き込みの無い列を渡さないため、以前の GPU テクスチャも残らない。

**直していない既知の課題は [plan.md の「見つけている課題（未着手）」](plan.md#見つけている課題未着手)
にまとめてある**（`起伏の強さ` と法線マップ）。

**プレビューの評価は非同期になった（2026-09-04）。** 専用のコンピュートキューで走り、
描画は前回の結果を読み続ける。合成の Height は R32 になり、解析グリッドへの
落とし込みはセルの平均になった（合成後の Height から作る法線の階段と、
堆積 / 積雪 / 川筋のマスクに乗る材質の凹凸のエイリアスを直した）。

**マスクはノード単位の評価（DAG + キャッシュ）になった。合成はまだ線形。**
マスクのノードは `compositor::MaskProgram`（op の列）へ落ち、評価器が
op ごとに 1 枚のテクスチャへ焼く。合流も使い回しもでき、入力ハッシュが
同じなら焼き直さない。次はマテリアル側（レイヤー列）のノード化。

**レイヤー廃止（G2 前半）完了。合成の入口はノードグラフだけになった。**
レイヤーパネルとレイヤースタックは撤去し、アンドゥ（Ctrl+Z）はグラフ編集
（ノード / リンク / 設定 / 位置）とマテリアルを対象にした。
ファイル形式は版 4（`layers[]` 廃止。旧ファイルは同じ見た目のまま
グラフへ移行して読む）。設計は [design/node-graph.md](../design/node-graph.md)。
次は G2 の残り（コピー / ペースト、マスク生成のノード化）。

---

以下は material-mixer 時代の記録（フォーク時点の到達点）。

**M6（レイヤーの種類）完了。**
レイヤーがサーフェス / シェイプ / 水面の 3 種類になり、高さの合成規則が
種類ごとに分かれた。シェイプは加算なので下のレイヤーの細部を保ったまま
地形スケールの形を作れ、水面は水位を動かしても地形が変形しない。
ファイル形式は版 3（`kind` 追加）。次は M5d（配布形態）か M7（地形）。

**M5c（フル解像度エクスポート）完了。**
合成結果を画像として書き出せるようになり、**書き出しだけ解像度を上げられる**。
書き出し専用の評価器を指定解像度で作ってタイル評価するので、
プレビューの合成解像度には触らない。次は M5d（配布形態）か M6（レイヤーの種類）か
M7（地形）。

**M5b-2（天球アセット）完了。**
環境が「素材と並ぶアセット」になり、手続き的な空と HDRI を名前付きで何枚でも持って
切り替えられる。**空の輝度（HDRI の較正）と環境光の強さは天球ごと**に持つので、
差し替えても前のファイル用の値が残らない。次は M5c（フル解像度エクスポート）。

**M5b（テクスチャ一覧とファイル形式）完了。**
素材が「テクスチャ → マテリアル → レイヤー」の順に積み上がる形になり、
それぞれに一覧の置き場ができた。作った状態はプロジェクト (`.mmproj`) に保存でき、
マテリアルは単体ファイル (`.mmmat`) として持ち出せる。
形式は [reference/file-format.md](../reference/file-format.md) にまとめた。
次は M5c（フル解像度エクスポート）。

**M5a（マテリアルライブラリ）完了。**
マップ一式に名前を付けた「マテリアル」を持てるようになり、レイヤーはそれを 1 つ参照する。
サムネイル付きの一覧から選べ、テクスチャはファイル選択ダイアログで読み込む。
Megascans の ORD（チャンネルパック）と EXR にも対応した。

**M4（マスク生成）完了。**
マスクの出どころが「定数 / ノイズ / テクスチャ / 中間結果 / ペイント」の 5 系統そろった。
下地の高さ・傾斜・曲率・窪みからマスクを自動生成でき（M4a）、
さらにビューポート上でブラシを引いて直接描ける（M4b）。次は M5（入出力）。

UI はグレー基調に整理し、ルールを [design/design-guide.md](../design/design-guide.md) に置いた。

## 完了済み

- 2026-09-05 01:00 — **Scatter ノード**（terrain-editor からの移植）。
  - `shaders/CompositeScatter.hlsl`: **1 スレッド 1 テクセル**。地形を `間隔`（m）で
    区切った格子の各マスへ 1 個ずつ形を置き、周りのマスを探索して**一番強い形**を採る
    （足し合わせない）。崩落（1 スレッド 1 粒子）とは逆の作り。
  - 形と個体ごとの乱数は R32_UINT へパック（16bit / 16bit）、高さの差分は R32_FLOAT。
    **Height は読みと書きで状態を分ける**ので、足し戻しは `CsResolve` で行う。
  - ハッシュと配置の式は terrain-editor と同じ（同じシードなら同じ分布）。
    m → 散布セルの換算も同じにしてある。
  - `Mask` 入力（配置の範囲）は**個体の中心 1 点**で読む。テクセルごとに読むと
    マスクの縁で個体が切れる。
  - 検証: `data/scatter-test.tgproj`（sample の Output 直前へ挟む）で地形に盛れること、
    `data/scatter-mask-test.tgproj`（高さ 0 + Mask を Surface のマスクへ）で分布だけを
    使えることを `--screenshot-ui` で確認。DXC で 3 エントリを単体コンパイル。

- 2026-09-09 02:00 — **Droplet Erosion の Mask 入力**（効かせる範囲）。
  - `kDropletPins` に Mask を足し、`ApplyDroplet` へ焼いたマスクの SRV を渡す
    （他の加工ノードと同じ `inputMaskIndex` の経路）。`CsResolve` で差分にマスクを掛けるだけで、
    `CsTrace` の始点は変えない。`DropletConstants` に `indices6` を足した（C++ / HLSL 両方）。
  - 検証: `data/droplet-mask-test.tgproj`（droplet-test に Mask Noise を繋いだ）で
    `--screenshot`。マスクの外で谷が消えるのを droplet-test と見比べて確認。
    DXC で CsTrace / CsResolve / CsMask を単体コンパイル。デバッグレイヤーの警告なし。

- 2026-09-04 17:30 — **Droplet Erosion ノード**（terrain-editor の GPU 版の移植）。
  - `shaders/CompositeDroplet.hlsl`: スナップショット方式（凍らせた地形に全水滴 → 固定小数点の
    InterlockedAdd で差分 → 飽和つきで足す）を 30 反復。マルチグリッド（64² から倍々）。
    作業ハイトは m 単位、差分 / 流量 / 堆積は R32_SINT。
  - 解析グリッド方式（`DropletResources`、既定 1024²）。差分を合成の Height に足し戻す。
    Flow / Deposit は `MaskOpKind::Droplet` で、レイヤーの直後に焼く。
  - 検証: `data/droplet-test.tgproj`（path-test の Heightmap と Blur の間に差し込んだ）で
    `--screenshot`。尾根が締まり谷筋が刻まれる。Flow を Surface の Mask に繋いで谷筋に
    素材が乗ることも確認。DXC で全エントリを単体コンパイル。
  - 注意: マスク op の「どのレイヤーの後で焼くか」の種類の列挙（`MaterialEvaluator::Evaluate`）
    に足し忘れると、レイヤーより前に焼いて評価が完了せず、表示が UAV 状態の Height を読む
    検証エラーになる（踏んだ）。

- 2026-09-04 14:30 — **パスの経路探索**（鎖ごとに `道路` / `流れ`）。
  - `graph/PathRoute.h`: 格子（512²）の A*。36 方向、曲がりのペナルティ、Douglas–Peucker。
    コストはペナルティ方式（道路: 許容勾配の超過^2、流れ: 上り勾配^2 + 相対高さ）。
  - **内部点はエッジに持って保存する**（「高さは保存しない」原則の例外。地形は評価しないと
    分からず、上流に勝手に追従させない方針のため）。古さは計算時の両端の位置で判定。
  - 地形は **Base に繋いだチェーンを専用の同期評価器で 512² に焼く**
    （`BakePathRouteTerrain`、フレームの外）。プレビューの CPU ハイトは使わない。
    ハッシュ（`HashStackHeightState`）が同じなら焼かない。
  - 再計算は編集操作（両端が動いた / 設定変更）とボタンだけ。地形の変更では動かない。
    離した時点の計算し直しはドラッグと同じアンドゥの段（`m_documentJoinsEdit`）。
  - 検証: 純粋関数はスクラッチの確認プログラムで（一様斜面で 10% → つづら折れ 713 m、
    5% → 1291 m の大回り、谷では谷底へ）。GPU 側（焼く → 計算 → 保存）は一時パッチで
    `--project` / `--save-project` を通し、保存した JSON に内部点が入ることを確認。
    **ビューポートでの対話操作（ドラッグ → 再計算、ボタン）は未検証。**
  - 既知の注意: 曲がりのペナルティは前の 1 歩だけを見る近似で、つづら折れの脚が短め。
    許容勾配は少し超えることがある（ペナルティであって制約ではない）。Debug ビルドでは
    1 本あたり数百 ms かかることがある。

- 2026-09-04 03:30 — **Path / Mask Path ノードを追加した**（ビューポートでのパス編集）。
  - **データは 2D。** 点は地形平面の正規化 UV と幅 / フェザー / 強さ / 高さのずれ、
    エッジは from → to の向き付き（`graph/Path.h`）。高さは持たず、読む側が入力の
    地形から導く。設計の議論の結論は「道路・川・氷河は地形の上に乗るもので、高さは
    地形が決める。3D で保存すると上流を触った瞬間に古くなる」。
  - **編集操作**は「クリックは伸ばす、既存のものをクリックすれば選ぶ、ドラッグして
    重ねれば繋がる」。エッジのクリックは点の挿入、右クリックのメニューで分離 / 削除 /
    反転 / 挿入 / 切り離し、Enter / Esc で線を区切る、Delete で点を消す（鎖の途中なら両隣を繋ぎ直す）、Shift で
    吸着なし。選択の対象は点だけ。詳細は nodes.md の Path の表。
  - **CPU 側のハイト。** 評価器が評価の末尾で Height を 512² へ縮小して読み戻す
    （`MaterialEvaluator::Heightfield()`）。クリック位置の投影はこれへのレイマーチ。
    ペイントの UV バッファは素材のタイル UV なので使えなかった。
  - **Mask Path** は線分 256 本ずつを定数バッファで流す専用シェーダ
    （`CompositeMaskPath.hlsl`）。マスクの op として既存の仕組み（ハッシュキャッシュ、
    Mask Blend 越しの利用）に乗る。プレビューは地形の上に貼る。
  - 保存形式: ノードの `path` / `maskPath`（file-format.md）。版は上げない。
  - 検証: sample に Path（折れ線 + 支流 + 孤立点）→ Mask Path → 赤い Surface を足した
    `data/path-test.tgproj` を `--screenshot` で撮り、帯が折れ線に沿い、合流と孤立点の
    円が出ることを目視。Path ノードを選択した状態の `--screenshot-ui`
    （一時的な環境変数で選択させた。外した）で、点・線・矢印が地形に沿い、赤い帯と
    一致することを目視。保存 → 読み込みの往復で点とエッジが一致（float の丸めのみ）。
  - 2026-09-04 04:40: 操作を「クリックは選ぶ、**Ctrl を押している間だけ伸ばす**」へ変えた。
    仮のエッジが常に出ていると急かされる感じがするため。「末尾」の状態と Enter は
    廃止し、伸ばす起点は選択した点にした。Ctrl + 点 / エッジのクリックで既存のものへ
    繋げる。操作の案内はビューポートの右下に小さな表で出す。線とピンは水色。
    05:00: エッジも選べるようにし、点の挿入を Ctrl + エッジのクリックへ移した
    （ふつうのクリックはデータを変えない、という規則に揃える）。
    05:40: **鎖と曲線**。鎖（分岐から分岐まで）を導出してエッジのクリックで選び
    （エッジ 1 本の選択は廃止。曲線も向きも鎖の性質なので）、
    曲線の種類（直線 / 2 次ベジェ / 3 次 B スプライン）と丸めをエッジへ書く。
    曲線は折れ線をガイドにして内側に描く（Catmull-Rom のように点を貫かない）。
    表示と Mask Path は同じ標本（区間ごとに 12 分割）を使う。
    検証: path-test の本流の鎖を 2 次、別に置いた 4 点の鎖を 3 次にして撮り、
    折れ線の内側を通る滑らかな帯と本線が出ることを目視。
    06:50: **クロソイド**を足した。角ごとに緩和曲線 → 円弧 → 緩和曲線で、
    `クロソイド比` が配分。クロソイドは曲率の数値積分で点列にする（級数だと
    接線角が大きいときに精度が落ちる）。path-test の 3 次の鎖をクロソイドに替えて
    撮り、角が丸く入って直線に戻ることを目視。
    07:20: 曲線の鎖のガイド（エッジ）は地形に沿わせず 3D の直線で描くようにした
    （結果ではなく制御の骨組みなので。直線の鎖はそれ自体が結果なので地形に沿う）。
  - **未確認: 対話中の操作感**（クリック / ドラッグ / 吸着 / 右クリックのメニュー）。
    ヘッドレスでは入力を再現できないので、次に手で触るときに見る。
    深度テストをしていないので、丘の向こう側の線も見える。

- 2026-09-04 02:10 — **合成 Height を R32 にし、解析グリッドへの落とし込みをセルの平均にし、
  プレビューの評価を非同期にした**（plan.md の「見つけている課題」2 件 + G3 の非同期化）。
  - **Height `R16_FLOAT` → `R32_FLOAT`**（`kHeightFormat`）。マスクの op の結果と河川の
    水面の被覆 / 水深は被覆率なので `kMaskFormat = R16_FLOAT` のまま。読む側のシェーダは
    `Texture2D<float>` なので変更なし。EXR の書き出しは half → float の変換を外して
    そのまま写す。河川の `CsWaterNormal` は残した（平らな水面高から作るほうが素直）。
  - **`DownsampleHeight`（`CompositeCommon.hlsli`）**。解析グリッドの 1 セルが覆う矩形の
    平均を取る。`GetDimensions` で元の解像度を引くので定数は増えない。堆積 / 積雪 /
    川筋 / 河川の setup をすべてこれに替えた（間引きは堆積だけの問題ではない）。
    グリッドが 64 のときは 1 セル 1024 タップになるが、総読み取り量は合成 1 枚ぶんで変わらない。
  - **非同期評価**。`rhi::ComputeQueue`（キュー + アロケータ + リスト + フェンス + 定数用の
    線形バッファ）を足し、`MaterialEvaluator` が出力を表裏 2 組持つ。`EvaluateIfDirty` を
    `Update` に置き換え、毎フレーム「終わった評価の回収（表裏の入れ替え）→ 変更があれば
    投入」を回す。詳細は [design/compositing.md の「評価の非同期化」](../design/compositing.md)。
  - **踏んだ制約 3 つ。** (1) コンピュートキューでは `PIXEL_SHADER_RESOURCE` を含む
    遷移が記録できないので、`Evaluate` の末尾は NON_PIXEL まで、描画用の遷移と裏側を
    UAV へ戻す遷移はフレームのリストで行う。(2) フレームのアップロードリングは
    フレームの完了で巻き戻るので、評価器の定数は `AllocateConstants` 経由で
    キュー自前のバッファから取る（同期評価 / 書き出しのときはリング）。
    (3) `DeferRelease` がフレームのフェンスしか見ないと、評価が読んでいる素材を
    消せてしまう。`Device::SetAuxiliaryFence` で完了条件を足し、`WaitForGpu` も
    それを待つようにした（PSO の作り直しやリサイズの手順は変えていない）。
  - **見つけて直したバグ**: 堆積 / 積雪 / 崩落を Mask だけ繋いだ（`maskOnly`）とき、
    setup が読むために SRV へ遷移させた Height を UAV へ戻さずに次のレイヤーへ渡していた。
    sample で毎回出ていた GPU ベースバリデーションの `MaterialHeight` の
    「Incompatible texture barrier layout」はこれだった（直後の合成パスが SRV 状態の
    Height へ UAV で書いていた）。残る検証エラーは TexturePreview / MaterialThumbnail の
    既知の 2 件だけ。
  - 検証: `data/sample.tgproj` と `data/river-test.tgproj` を `--screenshot` /
    `--screenshot-ui` で撮って目視。非同期経路は、一時的にスタックを数フレームごとに
    汚すテストコードを入れて 3 回の投入 / 回収を通し、**同期評価のスクリーンショットと
    画素単位で一致**することを確認した（テストコードは外した）。
    DXC で触ったエントリ 7 本の単体コンパイルも通した。
  - 未確認: 対話中の体感（重い加工を動かしながら UI が動くか）、評価中に素材を
    削除 / 読み込みしたときの補助フェンスの効き。ヘッドレスでは再現できないので、
    次に手で触るときに見る。

- 2026-09-03 12:00 — **River ノードを実装した**（設計案の段階 1: 水面まで）。
  - 川筋 → 窪み埋め = 水面高（Planchon–Darboux）→ MFD 流量 → 幅 → JFA 距離場
    → 掘り / 水張り → 合成解像度へ書き戻し、の一本。`Water` / `Bank` / `Depth` の
    3 つの Mask を出す。設計は [reference/river-node.md](../reference/river-node.md)、
    実装の要点は [design/node-graph.md](../design/node-graph.md) の「河川（加工）」。
  - 実装して分かったこと 2 つ。(1) **水面の法線は R16 の Height から作れない。**
    緩い水面が約 0.3 m ごとの階段になり、法線が縞になる（最初の絵で実際に出た）。
    R32 の水面高から作り直す `CsWaterNormal` を足して消えた。
    (2) 設計案の既定値（主流 120 m、しきい値 0.0005）は sample（一辺 2048 m）で
    谷という谷が川になったので、主流 60 m / 最小 3 m / しきい値 0.002 /
    最小勾配 0.0002 に落とした。
  - 検証: sample の Grass の後ろに River → Bank（Surface）→ Water（Surface）を
    挟んだテストプロジェクト（`data/river-test.tgproj`）を `--screenshot` で撮り、
    谷筋に幅の異なる水路、水際の河原の帯、縞の無い水面が出ることを目視。
    デバッグレイヤーの検証エラーは sample 単体でも出る 3 件（TexturePreview /
    MaterialThumbnail / MaterialHeight の barrier layout）だけで、River 由来は無い。
  - 2026-09-03 13:00: **岸が水没していた。** 岸を河床から立ち上げていたので、
    水面高（≒ 元の地形高）より下の `岸の幅` の帯が丸ごと水に浸かり、見える水の幅が
    `幅 + 2 × 岸の幅`（細い沢で 19 m）になっていた。断面を U 字にして水際で
    河床が水面高まで上がるようにし、岸は水面高から立ち上げる形へ直した。
    同じテストプロジェクトで支流が細くなり、白い河原の帯が水の外へ出たことを目視。
  - 未対応: 湖岸の Bank（河原は川の中心線からの距離で決めている）、涸れ川
    （`水を張る` 切）と Seed 入力の目視確認、プロパティパネルの目視確認
    （ヘッドレスではノードを選べない）。

- 2026-09-04 19:00 — **堆積 / 崩落 / 積雪の Mask を、Mask Blend / Mask Levels 越しに
  使えるようにした**（`CollectLayerMaskSources`）。
  - 症状: sample の「Snow の Mask × Mask Height」を Mask Blend で乗算し、
    その Mask Blend をプレビューすると **Mask Height 単体とまったく同じ絵**になる。
  - 原因: この 3 つの Mask は「そのレイヤーを合成した時点」の作業用テクスチャから
    焼くので、出どころがチェーンの中で走っている必要がある。その出どころを
    **直上のノードしか見ていなかった**ので、レベルやブレンドを 1 枚挟むと
    見失って `EmitMaskOps` が -1 を返していた。Mask Blend は片方が未接続だと
    もう片方を素通りさせるので、**落ちたことに気づけない**。
  - 直した 3 か所。(1) `CompileChainFrom` の `maskOnly` 差し込み、
    (2) `MaskSourceResolves`（注意書き）、(3) `PreviewTop`（プレビューの起点）。
    (3) は「本流が出どころを全部含むならそのまま、足りなければ出どころのうち
    他を全部含むものを起点にする」の順で選ぶ。
  - 検証: sample の Mask Blend / Mask Height / Snow の Mask をそれぞれプレビューし、
    直前は Blend と Mask Height が同一だったのが、直したあとは Blend が
    **両方が立つ所だけ**（高い所の雪）になることを目視。出力チェーンの絵と
    ユニットテストに変化がないことも確認した。

- 2026-09-04 17:00 — **terrain-editor の Mask Height ノードを移植した**。
  - `NodeKind::MaskHeight` / `MaskOpKind::Height` / `HeightParams` と、
    `CompositeMaskOps.hlsl` の 3 エントリ（`CsHeight` /
    `CsHeightRangeClear` / `CsHeightRangeReduce`）。ピンは Mask Slope と同じ
    Base / Mask。
  - **指定は m。** 0 m がハイト 0、`標高差` m がハイト 1。評価器が比へ直す。
  - `全範囲` のときだけ、地形の実際の最低 / 最高を R32_UINT の 2 テクセルへ
    `InterlockedMin` / `Max` で集めてから焼く（2 パス増える）。
    この 1 枚は使うときだけ作る。入力 B を取らないノードなので、
    定数の `indices.z` を集計用 UAV に流用した。
  - **ガンマの向きだけ変えた。** terrain-editor は `1 / ガンマ` だが、
    隣り合う傾斜 / 曲率と揃えて `pow(値, ガンマ)` にした。
  - **既存のバグを 1 つ直した。** 合成の Height を SRV へ遷移させる判定が
    傾斜だけを見ていて、後から足した Mask Curvature が漏れていた
    （UAV 状態の Height を読んでいた）。`readsHeight` として 1 か所にまとめた。
  - 検証: `data/sample.tgproj` の地形（標高差 604m）へ
    Heightmap → Mask Height → Surface(Mask) → Output を組み、
    (a) 350m 以上・フェザー 60m で**等高線に沿った雪線**が出ること、
    (b) `全範囲` で低い所から高い所への滑らかなグラデーションになることを目視。
    プロパティは `全範囲` を入れると標高の 3 行が消えることも確認した。
    DXC で 3 エントリの単体コンパイルと、保存・読み込みの往復も確認。

- 2026-09-04 15:00 — **terrain-editor の Snow ノードを移植した**。
  - `NodeKind::Snow` / `LayerKind::Snow` / `MaskOpKind::Snow` と
    `shaders/CompositeSnow.hlsl`（8 エントリ）を足した。ピンは堆積と同じ
    Base / Result / Mask で、配列も共有する（`kDepositPins` に改名）。
  - **堆積の段取りをそのまま使う。** 合成解像度とは別のグリッド（既定 512）で
    回し、結果は積雪厚として足し戻す。`Result` を繋がず `Mask` だけ使う
    繋ぎ方（`maskOnly` の自動差し込み）も同じ経路に乗る。
  - **terrain-editor から変えた所は 3 つ。**
    (1) 滑らせを 2 掃引に分けた（流出の向きを 1 枚へ書いてから集める。
    向こうは近傍 8 個ぶんの流出をその場で計算し直していて 1 セル 72 回読む）。
    (2) 範囲外の近傍はクランプせず飛ばす（クランプすると縁で斜めと真横が
    同じセルを指し、流入を数え直せない）。
    (3) 雪面のならしを 2 チャンネルの作業用テクスチャ経由にした
    （向こうは積雪厚を読みながら同じ場所へ書いていて重みが競合していた）。
    CPU バックエンドは移していない。
  - 検証: `data/sample.tgproj` の地形（一辺 2048m / 標高差 604m）へ
    Heightmap → Snow → Surface(Mask) → Output を組み、
    (a) `Result` を繋いだ形で雪が積もり急斜面に岩肌が残ること、
    (b) `Result` を繋がず `Mask` だけの形で**地形が変わらないまま**同じ被覆が
    出ることを目視。DXC で 8 エントリの単体コンパイルとプロジェクトの
    保存・読み込みの往復も確認した。

- 2026-09-04 12:00 — **ノードのピンと線を型で色分けし、ラベルの重なりを直した**。
  - 色は `PinTypeColor` の 1 か所。Material = 緑 (0.70, 0.93, 0.78)、
    Mask = オレンジ (0.82, 0.64, 0.36)。terrain-editor の HeightField / Mask と
    同じ値にした。**これまでは (0.70,0.78,0.72) と (0.80,0.80,0.80) で、
    ほぼ見分けが付かなかった。** 線の色は元から `PinTypeColor` を見ているので、
    ここを直すだけで両方に効く。
  - ノードの幅を固定 200px から「ピンのラベルが重ならない幅」へ変えた。
    入力は左、出力は右へ寄せるので、同じ行に並ぶ 2 つのラベルの合計 + 隙間 24px。
    Mask Blend の `Foreground` / `Background` が `Mask` と重なっていた。
  - 検証: Mask Noise / Mask Blend / Mask Curvature / Heightmap / Surface を
    並べた一時プロジェクトで、重なりが無いこと・緑とオレンジが読めることを目視。

- 2026-09-04 09:00 — **被写界深度に `ミニチュアの縮尺` を足した**
  （`DofSettings::miniatureScale`、既定 1 = 実物大）。
  - 症状: 地形が大きいとボケない。錯乱円は距離に反比例するので、実寸のまま
    2km の地形を撮るとほぼ全部が無限遠になる。既定（29mm・F16、ピント 2000m）で
    1000m の所は **0.0006 画素**。F1.8 + 誇張 16 倍（上限）でも 0.08 画素で、
    **既存の `ボケの強さ` では原理的に救えない**。
  - 直した形: シーンの距離だけを 1/N にしてレンズの式へ入れる
    （`sceneScale`）。レンズの側は現実のままなので UI の単位も変えずに済む。
    terrain-editor は 0.001 決め打ち + 1〜50 倍の Miniature Scale だったが、
    こちらは 1 つの縮尺にまとめた。
  - 検証: 2km の地形（カメラ距離 2534m、F2.8）で隣接画素の差を測った。
    手前（ピント外）が **切 6.55 → 1:3000 で 5.58 → 1:10000 で 1.62**、
    奥（ピント付近）は 10.25 → 10.04 とほぼ変わらない。
    狙いどおりピント外だけがボケている。描画も目視した。
  - あわせて **F 値を触る場所をカメラの節の 1 か所にした**。焦点距離と並ぶ
    レンズの値で、露出とボケの両方を決める同じ 1 つの値だから。
    露出の `絞り` は表示（F10.0（カメラ））に、被写界深度のレンズの行は削除した
    （すぐ上のカメラの節に出ているため）。これまでは編集できる場所が 2 つあり、
    EV を直接指定していると被写界深度の節が唯一の編集場所になっていた。

- 2026-09-04 06:00 — **マスクの飽和を斜線で示す表示を移植した**
  （terrain-editor の GrayscaleHatched）。
  - プレビュー設定のトグル（`maskSaturationHatch`、既定は切）。
    描画側が「いまマスクを見ているか」を知る必要があるので、
    `PreviewRenderer::MaskPreviewActive()` へ Application が毎フレーム写す。
  - マスクのプレビューは「0 の色」と「1 の色」の間を塗るだけなので、
    **ベースカラーから元のマスクへ戻せる**（`compositor::kMaskPreviewLow / High`）。
    0.99 以上か 0.01 以下の所へ、1px 幅・4px 周期の斜線を中間の灰色で重ねる。
  - 画素の座標は **x と y を別々に切り捨ててから足す**。float のまま足して
    丸めると桁落ちで縞の位相が揺れる（terrain-editor のコメントにある落とし穴）。
  - 検証: 白点 0.55 / 黒点 0.35 で上下を潰したマスクを撮り、
    **飽和した白と黒の両方に斜線が出て、濃淡の付いた所には出ない**ことを確認。
    切ったときは斜線が出ないことも確認した。

- 2026-09-04 06:00 — **Mask Image の反転を 0〜1 に収めてから行うようにした**。
  - 「マスクを反転しても反転したように見えない」の調査で見つけた。
    `1 - v` を saturate 前にやっていたので、EXR のように 0〜1 を外れる画像だと
    `1 - 1.3 = -0.3` が 0 へ潰れる。他の op は収めてから反転していた。
  - **反転そのものは 3 経路とも正確**だった（レイヤー / Mask Levels /
    レベル上限つき）。実測で「1 − 元の値」との差は最大 0.016（8bit の往復誤差）。
    見た目が変わらないのは**飽和**が原因で、上の斜線表示はそれを見せるためのもの。

- 2026-09-04 03:00 — **Mask Curvature ノードを terrain-editor から移植した**。
  - `NodeKind::MaskCurvature`（保存名 `maskCurvature`）+ `MaskOpKind::Curvature`。
    下地の Height を読むマスクなので、Base 入力と `heightSourceLayer` の
    段取りは Mask Slope と同じ。
  - アルゴリズムは**周りの平均との高さの差**（ラプラシアンではない）。
    そのおかげで「比べる広さ」も「感度」も m で指定できる。
  - 周りの平均は**同心円 4 本のリング（32 点）を半径で重み付け**して近似する。
    terrain-editor は箱ぼかしを 1 枚作ってから引くが、半径が 64 テクセルまで
    伸びると 1 テクセルあたり 1 万点を超えて畳めない。
  - 検証: 3 つの向きを焼き比べ、**尾根と谷が同時に 0.3 を超える画素は 0.000%**
    （＝排他）、**「両方」と（尾根 + 谷）の差は最大 0.000**（＝完全に一致）。
    プレビューで尾根が白く出ること、プロパティ UI も目視した。

- 2026-09-04 01:00 — **Mask だけ繋いだ堆積 / 崩落を走らせるようにした**
  （`MaterialLayer::maskOnly` + `NodeGraph::FindMaskSpliceIndex()`）。
  - コンパイルが、そのノードを**下地が本流と合流する所の直後へ差し込む**。
    走らせないと作業用テクスチャに結果が残らないため。
    差し込んだレイヤーには `maskOnly`（保存しない）を立て、評価器は
    **Height への書き戻しと法線の作り直しを飛ばす**。
  - 検証: `data/sample.tgproj` の崩落（Mask だけ繋いだ形）で、
    マスクを外した絵との差が **0.00% → 81.22%**（＝効くようになった）。
    さらに地形だけを比べると、**崩落を繋がないときと 1 ビットも変わらない**
    （最大差 0）。狙いどおり「マスクだけ」になっている。

- 2026-09-04 01:00 — **下地を見ないマスクのプレビューを平らな板にした**
  （`NodeGraph::MaskDependsOnHeight()`）。
  - Mask Noise を地形に貼ると、起伏の陰影に紛れて濃淡がまったく読めなかった。
    配線は正しく、読めないだけだった（一時ログで op と参照を確認済み）。
  - 画像 / ノイズは平らな板、川筋 / 傾斜 / 堆積 / 崩落は地形。
    レベルとブレンドは入力を辿って決める。
  - 検証: Mask Noise が白黒の模様として読めること、Mask Fluvial が
    これまでどおり地形の上に川筋として出ることをスクリーンショットで確認。

- 2026-09-03 23:30 — **マスクが効かない繋ぎ方に注意書きを出すようにした**
  （`NodeGraph::MaskSourceResolves()`）。
  - 症状: 崩落の Mask をサーフェスへ繋いでも効かない。
  - 原因は繋ぎ方だった。崩落ノードを**枝分かれ**させて Mask だけ繋ぎ、
    サーフェスの Base は崩落より手前のノードから取っていた。堆積 / 崩落の Mask は
    「そのレイヤーを合成した時点」の作業用テクスチャから焼くので、
    チェーンの中にいないと結果が残っていない（`EmitMaskOps` が -1 を返す）。
  - 切り分け: マスクの線を外した絵と比べて**差が 0.000**（＝まったく効いていない）。
    Base を崩落の Result へ繋ぎ替えると、同じ比較で 81% の画素が変わった。
  - 黙って「マスク無し」に落ちると全面が覆われて原因が分からないので、
    プロパティの**一番上**（設定が多いとマスクの節はスクロールの外へ行く）に
    注意書きを出す。

- 2026-09-03 22:30 — **Mask Noise ノードを terrain-editor から移植した**。
  - `NodeKind::MaskNoise`（保存名 `maskNoise`）+ `MaskOpKind::Noise`。
    入力を持たないマスクのソースで、`CompositeMaskOps.hlsl` に `CsNoise` を足しただけ。
  - **中身は合成レイヤーの「ノイズ」ソースと同じ `SampleNoise`**（Common.hlsli）を使う。
    terrain-editor は Perlin fBM 1 種類で `Lacunarity` / `Persistence` を持つが、
    こちらは種類を 3 つ（fBm / 尾根状 / セル状）持つ代わりに、その 2 つは 2.0 / 0.5 固定。
    同じノイズを 2 か所で持つほうが後で困る、と判断した。
  - 検証: マスクを白黒で貼って書き出し、値が 0.000〜0.838（中央値 0.533、平均 0.528）に
    散っていること、**左右の端の差 0.0001 が内側の隣接画素の差と同程度**
    （＝継ぎ目なくタイルしている）ことを確認した。
  - ついでに **UI の文字列に混ざっていた markdown の `**` を 7 か所落とした**。
    ツールチップ（`TextUnformatted`）もヒント（`TextV`）も markdown を解釈しないので、
    アスタリスクがそのまま画面へ出ていた。再発防止に design-guide.md へ 1 行足した。

- 2026-09-03 21:00 — **Crumbling（崩落）ノードを terrain-editor から移植した**。
  - `LayerKind::Crumbling` + `MaterialLayer::CrumblingSettings`、
    `NodeKind::Crumbling`（保存名 `crumbling`）。ブラー / 堆積と同じ「加工」。
  - `shaders/CompositeCrumbling.hlsl`（CsClear / CsScatter / CsResolve / CsMask）。
    **1 スレッド = 1 粒子**で「生む → 歩く → 描く」まで通す
    （terrain-editor は CPU で 3 段階）。合成解像度でそのまま回す。
  - **積む先は 1 枚の R32_UINT にパック**（高さ 20bit | 岩片ごとの乱数 12bit）。
    `InterlockedMax` 1 回で「一番高い岩片が勝ち、その乱数も残る」が成り立つ。
    高さと付随データを別々に書くと勝者が入れ替わる競合を避けられない。
  - **Mask 出力が 2 本ある**ため、マスクの出どころを `MaskSourceRef`
    （ノード + 何番目の Mask 出力か）で表すようにした。`EmitMaskOps` は
    出力ピンまで含めて op を共有する。
  - **岩片の数は地形の面積に比例させた**（terrain-editor は固定数）。
    実寸で扱うここでは、同じ量でも 1km 四方と 4km 四方で密度が変わってしまうため。
  - 検証: 傾斜マスクを発生源にした一時プロジェクトで、
    Mask 出力の面積 4.45%、その中の法線のざらつきが **59.8 → 67.6**、
    岩屑の無い所は 41.5 → 41.7（変化なし）。Unique 出力は岩屑の上で
    0.000〜0.996 に散っていることを確認した。プロパティ UI も撮って目視。
  - **未対応: 粒子どうしの分離**（terrain-editor にはある）。全粒子を見渡す
    処理なので 1 スレッド 1 粒子と相性が悪い。`散らばり` で代用する。

- 2026-09-03 16:00 — **堆積が積もった所の細部を埋めるようにした**（`CsApply`）。
  - これまでは `Height += 差分` だけだったので、厚く積もった所でも下地の礫が
    そのまま出ていた（「砂利の上に泥を塗った」状態）。
  - 直した形: 合成解像度の細部（粗いグリッドとの差）を、厚み d だけ 0 へ寄せる
    （`sign × max(|細部| − d, 0)`）。出っ張りの頂上は動かず、窪みは埋まり、
    d が細部の振れ幅を超えると解析グリッドの面そのものになる。
    出っ張りが 0 / 窪みが 2d を受け取る形なので、分布が上下対称なら平均は d。
    **体積の帳尻が合うのでパラメータを持たせていない。**
  - 検証: 書き出した法線マップの隣接画素の差（面のざらつき）で測ると、
    **堆積した所 55.4 → 31.1**、していない所 35.0 → 33.8。
    狙った所だけがならされている。
  - あわせて **Mask の厚みを「基盤 + 土砂 − 元の高さ」**（削れた所は 0）にした。
    `地形を土砂にする` が入だと土砂のテクスチャ = 地形そのものなので、
    これまではマスクが**地形の高さ**になっていた（平均 237/255 でほぼ真っ白）。
    直した後は、切のときのマスクと相関 +0.665（どちらも堆積の分布）。
    補間は 3 枚をそれぞれ引いてから合成する（線形なので結果は同じ。
    セル単位で読むとグリッドの目が出る）。

- 2026-09-03 14:00 — **Sediment の Mask を実寸で正規化するようにした**
  （`SedimentSettings::maskThicknessMeters`、既定 0.5m）。
  - 評価器が m を正規化ハイト（`m / 標高差`）へ直して渡し、`CsMask` がそれで割る。
    0 のときだけ従来の最大値正規化に落ちる（最大値を集める 2 パスもそのとき以外は飛ばす）。
  - 較正: `data/sample.tgproj`（供給量 4.42m）で基準を変えて焼き比べた。
    マスクの中央値は 0.25m で 0.687、0.5m で 0.343、1.0m で 0.171、2.0m で 0.085。
    最大値正規化では 0.003。**0.5m を既定**にした。
  - 検証: Mud を Output へ繋いで描き比べ、基準 0.5m では低い所と溝に Mud が乗り、
    0（最大値正規化）では全面が礫のままになることを確認した。
  - **既存ファイルも新しい既定で読む。** 回避策でマスクの白点を下げていた場合は戻す。

- 2026-09-03 13:30 — **調査: 堆積の Mask に法線マップは効いていない。**
  - 素材の法線マップを全部外して同じグラフを焼き比べ、
    **マスクは 1 ビットも変わらなかった**（最大差 0）。
    `CompositeSediment.hlsl` が読むのは合成 Height だけで、法線を読む所は無い。
  - 「ハイトと違う模様に見える」の正体は**下地サーフェスのハイトマップの起伏**。
    下地の `起伏の強さ` を 0 にすると、マスクの隣接画素の差が 1.78 → 0.56 に落ちる
    （＝細かい模様が消えて地形スケールだけになる）。
  - もう 1 つの要因は**解析グリッドのエイリアス**。2048² の Height を 512² の
    グリッド中心で拾うので、材質スケールの凹凸が折り返して入る。
    グリッドを 2048 にすると隣接画素の差は 3.26 へ**増える**（別の模様になる）。
    [plan.md の「見つけている課題」](plan.md#見つけている課題未着手) に残した。

- 2026-09-03 12:30 — **ハイトブレンドのマスクを被覆率へ直した**
  （`HeightBlendWeight`、`CompositeCommon.hlsli`）。
  - 症状: Sediment の Mask を Surface へ繋いでも何も乗らない。
  - 原因: マスクを高さと同じ土俵で競合させていた
    （`a = 下地 + (1 − mask)` と `b = レイヤー + mask`）。下地に沿わせた
    レイヤーでは差が `材質の起伏 δ + 2·mask − 1` になり、**mask ≈ 0.43 で 0、
    0.58 で 1** という狭いしきい値として振る舞う。
  - 切り分け: 一時ログで `layer[4] maskSrc=8 maskOp=0 useNode=1` と
    `runMaskOps(3) op[0] ran=1` を確認し、**配線と焼き込みは正常**と分かった。
    そのうえでマスクの白点を 0.15 まで下げると意図どおり乗ったので、
    値の大きさの問題だと確定した。
  - 直した形: `t = saturate(0.5 + (レイヤー − 下地) / (2 × 遷移幅))` を作り、
    `weight = saturate(t + (mask × 2 − 1))`。**端（0 / 1）は以前と厳密に同じ**で、
    中間は起伏の高い所から順に出る。シェイプの `weight = mask` とも揃う。
  - 検証: `data/sample.tgproj` で新旧のシェーダを差し替えて描き比べ、
    **差の出た画素は 0.2%**（既存の見た目はほぼ変わらない）。
    描画が決定的であること（同じ設定で 2 回撮って差 0.00）も確かめた。
  - **残件:** Sediment の Mask 自体の値が小さすぎる（最大値で正規化しているため、
    0.5 以上の面積が 0.29% しかない）。[plan.md の「見つけている課題」](plan.md#見つけている課題未着手)
    に実測値つきで残した。

- 2026-09-03 10:00 — **プレビューの対象をノードから出力ピンへ変えた**。
  - `CompileLayersTo(nodeId, outputPin)`。**ピンの型で分岐**し、Mask の出力なら
    結果を白黒で貼ったプレビューにする（これまではノードの種類で決めていた）。
    Sediment は Result と Mask を両方出すので、種類だけでは決まらなかった。
  - Application は `m_previewGraphPin` を持ち、再コンパイルの判定にも入れる。
  - `CompileChainFrom` に途中経過（`ChainTrace`: レイヤー列に対応する元ノードと
    焼いた op）を出させ、マスクのプレビューでも**チェーンと同じ解決**をするようにした。
    これが無いと、チェーンの中の堆積ノード（Mask の出どころ）を見つけられない。
  - **見ている出力ピンは丸を塗りつぶす。** プレビュー行にもピン名を出す。
  - 検証: 堆積ノードの Mask ピンをプレビュー対象にする一時パッチで撮り比べ、
    ビューポートの明るい画素が **供給量 3.12m で 3.11% → 供給量 0 で 0.13%**
    （＝厚みが無ければ真っ黒）、**締まり 0.9 で 1.03%**（＝分布が締まる）と
    動くことを確認。ピンの塗り分けと表示もスクリーンショットで目視。
    一時ファイルは後始末済み。

- 2026-09-03 09:00 — **素材の法線マップの緑を反転できるようにした**（`MaterialAsset::flipNormalGreen`、既定 true）。
  - 症状: 法線マップの陰影だけが Z 方向で逆。平面の接空間を直した回
    （tangent.w）で表に出た。それ以前は「自前の法線が逆」で釣り合っていた。
  - 測り方: 同じ地形・同じ光で「法線マップで陰影を付けた絵」と
    「同じ素材のハイトから法線を作った絵」を撮り、`az0 − az180` の差分どうしの
    相関を取る。**直す前 Z = −0.77 / X = +0.77、直した後 Z = +0.77**。
    X が一致して Z だけ逆 = 緑（V 方向）の反転、と切り分けられる。
  - 合成側はレイヤーのフラグ（`TG_FLAG_FLIP_NORMAL_GREEN`）で渡す。
    マテリアルパネルに「緑を反転」の行（法線マップがあるときだけ出す）。

- 2026-09-03 08:00 — **Sediment の Mask 出力**と、**起動時のグラフタブ**。
  - `MaskOpKind::Sediment`。堆積ノードに Mask 出力ピンを足し、
    `EmitMaskOps` が**レイヤーノードでもマスクの出どころ**として扱う。
    op の `heightSourceLayer` にそのレイヤーの添字を入れ、
    **合成し終えた直後**に焼く（作業用テクスチャを次の堆積で上書きするため）。
  - 厚みは `InterlockedMax` で最大を取って正規化し、締まりを掛ける
    （`CompositeSediment.hlsl` の CsMaskMaxClear / CsMaskMaxReduce / CsMask）。
  - `HashHeightState` に堆積の設定を足した（Height に効くため。
    足さないと、堆積のパラメータを変えてもマスクが焼き直されない）。
  - `m_focusDefaultTabs` の初期値を 3 にして、**起動のたび**にグラフを前面へ。
  - 検証: 堆積の Mask を Surface の Mask へ繋いで、積もった所にだけ
    別マテリアルが乗ることを描画で確認。タブの前面化もスクリーンショットで確認。

- 2026-09-03 07:00 — **ノードのコピー / 貼り付け**（Ctrl+C / Ctrl+V）。
  - アプリ内のクリップボード（`Application::GraphClipboardNode`）に、
    種類・設定・位置と**入力ピンごとの接続元**を控える。
    集合の中を指していれば添字で、外なら出力ピンの ID で覚える。
  - 貼り付けでは集合内どうしを繋ぎ直し、**外から来ている親は元のまま繋ぐ**。
    下流へは繋がない（入力ピンは 1 本なので元から奪ってしまう）。
  - 2026-09-04 12:45 — **貼る先を今のキャンバスの中央にした**（集合の中心をそこへ置き、
    相対の配置は保つ）。視点を動かした後に貼ると画面の外に出ることがあったため。
  - 検証: 一時パッチで Copy/Paste を直接呼び、保存した JSON で
    「親（Heightmap の出力）へ繋がったまま複製される」ことと、
    2 ノード同時コピーで**内部の接続も再現される**ことを確認。
    **キー操作そのものは対話操作なので未検証。**

- 2026-09-03 06:30 — **Sediment（堆積）ノードを terrain-editor から移植した**。
  - `LayerKind::Sediment` + `MaterialLayer::SedimentSettings`。
    グラフは `NodeKind::Sediment`（保存名 `sediment`）。ブラーと同じ「加工」で、
    `IsHeightOperationKind()` でまとめて扱う（下地にはなれない）。
  - `shaders/CompositeSediment.hlsl` + `MaterialEvaluator::ApplySediment()`。
    滑らせは**掃引 2 段**（流出を書く → 差し引く）で競合を避ける。
    パラメータは m で持ち、評価器が正規化ハイトへ直す。
  - **計算グリッドは合成解像度と別（既定 512）。足し戻すのは差分だけ**なので、
    合成解像度で作った細部は残る。
  - 法線の作り直しはブラーと共通化した（`RebuildNormalsFromHeight`）。
  - 検証: 「地形を土砂にする」入で山が崩れて低い丘になること、
    切って供給量 6m にすると尾根を残したまま谷に堆積が溜まることを描画で確認。
  - **未対応: レイヤーの加工にはキャッシュが無い**（マスクの op だけが持つ）。
    スタックが変わるたびに 300 回ほどのディスパッチが走る。

- 2026-09-03 05:20 — **メッシュ分割の設定と「ハイト（ローカル）」表示**。
  - `PreviewDefaults::meshSubdivisions`（256 / 512 / 1024）。作り直しは
    `ProcessPendingWork` でフレームの外（合成解像度と同じ作法）。保存にも入れた。
  - 経緯: 2048m の地形に 256 分割は **8m / マス**で、素材のハイトが形に出ない。
    テセレーションは「1 辺 10px」を目標に割るので、全体を画面に入れた画角では
    1 マスが 5〜8px しかなく**まったく割られていなかった**。
  - `DebugView::HeightLocal` — 周り（半径 6 テクセル）の平均を引いて 0.5 中心へ
    伸ばす表示（倍率 16）。素材の凹凸の確認用。
  - 検証: 1024 分割のプロジェクトで地形が明らかに細かくなること、
    ハイト（ローカル）で標高の傾きが消えて素材の凹凸と川筋だけが残ることを
    描画で確認（どちらも一時ファイル / 一時パッチで、後始末済み）。

- 2026-09-03 04:05 — **プレビュー対象を選択から切り離した**（`m_previewGraphNode`）。
  - 出力ピンのクリック（押した / 離したが同じピンで、ほとんど動いていないとき）と
    ノードのダブルクリックで切り替える。背景のダブルクリック / 「出力へ戻す」で
    出力ノードのチェーンへ戻る。ノードを追加したときは追加したノードへ移す。
  - プレビュー中のノードは枠を明るくし、名前の右に ● を付ける。
  - 検証: グラフタブを前面に出す一時パッチで、選択とプレビューが別々に
    効いていること（Mask Slope をプレビューしたままプロパティ欄が出ること）を
    描画で確認。**ピンのクリック判定そのものは対話操作なので未検証**。

- 2026-09-03 03:10 — **マスクをノード単位で評価するようにし（DAG + キャッシュ）、
  Mask Slope / Levels / Blend を移植した**。
  - `compositor/MaskGraph.h` — `MaskOp` / `MaskProgram`。グラフのマスクの DAG を
    「入力が先、出力が後」に並べた op の列へ落とす（`NodeGraph::EmitMaskOps`）。
    同じノードは 1 op を共有し、**自分より前だけを入力にする**。
  - 評価器は op ごとに結果テクスチャを持つ（`m_maskOpTextures`）。
    レイヤーは `MaskSource::Node` + `LayerMask::maskOp`（添字）で参照する。
    シェーダは `CompositeMaskOps.hlsl`（画像 / 傾斜 / レベル / 合成）。
  - **キャッシュ**: op のパラメータ + 入力 op のハッシュ + そこまでのレイヤーの
    **Height に効く値** + 実寸のハッシュ。前回と同じなら焼き直さない。
    検証: 色だけ変えた再評価では 5 つの op が 1 つも走らず、
    ブラー半径（＝高さ）を変えると全部走ることをログで確認（一時パッチ）。
  - **高さを読む op（川筋 / 傾斜）はチェーンの途中で焼く**。
    合成ループがその位置を通過した時点に走らせる。
  - 移植した 3 ノード: Slope（角度で切る。terrain-editor はぼかしてから勾配だが、
    こちらは**勾配を測る距離**で代える）、Levels、Blend（合流点）。
  - レイヤー側のマスクから `下地の川筋` は外した（ノードで繋ぐ）。
  - 検証: Debug ビルド（警告 0）、ctest、
    傾斜マスクで急斜面にだけ素材が乗ること、
    川筋→レベル→（傾斜と）合成の DAG が期待どおり合流することを描画で確認。
    保存往復も確認。

- 2026-09-03 01:10 — **Mask Fluvial に Base 入力とマスクプレビューを足した**。
  - `LayerMask::fluvialSourceIndex`（コンパイルが入れる、保存しない値）で
    「レイヤー列のどこまで合成した Height から作るか」を持つ。
    評価器は合成ループの前に予定を組み、その位置を通過した時点で川筋を作る。
    出力マスクは川筋 1 本につき 1 枚（作る時点と使う時点が離れるため）。
  - `IsPreviewableNodeKind()` を足し、川筋ノードを選ぶと
    **入力のハイト + マスクの白黒**をプレビューする（`CompileLayersTo`）。
    塗りは**水面（Liquid）の規則**を使う。サーフェスのハイトブレンドだと
    高さで勝った時点で重みが 1 に張り付き、マスクの濃淡が出ない。
  - 検証: しきい値カーブで白い川筋、対数カーブで連続的なドレナージが
    プレビューに出ることを確認（一時プロジェクト + 選択を固定する一時パッチ。
    どちらも後で戻した）。
  - **未対応: 別ブランチのハイトは入力にできない**（同じチェーン上のみ）。
    ノード単位の評価器へ移す段階で解消する。

- 2026-09-02 23:40 — **Mask Fluvial（川筋マスク）を terrain-editor から移植した**。
  - `MaskSource::Fluvial` + `FluvialParams`（カーブ / しきい値 / ガンマ /
    やわらかさ / 川縁 / 最大ディテール / 集中度 / 解像度）。
    グラフの `NodeKind::MaskFluvial`（保存名 `maskFluvial`）が出す。
  - `shaders/CompositeFluvial.hlsl` + `MaterialEvaluator::ApplyFluvialMask()`。
    MFD の配分重み → **ヤコビ反復ゲザー**（2 × 解像度 回）でフロー累積。
    CPU 版の「降順ソート + 逐次加算」は GPU へ移せないための置き換えで、
    絵は同等・値は不一致。窪み埋め 8 回、最大値は `InterlockedMax`。
  - **計算グリッドは合成解像度と独立**（既定 512、256/512/1024 から選ぶ）。
    作業リソース 8 枚は川筋を使うときだけ確保する。
  - 検証: Debug ビルド、ctest、一時プロジェクト（後で削除）で
    Mask Fluvial → Surface の Mask に繋ぎ、しきい値カーブで谷底に川筋が、
    対数カーブで樹枝状のドレナージが出ることを確認。GBV エラーなし。
  - **注意: 反復回数がそのままコスト**（512 グリッドで 1024 ディスパッチ）。
    スタックが変わるたびに走るので、パラメータのドラッグは重い。
    ノード単位の評価器（結果のキャッシュ）へ移す段階で解消したい。

- 2026-09-02 22:30 — **平面の接空間の符号を修正し、プレビューを平面だけにした**。
  - `MakePlane` の `tangent.w` を **-1** に。シェーダの
    `cross(normal, tangent) * w` が `-Z` を返すのに対し、この平面の
    `dP/dv` は `+Z`（`uv.v = tz`）で、**Z 方向だけ陰影が反転していた**。
    球とキューブは +1 で一致していたので、平面だけの取り違え。
    検証はランプ状のハイト（v で 0→1）に方位角 0 / 180 度の光を当てて
    平均輝度を測る方法（修正前 61 / 44 → 修正後 38 / 90 と逆転）。
  - `PreviewShape`（球 / 平面 / キューブ）と `materialUvScale` を**削除**。
    UI の行、`MeshConstants` の `materialUvScale` / `clampMaterialUv`、
    `MakeSphere` / `MakeCube`、保存の `shape` / `materialUvScale` まで。
    合成結果は常にクランプで読む（平面 1 枚に等倍で貼るため）。
  - **注意: `MeshConstants` は float4 の区切りを守ること。** フィールドを
    2 つ消して詰め物を 1 つしか置かず、`lightViewProjection` 以降が
    4 バイトずれてシャドウの SRV インデックスが壊れた（GBV が捕捉）。

- 2026-09-02 21:45 — **レイヤーの Mask 入力と Mask Image ノード**（G2 のマスクのノード化・第 1 歩）。
  - `ValueType::Mask` を足し、レイヤーノードのピンを Base / Mask / Result にした。
    `NodeKind::MaskImage`（保存名 `maskImage`、設定は `MapSlot`）が出す。
  - 評価器は触らない。`CompileChainFrom()` の `FindMaskInput()` が、
    繋がっているマスクノードの画像を `layer.mask`（source=Texture）へ
    **畳み込む**。効き方（係数 / カーブ / レベル / 反転）はレイヤー側のまま。
  - 画像未設定のマスクノードは「繋がっていない」扱い（全面白にしない）。
  - 検証: Debug ビルド、ctest、一時プロジェクト（後で削除）で
    Mask Image → Surface の Mask に繋ぎ、白い所にだけ素材が乗ることを確認。
  - 次: ノイズ / 傾斜 / 曲率 / ブラーなど**マスクの加工をノード化**する段階で、
    レイヤーへ畳み込む今の方式から本当の DAG 評価器へ広げる。

- 2026-09-02 21:05 — **Heightmap Blur ノードを追加した**（terrain-editor から移植）。
  - `LayerKind::Blur` + `MaterialLayer::BlurSettings`（半径 m / 強さ / 反復）。
    グラフの `NodeKind::Blur`（保存名 `heightmapBlur`）が対応する。
  - 評価は `MaterialEvaluator::ApplyHeightBlur()` と `shaders/CompositeBlur.hlsl`。
    分離型ガウスの水平 / 垂直パスを反復し、最後に**ぼかした Height から
    法線を作り直す**（Height だけをぼかすと形と陰影が食い違うため）。
  - **1 パスを全タイル終えてから次のパスへ進む**（近傍を読むため。
    中間結果由来マスクと同じ制約）。作業用テクスチャはマスク生成と共用し、
    `MaterialTextureSet::maskScratch` を `scratch` に改名した。
  - 合成レイヤーではないので、ブラーは下地になれない
    （`FirstEnabledIndex` が飛ばし、下に合成済みが無ければ素通り）。
  - 検証: Debug ビルド、ctest、Heightmap → Blur → Surface のチェーンを
    一時プロジェクト（後で削除）で描画確認。半径 40m / 反復 2 で
    大きな谷筋がなめらかになり、後段の素材ディテールは残ることを確認。
  - **未対応: 素材の法線ディテールはブラーより後ろに繋ぐ必要がある**
    （ブラーが法線を作り直すため）。ノード単位の評価器へ移す段階で見直す。

- 2026-09-02 20:05 — **法線を実寸の勾配から作り、「法線の強さ」を廃止した**。
  - `d(高さ m)/d(距離 m) = d(height)/d(uv) * uvScale * (標高差 / 一辺)` を
    法線の xy に入れる（`CompositeLayer.hlsl`）。`kNormalGradientScale`（0.03）と
    `MaterialLayer::normalStrength` は削除。
  - 実寸は `MaterialStack::SetTerrainScale()` で評価器へ渡す。出どころは
    Heightmap ノードの `graph::TerrainScale`。**ノードが無いときは
    プレビュー設定の平面のサイズ / 変位量**に合わせる（押し出した形と
    陰影の起伏が食い違わないようにするため）。実寸が変わると合成し直す。
  - **ソース（Heightmap）の `起伏の強さ` も廃止**（`CompileChainFrom` で 1.0 に固定し、
    プロパティ行も出さない）。振れ幅は同じノードの「標高差」（m）だけが決める。
  - 保存形式は据え置き（`normalStrength` は書かず、読み飛ばす。
    ソースの `height.gain` は書くが読み込み後 1.0 に正す）。
  - **注意: `起伏の強さ` が「標高差に対する割合」の意味になった。**
    ディテール素材を強さ 1.0 で載せていた既存プロジェクトは、
    砂利の粒が数十 m の岩になる。素材側の値を下げる必要がある。
    UI は 0〜3 の無次元スライダのままなので、
    **メートル表示にするか、素材の起伏だけ別扱いにするかは今後の検討課題**。

- 2026-09-02 19:35 — **地形の実寸を Heightmap ノードへ移し、ノード名を英語にした**。
  - `graph::TerrainScale`（サイズ / 標高差、m）を `LayerNodeSettings` へ追加。
    **ソース（Heightmap）だけが意味を持つ。** 実寸は見え方の設定ではなく
    読み込んだデータの性質なので、プレビュー設定ではなくノードに置く。
  - `NodeGraph::FindChainScale()` がチェーンの根のソースを探し、
    `SyncGraphStack()` がレンダラの平面のサイズと変位量へ流し込む。
    プレビュー設定側の行は、ソースがあるときは表示だけにする。
  - **移行**: `scale` を持たない（実寸をノードへ移す前の）ファイルは、
    プレビュー設定の `planeSize` / `displacementScale` を引き継ぐ。
    既定値を入れると開いただけで地形の大きさが変わってしまうため。
    ReadGraph は preview より先に走るので、値は document から直接拾って渡す。
  - ノードの表示名とピンのラベルを英語へ（Heightmap / Surface / Shape /
    Liquid / Output、Base / Result / Material）。既定のノード名も英語
    （Base / Shape / Liquid / Heightmap）。説明文は日本語のまま。
  - 検証: Debug / Release ビルド、ctest、ノード側の実寸がプレビュー設定を
    上書きすること、保存往復、既存プロジェクト（scale 無し）が
    2m / 0.5m を引き継ぐこと、素材スケールの描画がピクセル一致することを確認。
  - **注意: `data/sample.tgproj` はユーザーが編集中**。テストで書き換えないこと
    （検証は `data/_t.tgproj` のような一時ファイルを作って行い、後で消す）。

- 2026-09-02 18:41 — **地形スケール対応（第 1 段）とハイトマップノード**。
  - `PreviewRenderer::PlaneSize()`（m）を追加。メッシュは 2m のまま作り、
    **モデル行列の拡大**で実サイズにする（作り直しの GPU 待機を避ける。
    Y は拡大しない — 高さは変位量が世界空間で足すので二重に効く）。
  - **被写体の大きさを前提にした固定値を比例させた**（軌道の距離、クリップ面、
    影の範囲、変位量の上限）。**倍率は 1 を下回らせない**ので、
    素材スケールの見え方は従来と 1 ピクセルも変わらない。
    表は [design/rendering.md](../design/rendering.md) の「ワールドの単位」。
  - `Camera::SetState` は**シーンの大きさで距離を丸めない**。平面のサイズを
    読む前にカメラを復元することがあり、丸めると地形スケールの距離が潰れる。
    `planeSize` は `camera` より先に読む。
  - **ハイトマップノード**（`heightmap`、入力を持たないソース）を追加。
    合成規則はシェイプと同じで、先頭に置くと加算がそのまま地形になる。
    マスクの節は出さない（`DrawLayerSettings` の `isSource`）。
  - 方針: **メートルなのはジオメトリだけ**。テクスチャの UV は無次元のまま、
    グラフのハイトも 0〜1 の正規化値のままにする。
  - 検証: Debug / Release ビルド、ctest、2km × 604m の地形を実スケールで描画・
    保存往復、素材スケールの描画がピクセル一致することを確認。
  - **注意: 8bit のハイトマップは地形スケールで段差が見える**（1/255 × 604m ≒ 2.4m）。
    実地形では 16bit PNG か EXR を使う。

- 2026-09-02 17:48 — **アプリアイコンを追加**。
  - 山・滝・川を描いたアイソメトリック地形のカラーイラストを採用。
  - マスターPNGと16～256pxを含むICOを `assets/icons/` に置き、
    Windowsリソースとウィンドウクラスへ設定した。
  - 共有ヘッダー（`core/ResourceIds.h`）でリソース ID を数値 `101` として登録し、
    DPI に合う大小アイコンを `WM_SETICON` で作成済みウィンドウにも設定。
    実ウィンドウから両ハンドルを取得して確認。
  - **原因は `#pragma once` ではなく文字コード**だった（下の注意点を参照）。
    `.rc` の 1 行目に `#pragma code_page(65001)` を置いて解決したので、
    共有ヘッダーは他と同じ `#pragma once` に戻し、日本語コメントも書ける。

- 2026-09-02 17:27 — **データの置き場所を `assets/`（コミットする） /
  `data/`（コミットしない）に分けた**。
  - これまで `assets/` にあった素材・テストプロジェクト・スクリーンショット
    （約 800 MB）を `data/` へ移動。`.gitignore` は `assets/` → `data/` へ。
  - `TG_ASSETS_DIR` → **`TG_DATA_DIR`**（CMake の定義と環境変数の両方）。
    スクリーンショットの既定の保存先は `data/screenshots/`。
  - 空になった `assets/` はコミットするアセット用に残した
    （アプリアイコンが最初の住人）。
  - サンプルプロジェクトの中の画像参照は**プロジェクトからの相対パス**なので、
    素材ごと移動すれば壊れない（`data/sample.tgproj` の読み込みで確認）。
  - 検証: Debug ビルド、ctest、`data/sample.tgproj` を `--project` で読み込んで
    テクスチャとハイトマップが解決することを目視。
    **Release はユーザーが起動中でリンクできず未ビルド**
    （閉じた後に `cmake --build --preset x64-release`）。

- 2026-09-02 15:19 — **情報をメニューから開く補助ウィンドウへ移動**。
  - 右カラムの「情報」タブを廃止し、`ウィンドウ > 情報` で必要なときだけ開く。
  - 右カラムはグラフ / プレビュー設定 / ライティングの 3 タブとし、
    既定の前面をグラフにした。ドックスペース ID は `_v16`。

- 2026-09-02 15:07 — **平面プレビューの縁の wrap 混ざりを修正**。
  - シェイプのハイトマップ読み込み自体は合成時にクランプ済みだったが、
    **メッシュ描画側が合成結果を wrap サンプラで読んでいた**ため、
    平面の UV 端で反対側の端と混ざり、縁に壁が立っていた
    （左→右グラデーションのハイトで再現・修正後の消失を確認）。
  - 平面 + UV スケール 1 のときだけクランプで読む
    （`MeshConstants::clampMaterialUv`、静的サンプラ s5 = 異方性クランプを追加）。
    球はシームの連続性のため wrap のまま。判断は
    [design/rendering.md](../design/rendering.md) の「合成結果のサンプリング」。
  - 検証: Debug / Release ビルド、ctest、球の描画はピクセル一致（変化なし）、
    平面 + グラデーションのビフォー / アフターを目視。

- 2026-09-02 14:53 — **グラフ: 追加位置の二重変換を修正、A キーで全体表示**。
  - 追加ノードが視界の遠くに生まれていた。原因は座標の二重変換:
    **エディタのフレーム内では `io.MousePos` が既にキャンバス座標**
    （imgui_canvas が Begin で差し替える）なのに、`ed::ScreenToCanvas` を
    重ねていた。`GetMousePos()` をそのまま使い、視界内へクランプする。
  - 盤面ホバー中に **A でグラフ全体を画面に収める**（NavigateToContent。
    ホバー判定は Begin より前のスクリーン座標で取る）。
  - 追加時にステータスバーへ通知を出す。追加ノードの選択が同フレームの
    選択同期に消されていた不具合も修正（配置待ちの間は選択を保持）。
  - 検証: Debug ビルド、ctest、描画の回帰なし（MD5 一致）。クリック操作は
    headless で自動化できないため要実機確認。Release は**ユーザーが起動中で
    リンクできず未ビルド**（閉じた後に `cmake --build --preset x64-release`）。

- 2026-09-02 14:19 — **グラフ: ノード追加でキャンバスが操作不能になる不具合を修正**。
  - 原因: `ed::GetNodePosition` は**知らないノードに FLT_MAX を返す**。
    右クリックで作った直後のノード（未登録）にフレーム末尾の位置書き戻しが
    これを保存し、次フレームの流し込みでノードが無限遠へ飛んで
    キャンバスの座標計算が壊れていた。
  - 書き戻し / 流し込み / 読み込みの 3 か所に座標検証（`IsValidNodePosition`）を
    入れ、壊れた座標はビュー中央へ置き直す。追加位置の座標変換も
    `ed::Suspend` の外（メニューを開いた時点）で確定させた。
  - あわせて、追加したノードを `ed::SelectNode` でエディタ側でも選択状態にした
    （これまで選択同期に消され、設定も部分プレビューも出なかった）。
  - 検証: Debug ビルド、ctest、壊れた座標（3.4e38 / ±1e12）を仕込んだ
    プロジェクトの読み込みで、盤面が生きたまま置き直されることを目視。
    右クリック追加そのものの操作は headless で自動化できないため、
    要実機確認（同じ検証関数を通る経路であることはコードで確認済み）。

- 2026-09-02 14:00 — **レイヤー廃止（G2 前半）。合成の入口をグラフに一本化**。
  - レイヤーパネル・レイヤー一覧・`Application` の `m_materialStack` /
    `m_selectedLayer` を撤去。プロパティ行（`DrawLayerSettings`）と
    ペイントの節は残し、グラフパネルの下段から使う。
  - **アンドゥをグラフへ対応**。`DocumentSnapshot` は `graphNodes` / `graphLinks` を
    持ち、`ApplyDocument` が `NodeGraph::Replace` + 参照の検証 + 位置の流し込み
    （視点は動かさない）で書き戻す。リンク作成 / 削除、ノード追加 / 削除、
    設定の編集で段が積まれる。**ノードの移動だけでは段を積まない**
    （位置は毎フレーム返ってくるため。他の変更の段に相乗りする）。
  - ファイル形式を**版 4** へ（`layers[]` 廃止）。読み込みは
    「版 4 以降 = graph が唯一 / 版 3 以前 = apply がオンなら graph、
    そうでなければ layers を移行」（`MigrateLayersToGraph`）。
    .tgmat は変更なしのため版 3 のまま（版の定数を分離した）。
  - 検証: Debug ビルド、ctest、**v3 レイヤーのみ / v3 グラフ / v4 往復の 3 経路で
    描画 PNG が移行前と MD5 一致**、`--screenshot-ui` で新レイアウト
    （右カラム: グラフ / プレビュー設定 / ライティング / 情報）を目視。
    ステータスバーは「ノード n」表示に変更。ドックスペース ID は `_v15`。
  - あわせて `TexturePreview`（EXR の表示用焼き直し）を
    「RTV フラグ + Discard で初期化 → UAV へ遷移」に直した（下の注意点も参照）。

- 2026-09-02 13:22 — **グラフ: 選択ノードのプレビューと右カラムへの移動**。
  - ノードを選ぶと `CompileLayersTo()` でそのノードまでをコンパイルして
    プレビューする（選択解除で出力チェーンへ戻る）。書き出しも同じ対象。
  - 「グラフ」パネルの既定を右カラムの前面タブに変更（ビューポートと同時に
    見えるように）。ドックスペース ID は `_v14`。
  - **`ed::NavigateToContent` はノード描画の後に呼ぶ**（描画前は内容の矩形が
    空で無視される）。さらにキャンバスサイズが変わるフレームでは
    `ed::Begin` が前の表示領域を復元して上書きするため、サイズが安定してから
    呼ぶ（詳細は [design/node-graph.md](../design/node-graph.md)）。
  - 検証: Debug ビルド、ctest、レイヤー方式との PNG 一致（変わらず一致）、
    `--screenshot-ui` で新レイアウトと全ノードの収まりを目視。
    選択→部分プレビューの操作は headless で確認できないため、コードレビューのみ。

- 2026-09-02 12:40 — **G1 完了。ノードグラフ基盤の移植（レイヤーのノード化）**。
  - `src/graph/NodeGraph`（データモデル。UI / D3D12 非依存）と
    「グラフ」パネル（`ApplicationGraphPanel.cpp`、imgui-node-editor）。
    vcpkg に `imgui-node-editor` を追加。
  - ノードはサーフェス / シェイプ / 水面（設定は `MaterialLayer` そのまま）と出力。
    プロパティ UI はレイヤーパネルから切り出した
    `Application::DrawLayerSettings()` を共有する。
  - 評価は `NodeGraph::CompileLayers()` で出力ノードの「下地」チェーンを
    レイヤー列へ落とし、既存の評価器で評価（`Application::ActiveStack()`）。
    「プレビューに適用」がオフの間は従来どおりレイヤーパネルが効く。
  - `.tgproj` に `graph` 節（キー追加のみ。版は据え置き）。
    ペイントマスクの保存とスイープ、テクスチャ / マテリアル削除時の参照掃除も
    グラフのノードを対象に含めた。
  - **検証**: Debug ビルド、ctest、同一構成（ベース + シェイプ + 水面）を
    レイヤー方式とグラフ方式で描いて **PNG が MD5 一致**、
    保存 → 読み込みの往復、`--screenshot-ui` でパネルの目視。
  - 注意: **リンク作成時に循環を弾く**（`CanCreateLink` が下流を DFS）。
    imgui-node-editor の `ed::Config::SettingsFile` は nullptr にして、
    ノード位置は `Node` が持って `.tgproj` に保存する。
  - 未対応: グラフ編集のアンドゥ、コピー / ペースト（G2）。

- 2026-09-02 12:20 — **terrain-graph へフォーク・改名**。
  - リポジトリを `d:/GitHub/terrain-graph` としてフォークし、方針を
    「レイヤースタック廃止 → ノードグラフ」へ転換。goals / plan / README /
    CLAUDE.md / AGENTS.md を書き換え、terrain-editor の調査結果を
    [reference/terrain-editor-node-graph.md](../reference/terrain-editor-node-graph.md) に記録。
  - 内部識別子も改名: `namespace mm` → `tg`、`MM_*` → `TG_*`（HLSL 含む）、
    exe は `terrain_graph.exe`、ウィンドウタイトルは `Terrain Graph`、
    設定は `%LOCALAPPDATA%/terrain-graph/`、ini は `terrain_graph_imgui.ini`。
  - ファイル拡張子は `.tgproj` / `.tgmat`。**旧 `.mmproj` / `.mmmat` は読み込みのみ対応**
    （形式名 `material-mixer.*` を `terrain-graph.*` へ読み替え。書き出しは新形式のみ）。
  - `build/` は旧フォルダの絶対パス（シェーダディレクトリ）が焼かれていたため作り直した。
  - 検証: Debug ビルド、ctest（ui-interaction）、`--screenshot-ui` で起動確認。
  - `assets/*.mmproj`（同梱サンプル）は旧拡張子のまま（読み込み互換で開ける）。

- 2026-09-02 09:56 — **ハイトの範囲の枠を深度テスト付きに**。
  線を ImGui から `PreviewRenderer::DrawHeightGuideOverlay`（`OverlayLines.hlsl`、
  トーンマップ後・深度読み取りのラインパス）へ移した。ラベルは ImGui のまま。
  - PSO に `lineTopology` / `alphaBlend` を追加。**サンプラと同じく、
    トポロジやブレンドも PSO の一部**なので desc とキーに含める。
  - `PreviewOutput` に RTV フラグを付けたら「Clear / Discard で初期化してから
    使え」というデバッグレイヤーのエラーが出た（NOT_ZEROED ヒープの規則）。
    生成直後に `DiscardResource` を 1 回入れて解決。
  - 線がレンダーターゲットに入ったので、`--screenshot` にも写る
    （08:50 の「写らない」は解消）。

- 2026-09-02 09:11 — **メニューの整理**。`表示` → `ウィンドウ`（レイアウトのリセットと
  設定だけ）。FPS / 統計 / ハイトの範囲（「高さの目安」から改名）は
  ビューポート左上の `表示` ボタンへ。`ImGui デモ` は削除。
  変位量の上限も 0.5 → 1.0 に拡大（地形スケールの起伏用）。

- 2026-09-02 08:50 — **高さの目安**（`表示 > 高さの目安`、`DrawHeightGuide`）。
  height 0 / 0.5 / 1 の位置をワイヤーフレームの枠で示す。平面のときだけ。
  設定は `DisplaySettings::showHeightGuide`。
  `--screenshot` には写らない（ImGui のオーバーレイなので UI 込みの
  `--screenshot-ui` で確認する）。

- 2026-09-02 08:42 — **シェイプのハイトマップをクランプで読む**。
  タイルしない 1 枚絵の縁が wrap のバイリニア補間で反対側と混ざっていた。
  マテリアルのハイトマップ（タイル素材）は wrap のまま。
  **サンプラは三項演算子で選べない**（DXC の
  「local resource not guaranteed to map to unique global resource」）。分岐で書く。

- 2026-09-02 08:27 — **サーフェスの「下地に沿わせる」（Wrap to Underlying）**。
  - `MaterialLayer::wrapToUnderlying`。シェーダへは `MM_FLAG_WRAP`。
  - 高さを「下地 + 相対的な起伏」へ読み替えてから通常の競合に流す
    （専用の重み計算は持たない）。Normal は下地を平坦化せず RNM で重ねる。
  - Mixer の `preserve details` / `blur underlying` は未対応（近傍参照のパスが要る。
    必要になったら別途）。設計は [design/compositing.md](../design/compositing.md) の
    「サーフェスの『下地に沿わせる』」。

- 2026-09-02 08:10 — **M6 の続き（アイコン / ハイトマップ読み込み / ノイズのタイル化）**。
  - レイヤー一覧の種類アイコン（`ui::MountainIcon` / `ui::WavesIcon`。
    図形で描く。design-guide の「記号を使うとき」に追記）。
  - シェイプ用のレイヤー直結ハイトマップ（`MaterialLayer::heightTexture`、
    ファイルでは `height.texture`）。マテリアルがあればそちらを優先。
  - **ノイズの周期化**（`Common.hlsli` の `WrapCell`）。合成はタイリング前提なのに
    ノイズだけ周期が無く、UV 境界で反対側の端の高さと混ざっていた。
    周波数は整数へ丸めて評価し、UI のスライダーも整数刻みへ変更。
    **既存プロジェクトのノイズ模様は変わる。**

- 2026-09-02 07:49 — **M6 完了。レイヤーの種類（サーフェス / シェイプ / 水面）**。
  - `MaterialLayer::kind`（`LayerKind`）を追加。シェーダへは `MM_FLAG_KIND_*` で渡す。
  - シェイプ: Height へ `(src - 0.5) × 起伏の強さ × マスク` を**加算**して 0〜1 へ
    切り詰め。法線は**下地を平坦化せずに** RNM で重ねる。書くチャンネルは
    Normal / Height に固定（評価器が強制）。`heightBase` は「持ち上げ」（0.5 で変化なし）。
  - 水面: `weight = マスク × smoothstep(0, フェザー, 水位 − 下地の高さ)`。
    `HeightBlendWeight` を通さないので、**水位を動かしても下地は変形しない**。
    `heightBase` が水位、`blendRange` がフェザーの読み替え（フィールドは増やさない）。
  - 「追加」は種類を選ぶポップアップに。プロパティと既定値
    （`kDefaultShapeLayer` / `kDefaultLiquidLayer`）は種類ごとに出し分ける。
  - ファイル形式を版 3 へ（`kind` 追加。無ければサーフェスとして読む）。
  - 検証: Debug ビルド、DXC 単体コンパイル（CsMain / CsMaskThumbnail）、
    テストプロジェクト（岩 + シェイプ + 水面）を `--project` + `--screenshot` で
    目視。水位 0.5 → 0.62 で水上の地形が不変であることを確認。
  - **注意: `.mmproj` は BOM 無し UTF-8 で書くこと。** nlohmann-json は BOM 付きを
    パースエラーにする（PowerShell 5.1 の `Set-Content -Encoding utf8` は BOM 付き）。

- 2026-09-02 07:35 — **レイヤーの種類（サーフェス / シェイプ / リキッド）の方針を合意**し、
  [plan.md](plan.md) へ **M6** として追加（従来の M6 地形は M7 へ繰り下げ）。
  高さの合成規則を種類ごとに分ける: サーフェス = 競合（現状のまま）、
  シェイプ = 加算（0〜1 へクランプ。起伏の実寸はディスプレイスメントの強さが担う）、
  リキッド = 絶対値の水位（`HeightBlendWeight` を通さないので、
  水位を動かしても下地が変形しない）。
  背景: 水位レイヤーを高さ競合で作るとブレンドの遷移帯が下地の Height / Normal を
  水平面へ引っ張り、水位の変更で地形がうねる。また大きな起伏を競合で勝たせると
  下のレイヤーの細部が消える。どちらも合成規則の分離で解決する。

- 2026-09-02 01:37 — **FPS 上限**（`core::FrameLimiter`）。背面では既定 10fps。
  （当初 09:30 と記録していたが、コミット時刻 01:37 に基づき訂正。）
  最小化のときしか止まっておらず、背面でも全開で回り続けていた。
  設計は [design/rendering.md](../design/rendering.md) の「フレームレートの上限」を参照。

- 2026-09-01 18:10 — **被写界深度を追加**（`DepthOfField.hlsl`）。
  トーンマップの前、線形 HDR のシーンカラーに掛ける。
  焦点距離はカメラ、F 値は露出から取り、レンズの指定を二重にしない。
  ボケの強さの倍率（既定 1）を持つ。設計は
  [design/rendering.md](../design/rendering.md) の「被写界深度」を参照。

- 2026-09-01 16:50 — **M5c 完了。フル解像度エクスポート**（`io::ExportMaterialTextures`）。
  - 書き出し専用の `MaterialEvaluator` を指定解像度で作り、512 のタイルで評価する。
    **プレビュー側の評価器には触らない。**
  - 形式変換とチャンネルの詰め替えは `ExportPack.hlsl`（GPU）。
    CPU は RGBA8 を読み戻して詰め直すだけ。
  - ハイトは R16_FLOAT を float へ広げて EXR で書く（`SaveExr`）。
    **stb は 16bit PNG を書けない**ので、PNG では段差を避けられない。
  - パッキングは 個別 / ORD / ORM。`ファイル > テクスチャを書き出す…` で設定する。
  - 開発用オプション `--export <dir>`。2048 と 4096、個別と ORD で動作を確認した。

- 2026-09-01 15:40 — **テクスチャは 1 枚のスクロールに戻し、レイヤーの行を広げた。**
  帯は縦に狭いので割らず、詳細はスクロールした先に置く。
  レイヤーの行は部品どうしに間隔（12）を空け、サムネイルを 32 → 40 にした。

- 2026-09-01 15:05 — **テクスチャの一覧が全幅を使えるようになり、背景のぼかしを強めた。**
  同じ帯で枡が 3 列 → 9 列に増えた。
  `背景をぼかす` はプリフィルタ済みキューブのミップ 0.6 → 1.6。

- 2026-09-01 14:20 — **画面の割り方を見直した。**
  レイヤーは「上に一覧、下にプロパティ」の 2 段（`ui::HorizontalSplitter()`）。
  右カラムは細く（0.42 → 0.26）。アセットの帯は左右に割り、
  左にテクスチャ、右にマテリアルと天球を置いた。
  **アセットの一覧はどれもサムネイルの格子なので、縦長のカラムより
  横に広い帯のほうが枡が多く入る。** ドックスペース ID は `_v9`。

- 2026-09-01 13:30 — **天球アセットを追加**（`renderer::SkyLibrary`）。
  - 一覧・追加・複製・削除・サムネイルはマテリアルと同じ作法。
    **サムネイルは裏返した球**（`shaders/SkyThumbnail.hlsl`）。
  - HDRI は**テクスチャライブラリに入れない**。天球がファイルを直接参照する。
    equirect はマテリアルのマップとして使わないので、
    sRGB/リニアの 2 SRV・チャンネル SRV・ミップを作る意味がない。
  - サムネイルは **1 フレームに 1 枚だけ**作る（HDR を 1 枚読むのに数百 ms かかる）。
    equirect は CPU で 256x128 に落としてから上げるので、一時テクスチャは 1 MB 未満。
  - レンダラは `SetActiveSky()` を毎フレーム受け取り、
    中身の差分から「環境マップの作り直し」「較正倍率だけの掛け直し」を選ぶ。
  - `.mmproj` に `skies[]` / `activeSky` を追加。天球が無い旧形式は
    `preview` の `hdri` / `hdriSkyLuminance` / `iblIntensity` / `sky` から 1 つ作る。
  - **アンドゥの対象には入れていない。** 環境は作っているマテリアルそのものではなく、
    見え方の設定に近い（プレビュー設定を履歴に載せないのと同じ理由）。
  - 併せて `ui::ThumbnailButton` が `ImTextureID` 0 を `AddImage` へ渡さないようにした。
    0 は `ImTextureID_Invalid` で、**デバッグビルドの ImGui がアサートで落ちる**。
    マテリアルは全枚数を 1 回で作るので露出していなかった。

- 2026-09-01 08:11 — **レビューで挙がった改善候補の残りを全て消化。**
  - 共通ヘルパ（`DispatchCount` / `TransitionIfNeeded` / `TransitionMip`）を
    `rhi/GpuResource.h` へ集約。`ReleaseTexture` ラッパは削除して
    `Device::DeferRelease` を直接呼ぶ。
  - パスの UTF-8 変換を `core/PathUtf8.h` へ一本化
    （表示用 `ToUtf8Display` / 保存用 `ToUtf8Portable` / `FromUtf8`）。
  - プレビュー設定の既定値を `renderer::kPreviewDefaults` へ集約
    （メンバ初期化子・UI マーカー・読み込みフォールバックの 3 か所を統一）。
  - `MeshPbr` の VS / DS ディスプレイスメントを共通関数 `ApplyDisplacement`
    （ワールド空間）へ統一。[design/rendering.md](../design/rendering.md) も更新。

- 2026-09-01 08:02 — **ラフネスの下限を 0.045 に統一。**
  `Brdf.hlsli` の `kMinPerceptualRoughness` に集約し、直接光 / サムネイル /
  BRDF LUT で同じ値を使う。根拠は [design/rendering.md](../design/rendering.md)
  の「ラフネスの下限」に記録した。

- 2026-09-01 07:43 — **Application.cpp（約 3,000 行）を責務別に分割。**
  クラス定義（Application.h）は変えず、メンバ関数の定義の置き場所だけを移した。
  - コア（初期化 / フレームループ / レイアウト / ステータスバー / 設定 / 情報）は
    `Application.cpp`（約 700 行）に残し、以下を新設:
    `ApplicationViewport.cpp`（ビューポートと入力・ギズモ）、
    `ApplicationPreviewPanels.cpp`（プレビュー設定 / ライティングと露出）、
    `ApplicationLayerPanel.cpp` / `ApplicationMaterialPanel.cpp` /
    `ApplicationTexturePanel.cpp`（各パネル）、
    `ApplicationDocument.cpp`（アンドゥ文書）、
    `ApplicationFileWork.cpp`（メニューと保留ファイル作業）。
  - 匿名名前空間の共有ヘルパは `ApplicationUiHelpers.h`（内部ヘッダ、inline 化）へ集約。
    コア専用の定数（ウィンドウ初期サイズなど）はコア側の匿名名前空間に残した。

- 2026-09-01 07:28 — **コードレビューと不具合修正（全域）。**
  rhi / compositor / renderer / app・io・ui をレビューし、critical と bug を中心に修正。
  詳細は [CHANGELOG](../../CHANGELOG.md) の同日時の項を参照。
  - ディスクリプタの遅延解放（`Device::DeferRelease`）を導入し、
    手動の `WaitForGpu` に頼る解放を全廃した。
  - 上記の改善候補は全て対応済み（後続の項を参照）。

- 2026-08-31 05:46 — 方針の合意と [goals.md](goals.md) / [plan.md](plan.md) の作成。
  - 合成モデル: レイヤースタック（Quixel Mixer 風）
  - 優先順位: コア基盤のあと、地形よりマテリアル合成を先に厚くする
  - ビルド: C++20 + CMake + vcpkg
  - UI: Dear ImGui（docking ブランチ）

- 2026-08-31 05:51 — [AGENTS.md](../../AGENTS.md) / [CLAUDE.md](../../CLAUDE.md) を
  本プロジェクト（C++ / CMake / DX12）向けに書き換え。
  Web スタック前提の記述を削除し、バージョン基準を `CMakeLists.txt` の
  `project(... VERSION ...)`、検証手順を CMake ビルドに変更。

- 2026-08-31 06:18 — **M0 完了**。
  - `CMakeLists.txt` / `CMakePresets.json` / `vcpkg.json` / `.gitignore`
  - `src/core/`（Log, Window）、`src/rhi/`（Common, DescriptorHeap, Device）、
    `src/ui/`（ImGuiLayer）、`src/app/`（Application, Main）
  - DX12 デバイス / DIRECT キュー / スワップチェーン（FLIP_DISCARD, 3 バッファ）/
    フレーム同期 / RTV・SRV ディスクリプタアロケータ
  - Dear ImGui docking 統合（DX12 + Win32 バックエンド、日本語フォント読み込み）
  - デバッグレイヤー + GPU ベースバリデーション、PIX マーカー（`Frame`）
  - Agility SDK の DLL を `D3D12/` へポストビルドコピー

- 2026-08-31 10:12 — **M1 完了**。
  - `rhi/GpuResource`（D3D12MemoryAllocator によるテクスチャ / バッファ生成とディスクリプタ確保）
  - `rhi/UploadRing`（フレームごとに巻き戻る線形アロケータ、既定 16 MB/フレーム）
  - `rhi/DeletionQueue`（フレーム同期後に解放する遅延破棄キュー）
  - `rhi/ShaderCompiler`（DXC によるランタイムコンパイル、`shaders/` の更新検出）
  - `rhi/PipelineCache`（グローバルルートシグネチャ + コンピュート PSO のキャッシュ）
  - bindless を全面採用。起動時に Resource Binding Tier 3 を要求する
  - 疎通確認として `shaders/SmokeTest.hlsl`（fBm + 傾斜マスク）をコンピュートで評価し、
    ImGui のプレビューウィンドウへ表示

- 2026-08-31 10:46 — **M2a 完了**。
  - `rhi/PipelineCache` にグラフィックス PSO を追加（入力レイアウトは頂点構造体ごとの列挙で管理）
  - `rhi/GpuResource` を RTV / DSV と DEFAULT ヒープバッファに対応
  - `rhi/Device` に DSV ヒープ、`BindBackBuffer`、`ExecuteImmediate` を追加
  - `renderer/Camera`（軌道カメラ）、`renderer/Mesh`（球 / 平面 / キューブ生成と GPU 転送）
  - `renderer/PreviewRenderer`（HDR シーンカラー + 深度 → トーンマップ → 表示用テクスチャ）
  - `shaders/Brdf.hlsli`、`shaders/Tonemap.hlsli`、`shaders/MeshPbr.hlsl`、
    `shaders/TonemapPass.hlsl`
  - EV100 ベースの露出（絞り / シャッター / ISO、または EV 直接指定）と
    Reinhard / ACES の切り替え
  - 高 DPI 対応（DPI 認識の有効化、フォントとスタイルのスケール、
    ウィンドウをモニタの作業領域に収める）
  - M1 の疎通確認用 `shaders/SmokeTest.hlsl` は役目を終えたため削除
    （同じ経路をトーンマップパスが通る）

- 2026-08-31 11:13 — **M2b 完了**。
  - `renderer/Environment`: equirect → キューブ → irradiance / プリフィルタ / BRDF LUT
  - `core/ImageIo`: stb による Radiance HDR (.hdr) の読み込みと PNG 書き出し
  - `rhi/GpuResource` をキューブマップ、配列、ミップ別 UAV / SRV に対応
  - `rhi/ResourceAllocator` に READBACK バッファを追加
  - シェーダ: `EnvCommon.hlsli`、`EnvSky`、`EnvEquirectToCube`、`EnvDownsample`、
    `EnvIrradiance`、`EnvPrefilter`、`EnvBrdfLut`、`Skybox`
  - `MeshPbr.hlsl` の暫定環境光を分割和近似の IBL に差し替え
  - グローバルルートシグネチャに equirect 用サンプラ（U ラップ / V クランプ）を追加
  - 開発用コマンドライン `--hdri` / `--screenshot` / `--screenshot-frame` を追加

- 2026-08-31 11:37 — **M3a 完了**。
  - `compositor/MaterialLayer`（レイヤー定義）、`compositor/MaterialStack`（スタック）
  - `compositor/MaterialEvaluator`（GPU 評価器。タイル矩形と解像度を引数に取る）
  - 出力 4 枚: BaseColor (R11G11B10F) / Normal (RG16F) / Surface (RGBA8) / Height (R16F)
  - `shaders/CompositeCommon.hlsli`（RNM、ハイトブレンド、マスクのレベル調整）
  - `shaders/CompositeLayer.hlsl`（レイヤー 1 枚ぶんの合成）
  - ハイトとマスクの出どころに fBm ノイズを用意し、法線はハイトの勾配から作る
  - `MeshPbr.hlsl` を合成結果のサンプリングに対応（タンジェント空間法線を適用）
  - レイヤー UI（追加 / 複製 / 削除 / 並べ替え / 有効切り替え / 各パラメータ）
  - パネル配置を組み直し（左: レイヤー、中央: ビューポート、右: 設定と情報）

- 2026-08-31 12:02 — **M3b 完了**。
  - `core/ImageIo` に LDR 画像（PNG / TGA / JPG）の読み込みを追加
  - `compositor/TextureLibrary`: 読み込み済みテクスチャの保持と bindless インデックスの払い出し。
    リソースは TYPELESS で作り、UNORM と UNORM_SRGB の 2 つの SRV を張る
  - `shaders/TextureMips.hlsl`: 読み込み時のミップ生成
  - レイヤーに 7 つのテクスチャスロット
    （ベースカラー / 法線 / ラフネス / メタルネス / AO / ハイト / マスク）
  - `CompositeLayer.hlsl` をテクスチャサンプリングに対応。
    コンピュートでは暗黙の LOD が使えないため、出力テクセルが張る UV 幅から
    ミップレベルを計算して `SampleLevel` する
  - `TextureDesc` に `uavFormat` を追加（TYPELESS リソース用）
  - 起動オプション `--texture <path>`（繰り返し可）

- 2026-08-31 12:09 — **ドキュメント整理**。
  - `README.md` を新規作成（概要 / ビルド / 実行 / 操作 / 構成 / ドキュメント一覧）
  - `docs/design/` を新設し、`plan.md` に溜まっていた実装設計を切り出した
    （`rhi.md` / `rendering.md` / `compositing.md`）
  - `plan.md` を計画の入口として整理（技術選定 / 構成 / マイルストーン / 保留事項）
  - `plan.md` のハイトブレンドの式が実装と食い違っていたので design 側で修正
  - 本ファイルの注意点を分類し、重複と矛盾（既定レイアウトの適用条件）を解消

- 2026-08-31 12:34 — **M4a 完了**。
  - `MaskSource` に中間結果由来のマスクを追加（下地の高さ / 傾斜 / 曲率 / 窪み）
  - `shaders/CompositeMask.hlsl`: 下地の Height からマスクを作る専用パス
  - 評価のループを**レイヤー優先**に変更（外側レイヤー、内側タイル）。
    近傍参照を伴うマスクはタイル優先だと境界に継ぎ目が出る
  - `Evaluate` の引数をタイル 1 個からタイル群へ変更
  - ノイズの種類を追加（尾根状 / セル状 Worley）。ハイトとマスクの双方で選べる
  - マスクにカーブ（コントラスト）を追加
  - 既定スタックに「窪みに苔が生える」レイヤーを追加

- 2026-08-31 13:32 — **M4b 完了**（ペイントマスク）。
  - `compositor/PaintMask`（`PaintMaskStore`）: ペイントマスク（R8_UNORM）の管理、
    ブラシ適用、塗りつぶし、アンドゥ / リドゥ、解像度変更のリサンプル
  - `MaskSource::Paint` を追加。`LayerMask::paint` がマスクの ID を持つ
  - `shaders/PaintBrush.hlsl`: 線分ストロークのブラシ。標本化は groupshared で共有
  - `shaders/PaintFill.hlsl`: 一様な値での塗りつぶし
  - `MeshPbr.hlsl` を MRT 化し、2 枚目へマテリアル UV と被覆を書き出す。
    `rhi::GraphicsPipelineDesc` に `rtvFormat1` を追加
  - `PreviewRenderer` に UV バッファ（`m_materialUv`）と
    `PrepareUvBufferForRead`（ブラシへ渡す SRV とビューポートサイズ）を追加
  - レイヤー UI にペイント欄（作成 / モード切替 / 半径・強さ・減衰 / 消しゴム /
    全消去・全塗り / アンドゥ・リドゥ / 解像度 / 破棄）
  - ビューポート: ペイントモード中は左ドラッグで塗り、右ドラッグで消す。
    軌道は Alt + 左ドラッグへ退避。カーソルにブラシ半径の円を重ねる
  - レイヤーの複製ではペイントマスクを中身ごと複製し、削除では破棄する
  - `kInvalidTextureIndex` を `TextureLibrary.h` から `MaterialLayer.h` へ移した

- 2026-08-31 14:36 — **UI の整理**（グレー基調 / プロパティ行の統一）。
  - `src/ui/UiStyle`: テーマ（`ApplyTheme`）と、プロパティ行のヘルパー（`Property*`）
  - 配色をグレー基調に作り直した。アクセントは 1 色（`#96A3AD`）だけ
  - 全パネルの設定値を「パラメータ名：値」の 2 列テーブルへ揃えた
  - 既定値マーカー（`ResetDot`）を追加。既定値は設定構造体の初期値を渡す
  - レイヤーの並べ替えをドラッグ＆ドロップにし、`MaterialStack::MoveTo` を追加。
    「上へ」「下へ」ボタンは役目が重なるので廃止
  - ウィンドウのクライアント領域を 1920x1080 に固定
    （`AdjustWindowRectExForDpi`）。UI スケールは 1.0 固定
  - `Device::RequestBackBufferCapture` と起動オプション `--screenshot-ui` を追加
  - [design/design-guide.md](../design/design-guide.md) を新規作成し、
    `CLAUDE.md` / `AGENTS.md` に「UI 実装」の節を足して参照させた

- 2026-08-31 15:24 — **座標系を右手系へ統一し、座標軸ギズモを追加**。
  - `Camera` のビュー / 投影を `XMMatrixLookAtRH` / `XMMatrixPerspectiveFovRH` へ変更。
    ラスタライザを `FrontCounterClockwise = TRUE` に固定
  - `Camera::Basis()`（ビュー行列と同じ基底をワールド座標で返す）を追加
  - `Camera::Orbit` の引数を画面のドラッグ量として整理し、ヨーの符号を反転
  - ビューポート左下に座標軸ギズモ（`DrawAxisGizmo`）

- 2026-08-31 16:02 — **パネルをドックレイアウトへ移行**。
  - `Application::BuildDefaultLayout`（`DockBuilder` で既定配置を組む）を追加し、
    絶対座標で置く `SetDefaultWindowRect` を廃止
  - `表示 > レイアウトをリセット` を追加
  - 右のパネルが画面外へはみ出して見切れる問題の修正

- 2026-08-31 17:12 — **M5a 完了**（マテリアルライブラリ）。
  - `compositor/MaterialLibrary`: マテリアル（マップ一式 + 定数 + サムネイル）の管理
  - `shaders/MaterialThumbnail.hlsl`: 正面を向いた球を解析的に解いて描くサムネイル
  - `MaterialLayer` から `LayerTextures` を廃し、`MaterialAssetId material` を持たせた。
    マスク用テクスチャは `LayerMask::texture` へ移動
  - 評価器はマテリアルからマップと定数を引く。マテリアルがあればレイヤー側の
    色・サーフェスの値は使わない
  - `core/FileDialog`（IFileDialog）。テクスチャ（複数可）と HDRI をダイアログで開く。
    パスの手入力欄は廃止
  - マテリアルパネル（レイヤーのとなりのタブ）。サムネイルの一覧、マップの割り当て
  - M5b に向けた土台も入れた（`nlohmann-json`、`SaveGray8Png`、
    `PaintMaskStore::ReadPixels/AddFromPixels/Clear`、`CameraState`、`Window::RequestClose`）

- 2026-08-31 18:04 — **チャンネルパックと EXR**（M5a への追加）。
  - スカラーのマップを `MapSlot`（テクスチャ + `TextureChannel`）に変更。
    Megascans の `_ORD`（O=AO / R=Roughness / D=Displacement）を 1 枚のまま使える
  - `MaterialLibrary::AssignOrdTexture` と、マテリアルパネルの `ORD` 行
  - チャンネル指定は 4bit ずつ 1 つの uint へ詰めてシェーダへ渡す
    （`MM_CHANNEL_SLOT_*` / `PackChannel`）
  - `core/ImageIo` に `LoadExrImage`（tinyexr）を追加
  - `TextureLibrary` が EXR を `R16G16B16A16_FLOAT` のまま保持する

- 2026-08-31 18:52 — **プロジェクト名を material-mixer へ変更**。
  - 表に出る名前（実行ファイル、ウィンドウタイトル、vcpkg.json、ini、ドキュメント）と
    内部の識別子（`namespace mm`、`MM_*` マクロ、HLSL の `MM_*`）をまとめて変更
  - プロジェクトファイルの拡張子も `.mmproj` にした（M5b で使う）
  - **リポジトリのフォルダ名は未変更**。`d:/GitHub/heightmap-mixer` のまま。
    フォルダを変えたら `build/` を作り直すこと（`MM_SHADER_DIR` に絶対パスが焼かれている）

- 2026-08-31 15:12 — **M5b 完了**（テクスチャ一覧 / プロジェクトとマテリアルの保存）。
  - **テクスチャパネル**（レイヤー・マテリアルと同じ枠の 3 つめのタブ）。
    サムネイル一覧、解像度 / ミップ / 形式 / 参照数 / 場所、名前の変更、削除。
    サムネイルからマテリアルのマップ欄へ**ドラッグ＆ドロップ**で割り当てられる
    （ペイロード `MM_TEXTURE`）。画像の読み込み口はマテリアルパネルからここへ移した。
  - `io/ProjectIo`: `.mmproj` と `.mmmat` の読み書き（nlohmann-json）。
    仕様は [reference/file-format.md](../reference/file-format.md)。
    - **プロジェクトにはマテリアルの構造を丸ごと埋め込む。** 開くのに `.mmmat` は要らない。
    - 画像は参照だけ持ち、パスはファイルからの相対で書く。
    - ペイントマスクは `<名前>.assets/paint_NNNN.png` へ書き出す。
    - 例外は使わないので、パースは `json::parse(..., allow_exceptions=false)` で受け、
      型が合わない項目は既定値へ落とす。
  - ファイルメニュー（新規 / 開く / 保存 / 名前を付けて保存 / 終了）と、
    マテリアルパネルの書き出し / 読み込み。要求は積むだけで、
    実処理は `Application::ProcessPendingFileWork()` がフレームの外で行う。
  - `TextureLibrary`: 同じパスの画像は読み直さず既存の ID を返すようにした。
    `FindByPath` / `FindMutable` / `Clear` を追加。
  - `Window::SetTitle`。タイトルバーに開いているプロジェクト名を出す。
  - 起動オプション `--project`（開く）と `--save-project`（開発用の保存して終了）。
  - **未保存の変更があるまま閉じたときの確認は入れていない**（下の注意点を参照）。

- 2026-08-31 15:49 — **ステータスバーとドロップ、EXR 表示の修正**。
  - **ステータスバー**（画面下端）。左に直近の通知とモード、右に
    プロジェクト名 / レイヤー・マテリアル・テクスチャの数 / 合成解像度 / FPS。
    `core/Log` に出力先（`SetLogSink`）を足し、ログをそのまま通知として出す。
    **これまで警告やエラーはデバッグ出力にしか出ておらず、GUI からは見えなかった。**
  - **エクスプローラからのドロップ**（`WM_DROPFILES`）。拡張子で行き先を振り分ける
    （画像 → テクスチャ / `.mmproj` → プロジェクト / `.mmmat` → マテリアル /
    `.hdr` → 環境）。扱えない拡張子は警告を出す。
  - **EXR のサムネイルが暗すぎた問題の修正。** `shaders/TexturePreview.hlsl` を追加し、
    リニアなテクスチャは読み込み時に sRGB へ焼いた 128^2 の表示用テクスチャを作る。
  - 読み込んだテクスチャを選択して一覧の枠内へ送るようにした（`SetScrollHereY`）。
  - 既定レイアウトを組んだあと「レイヤー」を前面にする（タブ 3 枚の並びが
    組んだ順に左右されないようにするため）。

- 2026-09-01 00:30 — **ハイトの基準面と「起伏の強さ」**。
  - ハイトの式を `heightBase + (src - kHeightPivot) * heightGain` に変更した
    （`kHeightPivot = 0.5`）。**基準の高さと起伏の強さが直交する。**
    起伏を変えても平均の高さが動かないので、勝敗と凹凸を別々に決められる。
  - `MaterialLayer::heightGain` を `NoiseParams` の外に出した。
    **これまで寄与の量はノイズの `amount` が兼ねていて、ソースがテクスチャのときは
    UI に出ていなかった**（マテリアルのハイトマップの強さを調整できなかった）。
    ノイズの行からは「量」を外し、`起伏の強さ` に一本化した。
  - **基準面はマップの平均ではなく 0.5 固定。** ディスプレイスメントマップは
    「中間グレーが変位ゼロ」の慣習で作られるため。判断の経緯は
    [compositing.md](../design/compositing.md) の「ハイトの基準面を 0.5 に固定する理由」。
  - **ファイル形式を版 2 へ。** `gain` の有無で旧形式を判定し、
    `base' = base + 0.5 * gain` で移行する（定数ソースは対象外）。厳密に同じ値になる。
    版を上げたのは、`base` の意味が変わり古いビルドが黙って違う絵を出すため。
  - UI の `出どころ` を `ソース` に変更（ハイト / マスク）。
  - 既定レイヤーの `heightBase` を 0.5 にした。追加したてのレイヤーが
    既存のレイヤーより極端に低く沈まないようにするため。

## 環境の実測値（2026-08-31 時点）

- Visual Studio Community 2026 (18.7.11925.98) / MSVC 14.51.36231
- Windows SDK 10.0.26100.0
- CMake 4.3.1-msvc1
- vcpkg: `C:/vcpkg`（2026-03-04）。**`VCPKG_ROOT` は未設定、PATH にも入っていない。**
  `CMakeLists.txt` 側で `VCPKG_ROOT` → `C:/vcpkg` の順にフォールバックして解決している。
- ジェネレータは **Visual Studio 18 2026（マルチコンフィグ）**。
  Ninja は VS 同梱のものしかなく、素のシェルからは開発環境変数が必要なため採用していない。
  そのため構成プリセットは `x64` の 1 つ、ビルドプリセットが `x64-debug` / `x64-release`。

## 次にやること

M5d（配布形態）か M7（地形）。水の透け（深さベースの吸収）と汀線の濡れは、
水面レイヤーの重み計算で深さが手に入るようになったので、必要になったら
`CompositeLayer.hlsl` のリキッド分岐の延長に足せる。

- **未保存の変更があるまま閉じたときの確認**は M5b でも入れなかった。
  変更フラグを持つ場所（レイヤー / マテリアル / テクスチャ / ペイント）が分かれているので、
  `MaterialStack::Revision()` のような通し番号を全体に広げるかを先に決める。

## 注意点

実装の設計そのものは [design/](../design/) にまとめてある。
ここには「踏んだ罠」と環境固有の事情を残す。

### 未解決（既知の問題）

- **EXR を含むプロジェクトの読み込みで、GPU ベースバリデーションが
  `TexturePreview` のディスパッチを不定期に報告する**
  （"Incompatible texture barrier layout … Layout COMMON"、Debug ビルドのみ）。
  - 再現は確率的（`assets/mountain.mmproj` の読み込みで 5 回中 0〜2 回程度）。
  - コードはフォーク元 material-mixer と同一の経路だが、あちらのビルドでは
    再現しなかった。Agility SDK / デバッグレイヤーの版は両者で同一（1.619.1）。
  - 明示バリア + Discard 初期化 + `ExecuteImmediate`（内部で GPU 待機）まで
    確認済みで、アプリ側の遷移漏れは見つかっていない。GBV の
    ディスクリプタ再利用まわりの追跡が濡れ衣を着せている可能性を疑っている。
  - 再発して困るようなら PIX / DRED で追う。実描画の破綻は観測されていない。

### ビルドと構成

- **Windows SDK の `d3d12.lib` 解決**: Visual Studio ジェネレータでは SDK の lib パスが
  `find_library` の探索対象に入らず、`directx12-agility` の config が
  「D3D12.LIB import library from the Windows SDK is required」で落ちる。
  `CMakeLists.txt` でレジストリ（`KitsRoot10`）から SDK を引き、`D3D12_LIB` を
  先にキャッシュへ入れて回避している。**この処理を消すと構成が通らなくなる。**

- **`USE_PIX` は常時定義する**: 未定義だと `pix3.h` の呼び出しがコンパイル時に消え、
  WinPixEventRuntime.dll への依存も消えて配置されなくなる。
  性能は Release で測るものなので、Release で計測できないと意味がない。

- **文字列リテラル**: `/utf-8` を指定しているのでソースは UTF-8。
  ImGui へ渡す日本語は `u8"..."` ではなく素の `"..."` を使う
  （C++20 では `u8""` が `const char8_t*` になり `const char*` へ渡せない）。

- **`.rc` には `#pragma code_page(65001)` が要る**（`src/app/TerrainGraph.rc` の 1 行目）。
  **rc.exe は `/utf-8` の影響を受けず、既定でシステムの ANSI コードページ
  （日本語環境なら CP932）でファイルを読む。** UTF-8 の日本語コメントが化けて
  `#include` したヘッダの `#define TG_APP_ICON 101` を取りこぼし、アイコンが
  **数値 ID ではなく文字列名で登録される**。
  こうなっても**ビルドは通る**が、`LoadImage(MAKEINTRESOURCE(...))` が
  見つけられずアイコンだけ出ない、という気づきにくい壊れ方をする。
  - 見分け方: `build/terrain_graph.dir/<構成>/TerrainGraph.res` に
    UTF-16LE の `TG_APP_ICON` が入っていたら失敗（正常なら数値で入る）。
    サイズも 20 バイト増える（文字列名のぶん）。
  - `#pragma once` は rc.exe も解釈するので、共有ヘッダーを
    インクルードガードへ書き換える必要はない。

- **シェーダの参照先**: 実行ファイル横へコピーせず、`MM_SHADER_DIR`
  （CMake が定義。環境変数で上書き可）でソースツリーの `shaders/` を直接読む。
  exe 単体を別マシンへ持っていっても動かない。配布形態は M5 で見直す。

### DirectX 12（詳細は [design/rhi.md](../design/rhi.md)）

- **フェンス同期**: スロットの初期値に 1 を入れると、誰も Signal していない値を
  初回フレームで待って**確実にデッドロックする**（M0 中に実際に踏んだ）。
- **ルートシグネチャに `ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT` が必須**。
  無いとグラフィックス PSO 作成が `E_INVALIDARG` で落ちる。原因が表に出にくい。
- **PSO の生成失敗もキャッシュする**。しないと毎フレーム再コンパイルでログが埋まる。
- **ミップ連鎖の生成はサブリソース単位で遷移させる**。
  リソース全体を覆う SRV では状態が混在する。
- **`Device::ExecuteImmediate` はフレームの外でしか呼べない**。
  UI からの要求はフラグに積み、次フレームの頭で `ProcessPendingWork` が処理する。
- **`SetBreakOnSeverity`**: デバッガ未接続で有効にすると警告のたびにプロセスが落ちるため、
  `IsDebuggerPresent()` が真のときだけ設定している。
- **リソース状態はリソース全体で 1 つ**（ミップ連鎖の生成だけ例外）。
- **コンピュートキューでは `PIXEL_SHADER_RESOURCE` を含む遷移を記録できない。**
  合成の評価（`ComputeQueue`）で焼いたものを描画で読むときは、遷移をフレームの
  リストで行う。フレームのアップロードリングもキューの仕事には使えない
  （フレームの完了で巻き戻る）。詳細は [design/rhi.md](../design/rhi.md)。
- **`DeferRelease` はフレームのフェンスしか見ない。** 別キューの仕事が参照している
  ものは `Device::SetAuxiliaryFence` で完了条件を足す。`WaitForGpu` もそれを待つ。

### 描画（詳細は [design/rendering.md](../design/rendering.md)）

- **座標系は右手系 Y-up**。LH の行列を使うと画面が左右反転し、+X が画面左に出る。
  対称なプリミティブでは気づきにくいので、規約側で固定しておく。
- **右手系ではラスタライザを `FrontCounterClockwise = TRUE` にする**。
  LH のままの設定を残すと、外向きの面がすべて裏面判定になって消える。
- **右手系にすると画面の右が +X になる**。軌道のヨーは符号を反転しないと、
  ドラッグした向きと逆に内容が回る。

- **irradiance マップの中身は `E / pi`**。pi を二重に割らないこと。
- **環境マップに太陽を入れない**。ディレクショナルライトと二重計上になる。
- **球の巻き順は平面・キューブと逆**。誤ると遠側の内面が見える。
- **ウィンドウは作業領域に入りきらなくても縮めない**（`Window::ResizeClient`）。
  縮めるとクライアント領域を実ピクセルで固定した意味が無くなる。位置だけ寄せる。
  スナップや最大化のあとは `設定 > ウィンドウ > 既定の大きさに戻す` で戻す。
- **高 DPI 対応はウィンドウ生成前に有効化する**。忘れると OS がウィンドウごと
  ビットマップ拡大し、描画解像度が落ちてぼやける。
  **UI の拡大率は既定ではモニタの DPI に追従させない**（100% 固定）。
  クライアント領域を実ピクセルで固定しているので、
  追従させると作業面積がモニタ設定で変わってしまう。
  高 DPI では文字が小さくなるため、`設定 > UI` で使う人が選べるようにしてある。
- **拡大率の変更でフォントアトラスを作り直さない。** ImGui 1.92 では
  `style.FontScaleDpi` で動的に拡縮されるので、フォントは基準サイズ(17px)で
  1 回だけ読む。作り直すと GPU 待機とディスクリプタの張り替えが要る。
- **`ImGui::Image` は入力を消費しない**。`InvisibleButton` を重ねること。
- **パネルを絶対座標で置かない**。ウィンドウの大きさが変わったときや、
  別の大きさで保存された ini を読んだときに画面外へはみ出す。
  ドックに収めれば、ウィンドウの大きさに必ず追従する。
- **既定のドックレイアウトを組むかの判定は `DockSpaceOverViewport` より前に行う**。
  後だとノードが作られてしまい、`DockBuilderGetNode` が必ず非 null になる。
- **`DockBuilderSplitNode` の前に `DockBuilderSetNodeSize` を呼ぶ**。
  呼ばないと分割比が当てにならない。
- **ドックのノードサイズは ini に絶対値で残る**。小さいウィンドウで開くと
  釣り合いが崩れることがあるので、`ウィンドウ > レイアウトをリセット` で組み直せるようにしてある。

### 合成（詳細は [design/compositing.md](../design/compositing.md)）

- **マスクは高さと同じ土俵で競合する**。マスク 1.0 は高さを無視して全面を覆う。
  高さで勝敗を決めたいときは双方 0.5 付近にする。
- **Normal は lerp すると必ず破綻する**。RNM を経由すること。
- **法線の勾配スケール**: 生の `d(height)/d(uv)` は極端に急な法線になる。
  `kNormalGradientScale` で丸めている。
- **コンピュートシェーダでは暗黙の LOD が使えない**。`SampleLevel` を使う。
- **タイル評価は常用する**。使わない経路は壊れたままになる。
- **評価のループはレイヤー優先**。中間結果由来のマスクは近傍を参照するため、
  タイル優先で回すと未評価の隣タイルを読んで境界に継ぎ目が出る。
- **中間結果由来のマスクは別パスで計算する**。合成パスは Height を UAV として
  書き換えるので、同じディスパッチで近傍を読むと競合する。
- **VRAM の見積もり**: 8K × 4 チャンネルは 1 レイヤーあたり数百 MB 規模。
  フル解像度バッファを常駐させない方針を必ず守る。

### ペイント

- **ペイントマスクはレイヤーの UV スケールを掛けない座標で引く**。
  掛けると、描いた場所と出る場所がずれる。
- **UV バッファは 1 フレーム前の内容を読む**。ブラシは合成の評価より前に流すため。
  描き味に出るほどの差はないので、そのために同期を入れない。
- **UV の距離は 0 / 1 の境界をまたぐ**。マスクはメッシュ上でタイリングするので、
  `min(d, 1 - d)` で巻き戻して測らないと継ぎ目でストロークが切れる。
- **スカイボックスの前にレンダーターゲットを束ね直す**。
  メッシュは MRT（シーンカラー + UV）だが、スカイボックスの PSO は 1 枚しか持たない。
- **UV バッファのクリア値はリソース生成時の値と揃える**。
  被覆 0 でクリアするので `clearColor` のアルファも 0 にしてある。
- **ペイントの要求はフレーム内の 1 か所でまとめて記録する**。
  UI から直接コマンドリストへ積まない。テクスチャ生成やアンドゥの
  履歴確保は UI（フレームの外）で済ませ、コピーとディスパッチだけを frame 内で流す。
- **ペイントマスクを破棄するときは GPU 待機する**。
  ディスクリプタを解放するため、`PaintMaskStore::Remove` はフレームの外で呼ぶ。

### UI（詳細は [design/design-guide.md](../design/design-guide.md)）

- **UI の確認は `--screenshot-ui` を使う**。OS の画面キャプチャは
  前面化に失敗して別ウィンドウを掴むことがあり、
  DPI 非対応のプロセスから撮ると縮んだ絵になる。
- **プロパティ行の ID はラベル文字列から作る**。同じラベルを同じテーブルへ 2 回置くと
  ID が衝突して片方が動かなくなる。節ごとにテーブルを分けること。
- **`SectionHeader` はプロパティテーブルの外で呼ぶ**。テーブルの行として呼ぶと
  列の幅計算が崩れる。
- **レイヤー一覧のドラッグ結果はループの外で反映する**。
  走査中に `MoveTo` を呼ぶと、その場で並びが変わって描画と食い違う。
- **バックバッファのコピーはフレームの中で record する**。
  フリップモデルでは Present 後の内容が破棄されうる。

### アセット（詳細は [design/compositing.md](../design/compositing.md)）

- **同じ意味の値を 2 か所に置かない**。マテリアルを割り当てたレイヤーでは、
  レイヤー側の色とサーフェスの値は使わない（UI からも隠す）。
  掛け合わせにすると、どちらが効いているのか分からなくなる。
- **マテリアルを削除したら、参照していたレイヤーを「なし」へ戻す**。
  無効な ID を残すと、次に同じ番号が払い出されたときに別のマテリアルが付く。
- **サムネイルは変更があったときだけ作り直す**。生成は `ExecuteImmediate` を使うので
  フレームの外。毎フレーム作ると GPU 待機が入って描画が止まる。
- **`CreateDialog` という名前は使えない**。Windows のマクロ（`CreateDialogW`）と衝突する。
- **EXR は 8bit へ落とさない**。ハイトに階段が出る。`R16G16B16A16_FLOAT` のまま持つ。
- **float テクスチャは sRGB 用の SRV を別に張らない**（中身がすでにリニアなので）。
  linear と同じインデックスを返しているので、破棄のときに二重解放しないよう
  `isFloat` で分岐する。

### ファイル入出力（詳細は [reference/file-format.md](../reference/file-format.md)）

- **`std::filesystem::relative` はドライブが違うと空を返す。** 相対にできないときは
  絶対パスのまま書く。落とさずに書き切ることを優先する。
- **`path::string()` はロケール依存**（Windows では ACP）。JSON も ImGui も UTF-8 なので、
  `u8string()` を経由して変換する。日本語のパスやマテリアル名で化ける。
- **nlohmann-json は既定で例外を投げる。** 例外を使わない方針なので、
  `json::parse(..., allow_exceptions=false)` で受けて `is_discarded()` を見る。
  値を取り出すときも `is_number()` などで型を確かめてから。
- **読み込みのあとは `PaintMaskStore::RequestResolution` も揃える。**
  揃えないと、次の `ProcessPendingWork` が読み込む前の解像度へ戻そうとして
  全マスクをリサンプルする。
- **保存するのはレイヤーが参照しているペイントマスクだけ。**
  `PaintMaskStore` は一覧を公開していないので、レイヤーから辿って集めている。
- **ファイル内の ID は保存のたびに 1 から振り直す。** 実行中の ID をそのまま書くと、
  削除で番号が飛んだ読みにくいファイルになる。読み込み側で対応表を作って解決する。
- **同じパスの画像は読み直さない**（`TextureLibrary::Load` が既存の ID を返す）。
  `_ORD` のように複数のマップが 1 枚を指すのが普通なので、これが無いと重複する。
- **読み書きはフレームの外で行う。** ダイアログはフレームの中で出してよいが、
  選ばれたパスは保留し、`ProcessPendingFileWork()` が次のフレームの頭で処理する。
  テクスチャの削除も同じ（ディスクリプタを返すので `WaitForGpu` してから）。

### UI の通知とドロップ

- **ImGui はテクスチャの値をそのままバックバッファへ書く。** リニアな内容（EXR）を
  `ImGui::Image` に渡すと極端に暗くなる。一覧に出すものは sRGB へ焼いてから渡す。
- **`DROPFILES` は `shellapi.h` ではなく `ShlObj_core.h` にある**（現行 SDK）。
  `DragQueryFileW` / `DragAcceptFiles` / `DragFinish` は `shellapi.h`。
- **`DragQueryFileW` が返す長さは終端を含まない。** バッファには +1 して渡す。
- **ログのシンクは持ち主より先に外す**（`SetLogSink({})`）。
  `Application` を掴んだままだと、破棄後のログで壊れたポインタを呼ぶ。
- **タブの並びと前面は submit した順で決まる**（ini に配置が無いとき）。
  `ImGui::SetWindowFocus` / `SetNextWindowFocus` や `DockBuilder` のドック順では動かない。
  現行の `terrain_graph_imgui.ini` は作業ディレクトリから読み込まれるため、
  保存済みの配置があると既定レイアウトの見え方が変わる。
  既定の確認は ini の無いディレクトリで行うこと。
- **ステータスバーはドックスペースより前に描く。** `BeginViewportSideBar` は
  メニューバーと同じく作業領域を狭めるので、後に置くとドックがバーの下へ潜る。

### 開発環境（リモートデスクトップ）

- **描画結果の確認は `--screenshot` を使う**: 画面キャプチャが失敗することがある。
  アプリ側でビューポートを PNG に書き出せるので、そちらが確実。
- **32 FPS 上限は正常**: リモート経由だと表示アダプタのリフレッシュレートが 32 Hz。
  垂直同期が効いていれば 32 FPS で頭打ちになる。実機の性能はローカルセッションで見る。
- **Debug 実行時のフレームレート**: GPU ベースバリデーションが有効なため負荷が上がる。
  性能を見るときは Release で確認する。
- **ビルド前に起動中のインスタンスを閉じる**: exe がロックされてリンクに失敗する。
