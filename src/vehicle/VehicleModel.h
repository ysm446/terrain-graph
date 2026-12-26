#pragma once

#include "building/BuildingMesh.h"
#include "renderer/MeshData.h"
#include "vehicle/CarShape.h"
#include "vehicle/Vehicle.h"

#include <DirectXMath.h>

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>

// 車の形。assets/vehicles の建物グラフを部品ごとに評価し、1 回で描けるメッシュにまとめる。UI にも D3D12 にも依存しない。
namespace tg::vehicle {

// グラフの部品（ファイル名は <形>_body.tgbuilding など）。車輪とハンドルは自分の中心、ほかは車の座標。
enum class ModelPart { Body, RightDoor, LeftDoor, Interior, Steering, Wheel, Count };
inline constexpr size_t kModelPartCount = static_cast<size_t>(ModelPart::Count);
using ModelParts = std::array<building::BuildingMesh, kModelPartCount>;

// 動く部品（描くときの行列の番号）。内側は車体と一緒に動く。車輪は VehiclePose::wheels の並び。
inline constexpr uint32_t kBodyPart = 0, kSteeringPart = 1, kFirstWheelPart = 2, kRightDoorPart = 6, kLeftDoorPart = 7, kMovingPartCount = 8;

// 材質（グラフのスロット名）。頂点にはこの並びの番号を入れる。
enum class Slot : uint32_t { Paint, Trim, Chrome, LampHead, LampTail, Plate, Interior, InteriorLight, Tire, Rim, Hub, Gauge, Glass, Count };
inline constexpr size_t kSlotCount = static_cast<size_t>(Slot::Count);

// 描くメッシュ。頂点は部品の座標で、uv.x に動く部品の番号、uv.y に材質の番号を入れる（Actor.hlsl）。
struct RenderMeshes {
    renderer::MeshData solid;
    renderer::MeshData glass;  // 半透明に描く窓
};

bool LoadModel(const std::filesystem::path& directory, const CarShape& shape, ModelParts& out, std::string& error);
// 知らない名前の材質があれば error に入れて偽。
bool BuildRenderMeshes(const ModelParts& parts, RenderMeshes& out, std::string& error);
// 動く部品の行列（部品 → ワールド）。steeringAngle はハンドルの回った量（ラジアン。右が正）、rightDoor と leftDoor は開いた角度。
std::array<DirectX::XMFLOAT4X4, kMovingPartCount> PartMatrices(const CarShape& shape, const VehiclePose& pose, float steeringAngle,
                                                              float rightDoor = 0.0f, float leftDoor = 0.0f);

}  // namespace tg::vehicle
