#include "vehicle/VehicleModel.h"

#include "building/Evaluator.h"
#include "building/GraphJson.h"
#include "vehicle/Boarding.h"

#include <algorithm>
#include <iterator>

using namespace DirectX;

namespace tg::vehicle {
namespace {

constexpr const char* kPartNames[] = {"body", "door_right", "door_left", "interior", "steering", "wheel"};
static_assert(std::size(kPartNames) == kModelPartCount);
// Slot と同じ並び。Gauge は、内側の部品にある赤い所（計器の針）。尾灯と一緒に光らせないように分ける。
constexpr const char* kSlotNames[] = {"paint", "trim", "chrome", "lamp_head", "lamp_tail", "plate", "interior", "interior_light", "tire", "rim", "hub", "", "glass"};
static_assert(std::size(kSlotNames) == kSlotCount);

}  // namespace

bool LoadModel(const std::filesystem::path& directory, const CarShape& shape, ModelParts& out, std::string& error) {
    for (size_t i = 0; i < kModelPartCount; ++i) {
        std::filesystem::path path = directory / (std::string(shape.model) + "_" + kPartNames[i]);
        path += building::kGraphFileExtension;
        building::Graph graph;
        if (!building::LoadGraph(path, graph, error)) return false;
        out[i] = building::Evaluate(graph);
    }
    return true;
}

bool BuildRenderMeshes(const ModelParts& parts, RenderMeshes& out, std::string& error) {
    out = {};
    const auto add = [&](ModelPart part, uint32_t moving) {
        const building::BuildingMesh& source = parts[static_cast<size_t>(part)];
        for (const building::SubMesh& sub : source.subMeshes) {
            const auto name = std::find(std::begin(kSlotNames), std::end(kSlotNames), sub.material);
            if (sub.material.empty() || name == std::end(kSlotNames)) {
                error = "unknown vehicle material: " + sub.material;
                return false;
            }
            auto slot = static_cast<Slot>(name - std::begin(kSlotNames));
            if (slot == Slot::LampTail && part == ModelPart::Interior) slot = Slot::Gauge;
            renderer::MeshData& mesh = slot == Slot::Glass ? out.glass : out.solid;
            // 頂点は材質どうしで共有しうるので、範囲ごとに写す。
            constexpr uint32_t kNone = UINT32_MAX;
            std::vector<uint32_t> remap(source.vertices.size(), kNone);
            for (uint32_t i = 0; i < sub.indexCount; ++i) {
                const uint32_t index = source.indices[sub.indexOffset + i];
                if (remap[index] == kNone) {
                    remap[index] = static_cast<uint32_t>(mesh.vertices.size());
                    renderer::MeshVertex vertex = source.vertices[index];
                    vertex.uv = {static_cast<float>(moving), static_cast<float>(slot)};
                    mesh.vertices.push_back(vertex);
                }
                mesh.indices.push_back(remap[index]);
            }
        }
        return true;
    };
    if (!add(ModelPart::Body, kBodyPart) || !add(ModelPart::Interior, kBodyPart)) return false;
    if (!add(ModelPart::RightDoor, kRightDoorPart) || !add(ModelPart::LeftDoor, kLeftDoorPart)) return false;
    if (!add(ModelPart::Steering, kSteeringPart)) return false;
    for (uint32_t wheel = 0; wheel < 4; ++wheel) {
        if (!add(ModelPart::Wheel, kFirstWheelPart + wheel)) return false;
    }
    return true;
}

std::array<XMFLOAT4X4, kMovingPartCount> PartMatrices(const CarShape& shape, const VehiclePose& pose, float steeringAngle, float rightDoor, float leftDoor) {
    std::array<XMFLOAT4X4, kMovingPartCount> out;
    out[kBodyPart] = pose.body;
    XMStoreFloat4x4(&out[kSteeringPart], XMMatrixMultiply(SteeringTransform(shape, steeringAngle), XMLoadFloat4x4(&pose.body)));
    XMStoreFloat4x4(&out[kRightDoorPart], XMMatrixMultiply(DoorTransform(shape, false, rightDoor), XMLoadFloat4x4(&pose.body)));
    XMStoreFloat4x4(&out[kLeftDoorPart], XMMatrixMultiply(DoorTransform(shape, true, leftDoor), XMLoadFloat4x4(&pose.body)));
    std::copy(pose.wheels.begin(), pose.wheels.end(), out.begin() + kFirstWheelPart);
    return out;
}

}  // namespace tg::vehicle
