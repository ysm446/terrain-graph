#include "vegetation/Graph.h"

#include "ui/Localization.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <unordered_map>

// 植生グラフのファイル（.tgvegetation）。形式は docs/design/vegetation-graph.md。
namespace tg::vegetation {
namespace {
using Json = nlohmann::ordered_json;
constexpr const char* kFormat = "terrain-graph.vegetation-graph";
constexpr const char* kNodesFormat = "terrain-graph.vegetation-nodes";  // クリップボード

std::string StringOr(const Json& json, const char* key) {
    const auto it = json.find(key);
    return it != json.end() && it->is_string() ? it->get<std::string>() : std::string{};
}
uint64_t IdOr(const Json& json, const char* key) {
    const auto it = json.find(key);
    return it != json.end() && it->is_number_unsigned() ? it->get<uint64_t>() : 0;
}
int IntOr(const Json& json, const char* key, int fallback) {
    const auto it = json.find(key);
    return it != json.end() && it->is_number_integer() ? it->get<int>() : fallback;
}
bool IsInteger(ParamType type) {
    return type == ParamType::Int || type == ParamType::IntRange || type == ParamType::LodInt;
}

Json WriteParam(const ParamDef& def, const ParamValue& value) {
    if (def.type == ParamType::Enum) return def.enumItems[static_cast<size_t>(value[0])];
    // 0.1f を 0.10000000149 と書かないよう、float で往復できる桁に丸める。
    const auto number = [&](float v) -> Json {
        if (IsInteger(def.type)) return static_cast<int>(std::lround(v));
        std::ostringstream text;
        text.precision(7);
        text << v;
        return std::strtod(text.str().c_str(), nullptr);
    };
    const int count = ParamCount(def.type);
    if (count == 1) return number(value[0]);
    Json array = Json::array();
    for (int i = 0; i < count; ++i) array.push_back(number(value[static_cast<size_t>(i)]));
    return array;
}

bool ReadParam(const ParamDef& def, const Json& json, ParamValue& value) {
    if (def.type == ParamType::Enum) {
        if (!json.is_string()) return false;
        const auto text = json.get<std::string>();
        for (size_t i = 0; i < def.enumItems.size(); ++i)
            if (text == def.enumItems[i]) {
                value[0] = static_cast<float>(i);
                return true;
            }
        return false;
    }
    const auto read = [&](const Json& item, float& out) {
        if (!item.is_number()) return false;
        const float number = item.get<float>();
        if (!std::isfinite(number)) return false;
        out = std::clamp(IsInteger(def.type) ? std::round(number) : number, def.minValue, def.maxValue);
        return true;
    };
    const int count = ParamCount(def.type);
    if (count == 1) return read(json, value[0]);
    if (!json.is_array() || static_cast<int>(json.size()) != count) return false;
    for (int i = 0; i < count; ++i)
        if (!read(json[static_cast<size_t>(i)], value[static_cast<size_t>(i)])) return false;
    return true;
}

int FindPin(const std::vector<PinDef>& pins, const std::string& name) {
    for (size_t i = 0; i < pins.size(); ++i)
        if (name == pins[i].name) return static_cast<int>(i);
    return -1;
}
// ノードと、両端が揃っているリンクを document へ書く。
void WriteNodes(const Graph& graph, const std::vector<const Node*>& selected, Json& document) {
    const auto find = [&](uint64_t id) -> const Node* {
        const auto it = std::find_if(selected.begin(), selected.end(), [&](const Node* node) { return node->id == id; });
        return it == selected.end() ? nullptr : *it;
    };
    Json nodes = Json::array(), links = Json::array();
    for (const Node* item : selected) {
        const Node& node = *item;
        Json params = Json::object();
        for (size_t i = 0; i < node.params.size(); ++i)
            params[node.def->params[i].name] = WriteParam(node.def->params[i], node.params[i]);
        Json entry{{"id", node.id}, {"type", node.def->type}};
        if (!node.name.empty()) entry["name"] = node.name;
        entry["pos"] = {node.pos[0], node.pos[1]};
        entry["seedOffset"] = node.seedOffset;
        entry["params"] = std::move(params);
        nodes.push_back(std::move(entry));
    }
    for (const Link& link : graph.links) {
        const Node* from = find(link.fromNode);
        const Node* to = find(link.toNode);
        if (from == nullptr || to == nullptr) continue;
        links.push_back({{"from", link.fromNode}, {"fromPin", from->def->outputs[static_cast<size_t>(link.fromPin)].name},
                         {"to", link.toNode}, {"toPin", to->def->inputs[static_cast<size_t>(link.toPin)].name}});
    }
    document["nodes"] = std::move(nodes);
    document["links"] = std::move(links);
}

bool ReadNodes(const Json& document, Graph& result, std::string& error) {
    const auto nodes = document.find("nodes"), links = document.find("links");
    if (nodes == document.end() || !nodes->is_array() || links == document.end() || !links->is_array()) {
        error = ui::Tr("植生グラフにノードがありません", "The vegetation graph has no nodes");
        return false;
    }
    for (const Json& entry : *nodes) {
        const std::string type = entry.is_object() ? StringOr(entry, "type") : std::string{};
        const uint64_t id = entry.is_object() ? IdOr(entry, "id") : 0;
        if (id == 0 || result.FindNode(id) != nullptr || FindNodeDef(type) == nullptr) {
            error = ui::Tr("植生グラフのノードを読めません: ", "Cannot read a vegetation graph node: ") + type;
            return false;
        }
        const auto pos = entry.find("pos");
        const bool hasPos = pos != entry.end() && pos->is_array() && pos->size() == 2 && (*pos)[0].is_number() && (*pos)[1].is_number();
        Node* node = result.AddNode(type, hasPos ? (*pos)[0].get<float>() : 0.0f, hasPos ? (*pos)[1].get<float>() : 0.0f);
        node->id = id;
        node->name = StringOr(entry, "name");
        node->seedOffset = IntOr(entry, "seedOffset", 0);
        result.nextId = std::max(result.nextId, id + 1);
        const auto params = entry.find("params");
        if (params == entry.end() || !params->is_object()) continue;
        for (const auto& [name, value] : params->items()) {
            const int index = node->def->FindParam(name);
            if (index < 0 || !ReadParam(node->def->params[static_cast<size_t>(index)], value, node->params[static_cast<size_t>(index)])) {
                error = ui::Tr("植生グラフの値を読めません: ", "Cannot read a vegetation graph value: ") + type + "." + name;
                return false;
            }
        }
    }
    for (const Json& entry : *links) {
        const uint64_t from = entry.is_object() ? IdOr(entry, "from") : 0, to = entry.is_object() ? IdOr(entry, "to") : 0;
        const Node* a = result.FindNode(from);
        const Node* b = result.FindNode(to);
        if (a == nullptr || b == nullptr ||
            result.AddLink(from, FindPin(a->def->outputs, StringOr(entry, "fromPin")), to, FindPin(b->def->inputs, StringOr(entry, "toPin"))) == 0) {
            error = ui::Tr("植生グラフのリンクが不正です", "The vegetation graph has an invalid link");
            return false;
        }
    }
    return true;
}
}  // namespace

std::string ToJson(const Graph& graph) {
    Json document{{"format", kFormat}, {"version", 1}, {"name", graph.name}, {"seed", graph.seed}, {"variants", graph.variants}};
    std::vector<const Node*> nodes;
    for (const Node& node : graph.nodes) nodes.push_back(&node);
    WriteNodes(graph, nodes, document);
    return document.dump(2) + "\n";
}

bool FromJson(const std::string& text, Graph& graph, std::string& error) {
    const Json document = Json::parse(text, nullptr, false);
    if (!document.is_object() || StringOr(document, "format") != kFormat || IntOr(document, "version", 0) != 1) {
        error = ui::Tr("植生グラフのファイルではありません", "Not a vegetation graph file");
        return false;
    }
    Graph result;
    result.name = StringOr(document, "name");
    result.seed = static_cast<uint32_t>(std::max(IntOr(document, "seed", 1), 0));
    result.variants = std::clamp(IntOr(document, "variants", 3), 1, kMaxVariants);
    if (!ReadNodes(document, result, error)) return false;
    graph = std::move(result);
    error.clear();
    return true;
}

std::string NodesToJson(const Graph& graph, const std::vector<uint64_t>& nodes) {
    Json document{{"format", kNodesFormat}};
    std::vector<const Node*> selected;
    for (const uint64_t id : nodes)
        if (const Node* node = graph.FindNode(id)) selected.push_back(node);
    WriteNodes(graph, selected, document);
    return document.dump();
}

std::vector<uint64_t> PasteNodes(Graph& graph, const std::string& text, float dx, float dy) {
    std::vector<uint64_t> added;
    const Json document = Json::parse(text, nullptr, false);
    Graph source;
    std::string error;
    if (!document.is_object() || StringOr(document, "format") != kNodesFormat || !ReadNodes(document, source, error)) return added;
    std::unordered_map<uint64_t, uint64_t> remap;
    for (Node& node : source.nodes) {
        const uint64_t id = graph.nextId++;
        remap[node.id] = id;
        node.id = id;
        node.pos[0] += dx;
        node.pos[1] += dy;
        added.push_back(id);
        graph.nodes.push_back(std::move(node));
    }
    for (const Link& link : source.links) graph.AddLink(remap[link.fromNode], link.fromPin, remap[link.toNode], link.toPin);
    return added;
}

bool LoadGraph(const std::filesystem::path& path, Graph& graph, std::string& error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = ui::Tr("植生グラフを開けません", "Cannot open the vegetation graph");
        return false;
    }
    std::ostringstream text;
    text << stream.rdbuf();
    return FromJson(text.str(), graph, error);
}

bool SaveGraph(const std::filesystem::path& path, const Graph& graph) {
    std::filesystem::path temporary = path;
    temporary += L".tmp";
    std::error_code ec;
    {
        std::ofstream stream(temporary, std::ios::binary);
        stream << ToJson(graph);
        stream.close();
        if (!stream) {
            std::filesystem::remove(temporary, ec);
            return false;
        }
    }
    std::filesystem::rename(temporary, path, ec);
    if (!ec) return true;
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    return false;
}

}  // namespace tg::vegetation
