#include "building/Evaluator.h"

#include "building/Surface.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <iterator>
#include <unordered_map>

namespace tg::building {
namespace {

Vec3 operator+(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator*(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
Vec3 operator-(const Vec3& a) { return {-a.x, -a.y, -a.z}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

// これより小さい区画・余白は作らない（m）。
constexpr float kMinSize = 1e-4f;

// ステートレスなハッシュ（splitmix64 の仕上げ）。
uint64_t HashMix(uint64_t value) {
    value += 0x9E3779B97F4A7C15ull;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
    return value ^ (value >> 31);
}

uint64_t HashCombine(uint64_t a, uint64_t b) {
    return HashMix(a ^ HashMix(b));
}

// 0 以上 1 未満。
float Random01(uint64_t seed, uint64_t key) {
    return static_cast<float>(HashCombine(seed, key) >> 40) / static_cast<float>(1ull << 24);
}

// 面を作る。表の向きは axisX × axisY。
Shape MakeFace(const Shape& parent, uint64_t id, const Vec3& origin, const Vec3& axisX, const Vec3& axisY, float sizeX,
               float sizeY) {
    Shape face = parent;  // タグ、マテリアル、UV の付け方を引き継ぐ
    face.id = id;
    face.origin = origin;
    face.axisX = axisX;
    face.axisY = axisY;
    face.axisZ = Cross(axisX, axisY);
    face.size = Vec3{sizeX, sizeY, 0.0f};
    face.taper[0] = face.taper[1] = 0.0f;
    face.polygon.clear();
    face.round = false;
    face.dome = 0;
    face.topScale = 1.0f;
    face.atlasValid = false;
    return face;
}

// 部品の中で作る形状の ID。親の ID・ノードの ID から作った base に、作った順の番号を混ぜる。
struct IdCounter {
    uint64_t base = 0;
    uint64_t next = 1;
    uint64_t Next() { return HashCombine(base, next++); }
};

// 箱（立体）を足す。3 軸が左手系なら X を反転して右手系に直す（面の表裏を保つため）。
// 大きさの無い箱は作らないが、ID の番号は進める（ほかの箱の ID を動かさないため）。
void AddBox(ShapeSet& out, const Shape& parent, IdCounter& ids, Vec3 origin, Vec3 axisX, const Vec3& axisY,
            const Vec3& axisZ, const Vec3& size, const char* tag) {
    const uint64_t id = ids.Next();
    if (size.x <= kMinSize || size.y <= kMinSize || size.z <= kMinSize) return;
    if (Dot(Cross(axisX, axisY), axisZ) < 0.0f) {
        origin = origin + axisX * size.x;
        axisX = -axisX;
    }
    Shape box = parent;
    box.id = id;
    box.origin = origin;
    box.axisX = axisX;
    box.axisY = axisY;
    box.axisZ = axisZ;
    box.size = size;
    box.taper[0] = box.taper[1] = 0.0f;
    box.polygon.clear();
    box.round = false;
    box.dome = 0;
    box.topScale = 1.0f;
    box.atlasValid = false;
    if (tag != nullptr) box.tag = tag;
    out.push_back(std::move(box));
}

// 手すりの厚み（m）。
constexpr float kRailThickness = 0.08f;
// 隔て板の厚み（m）。
constexpr float kDividerThickness = 0.05f;

// 手すり・柵を 1 辺ぶん足す。start から along の向きへ length、up の向きへ height、across の向きへ thickness。
// type 0: パネル（1 枚の板）/ 1: 縦格子（笠木 + 桟）。
void AddFence(ShapeSet& out, const Shape& parent, IdCounter& ids, const Vec3& start, const Vec3& along, float length,
              const Vec3& across, float thickness, const Vec3& up, float height, int type, float pitch) {
    if (length <= kMinSize || height <= kMinSize) return;
    if (type == 0) {
        AddBox(out, parent, ids, start, along, across, up, Vec3{length, thickness, height}, "rail");
        return;
    }
    const float cap = std::min(0.05f, height);
    AddBox(out, parent, ids, start + up * (height - cap), along, across, up, Vec3{length, thickness, cap}, "rail");
    const float bar = std::min(0.04f, length);
    const int count = std::clamp(static_cast<int>(std::lround(length / std::max(pitch, 0.02f))), 1, 4000);
    for (int i = 0; i <= count; ++i) {
        const float x = (length - bar) * static_cast<float>(i) / static_cast<float>(count);
        AddBox(out, parent, ids, start + along * x, along, across, up, Vec3{bar, thickness, height - cap}, "rail");
    }
}

// 多角形の符号付き面積。正なら反時計回り。
float PolygonArea(const std::vector<Vec2>& points) {
    float area = 0.0f;
    for (size_t i = 0; i < points.size(); ++i) {
        const Vec2& a = points[i];
        const Vec2& b = points[(i + 1) % points.size()];
        area += a.x * b.y - b.x * a.y;
    }
    return area * 0.5f;
}

bool PointInPolygon(const std::vector<Vec2>& points, float px, float py) {
    bool inside = false;
    for (size_t i = 0, k = points.size() - 1; i < points.size(); k = i++) {
        const Vec2& a = points[i];
        const Vec2& b = points[k];
        if ((a.y > py) != (b.y > py) && px < (b.x - a.x) * (py - a.y) / (b.y - a.y) + a.x) inside = !inside;
    }
    return inside;
}

// 多角形（反時計回り）を三角形に割る（耳の切り落とし）。へこんだ形も扱う。戻り値は頂点の番号の 3 つ組。
std::vector<uint32_t> Triangulate(const std::vector<Vec2>& points) {
    std::vector<uint32_t> result;
    std::vector<uint32_t> remaining(points.size());
    for (size_t i = 0; i < remaining.size(); ++i) remaining[i] = static_cast<uint32_t>(i);
    auto cross = [&](uint32_t a, uint32_t b, uint32_t c) {
        return (points[b].x - points[a].x) * (points[c].y - points[a].y) -
               (points[b].y - points[a].y) * (points[c].x - points[a].x);
    };
    constexpr float kEpsilon = 1e-7f;
    bool clipped = true;
    while (remaining.size() > 3 && clipped) {
        clipped = false;
        const size_t count = remaining.size();
        for (size_t i = 0; i < count; ++i) {
            const uint32_t a = remaining[(i + count - 1) % count], b = remaining[i], c = remaining[(i + 1) % count];
            const float turn = cross(a, b, c);
            if (std::abs(turn) <= kEpsilon) {
                // 一直線上の頂点は、三角形を作らずに取り除く。
                remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(i));
                clipped = true;
                break;
            }
            if (turn < 0.0f) continue;  // へこんだ角は耳にならない
            bool contains = false;
            for (const uint32_t other : remaining) {
                if (other == a || other == b || other == c) continue;
                if (cross(a, b, other) >= 0.0f && cross(b, c, other) >= 0.0f && cross(c, a, other) >= 0.0f) {
                    contains = true;
                    break;
                }
            }
            if (contains) continue;
            result.insert(result.end(), {a, b, c});
            remaining.erase(remaining.begin() + static_cast<std::ptrdiff_t>(i));
            clipped = true;
            break;
        }
    }
    // 残り（3 点か、自己交差などで割れなかった部分）は扇形にする。面積の無い三角形は作らない。
    for (size_t i = 1; i + 1 < remaining.size(); ++i) {
        if (cross(remaining[0], remaining[i], remaining[i + 1]) > kEpsilon) {
            result.insert(result.end(), {remaining[0], remaining[i], remaining[i + 1]});
        }
    }
    return result;
}

// 多角形の面を作る。points は (origin, axisX, axisY) の座標（反時計回り）。
// 外接する矩形の角を origin にして、頂点を詰め直す。
Shape MakePolygonFace(const Shape& parent, uint64_t id, const Vec3& origin, const Vec3& axisX, const Vec3& axisY,
                      std::vector<Vec2> points) {
    float minX = FLT_MAX, minY = FLT_MAX, maxX = -FLT_MAX, maxY = -FLT_MAX;
    for (const Vec2& p : points) {
        minX = std::min(minX, p.x);
        minY = std::min(minY, p.y);
        maxX = std::max(maxX, p.x);
        maxY = std::max(maxY, p.y);
    }
    for (Vec2& p : points) {
        p.x -= minX;
        p.y -= minY;
    }
    Shape face = MakeFace(parent, id, origin + axisX * minX + axisY * minY, axisX, axisY, maxX - minX, maxY - minY);
    face.polygon = std::move(points);
    return face;
}

// 立体の側面（外向き）。縦（面の Y）は立体の Z。
// 箱は 4 面、多角形の柱は辺ごとに 1 面。どちらも index に辺の番号が入る。
void SideFaces(const Shape& v, uint64_t nodeId, ShapeSet& out) {
    const Vec3 x = v.axisX, y = v.axisY, z = v.axisZ;
    const Vec3 o = v.origin;
    const uint64_t base = HashCombine(v.id, nodeId);
    if (v.IsPolygon()) {
        const size_t count = v.polygon.size();
        for (size_t i = 0; i < count; ++i) {
            const Vec2& a = v.polygon[i];
            const Vec2& b = v.polygon[(i + 1) % count];
            const float dx = b.x - a.x, dy = b.y - a.y;
            const float length = std::sqrt(dx * dx + dy * dy);
            if (length <= kMinSize) continue;
            const Vec3 direction = (x * dx + y * dy) * (1.0f / length);
            // 上面（5）・下面（6）の番号と重ならないよう、辺は 100 から数える。
            Shape face = MakeFace(v, HashCombine(base, 100 + i), o + x * a.x + y * a.y, direction, z, length, v.size.z);
            // タグは、外向きの法線にいちばん近い向きにする（正面は -Y）。
            const float normalX = Dot(face.axisZ, x), normalY = Dot(face.axisZ, y);
            face.tag = (std::abs(normalY) >= std::abs(normalX)) ? (normalY < 0.0f ? "front" : "back")
                                                                : (normalX > 0.0f ? "right" : "left");
            face.index = static_cast<int>(i);
            face.count = static_cast<int>(count);
            out.push_back(std::move(face));
        }
        return;
    }
    struct Side {
        const char* tag;
        Vec3 origin;
        Vec3 axisX;
        float width;
        Vec3 inward;   // 面の内側（立体の中心）への向き
        float lean;    // 上辺が内側へ寄る距離（先細りのとき）
    };
    // 先細り: 上面が中心へ縮むぶん、側面は内側へ倒れた台形（尖るなら三角形）になる。
    const float topScale = std::clamp(v.topScale, 0.0f, 1.0f);
    const float leanX = v.size.x * (1.0f - topScale) * 0.5f, leanY = v.size.y * (1.0f - topScale) * 0.5f;
    const Side sides[] = {
        {"front", o, x, v.size.x, y, leanY},                                          // 法線 -Y
        {"right", o + x * v.size.x, y, v.size.y, -x, leanX},                          // 法線 +X
        {"back", o + x * v.size.x + y * v.size.y, -x, v.size.x, -y, leanY},           // 法線 +Y
        {"left", o + y * v.size.y, -y, v.size.y, x, leanX},                           // 法線 -X
    };
    for (size_t i = 0; i < 4; ++i) {
        const float slant = std::sqrt(v.size.z * v.size.z + sides[i].lean * sides[i].lean);
        const Vec3 up = (slant > kMinSize) ? (z * v.size.z + sides[i].inward * sides[i].lean) * (1.0f / slant) : z;
        Shape face = MakeFace(v, HashCombine(base, i + 1), sides[i].origin, sides[i].axisX, up, sides[i].width, slant);
        // 上辺は、隣の面が倒れるぶん左右から縮む。
        face.taper[0] = face.taper[1] = (i % 2 == 0) ? leanX : leanY;
        face.tag = sides[i].tag;
        face.index = static_cast<int>(i);
        face.count = 4;
        out.push_back(std::move(face));
    }
}

Shape TopFace(const Shape& v, uint64_t nodeId) {
    // 先細りの立体は、上面が中心へ縮む（多角形の柱は縮めない）。
    const float topScale = v.IsPolygon() ? 1.0f : std::clamp(v.topScale, 0.0f, 1.0f);
    const float leanX = v.size.x * (1.0f - topScale) * 0.5f, leanY = v.size.y * (1.0f - topScale) * 0.5f;
    Shape face = MakeFace(v, HashCombine(HashCombine(v.id, nodeId), 5),
                          v.origin + v.axisZ * v.size.z + v.axisX * leanX + v.axisY * leanY, v.axisX, v.axisY,
                          v.size.x * topScale, v.size.y * topScale);
    face.polygon = v.polygon;
    face.tag = "top";
    return face;
}

Shape BottomFace(const Shape& v, uint64_t nodeId) {
    Shape face = MakeFace(v, HashCombine(HashCombine(v.id, nodeId), 6), v.origin, v.axisY, v.axisX, v.size.y, v.size.x);
    // X と Y を入れ替えた座標で、逆順に並べると反時計回りのままになる。
    for (auto point = v.polygon.rbegin(); point != v.polygon.rend(); ++point) face.polygon.push_back(Vec2{point->y, point->x});
    face.tag = "bottom";
    return face;
}

float ParamFloat(const Node& node, const char* name) {
    const int index = node.def->FindParam(name);
    return (index >= 0) ? node.params[static_cast<size_t>(index)].f : 0.0f;
}

int ParamInt(const Node& node, const char* name) {
    const int index = node.def->FindParam(name);
    return (index >= 0) ? node.params[static_cast<size_t>(index)].i : 0;
}

const std::string& ParamText(const Node& node, const char* name) {
    static const std::string empty;
    const int index = node.def->FindParam(name);
    return (index >= 0) ? node.params[static_cast<size_t>(index)].text : empty;
}

// 円柱の周の分割数。
constexpr int kCylinderSegments = 20;
// ドームの、底から頂点までの分割数（球はこの 2 倍）。
constexpr int kDomeBands = 5;

// 円柱（断面が size.x × size.y の楕円、軸が Z）の周の長さ（m）。
float CylinderCircumference(const Shape& shape) {
    return 3.14159265f * (shape.size.x + shape.size.y) * 0.5f;
}

// ドーム・球の、底（球は下の極）から頂点までの表面に沿った長さ（m）。楕円の弧の近似。
float DomeMeridian(const Shape& shape) {
    const float radius = (shape.size.x + shape.size.y) * 0.25f;
    const float rise = (shape.dome == 2) ? shape.size.z * 0.5f : shape.size.z;
    const float quarter = 1.5707963f * std::sqrt((radius * radius + rise * rise) * 0.5f);
    return (shape.dome == 2) ? quarter * 2.0f : quarter;
}

// ベイク用の UV で、形状 1 つが占める大きさ（m）。
// 円柱は、側面を開いた帯・上面・下面を横に並べた 1 つの矩形にする。
void AtlasSize(const Shape& shape, float& width, float& height) {
    if (!shape.IsFace() && shape.round && shape.dome != 0) {
        // ドーム・球は、周 × 子午線の帯 1 枚。
        width = CylinderCircumference(shape);
        height = DomeMeridian(shape);
    } else if (!shape.IsFace() && shape.round) {
        width = CylinderCircumference(shape) + shape.size.x * 2.0f;
        height = std::max(shape.size.z, shape.size.y);
    } else {
        width = shape.size.x;
        height = shape.size.y;
    }
}

// 円柱を三角形にする。側面は滑らかな法線、上下は平らな蓋。
void AppendCylinder(BuildingMesh& mesh, const Shape& v, bool withBakeUvs) {
    const Vec3 x = v.axisX, y = v.axisY, z = v.axisZ;
    const float a = v.size.x * 0.5f, b = v.size.y * 0.5f, h = v.size.z;
    const Vec3 center = v.origin + x * a + y * b;
    const float circumference = CylinderCircumference(v);
    float atlasWidth = 1.0f, atlasHeight = 1.0f;
    AtlasSize(v, atlasWidth, atlasHeight);
    const float du = v.atlasRect[2] - v.atlasRect[0], dv = v.atlasRect[3] - v.atlasRect[1];

    auto push = [&](const Vec3& p, const Vec3& n, const Vec3& tangent, float handedness, float u, float vv, float bakeX,
                    float bakeY) {
        renderer::MeshVertex vertex;
        vertex.position = {p.x, p.y, p.z};
        vertex.normal = {n.x, n.y, n.z};
        vertex.tangent = {tangent.x, tangent.y, tangent.z, handedness};
        vertex.uv = {u * v.uvScale[0] + v.uvOffset[0], vv * v.uvScale[1] + v.uvOffset[1]};
        mesh.vertices.push_back(vertex);
        if (withBakeUvs) {
            // bakeX / bakeY は矩形の中の位置（m）。
            DirectX::XMFLOAT2 bake{0.0f, 0.0f};
            if (v.atlasValid) {
                bake.x = v.atlasRect[0] + bakeX / atlasWidth * du;
                bake.y = v.atlasRect[1] + bakeY / atlasHeight * dv;
            }
            mesh.bakeUvs.push_back(bake);
        }
        mesh.boundsMin = {std::min(mesh.boundsMin.x, p.x), std::min(mesh.boundsMin.y, p.y), std::min(mesh.boundsMin.z, p.z)};
        mesh.boundsMax = {std::max(mesh.boundsMax.x, p.x), std::max(mesh.boundsMax.y, p.y), std::max(mesh.boundsMax.z, p.z)};
    };
    auto normalize = [](const Vec3& value) {
        const float length = std::sqrt(Dot(value, value));
        return (length > 0.0f) ? value * (1.0f / length) : value;
    };
    const bool fit = v.uvMode == 2;

    if (v.dome != 0) {
        // ドーム（緯度 0〜90 度）か球（-90〜90 度）。緯度の輪を積む。U は周、V は子午線に沿う。底の蓋は作らない。
        const bool sphere = v.dome == 2;
        const int bands = sphere ? kDomeBands * 2 : kDomeBands;
        const float rise = sphere ? h * 0.5f : h;
        const float baseHeight = sphere ? h * 0.5f : 0.0f;
        const float meridian = DomeMeridian(v);
        const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
        for (int band = 0; band <= bands; ++band) {
            const float fraction = static_cast<float>(band) / static_cast<float>(bands);  // 0: 底、1: 頂点
            const float latitude = sphere ? (fraction - 0.5f) * 3.14159265f : fraction * 1.5707963f;
            const float cosLat = std::cos(latitude), sinLat = std::sin(latitude);
            for (int i = 0; i <= kCylinderSegments; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(kCylinderSegments);
                const float angle = t * 6.2831853f;
                const float c = std::cos(angle), s = std::sin(angle);
                const Vec3 p = center + x * (a * cosLat * c) + y * (b * cosLat * s) + z * (baseHeight + rise * sinLat);
                // 楕円体の法線は、各軸の半径で割った向き。
                const Vec3 normal = normalize(x * (cosLat * c / a) + y * (cosLat * s / b) + z * (sinLat / rise));
                const Vec3 tangent = normalize(x * (-a * s) + y * (b * c));
                push(p, normal, tangent, -1.0f, fit ? t : t * circumference, fit ? 1.0f - fraction : -fraction * meridian,
                     t * circumference, (1.0f - fraction) * meridian);
            }
        }
        const uint32_t ring = static_cast<uint32_t>(kCylinderSegments) + 1;
        for (uint32_t band = 0; band < static_cast<uint32_t>(bands); ++band) {
            for (uint32_t i = 0; i < static_cast<uint32_t>(kCylinderSegments); ++i) {
                const uint32_t b0 = first + band * ring + i, b1 = b0 + 1, t0 = b0 + ring, t1 = t0 + 1;
                // 極に接する帯は、輪が 1 点に縮むので三角形 1 枚にする。
                if (!(sphere && band == 0)) {
                    for (const uint32_t index : {b0, b1, t1}) mesh.indices.push_back(index);
                }
                if (band + 1 != static_cast<uint32_t>(bands)) {
                    for (const uint32_t index : {b0, t1, t0}) mesh.indices.push_back(index);
                }
            }
        }
        return;
    }

    // 側面: 下と上の輪。U は周に沿い、V は下向き。継ぎ目の頂点は 2 つ持つ。
    // 先細りなら上の輪を縮め、法線を上へ傾ける。
    const float topScale = std::clamp(v.topScale, 0.0f, 1.0f);
    const float lean = (a + b) * 0.5f * (1.0f - topScale);
    const uint32_t side = static_cast<uint32_t>(mesh.vertices.size());
    for (int i = 0; i <= kCylinderSegments; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kCylinderSegments);
        const float angle = t * 6.2831853f;
        const float c = std::cos(angle), s = std::sin(angle);
        const Vec3 p = center + x * (a * c) + y * (b * s);
        const Vec3 top = center + x * (a * c * topScale) + y * (b * s * topScale) + z * h;
        const Vec3 normal = normalize(normalize(x * (b * c) + y * (a * s)) * h + z * lean);
        const Vec3 tangent = normalize(x * (-a * s) + y * (b * c));
        const float u = fit ? t : t * circumference;
        push(p, normal, tangent, -1.0f, u, fit ? 1.0f : 0.0f, t * circumference, h);
        push(top, normal, tangent, -1.0f, u, fit ? 0.0f : -h, t * circumference, 0.0f);
    }
    const bool pointed = topScale <= 1e-3f;
    for (uint32_t i = 0; i < static_cast<uint32_t>(kCylinderSegments); ++i) {
        const uint32_t b0 = side + i * 2, t0 = b0 + 1, b1 = b0 + 2, t1 = b0 + 3;
        for (const uint32_t index : {b0, b1, t1}) mesh.indices.push_back(index);
        if (!pointed) {
            for (const uint32_t index : {b0, t1, t0}) mesh.indices.push_back(index);
        }
    }

    // 蓋: 中心 + 輪。上は +Z、下は -Z を向く。
    for (int cap = 0; cap < 2; ++cap) {
        const bool top = cap == 0;
        if (top && pointed) continue;  // 尖った先に蓋は無い
        const float capScale = top ? topScale : 1.0f;
        const Vec3 normal = top ? z : -z;
        const Vec3 base = top ? z * h : Vec3{};
        const float bakeOffset = circumference + (top ? 0.0f : v.size.x);
        auto capVertex = [&](float lx, float ly) {
            const Vec3 p = v.origin + x * lx + y * ly + base;
            float u = 0.0f, vv = 0.0f;
            switch (v.uvMode) {
                case 1:
                    u = lx;
                    vv = v.size.y - ly;
                    break;
                case 2:
                    u = lx / v.size.x;
                    vv = 1.0f - ly / v.size.y;
                    break;
                default:
                    u = Dot(p, x);
                    vv = -Dot(p, y);
                    break;
            }
            push(p, normal, x, top ? -1.0f : 1.0f, u, vv, bakeOffset + lx, v.size.y - ly);
        };
        const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
        capVertex(a, b);
        for (int i = 0; i <= kCylinderSegments; ++i) {
            const float angle = static_cast<float>(i) / static_cast<float>(kCylinderSegments) * 6.2831853f;
            capVertex(a + a * capScale * std::cos(angle), b + b * capScale * std::sin(angle));
        }
        for (uint32_t i = 0; i < static_cast<uint32_t>(kCylinderSegments); ++i) {
            const uint32_t r0 = first + 1 + i, r1 = r0 + 1;
            if (top) {
                for (const uint32_t index : {first, r0, r1}) mesh.indices.push_back(index);
            } else {
                for (const uint32_t index : {first, r1, r0}) mesh.indices.push_back(index);
            }
        }
    }
}

// 面をテクスチャの上に重ならないよう並べ、atlasRect を書き込む（棚詰め）。
// 入りきらなければ、入るまでテクセル密度を下げる。それでも入らなければ割り付けない。
// fill なら、逆に入るかぎり密度を上げて、テクスチャをなるべく埋める。
void PackAtlas(ShapeSet& faces, float density, int resolution, int padding, bool share, bool fill) {
    for (Shape& face : faces) face.atlasValid = false;
    // 並べる矩形。重ねるときは、同じマテリアル・同じ大きさの面が 1 つの矩形を使う。
    struct Item {
        float width = 0.0f;   // m
        float height = 0.0f;  // m
        size_t order = 0;
        int rect[4] = {0, 0, 0, 0};  // ピクセル
    };
    std::vector<Item> items;
    std::vector<size_t> itemOfFace(faces.size(), SIZE_MAX);
    std::unordered_map<uint64_t, size_t> shared;
    for (size_t i = 0; i < faces.size(); ++i) {
        const Shape& face = faces[i];
        if (face.size.x <= kMinSize || face.size.y <= kMinSize) continue;
        if (share) {
            uint64_t key = 1469598103934665603ull;
            for (const char c : face.material) key = (key ^ static_cast<unsigned char>(c)) * 1099511628211ull;
            for (const float value : {face.size.x, face.size.y, face.size.z, face.taper[0], face.taper[1]}) {
                key = HashCombine(key, static_cast<uint64_t>(std::llround(value * 1000.0f)));
            }
            const auto [found, inserted] = shared.try_emplace(key, items.size());
            itemOfFace[i] = found->second;
            if (!inserted) continue;
        } else {
            itemOfFace[i] = items.size();
        }
        Item item;
        AtlasSize(face, item.width, item.height);
        item.order = items.size();
        items.push_back(item);
    }
    if (items.empty()) return;

    // 高い順（同じなら広い順、元の順）に棚へ詰める。
    std::vector<size_t> sorted(items.size());
    for (size_t i = 0; i < sorted.size(); ++i) sorted[i] = i;
    std::sort(sorted.begin(), sorted.end(), [&](size_t a, size_t b) {
        if (items[a].height != items[b].height) return items[a].height > items[b].height;
        if (items[a].width != items[b].width) return items[a].width > items[b].width;
        return items[a].order < items[b].order;
    });
    auto tryPack = [&](float pixelsPerMetre) {
        int x = padding, y = padding, rowHeight = 0;
        for (const size_t index : sorted) {
            Item& item = items[index];
            const int w = std::max(1, static_cast<int>(std::ceil(item.width * pixelsPerMetre)));
            const int h = std::max(1, static_cast<int>(std::ceil(item.height * pixelsPerMetre)));
            if (w + padding * 2 > resolution) return false;
            if (x + w + padding > resolution) {
                x = padding;
                y += rowHeight + padding;
                rowHeight = 0;
            }
            if (y + h + padding > resolution) return false;
            item.rect[0] = x;
            item.rect[1] = y;
            item.rect[2] = x + w;
            item.rect[3] = y + h;
            x += w + padding;
            rowHeight = std::max(rowHeight, h);
        }
        return true;
    };
    float pixelsPerMetre = std::max(density, 0.01f);
    bool packed = false;
    for (int attempt = 0; attempt < 200 && !packed; ++attempt) {
        packed = tryPack(pixelsPerMetre);
        if (!packed) pixelsPerMetre *= 0.92f;
    }
    if (!packed) return;
    if (fill) {
        // 入らなくなる手前まで密度を上げる。最後に、入った密度で詰め直す。
        float best = pixelsPerMetre;
        for (int attempt = 0; attempt < 200 && tryPack(best * 1.04f); ++attempt) best *= 1.04f;
        tryPack(best);
    }

    const float scale = 1.0f / static_cast<float>(resolution);
    for (size_t i = 0; i < faces.size(); ++i) {
        if (itemOfFace[i] == SIZE_MAX) continue;
        const Item& item = items[itemOfFace[i]];
        faces[i].atlasValid = true;
        for (int k = 0; k < 4; ++k) faces[i].atlasRect[k] = static_cast<float>(item.rect[k]) * scale;
    }
}

// 上から見た点の並び（建物の座標の x, z）から、敷地の面を作る。面積が無ければ何も足さない。
void AddLot(ShapeSet& out, const std::vector<Point2>& source, uint64_t id) {
    // 面の座標は X が +X、Y が奥（-Z）なので、z の大きい側（正面）が Y = 0 になる。
    float minX = FLT_MAX, maxZ = -FLT_MAX;
    for (const Point2& p : source) {
        minX = std::min(minX, p.x);
        maxZ = std::max(maxZ, p.z);
    }
    std::vector<Vec2> points;
    for (const Point2& p : source) {
        const Vec2 local{p.x - minX, maxZ - p.z};
        // 同じ場所が続く頂点は 1 つにまとめる。
        if (!points.empty() && std::abs(points.back().x - local.x) <= kMinSize && std::abs(points.back().y - local.y) <= kMinSize) {
            continue;
        }
        points.push_back(local);
    }
    if (points.size() < 3) return;
    // 描いた向きがどちらでも、反時計回りに揃える。
    const float area = PolygonArea(points);
    if (std::abs(area) <= kMinSize) return;
    if (area < 0.0f) std::reverse(points.begin(), points.end());
    Shape blank;
    blank.tag = "lot";
    out.push_back(MakePolygonFace(blank, id, Vec3{minX, 0.0f, maxZ}, Vec3{1.0f, 0.0f, 0.0f}, Vec3{0.0f, 0.0f, -1.0f}, std::move(points)));
}

// 楕円（squareness 2）から角の丸い長方形まで。正面の中央（+Z）から始めて、辺の長さがほぼ揃うように割る。
std::vector<Point2> OvalPoints(float width, float depth, float squareness, int segments) {
    constexpr int kFine = 4096;
    std::vector<Point2> fine(kFine + 1);
    std::vector<float> length(kFine + 1, 0.0f);
    const float power = 2.0f / std::max(squareness, 2.0f);
    for (int i = 0; i <= kFine; ++i) {
        const float angle = 6.2831853f * static_cast<float>(i) / kFine;
        const float s = std::sin(angle), c = std::cos(angle);
        fine[static_cast<size_t>(i)] = Point2{std::copysign(std::pow(std::abs(s), power), s) * width * 0.5f,
                                              std::copysign(std::pow(std::abs(c), power), c) * depth * 0.5f};
        if (i == 0) continue;
        const Point2 &a = fine[static_cast<size_t>(i) - 1], &b = fine[static_cast<size_t>(i)];
        length[static_cast<size_t>(i)] = length[static_cast<size_t>(i) - 1] + std::hypot(b.x - a.x, b.z - a.z);
    }
    std::vector<Point2> points;
    size_t at = 0;
    for (int i = 0; i < segments; ++i) {
        const float target = length.back() * static_cast<float>(i) / static_cast<float>(segments);
        while (at + 1 < fine.size() - 1 && length[at + 1] <= target) ++at;
        const float t = (target - length[at]) / std::max(length[at + 1] - length[at], 1e-6f);
        points.push_back(Point2{fine[at].x + (fine[at + 1].x - fine[at].x) * t, fine[at].z + (fine[at + 1].z - fine[at].z) * t});
    }
    return points;
}

// 面の輪郭を一周する線。距離は、面の origin にいちばん近い角からではなく、輪郭の最初の頂点から測る。
struct Outline {
    std::vector<Vec2> points;    // 反時計回り（面の座標）
    std::vector<float> start;    // 各頂点までの長さ
    std::vector<Vec2> normal;    // 各辺の外向き
    float length = 0.0f;
};

Outline MakeOutline(const Shape& face) {
    Outline outline;
    std::vector<Vec2> source = face.polygon;
    if (source.empty()) source = {{0.0f, 0.0f}, {face.size.x, 0.0f}, {face.size.x, face.size.y}, {0.0f, face.size.y}};
    for (size_t i = 0; i < source.size(); ++i) {
        const Vec2& a = source[i];
        const Vec2& b = source[(i + 1) % source.size()];
        const float dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
        if (length <= kMinSize) continue;
        outline.points.push_back(a);
        outline.start.push_back(outline.length);
        outline.normal.push_back(Vec2{dy / length, -dx / length});
        outline.length += length;
    }
    return outline;
}

// 角で隣り合う辺を外へずらしたときの交点への向き（どちらの辺からも距離 1）。鋭い角では伸ばしすぎない。
Vec2 Miter(const Vec2& a, const Vec2& b) {
    const float denominator = std::max(1.0f + a.x * b.x + a.y * b.y, 0.25f);
    return Vec2{(a.x + b.x) / denominator, (a.y + b.y) / denominator};
}

void EvaluateSweep(const Node& node, const ShapeSet& input, const EvaluateOptions& options, std::vector<ShapeSet>& outputs) {
    std::vector<Vec2> profile;
    for (const Point2& p : ParsePoints(ParamText(node, "profile"))) {
        if (profile.empty() || std::hypot(p.x - profile.back().x, p.z - profile.back().y) > 0.001f) profile.push_back(Vec2{p.x, p.z});
    }
    bool closed = ParamInt(node, "closed") == 0;
    if (closed && profile.size() > 1 && std::hypot(profile.front().x - profile.back().x, profile.front().y - profile.back().y) <= 0.001f) {
        profile.pop_back();
    }
    if (profile.size() < (closed ? 3u : 2u)) return;
    if (closed && PolygonArea(profile) < 0.0f) std::reverse(profile.begin(), profile.end());
    const size_t edges = closed ? profile.size() : profile.size() - 1;
    const float from = std::clamp(ParamFloat(node, "start"), 0.0f, 1.0f), to = std::clamp(ParamFloat(node, "end"), 0.0f, 1.0f);
    if (to - from <= 1e-4f) return;
    const bool partial = from > 0.0f || to < 1.0f;

    for (const Shape& shape : input) {
        if (!shape.IsFace() || shape.IsTapered()) continue;
        const Outline outline = MakeOutline(shape);
        const size_t count = outline.points.size();
        if (count < 3) continue;
        // 外形（BuildHull）は立体から作るので、輪の形を表せない。面を入れて、外形を作らないように知らせる。
        if (options.masses != nullptr) options.masses->push_back(shape);
        const uint64_t base = HashCombine(shape.id, node.id);
        const float begin = from * outline.length, finish = to * outline.length;
        // 面の座標の点（輪郭の点 + 外へのずれ）と高さを、建物の座標へ。
        const auto place = [&](const Vec2& p, const Vec2& out, const Vec2& at) {
            return shape.origin + shape.axisX * (p.x + out.x * at.x) + shape.axisY * (p.y + out.y * at.x) + shape.axisZ * at.y;
        };
        for (size_t i = 0; i < count; ++i) {
            const size_t next = (i + 1) % count;
            const float edgeStart = outline.start[i];
            const float edgeLength = ((next == 0) ? outline.length : outline.start[next]) - edgeStart;
            const float a = std::max(begin, edgeStart), b = std::min(finish, edgeStart + edgeLength);
            if (b - a <= kMinSize) continue;
            const Vec2 n = outline.normal[i];
            const Vec2 along{-n.y, n.x};
            const auto pointAt = [&](float s) {
                return Vec2{outline.points[i].x + along.x * (s - edgeStart), outline.points[i].y + along.y * (s - edgeStart)};
            };
            // 途中で切った端は、辺にまっすぐ切る。頂点で切ったときも同じ。
            const bool cutStart = partial && a <= begin + kMinSize, cutEnd = partial && b >= finish - kMinSize;
            const Vec2 startPoint = pointAt(a), endPoint = pointAt(b);
            const bool atStart = a <= edgeStart + kMinSize, atEnd = b >= edgeStart + edgeLength - kMinSize;
            const Vec2 startOut = (cutStart || !atStart) ? n : Miter(outline.normal[(i + count - 1) % count], n);
            const Vec2 endOut = (cutEnd || !atEnd) ? n : Miter(n, outline.normal[next]);
            const Vec3 u = shape.axisX * along.x + shape.axisY * along.y;
            const Vec3 out = shape.axisX * n.x + shape.axisY * n.y;
            for (size_t k = 0; k < edges; ++k) {
                const Vec2 &p = profile[k], &q = profile[(k + 1) % profile.size()];
                const float dr = q.x - p.x, dz = q.y - p.y, height = std::hypot(dr, dz);
                const Vec3 up = out * (dr / height) + shape.axisZ * (dz / height);
                const Vec3 origin = shape.origin + shape.axisX * startPoint.x + shape.axisY * startPoint.y + out * p.x + shape.axisZ * p.y;
                const auto x = [&](const Vec2& point, const Vec2& offset, const Vec2& at) {
                    return Dot(place(point, offset, at) + origin * -1.0f, u);
                };
                float x0 = x(startPoint, startOut, p), x1 = x(endPoint, endOut, p), x2 = x(endPoint, endOut, q), x3 = x(startPoint, startOut, q);
                // 内側へ寄せすぎて裏返った辺は、1 点に潰す。
                if (x1 < x0) x0 = x1 = (x0 + x1) * 0.5f;
                if (x2 < x3) x3 = x2 = (x2 + x3) * 0.5f;
                if (x1 - x0 <= kMinSize && x2 - x3 <= kMinSize) continue;
                const uint64_t id = HashCombine(HashCombine(base, i + 1), k + 1);
                Shape face;
                if (std::abs(x0 - x3) < 1e-3f && std::abs(x1 - x2) < 1e-3f) {
                    // 矩形なら、分割や部品の取り付けができる面にする。
                    face = MakeFace(shape, id, origin + u * x0, u, up, x1 - x0, height);
                } else {
                    std::vector<Vec2> corners{{x0, 0.0f}};
                    if (x1 - x0 > kMinSize) corners.push_back({x1, 0.0f});
                    corners.push_back({x2, height});
                    if (x2 - x3 > kMinSize) corners.push_back({x3, height});
                    face = MakePolygonFace(shape, id, origin, u, up, std::move(corners));
                }
                const float rise = Dot(face.axisZ, shape.axisZ);
                const size_t slot = (rise > 0.5f) ? 1 : (rise < -0.5f) ? 3 : 2;
                face.tag = (slot == 1) ? "top" : (slot == 3) ? "bottom" : "side";
                face.index = static_cast<int>(k);
                face.count = static_cast<int>(edges);
                outputs[slot].push_back(face);
                outputs[0].push_back(std::move(face));
            }
            // 途中で切った端に、断面の形の蓋をする。
            if (!closed) continue;
            for (const bool end : {false, true}) {
                if (!(end ? cutEnd : cutStart)) continue;
                const Vec2& point = end ? endPoint : startPoint;
                const Vec3 origin = shape.origin + shape.axisX * point.x + shape.axisY * point.y;
                std::vector<Vec2> corners = profile;
                if (end) {
                    std::reverse(corners.begin(), corners.end());
                    for (Vec2& c : corners) std::swap(c.x, c.y);
                }
                Shape cap = MakePolygonFace(shape, HashCombine(base, end ? 1000002 : 1000001), origin, end ? shape.axisZ : out,
                                            end ? out : shape.axisZ, std::move(corners));
                cap.tag = "cap";
                cap.index = static_cast<int>(edges);
                cap.count = static_cast<int>(edges);
                outputs[2].push_back(cap);
                outputs[0].push_back(std::move(cap));
            }
        }
    }
}

void EvaluateAlong(const Node& node, const ShapeSet& input, ShapeSet& out) {
    const float width = std::max(ParamFloat(node, "width"), 0.01f), length = std::max(ParamFloat(node, "length"), 0.01f);
    const float offset = ParamFloat(node, "offset"), lift = ParamFloat(node, "lift");
    const int direction = std::clamp(ParamInt(node, "direction"), 0, 2);
    const float tilt = ParamFloat(node, "tilt") * 0.01745329252f;
    const float from = std::clamp(ParamFloat(node, "start"), 0.0f, 1.0f), to = std::clamp(ParamFloat(node, "end"), 0.0f, 1.0f);
    if (to < from) return;
    const bool partial = from > 0.0f || to < 1.0f;
    for (const Shape& shape : input) {
        if (shape.IsCurve()) {
            PlaceAlongCurve(node, shape, out);
            continue;
        }
        if (!shape.IsFace() || shape.IsTapered()) continue;
        const Outline outline = MakeOutline(shape);
        const size_t count = outline.points.size();
        if (count < 3) continue;
        // 間隔は、ずらした後の線（外へ離すほど長い）で測る。割合で置くので、内と外の列で向きが揃う。
        std::vector<Vec2> miter(count);
        for (size_t i = 0; i < count; ++i) miter[i] = Miter(outline.normal[(i + count - 1) % count], outline.normal[i]);
        const auto at = [&](size_t i) {
            return Vec2{outline.points[i].x + miter[i].x * offset, outline.points[i].y + miter[i].y * offset};
        };
        std::vector<float> start(count + 1, 0.0f);
        for (size_t i = 0; i < count; ++i) {
            const Vec2 a = at(i), b = at((i + 1) % count);
            start[i + 1] = start[i] + std::hypot(b.x - a.x, b.y - a.y);
        }
        const float range = start.back() * (to - from);
        const int spaces = std::max(static_cast<int>(std::lround(range / std::max(ParamFloat(node, "spacing"), 0.1f))), partial ? 0 : 1);
        const int total = std::min(partial ? spaces + 1 : spaces, 20000);
        const uint64_t base = HashCombine(shape.id, node.id);
        size_t edge = 0;
        for (int k = 0; k < total; ++k) {
            const float s = start.back() * from + range * static_cast<float>(k) / static_cast<float>(std::max(spaces, 1));
            while (edge + 1 < count && start[edge + 1] <= s) ++edge;
            const Vec2 a = at(edge), b = at((edge + 1) % count);
            const float t = std::clamp((s - start[edge]) / std::max(start[edge + 1] - start[edge], 1e-6f), 0.0f, 1.0f);
            // 向きは、辺の途中でもなめらかに変える。
            const Vec2 &m0 = miter[edge], &m1 = miter[(edge + 1) % count];
            Vec2 n{m0.x + (m1.x - m0.x) * t, m0.y + (m1.y - m0.y) * t};
            const float size = std::max(std::hypot(n.x, n.y), 1e-6f);
            n = Vec2{n.x / size, n.y / size};
            const Vec3 point = shape.origin + shape.axisX * (a.x + (b.x - a.x) * t) + shape.axisY * (a.y + (b.y - a.y) * t) + shape.axisZ * lift;
            const Vec3 outward = shape.axisX * n.x + shape.axisY * n.y;
            const Vec3 forward = shape.axisX * -n.y + shape.axisY * n.x;  // 進む向き
            // 立つ: X が進む向き、Y が上、表が外。伸びる: Y が伸びる向き、表が上。
            Vec3 x = forward, y;
            if (direction == 0) {
                y = shape.axisZ * std::cos(tilt) + outward * std::sin(tilt);
            } else {
                const Vec3 reach = (direction == 1) ? -outward : outward;
                x = (direction == 1) ? forward : -forward;
                y = reach * std::cos(tilt) + shape.axisZ * std::sin(tilt);
            }
            Shape face = MakeFace(shape, HashCombine(base, static_cast<uint64_t>(k) + 1), point + x * (-width * 0.5f), x, y, width, length);
            face.tag = "along";
            face.index = k;
            face.count = total;
            out.push_back(std::move(face));
        }
    }
}

// 1 つのノードの評価。outputs は def->outputs と同じ並び。
// inputs は def->inputs と同じ並び。ほとんどのノードは最初の入力だけを使う。
void EvaluateNode(const Node& node, const std::vector<ShapeSet>& inputs, uint64_t seed, const EvaluateOptions& options,
                  std::vector<ShapeSet>& outputs) {
    static const ShapeSet empty;
    const ShapeSet& input = inputs.empty() ? empty : inputs[0];
    const char* type = node.def->type;
    const uint64_t nodeSeed = HashCombine(seed, HashCombine(node.id, static_cast<uint64_t>(static_cast<int64_t>(node.seedOffset))));

    if (EvaluateSurfaceNode(node, inputs, options, outputs)) return;

    if (std::strcmp(type, "lot.rect") == 0) {
        const float width = std::max(ParamFloat(node, "width"), kMinSize);
        const float depth = std::max(ParamFloat(node, "depth"), kMinSize);
        Shape lot;
        lot.id = HashCombine(node.id, 1);
        // 地面の上向きの面。X は +X、Y は奥（-Z）なので、正面（+Z）側の辺が Y = 0。
        lot.origin = Vec3{-width * 0.5f, 0.0f, depth * 0.5f};
        lot.axisX = Vec3{1.0f, 0.0f, 0.0f};
        lot.axisY = Vec3{0.0f, 0.0f, -1.0f};
        lot.axisZ = Vec3{0.0f, 1.0f, 0.0f};
        lot.size = Vec3{width, depth, 0.0f};
        lot.tag = "lot";
        outputs[0].push_back(std::move(lot));
        return;
    }

    if (std::strcmp(type, "lot.polygon") == 0) {
        AddLot(outputs[0], ParsePoints(ParamText(node, "points")), HashCombine(node.id, 1));
        return;
    }

    if (std::strcmp(type, "lot.oval") == 0) {
        AddLot(outputs[0], OvalPoints(std::max(ParamFloat(node, "width"), 0.1f), std::max(ParamFloat(node, "depth"), 0.1f),
                                      ParamFloat(node, "squareness"), std::clamp(ParamInt(node, "segments"), 3, 1024)),
               HashCombine(node.id, 1));
        return;
    }

    if (std::strcmp(type, "lot.curve") == 0) {
        AddLot(outputs[0], CurvePoints(ParsePoints(ParamText(node, "points")), std::clamp(ParamInt(node, "segments"), 1, 64)),
               HashCombine(node.id, 1));
        return;
    }

    if (std::strcmp(type, "shape.sweep") == 0) {
        EvaluateSweep(node, input, options, outputs);
        return;
    }

    if (std::strcmp(type, "shape.along") == 0) {
        EvaluateAlong(node, input, outputs[0]);
        return;
    }

    if (std::strcmp(type, "shape.extrude") == 0) {
        const float height = ParamFloat(node, "height");
        const float variation = ParamFloat(node, "variation");
        for (const Shape& shape : input) {
            if (!shape.IsFace() || shape.IsTapered()) {
                outputs[0].push_back(shape);
                continue;
            }
            Shape volume = shape;
            volume.atlasValid = false;
            volume.id = HashCombine(shape.id, node.id);
            const float offset = (Random01(nodeSeed, shape.id) * 2.0f - 1.0f) * variation;
            volume.size.z = std::max(height + offset, 0.1f);
            outputs[0].push_back(std::move(volume));
        }
        return;
    }

    if (std::strcmp(type, "shape.faces") == 0) {
        for (const Shape& shape : input) {
            if (shape.IsFace()) {
                outputs[1].push_back(shape);
                continue;
            }
            if (options.masses != nullptr) options.masses->push_back(shape);
            SideFaces(shape, node.id, outputs[0]);
            // 尖った立体（先細り 1）に上面は無い。
            Shape top = TopFace(shape, node.id);
            if (top.size.x > kMinSize && top.size.y > kMinSize) outputs[1].push_back(std::move(top));
        }
        return;
    }

    if (std::strcmp(type, "shape.split") == 0) {
        const int axis = std::clamp(ParamInt(node, "axis"), 0, 2);
        const int mode = std::clamp(ParamInt(node, "mode"), 0, 2);
        const float size = std::max(ParamFloat(node, "size"), 0.01f);
        for (const Shape& shape : input) {
            const float length = (axis == 0) ? shape.size.x : (axis == 1) ? shape.size.y : shape.size.z;
            const Vec3 direction = (axis == 0) ? shape.axisX : (axis == 1) ? shape.axisY : shape.axisZ;
            if (length <= kMinSize || shape.IsTapered() || (shape.IsPolygon() && axis != 2)) {
                // 割れない向き（面の Z）と、矩形でない面（屋根）はそのまま通す。
                outputs[0].push_back(shape);
                outputs[1].push_back(shape);
                continue;
            }
            // 区画の境目（始点からの距離）を作る。
            std::vector<float> cuts{0.0f};
            if (mode == 0) {
                const int count = std::max(1, static_cast<int>(std::lround(length / size)));
                for (int i = 1; i < count; ++i) cuts.push_back(length * static_cast<float>(i) / static_cast<float>(count));
            } else if (size < length - kMinSize) {
                cuts.push_back(mode == 1 ? size : length - size);
            }
            cuts.push_back(length);
            const size_t count = cuts.size() - 1;
            for (size_t i = 0; i < count; ++i) {
                Shape piece = shape;
                piece.id = HashCombine(HashCombine(shape.id, node.id), i + 1);
                piece.index = static_cast<int>(i);
                piece.count = static_cast<int>(count);
                piece.atlasValid = false;
                piece.origin = shape.origin + direction * cuts[i];
                const float pieceLength = cuts[i + 1] - cuts[i];
                (axis == 0 ? piece.size.x : axis == 1 ? piece.size.y : piece.size.z) = pieceLength;
                // 振り分け。繰り返し: 先頭 / 中間 / 末尾。切り出し: 切り出した側が先頭か末尾、残りが中間。
                int slot = 2;
                if (mode == 0) {
                    slot = (i == 0) ? 1 : (i + 1 == count) ? 3 : 2;
                } else if (count == 2) {
                    if (mode == 1 && i == 0) slot = 1;
                    if (mode == 2 && i == 1) slot = 3;
                } else {
                    // 切り出す大きさより小さい: 全体を切り出した側へ出す。
                    slot = (mode == 1) ? 1 : 3;
                }
                outputs[0].push_back(piece);
                outputs[static_cast<size_t>(slot)].push_back(std::move(piece));
            }
        }
        return;
    }

    if (std::strcmp(type, "shape.inset") == 0) {
        const float side = std::max(ParamFloat(node, "side"), 0.0f);
        const float top = std::max(ParamFloat(node, "top"), 0.0f);
        const float bottom = std::max(ParamFloat(node, "bottom"), 0.0f);
        for (const Shape& shape : input) {
            if (!shape.IsFace() || shape.IsTapered()) {
                outputs[1].push_back(shape);
                continue;
            }
            if (shape.IsPolygon()) {
                // 多角形: 全周を「左右」の値だけ内側へ寄せる。枠は辺ごとの四角形になる。
                const std::vector<Vec2>& outer = shape.polygon;
                const size_t count = outer.size();
                std::vector<Vec2> inner(count);
                bool valid = side > kMinSize;
                for (size_t i = 0; i < count && valid; ++i) {
                    const Vec2& previous = outer[(i + count - 1) % count];
                    const Vec2& current = outer[i];
                    const Vec2& next = outer[(i + 1) % count];
                    // 前後の辺の、内向きの法線（反時計回りなので進む向きの左）。
                    auto leftNormal = [](const Vec2& a, const Vec2& b) {
                        const float dx = b.x - a.x, dy = b.y - a.y;
                        const float length = std::sqrt(dx * dx + dy * dy);
                        return (length > 0.0f) ? Vec2{-dy / length, dx / length} : Vec2{};
                    };
                    const Vec2 n0 = leftNormal(previous, current), n1 = leftNormal(current, next);
                    const float denominator = 1.0f + n0.x * n1.x + n0.y * n1.y;
                    if (denominator < 0.05f) {
                        valid = false;  // 折り返すほど鋭い角は寄せられない
                        break;
                    }
                    inner[i] = Vec2{current.x + (n0.x + n1.x) * side / denominator, current.y + (n0.y + n1.y) * side / denominator};
                }
                // 寄せすぎて辺が裏返ったら、内側は残らない。
                for (size_t i = 0; i < count && valid; ++i) {
                    const size_t k = (i + 1) % count;
                    valid = (inner[k].x - inner[i].x) * (outer[k].x - outer[i].x) +
                                (inner[k].y - inner[i].y) * (outer[k].y - outer[i].y) > kMinSize;
                }
                if (!valid || PolygonArea(inner) <= kMinSize) {
                    outputs[1].push_back(shape);
                    continue;
                }
                const uint64_t base = HashCombine(shape.id, node.id);
                outputs[0].push_back(MakePolygonFace(shape, HashCombine(base, 1), shape.origin, shape.axisX, shape.axisY, inner));
                for (size_t i = 0; i < count; ++i) {
                    const size_t k = (i + 1) % count;
                    Shape piece = MakePolygonFace(shape, HashCombine(base, 100 + i), shape.origin, shape.axisX, shape.axisY,
                                                  {outer[i], outer[k], inner[k], inner[i]});
                    piece.index = static_cast<int>(i);
                    piece.count = static_cast<int>(count);
                    outputs[1].push_back(std::move(piece));
                }
                continue;
            }
            const float innerWidth = shape.size.x - side * 2.0f;
            const float innerHeight = shape.size.y - top - bottom;
            if (innerWidth <= kMinSize || innerHeight <= kMinSize) {
                // 内側が残らない: 全体を枠として出す。
                outputs[1].push_back(shape);
                continue;
            }
            const uint64_t base = HashCombine(shape.id, node.id);
            const Vec3 x = shape.axisX, y = shape.axisY, o = shape.origin;
            outputs[0].push_back(MakeFace(shape, HashCombine(base, 1), o + x * side + y * bottom, x, y, innerWidth, innerHeight));
            // 枠: 左右は全高、上下は内側の幅。
            if (side > kMinSize) {
                outputs[1].push_back(MakeFace(shape, HashCombine(base, 2), o, x, y, side, shape.size.y));
                outputs[1].push_back(MakeFace(shape, HashCombine(base, 3), o + x * (shape.size.x - side), x, y, side, shape.size.y));
            }
            if (bottom > kMinSize) {
                outputs[1].push_back(MakeFace(shape, HashCombine(base, 4), o + x * side, x, y, innerWidth, bottom));
            }
            if (top > kMinSize) {
                outputs[1].push_back(MakeFace(shape, HashCombine(base, 5), o + x * side + y * (shape.size.y - top), x, y, innerWidth, top));
            }
        }
        return;
    }

    if (std::strcmp(type, "shape.push") == 0) {
        const float depth = ParamFloat(node, "depth");
        for (const Shape& shape : input) {
            if (!shape.IsFace() || shape.IsTapered() || std::abs(depth) <= kMinSize) {
                outputs[0].push_back(shape);
                continue;
            }
            const uint64_t base = HashCombine(shape.id, node.id);
            if (std::abs(depth) < options.flatten) {
                Shape flat = shape;
                flat.id = HashCombine(base, 1);
                outputs[0].push_back(std::move(flat));
                continue;
            }
            const Vec3 x = shape.axisX, y = shape.axisY, o = shape.origin;
            const float w = shape.size.x, h = shape.size.y;
            const float distance = std::abs(depth);
            // 動かす向き。側面の Y をこの向きにすると、出したときは外向き、へこませたときは内向きになる。
            const Vec3 d = shape.axisZ * (depth > 0.0f ? 1.0f : -1.0f);
            Shape moved = shape;
            moved.id = HashCombine(base, 1);
            moved.origin = o + shape.axisZ * depth;
            outputs[0].push_back(std::move(moved));
            if (shape.IsPolygon()) {
                // 多角形: 辺ごとに側面を作る。
                const size_t count = shape.polygon.size();
                for (size_t i = 0; i < count; ++i) {
                    const Vec2& a = shape.polygon[i];
                    const Vec2& b = shape.polygon[(i + 1) % count];
                    const float dx = b.x - a.x, dy = b.y - a.y;
                    const float length = std::sqrt(dx * dx + dy * dy);
                    if (length <= kMinSize) continue;
                    outputs[1].push_back(MakeFace(shape, HashCombine(base, 100 + i), o + x * a.x + y * a.y,
                                                  (x * dx + y * dy) * (1.0f / length), d, length, distance));
                }
                continue;
            }
            outputs[1].push_back(MakeFace(shape, HashCombine(base, 2), o, x, d, w, distance));                  // 下
            outputs[1].push_back(MakeFace(shape, HashCombine(base, 3), o + x * w, y, d, h, distance));          // 右
            outputs[1].push_back(MakeFace(shape, HashCombine(base, 4), o + x * w + y * h, -x, d, w, distance)); // 上
            outputs[1].push_back(MakeFace(shape, HashCombine(base, 5), o + y * h, -y, d, h, distance));         // 左
        }
        return;
    }

    if (std::strcmp(type, "shape.select") == 0) {
        const std::string& tag = ParamText(node, "tag");
        for (const Shape& shape : input) outputs[shape.tag == tag ? 0 : 1].push_back(shape);
        return;
    }

    if (std::strcmp(type, "shape.tag") == 0) {
        const std::string& tag = ParamText(node, "tag");
        for (const Shape& shape : input) {
            Shape result = shape;
            result.tag = tag;
            outputs[0].push_back(std::move(result));
        }
        return;
    }

    if (std::strcmp(type, "shape.merge") == 0) {
        outputs[0] = input;
        return;
    }

    if (std::strcmp(type, "shape.pattern") == 0) {
        const int period = std::max(ParamInt(node, "period"), 1);
        const int index = std::max(ParamInt(node, "index"), 0);
        const bool fromEnd = ParamInt(node, "from") == 1;
        for (const Shape& shape : input) {
            const int number = fromEnd ? std::max(shape.count - 1 - shape.index, 0) : std::max(shape.index, 0);
            outputs[(number % period) == index ? 0 : 1].push_back(shape);
        }
        return;
    }

    if (std::strcmp(type, "shape.random") == 0) {
        const float ratio = ParamFloat(node, "ratio");
        for (const Shape& shape : input) outputs[Random01(nodeSeed, shape.id) < ratio ? 0 : 1].push_back(shape);
        return;
    }

    if (std::strcmp(type, "shape.box") == 0) {
        const float width = ParamFloat(node, "width");
        const float height = ParamFloat(node, "height");
        const float depth = std::max(ParamFloat(node, "depth"), 0.01f);
        const int alignX = std::clamp(ParamInt(node, "alignX"), 0, 2);
        const int alignY = std::clamp(ParamInt(node, "alignY"), 0, 2);
        const float offsetX = ParamFloat(node, "offsetX");
        const float offsetY = ParamFloat(node, "offsetY");
        const int solid = std::clamp(ParamInt(node, "shape"), 0, 3);
        const float topScale = 1.0f - std::clamp(ParamFloat(node, "taper"), 0.0f, 1.0f);
        const int solidAxis = std::clamp(ParamInt(node, "axis"), 0, 2);
        for (const Shape& shape : input) {
            if (!shape.IsFace() || shape.IsTapered()) continue;
            // 面からはみ出さない大きさと位置にする。
            const float w = (width <= kMinSize) ? shape.size.x : std::min(width, shape.size.x);
            const float h = (height <= kMinSize) ? shape.size.y : std::min(height, shape.size.y);
            const float x0 =
                std::clamp((shape.size.x - w) * 0.5f * static_cast<float>(alignX) + offsetX, 0.0f, shape.size.x - w);
            const float y0 =
                std::clamp((shape.size.y - h) * 0.5f * static_cast<float>(alignY) + offsetY, 0.0f, shape.size.y - h);
            IdCounter ids{HashCombine(shape.id, node.id)};
            const size_t before = outputs[0].size();
            AddBox(outputs[0], shape, ids, shape.origin + shape.axisX * x0 + shape.axisY * y0, shape.axisX, shape.axisY,
                   shape.axisZ, Vec3{w, h, depth}, nullptr);
            if (outputs[0].size() > before) {
                Shape& box = outputs[0].back();
                box.round = solid != 0;
                box.dome = (solid >= 2) ? solid - 1 : 0;
                box.topScale = (solid >= 2) ? 1.0f : topScale;
                // 軸を寝かせる: 立体の Z（円柱の軸、先細りの向き）を、面の X か Y に付け替える。占める範囲は変わらない。
                if (solidAxis == 1) {
                    const Vec3 x = box.axisX, y = box.axisY, z = box.axisZ;
                    box.axisX = y;
                    box.axisY = z;
                    box.axisZ = x;
                    box.size = Vec3{box.size.y, box.size.z, box.size.x};
                } else if (solidAxis == 2) {
                    const Vec3 x = box.axisX, y = box.axisY, z = box.axisZ;
                    box.axisX = z;
                    box.axisY = x;
                    box.axisZ = y;
                    box.size = Vec3{box.size.z, box.size.x, box.size.y};
                }
            }
        }
        return;
    }

    if (std::strcmp(type, "shape.scatter") == 0) {
        const int count = std::clamp(ParamInt(node, "count"), 0, 500);
        const float width = std::max(ParamFloat(node, "width"), 0.05f);
        const float length = std::max(ParamFloat(node, "length"), 0.05f);
        const float height = std::max(ParamFloat(node, "height"), 0.05f);
        const float variation = std::clamp(ParamFloat(node, "variation"), 0.0f, 0.95f);
        const float margin = std::max(ParamFloat(node, "margin"), 0.0f);
        const float gap = std::max(ParamFloat(node, "gap"), 0.0f);
        const bool mixDirections = ParamInt(node, "direction") == 1;
        const int solid = std::clamp(ParamInt(node, "shape"), 0, 3);
        const float topScale = 1.0f - std::clamp(ParamFloat(node, "taper"), 0.0f, 1.0f);
        // 置いた場所（面の中の座標の矩形）。
        struct Rect {
            float x0, y0, x1, y1;
        };
        constexpr int kAttempts = 40;
        for (const Shape& shape : input) {
            if (!shape.IsFace() || shape.IsTapered()) continue;
            const Vec3 x = shape.axisX, y = shape.axisY, n = shape.axisZ, o = shape.origin;
            // 避ける形状を、面の上へ射影した矩形にする。
            std::vector<Rect> blocked;
            for (const Shape& other : inputs[1]) {
                Rect rect{FLT_MAX, FLT_MAX, -FLT_MAX, -FLT_MAX};
                for (int corner = 0; corner < 8; ++corner) {
                    const Vec3 p = other.origin + other.axisX * ((corner & 1) ? other.size.x : 0.0f) +
                                   other.axisY * ((corner & 2) ? other.size.y : 0.0f) +
                                   other.axisZ * ((corner & 4) ? other.size.z : 0.0f);
                    const Vec3 local = p + (-o);
                    rect.x0 = std::min(rect.x0, Dot(local, x));
                    rect.x1 = std::max(rect.x1, Dot(local, x));
                    rect.y0 = std::min(rect.y0, Dot(local, y));
                    rect.y1 = std::max(rect.y1, Dot(local, y));
                }
                blocked.push_back(rect);
            }
            const uint64_t base = HashCombine(shape.id, node.id);
            for (int i = 0; i < count; ++i) {
                // 大きさと向きは番号ごとに決める（置ける場所が変わっても、同じ番号は同じ大きさ）。
                const uint64_t itemSeed = HashCombine(nodeSeed, HashCombine(shape.id, static_cast<uint64_t>(i) + 1));
                const float footprintScale = 1.0f + (Random01(itemSeed, 1) * 2.0f - 1.0f) * variation;
                const float heightScale = 1.0f + (Random01(itemSeed, 2) * 2.0f - 1.0f) * variation;
                float w = width * footprintScale, l = length * footprintScale;
                if (mixDirections && Random01(itemSeed, 3) < 0.5f) std::swap(w, l);
                const float rangeX = shape.size.x - margin * 2.0f - w;
                const float rangeY = shape.size.y - margin * 2.0f - l;
                if (rangeX < 0.0f || rangeY < 0.0f) continue;
                // 重ならない場所が見つかるまで試す。見つからなければ、この番号は置かない。
                for (int attempt = 0; attempt < kAttempts; ++attempt) {
                    const uint64_t key = static_cast<uint64_t>(attempt) * 2 + 10;
                    const Rect rect{margin + rangeX * Random01(itemSeed, key), margin + rangeY * Random01(itemSeed, key + 1),
                                    0.0f, 0.0f};
                    const Rect placed{rect.x0, rect.y0, rect.x0 + w, rect.y0 + l};
                    bool free = true;
                    if (shape.IsPolygon()) {
                        // 多角形: 縁からの距離ぶん広げた矩形の 4 隅が、すべて中にあること。
                        for (int corner = 0; corner < 4 && free; ++corner) {
                            free = PointInPolygon(shape.polygon, (corner & 1) ? placed.x1 + margin : placed.x0 - margin,
                                                  (corner & 2) ? placed.y1 + margin : placed.y0 - margin);
                        }
                    }
                    for (const Rect& other : blocked) {
                        if (!free) break;
                        if (placed.x0 < other.x1 + gap && other.x0 < placed.x1 + gap && placed.y0 < other.y1 + gap &&
                            other.y0 < placed.y1 + gap) {
                            free = false;
                            break;
                        }
                    }
                    if (!free) continue;
                    blocked.push_back(placed);
                    Shape box = shape;
                    box.id = HashCombine(base, static_cast<uint64_t>(i) + 1);
                    box.origin = o + x * placed.x0 + y * placed.y0;
                    box.axisX = x;
                    box.axisY = y;
                    box.axisZ = n;
                    box.size = Vec3{w, l, height * heightScale};
                    box.polygon.clear();  // 置くのは箱。面の多角形を引き継がない
                    box.round = solid != 0;
                    box.dome = (solid >= 2) ? solid - 1 : 0;
                    box.topScale = (solid >= 2) ? 1.0f : topScale;
                    box.index = i;
                    box.count = count;
                    box.atlasValid = false;
                    outputs[0].push_back(std::move(box));
                    break;
                }
            }
        }
        return;
    }

    if (std::strcmp(type, "part.balcony") == 0) {
        const float depth = std::max(ParamFloat(node, "depth"), 0.05f);
        const float railHeightParam = std::max(ParamFloat(node, "railHeight"), 0.0f);
        const int railType = std::clamp(ParamInt(node, "railType"), 0, 1);
        const float pitch = ParamFloat(node, "pitch");
        const float dividerSpan = ParamFloat(node, "divider");
        const float inset = std::max(ParamFloat(node, "inset"), 0.0f);
        for (const Shape& shape : input) {
            outputs[0].push_back(shape);
            if (!shape.IsRectFace()) continue;
            const Vec3 x = shape.axisX, y = shape.axisY, n = shape.axisZ, o = shape.origin;
            // 角を延ばすときは、右端を出幅ぶん壁の外へ延ばす。四周の面でそれぞれ右へ延ばすと、
            // 角の四角を 1 面ずつが受け持ち、重ならずに一周する。
            const bool corner = ParamInt(node, "corner") == 1;
            const float width = corner ? shape.size.x - inset + depth : shape.size.x - inset * 2.0f;
            if (width <= kMinSize) continue;
            const float slab = std::min(std::max(ParamFloat(node, "slab"), 0.01f), shape.size.y);
            const float railHeight = std::min(railHeightParam, shape.size.y - slab);
            const float thickness = std::min(kRailThickness, depth * 0.5f);
            IdCounter ids{HashCombine(shape.id, node.id)};
            // 床: 面の下端から上へ厚みぶん。
            AddBox(outputs[1], shape, ids, o + x * inset, x, y, n, Vec3{width, slab, depth}, "slab");
            // 手すり: 手前と左右。角を延ばすときの左は、隣の面のバルコニーに続くので立てない。
            const Vec3 base = o + x * inset + y * slab;
            AddFence(outputs[2], shape, ids, base + n * (depth - thickness), x, width, n, thickness, y, railHeight, railType,
                     pitch);
            AddFence(outputs[2], shape, ids, base, n, corner ? 0.0f : depth - thickness, x, thickness, y, railHeight,
                     railType, pitch);
            AddFence(outputs[2], shape, ids, base + x * (width - thickness), n, depth - thickness, x, thickness, y,
                     railHeight, railType, pitch);
            // 隔て板: 住戸の境目に、床から面の上端まで。
            if (dividerSpan > kMinSize) {
                const int units = std::clamp(static_cast<int>(std::lround(shape.size.x / dividerSpan)), 1, 2000);
                for (int i = 1; i < units; ++i) {
                    const float position = shape.size.x * static_cast<float>(i) / static_cast<float>(units);
                    AddBox(outputs[3], shape, ids, o + x * (position - kDividerThickness * 0.5f) + y * slab, x, y, n,
                           Vec3{kDividerThickness, shape.size.y - slab, depth - thickness}, "divider");
                }
            }
        }
        return;
    }

    if (std::strcmp(type, "part.railing") == 0) {
        const float height = std::max(ParamFloat(node, "height"), 0.05f);
        const int railType = std::clamp(ParamInt(node, "type"), 0, 1);
        const float pitch = ParamFloat(node, "pitch");
        const int edges = std::clamp(ParamInt(node, "edges"), 0, 2);
        const float inset = std::max(ParamFloat(node, "inset"), 0.0f);
        for (const Shape& shape : input) {
            if (!shape.IsFace() || shape.IsTapered()) continue;
            const Vec3 x = shape.axisX, y = shape.axisY, n = shape.axisZ;
            const float t = kRailThickness;
            if (shape.IsPolygon()) {
                // 多角形: 辺ごとに、縁から内側へ厚みぶんの手すりを立てる（「辺」と「端からの距離」は使わない）。
                IdCounter ids{HashCombine(shape.id, node.id)};
                const size_t count = shape.polygon.size();
                for (size_t i = 0; i < count; ++i) {
                    const Vec2& a = shape.polygon[i];
                    const Vec2& b = shape.polygon[(i + 1) % count];
                    const float dx = b.x - a.x, dy = b.y - a.y;
                    const float length = std::sqrt(dx * dx + dy * dy);
                    if (length <= kMinSize) continue;
                    const Vec3 along = (x * dx + y * dy) * (1.0f / length);
                    const Vec3 inward = (x * -dy + y * dx) * (1.0f / length);
                    AddFence(outputs[0], shape, ids, shape.origin + x * a.x + y * a.y, along, length, inward, t, n, height,
                             railType, pitch);
                }
                continue;
            }
            const float width = shape.size.x - inset * 2.0f;
            const float depth = shape.size.y - inset * 2.0f;
            if (width <= t * 2.0f || depth <= t * 2.0f) continue;
            const Vec3 o = shape.origin + x * inset + y * inset;
            IdCounter ids{HashCombine(shape.id, node.id)};
            // 手前（Y = 0 の辺）。
            AddFence(outputs[0], shape, ids, o, x, width, y, t, n, height, railType, pitch);
            if (edges <= 1) {
                // 左右。奥の辺が無いときは奥の端まで延ばす。
                const float sideLength = depth - t - (edges == 0 ? t : 0.0f);
                AddFence(outputs[0], shape, ids, o + y * t, y, sideLength, x, t, n, height, railType, pitch);
                AddFence(outputs[0], shape, ids, o + x * (width - t) + y * t, y, sideLength, x, t, n, height, railType,
                         pitch);
            }
            if (edges == 0) {
                AddFence(outputs[0], shape, ids, o + y * (depth - t), x, width, y, t, n, height, railType, pitch);
            }
        }
        return;
    }

    if (std::strcmp(type, "part.stairs") == 0) {
        const int stairType = std::clamp(ParamInt(node, "type"), 0, 1);
        const bool upIsY = ParamInt(node, "up") == 1;
        const float rise = std::max(ParamFloat(node, "rise"), 0.05f);
        const float floorHeight = std::max(ParamFloat(node, "floorHeight"), 0.5f);
        const float thickness = std::max(ParamFloat(node, "thickness"), 0.01f);
        const bool solid = ParamInt(node, "solid") == 1;
        for (const Shape& shape : input) {
            if (shape.IsFace()) continue;
            const Vec3 run = shape.axisX;
            const Vec3 side = upIsY ? shape.axisZ : shape.axisY;
            const Vec3 up = upIsY ? shape.axisY : shape.axisZ;
            const float length = shape.size.x;
            const float width = upIsY ? shape.size.z : shape.size.y;
            const float height = upIsY ? shape.size.y : shape.size.z;
            IdCounter ids{HashCombine(shape.id, node.id)};
            // 上面の高さが top の板を置く。
            auto slab = [&](size_t pin, const char* tag, float x0, float y0, float sizeX, float sizeY, float top,
                            float thick) {
                thick = std::min(thick, top);
                AddBox(outputs[pin], shape, ids, shape.origin + run * x0 + side * y0 + up * (top - thick), run, side, up,
                       Vec3{sizeX, sizeY, thick}, tag);
            };
            if (stairType == 0) {
                const int steps = std::clamp(static_cast<int>(std::lround(height / rise)), 1, 2000);
                const float stepRise = height / static_cast<float>(steps);
                const float stepRun = length / static_cast<float>(steps);
                for (int i = 0; i < steps; ++i) {
                    const float top = stepRise * static_cast<float>(i + 1);
                    slab(0, "stairs", stepRun * static_cast<float>(i), 0.0f, stepRun, width, top, solid ? top : thickness);
                }
                continue;
            }
            // 折り返し: 手前の半分で上り、踊り場で折り返して、奥の半分で戻る。
            const int floors = std::clamp(static_cast<int>(std::lround(height / floorHeight)), 1, 500);
            const float perFloor = height / static_cast<float>(floors);
            const float landing = std::min(width * 0.5f, length * 0.25f);
            const float flightLength = length - landing * 2.0f;
            const int steps = std::clamp(static_cast<int>(std::lround(perFloor * 0.5f / rise)), 1, 500);
            const float stepRise = perFloor * 0.5f / static_cast<float>(steps);
            const float stepRun = flightLength / static_cast<float>(steps);
            const float stepThickness = solid ? stepRise * 3.0f : thickness;
            const float landingThickness = std::max(thickness, 0.12f);
            for (int floor = 0; floor < floors; ++floor) {
                const float base = perFloor * static_cast<float>(floor);
                for (int i = 0; i < steps; ++i) {
                    slab(0, "stairs", landing + stepRun * static_cast<float>(i), 0.0f, stepRun, width * 0.5f,
                         base + stepRise * static_cast<float>(i + 1), stepThickness);
                }
                slab(1, "landing", length - landing, 0.0f, landing, width, base + perFloor * 0.5f, landingThickness);
                for (int i = 0; i < steps; ++i) {
                    slab(0, "stairs", length - landing - stepRun * static_cast<float>(i + 1), width * 0.5f, stepRun,
                         width * 0.5f, base + perFloor * 0.5f + stepRise * static_cast<float>(i + 1), stepThickness);
                }
                slab(1, "landing", 0.0f, 0.0f, landing, width, base + perFloor, landingThickness);
            }
        }
        return;
    }

    if (std::strcmp(type, "part.asset") == 0) {
        const std::string& asset = ParamText(node, "asset");
        if (asset.empty()) return;
        const bool onWall = ParamInt(node, "up") == 1;
        const float alignX = static_cast<float>(std::clamp(ParamInt(node, "alignX"), 0, 2)) * 0.5f;
        const float alignY = static_cast<float>(std::clamp(ParamInt(node, "alignY"), 0, 2)) * 0.5f;
        const float angle = ParamFloat(node, "rotation") * 0.01745329252f;
        const int countX = std::clamp(ParamInt(node, "countX"), 1, 200);
        const int countY = std::clamp(ParamInt(node, "countY"), 1, 200);
        for (const Shape& shape : input) {
            if (!shape.IsFace()) continue;
            // 部品の上（Y）と正面（Z）。どちらも右手系になる。
            const Vec3 up = onWall ? shape.axisY : shape.axisZ;
            const Vec3 front = onWall ? shape.axisZ : -shape.axisY;
            const Vec3 x = shape.axisX * std::cos(angle) + front * -std::sin(angle);
            const Vec3 z = shape.axisX * std::sin(angle) + front * std::cos(angle);
            const uint64_t base = HashCombine(shape.id, node.id);
            const auto variantBase = static_cast<uint32_t>(HashCombine(nodeSeed, base) & 0xFFFFFFu);
            for (int row = 0; row < countY; ++row) {
                for (int column = 0; column < countX; ++column) {
                    const float px = shape.size.x * alignX + ParamFloat(node, "offsetX") +
                                     (static_cast<float>(column) - static_cast<float>(countX - 1) * 0.5f) * ParamFloat(node, "pitchX");
                    const float py = shape.size.y * alignY + ParamFloat(node, "offsetY") +
                                     (static_cast<float>(row) - static_cast<float>(countY - 1) * 0.5f) * ParamFloat(node, "pitchY");
                    Shape part;
                    // 数を増やしても、すでにある番号の ID が変わらないよう、行と列から決める。
                    part.id = HashCombine(base, static_cast<uint64_t>(row) * 1000 + static_cast<uint64_t>(column) + 1);
                    part.tag = shape.tag;
                    part.origin = shape.origin + shape.axisX * px + shape.axisY * py;
                    part.axisX = x;
                    part.axisY = up;
                    part.axisZ = z;
                    part.index = row * countX + column;
                    part.count = countX * countY;
                    part.part = asset;
                    const uint64_t partSeed = HashCombine(nodeSeed, part.id);
                    const float turn = (Random01(partSeed, 1) * 2.0f - 1.0f) * ParamFloat(node, "rotationVariation") * 0.01745329252f;
                    if (turn != 0.0f) {
                        part.axisX = x * std::cos(turn) + z * -std::sin(turn);
                        part.axisZ = x * std::sin(turn) + z * std::cos(turn);
                    }
                    const float grow = 1.0f + (Random01(partSeed, 2) * 2.0f - 1.0f) * ParamFloat(node, "scaleVariation");
                    part.partScale = std::max(ParamFloat(node, "scale") * grow, 0.01f);
                    part.partVariant = std::max(ParamInt(node, "variant"), 0);
                    part.partVariantKey = variantBase + static_cast<uint32_t>(row + column);
                    outputs[0].push_back(std::move(part));
                }
            }
        }
        return;
    }

    if (std::strcmp(type, "roof.pitched") == 0) {
        const int roofType = std::clamp(ParamInt(node, "type"), 0, 2);
        const float height = std::max(ParamFloat(node, "height"), 0.05f);
        const float overhang = std::max(ParamFloat(node, "overhang"), 0.0f);
        const bool alongY = ParamInt(node, "direction") == 1;
        for (const Shape& shape : input) {
            if (!shape.IsRectFace()) continue;
            // 棟を X に揃えた面の座標（o, x, y）。棟の向きが Y なら、面を法線まわりに 90 度回して扱う。
            Vec3 o = shape.origin, x = shape.axisX, y = shape.axisY;
            const Vec3 n = shape.axisZ;
            float w = shape.size.x, d = shape.size.y;
            if (alongY && roofType != 1) {
                o = shape.origin + shape.axisX * shape.size.x;
                x = shape.axisY;
                y = -shape.axisX;
                w = shape.size.y;
                d = shape.size.x;
            }
            const uint64_t base = HashCombine(shape.id, node.id);
            auto face = [&](size_t pin, uint64_t number, const char* tag, const Vec3& origin, const Vec3& axisX,
                            const Vec3& axisY, float sizeX, float sizeY, float taperLeft, float taperRight) {
                Shape result = MakeFace(shape, HashCombine(base, number), origin, axisX, axisY, sizeX, sizeY);
                result.tag = tag;
                result.taper[0] = taperLeft;
                result.taper[1] = taperRight;
                outputs[pin].push_back(std::move(result));
            };
            if (roofType == 0) {
                // 切妻: 手前と奥の 2 面。妻壁は左右の三角形。
                const float half = d * 0.5f;
                const float slope = std::sqrt(half * half + height * height);
                const Vec3 front = (y * half + n * height) * (1.0f / slope);
                const Vec3 back = (y * -half + n * height) * (1.0f / slope);
                face(0, 1, "roof", o + x * -overhang + front * -overhang, x, front, w + overhang * 2.0f, slope + overhang,
                     0.0f, 0.0f);
                face(0, 2, "roof", o + x * (w + overhang) + y * d + back * -overhang, -x, back, w + overhang * 2.0f,
                     slope + overhang, 0.0f, 0.0f);
                face(1, 3, "gable", o + x * w, y, n, d, height, half, half);
                face(1, 4, "gable", o + y * d, -y, n, d, height, half, half);
            } else if (roofType == 1) {
                // 寄棟: 4 面とも同じ勾配。短い辺の側が三角形、長い辺の側が台形になる。
                const Vec3 o2 = o + x * -overhang + y * -overhang;
                const float w2 = w + overhang * 2.0f, d2 = d + overhang * 2.0f;
                const float inset = std::min(w2, d2) * 0.5f;
                const float slope = std::sqrt(inset * inset + height * height);
                const float inv = 1.0f / slope;
                face(0, 1, "roof", o2, x, (y * inset + n * height) * inv, w2, slope, inset, inset);
                face(0, 2, "roof", o2 + x * w2, y, (x * -inset + n * height) * inv, d2, slope, inset, inset);
                face(0, 3, "roof", o2 + x * w2 + y * d2, -x, (y * -inset + n * height) * inv, w2, slope, inset, inset);
                face(0, 4, "roof", o2 + y * d2, -y, (x * inset + n * height) * inv, d2, slope, inset, inset);
            } else {
                // 片流れ: 手前が低く、奥が高い 1 面。壁は奥の矩形と、左右の直角三角形。
                const float slope = std::sqrt(d * d + height * height);
                const Vec3 rise = (y * d + n * height) * (1.0f / slope);
                face(0, 1, "roof", o + x * -overhang + rise * -overhang, x, rise, w + overhang * 2.0f,
                     slope + overhang * 2.0f, 0.0f, 0.0f);
                face(1, 2, "gable", o + x * w + y * d, -x, n, w, height, 0.0f, 0.0f);
                face(1, 3, "gable", o + x * w, y, n, d, height, d, 0.0f);
                face(1, 4, "gable", o + y * d, -y, n, d, height, 0.0f, d);
            }
        }
        return;
    }

    if (std::strcmp(type, "uv.project") == 0) {
        for (const Shape& shape : input) {
            Shape result = shape;
            result.uvMode = std::clamp(ParamInt(node, "mode"), 0, 2);
            result.uvRotate = ParamInt(node, "rotate") == 1;
            result.uvScale[0] = std::max(ParamFloat(node, "scaleU"), 0.01f);
            result.uvScale[1] = std::max(ParamFloat(node, "scaleV"), 0.01f);
            result.uvOffset[0] = ParamFloat(node, "offsetU");
            result.uvOffset[1] = ParamFloat(node, "offsetV");
            outputs[0].push_back(std::move(result));
        }
        return;
    }

    if (std::strcmp(type, "uv.atlas") == 0) {
        // 立体は 6 面に開いてから並べる。
        ShapeSet& faces = outputs[0];
        for (const Shape& shape : input) {
            if (shape.IsFace() || shape.round) {
                // 円柱は立体のまま、側面と上下の蓋をまとめた 1 つの矩形を割り当てる。
                faces.push_back(shape);
            } else {
                SideFaces(shape, node.id, faces);
                faces.push_back(TopFace(shape, node.id));
                faces.push_back(BottomFace(shape, node.id));
            }
        }
        static constexpr int kResolutions[] = {512, 1024, 2048, 4096};
        PackAtlas(faces, ParamFloat(node, "density"), kResolutions[std::clamp(ParamInt(node, "resolution"), 0, 3)],
                  std::clamp(ParamInt(node, "padding"), 0, 64), ParamInt(node, "share") == 1, ParamInt(node, "fit") == 1);
        return;
    }

    if (std::strcmp(type, "mat.set") == 0) {
        const std::string& material = ParamText(node, "material");
        const std::string& alt = ParamText(node, "alt");
        const float ratio = ParamFloat(node, "ratio");
        for (const Shape& shape : input) {
            Shape result = shape;
            const bool useAlt = !alt.empty() && Random01(nodeSeed, shape.id) < ratio;
            result.material = useAlt ? alt : material;
            outputs[0].push_back(std::move(result));
        }
        return;
    }
}

// 部品を置く場所を、ふつうの形状と同じように振り分けられるノードか（番号・タグ・ID しか見ないもの）。
bool SortsParts(const char* type) {
    for (const char* name : {"shape.select", "shape.tag", "shape.merge", "shape.pattern", "shape.random"}) {
        if (std::strcmp(type, name) == 0) return true;
    }
    return false;
}

// 曲線と曲面をそのまま渡してよいノードか。ほかのノードは箱や平らな面のためのものなので、曲線と曲面は素通りさせる。
bool TakesSurfaces(const char* type) {
    return SortsParts(type) || std::strncmp(type, "curve.", 6) == 0 || std::strncmp(type, "surface.", 8) == 0 ||
           std::strcmp(type, "mat.set") == 0 || std::strcmp(type, "uv.project") == 0;
}

// 面を三角形にする。withBakeUvs なら、頂点と同じ並びでベイク用の UV も足す。
void AppendFace(BuildingMesh& mesh, const Shape& face, bool withBakeUvs) {
    const Vec3 x = face.axisX, y = face.axisY, n = face.axisZ;
    const float sx = face.size.x, sy = face.size.y;
    // 面の中の座標（左下が原点）。上辺は taper のぶん内側へ寄る。
    const float topLeft = std::clamp(face.taper[0], 0.0f, sx);
    const float topRight = std::max(sx - std::clamp(face.taper[1], 0.0f, sx), topLeft);
    const bool triangle = (topRight - topLeft) <= kMinSize;
    std::vector<Vec2> corners;
    std::vector<uint32_t> triangles;
    if (face.IsPolygon()) {
        corners = face.polygon;
        triangles = Triangulate(corners);
    } else if (triangle) {
        corners = {{0.0f, 0.0f}, {sx, 0.0f}, {(topLeft + topRight) * 0.5f, sy}};
        triangles = {0, 1, 2};
    } else {
        corners = {{0.0f, 0.0f}, {sx, 0.0f}, {topRight, sy}, {topLeft, sy}};
        triangles = {0, 1, 2, 0, 2, 3};
    }

    const Vec3 tangent = face.uvRotate ? -y : x;
    const uint32_t first = static_cast<uint32_t>(mesh.vertices.size());
    for (const Vec2& corner : corners) {
        const float lx = corner.x, ly = corner.y;
        const Vec3 p = face.origin + x * lx + y * ly;
        // UV（V は下向き）。連続: 建物の座標への射影なので、同じ壁を割った面どうしで模様が続く。
        float u = 0.0f, v = 0.0f;
        switch (face.uvMode) {
            case 1:
                u = lx;
                v = sy - ly;
                break;
            case 2:
                u = lx / sx;
                v = 1.0f - ly / sy;
                break;
            default:
                u = Dot(p, x);
                v = -Dot(p, y);
                break;
        }
        if (face.uvRotate) {
            const float rotatedU = v;
            v = (face.uvMode == 2) ? 1.0f - u : -u;
            u = rotatedU;
        }
        renderer::MeshVertex vertex;
        vertex.position = {p.x, p.y, p.z};
        vertex.normal = {n.x, n.y, n.z};
        vertex.tangent = {tangent.x, tangent.y, tangent.z, -1.0f};
        vertex.uv = {u * face.uvScale[0] + face.uvOffset[0], v * face.uvScale[1] + face.uvOffset[1]};
        mesh.vertices.push_back(vertex);
        if (withBakeUvs) {
            DirectX::XMFLOAT2 bake{0.0f, 0.0f};
            if (face.atlasValid) {
                bake.x = face.atlasRect[0] + (lx / sx) * (face.atlasRect[2] - face.atlasRect[0]);
                bake.y = face.atlasRect[1] + (1.0f - ly / sy) * (face.atlasRect[3] - face.atlasRect[1]);
            }
            mesh.bakeUvs.push_back(bake);
        }
        mesh.boundsMin = {std::min(mesh.boundsMin.x, p.x), std::min(mesh.boundsMin.y, p.y), std::min(mesh.boundsMin.z, p.z)};
        mesh.boundsMax = {std::max(mesh.boundsMax.x, p.x), std::max(mesh.boundsMax.y, p.y), std::max(mesh.boundsMax.z, p.z)};
    }
    // 表から見て反時計回り。
    for (const uint32_t index : triangles) mesh.indices.push_back(first + index);
}

}  // namespace

// 点をなめらかに通る閉じた曲線（Catmull-Rom）。点の間隔が不揃いでも膨らみすぎないよう、間隔の平方根で刻む。
std::vector<Point2> CurvePoints(const std::vector<Point2>& controls, int segments) {
    std::vector<Point2> source;
    for (const Point2& p : controls) {
        if (source.empty() || std::hypot(p.x - source.back().x, p.z - source.back().z) > 0.001f) source.push_back(p);
    }
    while (source.size() > 1 && std::hypot(source.front().x - source.back().x, source.front().z - source.back().z) <= 0.001f) source.pop_back();
    const size_t count = source.size();
    if (count < 3) return {};
    const auto mix = [](const Point2& a, const Point2& b, float ta, float tb, float t) {
        const float k = (t - ta) / (tb - ta);
        return Point2{a.x + (b.x - a.x) * k, a.z + (b.z - a.z) * k};
    };
    std::vector<Point2> points;
    for (size_t i = 0; i < count; ++i) {
        const Point2 &p0 = source[(i + count - 1) % count], &p1 = source[i], &p2 = source[(i + 1) % count], &p3 = source[(i + 2) % count];
        const auto step = [](const Point2& a, const Point2& b) { return std::sqrt(std::max(std::hypot(b.x - a.x, b.z - a.z), 1e-4f)); };
        const float t1 = step(p0, p1), t2 = t1 + step(p1, p2), t3 = t2 + step(p2, p3);
        for (int k = 0; k < segments; ++k) {
            const float t = t1 + (t2 - t1) * static_cast<float>(k) / static_cast<float>(segments);
            const Point2 a1 = mix(p0, p1, 0.0f, t1, t), a2 = mix(p1, p2, t1, t2, t), a3 = mix(p2, p3, t2, t3, t);
            const Point2 b1 = mix(a1, a2, 0.0f, t2, t), b2 = mix(a2, a3, t1, t3, t);
            points.push_back(mix(b1, b2, t1, t2, t));
        }
    }
    return points;
}

ShapeSet EvaluateShapes(const Graph& graph, const EvaluateOptions& options) {
    const Node* output = graph.FindOutputNode();
    if (output == nullptr) return {};
    const uint64_t seed = HashCombine(graph.seed, options.instanceSeed);

    // ノードごとの出力（出力ピンの並び）。
    std::unordered_map<uint64_t, std::vector<ShapeSet>> results;
    for (const uint64_t id : graph.EvaluationOrder()) {
        const Node* node = graph.FindNode(id);
        if (node == nullptr) continue;
        // 入力ピンごとに、繋がった集合をリンクの並び順に合わせる。
        std::vector<ShapeSet> inputs(std::max<size_t>(node->def->inputs.size(), 1));
        for (const Link& link : graph.links) {
            if (link.toNode != id || link.toPin < 0 || link.toPin >= static_cast<int>(inputs.size())) continue;
            ShapeSet& input = inputs[static_cast<size_t>(link.toPin)];
            const auto source = results.find(link.fromNode);
            if (source == results.end()) continue;
            if (link.fromPin < 0 || link.fromPin >= static_cast<int>(source->second.size())) continue;
            const ShapeSet& shapes = source->second[static_cast<size_t>(link.fromPin)];
            input.insert(input.end(), shapes.begin(), shapes.end());
        }
        if (node == output) return inputs[0];
        std::vector<ShapeSet> outputs(node->def->outputs.size());
        // 部品は形を持たないので、形を変えるノードには渡さず、最初の出力へそのまま通す。
        ShapeSet parts;
        if (!SortsParts(node->def->type)) {
            for (size_t pin = 0; pin < inputs.size(); ++pin) {
                if (pin == 0) std::copy_if(inputs[pin].begin(), inputs[pin].end(), std::back_inserter(parts), [](const Shape& s) { return s.IsPart(); });
                std::erase_if(inputs[pin], [](const Shape& s) { return s.IsPart(); });
            }
        }
        if (!TakesSurfaces(node->def->type)) {
            const bool along = std::strcmp(node->def->type, "shape.along") == 0;  // 曲線にも並べられる
            const auto passes = [along](const Shape& s) { return s.IsSheet() || (s.IsCurve() && !along); };
            std::copy_if(inputs[0].begin(), inputs[0].end(), std::back_inserter(parts), passes);
            for (ShapeSet& input : inputs) std::erase_if(input, passes);
        }
        EvaluateNode(*node, inputs, seed, options, outputs);
        if (!outputs.empty()) outputs[0].insert(outputs[0].end(), parts.begin(), parts.end());
        results.emplace(id, std::move(outputs));
    }
    return {};
}

BuildingMesh BuildMesh(const ShapeSet& shapes) {
    // マテリアルごとに面を集める（最初に出てきた順）。
    std::vector<std::string> materials;
    std::vector<ShapeSet> groups;
    auto groupOf = [&](const std::string& material) -> ShapeSet& {
        const std::string& name = material.empty() ? std::string(kDefaultMaterial) : material;
        for (size_t i = 0; i < materials.size(); ++i) {
            if (materials[i] == name) return groups[i];
        }
        materials.push_back(name);
        groups.emplace_back();
        return groups.back();
    };
    BuildingMesh mesh;
    for (const Shape& shape : shapes) {
        if (shape.IsPart()) {
            const float s = shape.partScale;
            const Vec3 x = shape.axisX * s, y = shape.axisY * s, z = shape.axisZ * s, o = shape.origin;
            mesh.parts.push_back(PartInstance{
                shape.part, DirectX::XMFLOAT4X4{x.x, x.y, x.z, 0.0f, y.x, y.y, y.z, 0.0f, z.x, z.y, z.z, 0.0f, o.x, o.y, o.z, 1.0f},
                shape.partVariant, shape.partVariantKey});
            continue;
        }
        if (shape.IsCurve()) continue;  // 曲線だけでは形にならない
        ShapeSet& group = groupOf(shape.material);
        if (shape.IsFace() || shape.round) {
            // 円柱は立体のまま持ち、三角形にするときに開く。
            group.push_back(shape);
        } else {
            // 立体は 6 面の箱にする。
            ShapeSet faces;
            SideFaces(shape, 0, faces);
            faces.push_back(TopFace(shape, 0));
            faces.push_back(BottomFace(shape, 0));
            group.insert(group.end(), faces.begin(), faces.end());
        }
    }

    // ベイク用の UV は、割り付けのある面が 1 つでもあれば全頂点ぶん作る（無い面は 0, 0）。
    bool withBakeUvs = false;
    for (const ShapeSet& group : groups) {
        for (const Shape& face : group) withBakeUvs = withBakeUvs || face.atlasValid;
    }

    mesh.boundsMin = {FLT_MAX, FLT_MAX, FLT_MAX};
    mesh.boundsMax = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (size_t i = 0; i < groups.size(); ++i) {
        SubMesh sub;
        sub.indexOffset = static_cast<uint32_t>(mesh.indices.size());
        sub.material = materials[i];
        for (const Shape& face : groups[i]) {
            if (face.IsSheet()) {
                AppendSheet(mesh, face, withBakeUvs);
                continue;
            }
            if (face.size.x <= kMinSize || face.size.y <= kMinSize) continue;
            if (face.IsFace()) {
                AppendFace(mesh, face, withBakeUvs);
            } else {
                AppendCylinder(mesh, face, withBakeUvs);
            }
        }
        sub.indexCount = static_cast<uint32_t>(mesh.indices.size()) - sub.indexOffset;
        if (sub.indexCount > 0) mesh.subMeshes.push_back(std::move(sub));
    }
    if (mesh.vertices.empty()) {
        mesh.boundsMin = {0.0f, 0.0f, 0.0f};
        mesh.boundsMax = {0.0f, 0.0f, 0.0f};
    }
    return mesh;
}

ShapeSet DropThinSolids(ShapeSet shapes, float size) {
    std::erase_if(shapes, [&](const Shape& shape) {
        if (shape.IsPart() || shape.IsFace()) return false;
        const float x = shape.size.x, y = shape.size.y, z = shape.size.z;
        return std::max(std::min(x, y), std::min(std::max(x, y), z)) < size;
    });
    return shapes;
}

namespace {

// 立体の中か（表面は外）。
bool InsideSolid(const Shape& solid, const Vec3& point) {
    const Vec3 local = point + solid.origin * -1.0f;
    const float x = Dot(local, solid.axisX), y = Dot(local, solid.axisY), z = Dot(local, solid.axisZ);
    if (x <= 0.0f || y <= 0.0f || z <= 0.0f || x >= solid.size.x || y >= solid.size.y || z >= solid.size.z) return false;
    return !solid.IsPolygon() || PointInPolygon(solid.polygon, x, y);
}

// 面が、ほかの立体にすっかり隠れているか。面のすぐ外側の点を格子で調べる。
bool IsCovered(const Shape& face, const ShapeSet& solids) {
    constexpr int kGrid = 8;
    for (int i = 0; i < kGrid; ++i) {
        for (int k = 0; k < kGrid; ++k) {
            const float x = face.size.x * (static_cast<float>(i) + 0.5f) / kGrid;
            const float y = face.size.y * (static_cast<float>(k) + 0.5f) / kGrid;
            if (face.IsPolygon() && !PointInPolygon(face.polygon, x, y)) continue;
            const Vec3 point = face.origin + face.axisX * x + face.axisY * y + face.axisZ * 0.02f;
            if (std::none_of(solids.begin(), solids.end(), [&](const Shape& s) { return InsideSolid(s, point); })) return false;
        }
    }
    return true;
}

bool Near(const Vec3& a, const Vec3& b) {
    const Vec3 d = a + b * -1.0f;
    return Dot(d, d) < 1e-4f;
}

// 断面が同じで、下の立体のすぐ上に載っているか（階ごとに割った胴を 1 つに戻すため）。
bool StacksOn(const Shape& below, const Shape& above) {
    if (!Near(below.axisX, above.axisX) || !Near(below.axisY, above.axisY) || below.round != above.round) return false;
    if (std::abs(below.size.x - above.size.x) > 0.01f || std::abs(below.size.y - above.size.y) > 0.01f) return false;
    if (below.topScale != 1.0f || above.topScale != 1.0f || below.polygon.size() != above.polygon.size()) return false;
    for (size_t i = 0; i < below.polygon.size(); ++i) {
        if (std::abs(below.polygon[i].x - above.polygon[i].x) + std::abs(below.polygon[i].y - above.polygon[i].y) > 0.01f) return false;
    }
    return Near(below.origin + below.axisZ * below.size.z, above.origin);
}

// 形状を軸に沿って囲む箱。
struct Box {
    Vec3 mn, mx;
    Vec3 normal;            // 面の向き
    bool oriented = false;  // 向きのある形（面）か。立体と部品は、どの向きの面も支える
};

// 出来上がりの形状の箱。外形の面のそばに、本当に何かあるかを調べる。
// 部品は形を持たず大きさが分からないので、置いた所のまわりを囲む。
std::vector<Box> SupportBoxes(const ShapeSet& shapes) {
    constexpr float kReach = 1.0f, kPartReach = 3.0f;
    std::vector<Box> boxes;
    boxes.reserve(shapes.size());
    for (const Shape& shape : shapes) {
        if (shape.IsCurve() || shape.IsSheet()) continue;
        Box box{shape.origin, shape.origin, shape.axisZ, shape.IsFace() && !shape.IsPart()};
        for (int corner = 1; corner < 8 && !shape.IsPart(); ++corner) {
            const Vec3 p = shape.origin + shape.axisX * ((corner & 1) ? shape.size.x : 0.0f) +
                           shape.axisY * ((corner & 2) ? shape.size.y : 0.0f) + shape.axisZ * ((corner & 4) ? shape.size.z : 0.0f);
            box.mn = {std::min(box.mn.x, p.x), std::min(box.mn.y, p.y), std::min(box.mn.z, p.z)};
            box.mx = {std::max(box.mx.x, p.x), std::max(box.mx.y, p.y), std::max(box.mx.z, p.z)};
        }
        const float reach = shape.IsPart() ? kPartReach : kReach;
        box.mn = box.mn + Vec3{-reach, -reach, -reach};
        box.mx = box.mx + Vec3{reach, reach, reach};
        boxes.push_back(box);
    }
    return boxes;
}

// 面のうち、出来上がりの形状がそばにある割合（0〜1）。facing なら、向きの同じ面だけを数える。
float SupportedShare(const Shape& face, const std::vector<Box>& boxes, bool facing = false) {
    constexpr int kGrid = 5;
    int total = 0, found = 0;
    size_t last = 0;  // となりの点は、同じ形状に載っていることが多い
    for (int i = 0; i < kGrid; ++i) {
        for (int k = 0; k < kGrid; ++k) {
            const float x = face.size.x * (static_cast<float>(i) + 0.5f) / kGrid;
            const float y = face.size.y * (static_cast<float>(k) + 0.5f) / kGrid;
            if (face.IsPolygon() && !PointInPolygon(face.polygon, x, y)) continue;
            const Vec3 p = face.origin + face.axisX * x + face.axisY * y;
            const auto holds = [&](const Box& b) {
                if (facing && b.oriented && Dot(b.normal, face.axisZ) < 0.999f) return false;
                return p.x >= b.mn.x && p.x <= b.mx.x && p.y >= b.mn.y && p.y <= b.mx.y && p.z >= b.mn.z && p.z <= b.mx.z;
            };
            ++total;
            if (last < boxes.size() && holds(boxes[last])) {
                ++found;
                continue;
            }
            const auto it = std::find_if(boxes.begin(), boxes.end(), holds);
            if (it == boxes.end()) continue;
            last = static_cast<size_t>(it - boxes.begin());
            ++found;
        }
    }
    return (total > 0) ? static_cast<float>(found) / static_cast<float>(total) : 1.0f;
}

// 上向きの面 f の、点 p の真上か真下にある所の高さ。面の外なら false。
bool HeightOn(const Shape& f, const Vec3& p, float& out) {
    if (f.axisZ.y < 0.3f) return false;
    const Vec3 local = p + f.origin * -1.0f;
    const float rise = -Dot(local, f.axisZ) / f.axisZ.y;
    const Vec3 on = local + Vec3{0.0f, rise, 0.0f};
    const float u = Dot(on, f.axisX), v = Dot(on, f.axisY);
    if (u < 0.0f || v < 0.0f || u > f.size.x || v > f.size.y) return false;
    if (f.IsPolygon() && !PointInPolygon(f.polygon, u, v)) return false;
    out = p.y + rise;
    return true;
}

// 上から見た高さが、出来上がりの形状と外形（faces）で合う割合（0〜1）。
float MatchFromAbove(const ShapeSet& shapes, const ShapeSet& faces, const Box& bounds) {
    constexpr int kGrid = 24;
    constexpr float kLow = 2.0f, kTolerance = 2.0f;  // これより低い所（地面の床など）は比べない / 合うとみなす差（m）
    ShapeSet tops;
    for (const Shape& shape : shapes) {
        if (shape.IsPart() || shape.IsCurve()) continue;
        tops.push_back(shape.IsFace() ? shape : TopFace(shape, 0));
    }
    const auto highest = [](const ShapeSet& set, const Vec3& p) {
        float best = -FLT_MAX, height = 0.0f;
        for (const Shape& f : set) {
            if (HeightOn(f, p, height)) best = std::max(best, height);
        }
        return best;
    };
    int total = 0, found = 0;
    for (int i = 0; i < kGrid; ++i) {
        for (int k = 0; k < kGrid; ++k) {
            const Vec3 p{bounds.mn.x + (bounds.mx.x - bounds.mn.x) * (static_cast<float>(i) + 0.5f) / kGrid, bounds.mn.y,
                         bounds.mn.z + (bounds.mx.z - bounds.mn.z) * (static_cast<float>(k) + 0.5f) / kGrid};
            const float height = highest(tops, p);
            if (height < bounds.mn.y + kLow) continue;
            ++total;
            found += std::abs(highest(faces, p) - height) < kTolerance;
        }
    }
    return (total > 0) ? static_cast<float>(found) / static_cast<float>(total) : 1.0f;
}

// 水平な面のうち、同じ高さ（上下 1.5 m まで）の上向きの面が faces にある割合（0〜1）。
float RoofedShare(const Shape& face, const ShapeSet& faces) {
    constexpr int kGrid = 12;
    int total = 0, found = 0;
    for (int i = 0; i < kGrid; ++i) {
        for (int k = 0; k < kGrid; ++k) {
            const float x = face.size.x * (static_cast<float>(i) + 0.5f) / kGrid;
            const float y = face.size.y * (static_cast<float>(k) + 0.5f) / kGrid;
            if (face.IsPolygon() && !PointInPolygon(face.polygon, x, y)) continue;
            const Vec3 p = face.origin + face.axisX * x + face.axisY * y;
            ++total;
            found += std::any_of(faces.begin(), faces.end(), [&](const Shape& f) {
                float height = 0.0f;
                return HeightOn(f, p, height) && std::abs(height - p.y) < 1.5f;
            });
        }
    }
    return (total > 0) ? static_cast<float>(found) / static_cast<float>(total) : 1.0f;
}

// 立体の側面と上面のうち、出来上がりの形状がそばにある割合（面積で重みを付ける）。
float SupportedShareOfSolid(const Shape& solid, const std::vector<Box>& boxes) {
    ShapeSet faces;
    SideFaces(solid, 0, faces);
    faces.push_back(TopFace(solid, 0));
    float area = 0.0f, supported = 0.0f;
    for (const Shape& face : faces) {
        const float a = face.size.x * face.size.y;
        area += a;
        supported += a * SupportedShare(face, boxes);
    }
    return (area > 0.0f) ? supported / area : 0.0f;
}

}  // namespace

Hull BuildHull(const ShapeSet& masses, const ShapeSet& shapes) {
    // 全体の大きさ（外接する箱の対角線）。
    Vec3 mn{FLT_MAX, FLT_MAX, FLT_MAX}, mx{-FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (const Shape& shape : shapes) {
        if (shape.IsPart()) continue;
        for (int corner = 0; corner < 8; ++corner) {
            const Vec3 p = shape.origin + shape.axisX * ((corner & 1) ? shape.size.x : 0.0f) +
                           shape.axisY * ((corner & 2) ? shape.size.y : 0.0f) + shape.axisZ * ((corner & 4) ? shape.size.z : 0.0f);
            mn = {std::min(mn.x, p.x), std::min(mn.y, p.y), std::min(mn.z, p.z)};
            mx = {std::max(mx.x, p.x), std::max(mx.y, p.y), std::max(mx.z, p.z)};
        }
    }
    Hull hull;
    if (mn.x > mx.x) return hull;
    // 輪郭に沿わせた形（shape.sweep）や曲面（surface.*）を含む建物は、立体だけでは表せないので外形を作らない。
    if (std::any_of(masses.begin(), masses.end(), [](const Shape& s) { return s.IsFace(); })) return hull;
    if (std::any_of(shapes.begin(), shapes.end(), [](const Shape& s) { return s.IsSheet(); })) return hull;
    const Vec3 extent = mx + mn * -1.0f;
    const float diagonal = std::sqrt(Dot(extent, extent));

    // 外形にする立体: 面に開かれた立体と、立体のまま出た箱のうち、遠くからでも形の分かる大きさのもの。
    const float minimum = std::max(diagonal * 0.025f, 1.0f);
    ShapeSet solids;
    const auto collect = [&](const Shape& shape) {
        if (shape.IsPart() || shape.IsFace()) return;
        float size[3] = {shape.size.x, shape.size.y, shape.size.z};
        std::sort(size, size + 3);
        if (size[1] < minimum || (size[0] < minimum * 0.5f && size[1] < minimum * 3.0f)) return;
        const auto same = [&](const Shape& s) {
            return Near(s.origin, shape.origin) && Near(s.size, shape.size) && Near(s.axisX, shape.axisX) && Near(s.axisY, shape.axisY);
        };
        if (std::any_of(solids.begin(), solids.end(), same)) return;
        Shape solid = shape;
        if (solid.round && solid.dome == 0 && solid.topScale == 1.0f) {
            // 円柱は八角柱にする。
            for (int i = 0; i < 8; ++i) {
                const float angle = (static_cast<float>(i) + 0.5f) * 0.78539816f;
                solid.polygon.push_back(Vec2{solid.size.x * (0.5f + 0.5f * std::cos(angle)), solid.size.y * (0.5f + 0.5f * std::sin(angle))});
            }
        }
        solid.round = false;
        solid.dome = 0;
        solids.push_back(std::move(solid));
    };
    for (const Shape& shape : masses) collect(shape);
    for (const Shape& shape : shapes) collect(shape);
    for (bool merged = true; merged;) {
        merged = false;
        for (size_t i = 0; i < solids.size() && !merged; ++i) {
            for (size_t k = 0; k < solids.size(); ++k) {
                if (i == k || !StacksOn(solids[i], solids[k])) continue;
                solids[i].size.z += solids[k].size.z;
                solids.erase(solids.begin() + static_cast<std::ptrdiff_t>(k));
                merged = true;
                break;
            }
        }
    }
    // 斜めの面や部品を置くための足場に使っただけで、出来上がりに残っていない立体は、外形に入れない。
    const std::vector<Box> support = SupportBoxes(shapes);
    constexpr float kMinSolidSupport = 0.6f, kMinFaceSupport = 0.35f, kMaxScaffold = 0.2f;
    Box whole{mn, mx};
    for (const Box& box : support) {
        whole.mn = {std::min(whole.mn.x, box.mn.x), std::min(whole.mn.y, box.mn.y), std::min(whole.mn.z, box.mn.z)};
        whole.mx = {std::max(whole.mx.x, box.mx.x), std::max(whole.mx.y, box.mx.y), std::max(whole.mx.z, box.mx.z)};
    }
    float keptArea = 0.0f, droppedArea = 0.0f;
    const auto scaffold = [&](const Shape& solid) {
        ShapeSet faces;
        SideFaces(solid, 0, faces);
        for (const Shape& face : faces) {
            for (const Vec3& p : {face.origin, face.origin + face.axisX * face.size.x + face.axisY * face.size.y}) {
                if (p.x < whole.mn.x || p.y < whole.mn.y || p.z < whole.mn.z || p.x > whole.mx.x || p.y > whole.mx.y || p.z > whole.mx.z) return true;
            }
        }
        return SupportedShareOfSolid(solid, support) < kMinSolidSupport;
    };
    std::erase_if(solids, [&](const Shape& solid) {
        const float area = 2.0f * (solid.size.x + solid.size.y) * solid.size.z + solid.size.x * solid.size.y;
        const bool drop = scaffold(solid);
        (drop ? droppedArea : keptArea) += area;
        return drop;
    });
    // 多くを足場から組んだ建物は、残った立体だけでは形が欠ける。外形を作らず、細部を省いた形で描く。
    if (droppedArea > kMaxScaffold * (droppedArea + keptArea)) return hull;
    // 大きい順に、決まった数まで。
    constexpr size_t kMaxSolids = 32, kMaxFaces = 96;
    std::stable_sort(solids.begin(), solids.end(), [](const Shape& a, const Shape& b) {
        return a.size.x * a.size.y * a.size.z > b.size.x * b.size.y * b.size.z;
    });
    if (solids.size() > kMaxSolids) solids.resize(kMaxSolids);

    ShapeSet faces;
    for (size_t i = 0; i < solids.size(); ++i) {
        ShapeSet own;
        SideFaces(solids[i], 0, own);
        own.push_back(TopFace(solids[i], 0));
        ShapeSet others = solids;
        others.erase(others.begin() + static_cast<std::ptrdiff_t>(i));
        // 斜めの壁を 1 枚だけ取るための三角柱は、同じ向きの面が残っていない側面を持つ。その側面と上面は使わない。
        const auto leftover = [&](const Shape& face) {
            return face.axisZ.y < 0.5f && !IsCovered(face, others) && SupportedShare(face, support, true) < kMinFaceSupport;
        };
        if (solids[i].polygon.size() == 3 && std::any_of(own.begin(), own.end(), leftover)) {
            std::erase_if(own, [&](const Shape& face) { return face.axisZ.y > 0.5f || leftover(face); });
        }
        for (Shape& face : own) {
            if (face.size.x < 0.05f || face.size.y < 0.05f || IsCovered(face, others) || SupportedShare(face, support) < kMinFaceSupport) continue;
            faces.push_back(std::move(face));
        }
    }
    // 傾いた大きな面（屋根）は、立体から作られていないので、出来上がりから拾う。
    for (const Shape& shape : shapes) {
        if (shape.IsPart() || !shape.IsFace() || shape.axisZ.y < 0.05f || shape.axisZ.y > 0.98f) continue;
        if (std::min(shape.size.x, shape.size.y) >= minimum && !IsCovered(shape, solids)) faces.push_back(shape);
    }
    // 平らな屋根が、立体ではなく面だけで作られていれば、それも拾う。大きい順に、まだ屋根の無い所だけ。
    std::vector<const Shape*> roofs;
    for (const Shape& shape : shapes) {
        if (shape.IsPart() || !shape.IsFace() || shape.axisZ.y <= 0.98f || std::min(shape.size.x, shape.size.y) < minimum) continue;
        roofs.push_back(&shape);
    }
    std::stable_sort(roofs.begin(), roofs.end(), [](const Shape* a, const Shape* b) { return a->size.x * a->size.y > b->size.x * b->size.y; });
    for (const Shape* roof : roofs) {
        if (RoofedShare(*roof, faces) < 0.5f && !IsCovered(*roof, solids)) faces.push_back(*roof);
    }
    if (solids.empty() || faces.empty()) return hull;
    std::stable_sort(faces.begin(), faces.end(),
                     [](const Shape& a, const Shape& b) { return a.size.x * a.size.y > b.size.x * b.size.y; });
    if (faces.size() > kMaxFaces) faces.resize(kMaxFaces);
    // 上から見て形が合わなければ、外形を作らず、細部を省いた形で描く。
    constexpr float kMinMatch = 0.7f;
    if (MatchFromAbove(shapes, faces, Box{mn, mx}) < kMinMatch) return hull;

    // 全体の対角線が kTexels ピクセルになる細かさで詰める。いちばん大きい絵でも入らなければ、粗くする。
    constexpr float kTexels = 360.0f;
    const float density = kTexels / diagonal;
    for (const int resolution : {128, 256, 512}) {
        PackAtlas(faces, density, resolution, kHullPadding, false, false);
        hull.resolution = resolution;
        const Shape& first = faces.front();
        if (first.atlasValid && (first.atlasRect[2] - first.atlasRect[0]) * static_cast<float>(resolution) >= first.size.x * density * 0.99f) break;
    }
    if (!faces.front().atlasValid) return {};
    const Shape& largest = faces.front();
    hull.uvScale = (largest.atlasRect[2] - largest.atlasRect[0]) * static_cast<float>(hull.resolution) / largest.size.x / 512.0f;
    hull.faces = std::move(faces);
    hull.mesh.boundsMin = {FLT_MAX, FLT_MAX, FLT_MAX};
    hull.mesh.boundsMax = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (const Shape& face : hull.faces) AppendFace(hull.mesh, face, true);
    for (size_t i = 0; i < hull.mesh.vertices.size(); ++i) {
        hull.mesh.vertices[i].uv = {hull.mesh.bakeUvs[i].x / hull.uvScale, hull.mesh.bakeUvs[i].y / hull.uvScale};
    }
    hull.mesh.bakeUvs.clear();
    return hull;
}

BuildingMesh Evaluate(const Graph& graph, const EvaluateOptions& options) {
    return BuildMesh(EvaluateShapes(graph, options));
}

size_t CountElements(const Graph& graph) {
    return EvaluateShapes(graph).size();
}

std::vector<uint8_t> DrawUvLayout(const ShapeSet& shapes, int size) {
    size = std::max(size, 1);
    std::vector<uint8_t> image(static_cast<size_t>(size) * static_cast<size_t>(size) * 4);
    for (size_t i = 0; i < image.size(); i += 4) {
        image[i] = image[i + 1] = 28;
        image[i + 2] = 32;
        image[i + 3] = 255;
    }
    for (const Shape& shape : shapes) {
        if (!shape.atlasValid) continue;
        // マテリアルごとの色。面の境目が見えるよう、面ごとに少しだけ明るさを変える。
        uint64_t hash = 1469598103934665603ull;
        for (const char c : shape.material) hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ull;
        hash = HashMix(hash);
        const float shade = 0.8f + 0.2f * Random01(shape.id, 1);
        const uint8_t color[3] = {
            static_cast<uint8_t>((90.0f + static_cast<float>(hash & 0x7F)) * shade),
            static_cast<uint8_t>((90.0f + static_cast<float>((hash >> 8) & 0x7F)) * shade),
            static_cast<uint8_t>((90.0f + static_cast<float>((hash >> 16) & 0x7F)) * shade),
        };
        const float scale = static_cast<float>(size);
        const int x0 = std::clamp(static_cast<int>(std::lround(shape.atlasRect[0] * scale)), 0, size);
        const int y0 = std::clamp(static_cast<int>(std::lround(shape.atlasRect[1] * scale)), 0, size);
        const int x1 = std::clamp(static_cast<int>(std::lround(shape.atlasRect[2] * scale)), 0, size);
        const int y1 = std::clamp(static_cast<int>(std::lround(shape.atlasRect[3] * scale)), 0, size);
        for (int py = y0; py < y1; ++py) {
            for (int px = x0; px < x1; ++px) {
                uint8_t* pixel = &image[(static_cast<size_t>(py) * static_cast<size_t>(size) + static_cast<size_t>(px)) * 4];
                pixel[0] = color[0];
                pixel[1] = color[1];
                pixel[2] = color[2];
            }
        }
    }
    return image;
}

}  // namespace tg::building
