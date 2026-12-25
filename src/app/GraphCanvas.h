#pragma once

#include <imgui.h>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

// ノードグラフのキャンバスの部品（city-graph から写した）。マテリアル・植生・建物のグラフエディタが使う。
// 地形・雲グラフのノードと同じ見た目にする。
// 見た目の決まりは docs/design/design-guide.md の「ノードのピンとリンク」。
namespace tg::graphui {

// ピンの ID。ノード・リンクの ID（グラフの連番）と重ならないよう、上位ビットを立てる。
struct PinRef {
    uint64_t node = 0;
    bool output = false;
    int index = 0;  // 0〜127
};
uint64_t MakePinId(uint64_t node, bool output, int index);
PinRef DecodePin(uint64_t id);

// 配色は無彩色: 背景 #242424、ドット #2B2B2B、ノードの地 #1A1A1A。
inline constexpr ImVec4 kCanvasBg = {0.141f, 0.141f, 0.141f, 1.0f};
inline constexpr ImVec4 kCanvasDot = {0.169f, 0.169f, 0.169f, 1.0f};
inline constexpr ImVec4 kNodeBg = {0.102f, 0.102f, 0.102f, 0.98f};
inline constexpr ImVec4 kNodeTitle = {0.88f, 0.88f, 0.88f, 1.0f};
inline constexpr ImVec4 kPinLabel = {0.62f, 0.64f, 0.62f, 1.0f};
inline constexpr ImVec4 kLinkReject = {0.78f, 0.28f, 0.24f, 1.0f};
// ノードをまとめる枠（淡い青灰）。畳んだ枠はノードとして描くので、地は不透明にする。
inline constexpr ImVec4 kGroupBg = {0.58f, 0.70f, 0.82f, 0.16f};
inline constexpr ImVec4 kGroupBorder = {0.70f, 0.82f, 0.94f, 0.70f};
inline constexpr ImVec4 kGroupNodeBg = {0.20f, 0.26f, 0.32f, 0.98f};
inline constexpr float kLinkThickness = 2.5f;

struct PinView {
    std::string label;
    ImVec4 color;
    bool filled = false;  // 繋がっている（丸を塗る）
    bool ring = false;    // プレビューに出している段階（輪で囲む）
    uint64_t pinId = 0;   // ピンの ID。0 なら、ノードの ID と並び順から決める（畳んだ枠は中のノードのピンを出す）
};

struct NodeView {
    uint64_t id = 0;
    std::string title;
    std::string subtitle;  // 見出しの下の 1 行（主なパラメータ）。空なら出さない
    bool group = false;    // 畳んだ枠（枠の色で描く）
    ImVec4 mark;  // 見出しの左の、カテゴリの色の印
    std::vector<PinView> inputs;
    std::vector<PinView> outputs;
    bool error = false;  // 枠を警告の色にする
    // ピンの下のサムネイルと、その下の補助の 1 行。出さなければ texture は無効のまま、showThumbnail は false。
    bool showThumbnail = false;
    ImTextureID texture = ImTextureID_Invalid;
    float aspect = 1.0f;  // 幅 / 高さ
    std::string footer;
};

// ed::Begin / ed::End と、背景・枠の配色をまとめたもの。ed::SetCurrentEditor の後に呼ぶ。
void BeginCanvas(const char* id, const ImVec2& size);
void EndCanvas();

// ed::Begin〜End の中で呼ぶ。
void DrawNode(const NodeView& node);

// DrawNode が描く大きさ（キャンバスの座標）。描く前に並べるときに使う。
ImVec2 MeasureNode(const NodeView& node);

// ノードをまとめる枠。min〜max はキャンバスの座標。見出しを掴むと、中のノードも動く。
void DrawGroupFrame(uint64_t editorId, const std::string& title, const ImVec2& min, const ImVec2& max);

// 引いて見ているときに、枠の名前を画面の上で読める大きさで出す。先に置いた名前と重なるものは出さない。
// ノードより手前に出すため、EndCanvas の後に描く。anchors は枠の名前と、左上（画面の座標）。
void DrawGroupLabels(const std::vector<std::pair<std::string, ImVec2>>& anchors, const ImVec2& screenMin, const ImVec2& screenMax);

}  // namespace tg::graphui
