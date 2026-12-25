#include "building/Surface.h"

#include "building/CurveEdit.h"
#include "building/ParamHelpers.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <functional>
#include <numeric>

namespace tg::building {
namespace {

constexpr float kEpsilon = 1e-4f;
constexpr float kDegree = 0.01745329252f;
constexpr float kTau = 6.283185307f;
// 隣の面との角度がこれより大きい所は、折り目として陰影を分ける（cos 40 度）。
constexpr float kCreaseCos = 0.766f;

Vec3 operator+(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator-(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 operator*(const Vec3& a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 Cross(const Vec3& a, const Vec3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float Length(const Vec3& a) { return std::sqrt(Dot(a, a)); }
Vec3 Lerp(const Vec3& a, const Vec3& b, float t) { return a + (b - a) * t; }
Vec3 Normalize(const Vec3& a, const Vec3& fallback) {
    const float length = Length(a);
    return (length > 1e-7f) ? a * (1.0f / length) : fallback;
}

uint64_t HashMix(uint64_t value) {
    value += 0x9E3779B97F4A7C15ull;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
    return value ^ (value >> 31);
}
uint64_t HashCombine(uint64_t a, uint64_t b) { return HashMix(a ^ HashMix(b)); }

const ParamValue& Value(const Node& node, const char* name) {
    static const ParamValue none;
    const int index = node.def->FindParam(name);
    return (index >= 0) ? node.params[static_cast<size_t>(index)] : none;
}
float F(const Node& node, const char* name) { return Value(node, name).f; }
int I(const Node& node, const char* name) { return Value(node, name).i; }

// ---- 曲線 ----

// 点を通る線。smooth なら点と点の間を segments 本に割って、なめらかにする（間隔の平方根で刻む Catmull-Rom）。
std::vector<Vec3> ThroughPoints(const std::vector<Vec3>& controls, bool closed, bool smooth, int segments) {
    std::vector<Vec3> source;
    for (const Vec3& p : controls) {
        if (source.empty() || Length(p - source.back()) > 0.001f) source.push_back(p);
    }
    while (closed && source.size() > 1 && Length(source.front() - source.back()) <= 0.001f) source.pop_back();
    const size_t count = source.size();
    if (count < (closed ? 3u : 2u)) return {};
    if (!smooth || (!closed && count == 2)) return source;
    const auto at = [&](std::ptrdiff_t i) -> Vec3 {
        const auto n = static_cast<std::ptrdiff_t>(count);
        if (closed) return source[static_cast<size_t>((i + n) % n)];
        // 開いた線の端は、折り返した点を足す。
        if (i < 0) return source[0] * 2.0f - source[1];
        if (i >= n) return source[count - 1] * 2.0f - source[count - 2];
        return source[static_cast<size_t>(i)];
    };
    const auto step = [](const Vec3& a, const Vec3& b) { return std::sqrt(std::max(Length(b - a), 1e-4f)); };
    const auto mix = [](const Vec3& a, const Vec3& b, float ta, float tb, float t) { return Lerp(a, b, (t - ta) / (tb - ta)); };
    std::vector<Vec3> points;
    const size_t spans = closed ? count : count - 1;
    for (size_t i = 0; i < spans; ++i) {
        const auto k = static_cast<std::ptrdiff_t>(i);
        const Vec3 p0 = at(k - 1), p1 = at(k), p2 = at(k + 1), p3 = at(k + 2);
        const float t1 = step(p0, p1), t2 = t1 + step(p1, p2), t3 = t2 + step(p2, p3);
        for (int s = 0; s < segments; ++s) {
            const float t = t1 + (t2 - t1) * static_cast<float>(s) / static_cast<float>(segments);
            const Vec3 a1 = mix(p0, p1, 0.0f, t1, t), a2 = mix(p1, p2, t1, t2, t), a3 = mix(p2, p3, t2, t3, t);
            points.push_back(mix(mix(a1, a2, 0.0f, t2, t), mix(a2, a3, t1, t3, t), t1, t2, t));
        }
    }
    if (!closed) points.push_back(source.back());
    return points;
}

// 線の頂点までの長さ。閉じた線では、最後に一周の長さが付く。
std::vector<float> Lengths(const Curve& curve) {
    std::vector<float> lengths{0.0f};
    for (size_t i = 1; i < curve.points.size(); ++i) lengths.push_back(lengths.back() + Length(curve.points[i] - curve.points[i - 1]));
    if (curve.closed) lengths.push_back(lengths.back() + Length(curve.points.front() - curve.points.back()));
    return lengths;
}

// 始点からの長さ s の位置。閉じた線では一周の外も回り込む。
Vec3 PointAt(const Curve& curve, const std::vector<float>& lengths, float s) {
    const float total = lengths.back();
    if (curve.closed && total > 0.0f) s -= std::floor(s / total) * total;
    s = std::clamp(s, 0.0f, total);
    const size_t next = std::clamp<size_t>(static_cast<size_t>(std::upper_bound(lengths.begin(), lengths.end(), s) - lengths.begin()), 1, lengths.size() - 1);
    const float span = lengths[next] - lengths[next - 1];
    return Lerp(curve.points[next - 1], curve.points[next % curve.points.size()], (span > 0.0f) ? (s - lengths[next - 1]) / span : 0.0f);
}

// 長さの等しい count 個の区間に割る。閉じた線は count 点、開いた線は count + 1 点になる。
Curve Resample(const Curve& curve, int count, float from = 0.0f, float to = 1.0f) {
    const std::vector<float> lengths = Lengths(curve);
    Curve result;
    result.closed = curve.closed && from <= 0.0f && to >= 1.0f;
    const int points = result.closed ? count : count + 1;
    for (int i = 0; i < points; ++i) {
        const float t = from + (to - from) * static_cast<float>(i) / static_cast<float>(count);
        // 閉じた線の一部を取るときの終点は、一周ぶん進めずにそのまま渡すと始点に戻る。どちらでも同じ点になる。
        result.points.push_back(PointAt(curve, lengths, t * lengths.back()));
    }
    return result;
}

// 「位置,値」の並び（位置は 0〜1）を、なめらかに読む。空なら fallback。
std::function<float(float)> ReadRamp(const std::string& text, bool periodic, float fallback) {
    std::vector<Point2> keys = ParsePoints(text);
    if (keys.empty()) return [fallback](float) { return fallback; };
    std::stable_sort(keys.begin(), keys.end(), [](const Point2& a, const Point2& b) { return a.x < b.x; });
    if (periodic) {
        // 1 は 0 と同じ場所。重なるときは、終わりのほうを落とす。
        while (keys.size() > 1 && keys.back().x >= keys.front().x + 1.0f - 1e-4f) keys.pop_back();
        std::vector<Point2> wrapped;
        for (const float shift : {-1.0f, 0.0f, 1.0f}) {
            for (const Point2& key : keys) wrapped.push_back(Point2{key.x + shift, key.z});
        }
        keys = std::move(wrapped);
    }
    return [keys](float t) {
        if (t <= keys.front().x) return keys.front().z;
        if (t >= keys.back().x) return keys.back().z;
        size_t i = 1;
        while (keys[i].x < t) ++i;
        const Point2 &a = keys[i - 1], &b = keys[i];
        const float span = std::max(b.x - a.x, 1e-6f);
        // 山と谷を越えない傾き（行き過ぎて膨らまない）。端は水平にせず、隣の傾きのままにする。
        const auto slope = [&](size_t k) {
            const auto rate = [&](size_t j) { return (keys[j + 1].z - keys[j].z) / std::max(keys[j + 1].x - keys[j].x, 1e-6f); };
            if (k == 0) return rate(0);
            if (k + 1 == keys.size()) return rate(k - 1);
            const float left = rate(k - 1), right = rate(k);
            return (left * right <= 0.0f) ? 0.0f : 2.0f * left * right / (left + right);
        };
        const float m0 = slope(i - 1) * span, m1 = slope(i) * span, x = (t - a.x) / span, x2 = x * x, x3 = x2 * x;
        return a.z * (2.0f * x3 - 3.0f * x2 + 1.0f) + m0 * (x3 - 2.0f * x2 + x) + b.z * (3.0f * x2 - 2.0f * x3) + m1 * (x3 - x2);
    };
}

// 上から見た囲みの面積。反時計回り（+X から -Z へ回る向き）なら正。
float PlanArea(const std::vector<Vec3>& points) {
    float area = 0.0f;
    for (size_t i = 0; i < points.size(); ++i) {
        const Vec3 &a = points[i], &b = points[(i + 1) % points.size()];
        area += a.z * b.x - a.x * b.z;
    }
    return area * 0.5f;
}

Shape Blank(const Shape& parent, uint64_t id, const char* tag) {
    Shape shape;
    shape.id = id;
    shape.tag = tag;
    shape.material = parent.material;
    shape.index = parent.index;
    shape.count = parent.count;
    shape.uvMode = parent.uvMode;
    shape.uvRotate = parent.uvRotate;
    for (int i = 0; i < 2; ++i) {
        shape.uvScale[i] = parent.uvScale[i];
        shape.uvOffset[i] = parent.uvOffset[i];
    }
    return shape;
}

Shape MakeCurve(const Shape& parent, uint64_t id, Curve curve) {
    Shape shape = Blank(parent, id, "curve");
    shape.curve = std::make_shared<const Curve>(std::move(curve));
    return shape;
}

// ---- 曲面 ----

size_t At(const Sheet& sheet, int i, int j) { return static_cast<size_t>(j) * static_cast<size_t>(sheet.u + 1) + static_cast<size_t>(i); }
size_t CornerAt(const Sheet& sheet, int i, int j) { return (static_cast<size_t>(j) * static_cast<size_t>(sheet.u) + static_cast<size_t>(i)) * 4; }

// 点の格子ができた曲面に、面内の長さと法線を付ける。
void Finish(Sheet& sheet) {
    const int nu = sheet.u, nv = sheet.v;
    // 長さは行と列の平均で決める。模様が斜めにずれず、継ぎ目も揃う。
    sheet.alongU.assign(static_cast<size_t>(nu) + 1, 0.0f);
    sheet.alongV.assign(static_cast<size_t>(nv) + 1, 0.0f);
    for (int i = 0; i < nu; ++i) {
        float sum = 0.0f;
        for (int j = 0; j <= nv; ++j) sum += Length(sheet.points[At(sheet, i + 1, j)] - sheet.points[At(sheet, i, j)]);
        sheet.alongU[static_cast<size_t>(i) + 1] = sheet.alongU[static_cast<size_t>(i)] + sum / static_cast<float>(nv + 1);
    }
    for (int j = 0; j < nv; ++j) {
        float sum = 0.0f;
        for (int i = 0; i <= nu; ++i) sum += Length(sheet.points[At(sheet, i, j + 1)] - sheet.points[At(sheet, i, j)]);
        sheet.alongV[static_cast<size_t>(j) + 1] = sheet.alongV[static_cast<size_t>(j)] + sum / static_cast<float>(nu + 1);
    }

    // 升ごとの向き（長さは面積）。
    std::vector<Vec3> cells(static_cast<size_t>(nu) * static_cast<size_t>(nv));
    const auto cell = [&](int i, int j) -> Vec3& { return cells[static_cast<size_t>(j) * static_cast<size_t>(nu) + static_cast<size_t>(i)]; };
    for (int j = 0; j < nv; ++j) {
        for (int i = 0; i < nu; ++i) {
            cell(i, j) = Cross(sheet.points[At(sheet, i + 1, j + 1)] - sheet.points[At(sheet, i, j)],
                               sheet.points[At(sheet, i, j + 1)] - sheet.points[At(sheet, i + 1, j)]) * 0.5f;
        }
    }
    // 行がまるごと 1 点に潰れているか（ドームの頂など）。
    std::vector<bool> pole(static_cast<size_t>(nv) + 1);
    for (int j = 0; j <= nv; ++j) {
        float length = 0.0f;
        for (int i = 0; i < nu; ++i) length += Length(sheet.points[At(sheet, i + 1, j)] - sheet.points[At(sheet, i, j)]);
        pole[static_cast<size_t>(j)] = length < 1e-3f;
    }
    sheet.normals.assign(static_cast<size_t>(nu) * static_cast<size_t>(nv) * 4, Vec3{});
    for (int j = 0; j < nv; ++j) {
        for (int i = 0; i < nu; ++i) {
            const Vec3 own = Normalize(cell(i, j), Vec3{0.0f, 1.0f, 0.0f});
            for (int corner = 0; corner < 4; ++corner) {
                const int gridI = i + (corner & 1), gridJ = j + (corner >> 1);
                Vec3 sum{};
                const auto add = [&](int a, int b) {
                    if (sheet.closedU) a = (a + nu) % nu;
                    if (sheet.closedV) b = (b + nv) % nv;
                    if (a < 0 || a >= nu || b < 0 || b >= nv) return;
                    const Vec3& other = cell(a, b);
                    const float length = Length(other);
                    if (length > 1e-9f && Dot(other, own) >= kCreaseCos * length) sum = sum + other;
                };
                if (pole[static_cast<size_t>(gridJ)]) {
                    for (int a = 0; a < nu; ++a) add(a, j);
                } else {
                    for (const int a : {gridI - 1, gridI}) {
                        for (const int b : {gridJ - 1, gridJ}) add(a, b);
                    }
                }
                sheet.normals[CornerAt(sheet, i, j) + static_cast<size_t>(corner)] = Normalize(sum, own);
            }
        }
    }
}

Shape MakeSheet(const Shape& parent, uint64_t id, const char* tag, Sheet sheet, bool finish = true) {
    if (finish) Finish(sheet);
    Shape shape = Blank(parent, id, tag);
    shape.sheet = std::make_shared<const Sheet>(std::move(sheet));
    return shape;
}

// 裏返した曲面（U の向きを逆にする）。
Sheet Flipped(const Sheet& source) {
    Sheet sheet;
    sheet.u = source.u;
    sheet.v = source.v;
    sheet.closedU = source.closedU;
    sheet.closedV = source.closedV;
    sheet.thickness = source.thickness;
    for (int j = 0; j <= source.v; ++j) {
        for (int i = 0; i <= source.u; ++i) sheet.points.push_back(source.points[At(source, source.u - i, j)]);
    }
    return sheet;
}

struct Sample {
    Vec3 point, normal;
    Vec2 along;  // 面内の長さ（m）
};

// 升の座標（s は 0〜u、t は 0〜v）での位置と向き。toward は、境目のどちら側の向きを使うかを決める点。
Sample SampleAt(const Sheet& sheet, float s, float t, const Vec2& toward) {
    const auto locate = [](float value, float side, int count, bool closed, int& index, float& fraction, float& turns) {
        turns = 0.0f;
        if (closed) {
            turns = std::floor((value + (side - value) * 1e-3f) / static_cast<float>(count));
            value -= turns * static_cast<float>(count);
            side -= turns * static_cast<float>(count);
        }
        index = std::clamp(static_cast<int>(std::floor(value + (side - value) * 1e-3f)), 0, count - 1);
        fraction = std::clamp(value - static_cast<float>(index), 0.0f, 1.0f);
    };
    int i = 0, j = 0;
    float x = 0.0f, y = 0.0f, turnsU = 0.0f, turnsV = 0.0f;
    locate(s, toward.x, sheet.u, sheet.closedU, i, x, turnsU);
    locate(t, toward.y, sheet.v, sheet.closedV, j, y, turnsV);
    const auto blend = [&](const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d) { return Lerp(Lerp(a, b, x), Lerp(c, d, x), y); };
    const Vec3* normals = &sheet.normals[CornerAt(sheet, i, j)];
    Sample sample;
    sample.point = blend(sheet.points[At(sheet, i, j)], sheet.points[At(sheet, i + 1, j)], sheet.points[At(sheet, i, j + 1)],
                         sheet.points[At(sheet, i + 1, j + 1)]);
    sample.normal = Normalize(blend(normals[0], normals[1], normals[2], normals[3]), normals[0]);
    const auto length = [](const std::vector<float>& along, int k, float f, float turns) {
        const auto at = static_cast<size_t>(k);
        return along[at] + (along[at + 1] - along[at]) * f + along.back() * turns;
    };
    sample.along = {length(sheet.alongU, i, x, turnsU), length(sheet.alongV, j, y, turnsV)};
    return sample;
}

// 曲線の束に面を張る。どの線も同じ点の数にしてから渡す。
Sheet Skin(const std::vector<Curve>& rows, bool closedAcross, bool smooth, int across) {
    Sheet sheet;
    const size_t width = rows.front().points.size();
    sheet.closedU = rows.front().closed;
    sheet.closedV = closedAcross;
    sheet.u = static_cast<int>(sheet.closedU ? width : width - 1);
    std::vector<std::vector<Vec3>> columns(width);
    for (size_t i = 0; i < width; ++i) {
        // 潰れた所（全部の線が同じ点に集まる所）でも列の長さが揃うように、ここで補間する。
        const size_t count = rows.size();
        const size_t spans = closedAcross ? count : count - 1;
        const auto row = [&](std::ptrdiff_t k) {
            const auto n = static_cast<std::ptrdiff_t>(count);
            if (closedAcross) return rows[static_cast<size_t>((k + n) % n)].points[i];
            if (k < 0) return rows[0].points[i] * 2.0f - rows[1].points[i];
            if (k >= n) return rows[count - 1].points[i] * 2.0f - rows[count - 2].points[i];
            return rows[static_cast<size_t>(k)].points[i];
        };
        for (size_t s = 0; s < spans; ++s) {
            const auto k = static_cast<std::ptrdiff_t>(s);
            const Vec3 a = row(k), b = row(k + 1), m0 = (b - row(k - 1)) * 0.5f, m1 = (row(k + 2) - a) * 0.5f;
            for (int j = 0; j < across; ++j) {
                const float t = static_cast<float>(j) / static_cast<float>(across), t2 = t * t, t3 = t2 * t;
                columns[i].push_back(!smooth || count < 3 ? Lerp(a, b, t)
                                                          : a * (2.0f * t3 - 3.0f * t2 + 1.0f) + m0 * (t3 - 2.0f * t2 + t) +
                                                                b * (3.0f * t2 - 2.0f * t3) + m1 * (t3 - t2));
            }
        }
        columns[i].push_back(closedAcross ? columns[i].front() : rows.back().points[i]);
    }
    sheet.v = static_cast<int>(columns.front().size()) - 1;
    for (int j = 0; j <= sheet.v; ++j) {
        for (int i = 0; i <= sheet.u; ++i) sheet.points.push_back(columns[static_cast<size_t>(i) % width][static_cast<size_t>(j)]);
    }
    return sheet;
}

// 曲線の上での向き。forward は進む向き、out は右（上から見て反時計回りの輪では外）、up は残り。
struct Frame {
    Vec3 point, forward, out, up;
    Vec3 bend;            // 曲がりの内と外を結ぶ向き
    float stretch = 0.0f;  // 角で断面が細らないように、bend の向きへ伸ばす割合
};

std::vector<Frame> Frames(const Curve& curve, bool keepUp) {
    const size_t count = curve.points.size();
    std::vector<Frame> frames(count);
    Vec3 previousOut{0.0f, 0.0f, 1.0f};
    for (size_t i = 0; i < count; ++i) {
        const bool first = i == 0 && !curve.closed, last = i + 1 == count && !curve.closed;
        const Vec3 &here = curve.points[i], &before = curve.points[(i + count - 1) % count], &after = curve.points[(i + 1) % count];
        const Vec3 in = Normalize(here - before, Vec3{1.0f, 0.0f, 0.0f}), go = Normalize(after - here, Vec3{1.0f, 0.0f, 0.0f});
        Frame& frame = frames[i];
        frame.point = here;
        frame.forward = first ? go : last ? in : Normalize(in + go, go);
        if (!first && !last) {
            const float half = std::sqrt(std::max((1.0f + Dot(in, go)) * 0.5f, 0.0f));  // 曲がりの半分の角の cos
            frame.bend = Normalize(go - in, Vec3{});
            frame.stretch = 1.0f / std::max(half, 0.4f) - 1.0f;
        }
        const Vec3 level = Cross(frame.forward, Vec3{0.0f, 1.0f, 0.0f});
        Vec3 out = level;
        if (!keepUp && i > 0) {
            // 前の向きを、曲がったぶんだけ回す（いちばんねじれない）。
            out = previousOut - frame.forward * Dot(previousOut, frame.forward);
        } else if (Length(level) < 0.02f) {
            // 真上へ向かう所は、上を保てないので前の向きを使う。
            out = previousOut - frame.forward * Dot(previousOut, frame.forward);
        }
        frame.out = Normalize(out, Vec3{1.0f, 0.0f, 0.0f});
        frame.up = Cross(frame.out, frame.forward);
        previousOut = frame.out;
    }
    if (!keepUp && curve.closed && count > 2) {
        // 一周して残ったねじれを、全体に薄く配る。
        const Frame& start = frames.front();
        const Vec3 arrived = Normalize(previousOut - start.forward * Dot(previousOut, start.forward), start.out);
        const float angle = std::atan2(Dot(arrived, start.up), Dot(arrived, start.out));
        for (size_t i = 0; i < count; ++i) {
            const float turn = -angle * static_cast<float>(i) / static_cast<float>(count), c = std::cos(turn), s = std::sin(turn);
            const Vec3 out = frames[i].out, up = frames[i].up;
            frames[i].out = out * c + up * s;
            frames[i].up = up * c - out * s;
        }
    }
    return frames;
}

// ---- ノード ----

void DrawCurve(const Node& node, ShapeSet& out) {
    CurveLayout layout;
    if (!DescribeCurve(node, layout) || layout.line.empty()) return;
    Curve curve;
    curve.points = std::move(layout.line);
    curve.closed = layout.closed;
    out.push_back(MakeCurve(Shape{}, HashCombine(node.id, 1), std::move(curve)));
}

void Outline(const Node& node, const ShapeSet& input, ShapeSet& out) {
    for (const Shape& shape : input) {
        if (shape.IsCurve()) {
            out.push_back(shape);
            continue;
        }
        if (shape.IsSheet() || !shape.IsFace()) continue;
        std::vector<Vec2> corners = shape.polygon;
        if (corners.empty()) corners = {{0.0f, 0.0f}, {shape.size.x, 0.0f}, {shape.size.x - shape.taper[1], shape.size.y}, {shape.taper[0], shape.size.y}};
        Curve curve;
        curve.closed = true;
        for (const Vec2& p : corners) curve.points.push_back(shape.origin + shape.axisX * p.x + shape.axisY * p.y + shape.axisZ * F(node, "lift"));
        out.push_back(MakeCurve(shape, HashCombine(shape.id, node.id), std::move(curve)));
    }
}

// 閉じた曲線を、いちばん近い平面の上の多角形にする。
void FillCurves(const Node& node, const ShapeSet& input, ShapeSet& out) {
    for (const Shape& shape : input) {
        if (!shape.IsCurve()) {
            out.push_back(shape);
            continue;
        }
        const std::vector<Vec3>& points = shape.curve->points;
        if (points.size() < 3) continue;
        // 向きは辺の外積の和。反時計回りに見える側が表になる。
        Vec3 normal{}, center{};
        for (size_t i = 0; i < points.size(); ++i) {
            normal = normal + Cross(points[i] - points[0], points[(i + 1) % points.size()] - points[0]);
            center = center + points[i] * (1.0f / static_cast<float>(points.size()));
        }
        if (Length(normal) <= 1e-5f) continue;
        Shape face = Blank(shape, HashCombine(shape.id, node.id), "face");
        face.axisZ = Normalize(normal, Vec3{0.0f, 1.0f, 0.0f});
        // 水平な面は敷地と同じ向き（x が右、y が奥）、ほかは縦を上に取る。
        const bool level = std::abs(face.axisZ.y) > 0.999f;
        const Vec3 reference = level ? Vec3{0.0f, 0.0f, face.axisZ.y > 0.0f ? -1.0f : 1.0f} : Vec3{0.0f, 1.0f, 0.0f};
        face.axisX = Normalize(Cross(reference, face.axisZ), Vec3{1.0f, 0.0f, 0.0f});
        face.axisY = Cross(face.axisZ, face.axisX);
        Vec2 low{FLT_MAX, FLT_MAX}, high{-FLT_MAX, -FLT_MAX};
        for (const Vec3& p : points) {
            const Vec2 q{Dot(p - center, face.axisX), Dot(p - center, face.axisY)};
            low = {std::min(low.x, q.x), std::min(low.y, q.y)};
            high = {std::max(high.x, q.x), std::max(high.y, q.y)};
            face.polygon.push_back(q);
        }
        for (Vec2& q : face.polygon) q = {q.x - low.x, q.y - low.y};
        face.size = Vec3{high.x - low.x, high.y - low.y, 0.0f};
        if (face.size.x <= kEpsilon || face.size.y <= kEpsilon) continue;
        face.origin = center + face.axisX * low.x + face.axisY * low.y;
        out.push_back(std::move(face));
    }
}

void TransformCopies(const Node& node, const ShapeSet& input, ShapeSet& out) {
    const int count = std::clamp(I(node, "count"), 1, 1000);
    const int first = (I(node, "keep") == 1) ? 0 : 1;
    const Vec3 move{F(node, "moveX"), F(node, "moveY"), F(node, "moveZ")};
    const Vec3 angle{F(node, "rotateX") * kDegree, F(node, "rotateY") * kDegree, F(node, "rotateZ") * kDegree};
    const Vec3 scale{F(node, "scaleX"), F(node, "scaleY"), F(node, "scaleZ")};
    // 潰したり裏返したりする拡大で、面の表裏が入れ替わるか。
    const bool mirrored = scale.x * scale.y * scale.z < 0.0f;
    for (const Shape& shape : input) {
        if (!shape.IsCurve() && !shape.IsSheet()) {
            out.push_back(shape);
            continue;
        }
        const std::vector<Vec3>& source = shape.IsCurve() ? shape.curve->points : shape.sheet->points;
        Vec3 pivot{};
        if (I(node, "pivot") == 1) {
            Vec3 low = source.front(), high = low;
            for (const Vec3& p : source) {
                low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
            }
            pivot = (low + high) * 0.5f;
        }
        for (int copy = 0; copy < count; ++copy) {
            // copy 番目は、同じ動かし方を times 回かさねる。
            const int times = copy + first;
            const auto n = static_cast<float>(times);
            const auto turn = [n](float& a, float& b, float radians) {
                const float c = std::cos(radians * n), s = std::sin(radians * n), x = a, y = b;
                a = x * c - y * s;
                b = x * s + y * c;
            };
            const auto power = [times](float base) {
                float value = 1.0f;
                for (int i = 0; i < times; ++i) value *= base;
                return value;
            };
            const Vec3 grow{power(scale.x), power(scale.y), power(scale.z)};
            const auto apply = [&](const Vec3& p) {
                Vec3 q = p - pivot;
                q = {q.x * grow.x, q.y * grow.y, q.z * grow.z};
                turn(q.y, q.z, angle.x);
                turn(q.z, q.x, angle.y);
                turn(q.x, q.y, angle.z);
                return q + pivot + move * n;
            };
            const uint64_t id = HashCombine(HashCombine(shape.id, node.id), static_cast<uint64_t>(times) + 1);
            Shape result;
            if (shape.IsCurve()) {
                Curve curve = *shape.curve;
                for (Vec3& p : curve.points) p = apply(p);
                result = MakeCurve(shape, id, std::move(curve));
            } else {
                Sheet sheet = *shape.sheet;
                for (Vec3& p : sheet.points) p = apply(p);
                if (mirrored && times % 2 == 1) sheet = Flipped(sheet);
                result = MakeSheet(shape, id, shape.tag.c_str(), std::move(sheet));
            }
            if (count > 1) {
                result.index = copy;
                result.count = count;
            }
            out.push_back(std::move(result));
        }
    }
}

void ResampleCurves(const Node& node, const ShapeSet& input, ShapeSet& out) {
    const float from = std::clamp(F(node, "start"), 0.0f, 1.0f), to = std::clamp(F(node, "end"), 0.0f, 1.0f);
    if (to - from <= 1e-4f) return;
    for (const Shape& shape : input) {
        if (!shape.IsCurve()) {
            out.push_back(shape);
            continue;
        }
        const float length = Lengths(*shape.curve).back() * (to - from);
        if (length <= kEpsilon) continue;
        const int count = (I(node, "mode") == 0) ? static_cast<int>(std::lround(length / std::max(F(node, "spacing"), 0.01f))) : I(node, "count");
        out.push_back(MakeCurve(shape, HashCombine(shape.id, node.id), Resample(*shape.curve, std::clamp(count, shape.curve->closed ? 3 : 1, 4096), from, to)));
    }
}

void SkinCurves(const Node& node, const ShapeSet& input, ShapeSet& out) {
    std::vector<Shape> sources;
    for (const Shape& shape : input) {
        if (shape.IsCurve() && Lengths(*shape.curve).back() > kEpsilon) sources.push_back(shape);
    }
    if (sources.size() < 2) return;
    const auto center = [](const Shape& shape) {
        Vec3 sum{};
        for (const Vec3& p : shape.curve->points) sum = sum + p;
        return sum * (1.0f / static_cast<float>(shape.curve->points.size()));
    };
    const int order = I(node, "order");
    if (order > 0) {
        std::stable_sort(sources.begin(), sources.end(), [&](const Shape& a, const Shape& b) {
            const Vec3 p = center(a), q = center(b);
            return (order == 1) ? p.y < q.y : (order == 2) ? p.z < q.z : p.x < q.x;
        });
    }
    // 開いた線と閉じた線が混ざったら、すべて開いた線として扱う。
    const bool closed = std::all_of(sources.begin(), sources.end(), [](const Shape& s) { return s.curve->closed; });
    const int segments = std::clamp(I(node, "segments"), closed ? 3 : 1, 1024);
    std::vector<Curve> rows;
    uint64_t id = node.id;
    for (const Shape& shape : sources) {
        id = HashCombine(id, shape.id);
        Curve row = Resample(*shape.curve, segments);
        if (!closed && row.closed) {
            row.closed = false;
            row.points.push_back(row.points.front());
        }
        // 隣の線と点の対応を合わせる。開いた線は向き、閉じた線は向きと始まりの点を選ぶ。
        if (!rows.empty() && I(node, "align") == 0) {
            const std::vector<Vec3>& previous = rows.back().points;
            const size_t count = row.points.size();
            Vec3 shift{};  // 平行移動ぶんは数えない（離れた輪でも、形どうしで合わせる）
            for (size_t i = 0; i < count; ++i) shift = shift + (previous[i] - row.points[i]) * (1.0f / static_cast<float>(count));
            float best = FLT_MAX;
            size_t start = 0;
            bool reversed = false;
            for (const bool backward : {false, true}) {
                for (size_t s = 0; s < (closed ? count : 1); ++s) {
                    float cost = 0.0f;
                    for (size_t i = 0; i < count && cost < best; ++i) {
                        const size_t k = closed ? (backward ? (s + count - i) % count : (s + i) % count) : (backward ? count - 1 - i : i);
                        const Vec3 d = row.points[k] + shift - previous[i];
                        cost += Dot(d, d);
                    }
                    // 同じくらいなら、元の並びのままにする。
                    if (cost < best * 0.999f - 1e-6f) {
                        best = cost;
                        start = s;
                        reversed = backward;
                    }
                }
            }
            std::vector<Vec3> points(count);
            for (size_t i = 0; i < count; ++i) {
                points[i] = row.points[closed ? (reversed ? (start + count - i) % count : (start + i) % count) : (reversed ? count - 1 - i : i)];
            }
            row.points = std::move(points);
        }
        rows.push_back(std::move(row));
    }
    const bool around = I(node, "closed") == 1 && rows.size() > 2;
    Sheet sheet = Skin(rows, around, I(node, "across") == 1, std::clamp(I(node, "between"), 1, 64));
    if (I(node, "side") == 1) sheet = Flipped(sheet);
    Shape shape = MakeSheet(sources.front(), id, "surface", std::move(sheet));
    shape.index = 0;
    shape.count = 1;
    out.push_back(std::move(shape));
}

void SweepCurves(const Node& node, const ShapeSet& paths, const ShapeSet& profiles, const EvaluateOptions& options, ShapeSet& out) {
    // 断面: 正面から見た図の曲線（x が外、y が上）。繋がっていなければ、円か四角。
    std::vector<std::pair<Curve, uint64_t>> sections;
    for (const Shape& shape : profiles) {
        if (!shape.IsCurve()) continue;
        Curve section = *shape.curve;
        for (Vec3& p : section.points) p.z = 0.0f;
        sections.emplace_back(std::move(section), shape.id);
    }
    const float width = std::max(F(node, "width"), 0.001f), height = std::max(F(node, "height"), 0.001f);
    const bool plain = sections.empty();
    if (plain) {
        Curve section;
        section.closed = true;
        if (I(node, "shape") == 0) {
            const int sides = std::clamp(I(node, "sides"), 3, 64);
            for (int i = 0; i < sides; ++i) {
                const float angle = kTau * static_cast<float>(i) / static_cast<float>(sides);
                section.points.push_back(Vec3{std::cos(angle) * width * 0.5f, std::sin(angle) * height * 0.5f, 0.0f});
            }
        } else {
            for (const Vec2 p : {Vec2{0.5f, -0.5f}, Vec2{0.5f, 0.5f}, Vec2{-0.5f, 0.5f}, Vec2{-0.5f, -0.5f}}) {
                section.points.push_back(Vec3{p.x * width, p.y * height, 0.0f});
            }
        }
        sections.emplace_back(std::move(section), 0);
    }
    const auto growth = ReadRamp(Value(node, "scales").text, false, 1.0f);
    const float twist = F(node, "twist") * kDegree;
    for (const Shape& path : paths) {
        if (!path.IsCurve()) {
            out.push_back(path);
            continue;
        }
        const std::vector<Frame> frames = Frames(*path.curve, I(node, "upright") == 0);
        const std::vector<float> lengths = Lengths(*path.curve);
        for (const auto& [source, sectionId] : sections) {
            Curve section = source;
            // 閉じた断面は、外が表になる回り方に揃える。
            if (section.closed) {
                float area = 0.0f;
                for (size_t i = 0; i < section.points.size(); ++i) {
                    const Vec3 &a = section.points[i], &b = section.points[(i + 1) % section.points.size()];
                    area += a.x * b.y - b.x * a.y;
                }
                if (area < 0.0f) std::reverse(section.points.begin(), section.points.end());
            }
            float thick = 0.0f;
            {
                Vec3 low = section.points.front(), high = low;
                for (const Vec3& p : section.points) {
                    low = {std::min(low.x, p.x), std::min(low.y, p.y), 0.0f};
                    high = {std::max(high.x, p.x), std::max(high.y, p.y), 0.0f};
                }
                thick = section.closed ? std::max(high.x - low.x, high.y - low.y) : 0.0f;
            }
            const uint64_t base = HashCombine(HashCombine(path.id, node.id), sectionId);
            // 遠くで見る形では、細い管を省く。
            if (thick > 0.0f && thick < options.flatten) continue;
            std::vector<Curve> rows;  // 断面の点ごとに、曲線に沿った 1 本の線
            rows.resize(section.points.size());
            for (size_t k = 0; k < section.points.size(); ++k) {
                rows[k].closed = path.curve->closed;
                for (size_t i = 0; i < frames.size(); ++i) {
                    const float t = lengths[i] / std::max(lengths.back(), 1e-6f), size = growth(t), turn = twist * t;
                    const float c = std::cos(turn), s = std::sin(turn);
                    const Vec3& p = section.points[k];
                    Vec3 offset = frames[i].out * ((p.x * c - p.y * s) * size) + frames[i].up * ((p.x * s + p.y * c) * size);
                    offset = offset + frames[i].bend * (Dot(offset, frames[i].bend) * frames[i].stretch);
                    rows[k].points.push_back(frames[i].point + offset);
                }
            }
            Sheet sheet = Skin(rows, section.closed && rows.size() > 2, false, 1);
            sheet.thickness = thick;
            out.push_back(MakeSheet(path, base, "tube", std::move(sheet)));
            // 開いた線の両端を、断面の形でふさぐ。
            if (path.curve->closed || !section.closed || I(node, "caps") != 0) continue;
            for (const bool end : {false, true}) {
                Curve ring, middle;
                ring.closed = middle.closed = true;
                Vec3 center{};
                for (const Curve& row : rows) ring.points.push_back(end ? row.points.back() : row.points.front());
                for (const Vec3& p : ring.points) center = center + p * (1.0f / static_cast<float>(ring.points.size()));
                if (end) std::reverse(ring.points.begin(), ring.points.end());
                middle.points.assign(ring.points.size(), center);
                Sheet cap = Skin({ring, middle}, false, false, 1);
                cap.thickness = thick;
                out.push_back(MakeSheet(path, HashCombine(base, end ? 3 : 2), "cap", std::move(cap)));
            }
        }
    }
}

void Revolve(const Node& node, const ShapeSet& input, ShapeSet& out) {
    const float angle = std::clamp(F(node, "angle"), 1.0f, 360.0f), from = F(node, "start") * kDegree;
    const bool closed = angle >= 359.99f;
    const int segments = std::clamp(I(node, "segments"), 3, 512);
    for (const Shape& shape : input) {
        if (!shape.IsCurve()) {
            out.push_back(shape);
            continue;
        }
        std::vector<Curve> rows;
        for (const Vec3& p : shape.curve->points) {
            Curve row;
            row.closed = closed;
            // 軸からの距離だけを使う（正面から描いた線でも、横から描いた線でもよい）。
            const float radius = std::hypot(p.x, p.z);
            for (int i = 0; i < (closed ? segments : segments + 1); ++i) {
                const float a = from + angle * kDegree * static_cast<float>(i) / static_cast<float>(segments);
                row.points.push_back(Vec3{std::sin(a) * radius, p.y, std::cos(a) * radius});
            }
            rows.push_back(std::move(row));
        }
        if (rows.size() < 2) continue;
        // 上から描いても下から描いても、外を表にする。
        const bool down = shape.curve->points.back().y < shape.curve->points.front().y;
        if (down && !shape.curve->closed) std::reverse(rows.begin(), rows.end());
        Sheet sheet = Skin(rows, shape.curve->closed, false, 1);
        if (I(node, "side") == 1) sheet = Flipped(sheet);
        out.push_back(MakeSheet(shape, HashCombine(shape.id, node.id), "surface", std::move(sheet)));
    }
}

// 面の中の多角形（面内の長さ）を、内側へ distance だけ寄せる。潰れたら空。
std::vector<Vec2> InsetPanel(const std::vector<Vec2>& points, float distance) {
    const size_t count = points.size();
    std::vector<Vec2> result(count);
    for (size_t i = 0; i < count; ++i) {
        const Vec2 &a = points[(i + count - 1) % count], &b = points[i], &c = points[(i + 1) % count];
        const auto left = [](const Vec2& p, const Vec2& q) {
            const float dx = q.x - p.x, dy = q.y - p.y, length = std::max(std::hypot(dx, dy), 1e-6f);
            return Vec2{-dy / length, dx / length};
        };
        const Vec2 n0 = left(a, b), n1 = left(b, c);
        const float k = distance / std::max(1.0f + n0.x * n1.x + n0.y * n1.y, 0.1f);
        result[i] = {b.x + (n0.x + n1.x) * k, b.y + (n0.y + n1.y) * k};
    }
    for (size_t i = 0; i < count; ++i) {
        const size_t k = (i + 1) % count;
        if ((result[k].x - result[i].x) * (points[k].x - points[i].x) + (result[k].y - result[i].y) * (points[k].y - points[i].y) <= 1e-6f) return {};
    }
    return result;
}

void Panels(const Node& node, const ShapeSet& input, const EvaluateOptions& options, std::vector<ShapeSet>& outputs) {
    const int pattern = std::clamp(I(node, "pattern"), 0, 2);
    const float gap = std::max(F(node, "gap"), 0.0f);
    float depth = F(node, "depth");
    if (std::abs(depth) < options.flatten) depth = 0.0f;
    for (const Shape& shape : input) {
        if (!shape.IsSheet()) {
            outputs[0].push_back(shape);
            continue;
        }
        const Sheet& sheet = *shape.sheet;
        const float lengthU = sheet.alongU.back(), lengthV = sheet.alongV.back();
        if (lengthU <= kEpsilon || lengthV <= kEpsilon) continue;
        const auto divide = [](int count, float length, float size, int minimum) {
            return std::clamp(count > 0 ? count : static_cast<int>(std::lround(length / std::max(size, 0.05f))), minimum, 1000);
        };
        const int nu = divide(I(node, "countU"), lengthU, F(node, "sizeU"), sheet.closedU ? 3 : 1);
        const int nv = divide(I(node, "countV"), lengthV, F(node, "sizeV"), 1);
        if (static_cast<int64_t>(nu) * nv > 200000) continue;
        // 割りつけは「0〜nu、0〜nv」の座標で決める。
        struct Panel {
            std::vector<Vec2> corners;  // 3 つか 4 つ。反時計回り
            uint64_t key;
            int column, row;
        };
        std::vector<Panel> panels;
        const auto key = [](int kind, int i, int j) { return HashCombine(HashCombine(static_cast<uint64_t>(kind) + 1, static_cast<uint64_t>(i) + 1), static_cast<uint64_t>(j) + 1); };
        for (int j = 0; j < nv; ++j) {
            for (int i = 0; i < nu; ++i) {
                const auto x = static_cast<float>(i), y = static_cast<float>(j);
                const Vec2 a{x, y}, b{x + 1.0f, y}, c{x + 1.0f, y + 1.0f}, d{x, y + 1.0f}, m{x + 0.5f, y + 0.5f};
                if (pattern == 0) {
                    panels.push_back({{a, b, c, d}, key(0, i, j), i, j});
                } else if (pattern == 1) {
                    // 対角線は 1 つおきに向きを変える。
                    if ((i + j) % 2 == 0) {
                        panels.push_back({{a, b, c}, key(1, i, j), i, j});
                        panels.push_back({{a, c, d}, key(2, i, j), i, j});
                    } else {
                        panels.push_back({{a, b, d}, key(1, i, j), i, j});
                        panels.push_back({{b, c, d}, key(2, i, j), i, j});
                    }
                } else {
                    // 菱形: 升の中心のものと、升の角のもの。端では三角になる。
                    panels.push_back({{{m.x, y}, {x + 1.0f, m.y}, {m.x, y + 1.0f}, {x, m.y}}, key(3, i, j), i, j});
                    const auto corner = [&](float cx, float cy, int ci, int cj) {
                        const float left = sheet.closedU ? cx - 0.5f : std::max(cx - 0.5f, 0.0f), right = sheet.closedU ? cx + 0.5f : std::min(cx + 0.5f, static_cast<float>(nu));
                        const float low = std::max(cy - 0.5f, 0.0f), high = std::min(cy + 0.5f, static_cast<float>(nv));
                        std::vector<Vec2> q;
                        for (const Vec2 p : {Vec2{cx, low}, Vec2{right, cy}, Vec2{cx, high}, Vec2{left, cy}}) {
                            if (q.empty() || std::hypot(p.x - q.back().x, p.y - q.back().y) > 1e-4f) q.push_back(p);
                        }
                        while (q.size() > 1 && std::hypot(q.front().x - q.back().x, q.front().y - q.back().y) <= 1e-4f) q.pop_back();
                        if (q.size() > 2) panels.push_back({q, key(4, ci, cj), ci, cj});
                    };
                    corner(x, y, i, j);
                    if (j + 1 == nv) corner(x, y + 1.0f, i, j + 1);
                    if (i + 1 == nu && !sheet.closedU) {
                        corner(x + 1.0f, y, i + 1, j);
                        if (j + 1 == nv) corner(x + 1.0f, y + 1.0f, i + 1, j + 1);
                    }
                }
            }
        }
        const float unitU = lengthU / static_cast<float>(nu), unitV = lengthV / static_cast<float>(nv);
        const float cellU = static_cast<float>(sheet.u) / static_cast<float>(nu), cellV = static_cast<float>(sheet.v) / static_cast<float>(nv);
        for (const Panel& panel : panels) {
            std::vector<Vec2> corners = panel.corners;
            if (gap > kEpsilon) {
                for (Vec2& p : corners) p = {p.x * unitU, p.y * unitV};
                corners = InsetPanel(corners, gap * 0.5f);
                for (Vec2& p : corners) p = {p.x / unitU, p.y / unitV};
            }
            if (corners.size() < 3) continue;
            for (Vec2& p : corners) p = {p.x * cellU, p.y * cellV};  // 元の曲面の升の座標へ
            Vec2 middle{};
            for (const Vec2& p : corners) middle = {middle.x + p.x / static_cast<float>(corners.size()), middle.y + p.y / static_cast<float>(corners.size())};
            const Vec2 a = corners[0], b = corners[1], c = corners[2], d = (corners.size() == 4) ? corners[3] : corners[2];
            const auto steps = [](const Vec2& p, const Vec2& q) { return static_cast<int>(std::ceil(std::max(std::abs(p.x - q.x), std::abs(p.y - q.y)) - 1e-3f)); };
            Sheet piece;
            piece.u = std::clamp(std::max(steps(a, b), steps(d, c)), 1, 64);
            piece.v = std::clamp(std::max(steps(a, d), steps(b, c)), 1, 64);
            piece.normals.resize(static_cast<size_t>(piece.u) * static_cast<size_t>(piece.v) * 4);
            const auto inside = [&](float x, float y) {
                const auto mix = [](const Vec2& p, const Vec2& q, float t) { return Vec2{p.x + (q.x - p.x) * t, p.y + (q.y - p.y) * t}; };
                return mix(mix(a, b, x), mix(d, c, x), y);
            };
            const auto sample = [&](int i, int j) {
                const Vec2 p = inside(static_cast<float>(i) / static_cast<float>(piece.u), static_cast<float>(j) / static_cast<float>(piece.v));
                return SampleAt(sheet, p.x, p.y, middle);
            };
            std::vector<Vec3> foot;  // 押し出す前の点
            for (int j = 0; j <= piece.v; ++j) {
                for (int i = 0; i <= piece.u; ++i) {
                    const Sample s = sample(i, j);
                    foot.push_back(s.point);
                    piece.points.push_back(s.point + s.normal * depth);
                    piece.uv.push_back(s.along);  // 模様もパネルをまたいで繋がる
                    // 元の曲面の向きを引き継ぐので、割っても陰影は繋がる。
                    for (int corner = 0; corner < 4; ++corner) {
                        const int ci = i - (corner & 1), cj = j - (corner >> 1);
                        if (ci >= 0 && ci < piece.u && cj >= 0 && cj < piece.v) piece.normals[CornerAt(piece, ci, cj) + static_cast<size_t>(corner)] = s.normal;
                    }
                }
            }
            const uint64_t id = HashCombine(HashCombine(shape.id, node.id), panel.key);
            const auto numbered = [&](Shape made) {
                made.index = panel.row * nu + panel.column;
                made.count = nu * nv;
                return made;
            };
            // 平らな面: パネルに収まる、面の横方向に揃えた矩形。箱や部品を載せるため。
            {
                const Sample mid = SampleAt(sheet, middle.x, middle.y, middle);
                Vec2 low = corners[0], high = low;
                for (const Vec2& p : corners) {
                    low = {std::min(low.x, p.x), std::min(low.y, p.y)};
                    high = {std::max(high.x, p.x), std::max(high.y, p.y)};
                }
                // 三角と菱形では、中に収まる大きさまで縮める。
                const float fit = (pattern == 0) ? 0.5f : (corners.size() == 3) ? 1.0f / 6.0f : 0.25f;
                const float halfU = (high.x - low.x) * fit, halfV = (high.y - low.y) * fit;
                const auto point = [&](float x, float y) { return SampleAt(sheet, middle.x + x, middle.y + y, middle).point; };
                const Vec3 across = point(halfU, 0.0f) - point(-halfU, 0.0f), rise = point(0.0f, halfV) - point(0.0f, -halfV);
                Shape face = Blank(shape, HashCombine(id, 1), "panel");
                face.axisZ = mid.normal;
                face.axisX = Normalize(across - mid.normal * Dot(across, mid.normal), Vec3{1.0f, 0.0f, 0.0f});
                face.axisY = Cross(face.axisZ, face.axisX);
                face.size = Vec3{Length(across), std::abs(Dot(rise, face.axisY)), 0.0f};
                face.origin = mid.point + mid.normal * depth - face.axisX * (face.size.x * 0.5f) - face.axisY * (face.size.y * 0.5f);
                if (face.size.x > kEpsilon && face.size.y > kEpsilon) outputs[2].push_back(numbered(std::move(face)));
            }
            if (std::abs(depth) > kEpsilon) {
                // 押し出した（引っ込めた）ぶんの側面。
                const auto at = [&](int i, int j) { return static_cast<size_t>(j) * static_cast<size_t>(piece.u + 1) + static_cast<size_t>(i); };
                std::vector<std::vector<size_t>> edges(4);
                for (int i = 0; i <= piece.u; ++i) edges[0].push_back(at(i, 0));
                for (int j = 0; j <= piece.v; ++j) edges[1].push_back(at(piece.u, j));
                for (int i = piece.u; i >= 0; --i) edges[2].push_back(at(i, piece.v));
                for (int j = piece.v; j >= 0; --j) edges[3].push_back(at(0, j));
                for (size_t e = 0; e < edges.size(); ++e) {
                    Curve low, high;
                    for (const size_t k : edges[e]) {
                        low.points.push_back(foot[k]);
                        high.points.push_back(piece.points[k]);
                    }
                    if (Lengths(low).back() <= kEpsilon) continue;
                    outputs[1].push_back(numbered(MakeSheet(shape, HashCombine(id, e + 2), "side", Skin({low, high}, false, false, 1))));
                }
            }
            outputs[0].push_back(numbered(MakeSheet(shape, id, "panel", std::move(piece), false)));
        }
    }
}

void Lines(const Node& node, const ShapeSet& input, ShapeSet& out) {
    const int direction = std::clamp(I(node, "direction"), 0, 4);
    const float lift = F(node, "lift");
    for (const Shape& shape : input) {
        if (!shape.IsSheet()) continue;
        const Sheet& sheet = *shape.sheet;
        const auto width = static_cast<float>(sheet.u), height = static_cast<float>(sheet.v);
        const uint64_t base = HashCombine(shape.id, node.id);
        const auto emit = [&](uint64_t key, const std::vector<Vec2>& path, bool closed, int index, int count) {
            Curve curve;
            curve.closed = closed;
            for (const Vec2& p : path) {
                const Sample s = SampleAt(sheet, p.x, p.y, Vec2{width * 0.5f, height * 0.5f});
                curve.points.push_back(s.point + s.normal * lift);
            }
            if (curve.points.size() < 2 || Lengths(curve).back() <= kEpsilon) return;
            Shape made = MakeCurve(shape, HashCombine(base, key), std::move(curve));
            made.index = index;
            made.count = count;
            out.push_back(std::move(made));
        };
        const auto across = [&](float s) {
            std::vector<Vec2> path;
            for (int j = 0; j < sheet.v + (sheet.closedV ? 0 : 1); ++j) path.push_back({s, static_cast<float>(j)});
            return path;
        };
        const auto along = [&](float t) {
            std::vector<Vec2> path;
            for (int i = 0; i < sheet.u + (sheet.closedU ? 0 : 1); ++i) path.push_back({static_cast<float>(i), t});
            return path;
        };
        const int count = std::clamp(I(node, "count"), 1, 2000);
        if (direction == 0 || direction == 1) {
            const bool vertical = direction == 0, wrapped = vertical ? sheet.closedU : sheet.closedV;
            // 輪になっていなければ、両端の線も入る。
            const int lines = wrapped ? count : count + 1;
            for (int k = 0; k < lines; ++k) {
                const float t = (vertical ? width : height) * static_cast<float>(k) / static_cast<float>(count);
                emit(static_cast<uint64_t>(k) + 1, vertical ? across(t) : along(t), vertical ? sheet.closedV : sheet.closedU, k, lines);
            }
        } else if (direction == 4) {
            if (!sheet.closedV) {
                emit(1, along(0.0f), sheet.closedU, 0, 4);
                emit(2, along(height), sheet.closedU, 1, 4);
            }
            if (!sheet.closedU) {
                emit(3, across(0.0f), sheet.closedV, 2, 4);
                emit(4, across(width), sheet.closedV, 3, 4);
            }
        } else {
            // 斜め: 縦に rows 段のぼる間に、横へ rows 升進む。パネルの菱形・三角の割りと同じ線になる。
            const int rows = std::clamp(I(node, "rows"), 1, 1000);
            const float unit = width / static_cast<float>(count), run = unit * static_cast<float>(rows);
            const int samples = std::max(sheet.v, rows) * 2;
            for (int side = 0; side < (direction == 3 ? 2 : 1); ++side) {
                const float slope = (side == 0) ? run : -run;
                const int first = sheet.closedU ? 0 : (side == 0 ? -rows : 0), last = sheet.closedU ? count - 1 : (side == 0 ? count : count + rows);
                for (int k = first; k <= last; ++k) {
                    const float start = unit * static_cast<float>(k);
                    float from = 0.0f, to = 1.0f;
                    if (!sheet.closedU) {
                        // 面の外へ出るぶんを切る。
                        const float t0 = (0.0f - start) / slope, t1 = (width - start) / slope;
                        from = std::max(from, std::min(t0, t1));
                        to = std::min(to, std::max(t0, t1));
                    }
                    if (to - from <= 1e-4f) continue;
                    std::vector<Vec2> path;
                    const int steps = std::max(1, static_cast<int>(std::ceil(static_cast<float>(samples) * (to - from))));
                    for (int i = 0; i <= steps; ++i) {
                        const float t = from + (to - from) * static_cast<float>(i) / static_cast<float>(steps);
                        path.push_back({start + slope * t, height * t});
                    }
                    emit(HashCombine(static_cast<uint64_t>(side) + 10, static_cast<uint64_t>(k + rows)), path, false, k - first, last - first + 1);
                }
            }
        }
    }
}

void Thicken(const Node& node, const ShapeSet& input, const EvaluateOptions& options, std::vector<ShapeSet>& outputs) {
    const float thickness = std::max(F(node, "thickness"), 0.001f);
    const int side = std::clamp(I(node, "side"), 0, 2);
    const float top = (side == 0) ? 0.0f : (side == 1) ? thickness : thickness * 0.5f, bottom = top - thickness;
    for (const Shape& shape : input) {
        if (!shape.IsSheet()) {
            outputs[0].push_back(shape);
            continue;
        }
        const Sheet& sheet = *shape.sheet;
        // 点ごとの向き: まわりの升の角の平均。折り目では、どちらの面からも厚みぶん離れるように伸ばす。
        std::vector<Vec3> direction(sheet.points.size());
        for (int j = 0; j <= sheet.v; ++j) {
            for (int i = 0; i <= sheet.u; ++i) {
                Vec3 sum{}, one{};
                for (int corner = 0; corner < 4; ++corner) {
                    int ci = i - (corner & 1), cj = j - (corner >> 1);
                    if (sheet.closedU) ci = (ci + sheet.u) % sheet.u;
                    if (sheet.closedV) cj = (cj + sheet.v) % sheet.v;
                    if (ci < 0 || ci >= sheet.u || cj < 0 || cj >= sheet.v) continue;
                    one = sheet.normals[CornerAt(sheet, ci, cj) + static_cast<size_t>(corner)];
                    sum = sum + one;
                }
                const Vec3 n = Normalize(sum, one);
                direction[At(sheet, i, j)] = n * (1.0f / std::max(Dot(n, one), 0.4f));
            }
        }
        const uint64_t base = HashCombine(shape.id, node.id);
        const auto shifted = [&](float distance) {
            Sheet moved = sheet;
            for (size_t k = 0; k < moved.points.size(); ++k) moved.points[k] = moved.points[k] + direction[k] * distance;
            return moved;
        };
        const Sheet upper = shifted(top), lower = shifted(bottom);
        const auto add = [&](size_t slot, Shape made) {
            outputs[slot].push_back(made);
            outputs[0].push_back(std::move(made));
        };
        const auto shell = [&](const Sheet& source, const char* tag, uint64_t key, bool flip) {
            Sheet made = flip ? Flipped(source) : source;
            // 面内の長さは元の面のまま（割ったパネルの模様を保つ）。
            if (!flip) return MakeSheet(shape, HashCombine(base, key), tag, std::move(made), sheet.uv.empty());
            return MakeSheet(shape, HashCombine(base, key), tag, std::move(made));
        };
        add(1, shell(upper, "top", 1, false));
        add(2, shell(lower, "bottom", 2, true));
        if (thickness < options.flatten) continue;
        const auto rim = [&](uint64_t key, const std::vector<size_t>& points, bool closed) {
            Curve low, high;
            low.closed = high.closed = closed;
            for (const size_t k : points) {
                low.points.push_back(lower.points[k]);
                high.points.push_back(upper.points[k]);
            }
            if (Lengths(low).back() <= 0.001f) return;
            add(3, MakeSheet(shape, HashCombine(base, key), "side", Skin({low, high}, false, false, 1)));
        };
        const auto ring = [&](std::vector<size_t> points, bool closed, bool backward) {
            if (closed) points.pop_back();
            if (backward) std::reverse(points.begin(), points.end());
            return points;
        };
        std::vector<size_t> front, back, left, right;
        for (int i = 0; i <= sheet.u; ++i) {
            front.push_back(At(sheet, i, 0));
            back.push_back(At(sheet, i, sheet.v));
        }
        for (int j = 0; j <= sheet.v; ++j) {
            left.push_back(At(sheet, 0, j));
            right.push_back(At(sheet, sheet.u, j));
        }
        if (!sheet.closedV) {
            rim(3, ring(front, sheet.closedU, false), sheet.closedU);
            rim(4, ring(back, sheet.closedU, true), sheet.closedU);
        }
        if (!sheet.closedU) {
            rim(5, ring(right, sheet.closedV, false), sheet.closedV);
            rim(6, ring(left, sheet.closedV, true), sheet.closedV);
        }
    }
}

}  // namespace

bool DescribeCurve(const Node& node, CurveLayout& layout) {
    layout = {};
    const bool draw = std::strcmp(node.def->type, "curve.draw") == 0, round = std::strcmp(node.def->type, "lot.curve") == 0;
    if (!draw && !round && std::strcmp(node.def->type, "lot.polygon") != 0) return false;
    // 上から: (x, z)。正面から: (x, 高さ)。横から: (手前への距離, 高さ)。敷地は上から。
    const int plane = draw ? std::clamp(I(node, "plane"), 0, 2) : 0;
    const Vec3 right{1.0f, 0.0f, 0.0f}, up{0.0f, 1.0f, 0.0f}, front{0.0f, 0.0f, 1.0f};
    layout.axisU = (plane == 2) ? front : right;
    layout.axisV = (plane == 0) ? front : up;
    layout.normal = (plane == 0) ? up : (plane == 1) ? front : right;
    layout.closed = !draw || I(node, "closed") == 1;
    layout.lifts = draw;
    const bool smooth = round || (draw && I(node, "shape") == 0);
    const int segments = (draw || round) ? std::clamp(I(node, "segments"), 1, 64) : 1;

    std::vector<Vec3> controls;
    for (const Point2& p : ParsePoints(Value(node, "points").text)) controls.push_back(layout.axisU * p.x + layout.axisV * p.z);
    Curve curve;
    curve.closed = layout.closed;
    curve.points = ThroughPoints(controls, layout.closed, smooth, segments);
    const size_t count = curve.points.size();
    // 上から見た輪は、描いた向きに関わらず反時計回りに揃える（面を張ったときに外が表になる）。始まりの点は変えない。
    if (draw && layout.closed && plane == 0 && count > 0 && PlanArea(curve.points) < 0.0f) {
        std::reverse(curve.points.begin() + 1, curve.points.end());
        layout.reversed = true;
    }
    if (count > 0) {
        layout.along = Lengths(curve);
        const float total = std::max(layout.along.back(), 1e-6f);
        for (float& t : layout.along) t /= total;
    }

    // それぞれの点が、線の何番目の頂点になったか（重なった点は 1 つにまとまっている。ThroughPoints と同じ数え方）。
    std::vector<size_t> order;
    size_t distinct = 0;
    const Vec3* last = nullptr;
    for (const Vec3& p : controls) {
        if (last == nullptr || Length(p - *last) > 0.001f) {
            last = &p;
            ++distinct;
        }
        order.push_back(distinct - 1);
    }
    const size_t stride = (smooth && (layout.closed || distinct > 2)) ? static_cast<size_t>(segments) : 1;

    const auto rise = ReadRamp(draw ? Value(node, "heights").text : std::string(), layout.closed, 0.0f);
    const Vec3 base = layout.normal * (draw ? F(node, "offset") : 0.0f);
    for (size_t i = 0; i < controls.size(); ++i) {
        CurveHandle handle;
        if (count > 0) {
            // 閉じた線の終わりで始まりの点に重なったぶんは、始まりへ戻る。
            size_t vertex = layout.closed ? order[i] * stride % count : std::min(order[i] * stride, count - 1);
            if (layout.reversed && vertex > 0) vertex = count - vertex;
            handle.t = layout.along[vertex];
        }
        handle.height = rise(handle.t);
        handle.position = controls[i] + base + layout.normal * handle.height;
        layout.handles.push_back(handle);
    }
    for (size_t i = 0; i < count; ++i) layout.line.push_back(curve.points[i] + base + layout.normal * rise(layout.along[i]));
    return true;
}

std::vector<Point2> CurvePoints(const std::vector<Point2>& controls, int segments, bool closed, bool smooth) {
    std::vector<Vec3> source;
    for (const Point2& p : controls) source.push_back(Vec3{p.x, 0.0f, p.z});
    std::vector<Point2> points;
    for (const Vec3& p : ThroughPoints(source, closed, smooth, std::max(segments, 1))) points.push_back(Point2{p.x, p.z});
    return points;
}

std::vector<Point2> RampPoints(const std::string& text, bool periodic, float fallback, int count) {
    const auto ramp = ReadRamp(text, periodic, fallback);
    std::vector<Point2> points;
    for (int i = 0; i <= count; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(count);
        points.push_back(Point2{t, ramp(t)});
    }
    return points;
}

void PlaceAlongCurve(const Node& node, const Shape& shape, ShapeSet& out) {
    const float width = std::max(F(node, "width"), 0.01f), length = std::max(F(node, "length"), 0.01f);
    const int direction = std::clamp(I(node, "direction"), 0, 2);
    const float tilt = F(node, "tilt") * kDegree;
    const float from = std::clamp(F(node, "start"), 0.0f, 1.0f), to = std::clamp(F(node, "end"), 0.0f, 1.0f);
    if (to < from) return;
    const Curve& curve = *shape.curve;
    const float total = Lengths(curve).back();
    if (total <= kEpsilon) return;
    const bool loop = curve.closed && from <= 0.0f && to >= 1.0f;
    const int spaces = std::min(std::max(static_cast<int>(std::lround(total * (to - from) / std::max(F(node, "spacing"), 0.1f))), loop ? 1 : 0), 20000);
    // 1 か所だけなら、範囲の始まりに置く。
    const Curve stops = (spaces == 0) ? Curve{} : Resample(curve, spaces, from, to);
    const std::vector<float> lengths = Lengths(curve);
    const int count = loop ? spaces : spaces + 1;
    const float step = std::max(total * 1e-3f, 0.01f);
    Vec3 out0{0.0f, 0.0f, 1.0f};
    for (int k = 0; k < count; ++k) {
        const float s = total * (from + (to - from) * static_cast<float>(k) / static_cast<float>(std::max(spaces, 1)));
        const Vec3 point = (spaces == 0) ? PointAt(curve, lengths, s) : stops.points[static_cast<size_t>(k)];
        const Vec3 forward = Normalize(PointAt(curve, lengths, curve.closed ? s + step : std::min(s + step, total)) -
                                           PointAt(curve, lengths, curve.closed ? s - step : std::max(s - step, 0.0f)), Vec3{1.0f, 0.0f, 0.0f});
        // 上は建物の上に揃える。真上へ向かう所では、前の向きを使う。
        const Vec3 level = Cross(forward, Vec3{0.0f, 1.0f, 0.0f});
        const Vec3 outward = (Length(level) < 0.02f) ? out0 : Normalize(level, out0);
        out0 = outward;
        const Vec3 up{0.0f, 1.0f, 0.0f}, side = Cross(up, outward);
        Vec3 x = side, y;
        if (direction == 0) {
            y = up * std::cos(tilt) + outward * std::sin(tilt);
        } else {
            const Vec3 reach = outward * (direction == 1 ? -1.0f : 1.0f);
            x = side * (direction == 1 ? 1.0f : -1.0f);
            y = reach * std::cos(tilt) + up * std::sin(tilt);
        }
        Shape face = Blank(shape, HashCombine(HashCombine(shape.id, node.id), static_cast<uint64_t>(k) + 1), "along");
        face.axisX = x;
        face.axisY = y;
        face.axisZ = Cross(x, y);
        face.size = Vec3{width, length, 0.0f};
        face.origin = point + outward * F(node, "offset") + up * F(node, "lift") - x * (width * 0.5f);
        face.index = k;
        face.count = count;
        out.push_back(std::move(face));
    }
}

void AppendSheet(BuildingMesh& mesh, const Shape& shape, bool withBakeUvs) {
    const Sheet& sheet = *shape.sheet;
    for (int j = 0; j < sheet.v; ++j) {
        for (int i = 0; i < sheet.u; ++i) {
            const auto first = static_cast<uint32_t>(mesh.vertices.size());
            const Vec3 corners[4] = {sheet.points[At(sheet, i, j)], sheet.points[At(sheet, i + 1, j)], sheet.points[At(sheet, i, j + 1)],
                                     sheet.points[At(sheet, i + 1, j + 1)]};
            const Vec3 across = (corners[1] - corners[0]) + (corners[3] - corners[2]);
            for (int corner = 0; corner < 4; ++corner) {
                const Vec3& p = corners[corner];
                const Vec3& n = sheet.normals[CornerAt(sheet, i, j) + static_cast<size_t>(corner)];
                const int gridI = i + (corner & 1), gridJ = j + (corner >> 1);
                float u = 0.0f, v = 0.0f;
                if (shape.uvMode == 2) {
                    u = static_cast<float>(gridI) / static_cast<float>(sheet.u);
                    v = 1.0f - static_cast<float>(gridJ) / static_cast<float>(sheet.v);
                } else if (!sheet.uv.empty()) {
                    u = sheet.uv[At(sheet, gridI, gridJ)].x;
                    v = -sheet.uv[At(sheet, gridI, gridJ)].y;
                } else {
                    u = sheet.alongU[static_cast<size_t>(gridI)];
                    v = -sheet.alongV[static_cast<size_t>(gridJ)];
                }
                Vec3 tangent = across;
                if (shape.uvRotate) {
                    const float rotated = v;
                    v = (shape.uvMode == 2) ? 1.0f - u : -u;
                    u = rotated;
                    tangent = Cross(n, across) * -1.0f;
                }
                tangent = Normalize(tangent - n * Dot(tangent, n), Vec3{1.0f, 0.0f, 0.0f});
                renderer::MeshVertex vertex;
                vertex.position = {p.x, p.y, p.z};
                vertex.normal = {n.x, n.y, n.z};
                vertex.tangent = {tangent.x, tangent.y, tangent.z, -1.0f};
                vertex.uv = {u * shape.uvScale[0] + shape.uvOffset[0], v * shape.uvScale[1] + shape.uvOffset[1]};
                mesh.vertices.push_back(vertex);
                if (withBakeUvs) mesh.bakeUvs.push_back(DirectX::XMFLOAT2{0.0f, 0.0f});
                mesh.boundsMin = {std::min(mesh.boundsMin.x, p.x), std::min(mesh.boundsMin.y, p.y), std::min(mesh.boundsMin.z, p.z)};
                mesh.boundsMax = {std::max(mesh.boundsMax.x, p.x), std::max(mesh.boundsMax.y, p.y), std::max(mesh.boundsMax.z, p.z)};
            }
            // 1 点に潰れた辺（ドームの頂、三角のパネル）では、三角形を 1 枚にする。
            const auto triangle = [&](uint32_t a, uint32_t b, uint32_t c) {
                const Vec3 area = Cross(corners[b] - corners[a], corners[c] - corners[a]);
                if (Dot(area, area) > 1e-14f) mesh.indices.insert(mesh.indices.end(), {first + a, first + b, first + c});
            };
            triangle(0, 1, 3);
            triangle(0, 3, 2);
        }
    }
}

bool EvaluateSurfaceNode(const Node& node, const std::vector<ShapeSet>& inputs, const EvaluateOptions& options,
                         std::vector<ShapeSet>& outputs) {
    static const ShapeSet empty;
    const ShapeSet& input = inputs.empty() ? empty : inputs[0];
    const char* type = node.def->type;
    const auto is = [type](const char* name) { return std::strcmp(type, name) == 0; };
    if (is("curve.draw")) DrawCurve(node, outputs[0]);
    else if (is("curve.outline")) Outline(node, input, outputs[0]);
    else if (is("curve.fill")) FillCurves(node, input, outputs[0]);
    else if (is("curve.transform")) TransformCopies(node, input, outputs[0]);
    else if (is("curve.resample")) ResampleCurves(node, input, outputs[0]);
    else if (is("surface.skin")) SkinCurves(node, input, outputs[0]);
    else if (is("surface.sweep")) SweepCurves(node, input, inputs.size() > 1 ? inputs[1] : empty, options, outputs[0]);
    else if (is("surface.revolve")) Revolve(node, input, outputs[0]);
    else if (is("surface.panel")) Panels(node, input, options, outputs);
    else if (is("surface.lines")) Lines(node, input, outputs[0]);
    else if (is("surface.thicken")) Thicken(node, input, options, outputs);
    else return false;
    return true;
}

void AppendSurfaceNodeDefs(std::vector<NodeDef>& defs) {
    defs.push_back(NodeDef{
        "curve.draw", {"曲線を描く", "Draw Curve"}, NodeCategory::Curve, {}, {{"curves", {"曲線", "Curve"}}},
        {EnumParam("plane", {"描く向き", "Drawing Plane"}, 0, {{"上から", "Top"}, {"正面から", "Front"}, {"横から", "Side"}}, {"点を描く図の向き。上から: x と z（正面が +Z）。正面から: x と高さ。横から: 手前への距離と高さ", "View used to draw the points. Top: x and z (front is +Z). Front: x and height. Side: distance toward the front and height"}),
         TextParam("points", {"点", "Points"}, "-20,8 -8,0 8,0 20,8", {"曲線が通る点の並び。「横,縦」を空白で区切る（m）", "List of points the curve passes through: \"horizontal,vertical\" separated by spaces (m)"}),
         EnumParam("shape", {"つなぎ方", "Connection"}, 0, {{"なめらか", "Smooth"}, {"折れ線", "Polyline"}}),
         EnumParam("closed", {"端", "Ends"}, 0, {{"開いた線", "Open Line"}, {"閉じた輪", "Closed Loop"}}),
         IntParam("segments", {"分割数", "Segments"}, 8, 1, 64, {"点と点の間を何本の線分で表すか（なめらかのとき）", "Number of segments between two points (when Smooth)"}),
         FloatParam("offset", {"描く面の位置", "Plane Position"}, 0.0f, -500.0f, 500.0f, {"上から: 高さ。正面から: 手前へのずれ。横から: 右へのずれ（m）", "Top: height. Front: offset toward the front. Side: offset to the right (m)"}),
         TextParam("heights", {"うねり", "Undulation"}, "", {"線に沿って、描く面から離す距離。「位置,距離」を空白で区切る（位置は 0〜1）。上から描いた線なら高さの変化になる。空なら平ら", "Distance from the drawing plane along the line: \"position,distance\" separated by spaces (position is 0-1). For a line drawn from the top, this changes the height. Flat when empty"})},
        false,
        {"点を通る曲線。上から見た形と「うねり」を合わせると、立体の曲線になる。面を張る、断面を通す、部品を並べる、の元に使う。", "A curve through the points. Combine the drawn shape with Undulation to get a 3D curve. Use it to skin surfaces, sweep profiles or place parts along it."}});

    defs.push_back(NodeDef{
        "curve.outline", {"面の縁を曲線にする", "Face Edge to Curve"}, NodeCategory::Curve, {{"shapes", {"面", "Face"}}}, {{"curves", {"曲線", "Curve"}}},
        {FloatParam("lift", {"高さ", "Height"}, 0.0f, -300.0f, 600.0f, {"面から離す距離（m）", "Distance away from the face (m)"})},
        false, {"敷地や壁などの面の縁を、閉じた曲線として取り出す。楕円の敷地や、押し出した上面を、面を張る元にできる。", "Extracts the edge of a face, such as a lot or a wall, as a closed curve. Lets you skin a surface from an oval lot or an extruded top."}});

    defs.push_back(NodeDef{
        "curve.fill", {"輪を平らな面にする", "Fill Loop"}, NodeCategory::Curve, {{"curves", {"曲線", "Curve"}}}, {{"shapes", {"面", "Face"}}}, {},
        false, {"閉じた曲線の中を、平らな面でふさぐ。「押し出す」へ繋げば床や段になり、窓割りや屋根など、ほかの形状のノードにも使える。開いた線は、両端を結ぶ。", "Fills a closed curve with a flat face. Connect it to Extrude to make floors and steps, or to other shape nodes such as window splits and roofs. An open line is closed between its ends."}});

    defs.push_back(NodeDef{
        "curve.transform", {"曲線・曲面を動かす", "Move Curves / Surfaces"}, NodeCategory::Curve, {{"shapes", {"曲線・曲面", "Curves / Surfaces"}}}, {{"shapes", {"曲線・曲面", "Curves / Surfaces"}}},
        {IntParam("count", {"数", "Count"}, 1, 1, 200, {"作る数。2 つ目からは、同じ動かし方をもう 1 回ずつ重ねる", "Number to make. From the second one on, the same movement is applied once more each time"}),
         EnumParam("keep", {"1 つ目", "First One"}, 0, {{"動かす", "Move"}, {"元の場所に残す", "Keep in Place"}}),
         FloatParam("moveX", {"移動 X", "Move X"}, 0.0f, -500.0f, 500.0f, {"右へ（m）", "To the right (m)"}), FloatParam("moveY", {"移動 Y", "Move Y"}, 0.0f, -500.0f, 500.0f, {"上へ（m）", "Up (m)"}),
         FloatParam("moveZ", {"移動 Z", "Move Z"}, 0.0f, -500.0f, 500.0f, {"手前へ（m）", "Toward the front (m)"}),
         FloatParam("rotateX", {"回転 X", "Rotate X"}, 0.0f, -360.0f, 360.0f, {"左右の軸のまわり（度）", "Around the left-right axis (degrees)"}), FloatParam("rotateY", {"回転 Y", "Rotate Y"}, 0.0f, -360.0f, 360.0f, {"上下の軸のまわり（度）", "Around the vertical axis (degrees)"}),
         FloatParam("rotateZ", {"回転 Z", "Rotate Z"}, 0.0f, -360.0f, 360.0f, {"奥行きの軸のまわり（度）", "Around the front-back axis (degrees)"}),
         FloatParam("scaleX", {"倍率 X", "Scale X"}, 1.0f, -10.0f, 10.0f), FloatParam("scaleY", {"倍率 Y", "Scale Y"}, 1.0f, -10.0f, 10.0f), FloatParam("scaleZ", {"倍率 Z", "Scale Z"}, 1.0f, -10.0f, 10.0f),
         EnumParam("pivot", {"中心", "Pivot"}, 0, {{"建物の原点", "Building Origin"}, {"形の中心", "Shape Center"}}, {"回転と拡大の中心", "Center of rotation and scaling"})},
        false, {"曲線や曲面を、拡大・回転・移動の順で動かす。数を増やすと、少しずつ動かした写しが並ぶ（塔のねじれ、並んだアーチなど）。", "Scales, rotates and then moves curves and surfaces. Raise the count for a row of copies that move step by step (twisting towers, rows of arches)."}});

    defs.push_back(NodeDef{
        "curve.resample", {"曲線を割り直す", "Resample Curve"}, NodeCategory::Curve, {{"curves", {"曲線", "Curve"}}}, {{"curves", {"曲線", "Curve"}}},
        {EnumParam("mode", {"決め方", "Method"}, 0, {{"間隔", "Spacing"}, {"数", "Count"}}), FloatParam("spacing", {"間隔", "Spacing"}, 2.0f, 0.01f, 200.0f, {"点の間隔の目安（m）", "Approximate spacing of the points (m)"}),
         IntParam("count", {"数", "Count"}, 16, 1, 1024, {"区間の数", "Number of segments"}),
         FloatParam("start", {"始まり", "Start"}, 0.0f, 0.0f, 1.0f, {"残す範囲の始まり（全長が 1）", "Start of the range to keep (the whole length is 1)"}), FloatParam("end", {"終わり", "End"}, 1.0f, 0.0f, 1.0f, {"残す範囲の終わり（全長が 1）", "End of the range to keep (the whole length is 1)"})},
        false, {"点の間隔を揃える。始まりと終わりで、線の一部だけを切り出せる。", "Evens out the spacing of the points. Start and End cut out part of the line."}});

    defs.push_back(NodeDef{
        "surface.skin", {"曲線に面を張る", "Skin Curves"}, NodeCategory::Surface, {{"curves", {"曲線", "Curve"}}}, {{"shapes", {"曲面", "Surface"}}},
        {EnumParam("order", {"並べる順", "Order"}, 0, {{"繋いだ順", "As Connected"}, {"下から上", "Bottom to Top"}, {"奥から手前", "Back to Front"}, {"左から右", "Left to Right"}}, {"面を張る曲線の順番", "Order of the curves to skin"}),
         EnumParam("across", {"線の間", "Between Lines"}, 1, {{"まっすぐ", "Straight"}, {"なめらか", "Smooth"}}, {"なめらかは、曲線が 3 本以上のときに効く", "Smooth takes effect with 3 or more curves"}),
         EnumParam("closed", {"最後の線", "Last Line"}, 0, {{"開いたまま", "Leave Open"}, {"最初の線へ戻る", "Return to First Line"}}, {"最初の線へ戻ると、輪になる（3 本以上のとき）", "Returning to the first line makes a loop (with 3 or more curves)"}),
         IntParam("segments", {"線に沿った分割", "Segments Along Line"}, 48, 1, 512, {"曲線に沿って何枚に割るか", "Number of divisions along the curves"}),
         IntParam("between", {"線の間の分割", "Segments Between Lines"}, 6, 1, 64, {"隣り合う曲線の間を何枚に割るか", "Number of divisions between neighboring curves"}),
         EnumParam("align", {"点の対応", "Point Matching"}, 0, {{"ねじれないように合わせる", "Avoid Twisting"}, {"描いた順のまま", "As Drawn"}}, {"曲線どうしの始まりと向きの合わせ方", "How the starts and directions of the curves are matched"}),
         EnumParam("side", {"表", "Front Side"}, 0, {{"そのまま", "As Is"}, {"裏返す", "Flip"}}, {"面が裏向き（見えない・暗い）のときに裏返す", "Flip when the surface faces away (invisible or dark)"})},
        false, {"並んだ曲線の間に、1 枚のなめらかな面を張る。屋根、うねる壁、塔の胴、橋の桁などの元。厚みは「厚みを付ける」で付ける。", "Stretches one smooth surface across the curves. For roofs, wavy walls, tower bodies and bridge girders. Add thickness with Thicken."}});

    defs.push_back(NodeDef{
        "surface.sweep", {"曲線に断面を通す", "Sweep Along Curve"}, NodeCategory::Surface, {{"path", {"通る曲線", "Path"}}, {"profile", {"断面の曲線", "Profile Curve"}}}, {{"shapes", {"曲面", "Surface"}}},
        {EnumParam("shape", {"断面", "Profile"}, 0, {{"円", "Circle"}, {"四角", "Square"}}, {"断面の曲線を繋がないときの形", "Shape used when no profile curve is connected"}),
         FloatParam("width", {"幅", "Width"}, 0.4f, 0.01f, 100.0f, {"断面の横の大きさ（m）", "Horizontal size of the profile (m)"}), FloatParam("height", {"高さ", "Height"}, 0.4f, 0.01f, 100.0f, {"断面の縦の大きさ（m）", "Vertical size of the profile (m)"}),
         IntParam("sides", {"円の角数", "Circle Sides"}, 10, 3, 48),
         TextParam("scales", {"太さの変化", "Thickness Change"}, "", {"線に沿った倍率。「位置,倍率」を空白で区切る（位置は 0〜1）。空なら同じ太さ", "Multiplier along the line: \"position,scale\" separated by spaces (position is 0-1). Constant when empty"}),
         FloatParam("twist", {"ねじり", "Twist"}, 0.0f, -3600.0f, 3600.0f, {"始まりから終わりまでに断面を回す角度（度）", "Angle the profile turns from start to end (degrees)"}),
         EnumParam("upright", {"断面の向き", "Profile Orientation"}, 0, {{"上を保つ", "Keep Upright"}, {"曲線に任せる", "Follow Curve"}}, {"曲線に任せると、真上へ向かう線や輪でもねじれにくい", "Follow Curve twists less on loops and on lines that go straight up"}),
         EnumParam("caps", {"両端", "Ends"}, 0, {{"ふさぐ", "Capped"}, {"開けておく", "Open"}})},
        false, {"曲線に沿って断面を通す。何も繋がなければ管や角材になる。断面は「正面から」描いた曲線（右が外、上が上）を繋ぐ。鉄骨、手すり、アーチ、トラスに使う。", "Sweeps a profile along a curve. With nothing connected it makes pipes or square bars. For the profile, connect a curve drawn from the Front (right is outward, up is up). For steel frames, handrails, arches and trusses."}});

    defs.push_back(NodeDef{
        "surface.revolve", {"回して面にする", "Revolve"}, NodeCategory::Surface, {{"curves", {"曲線", "Curve"}}}, {{"shapes", {"曲面", "Surface"}}},
        {FloatParam("angle", {"角度", "Angle"}, 360.0f, 1.0f, 360.0f, {"回す角度（度）", "Angle to revolve (degrees)"}), FloatParam("start", {"始まり", "Start"}, 0.0f, -360.0f, 360.0f, {"始まりの向き（度）。0 が正面で、上から見て反時計回り", "Starting direction (degrees). 0 is the front, counterclockwise from above"}),
         IntParam("segments", {"分割数", "Segments"}, 48, 3, 256), EnumParam("side", {"表", "Front Side"}, 0, {{"外", "Outside"}, {"内", "Inside"}})},
        false, {"正面か横から描いた曲線を、建物の中心の縦の軸のまわりに回す。ドーム、塔、すり鉢など。", "Revolves a curve drawn from the Front or Side around the vertical axis at the building center. For domes, towers and bowls."}});

    defs.push_back(NodeDef{
        "surface.panel", {"面をパネルに割る", "Panelize"}, NodeCategory::Surface, {{"shapes", {"曲面", "Surface"}}}, {{"panels", {"パネル", "Panel"}}, {"sides", {"側面", "Sides"}}, {"faces", {"平らな面", "Flat Faces"}}},
        {EnumParam("pattern", {"割り方", "Pattern"}, 0, {{"四角", "Square"}, {"三角", "Triangle"}, {"菱形", "Diamond"}}),
         FloatParam("sizeU", {"横の大きさ", "Size U"}, 3.0f, 0.05f, 200.0f, {"パネルの横の大きさの目安（m）", "Approximate horizontal size of a panel (m)"}), FloatParam("sizeV", {"縦の大きさ", "Size V"}, 3.0f, 0.05f, 200.0f, {"パネルの縦の大きさの目安（m）", "Approximate vertical size of a panel (m)"}),
         IntParam("countU", {"横の数", "Count X"}, 0, 0, 500, {"0 なら大きさから決める", "0 decides it from the size"}), IntParam("countV", {"縦の数", "Count Y"}, 0, 0, 500, {"0 なら大きさから決める", "0 decides it from the size"}),
         FloatParam("gap", {"目地", "Gap"}, 0.05f, 0.0f, 10.0f, {"隣のパネルとの隙間（m）", "Gap to the next panel (m)"}),
         FloatParam("depth", {"出入り", "Offset"}, 0.0f, -10.0f, 10.0f, {"面から出す距離（m）。マイナスで引っ込める", "Distance out from the surface (m). Negative moves it in"})},
        false, {"曲面を、曲面に沿ったパネルに割る。続けて「割合で選ぶ」や「並びで選ぶ」で材料を変えられる。平らな面は、部品や箱を載せるための矩形。", "Divides a surface into panels that follow it. Use Select by Ratio or Select by Order next to vary the materials. Flat Faces are rectangles for placing parts and boxes."}});

    defs.push_back(NodeDef{
        "surface.lines", {"面から線を取り出す", "Extract Lines"}, NodeCategory::Surface, {{"shapes", {"曲面", "Surface"}}}, {{"curves", {"曲線", "Curve"}}},
        {EnumParam("direction", {"向き", "Direction"}, 0, {{"縦", "Height on Face"}, {"横", "Horizontal"}, {"斜め（片方）", "Diagonal (One Way)"}, {"斜め（両方）", "Diagonal (Both Ways)"}, {"縁", "Edges"}}, {"縦: 張った曲線から曲線へ渡る線。横: 張った曲線に沿う線", "Vertical: lines that cross from curve to curve. Horizontal: lines along the skinned curves"}),
         IntParam("count", {"数", "Count"}, 12, 1, 500, {"割る数。輪でない面では、両端の線も入るので 1 本多い", "Number of divisions. On surfaces that are not loops there is one more line, because both ends are included"}),
         IntParam("rows", {"斜めの段", "Diagonal Rows"}, 4, 1, 200, {"斜めの線が下から上まで進む間の升の数。パネルの縦の数に合わせると、線が目地に重なる", "Number of cells a diagonal crosses from bottom to top. Match the panel Count V to put the lines on the gaps"}),
         FloatParam("lift", {"面から離す", "Offset from Surface"}, 0.0f, -20.0f, 20.0f, {"表へ離す距離（m）。マイナスで裏へ", "Distance toward the front (m). Negative goes to the back"})},
        false, {"曲面の上の線を曲線として取り出す。続けて「曲線に断面を通す」を繋ぐと、桟・垂木・斜め格子の骨組みになる。", "Extracts lines on a surface as curves. Connect Sweep Along Curve next to make mullions, rafters and diagonal frames."}});

    defs.push_back(NodeDef{
        "surface.thicken", {"厚みを付ける", "Thicken"}, NodeCategory::Surface, {{"shapes", {"曲面", "Surface"}}}, {{"shapes", {"すべて", "All"}}, {"top", {"表", "Front Side"}}, {"bottom", {"裏", "Back"}}, {"sides", {"小口", "Edge"}}},
        {FloatParam("thickness", {"厚み", "Thickness"}, 0.3f, 0.001f, 20.0f, {"（m）", "(m)"}), EnumParam("side", {"付ける側", "Thicken Side"}, 0, {{"裏へ", "To Back"}, {"表へ", "To Front"}, {"両側へ", "Both Sides"}})},
        false, {"曲面やパネルに厚みを付けて、裏と小口のある板にする。", "Gives surfaces and panels thickness, making slabs with a back and edges."}});
}

}  // namespace tg::building
