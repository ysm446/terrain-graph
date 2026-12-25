#include "vegetation/Graph.h"

#include "ui/Localization.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

// 植生グラフのファイル（.tgvegetation）。形式は docs/design/vegetation-graph.md。
namespace tg::vegetation {
namespace {
using Json = nlohmann::ordered_json;
constexpr const char* kFormat = "terrain-graph.vegetation-graph";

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
}  // namespace

std::string ToJson(const Graph& graph) {
    Json document{{"format", kFormat}, {"version", 1}, {"name", graph.name}, {"seed", graph.seed}, {"variants", graph.variants}};
    Json nodes = Json::array(), links = Json::array();
    for (const Node& node : graph.nodes) {
        Json params = Json::object();
        for (size_t i = 0; i < node.params.size(); ++i)
            params[node.def->params[i].name] = WriteParam(node.def->params[i], node.params[i]);
        nodes.push_back({{"id", node.id}, {"type", node.def->type}, {"pos", {node.pos[0], node.pos[1]}},
                         {"seedOffset", node.seedOffset}, {"params", std::move(params)}});
    }
    for (const Link& link : graph.links) {
        const Node* from = graph.FindNode(link.fromNode);
        const Node* to = graph.FindNode(link.toNode);
        if (from == nullptr || to == nullptr) continue;
        links.push_back({{"from", link.fromNode}, {"fromPin", from->def->outputs[static_cast<size_t>(link.fromPin)].name},
                         {"to", link.toNode}, {"toPin", to->def->inputs[static_cast<size_t>(link.toPin)].name}});
    }
    document["nodes"] = std::move(nodes);
    document["links"] = std::move(links);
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
    graph = std::move(result);
    error.clear();
    return true;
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

}  // namespace tg::vegetation
