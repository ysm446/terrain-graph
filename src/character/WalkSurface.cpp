#include "character/WalkSurface.h"

#include <algorithm>
#include <cmath>

namespace tg::character {
namespace {

// 格子のマスの大きさ（m）の下限と、マスの数の上限（道路が長くても格子が膨らまないように、超えたらマスを広げる）。
constexpr float kMinCellSize = 2.0f;
constexpr float kMaxCells = 1.0e6f;
// これより立った三角形（法線の上向きの成分）は、上を歩く面として扱わない。
constexpr float kMinNormalY = 0.3f;
// 三角形の縁の上の点を取りこぼさないための余裕（重心座標）。
constexpr float kEdgeEpsilon = 1.0e-4f;

}  // namespace

void WalkSurface::Clear() {
    m_triangles.clear();
    m_cellStart.clear();
    m_cellItems.clear();
    m_cellsX = m_cellsZ = 0;
}

void WalkSurface::Add(const renderer::MeshData& mesh) {
    m_triangles.reserve(m_triangles.size() + mesh.indices.size() / 3);
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        Triangle triangle{};
        bool valid = true;
        for (int k = 0; k < 3; ++k) {
            const uint32_t index = mesh.indices[i + k];
            if (index >= mesh.vertices.size()) {
                valid = false;
                break;
            }
            const DirectX::XMFLOAT3& position = mesh.vertices[index].position;
            triangle.x[k] = position.x;
            triangle.y[k] = position.y;
            triangle.z[k] = position.z;
        }
        if (!valid) continue;
        // 法線の上向きの成分。水平に潰れた（立った）三角形は入れない。
        const float ax = triangle.x[1] - triangle.x[0], ay = triangle.y[1] - triangle.y[0], az = triangle.z[1] - triangle.z[0];
        const float bx = triangle.x[2] - triangle.x[0], by = triangle.y[2] - triangle.y[0], bz = triangle.z[2] - triangle.z[0];
        const float nx = ay * bz - az * by, ny = az * bx - ax * bz, nz = ax * by - ay * bx;
        const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
        if (length < 1.0e-12f || std::abs(ny) < kMinNormalY * length) continue;
        m_triangles.push_back(triangle);
    }
}

void WalkSurface::Build() {
    m_cellStart.clear();
    m_cellItems.clear();
    m_cellsX = m_cellsZ = 0;
    if (m_triangles.empty()) return;

    float minX = m_triangles[0].x[0], maxX = minX, minZ = m_triangles[0].z[0], maxZ = minZ;
    for (const Triangle& triangle : m_triangles) {
        for (int k = 0; k < 3; ++k) {
            minX = std::min(minX, triangle.x[k]);
            maxX = std::max(maxX, triangle.x[k]);
            minZ = std::min(minZ, triangle.z[k]);
            maxZ = std::max(maxZ, triangle.z[k]);
        }
    }
    const float extentX = std::max(maxX - minX, 1.0e-3f), extentZ = std::max(maxZ - minZ, 1.0e-3f);
    m_cellSize = std::max(kMinCellSize, std::sqrt(extentX * extentZ / kMaxCells));
    m_minX = minX;
    m_minZ = minZ;
    m_cellsX = static_cast<uint32_t>(std::floor(extentX / m_cellSize)) + 1;
    m_cellsZ = static_cast<uint32_t>(std::floor(extentZ / m_cellSize)) + 1;

    const auto range = [&](const Triangle& triangle, uint32_t& x0, uint32_t& x1, uint32_t& z0, uint32_t& z1) {
        const float lowX = std::min({triangle.x[0], triangle.x[1], triangle.x[2]}), highX = std::max({triangle.x[0], triangle.x[1], triangle.x[2]});
        const float lowZ = std::min({triangle.z[0], triangle.z[1], triangle.z[2]}), highZ = std::max({triangle.z[0], triangle.z[1], triangle.z[2]});
        const auto cell = [&](float value, float origin, uint32_t count) {
            return static_cast<uint32_t>(std::clamp(std::floor((value - origin) / m_cellSize), 0.0f, static_cast<float>(count - 1)));
        };
        x0 = cell(lowX, m_minX, m_cellsX);
        x1 = cell(highX, m_minX, m_cellsX);
        z0 = cell(lowZ, m_minZ, m_cellsZ);
        z1 = cell(highZ, m_minZ, m_cellsZ);
    };

    // 数えてから詰める（CSR）。
    const size_t cellCount = static_cast<size_t>(m_cellsX) * m_cellsZ;
    m_cellStart.assign(cellCount + 1, 0);
    for (const Triangle& triangle : m_triangles) {
        uint32_t x0, x1, z0, z1;
        range(triangle, x0, x1, z0, z1);
        for (uint32_t z = z0; z <= z1; ++z) {
            for (uint32_t x = x0; x <= x1; ++x) ++m_cellStart[static_cast<size_t>(z) * m_cellsX + x + 1];
        }
    }
    for (size_t i = 0; i < cellCount; ++i) m_cellStart[i + 1] += m_cellStart[i];
    m_cellItems.resize(m_cellStart[cellCount]);
    std::vector<uint32_t> cursor(m_cellStart.begin(), m_cellStart.end() - 1);
    for (uint32_t index = 0; index < m_triangles.size(); ++index) {
        uint32_t x0, x1, z0, z1;
        range(m_triangles[index], x0, x1, z0, z1);
        for (uint32_t z = z0; z <= z1; ++z) {
            for (uint32_t x = x0; x <= x1; ++x) m_cellItems[cursor[static_cast<size_t>(z) * m_cellsX + x]++] = index;
        }
    }
}

bool WalkSurface::Height(float x, float z, float minY, float maxY, float& outY) const {
    if (m_cellStart.empty()) return false;
    const float gx = (x - m_minX) / m_cellSize, gz = (z - m_minZ) / m_cellSize;
    if (gx < 0.0f || gz < 0.0f || gx >= static_cast<float>(m_cellsX) || gz >= static_cast<float>(m_cellsZ)) return false;
    const size_t cell = static_cast<size_t>(gz) * m_cellsX + static_cast<size_t>(gx);
    bool found = false;
    for (uint32_t i = m_cellStart[cell]; i < m_cellStart[cell + 1]; ++i) {
        const Triangle& triangle = m_triangles[m_cellItems[i]];
        // 水平面での重心座標。
        const float ax = triangle.x[1] - triangle.x[0], az = triangle.z[1] - triangle.z[0];
        const float bx = triangle.x[2] - triangle.x[0], bz = triangle.z[2] - triangle.z[0];
        const float determinant = ax * bz - az * bx;
        if (std::abs(determinant) < 1.0e-12f) continue;
        const float px = x - triangle.x[0], pz = z - triangle.z[0];
        const float u = (px * bz - pz * bx) / determinant, v = (ax * pz - az * px) / determinant;
        if (u < -kEdgeEpsilon || v < -kEdgeEpsilon || u + v > 1.0f + kEdgeEpsilon) continue;
        const float y = triangle.y[0] + (triangle.y[1] - triangle.y[0]) * u + (triangle.y[2] - triangle.y[0]) * v;
        if (y < minY || y > maxY) continue;
        if (!found || y > outY) outY = y;
        found = true;
    }
    return found;
}

}  // namespace tg::character
