#include "vegetation/CrownField.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace tg::vegetation {
using namespace DirectX;
namespace {
// 値の付け方しだいで格子が際限なく増えるので、超えるときは目を粗くする。
constexpr double kMaxCells = 6.0e6;
// 下を埋めるときに、地面より下まで続ける深さ（m）。斜面で芯の裾が浮かないように。
constexpr float kFillBelowGround = 0.1f;

// 3 回の箱型のぼかしで、標準偏差 sigma（マス）のガウスに近づける。1 本の線に掛ける。
void BlurLine(float* line, size_t stride, int count, int radius, std::vector<float>& scratch) {
    if (radius <= 0) return;
    scratch.resize(static_cast<size_t>(count));
    const float scale = 1.0f / static_cast<float>(radius * 2 + 1);
    const auto at = [&](int i) { return line[static_cast<size_t>(std::clamp(i, 0, count - 1)) * stride]; };
    float sum = 0.0f;
    for (int i = -radius; i <= radius; ++i) sum += at(i);
    for (int i = 0; i < count; ++i) {
        scratch[static_cast<size_t>(i)] = sum * scale;
        sum += at(i + radius + 1) - at(i - radius);
    }
    for (int i = 0; i < count; ++i) line[static_cast<size_t>(i) * stride] = scratch[static_cast<size_t>(i)];
}
}  // namespace

CrownField::CrownField(const std::vector<Shoot>& shoots, float radiusScale, float smooth, float cell, bool fillBelow) : m_cell(cell) {
    XMFLOAT3 lo{FLT_MAX, FLT_MAX, FLT_MAX}, hi{-FLT_MAX, -FLT_MAX, -FLT_MAX};
    float largest = 0.0f;
    for (const Shoot& shoot : shoots) {
        lo = {std::min(lo.x, shoot.center.x), std::min(lo.y, shoot.center.y), std::min(lo.z, shoot.center.z)};
        hi = {std::max(hi.x, shoot.center.x), std::max(hi.y, shoot.center.y), std::max(hi.z, shoot.center.z)};
        largest = std::max(largest, shoot.radius * radiusScale);
    }
    if (shoots.empty()) return;
    if (fillBelow) lo.y = std::min(lo.y, 0.0f);
    const float margin = largest + smooth * 2.0f;
    const double volume = double(hi.x - lo.x + margin * 2) * double(hi.y - lo.y + margin * 2) * double(hi.z - lo.z + margin * 2);
    m_cell = std::max(m_cell, static_cast<float>(std::cbrt(volume / kMaxCells)));
    const float pad = margin + m_cell * 3.0f;
    m_origin = {lo.x - pad, lo.y - pad, lo.z - pad};
    if (fillBelow) m_origin.y = -kFillBelowGround;
    const float extent[3] = {hi.x + pad - m_origin.x, hi.y + pad - m_origin.y, hi.z + pad - m_origin.z};
    for (int axis = 0; axis < 3; ++axis) m_size[axis] = static_cast<int>(std::ceil(extent[axis] / m_cell)) + 1;
    const size_t total = static_cast<size_t>(m_size[0]) * static_cast<size_t>(m_size[1]) * static_cast<size_t>(m_size[2]);

    // 塊の内側か。
    std::vector<uint8_t> solid(total, 0);
    for (const Shoot& shoot : shoots) {
        const float r = shoot.radius * radiusScale / m_cell;
        const float cx = (shoot.center.x - m_origin.x) / m_cell, cy = (shoot.center.y - m_origin.y) / m_cell, cz = (shoot.center.z - m_origin.z) / m_cell;
        for (int y = std::max(static_cast<int>(std::ceil(cy - r)), 0); y <= static_cast<int>(cy + r); ++y)
            for (int z = static_cast<int>(std::ceil(cz - r)); z <= static_cast<int>(cz + r); ++z) {
                const float dy = float(y) - cy, dz = float(z) - cz, rest = r * r - dy * dy - dz * dz;
                if (rest < 0.0f) continue;
                const float half = std::sqrt(rest);
                const int x0 = static_cast<int>(std::ceil(cx - half)), x1 = static_cast<int>(cx + half);
                if (x1 >= x0) std::fill_n(solid.begin() + static_cast<ptrdiff_t>(Index(x0, y, z)), x1 - x0 + 1, uint8_t{1});
            }
    }

    for (int y = m_size[1] - 2; fillBelow && y >= 0; --y)
        for (size_t i = Index(0, y, 0), end = Index(0, y + 1, 0); i < end; ++i) solid[i] |= solid[i + (end - Index(0, y, 0))];

    // 表面までの距離（面取り距離変換）。内側は外までの、外側は内までの距離を、1 つの配列に書く。
    m_depth.assign(total, FLT_MAX);
    struct Step { int x, y, z; float cost; };
    std::array<Step, 13> forward{};
    size_t steps = 0;
    for (int y = -1; y <= 0; ++y)
        for (int z = -1; z <= 1; ++z)
            for (int x = -1; x <= 1; ++x)
                if (y < 0 || (y == 0 && (z < 0 || (z == 0 && x < 0))))
                    forward[steps++] = {x, y, z, std::sqrt(static_cast<float>(x * x + y * y + z * z))};
    const auto sweep = [&](bool backward) {
        const int sign = backward ? -1 : 1;
        for (int j = 0; j < m_size[1]; ++j)
            for (int k = 0; k < m_size[2]; ++k)
                for (int i = 0; i < m_size[0]; ++i) {
                    const int x = backward ? m_size[0] - 1 - i : i, y = backward ? m_size[1] - 1 - j : j, z = backward ? m_size[2] - 1 - k : k;
                    const size_t here = Index(x, y, z);
                    float best = m_depth[here];
                    for (const Step& step : forward) {
                        const int nx = x + step.x * sign, ny = y + step.y * sign, nz = z + step.z * sign;
                        if (nx < 0 || ny < 0 || nz < 0 || nx >= m_size[0] || ny >= m_size[1] || nz >= m_size[2]) continue;
                        const size_t there = Index(nx, ny, nz);
                        // 境目は隣り合うマスの真ん中にあるとみなす。
                        best = std::min(best, solid[there] != solid[here] ? step.cost * 0.5f : m_depth[there] + step.cost);
                    }
                    m_depth[here] = best;
                }
    };
    sweep(false);
    sweep(true);
    for (size_t i = 0; i < total; ++i) m_depth[i] *= solid[i] ? m_cell : -m_cell;

    const float sigma = smooth / m_cell;
    const int radius = static_cast<int>(std::lround((std::sqrt(4.0f * sigma * sigma + 1.0f) - 1.0f) * 0.5f));
    std::vector<float> scratch;
    const size_t row = static_cast<size_t>(m_size[0]), slice = row * static_cast<size_t>(m_size[2]);
    for (int pass = 0; pass < 3 && radius > 0; ++pass) {
        for (int y = 0; y < m_size[1]; ++y)
            for (int z = 0; z < m_size[2]; ++z) BlurLine(&m_depth[Index(0, y, z)], 1, m_size[0], radius, scratch);
        for (int y = 0; y < m_size[1]; ++y)
            for (int x = 0; x < m_size[0]; ++x) BlurLine(&m_depth[Index(x, y, 0)], row, m_size[2], radius, scratch);
        for (int z = 0; z < m_size[2]; ++z)
            for (int x = 0; x < m_size[0]; ++x) BlurLine(&m_depth[Index(x, 0, z)], slice, m_size[1], radius, scratch);
    }
}

float CrownField::Depth(const XMFLOAT3& point) const {
    if (m_depth.empty()) return -FLT_MAX;
    const float p[3] = {(point.x - m_origin.x) / m_cell, (point.y - m_origin.y) / m_cell, (point.z - m_origin.z) / m_cell};
    int i[3];
    float f[3];
    for (int axis = 0; axis < 3; ++axis) {
        const float clamped = std::clamp(p[axis], 0.0f, static_cast<float>(m_size[axis] - 1));
        i[axis] = std::min(static_cast<int>(clamped), m_size[axis] - 2);
        f[axis] = clamped - static_cast<float>(i[axis]);
    }
    float value = 0.0f;
    for (int corner = 0; corner < 8; ++corner) {
        const int dx = corner & 1, dy = (corner >> 1) & 1, dz = corner >> 2;
        value += m_depth[Index(i[0] + dx, i[1] + dy, i[2] + dz)] * (dx ? f[0] : 1.0f - f[0]) * (dy ? f[1] : 1.0f - f[1]) * (dz ? f[2] : 1.0f - f[2]);
    }
    return value;
}

XMFLOAT3 CrownField::Normal(const XMFLOAT3& p) const {
    if (m_depth.empty()) return {0.0f, 1.0f, 0.0f};
    const float h = m_cell, scale = -0.5f / h;
    XMFLOAT3 n{(Depth({p.x + h, p.y, p.z}) - Depth({p.x - h, p.y, p.z})) * scale,
               (Depth({p.x, p.y + h, p.z}) - Depth({p.x, p.y - h, p.z})) * scale,
               (Depth({p.x, p.y, p.z + h}) - Depth({p.x, p.y, p.z - h})) * scale};
    // 距離の場の勾配は長さがほぼ 1。芯の近くで短くなったぶんだけ上へ寄せる。
    n.y += std::max(0.3f - std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z), 0.0f);
    XMStoreFloat3(&n, XMVector3Normalize(XMLoadFloat3(&n)));
    return n;
}

renderer::MeshData CrownField::ExtractAt(float inset, float step) const {
    // Surface Nets。等値面をまたぐマスごとに頂点を 1 つ、またぐ辺ごとに四角形を 1 つ作る。
    renderer::MeshData mesh;
    int size[3];
    for (int axis = 0; axis < 3; ++axis) size[axis] = static_cast<int>(std::ceil(static_cast<float>(m_size[axis] - 1) * m_cell / step)) + 1;
    const auto index = [&](int x, int y, int z) {
        return (static_cast<size_t>(y) * static_cast<size_t>(size[2]) + static_cast<size_t>(z)) * static_cast<size_t>(size[0]) + static_cast<size_t>(x);
    };
    std::vector<float> values(index(size[0] - 1, size[1] - 1, size[2] - 1) + 1);
    for (int y = 0; y < size[1]; ++y)
        for (int z = 0; z < size[2]; ++z)
            for (int x = 0; x < size[0]; ++x)
                values[index(x, y, z)] = Depth({m_origin.x + float(x) * step, m_origin.y + float(y) * step, m_origin.z + float(z) * step}) - inset;

    std::unordered_map<size_t, uint32_t> vertexOf;
    for (int y = 0; y + 1 < size[1]; ++y)
        for (int z = 0; z + 1 < size[2]; ++z)
            for (int x = 0; x + 1 < size[0]; ++x) {
                float corner[8];
                int inside = 0;
                for (int c = 0; c < 8; ++c) {
                    corner[c] = values[index(x + (c & 1), y + ((c >> 1) & 1), z + (c >> 2))];
                    inside += corner[c] > 0.0f;
                }
                if (inside == 0 || inside == 8) continue;
                XMFLOAT3 sum{};
                int count = 0;
                for (int a = 0; a < 8; ++a)
                    for (int bit = 1; bit < 8; bit <<= 1) {
                        const int b = a | bit;
                        if (b == a || (corner[a] > 0.0f) == (corner[b] > 0.0f)) continue;
                        const float t = corner[a] / (corner[a] - corner[b]);
                        sum.x += static_cast<float>(a & 1) + (bit == 1 ? t : 0.0f);
                        sum.y += static_cast<float>((a >> 1) & 1) + (bit == 2 ? t : 0.0f);
                        sum.z += static_cast<float>(a >> 2) + (bit == 4 ? t : 0.0f);
                        ++count;
                    }
                const float scale = 1.0f / static_cast<float>(count);
                renderer::MeshVertex vertex{};
                vertex.position = {m_origin.x + (float(x) + sum.x * scale) * step, m_origin.y + (float(y) + sum.y * scale) * step,
                                   m_origin.z + (float(z) + sum.z * scale) * step};
                vertex.normal = Normal(vertex.position);
                vertex.uv = {vertex.position.x * 0.5f, 1.0f - vertex.position.z * 0.5f};
                const XMVECTOR n = XMLoadFloat3(&vertex.normal);
                const XMVECTOR axis = std::abs(vertex.normal.x) < 0.9f ? XMVectorSet(1, 0, 0, 0) : XMVectorSet(0, 1, 0, 0);
                XMStoreFloat4(&vertex.tangent, XMVector3Normalize(XMVectorSubtract(axis, XMVectorMultiply(n, XMVector3Dot(n, axis)))));
                vertex.tangent.w = 1.0f;
                vertexOf[index(x, y, z)] = static_cast<uint32_t>(mesh.vertices.size());
                mesh.vertices.push_back(vertex);
            }

    const auto triangle = [&](uint32_t a, uint32_t b, uint32_t c) {
        const XMVECTOR pa = XMLoadFloat3(&mesh.vertices[a].position), pb = XMLoadFloat3(&mesh.vertices[b].position), pc = XMLoadFloat3(&mesh.vertices[c].position);
        const XMVECTOR face = XMVector3Cross(XMVectorSubtract(pb, pa), XMVectorSubtract(pc, pa));
        if (XMVectorGetX(XMVector3LengthSq(face)) < 1.0e-14f) return;
        const XMVECTOR n = XMVectorAdd(XMLoadFloat3(&mesh.vertices[a].normal), XMVectorAdd(XMLoadFloat3(&mesh.vertices[b].normal), XMLoadFloat3(&mesh.vertices[c].normal)));
        if (XMVectorGetX(XMVector3Dot(face, n)) < 0.0f) std::swap(b, c);
        for (const uint32_t i : {a, b, c}) mesh.indices.push_back(i);
    };
    for (int y = 1; y + 1 < size[1]; ++y)
        for (int z = 1; z + 1 < size[2]; ++z)
            for (int x = 1; x + 1 < size[0]; ++x) {
                const bool here = values[index(x, y, z)] > 0.0f;
                const auto quad = [&](size_t a, size_t b, size_t c, size_t d) {
                    const uint32_t v[4] = {vertexOf[a], vertexOf[b], vertexOf[c], vertexOf[d]};
                    triangle(v[0], v[1], v[2]);
                    triangle(v[0], v[2], v[3]);
                };
                if (here != (values[index(x + 1, y, z)] > 0.0f)) quad(index(x, y - 1, z - 1), index(x, y, z - 1), index(x, y, z), index(x, y - 1, z));
                if (here != (values[index(x, y + 1, z)] > 0.0f)) quad(index(x - 1, y, z - 1), index(x, y, z - 1), index(x, y, z), index(x - 1, y, z));
                if (here != (values[index(x, y, z + 1)] > 0.0f)) quad(index(x - 1, y - 1, z), index(x, y - 1, z), index(x, y, z), index(x - 1, y, z));
            }
    return mesh;
}

renderer::MeshData CrownField::Extract(float inset, int maxTriangles) const {
    if (m_depth.empty() || maxTriangles <= 0) return {};
    // 上限に収まる一番細かい目を、二分して探す。目は格子の 1〜16 倍。
    renderer::MeshData best = ExtractAt(inset, m_cell);
    if (best.indices.size() / 3 <= static_cast<size_t>(maxTriangles)) return best;
    best = {};
    float fine = m_cell, coarse = m_cell * 16.0f;
    for (int attempt = 0; attempt < 8; ++attempt) {
        const float step = std::sqrt(fine * coarse);
        renderer::MeshData mesh = ExtractAt(inset, step);
        if (mesh.indices.size() / 3 > static_cast<size_t>(maxTriangles)) {
            fine = step;
        } else {
            coarse = step;
            if (mesh.indices.size() > best.indices.size()) best = std::move(mesh);
        }
    }
    return best;
}

}  // namespace tg::vegetation
