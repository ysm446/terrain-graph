#include "vegetation/Graph.h"

#include <algorithm>

namespace tg::vegetation {

int ParamCount(ParamType type) {
    switch (type) {
        case ParamType::Range:
        case ParamType::IntRange: return 2;
        case ParamType::LodFloat:
        case ParamType::LodInt: return kMaxLods;
        default: return 1;
    }
}

int NodeDef::FindParam(std::string_view name) const {
    for (size_t i = 0; i < params.size(); ++i)
        if (name == params[i].name) return static_cast<int>(i);
    return -1;
}

const std::vector<NodeDef>& AllNodeDefs() {
    using enum ParamType;
    static const std::vector<NodeDef> defs = {
        {"stem.trunk", "幹", {}, {{"Out", PinType::Stems}},
         {{"height", "高さ (m)", Range, {16.0f, 24.0f}, 0.05f, 60.0f, {}},
          {"radius", "根元の半径（高さの割合）", Range, {0.012f, 0.014f}, 0.0005f, 0.1f, {}},
          {"taper", "先細り", Float, {0.95f}, 0.0f, 1.0f, {}},
          {"radiusMin", "先の半径 (m)", Float, {0.01f}, 0.0005f, 0.5f, {}},
          {"lean", "傾き (°)", Range, {0.0f, 2.0f}, 0.0f, 80.0f, {}},
          {"wander", "うねり", Float, {0.03f}, 0.0f, 4.0f, {}},
          {"step", "節の間隔 (m)", Float, {0.3f}, 0.02f, 5.0f, {}},
          {"sink", "地面に埋める深さ (m)", Float, {0.1f}, 0.0f, 2.0f, {}}}},
        {"stem.branch", "枝", {{"In", PinType::Stems}}, {{"Out", PinType::Stems}},
         {{"arrangement", "並び方", Enum, {0.0f}, 0.0f, 1.0f, {"whorl", "alternate"}},
          {"count", "1 段の本数（輪生）", IntRange, {4.0f, 6.0f}, 1.0f, 32.0f, {}},
          {"start", "付き始め", Range, {0.08f, 0.18f}, 0.0f, 1.0f, {}},
          {"end", "付き終わり", Float, {0.97f}, 0.0f, 1.0f, {}},
          {"spacing", "間隔 (m)", Range, {0.40f, 0.65f}, 0.02f, 10.0f, {}},
          {"spacingTip", "先の間隔の倍率", Float, {0.6f}, 0.05f, 4.0f, {}},
          {"lengthUnit", "長さの単位", Enum, {0.0f}, 0.0f, 1.0f, {"parent", "meter"}},
          {"length", "長さ", Range, {0.12f, 0.15f}, 0.0f, 20.0f, {}},
          {"lengthJitter", "長さのばらつき", Float, {0.13f}, 0.0f, 1.0f, {}},
          {"lengthBase", "付き始めの長さの倍率", Float, {0.85f}, 0.0f, 4.0f, {}},
          {"lengthBaseRange", "付き始めの範囲", Float, {0.2f}, 0.0f, 1.0f, {}},
          {"lengthTip", "先の長さの倍率", Float, {0.0f}, 0.0f, 4.0f, {}},
          {"lengthMin", "長さの下駄 (m)", Float, {0.15f}, 0.0f, 5.0f, {}},
          {"shortParent", "短い親で縮める長さ (m)", Float, {0.0f}, 0.0f, 20.0f, {}},
          {"yaw", "左右の開き（互生、°）", Range, {45.0f, 70.0f}, 0.0f, 180.0f, {}},
          {"yawJitter", "向きのばらつき（輪生、°）", Float, {17.0f}, 0.0f, 180.0f, {}},
          {"pitchFrom", "上下の角度の基準", Enum, {0.0f}, 0.0f, 1.0f, {"horizon", "parent"}},
          {"pitch", "上下の角度（樹冠の下、°）", Float, {-22.0f}, -90.0f, 90.0f, {}},
          {"pitchTip", "上下の角度（樹冠の上、°）", Float, {20.0f}, -90.0f, 90.0f, {}},
          {"pitchJitter", "上下の角度のばらつき（°）", Float, {5.0f}, 0.0f, 90.0f, {}},
          {"curl", "先の反り（°）", Range, {25.0f, 45.0f}, -180.0f, 180.0f, {}},
          {"curlTip", "樹冠の上の反りの倍率", Float, {0.5f}, 0.0f, 4.0f, {}},
          {"wander", "うねり", Float, {0.3f}, 0.0f, 10.0f, {}},
          {"step", "節の間隔 (m)", Float, {0.3f}, 0.02f, 5.0f, {}},
          {"ground", "地面からの最低の高さ (m)", Float, {0.3f}, 0.0f, 10.0f, {}},
          {"radius", "太さ（親の割合）", Float, {0.32f}, 0.01f, 1.0f, {}},
          {"radiusTip", "樹冠の上の太さの倍率", Float, {0.6f}, 0.0f, 4.0f, {}},
          {"radiusMin", "太さの下限 (m)", Float, {0.012f}, 0.0005f, 0.5f, {}},
          {"taper", "先細り", Float, {0.8f}, 0.0f, 1.0f, {}}}},
        {"mesh.tube", "筒", {{"In", PinType::Stems}}, {{"Out", PinType::Mesh}},
         {{"sides", "角数（0 で作らない）", LodInt, {10.0f, 7.0f, 5.0f}, 0.0f, 32.0f, {}},
          {"stride", "節の間引き", LodInt, {1.0f, 2.0f, 4.0f}, 1.0f, 64.0f, {}},
          {"barkTile", "樹皮の繰り返し (m)", Float, {1.2f}, 0.01f, 20.0f, {}}}},
        {"leaf.cards", "葉カード", {{"In", PinType::Stems}}, {{"Out", PinType::Cards}},
         {{"length", "長さ (m)", Float, {0.40f}, 0.01f, 5.0f, {}},
          {"width", "幅 (m)", Float, {0.20f}, 0.01f, 5.0f, {}},
          {"size", "大きさのばらつき", Range, {0.85f, 1.1f}, 0.05f, 4.0f, {}},
          {"sizeTip", "樹冠の上の大きさ", Float, {0.55f}, 0.05f, 4.0f, {}},
          {"sizeTipStart", "小さくし始める高さ", Float, {0.375f}, 0.0f, 0.99f, {}},
          {"start", "付き始め", Float, {0.2f}, 0.0f, 1.0f, {}},
          {"spacing", "間隔 (m)", Float, {0.152f}, 0.01f, 5.0f, {}},
          {"forward", "枝の先への傾き", Float, {0.55f}, -2.0f, 2.0f, {}},
          {"side", "横への開き", Range, {0.5f, 0.9f}, 0.0f, 2.0f, {}},
          {"lift", "上への傾き", Range, {-0.35f, 0.0f}, -2.0f, 2.0f, {}},
          {"cross", "重ねるカードの角度 (°)", Range, {55.0f, 80.0f}, 0.0f, 90.0f, {}},
          {"tipCards", "枝先の房", Int, {2.0f}, 0.0f, 16.0f, {}},
          {"tipSpread", "枝先の房の開き", Float, {0.4f}, 0.0f, 2.0f, {}},
          {"lodCards", "房のカードの枚数（0 で作らない）", LodInt, {2.0f, 2.0f, 1.0f}, 0.0f, 6.0f, {}},
          {"lodSpacing", "間隔の倍率", LodFloat, {1.0f, 2.4f, 3.0f}, 0.1f, 32.0f, {}},
          {"lodScale", "大きさの倍率", LodFloat, {1.0f, 1.5f, 2.2f}, 0.1f, 16.0f, {}}}},
        {"leaf.crown_normals", "樹冠の法線", {{"In", PinType::Cards}}, {{"Out", PinType::Cards}},
         {{"radius", "房の膨らみ", Float, {1.8f}, 0.1f, 8.0f, {}},
          {"smooth", "ならし (m)", Float, {0.15f}, 0.0f, 3.0f, {}},
          {"weight", "寄せる割合", Float, {0.75f}, 0.0f, 1.0f, {}},
          {"upBias", "上へ足す量", Float, {0.3f}, 0.0f, 2.0f, {}},
          {"cell", "格子 (m)", Float, {0.14f}, 0.02f, 2.0f, {}}}},
        {"mesh.core", "芯", {{"In", PinType::Cards}}, {{"Out", PinType::Mesh}},
         {{"radius", "房の膨らみ", Float, {1.6f}, 0.1f, 8.0f, {}},
          {"smooth", "ならし (m)", Float, {0.1f}, 0.0f, 3.0f, {}},
          {"inset", "内側へ縮める (m)", LodFloat, {0.35f, 0.3f, 0.25f}, 0.0f, 5.0f, {}},
          {"cell", "格子 (m)", Float, {0.12f}, 0.02f, 2.0f, {}},
          {"triangles", "三角形の上限", LodInt, {2400.0f, 1100.0f, 500.0f}, 0.0f, 20000.0f, {}}}},
        {kOutputNodeType, "モデルの出力", {{"Mesh", PinType::Mesh}, {"Leaves", PinType::Cards}}, {},
         {{"lods", "LOD の段数", Int, {3.0f}, 1.0f, float(kMaxLods), {}}}},
    };
    return defs;
}

const NodeDef* FindNodeDef(std::string_view type) {
    for (const NodeDef& def : AllNodeDefs())
        if (type == def.type) return &def;
    return nullptr;
}

Node& Node::Set(std::string_view name, float a, float b, float c) {
    if (const int i = def->FindParam(name); i >= 0) params[static_cast<size_t>(i)] = {a, b, c};
    return *this;
}

const Node* Graph::FindNode(uint64_t id) const {
    const auto it = std::find_if(nodes.begin(), nodes.end(), [&](const Node& node) { return node.id == id; });
    return it == nodes.end() ? nullptr : &*it;
}
Node* Graph::FindNode(uint64_t id) { return const_cast<Node*>(std::as_const(*this).FindNode(id)); }

Node* Graph::AddNode(std::string_view type, float x, float y) {
    const NodeDef* def = FindNodeDef(type);
    if (def == nullptr) return nullptr;
    Node node;
    node.id = nextId++;
    node.def = def;
    node.pos[0] = x;
    node.pos[1] = y;
    for (const ParamDef& param : def->params) node.params.push_back(param.defaultValue);
    nodes.push_back(std::move(node));
    return &nodes.back();
}

bool Graph::DependsOn(uint64_t node, uint64_t upstream) const {
    std::vector<uint64_t> pending{node}, visited;
    while (!pending.empty()) {
        const uint64_t current = pending.back();
        pending.pop_back();
        if (current == upstream) return true;
        if (std::find(visited.begin(), visited.end(), current) != visited.end()) continue;
        visited.push_back(current);
        for (const Link& link : links)
            if (link.toNode == current) pending.push_back(link.fromNode);
    }
    return false;
}

uint64_t Graph::AddLink(uint64_t fromNode, int fromPin, uint64_t toNode, int toPin) {
    const Node* from = FindNode(fromNode);
    const Node* to = FindNode(toNode);
    if (from == nullptr || to == nullptr || fromPin < 0 || toPin < 0 ||
        fromPin >= static_cast<int>(from->def->outputs.size()) || toPin >= static_cast<int>(to->def->inputs.size()) ||
        from->def->outputs[static_cast<size_t>(fromPin)].type != to->def->inputs[static_cast<size_t>(toPin)].type ||
        DependsOn(fromNode, toNode))
        return 0;
    for (const Link& link : links)
        if (link.fromNode == fromNode && link.fromPin == fromPin && link.toNode == toNode && link.toPin == toPin) return 0;
    links.push_back({nextId++, fromNode, fromPin, toNode, toPin});
    return links.back().id;
}

Graph MakeDefaultGraph() {
    // ドイツトウヒ。寸法の根拠は docs/design/vegetation-assets.md と tools/blender/make_fichte.py。
    Graph graph;
    graph.name = "Fichte";
    const auto add = [&](const char* type, float column, float row) {
        return graph.AddNode(type, column * 280.0f, row * 200.0f)->id;
    };
    const uint64_t trunk = add("stem.trunk", 0, 0);
    const uint64_t branch = add("stem.branch", 1, 1);
    const uint64_t twig = add("stem.branch", 2, 2);
    const uint64_t trunkTube = add("mesh.tube", 3, 0);
    const uint64_t branchTube = add("mesh.tube", 3, 1);
    const uint64_t twigTube = add("mesh.tube", 3, 2);
    const uint64_t apexCards = add("leaf.cards", 3, 3);
    const uint64_t branchCards = add("leaf.cards", 3, 4);
    const uint64_t twigCards = add("leaf.cards", 3, 5);
    const uint64_t normals = add("leaf.crown_normals", 4, 3);
    const uint64_t core = add("mesh.core", 4, 4);
    const uint64_t output = add(kOutputNodeType, 5, 1);

    graph.FindNode(twig)->Set("arrangement", 1).Set("start", 0.15f, 0.2f).Set("end", 0.95f).Set("spacing", 0.18f, 0.30f)
        .Set("spacingTip", 1).Set("lengthUnit", 1).Set("length", 0.35f, 0.8f).Set("lengthJitter", 0).Set("lengthBase", 1)
        .Set("lengthTip", 0.5f).Set("lengthMin", 0).Set("shortParent", 1.5f).Set("pitchFrom", 1).Set("pitch", -25)
        .Set("pitchTip", -10).Set("pitchJitter", 10).Set("curl", -12, -12).Set("curlTip", 1).Set("step", 0.2f)
        .Set("radius", 0.5f).Set("radiusTip", 1).Set("radiusMin", 0.003f).Set("taper", 0.7f);
    graph.FindNode(branchTube)->Set("sides", 5, 3, 0).Set("barkTile", 0.5f);
    graph.FindNode(twigTube)->Set("sides", 3, 0, 0).Set("barkTile", 0.5f);
    // 先端の芽。輪生枝の届かない、幹の先だけに付ける。
    graph.FindNode(apexCards)->Set("start", 0.94f).Set("spacing", 0.1f).Set("lodSpacing", 1, 1.5f, 2).Set("forward", 0.9f).Set("tipCards", 3).Set("tipSpread", 0.2f).Set("size", 0.9f, 1.1f)
        .Set("lodCards", 1, 1, 1);
    graph.FindNode(branchCards)->Set("lodSpacing", 1, 2.4f, 2);
    // LOD2 は小枝の先の房だけを残す（間隔を小枝より長くする）。
    graph.FindNode(twigCards)->Set("start", 0.1f).Set("tipCards", 1).Set("lodCards", 2, 2, 1).Set("lodSpacing", 1, 2.4f, 20).Set("lodScale", 1, 1.5f, 1.8f);

    graph.AddLink(trunk, 0, branch, 0);
    graph.AddLink(branch, 0, twig, 0);
    graph.AddLink(trunk, 0, trunkTube, 0);
    graph.AddLink(branch, 0, branchTube, 0);
    graph.AddLink(twig, 0, twigTube, 0);
    graph.AddLink(trunk, 0, apexCards, 0);
    graph.AddLink(branch, 0, branchCards, 0);
    graph.AddLink(twig, 0, twigCards, 0);
    for (const uint64_t cards : {apexCards, branchCards, twigCards}) {
        graph.AddLink(cards, 0, normals, 0);
        graph.AddLink(cards, 0, core, 0);
    }
    for (const uint64_t tube : {trunkTube, branchTube, twigTube, core}) graph.AddLink(tube, 0, output, 0);
    graph.AddLink(normals, 0, output, 1);
    return graph;
}

}  // namespace tg::vegetation
