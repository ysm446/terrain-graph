#pragma once

#include "renderer/MeshData.h"
#include "vegetation/Graph.h"

#include <array>
#include <string>
#include <vector>

// 植生グラフの評価。CPU だけで動く純粋関数で、同じグラフと変種からは必ず同じ形になる。
// 座標はモデル空間（右手系、+Y 上、m、原点は根元の地面）。
namespace tg::vegetation {

// マテリアルスロット。並びは植生モデルの決まり（docs/design/vegetation-assets.md の 3 章）。
enum class Slot { Bark, Leaves, Core, Count };
inline constexpr size_t kSlotCount = static_cast<size_t>(Slot::Count);
const char* SlotName(Slot slot);

struct LodMesh {
    std::array<renderer::MeshData, kSlotCount> slots;
};

// variant は 1 から。lods は空にならない（LOD0 に三角形が無ければ失敗）。
bool Evaluate(const Graph& graph, int variant, std::vector<LodMesh>& lods, std::string& error);

}  // namespace tg::vegetation
