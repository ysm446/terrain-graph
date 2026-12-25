#pragma once

#include "building/Evaluator.h"

#include <string>
#include <vector>

// 曲線と曲面のノード（curve.* / surface.*）。曲線を描き、曲線の間に面を張り、面をパネルや線に分ける。
// 曲線と曲面は、ほかの形状と同じピンを流れる（Shape::curve / Shape::sheet）。
namespace tg::building {

// ノードの定義を足す（Graph.cpp から呼ぶ）。
void AppendSurfaceNodeDefs(std::vector<NodeDef>& defs);

// curve.* と surface.* の評価。それ以外のノードなら何もせず false。
bool EvaluateSurfaceNode(const Node& node, const std::vector<ShapeSet>& inputs, const EvaluateOptions& options,
                         std::vector<ShapeSet>& outputs);

// 曲線に沿って、同じ大きさの面を等間隔に並べる（shape.along の入力が曲線のとき）。
void PlaceAlongCurve(const Node& node, const Shape& shape, ShapeSet& out);

// 曲面の三角形を足す。mesh の範囲も広げる。
void AppendSheet(BuildingMesh& mesh, const Shape& shape, bool withBakeUvs);

}  // namespace tg::building
