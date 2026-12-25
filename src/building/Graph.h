#pragma once

#include "ui/Localization.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// 建物グラフのモデル。UI も評価もここだけを見る（GPU の型を持ち込まない）。
//
// ピンを流れるのは画像ではなく「形状の集合」（building::Shape の並び）。ノードは
// 「入力の集合 + パラメータ + シード → 出力の集合」の純粋関数として実装する（Evaluator.cpp）。
// 入力ピンには複数のリンクを繋げられ、繋いだ集合を合わせたものが入力になる。
namespace tg::building {

enum class ParamType { Float, Int, Enum, Text };

// パラメータの値。Float: f / Int・Enum: i / Text: text。
struct ParamValue {
    float f = 0.0f;
    int i = 0;
    std::string text;

    bool operator==(const ParamValue&) const = default;
};

struct ParamDef {
    const char* name = "";   // JSON に保存される識別子なので変えない
    ui::LocalizedText label{"", ""};
    ParamType type = ParamType::Float;
    ParamValue defaultValue;
    float minValue = 0.0f;
    float maxValue = 1.0f;
    std::vector<ui::LocalizedText> enumLabels;
    ui::LocalizedText tooltip{"", ""};
};

struct PinDef {
    const char* name = "";  // JSON に保存される識別子なので変えない
    ui::LocalizedText label{"", ""};
};

// ノードを足すメニューの見出し。並びはこの順。
enum class NodeCategory { Lot, Curve, Surface, Shape, Part, Roof, Finish, Uv, Output, Count };
ui::LocalizedText CategoryLabel(NodeCategory category);

struct NodeDef {
    const char* type = "";  // 例: "shape.split"。JSON に保存される識別子なので変えない
    ui::LocalizedText label{"", ""};
    NodeCategory category = NodeCategory::Shape;
    std::vector<PinDef> inputs;
    std::vector<PinDef> outputs;
    std::vector<ParamDef> params;
    // 乱数を使うか。使うノードだけ UI にシード欄を出す。
    bool usesSeed = false;
    ui::LocalizedText tooltip{"", ""};

    int FindInput(std::string_view name) const;
    int FindOutput(std::string_view name) const;
    int FindParam(std::string_view name) const;
};

// 敷地の多角形の頂点。建物の座標の (x, z)。+Z が正面。
struct Point2 {
    float x = 0.0f;
    float z = 0.0f;
};

// 頂点の並びと文字列（"x,z x,z ..."）の変換。lot.polygon のパラメータ points の形式。
// 読めない項目は飛ばす。
std::vector<Point2> ParsePoints(std::string_view text);
std::string FormatPoints(const std::vector<Point2>& points);

const std::vector<NodeDef>& AllNodeDefs();
const NodeDef* FindNodeDef(std::string_view type);

// 建物の出力ノード。ここへ届いた形状がメッシュになる。
inline constexpr const char* kOutputNodeType = "out.building";

struct Node {
    uint64_t id = 0;
    const NodeDef* def = nullptr;  // レジストリの要素（プロセスの寿命の間ずっと有効）
    float pos[2] = {0.0f, 0.0f};
    std::vector<ParamValue> params;  // def->params と同じ並び
    int seedOffset = 0;
    // 表示だけのもの（評価には関わらない）。
    std::string name;    // 見出しに出す名前。空なら def->label
    uint64_t group = 0;  // 入っている枠の ID。無ければ 0

    bool operator==(const Node&) const = default;
};

struct Link {
    uint64_t id = 0;
    uint64_t fromNode = 0;
    int fromPin = 0;  // 出力ピンの番号
    uint64_t toNode = 0;
    int toPin = 0;    // 入力ピンの番号

    bool operator==(const Link&) const = default;
};

// ノードをまとめる名前付きの枠。表示だけで、評価には関わらない。どのノードが入っているかはノードが持ち、
// 枠の位置と大きさは中のノードから決まる（GraphLayout.h）。枠の中に枠は作らない。
struct NodeGroup {
    uint64_t id = 0;
    std::string name;
    bool collapsed = false;  // 畳んで、1 個の小さなノードとして表示する

    bool operator==(const NodeGroup&) const = default;
};

struct Graph {
    std::string name = "建物";
    uint32_t seed = 0;
    std::vector<Node> nodes;
    std::vector<Link> links;
    std::vector<NodeGroup> groups;
    uint64_t nextId = 1;  // ノードとリンクと枠で共有する

    bool operator==(const Graph&) const = default;

    Node* FindNode(uint64_t id);
    const Node* FindNode(uint64_t id) const;

    // 既定値のパラメータでノードを足す。無い type なら null。
    Node* AddNode(std::string_view type, float x, float y);
    // ノードと、それに繋がるリンクを消す。空になった枠も消す。
    void RemoveNode(uint64_t id);

    NodeGroup* FindGroup(uint64_t id);
    const NodeGroup* FindGroup(uint64_t id) const;
    // ノードを新しい枠に入れる。ほかの枠に入っていたものは、そこから移す。1 つも無ければ 0、あれば枠の ID。
    uint64_t AddGroup(std::string_view groupName, const std::vector<uint64_t>& members);
    // ノードを枠に入れる（group が 0 なら枠から出す）。空になった枠は消す。
    void SetNodeGroup(uint64_t node, uint64_t group);
    // 枠だけを消す。中のノードは残る。
    void RemoveGroup(uint64_t id);

    // リンクを張れるか。循環、同じノード同士、すでにある同じリンクは張れない。
    bool CanLink(uint64_t fromNode, int fromPin, uint64_t toNode, int toPin) const;
    // リンクを張る。張れなければ 0、張れたらリンクの ID。
    uint64_t AddLink(uint64_t fromNode, int fromPin, uint64_t toNode, int toPin);
    void RemoveLink(uint64_t id);

    // 上流が先になる順に並べた全ノードの ID。
    std::vector<uint64_t> EvaluationOrder() const;

    // 最初の出力ノード（無ければ null）。
    const Node* FindOutputNode() const;

    // 名前でパラメータを引く（ノードを組み立てるコード用）。無ければ null。
    static ParamValue* Param(Node& node, std::string_view name);
};

// 評価結果が変わりうる内容（ノード・リンク・パラメータ・シード）の指紋。
// 表示だけのもの（ノードの位置と名前、枠）は含めない。
uint64_t Hash(const Graph& graph);

// 出力ノードへ繋がるリンクを、node の出力ピン pin からの 1 本に付け替えた写しを返す（途中の段階を見るため）。
// 出力ノードが無ければ足す。node か pin が無い、または node が出力ノードなら、元のままの写しを返す。
Graph WithOutputFrom(const Graph& graph, uint64_t node, int pin);

// グラフが部品として直接置いているアセットの ID（重複なし、出てきた順）。
std::vector<std::string> ReferencedParts(const Graph& graph);

// 新しい建物の最初のグラフ（敷地 → 押し出し → 面に分ける → 階とスパンに割る → 窓 → 出力）。
Graph MakeDefaultGraph();

// マンション（板状の住棟）のグラフ。正面にバルコニー、裏に開放廊下、妻側に外階段、屋上に塔屋と高架水槽。
// マテリアルは wall / window / window_lit / door / concrete / roof を使う。
Graph MakeApartmentGraph();

// タワーマンションのグラフ。基壇（低層部）、四周にバルコニーを回した高層部、ヘリポートと航空障害灯のある頂部。
// マテリアルは wall / window / window_lit / glass_rail / concrete / roof / beacon を使う。
Graph MakeTowerApartmentGraph();

// 工場のグラフ。のこぎり屋根の建屋、事務所、サイロ・煙突・球形タンク・横置きタンクのあるヤード。
// マテリアルは siding / shutter / window / window_lit / roof / pipe / wall / tank / chimney / concrete を使う。
Graph MakeFactoryGraph();

}  // namespace tg::building
