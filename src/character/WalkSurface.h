#pragma once

#include "renderer/MeshData.h"

#include <cstdint>
#include <vector>

// 歩行モードで、地形の上に重ねて歩ける面（道路の路面と路肩のメッシュ）。
//
// メッシュの三角形を水平の格子に振り分けておき、(x, z) の真上・真下にある面の高さを返す。
// 地形の高さ（ハイトの写し）だけでは、地形より少し上にある路面に足が沈むため。
// 壁のように立った三角形は入れない（上を歩く面ではない）。
//
// UI にも D3D12 にも依存しない。
namespace tg::character {

class WalkSurface {
public:
    void Clear();
    // メッシュ（頂点はワールド座標）の三角形を足す。足し終えたら Build を呼ぶ。
    void Add(const renderer::MeshData& mesh);
    // 格子を作る。これより後で Height が使える。
    void Build();
    bool Empty() const { return m_cellStart.empty(); }
    size_t TriangleCount() const { return m_triangles.size(); }

    // (x, z) にある面のうち、高さが [minY, maxY] に入る一番高いものを返す。無ければ偽。
    bool Height(float x, float z, float minY, float maxY, float& outY) const;

private:
    struct Triangle {
        float x[3], y[3], z[3];
    };
    std::vector<Triangle> m_triangles;
    // 格子（CSR）。マス c の三角形は m_cellItems[m_cellStart[c] .. m_cellStart[c + 1])。
    std::vector<uint32_t> m_cellStart;
    std::vector<uint32_t> m_cellItems;
    float m_minX = 0.0f, m_minZ = 0.0f, m_cellSize = 1.0f;
    uint32_t m_cellsX = 0, m_cellsZ = 0;
};

}  // namespace tg::character
