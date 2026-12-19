#pragma once
#include "../../shaders/CloudLimits.hlsli"

#include "compositor/MaterialLayer.h"
#include "compositor/MaskGraph.h"
#include "graph/Path.h"
#include "graph/RoadMarking.h"
#include "graph/RoadMesh.h"
#include "graph/RoadPath.h"
#include "ui/Localization.h"

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <unordered_map>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

// ノードグラフのデータモデル。terrain-editor から「仕組み」を移植したもの。
//
//   - ノード・ピン・リンクは共通の単一 ID 空間から採番する
//     （imgui-node-editor の NodeId / PinId / LinkId にそのまま流用できる）。
//   - ノードの設定は種類ごとの構造体を std::variant で持つ。
//     terrain-editor の「全種類の設定を 1 構造体に持つファット構造体」はやめた。
//   - 評価は既存の GPU 評価器を使う。グラフは CompileLayers() でレイヤー列
//     （下から上）へ落とし、MaterialStack として評価する。
//     見た目はレイヤー時代と完全に一致する。
//
// UI / D3D12 には依存しない（compositor のデータ構造にだけ依存する）。
namespace tg::graph {

using GraphId = int;

enum class PinKind : uint32_t {
    Input,
    Output,
};

// ピンを流れる値の型。同じ型どうしだけ接続できる。
enum class ValueType : uint32_t {
    Material = 0,
    // マスク（0〜1 の 1 チャンネル）。レイヤーの「どこに乗せるか」を外から与える。
    Mask = 1,
    // パス（地形の上に引いた向き付きの線）。Path ノードが出し、Mask Path が読む。
    Path = 2,
    Volume = 3,
    // 4 は廃止した Cloud Line。番号は再利用しない。
    CloudShape = 5,
    Points = 6,
    Instances = 7,
    // 風の場（Wind Field が出す 3D の速度場）。局所のボリューム計算が境界条件に読む。
    Wind = 8,
    // 道路の線形（Road Path が出す）。Road Mesh が読む。Path とは繋がない。
    RoadPath = 9,
    // CPU で作ったユニークなメッシュ（Road Mesh が出す）。Mesh Output がビューポートへ出す。
    // インスタンス（Instances → Model Output）とは描き方も値の形も違うので分ける。
    Mesh = 10,
};

enum class NodeKind : uint32_t {
    Surface = 0,
    Shape = 1,
    Liquid = 2,
    Output = 3,
    // ハイトマップの読み込み。**入力を持たないソース**で、地形そのものを定義する。
    // 中身はシェイプと同じ（下地への加算）だが、チェーンの先頭に置く前提なので
    // 下地が無く、加算はそのまま地形の形になる。
    Heightmap = 4,
    // ハイトをぼかす加工。合成せず、下地のハイトを分離型ガウスでならす。
    Blur = 5,
    // 画像 1 枚をマスクとして出す**マスクのソース**。入力を持たない。
    MaskImage = 6,
    // 下地の川筋（フロー累積）をマスクとして出す。
    MaskFluvial = 7,
    // 下地の傾斜をマスクとして出す（角度の範囲を 0〜1 へ）。
    MaskSlope = 8,
    // マスクの黒点 / 白点 / ガンマ / 反転。
    MaskLevels = 9,
    // マスク 2 枚の合成。**グラフが合流する唯一のノード。**
    MaskBlend = 10,
    // 土砂を重力で再分配する加工（terrain-editor の Sediment）。
    Sediment = 11,
    // 発生源から岩屑を崩し落とす加工（terrain-editor の Crumbling）。
    Crumbling = 12,
    // ノイズ 1 枚をマスクとして出す**マスクのソース**。入力を持たない。
    MaskNoise = 13,
    // 下地の曲率（周りより高い / 低い）をマスクとして出す。
    MaskCurvature = 14,
    // 雪を降らせ、急な雪面から低い所へ滑らせて積もらせる加工
    // （terrain-editor の Snow）。
    Snow = 15,
    // 下地の標高帯をマスクとして出す。
    MaskHeight = 16,
    // 川筋から河床を掘り、下流へ単調に下がる水面を張る加工。
    // 水面 / 河原 / 水深の 3 つの Mask も出す。
    River = 17,
    // 地形の上に引いた向き付きの線。道路 / 川 / 氷河のような「方向のあるもの」の
    // ガイド。ビューポートで編集する。Base 入力は「どの時点の地形に沿うか」。
    Path = 18,
    // パスの足跡をマスクにする（中心線からの距離を幅とフェザーで 0〜1 へ）。
    MaskPath = 19,
    // 水滴侵食。水滴を落として斜面を下らせ、削って運んで積む加工。
    // 流量（水の通った量）と堆積量の 2 つの Mask も出す。
    Droplet = 20,
    // 散布。単純な形（半球 / 円錐）をばら撒く加工。分布の Mask と、
    // 個体ごとに違う値を持つ Unique Mask も出す（terrain-editor の Scatter）。
    Scatter = 21,
    // パスの閉じた鎖の内側をマスクにする（面。エリア選択）。輪の中の輪は穴。
    MaskArea = 23,
    // マスクをぼかす。境界をなだらかにして、乗せたものを馴染ませる
    // （terrain-editor の Mask Blur）。
    MaskBlur = 22,
    MultiScaleErosion = 24,
    FluvialErosion = 25,
    FlattenBorders = 26,
    SnowCover = 27,
    Cloud = 28,
    CloudOutput = 29,
    CloudLayer = 30,
    Lake = 31,
    MaskFlowline = 32,
    MeanderingRivers = 33,
    // 34〜36、39 は廃止した Cloud Line / Cloud Spheres / Cloud Ellipsoid / Cloud Replicate。番号は再利用しない。
    CloudMerge = 37,
    CloudNoise = 38,
    CloudTransform = 40,
    CloudMapGenerate = 41,
    CloudAnimation = 42,
    CloudShapeGenerate = 43,
    CloudWeatherLayer = 44,
    // 読み込んだファイルにあるが、この版では扱えない種類。ピンを持たず、エラー表示だけする。
    Missing = 45,
    ModelScatter = 46,
    ModelOutput = 47,
    ModelMerge = 48,
    // 雲グラフから地形グラフの結果（Output に繋いだチェーン）を取り出す。入力を持たず、
    // 評価では地形チェーンの先頭の別名として扱う（FindUpstreamNodeForPin が解決する）。
    Terrain = 49,
    // 地形全体の風の場。地表の風速と粉雪の発生量を Mask で出す（Wind 出力は今は繋ぐ先がない）。
    WindField = 50,
    // 稜線から風下へ伸びる雪煙。Source のマスクから帯メッシュを生やして描く（出力を持たない終端）。
    SnowPlume = 51,
    // ハイトの Levels。入力の範囲（自動なら今の最低〜最高）を出力の範囲へ写し直す。
    HeightLevels = 52,
    // 道路の線形。平面は Path と同じ点とエッジ（UV + 地形からのずれ）で、縦断曲線とバンク角を持つ。
    RoadPath = 53,
    // 道路の路面のメッシュ。Road Path の中心線から断面を張る（graph/RoadMesh.h）。
    RoadMesh = 54,
    // ユニークなメッシュ（Road Mesh など）をビューポートへ出す終端。
    MeshOutput = 55,
    // 路肩。Road Mesh（か内側の路肩）の端から外へ張り出す帯。Mesh を受けて、自分の帯を足した Mesh を出す。
    Shoulder = 56,
    // 区画線（白線）。Road Mesh の路面の上に中央線・外側線・車線境界線の帯を足す（graph/RoadMarking.h）。
    // Mesh を受けて、そのまま出す（鎖のどこに挟んでも、線は路面の上に引く）。
    LaneMarking = 57,
    Mountain = 58, // 画像を使わず山岳地形を生成するソース。
    // メッシュ（Road Mesh / Shoulder の出力）の足跡をマスクにする。三角形を地形平面へ投影し、
    // 内側（と余白）を 1 にする。形はアプリが組み立てたメッシュから取る（compositor::MeshFootprintStore）。
    MaskMesh = 59,
    // 道路の均し。地形と道路メッシュ（Road Mesh か Shoulder）を受け、道路に合わせて地形を切土・盛土の
    // 形へ変える。均した地形と、路面の下 / 切土 / 盛土の Mask を出す。
    RoadGrading = 60,
    // ユニークなモデルの配置。位置・方位・倍率を 1 つずつ決めて置く（建物など）。入力を持たず、
    // Instances（Model Output へ）と、敷地の足跡 Pad（Mesh。Grading / Mask Mesh へ）を出す。
    ModelPlace = 61,
};

// ノードをまとめて見せる枠（グループ）。**表示だけ**で、評価には関わらない。
// 中身は「枠の中にあるノード」で決まり、所属の一覧は持たない（枠を動かすと中のノードも動く）。
// ID はノード・ピン・リンクとは別の番号（保存の ID の振り直しやスクリプトに巻き込まれないように）。
struct NodeGroup {
    int id = 0;
    int component = 0;  // 0: 地形グラフ、1: 雲グラフ
    std::string name = ui::Tr("グループ", "Group");  // 作った時点の言語
    // 枠の左上（見出しを含む）と、内側（ノードを置く領域）の大きさ。キャンバス座標。
    float x = 0.0f, y = 0.0f;
    float width = 400.0f, height = 300.0f;
    // 畳んでいるか。畳むと中のノードを描かず、外と繋がるピンだけを持つ 1 個の小さなノードとして出す。
    // 中身は開いていたときの枠の中にあったノードのまま（ノードの位置は持ち続ける）。
    bool collapsed = false;
};

struct PinDefinition {
    PinKind kind = PinKind::Input;
    ValueType valueType = ValueType::Material;
    const char* label = "";
    // 何を繋ぐ / 何が出るか（ノードビューでピンに載せたときのツールチップ）。日本語と英語の対。
    // 空なら型ごとの一般的な説明を出す。
    ui::LocalizedText description = {"", ""};
};

// ノードの静的な定義。種類・保存名・表示名・ピン構成をテーブルで持ち、
// CreateNode() がここからピンを生成する。
struct NodeDefinition {
    NodeKind kind = NodeKind::Surface;
    const char* name = "";   // 保存名（ファイルには enum の数値ではなくこれを書く）
    const char* title = "";  // 表示名
    std::span<const PinDefinition> pins;
    // 何をするノードかの一文（日本語と英語の対）。追加メニュー（「表示名 — 説明」）とノードカタログに出す。
    ui::LocalizedText description = {"", ""};
};

struct Pin {
    GraphId id = 0;
    GraphId nodeId = 0;
    PinKind kind = PinKind::Input;
    ValueType valueType = ValueType::Material;
    std::string label;
};

// --- ノードの設定 ---------------------------------------------------------
//
// ノードを増やすときは、(1) 設定構造体を定義し、(2) NodeSettings へ足し、
// (3) NodeGraph.cpp の定義テーブルへ登録し、(4) 保存とプロパティ UI の
// 対応を足す。それ以外の場所を触る必要がないように保つ。

// ジオメトリの実寸（m）。**ソース（Heightmap / Mountain）だけが持つ。**
//
// 地形の一辺とハイトの換算幅を、読み込み元または生成元のノードで決める。
// プレビュー設定ではなくノードに置くのは、実寸がプレビューの都合ではなく
// 地形そのものの性質だから。生成元の形と実寸は後から調整できる。
//
// **メートルなのはジオメトリだけ。** ハイトは 0〜1 の正規化値のままで、
// heightMeters はその全幅が何 m かを表す（[design/rendering.md]）。
struct TerrainScale {
    float sizeMeters = 1024.0f;
    float heightMeters = 200.0f;
    // ハイト 0 の所の標高（m）。最高地点は baseElevationMeters + heightMeters。
    // 表示（Height Range のラベル）に使うだけで、評価には効かない。
    float baseElevationMeters = 0.0f;
    // 地形の中心の緯度・経度（度。北緯・東経が正）。どこの地形かの記録で、評価には効かない。
    // 範囲は中心と sizeMeters で決まるので、東西南北の端は持たない。hasLocation が false なら持たない。
    // double なのは、float だと経度 138 度で刻みが約 1.5 m になり、入れた値が保存で崩れるため。
    bool hasLocation = false;
    double latitude = 0.0;
    double longitude = 0.0;
};

// サーフェス / シェイプ / 水面 / ハイトマップ。既存のレイヤーそのもの
// （kind も layer が持つ）。scale はソースのときだけ意味を持つ。
struct LayerNodeSettings {
    compositor::MaterialLayer layer;
    TerrainScale scale;
    compositor::MountainParams mountain;
};

// UI・ファイル読み込み・カタログで同じ初期値を使う。
LayerNodeSettings MakeMountainNodeSettings();

// マスクのソース。レイヤーの Mask 入力へ繋ぐと、そのレイヤーは
// **白い所にだけ**乗る。どちらを使うかはノードの種類で決まる。
//   MaskImage   : map（画像 1 枚 + 読むチャンネル）
//   MaskFluvial : fluvial（下地の川筋）
struct MaskNodeSettings {
    compositor::MapSlot map;
    compositor::NoiseParams noise;
    compositor::FluvialParams fluvial;
    compositor::FlowlineParams flowline;
    compositor::HeightParams height;
    compositor::SlopeParams slope;
    compositor::CurvatureParams curvature;
    compositor::LevelsParams levels;
    compositor::BlendParams blend;
    compositor::MaskBlurParams blur;
    compositor::PathMaskParams pathMask;
    compositor::AreaMaskParams areaMask;
    compositor::MeshMaskParams meshMask;
    compositor::WindParams wind;
};

// パス（Path ノード）。点と向き付きのエッジ。中身は graph/Path.h。
struct PathNodeSettings {
    PathSettings path;
};

// 道路の線形（Road Path ノード）。中身は graph/RoadPath.h。平面の点とエッジは Path と同じ型で、
// ビューポートでの編集も Path と共通（EditablePathSettings で取り出す）。
struct RoadPathNodeSettings {
    RoadPathSettings road;
};

// 道路の路面のメッシュ（Road Mesh ノード）。中身は graph/RoadMesh.h。
struct RoadMeshNodeSettings {
    RoadMeshSettings mesh;
};

// 路肩（Shoulder ノード）。中身は graph/RoadMesh.h。
struct ShoulderNodeSettings {
    RoadShoulderSettings shoulder;
};

// 区画線（Lane Marking ノード）。中身は graph/RoadMarking.h。
struct LaneMarkingNodeSettings {
    RoadMarkingSettings marking;
};

// グラフを評価器の入力へ落とした結果。レイヤー列と、マスクの op の列。
struct CompiledGraph {
    std::vector<compositor::MaterialLayer> layers;
    compositor::MaskProgram maskOps;
    // op ごとの出どころ（ノード ID と、そのノードの何番目の Mask 出力か）。
    // 添字は maskOps と同じ。グラフパネルがノードにマスクのサムネイルを出すのに使う。
    struct MaskOpSource {
        GraphId nodeId = 0;
        size_t outputIndex = 0;
    };
    std::vector<MaskOpSource> maskOpSources;
    // レイヤーごとの元ノードの ID（添字は layers と同じ。プレビュー用の塗りレイヤーは 0）。
    // グラフパネルがノードに合成結果のサムネイルを出すのに使う。
    std::vector<GraphId> layerSources;
};

// 雲塊の寸法はワールド座標の m。体積データは描画時に手続き評価する。
struct CloudNodeSettings {
    bool enabled = true;
    float centerX = 0.0f, centerY = 200.0f, centerZ = 0.0f;
    float width = 1200.0f, thickness = 400.0f, depth = 800.0f;
    float extinction = 0.012f;
    float noiseScale = 800.0f;
    int cellCount = 10;
    int noiseType = 0; // 0: Perlin fBM、1: Perlin-Worley。
    float shapeStrength = 0.65f;
    float detailStrength = 0.3f;
    float edgeSoftness = 0.2f;
    bool flatBottom = true;
    float bottomFlatness = 1.0f;
    float indirectLight = 1.0f; // 多重散乱の反射率（0〜1）。
    float ambientLight = 1.0f;
    float scatterSpread = 0.5f; // 多重散乱の広がり（0.05〜0.9）。
    int seed = 1;
    bool animate = false;
    int motionMode = 2; // 0: 雲全体、1: 範囲内の模様、2: 流れながら変化。
    float coverage = 0.6f; // 雲層の雲量。
    float noiseSpeedRatio = 0.75f; // 雲の移動速度に対する模様の速度。
    float windSpeed = 20.0f;
    float windDirection = 90.0f; // 度。0 は +Z、90 は +X。
};

struct CloudMapSettings {
    float width=10000, depth=10000, centerX=0, centerZ=0;
    int pointCount=400, seed=1;
    float connectionDistance=500, bottomHeight=1000, bottomThickness=200;
    float columnsPerKm=2, minGrowth=200, maxGrowth=1200, columnRadius=120;
    float isolatedRadius=100, smoothness=30;
    float maxHeightRatio=0.5f, maxThicknessRatio=0.5f;
    bool showGuides=true, removeIsolated=true;
    bool operator==(const CloudMapSettings&) const = default;
};
// 単独の積雲を生成する（Houdini の Cloud Shape Generate を参考）。
struct CloudShapeGenerateSettings {
    int species=1; // 0: Humilis（扁平）、1: Mediocris（中程度）、2: Congestus（塔状）。
    float centerX=0, centerY=1200, centerZ=0;
    float size=600; // 基本半径（m）。
    float length=1.0f, width=1.0f; // X / Z 方向の倍率。
    float pointSeparation=0.3f; // 球の間隔（基本半径に対する比率）。
    float distortion=0.3f; // 配置の乱れ（0〜1）。
    float flattenBottom=0.3f; // 下側を切り取る割合（0〜0.9）。
    float rotation=0; // 上方向まわりの回転（度）。
    bool randomScale=false;
    float scaleMin=0.7f, scaleMax=1.3f;
    bool secondaryShapes=true;
    int iterations=1; // 二次形状の繰り返し（1〜3）。
    float displacement=0.3f, spread=0.5f;
    float smoothnessRatio=1.0f; // つなぎの滑らかさ（球の半径に対する比率）。
    bool showGuides=true; // 選択中に元形状の球をビューポートへ描くか。
    int seed=1;
    bool operator==(const CloudShapeGenerateSettings&) const = default;
};
// 天候層。雲量・雲種の2Dマップと高さプロファイルで広域の雲を作る。
struct CloudWeatherSettings {
    float centerX=0, centerZ=0;
    float width=30000, depth=30000;
    float bottomHeight=1500; // 雲底高度（m）。
    float maxThickness=5000; // 積乱雲時の最大厚さ（m）。
    float coverage=0.4f; // 雲量 0〜1。Coverage マスクで場所ごとに掛ける。
    float cloudType=0.3f; // 雲種 0: 層雲、0.5: 積雲、1: 積乱雲。Type マスクで掛ける。
    float anvil=0.5f; // 積乱雲上部の横への広がり。
    float wisp=0.5f; // 雲底付近の削りの強さ。
    float streets=0.5f; // 風向に沿った帯状の伸び。
    float variation=0.5f; // 塊ごとの密度差。
    float noiseScale=4000; // 形状ノイズの周期（m）。
    float detailScale=800; // 細部ノイズの周期（m）。
    bool distanceLod=true; // 距離に応じて細部を省き、刻みを伸ばす。
    float farDistance=20000; // 遠景パス（1/4 解像度）の開始距離（m）。0 で無効。
    int noiseType=1; // 0: Perlin fBM、1: Perlin-Worley。
    float detailStrength=0.3f;
    float edgeSoftness=0.1f; // 範囲端のフェード（範囲に対する比率）。
    float extinction=0.008f;
    float indirectLight=1, ambientLight=1, scatterSpread=0.5f;
    int seed=1;
    bool animate=false;
    float loopPosition=0.0f, loopDuration=60.0f; // 再生位置0〜1と1周の秒数。
    float windSpeed=20, windDirection=90;
    bool evolveNoise=false; // 移動に伴い模様を変化させる。
    float noiseSpeedRatio=0.75f; // 雲の移動速度に対する模様の速度。
    bool operator==(const CloudWeatherSettings&) const = default;
};
struct CloudMapGuide {
    struct Point { float x=0,y=0,z=0; };
    struct Edge { uint32_t a=0,b=0; };
    struct Column { Point start,end; };
    std::vector<Point> points;
    std::vector<uint8_t> pointConnected;
    std::vector<Edge> edges;
    std::vector<Column> columns;
    uint32_t edgeCount=0,columnCount=0;
};
struct CloudAnimationSettings {
    float centerX=0, centerZ=0, width=10000, depth=10000;
    float speed=100, direction=90;
    bool evolveNoise=false;
    float noiseSpeedRatio=0.75f;
    bool playing=true;
};
struct CloudTransformSettings { float translateX=0, translateY=0, translateZ=0; bool showGuides=true; };
struct CloudMergeSettings { float smoothness=80; };
struct CloudNoiseSettings {
    int noiseType=0; // 0: Perlin（従来）、1: Perlin fBM、2: Perlin-Worley。
    float scale=500, displacement=120, detail=40, feather=60;
    bool flattenBottom=false;
    float bottomHeight=0, bottomFeather=20;
    float extinction=0.012f, indirectLight=1, ambientLight=1, scatterSpread=0.5f;
    int seed=1;
};
struct CloudPrimitive {
    float centerX=0, centerY=0, centerZ=0, padding=0;
    float radiusX=1, radiusY=1, radiusZ=1, padding2=0;
    GraphId originId=0;
    uint32_t originIndex=0; // 分岐して再マージした元形状を重複させないための識別子。
};
// CPUでの暴走生成を防ぐ作業予算。GPUの配列長とは独立。
inline constexpr size_t CloudShapeMemoryBudget=32*1024*1024;

// 雲出力が未接続でも hasOutput は真。古い雲へ戻らず表示を消す。
struct CompiledCloud {
    std::shared_ptr<const CloudMapGuide> mapGuide;
    bool hasOutput = false;
    std::vector<CloudPrimitive> primitives;
    float smoothness = 0;
    bool shapeOverflow = false;
    CloudNodeSettings cloud;
    CloudAnimationSettings animation;
    float bottomHeight=0, bottomFeather=20;
    bool connected = false;
    GraphId sourceId = 0;
    bool layer = false;
    GraphId maskNode = 0, maskPin = 0;
    float weatherLoopPosition=0.0f, weatherLoopDuration=60.0f;
    bool weather = false; // 天候層。layer も真で照明キャッシュを使う。
    GraphId typeMaskNode = 0, typeMaskPin = 0;
    float cloudType = 0.3f, anvil = 0.5f, wisp = 0.5f, streets = 0.5f, variation = 0.5f;
    float detailScale = 800;
    bool distanceLod = true;
    float farDistance = 20000;
    float weatherBottom = 1500, weatherThickness = 5000; // 球殻の雲底と厚さ。cloud.centerY/thickness は沈み分を含む包囲箱。
};

// 出力。ここに繋いだチェーンがプレビューのマテリアルになる。
struct ModelChoice { uint64_t model = 0; float weight = 1.0f; };
// 配置の倍率の範囲。大きくすると 1 株の画面上の大きさと影の段への重なりが増え、負荷が急に上がる。
inline constexpr float kModelScatterScaleMin = 0.1f;
inline constexpr float kModelScatterScaleMax = 10.0f;
struct ModelScatterSettings {
    std::vector<ModelChoice> models;
    int seed = 1;
    float scaleMin = 0.8f, scaleMax = 1.2f;
    // Scatter の Scale 入力のマスクが 0（黒）の所の倍率（UI では「Scale マスクの最小倍率」）。
    // マスクが 1（白）の所は等倍で、間は線形。1 なら使わない。Scale を繋いでいない点は等倍。
    float sizeAtZero = 1.0f;
    float alignToNormal = 1.0f;
    float offset = 0.0f;
    bool usePointSize = true;
    float maxDistance = 0; // m。0は距離制限なし
    int lod = 0;           // autoLod が偽のときに使う固定の段階
    // 画面上の大きさで LOD を選ぶ。切り替えの画面サイズはモデル側（ModelAsset::lodScreenSizes）に持ち、
    // カメラの画角で距離へ直し、インスタンスの倍率と lodBias を掛けて使う。
    bool autoLod = true;
    float lodBias = 1.0f;
};
// Model Place の 1 つの配置。位置は Path と同じ地形の UV（Heightmap の一辺を変えても同じ場所に留まる）。
struct ModelPlacement {
    float u = 0.5f, v = 0.5f;
    // 接地点（モデルの底面の中心）の標高（m）。地形の最低標高を足した実際の標高で持つ。
    float elevationMeters = 0.0f;
    // 上から見て時計回りの回転（度）。0 でモデルの +X が東、+Z が南。
    float yawDegrees = 0.0f;
    float scale = 1.0f;
};
inline constexpr float kModelPlaceScaleMin = 0.01f;
inline constexpr float kModelPlaceScaleMax = 100.0f;
inline constexpr float kModelPlacePadMarginMax = 200.0f;
inline constexpr size_t kModelPlaceMaxPlacements = 1024;
struct ModelPlaceSettings {
    uint64_t model = 0;
    std::vector<ModelPlacement> placements;
    // 接地点からモデルを上下へずらす量（m）。負で基礎を地面へ埋める。
    float offset = 0.0f;
    float maxDistance = 0.0f;  // m。0 は距離制限なし
    bool autoLod = true;
    int lod = 0;
    float lodBias = 1.0f;
    // 敷地（Pad 出力）。接地点の高さの平らな面で、Grading が地形をこれに合わせて均す。
    // padPolygon は接地点を原点にしたモデル空間の x, z（m）の凸多角形。空ならモデルの外形の矩形。
    // どちらも padMarginMeters だけ外へ広げる。
    float padMarginMeters = 2.0f;
    std::vector<std::array<float, 2>> padPolygon;
};
struct CompiledModelPlace {
    GraphId node = 0;
    ModelPlaceSettings settings;
    // この配置へ届く Model Output。無ければ描かない（敷地だけ使う）。
    std::vector<GraphId> outputs;
    // Pad を読む Mask Mesh と Grading。
    std::vector<GraphId> padReaders;
};
struct CompiledModelScatter {
    GraphId node = 0, source = 0;
    ModelScatterSettings settings;
    // この配置へ届く Model Output（辿った順）。表示フラグで全部隠れていれば描かない。
    std::vector<GraphId> outputs;
};
// Mesh Output から辿った道路のメッシュ。Road Mesh と、その Road Path、間に挟んだ路肩
// （Road Mesh に近い順。内側の路肩から外側へ張り出す）。
struct CompiledRoadMesh {
    // output は鎖の終端。Mesh Output か、Mesh Output の無い鎖なら最初の Mask Mesh。
    GraphId output = 0, roadMesh = 0, roadPath = 0;
    std::vector<GraphId> shoulders;
    // 鎖に挟んだ Lane Marking（Road Mesh に近い順）。線はどれも路面の上に引く。
    std::vector<GraphId> markings;
    // 鎖の順（Road Path、Road Mesh、そのあと路肩と区画線を繋いだ順）。終端は含めない。
    // 選択したノードより下流の帯を作らずに済ませる判定に使う（shoulders / markings は種類ごとに分けて
    // あるので、どちらが先かはここでしか分からない）。
    std::vector<GraphId> chain;
    // ビューポートへ描くか（Mesh Output に繋がっている）。Mask Mesh だけが読む鎖は形を作るが描かない。
    bool drawn = true;
    // この鎖の形（路面と路肩）を足跡として読む Mask Mesh と Road Grading。
    // 鎖のどのメッシュに繋いでも鎖全体の足跡を読む。
    std::vector<GraphId> maskNodes;
};
// 雪煙（Snow Plume ノード）。Source のマスクが強い所から、風下へ半透明の帯を伸ばす。
// 帯は評価器ではなくビューポートの描画で作る（頂点シェーダが格子の種から組み立てる）。
struct SnowPlumeSettings {
    int seedsPerSide = 64;        // 地形の一辺あたりの種の数。種 1 つから帯が 1 本出る
    float threshold = 0.2f;       // Source がこれ以下の種からは出さない
    float coverage = 1.0f;        // Source が 1 の所で帯が出る割合。下げると稜線が歯抜けになる
    float lengthMeters = 250.0f;  // 帯の長さ（風下へ）
    float widthStart = 12.0f;     // 根元の幅（m）
    float widthEnd = 70.0f;       // 先端の幅（m）
    float lift = 30.0f;           // 稜線を越えて持ち上がる高さ（m）
    float sink = 40.0f;           // 先端までに風下へ沈み込む高さ（m）
    float upwind = 60.0f;         // 風上の助走（m）。稜線の風上側の斜面を這ってから、稜線で剥がれる
    float slopeFollow = 0.6f;     // 風下の斜面が落ちるぶんを追う割合。0 でまっすぐ、1 で斜面に沿う
    float opacity = 0.6f;
    float puffSize = 25.0f;       // 雪煙の塊の大きさ（ノイズの基本の波長、m）
    float turbulence = 0.5f;      // 帯の蛇行と輪郭の崩れ
    float gust = 0.5f;            // 突風による長さと濃さの揺らぎ
    float loopSeconds = 12.0f;    // この秒数で動きが完全に一巡する
    int sheets = 2;               // 1 本の帯に重ねる薄いシートの数
    float anisotropy = 0.6f;      // 前方散乱の強さ（HG の g）
    int seed = 1;
    // 上流に Wind Field が無いときだけ使う風。あればそちらの風向・風速に揃える。
    float windDirection = 90.0f;  // 度。0 が +Z、90 が +X
    float windSpeed = 15.0f;      // m/s
};
struct CompiledSnowPlume {
    GraphId node = 0;
    GraphId maskNode = 0, maskPin = 0;  // Source に繋いだ出力。0 なら未接続
    SnowPlumeSettings settings;
    bool fromWindField = false;         // 風を上流の Wind Field から取ったか
    float windDirection = 90.0f, windSpeed = 15.0f;
};
struct OutputNodeSettings {};
// 雲グラフの Terrain ノード。設定は持たない。
struct TerrainNodeSettings {};

// 読み込み時に定義が見つからなかった種類。保存名をそのまま持ち、保存時にも同じ名前で書き戻す。
struct MissingNodeSettings { std::string kindName; };

using NodeSettings =
    std::variant<LayerNodeSettings, MaskNodeSettings, OutputNodeSettings, PathNodeSettings, CloudNodeSettings,
                 CloudMergeSettings, CloudNoiseSettings, CloudTransformSettings, CloudMapSettings, CloudAnimationSettings, CloudShapeGenerateSettings, CloudWeatherSettings, MissingNodeSettings, ModelScatterSettings,
                 TerrainNodeSettings, SnowPlumeSettings, RoadPathNodeSettings, RoadMeshNodeSettings,
                 ShoulderNodeSettings, LaneMarkingNodeSettings, ModelPlaceSettings>;

struct Node {
    GraphId id = 0;
    int component = 0;  // 0: 地形、1: 雲。評価は同じシーン上で行う。
    NodeKind kind = NodeKind::Surface;
    std::vector<Pin> inputs;
    std::vector<Pin> outputs;
    NodeSettings settings;
    // エディタ上の位置。UI が読み書きし、保存にも含める。
    // positionValid が偽の間は UI が初期位置を与える。
    float posX = 0.0f;
    float posY = 0.0f;
    bool positionValid = false;
    // なぜこのノードを置いたか、などのメモ（UTF-8）。表示と保存だけで、評価には使わない。
    std::string note;
    // バイパス（Houdini のバイパスフラグ）。自前の「有効」を持つ種類（レイヤー / Cloud / Cloud Layer）は
    // こちらを使わず、その「有効」を切り替える（IsBypassed / SetBypassed を通す）。保存する。
    bool bypass = false;
};

struct Link {
    GraphId id = 0;
    GraphId startPin = 0;  // 出力ピン
    GraphId endPin = 0;    // 入力ピン
};

// 接続できるかの判定結果。繋げない理由をエディタで示すために分けて返す。
enum class LinkCheck {
    Ok,
    Invalid,       // ピンが無い・同じピン
    SameNode,      // 同じノードの中
    SameKind,      // 出力どうし / 入力どうし
    TypeMismatch,  // 型が違う
    Cycle,         // 繋ぐと循環する
};

class NodeGraph {
public:
    // 「サーフェス（ベース）→ 出力」を繋いだ最小構成。
    static NodeGraph CreateDefault();

    const std::vector<Node>& Nodes() const { return m_nodes; }
    std::vector<Node>& MutableNodes() { return m_nodes; }
    const std::vector<Link>& Links() const { return m_links; }
    // グループ（枠）。Replace では消えない（読み込みと部品の差し替えは、呼び出し側が入れ替える）。
    const std::vector<NodeGroup>& Groups() const { return m_groups; }
    std::vector<NodeGroup>& MutableGroups() { return m_groups; }
    // 新しいグループを足して ID を返す。
    int AddGroup(NodeGroup group);
    bool RemoveGroup(int id);

    const Pin* FindPin(GraphId pinId) const;
    const Node* FindNode(GraphId nodeId) const;
    Node* FindMutableNode(GraphId nodeId);
    // 入力ピンに繋がっている上流ノード。無ければ nullptr。
    // **雲グラフの Terrain ノードは地形チェーンの先頭に読み替える**（別名）。
    // 繋いだ側は地形グラフの結果を Base として受け取ったのと同じになる。
    // **バイパスしたノードは飛ばす**（ResolveSourcePin）。
    const Node* FindUpstreamNodeForPin(GraphId inputPinId) const;
    // 入力ピンに繋がっている出力ピン。バイパスしたノードは、その出力に対応する入力の先へ読み替える。
    // 読み替えられない（ソース、型の変わるノード、追加の出力）なら nullptr（繋いでいないのと同じ）。
    const Pin* ResolveSourcePin(GraphId inputPinId) const;
    // リンクの先のノードそのもの（Terrain を読み替えない）。エディタの表示用。
    const Node* FindLinkedNodeForPin(GraphId inputPinId) const;

    // 接続できるか。別ノード・型一致・入出力の組み合わせに加えて、
    // **循環ができる接続は弾く**（評価が回らなくなるため）。
    bool CanCreateLink(GraphId startPin, GraphId endPin) const;
    // CanCreateLink の中身。繋げないときは理由を返す。
    LinkCheck CheckLink(GraphId startPin, GraphId endPin) const;
    // 循環に入っているノード（ID の昇順）。循環が無ければ空。
    // 接続は CanCreateLink が循環を弾くので、ここに出るのは読み込んだファイルが
    // 壊れているときだけのはず。見つけたら警告して、どこを外せばよいか示す。
    std::vector<GraphId> FindCycleNodes() const;
    // 接続する。入力ピンに既にある接続は置き換える。
    bool CreateLink(GraphId startPin, GraphId endPin);
    bool DeleteLink(GraphId linkId);
    // 定義テーブルからピンを生成してノードを足す。設定は既定値。
    GraphId CreateNode(NodeKind kind);
    bool DeleteNode(GraphId nodeId);

    // 読み込み用。ID はファイルの値をそのまま使い、次の採番を max+1 に合わせる。
    void Replace(std::vector<Node> nodes, std::vector<Link> links);

    // グラフをレイヤー列（下から上）とマスクの op の列へ落とす。
    // 出力ノードの「下地」チェーンを遡る。
    // チェーンが空なら下地 1 枚（MaterialStack::MakeBaseLayer と同じもの）を返す。
    CompiledGraph CompileLayers() const;
    // CompileLayers に加えて、Model Output へ繋がる配置の点の元（散布 / 崩落）にも
    // 点を作らせる（`MaterialLayer::pointsId`）。チェーンに居ない元は、下地が本流と
    // 合流する所の直後へ「点だけ」のレイヤーとして差し込む（Height へは書かない）。
    // プレビューの評価器 1 本で点まで作り、元ごとに評価器を持たずに済ませるためのもの。
    CompiledGraph CompileLayersWithPoints() const;
    // Path の経路探索が読むもの。Base に繋いだチェーン（CompileLayersTo と同じ）と、
    // Avoid に繋いだマスクの op（チェーンの天面の Height から焼く）。avoidOp は無ければ -1。
    CompiledGraph CompilePathRouteInputs(GraphId pathNodeId, int& avoidOp) const;
    CompiledCloud CompileCloud() const;
    // Cloud Output があるか（CompileCloud().hasOutput と同じ）。有無だけ知りたいときに、
    // 雲の形状まで組み立てずに済ませる。
    bool HasCloudOutput() const;
    std::vector<CompiledModelScatter> CompileModelScatters() const;
    // Model Output へ届く、または Pad を Mask Mesh / Grading が読んでいる Model Place。
    std::vector<CompiledModelPlace> CompileModelPlaces() const;
    // Mesh Output か Mask Mesh に繋がった Road Mesh（と、その入力の Road Path）。Road Path が繋がって
    // いない Road Mesh は入れない。同じ Road Mesh へ複数の経路があっても 1 回だけ。
    // Mask Mesh だけが読む鎖は drawn が偽（形は作るが描かない）。
    std::vector<CompiledRoadMesh> CompileRoadMeshes() const;
    // Snow Plume ノードをすべて集める。Source の上流に Wind Field があればその風を使う。
    std::vector<CompiledSnowPlume> CompileSnowPlumes() const;
    CompiledCloud CompileCloudShapes(GraphId shapeId) const;
    // 指定したノード**まで**。ノードを選んでプレビューするときに使う。
    // outputPin は**どの出力を見ているか**。0 なら最初の出力（レイヤーなら Result）。
    // マスクの出力を見ているときは、その結果を白黒で貼ったプレビューになる
    // （堆積のように Result と Mask を両方出すノードは、ピンで見分ける）。
    CompiledGraph CompileLayersTo(GraphId nodeId, GraphId outputPin = 0) const;

    // そのマスクが下地のハイトを見るか。見るなら地形の上に貼らないと意味が読めない。
    // 川筋 / 傾斜 / 堆積 / 崩落が真で、画像 / ノイズは偽。
    // レベルとブレンドは入力を辿る（1 つでも見ていれば真）。
    bool MaskDependsOnHeight(const Node& maskNode, int depth = 0) const;

    // 出どころ（堆積 / 崩落）をチェーンへ差し込む位置。返り値は layerNodes の添字で、
    // **その直後**へ差し込む。合流する所が無ければ -1。
    int FindMaskSpliceIndex(const Node& source,
                            const std::vector<const Node*>& layerNodes) const;

    // Mask 入力に繋いだ出どころが、実際にマスクとして効くか。
    //
    // 堆積 / 崩落の Mask 出力は、**そのレイヤーを合成した時点の作業用テクスチャ**
    // から焼く。だから出どころが consumer の下地チェーンの中にいないと、
    // 繋いでも結果が残っておらず、マスクが無いのと同じ扱いになる。
    // 繋いでいない場合と、他の種類のマスクは常に true。
    bool MaskSourceResolves(const Node& consumer) const;

    // チェーンの根にあるソース（Heightmap / Mountain）の実寸。無ければ nullptr。
    // プレビューの平面のサイズと変位量はこれに従う。
    // nodeId が 0 なら出力ノードのチェーンを見る。
    const TerrainScale* FindChainScale(GraphId nodeId) const;

    // 変更があったことを記録する。Application はこれを見て再コンパイルする。
    void MarkDirty() { ++m_revision; ++m_terrainRevision; }
    void MarkCloudDirty() { ++m_revision; }
    // 版を、渡した値より新しくする。グラフを丸ごと別の内容へ戻したときに呼ぶ
    // （版で控えた結果を、内容が違うのに同じ版だからと使い回させない）。
    void AdvanceRevisionsPast(uint64_t revision, uint64_t terrainRevision) {
        m_revision = (m_revision > revision ? m_revision : revision) + 1;
        m_terrainRevision = (m_terrainRevision > terrainRevision ? m_terrainRevision : terrainRevision) + 1;
    }
    uint64_t TerrainRevision() const { return m_terrainRevision; }
    uint64_t Revision() const { return m_revision; }

    // どの文書のグラフかを表す印。ピンやノードの ID が同じ文書のものかを見分ける
    // （ノードのコピーを別のシーンへ貼るときに、元の ID を使ってよいかの判定）。
    // 作ったときと RenewIdentity で新しくなり、コピー（アンドゥの控えなど）では引き継ぐ。
    uint64_t Identity() const { return m_identity; }
    // ファイルから読み直したときに呼ぶ。Replace では変えない（アンドゥも Replace を使う）。
    void RenewIdentity() { m_identity = NextIdentity(); }

private:
    static uint64_t NextIdentity();
    GraphId AllocateGraphId() { return m_nextGraphId++; }
    void RebuildNextGraphId();
    void NormalizeMergeInputs();
    // top から「下地」チェーンを遡る（上から下の順）。
    std::vector<const Node*> ChainFrom(const Node* top) const;
    // CompileChainFrom の途中経過。マスクのプレビューで、チェーンと同じ
    // 解決（Height の起点・焼いた op の共有）を続けるために要る。
    // マスクの出どころ。**どのノードの、何番目の Mask 出力か**まで持つ。
    // 崩落のように Mask 出力を 2 本持つノードがあるので、ノードだけでは足りない。
    struct MaskSourceRef {
        const Node* node = nullptr;
        size_t outputIndex = 0;  // そのノードの Mask 出力のうち何番目か
    };
    // 焼いた op の記録。**添字は ops の添字と一致する**（必ず一緒に push する）。
    struct EmittedMaskOp {
        const Node* node = nullptr;
        int heightLayer = 0;
        size_t outputIndex = 0;
    };
    struct ChainTrace {
        // layers と 1 対 1 で並ぶ元ノード。マスクがチェーンのどこを読むかの解決に使う。
        std::vector<const Node*> layerNodes;
        // 焼いた op（添字が op の添字と一致する）。
        std::vector<EmittedMaskOp> emitted;
    };
    // 焼いた op の記録を、コンパイル結果の「出どころ」へ写す（ノードのポインタは外へ出さない）。
    static void RecordMaskOpSources(const std::vector<EmittedMaskOp>& emitted,
                                    CompiledGraph& compiled);
    static void RecordLayerSources(const std::vector<const Node*>& layerNodes,
                                   CompiledGraph& compiled);
    // top から「下地」チェーンを遡ってレイヤー列（下から上）にする共通部。
    CompiledGraph CompileChainFrom(const Node* top, ChainTrace* trace = nullptr,
                                   bool withPointSources = false) const;
    // マスクの木を辿って、**レイヤーでもある出どころ**（堆積 / 崩落 / 積雪）を集める。
    // Mask Levels / Mask Blend の先にいても見つける。この 3 つは
    // 「そのレイヤーを合成した時点」の作業用テクスチャから焼くので、
    // チェーンの中で走っていないと結果が残らない。
    void CollectLayerMaskSources(const Node& maskNode, std::vector<const Node*>& out,
                                 int depth) const;
    // マスクの木が読むレイヤー（レイヤー由来のマスクの出どころと、高さマスクの Base）のうち、
    // チェーンで一番後ろの添字。依存が無ければ -1。チェーンに居ない出どころがあれば -2
    // （このチェーンでは焼けない）。
    int LastMaskDependency(const Node& maskNode, const std::vector<const Node*>& layerNodes,
                           int depth) const;
    // マスクの木が「使う側の直下の Height」（Base を繋いでいない高さマスク）を読むか。
    // 読まなければ、どのレイヤーから使っても同じ結果なので op を共有できる。
    bool MaskUsesDefaultHeight(const Node& maskNode, const std::vector<const Node*>& layerNodes,
                               int depth) const;
    // マスクのノードを op の列へ落とす。返り値は結果の op の添字（-1 は未接続）。
    // 同じノード（かつ同じ Height の起点・同じ出力ピン）は 1 つの op を共有する。
    int EmitMaskOps(const MaskSourceRef& source, int defaultHeightLayer,
                    const std::vector<const Node*>& layerNodes, compositor::MaskProgram& ops,
                    std::vector<EmittedMaskOp>& emitted, int depth) const;
    // 全面 0 のマスク（バイパスしたソースの出力）。1 つだけ焼いて共有する。
    static int EmitEmptyMaskOp(compositor::MaskProgram& ops, std::vector<EmittedMaskOp>& emitted);
    // その型の入力（Path / Mesh）に線が繋がっているか（バイパスで読み替える前）。
    bool InputLinked(const Node& node, ValueType type) const;
    // ノードの入力ピン（型を指定）に繋がっている上流ノード。無ければ nullptr。
    const Node* UpstreamOf(const Node& node, ValueType type, size_t which = 0) const;
    // Mask 入力に繋がっている出どころ。node が nullptr なら未接続。
    MaskSourceRef UpstreamMaskOf(const Node& node, size_t which = 0) const;
    // 出力ノードへ繋がっている一番上のノード。無ければ nullptr。
    const Node* ChainTop() const;
    // プレビュー対象（nodeId が 0 なら出力チェーン）の一番上のノード。
    const Node* PreviewTop(GraphId nodeId) const;
    // producer の出力を辿って target に届くか（循環チェック用）。
    bool ReachesDownstream(GraphId fromNodeId, GraphId targetNodeId) const;

    struct CloudMapCache { CloudMapSettings settings; CompiledCloud result; };
    mutable std::unordered_map<GraphId,CloudMapCache> m_cloudMapCache;
    struct CloudShapeGenerateCache { CloudShapeGenerateSettings settings; CompiledCloud result; };
    mutable std::unordered_map<GraphId,CloudShapeGenerateCache> m_cloudShapeGenerateCache;
    std::vector<Node> m_nodes;
    std::vector<Link> m_links;
    std::vector<NodeGroup> m_groups;
    GraphId m_nextGraphId = 1;
    uint64_t m_revision = 1;
    uint64_t m_terrainRevision = 1;
    uint64_t m_identity = NextIdentity();
};

std::span<const NodeDefinition> NodeDefinitions();
const NodeDefinition* FindNodeDefinition(NodeKind kind);
// ピンの説明（PinDefinition::description）。無ければ空文字列。
const char* PinDescription(const Node& node, const Pin& pin);
const NodeDefinition* FindNodeDefinitionByName(std::string_view name);
// 定義のピンを名前で探し、同じ向き（入力 / 出力）のピンの中での番号を返す。
// ファイルのリンクを「ノード ID + ピン名」でも書けるようにするため。ラベルと、
// 大文字小文字・空白・'_'・'-' を無視して比べる（"waterLevel" は "Water Level" に一致）。
std::optional<size_t> FindPinDefinitionIndex(const NodeDefinition& definition, PinKind kind,
                                             std::string_view name);
// レイヤー設定を持つ種類か（サーフェス / シェイプ / 水面 / ハイトマップ）。
bool IsLayerNodeKind(NodeKind kind);
// 入力を持たないソースか。下地が無いのでマスクも効かない。
bool IsSourceNodeKind(NodeKind kind);
// マスクを出すノードか。
bool IsMaskNodeKind(NodeKind kind);
// 下地の Height を読むマスクか（川筋 / 傾斜 / 曲率 / 標高）。
bool IsHeightMaskNodeKind(NodeKind kind);
// **レイヤーでもありマスクの出どころでもある**種類か（堆積 / 崩落 / 積雪）。
// この 3 つの Mask は「そのレイヤーを合成した時点の作業用テクスチャ」から焼くので、
// 出どころがチェーンの中で走っていないと結果が残らない。
bool IsLayerMaskSourceKind(NodeKind kind);
// 選ぶとプレビューの対象になる種類か。レイヤーに加えて、
// **川筋（マスクを目で見て調整するもの）**もプレビューできる。
// Path は Base に繋いだ地形（パスが沿う面）をプレビューする。
bool IsPreviewableNodeKind(NodeKind kind);
// 種類に対応するレイヤー種別（レイヤー設定を持つ種類のみ意味を持つ）。
compositor::LayerKind LayerKindFor(NodeKind kind);
// ビューポートで線を編集できる種類か（Path / Road Path）。
bool IsPathLikeNodeKind(NodeKind kind);
// ビューポートへ描く出口（Output / Mesh Output / Model Output / Snow Plume / Cloud Output）か。
// この種類のノードだけが表示フラグ（作業中だけ隠す切り替え）を持つ。
bool IsDisplayOutputKind(NodeKind kind);
// リファレンス表示（灰色のワイヤーフレーム）にできる出口か（Output / Mesh Output）。
bool IsReferenceOutputKind(NodeKind kind);
// バイパスのトグルを持つか。出口（表示フラグで足りる）、Terrain（別名）、扱えないノードは持たない。
bool CanBypass(const Node& node);
// 自前の「有効」（レイヤーの enabled / 雲の enabled）でバイパスを表す種類か。
bool HasOwnEnable(const Node& node);
bool IsBypassed(const Node& node);
void SetBypassed(Node& node, bool bypassed);
// バイパスしたノードが、出力 output の代わりに通す入力ピン。通せなければ nullptr。
// 通すのはその型の最初の出力だけで、入力はその型の最初の入力（Mask Blend だけ Background）。
const Pin* BypassInputFor(const Node& node, const Pin& output);
// Path / Road Path の平面の点とエッジ。どちらでもなければ nullptr。
// ビューポートでの編集と経路探索は、これを通して両方を同じに扱う。
PathSettings* EditablePathSettings(Node& node);
const PathSettings* EditablePathSettings(const Node& node);

}  // namespace tg::graph
