#pragma once

#include "renderer/MeshData.h"

#include <DirectXMath.h>

#include <vector>

namespace tg::vegetation {

// 葉の房 1 つを包む球。樹冠の法線と芯の元にする。
struct Shoot {
    DirectX::XMFLOAT3 center{};
    float radius = 0.0f;
};

// 房の球を溶け合わせた塊の、表面からの深さの場（内側が正、m）。
// fillBelow では、房から地面（y = 0）の少し下までを塊に含める。芯の底は開いたまま、地面に隠れる。
// 法線は深さの減る向き（＝最寄りの表面の外向き）、芯は深さ inset の等値面として取り出す。
class CrownField {
public:
    CrownField(const std::vector<Shoot>& shoots, float radiusScale, float smooth, float cell, bool fillBelow = false);

    float Depth(const DirectX::XMFLOAT3& point) const;
    // 外向き。樹冠の芯では向きが定まらないので、上へなだらかに寄せる。
    DirectX::XMFLOAT3 Normal(const DirectX::XMFLOAT3& point) const;
    // 深さ inset の等値面を、三角形が maxTriangles 以下になる細かさで取り出す。
    renderer::MeshData Extract(float inset, int maxTriangles) const;

private:
    renderer::MeshData ExtractAt(float inset, float step) const;
    size_t Index(int x, int y, int z) const {
        return (static_cast<size_t>(y) * static_cast<size_t>(m_size[2]) + static_cast<size_t>(z)) * static_cast<size_t>(m_size[0]) + static_cast<size_t>(x);
    }

    std::vector<float> m_depth;
    int m_size[3] = {};
    DirectX::XMFLOAT3 m_origin{};
    float m_cell = 0.1f;
};

}  // namespace tg::vegetation
