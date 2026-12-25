#pragma once

#include "building/BuildingMesh.h"
#include "building/Graph.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tg::building {

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

// 曲線（curve.*）。点を順に結んだ線。座標は建物のローカル。
struct Curve {
    std::vector<Vec3> points;
    bool closed = false;  // 最後の点から最初の点へ戻る
};

// 曲面（surface.*）。横 u × 縦 v 枚の升に割った面。横 × 縦の向きが表。
struct Sheet {
    int u = 0, v = 0;
    std::vector<Vec3> points;            // (u + 1) × (v + 1)。横の並びが先
    std::vector<Vec3> normals;           // 升ごとに 4 つ（左下、右下、左上、右上）。折り目では升ごとに違う
    std::vector<float> alongU, alongV;   // 端から測った、面に沿った長さ（m）
    std::vector<Vec2> uv;                // 点ごとの面内の長さ。割ったパネルが元の面の位置を覚える。空なら alongU / alongV
    bool closedU = false, closedV = false;  // 端どうしが繋がって輪になっているか（陰影のため）
    float thickness = 0.0f;              // 管の太さ。遠くで見る形から省くために使う。0 なら省かない
};

// グラフを流れる形状。向きのある箱（スコープ）で表す。
//   面:   size.z == 0。axisX × axisY（= axisZ）が表の向き
//   立体: size.z > 0
// polygon を持つ形状は、矩形の代わりに多角形の面、箱の代わりに多角形の柱になる。
// 座標は建物のローカル（+Y 上、メートル、正面は +Z、原点は敷地の中心の地面）。
struct Shape {
    // 再生成しても変わりにくい ID。親の ID・ノードの ID・区画の番号から決める（連番にしない）。
    uint64_t id = 0;
    Vec3 origin;  // スコープの角（各軸の小さい側）
    Vec3 axisX{1.0f, 0.0f, 0.0f};
    Vec3 axisY{0.0f, 1.0f, 0.0f};
    Vec3 axisZ{0.0f, 0.0f, 1.0f};
    Vec3 size;
    std::string tag;
    std::string material;
    // 分割（shape.split）での番号。0 から。並びで選ぶ（shape.pattern）ときに使う。
    int index = 0;
    int count = 1;  // その分割でできた区画の数
    // 面の上辺を左右から縮める長さ（m）。{左, 右}。屋根の三角形や台形を表す。0 なら矩形。
    float taper[2] = {0.0f, 0.0f};

    // UV の付け方（uv.project）。0: 連続（メートル。建物の座標への射影）/ 1: 面ごと（メートル）/ 2: 面に合わせる（0〜1）
    int uvMode = 0;
    bool uvRotate = false;  // 90 度回す
    float uvScale[2] = {1.0f, 1.0f};
    float uvOffset[2] = {0.0f, 0.0f};

    // ベイク用の UV（uv.atlas）。面ごとに重ならない矩形 {u0, v0, u1, v1}（0〜1、V は下向き）。
    bool atlasValid = false;
    float atlasRect[4] = {0.0f, 0.0f, 0.0f, 0.0f};

    // 多角形の頂点。origin からの距離（m）を axisX / axisY の座標で持ち、axisZ の側から見て反時計回り。
    // 空なら矩形。size.x / size.y は外接する矩形の大きさになる。
    std::vector<Vec2> polygon;

    // 立体を円柱として出す（断面が size.x × size.y の楕円、軸が Z）。面では意味を持たない。
    bool round = false;
    // 丸い立体の種類。0: 円柱 / 1: ドーム（下半分の無い半球。底が origin の面）/ 2: 球。round のときだけ意味を持つ。
    int dome = 0;
    // 立体の上面（Z の大きい側）を、中心へ向けて縮める倍率。1 でまっすぐ、0 で尖る（円錐・四角錐）。
    // 煙突、サイロの屋根、ホッパーを表す。多角形の柱とドーム・球では使わない。
    float topScale = 1.0f;

    // 置いた部品（part.asset）のアセット ID。空でなければ、形状ではなく「部品を置く場所」を表す。
    // origin が部品の原点、axisX / axisY / axisZ が部品の X / Y（上）/ Z（正面）の向き。size は 0。
    std::string part;
    float partScale = 1.0f;
    int partVariant = 0;          // 変種の番号（1 から）。0 なら partVariantKey から決める
    uint32_t partVariantKey = 0;  // 並べた隣どうしは 1 つ違い

    // 曲線と曲面。どちらかがあれば、上の箱としての値（origin・size・polygon）は意味を持たない。
    std::shared_ptr<const Curve> curve;
    std::shared_ptr<const Sheet> sheet;

    bool IsCurve() const { return curve != nullptr; }
    bool IsSheet() const { return sheet != nullptr; }
    bool IsPart() const { return !part.empty(); }
    bool IsFace() const { return size.z <= 0.0f; }
    bool IsTapered() const { return taper[0] > 0.0f || taper[1] > 0.0f; }
    bool IsPolygon() const { return !polygon.empty(); }
    // 分割や部品の取り付けができる、ふつうの矩形の面か。
    bool IsRectFace() const { return IsFace() && !IsTapered() && !IsPolygon(); }
};

using ShapeSet = std::vector<Shape>;

struct EvaluateOptions {
    // 建物ごとのシード（街に置いた 1 棟ごとの違い）。グラフのシードに混ぜる。
    uint32_t instanceSeed = 0;
    // これより浅い出し入れ（shape.push）を平らなままにする（m）。遠くで見る粗い形を作るときに使う。ID は変わらない。
    float flatten = 0.0f;
    // あれば、面に開かれる前の立体（shape.faces に入った立体）を足す。外形（BuildHull）の元になる。
    // 輪郭に沿わせた形（shape.sweep）があれば、その輪郭の面も足す。
    ShapeSet* masses = nullptr;
};

// 点をなめらかに通る閉じた曲線（lot.curve）。点と点の間を segments 本の辺で表す。3 点に満たなければ空。
std::vector<Point2> CurvePoints(const std::vector<Point2>& controls, int segments);
// 開いた線と折れ線も作れるもの（curve.draw）。開いた線は 2 点から。
std::vector<Point2> CurvePoints(const std::vector<Point2>& controls, int segments, bool closed, bool smooth);
// 「位置,値」の並びをなめらかに読んだ線（curve.draw のうねり、surface.sweep の太さ）。count + 1 点。
std::vector<Point2> RampPoints(const std::string& text, bool periodic, float fallback, int count);

// 出力ノードへ届いた形状の集合を返す。出力ノードが無ければ空。
ShapeSet EvaluateShapes(const Graph& graph, const EvaluateOptions& options = {});

// 形状の集合をメッシュにする。マテリアルごとに 1 つのサブメッシュへまとめる。
// マテリアルが空の形状は kDefaultMaterial で出す。
inline constexpr const char* kDefaultMaterial = "wall";
// 置いた部品は三角形にせず、MeshData::parts に並べる。
BuildingMesh BuildMesh(const ShapeSet& shapes);

// グラフを評価してメッシュにする。
BuildingMesh Evaluate(const Graph& graph, const EvaluateOptions& options = {});

// --- 遠くで見る形 ---
// 太さ（2 番目に長い辺）が size に満たない立体を省く。桟・見切り・配管など。面は壁の一部なので省かない。
ShapeSet DropThinSolids(ShapeSet shapes, float size);

// 建物の外形。大きな立体の、外から見える面だけでできた形で、面ごとに 1 枚の絵（正方形）の中の矩形を割り付けてある。
// 絵は、レンダラが元の形を面の正面から写して焼く。
struct Hull {
    ShapeSet faces;        // atlasRect に、絵の中の矩形
    BuildingMesh mesh;  // UV に uvScale を掛けると、絵の座標（0〜1）になる
    int resolution = 0;    // 絵の 1 辺（ピクセル）
    // 1 m を 512 画素とみなしたときの倍率。レイが当たった先で引くミップ（shaders/RtHit.hlsli）が、ほかの面と揃う。
    float uvScale = 1.0f;
};
inline constexpr int kHullPadding = 8;  // 絵の中で、面の矩形どうしを離す幅（ピクセル）
// masses は EvaluateOptions::masses で集めた立体、shapes は出力へ届いた形状。元になる立体が無ければ、面は空。
Hull BuildHull(const ShapeSet& masses, const ShapeSet& shapes);

// 出力へ届いた形状の数。
size_t CountElements(const Graph& graph);

// ベイク用の UV（uv.atlas）の割り付けを、確認用の画像（RGBA8、size × size）にする。
// 面ごとの矩形をマテリアルごとの色で塗る。割り付けの無い形状は描かない。
std::vector<uint8_t> DrawUvLayout(const ShapeSet& shapes, int size);

}  // namespace tg::building
