#include "vegetation/Evaluator.h"

#include "ui/Localization.h"
#include "vegetation/CrownField.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>

namespace tg::vegetation {
using namespace DirectX;
using renderer::MeshData;
using renderer::MeshVertex;
namespace {

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kDegrees = kPi / 180.0f;
// 値の付け方しだいで際限なく増えるので、全体の数に上限を置く。
constexpr size_t kMaxStems = 60000;
constexpr size_t kMaxCards = 200000;
constexpr int kMaxSegments = 512;

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};
constexpr Vec3 kUp{0.0f, 1.0f, 0.0f};
Vec3 operator+(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator-(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 operator*(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Length(const Vec3& a) { return std::sqrt(Dot(a, a)); }
Vec3 Normalize(const Vec3& a, const Vec3& fallback = kUp) {
    const float length = Length(a);
    return length > 1.0e-6f ? a * (1.0f / length) : fallback;
}
float Lerp(float a, float b, float t) { return a + (b - a) * t; }
Vec3 Lerp(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }
Vec3 Perpendicular(const Vec3& v) { return Normalize(Cross(v, std::abs(v.x) < 0.9f ? Vec3{1, 0, 0} : Vec3{0, 0, 1}), {0, 0, 1}); }
// 水平な横の向き。真上を向いた軸では任意の横。
Vec3 Sideways(const Vec3& axis) {
    const Vec3 side = Cross(axis, kUp);
    return Length(side) > 1.0e-4f ? Normalize(side) : Perpendicular(axis);
}
Vec3 Heading(float yaw, float pitch) { return {std::cos(pitch) * std::cos(yaw), std::sin(pitch), std::cos(pitch) * std::sin(yaw)}; }
XMFLOAT3 ToFloat3(const Vec3& v) { return {v.x, v.y, v.z}; }

uint64_t HashMix(uint64_t value) {
    value += 0x9E3779B97F4A7C15ull;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
    return value ^ (value >> 31);
}
uint64_t HashCombine(uint64_t a, uint64_t b) { return HashMix(a ^ HashMix(b)); }

// 枝 1 本・房の並び 1 つごとに独立した乱数の列。LOD や隣の枝の数で、ほかの枝の形が変わらない。
struct Random {
    uint64_t seed = 0;
    uint64_t next = 0;
    float Unit() { return static_cast<float>(HashCombine(seed, next++) >> 40) / static_cast<float>(1ull << 24); }
    float Between(float a, float b) { return Lerp(a, b, Unit()); }
    float Signed() { return Between(-1.0f, 1.0f); }
    float Sign() { return Unit() < 0.5f ? -1.0f : 1.0f; }
    float Gauss() {
        const float radius = std::sqrt(-2.0f * std::log(1.0f - Unit()));
        return radius * std::cos(2.0f * kPi * Unit());
    }
};

// 幹か枝 1 本。
struct Stem {
    uint64_t id = 0;
    std::vector<Vec3> points;
    std::vector<float> radii;
    std::vector<float> along;  // 根元からの長さ
    float crown = 0.0f;        // 樹冠の中の高さ（下 0 〜 上 1）。1 次の枝で決まり、小枝は親から継ぐ
    int level = 0;             // 幹が 0
    bool broken = false;       // 折れた枝。小枝も葉も付かない
    // 分かれた軸は、分かれる前の 1 本の from〜to を受け持つ。付く位置や枝の長さは、分かれる前の長さ（whole）で決める。
    bool cut = false;          // 先を切った軸。先端に葉を付けない
    float whole = 0.0f;        // 分かれる前の長さ。0 なら分かれていない
    float from = 0.0f, to = 1.0f;
    float branchScale = 1.0f;

    float Length() const { return along.empty() ? 0.0f : along.back(); }
    float Whole() const { return whole > 0.0f ? whole : Length(); }
    // この軸の上の長さと、分かれる前の軸での割合の行き来。
    float LocalAt(float share) const { return whole > 0.0f ? (share - from) / (to - from) * Length() : Length() * share; }
    float WholeAt(float at) const { return whole > 0.0f ? (from + (to - from) * at / Length()) * whole : at; }
};
struct StemSample {
    Vec3 position, tangent;
    float radius = 0.0f;
};
StemSample SampleStem(const Stem& stem, float at) {
    const auto upper = std::upper_bound(stem.along.begin() + 1, stem.along.end() - 1, at);
    const size_t i = static_cast<size_t>(upper - stem.along.begin());
    const float t = std::clamp((at - stem.along[i - 1]) / std::max(stem.along[i] - stem.along[i - 1], 1.0e-6f), 0.0f, 1.0f);
    return {Lerp(stem.points[i - 1], stem.points[i], t), Normalize(stem.points[i] - stem.points[i - 1]),
            Lerp(stem.radii[i - 1], stem.radii[i], t)};
}

struct Card {
    Vec3 corners[4];  // 付け根の左・右、先の右・左
    Vec3 normals[4];
    float from = 0.0f, to = 1.0f;  // 画像の、付け根 0 〜 先 1 のどこを貼るか
};
struct CardSet {
    std::array<std::vector<Card>, kMaxLods> lods;
    std::vector<Shoot> shoots;  // LOD0 の房。樹冠の場と芯は全段でこれを使う（段で陰影を変えない）
};
struct Value {
    std::vector<Stem> stems;
    CardSet cards;
    std::array<LodMesh, kMaxLods> meshes;
};

struct Context {
    const Node& node;
    uint64_t seed = 0;

    const ParamValue& P(const char* name) const { return node.params[static_cast<size_t>(node.def->FindParam(name))]; }
    float F(const char* name) const { return P(name)[0]; }
    int I(const char* name, int i = 0) const { return static_cast<int>(std::lround(P(name)[static_cast<size_t>(i)])); }
    float Draw(const char* name, Random& random) const { return random.Between(P(name)[0], P(name)[1]); }
    uint64_t ChildId(uint64_t parent, int index) const { return HashCombine(HashCombine(parent, node.id), static_cast<uint64_t>(index) + 1); }
    Random RandomFor(uint64_t id) const { return Random{HashCombine(seed, id)}; }
};

// 向きを少しずつ変えながら伸ばす。地面より下へは潜らせない。
template <class PitchAt>
void Grow(Stem& stem, const Vec3& start, float yaw, float length, float step, float wander, float ground, Random& random, const PitchAt& pitchAt) {
    const int count = std::clamp(static_cast<int>(length / step), 2, kMaxSegments);
    const float segment = length / static_cast<float>(count);
    Vec3 position = start;
    stem.points.push_back(position);
    stem.along.push_back(0.0f);
    for (int i = 0; i < count; ++i) {
        yaw += random.Gauss() * wander * step;
        position = position + Heading(yaw, pitchAt(static_cast<float>(i) / static_cast<float>(count))) * segment;
        position.y = std::max(position.y, ground);
        stem.along.push_back(stem.along.back() + std::max(Length(position - stem.points.back()), 1.0e-5f));
        stem.points.push_back(position);
    }
}
void SetRadii(Stem& stem, float base, float taper, float tip) {
    const float last = static_cast<float>(stem.points.size() - 1);
    for (size_t i = 0; i < stem.points.size(); ++i) stem.radii.push_back(base * (1.0f - taper * static_cast<float>(i) / last) + tip);
}

void EvaluateTrunk(const Context& c, Value& out) {
    Stem stem;
    stem.id = c.ChildId(0, 0);
    Random random = c.RandomFor(stem.id);
    const float height = c.Draw("height", random), radius = height * c.Draw("radius", random);
    const float yaw = random.Unit() * 2.0f * kPi, lean = c.Draw("lean", random) * kDegrees;
    // 株立ちと根曲がりは別の乱数の列で決め、使わない木の形を変えない。
    Random clump = c.RandomFor(c.ChildId(stem.id, 0));
    const int count = std::max(static_cast<int>(std::lround(clump.Between(c.P("stems")[0] - 0.499f, c.P("stems")[1] + 0.499f))), 1);
    const auto grow = [&](Stem& axis, const Vec3& start, float heading, float length, float base, float top, Random& own) {
        Random bent = c.RandomFor(c.ChildId(axis.id, 1));
        const float low = c.Draw("baseLean", bent) * kDegrees, bend = std::max(c.Draw("baseBend", bent), 0.01f);
        const float droop = c.P("droop")[1] > 0.0f ? c.Draw("droop", bent) * kDegrees : 0.0f;
        Grow(axis, start, heading, length, c.F("step"), c.F("wander"), -c.F("sink"), own, [&](float t) {
            if (low <= top) return kPi * 0.5f - top - droop * t * t;
            const float u = std::min(t / bend, 1.0f);
            return kPi * 0.5f - Lerp(low, top, u * u * (3.0f - 2.0f * u)) - droop * t * t;
        });
        SetRadii(axis, base, c.F("taper"), c.F("radiusMin"));
        out.stems.push_back(std::move(axis));
    };
    const auto start = [&]() -> Vec3 {
        const float spread = count > 1 ? c.F("spread") : 0.0f, x = clump.Signed(), z = clump.Signed();
        return {x * spread, -c.F("sink"), z * spread};
    };
    grow(stem, start(), yaw, height, radius, lean, random);
    for (int k = 1; k < count; ++k) {
        Stem more;
        more.id = c.ChildId(0, k);
        Random own = c.RandomFor(more.id);
        const float scale = std::pow(c.F("stemScale"), static_cast<float>(k));
        const float length = c.Draw("height", own) * scale, thickness = length * c.Draw("radius", own);
        const float around = 2.0f * kPi * static_cast<float>(k) / static_cast<float>(count) * c.F("stemFan");
        const float heading = yaw + around + own.Signed() * c.F("stemYaw") * kDegrees, top = c.Draw("lean", own) * kDegrees;
        grow(more, start(), heading, length, thickness, top, own);
    }
}

// 六角の格子を乱した点から、ドームの面まで軸を立てる。
void EvaluatePatch(const Context& c, Value& out) {
    Random shape = c.RandomFor(c.ChildId(0, 0));
    const float radius = c.Draw("radius", shape), height = c.Draw("height", shape), lobes = c.F("lobes");
    struct Wave { float amount, phase; };
    Wave outline[3];
    constexpr float kLobeCounts[3] = {2.0f, 3.0f, 5.0f}, kLobeShares[3] = {1.0f, 0.875f, 0.5f};
    float reach = 1.0f;
    for (int i = 0; i < 3; ++i) {
        outline[i] = {lobes * kLobeShares[i] * shape.Between(0.75f, 1.25f), shape.Unit() * 2.0f * kPi};
        reach += outline[i].amount;
    }
    struct Bump { float frequency, x, z; };
    Bump bumps[4];
    for (Bump& bump : bumps) bump = {2.0f * kPi / c.F("bumpSize") * shape.Between(0.75f, 1.3f), shape.Unit() * 2.0f * kPi, shape.Unit() * 2.0f * kPi};

    // 広がりに対して間隔が細かすぎるときは、上限に収まるまで間隔を広げる。
    const float extent = radius * reach, spacing = std::max(c.F("spacing"), 2.0f * extent / std::sqrt(static_cast<float>(kMaxStems)));
    const int rows = static_cast<int>(std::ceil(extent / (spacing * 0.866f))), columns = static_cast<int>(std::ceil(extent / spacing)) + 1;
    for (int row = -rows; row <= rows; ++row)
        for (int column = -columns; column <= columns; ++column) {
            Stem stem;
            stem.id = c.ChildId(0, (row + rows) * (columns * 2 + 1) + column + columns + 1);
            Random random = c.RandomFor(stem.id);
            const float scatter = c.F("jitter") * spacing;
            const float x = (static_cast<float>(column) + (row % 2 != 0 ? 0.5f : 0.0f)) * spacing + random.Signed() * scatter;
            const float z = static_cast<float>(row) * spacing * 0.866f + random.Signed() * scatter;
            const float angle = std::atan2(z, x);
            float edge = 1.0f;
            for (int i = 0; i < 3; ++i) edge += outline[i].amount * std::sin(kLobeCounts[i] * angle + outline[i].phase);
            const float u = std::hypot(x, z) / std::max(radius * edge, 1.0e-3f);
            if (u >= 1.0f || out.stems.size() >= kMaxStems) continue;
            float lump = 0.0f;
            for (const Bump& bump : bumps) lump += std::sin(x * bump.frequency + bump.x) * std::sin(z * bump.frequency * 0.83f + bump.z) * 0.25f;
            const float dome = Lerp(c.F("edge"), 1.0f, std::pow(1.0f - u * u, c.F("round")));
            const float top = std::max(height * dome * (1.0f + c.F("bumps") * lump) * (1.0f + random.Signed() * c.F("heightJitter")), 0.01f);

            const float lean = std::tan(Lerp(c.F("lean"), c.F("leanEdge"), u) * kDegrees), turn = random.Unit() * 2.0f * kPi;
            const float stray = std::tan(random.Unit() * c.F("leanJitter") * kDegrees);
            const Vec3 axis = Normalize(Vec3{std::cos(angle) * lean + std::cos(turn) * stray, 1.0f, std::sin(angle) * lean + std::sin(turn) * stray});
            const float length = c.F("length") > 0.0f ? c.F("length") : std::max(top / axis.y, 0.02f);
            const Vec3 end{x, top, z}, start = end - axis * length;
            const int count = std::clamp(static_cast<int>(length / c.F("step")), 2, kMaxSegments);
            for (int i = 0; i <= count; ++i) {
                const float at = length * static_cast<float>(i) / static_cast<float>(count);
                stem.points.push_back(start + axis * at);
                stem.along.push_back(at);
            }
            if (c.P("droop")[1] > 0.0f) {
                // 傾いた向きへ、先ほど寝かせる。先が面に届くよう、曲げてから位置（と、地面から伸ばすときは長さ）を合わせる。
                const float droop = c.Draw("droop", random) * kDegrees, base = std::acos(std::clamp(axis.y, -1.0f, 1.0f));
                const Vec3 heading = Normalize(Vec3{axis.x, 0.0f, axis.z}, {std::cos(angle), 0.0f, std::sin(angle)});
                std::vector<Vec3> curve{Vec3{}};
                for (int i = 0; i < count; ++i) {
                    const float t = (static_cast<float>(i) + 0.5f) / static_cast<float>(count), bent = base + droop * t * t;
                    curve.push_back(curve.back() + (kUp * std::cos(bent) + heading * std::sin(bent)) * (length / static_cast<float>(count)));
                }
                const float stretch = c.F("length") > 0.0f || curve.back().y < length * 0.2f ? 1.0f : top / curve.back().y;
                for (size_t i = 0; i < curve.size(); ++i) {
                    stem.points[i] = end + (curve[i] - curve.back()) * stretch;
                    stem.along[i] *= stretch;
                }
            }
            SetRadii(stem, c.F("thickness"), c.F("taper"), 0.0f);
            out.stems.push_back(std::move(stem));
        }
}

void EvaluateFork(const Context& c, const Value& in, Value& out) {
    for (const Stem& source : in.stems) {
        Random random = c.RandomFor(c.ChildId(source.id, 0));
        if (source.broken || source.cut || random.Unit() >= c.F("chance")) {
            out.stems.push_back(source);
            continue;
        }
        const float full = source.Length(), split = full * c.Draw("at", random);
        const StemSample at = SampleStem(source, split);
        const float share = source.from + (source.to - source.from) * split / full;
        Stem lower = source;
        const auto keep = static_cast<size_t>(std::lower_bound(source.along.begin(), source.along.end(), split - 1.0e-4f) - source.along.begin());
        lower.points.resize(keep);
        lower.radii.resize(keep);
        lower.along.resize(keep);
        lower.points.push_back(at.position);
        lower.radii.push_back(at.radius);
        lower.along.push_back(split);
        lower.whole = source.Whole();
        lower.to = share;
        lower.cut = true;
        out.stems.push_back(std::move(lower));

        const int count = static_cast<int>(std::lround(random.Between(c.P("count")[0] - 0.499f, c.P("count")[1] + 0.499f)));
        const float turn = random.Unit() * 2.0f * kPi;
        for (int k = 0; k < count && out.stems.size() < kMaxStems; ++k) {
            Stem stem;
            stem.id = c.ChildId(source.id, k + 1);
            stem.level = source.level;
            stem.crown = source.crown;
            stem.whole = source.Whole();
            stem.from = share;
            stem.to = source.to;
            stem.branchScale = source.branchScale * c.F("branchScale");
            Random own = c.RandomFor(stem.id);
            const float yaw = turn + 2.0f * kPi * static_cast<float>(k) / static_cast<float>(count) + own.Signed() * 0.3f;
            const float angle = c.Draw("angle", own) * kDegrees, length = (full - split) * c.Draw("length", own);
            Grow(stem, at.position, yaw, length, c.F("step"), c.F("wander"), 0.0f, own,
                 [&](float t) { return kPi * 0.5f - angle * (1.0f - c.F("rise") * std::min(1.0f, t * 1.6f)); });
            SetRadii(stem, at.radius * c.Draw("radius", own), c.F("taper"), c.F("radiusMin"));
            out.stems.push_back(std::move(stem));
        }
    }
}

void EvaluateBranch(const Context& c, const Value& in, Value& out) {
    const bool alternate = c.I("arrangement") == 1, spiral = c.I("arrangement") == 2, meters = c.I("lengthUnit") == 1, relative = c.I("pitchFrom") == 1;
    for (const Stem& parent : in.stems) {
        if (parent.broken) continue;
        Random layout = c.RandomFor(parent.id);
        const float full = parent.Whole();
        const float start = full * c.Draw("start", layout), end = full * c.F("end");
        // 分かれた軸では、受け持つ範囲にだけ付ける。分かれ目のすぐ上は空ける。
        const float first = parent.from > 0.0f ? std::max(parent.LocalAt(start / full), 0.5f * c.P("spacing")[0]) : start;
        const float last = parent.whole > 0.0f ? std::min(parent.LocalAt(c.F("end")), parent.Length()) : end;
        const float baseLength = c.Draw("length", layout) * (meters ? 1.0f : full);
        const float shorten = c.F("shortParent") > 0.0f ? std::min(1.0f, full / c.F("shortParent")) : 1.0f;
        float turn = layout.Unit() * 2.0f * kPi, side = layout.Sign();
        int index = 0;
        for (float at = first; at < last && out.stems.size() < kMaxStems;) {
            const float s = (parent.WholeAt(at) - start) / std::max(end - start, 1.0e-5f);
            const StemSample base = SampleStem(parent, at);
            const int count = alternate || spiral ? 1 : static_cast<int>(std::lround(layout.Between(c.P("count")[0] - 0.499f, c.P("count")[1] + 0.499f)));
            turn += spiral ? 137.5f * kDegrees : layout.Between(0.3f, 0.9f);
            side = -side;
            for (int k = 0; k < count && out.stems.size() < kMaxStems; ++k, ++index) {
                Stem stem;
                stem.id = c.ChildId(parent.id, index);
                stem.level = parent.level + 1;
                stem.crown = parent.level == 0 ? s : parent.crown;
                Random random = c.RandomFor(stem.id);
                const float parentPitch = std::asin(std::clamp(base.tangent.y, -1.0f, 1.0f));
                const float yaw = alternate ? std::atan2(base.tangent.z, base.tangent.x) + side * c.Draw("yaw", random) * kDegrees
                                            : turn + 2.0f * kPi * static_cast<float>(k) / static_cast<float>(count) + random.Signed() * c.F("yawJitter") * kDegrees;
                // 長さは親ごとに引いた値を元にするが、m 指定では枝ごとに引き直す（小枝の長短）。
                const float range = c.F("lengthBaseRange");
                const float shade = range > 0.0f ? Lerp(c.F("lengthBase"), 1.0f, std::min(s / range, 1.0f)) : 1.0f;
                const float along = c.F("lengthCurve") == 1.0f ? s : std::pow(std::max(s, 0.0f), c.F("lengthCurve"));
                const float length = (meters ? c.Draw("length", random) : baseLength) * Lerp(1.0f, c.F("lengthTip"), along) * shade * shorten * parent.branchScale *
                                         (1.0f + random.Signed() * c.F("lengthJitter")) + c.F("lengthMin");
                const float pitch = (relative ? parentPitch : 0.0f) +
                                    (Lerp(c.F("pitch"), c.F("pitchTip"), stem.crown) + random.Signed() * c.F("pitchJitter")) * kDegrees;
                const float curl = c.Draw("curl", random) * Lerp(1.0f, c.F("curlTip"), stem.crown) * kDegrees;
                if (length < 0.02f) continue;
                // 折れるかどうかは別の乱数の列で決め、折れない枝の形を変えない。
                if (c.F("broken") > 0.0f) stem.broken = c.RandomFor(c.ChildId(stem.id, 0)).Unit() < c.F("broken");
                Grow(stem, base.position, yaw, stem.broken ? length * 0.25f : length, c.F("step"), c.F("wander"), c.F("ground"), random,
                     [&](float t) { return pitch + curl * t * t; });
                const float radius = std::max(c.F("radiusMin"), base.radius * c.F("radius") * Lerp(1.0f, c.F("radiusTip"), stem.crown));
                SetRadii(stem, radius, c.F("taper"), c.F("radiusMin") * 0.3f);
                out.stems.push_back(std::move(stem));
            }
            at += c.Draw("spacing", layout) * Lerp(1.0f, c.F("spacingTip"), s);
        }
    }
}

// du / dv は UV の増える向きの位置の変化。接線と従法線の符号を決める（FBX の読み込みと同じ規約）。
uint32_t AddVertex(MeshData& mesh, const Vec3& position, const Vec3& normal, const Vec3& du, const Vec3& dv, float u, float v) {
    const Vec3 tangent = Normalize(du - normal * Dot(du, normal), Perpendicular(normal));
    const float sign = Dot(Cross(normal, tangent), dv) < 0.0f ? -1.0f : 1.0f;
    mesh.vertices.push_back(MeshVertex{ToFloat3(position), ToFloat3(normal), {tangent.x, tangent.y, tangent.z, sign}, {u, v}});
    return static_cast<uint32_t>(mesh.vertices.size() - 1);
}
Vec3 PositionOf(const MeshData& mesh, uint32_t i) { const auto& p = mesh.vertices[i].position; return {p.x, p.y, p.z}; }
Vec3 NormalOf(const MeshData& mesh, uint32_t i) { const auto& n = mesh.vertices[i].normal; return {n.x, n.y, n.z}; }
// 面の向きを頂点の法線に合わせて並べる（FBX の読み込みと同じ規約）。
void AddTriangle(MeshData& mesh, uint32_t a, uint32_t b, uint32_t c) {
    const Vec3 face = Cross(PositionOf(mesh, b) - PositionOf(mesh, a), PositionOf(mesh, c) - PositionOf(mesh, a));
    if (Dot(face, NormalOf(mesh, a)) < 0.0f) std::swap(b, c);
    for (const uint32_t i : {a, b, c}) mesh.indices.push_back(i);
}

// 点列に沿った筒。先は円錐で閉じる。UV は u = 周、v = 長さ / barkTile（樹皮は縦に繰り返す）。
void AddTube(MeshData& mesh, const Stem& stem, int sides, int stride, float barkTile) {
    std::vector<size_t> keep;
    for (size_t i = 0; i + 1 < stem.points.size(); i += static_cast<size_t>(stride)) keep.push_back(i);
    keep.push_back(stem.points.size() - 1);
    const auto point = [&](size_t i) { return stem.points[keep[i]]; };
    Vec3 frame{}, tangent{};
    uint32_t previous = 0;
    float v = 0.0f;
    const auto row = static_cast<uint32_t>(sides + 1);
    for (size_t i = 0; i < keep.size(); ++i) {
        tangent = Normalize(point(std::min(i + 1, keep.size() - 1)) - point(i > 0 ? i - 1 : 0), tangent);
        frame = i == 0 ? Perpendicular(tangent) : Normalize(frame - tangent * Dot(frame, tangent), Perpendicular(tangent));
        const Vec3 binormal = Cross(tangent, frame);
        const float radius = stem.radii[keep[i]];
        v = 1.0f - stem.along[keep[i]] / barkTile;
        const auto first = static_cast<uint32_t>(mesh.vertices.size());
        for (int k = 0; k <= sides; ++k) {
            const float u = static_cast<float>(k) / static_cast<float>(sides), angle = k == sides ? 0.0f : u * 2.0f * kPi;
            const Vec3 normal = frame * std::cos(angle) + binormal * std::sin(angle);
            AddVertex(mesh, point(i) + normal * radius, normal, binormal * std::cos(angle) - frame * std::sin(angle), tangent * -1.0f, u, v);
        }
        for (uint32_t k = 0; i > 0 && k + 1 < row; ++k) {
            AddTriangle(mesh, previous + k, previous + k + 1, first + k + 1);
            AddTriangle(mesh, previous + k, first + k + 1, first + k);
        }
        previous = first;
    }
    const Vec3 tip = stem.points.back() + tangent * (stem.radii.back() * 2.0f);
    for (uint32_t k = 0; k + 1 < row; ++k) {
        const Vec3 normal = Normalize(NormalOf(mesh, previous + k) + NormalOf(mesh, previous + k + 1) + tangent);
        const uint32_t top = AddVertex(mesh, tip, normal, PositionOf(mesh, previous + k + 1) - PositionOf(mesh, previous + k), tangent * -1.0f,
                                       (static_cast<float>(k) + 0.5f) / static_cast<float>(sides), v - 0.1f);
        AddTriangle(mesh, previous + k, previous + k + 1, top);
    }
}

void EvaluateTube(const Context& c, const Value& in, Value& out) {
    for (int lod = 0; lod < kMaxLods; ++lod) {
        const int sides = c.I("sides", lod);
        if (sides < 3) continue;
        auto& mesh = out.meshes[static_cast<size_t>(lod)].slots[static_cast<size_t>(Slot::Bark)];
        for (const Stem& stem : in.stems) AddTube(mesh, stem, sides, std::max(c.I("stride", lod), 1), c.F("barkTile"));
    }
}

void EvaluateCards(const Context& c, const Value& in, Value& out) {
    for (int lod = 0; lod < kMaxLods; ++lod) {
        const auto level = static_cast<size_t>(lod);
        const int planes = c.I("lodCards", lod);
        auto& cards = out.cards.lods[level];
        if (planes <= 0) continue;
        for (const Stem& stem : in.stems) {
            if (stem.broken) continue;
            // 使う軸は別の乱数の列で決める。粗い段で残る軸は、細かい段でも必ず使う。
            const float keep = c.P("lodKeep")[level];
            if (keep < 1.0f && c.RandomFor(c.ChildId(stem.id, 1)).Unit() >= keep) continue;
            Random random = c.RandomFor(c.ChildId(stem.id, 0));
            const float tipStart = c.F("sizeTipStart");
            const float crownSize = Lerp(1.0f, c.F("sizeTip"), std::clamp((stem.crown - tipStart) / (1.0f - tipStart), 0.0f, 1.0f));
            const float size = crownSize * c.P("lodScale")[level];
            // 房 1 つ。1 枚目はほぼ水平な面、2 枚目からは軸のまわりに回した面（全周に付いた葉の厚み）。
            const auto spray = [&](const Vec3& base, const Vec3& direction) {
                const float scale = c.Draw("size", random) * size;
                const float length = c.F("length") * scale, half = c.F("width") * scale * 0.5f;
                const Vec3 axis = Normalize(direction), root = base - axis * (0.05f * length), horizontal = Sideways(axis);
                if (lod == 0) out.cards.shoots.push_back({ToFloat3(root + axis * (length * 0.5f)), length * 0.5f});
                float roll = random.Signed() * 0.35f;
                roll += (roll < 0.0f ? -1.0f : 1.0f) * c.F("tilt") * kDegrees;
                for (int k = 0; k < planes && cards.size() < kMaxCards; ++k) {
                    float angle = roll;
                    if (k > 0) {
                        const float turn = c.Draw("cross", random);
                        angle += random.Sign() * turn * kDegrees;
                    }
                    const Vec3 across = Normalize(horizontal * std::cos(angle) + Cross(axis, horizontal) * std::sin(angle));
                    Vec3 face = Cross(across, axis);
                    if (face.y < 0.0f) face = face * -1.0f;
                    const Vec3 normal = Normalize(face * 0.6f + kUp * 0.4f), tip = root + axis * length;
                    cards.push_back({{root - across * half, root + across * half, tip + across * half, tip - across * half}, {normal, normal, normal, normal}});
                }
            };
            // 最後の節は枝先の房に任せる。
            const float end = stem.along[stem.along.size() - 2];
            for (float at = std::max(stem.LocalAt(c.F("start")), 0.0f); at < end && cards.size() < kMaxCards;
                 at += c.F("spacing") * c.P("lodSpacing")[level] * random.Between(0.8f, 1.3f)) {
                const StemSample sample = SampleStem(stem, at);
                Vec3 side = Sideways(sample.tangent);
                if (c.F("sideTurn") > 0.0f) {
                    const float turn = random.Signed() * c.F("sideTurn") * kDegrees;
                    side = side * std::cos(turn) + Cross(sample.tangent, side) * std::sin(turn);
                }
                // 乱数は 1 文に 1 回だけ引く。1 つの式の中で 2 回引くと、順番がコンパイラしだいになり、形が変わる。
                const float lift = c.Draw("lift", random);
                const float sign = random.Sign();
                const float sideways = c.Draw("side", random);
                spray(sample.position, sample.tangent * c.F("forward") + side * (sign * sideways) + kUp * lift);
            }
            if (stem.cut) continue;
            const Vec3 tangent = Normalize(stem.points.back() - stem.points[stem.points.size() - 2]);
            const Vec3 across = Perpendicular(tangent), over = Cross(tangent, across);
            for (int k = 0; k < c.I("tipCards"); ++k) {
                const float angle = random.Unit() * 2.0f * kPi, spread = random.Unit() * c.F("tipSpread");
                spray(stem.points.back(), tangent + across * (std::cos(angle) * spread) + over * (std::sin(angle) * spread) + kUp * 0.1f);
            }
        }
    }
}

// 軸 1 本に、軸に沿って曲がる帯を 1 枚。節ごとの四角形を、画像を割り当てたカードとして並べる。
void EvaluateBlades(const Context& c, const Value& in, Value& out) {
    for (const Stem& stem : in.stems) {
        if (stem.broken || stem.cut) continue;
        Random random = c.RandomFor(c.ChildId(stem.id, 0));
        const float order = random.Unit(), twist = c.Draw("twist", random) * kDegrees, up = c.F("up");
        const Vec3 side = Sideways(stem.points.back() - stem.points.front());
        for (int lod = 0; lod < kMaxLods; ++lod) {
            const auto level = static_cast<size_t>(lod);
            const int segments = c.I("lodSegments", lod);
            auto& cards = out.cards.lods[level];
            // 粗い段で残る軸は、細かい段でも必ず使う。
            if (segments <= 0 || order >= c.P("lodKeep")[level]) continue;
            const float half = c.F("width") * c.P("lodScale")[level] * 0.5f;
            Vec3 across, normal, center;
            for (int i = 0; i <= segments && cards.size() < kMaxCards; ++i) {
                const float t = static_cast<float>(i) / static_cast<float>(segments);
                const StemSample sample = SampleStem(stem, stem.Length() * t);
                const Vec3 nextAcross = Normalize(side * std::cos(twist * t) + kUp * (std::sin(twist * t) * 0.3f), side);
                Vec3 face = Normalize(Cross(side, sample.tangent));
                if (face.y < 0.0f) face = face * -1.0f;
                const Vec3 nextNormal = Normalize(face * (1.0f - up) + kUp * up);
                if (i > 0)
                    cards.push_back({{center - across * half, center + across * half, sample.position + nextAcross * half, sample.position - nextAcross * half},
                                     {normal, normal, nextNormal, nextNormal}, static_cast<float>(i - 1) / static_cast<float>(segments), t});
                across = nextAcross;
                normal = nextNormal;
                center = sample.position;
            }
        }
        for (const float t : {0.2f, 0.5f, 0.8f}) out.cards.shoots.push_back({ToFloat3(SampleStem(stem, stem.Length() * t).position), c.F("width")});
    }
}

void EvaluateCrownNormals(const Context& c, Value& in, Value& out) {
    const CrownField field(in.cards.shoots, c.F("radius"), c.F("smooth"), c.F("cell"), c.I("fill") == 1);
    const float weight = c.F("weight"), bias = c.F("upBias");
    for (auto& cards : in.cards.lods)
        for (Card& card : cards)
            for (int i = 0; i < 4; ++i) {
                const XMFLOAT3 n = field.Normal(ToFloat3(card.corners[i]));
                card.normals[i] = Normalize(Vec3{n.x, n.y, n.z} * weight + card.normals[i] * (1.0f - weight) + kUp * bias);
            }
    out.cards = std::move(in.cards);
}

void EvaluateCore(const Context& c, const Value& in, Value& out) {
    const CrownField field(in.cards.shoots, c.F("radius"), c.F("smooth"), c.F("cell"), c.I("fill") == 1);
    for (int lod = 0; lod < kMaxLods; ++lod)
        out.meshes[static_cast<size_t>(lod)].slots[static_cast<size_t>(Slot::Core)] = field.Extract(c.P("inset")[static_cast<size_t>(lod)], c.I("triangles", lod));
}

void Append(MeshData& to, const MeshData& from) {
    const auto first = static_cast<uint32_t>(to.vertices.size());
    to.vertices.insert(to.vertices.end(), from.vertices.begin(), from.vertices.end());
    for (const uint32_t i : from.indices) to.indices.push_back(first + i);
}
void Merge(Value& to, const Value& from) {
    to.stems.insert(to.stems.end(), from.stems.begin(), from.stems.end());
    to.cards.shoots.insert(to.cards.shoots.end(), from.cards.shoots.begin(), from.cards.shoots.end());
    for (size_t lod = 0; lod < static_cast<size_t>(kMaxLods); ++lod) {
        to.cards.lods[lod].insert(to.cards.lods[lod].end(), from.cards.lods[lod].begin(), from.cards.lods[lod].end());
        for (size_t slot = 0; slot < kSlotCount; ++slot) Append(to.meshes[lod].slots[slot], from.meshes[lod].slots[slot]);
    }
}

class GraphEvaluation {
public:
    GraphEvaluation(const Graph& graph, int variant) : m_graph(graph), m_seed(HashCombine(graph.seed, static_cast<uint64_t>(variant))) {}

    // ノードの入力すべて（ピンは型で分かれるので混ざらない）。循環はリンクを張るときに防いである。
    Value Inputs(const Node& node) {
        Value merged;
        for (const Link& link : m_graph.links)
            if (link.toNode == node.id) Merge(merged, Evaluate(*m_graph.FindNode(link.fromNode)));
        return merged;
    }

private:
    const Value& Evaluate(const Node& node) {
        if (const auto found = m_values.find(node.id); found != m_values.end()) return found->second;
        Value in = Inputs(node), out;
        const Context context{node, HashCombine(m_seed, static_cast<uint64_t>(static_cast<int64_t>(node.seedOffset)))};
        const std::string_view type = node.def->type;
        if (type == "stem.trunk") EvaluateTrunk(context, out);
        else if (type == "stem.patch") EvaluatePatch(context, out);
        else if (type == "stem.fork") EvaluateFork(context, in, out);
        else if (type == "stem.branch") EvaluateBranch(context, in, out);
        else if (type == "mesh.tube") EvaluateTube(context, in, out);
        else if (type == "leaf.cards") EvaluateCards(context, in, out);
        else if (type == "leaf.blades") EvaluateBlades(context, in, out);
        else if (type == "leaf.crown_normals") EvaluateCrownNormals(context, in, out);
        else if (type == "mesh.core") EvaluateCore(context, in, out);
        return m_values[node.id] = std::move(out);
    }

    const Graph& m_graph;
    uint64_t m_seed = 0;
    std::map<uint64_t, Value> m_values;
};

}  // namespace

const char* SlotName(Slot slot) {
    switch (slot) {
        case Slot::Bark: return "Bark";
        case Slot::Leaves: return "Leaves";
        default: return "Core";
    }
}

bool Evaluate(const Graph& graph, int variant, std::vector<LodMesh>& lods, std::string& error) {
    lods.clear();
    const auto output = std::find_if(graph.nodes.begin(), graph.nodes.end(), [](const Node& node) { return std::string_view(node.def->type) == kOutputNodeType; });
    if (output == graph.nodes.end()) {
        error = ui::Tr("植生グラフに「モデルの出力」がありません", "The vegetation graph has no model output node");
        return false;
    }
    Value value = GraphEvaluation(graph, variant).Inputs(*output);
    const int count = Context{*output}.I("lods");
    for (int lod = 0; lod < count; ++lod) {
        const auto level = static_cast<size_t>(lod);
        LodMesh& result = value.meshes[level];
        MeshData& leaves = result.slots[static_cast<size_t>(Slot::Leaves)];
        for (const Card& card : value.cards.lods[level]) {
            // 画像の下端（v = 1）が付け根、上端が枝先。
            const Vec3 du = card.corners[1] - card.corners[0], dv = card.corners[0] - card.corners[3];
            uint32_t v[4];
            for (int i = 0; i < 4; ++i)
                v[i] = AddVertex(leaves, card.corners[i], card.normals[i], du, dv, i == 1 || i == 2 ? 1.0f : 0.0f, 1.0f - (i < 2 ? card.from : card.to));
            // 2 枚の三角形の表裏を揃える（法線は四隅で違うので、別々に決めると裏返ることがある）。
            const Vec3 normal = card.normals[0] + card.normals[1] + card.normals[2] + card.normals[3];
            const bool flip = Dot(Cross(du, card.corners[2] - card.corners[0]), normal) < 0.0f;
            for (const int i : {0, 1, 2, 0, 2, 3}) leaves.indices.push_back(v[flip ? 3 - i : i]);
        }
        bool empty = true;
        for (const MeshData& mesh : result.slots) empty = empty && mesh.indices.empty();
        if (empty) break;
        lods.push_back(std::move(result));
    }
    if (lods.empty()) {
        error = ui::Tr("植生グラフの結果が空です", "The vegetation graph produced no geometry");
        return false;
    }
    error.clear();
    return true;
}

}  // namespace tg::vegetation
