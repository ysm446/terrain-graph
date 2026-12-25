#include "BuildingTestSupport.h"

#include "building/CurveEdit.h"
#include "building/Evaluator.h"
#include "building/Graph.h"
#include "building/GraphJson.h"
#include "building/GraphLayout.h"
#include "renderer/ModelAsset.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace tg;
using namespace tg::building;

namespace {

// 敷地 → 押し出し → 出力 だけのグラフ。
Graph BoxGraph(float width, float depth, float height) {
    Graph graph;
    Node* lot = graph.AddNode("lot.rect", 0, 0);
    Graph::Param(*lot, "width")->f = width;
    Graph::Param(*lot, "depth")->f = depth;
    const uint64_t lotId = lot->id;
    Node* extrude = graph.AddNode("shape.extrude", 0, 0);
    Graph::Param(*extrude, "height")->f = height;
    const uint64_t extrudeId = extrude->id;
    const uint64_t outputId = graph.AddNode(kOutputNodeType, 0, 0)->id;
    graph.AddLink(lotId, 0, extrudeId, 0);
    graph.AddLink(extrudeId, 0, outputId, 0);
    return graph;
}

// 三角形の法線（反時計回りが表）と頂点の法線が同じ向きか。
bool WindingMatchesNormals(const BuildingMesh& mesh) {
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto& a = mesh.vertices[mesh.indices[i]];
        const auto& b = mesh.vertices[mesh.indices[i + 1]];
        const auto& c = mesh.vertices[mesh.indices[i + 2]];
        const float e1[3] = {b.position.x - a.position.x, b.position.y - a.position.y, b.position.z - a.position.z};
        const float e2[3] = {c.position.x - a.position.x, c.position.y - a.position.y, c.position.z - a.position.z};
        const float n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
        const float dot = n[0] * a.normal.x + n[1] * a.normal.y + n[2] * a.normal.z;
        if (dot <= 0.0f) return false;
    }
    return true;
}

}  // namespace

TG_TEST("建物: 敷地を押し出すと、その大きさの箱になる") {
    const BuildingMesh mesh = Evaluate(BoxGraph(20.0f, 10.0f, 30.0f));
    TG_CHECK(mesh.indices.size() == 6 * 6);  // 6 面 × 2 三角形
    TG_CHECK(test::Near(mesh.boundsMin.x, -10.0f) && test::Near(mesh.boundsMax.x, 10.0f));
    TG_CHECK(test::Near(mesh.boundsMin.y, 0.0f) && test::Near(mesh.boundsMax.y, 30.0f));
    TG_CHECK(test::Near(mesh.boundsMin.z, -5.0f) && test::Near(mesh.boundsMax.z, 5.0f));
    TG_CHECK(WindingMatchesNormals(mesh));
}

TG_TEST("建物: 側面は外を向き、正面は +Z") {
    Graph graph = BoxGraph(20.0f, 10.0f, 30.0f);
    // 押し出し → 面に分ける → タグで選ぶ(front) → 出力 に組み替える。
    const uint64_t extrudeId = graph.nodes[1].id;
    const uint64_t outputId = graph.nodes[2].id;
    graph.links.pop_back();
    const uint64_t facesId = graph.AddNode("shape.faces", 0, 0)->id;
    const uint64_t selectId = graph.AddNode("shape.select", 0, 0)->id;
    graph.AddLink(extrudeId, 0, facesId, 0);
    graph.AddLink(facesId, 0, selectId, 0);
    graph.AddLink(selectId, 0, outputId, 0);
    const ShapeSet shapes = EvaluateShapes(graph);
    TG_CHECK(shapes.size() == 1);
    if (shapes.size() == 1) {
        TG_CHECK(test::Near(shapes[0].axisZ.z, 1.0f));       // 法線は +Z
        TG_CHECK(test::Near(shapes[0].axisY.y, 1.0f));       // 面の縦は上
        TG_CHECK(test::Near(shapes[0].origin.z, 5.0f));      // 正面の壁は z = +奥行き/2
        TG_CHECK(test::Near(shapes[0].size.x, 20.0f) && test::Near(shapes[0].size.y, 30.0f));
    }
}

TG_TEST("建物: 分割は大きさに近い等分になり、先頭・中間・末尾に振り分ける") {
    Graph graph;
    const uint64_t lotId = graph.AddNode("lot.rect", 0, 0)->id;  // 20 × 15
    Node* split = graph.AddNode("shape.split", 0, 0);
    Graph::Param(*split, "axis")->i = 0;
    Graph::Param(*split, "size")->f = 3.1f;  // 20 / 3.1 = 6.45 → 6 等分
    const uint64_t splitId = split->id;
    const uint64_t outputId = graph.AddNode(kOutputNodeType, 0, 0)->id;
    graph.AddLink(lotId, 0, splitId, 0);
    graph.AddLink(splitId, 0, outputId, 0);  // すべて
    ShapeSet shapes = EvaluateShapes(graph);
    TG_CHECK(shapes.size() == 6);
    float total = 0.0f;
    for (const Shape& shape : shapes) total += shape.size.x;
    TG_CHECK(test::Near(total, 20.0f, 1e-3f));

    graph.links.pop_back();
    graph.AddLink(splitId, 2, outputId, 0);  // 中間
    TG_CHECK(EvaluateShapes(graph).size() == 4);

    // 先頭を切り出す: 先頭が指定の大きさ、残りが中間。
    Graph::Param(*graph.FindNode(splitId), "mode")->i = 1;
    Graph::Param(*graph.FindNode(splitId), "size")->f = 4.5f;
    shapes = EvaluateShapes(graph);
    TG_CHECK(shapes.size() == 1);
    if (shapes.size() == 1) TG_CHECK(test::Near(shapes[0].size.x, 15.5f));
}

TG_TEST("建物: 内側を切り出しても、面積の合計は変わらない") {
    Graph graph;
    const uint64_t lotId = graph.AddNode("lot.rect", 0, 0)->id;  // 20 × 15
    const uint64_t insetId = graph.AddNode("shape.inset", 0, 0)->id;
    const uint64_t outputId = graph.AddNode(kOutputNodeType, 0, 0)->id;
    graph.AddLink(lotId, 0, insetId, 0);
    graph.AddLink(insetId, 0, outputId, 0);
    graph.AddLink(insetId, 1, outputId, 0);  // 入力ピンには複数のリンクを繋げる
    const ShapeSet shapes = EvaluateShapes(graph);
    TG_CHECK(shapes.size() == 5);
    float area = 0.0f;
    for (const Shape& shape : shapes) area += shape.size.x * shape.size.y;
    TG_CHECK(test::Near(area, 300.0f, 1e-2f));
}

TG_TEST("建物: 既定のグラフは面の向きが揃ったメッシュになり、マテリアルごとにまとまる") {
    const Graph graph = MakeDefaultGraph();
    const BuildingMesh mesh = Evaluate(graph);
    TG_CHECK(!mesh.vertices.empty());
    TG_CHECK(WindingMatchesNormals(mesh));
    std::set<std::string> materials;
    for (const SubMesh& sub : mesh.subMeshes) materials.insert(sub.material);
    TG_CHECK(materials.size() == mesh.subMeshes.size());  // 同じマテリアルは 1 つのサブメッシュ
    TG_CHECK(materials.contains("wall") && materials.contains("window") && materials.contains("window_lit") &&
             materials.contains("roof"));
    TG_CHECK(test::Near(mesh.boundsMax.y, 28.0f));
}

TG_TEST("建物: 同じシードなら同じ結果、形状の ID は重ならない") {
    const Graph graph = MakeDefaultGraph();
    const ShapeSet a = EvaluateShapes(graph);
    const ShapeSet b = EvaluateShapes(graph);
    TG_CHECK(a.size() == b.size());
    bool same = a.size() == b.size();
    std::set<uint64_t> ids;
    for (size_t i = 0; same && i < a.size(); ++i) {
        same = a[i].id == b[i].id && a[i].material == b[i].material;
        ids.insert(a[i].id);
    }
    TG_CHECK(same);
    TG_CHECK(ids.size() == a.size());

    // シードを変えると、明かりの点く窓の選ばれ方が変わる。
    Graph other = graph;
    other.seed = 7;
    const ShapeSet c = EvaluateShapes(other);
    bool differs = false;
    for (size_t i = 0; i < a.size() && i < c.size(); ++i) differs = differs || a[i].material != c[i].material;
    TG_CHECK(differs);
    TG_CHECK(Hash(graph) != Hash(other));
}

TG_TEST("建物: 途中の出力ピンへ付け替えると、その段階の形状だけになる") {
    const Graph graph = MakeDefaultGraph();
    // 既定のグラフの「面に分ける」: 側面は 4 枚、上面は 1 枚。
    uint64_t faces = 0;
    for (const Node& node : graph.nodes) {
        if (std::string_view(node.def->type) == "shape.faces") faces = node.id;
    }
    TG_CHECK(faces != 0);
    TG_CHECK(EvaluateShapes(WithOutputFrom(graph, faces, 0)).size() == 4);
    TG_CHECK(EvaluateShapes(WithOutputFrom(graph, faces, 1)).size() == 1);
    // 元のグラフは変えない。無いノードやピンなら、元のままの写しになる。
    TG_CHECK(WithOutputFrom(graph, 9999, 0) == graph);
    TG_CHECK(WithOutputFrom(graph, faces, 5) == graph);
    // 出力ノードが無いグラフでも見られる。
    Graph noOutput;
    const uint64_t lot = noOutput.AddNode("lot.rect", 0, 0)->id;
    TG_CHECK(EvaluateShapes(noOutput).empty());
    TG_CHECK(EvaluateShapes(WithOutputFrom(noOutput, lot, 0)).size() == 1);
}

TG_TEST("建物: 循環するリンクは張れない") {
    Graph graph;
    const uint64_t a = graph.AddNode("shape.split", 0, 0)->id;
    const uint64_t b = graph.AddNode("shape.split", 0, 0)->id;
    TG_CHECK(graph.AddLink(a, 0, b, 0) != 0);
    TG_CHECK(graph.AddLink(b, 0, a, 0) == 0);
    TG_CHECK(graph.AddLink(a, 0, a, 0) == 0);
    TG_CHECK(graph.AddLink(a, 0, b, 0) == 0);  // 同じリンクは 2 本張れない
}

TG_TEST("建物: JSON に書いて読み直すと同じグラフになる") {
    Graph graph = MakeDefaultGraph();
    graph.name = "テスト棟";
    graph.seed = 42;
    const std::string text = ToJson(graph);
    Graph loaded;
    std::string error;
    TG_CHECK(FromJson(text, loaded, error));
    TG_CHECK(loaded == graph);
    TG_CHECK(Hash(loaded) == Hash(graph));
    TG_CHECK(!FromJson("{\"format\":\"other\"}", loaded, error));
}

// --- 部品・屋根・UV のノード ---------------------------------------------------

namespace {

// 既定のパラメータのノードを 1 つ足して、from の出力ピン fromPin に繋ぐ。
uint64_t Append(Graph& graph, const char* type, uint64_t from, int fromPin = 0) {
    const uint64_t id = graph.AddNode(type, 0, 0)->id;
    graph.AddLink(from, fromPin, id, 0);
    return id;
}

void SetFloat(Graph& graph, uint64_t node, const char* name, float value) {
    Graph::Param(*graph.FindNode(node), name)->f = value;
}

void SetInt(Graph& graph, uint64_t node, const char* name, int value) {
    Graph::Param(*graph.FindNode(node), name)->i = value;
}

// 出力ノードを足し、from の fromPin を繋いで評価する。
ShapeSet ShapesFrom(Graph graph, uint64_t from, int fromPin = 0) {
    Append(graph, kOutputNodeType, from, fromPin);
    return EvaluateShapes(graph);
}

// 敷地（20 × 15）→ 押し出し（30）→ 面に分ける → タグで選ぶ(front)。戻り値は「タグで選ぶ」の ID。
uint64_t FrontWall(Graph& graph) {
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;
    const uint64_t extrude = Append(graph, "shape.extrude", lot);
    const uint64_t faces = Append(graph, "shape.faces", extrude);
    return Append(graph, "shape.select", faces);
}

// ベイク用の矩形どうしが重ならず、0〜1 に収まるか。
bool AtlasRectsAreDisjoint(const ShapeSet& shapes) {
    for (size_t i = 0; i < shapes.size(); ++i) {
        const float* a = shapes[i].atlasRect;
        if (!shapes[i].atlasValid) return false;
        if (a[0] < 0.0f || a[1] < 0.0f || a[2] > 1.0f || a[3] > 1.0f || a[0] >= a[2] || a[1] >= a[3]) return false;
        for (size_t k = i + 1; k < shapes.size(); ++k) {
            const float* b = shapes[k].atlasRect;
            const bool apart = a[2] <= b[0] || b[2] <= a[0] || a[3] <= b[1] || b[3] <= a[1];
            if (!apart) return false;
        }
    }
    return true;
}

}  // namespace

TG_TEST("建物: 箱を置くと、面の上に指定の大きさの立体ができる") {
    Graph graph;
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;  // 20 × 15
    const uint64_t box = Append(graph, "shape.box", lot);      // 4 × 3 × 2.8、中央
    const ShapeSet shapes = ShapesFrom(graph, box);
    TG_CHECK(shapes.size() == 1 && !shapes[0].IsFace());
    const BuildingMesh mesh = BuildMesh(shapes);
    TG_CHECK(test::Near(mesh.boundsMin.x, -2.0f) && test::Near(mesh.boundsMax.x, 2.0f));
    TG_CHECK(test::Near(mesh.boundsMin.y, 0.0f) && test::Near(mesh.boundsMax.y, 2.8f));
    TG_CHECK(test::Near(mesh.boundsMin.z, -1.5f) && test::Near(mesh.boundsMax.z, 1.5f));
    TG_CHECK(WindingMatchesNormals(mesh));

    // 幅 0 は面いっぱい。寄せとずれは面の中に収める。
    SetFloat(graph, box, "width", 0.0f);
    SetInt(graph, box, "alignY", 2);
    SetFloat(graph, box, "offsetY", 100.0f);
    const BuildingMesh wide = BuildMesh(ShapesFrom(graph, box));
    TG_CHECK(test::Near(wide.boundsMin.x, -10.0f) && test::Near(wide.boundsMax.x, 10.0f));
    TG_CHECK(test::Near(wide.boundsMin.z, -7.5f) && test::Near(wide.boundsMax.z, -4.5f));  // 奥（-Z）へ寄る
}

TG_TEST("建物: 並びで選ぶと、分割の番号の周期で振り分ける") {
    Graph graph;
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;  // 20 × 15
    const uint64_t split = Append(graph, "shape.split", lot);
    SetInt(graph, split, "axis", 0);
    SetFloat(graph, split, "size", 4.0f);  // 5 等分
    const uint64_t pattern = Append(graph, "shape.pattern", split);  // 周期 2 の 0 番
    TG_CHECK(ShapesFrom(graph, pattern, 0).size() == 3);
    TG_CHECK(ShapesFrom(graph, pattern, 1).size() == 2);

    // 末尾から数えた 0 番は、最後の 1 つ。
    SetInt(graph, pattern, "period", 5);
    SetInt(graph, pattern, "from", 1);
    const ShapeSet last = ShapesFrom(graph, pattern, 0);
    TG_CHECK(last.size() == 1);
    if (last.size() == 1) TG_CHECK(test::Near(last[0].origin.x, 6.0f));
}

TG_TEST("建物: 割合で選ぶと、同じシードなら同じ振り分けになる") {
    Graph graph;
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;
    const uint64_t split = Append(graph, "shape.split", lot);
    SetInt(graph, split, "axis", 0);
    SetFloat(graph, split, "size", 0.5f);  // 40 等分
    const uint64_t random = Append(graph, "shape.random", split);
    const ShapeSet match = ShapesFrom(graph, random, 0);
    const ShapeSet rest = ShapesFrom(graph, random, 1);
    TG_CHECK(match.size() + rest.size() == 40);
    TG_CHECK(match.size() > 5 && rest.size() > 5);
    TG_CHECK(ShapesFrom(graph, random, 0).size() == match.size());

    const uint64_t tag = Append(graph, "shape.tag", random);
    Graph::Param(*graph.FindNode(tag), "tag")->text = "unit";
    const ShapeSet tagged = ShapesFrom(graph, tag);
    TG_CHECK(!tagged.empty() && tagged[0].tag == "unit");
}

TG_TEST("建物: バルコニーは壁をそのまま通し、床・手すり・隔て板を外へ張り出す") {
    Graph graph;
    const uint64_t wall = FrontWall(graph);  // 正面の壁 20 × 30、z = 7.5
    const uint64_t floors = Append(graph, "shape.split", wall);
    SetFloat(graph, floors, "size", 3.0f);  // 10 階
    const uint64_t balcony = Append(graph, "part.balcony", floors);
    SetFloat(graph, balcony, "divider", 5.0f);  // 4 戸

    TG_CHECK(ShapesFrom(graph, balcony, 0).size() == 10);  // 壁
    const ShapeSet slabs = ShapesFrom(graph, balcony, 1);
    TG_CHECK(slabs.size() == 10);
    if (!slabs.empty()) {
        TG_CHECK(!slabs[0].IsFace() && slabs[0].tag == "slab");
        TG_CHECK(test::Near(slabs[0].size.x, 20.0f) && test::Near(slabs[0].size.z, 1.4f));
    }
    TG_CHECK(ShapesFrom(graph, balcony, 2).size() == 30);  // パネルの手すり: 手前と左右
    TG_CHECK(ShapesFrom(graph, balcony, 3).size() == 30);  // 隔て板: 1 階に 3 枚

    // 全部を出力へ繋ぐ。
    Graph all = graph;
    const uint64_t output = all.AddNode(kOutputNodeType, 0, 0)->id;
    for (int pin = 0; pin < 4; ++pin) all.AddLink(balcony, pin, output, 0);
    const BuildingMesh mesh = Evaluate(all);
    TG_CHECK(WindingMatchesNormals(mesh));
    TG_CHECK(test::Near(mesh.boundsMax.z, 7.5f + 1.4f));
    TG_CHECK(test::Near(mesh.boundsMin.x, -10.0f) && test::Near(mesh.boundsMax.x, 10.0f));
    TG_CHECK(test::Near(mesh.boundsMax.y, 30.0f));

    // 縦格子は桟の数だけ箱が増える。ID は重ならない。
    SetInt(graph, balcony, "railType", 1);
    const ShapeSet bars = ShapesFrom(graph, balcony, 2);
    TG_CHECK(bars.size() > 300);
    std::set<uint64_t> ids;
    for (const Shape& shape : bars) ids.insert(shape.id);
    TG_CHECK(ids.size() == bars.size());
}

TG_TEST("建物: 手すりは面の縁に立ち、面の外へはみ出さない") {
    Graph graph;
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;  // 20 × 15
    const uint64_t railing = Append(graph, "part.railing", lot);
    SetInt(graph, railing, "type", 0);
    TG_CHECK(ShapesFrom(graph, railing).size() == 4);
    const BuildingMesh mesh = BuildMesh(ShapesFrom(graph, railing));
    TG_CHECK(WindingMatchesNormals(mesh));
    TG_CHECK(test::Near(mesh.boundsMin.x, -10.0f) && test::Near(mesh.boundsMax.x, 10.0f));
    TG_CHECK(test::Near(mesh.boundsMin.z, -7.5f) && test::Near(mesh.boundsMax.z, 7.5f));
    TG_CHECK(test::Near(mesh.boundsMin.y, 0.0f) && test::Near(mesh.boundsMax.y, 1.1f));

    SetInt(graph, railing, "edges", 2);  // 手前のみ
    const ShapeSet front = ShapesFrom(graph, railing);
    TG_CHECK(front.size() == 1);
    if (front.size() == 1) TG_CHECK(test::Near(front[0].origin.z, 7.5f, 0.1f));  // 正面（+Z）側
}

TG_TEST("建物: 階段は立体の高さまで上り、立体の中に収まる") {
    Graph graph = BoxGraph(6.0f, 2.4f, 6.0f);
    const uint64_t extrude = graph.nodes[1].id;
    graph.links.pop_back();
    graph.RemoveNode(graph.nodes[2].id);
    const uint64_t stairs = Append(graph, "part.stairs", extrude);

    // 直進: 6 m を 0.2 m ずつ、30 段。
    SetInt(graph, stairs, "type", 0);
    const ShapeSet straight = ShapesFrom(graph, stairs, 0);
    TG_CHECK(straight.size() == 30);
    BuildingMesh mesh = BuildMesh(straight);
    TG_CHECK(WindingMatchesNormals(mesh));
    TG_CHECK(test::Near(mesh.boundsMax.y, 6.0f) && mesh.boundsMin.y > 0.1f);
    SetInt(graph, stairs, "solid", 1);
    TG_CHECK(test::Near(BuildMesh(ShapesFrom(graph, stairs, 0)).boundsMin.y, 0.0f));
    SetInt(graph, stairs, "solid", 0);

    // 折り返し: 2 階ぶん。1 階につき踊り場が 2 つ。
    SetInt(graph, stairs, "type", 1);
    TG_CHECK(ShapesFrom(graph, stairs, 1).size() == 4);
    Graph all = graph;
    const uint64_t output = all.AddNode(kOutputNodeType, 0, 0)->id;
    all.AddLink(stairs, 0, output, 0);
    all.AddLink(stairs, 1, output, 0);
    mesh = Evaluate(all);
    TG_CHECK(WindingMatchesNormals(mesh));
    TG_CHECK(test::Near(mesh.boundsMax.y, 6.0f));
    TG_CHECK(mesh.boundsMin.x > -3.001f && mesh.boundsMax.x < 3.001f);
    TG_CHECK(mesh.boundsMin.z > -1.201f && mesh.boundsMax.z < 1.201f);

    // 壁に置いた箱（上が Y）でも同じ高さまで上る。
    Graph onWall;
    const uint64_t wall = FrontWall(onWall);
    const uint64_t box = Append(onWall, "shape.box", wall);
    SetFloat(onWall, box, "height", 0.0f);
    const uint64_t wallStairs = Append(onWall, "part.stairs", box);
    SetInt(onWall, wallStairs, "up", 1);
    mesh = BuildMesh(ShapesFrom(onWall, wallStairs, 0));
    TG_CHECK(WindingMatchesNormals(mesh));
    TG_CHECK(test::Near(mesh.boundsMax.y, 30.0f));
    TG_CHECK(mesh.boundsMin.z > 7.499f && mesh.boundsMax.z < 7.5f + 2.801f);
}

TG_TEST("建物: 勾配屋根は上を向いた面になり、棟の高さまで上がる") {
    for (int roofType = 0; roofType < 3; ++roofType) {
        for (int direction = 0; direction < 2; ++direction) {
            Graph graph = BoxGraph(20.0f, 10.0f, 6.0f);
            const uint64_t extrude = graph.nodes[1].id;
            graph.links.pop_back();
            graph.RemoveNode(graph.nodes[2].id);
            const uint64_t faces = Append(graph, "shape.faces", extrude);
            const uint64_t roof = Append(graph, "roof.pitched", faces, 1);
            SetInt(graph, roof, "type", roofType);
            SetInt(graph, roof, "direction", direction);
            SetFloat(graph, roof, "overhang", 0.0f);

            const ShapeSet roofFaces = ShapesFrom(graph, roof, 0);
            TG_CHECK(roofFaces.size() == (roofType == 0 ? 2u : roofType == 1 ? 4u : 1u));
            for (const Shape& face : roofFaces) TG_CHECK(face.axisZ.y > 0.1f && face.tag == "roof");

            Graph all = graph;
            const uint64_t output = all.AddNode(kOutputNodeType, 0, 0)->id;
            all.AddLink(roof, 0, output, 0);
            all.AddLink(roof, 1, output, 0);
            const BuildingMesh mesh = Evaluate(all);
            TG_CHECK(WindingMatchesNormals(mesh));
            TG_CHECK(test::Near(mesh.boundsMin.y, 6.0f) && test::Near(mesh.boundsMax.y, 8.0f));
            TG_CHECK(test::Near(mesh.boundsMin.x, -10.0f) && test::Near(mesh.boundsMax.x, 10.0f));
            TG_CHECK(test::Near(mesh.boundsMin.z, -5.0f) && test::Near(mesh.boundsMax.z, 5.0f));
            // 屋根と妻壁を合わせると、上から見た面積が敷地と同じになる（隙間も重なりも無い）。
            float area = 0.0f;
            for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
                const auto& a = mesh.vertices[mesh.indices[i]].position;
                const auto& b = mesh.vertices[mesh.indices[i + 1]].position;
                const auto& c = mesh.vertices[mesh.indices[i + 2]].position;
                area += 0.5f * ((b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z));
            }
            TG_CHECK(test::Near(area, 200.0f, 1e-2f));
        }
    }
    // 屋根の面は矩形でないので、分割してもそのまま通る。
    Graph graph;
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;
    const uint64_t roof = Append(graph, "roof.pitched", lot);
    SetInt(graph, roof, "type", 1);
    const uint64_t split = Append(graph, "shape.split", roof);
    TG_CHECK(ShapesFrom(graph, split).size() == 4);
}

TG_TEST("建物: UV 投影で、面に合わせた UV は 0〜1 になる") {
    Graph graph;
    const uint64_t wall = FrontWall(graph);
    const uint64_t uv = Append(graph, "uv.project", wall);
    SetInt(graph, uv, "mode", 2);
    BuildingMesh mesh = BuildMesh(ShapesFrom(graph, uv));
    TG_CHECK(mesh.vertices.size() == 4);
    if (mesh.vertices.size() == 4) {
        // 左下、右下、右上、左上の順。V は下向き。
        TG_CHECK(test::Near(mesh.vertices[0].uv.x, 0.0f) && test::Near(mesh.vertices[0].uv.y, 1.0f));
        TG_CHECK(test::Near(mesh.vertices[2].uv.x, 1.0f) && test::Near(mesh.vertices[2].uv.y, 0.0f));
    }
    // 面ごと（メートル）+ 倍率: 20 × 30 m の壁を 0.5 倍で 10 × 15。
    SetInt(graph, uv, "mode", 1);
    SetFloat(graph, uv, "scaleU", 0.5f);
    SetFloat(graph, uv, "scaleV", 0.5f);
    mesh = BuildMesh(ShapesFrom(graph, uv));
    if (mesh.vertices.size() == 4) {
        TG_CHECK(test::Near(mesh.vertices[1].uv.x, 10.0f) && test::Near(mesh.vertices[1].uv.y, 15.0f));
    }
    // 90 度回すと、U が面の縦に沿う。接線も縦を向く。
    SetInt(graph, uv, "rotate", 1);
    mesh = BuildMesh(ShapesFrom(graph, uv));
    if (mesh.vertices.size() == 4) {
        TG_CHECK(test::Near(mesh.vertices[0].uv.x, 15.0f) && test::Near(mesh.vertices[3].uv.x, 0.0f));
        TG_CHECK(test::Near(mesh.vertices[0].tangent.y, -1.0f));
    }
    // 何も付けなければ、これまで通りの連続（メートル）。
    const BuildingMesh plain = BuildMesh(ShapesFrom(graph, wall));
    TG_CHECK(plain.bakeUvs.empty());
    if (plain.vertices.size() == 4) TG_CHECK(test::Near(plain.vertices[1].uv.x - plain.vertices[0].uv.x, 20.0f));
}

TG_TEST("建物: UV 展開は面を重ならないよう並べ、テクセル密度を揃える") {
    Graph graph = BoxGraph(20.0f, 10.0f, 30.0f);
    const uint64_t extrude = graph.nodes[1].id;
    graph.links.pop_back();
    graph.RemoveNode(graph.nodes[2].id);
    const uint64_t atlas = Append(graph, "uv.atlas", extrude);  // 16 px/m、1024、余白 2

    // 立体は 6 面に開く。
    ShapeSet shapes = ShapesFrom(graph, atlas);
    TG_CHECK(shapes.size() == 6);
    TG_CHECK(AtlasRectsAreDisjoint(shapes));
    for (const Shape& shape : shapes) {
        // 16 px/m のまま入る: 矩形の幅 = 面の幅 × 16 / 1024。
        TG_CHECK(test::Near(shape.atlasRect[2] - shape.atlasRect[0], shape.size.x * 16.0f / 1024.0f, 1e-3f));
        TG_CHECK(test::Near(shape.atlasRect[3] - shape.atlasRect[1], shape.size.y * 16.0f / 1024.0f, 1e-3f));
    }
    const BuildingMesh mesh = BuildMesh(shapes);
    TG_CHECK(mesh.bakeUvs.size() == mesh.vertices.size());
    for (const auto& uv : mesh.bakeUvs) TG_CHECK(uv.x >= 0.0f && uv.x <= 1.0f && uv.y >= 0.0f && uv.y <= 1.0f);

    // 入りきらない密度は、縦横の比を保ったまま下げて収める。
    SetFloat(graph, atlas, "density", 256.0f);
    shapes = ShapesFrom(graph, atlas);
    TG_CHECK(AtlasRectsAreDisjoint(shapes));
    for (const Shape& shape : shapes) {
        const float densityX = (shape.atlasRect[2] - shape.atlasRect[0]) / shape.size.x;
        const float densityY = (shape.atlasRect[3] - shape.atlasRect[1]) / shape.size.y;
        TG_CHECK(test::Near(densityX, densityY, densityX * 0.05f));
    }

    // いっぱいに広げる: 低い密度を指定しても、入るかぎり上げる。
    SetFloat(graph, atlas, "density", 1.0f);
    SetInt(graph, atlas, "fit", 1);
    shapes = ShapesFrom(graph, atlas);
    TG_CHECK(AtlasRectsAreDisjoint(shapes));
    float covered = 0.0f;
    for (const Shape& shape : shapes) {
        covered += (shape.atlasRect[2] - shape.atlasRect[0]) * (shape.atlasRect[3] - shape.atlasRect[1]);
    }
    TG_CHECK(covered > 0.4f);
    SetInt(graph, atlas, "fit", 0);

    // 重ねる: 同じ大きさの面（正面と裏、左と右）が同じ場所を使う。上と下は縦横が逆なので別になる。
    SetFloat(graph, atlas, "density", 16.0f);
    SetInt(graph, atlas, "share", 1);
    shapes = ShapesFrom(graph, atlas);
    std::set<std::pair<float, float>> corners;
    for (const Shape& shape : shapes) {
        TG_CHECK(shape.atlasValid);
        corners.insert({shape.atlasRect[0], shape.atlasRect[1]});
    }
    TG_CHECK(corners.size() == 4);

    // 確認用の画像に、塗られたピクセルがある。
    const std::vector<uint8_t> image = DrawUvLayout(shapes, 64);
    TG_CHECK(image.size() == 64u * 64u * 4u);
    bool painted = false;
    for (size_t i = 0; i < image.size(); i += 4) painted = painted || image[i] > 60;
    TG_CHECK(painted);

    // 展開のあとで割ると、割り付けは外れる。
    const uint64_t split = Append(graph, "shape.split", atlas);
    for (const Shape& shape : ShapesFrom(graph, split)) TG_CHECK(!shape.atlasValid);
}

TG_TEST("建物: マンションのグラフは面の向きが揃い、ベイク用の UV が重ならない") {
    const Graph graph = MakeApartmentGraph();
    const ShapeSet shapes = EvaluateShapes(graph);
    TG_CHECK(!shapes.empty());
    TG_CHECK(AtlasRectsAreDisjoint(shapes));
    std::set<uint64_t> ids;
    for (const Shape& shape : shapes) ids.insert(shape.id);
    TG_CHECK(ids.size() == shapes.size());

    const BuildingMesh mesh = BuildMesh(shapes);
    TG_CHECK(WindingMatchesNormals(mesh));
    TG_CHECK(mesh.bakeUvs.size() == mesh.vertices.size());
    std::set<std::string> materials;
    for (const SubMesh& sub : mesh.subMeshes) materials.insert(sub.material);
    for (const char* name : {"wall", "window", "window_lit", "door", "concrete", "roof"}) TG_CHECK(materials.contains(name));
    TG_CHECK(test::Near(mesh.boundsMax.z, 5.5f + 1.4f));    // 正面のバルコニー
    TG_CHECK(test::Near(mesh.boundsMin.z, -5.5f - 1.3f));   // 裏の開放廊下
    TG_CHECK(test::Near(mesh.boundsMin.x, -15.0f - 2.4f));  // 妻側の外階段
    TG_CHECK(mesh.boundsMax.y > 32.0f);                     // 塔屋

    // 保存して読み直しても同じ。
    const std::filesystem::path path = std::filesystem::temp_directory_path() / L"terrain_graph_apartment_test.tgbuilding";
    TG_CHECK(SaveGraph(path, graph));
    Graph loaded;
    std::string error;
    TG_CHECK(LoadGraph(path, loaded, error));
    TG_CHECK(loaded == graph);
    std::error_code ec;
    std::filesystem::remove(path, ec);
}

TG_TEST("建物: どのノードも、空・面・立体のどれを入れても壊れない") {
    for (const NodeDef& def : AllNodeDefs()) {
        if (def.inputs.empty() || def.outputs.empty()) continue;
        for (int source = 0; source < 3; ++source) {
            Graph graph;
            uint64_t from = graph.AddNode("lot.rect", 0, 0)->id;
            if (source == 1) from = Append(graph, "shape.extrude", from);
            if (source == 2) from = Append(graph, "shape.select", from);  // 一致しないので空
            const uint64_t node = Append(graph, def.type, from);
            const uint64_t output = graph.AddNode(kOutputNodeType, 0, 0)->id;
            for (int pin = 0; pin < static_cast<int>(def.outputs.size()); ++pin) graph.AddLink(node, pin, output, 0);
            const BuildingMesh mesh = Evaluate(graph);
            TG_CHECK(WindingMatchesNormals(mesh));
            TG_CHECK(mesh.indices.size() % 3 == 0);
        }
    }
}

// --- 屋上の設備 -------------------------------------------------------------------

TG_TEST("建物: ばらまいて置くと、縁と間隔を守って重ならずに並ぶ") {
    Graph graph;
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;  // 20 × 15、原点が中心
    const uint64_t scatter = Append(graph, "shape.scatter", lot);
    SetInt(graph, scatter, "count", 20);
    SetInt(graph, scatter, "direction", 1);
    const ShapeSet shapes = ShapesFrom(graph, scatter);
    TG_CHECK(shapes.size() > 10 && shapes.size() <= 20);

    // 敷地の座標では、箱の X は +X、Y は -Z。縁から 0.6、箱どうしは 0.4 空く。
    struct Rect {
        float x0, z0, x1, z1;
    };
    std::vector<Rect> rects;
    std::set<uint64_t> ids;
    for (const Shape& shape : shapes) {
        TG_CHECK(!shape.IsFace() && test::Near(shape.origin.y, 0.0f) && shape.size.z > 0.5f);
        rects.push_back({shape.origin.x, shape.origin.z - shape.size.y, shape.origin.x + shape.size.x, shape.origin.z});
        ids.insert(shape.id);
    }
    TG_CHECK(ids.size() == shapes.size());
    const float eps = 1e-3f;
    for (size_t i = 0; i < rects.size(); ++i) {
        const Rect& a = rects[i];
        TG_CHECK(a.x0 >= -10.0f + 0.6f - eps && a.x1 <= 10.0f - 0.6f + eps);
        TG_CHECK(a.z0 >= -7.5f + 0.6f - eps && a.z1 <= 7.5f - 0.6f + eps);
        for (size_t k = i + 1; k < rects.size(); ++k) {
            const Rect& b = rects[k];
            const bool apart = a.x1 + 0.4f <= b.x0 + eps || b.x1 + 0.4f <= a.x0 + eps || a.z1 + 0.4f <= b.z0 + eps ||
                               b.z1 + 0.4f <= a.z0 + eps;
            TG_CHECK(apart);
        }
    }
    TG_CHECK(WindingMatchesNormals(BuildMesh(shapes)));

    // 同じシードなら同じ場所、シードを変えると場所が変わる。
    const ShapeSet again = ShapesFrom(graph, scatter);
    TG_CHECK(again.size() == shapes.size());
    if (again.size() == shapes.size() && !shapes.empty()) TG_CHECK(test::Near(again[0].origin.x, shapes[0].origin.x));
    Graph other = graph;
    other.seed = 5;
    const ShapeSet moved = ShapesFrom(other, scatter);
    TG_CHECK(!moved.empty() && !test::Near(moved[0].origin.x, shapes[0].origin.x));

    // 場所が無ければ、置けるぶんだけ置く。
    SetFloat(graph, scatter, "width", 9.0f);
    SetFloat(graph, scatter, "length", 9.0f);
    SetFloat(graph, scatter, "variation", 0.0f);
    SetInt(graph, scatter, "direction", 0);
    TG_CHECK(ShapesFrom(graph, scatter).size() <= 2);
}

TG_TEST("建物: ばらまいて置くとき、避ける形状の上には置かない") {
    Graph graph;
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;  // 20 × 15
    const uint64_t box = Append(graph, "shape.box", lot);
    SetFloat(graph, box, "width", 12.0f);  // 中央に 12 × 9 の塔屋。x は ±6、z は ±4.5
    SetFloat(graph, box, "height", 9.0f);
    const uint64_t scatter = Append(graph, "shape.scatter", lot);
    SetInt(graph, scatter, "count", 30);
    TG_CHECK(graph.AddLink(box, 0, scatter, 1) != 0);  // 「避ける形状」へ繋ぐ
    const ShapeSet shapes = ShapesFrom(graph, scatter);
    TG_CHECK(shapes.size() > 5);
    for (const Shape& shape : shapes) {
        const float x0 = shape.origin.x, x1 = shape.origin.x + shape.size.x;
        const float z0 = shape.origin.z - shape.size.y, z1 = shape.origin.z;
        const bool apart = x1 <= -6.0f - 0.399f || x0 >= 6.0f + 0.399f || z1 <= -4.5f - 0.399f || z0 >= 4.5f + 0.399f;
        TG_CHECK(apart);
    }

    // 2 つ目の入力へのリンクも、保存して読み直すと残る。
    Graph saved = graph;
    Append(saved, kOutputNodeType, scatter);
    Graph loaded;
    std::string error;
    TG_CHECK(FromJson(ToJson(saved), loaded, error));
    TG_CHECK(loaded == saved);
    TG_CHECK(EvaluateShapes(loaded).size() == shapes.size());
}

TG_TEST("建物: 円柱は箱と同じ範囲に収まり、ベイク用の UV は 1 つの矩形の中に入る") {
    Graph graph;
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;
    const uint64_t box = Append(graph, "shape.box", lot);  // 4 × 3 × 2.8、中央
    SetInt(graph, box, "shape", 1);
    const ShapeSet shapes = ShapesFrom(graph, box);
    TG_CHECK(shapes.size() == 1 && shapes[0].round);
    const BuildingMesh mesh = BuildMesh(shapes);
    TG_CHECK(mesh.indices.size() == 20u * 6u + 2u * 20u * 3u);  // 側面 20 枚 + 蓋 2 枚
    TG_CHECK(WindingMatchesNormals(mesh));
    TG_CHECK(test::Near(mesh.boundsMin.x, -2.0f, 1e-3f) && test::Near(mesh.boundsMax.x, 2.0f, 1e-3f));
    TG_CHECK(test::Near(mesh.boundsMin.y, 0.0f) && test::Near(mesh.boundsMax.y, 2.8f));
    TG_CHECK(test::Near(mesh.boundsMin.z, -1.5f, 1e-3f) && test::Near(mesh.boundsMax.z, 1.5f, 1e-3f));

    // UV 展開: 立体のまま 1 つの矩形を取り、側面・上・下がその中に並ぶ。
    const uint64_t atlas = Append(graph, "uv.atlas", box);
    const ShapeSet packed = ShapesFrom(graph, atlas);
    TG_CHECK(packed.size() == 1 && packed[0].atlasValid && !packed[0].IsFace());
    const BuildingMesh baked = BuildMesh(packed);
    TG_CHECK(baked.bakeUvs.size() == baked.vertices.size());
    if (packed.size() == 1) {
        const float* rect = packed[0].atlasRect;
        float minU = 1.0f, maxU = 0.0f;
        for (const auto& uv : baked.bakeUvs) {
            TG_CHECK(uv.x >= rect[0] - 1e-4f && uv.x <= rect[2] + 1e-4f && uv.y >= rect[1] - 1e-4f && uv.y <= rect[3] + 1e-4f);
            minU = std::min(minU, uv.x);
            maxU = std::max(maxU, uv.x);
        }
        TG_CHECK(test::Near(minU, rect[0], 1e-3f) && test::Near(maxU, rect[2], 1e-3f));  // 矩形を横いっぱいに使う
    }
}

// --- タワーマンション -------------------------------------------------------------

TG_TEST("建物: バルコニーの角を延ばすと、四周が隙間も重なりもなく繋がる") {
    Graph graph = BoxGraph(20.0f, 10.0f, 3.0f);
    const uint64_t extrude = graph.nodes[1].id;
    graph.links.pop_back();
    graph.RemoveNode(graph.nodes[2].id);
    const uint64_t faces = Append(graph, "shape.faces", extrude);
    const uint64_t balcony = Append(graph, "part.balcony", faces);  // 側面 4 枚、出幅 1.4
    SetInt(graph, balcony, "corner", 1);

    // 床の面積の合計が、建物のまわりの幅 1.4 の輪と同じになる。
    const ShapeSet slabs = ShapesFrom(graph, balcony, 1);
    TG_CHECK(slabs.size() == 4);
    float area = 0.0f;
    for (const Shape& slab : slabs) area += slab.size.x * slab.size.z;
    TG_CHECK(test::Near(area, (20.0f + 10.0f) * 2.0f * 1.4f + 4.0f * 1.4f * 1.4f, 1e-2f));
    const BuildingMesh floor = BuildMesh(slabs);
    TG_CHECK(test::Near(floor.boundsMin.x, -11.4f) && test::Near(floor.boundsMax.x, 11.4f));
    TG_CHECK(test::Near(floor.boundsMin.z, -6.4f) && test::Near(floor.boundsMax.z, 6.4f));

    // 手すりは 1 面につき手前と右の 2 枚。床の外へはみ出さない。
    const ShapeSet rails = ShapesFrom(graph, balcony, 2);
    TG_CHECK(rails.size() == 8);
    const BuildingMesh railMesh = BuildMesh(rails);
    TG_CHECK(WindingMatchesNormals(railMesh));
    TG_CHECK(test::Near(railMesh.boundsMin.x, -11.4f) && test::Near(railMesh.boundsMax.x, 11.4f));
    TG_CHECK(test::Near(railMesh.boundsMin.z, -6.4f) && test::Near(railMesh.boundsMax.z, 6.4f));
}

TG_TEST("建物: 上面を内側へ寄せて押し出すと、段になった建物を積める") {
    Graph graph = BoxGraph(30.0f, 30.0f, 9.0f);
    const uint64_t extrude = graph.nodes[1].id;
    graph.links.pop_back();
    graph.RemoveNode(graph.nodes[2].id);
    const uint64_t faces = Append(graph, "shape.faces", extrude);
    const uint64_t setback = Append(graph, "shape.inset", faces, 1);
    SetFloat(graph, setback, "side", 3.0f);
    SetFloat(graph, setback, "top", 3.0f);
    SetFloat(graph, setback, "bottom", 3.0f);
    const uint64_t upper = Append(graph, "shape.extrude", setback);
    SetFloat(graph, upper, "height", 50.0f);
    const BuildingMesh mesh = BuildMesh(ShapesFrom(graph, upper));
    TG_CHECK(test::Near(mesh.boundsMin.y, 9.0f) && test::Near(mesh.boundsMax.y, 59.0f));
    TG_CHECK(test::Near(mesh.boundsMin.x, -12.0f) && test::Near(mesh.boundsMax.x, 12.0f));
    TG_CHECK(test::Near(mesh.boundsMin.z, -12.0f) && test::Near(mesh.boundsMax.z, 12.0f));
    TG_CHECK(WindingMatchesNormals(mesh));
}

TG_TEST("建物: タワーマンションのグラフは基壇・高層部・頂部が積み上がり、面の向きが揃う") {
    const Graph graph = MakeTowerApartmentGraph();
    const ShapeSet shapes = EvaluateShapes(graph);
    TG_CHECK(!shapes.empty());
    std::set<uint64_t> ids;
    for (const Shape& shape : shapes) ids.insert(shape.id);
    TG_CHECK(ids.size() == shapes.size());

    const BuildingMesh mesh = BuildMesh(shapes);
    TG_CHECK(WindingMatchesNormals(mesh));
    std::set<std::string> materials;
    for (const SubMesh& sub : mesh.subMeshes) materials.insert(sub.material);
    for (const char* name : {"wall", "window", "window_lit", "glass_rail", "concrete", "roof", "beacon"}) {
        TG_CHECK(materials.contains(name));
    }
    // 基壇は敷地いっぱい（正面は庇が 3 m 出る）。高さは 基壇 9 + 36 階 × 3.2 + 障害灯の柱 3.6 + 灯 0.5。
    TG_CHECK(test::Near(mesh.boundsMin.x, -17.0f) && test::Near(mesh.boundsMax.x, 17.0f));
    TG_CHECK(test::Near(mesh.boundsMin.z, -17.0f) && test::Near(mesh.boundsMax.z, 20.0f));
    TG_CHECK(test::Near(mesh.boundsMax.y, 9.0f + 36.0f * 3.2f + 3.6f + 0.5f, 1e-2f));

    Graph loaded;
    std::string error;
    TG_CHECK(FromJson(ToJson(graph), loaded, error));
    TG_CHECK(loaded == graph);
}

// --- 先細り・ドーム・球・寝かせた円柱 ---------------------------------------------

TG_TEST("建物: 先細りの円柱は上が細くなり、1 で尖って上の蓋が無くなる") {
    Graph graph;
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;
    const uint64_t box = Append(graph, "shape.box", lot);  // 4 × 3 × 2.8、中央
    SetInt(graph, box, "shape", 1);
    SetFloat(graph, box, "taper", 0.5f);
    ShapeSet shapes = ShapesFrom(graph, box);
    TG_CHECK(shapes.size() == 1 && shapes[0].round && test::Near(shapes[0].topScale, 0.5f));
    BuildingMesh mesh = BuildMesh(shapes);
    TG_CHECK(mesh.indices.size() == 20u * 6u + 2u * 20u * 3u);
    TG_CHECK(WindingMatchesNormals(mesh));
    // 底は箱と同じ範囲。上の輪は半分の大きさ。
    TG_CHECK(test::Near(mesh.boundsMin.x, -2.0f, 1e-3f) && test::Near(mesh.boundsMax.x, 2.0f, 1e-3f));
    TG_CHECK(test::Near(mesh.boundsMax.y, 2.8f));
    float topExtent = 0.0f;
    for (const renderer::MeshVertex& vertex : mesh.vertices) {
        if (vertex.position.y > 2.7f) topExtent = std::max(topExtent, std::abs(vertex.position.x));
    }
    TG_CHECK(test::Near(topExtent, 1.0f, 1e-3f));

    SetFloat(graph, box, "taper", 1.0f);
    mesh = BuildMesh(ShapesFrom(graph, box));
    TG_CHECK(mesh.indices.size() == 20u * 3u + 20u * 3u);  // 側面は三角形 20 枚、蓋は下だけ
    TG_CHECK(WindingMatchesNormals(mesh));
}

TG_TEST("建物: 先細りの箱は側面が台形になり、上面が縮む") {
    Graph graph;
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;
    const uint64_t box = Append(graph, "shape.box", lot);  // 4 × 3 × 2.8
    SetFloat(graph, box, "taper", 0.5f);
    const uint64_t faces = Append(graph, "shape.faces", box);
    const ShapeSet sides = EvaluateShapes(WithOutputFrom(graph, faces, 0));
    const ShapeSet top = EvaluateShapes(WithOutputFrom(graph, faces, 1));
    TG_CHECK(sides.size() == 4 && top.size() == 1);
    for (const Shape& side : sides) TG_CHECK(side.IsTapered());
    TG_CHECK(test::Near(top[0].size.x, 2.0f) && test::Near(top[0].size.y, 1.5f));
    const BuildingMesh mesh = BuildMesh(ShapesFrom(graph, box));
    TG_CHECK(WindingMatchesNormals(mesh));
    TG_CHECK(test::Near(mesh.boundsMin.x, -2.0f) && test::Near(mesh.boundsMax.x, 2.0f));
    TG_CHECK(test::Near(mesh.boundsMax.y, 2.8f));

    // 尖らせると上面が無くなる（四角錐）。
    SetFloat(graph, box, "taper", 1.0f);
    TG_CHECK(EvaluateShapes(WithOutputFrom(graph, faces, 1)).empty());
    TG_CHECK(WindingMatchesNormals(BuildMesh(ShapesFrom(graph, box))));
}

TG_TEST("建物: ドームと球は箱の範囲に収まり、面の向きが揃う") {
    Graph graph;
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;
    const uint64_t box = Append(graph, "shape.box", lot);  // 4 × 3 × 2.8
    for (const int shape : {2, 3}) {
        SetInt(graph, box, "shape", shape);
        const ShapeSet shapes = ShapesFrom(graph, box);
        TG_CHECK(shapes.size() == 1 && shapes[0].round && shapes[0].dome == shape - 1);
        const BuildingMesh mesh = BuildMesh(shapes);
        TG_CHECK(!mesh.indices.empty());
        TG_CHECK(WindingMatchesNormals(mesh));
        TG_CHECK(test::Near(mesh.boundsMin.x, -2.0f, 1e-3f) && test::Near(mesh.boundsMax.x, 2.0f, 1e-3f));
        TG_CHECK(test::Near(mesh.boundsMin.z, -1.5f, 1e-3f) && test::Near(mesh.boundsMax.z, 1.5f, 1e-3f));
        TG_CHECK(test::Near(mesh.boundsMin.y, 0.0f, 1e-3f) && test::Near(mesh.boundsMax.y, 2.8f, 1e-3f));
    }
}

TG_TEST("建物: 円柱の軸を寝かせても、占める範囲は変わらない") {
    Graph graph;
    const uint64_t lot = graph.AddNode("lot.rect", 0, 0)->id;
    const uint64_t box = Append(graph, "shape.box", lot);  // 4 × 3 × 2.8
    SetInt(graph, box, "shape", 1);
    for (const int axis : {1, 2}) {
        SetInt(graph, box, "axis", axis);
        const ShapeSet shapes = ShapesFrom(graph, box);
        TG_CHECK(shapes.size() == 1);
        // 軸（立体の Z）が、横なら建物の X、縦なら敷地の奥（-Z）を向く。
        TG_CHECK(test::Near(std::abs(axis == 1 ? shapes[0].axisZ.x : shapes[0].axisZ.z), 1.0f));
        TG_CHECK(test::Near(shapes[0].size.z, axis == 1 ? 4.0f : 3.0f));
        const BuildingMesh mesh = BuildMesh(shapes);
        TG_CHECK(WindingMatchesNormals(mesh));
        TG_CHECK(test::Near(mesh.boundsMin.x, -2.0f, 1e-3f) && test::Near(mesh.boundsMax.x, 2.0f, 1e-3f));
        TG_CHECK(test::Near(mesh.boundsMin.z, -1.5f, 1e-3f) && test::Near(mesh.boundsMax.z, 1.5f, 1e-3f));
        TG_CHECK(test::Near(mesh.boundsMin.y, 0.0f, 1e-3f) && test::Near(mesh.boundsMax.y, 2.8f, 1e-3f));
    }
}

TG_TEST("建物: 工場のグラフは建屋・事務所・プラントが敷地に収まり、面の向きが揃う") {
    const Graph graph = MakeFactoryGraph();
    const ShapeSet shapes = EvaluateShapes(graph);
    TG_CHECK(!shapes.empty());
    std::set<uint64_t> ids;
    for (const Shape& shape : shapes) ids.insert(shape.id);
    TG_CHECK(ids.size() == shapes.size());

    const BuildingMesh mesh = BuildMesh(shapes);
    TG_CHECK(WindingMatchesNormals(mesh));
    std::set<std::string> materials;
    for (const SubMesh& sub : mesh.subMeshes) materials.insert(sub.material);
    for (const char* name : {"siding", "shutter", "window", "window_lit", "roof", "pipe", "wall", "tank", "chimney", "concrete"}) {
        TG_CHECK(materials.contains(name));
    }
    // 敷地は 84 × 56。いちばん高いのは煙突（舗装 0.15 + 46）。
    TG_CHECK(test::Near(mesh.boundsMin.x, -42.0f) && test::Near(mesh.boundsMax.x, 42.0f));
    TG_CHECK(test::Near(mesh.boundsMin.z, -28.0f) && test::Near(mesh.boundsMax.z, 28.0f));
    TG_CHECK(test::Near(mesh.boundsMax.y, 46.15f, 1e-2f));
    // のこぎり屋根は 6 山、サイロは 4 本（円柱 + 屋根）、配管は 3 本。
    int roofs = 0, tanks = 0, pipes = 0;
    for (const Shape& shape : shapes) {
        if (shape.tag == "roof" && shape.material == "roof") ++roofs;
        if (shape.material == "tank" && shape.round) ++tanks;
        if (shape.material == "pipe") ++pipes;
    }
    TG_CHECK(roofs == 6);
    TG_CHECK(tanks == 4 * 2 + 1 + 2 + 2);  // サイロ、球、横置き 2、ドーム屋根のタンク
    TG_CHECK(pipes == 3);

    Graph loaded;
    std::string error;
    TG_CHECK(FromJson(ToJson(graph), loaded, error));
    TG_CHECK(loaded == graph);
}

// --- 多角形の敷地 -----------------------------------------------------------------

namespace {

// 多角形の敷地 → 押し出し。戻り値は押し出しの ID。
uint64_t PolygonVolume(Graph& graph, const char* points, float height) {
    Node* lot = graph.AddNode("lot.polygon", 0, 0);
    Graph::Param(*lot, "points")->text = points;
    const uint64_t extrude = Append(graph, "shape.extrude", lot->id);
    SetFloat(graph, extrude, "height", height);
    return extrude;
}

// メッシュを上から見た面積（上向きの三角形だけを足す）。
float TopArea(const BuildingMesh& mesh) {
    float area = 0.0f;
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto& a = mesh.vertices[mesh.indices[i]];
        const auto& b = mesh.vertices[mesh.indices[i + 1]];
        const auto& c = mesh.vertices[mesh.indices[i + 2]];
        if (a.normal.y < 0.5f) continue;
        area += 0.5f * ((b.position.z - a.position.z) * (c.position.x - a.position.x) -
                        (b.position.x - a.position.x) * (c.position.z - a.position.z));
    }
    return area;
}

// L 字（へこんだ角が 1 つ）。面積は 20 × 15 - 10 × 7 = 230、周の長さは 70。
constexpr const char* kLShape = "-10,7.5 10,7.5 10,-0.5 0,-0.5 0,-7.5 -10,-7.5";

}  // namespace

TG_TEST("建物: 頂点の文字列は読み書きで往復し、読めない項目は飛ばす") {
    const std::vector<Point2> points = ParsePoints("-10,7.5 10,7.5;  6,-7.5\n-10,-7.5 abc 3,");
    TG_CHECK(points.size() == 4);
    if (points.size() == 4) TG_CHECK(test::Near(points[2].x, 6.0f) && test::Near(points[2].z, -7.5f));
    TG_CHECK(FormatPoints(points) == "-10,7.5 10,7.5 6,-7.5 -10,-7.5");
    TG_CHECK(ParsePoints(FormatPoints(points)).size() == 4);
}

TG_TEST("建物: 多角形の敷地を押し出すと、辺ごとに外向きの壁ができる") {
    Graph graph;
    const uint64_t extrude = PolygonVolume(graph, "-10,7.5 10,7.5 6,-7.5 -10,-7.5", 12.0f);  // 台形
    const BuildingMesh mesh = BuildMesh(ShapesFrom(graph, extrude));
    TG_CHECK(WindingMatchesNormals(mesh));
    TG_CHECK(test::Near(mesh.boundsMin.x, -10.0f) && test::Near(mesh.boundsMax.x, 10.0f));
    TG_CHECK(test::Near(mesh.boundsMin.y, 0.0f) && test::Near(mesh.boundsMax.y, 12.0f));
    TG_CHECK(test::Near(mesh.boundsMin.z, -7.5f) && test::Near(mesh.boundsMax.z, 7.5f));
    TG_CHECK(test::Near(TopArea(mesh), (20.0f + 16.0f) * 0.5f * 15.0f, 1e-2f));

    // 面に分ける: 壁は 4 枚。正面（+Z）は幅 20、斜めの辺は右の壁になり、長さは斜辺。
    const uint64_t faces = Append(graph, "shape.faces", extrude);
    const ShapeSet walls = ShapesFrom(graph, faces, 0);
    TG_CHECK(walls.size() == 4);
    std::set<std::string> tags;
    for (const Shape& wall : walls) {
        tags.insert(wall.tag);
        TG_CHECK(wall.IsRectFace() && test::Near(wall.size.y, 12.0f) && test::Near(wall.axisY.y, 1.0f));
        if (wall.tag == "front") TG_CHECK(test::Near(wall.size.x, 20.0f) && test::Near(wall.axisZ.z, 1.0f));
        if (wall.tag == "right") TG_CHECK(test::Near(wall.size.x, std::sqrt(16.0f + 225.0f), 1e-3f) && wall.axisZ.x > 0.9f);
    }
    TG_CHECK(tags.size() == 4);
    TG_CHECK(ShapesFrom(graph, faces, 1).size() == 1);  // 上面は多角形 1 枚

    // 壁は矩形の面なので、これまで通り階とスパンに割れる。
    const uint64_t floors = Append(graph, "shape.split", faces);
    SetFloat(graph, floors, "size", 3.0f);
    TG_CHECK(ShapesFrom(graph, floors).size() == 16);

    // 時計回りに描いても同じ形になる。
    Graph reversed;
    const uint64_t other = PolygonVolume(reversed, "-10,-7.5 6,-7.5 10,7.5 -10,7.5", 12.0f);
    const BuildingMesh otherMesh = BuildMesh(ShapesFrom(reversed, other));
    TG_CHECK(WindingMatchesNormals(otherMesh));
    TG_CHECK(test::Near(TopArea(otherMesh), 270.0f, 1e-2f));

    // 頂点が足りない敷地は何も出さない。
    Graph empty;
    TG_CHECK(ShapesFrom(empty, PolygonVolume(empty, "0,0 5,0", 12.0f)).empty());
}

TG_TEST("建物: へこんだ多角形（L 字）も、隙間も重なりもなく三角形に割れる") {
    Graph graph;
    const uint64_t extrude = PolygonVolume(graph, kLShape, 9.0f);
    const BuildingMesh mesh = BuildMesh(ShapesFrom(graph, extrude));
    TG_CHECK(WindingMatchesNormals(mesh));
    TG_CHECK(test::Near(TopArea(mesh), 230.0f, 1e-2f));
    const uint64_t faces = Append(graph, "shape.faces", extrude);
    TG_CHECK(ShapesFrom(graph, faces, 0).size() == 6);
    // 壁の面積の合計は、周の長さ × 高さ。
    float wallArea = 0.0f;
    for (const Shape& wall : ShapesFrom(graph, faces, 0)) wallArea += wall.size.x * wall.size.y;
    TG_CHECK(test::Near(wallArea, 70.0f * 9.0f, 1e-2f));
}

TG_TEST("建物: 多角形の上面は、内側へ寄せて段を積んだり、床を下げたりできる") {
    Graph graph;
    const uint64_t extrude = PolygonVolume(graph, kLShape, 9.0f);
    const uint64_t faces = Append(graph, "shape.faces", extrude);
    const uint64_t inset = Append(graph, "shape.inset", faces, 1);
    SetFloat(graph, inset, "side", 1.0f);

    // 内側と枠を合わせると、元の面積になる。
    const ShapeSet inner = ShapesFrom(graph, inset, 0);
    const ShapeSet frame = ShapesFrom(graph, inset, 1);
    TG_CHECK(inner.size() == 1 && frame.size() == 6);
    Graph both = graph;
    const uint64_t output = both.AddNode(kOutputNodeType, 0, 0)->id;
    both.AddLink(inset, 0, output, 0);
    both.AddLink(inset, 1, output, 0);
    const BuildingMesh mesh = Evaluate(both);
    TG_CHECK(WindingMatchesNormals(mesh));
    TG_CHECK(test::Near(TopArea(mesh), 230.0f, 1e-2f));
    // 内側は周を 1 m 寄せた形: 230 - 周 70 × 1 + 角のぶん（出た角 5 つで +5、へこんだ角 1 つで -1）。
    TG_CHECK(test::Near(TopArea(BuildMesh(inner)), 230.0f - 70.0f + 4.0f, 1e-2f));

    // 内側をもう一度押し出すと、上の段になる。
    const uint64_t upper = Append(graph, "shape.extrude", inset);
    SetFloat(graph, upper, "height", 20.0f);
    const BuildingMesh tower = BuildMesh(ShapesFrom(graph, upper));
    TG_CHECK(WindingMatchesNormals(tower));
    TG_CHECK(test::Near(tower.boundsMin.y, 9.0f) && test::Near(tower.boundsMax.y, 29.0f));
    TG_CHECK(test::Near(tower.boundsMin.x, -9.0f) && test::Near(tower.boundsMax.x, 9.0f));

    // 面を動かすと、辺ごとの側面で段差が埋まる。
    const uint64_t push = Append(graph, "shape.push", inset);
    SetFloat(graph, push, "depth", -0.5f);
    TG_CHECK(ShapesFrom(graph, push, 1).size() == 6);
    Graph pushed = graph;
    const uint64_t pushedOutput = pushed.AddNode(kOutputNodeType, 0, 0)->id;
    pushed.AddLink(push, 0, pushedOutput, 0);
    pushed.AddLink(push, 1, pushedOutput, 0);
    TG_CHECK(WindingMatchesNormals(Evaluate(pushed)));

    // 寄せすぎると内側は残らず、全体が枠になる。
    SetFloat(graph, inset, "side", 30.0f);
    TG_CHECK(ShapesFrom(graph, inset, 0).empty() && ShapesFrom(graph, inset, 1).size() == 1);
}

TG_TEST("建物: 多角形の面の上の設備と手すりは、多角形の外へ出ない") {
    Graph graph;
    Node* lot = graph.AddNode("lot.polygon", 0, 0);
    Graph::Param(*lot, "points")->text = kLShape;
    const uint64_t lotId = lot->id;
    const std::vector<Point2> outline = ParsePoints(kLShape);
    auto inside = [&](float x, float z) {
        bool result = false;
        for (size_t i = 0, k = outline.size() - 1; i < outline.size(); k = i++) {
            if ((outline[i].z > z) != (outline[k].z > z) &&
                x < (outline[k].x - outline[i].x) * (z - outline[i].z) / (outline[k].z - outline[i].z) + outline[i].x) {
                result = !result;
            }
        }
        return result;
    };

    const uint64_t scatter = Append(graph, "shape.scatter", lotId);
    SetInt(graph, scatter, "count", 40);
    const ShapeSet boxes = ShapesFrom(graph, scatter);
    TG_CHECK(boxes.size() > 10);
    for (const Shape& box : boxes) {
        // 箱の X は +X、Y は -Z。
        for (int corner = 0; corner < 4; ++corner) {
            TG_CHECK(inside(box.origin.x + ((corner & 1) ? box.size.x : 0.0f), box.origin.z - ((corner & 2) ? box.size.y : 0.0f)));
        }
    }

    // 置いたものは箱で、メッシュも敷地の中に収まる（面の多角形を引き継がない）。
    const BuildingMesh boxMesh = BuildMesh(boxes);
    TG_CHECK(boxMesh.indices.size() == boxes.size() * 36);
    TG_CHECK(boxMesh.boundsMin.x >= -10.0f && boxMesh.boundsMax.x <= 10.0f);
    TG_CHECK(boxMesh.boundsMin.z >= -7.5f && boxMesh.boundsMax.z <= 7.5f);

    const uint64_t railing = Append(graph, "part.railing", lotId);
    SetInt(graph, railing, "type", 0);
    const ShapeSet rails = ShapesFrom(graph, railing);
    TG_CHECK(rails.size() == 6);
    const BuildingMesh mesh = BuildMesh(rails);
    TG_CHECK(WindingMatchesNormals(mesh));
    TG_CHECK(test::Near(mesh.boundsMin.x, -10.0f) && test::Near(mesh.boundsMax.x, 10.0f));
    TG_CHECK(test::Near(mesh.boundsMin.z, -7.5f) && test::Near(mesh.boundsMax.z, 7.5f));
}

TG_TEST("建物: 多角形の形状を入れても、どのノードも壊れない") {
    for (const NodeDef& def : AllNodeDefs()) {
        if (def.inputs.empty() || def.outputs.empty()) continue;
        for (int source = 0; source < 2; ++source) {
            Graph graph;
            Node* lot = graph.AddNode("lot.polygon", 0, 0);
            Graph::Param(*lot, "points")->text = kLShape;
            uint64_t from = lot->id;
            if (source == 1) from = Append(graph, "shape.extrude", from);
            const uint64_t node = Append(graph, def.type, from);
            const uint64_t output = graph.AddNode(kOutputNodeType, 0, 0)->id;
            for (int pin = 0; pin < static_cast<int>(def.outputs.size()); ++pin) graph.AddLink(node, pin, output, 0);
            const BuildingMesh mesh = Evaluate(graph);
            TG_CHECK(WindingMatchesNormals(mesh));
            // UV 展開を通しても、ベイク用の UV が全頂点ぶんできる。
            Graph packed = graph;
            packed.links.erase(std::remove_if(packed.links.begin(), packed.links.end(),
                                              [output](const Link& link) { return link.toNode == output; }),
                               packed.links.end());
            const uint64_t atlas = packed.AddNode("uv.atlas", 0, 0)->id;
            for (int pin = 0; pin < static_cast<int>(def.outputs.size()); ++pin) packed.AddLink(node, pin, atlas, 0);
            packed.AddLink(atlas, 0, output, 0);
            const BuildingMesh bakedMesh = Evaluate(packed);
            TG_CHECK(WindingMatchesNormals(bakedMesh));
            TG_CHECK(bakedMesh.vertices.empty() || bakedMesh.bakeUvs.size() == bakedMesh.vertices.size());
        }
    }
}

namespace {

// 敷地 → 部品を置く → 出力。
Graph PartGraph(int up) {
    Graph graph;
    Node* lot = graph.AddNode("lot.rect", 0, 0);
    Graph::Param(*lot, "width")->f = 20.0f;
    Graph::Param(*lot, "depth")->f = 10.0f;
    const uint64_t lotId = lot->id;
    Node* part = graph.AddNode("part.asset", 0, 0);
    Graph::Param(*part, "asset")->text = "fan";
    Graph::Param(*part, "up")->i = up;
    Graph::Param(*part, "countX")->i = 3;
    Graph::Param(*part, "pitchX")->f = 2.0f;
    Graph::Param(*part, "offsetY")->f = 1.0f;
    const uint64_t partId = part->id;
    const uint64_t outputId = graph.AddNode(kOutputNodeType, 0, 0)->id;
    graph.AddLink(lotId, 0, partId, 0);
    graph.AddLink(partId, 0, outputId, 0);
    return graph;
}

}  // namespace

TG_TEST("建物: 部品は形状にならず、置く場所として出る") {
    const Graph graph = PartGraph(0);
    const BuildingMesh mesh = Evaluate(graph);
    TG_CHECK(mesh.vertices.empty());
    TG_CHECK(mesh.parts.size() == 3);
    TG_CHECK(ReferencedParts(graph) == std::vector<std::string>{"fan"});
    if (mesh.parts.size() == 3) {
        const DirectX::XMFLOAT4X4& m = mesh.parts[2].local;
        TG_CHECK(mesh.parts[2].assetId == "fan");
        // 地面に置くと、部品の X / Y / Z が建物の X / Y / Z と揃う。
        TG_CHECK(test::Near(m._11, 1.0f) && test::Near(m._22, 1.0f) && test::Near(m._33, 1.0f));
        // 中心から右へ 2 m、奥（-Z）へ 1 m。
        TG_CHECK(test::Near(m._41, 2.0f) && test::Near(m._42, 0.0f) && test::Near(m._43, -1.0f));
    }
}

TG_TEST("建物: 部品の向きは右手系で、回転と倍率が効く") {
    for (const int up : {0, 1}) {
        Graph graph = PartGraph(up);
        Graph::Param(graph.nodes[1], "rotation")->f = 90.0f;
        Graph::Param(graph.nodes[1], "scale")->f = 2.0f;
        const BuildingMesh mesh = Evaluate(graph);
        TG_CHECK(mesh.parts.size() == 3);
        for (const PartInstance& part : mesh.parts) {
            const float determinant = DirectX::XMVectorGetX(DirectX::XMMatrixDeterminant(DirectX::XMLoadFloat4x4(&part.local)));
            TG_CHECK(std::abs(determinant - 8.0f) < 1e-3f);
        }
        // 地面では、正面（+Z）を向いた部品が +X を向く。
        if (up == 0) TG_CHECK(std::abs(mesh.parts[0].local._31 - 2.0f) < 1e-3f);
    }
}

TG_TEST("建物: 部品のばらつきは幅の中に収まり、並べた隣とは違う変種になる") {
    Graph graph = PartGraph(0);
    graph.nodes[1].seedOffset = 1;
    TG_CHECK(Evaluate(graph).parts[0].local._11 == 1.0f);  // 幅が 0 なら、シードを変えても動かない
    Graph::Param(graph.nodes[1], "rotationVariation")->f = 30.0f;
    Graph::Param(graph.nodes[1], "scaleVariation")->f = 0.1f;
    const BuildingMesh mesh = Evaluate(graph);
    const BuildingMesh again = Evaluate(graph);
    TG_CHECK(mesh.parts.size() == 3 && again.parts.size() == 3);
    for (size_t i = 0; i < 3; ++i) {
        const DirectX::XMFLOAT4X4& m = mesh.parts[i].local;
        const float scale = m._22;
        TG_CHECK(scale >= 0.9f && scale <= 1.1f);
        TG_CHECK(m._11 / scale >= std::cos(30.1f * 0.01745329f));
        TG_CHECK(test::Near(m._42, 0.0f));
        TG_CHECK(std::memcmp(&m, &again.parts[i].local, sizeof(m)) == 0 && mesh.parts[i].variantKey == again.parts[i].variantKey);
    }
    TG_CHECK(mesh.parts[0].local._11 != mesh.parts[1].local._11);
    TG_CHECK(mesh.parts[1].variantKey == mesh.parts[0].variantKey + 1 && mesh.parts[2].variantKey == mesh.parts[0].variantKey + 2);
    TG_CHECK(mesh.parts[0].variant == 0);
    Graph::Param(graph.nodes[1], "variant")->i = 2;
    TG_CHECK(Evaluate(graph).parts[2].variant == 2);
}

TG_TEST("建物: 部品は形を変えるノードをそのまま通り、番号で振り分けられる") {
    Graph graph = PartGraph(0);
    graph.links.pop_back();
    const uint64_t partId = graph.nodes[1].id, outputId = graph.nodes[2].id;
    const uint64_t extrudeId = graph.AddNode("shape.extrude", 0, 0)->id;
    Node* pattern = graph.AddNode("shape.pattern", 0, 0);
    Graph::Param(*pattern, "period")->i = 3;
    const uint64_t patternId = pattern->id;
    graph.AddLink(partId, 0, extrudeId, 0);
    graph.AddLink(extrudeId, 0, patternId, 0);
    graph.AddLink(patternId, 0, outputId, 0);
    const BuildingMesh mesh = Evaluate(graph);
    TG_CHECK(mesh.vertices.empty());
    TG_CHECK(mesh.parts.size() == 1);
}

// --- 枠と並べ直し -------------------------------------------------------------------

namespace {

// どのノードも枠も同じ大きさだとずれに気付きにくいので、ID で少しずつ変える。
LayoutSizes TestSizes(const Graph& graph) {
    LayoutSizes sizes;
    for (const Node& node : graph.nodes) {
        sizes[node.id] = LayoutSize{180.0f + static_cast<float>(node.id % 5) * 20.0f, 90.0f + static_cast<float>(node.id % 3) * 30.0f};
    }
    for (const NodeGroup& group : graph.groups) sizes[group.id] = LayoutSize{260.0f, 140.0f};
    return sizes;
}

bool Overlap(const LayoutBox& a, const LayoutBox& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

LayoutBox NodeBox(const Node& node, const LayoutSizes& sizes) {
    return {node.pos[0], node.pos[1], sizes.at(node.id).w, sizes.at(node.id).h};
}

// 見えているもの（枠と枠の外のノード）が重ならず、開いた枠の中のノードも重ならないか。
bool NothingOverlaps(const Graph& graph, const LayoutSizes& sizes) {
    std::vector<LayoutBox> boxes;
    for (const NodeGroup& group : graph.groups) boxes.push_back(GroupBox(graph, group.id, sizes));
    for (const Node& node : graph.nodes) {
        if (node.group == 0) boxes.push_back(NodeBox(node, sizes));
    }
    for (size_t i = 0; i < boxes.size(); ++i) {
        for (size_t k = i + 1; k < boxes.size(); ++k) {
            if (Overlap(boxes[i], boxes[k])) return false;
        }
    }
    for (size_t i = 0; i < graph.nodes.size(); ++i) {
        for (size_t k = i + 1; k < graph.nodes.size(); ++k) {
            const Node &a = graph.nodes[i], &b = graph.nodes[k];
            if (a.group == b.group && a.group != 0 && Overlap(NodeBox(a, sizes), NodeBox(b, sizes))) return false;
        }
    }
    return true;
}

// マンションのグラフを、列の位置で 4 つの枠に分けたもの（最後の列のノードは枠の外に残す）。
Graph GroupedGraph() {
    Graph graph = MakeApartmentGraph();
    std::vector<uint64_t> members[4];
    for (size_t i = 0; i + 6 < graph.nodes.size(); ++i) members[i * 4 / graph.nodes.size()].push_back(graph.nodes[i].id);
    for (const auto& ids : members) graph.AddGroup("枠", ids);
    return graph;
}

}  // namespace

TG_TEST("建物: 選んだノードのコピーと貼り付け") {
    Graph graph = BoxGraph(10.0f, 8.0f, 6.0f);
    const uint64_t lot = graph.nodes[0].id, extrude = graph.nodes[1].id;
    graph.FindNode(extrude)->name = "本体";
    graph.AddGroup("枠", {lot, extrude});
    // 選んだノードと、その間のリンクだけを写す。出力へのリンクと枠は持っていかない。
    const std::string text = NodesToJson(graph, {lot, extrude});
    const std::vector<uint64_t> pasted = PasteNodes(graph, text, 30.0f, 20.0f);
    TG_CHECK(pasted.size() == 2);
    TG_CHECK(graph.nodes.size() == 5 && graph.links.size() == 3 && graph.groups.size() == 1);
    const Node* copy = graph.FindNode(pasted[1]);
    TG_CHECK(copy != nullptr && copy->name == "本体" && copy->group == 0);
    TG_CHECK(copy->pos[0] == graph.FindNode(extrude)->pos[0] + 30.0f && copy->pos[1] == graph.FindNode(extrude)->pos[1] + 20.0f);
    TG_CHECK(copy->params == graph.FindNode(extrude)->params);
    std::set<uint64_t> ids;
    for (const Node& node : graph.nodes) ids.insert(node.id);
    for (const Link& link : graph.links) ids.insert(link.id);
    for (const NodeGroup& group : graph.groups) ids.insert(group.id);
    TG_CHECK(ids.size() == 9);
    // コピーしたものでない文字列では、何も変えない。
    const Graph before = graph;
    TG_CHECK(PasteNodes(graph, "メモ", 0, 0).empty());
    TG_CHECK(PasteNodes(graph, ToJson(graph), 0, 0).empty());
    TG_CHECK(graph == before);
}

TG_TEST("建物: ノード・ピン・パラメータに日本語と英語の名前がある") {
    // 英語の側に日本語が残っていないかも見る。
    const auto named = [](const ui::LocalizedText& text) {
        if (text.japanese == nullptr || text.english == nullptr || !text.japanese[0] || !text.english[0]) return false;
        for (const char* c = text.english; *c; ++c)
            if (static_cast<unsigned char>(*c) >= 0xE3) return false;
        return true;
    };
    // 説明は無くてもよいが、片方の言語だけにはしない。
    const auto paired = [&](const ui::LocalizedText& text) {
        const bool japanese = text.japanese != nullptr && text.japanese[0], english = text.english != nullptr && text.english[0];
        return (!japanese && !english) || named(text);
    };
    for (int i = 0; i < static_cast<int>(NodeCategory::Count); ++i) TG_CHECK(named(CategoryLabel(static_cast<NodeCategory>(i))));
    for (const NodeDef& def : AllNodeDefs()) {
        bool ok = named(def.label) && paired(def.tooltip);
        for (const auto* pins : {&def.inputs, &def.outputs})
            for (const PinDef& pin : *pins) ok = ok && named(pin.label);
        for (const ParamDef& param : def.params) {
            const bool good = named(param.label) && paired(param.tooltip) &&
                              std::all_of(param.enumLabels.begin(), param.enumLabels.end(), named) &&
                              (param.type != ParamType::Enum || !param.enumLabels.empty());
            if (!good) std::cerr << def.type << "." << param.name << "\n";
            ok = ok && good;
        }
        if (!ok) std::cerr << def.type << "\n";
        TG_CHECK(ok);
    }
}

TG_TEST("建物: 枠と名前は JSON に残り、評価の指紋を変えない") {
    Graph graph = MakeDefaultGraph();
    const uint64_t hash = Hash(graph);
    const uint64_t group = graph.AddGroup("屋上", {graph.nodes[1].id, graph.nodes[2].id});
    graph.FindGroup(group)->collapsed = true;
    graph.nodes[1].name = "立ち上がり";
    TG_CHECK(Hash(graph) == hash);
    Graph loaded;
    std::string error;
    TG_CHECK(FromJson(ToJson(graph), loaded, error));
    TG_CHECK(loaded == graph);
    // 枠も名前も無いグラフには、キーを書かない（今までのファイルと同じ中身になる）。
    TG_CHECK(ToJson(MakeDefaultGraph()).find("group") == std::string::npos);
}

TG_TEST("建物: 枠が壊れた JSON でも、ノードは枠の外に出て読める") {
    const std::string text =
        "{\"format\":\"terrain-graph.building-graph\",\"nodes\":["
        "{\"id\":1,\"type\":\"lot.rect\",\"group\":9},{\"id\":2,\"type\":\"shape.extrude\",\"group\":1},"
        "{\"id\":3,\"type\":\"shape.faces\",\"group\":5,\"name\":7}],"
        "\"groups\":[{\"id\":1,\"name\":\"ノードと同じ番号\"},{\"id\":5,\"name\":3},{\"id\":6,\"name\":\"空\"},4]}";
    Graph graph;
    std::string error;
    TG_CHECK(FromJson(text, graph, error));
    TG_CHECK(graph.nodes.size() == 3 && graph.groups.size() == 1);
    TG_CHECK(graph.nodes[0].group == 0 && graph.nodes[1].group == 0 && graph.nodes[2].group == 5);
    TG_CHECK(graph.nextId > 5);
}

TG_TEST("建物: 空になった枠は消え、枠を消してもノードは残る") {
    Graph graph = MakeDefaultGraph();
    const size_t count = graph.nodes.size();
    const uint64_t a = graph.nodes[0].id, b = graph.nodes[1].id, c = graph.nodes[2].id;
    TG_CHECK(graph.AddGroup("無い", {9999}) == 0 && graph.groups.empty());
    const uint64_t first = graph.AddGroup("1", {a, b});
    const uint64_t second = graph.AddGroup("2", {b, c});
    TG_CHECK(graph.FindNode(b)->group == second);
    graph.SetNodeGroup(a, 0);
    TG_CHECK(graph.FindGroup(first) == nullptr && graph.groups.size() == 1);
    graph.RemoveNode(b);
    TG_CHECK(graph.groups.size() == 1);
    graph.RemoveGroup(second);
    TG_CHECK(graph.groups.empty() && graph.nodes.size() == count - 1 && graph.FindNode(c)->group == 0);
}

TG_TEST("建物: 並べ直すと、リンクは左から右へ向き、ノードは重ならない") {
    for (Graph graph : {MakeDefaultGraph(), MakeApartmentGraph(), MakeTowerApartmentGraph(), MakeFactoryGraph()}) {
        for (Node& node : graph.nodes) node.pos[0] = node.pos[1] = 0.0f;
        TG_CHECK(IsUnplaced(graph));
        const LayoutSizes sizes = TestSizes(graph);
        TG_CHECK(LayoutGraph(graph, sizes) > 0);
        TG_CHECK(!IsUnplaced(graph) && NothingOverlaps(graph, sizes));
        for (const Link& link : graph.links) {
            const Node &from = *graph.FindNode(link.fromNode), &to = *graph.FindNode(link.toNode);
            TG_CHECK(from.pos[0] + sizes.at(from.id).w < to.pos[0]);
        }
        // もう一度並べても変わらない所までは求めないが、同じ入力なら同じ結果になる。
        Graph again = graph;
        for (Node& node : again.nodes) node.pos[0] = node.pos[1] = 0.0f;
        LayoutGraph(again, sizes);
        TG_CHECK(again == graph);
    }
}

TG_TEST("建物: 枠があると、枠ごとに並び、枠どうしも重ならない") {
    Graph graph = GroupedGraph();
    const LayoutSizes sizes = TestSizes(graph);
    for (const bool collapsed : {false, true}) {
        for (NodeGroup& group : graph.groups) group.collapsed = collapsed;
        LayoutGraph(graph, sizes);
        TG_CHECK(NothingOverlaps(graph, sizes));
    }
    // 1 つの枠だけを並べると、ほかのノードは動かない。
    const uint64_t group = graph.groups[0].id;
    for (Node& node : graph.nodes) {
        if (node.group == group) node.pos[1] = 0.0f;
    }
    const Graph before = graph;
    TG_CHECK(LayoutGraph(graph, sizes, group) > 0);
    for (size_t i = 0; i < graph.nodes.size(); ++i) {
        if (graph.nodes[i].group != group) TG_CHECK(graph.nodes[i] == before.nodes[i]);
    }
}

TG_TEST("建物: 畳んだ枠を開くと場所が空き、畳むと元の配置に戻る") {
    Graph graph = GroupedGraph();
    const LayoutSizes sizes = TestSizes(graph);
    for (NodeGroup& group : graph.groups) group.collapsed = true;
    LayoutGraph(graph, sizes);
    const Graph folded = graph;
    for (const NodeGroup& group : folded.groups) {
        SetGroupCollapsed(graph, group.id, false, sizes);
        TG_CHECK(!graph.FindGroup(group.id)->collapsed);
        TG_CHECK(NothingOverlaps(graph, sizes));
        SetGroupCollapsed(graph, group.id, true, sizes);
        TG_CHECK(graph == folded);
    }
    // 続けて全部を開いても、重ならない。
    for (const NodeGroup& group : folded.groups) SetGroupCollapsed(graph, group.id, false, sizes);
    TG_CHECK(NothingOverlaps(graph, sizes));
}

TG_TEST("建物: 「合わせる」を挟んでも、形状は変わらない") {
    Graph graph = MakeDefaultGraph();
    const ShapeSet before = EvaluateShapes(graph);
    const uint64_t output = graph.FindOutputNode()->id;
    const uint64_t merge = graph.AddNode("shape.merge", 0, 0)->id;
    for (Link& link : graph.links) {
        if (link.toNode == output) link.toNode = merge;
    }
    graph.AddLink(merge, 0, output, 0);
    const ShapeSet after = EvaluateShapes(graph);
    TG_CHECK(before.size() == after.size());
    for (size_t i = 0; i < std::min(before.size(), after.size()); ++i) {
        TG_CHECK(before[i].id == after[i].id && before[i].material == after[i].material);
    }
}

TG_TEST("建物: 浅い出入りを平らにしても、面の ID は変わらず、側面だけが無くなる") {
    Graph graph = MakeDefaultGraph();
    const ShapeSet before = EvaluateShapes(graph);
    EvaluateOptions options;
    options.flatten = 1000.0f;
    const ShapeSet after = EvaluateShapes(graph, options);
    TG_CHECK(!after.empty() && after.size() <= before.size());
    for (const Shape& shape : after) {
        TG_CHECK(std::any_of(before.begin(), before.end(), [&](const Shape& s) { return s.id == shape.id; }));
    }
}

TG_TEST("建物: 細い立体だけを省き、面は残す") {
    Shape bar, slab, face;
    bar.size = {0.05f, 0.05f, 3.0f};
    slab.size = {4.0f, 0.05f, 2.0f};
    face.size = {0.02f, 3.0f, 0.0f};
    TG_CHECK(DropThinSolids({bar, slab, face}, 0.1f).size() == 2);
}

TG_TEST("建物: 外形は、積んだ階を 1 つにまとめ、隠れる面を省く") {
    // 下の胴を 2 階ぶんに割り、上に小さな塔屋を載せる。
    Shape lower;
    lower.axisX = {1.0f, 0.0f, 0.0f};
    lower.axisY = {0.0f, 0.0f, -1.0f};
    lower.axisZ = {0.0f, 1.0f, 0.0f};
    lower.size = {20.0f, 10.0f, 4.0f};
    Shape upper = lower;
    upper.origin.y = 4.0f;
    Shape house = lower;
    house.origin = {5.0f, 8.0f, -2.0f};
    house.size = {6.0f, 6.0f, 3.0f};
    Shape rod = lower;
    rod.size = {0.1f, 0.1f, 9.0f};
    const Hull hull = BuildHull({lower, upper, lower}, {lower, upper, house, rod});
    TG_CHECK(hull.faces.size() == 10);  // 胴の側面 4 + 上面、塔屋の側面 4 + 上面
    TG_CHECK(hull.mesh.indices.size() == 60 && hull.mesh.vertices.size() == 40);
    TG_CHECK(hull.mesh.boundsMax.y == 11.0f);
    TG_CHECK(hull.resolution >= 128 && hull.resolution <= 512);
    for (size_t i = 0; i < hull.faces.size(); ++i) {
        const float* a = hull.faces[i].atlasRect;
        TG_CHECK(hull.faces[i].atlasValid && a[0] >= 0.0f && a[1] >= 0.0f && a[2] <= 1.0f && a[3] <= 1.0f);
        for (size_t k = i + 1; k < hull.faces.size(); ++k) {
            const float* b = hull.faces[k].atlasRect;
            TG_CHECK(a[2] < b[0] || b[2] < a[0] || a[3] < b[1] || b[3] < a[1]);
        }
    }
    TG_CHECK(BuildHull({}, {rod}).faces.empty());
}

TG_TEST("建物: 出来上がりに残らない足場の立体は、外形に入れない") {
    Shape body;
    body.axisX = {1.0f, 0.0f, 0.0f};
    body.axisY = {0.0f, 0.0f, -1.0f};
    body.axisZ = {0.0f, 1.0f, 0.0f};
    body.size = {20.0f, 20.0f, 60.0f};
    // 部品を置くためだけの、横へ長く伸びた細い立体。
    Shape scaffold = body;
    scaffold.origin = {5.0f, 40.0f, -5.0f};
    scaffold.size = {80.0f, 3.0f, 3.0f};
    const Hull hull = BuildHull({body, scaffold}, {body});
    TG_CHECK(hull.faces.size() == 5);
    TG_CHECK(hull.mesh.boundsMax.x <= 20.01f && hull.mesh.boundsMax.y <= 60.01f);
    // 胴の中に収まっていて、表に何も残っていない立体も入れない。
    Shape hidden = body;
    hidden.origin = {5.0f, 60.0f, -5.0f};
    hidden.size = {8.0f, 8.0f, 12.0f};
    Shape antenna = body;
    antenna.origin = {9.0f, 60.0f, -9.0f};
    antenna.size = {0.1f, 0.1f, 20.0f};
    TG_CHECK(BuildHull({body, hidden}, {body, antenna}).mesh.boundsMax.y <= 60.01f);
    // 足場のほうが多い建物は、外形を作らない。
    Shape tall = scaffold;
    tall.size = {80.0f, 40.0f, 60.0f};
    TG_CHECK(BuildHull({body, tall}, {body}).faces.empty());
}

TG_TEST("建物: 壁を 1 枚ずつ組んで屋根を面で載せた棟も、外形が合う") {
    // 壁は、三角柱から 1 面だけを取ったもの。屋根は、立体の無い面。
    const float size = 12.0f, height = 9.0f;
    ShapeSet masses, shapes;
    const auto wall = [&](Vec3 origin, Vec3 along) {
        const Vec3 out{-along.z, 0.0f, along.x};
        Shape prism;
        prism.origin = origin;
        prism.axisX = along;
        prism.axisY = {along.z, 0.0f, -along.x};
        prism.axisZ = {0.0f, 1.0f, 0.0f};
        prism.size = {size, 1.0f, height};
        prism.polygon = {{0.0f, 0.0f}, {size, 0.0f}, {size * 0.5f, 1.0f}};
        masses.push_back(prism);
        Shape face;
        face.origin = origin;
        face.axisX = along;
        face.axisY = {0.0f, 1.0f, 0.0f};
        face.axisZ = out;
        face.size = {size, height, 0.0f};
        shapes.push_back(face);
    };
    wall({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f});
    wall({size, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f});
    wall({size, 0.0f, -size}, {-1.0f, 0.0f, 0.0f});
    wall({0.0f, 0.0f, -size}, {0.0f, 0.0f, 1.0f});
    Shape low;
    low.axisX = {1.0f, 0.0f, 0.0f};
    low.axisY = {0.0f, 0.0f, -1.0f};
    low.axisZ = {0.0f, 1.0f, 0.0f};
    low.origin = {0.0f, height, 0.0f};
    low.size = {size, size, 0.0f};
    shapes.push_back(low);
    const Hull hull = BuildHull(masses, shapes);
    TG_CHECK(hull.faces.size() == 5);  // 壁 4 + 屋根
    size_t roofs = 0;
    for (const Shape& face : hull.faces) {
        roofs += face.axisZ.y > 0.9f;
        TG_CHECK(face.size.x > size - 0.01f);
    }
    TG_CHECK(roofs == 1);
    // 屋根を細かく割った棟は、拾える大きさの面が無い。形の合わない外形は使わない。
    shapes.pop_back();
    for (int i = 0; i < 24; ++i) {
        Shape strip = low;
        strip.origin.x = size * static_cast<float>(i) / 24.0f;
        strip.size.x = size / 24.0f;
        shapes.push_back(strip);
    }
    TG_CHECK(BuildHull(masses, shapes).faces.empty());
}

// --- 曲線 -------------------------------------------------------------------------

namespace {

float PolygonLotArea(const Shape& lot) {
    float area = 0.0f;
    for (size_t i = 0; i < lot.polygon.size(); ++i) {
        const Vec2 &a = lot.polygon[i], &b = lot.polygon[(i + 1) % lot.polygon.size()];
        area += (a.x * b.y - b.x * a.y) * 0.5f;
    }
    return area;
}

// 閉じた立体の体積（表が外なら正）。
float MeshVolume(const BuildingMesh& mesh) {
    double volume = 0.0;
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto &a = mesh.vertices[mesh.indices[i]].position, &b = mesh.vertices[mesh.indices[i + 1]].position,
                   &c = mesh.vertices[mesh.indices[i + 2]].position;
        volume += (a.x * (b.y * c.z - b.z * c.y) - a.y * (b.x * c.z - b.z * c.x) + a.z * (b.x * c.y - b.y * c.x)) / 6.0;
    }
    return static_cast<float>(volume);
}

ShapeSet OutputOf(Graph& graph, uint64_t from) {
    Append(graph, "out.building", from);
    return EvaluateShapes(graph);
}

}  // namespace

TG_TEST("建物: 楕円の敷地は、辺の長さが揃い、角ばりで長方形に近づく") {
    for (const float squareness : {2.0f, 8.0f}) {
        Graph graph;
        const uint64_t lot = graph.AddNode("lot.oval", 0, 0)->id;  // 60 × 40、64 辺
        SetFloat(graph, lot, "squareness", squareness);
        const ShapeSet shapes = OutputOf(graph, lot);
        TG_CHECK(shapes.size() == 1 && shapes[0].polygon.size() == 64);
        const float area = PolygonLotArea(shapes[0]);
        TG_CHECK(squareness < 3.0f ? std::abs(area - 1885.0f) < 10.0f : (area > 2250.0f && area < 2400.0f));
        float shortest = 1e9f, longest = 0.0f;
        for (size_t i = 0; i < 64; ++i) {
            const Vec2 &a = shapes[0].polygon[i], &b = shapes[0].polygon[(i + 1) % 64];
            const float length = std::hypot(b.x - a.x, b.y - a.y);
            shortest = std::min(shortest, length);
            longest = std::max(longest, length);
        }
        TG_CHECK(longest < shortest * 1.35f);
    }
}

TG_TEST("建物: 曲線の敷地は、置いた点を通る") {
    const std::vector<Point2> controls = ParsePoints("-20,12 20,12 26,-4 6,-14 -22,-10");
    const std::vector<Point2> points = CurvePoints(controls, 8);
    TG_CHECK(points.size() == 40);
    for (size_t i = 0; i < controls.size(); ++i) {
        TG_CHECK(test::Near(points[i * 8].x, controls[i].x) && test::Near(points[i * 8].z, controls[i].z));
    }
    TG_CHECK(CurvePoints(ParsePoints("0,0 1,1"), 8).empty());
}

TG_TEST("建物: 断面を沿わせた立体は、表が外を向いて閉じている") {
    // 20 × 15 の輪郭の外側に、幅 2 m・高さ 3 m の壁を回す。角は斜めに合わさる。
    for (const char* profile : {"0,0 2,0 2,3 0,3", "0,3 2,3 2,0 0,0"}) {
        Graph graph;
        const uint64_t sweep = Append(graph, "shape.sweep", graph.AddNode("lot.rect", 0, 0)->id);
        Graph::Param(*graph.FindNode(sweep), "profile")->text = profile;
        const ShapeSet shapes = OutputOf(graph, sweep);
        TG_CHECK(shapes.size() == 16);
        TG_CHECK(std::abs(MeshVolume(BuildMesh(shapes)) - (24.0f * 19.0f - 300.0f) * 3.0f) < 0.1f);
        // 内と外の壁は矩形なので、窓割りに使える。
        TG_CHECK(std::count_if(shapes.begin(), shapes.end(), [](const Shape& s) { return s.IsRectFace(); }) == 8);
    }
}

TG_TEST("建物: 断面を途中まで沿わせると、両端に蓋ができる") {
    Graph graph;
    const uint64_t oval = graph.AddNode("lot.oval", 0, 0)->id;
    const uint64_t sweep = Append(graph, "shape.sweep", oval);
    SetFloat(graph, sweep, "start", 0.1f);
    SetFloat(graph, sweep, "end", 0.6f);
    const ShapeSet shapes = OutputOf(graph, sweep);
    TG_CHECK(std::count_if(shapes.begin(), shapes.end(), [](const Shape& s) { return s.tag == "cap"; }) == 2);
    // 表が閉じていれば、体積は「断面積 × 真ん中の線の長さ」に近い。
    TG_CHECK(std::abs(MeshVolume(BuildMesh(shapes)) - 6.0f * (158.6f * 0.5f + 3.1f)) < 15.0f);
    std::vector<uint64_t> ids;
    for (const Shape& shape : shapes) ids.push_back(shape.id);
    std::sort(ids.begin(), ids.end());
    TG_CHECK(std::adjacent_find(ids.begin(), ids.end()) == ids.end());
}

TG_TEST("建物: 輪郭に並べた面は、間隔が揃い、外か上を向く") {
    for (const int direction : {0, 1, 2}) {
        Graph graph;
        const uint64_t along = Append(graph, "shape.along", graph.AddNode("lot.oval", 0, 0)->id);
        Graph::Param(*graph.FindNode(along), "direction")->i = direction;
        SetFloat(graph, along, "offset", 5.0f);
        SetFloat(graph, along, "lift", 2.0f);
        const ShapeSet shapes = OutputOf(graph, along);
        TG_CHECK(shapes.size() > 40 && shapes.size() < 52);  // 一周およそ 190 m を 4 m ごと
        for (const Shape& shape : shapes) {
            TG_CHECK(shape.IsRectFace());
            const Vec3 middle{shape.origin.x + shape.axisX.x * 0.25f, 0.0f, shape.origin.z + shape.axisX.z * 0.25f};
            const auto outward = [&](const Vec3& axis) { return axis.x * middle.x + axis.z * middle.z; };
            TG_CHECK(test::Near(shape.origin.y, 2.0f));
            if (direction == 0) TG_CHECK(outward(shape.axisZ) > 0.0f && shape.axisY.y > 0.99f);
            if (direction == 1) TG_CHECK(outward(shape.axisY) < 0.0f && shape.axisZ.y > 0.99f);
            if (direction == 2) TG_CHECK(outward(shape.axisY) > 0.0f && shape.axisZ.y > 0.99f);
        }
    }
}

// --- 曲面 -------------------------------------------------------------------------

namespace {

void SetText(Graph& graph, uint64_t id, const char* name, const char* value) { Graph::Param(*graph.FindNode(id), name)->text = value; }

float MeshArea(const BuildingMesh& mesh) {
    double area = 0.0;
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto &a = mesh.vertices[mesh.indices[i]].position, &b = mesh.vertices[mesh.indices[i + 1]].position,
                   &c = mesh.vertices[mesh.indices[i + 2]].position;
        const double x = (b.y - a.y) * (c.z - a.z) - (b.z - a.z) * (c.y - a.y), y = (b.z - a.z) * (c.x - a.x) - (b.x - a.x) * (c.z - a.z),
                     z = (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x);
        area += std::sqrt(x * x + y * y + z * z) * 0.5;
    }
    return static_cast<float>(area);
}

// 三角形の表と頂点の法線が同じ側を向いているか。
bool NormalsAgree(const BuildingMesh& mesh) {
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        const auto &a = mesh.vertices[mesh.indices[i]], &b = mesh.vertices[mesh.indices[i + 1]], &c = mesh.vertices[mesh.indices[i + 2]];
        const Vec3 u{b.position.x - a.position.x, b.position.y - a.position.y, b.position.z - a.position.z};
        const Vec3 v{c.position.x - a.position.x, c.position.y - a.position.y, c.position.z - a.position.z};
        const Vec3 n{u.y * v.z - u.z * v.y, u.z * v.x - u.x * v.z, u.x * v.y - u.y * v.x};
        if (n.x * a.normal.x + n.y * a.normal.y + n.z * a.normal.z <= 0.0f) return false;
    }
    return true;
}

bool UniqueIds(const ShapeSet& shapes) {
    std::vector<uint64_t> ids;
    for (const Shape& shape : shapes) ids.push_back(shape.id);
    std::sort(ids.begin(), ids.end());
    return std::adjacent_find(ids.begin(), ids.end()) == ids.end();
}

uint64_t AddCurve(Graph& graph, const char* points, int plane, bool closed, bool smooth, float offset = 0.0f) {
    const uint64_t id = graph.AddNode("curve.draw", 0, 0)->id;
    SetText(graph, id, "points", points);
    SetInt(graph, id, "plane", plane);
    SetInt(graph, id, "closed", closed ? 1 : 0);
    SetInt(graph, id, "shape", smooth ? 0 : 1);
    SetFloat(graph, id, "offset", offset);
    return id;
}

// 半径 10 m・高さ 12 m の筒（下と上の円に張った面）。
uint64_t AddCylinder(Graph& graph) {
    const uint64_t low = AddCurve(graph, "10,0 8.66,5 5,8.66 0,10 -5,8.66 -8.66,5 -10,0 -8.66,-5 -5,-8.66 -0,-10 5,-8.66 8.66,-5", 0, true, true);
    // 上の輪は、逆回りで、始まりも違う。それでもねじれない。
    const uint64_t high = AddCurve(graph, "-8.66,-5 -10,0 -8.66,5 -5,8.66 0,10 5,8.66 8.66,5 10,0 8.66,-5 5,-8.66 -0,-10 -5,-8.66", 0, true, true, 12.0f);
    const uint64_t skin = Append(graph, "surface.skin", high);
    graph.AddLink(low, 0, skin, 0);
    SetInt(graph, skin, "order", 1);
    return skin;
}

}  // namespace

TG_TEST("曲面: 曲線は置いた点を通り、うねりで高さが付く") {
    Graph graph;
    const uint64_t id = AddCurve(graph, "-10,0 0,4 10,0", 1, false, true, 3.0f);
    const ShapeSet curves = OutputOf(graph, id);
    TG_CHECK(curves.size() == 1 && curves[0].IsCurve() && !curves[0].curve->closed);
    const std::vector<Vec3>& points = curves[0].curve->points;
    TG_CHECK(points.size() == 17 && test::Near(points[8].y, 4.0f) && test::Near(points[8].z, 3.0f) && test::Near(points[16].x, 10.0f));
    TG_CHECK(BuildMesh(curves).vertices.empty());

    Graph wave;
    const uint64_t ring = AddCurve(wave, "10,0 0,10 -10,0 0,-10", 0, true, true, 20.0f);
    SetText(wave, ring, "heights", "0,5 0.5,-5");
    const ShapeSet rings = OutputOf(wave, ring);
    const std::vector<Vec3>& around = rings[0].curve->points;
    TG_CHECK(test::Near(around[0].y, 25.0f) && std::abs(around[around.size() / 2].y - 15.0f) < 0.05f);
}

TG_TEST("曲線の編集: 点の位置は、できあがる線の上にある") {
    for (const char* points : {"10,0 0,10 -10,0 0,-10", "10,0 0,-10 -10,0 0,10", "10,0 10,0 0,-10 -10,0 0,10 10,0"}) {
        for (const int plane : {0, 1, 2}) {
            Graph graph;
            const uint64_t id = AddCurve(graph, points, plane, true, true, 5.0f);
            SetText(graph, id, "heights", "0,1 0.25,4 0.6,-2");
            CurveLayout layout;
            TG_CHECK(DescribeCurve(*graph.FindNode(id), layout));
            const std::vector<Vec3> line = OutputOf(graph, id)[0].curve->points;
            TG_CHECK(layout.line.size() == line.size() && layout.handles.size() == ParsePoints(points).size());
            for (const CurveHandle& handle : layout.handles) {
                float best = 1e9f;
                for (const Vec3& p : line) {
                    best = std::min(best, std::hypot(p.x - handle.position.x, p.y - handle.position.y, p.z - handle.position.z));
                }
                TG_CHECK(best < 1e-3f);
            }
        }
    }
    Graph lots;
    CurveLayout layout;
    TG_CHECK(DescribeCurve(*lots.AddNode("lot.polygon", 0, 0), layout) && layout.closed && !layout.lifts && layout.handles.size() == 4);
    TG_CHECK(DescribeCurve(*lots.AddNode("lot.curve", 0, 0), layout) && !layout.line.empty());
    TG_CHECK(!DescribeCurve(*lots.AddNode("lot.rect", 0, 0), layout));
}

TG_TEST("曲線の編集: 1 点を持ち上げても、ほかの点の高さは変わらない") {
    for (const bool closed : {false, true}) {
        Graph graph;
        const uint64_t id = AddCurve(graph, "10,0 0,-12 -10,0 0,10", 0, closed, true, 2.0f);
        Node& node = *graph.FindNode(id);
        SetCurveHeight(node, 1, 3.0f);
        SetCurveHeight(node, 3, -1.5f);
        const float expected[] = {0.0f, 3.0f, 0.0f, -1.5f};
        const auto check = [&] {
            CurveLayout layout;
            DescribeCurve(node, layout);
            for (size_t i = 0; i < 4; ++i) TG_CHECK(std::abs(layout.handles[i].height - expected[i]) < 2e-3f);
        };
        check();
        // 面に沿って動かしても、高さは点に付いてくる。回る向きが入れ替わっても同じ。
        MoveCurvePoint(node, 1, Point2{4.0f, -20.0f});
        check();
        MoveCurvePoint(node, 0, Point2{-25.0f, 1.0f});
        check();
        MoveCurvePoint(node, 0, Point2{10.0f, 0.0f});
        check();
    }
}

TG_TEST("曲線の編集: 点を足して消すと、元の点の高さに戻る") {
    for (const bool closed : {false, true}) {
        // 時計回りに描いた輪は、線の進む向きが点の並びと逆になる。
        for (const char* points : {"10,0 0,-12 -10,0 0,10", "10,0 0,10 -10,0 0,-12"}) {
            Graph graph;
            const uint64_t id = AddCurve(graph, points, 0, closed, true);
            Node& node = *graph.FindNode(id);
            for (int i = 0; i < 4; ++i) SetCurveHeight(node, i, static_cast<float>(i + 1));
            CurveLayout before;
            DescribeCurve(node, before);
            const size_t middle = before.line.size() * 3 / 8;  // どちら向きでも、点と点の間
            const Vec3 at = before.line[middle];
            const int added = InsertCurvePoint(node, before.along[middle], Point2{at.x, at.z});
            CurveLayout after;
            DescribeCurve(node, after);
            TG_CHECK(added >= 1 && added <= 4 && after.handles.size() == 5);
            TG_CHECK(std::abs(after.handles[static_cast<size_t>(added)].position.y - at.y) < 0.3f);
            // 足した点は、並びの上でも両隣の間に入る。
            const std::vector<Point2> list = ParsePoints(Graph::Param(node, "points")->text);
            TG_CHECK(test::Near(list[static_cast<size_t>(added)].x, at.x, 1e-3f));
            SetCurveHeight(node, added, 9.0f);
            TG_CHECK(RemoveCurvePoint(node, added));
            DescribeCurve(node, after);
            for (size_t i = 0; i < 4; ++i) TG_CHECK(std::abs(after.handles[i].height - static_cast<float>(i + 1)) < 5e-3f);
            // 始まりの点を消しても、残りの点の高さは変わらない。
            TG_CHECK(RemoveCurvePoint(node, 0));
            DescribeCurve(node, after);
            for (size_t i = 0; i < 3; ++i) TG_CHECK(std::abs(after.handles[i].height - static_cast<float>(i + 2)) < 5e-3f);
            TG_CHECK(RemoveCurvePoint(node, 0) == !closed);
            TG_CHECK(closed || !RemoveCurvePoint(node, 0));
        }
    }
}

TG_TEST("曲線の編集: 点に付いていない大きなうねりは、点を消しても残る") {
    Graph graph;
    const uint64_t id = AddCurve(graph, "10,0 0,-10 -10,0 0,10", 0, true, true);
    SetText(graph, id, "heights", "0,5 0.5,-5");
    Node& node = *graph.FindNode(id);
    TG_CHECK(RemoveCurvePoint(node, 2));
    TG_CHECK(ParsePoints(Graph::Param(node, "heights")->text).size() == 2);
    // うねりの無い線では、面に沿って動かしても何も書かない。
    SetText(graph, id, "heights", "");
    MoveCurvePoint(node, 0, Point2{12.0f, 1.0f});
    TG_CHECK(Graph::Param(node, "heights")->text.empty());
    // 範囲の外の番号と、対象でないノードは無視する。
    MoveCurvePoint(node, 9, Point2{});
    SetCurveHeight(node, -1, 3.0f);
    TG_CHECK(!RemoveCurvePoint(node, 9) && Graph::Param(node, "heights")->text.empty());
}

TG_TEST("曲面: 2 つの輪に張った面は、始まりと向きが違ってもねじれず、外が表になる") {
    Graph graph;
    const ShapeSet shapes = OutputOf(graph, AddCylinder(graph));
    TG_CHECK(shapes.size() == 1 && shapes[0].IsSheet() && shapes[0].sheet->closedU);
    const BuildingMesh mesh = BuildMesh(shapes);
    TG_CHECK(std::abs(MeshArea(mesh) - 6.2832f * 10.0f * 12.0f) < 15.0f);
    TG_CHECK(NormalsAgree(mesh));
    for (const renderer::MeshVertex& v : mesh.vertices) {
        TG_CHECK(v.normal.x * v.position.x + v.normal.z * v.position.z > 9.0f);
    }
}

TG_TEST("曲面: 厚みを付けた面は、閉じた立体になる") {
    for (const int side : {0, 1, 2}) {
        Graph graph;
        const uint64_t thick = Append(graph, "surface.thicken", AddCylinder(graph));
        SetFloat(graph, thick, "thickness", 1.0f);
        SetInt(graph, thick, "side", side);
        const ShapeSet shapes = OutputOf(graph, thick);
        TG_CHECK(shapes.size() == 4 && UniqueIds(shapes));  // 表・裏・上下の小口
        const float radius = (side == 0) ? 9.5f : (side == 1) ? 10.5f : 10.0f;
        const BuildingMesh mesh = BuildMesh(shapes);
        TG_CHECK(std::abs(MeshVolume(mesh) - 6.2832f * radius * 12.0f) < 16.0f);
        TG_CHECK(NormalsAgree(mesh));
    }
    // 輪でない面は、小口が 4 つ。
    Graph graph;
    const uint64_t a = AddCurve(graph, "-5,0 5,0", 1, false, false, -4.0f), b = AddCurve(graph, "-5,3 5,3", 1, false, false, 4.0f);
    const uint64_t skin = Append(graph, "surface.skin", a);
    graph.AddLink(b, 0, skin, 0);
    const uint64_t thick = Append(graph, "surface.thicken", skin);
    const ShapeSet shapes = OutputOf(graph, thick);
    TG_CHECK(shapes.size() == 6);
    TG_CHECK(std::abs(std::abs(MeshVolume(BuildMesh(shapes))) - 10.0f * std::sqrt(73.0f) * 0.3f) < 0.05f);
    TG_CHECK(MeshVolume(BuildMesh(shapes)) > 0.0f);
}

TG_TEST("曲面: 断面を通した管は、開いていても輪でも閉じた立体になる") {
    for (const bool closed : {false, true}) {
        for (const int upright : {0, 1}) {
            Graph graph;
            const uint64_t path = AddCurve(graph, closed ? "10,0 0,10 -10,0 0,-10" : "-10,0 -4,8 4,8 10,0", closed ? 0 : 1, closed, true);
            const uint64_t sweep = Append(graph, "surface.sweep", path);
            SetInt(graph, sweep, "shape", 1);
            SetFloat(graph, sweep, "width", 0.6f);
            SetFloat(graph, sweep, "height", 1.0f);
            SetInt(graph, sweep, "upright", upright);
            const ShapeSet shapes = OutputOf(graph, sweep);
            TG_CHECK(shapes.size() == (closed ? 1u : 3u) && UniqueIds(shapes));
            const Shape curve = EvaluateShapes(WithOutputFrom(graph, path, 0))[0];
            float length = 0.0f;
            const std::vector<Vec3>& p = curve.curve->points;
            for (size_t i = 0; i + (closed ? 0 : 1) < p.size(); ++i) {
                const Vec3& q = p[(i + 1) % p.size()];
                length += std::sqrt((q.x - p[i].x) * (q.x - p[i].x) + (q.y - p[i].y) * (q.y - p[i].y) + (q.z - p[i].z) * (q.z - p[i].z));
            }
            const BuildingMesh mesh = BuildMesh(shapes);
            TG_CHECK(std::abs(MeshVolume(mesh) - length * 0.6f) < length * 0.006f);
            TG_CHECK(NormalsAgree(mesh));
        }
    }
    // 断面を描いて繋ぐ。右が外、上が上。逆回りに描いても表は外。
    for (const char* profile : {"0,0 2,0 2,3 0,3", "0,3 2,3 2,0 0,0"}) {
        Graph graph;
        const uint64_t path = AddCurve(graph, "-10,0 -10,-8 10,-8 10,0", 0, true, false);
        const uint64_t sweep = Append(graph, "surface.sweep", path);
        graph.AddLink(AddCurve(graph, profile, 1, true, false), 0, sweep, 1);
        const BuildingMesh mesh = BuildMesh(OutputOf(graph, sweep));
        TG_CHECK(std::abs(MeshVolume(mesh) - (24.0f * 12.0f - 160.0f) * 3.0f) < 0.5f);
        TG_CHECK(test::Near(mesh.boundsMax.x, 12.0f) && test::Near(mesh.boundsMin.y, 0.0f) && test::Near(mesh.boundsMax.y, 3.0f));
    }
}

TG_TEST("曲面: 細い管は、遠くで見る形から省く") {
    Graph graph;
    const uint64_t sweep = Append(graph, "surface.sweep", AddCurve(graph, "-10,0 10,0", 1, false, false));
    EvaluateOptions options;
    options.flatten = 0.6f;
    TG_CHECK(EvaluateShapes(WithOutputFrom(graph, sweep, 0), options).empty());
    SetFloat(graph, sweep, "width", 1.0f);
    TG_CHECK(EvaluateShapes(WithOutputFrom(graph, sweep, 0), options).size() == 3);
}

TG_TEST("曲面: 回した面は、描いた向きに関わらず外が表になる") {
    for (const char* points : {"0,0 5,0 5,10 0,10", "0,10 5,10 5,0 0,0"}) {
        Graph graph;
        const uint64_t revolve = Append(graph, "surface.revolve", AddCurve(graph, points, 1, false, false));
        const ShapeSet shapes = OutputOf(graph, revolve);
        const BuildingMesh mesh = BuildMesh(shapes);
        TG_CHECK(std::abs(MeshVolume(mesh) - 3.1416f * 25.0f * 10.0f) < 4.0f);
        TG_CHECK(NormalsAgree(mesh));
    }
}

TG_TEST("曲面: パネルは面を隙間なく埋め、目地のぶんだけ小さくなる") {
    for (const int pattern : {0, 1, 2}) {
        for (const float gap : {0.0f, 0.2f}) {
            Graph graph;
            const uint64_t skin = AddCylinder(graph);
            const uint64_t panel = Append(graph, "surface.panel", skin);
            SetInt(graph, panel, "pattern", pattern);
            SetInt(graph, panel, "countU", 24);
            SetInt(graph, panel, "countV", 4);
            SetFloat(graph, panel, "gap", gap);
            const float whole = MeshArea(BuildMesh(EvaluateShapes(WithOutputFrom(graph, skin, 0))));
            const ShapeSet panels = EvaluateShapes(WithOutputFrom(graph, panel, 0));
            TG_CHECK(UniqueIds(panels));
            // 四角 96、三角 192、菱形は中心 96 + 角 24 × 5。
            TG_CHECK(panels.size() == (pattern == 0 ? 96u : pattern == 1 ? 192u : 216u));
            const BuildingMesh mesh = BuildMesh(panels);
            TG_CHECK(NormalsAgree(mesh));
            const float area = MeshArea(mesh);
            TG_CHECK(gap == 0.0f ? std::abs(area - whole) < whole * 0.02f : (area < whole * 0.95f && area > whole * 0.7f));
            const ShapeSet faces = EvaluateShapes(WithOutputFrom(graph, panel, 2));
            TG_CHECK(faces.size() == panels.size());
            for (const Shape& face : faces) {
                TG_CHECK(face.IsRectFace());
                const Vec3 middle{face.origin.x + face.axisX.x * face.size.x * 0.5f, 0.0f, face.origin.z + face.axisX.z * face.size.x * 0.5f};
                TG_CHECK(face.axisZ.x * middle.x + face.axisZ.z * middle.z > 8.0f && face.axisY.y > 0.99f);
            }
        }
    }
}

TG_TEST("曲面: 出したパネルの側面は、外を向く") {
    Graph graph;
    const uint64_t panel = Append(graph, "surface.panel", AddCylinder(graph));
    SetFloat(graph, panel, "depth", 0.5f);
    const ShapeSet panels = EvaluateShapes(WithOutputFrom(graph, panel, 0)), sides = EvaluateShapes(WithOutputFrom(graph, panel, 1));
    TG_CHECK(sides.size() == panels.size() * 4 && UniqueIds(sides));
    TG_CHECK(sides[0].index == panels[0].index && sides[0].count == panels[0].count);
    // 押し出した板（裏は開いている）を原点のまわりで積分すると、面のぶんより側面のぶんだけ小さくなる。
    TG_CHECK(NormalsAgree(BuildMesh(sides)));
    TG_CHECK(MeshArea(BuildMesh(panels)) > 600.0f);
}

TG_TEST("曲面: 面の線は面の上を通り、続けて管や部品に使える") {
    Graph graph;
    const uint64_t skin = AddCylinder(graph);
    const uint64_t lines = Append(graph, "surface.lines", skin);
    for (const int direction : {0, 1, 2, 3, 4}) {
        SetInt(graph, lines, "direction", direction);
        const ShapeSet curves = EvaluateShapes(WithOutputFrom(graph, lines, 0));
        TG_CHECK(UniqueIds(curves));
        const size_t expected[] = {12, 13, 12, 24, 2};
        TG_CHECK(curves.size() == expected[direction]);
        for (const Shape& shape : curves) {
            TG_CHECK(shape.IsCurve());
            TG_CHECK(shape.curve->closed == (direction == 1 || direction == 4));
            for (const Vec3& p : shape.curve->points) TG_CHECK(std::abs(std::hypot(p.x, p.z) - 10.0f) < 0.3f);
        }
    }
    // 縦の線に沿って面を並べる。
    SetInt(graph, lines, "direction", 1);
    SetInt(graph, lines, "count", 1);
    const uint64_t along = Append(graph, "shape.along", lines);
    SetInt(graph, along, "direction", 0);
    const ShapeSet faces = EvaluateShapes(WithOutputFrom(graph, along, 0));
    TG_CHECK(faces.size() == 32);  // 一周 63 m を 4 m ごとに 16、上下 2 本
    for (const Shape& face : faces) {
        TG_CHECK(face.IsRectFace() && face.axisY.y > 0.99f);
        TG_CHECK(face.axisZ.x * (face.origin.x + face.axisX.x * 0.25f) + face.axisZ.z * (face.origin.z + face.axisX.z * 0.25f) > 9.0f);
    }
}

TG_TEST("曲面: 動かす・割り直す・縁を取るノード") {
    Graph graph;
    const uint64_t ring = Append(graph, "curve.outline", graph.AddNode("lot.oval", 0, 0)->id);  // 60 × 40
    SetFloat(graph, ring, "lift", 2.0f);
    const uint64_t copies = Append(graph, "curve.transform", ring);
    SetInt(graph, copies, "count", 3);
    SetInt(graph, copies, "keep", 1);
    SetFloat(graph, copies, "moveY", 5.0f);
    SetFloat(graph, copies, "scaleX", 0.5f);
    SetFloat(graph, copies, "rotateY", 90.0f);
    const uint64_t again = Append(graph, "curve.resample", copies);
    SetInt(graph, again, "mode", 1);
    SetInt(graph, again, "count", 40);
    const ShapeSet curves = EvaluateShapes(WithOutputFrom(graph, again, 0));
    TG_CHECK(curves.size() == 3 && UniqueIds(curves));
    for (int i = 0; i < 3; ++i) {
        const Shape& shape = curves[static_cast<size_t>(i)];
        TG_CHECK(shape.curve->points.size() == 40 && shape.curve->closed && shape.index == i);
        for (const Vec3& p : shape.curve->points) TG_CHECK(test::Near(p.y, 2.0f + 5.0f * static_cast<float>(i)));
    }
    // 半分に切ると、開いた線になる。
    SetFloat(graph, again, "end", 0.5f);
    TG_CHECK(!EvaluateShapes(WithOutputFrom(graph, again, 0))[0].curve->closed);
}

TG_TEST("曲面: 閉じた曲線は、平らな面にして押し出せる") {
    Graph graph;
    const uint64_t ring = AddCurve(graph, "-5,4 5,4 5,-4 0,0 -5,-4", 0, true, false, 7.0f);  // 凹みのある輪
    const uint64_t extrude = Append(graph, "shape.extrude", Append(graph, "curve.fill", ring));
    SetFloat(graph, extrude, "height", 2.0f);
    const BuildingMesh mesh = BuildMesh(OutputOf(graph, extrude));
    TG_CHECK(std::abs(MeshVolume(mesh) - 60.0f * 2.0f) < 0.01f);
    TG_CHECK(test::Near(mesh.boundsMin.y, 7.0f) && test::Near(mesh.boundsMax.y, 9.0f) && test::Near(mesh.boundsMax.x, 5.0f) && test::Near(mesh.boundsMax.z, 4.0f));
    // 正面から描いた輪は、描いた回り方で表が決まる。
    Graph wall;
    const ShapeSet faces = OutputOf(wall, Append(wall, "curve.fill", AddCurve(wall, "0,0 4,0 4,3 0,3", 1, true, false)));
    TG_CHECK(faces.size() == 1 && faces[0].axisZ.z > 0.99f && faces[0].axisY.y > 0.99f && test::Near(faces[0].size.y, 3.0f));
}

TG_TEST("曲面: 箱のためのノードを通しても、曲線と曲面は消えない") {
    Graph graph;
    const uint64_t skin = AddCylinder(graph);
    const uint64_t extrude = Append(graph, "shape.extrude", skin);
    graph.AddLink(graph.AddNode("lot.rect", 0, 0)->id, 0, extrude, 0);
    const uint64_t paint = Append(graph, "mat.set", extrude);
    SetText(graph, paint, "material", "m");
    const ShapeSet shapes = EvaluateShapes(WithOutputFrom(graph, paint, 0));
    TG_CHECK(shapes.size() == 2);
    TG_CHECK(std::count_if(shapes.begin(), shapes.end(), [](const Shape& s) { return s.IsSheet(); }) == 1);
    TG_CHECK(std::all_of(shapes.begin(), shapes.end(), [](const Shape& s) { return s.material == "m"; }));
    // 曲面のある建物は、外形（箱の組み合わせ）では表せない。
    TG_CHECK(BuildHull(shapes, {shapes[0].IsSheet() ? shapes[1] : shapes[0]}).faces.empty());
}

TG_TEST("曲面: 繋いでいない・潰れた入力でも壊れない") {
    for (const char* type : {"curve.outline", "curve.fill", "curve.transform", "curve.resample", "surface.skin", "surface.sweep", "surface.revolve", "surface.panel",
                             "surface.lines", "surface.thicken"}) {
        Graph graph;
        const uint64_t id = graph.AddNode(type, 0, 0)->id;
        TG_CHECK(EvaluateShapes(WithOutputFrom(graph, id, 0)).empty());
        for (const char* points : {"", "1,1", "2,2 2,2", "0,0 1,0 0,0", "0,0 0,5"}) {
            for (const int closed : {0, 1}) {
                Graph odd;
                const uint64_t skin = Append(odd, "surface.skin", AddCurve(odd, points, 1, closed == 1, true));
                odd.AddLink(AddCurve(odd, "0,0 0,5", 1, false, true), 0, skin, 0);
                const uint64_t node = Append(odd, type, skin);
                odd.AddLink(AddCurve(odd, points, 1, closed == 1, true), 0, node, 0);
                for (const renderer::MeshVertex& v : BuildMesh(EvaluateShapes(WithOutputFrom(odd, node, 0))).vertices) {
                    TG_CHECK(std::isfinite(v.position.x + v.position.y + v.position.z + v.normal.x + v.normal.y + v.normal.z + v.tangent.x));
                }
            }
        }
    }
}

// --- モデルにする（terrain-graph） -------------------------------------------------

namespace {

namespace fs = std::filesystem;
using renderer::ModelAsset;
using renderer::ModelGeometry;

// 向きが法線と揃わない三角形と、接線の従法線の向きが UV の V（下向き）と合わない三角形の数。
size_t InconsistentTriangles(const ModelGeometry& geometry) {
    using namespace DirectX;
    size_t count = 0;
    for (const auto& lod : geometry.lods) {
        for (const auto& part : lod.parts) {
            const auto& v = part.mesh.vertices;
            const auto& index = part.mesh.indices;
            for (size_t i = 0; i + 2 < index.size(); i += 3) {
                const auto &a = v[index[i]], &b = v[index[i + 1]], &c = v[index[i + 2]];
                const auto e1 = XMVectorSubtract(XMLoadFloat3(&b.position), XMLoadFloat3(&a.position));
                const auto e2 = XMVectorSubtract(XMLoadFloat3(&c.position), XMLoadFloat3(&a.position));
                const auto n = XMLoadFloat3(&a.normal);
                if (XMVectorGetX(XMVector3Dot(XMVector3Cross(e1, e2), n)) < -1e-4f) { ++count; continue; }
                const float du1 = b.uv.x - a.uv.x, dv1 = b.uv.y - a.uv.y, du2 = c.uv.x - a.uv.x, dv2 = c.uv.y - a.uv.y;
                const float det = du1 * dv2 - du2 * dv1;
                if (std::abs(det) < 1e-4f) continue;
                const auto alongV = XMVectorScale(XMVectorSubtract(XMVectorScale(e2, du1), XMVectorScale(e1, du2)), 1.0f / det);
                const float side = XMVectorGetX(XMVector3Dot(XMVector3Cross(n, XMLoadFloat4(&a.tangent)), alongV));
                if (std::abs(side) > 1e-3f && (side < 0.0f) != (a.tangent.w < 0.0f)) ++count;
            }
        }
    }
    return count;
}

size_t SlotOf(const ModelGeometry& geometry, const std::string& name) {
    return static_cast<size_t>(std::find(geometry.slots.begin(), geometry.slots.end(), name) - geometry.slots.begin());
}

}  // namespace

TG_TEST("モデル: 建物グラフから、スロットと LOD のあるモデルができる") {
    for (const Graph& graph : {MakeDefaultGraph(), MakeApartmentGraph(), MakeTowerApartmentGraph(), MakeFactoryGraph()}) {
        std::string error;
        const auto geometry = renderer::BuildBuilding(graph, error);
        TG_CHECK(geometry != nullptr && error.empty());
        if (!geometry) continue;
        const BuildingMesh mesh = Evaluate(graph);
        TG_CHECK(geometry->lods[0].triangles == mesh.indices.size() / 3);
        TG_CHECK(geometry->minimum.x == mesh.boundsMin.x && geometry->maximum.y == mesh.boundsMax.y);
        TG_CHECK(std::set<std::string>(geometry->slots.begin(), geometry->slots.end()).size() == geometry->slots.size());
        TG_CHECK(InconsistentTriangles(*geometry) == 0);
        for (size_t lod = 0; lod < geometry->lods.size(); ++lod) {
            if (lod > 0) TG_CHECK(geometry->lods[lod].triangles < geometry->lods[lod - 1].triangles);
            size_t triangles = 0;
            for (const auto& part : geometry->lods[lod].parts) {
                TG_CHECK(part.slot < geometry->slots.size() && !part.mesh.indices.empty());
                for (const uint32_t index : part.mesh.indices) if (index >= part.mesh.vertices.size()) { TG_CHECK(false); break; }
                triangles += part.mesh.indices.size() / 3;
            }
            TG_CHECK(triangles == geometry->lods[lod].triangles);
        }
    }
    std::string error;
    TG_CHECK(renderer::BuildBuilding(MakeTowerApartmentGraph(), error)->lods.size() == 2);
    TG_CHECK(renderer::BuildBuilding(MakeApartmentGraph(), error)->lods.size() == 1);  // 省いても減らないので段を作らない
}

TG_TEST("モデル: 形にならないグラフと、部品を置くグラフは失敗にする") {
    std::string error;
    TG_CHECK(!renderer::BuildBuilding(Graph{}, error) && !error.empty());
    Graph graph = MakeDefaultGraph();
    const uint64_t output = graph.FindOutputNode()->id;
    const uint64_t face = graph.AddNode("lot.rect", 0, 0)->id;
    const uint64_t part = Append(graph, "part.asset", face);
    Graph::Param(*graph.FindNode(part), "asset")->text = "fan";
    graph.AddLink(part, 0, output, 0);
    error.clear();
    TG_CHECK(!renderer::BuildBuilding(graph, error) && !error.empty());
}

TG_TEST("モデル: マテリアルの割り当ては、スロットの並びが変わっても名前で付いていく") {
    const fs::path path = fs::temp_directory_path() / L"terrain_graph_building_model_test.tgbuilding";
    Graph graph = MakeApartmentGraph();
    TG_CHECK(SaveGraph(path, graph));
    ModelAsset asset;
    TG_CHECK(renderer::IsBuildingSource(path) && renderer::IsGraphSource(path) && !renderer::IsVegetationSource(path));
    TG_CHECK(renderer::LoadModel(path, asset));
    TG_CHECK(asset.materials.size() == asset.geometry->slots.size() && asset.materialSlots == asset.geometry->slots);
    for (size_t i = 0; i < asset.materials.size(); ++i) asset.materials[i] = static_cast<uint32_t>(100 + i);
    const uint32_t roof = asset.materials[SlotOf(*asset.geometry, "roof")], wall = asset.materials[SlotOf(*asset.geometry, "wall")];

    // 段ごとの既定の切り替えは、大きな建物でも重ならない（300 m で頭打ちにしない）。
    TG_CHECK(test::Near(renderer::LodScreenSize(asset, 1), 0.3018f, 1e-3f));
    TG_CHECK(test::Near(renderer::LodScreenSize(asset, 2), 0.1006f, 1e-3f));

    // 壁だけの建物に替えても、消えたスロットの割り当ては残り、戻せば元のとおりになる。
    const ModelAsset before = asset;
    TG_CHECK(SaveGraph(path, BoxGraph(10.0f, 8.0f, 3.0f)));
    TG_CHECK(renderer::LoadModel(path, asset));
    TG_CHECK(asset.geometry->slots.size() < before.geometry->slots.size() && asset.materials.size() == asset.materialSlots.size());
    if (const size_t slot = SlotOf(*asset.geometry, "wall"); slot < asset.geometry->slots.size()) TG_CHECK(asset.materials[slot] == wall);
    TG_CHECK(SaveGraph(path, graph));
    TG_CHECK(renderer::LoadModel(path, asset));
    TG_CHECK(asset.materials == before.materials && asset.materialSlots == before.materialSlots);

    // 保存しておいた名前（.tgmodel の slots）と並びが違っていても、名前で合わせる。
    std::reverse(asset.materials.begin(), asset.materials.end());
    std::reverse(asset.materialSlots.begin(), asset.materialSlots.end());
    renderer::MatchMaterialSlots(asset);
    TG_CHECK(asset.materials == before.materials);

    // FBX など名前だけが残っているモデルから替えるときは、形のスロット名で合わせる。
    ModelAsset fbx;
    auto old = std::make_shared<ModelGeometry>();
    old->slots = {"other", "roof"};
    fbx.geometry = old;
    fbx.path = L"old.fbx";
    fbx.materials = {7, roof};
    TG_CHECK(renderer::LoadModel(path, fbx));
    TG_CHECK(fbx.materials[SlotOf(*fbx.geometry, "roof")] == roof);

    // 読めないファイルでは、形も割り当ても変えない。
    std::ofstream(path, std::ios::binary) << "{}";
    TG_CHECK(!renderer::LoadModel(path, asset) && !asset.error.empty());
    TG_CHECK(asset.materials == before.materials && asset.geometry != nullptr);
    std::error_code ec;
    fs::remove(path, ec);
}

TG_TEST("モデル: 建物グラフのファイルは、知らないものがあれば失敗にする") {
    const auto fails = [](const std::string& body) {
        Graph graph = MakeDefaultGraph();
        const Graph before = graph;
        std::string error;
        return !FromJson("{\"format\":\"terrain-graph.building-graph\",\"version\":1," + body + "}", graph, error) && !error.empty() && graph == before;
    };
    TG_CHECK(fails("\"nodes\":3"));
    TG_CHECK(fails("\"nodes\":[4]"));
    TG_CHECK(fails("\"nodes\":[{\"id\":1,\"type\":\"no.such\"}]"));
    TG_CHECK(fails("\"nodes\":[{\"id\":1,\"type\":\"lot.rect\"},{\"id\":1,\"type\":\"lot.rect\"}]"));
    TG_CHECK(fails("\"nodes\":[{\"id\":1,\"type\":\"lot.rect\",\"params\":{\"width\":\"a\"}}]"));
    TG_CHECK(fails("\"nodes\":[{\"id\":1,\"type\":\"lot.rect\",\"params\":{\"no_such\":1}}]"));
    TG_CHECK(fails("\"nodes\":[{\"id\":1,\"type\":\"lot.rect\"}],\"links\":[{\"from\":[1,\"shapes\"],\"to\":[2,\"shapes\"]}]"));
    Graph graph;
    std::string error;
    for (const char* text : {"", "[]", "{\"format\":5}", "{\"format\":\"terrain-graph.building-graph\",\"version\":2,\"nodes\":[]}"})
        TG_CHECK(!FromJson(text, graph, error));
    // 移植元の format も読める。書くのは terrain-graph の形。
    std::string text = ToJson(MakeDefaultGraph());
    const std::string own = "terrain-graph.building-graph";
    TG_CHECK(text.find(own) != std::string::npos);
    text.replace(text.find(own), own.size(), "city-graph-building");
    TG_CHECK(FromJson(text, graph, error) && graph == MakeDefaultGraph());
    // 移植元のファイルに混じる、使われないパラメータは読み飛ばす。
    TG_CHECK(FromJson("{\"format\":\"city-graph-building\",\"nodes\":[{\"id\":1,\"type\":\"lot.rect\",\"params\":{\"no_such\":1}}]}", graph, error));
}

// ノードや既定値を変えたときに、作れなくなった建物や、割り当ての外れるスロットに気付くため。
TG_TEST("モデル: 同梱の千畳敷駅（assets/buildings）をモデルにできる") {
    ModelAsset asset;
    Graph graph;
    TG_CHECK(LoadGraph(fs::path(TG_ASSET_DIR) / "buildings" / "Senjojiki.tgbuilding", graph, asset.error));
    asset.geometry = renderer::BuildBuilding(graph, asset.error);
    TG_CHECK(asset.geometry != nullptr);
    if (!asset.geometry) return;
    const auto& g = *asset.geometry;
    TG_CHECK(std::set<std::string>(g.slots.begin(), g.slots.end()) ==
             std::set<std::string>({"Wall", "StationWall", "Roof", "StationRoof", "Glass", "Trim", "Concrete", "Deck", "Dark"}));
    // 配置（Model Place のオフセットと Pad）はこの寸法と、底面の中心にある原点に合わせてある。
    TG_CHECK(std::abs(g.maximum.x - g.minimum.x - 54.4f) < 0.5f);
    TG_CHECK(std::abs(g.maximum.y - g.minimum.y - 28.0f) < 0.1f);
    TG_CHECK(std::abs(g.maximum.z - g.minimum.z - 60.0f) < 0.5f);
    TG_CHECK(std::abs(g.minimum.y) < 0.01f);
    TG_CHECK(std::abs(g.maximum.x + g.minimum.x) < 1.0f && std::abs(g.maximum.z + g.minimum.z) < 1.0f);
    TG_CHECK(g.lods.size() == 2 && g.lods[1].triangles * 2 < g.lods[0].triangles);
    TG_CHECK(InconsistentTriangles(g) == 0);
}

// 引数を付けると、テストの代わりに次のことをする。
//   --write <default|apartment|tower|factory> <path>   組み込みのグラフを書く
//   --stats <path>...   寸法と段ごとの三角形を出す。フォルダなら中の建物グラフをすべて試し、失敗と合計だけを出す
namespace {

int PrintStats(const fs::path& path, bool brief) {
    const auto start = std::chrono::steady_clock::now();
    ModelAsset asset;
    // 移植元の .cgbuilding も、改名せずに試せるよう直接読む。
    Graph graph;
    if (LoadGraph(path, graph, asset.error)) asset.geometry = renderer::BuildBuilding(graph, asset.error);
    if (!asset.geometry) {
        std::cout << path.filename().string() << ": " << asset.error << "\n";
        return 1;
    }
    const auto& g = *asset.geometry;
    if (brief) return 0;
    // 細い管の急な曲がりや、ねじれたパネルでは 0 にならないことがある。
    const size_t inconsistent = InconsistentTriangles(g);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::cout << path.filename().string() << ": " << g.maximum.x - g.minimum.x << " x " << g.maximum.y - g.minimum.y << " x "
              << g.maximum.z - g.minimum.z << " m, " << ms << " ms" << ", " << inconsistent << " inconsistent triangles\n";
    for (const auto& lod : g.lods) {
        std::cout << "  " << lod.triangles << " triangles:";
        for (const auto& part : lod.parts) std::cout << " " << g.slots[part.slot] << "=" << part.mesh.indices.size() / 3;
        std::cout << "\n";
    }
    return 0;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string_view command = argc > 1 ? argv[1] : "";
    if (command == "--write" && argc == 4) {
        const std::string_view name = argv[2];
        const Graph graph = name == "apartment" ? MakeApartmentGraph() : name == "tower" ? MakeTowerApartmentGraph()
                            : name == "factory" ? MakeFactoryGraph() : MakeDefaultGraph();
        return SaveGraph(argv[3], graph) ? 0 : 1;
    }
    if (command == "--stats") {
        int failures = 0, count = 0;
        for (int i = 2; i < argc; ++i) {
            if (!fs::is_directory(argv[i])) { failures += PrintStats(argv[i], false); ++count; continue; }
            for (const auto& file : fs::recursive_directory_iterator(argv[i])) {
                const auto extension = file.path().extension();
                if (extension != ".tgbuilding" && extension != ".cgbuilding") continue;
                failures += PrintStats(file.path(), true);
                ++count;
            }
        }
        std::cout << count << " files, " << failures << " failures\n";
        return failures == 0 ? 0 : 1;
    }
    for (const auto& test : tg::test::Registry()) {
        const int before = tg::test::g_failures;
        test.body();
        if (tg::test::g_failures != before) std::cerr << "FAILED: " << test.name << "\n";
    }
    std::cout << tg::test::Registry().size() << " building tests, " << tg::test::g_failures << " failures\n";
    return tg::test::g_failures == 0 ? 0 : 1;
}
