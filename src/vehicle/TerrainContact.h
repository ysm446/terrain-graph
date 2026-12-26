#pragma once

#include "character/Obstacles.h"
#include "vehicle/Vehicle.h"

#include <functional>

// 車が走る地形。(x, z) の高さを返す関数 1 つから、車の物理が要る「地面」と「壁」を作る。UI にも D3D12 にも依存しない。
//
// 地形はどこにでも 1 枚だけある面なので、上限より高い所も「無い」とはせず、上限の高さの地面として返す
// （崖に突っ込んだり、深く沈んだりしても、すり抜けて落ちない）。車輪では登れない急な面は、壁として押し戻す。
// 建物・幹・岩（character/Obstacles）を渡すと、その上に乗り、横から当たる。
namespace tg::vehicle {

// これより急な面（勾配 = 高さ / 水平距離。約 50 度）は壁として扱う。
inline constexpr float kWallGrade = 1.2f;

class TerrainContact {
public:
    using Ground = std::function<float(float x, float z)>;

    TerrainContact() = default;
    // halfExtent は走れる範囲（原点中心の正方形の半分の辺。m）。端は壁になる。
    TerrainContact(Ground ground, float halfExtent, character::Obstacles* obstacles = nullptr)
        : m_ground(std::move(ground)), m_halfExtent(halfExtent), m_obstacles(obstacles) {}

    bool Height(float x, float z, float minY, float maxY, float& outY) const;
    bool Push(float& x, float& z, float radius, float minY, float maxY, bool& moved) const;
    Surroundings Around() const;

private:
    Ground m_ground;
    float m_halfExtent = 0.0f;
    character::Obstacles* m_obstacles = nullptr;
};

}  // namespace tg::vehicle
