#pragma once

#include "character/Mannequin.h"
#include "vehicle/CarShape.h"

#include <DirectXMath.h>

// 人形が運転席に座った姿勢。UI にも D3D12 にも依存しない。
// 座標は車の座標（原点が前後の車軸の真ん中の地面、+Z が前、右が -X）。人形の座標系が車の座標と同じとして返す。
// city-graph の Boarding（乗り降りの動き）から、座った姿勢だけを写したもの。
namespace tg::vehicle {

// ハンドルの行列（ハンドルの形 → 車の座標）。wheelAngle は回った量（ラジアン。右が正）。
DirectX::XMMATRIX SteeringTransform(const CarShape& shape, float wheelAngle);
// 座って、ハンドルを両手で握った姿勢。
character::Pose DrivingPose(const CarShape& shape, float wheelAngle);

}  // namespace tg::vehicle
