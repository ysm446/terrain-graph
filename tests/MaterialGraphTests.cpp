// マテリアルグラフのモデル・保存形式・取り込み・参照を確かめる（評価は GPU が要るので含めない）。
#include "app/MaterialGraphHistory.h"
#include "io/AssetRelations.h"
#include "io/MaterialGraphIo.h"
#include "io/ProjectWorkspace.h"
#include "material/Graph.h"
#include "material/GraphJson.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <set>
#include <string>

namespace fs = std::filesystem;
using namespace tg;
using nlohmann::json;

int main() {
    int failures = 0;
    const auto check = [&](bool value, const char* label) {
        if (!value) { ++failures; std::cerr << "NG: " << label << '\n'; }
    };

    std::set<std::string> types;
    for (const material::NodeDef& def : material::AllNodeDefs()) {
        check(types.insert(def.type).second, "node type is unique");
        check(def.inputs.size() <= material::kMaxNodeInputs && !def.outputs.empty() &&
              def.outputs.size() <= material::kMaxNodeOutputs, "pin count fits the root constants");
        check(fs::exists(fs::path(TG_SHADER_DIR) / def.shader), def.type);
        const material::ParamLayout layout = material::BuildParamLayout(def);
        check(layout.size % 16 == 0 && layout.offset.size() == def.params.size(), "param layout");
    }

    // Image → Albedo、Perlin → Roughness。
    material::Graph graph;
    graph.name = "壁";
    const uint64_t image = graph.AddNode("io.image", 0.0f, 0.0f)->id;
    const uint64_t noise = graph.AddNode("noise.perlin", 0.0f, 200.0f)->id;
    const uint64_t output = graph.AddNode(material::kMaterialNodeType, 300.0f, 0.0f)->id;
    const auto fileText = [](material::Graph& target) -> std::string& {
        for (material::Node& node : target.nodes)
            if (std::string(node.def->type) == "io.image")
                return node.params[static_cast<size_t>(node.def->FindParam("file"))].text;
        static std::string none;
        return none;
    };
    fileText(graph) = "images/wall.png";
    check(graph.AddLink(image, 0, output, static_cast<int>(material::MaterialChannel::Albedo)) != 0, "link albedo");
    check(graph.AddLink(noise, 0, output, static_cast<int>(material::MaterialChannel::Roughness)) != 0, "link roughness");
    check(!graph.CanLink(noise, 0, noise, 0), "reject self link");
    const auto order = graph.EvaluationOrder({output});
    check(order.size() == 3 && order.back() == output, "upstream first");

    material::Graph restored;
    std::string error;
    check(material::GraphFromJson(material::GraphToJson(graph), restored, error) && material::Hash(restored) == material::Hash(graph), "json roundtrip");
    restored.FindNode(noise)->pos[0] += 50.0f;
    check(material::Hash(restored) == material::Hash(graph), "hash ignores position");
    restored.FindNode(noise)->seedOffset = 7;
    check(material::Hash(restored) != material::Hash(graph), "hash sees seed");

    // --- 取り込み ---
    const fs::path base = fs::path(TG_TEST_DATA_DIR);
    std::error_code ec;
    fs::remove_all(base, ec);
    const fs::path outside = base / L"outside", root = base / L"root";
    fs::create_directories(outside / L"images");
    fs::create_directories(root);
    std::ofstream(outside / L"images" / L"wall.png") << "image";
    check(material::SaveGraph(outside / L"wall.sgraph", graph), "save graph");
    io::ProjectWorkspace workspace;
    check(workspace.Open(root), "open workspace");
    bool hasOpacity = true;
    const fs::path imported = io::ImportMaterialGraph(workspace, outside / L"wall.sgraph", hasOpacity, error);
    check(!imported.empty() && workspace.Contains(imported) && !hasOpacity, "import graph");
    material::Graph loaded;
    check(material::LoadGraph(imported, loaded, error) && fs::exists(imported.parent_path() / fileText(loaded)), "image path follows the copy");
    check(io::ImportMaterialGraph(workspace, outside / L"wall.sgraph", hasOpacity, error) == imported, "same graph is reused");
    check(io::ImportMaterialGraph(workspace, imported, hasOpacity, error) == imported, "graph inside the root is used as is");
    fileText(graph) = "images/none.png";
    check(material::SaveGraph(outside / L"broken.sgraph", graph), "save broken graph");
    check(io::ImportMaterialGraph(workspace, outside / L"broken.sgraph", hasOpacity, error).empty() && !error.empty(), "missing image is rejected");

    // --- マテリアルからの参照 ---
    json body = {{"name", "Wall"}, {"graph", workspace.Reference(imported)}};
    fs::path material = root / L"wall.tgmat";
    check(workspace.SaveAsset(material, "material-asset", body), "save material");
    json document = {{"materials", json::array({{{"id", 1}, {"asset", workspace.Reference(material)}}})}};
    check(workspace.Expand(document), "expand material");
    check(fs::equivalent(fs::path(reinterpret_cast<const char8_t*>(document["materials"][0]["graph"].get_ref<const std::string&>().c_str())), imported, ec), "graph reference resolves");
    const fs::path scene = root / L"test.tgscene";
    for (const char* key : {"textures", "models", "skies"}) document[key] = json::array();
    check(workspace.SaveScene(scene, document) && workspace.ReadScene(scene, document) && document["materials"][0].contains("graph"), "scene roundtrip");

    const auto graphRelations = io::InspectAssetRelations(workspace, imported);
    check(std::ranges::find(graphRelations.referencers, material) != graphRelations.referencers.end(), "material refers to the graph");
    const auto imageRelations = io::InspectAssetRelations(workspace, (imported.parent_path() / fileText(loaded)).lexically_normal());
    check(std::ranges::find(imageRelations.referencers, imported) != imageRelations.referencers.end(), "graph refers to the image");

    // --- 画像のマップからグラフを作る ---
    {
        using material::MaterialChannel;
        const fs::path ord = root / L"Imported" / L"ord.png";
        io::MaterialGraphSource source;
        source.baseColor = root / L"Imported" / L"color.png";
        source.alphaOpacity = true;
        source.normal = root / L"Imported" / L"normal.png";
        source.normalOpenGl = true;
        source.ambientOcclusion = {ord, 0};
        source.roughness = {ord, 1};
        source.height = {ord, 2};
        const material::Graph built = io::BuildMaterialGraph("wall", root / L"Materials", source);
        const material::Node* out = built.FindMaterialNode();
        const auto link = [&](MaterialChannel channel) { return built.InputLink(out->id, static_cast<int>(channel)); };
        // 画像 3 枚 + 分割 1 つ + 出力。詰めた画像は 1 度だけ読む。
        check(built.nodes.size() == 5, "packed image is read once");
        check(link(MaterialChannel::Albedo) && link(MaterialChannel::Opacity) && link(MaterialChannel::Normal) && !link(MaterialChannel::Metalness), "only given maps are linked");
        check(link(MaterialChannel::AO)->fromPin == 0 && link(MaterialChannel::Roughness)->fromPin == 1 && link(MaterialChannel::Displacement)->fromPin == 2, "channels map to split pins");
        check(out->params[material::kMaterialParamNormalFormat].i == 1, "normal format");
        material::Graph copy = built;
        check(fileText(copy) == "../Imported/color.png", "image path is relative to the graph");

        source = {};
        source.color[0] = 0.25f;
        const fs::path first = io::CreateMaterialGraph(workspace, root / L"Materials", "wall", source);
        const fs::path second = io::CreateMaterialGraph(workspace, root / L"Materials", "wall", source);
        material::Graph plain;
        check(!first.empty() && !second.empty() && first != second, "existing graph is not overwritten");
        check(material::LoadGraph(first, plain, error) && plain.nodes.size() == 2 && plain.nodes[1].params[0].f[0] == 0.25f, "color becomes a node");
    }

    // --- エディタの履歴 ---
    {
        material::Graph edited;
        MaterialGraphHistory history;
        const auto set = [&](uint32_t seed, uint32_t editId) { history.Push(edited, editId); edited.seed = seed; };
        set(1, 7); set(2, 7); set(3, 7);  // 1 回のドラッグ
        check(history.UndoCount() == 1, "one drag is one step");
        history.EndEdit();
        set(4, 7);
        set(5, 0); set(6, 0);  // ボタンは押すたびに 1 段
        check(history.UndoCount() == 4, "separate edits are separate steps");
        edited.previewShape = 1;
        check(history.Undo(edited) && edited.seed == 5 && edited.previewShape == 1, "undo keeps the preview shape");
        check(history.Undo(edited) && history.Undo(edited) && edited.seed == 3, "undo before the second drag");
        check(history.Undo(edited) && edited.seed == 0 && !history.Undo(edited), "undo to the start");
        check(history.Redo(edited) && edited.seed == 3, "redo");
        set(9, 0);
        check(!history.CanRedo(), "a new edit drops redo");
        for (uint32_t i = 0; i < 300; ++i) set(i, 0);
        check(history.UndoCount() == MaterialGraphHistory::kMaxDepth, "depth is limited");
    }

    std::cout << "Material graph failures: " << failures << '\n';
    return failures ? 1 : 0;
}
