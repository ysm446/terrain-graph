#include "building/GraphJson.h"

#include "ui/Localization.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <sstream>
#include <unordered_map>

namespace tg::building {
namespace {
using Json = nlohmann::ordered_json;
constexpr const char* kFormat = "terrain-graph.building-graph";
constexpr const char* kNodesFormat = "terrain-graph.building-nodes";  // コピーしたノード
constexpr const char* kCityGraphFormat = "city-graph-building";  // 移植元。ノードとパラメータは同じ

std::string StringOr(const Json& json, const char* key) {
    const auto it = json.find(key);
    return it != json.end() && it->is_string() ? it->get<std::string>() : std::string{};
}
uint64_t IdOr(const Json& json, const char* key) {
    const auto it = json.find(key);
    return it != json.end() && it->is_number_unsigned() ? it->get<uint64_t>() : 0;
}
bool ReadInt(const Json& json, int& out) {
    if (!json.is_number_integer()) return false;
    const auto value = json.get<int64_t>();
    if (value < std::numeric_limits<int>::min() || value > std::numeric_limits<int>::max()) return false;
    out = static_cast<int>(value);
    return true;
}
int IntOr(const Json& json, const char* key, int fallback) {
    const auto it = json.find(key);
    if (it != json.end()) ReadInt(*it, fallback);
    return fallback;
}

// 0.1f を 0.10000000149 と書かない。float へ戻したときに同じ値になる、いちばん短い桁にする。
double ShortNumber(float value) {
    char text[64] = {};
    std::to_chars(text, text + sizeof(text) - 1, value);
    return std::strtod(text, nullptr);
}

Json WriteParam(const ParamDef& def, const ParamValue& value) {
    switch (def.type) {
        case ParamType::Float: return ShortNumber(value.f);
        case ParamType::Text: return value.text;
        default: return value.i;
    }
}
bool ReadParam(const ParamDef& def, const Json& json, ParamValue& value) {
    switch (def.type) {
        case ParamType::Float:
            if (!json.is_number()) return false;
            value.f = json.get<float>();
            return std::isfinite(value.f);
        case ParamType::Text:
            if (!json.is_string()) return false;
            value.text = json.get<std::string>();
            return true;
        case ParamType::Enum:
            return ReadInt(json, value.i) && value.i >= 0 && value.i < static_cast<int>(def.enumLabels.size());
        default: return ReadInt(json, value.i);
    }
}

// ignoreUnknown: 知らないパラメータを読み飛ばす（移植元のファイル用）。
bool ReadNode(const Json& item, bool ignoreUnknown, Graph& graph, std::string& error) {
    const std::string type = item.is_object() ? StringOr(item, "type") : std::string{};
    const uint64_t id = item.is_object() ? IdOr(item, "id") : 0;
    const NodeDef* def = FindNodeDef(type);
    if (def == nullptr || id == 0 || graph.FindNode(id) != nullptr) {
        error = ui::Tr("建物グラフのノードを読めません: ", "Cannot read a building graph node: ") + type;
        return false;
    }
    Node node;
    node.id = id;
    node.def = def;
    if (const auto pos = item.find("pos"); pos != item.end() && pos->is_array() && pos->size() == 2 && (*pos)[0].is_number() && (*pos)[1].is_number()) {
        node.pos[0] = (*pos)[0].get<float>();
        node.pos[1] = (*pos)[1].get<float>();
    }
    node.seedOffset = IntOr(item, "seed", 0);
    node.name = StringOr(item, "name");
    node.group = IdOr(item, "group");
    for (const ParamDef& param : def->params) node.params.push_back(param.defaultValue);
    if (const auto params = item.find("params"); params != item.end() && params->is_object()) {
        for (const auto& [name, value] : params->items()) {
            const int index = def->FindParam(name);
            if (index < 0 && ignoreUnknown) continue;
            if (index < 0 || !ReadParam(def->params[static_cast<size_t>(index)], value, node.params[static_cast<size_t>(index)])) {
                error = ui::Tr("建物グラフの値を読めません: ", "Cannot read a building graph value: ") + type + "." + name;
                return false;
            }
        }
    }
    graph.nodes.push_back(std::move(node));
    return true;
}

bool ReadLink(const Json& item, Graph& graph, uint64_t& maxId) {
    if (!item.is_object()) return false;
    const auto from = item.find("from"), to = item.find("to");
    const auto isPin = [](const Json& pin) {
        return pin.is_array() && pin.size() == 2 && pin[0].is_number_unsigned() && pin[1].is_string();
    };
    if (from == item.end() || to == item.end() || !isPin(*from) || !isPin(*to)) return false;
    Link link;
    link.fromNode = (*from)[0].get<uint64_t>();
    link.toNode = (*to)[0].get<uint64_t>();
    const Node* source = graph.FindNode(link.fromNode);
    const Node* target = graph.FindNode(link.toNode);
    if (source == nullptr || target == nullptr) return false;
    link.fromPin = source->def->FindOutput((*from)[1].get<std::string>());
    link.toPin = target->def->FindInput((*to)[1].get<std::string>());
    if (link.fromPin < 0 || link.toPin < 0 || !graph.CanLink(link.fromNode, link.fromPin, link.toNode, link.toPin)) return false;
    link.id = IdOr(item, "id");
    if (link.id == 0) link.id = maxId + 1;
    maxId = std::max(maxId, link.id);
    graph.links.push_back(link);
    return true;
}

Json Write(const Graph& graph, const char* format) {
    Json document{{"format", format}, {"version", 1}, {"name", graph.name}, {"seed", graph.seed}, {"nextId", graph.nextId}};
    Json nodes = Json::array(), links = Json::array();
    for (const Node& node : graph.nodes) {
        Json item{{"id", node.id}, {"type", node.def->type}};
        if (!node.name.empty()) item["name"] = node.name;
        item["pos"] = {ShortNumber(node.pos[0]), ShortNumber(node.pos[1])};
        if (node.group != 0) item["group"] = node.group;
        if (node.def->usesSeed) item["seed"] = node.seedOffset;
        Json params = Json::object();
        for (size_t i = 0; i < node.params.size(); ++i) params[node.def->params[i].name] = WriteParam(node.def->params[i], node.params[i]);
        item["params"] = std::move(params);
        nodes.push_back(std::move(item));
    }
    for (const Link& link : graph.links) {
        const Node* from = graph.FindNode(link.fromNode);
        const Node* to = graph.FindNode(link.toNode);
        if (from == nullptr || to == nullptr) continue;
        Json item{{"id", link.id}};
        item["from"] = {link.fromNode, from->def->outputs[static_cast<size_t>(link.fromPin)].name};
        item["to"] = {link.toNode, to->def->inputs[static_cast<size_t>(link.toPin)].name};
        links.push_back(std::move(item));
    }
    document["nodes"] = std::move(nodes);
    document["links"] = std::move(links);
    if (!graph.groups.empty()) {
        Json groups = Json::array();
        for (const NodeGroup& group : graph.groups)
            groups.push_back(Json{{"id", group.id}, {"name", group.name}, {"collapsed", group.collapsed}});
        document["groups"] = std::move(groups);
    }
    return document;
}

// clipboard: コピーしたノードを読む。そうでなければグラフのファイル。
bool Read(const std::string& text, bool clipboard, Graph& graph, std::string& error) {
    const Json document = Json::parse(text, nullptr, false);
    const std::string format = document.is_object() ? StringOr(document, "format") : std::string{};
    const bool known = clipboard ? format == kNodesFormat : format == kFormat || format == kCityGraphFormat;
    if (!known || IntOr(document, "version", 1) != 1) {
        error = ui::Tr("建物グラフのファイルではありません", "Not a building graph file");
        return false;
    }
    const auto nodes = document.find("nodes"), links = document.find("links");
    if (nodes == document.end() || !nodes->is_array()) {
        error = ui::Tr("建物グラフにノードがありません", "The building graph has no nodes");
        return false;
    }
    Graph result;
    result.name = StringOr(document, "name");
    result.seed = static_cast<uint32_t>(IdOr(document, "seed"));
    uint64_t maxId = 0;
    for (const Json& item : *nodes) {
        if (!ReadNode(item, format == kCityGraphFormat, result, error)) return false;
        maxId = std::max(maxId, result.nodes.back().id);
    }
    if (links != document.end()) {
        bool valid = links->is_array();
        if (valid)
            for (const Json& item : *links) valid = valid && ReadLink(item, result, maxId);
        if (!valid) {
            error = ui::Tr("建物グラフのリンクが不正です", "The building graph has an invalid link");
            return false;
        }
    }
    // 枠は表示だけのものなので、壊れていても読む。中にノードの無い枠は捨て、知らない枠を指すノードは枠の外に出す。
    if (const auto groups = document.find("groups"); groups != document.end() && groups->is_array()) {
        for (const Json& item : *groups) {
            if (!item.is_object()) continue;
            NodeGroup group;
            group.id = IdOr(item, "id");
            group.name = StringOr(item, "name");
            if (const auto flag = item.find("collapsed"); flag != item.end() && flag->is_boolean()) group.collapsed = flag->get<bool>();
            const bool used = std::any_of(result.nodes.begin(), result.nodes.end(), [&](const Node& node) { return node.group == group.id; });
            if (group.id == 0 || !used || result.FindNode(group.id) != nullptr || result.FindGroup(group.id) != nullptr) continue;
            maxId = std::max(maxId, group.id);
            result.groups.push_back(std::move(group));
        }
    }
    for (Node& node : result.nodes)
        if (node.group != 0 && result.FindGroup(node.group) == nullptr) node.group = 0;
    result.nextId = std::max(IdOr(document, "nextId"), maxId + 1);
    graph = std::move(result);
    error.clear();
    return true;
}
}  // namespace

std::string NodesToJson(const Graph& graph, const std::vector<uint64_t>& nodes) {
    Graph selected;
    const auto included = [&](uint64_t id) { return std::find(nodes.begin(), nodes.end(), id) != nodes.end(); };
    for (const Node& node : graph.nodes) {
        if (!included(node.id)) continue;
        selected.nodes.push_back(node);
        selected.nodes.back().group = 0;
    }
    for (const Link& link : graph.links)
        if (included(link.fromNode) && included(link.toNode)) selected.links.push_back(link);
    return Write(selected, kNodesFormat).dump();
}

std::vector<uint64_t> PasteNodes(Graph& graph, const std::string& text, float dx, float dy) {
    std::vector<uint64_t> added;
    Graph source;
    std::string error;
    if (!Read(text, true, source, error)) return added;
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

std::string ToJson(const Graph& graph) { return Write(graph, kFormat).dump(2) + "\n"; }
bool FromJson(const std::string& text, Graph& graph, std::string& error) { return Read(text, false, graph, error); }

bool LoadGraph(const std::filesystem::path& path, Graph& graph, std::string& error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) {
        error = ui::Tr("建物グラフを開けません", "Cannot open the building graph");
        return false;
    }
    std::ostringstream text;
    text << stream.rdbuf();
    return FromJson(text.str(), graph, error);
}

bool SaveGraph(const std::filesystem::path& path, const Graph& graph) {
    // 書きかけのファイルを残さないよう、別名に書いてから置き換える。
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
    std::filesystem::remove(temporary, ec);
    return false;
}

}  // namespace tg::building
