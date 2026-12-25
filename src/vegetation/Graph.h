#pragma once

#include "ui/Localization.h"

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// 植生グラフのモデル。UI も GPU も知らない。仕様は docs/design/vegetation-graph.md。
namespace tg::vegetation {

inline constexpr const wchar_t* kGraphFileExtension = L".tgvegetation";
// メッシュの LOD の段数の上限（配置で使える 4 段のうち、最後はインポスター）。
inline constexpr int kMaxLods = 3;
inline constexpr int kMaxVariants = 16;

enum class PinType { Stems, Cards, Mesh };

// Range は最小と最大（株・枝ごとにその間から引く）。Lod〜 は LOD0〜2 の値。
enum class ParamType { Float, Int, Enum, Range, IntRange, LodFloat, LodInt };
int ParamCount(ParamType type);  // 使う値の数（1〜3）

using ParamValue = std::array<float, 3>;  // Int と Enum も float で持つ

struct ParamDef {
    const char* name = "";   // ファイルに保存する識別子なので変えない
    ui::LocalizedText label{"", ""};
    ParamType type = ParamType::Float;
    ParamValue defaultValue{};
    float minValue = 0.0f;
    float maxValue = 1.0f;
    ui::LocalizedText tooltip{"", ""};
    ui::LocalizedText group{"", ""};     // 空でなければ、ここから別の見出しにまとめる
    std::vector<const char*> enumItems;  // ファイルにはこの文字列で書く
    std::vector<ui::LocalizedText> enumLabels;
};

struct PinDef {
    const char* name = "";
    PinType type = PinType::Stems;
};

enum class NodeCategory { Stem, Leaf, Mesh, Output, Count };
ui::LocalizedText CategoryLabel(NodeCategory category);

struct NodeDef {
    const char* type = "";
    NodeCategory category = NodeCategory::Stem;
    ui::LocalizedText label{"", ""};
    ui::LocalizedText tooltip{"", ""};
    std::vector<PinDef> inputs;  // どの入力にも何本でも繋げる（届いたものを合わせる）
    std::vector<PinDef> outputs;
    std::vector<ParamDef> params;

    int FindParam(std::string_view name) const;
};

const std::vector<NodeDef>& AllNodeDefs();
const NodeDef* FindNodeDef(std::string_view type);

inline constexpr const char* kOutputNodeType = "out.model";

struct Node {
    uint64_t id = 0;
    const NodeDef* def = nullptr;
    std::string name;  // 見出しに出す名前。空なら種類の名前
    float pos[2] = {0.0f, 0.0f};
    int seedOffset = 0;
    std::vector<ParamValue> params;  // def->params と同じ並び

    bool operator==(const Node&) const = default;
    // 名前の間違いは無視する（既定のグラフを組むための補助）。
    Node& Set(std::string_view param, float a, float b = 0.0f, float c = 0.0f);
};

struct Link {
    uint64_t id = 0;
    uint64_t fromNode = 0;
    int fromPin = 0;
    uint64_t toNode = 0;
    int toPin = 0;

    bool operator==(const Link&) const = default;
};

struct Graph {
    std::string name = "untitled";
    uint32_t seed = 1;
    int variants = 3;  // 形違いの株の数。モデルを作るときに、この数だけ .tgmodel を作る
    std::vector<Node> nodes;
    std::vector<Link> links;
    uint64_t nextId = 1;

    bool operator==(const Graph&) const = default;

    Node* FindNode(uint64_t id);
    const Node* FindNode(uint64_t id) const;
    // 未知の種類なら null。戻り値は次に足すまで有効。
    Node* AddNode(std::string_view type, float x, float y);
    // 型が違う、同じ組が既にある、循環する場合は偽。
    bool CanLink(uint64_t fromNode, int fromPin, uint64_t toNode, int toPin) const;
    // 張れない場合は 0。
    uint64_t AddLink(uint64_t fromNode, int fromPin, uint64_t toNode, int toPin);
    void RemoveNode(uint64_t id);  // 繋がっているリンクも消す
    void RemoveLink(uint64_t id);
    bool DependsOn(uint64_t node, uint64_t upstream) const;
};

// 新しいグラフの最初の中身（ドイツトウヒ）。
Graph MakeDefaultGraph();

std::string ToJson(const Graph& graph);
// 知らないノードや壊れたリンクがあれば失敗にする（欠けた形を黙って作らない）。
bool FromJson(const std::string& text, Graph& graph, std::string& error);
bool LoadGraph(const std::filesystem::path& path, Graph& graph, std::string& error);
// 書き終えてから置き換える（途中で失敗しても、元のファイルは残る）。
bool SaveGraph(const std::filesystem::path& path, const Graph& graph);

// 選んだノードと、その間のリンク（クリップボード用）。
std::string NodesToJson(const Graph& graph, const std::vector<uint64_t>& nodes);
// 足したノードの新しい ID を返す。読めない文字列なら何も足さない。
std::vector<uint64_t> PasteNodes(Graph& graph, const std::string& text, float dx, float dy);

}  // namespace tg::vegetation
