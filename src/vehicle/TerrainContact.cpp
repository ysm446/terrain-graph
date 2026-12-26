#include "vehicle/TerrainContact.h"

#include <algorithm>
#include <cmath>

namespace tg::vehicle {
namespace {

// 円柱のまわりを調べる点の数、押し出しを繰り返す回数、勾配を測る幅（m）。
constexpr int kRim = 8, kPasses = 3;
constexpr float kProbe = 0.25f;

}  // namespace

bool TerrainContact::Height(float x, float z, float minY, float maxY, float& outY) const {
    float y = m_ground(x, z), top = 0.0f;
    if (m_obstacles != nullptr && m_obstacles->Height(x, z, std::max(minY, y), maxY, top)) y = top;
    if (y < minY) return false;
    outY = std::min(y, maxY);
    return true;
}

bool TerrainContact::Push(float& x, float& z, float radius, float minY, float maxY, bool& moved) const {
    moved = false;
    for (int pass = 0; pass < kPasses; ++pass) {
        // 円の内側の、下の端より高い急な面のうち、一番深く食い込んでいる所から押し出す。
        float deepest = 1.0e-4f, pushX = 0.0f, pushZ = 0.0f;
        for (int i = 0; i <= kRim; ++i) {
            const float angle = 6.2831853f * static_cast<float>(i) / static_cast<float>(kRim);
            const float reach = (i == kRim) ? 0.0f : radius;
            const float px = x + std::cos(angle) * reach, pz = z + std::sin(angle) * reach;
            const float above = m_ground(px, pz) - minY;
            if (above <= 0.0f) continue;
            const float gx = (m_ground(px + kProbe, pz) - m_ground(px - kProbe, pz)) / (2.0f * kProbe);
            const float gz = (m_ground(px, pz + kProbe) - m_ground(px, pz - kProbe)) / (2.0f * kProbe);
            const float grade = std::hypot(gx, gz);
            if (grade < kWallGrade) continue;
            const float depth = std::min(above / grade, radius);
            if (depth <= deepest) continue;
            deepest = depth;
            pushX = -gx / grade * depth;
            pushZ = -gz / grade * depth;
        }
        if (pushX == 0.0f && pushZ == 0.0f) break;
        x += pushX;
        z += pushZ;
        moved = true;
    }
    bool free = true, pushed = false;
    if (m_obstacles != nullptr) free = m_obstacles->Push(x, z, radius, minY, maxY, pushed);
    moved = moved || pushed;
    const float limit = std::max(m_halfExtent - radius, 0.0f);
    const float insideX = std::clamp(x, -limit, limit), insideZ = std::clamp(z, -limit, limit);
    moved = moved || insideX != x || insideZ != z;
    x = insideX;
    z = insideZ;
    return free;
}

Surroundings TerrainContact::Around() const {
    return {[this](float x, float z, float low, float high, float& y) { return Height(x, z, low, high, y); },
            [this](float& x, float& z, float radius, float low, float high, bool& moved) { return Push(x, z, radius, low, high, moved); }};
}

}  // namespace tg::vehicle
