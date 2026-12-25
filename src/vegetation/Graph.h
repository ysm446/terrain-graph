#pragma once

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
    const char* label = "";
    ParamType type = ParamType::Float;
    ParamValue defaultValue{};
    float minValue = 0.0f;
    float maxValue = 1.0f;
    std::vector<const char*> enumItems;  // ファイルにはこの文字列で書く
};

struct PinDef {
    const char* name = "";
    PinType type = PinType::Stems;
};

struct NodeDef {
    const char* type = "";
    const char* label = "";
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
    float pos[2] = {0.0f, 0.0f};
    int seedOffset = 0;
    std::vector<ParamValue> params;  // def->params と同じ並び

    bool operator==(const Node&) const = default;
    // 名前の間違いは無視する（既定のグラフを組むための補助）。
    Node& Set(std::string_view name, float a, float b = 0.0f, float c = 0.0f);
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
    // 型が違う、同じ組が既にある、循環する場合は 0。
    uint64_t AddLink(uint64_t fromNode, int fromPin, uint64_t toNode, int toPin);
    bool DependsOn(uint64_t node, uint64_t upstream) const;
};

// 新しいグラフの最初の中身（ドイツトウヒ）。
Graph MakeDefaultGraph();

std::string ToJson(const Graph& graph);
// 知らないノードや壊れたリンクがあれば失敗にする（欠けた形を黙って作らない）。
bool FromJson(const std::string& text, Graph& graph, std::string& error);
bool LoadGraph(const std::filesystem::path& path, Graph& graph, std::string& error);

}  // namespace tg::vegetation
