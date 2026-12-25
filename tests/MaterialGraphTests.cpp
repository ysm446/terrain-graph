// マテリアルグラフのモデル・保存形式・取り込み・参照を確かめる（評価は GPU が要るので含めない）。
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

    std::cout << "Material graph failures: " << failures << '\n';
    return failures ? 1 : 0;
}
