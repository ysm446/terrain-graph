# file-format — プロジェクトとマテリアルのファイル形式

作成日時: 2026-08-31 15:12
更新日時: 2026-12-25 22:30

## Mountain（山岳ソース）

`kind: "mountain"`（NodeKind 58）。入力なし、`Result`（Material）を出す。地形の実寸は Heightmap と同じ `scale` に置く。省略時は一辺 4000 m、換算幅 1200 m。`layer` は既存の有効状態などを保存するが、生成の形はノード直下の `mountain` が決める。

| キー | 既定値 | 範囲・意味 |
| --- | --- | --- |
| spacing | 1200 | 50〜16000 m、起伏の基準間隔 |
| ridge | 0.8 | 0〜1、尾根の強さ |
| sharpness | 1.8 | 0.5〜4、山頂の絞り具合 |
| direction | 0 | −180〜180 度、0 は X 方向 |
| elongation | 1.8 | 1〜5、指定方向への伸長倍率 |
| warp | 0.65 | 0〜1.5、尾根のうねり |
| detail | 0.45 | 0〜0.8、細部の振幅減衰率 |
| seed | 1 | 整数 0〜65535、形を再現するシード |

同じ設定・シード・解像度で再生成できる。非周期の勾配ノイズに座標の歪みと多段の尾根を重ねる。侵食のシミュレーションは含めず、後段の侵食ノードで行う。GPU の評価は既存のタイル矩形・出力全体の解像度を使い、法線は既存の勾配計算と RNM 合成を通る。

## 大気散乱スカイと作業環境（シーン版3）

.tgscene版3は従来のcomponents（地形・雲）に加え、atmosphereに大気散乱スカイの固定ID参照を持つ。.tgatmosphereはformatがterrain-graph.atmosphere-sky、versionが1、uid・name・settingsを持つ。settingsはazimuth、elevation（ラジアン）、illuminance（大気圏外照度lux）、density、mie、eccentricity、altitude、groundAlbedo、lowerHemisphere、skylightIntensity。雲の形・分布・動きと露出は含めない。

シーンにはIBLのskies・activeSky、preview.lightingMode、preview.lightを保存しない。IBLアセットは従来の.tgskyのまま、ルートのproject.tgprojのworkEnvironment.skyから参照する。workEnvironment.lightingModeに表示環境、lightに作業用ライトを保存する。露出・カメラ・描画品質はシーンのpreviewに残す。

版1・版2の読み込みは維持する。版2のシーン保存と版1の明示的な部品分離では、元の大気・太陽設定から同じフォルダにスカイを生成する。更新済みのスカイとグラフは保存前バックアップを取り、シーン保存失敗時に元へ戻す。作業設定も復元する。既存アセットの固定IDは維持し、スカイの欠落時はシーン読み込みを中止する。未配置グラフだけの保存ではシーンのスカイを更新しない。

## コンポーネント参照シーン（版2）

.tgscene版2はcomponentsに `{ "role": "terrain" または "cloud", "asset": { "uid": 固定ID, "path": ルート相対パス } }` を保存する。グラフと資源参照表は.tgterrain / .tgcloudへ分離し、天球とカメラ・見え方はシーンが参照・保持する。旧版1も継続して読み書きする。詳細は[コンポーネント分離](../design/project-workspace.md)を参照。

グラフ内のIDは各ファイル内で独立。実行時のcomponentフィールドは編集領域の識別用で、アセット内には保存しない。ペイント参照はsourceの固定IDで解決する。

## プロジェクトルート方式（2026-09-13）

新しい通常保存はルート直下のproject.tgproj（terrain-graph.workspace、版1）と、任意の場所の.tgscene（terrain-graph.scene、版1）を分離する。共有.tgmat・.tgsky・.tgmodelと元画像/FBXの.metaを固定IDで参照する。[新形式の設計](../design/project-workspace.md)を参照。以下の埋め込み形式の説明は、旧.tgprojと持ち出し用.tgmatの互換読み込み・開発用書き出しに適用する。


## Model Merge

種類名modelMerge（内部番号48）。追加パラメータは持たず、可変長のinputsとInstancesのoutputsを保存する。読み込み時に全入力IDを復元してからリンクを解決し、既存の接続IDを保って空き入力を末尾の1つへ整理する。

## インスタンスのカリングとプレビュー表示

`modelScatter.maxDistance`はm単位の描画距離（0〜100,000、既定0）。0は制限なし。カリング後のIDや間接描画引数は保存しない。
`preview.shadowCascadeCount`は1〜4（既定4、読み込み時に範囲へ丸める）。`preview.atmosphere.showClouds`は雲と雲影の表示（bool、既定true）。天球の`clouds`やノードの有効状態は変更せず、レンダラへ渡す設定にのみ反映する。キーのない既存ファイルは従来の描画距離無制限・4カスケード・雲表示を維持する。

## Crumblingのポイント間引き

レイヤーの`crumbling.avoidPointOverlap`（bool）にPointsの重なり回避を保存する。新規ノードの既定はtrue。キーのない既存ファイルはfalseで読み、従来の配置を保つ。件数・空間ハッシュ・GPU読み戻し状態は保存しない。

## モデル配置の保存

ノード種類modelScatterはmodelScatter節へmodels（model: モデルID、weight: 出現比率）の配列とseed、scaleMin、scaleMax、alignToNormal、offset、usePointSize、lodを保存する。modelOutputはInstances入力を持つ独立した出力ノード。Points/Instancesの型番号は6/7、ノード種類の内部番号は46/47。CrumblingおよびScatterのPointsは既存3出力の末尾へ追加し、旧ファイルのピンID・リンクを維持する。

models[]へidを追加。配置ノードはこのIDを参照する。旧ファイルでidを持たないモデルは従来どおり配列順に1から採番する。ポイントのGPUデータ自体は保存せず、グラフから再生成する。

## カスケードシャドウ設定

`preview.cascadedShadows`（bool）でCSMを選ぶ。新規プロジェクトの既定値はtrue。キーがない既存ファイルはfalseとして読み、従来の影を維持する。`preview.shadow`は影全体の有効・無効であり、falseならCSMも描画しない。

実装は [src/io/ProjectIo.cpp](../../src/io/ProjectIo.cpp)。**形式を変えたらこの文書も直す。**

## 全体像

| 拡張子 | 内容 | 用途 |
| --- | --- | --- |
| `.tgproj` | プロジェクト全体（グラフ / マテリアル / テクスチャの参照 / プレビュー設定） | 作業の保存と再開 |
| `.tgmat` | マテリアル 1 つ | プロジェクト間で持ち回る（書き出し / 読み込み） |
| `<名前>.assets/paint_NNNN.png` | ペイントマスク | `.tgproj` のサイドカー |

material-mixer 時代の `.mmproj` / `.mmmat` も**読み込みだけ**受け付ける
（形式名 `material-mixer.*` は `terrain-graph.*` へ読み替える）。書き出しは常に新形式。

どちらも **UTF-8 の JSON**。人が読める形（インデント 2）で書き、差分も取れる。

### 3 つの原則

1. **プロジェクトはマテリアルの構造を丸ごと持つ。**
   `.tgproj` を開くのに `.tgmat` は要らない。`.tgmat` はあくまで持ち出し用で、
   プロジェクトが外部のマテリアルファイルに依存することはない。
2. **画像は参照で持つ。** テクスチャの中身はコピーせず、パスだけを記録する。
   パスは**そのファイルからの相対**で書き、プロジェクトごと移動しても壊れないようにする
   （ドライブが違うなど相対にできないときだけ絶対パス）。
3. **手続きで再現できないものだけ画像にする。** ペイントマスクがこれにあたるので、
   サイドカーのフォルダへ 8bit グレースケール PNG で書き出す。

### 共通のヘッダ

```json
{ "format": "terrain-graph.project", "version": 4, "app": "0.1.0" }
```

- `format` — `terrain-graph.project` または `terrain-graph.material`。違えば読み込みを断る。
- `version` — 形式の版。**読み込み側は「ファイルの版 <= 対応版」なら読む。**
  未知のキーは無視し、欠けているキーは既定値（構造体の初期値）で埋める。
- `app` — 書き出したアプリのバージョン。参考情報で、読み込みでは見ない。

### 版の履歴

| 版 | 変更 |
| --- | --- |
| 1 | 最初の形式 |
| 2 | レイヤーのハイトに `gain` を追加し、`base` の意味を変えた（下記） |
| 3 | レイヤーに `kind`（種類）を追加した（下記） |
| 4 | `layers[]` を廃止し、合成の構造を `graph` に一本化した（下記） |

**版を上げる基準は「キーが増えたか」ではなく「既存のキーの意味が変わったか」。**
キーが増えただけなら、古いビルドはそれを無視して正しく読める。意味が変わった場合は、
古いビルドが黙って違う結果を出すので、断れるように版を上げる。

#### 版 2 — ハイトの基準面

版 1 のハイトは `h = base + src * amount` で、`amount` はノイズのパラメータが兼ねていた。
版 2 では基準面 0.5 を挟む `h = base + (src - 0.5) * gain` になり、`gain` が独立した。
理由は [design/compositing.md](../design/compositing.md) を参照。

読み込み時、`gain` が**無ければ版 1 と判断**して次のように移行する。

```
gain  = noise.amount
base' = base + 0.5 * gain     ただしソースが constant のときは base のまま
```

`base + src * gain == base' + (src - 0.5) * gain` なので、**近似ではなく厳密に同じ値**になる。
定数はそもそも `src` の項が無いため、触ると逆にずれる。

版ではなくキーの有無で判定しているのは、版が上がっても移行処理が正しく動くようにするため。

#### 版 3 — レイヤーの種類

レイヤーに `kind`（`surface` / `shape` / `liquid`）が付き、
**高さの合成規則が種類ごとに変わる**（[design/compositing.md](../design/compositing.md) の
「レイヤーの種類」）。`shape` と `liquid` では `height.base` / `blendRange` の
解釈も変わる（持ち上げ / 水位、フェザー）。古いビルドはキーを無視して
全レイヤーをサーフェスとして合成し、黙って違う絵を出すため版を上げた。

`kind` の無い旧ファイルは全レイヤーを `surface` として読む。これは移行ではなく
そのままの意味（版 2 以前にはサーフェスしか無い）。

あわせて `height.texture`（レイヤー直結のハイトマップ。スカラーのマップと同じ
「テクスチャ + チャンネル」の組）と `wrapToUnderlying`（下地に沿わせる。
サーフェスのコーティング）が増えた。どちらもキーの追加だけなので版は分けない。

#### 版 4 — レイヤー廃止（グラフへの一本化）

合成の構造は `graph` 節だけが持ち、`layers[]` は書かなくなった。
古いビルドは版 4 のファイルに `layers` を見つけられず**黙って下地 1 枚に
落ちる**ため版を上げた。読み込み側の扱い:

- 版 4 以降: `graph` 節が唯一の合成。無ければ既定（ベース → 出力）へ戻す。
- 版 3 以前: グラフ節の `apply`（当時の「プレビューに適用」）がオンで保存されて
  いれば `graph` を、そうでなければ **`layers[]` を同じ見た目のまま
  「下地」チェーンへ移行**して読む（当時プレビューに出ていた側を正とする）。

レイヤー 1 枚ぶんの形（`name` / `kind` / `height` / `mask` など）は
そのまま `graph.nodes[].layer` の形として使われ続けている。
版 2 / 版 3 の移行規則もその中で同じように働く。

マスクのノードは種類ごとの設定を**まとめて全部書く**（種類を変えて戻したときに
値が消えていると驚くため）。

| キー | 使うノード | 中身 |
| --- | --- | --- |
| `map` | `maskImage` | `{ texture, channel }` |
| `fluvial` | `maskFluvial` | `{ curve, threshold, gamma, softness, edgePower, detail, concentration, resolution }` |
| `slope` | `maskSlope` | `{ detail, min, max, gamma, invert }` |
| `levels` | `maskLevels` | `{ black, white, gamma, invert }` |
| `blur` | `maskBlur` | `{ radius, strength, iterations }` |
| `blend` | `maskBlend` | `{ mode, intensity }` |
| `maskPath` | `maskPath` | `{ gamma, invert }` |
| `maskMesh` | `maskMesh` | `{ margin, feather, gamma, invert }`（m。形は繋いだメッシュが持つので保存しない） |
| `path` | `path` | `{ points[], edges[], defaultWidth, defaultFeather, defaultIntensity, nextId }`（下記） |
| `laneMarking` | `laneMarking` | `{ center / edge / lane: { enabled, dashed, width, material }, edgeInset, dashLength, dashGap, lift, uvRepeat, uvAlongU }` |
| `shoulder` | `shoulder` | `{ side（both / left / right）, shape（slope / section）, section: [[across, height], ...], width, crossSlope, stepHeight, stepWidth, uvRepeat, material, boundary: { path, uid } }`（`section` は断面の点（内側の端 (0, 0) を含まない。m）で、無ければ書かない。点が無いのに `section` の形なら `slope` として読む。`boundary` は内側の境界の `.tgboundary`。無ければ書かない） |
| `roadMesh` | `roadMesh` | `{ width, lanesForward, lanesBackward, leftHandTraffic, surfaceOffset, uvRepeat, material }`（`material` は `materials[]` の id、0 ならなし） |
| `roadPath` | `path`, `roadProfile` | `path` は Path と同じ形。`roadProfile` は `{ verticalPoints[], bankPoints[], bankEnabled, designSpeed, friction, smoothBank, bankSmoothDistance }`（下記） |

**マスクの繋ぎ方そのものは `links` にしかない。** レイヤー側の
`mask.source` が `node` のとき、どの op を読むかはコンパイルのたびに決まるので
保存しない（`maskOp` は保存対象外）。
レイヤーノードの `inputs` は Base / Mask の 2 本になったが、**ピンは定義から
再生成する**ので、Mask ピンを持たない古いファイルもそのまま読める
（足りないピンには新しい ID が振られ、リンクの無い入力になる）。

`preview` の `maskSaturationHatch` は、マスクのプレビューで 0 / 1 に
張り付いた所へ斜線を引くかどうか（既定は切）。

`preview.depthOfField` の `miniatureScale` は、被写界深度でシーンの距離に掛ける
縮尺の分母（1 : この値）。既定は 1（実物大）。

ノードごとの設定の意味は [nodes.md](nodes.md) にまとめてある。

マスクのノードは種類ごとに使う設定が違うが、**全部書く**（種類を変えて戻したときに
値が消えていると驚くため）。`curvature` は `{ mode, detail, sensitivity, threshold,
gamma }` で、`mode` は `ridges` / `valleys` / `absolute`。
`height`（Mask Height）は `{ fullRange, min, max, feather, gamma, invert }` で、
`min` / `max` / `feather` はメートル。無ければ既定値（版は上げない）。

レイヤーの `sediment`（`{ emission, emissionTime, detail, iterations, stabilization,
viscosity, convertTerrain, resolution, maskContrast, maskThicknessMeters }`）は
`kind` が `sediment` のノードだけが使う。

レイヤーの `crumbling`（`{ physicsCount, amount, sizeMin, sizeMax, style,
gravity, spread, seed }`）は `kind` が `crumbling` のノードだけが使う。
`style` は `classic` / `polygonal` / `shard`。

レイヤーの `snow`（`{ emission, emissionTime, iterations, settlingPasses,
motionSlopeDegrees, transportRate, surfaceSmoothing, detail, resolution,
maskThresholdMeters, maskFeatherMeters }`）は `kind` が `snow` のノードだけが使う。
無ければ既定値（版は上げない。古いファイルには単に無い）。

レイヤーの `river`（`{ threshold, detail, concentration, resolution, mainWidth, minWidth,
widthExponent, bedDepth, bankWidth, bankHardness, fillWater, minSlope, shoreWidth,
shoreHeight, shoreFeather }`）は `kind` が `river` のノードだけが使う。
長さは m、`threshold` は全セル数に対する割合、`minSlope` は無次元。
無ければ既定値（版は上げない）。

`kind` が `path` のノードは `path` を持つ。`points[]` は
`{ id, u, v, width, feather, intensity, heightOffset }`（`u` / `v` は地形平面の正規化座標、
寸法は m）、`edges[]` は `{ id, from, to, curve, rounding, clothoidRatio, route, maxGrade,
routedFrom, routedTo, waypoints }`（点の `id` を指す。from → to が向き。`curve` は
`line` / `quadratic` / `cubic` / `clothoid`、`rounding` と `clothoidRatio` は 0〜1。
無ければ直線）。経路探索の `route` は `none` / `road` / `flow`（無ければ `none`）、
`maxGrade` は許容勾配（%）、`routedFrom` / `routedTo` は計算したときの両端 `[u, v]`、
`waypoints` は内部点 `[u0, v0, u1, v1, …]`（両端を除く）。`route` が `none` なら書かず、
`routedFrom` / `routedTo` が揃っていなければ未計算として読む（内部点は捨てる）。
幅の上書きは `overrideValues`（真のときだけ書く）と `width` / `feather` / `intensity`
（そのエッジの上で一定にする値）。
`nextId` は点とエッジの次の ID（パスの中でだけ一意）。端点の無いエッジは読み捨てる。
無ければ空のパス（版は上げない）。

`kind` が `roadPath` のノードは、平面の点とエッジを `path`（上と同じ形）に、縦断とバンク角を
`roadProfile` に持つ。`verticalPoints[]` は `{ id, u, vcl, offset }`（`u` は線形の道のりの割合 0〜1、
`vcl` は縦断曲線長 m、`offset` は高さのずれ m）、`bankPoints[]` は `{ id, u, designSpeed, manual, angle }`
（`designSpeed` は km/h、`manual` と `angle`（°、正で左が上がる）は手動のときだけ書く）。
`designSpeed` / `friction` / `bankSmoothDistance`（m）は線形全体の値。ポイントの `id` は `path.nextId` と
同じ番号の空間から振る（読み込みで `nextId` をポイントの ID より大きくする）。
`roadProfile` が無ければ縦断もバンク角も無い線形として読む（版は上げない）。
古いビルドでは `roadPath` は定義の無いノード（Missing）として保存名ごと残る。

レイヤーの `blur`（`{ radius, strength, iterations }`）は
`kind` が `blur` のノード（Heightmap Blur）だけが使う。無ければ既定値。

プレビュー設定の `shape`（形状）と `materialUvScale`（UV スケール）は**廃止した**。
ジオメトリは平面 1 種類、合成結果は等倍で貼るだけになったため。
古いファイルのキーは読み飛ばす（版は上げない）。

`normalStrength`（法線の強さ）は**廃止した**。法線は地形の実寸から作るので、
無次元の強さを持つ意味が無くなった。読み込み時は無視し、保存でも書かない。
**版は上げない。** キーが消えるだけで既存のキーの意味は変わらず、
古いビルドが新しいファイルを読んでも既定値 1.0 として従来どおり動く。

## `.tgproj`

```
{
  format / version / app
  textures[]      画像への参照。id は 1 から振り直した通し番号
  materials[]     マテリアルの中身。テクスチャは textures の id で参照する
  paintMasks[]    ペイントマスク。実体はサイドカーの PNG
  paintResolution ペイントマスクの解像度（全マスク共通）
  graph{}         ノードグラフ（合成の構造はここだけが持つ）
  skies[]         天球。ビューポートの環境
  activeSky       ビューポートに適用している天球（skies の添字）
  preview{}       カメラ / ライト / 露出 / 被写界深度 / トーンマップ / 形状など
}
```

### 天球

```json
"skies": [
  {
    "name": "夕焼け",
    "source": "hdri",              // procedural / hdri
    "hdri": "../../assets/hdr/pink_sunrise_4k.hdr",   // 使わなければ null
    "skyLuminance": 12000.0,       // この HDRI の空を何 cd/m^2 とみなすか
    "iblIntensity": 1.0,
    "procedural": { "zenithColor": [...], "horizonColor": [...],
                    "groundColor": [...], "intensity": 12000.0 }
  }
]
```

`skyLuminance` は**天球ごとに持つ**。HDRI は絶対輝度で較正されていないため
基準を外から与える必要があり、その値はファイルごとに違う。

`procedural` は `source` が `hdri` のときも書く。ソースを切り替えたときに
手で入れ直さなくて済むようにするため。

**`skies` が無いプロジェクトは、`preview` の `hdri` / `hdriSkyLuminance` /
`iblIntensity` / `sky` から天球を 1 つ作って読み込む**（天球を入れる前の形式）。
新しく保存すると `skies` の形に移る。

**id は保存のたびに 1 から振り直す。** 実行中の ID をそのまま書くと、
削除して番号が飛んだファイルになり読みにくい。読み込み側は
ファイル内の id → 実行時の ID の対応表を作って解決する。

参照できないものは `null` で表す（`"material": null` は「マテリアルなし」）。

```json
"textures": [
  { "id": 1, "name": "T_Gravel_D.png", "path": "../../assets/textures/T_Gravel_D.png" }
]
```

`name` は一覧に出す表示名で、変えてもファイル名は変わらない。

### マップの参照

マテリアルの `flipNormalGreen` は法線マップの規約（緑の向き）。
**既定は true = OpenGL 規約**（緑を反転して読む）。無ければ true として読む。

RGB をそのまま使うマップ（ベースカラー / 法線）はテクスチャ参照を直に書く。
スカラーのマップは「テクスチャ + 読むチャンネル」の組で書く
（Megascans の `_ORD` のように 1 枚へ詰めたテクスチャを使うため）。

```json
"maps": {
  "baseColor": 1,
  "normal": 2,
  "roughness":         { "texture": 3, "channel": "g" },
  "metallic":          { "texture": null, "channel": "r" },
  "ambientOcclusion":  { "texture": 3, "channel": "r" },
  "height":            { "texture": 3, "channel": "b" }
}
```

### ペイントマスク

```json
"paintMasks": [ { "id": 1, "resolution": 1024, "file": "paint_0001.png" } ]
```

`file` はサイドカーのフォルダ `<プロジェクト名>.assets/` からの相対名。
プロジェクト名から場所が決まるので、フォルダのパスは記録しない。

- 保存のたびに `paint_*.png` を書き直す。**消すのは自分が書いた名前だけ**で、
  同じフォルダの他のファイルには触らない。
- 書き出すのは**グラフのノードが参照しているマスクだけ**。どのノードからも
  参照されていないマスクは、次に開いたとき出てこない。

### ノードグラフ

`graph` 節。**合成の構造はここだけが持つ**（版 4。旧 `layers[]` は
読み込み時にグラフへ移行する。「版 4」の項を参照）。設計は
[design/node-graph.md](../design/node-graph.md) を参照。

```json
"graph": {
  "nodes": [
    { "id": 1, "kind": "surface", "position": [60.0, 120.0],
      "inputs": [2], "outputs": [3],
      "layer": { /* レイヤー 1 枚ぶんの形（name / kind / height / mask …） */ } },
    { "id": 4, "kind": "output", "position": [420.0, 120.0],
      "inputs": [5], "outputs": [] }
  ],
  "links": [ { "id": 6, "start": 3, "end": 5 } ]
}
```

- ノード・ピン・リンクは**共通の単一 ID 空間**。`inputs` / `outputs` はピン ID の
  並びで、ピンの型やラベルはノードの定義から再生成する（ファイルには書かない）。
- `kind` は名前で書く（`surface` / `shape` / `liquid` / `heightmap` /
  `heightmapBlur` / `maskImage` / `maskFluvial` / `maskSlope` / `maskLevels` /
  `maskBlur` / `maskBlend` / `output`）。知らない種類のノード（廃止した種類、
  または新しい版で増えた種類）は捨てずに、ピンを持たない「扱えないノード」として
  読み込み、エディタでエラー色で表示する。保存時は元の `kind` 名のまま書き戻す。
  そのノードに繋がっていたリンクはピンが無いので消える。
  廃止済みの名前: `cloudLine` / `cloudSpheres` / `cloudEllipsoid` / `cloudReplicate`（2026-09-12）。
- レイヤー設定を持つノード（surface / shape / liquid / heightmap /
  heightmapBlur）は `layer` に
  旧 `layers[]` の要素と同じ形を持つ。テクスチャ / マテリアル / ペイントの参照も
  同じ対応表で解決する。
- `links` の `start` は出力ピン、`end` は入力ピン。ピンが無い・型が合わない
  リンクは読み込みで捨てる（捨てた本数をログに警告する）。

#### 手で書くグラフ（ピン ID を省く書き方）

人や LLM がグラフを書くときは、ピン ID を振らずに**ノード ID とピン名**で繋げる。
読み込み（`io::NormalizeGraphJson`）が保存と同じ正規の形に直すので、
`.tgterrain` / `.tgcloud` / `.tgproj` のどれでも使える。**保存は常に正規の形**
（ピン ID の `inputs` / `outputs` と `start` / `end`）で書き戻す。

```json
"graph": {
  "nodes": [
    { "id": 1, "kind": "heightmap", "layer": { … } },
    { "id": 2, "kind": "lake" },
    { "id": 3, "kind": "output" }
  ],
  "links": [
    { "from": [1, "Result"], "to": [2, "Base"] },
    { "from": [2, "Result"], "to": [3, "Material"] }
  ]
}
```

- `inputs` / `outputs` を省いたノードには、定義のピンの数だけ新しい ID を振る。
  書いてあればそのまま使う。
- `from` は出力ピン、`to` は入力ピンを `[ノード ID, ピン名 か 番号]` で指す。
  ピン名はエディタに出るラベル（`Water Level` など）で、大文字小文字・空白・`_`・`-`
  を無視して比べる（`waterLevel` / `water_level` も同じ）。番号は同じ向きのピンの中での
  0 始まりの順番。
- Cloud Merge / Model Merge の可変入力は `Shape 3` / `Instances 3`（1 始まり）
  または番号で指せ、足りないピンは足す。
- `id` を省いたリンクには新しい ID を振る。`from` / `to` と `start` / `end` は
  1 本のリンクの中で混ぜてもよい。
- 解決できないリンク（無いノード・無いピン名）は、そのノードにあるピン名を添えて
  ログに警告し、捨てる。
- ノードの設定を省いた値は既定値で埋まる（どの種類も既定値を持って読む）。
- `.tgterrain` のヘッダで必須なのは `format`（`"terrain-graph.terrain-graph"`、雲は
  `"terrain-graph.cloud-graph"`）・`version`（1）・`graph`。`--open-graph` やアセットブラウザで
  開くには `uid`（`{XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX}` の大文字の GUID）も要る。
  `textures` / `materials` / `models` / `paintMasks` は参照が無ければ省いてよい。
- 地形の実寸は、チェーンの先頭の Heightmap ノードの `scale`（`size` / `height` /
  `baseElevation`、m）が決める。ヘッダの `geometry`（`planeSize` / `displacementScale`）は
  プレビューの設定で、ノードが `scale` を持てばそちらで上書きされる。
- 合成のノード（Surface など）の Mask ピンに繋ぐと、`layer.mask.source` はファイルの値に
  関わらずノードのマスクになる。繋がなければ `layer.mask` の設定がそのまま効く。
- レイヤーの `channels` は、そのレイヤーが書き込むチャンネル（`baseColor` / `normal` /
  `surface` / `height` の部分集合）。色だけを塗り分けるレイヤーは `height` を外すと起伏を変えない。
- Mask Height の `height.min` / `max` は、地形の一番低い所（ハイト 0）からの高さ（m）。
  `scale.baseElevation`（最低標高）は含まない。
- シーンの部品（`.tgterrain` / `.tgcloud`）を展開するとき、ノード・ピン・リンクの ID は
  **先に読んだ部品と重ならない限りファイルの値のまま**使い、重なったものだけ振り直す。
  地形 / 雲グラフをシーンに重ねて開くとき（アセットブラウザ・`--open-graph`）も、
  残す部品と重ならない限り同じ。ログや評価のレポートに出るノード ID は、手で書いた
  ファイルの ID と一致する。
- 版 3 のファイルには `apply`（当時の「プレビューに適用」）がある。
  読み込みの分岐だけに使い、書き出しはしない。

### 列挙は名前で書く

数値ではなく名前で書く。ファイルを直接読んだときに意味が分かるようにするため。

| 種別 | 値 |
| --- | --- |
| チャンネル指定 | `r` / `g` / `b` / `a` |
| レイヤーの種類 | `surface` / `shape` / `liquid` / `blur` / `sediment` |
| ハイトのソース | `constant` / `noise` / `texture` |
| ノイズ | `fbm` / `ridged` / `worley` |
| マスクのソース | `constant` / `noise` / `texture` / `height` / `slope` / `curvature` / `cavity` / `paint` / `fluvial` |
| 川筋の出力カーブ | `log` / `threshold` / `linear` |
| 書き込むチャンネル | `["baseColor", "normal", "surface", "height"]`（配列） |
| トーンマップ | `none` / `reinhard` / `aces` |

知らない名前が来たら既定値に落とす。

## `.tgmat`

マテリアル 1 つぶん。中身は `.tgproj` の `materials[]` の要素と同じで、
**テクスチャ参照だけが id ではなく相対パス**になる。

```json
{
  "format": "terrain-graph.material",
  "version": 3,
  "name": "砂利",
  "baseColorTint": [1.0, 1.0, 1.0],
  "roughness": 0.5, "metallic": 0.0, "ambientOcclusion": 1.0,
  "maps": {
    "baseColor": "../../assets/textures/T_Gravel_D.png",
    "normal":    "../../assets/textures/T_Gravel_N.png",
    "roughness": { "texture": "../../assets/textures/T_Gravel_ORD.png", "channel": "g" }
  }
}
```

不透明度（アルファ抜き）は `blendMode`（`opaque` / `masked` / `translucent`）、`maskThreshold`（切り抜きのしきい値）、
`opacity`（マップが無いときの不透明度）と `maps.opacity`（MapSlot）。キーは road-material-editor の `.tgmat` と同じ。
不透明度のマップが無ければベースカラーのアルファを使う。`blendMode` が無い旧版は `alphaCutoff`（0 より大きければ
`masked` で、その値がしきい値）として読み、保存では `alphaCutoff` を書かない。`mapUvSets` は読まない（terrain-graph の
モデルは UV を 1 組しか持たない）。

マテリアルグラフを使うときは `maps` の代わりに `graph` を書く（[material-graph.md](../design/material-graph.md)）。
プロジェクトの `.tgmat`（`terrain-graph.material-asset`）では uid と、ルートからのパスの組になる。

```json
"graph": { "uid": "{...}", "path": "MaterialGraphs/brick.sgraph" }
```

`graph` があれば `maps` は書かない。グラフに繋いでいないチャンネルは、`roughness` などの値を使う。
グラフのファイルが見つからなければ、テクスチャやモデルと同じくシーンを開かない。

読み込むと、参照している画像をテクスチャライブラリへ読み込み、
マテリアルを 1 つ**追加**する（既存のマテリアルには触らない）。
**同じパスの画像はすでに読み込んでいれば読み直さない。**
`_ORD` のように複数のマップが同じファイルを指していても 1 枚で済む。

## `.tgboundary`

境界マテリアル（`terrain-graph.boundary-material-asset`、road-material-editor と同じ形）。路肩の内側の境目の形を決める。

```json
{
  "format": "terrain-graph.boundary-material-asset", "version": 1, "uid": "{...}",
  "name": "asphalt-boundary",
  "mask":   { "path": "BoundaryMaterials/boundary-textures-v1/asphalt-soil-mask.png", "uid": "{...}" },
  "height": { "path": "BoundaryMaterials/boundary-textures-v1/asphalt-soil-height.png", "uid": "{...}" },
  "width": 1.0, "repeat": 1.0, "depth": 0.058, "heightCenter": 0.5, "alongU": false, "invertMask": false
}
```

`mask` / `height` は画像への参照（ルートからの相対パスと `.meta` の ID）。`width` は境界の幅、`repeat` は道に沿って
模様が 1 周する長さ、`depth` は凹凸の深さ（どれも m）。マスクとハイトは R を読む。ワークスペースは `.tgboundary` を
ネイティブのアセット（本文に ID を持つ）として索引し、アセットブラウザにも出す。

## ノードカタログ（`--dump-catalog`）

グラフを書くための資料。ノードの定義表（`graph::NodeDefinitions`）・保存処理・プロパティ UI から作るので、
コードとずれない。アプリを非表示で起動して UI を描き、書いたら終了する（Debug で約 100 秒）。

```
terrain_graph.exe --dump-catalog path/to/catalog.json
```

```json
{
  "format": "terrain-graph.node-catalog", "version": 1,
  "valueTypes": ["Material", "Mask", "Path", "Volume", "CloudShape", "Points", "Instances", "Wind", "RoadPath", "Mesh"],
  "nodes": [
    { "kind": "maskHeight", "title": "Mask Height",
      "inputs":  [ { "name": "Base", "type": "Material" } ],
      "outputs": [ { "name": "Mask", "type": "Mask" } ],
      "defaults": { "height": { "min": 0, "max": 1000, "feather": 0, "gamma": 1, … }, … },
      "enums": { "blend.mode": ["add", "multiply", "min", "max", "subtract"], … },
      "parameters": {
        "height.feather": { "label": "フェザー", "type": "float", "min": 0, "max": 1000,
                            "default": 0, "unit": "m", "logarithmic": true, "tooltip": "…" },
        "height.invert":  { "label": "反転", "type": "bool", "default": false, "tooltip": "…" }
      } },
    { "kind": "maskBlend", …, "unmappedRows": ["種類"] }
  ]
}
```

- `kind` はファイルの `kind`、`description` は何をするノードかの一文（追加メニューと同じ文）。
  ピンの `name` はリンクの `from` / `to` に書く名前。リンクは同じ `type` どうしだけ繋がる。
  `variadicInputs: true` の種類は入力を番号付きで足せる。
- `defaults` はそのノードを新しく置いたときの設定を、保存と同じ形で書いたもの。
  ファイルで省いたキーはこの値になる。レイヤーとマスクのノードは保存では全種類ぶんの設定の塊
  （`layer.crumbling`、`flowline` など）を書くが、カタログでは UI の行が 1 つも無い塊を除く
  （除いた塊も省けば既定値になる）。`layer.kind` はノードの種類で決まり、読み込みで使わないので出さない。
- `enums` は `defaults` の中の列挙のキー（`.` 区切りのパス）と、取れる値。保存処理の
  `EnumName` に渡った名前の表のうち、既定値と一致するものから作る。配列のキー
  （`layer.channels`）は、その値の部分集合を書く。`EnumName` を通さずに書いている設定
  （道路の線形や区画線の種類など）と、既定で書かれない値は出ない。
- `parameters` はプロパティ UI の行（`ui::Property*`）から取った、キーごとの表示名・型
  （`float` / `int` / `bool` / `enum` / `color`）・範囲（`min` / `max`）・既定値・単位（書式の
  `"%.1f m"` から取る）・説明。**範囲は UI の範囲で、エディタでノードを選ぶとこの範囲へ丸まる。**
  - `default` は新しく置いたときの値（`defaults` と同じ）。UI の既定値の印（リセット）が
    別の値なら `uiResetValue` に出す。
  - `rangeDependsOn` は、範囲がほかの数値の設定で変わる行と、その設定のキー
    （例: `scale.height` の上限は `scale.size` の半分。出ている `max` は既定のサイズでの値）。
    `rangeVaries: true` は、オン・オフや列挙の切り替えで範囲が変わる行。
  - 取り方: 見えないウィンドウでノードの複製の設定を描き、ヘルパーに渡った値を記録する。
    行と保存のキーは、値を少し動かして書き出し（`io::WriteNodeJson`）のどこが変わるかで
    対応づける。オン・オフと列挙を切り替えた状態も 2 段まで辿り、条件付きで出る行も拾う
    （種類ごとに 80 状態まで）。`rangeDependsOn` は、置いたときの状態で数値の行を 1 つずつ
    端の値にして描き直して求める。
  - `unmappedRows` は保存のキーに対応づけられなかった行の表示名。UI が一時的な値を介して
    描く行（多くは列挙で、値は `enums` にある。解像度の選択肢など数値の選択肢は出ない）と、
    保存しない表示の設定。
- 表示名や説明は日本語（UTF-8）。Python で読むときは `PYTHONIOENCODING=utf-8` で出力する。

## 評価レポート（`--evaluate-report`）

UI を見ずにグラフを確かめるための出力。スクリプトや LLM がグラフを書いて評価させ、
結果を読んで直す、という使い方を想定する。

```
terrain_graph.exe --project path/to/scene.tgscene [--open-graph path/to/graph.tgterrain]
                  --evaluate-report path/to/report.json [--report-thumbnail path/to/thumb.png]
```

- シーン（`.tgscene` / `.tgproj`）を開き、`--open-graph` があればその地形 / 雲グラフを
  シーンの上で開く（アセットブラウザで開くのと同じ一時プレビュー）。
- 評価が**落ち着くまで**待ってから書いて終了する。落ち着いたとみなすのは、本体の評価が
  グラフの今の版に追いつき、後処理（侵食など）・雲と雪煙のマスク・配置の点の数の
  読み戻しがすべて済んだ状態が 10 フレーム続いたとき。600 秒で打ち切る（`timedOut`）。
- `--report-thumbnail` は、ビューポート（UI なし、長辺 512 px）の PNG。
- 終了コードは 0: 問題なし、2: `errors` がある（時間切れを含む）、1: レポートを書けなかった。
- ウィンドウは開く。検証では `Start-Process -WindowStyle Hidden` で起動する（最小化すると描画が止まる）。

```json
{
  "format": "terrain-graph.evaluate-report", "version": 1,
  "ok": true, "timedOut": false, "frames": 17, "seconds": 25.5,
  "scene": "data/Scenes/albura-pass/albura-pass.tgscene",
  "errors":   [ { "node": 9001, "message": "扱えないノードの種類: fooBar" } ],
  "warnings": [ { "message": "ノード 8（heightmap）に出力ピン \"Heights\" がありません（あるのは: Result）" } ],
  "terrain": {
    "sizeMeters": 6720, "heightMeters": 1530, "baseElevationMeters": 1797, "resolution": 4096,
    "location": { "latitude": 46.59, "longitude": 9.84 },
    "heightfield": { "resolution": 512, "min": 0.001, "max": 0.998, "mean": 0.484,
                     "minElevationMeters": 1798.6, "maxElevationMeters": 3324.3 }
  },
  "counts": { "nodes": 167, "terrainNodes": 165, "cloudNodes": 2, "links": 237, "instances": 69527,
              "meshNodes": 3, "meshVertices": 129826, "meshTriangles": 200528 },
  "scatters": [ { "node": 169, "source": 103, "outputs": [162], "models": 3,
                  "candidates": 2822400, "instances": 18796 } ],
  "nodes": [ { "id": 605, "kind": "roadMesh", "component": "terrain",
               "stats": { "lengthMeters": 8077.1, "vertices": 56406, "triangles": 96684 } } ],
  "log": [ { "level": "warn", "message": "…" } ],
  "thumbnail": "D:/…/thumb.png"
}
```

- `errors`（`ok` を偽にする）: 時間切れ、シーンを読めない、扱えない種類のノード、循環、
  道路 / 路肩 / 区画線を作れない、見つからないテクスチャ、マテリアルとモデルの読み込みエラー、
  読み込みから評価までに出たエラーのログ。
- `warnings`: 警告のログ（捨てたリンクなど）、起伏の無い地形、点が残らない配置、
  モデルを選んでいない配置、**読み込みで読まなかった / 直した設定**、**UI の範囲の外の値**。
  - 読み込みの問題は `{ "node", "path", "message" }`。読んだ設定を書き戻してファイルの値と
    比べて求める（知らないキー、範囲外で丸めた値、使えない列挙名、型違い）。書き戻しに無い
    キーは、値を変えて読み直して結果が変わらないときだけ「知らないキー」とする（既定値のときは
    書かないキーがあるため。`scale.baseElevation` が 0 など）。
    例: `{"node": 33, "path": "blend.mode", "message": "値 \"multipy\" は使えないので \"multiply\" にした"}`。
  - 範囲の外の値は、カタログの `parameters` と同じ UI の行で調べる。読み込みでは丸めないが
    エディタでノードを選ぶと丸まる値。
    例: `{"node": 96, "path": "height.feather", "message": "「フェザー」の値 -50 は範囲 0〜1000 の外（エディタで開くと丸まる）"}`。
- `node` はファイルのノード ID。`nodes` には全ノード（`id` / `kind` / `component`、
  レイヤーを持つノードは `name`、あれば `bypass` / `errors` / `stats`）を並べる。
- `terrain.heightfield` は評価器が CPU へ写した 512² の縮小ハイト（0〜1）から求めた範囲。
  標高は `baseElevationMeters + 値 × heightMeters`。
- `scatters[].instances` は間引いた後に残った配置の数、`candidates` は候補の数。

## 壊れたファイルの扱い

例外は使わないので、失敗はすべて戻り値とログで表す。

- JSON として読めない / `format` が違う / 版が新しすぎる → **何も変更せずに断る。**
- 画像が見つからない → **警告を出して読み込みを続け、参照は「リンク切れ」として残す。**
  テクスチャライブラリにパスと名前だけの項目（`LibraryTexture::missing`）を作り、
  マテリアルやノードの割り当てはそこへ繋いだままにする。合成では「なし」と同じに
  扱われる（SRV インデックスが無効値になる）。**保存すると元のパスがそのまま書き出される**
  ので、別の環境で開いて保存しても参照は失われない。
  繋ぎ直しはテクスチャ一覧の右クリック（ファイル指定 / 元の場所から読み直す /
  フォルダ指定でまとめて）から行い、ID を保ったまま中身だけが入る。
- 値の型が食い違っている → その項目だけ既定値に落とす。
- レイヤーが 1 枚も無い → 下地を 1 枚だけ置く（空のスタックは操作の起点が無い）。

## モデルアセット

`models[]` は任意の追加キー。旧ファイルで省略されていれば空一覧となる。各要素は `name`、プロジェクト基準の相対 `path`（FBX）、`materials[]` を持つ。マテリアル参照は同じプロジェクトの `materials[].id`、未割り当てはnull。元のFBXはコピーせず参照する。

FBXからLODGroupの各段階・UV0・法線・マテリアルスロットを再構築する。単位はm、軸は右手系Y-upへ変換し、ノード階層・ジオメトリ変換を頂点へ反映する。UVはVを反転してDirectXの画像座標へ合わせる。寸法は全LODの包囲箱。元ファイルが無い場合も名前・パス・割り当ては保存し直せる。自動生成LODや配置インスタンス、スキニングはこの形式に含まない。

依存はvcpkg manifestとローカルoverlay port `ports/ufbx` でufbx 0.17.1へ固定し、配布アーカイブのSHA512を検証する。座標変換の根拠: [ufbxの座標系仕様](https://ufbx.github.io/elements/nodes/#coordinate-spaces)。

検証用起動引数は `--import-model <FBX>`、`--preview-model <0始まりのモデル番号>`、`--preview-model-lod <LOD番号>`。`--screenshot-ui` または `--save-project` と組み合わせて表示・保存往復を検証できる。
