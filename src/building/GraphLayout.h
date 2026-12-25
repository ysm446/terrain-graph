#pragma once

#include "building/Graph.h"

#include <cstddef>
#include <cstdint>
#include <unordered_map>

// 建物グラフのノードと枠の並べ方。UI を持ち込まない（大きさは呼ぶ側が測って渡す）。
namespace tg::building {

struct LayoutSize {
    float w = 0.0f;
    float h = 0.0f;
};

struct LayoutBox {
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

// ノードの大きさと、枠を畳んだときの大きさ。どちらもグラフの中の ID で引く（ID はノードと枠で重ならない）。
using LayoutSizes = std::unordered_map<uint64_t, LayoutSize>;

// 枠と中のノードの隙間。上は名前のぶん広い。
inline constexpr float kGroupMargin = 28.0f;
inline constexpr float kGroupMarginTop = 64.0f;

// 枠が占める範囲。開いているときは中のノードを囲む大きさ、畳んでいるときは同じ左上に畳んだ大きさ。
LayoutBox GroupBox(const Graph& graph, uint64_t group, const LayoutSizes& sizes);

// 枠を、中のノードごと動かす。
void MoveGroup(Graph& graph, uint64_t group, float dx, float dy);

// 接続に沿って左から右へ並べる。まず枠ごとに中を並べ、次に枠と枠の外のノードを 1 つの箱として並べる。
// group を渡すと、その枠の中だけを並べる。左上の位置は変えない。戻り値は動いたノードの数。
size_t LayoutGraph(Graph& graph, const LayoutSizes& sizes, uint64_t group = 0);

// 位置がまだ決まっていないか（2 個以上のノードがすべて同じ所にある）。スクリプトで書いたグラフは位置を持たない。
bool IsUnplaced(const Graph& graph);

// 枠を畳む / 開く。大きさが変わるぶん、右と下にあるものをずらして場所を空ける・詰める。
// 開いてすぐ畳めば、元の配置に戻る。
void SetGroupCollapsed(Graph& graph, uint64_t group, bool collapsed, const LayoutSizes& sizes);

}  // namespace tg::building
