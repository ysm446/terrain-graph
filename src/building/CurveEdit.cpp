#include "building/CurveEdit.h"

#include <algorithm>
#include <cmath>

namespace tg::building {
namespace {

constexpr float kSameKey = 2e-3f;  // うねりの点が、線の点に付いているとみなす t の差
constexpr float kTolerance = 1e-5f;

ParamValue* FindValue(Node& node, const char* name) {
    const int index = node.def->FindParam(name);
    return (index >= 0) ? &node.params[static_cast<size_t>(index)] : nullptr;
}

float Wrap(float t) { return t - std::floor(t); }

float KeyDistance(float a, float b, bool closed) {
    const float d = std::abs(a - b);
    return closed ? std::min(d, std::abs(1.0f - d)) : d;
}

int FindKey(const std::vector<Point2>& keys, float t, bool closed) {
    int found = -1;
    float best = kSameKey;
    for (size_t i = 0; i < keys.size(); ++i) {
        const float d = KeyDistance(keys[i].x, t, closed);
        if (d >= best) continue;
        best = d;
        found = static_cast<int>(i);
    }
    return found;
}

std::vector<Point2> ReadKeys(const std::string& text, bool closed) {
    std::vector<Point2> keys = ParsePoints(text);
    std::stable_sort(keys.begin(), keys.end(), [](const Point2& a, const Point2& b) { return a.x < b.x; });
    // 閉じた線では 1 は 0 と同じ場所。評価と同じく、終わりのほうを落とす。
    while (closed && keys.size() > 1 && keys.back().x >= keys.front().x + 1.0f - 1e-4f) keys.pop_back();
    return keys;
}

std::string WriteKeys(std::vector<Point2> keys) {
    std::stable_sort(keys.begin(), keys.end(), [](const Point2& a, const Point2& b) { return a.x < b.x; });
    return FormatPoints(keys);
}

// a から b までの間で、t がある割合。間に無ければ false。
bool Locate(const CurveLayout& layout, size_t a, size_t b, float t, float& fraction) {
    const float from = layout.handles[a].t, to = layout.handles[b].t, sign = layout.reversed ? -1.0f : 1.0f;
    float length = (to - from) * sign, position = (t - from) * sign;
    if (layout.closed) {
        length = Wrap(length);
        position = Wrap(position);
        if (position > 1.0f - kTolerance) position = 0.0f;
    }
    if (position < -kTolerance || position > length + kTolerance) return false;
    fraction = (length > 1e-6f) ? std::clamp(position / length, 0.0f, 1.0f) : 0.0f;
    return true;
}

// 前と後で同じ点の番号の組。
struct Match {
    size_t before, after;
};

std::vector<Match> MatchPoints(const std::vector<Point2>& before, const std::vector<Point2>& after) {
    std::vector<Match> matches;
    if (before.size() == after.size()) {
        for (size_t i = 0; i < before.size(); ++i) matches.push_back({i, i});
        return matches;
    }
    const bool added = after.size() == before.size() + 1;
    if (!added && before.size() != after.size() + 1) return matches;
    const std::vector<Point2>&few = added ? before : after, &many = added ? after : before;
    const auto same = [](const Point2& a, const Point2& b) { return a.x == b.x && a.z == b.z; };
    size_t gap = 0;
    while (gap < few.size() && same(few[gap], many[gap])) ++gap;
    for (size_t i = 0; i < few.size(); ++i) {
        const size_t other = i + (i >= gap ? 1 : 0);
        if (!same(few[i], many[other])) return {};
        matches.push_back(added ? Match{i, other} : Match{other, i});
    }
    return matches;
}

// 線の形が変わったあとも、うねりの山と谷が同じ点の間に残るように、位置を付け替える。
std::string MoveKeys(const std::string& text, const CurveLayout& before, const CurveLayout& after, const std::vector<Match>& matches) {
    std::vector<Point2> keys = ReadKeys(text, before.closed);
    if (keys.empty() || matches.size() < 2 || before.line.empty() || after.line.empty()) return text;
    // 消した点の高さは、両隣の点にも高さが付いているときだけ、一緒に消す（大きなうねりは残す）。
    if (before.handles.size() > after.handles.size()) {
        const size_t count = before.handles.size();
        size_t removed = 0;
        while (removed < matches.size() && matches[removed].before == removed) ++removed;
        const auto hasKey = [&](size_t i) { return FindKey(keys, before.handles[i].t, before.closed) >= 0; };
        const bool left = (removed == 0 && !before.closed) || hasKey((removed + count - 1) % count);
        const bool right = (removed + 1 == count && !before.closed) || hasKey((removed + 1) % count);
        const int own = FindKey(keys, before.handles[removed].t, before.closed);
        if (own >= 0 && left && right) keys.erase(keys.begin() + own);
    }
    std::vector<Point2> moved;
    const size_t spans = before.closed ? matches.size() : matches.size() - 1;
    for (const Point2& key : keys) {
        for (size_t i = 0; i < spans; ++i) {
            const Match &a = matches[i], &b = matches[(i + 1) % matches.size()];
            float fraction = 0.0f;
            if (!Locate(before, a.before, b.before, key.x, fraction)) continue;
            const float from = after.handles[a.after].t, sign = after.reversed ? -1.0f : 1.0f;
            float length = (after.handles[b.after].t - from) * sign;
            if (after.closed) length = Wrap(length);
            float t = from + sign * length * fraction;
            if (after.closed) t = Wrap(t);
            if (after.closed && t > 1.0f - kTolerance) t = 0.0f;
            moved.push_back(Point2{std::abs(t - key.x) < kTolerance ? key.x : t, key.z});
            break;
        }
        // どの間にも無いのは、開いた線の端を消したときの、無くなった部分。
    }
    return WriteKeys(std::move(moved));
}

}  // namespace

void SetCurvePoints(Node& node, const std::vector<Point2>& points) {
    ParamValue* value = FindValue(node, "points");
    if (value == nullptr) return;
    CurveLayout before, after;
    const bool described = DescribeCurve(node, before);
    const std::vector<Match> matches = MatchPoints(ParsePoints(value->text), points);
    value->text = FormatPoints(points);
    ParamValue* heights = FindValue(node, "heights");
    if (!described || heights == nullptr || heights->text.empty() || !DescribeCurve(node, after)) return;
    heights->text = MoveKeys(heights->text, before, after, matches);
}

void MoveCurvePoint(Node& node, int index, const Point2& point) {
    const ParamValue* value = FindValue(node, "points");
    if (value == nullptr) return;
    std::vector<Point2> points = ParsePoints(value->text);
    if (index < 0 || index >= static_cast<int>(points.size())) return;
    points[static_cast<size_t>(index)] = point;
    SetCurvePoints(node, points);
}

int InsertCurvePoint(Node& node, float t, const Point2& point) {
    CurveLayout layout;
    if (!DescribeCurve(node, layout) || layout.line.empty()) return -1;
    std::vector<Point2> points = ParsePoints(FindValue(node, "points")->text);
    const size_t count = layout.handles.size();
    for (size_t i = 0; i + (layout.closed ? 0 : 1) < count; ++i) {
        float fraction = 0.0f;
        if (!Locate(layout, i, (i + 1) % count, t, fraction)) continue;
        points.insert(points.begin() + static_cast<std::ptrdiff_t>(i) + 1, point);
        SetCurvePoints(node, points);
        return static_cast<int>(i) + 1;
    }
    return -1;
}

bool RemoveCurvePoint(Node& node, int index) {
    CurveLayout layout;
    if (!DescribeCurve(node, layout)) return false;
    std::vector<Point2> points = ParsePoints(FindValue(node, "points")->text);
    if (index < 0 || index >= static_cast<int>(points.size()) || points.size() <= (layout.closed ? 3u : 2u)) return false;
    points.erase(points.begin() + index);
    SetCurvePoints(node, points);
    return true;
}

void SetCurveHeight(Node& node, int index, float height) {
    CurveLayout layout;
    if (!DescribeCurve(node, layout) || !layout.lifts || layout.line.empty()) return;
    if (index < 0 || index >= static_cast<int>(layout.handles.size())) return;
    if (std::abs(layout.handles[static_cast<size_t>(index)].height - height) < 1e-4f) return;
    ParamValue* value = FindValue(node, "heights");
    std::vector<Point2> keys = ReadKeys(value->text, layout.closed);
    // すべての点に今の高さを書いてから、1 点だけを変える。
    for (const CurveHandle& handle : layout.handles) {
        if (FindKey(keys, handle.t, layout.closed) < 0) keys.push_back(Point2{handle.t, std::round(handle.height * 1000.0f) / 1000.0f});
    }
    keys[static_cast<size_t>(FindKey(keys, layout.handles[static_cast<size_t>(index)].t, layout.closed))].z = height;
    value->text = WriteKeys(std::move(keys));
}

}  // namespace tg::building
