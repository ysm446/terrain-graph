#include "renderer/ModelAsset.h"
#include "vegetation/CrownField.h"
#include "vegetation/Evaluator.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iostream>
#include <map>
#include <string>

// 植生グラフのテスト。引数を付けると、テストの代わりに次のことをする。
//   --write-default <path>      既定のグラフ（ドイツトウヒ）を書く
//   --stats <path> [変種]...    モデル（FBX / .tgvegetation）の寸法と、段・スロットごとの内訳を出す
namespace {
namespace fs = std::filesystem;
using namespace tg;
using renderer::MeshData;
using vegetation::Graph;
using vegetation::LodMesh;
using vegetation::Slot;

int g_failures = 0;
void Check(bool condition, const char* what) {
    if (condition) return;
    ++g_failures;
    std::cerr << "FAILED: " << what << "\n";
}

const MeshData& Part(const LodMesh& lod, Slot slot) { return lod.slots[static_cast<size_t>(slot)]; }
size_t Triangles(const LodMesh& lod) {
    size_t count = 0;
    for (const auto& mesh : lod.slots) count += mesh.indices.size() / 3;
    return count;
}
struct Bounds {
    float lo[3] = {1e9f, 1e9f, 1e9f}, hi[3] = {-1e9f, -1e9f, -1e9f};
    void Add(const MeshData& mesh) {
        for (const auto& v : mesh.vertices)
            for (int k = 0; k < 3; ++k) {
                lo[k] = std::min(lo[k], (&v.position.x)[k]);
                hi[k] = std::max(hi[k], (&v.position.x)[k]);
            }
    }
};
bool Same(const MeshData& a, const MeshData& b) {
    return a.vertices.size() == b.vertices.size() && a.indices == b.indices &&
           (a.vertices.empty() || std::memcmp(a.vertices.data(), b.vertices.data(), a.vertices.size() * sizeof(a.vertices[0])) == 0);
}

// 芯の頂点のうち、葉の広がり（高さ 0.5 m・向き 30° ごとに、幹からの距離の最大）の外にある割合。
float CoreOutside(const MeshData& leaves, const MeshData& core) {
    const auto bin = [](const renderer::MeshVertex& v) {
        const int height = static_cast<int>(std::floor(v.position.y / 0.5f));
        const int angle = static_cast<int>((std::atan2(v.position.z, v.position.x) + 3.14159265f) / 0.5236f) % 12;
        return std::pair{height, angle};
    };
    std::map<std::pair<int, int>, float> reach;
    for (const auto& v : leaves.vertices) reach[bin(v)] = std::max(reach[bin(v)], std::hypot(v.position.x, v.position.z));
    size_t outside = 0;
    for (const auto& v : core.vertices) outside += std::hypot(v.position.x, v.position.z) > reach[bin(v)];
    return core.vertices.empty() ? 0.0f : static_cast<float>(outside) / static_cast<float>(core.vertices.size());
}
float DownwardShare(const MeshData& mesh) {
    size_t count = 0;
    for (const auto& v : mesh.vertices) count += v.normal.y < 0.0f;
    return mesh.vertices.empty() ? 0.0f : static_cast<float>(count) / static_cast<float>(mesh.vertices.size());
}

int PrintStats(const fs::path& path, int variant) {
    renderer::ModelAsset asset;
    asset.sourceVariant = variant;
    const auto begin = std::chrono::steady_clock::now();
    if (!renderer::LoadModel(path, asset)) {
        std::cerr << asset.error << "\n";
        return 1;
    }
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin).count();
    const auto& g = *asset.geometry;
    printf("%s #%d  %.2f x %.2f x %.2f m  (y %.2f..)  %lld ms\n", path.filename().string().c_str(), variant, g.maximum.x - g.minimum.x,
           g.maximum.y - g.minimum.y, g.maximum.z - g.minimum.z, g.minimum.y, static_cast<long long>(ms));
    for (size_t lod = 0; lod < g.lods.size(); ++lod) {
        // 形のハッシュ（FNV-1a）。数が同じでも、形が変われば違う値になる。
        uint32_t hash = 2166136261u;
        for (const auto& part : g.lods[lod].parts)
            for (const auto& v : part.mesh.vertices)
                for (const float value : {v.position.x, v.position.y, v.position.z, v.normal.x, v.normal.y, v.normal.z})
                    hash = (hash ^ static_cast<uint32_t>(std::lround(value * 1000.0f))) * 16777619u;
        printf("  LOD%zu %08x %6u tris:", lod, hash, g.lods[lod].triangles);
        const MeshData* leaves = nullptr;
        for (const auto& part : g.lods[lod].parts) {
            printf("  %s %zu", g.slots[part.slot].c_str(), part.mesh.indices.size() / 3);
            if (part.slot == 1) { leaves = &part.mesh; printf(" (down %.1f%%)", DownwardShare(part.mesh) * 100.0f); }
            if (part.slot == 2 && leaves) printf(" (outside %.1f%%)", CoreOutside(*leaves, part.mesh) * 100.0f);
        }
        printf("\n");
    }
    return 0;
}

void TestCrownField() {
    // 半径 1 の球 1 つ。
    const vegetation::CrownField field({{{0.0f, 5.0f, 0.0f}, 1.0f}}, 1.0f, 0.0f, 0.1f);
    Check(std::abs(field.Depth({0.0f, 5.0f, 0.0f}) - 1.0f) < 0.15f, "深さは球の中心で半径に近い");
    Check(field.Depth({0.0f, 6.5f, 0.0f}) < -0.3f, "外側は負");
    Check(field.Normal({0.6f, 5.0f, 0.0f}).x > 0.95f, "横の法線は外を向く");
    Check(field.Normal({0.0f, 4.4f, 0.0f}).y < -0.95f, "下の法線は下を向く");
    const MeshData core = field.Extract(0.3f, 400);
    Check(!core.indices.empty() && core.indices.size() / 3 <= 400, "三角形の上限を守る");
    for (const auto& v : core.vertices) Check(std::abs(std::hypot(v.position.x, v.position.y - 5.0f, v.position.z) - 0.7f) < 0.15f, "芯は inset だけ内側");
    // 閉じた面なら、どの辺も向きを変えて 2 回ずつ使われる（穴も裏返りも無い）。
    std::map<std::pair<uint32_t, uint32_t>, int> edges;
    for (size_t i = 0; i < core.indices.size(); i += 3)
        for (size_t k = 0; k < 3; ++k) ++edges[{core.indices[i + k], core.indices[i + (k + 1) % 3]}];
    bool closed = true;
    for (const auto& [edge, count] : edges) closed = closed && count == 1 && edges.contains({edge.second, edge.first});
    Check(closed, "芯は閉じた面");
    Check(field.Extract(2.0f, 400).indices.empty(), "深さが足りなければ芯は空");
}

void TestGraph() {
    const Graph graph = vegetation::MakeDefaultGraph();
    Graph restored;
    std::string error;
    Check(vegetation::FromJson(vegetation::ToJson(graph), restored, error), "既定のグラフを読み直せる");
    Check(vegetation::ToJson(restored) == vegetation::ToJson(graph), "往復で変わらない");

    Graph cyclic = graph;
    const auto branch = std::find_if(cyclic.nodes.begin(), cyclic.nodes.end(), [](const auto& n) { return std::string_view(n.def->type) == "stem.branch"; });
    Check(cyclic.AddLink(cyclic.nodes[2].id, 0, branch->id, 0) == 0, "循環するリンクは張れない");
    Check(cyclic.AddLink(branch->id, 0, cyclic.nodes.back().id, 0) == 0, "型の違うリンクは張れない");

    const auto rejects = [&](const std::string& from, const std::string& to) {
        std::string text = vegetation::ToJson(graph);
        const auto at = text.find(from);
        if (at == std::string::npos) return false;
        text.replace(at, from.size(), to);
        Graph out;
        std::string reason;
        return !vegetation::FromJson(text, out, reason) && !reason.empty() && out.nodes.empty();
    };
    Check(rejects("stem.trunk", "stem.unknown"), "知らないノードは失敗にする");
    Check(rejects("\"whorl\"", "\"unknown\""), "知らない選択肢は失敗にする");
    Check(rejects("\"taper\"", "\"tapper\""), "知らないパラメータは失敗にする");
    Check(rejects("vegetation-graph", "other"), "別の形式は失敗にする");
}

void TestEditing() {
    Graph graph = vegetation::MakeDefaultGraph();
    const size_t nodes = graph.nodes.size(), links = graph.links.size();
    const uint64_t branch = graph.nodes[1].id, twig = graph.nodes[2].id;

    // 選んだノードと、その間のリンクだけを写す。
    const std::string json = vegetation::NodesToJson(graph, {branch, twig});
    const auto added = vegetation::PasteNodes(graph, json, 40.0f, 40.0f);
    Check(added.size() == 2 && graph.nodes.size() == nodes + 2 && graph.links.size() == links + 1, "ノードと間のリンクを貼り付ける");
    if (added.size() == 2) {
        const vegetation::Node *from = graph.FindNode(twig), *to = graph.FindNode(added[1]);
        Check(to != nullptr && to->params == from->params && to->pos[0] == from->pos[0] + 40.0f, "値はそのまま、位置だけずれる");
        Check(graph.DependsOn(added[1], added[0]) && !graph.DependsOn(added[1], branch), "写したもの同士だけが繋がる");
    }
    Check(vegetation::PasteNodes(graph, "text", 0, 0).empty() && vegetation::PasteNodes(graph, vegetation::ToJson(graph), 0, 0).empty(), "ほかの文字列は貼り付けない");

    for (const uint64_t id : added) graph.RemoveNode(id);
    Check(graph.nodes.size() == nodes && graph.links.size() == links, "ノードを消すとリンクも消える");
    const vegetation::Link link = graph.links.front();
    Check(!graph.CanLink(link.fromNode, link.fromPin, link.toNode, link.toPin), "同じ組は二重に繋げない");
    graph.RemoveLink(link.id);
    Check(graph.links.size() == links - 1 && graph.CanLink(link.fromNode, link.fromPin, link.toNode, link.toPin), "リンクを消すと繋ぎ直せる");

    const fs::path path = fs::temp_directory_path() / L"terrain_graph_vegetation_save_test.tgvegetation";
    Graph restored;
    std::string error;
    Check(vegetation::SaveGraph(path, graph) && vegetation::LoadGraph(path, restored, error) && vegetation::ToJson(restored) == vegetation::ToJson(graph), "保存して読み直せる");
    Check(!vegetation::SaveGraph(fs::temp_directory_path() / L"terrain_graph_missing" / L"a.tgvegetation", graph), "書けないときは失敗を返す");
    std::error_code ec;
    fs::remove(path, ec);

    // 葉を外しても、スロットの番号は変わらない（マテリアルの割り当てがずれない）。
    Graph bare = vegetation::MakeDefaultGraph();
    std::vector<uint64_t> leaves;
    for (const auto& node : bare.nodes) if (node.def->category == vegetation::NodeCategory::Leaf) leaves.push_back(node.id);
    for (const uint64_t id : leaves) bare.RemoveNode(id);
    const auto geometry = renderer::BuildVegetation(bare, 1, error);
    Check(geometry && geometry->slots.size() == 3 && geometry->lods[0].parts.size() == 1 && geometry->lods[0].parts[0].slot == 0, "幹だけでもスロットは 3 つ");

    // 画面に出す表の抜け。
    for (const auto& def : vegetation::AllNodeDefs())
        for (const auto& param : def.params)
            Check(param.enumItems.size() == param.enumLabels.size() && param.label.japanese[0] != 0 && param.label.english[0] != 0, "値には日英の名前がある");
}

void TestSpruce() {
    const Graph graph = vegetation::MakeDefaultGraph();
    std::string error;
    std::vector<LodMesh> previous;
    for (int variant = 1; variant <= 2; ++variant) {
        std::vector<LodMesh> lods, again;
        Check(vegetation::Evaluate(graph, variant, lods, error) && lods.size() == 3, "LOD が 3 段できる");
        if (lods.size() != 3) return;
        Check(vegetation::Evaluate(graph, variant, again, error), "2 回目も評価できる");
        for (size_t lod = 0; lod < 3; ++lod)
            for (size_t slot = 0; slot < vegetation::kSlotCount; ++slot) {
                Check(Same(lods[lod].slots[slot], again[lod].slots[slot]), "同じ変種は同じ形になる");
                Check(!lods[lod].slots[slot].indices.empty(), "どの段にも幹・葉・芯がある");
            }
        Bounds all;
        for (const auto& mesh : lods[0].slots) all.Add(mesh);
        const float height = all.hi[1], width = std::max(all.hi[0] - all.lo[0], all.hi[2] - all.lo[2]);
        Check(height > 15.5f && height < 25.0f, "高さは 16〜24 m");
        Check(width > height * 0.2f && width < height * 0.45f, "細い円錐");
        Check(all.lo[1] > -0.2f, "地面より下へ潜らない");
        Check(Triangles(lods[0]) < 45000 && Triangles(lods[1]) < Triangles(lods[0]) / 2 && Triangles(lods[2]) < Triangles(lods[1]) / 2, "三角形は段ごとに半分以下");
        const float down = DownwardShare(Part(lods[0], Slot::Leaves));
        Check(down > 0.03f && down < 0.3f, "樹冠の下面だけ法線が下を向く");
        const int limits[3] = {2400, 1100, 500};
        Bounds trunk[3];
        for (size_t lod = 0; lod < 3; ++lod) {
            Check(Part(lods[lod], Slot::Core).indices.size() / 3 <= static_cast<size_t>(limits[lod]), "芯の三角形の上限");
            Check(CoreOutside(Part(lods[lod], Slot::Leaves), Part(lods[lod], Slot::Core)) < 0.01f, "芯が葉の外へ出ない");
            trunk[lod].Add(Part(lods[lod], Slot::Bark));
            for (const auto& mesh : lods[lod].slots) {
                bool valid = true;
                for (const auto& v : mesh.vertices) {
                    const float n = std::hypot(v.normal.x, v.normal.y, v.normal.z), t = std::hypot(v.tangent.x, v.tangent.y, v.tangent.z);
                    valid = valid && std::abs(n - 1.0f) < 1e-3f && std::abs(t - 1.0f) < 1e-3f && std::abs(v.tangent.w) == 1.0f;
                }
                for (const uint32_t i : mesh.indices) valid = valid && i < mesh.vertices.size();
                Check(valid, "法線・接線は長さ 1、番号は範囲内");
            }
        }
        Check(std::abs(trunk[0].hi[1] - trunk[2].hi[1]) < 0.05f, "骨格は段で一致する");
        if (!previous.empty()) Check(!Same(previous[0].slots[0], lods[0].slots[0]), "変種で形が変わる");
        previous = std::move(lods);
    }
}

// 同梱の樹種（assets/vegetation）。ノードや既定値を変えたときに、作れなくなった樹種に気付くため。
// 折れた枝には葉が付かない。割合を上げるほど葉が減り、全部折れても梢の葉は残る。
void TestBroken() {
    size_t previous = SIZE_MAX, trunk = 0;
    for (const float share : {0.0f, 0.3f, 1.0f}) {
        Graph graph = vegetation::MakeDefaultGraph();
        for (auto& node : graph.nodes)
            if (node.def->type == std::string_view("stem.branch")) node.Set("broken", share);
        std::vector<LodMesh> lods;
        std::string error;
        Check(vegetation::Evaluate(graph, 1, lods, error) && !lods.empty(), "折れた枝のあるグラフを評価できる");
        if (lods.empty()) return;
        const size_t leaves = lods[0].slots[1].indices.size(), bark = lods[0].slots[0].indices.size();
        Check(leaves > 0 && leaves < previous, "折れた枝が多いほど葉が減る");
        if (share == 0.0f) trunk = bark;
        else Check(bark < trunk, "折れた枝には小枝が付かない");
        previous = leaves;
    }
}

void TestFork() {
    Graph graph = vegetation::MakeDefaultGraph();
    std::vector<LodMesh> plain, passed, forked;
    std::string error;
    Check(vegetation::Evaluate(graph, 1, plain, error), "分かれのないグラフを評価できる");
    // 幹の出力をすべて「分かれ」へ通す。
    const auto trunk = std::find_if(graph.nodes.begin(), graph.nodes.end(), [](const auto& n) { return std::string_view(n.def->type) == "stem.trunk"; })->id;
    const uint64_t fork = graph.AddNode("stem.fork", 0, 0)->id;
    for (auto& link : graph.links)
        if (link.fromNode == trunk) link.fromNode = fork;
    Check(graph.AddLink(trunk, 0, fork, 0) != 0, "幹を分かれに繋げる");
    graph.FindNode(fork)->Set("chance", 0);
    Check(vegetation::Evaluate(graph, 1, passed, error), "割合 0 で評価できる");
    graph.FindNode(fork)->Set("chance", 1).Set("count", 3, 3);
    Check(vegetation::Evaluate(graph, 1, forked, error), "分かれた木を評価できる");
    if (plain.empty() || passed.empty() || forked.empty()) return;
    const auto same = [](const renderer::MeshData& a, const renderer::MeshData& b) {
        return a.indices == b.indices && std::equal(a.vertices.begin(), a.vertices.end(), b.vertices.begin(), b.vertices.end(), [](const auto& p, const auto& q) {
            return p.position.x == q.position.x && p.position.y == q.position.y && p.position.z == q.position.z;
        });
    };
    for (size_t slot = 0; slot < 3; ++slot) Check(same(plain[0].slots[slot], passed[0].slots[slot]), "分かれない軸はそのまま通る");
    const auto extent = [](const renderer::MeshData& mesh) {
        float top = 0.0f, side = 0.0f;
        for (const auto& v : mesh.vertices) {
            top = std::max(top, v.position.y);
            side = std::max(side, std::hypot(v.position.x, v.position.z));
        }
        return std::pair{top, side};
    };
    const auto [top, side] = extent(plain[0].slots[1]);
    const auto [forkTop, forkSide] = extent(forked[0].slots[1]);
    Check(std::abs(forkTop - top) < top * 0.12f, "分かれても高さはほぼ変わらない");
    Check(forkSide < side * 1.25f, "分かれた頂の枝は、元の樹冠の輪郭に収まる");
    Check(!same(plain[0].slots[0], forked[0].slots[0]), "分かれると幹が変わる");
}

void TestClump() {
    Graph graph = vegetation::MakeDefaultGraph();
    auto& trunk = *std::find_if(graph.nodes.begin(), graph.nodes.end(), [](const auto& n) { return std::string_view(n.def->type) == "stem.trunk"; });
    const uint64_t id = trunk.id;
    std::erase_if(graph.links, [&](const auto& link) {
        return std::string_view(graph.FindNode(link.toNode)->def->type) == "stem.branch" || std::string_view(graph.FindNode(link.toNode)->def->type) == "leaf.cards";
    });
    // 幹の筒だけの三角形数と、根元の近くが地面に沿って伸びる距離を測る。
    const auto measure = [&] {
        std::vector<LodMesh> lods;
        std::string error;
        Check(vegetation::Evaluate(graph, 1, lods, error) && !lods.empty(), "株立ちと根曲がりを評価できる");
        std::pair<size_t, float> result{0, 0.0f};
        if (lods.empty()) return result;
        result.first = lods[0].slots[0].indices.size();
        for (const auto& v : lods[0].slots[0].vertices)
            if (v.position.y < 2.0f) result.second = std::max(result.second, std::hypot(v.position.x, v.position.z));
        return result;
    };
    graph.FindNode(id)->Set("height", 10, 10).Set("lean", 0, 0).Set("stemScale", 1);
    const auto single = measure();
    graph.FindNode(id)->Set("stems", 3, 3);
    Check(measure().first == single.first * 3, "本数のぶんだけ幹が増える");
    // 6 本を周りへ開くと、株の中心が根元の真上に来る。同じ側へ傾けると、大きく片寄る。
    const auto offset = [&](float fan) {
        graph.FindNode(id)->Set("stems", 6, 6).Set("lean", 40, 40).Set("stemYaw", 0).Set("stemFan", fan);
        std::vector<LodMesh> lods;
        std::string error;
        Check(vegetation::Evaluate(graph, 1, lods, error) && !lods.empty(), "周りへの開きを評価できる");
        float x = 0.0f, z = 0.0f;
        if (lods.empty()) return 0.0f;
        for (const auto& v : lods[0].slots[0].vertices) x += v.position.x, z += v.position.z;
        return std::hypot(x, z) / static_cast<float>(lods[0].slots[0].vertices.size());
    };
    Check(offset(1.0f) < 0.6f && offset(0.0f) > 2.0f, "幹を株の周りへ均等に開ける");
    graph.FindNode(id)->Set("lean", 0, 0).Set("stemFan", 0);
    graph.FindNode(id)->Set("stems", 1, 1).Set("baseLean", 70, 70).Set("baseBend", 0.3f, 0.3f);
    const auto bent = measure();
    Check(bent.first == single.first && bent.second > single.second + 1.0f, "根曲がりの幹は、根元が横へ伸びる");
}

void TestSpiral() {
    Graph graph = vegetation::MakeDefaultGraph();
    const auto trunk = std::find_if(graph.nodes.begin(), graph.nodes.end(), [](const auto& n) { return std::string_view(n.def->type) == "stem.trunk"; })->id;
    for (auto& node : graph.nodes)
        if (std::string_view(node.def->type) == "stem.trunk") node.Set("lean", 0, 0);
    for (const auto& link : graph.links) {
        auto* node = graph.FindNode(link.toNode);
        if (link.fromNode == trunk && std::string_view(node->def->type) == "stem.branch") node->Set("arrangement", 2);
    }
    std::vector<LodMesh> lods;
    std::string error;
    Check(vegetation::Evaluate(graph, 1, lods, error) && !lods.empty(), "らせんの枝を評価できる");
    if (lods.empty()) return;
    // 枝が全部の向きへ出ていること（左右 2 方向に偏らない）を、8 方向の広がりで見る。
    float reach[8] = {};
    for (const auto& v : lods[0].slots[0].vertices) {
        const float angle = std::atan2(v.position.z, v.position.x) / 6.2831853f + 0.5f;
        float& best = reach[static_cast<int>(angle * 8.0f) % 8];
        best = std::max(best, std::hypot(v.position.x, v.position.z));
    }
    const auto [low, high] = std::minmax_element(std::begin(reach), std::end(reach));
    Check(*low > *high * 0.6f, "らせんの枝は、全部の向きへ広がる");
}

// 茂み: 短い軸だけのグラフで、面の高さ、段ごとの間引き、地面まで埋めた芯を確かめる。
void TestPatch() {
    Graph graph;
    const uint64_t patch = graph.AddNode("stem.patch", 0, 0)->id, cards = graph.AddNode("leaf.cards", 0, 0)->id;
    const uint64_t normals = graph.AddNode("leaf.crown_normals", 0, 0)->id, core = graph.AddNode("mesh.core", 0, 0)->id;
    const uint64_t output = graph.AddNode(vegetation::kOutputNodeType, 0, 0)->id;
    graph.FindNode(patch)->Set("radius", 2, 2).Set("height", 0.8f, 0.8f).Set("bumps", 0);
    graph.FindNode(cards)->Set("length", 0.14f).Set("width", 0.07f).Set("spacing", 5).Set("start", 1).Set("tipCards", 1).Set("lodKeep", 1, 0.5f, 0.2f).Set("lodCards", 2, 2, 2);
    graph.FindNode(normals)->Set("radius", 2.4f).Set("cell", 0.05f).Set("fill", 1);
    graph.FindNode(core)->Set("radius", 2.4f).Set("cell", 0.05f).Set("inset", 0.25f, 0.25f, 0.25f).Set("fill", 1);
    Check(graph.AddLink(patch, 0, cards, 0) && graph.AddLink(cards, 0, normals, 0) && graph.AddLink(cards, 0, core, 0) &&
              graph.AddLink(normals, 0, output, 1) && graph.AddLink(core, 0, output, 0), "茂みのグラフを組める");
    std::vector<LodMesh> lods;
    std::string error;
    Check(vegetation::Evaluate(graph, 1, lods, error) && lods.size() == 3, "茂みを評価できる");
    if (lods.size() != 3) return;
    Bounds leaves, inner;
    leaves.Add(Part(lods[0], Slot::Leaves));
    inner.Add(Part(lods[0], Slot::Core));
    Check(leaves.hi[1] > 0.8f && leaves.hi[1] < 1.0f, "葉は面のすぐ上まで");
    Check(leaves.hi[0] - leaves.lo[0] > 3.2f && leaves.hi[0] - leaves.lo[0] < 5.2f, "広がりは半径のとおり");
    Check(inner.lo[1] < 0.0f && inner.lo[1] > -0.15f && inner.hi[1] < 0.8f, "芯は地面の少し下から、面の下まで詰まっている");
    Check(DownwardShare(Part(lods[0], Slot::Leaves)) < 0.01f, "下を埋めると、法線が下を向かない");
    const auto count = [&](size_t lod) { return static_cast<float>(Part(lods[lod], Slot::Leaves).indices.size()); };
    Check(std::abs(count(1) / count(0) - 0.5f) < 0.08f && std::abs(count(2) / count(0) - 0.2f) < 0.06f, "使う軸の割合だけ葉が減る");
    // 上から見た格子のどこにも、葉の届かない所が無い（縁を除く）。
    bool covered[12][12] = {};
    for (const auto& v : Part(lods[0], Slot::Leaves).vertices) {
        const int x = static_cast<int>(std::floor((v.position.x + 1.2f) / 0.2f)), z = static_cast<int>(std::floor((v.position.z + 1.2f) / 0.2f));
        if (x >= 0 && z >= 0 && x < 12 && z < 12) covered[x][z] = true;
    }
    bool all = true;
    for (const auto& line : covered) for (const bool cell : line) all = all && cell;
    Check(all, "面を隙間なく埋める");
    // 横の向きを散らすと、葉の向きが四方へ均等になる（散らさないと、輪郭に沿って並ぶ）。
    const auto alongOutline = [&](float turn) {
        graph.FindNode(cards)->Set("start", 0.1f).Set("spacing", 5).Set("tipCards", 0).Set("forward", 0).Set("side", 1, 1).Set("lift", 0, 0).Set("lodCards", 1, 1, 1).Set("sideTurn", turn);
        graph.FindNode(patch)->Set("step", 0.02f).Set("lean", 30).Set("leanEdge", 30).Set("leanJitter", 0);
        std::vector<LodMesh> result;
        Check(vegetation::Evaluate(graph, 1, result, error) && !result.empty(), "寝かせた葉を評価できる");
        float sum = 0.0f;
        if (result.empty()) return sum;
        const auto& v = Part(result[0], Slot::Leaves).vertices;
        for (size_t i = 0; i + 3 < v.size(); i += 4) {
            const float x = v[i + 3].position.x - v[i].position.x, z = v[i + 3].position.z - v[i].position.z;
            sum += std::abs(x * v[i].position.z - z * v[i].position.x) / std::max(std::hypot(x, z) * std::hypot(v[i].position.x, v[i].position.z), 1e-6f);
        }
        return sum * 4.0f / static_cast<float>(v.size());
    };
    Check(alongOutline(0) > 0.9f && std::abs(alongOutline(180) - 0.64f) < 0.08f, "横の向きを全周へ散らせる");
    // 軸を地面から伸ばすと、筒が地面まで届く。
    const uint64_t tube = graph.AddNode("mesh.tube", 0, 0)->id;
    graph.FindNode(patch)->Set("length", 0);
    graph.AddLink(patch, 0, tube, 0);
    graph.AddLink(tube, 0, output, 0);
    Check(vegetation::Evaluate(graph, 1, lods, error) && !lods.empty(), "地面から伸ばせる");
    if (lods.empty()) return;
    Bounds culms;
    culms.Add(Part(lods[0], Slot::Bark));
    Check(std::abs(culms.lo[1]) < 0.02f && culms.hi[1] > 0.7f, "軸は地面から面まで");
    // しならせても、根元は地面、先は面のまま。曲がった分だけ根元が内側へ寄る。
    graph.FindNode(patch)->Set("droop", 40, 40);
    Check(vegetation::Evaluate(graph, 1, lods, error) && !lods.empty(), "しならせた軸を評価できる");
    if (lods.empty()) return;
    Bounds bent;
    bent.Add(Part(lods[0], Slot::Bark));
    Check(std::abs(bent.lo[1]) < 0.02f && std::abs(bent.hi[1] - culms.hi[1]) < 0.02f, "しならせても、地面から面まで届く");
    Check(!Same(Part(lods[0], Slot::Bark), MeshData{}) && std::abs(bent.hi[0] - culms.hi[0]) < 0.02f, "先の位置は変わらない");
}

// 帯の葉: しなる幹に沿って曲がり、画像は 1 枚ぶんを通しで貼る。
void TestBlades() {
    Graph graph;
    const uint64_t trunk = graph.AddNode("stem.trunk", 0, 0)->id, blades = graph.AddNode("leaf.blades", 0, 0)->id;
    const uint64_t output = graph.AddNode(vegetation::kOutputNodeType, 0, 0)->id;
    graph.FindNode(trunk)->Set("height", 1.2f, 1.2f).Set("lean", 20, 20).Set("wander", 0).Set("step", 0.05f).Set("stems", 40, 40).Set("stemFan", 1).Set("stemScale", 1).Set("spread", 0.1f);
    graph.FindNode(blades)->Set("lodKeep", 1, 0.5f, 0.25f);
    Check(graph.AddLink(trunk, 0, blades, 0) && graph.AddLink(blades, 0, output, 1), "帯の葉のグラフを組める");
    const auto measure = [&](float droop) {
        graph.FindNode(trunk)->Set("droop", droop, droop);
        std::vector<LodMesh> lods;
        std::string error;
        Check(vegetation::Evaluate(graph, 1, lods, error) && lods.size() == 3, "帯の葉を評価できる");
        Bounds bounds;
        if (lods.size() != 3) return bounds;
        const MeshData& mesh = Part(lods[0], Slot::Leaves);
        bounds.Add(mesh);
        Check(mesh.indices.size() == 40 * 8 * 6, "軸 1 本に、節の数だけ四角形ができる");
        Check(Part(lods[1], Slot::Leaves).indices.size() % (5 * 6) == 0 && Part(lods[1], Slot::Leaves).indices.size() < mesh.indices.size() / 2, "段ごとに節と本数が減る");
        // 隣り合う四角形は、位置も画像も繋がっている。
        bool joined = true;
        for (size_t i = 0; i + 7 < mesh.vertices.size(); i += 4) {
            if ((i / 4) % 8 == 7) continue;
            const auto &a = mesh.vertices[i + 3], &b = mesh.vertices[i + 4];
            joined = joined && std::abs(a.position.x - b.position.x) + std::abs(a.position.y - b.position.y) + std::abs(a.uv.y - b.uv.y) < 1e-4f;
        }
        Check(joined && mesh.vertices[0].uv.y == 1.0f && mesh.vertices[31].uv.y == 0.0f, "帯は切れ目なく繋がる");
        return bounds;
    };
    const Bounds straight = measure(0), bent = measure(110);
    Check(bent.hi[1] < straight.hi[1] - 0.1f && bent.hi[0] > straight.hi[0] + 0.1f, "しなると、低く広がる");
}

void TestBundled() {
    int count = 0;
    std::error_code ec;
    for (const auto& file : std::filesystem::directory_iterator(std::filesystem::path(TG_ASSET_DIR) / "vegetation", ec)) {
        if (file.path().extension() != ".tgvegetation") continue;
        ++count;
        const std::string name = file.path().filename().string();
        vegetation::Graph graph;
        std::string error;
        Check(vegetation::LoadGraph(file.path(), graph, error), (name + " を読める " + error).c_str());
        // 立ち枯れには葉も芯も無いので、ノードがあるものだけを求める。
        const auto has = [&](std::string_view type) {
            return std::any_of(graph.nodes.begin(), graph.nodes.end(), [&](const vegetation::Node& node) { return node.def && node.def->type == type; });
        };
        // 幹の筒は、「角数」が 3 以上の段にだけできる（遠くの段で省く樹種がある）。
        const auto tubed = [&](size_t lod) {
            return std::any_of(graph.nodes.begin(), graph.nodes.end(), [&](const vegetation::Node& node) {
                if (!node.def || node.def->type != std::string_view("mesh.tube")) return false;
                for (size_t i = 0; i < node.def->params.size(); ++i) {
                    if (node.def->params[i].name == std::string_view("sides")) return node.params[i][lod] >= 3.0f;
                }
                return false;
            });
        };
        const bool leaves = has("leaf.cards") || has("leaf.blades"), core = has("mesh.core");
        for (int variant = 1; variant <= graph.variants; ++variant) {
            std::vector<vegetation::LodMesh> lods;
            Check(vegetation::Evaluate(graph, variant, lods, error) && lods.size() == 3, (name + " を 3 段で作れる " + error).c_str());
            size_t previous = 50000 * 3;
            for (size_t level = 0; level < lods.size(); ++level) {
                const auto& lod = lods[level];
                const bool expected[3] = {tubed(level), leaves, core};
                size_t indices = 0;
                Check(lod.slots.size() == std::size(expected), (name + " のスロットは幹・葉・芯").c_str());
                for (size_t i = 0; i < lod.slots.size() && i < std::size(expected); ++i) {
                    Check(!lod.slots[i].indices.empty() == expected[i], (name + " の幹・葉・芯がノードのとおりに揃う").c_str());
                    indices += lod.slots[i].indices.size();
                }
                Check(indices < previous, (name + " の三角形が段ごとに減る（LOD0 は 5 万まで）").c_str());
                previous = indices;
            }
        }
    }
    Check(count >= 18, "同梱の樹種が見つかる");
}

void TestLoadModel() {
    const fs::path path = fs::temp_directory_path() / L"terrain_graph_vegetation_test.tgvegetation";
    std::ofstream(path, std::ios::binary) << vegetation::ToJson(vegetation::MakeDefaultGraph());
    renderer::ModelAsset asset;
    asset.sourceVariant = 2;
    Check(renderer::LoadModel(path, asset), "植生グラフをモデルとして読める");
    Check(asset.geometry && asset.geometry->slots == std::vector<std::string>{"Bark", "Leaves", "Core"} && asset.materials.size() == 3, "スロットは幹・葉・芯");
    // 書き間違えたグラフでは、前の形を残す。
    const auto before = asset.geometry;
    std::ofstream(path, std::ios::binary) << "{}";
    Check(!renderer::LoadModel(path, asset) && asset.geometry == before && !asset.error.empty(), "読めないときは前の形を残す");
    std::error_code ec;
    fs::remove(path, ec);
}
}  // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--write-default") {
        std::ofstream out(argv[2], std::ios::binary);
        out << vegetation::ToJson(vegetation::MakeDefaultGraph());
        return out ? 0 : 1;
    }
    if (argc >= 3 && std::string_view(argv[1]) == "--stats") {
        int result = 0;
        if (argc == 3) return PrintStats(argv[2], 1);
        for (int i = 3; i < argc; ++i) result |= PrintStats(argv[2], std::atoi(argv[i]));
        return result;
    }
    TestCrownField();
    TestGraph();
    TestEditing();
    TestSpruce();
    TestBroken();
    TestFork();
    TestClump();
    TestSpiral();
    TestPatch();
    TestBlades();
    TestBundled();
    TestLoadModel();
    if (g_failures == 0) std::cout << "vegetation tests passed\n";
    return g_failures == 0 ? 0 : 1;
}
