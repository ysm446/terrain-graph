#include "renderer/CharacterRenderer.h"

#include "compositor/MaterialLayer.h"
#include "renderer/Environment.h"

#include <pix3.h>

#include <algorithm>
#include <cstring>

namespace tg::renderer {
namespace {

// Character.hlsl と同じ並び。
struct CharacterConstants {
    DirectX::XMFLOAT4X4 viewProjection;  // 転置済み
    float cameraPosition[3];
    float iblIntensity;
    float lightDirection[3];
    float lightIlluminance;
    float lightColor[3];
    uint32_t partCount;
    uint32_t irradianceIndex, prefilteredIndex, brdfLutIndex, prefilteredMipCount;
    float bodyColor[3];
    float roughness;
    float jointColor[3];
    float padding0;
    float ambientLow, ambientHigh, ambientOcclusion;
    uint32_t clearIrradianceIndex;
    uint32_t cloudNoiseIndex, atmosphericMode;
    float padding1[2];
    DirectX::XMFLOAT4X4 parts[CharacterRenderer::kMaxParts];  // 転置済み
    SceneShadowData shadows;
    AtmosphereSettings atmosphere;
};
static_assert(sizeof(CharacterConstants) == 64 + 16 * 8 + 64 * CharacterRenderer::kMaxParts + 384 + 352);

// 人形の色（リニア）。UE のマネキンに倣った、明るい灰色の体と暗い関節。地形の上で見失わず、
// 露出の基準（18 % グレー）より少し明るい。
constexpr float kBodyColor[3] = {0.55f, 0.56f, 0.58f};
constexpr float kJointColor[3] = {0.06f, 0.06f, 0.07f};
constexpr float kRoughness = 0.55f;

}  // namespace

bool CharacterRenderer::Create(rhi::Device& device, const MeshData& mesh) {
    m_mesh.Release(device);
    if (mesh.indices.empty()) return false;
    return m_mesh.Create(device, mesh, L"CharacterMesh");
}

void CharacterRenderer::Destroy(rhi::Device& device) {
    m_mesh.Release(device);
}

uint32_t CharacterRenderer::Draw(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                                 ID3D12GraphicsCommandList* commandList, const CharacterFrame& frame,
                                 std::span<const DirectX::XMFLOAT4X4> parts) const {
    if (!m_mesh.IsValid() || parts.empty()) return 0;
    // 影は深度だけ（PS なし）。本描画はシーンの HDR へ。回転体の巻き順を揃える約束を作らないよう、
    // 裏面を落とさない（生成メッシュと同じ）。
    rhi::GraphicsPipelineDesc desc;
    desc.shaderPath = L"Character.hlsl";
    desc.vertexEntry = L"VsMain";
    desc.pixelEntry = frame.shadow ? L"" : L"PsMain";
    desc.layout = rhi::VertexLayout::MeshStandard;
    desc.rtvFormat = frame.shadow ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.dsvFormat = DXGI_FORMAT_D32_FLOAT;
    desc.cullMode = D3D12_CULL_MODE_NONE;
    ID3D12PipelineState* pipeline = pipelineCache.GetGraphics(desc);
    if (pipeline == nullptr) return 0;

    const auto cb = device.Upload().Allocate(sizeof(CharacterConstants), 256);
    if (!cb.IsValid()) return 0;

    CharacterConstants constants = {};
    DirectX::XMStoreFloat4x4(&constants.viewProjection,
                             DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(&frame.viewProjection)));
    std::memcpy(constants.cameraPosition, &frame.cameraPosition, sizeof(constants.cameraPosition));
    std::memcpy(constants.lightDirection, &frame.lightDirection, sizeof(constants.lightDirection));
    std::memcpy(constants.lightColor, &frame.lightColor, sizeof(constants.lightColor));
    constants.lightIlluminance = frame.lightIlluminance;
    const bool hasEnvironment = frame.environment != nullptr && frame.environment->IsReady();
    constants.iblIntensity = hasEnvironment ? frame.iblIntensity : 0.0f;
    constants.irradianceIndex = hasEnvironment ? frame.environment->IrradianceSrvIndex() : compositor::kInvalidTextureIndex;
    constants.prefilteredIndex = hasEnvironment ? frame.environment->PrefilteredSrvIndex() : compositor::kInvalidTextureIndex;
    constants.brdfLutIndex = hasEnvironment ? frame.environment->BrdfLutSrvIndex() : compositor::kInvalidTextureIndex;
    constants.prefilteredMipCount = hasEnvironment ? frame.environment->PrefilteredMipCount() : 1;
    std::memcpy(constants.bodyColor, kBodyColor, sizeof(constants.bodyColor));
    std::memcpy(constants.jointColor, kJointColor, sizeof(constants.jointColor));
    constants.roughness = kRoughness;
    constants.ambientLow = frame.ambient.low;
    constants.ambientHigh = frame.ambient.high;
    constants.ambientOcclusion = frame.ambient.occlusion;
    constants.clearIrradianceIndex = frame.ambient.clearIrradianceIndex;
    constants.cloudNoiseIndex = frame.cloudNoiseIndex;
    constants.atmosphericMode = frame.atmosphericMode;
    constants.shadows = frame.shadows;
    constants.atmosphere = frame.atmosphere;
    const size_t partCount = std::min(parts.size(), kMaxParts);
    constants.partCount = static_cast<uint32_t>(partCount);
    for (size_t i = 0; i < partCount; ++i) {
        DirectX::XMStoreFloat4x4(&constants.parts[i], DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(&parts[i])));
    }
    std::memcpy(cb.cpu, &constants, sizeof(constants));

    PIXBeginEvent(commandList, PIX_COLOR(200, 180, 120), frame.shadow ? "CharacterShadow" : "Character");
    commandList->SetGraphicsRootSignature(pipelineCache.GlobalRootSignature());
    commandList->SetPipelineState(pipeline);
    commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    commandList->SetGraphicsRootConstantBufferView(1, cb.gpuAddress);
    m_mesh.Draw(commandList);
    PIXEndEvent(commandList);
    return 1;
}

}  // namespace tg::renderer
