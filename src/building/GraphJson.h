#pragma once

#include "building/Graph.h"

#include <filesystem>
#include <string>

// 建物グラフ（.tgbuilding）の保存形式（JSON）。詳しくは docs/design/building-graph.md。
//
//   { "format": "terrain-graph.building-graph", "version": 1, "name": "...", "seed": 0, "nextId": 12,
//     "nodes": [ { "id": 1, "type": "lot.rect", "pos": [0, 0], "params": { "width": 20.0 } } ],
//     "links": [ { "id": 5, "from": [1, "shapes"], "to": [2, "shapes"] } ] }
//
// パラメータとピンは名前で書く（ノード定義に項目を足しても、古いファイルが読めるように）。
// format だけが違う city-graph の建物グラフ（city-graph-building）も読める（スクリプトで書いた見本に
// 使われないパラメータが混じるので、知らないパラメータだけは読み飛ばす）。書くのはいつも上の形。
namespace tg::building {

inline constexpr const wchar_t* kGraphFileExtension = L".tgbuilding";

std::string ToJson(const Graph& graph);
// 知らないノード・パラメータ・壊れたリンクがあれば失敗にする（黙って欠けた形を作らない）。失敗したら graph は変えない。
bool FromJson(const std::string& text, Graph& graph, std::string& error);

bool SaveGraph(const std::filesystem::path& path, const Graph& graph);
bool LoadGraph(const std::filesystem::path& path, Graph& graph, std::string& error);

}  // namespace tg::building
