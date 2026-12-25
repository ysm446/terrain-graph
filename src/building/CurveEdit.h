#pragma once

#include "building/Evaluator.h"

#include <vector>

// 曲線のノードの点を、図やプレビューの上で直すための計算。
// 対象は、点の並び（points）で線を描くノード: curve.draw / lot.curve / lot.polygon。
namespace tg::building {

// 線が通る点。並びは points と同じ。
struct CurveHandle {
    Vec3 position;        // 建物の座標
    float t = 0.0f;       // 線の上の位置（描いた面での長さの割合、0〜1）
    float height = 0.0f;  // うねりで面から離れた距離
};

struct CurveLayout {
    Vec3 axisU, axisV;  // points の 1 つめと 2 つめの値の向き
    Vec3 normal;        // 描く面から離れる向き
    bool closed = false;
    bool reversed = false;  // 向きを揃えるために、点の並びと逆に進む線になった
    bool lifts = false;     // うねり（heights）で面から離せるか
    std::vector<CurveHandle> handles;
    std::vector<Vec3> line;    // できあがる線。点が足りなければ空
    std::vector<float> along;  // line の頂点の t。閉じた線では、最後に 1 が付く
};

// 対象のノードでなければ false。
bool DescribeCurve(const Node& node, CurveLayout& layout);

// 点の並びを替える。うねりは、間の点と一緒に動く（1 点の移動・追加・削除のとき）。
void SetCurvePoints(Node& node, const std::vector<Point2>& points);
void MoveCurvePoint(Node& node, int index, const Point2& point);
// 線の t の所に点を足して、その番号を返す。足せなければ -1。
int InsertCurvePoint(Node& node, float t, const Point2& point);
// 線でいられる数（閉じた線は 3、開いた線は 2）より減らすときは、何もせず false。
bool RemoveCurvePoint(Node& node, int index);
// 1 点だけを、描いた面から height まで離す。ほかの点の高さは変えない。
void SetCurveHeight(Node& node, int index, float height);

}  // namespace tg::building
