#include "character/Obstacles.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <numeric>

using namespace DirectX;

namespace tg::character {
namespace {

// 区画と、置き場所の索引のマスの大きさ（m）。索引のマスは区画の整数倍。
constexpr float kTileSize = 4.0f;
constexpr int kTilesPerCell = 4;
constexpr float kCellSize = kTileSize * kTilesPerCell;
// 組み立てた区画を持っておく数の上限。超えたら全部捨てて作り直す。
constexpr size_t kMaxTiles = 4096;
// 上を歩ける面の、法線の上向きの成分の下限（約 50 度まで）。
constexpr float kMinNormalY = 0.64f;
// 視線をさえぎる物とみなす高さ（m）。
constexpr float kViewHeight = 1.5f;
// 当たる柱の細さの限り（m。半径）。これより細い幹と枝は、押しのけて進める。
constexpr float kMinPostRadius = 0.05f;
// 幹を切る高さと、その断面で表す範囲（m。モデルの座標）。範囲の下の端は、斜面で根元が浮かないように底面より下げる。
struct Slice {
    float at, low, high;
};
constexpr std::array<Slice, 4> kSlices{{{0.3f, -1.0f, 0.65f}, {1.0f, 0.65f, 1.35f}, {1.7f, 1.35f, 2.15f}, {2.6f, 2.15f, 3.5f}}};
constexpr float kEdgeEpsilon = 1.0e-4f;
constexpr int kPushIterations = 8;
constexpr float kPushSlop = 1.0e-4f;

uint64_t Key(int x, int z) { return (static_cast<uint64_t>(static_cast<uint32_t>(x)) << 32) | static_cast<uint32_t>(z); }
int TileOf(float v) { return static_cast<int>(std::floor(v / kTileSize)); }
int CellOf(float v) { return static_cast<int>(std::floor(v / kCellSize)); }

uint32_t InstanceHash(uint32_t x) {
    x ^= x >> 16;
    x *= 0x7feb352du;
    x ^= x >> 15;
    x *= 0x846ca68bu;
    return x ^ (x >> 16);
}
float InstanceRandom(uint32_t x) { return static_cast<float>(InstanceHash(x) >> 8) / 16777216.0f; }

XMFLOAT3 Transform(const XMFLOAT3& p, const XMFLOAT4X4& m) {
    return {p.x * m._11 + p.y * m._21 + p.z * m._31 + m._41, p.x * m._12 + p.y * m._22 + p.z * m._32 + m._42,
            p.x * m._13 + p.y * m._23 + p.z * m._33 + m._43};
}

// 多角形（水平面へ写したもの）の、原点から一番近い点。原点を含んでいれば inside が真。
struct Closest {
    float x = 0.0f, z = 0.0f, distanceSq = FLT_MAX;
    bool inside = false;
};
Closest ClosestOnPolygon(const XMFLOAT2* points, int count) {
    Closest best;
    bool positive = false, negative = false;
    float area = 0.0f;
    for (int i = 0; i < count; ++i) {
        const XMFLOAT2 a = points[i], b = points[(i + 1) % count];
        const float ex = b.x - a.x, ez = b.y - a.y;
        const float cross = a.x * b.y - a.y * b.x;
        area += cross;
        positive = positive || cross > 0.0f;
        negative = negative || cross < 0.0f;
        const float lengthSq = ex * ex + ez * ez;
        const float t = (lengthSq > 1.0e-12f) ? std::clamp(-(a.x * ex + a.y * ez) / lengthSq, 0.0f, 1.0f) : 0.0f;
        const float x = a.x + ex * t, z = a.y + ez * t;
        if (const float d = x * x + z * z; d < best.distanceSq) best = {x, z, d, false};
    }
    // 立った面は写すと線になる。含むのは、面積のある多角形だけ。
    best.inside = positive != negative && std::abs(area) > 1.0e-6f;
    return best;
}

}  // namespace

std::vector<Post> MeasurePosts(const renderer::MeshData& mesh, const XMFLOAT3& origin) {
    // 同じ位置の頂点をまとめてから、つながっている形（幹や枝の 1 本ずつ）に分ける。
    const size_t count = mesh.vertices.size();
    std::vector<uint32_t> parent(count);
    std::iota(parent.begin(), parent.end(), 0u);
    const auto find = [&](uint32_t i) {
        while (parent[i] != i) i = parent[i] = parent[parent[i]];
        return i;
    };
    const auto join = [&](uint32_t a, uint32_t b) { parent[find(a)] = find(b); };
    std::vector<uint32_t> order(count);
    std::iota(order.begin(), order.end(), 0u);
    const auto position = [&](uint32_t i) -> const XMFLOAT3& { return mesh.vertices[i].position; };
    std::sort(order.begin(), order.end(), [&](uint32_t a, uint32_t b) {
        const XMFLOAT3 &p = position(a), &q = position(b);
        return p.x != q.x ? p.x < q.x : p.y != q.y ? p.y < q.y : p.z < q.z;
    });
    for (size_t i = 1; i < count; ++i) {
        const XMFLOAT3 &p = position(order[i - 1]), &q = position(order[i]);
        if (p.x == q.x && p.y == q.y && p.z == q.z) join(order[i - 1], order[i]);
    }
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        join(mesh.indices[i], mesh.indices[i + 1]);
        join(mesh.indices[i], mesh.indices[i + 2]);
    }

    std::vector<Post> posts;
    for (const Slice& slice : kSlices) {
        // 断面の線分を、三角形の向きに沿ってつなぐ。面積と重心は、線分ごとの和で求まる。
        struct Section {
            double area = 0.0, x = 0.0, z = 0.0, baseX = 0.0, baseZ = 0.0;
        };
        std::unordered_map<uint32_t, Section> sections;
        for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
            XMFLOAT2 up{}, down{};
            bool crossedUp = false, crossedDown = false;
            for (size_t k = 0; k < 3; ++k) {
                const XMFLOAT3 &a = position(mesh.indices[i + k]), &b = position(mesh.indices[i + (k + 1) % 3]);
                const float ya = a.y - origin.y - slice.at, yb = b.y - origin.y - slice.at;
                if ((ya >= 0.0f) == (yb >= 0.0f)) continue;
                const float t = ya / (ya - yb);
                const XMFLOAT2 at{a.x + (b.x - a.x) * t - origin.x, a.z + (b.z - a.z) * t - origin.z};
                (ya < 0.0f ? up : down) = at;
                (ya < 0.0f ? crossedUp : crossedDown) = true;
            }
            if (!crossedUp || !crossedDown) continue;
            const auto [entry, added] = sections.try_emplace(find(mesh.indices[i]));
            Section& section = entry->second;
            if (added) {
                section.baseX = up.x;
                section.baseZ = up.y;
            }
            const double ax = up.x - section.baseX, az = up.y - section.baseZ, bx = down.x - section.baseX, bz = down.y - section.baseZ;
            const double cross = ax * bz - az * bx;
            section.area += cross * 0.5;
            section.x += (ax + bx) * cross / 6.0;
            section.z += (az + bz) * cross / 6.0;
        }
        for (const auto& [id, section] : sections) {
            const double area = std::abs(section.area);
            const float radius = static_cast<float>(std::sqrt(area / 3.14159265358979));
            if (radius < 0.02f) continue;
            posts.push_back({static_cast<float>(section.baseX + section.x / section.area), static_cast<float>(section.baseZ + section.z / section.area),
                             radius, slice.low, slice.high});
        }
    }
    return posts;
}

void AppendTriangles(ObstacleShape& shape, const renderer::MeshData& mesh, const XMFLOAT3& origin, float size, uint32_t cells) {
    const auto local = [&](uint32_t i) {
        const XMFLOAT3& p = mesh.vertices[i].position;
        return XMFLOAT3{p.x - origin.x, p.y - origin.y, p.z - origin.z};
    };
    if (cells == 0) {
        shape.triangles.reserve(shape.triangles.size() + mesh.indices.size());
        for (const uint32_t index : mesh.indices) shape.triangles.push_back(local(index));
        return;
    }
    // 格子の同じマスに入る頂点を、平均の位置へまとめる。潰れた三角形と、同じ三角形は捨てる。
    const float cell = std::max(size, 1.0e-4f) / static_cast<float>(cells);
    struct Cluster {
        XMFLOAT3 sum{};
        uint32_t count = 0;
    };
    std::unordered_map<uint64_t, uint32_t> clusterOf;
    std::vector<Cluster> clusters;
    std::vector<uint32_t> remap(mesh.vertices.size());
    for (uint32_t i = 0; i < mesh.vertices.size(); ++i) {
        const XMFLOAT3 p = local(i);
        const auto axis = [&](float v) { return static_cast<uint64_t>(static_cast<int64_t>(std::floor(v / cell)) + 0x80000) & 0xfffffu; };
        const uint64_t key = (axis(p.x) << 40) | (axis(p.y) << 20) | axis(p.z);
        const auto [entry, added] = clusterOf.try_emplace(key, static_cast<uint32_t>(clusters.size()));
        if (added) clusters.emplace_back();
        Cluster& cluster = clusters[remap[i] = entry->second];
        cluster.sum = {cluster.sum.x + p.x, cluster.sum.y + p.y, cluster.sum.z + p.z};
        ++cluster.count;
    }
    std::vector<std::array<uint32_t, 3>> kept;
    for (size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        std::array<uint32_t, 3> t{remap[mesh.indices[i]], remap[mesh.indices[i + 1]], remap[mesh.indices[i + 2]]};
        if (t[0] == t[1] || t[1] == t[2] || t[0] == t[2]) continue;
        std::sort(t.begin(), t.end());
        kept.push_back(t);
    }
    std::sort(kept.begin(), kept.end());
    kept.erase(std::unique(kept.begin(), kept.end()), kept.end());
    for (const auto& t : kept) {
        for (const uint32_t i : t) {
            const float n = static_cast<float>(clusters[i].count);
            shape.triangles.push_back({clusters[i].sum.x / n, clusters[i].sum.y / n, clusters[i].sum.z / n});
        }
    }
}

void ComputeBounds(ObstacleShape& shape, float height) {
    shape.height = height;
    shape.reach = 0.0f;
    // 傾けて置いても収まるように、底面の中心からの距離で測る。
    for (const XMFLOAT3& p : shape.triangles) shape.reach = std::max(shape.reach, std::sqrt(p.x * p.x + p.y * p.y + p.z * p.z));
    for (const Post& post : shape.posts) shape.reach = std::max(shape.reach, std::hypot(post.x, post.z, std::max(post.high, -post.low)) + post.radius);
}

bool PlaceScattered(const ScatterPlacement& placement, uint32_t index, const XMFLOAT4& point, const XMFLOAT4& orientation, const XMFLOAT4* attribute,
                    XMFLOAT4X4& matrix, float& scale) {
    const float choice = InstanceRandom(index ^ placement.seed);
    if (!(point.w > 0.0f) || choice < placement.weightStart || choice >= placement.weightEnd) return false;
    scale = std::lerp(placement.scaleMin, placement.scaleMax, InstanceRandom(index ^ placement.seed ^ 0x3187u));
    if (placement.usePointSize) scale *= point.w / placement.modelSize;
    if (attribute != nullptr) {
        if (attribute->w > 0.0f) scale *= attribute->w;
        if (placement.sizeShrink > 0.0f) scale *= 1.0f - placement.sizeShrink * (1.0f - std::clamp(attribute->z, 0.0f, 1.0f));
    }
    const XMVECTOR up = XMVector3Normalize(XMVectorLerp(XMVectorSet(0, 1, 0, 0), XMVectorSet(orientation.x, orientation.y, orientation.z, 0), placement.align));
    const XMVECTOR side = std::abs(XMVectorGetZ(up)) < 0.99f ? XMVectorSet(0, 0, 1, 0) : XMVectorSet(1, 0, 0, 0);
    const XMVECTOR right = XMVector3Normalize(XMVector3Cross(side, up)), forward = XMVector3Cross(right, up);
    const float angle = orientation.w + InstanceRandom(index ^ placement.seed ^ 0xa6e1u) * 6.2831853f;
    const float c = std::cos(angle), s = std::sin(angle);
    const XMVECTOR axisX = XMVectorAdd(XMVectorScale(right, c), XMVectorScale(forward, s));
    const XMVECTOR axisZ = XMVectorSubtract(XMVectorScale(forward, c), XMVectorScale(right, s));
    XMMATRIX out;
    out.r[0] = XMVectorScale(axisX, scale);
    out.r[1] = XMVectorScale(up, scale);
    out.r[2] = XMVectorScale(axisZ, scale);
    out.r[3] = XMVectorSetW(XMVectorAdd(XMVectorSet(point.x, point.y, point.z, 0), XMVectorScale(up, placement.offset)), 1.0f);
    XMStoreFloat4x4(&matrix, out);
    return true;
}

void Obstacles::Clear() {
    m_shapes.clear();
    m_instances.clear();
    m_cells.clear();
    m_large.clear();
    m_largeTiles.clear();
    m_tiles.clear();
}

uint32_t Obstacles::AddShape(ObstacleShape shape) {
    m_shapes.push_back(std::move(shape));
    return static_cast<uint32_t>(m_shapes.size() - 1);
}

bool Obstacles::MakeTriangle(const XMFLOAT3& a, const XMFLOAT3& b, const XMFLOAT3& c, bool blocksView, Triangle& out) {
    const XMVECTOR base = XMLoadFloat3(&a);
    const XMVECTOR normal = XMVector3Cross(XMVectorSubtract(XMLoadFloat3(&b), base), XMVectorSubtract(XMLoadFloat3(&c), base));
    const float length = XMVectorGetX(XMVector3Length(normal));
    if (!(length > 1.0e-10f)) return false;  // 潰れた三角形
    out = {{a, b, c},
           std::min({a.x, b.x, c.x}), std::max({a.x, b.x, c.x}), std::min({a.y, b.y, c.y}), std::max({a.y, b.y, c.y}),
           std::min({a.z, b.z, c.z}), std::max({a.z, b.z, c.z}), std::abs(XMVectorGetY(normal)) >= kMinNormalY * length, blocksView};
    return true;
}

void Obstacles::Place(uint32_t shape, const XMFLOAT4X4& matrix, float scale) {
    const ObstacleShape& form = m_shapes[shape];
    if (form.Empty() || !(scale > 0.0f) || form.height * scale < form.minHeight) return;
    if (form.triangles.empty() && std::none_of(form.posts.begin(), form.posts.end(), [&](const Post& post) { return post.radius * scale >= kMinPostRadius; })) return;
    m_instances.push_back({matrix, shape, scale, form.reach * scale});
}

void Obstacles::PlaceLarge(const ObstacleShape& shape, const XMFLOAT4X4& matrix, float scale) {
    const bool blocksView = shape.height * scale >= kViewHeight;
    for (size_t i = 0; i + 2 < shape.triangles.size(); i += 3) {
        Triangle triangle;
        if (!MakeTriangle(Transform(shape.triangles[i], matrix), Transform(shape.triangles[i + 1], matrix), Transform(shape.triangles[i + 2], matrix), blocksView,
                          triangle)) continue;
        const uint32_t index = static_cast<uint32_t>(m_large.size());
        m_large.push_back(triangle);
        for (int z = TileOf(triangle.minZ); z <= TileOf(triangle.maxZ); ++z) {
            for (int x = TileOf(triangle.minX); x <= TileOf(triangle.maxX); ++x) m_largeTiles[Key(x, z)].push_back(index);
        }
    }
}

void Obstacles::Build() {
    m_cells.clear();
    m_tiles.clear();
    for (uint32_t i = 0; i < m_instances.size(); ++i) {
        const Instance& instance = m_instances[i];
        const float x = instance.matrix._41, z = instance.matrix._43, r = instance.reach;
        for (int cz = CellOf(z - r); cz <= CellOf(z + r); ++cz) {
            for (int cx = CellOf(x - r); cx <= CellOf(x + r); ++cx) m_cells[Key(cx, cz)].push_back(i);
        }
    }
}

const Obstacles::Tile& Obstacles::TileAt(int x, int z) {
    const uint64_t key = Key(x, z);
    if (const auto found = m_tiles.find(key); found != m_tiles.end()) return found->second;
    if (m_tiles.size() >= kMaxTiles) m_tiles.clear();
    Tile& tile = m_tiles[key];
    if (const auto large = m_largeTiles.find(key); large != m_largeTiles.end()) {
        for (const uint32_t index : large->second) tile.triangles.push_back(m_large[index]);
    }
    const float x0 = static_cast<float>(x) * kTileSize, z0 = static_cast<float>(z) * kTileSize, x1 = x0 + kTileSize, z1 = z0 + kTileSize;
    const auto cell = m_cells.find(Key(CellOf(x0 + kTileSize * 0.5f), CellOf(z0 + kTileSize * 0.5f)));
    if (cell == m_cells.end()) return tile;
    for (const uint32_t index : cell->second) {
        const Instance& instance = m_instances[index];
        const float ix = instance.matrix._41, iz = instance.matrix._43, r = instance.reach;
        if (ix + r < x0 || ix - r > x1 || iz + r < z0 || iz - r > z1) continue;
        const ObstacleShape& shape = m_shapes[instance.shape];
        const bool blocksView = shape.height * instance.scale >= kViewHeight;
        for (size_t i = 0; i + 2 < shape.triangles.size(); i += 3) {
            Triangle triangle;
            if (!MakeTriangle(Transform(shape.triangles[i], instance.matrix), Transform(shape.triangles[i + 1], instance.matrix),
                              Transform(shape.triangles[i + 2], instance.matrix), blocksView, triangle)) continue;
            if (triangle.maxX < x0 || triangle.minX > x1 || triangle.maxZ < z0 || triangle.minZ > z1) continue;
            tile.triangles.push_back(triangle);
        }
        for (const Post& post : shape.posts) {
            const float radius = post.radius * instance.scale;
            if (radius < kMinPostRadius) continue;
            const Column column{Transform({post.x, post.low, post.z}, instance.matrix), Transform({post.x, post.high, post.z}, instance.matrix), radius};
            if (std::max(column.low.x, column.high.x) + radius < x0 || std::min(column.low.x, column.high.x) - radius > x1 ||
                std::max(column.low.z, column.high.z) + radius < z0 || std::min(column.low.z, column.high.z) - radius > z1) continue;
            tile.columns.push_back(column);
        }
    }
    return tile;
}

bool Obstacles::Height(float x, float z, float minY, float maxY, float& outY) {
    if (Empty()) return false;
    bool found = false;
    for (const Triangle& triangle : TileAt(TileOf(x), TileOf(z)).triangles) {
        if (!triangle.walkable || triangle.minY > maxY || triangle.maxY < minY || x < triangle.minX - kEdgeEpsilon || x > triangle.maxX + kEdgeEpsilon ||
            z < triangle.minZ - kEdgeEpsilon || z > triangle.maxZ + kEdgeEpsilon) continue;
        // 水平面での重心座標。
        const auto& p = triangle.p;
        const float ax = p[1].x - p[0].x, az = p[1].z - p[0].z;
        const float bx = p[2].x - p[0].x, bz = p[2].z - p[0].z;
        const float determinant = ax * bz - az * bx;
        if (std::abs(determinant) < 1.0e-12f) continue;
        const float px = x - p[0].x, pz = z - p[0].z;
        const float u = (px * bz - pz * bx) / determinant, v = (ax * pz - az * px) / determinant;
        if (u < -kEdgeEpsilon || v < -kEdgeEpsilon || u + v > 1.0f + kEdgeEpsilon) continue;
        const float y = p[0].y + (p[1].y - p[0].y) * u + (p[2].y - p[0].y) * v;
        if (y < minY || y > maxY || (found && y <= outY)) continue;
        outY = y;
        found = true;
    }
    return found;
}

bool Obstacles::Push(float& x, float& z, float radius, float minY, float maxY, bool& moved) {
    moved = false;
    if (Empty()) return true;
    for (int iteration = 0; iteration < kPushIterations; ++iteration) {
        // 一番深く重なっている面から押し出す。
        float deepest = kPushSlop, pushX = 0.0f, pushZ = 0.0f;
        for (int tz = TileOf(z - radius); tz <= TileOf(z + radius); ++tz) {
            for (int tx = TileOf(x - radius); tx <= TileOf(x + radius); ++tx) {
                const Tile& tile = TileAt(tx, tz);
                for (const Column& column : tile.columns) {
                    const float low = std::max(minY, column.low.y), high = std::min(maxY, column.high.y);
                    if (low >= high) continue;
                    // 傾いた柱は、重なっている高さの真ん中の位置で比べる。
                    const float t = ((low + high) * 0.5f - column.low.y) / std::max(column.high.y - column.low.y, 1.0e-4f);
                    const float dx = x - std::lerp(column.low.x, column.high.x, t), dz = z - std::lerp(column.low.z, column.high.z, t);
                    const float distance = std::hypot(dx, dz), depth = radius + column.radius - distance;
                    if (depth <= deepest) continue;
                    deepest = depth;
                    pushX = distance > 1.0e-6f ? dx / distance * depth : depth;
                    pushZ = distance > 1.0e-6f ? dz / distance * depth : 0.0f;
                }
                for (const Triangle& triangle : tile.triangles) {
                    if (triangle.minY >= maxY || triangle.maxY <= minY || triangle.minX > x + radius || triangle.maxX < x - radius ||
                        triangle.minZ > z + radius || triangle.maxZ < z - radius) continue;
                    // 体の高さの範囲で切り取り、水平面へ写す（円の中心が原点）。
                    XMFLOAT3 polygon[8], clipped[8];
                    int count = 3;
                    std::copy_n(triangle.p, 3, polygon);
                    for (int side = 0; side < 2; ++side) {
                        const auto inside = [&](const XMFLOAT3& p) { return side == 0 ? p.y - minY : maxY - p.y; };
                        int kept = 0;
                        for (int k = 0; k < count; ++k) {
                            const XMFLOAT3 &a = polygon[k], &b = polygon[(k + 1) % count];
                            const float da = inside(a), db = inside(b);
                            if (da >= 0.0f) clipped[kept++] = a;
                            if ((da >= 0.0f) != (db >= 0.0f)) {
                                const float t = da / (da - db);
                                clipped[kept++] = {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t};
                            }
                        }
                        count = kept;
                        std::copy_n(clipped, count, polygon);
                    }
                    if (count == 0) continue;
                    XMFLOAT2 flat[8];
                    for (int k = 0; k < count; ++k) flat[k] = {polygon[k].x - x, polygon[k].z - z};
                    const Closest closest = ClosestOnPolygon(flat, count);
                    const float distance = std::sqrt(closest.distanceSq);
                    if (closest.inside) {
                        // 岩の上面や庇が体を横切っている。近い縁の外まで出す。
                        const float depth = radius + distance;
                        if (depth <= deepest || distance <= 1.0e-6f) continue;
                        deepest = depth;
                        pushX = closest.x / distance * depth;
                        pushZ = closest.z / distance * depth;
                        continue;
                    }
                    const float depth = radius - distance;
                    if (depth <= deepest) continue;
                    if (distance > 1.0e-6f) {
                        pushX = -closest.x / distance * depth;
                        pushZ = -closest.z / distance * depth;
                    } else {
                        // 中心がちょうど壁の上。面の法線の水平の向きへ出す。
                        const XMVECTOR base = XMLoadFloat3(&triangle.p[0]);
                        XMFLOAT3 normal;
                        XMStoreFloat3(&normal, XMVector3Cross(XMVectorSubtract(XMLoadFloat3(&triangle.p[1]), base), XMVectorSubtract(XMLoadFloat3(&triangle.p[2]), base)));
                        const float length = std::hypot(normal.x, normal.z);
                        if (length < 1.0e-8f) continue;
                        pushX = normal.x / length * depth;
                        pushZ = normal.z / length * depth;
                    }
                    deepest = depth;
                }
            }
        }
        if (deepest <= kPushSlop) return true;
        x += pushX;
        z += pushZ;
        moved = true;
    }
    return false;
}

float Obstacles::Ray(const XMFLOAT3& origin, const XMFLOAT3& direction, float maxDistance) {
    if (Empty()) return maxDistance;
    const XMVECTOR o = XMLoadFloat3(&origin), d = XMLoadFloat3(&direction);
    float best = maxDistance;
    // 通る区画を順にたどる。
    int tx = TileOf(origin.x), tz = TileOf(origin.z);
    const int stepX = direction.x >= 0.0f ? 1 : -1, stepZ = direction.z >= 0.0f ? 1 : -1;
    const auto firstEdge = [](float position, float dir, int tile) {
        if (std::abs(dir) < 1.0e-8f) return FLT_MAX;
        return (static_cast<float>(tile + (dir >= 0.0f ? 1 : 0)) * kTileSize - position) / dir;
    };
    float nextX = firstEdge(origin.x, direction.x, tx), nextZ = firstEdge(origin.z, direction.z, tz);
    const float strideX = nextX == FLT_MAX ? 0.0f : kTileSize / std::abs(direction.x), strideZ = nextZ == FLT_MAX ? 0.0f : kTileSize / std::abs(direction.z);
    float entered = 0.0f;
    while (entered <= best) {
        for (const Triangle& triangle : TileAt(tx, tz).triangles) {
            if (!triangle.blocksView) continue;
            // Moller-Trumbore（両面）。
            const XMVECTOR p0 = XMLoadFloat3(&triangle.p[0]);
            const XMVECTOR e1 = XMVectorSubtract(XMLoadFloat3(&triangle.p[1]), p0), e2 = XMVectorSubtract(XMLoadFloat3(&triangle.p[2]), p0);
            const XMVECTOR pv = XMVector3Cross(d, e2);
            const float determinant = XMVectorGetX(XMVector3Dot(e1, pv));
            if (std::abs(determinant) < 1.0e-12f) continue;
            const XMVECTOR tv = XMVectorSubtract(o, p0);
            const float u = XMVectorGetX(XMVector3Dot(tv, pv)) / determinant;
            if (u < 0.0f || u > 1.0f) continue;
            const XMVECTOR qv = XMVector3Cross(tv, e1);
            const float v = XMVectorGetX(XMVector3Dot(d, qv)) / determinant;
            if (v < 0.0f || u + v > 1.0f) continue;
            const float t = XMVectorGetX(XMVector3Dot(e2, qv)) / determinant;
            if (t > 1.0e-4f && t < best) best = t;
        }
        if (nextX == FLT_MAX && nextZ == FLT_MAX) break;  // 真上・真下
        if (nextX < nextZ) {
            entered = nextX;
            nextX += strideX;
            tx += stepX;
        } else {
            entered = nextZ;
            nextZ += strideZ;
            tz += stepZ;
        }
    }
    return best;
}

}  // namespace tg::character
