#include "renderer/ActorRenderer.h"

#include "compositor/MaterialLayer.h"
#include "renderer/Environment.h"

#include <pix3.h>

#include <algorithm>
#include <cstring>

namespace tg::renderer {
namespace {

// Actor.hlsl と同じ並び。
struct ActorConstants {
    DirectX::XMFLOAT4X4 viewProjection;  // 転置済み
    float cameraPosition[3];
    float iblIntensity;
    float lightDirection[3];
    float lightIlluminance;
    float lightColor[3];
    uint32_t partCount;
    uint32_t irradianceIndex, prefilteredIndex, brdfLutIndex, prefilteredMipCount;
    float ambientLow, ambientHigh, ambientOcclusion;
    uint32_t clearIrradianceIndex;
    uint32_t cloudNoiseIndex, atmosphericMode;
    float opacity;
    float padding0;
    DirectX::XMFLOAT4X4 parts[ActorRenderer::kMaxParts];  // 転置済み
    ActorMaterial materials[ActorRenderer::kMaxMaterials];
    SceneShadowData shadows;
    AtmosphereSettings atmosphere;
    SceneLamps lamps;
};
static_assert(sizeof(ActorConstants) == 64 + 16 * 6 + 64 * ActorRenderer::kMaxParts + 32 * ActorRenderer::kMaxMaterials + 384 + 352 + 64);

}  // namespace

bool ActorRenderer::Create(rhi::Device& device, const MeshData& mesh, const wchar_t* debugName) {
    m_mesh.Release(device);
    if (mesh.indices.empty()) return false;
    return m_mesh.Create(device, mesh, debugName);
}

void ActorRenderer::Destroy(rhi::Device& device) {
    m_mesh.Release(device);
}

uint32_t ActorRenderer::Draw(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                                 ID3D12GraphicsCommandList* commandList, const ActorFrame& frame,
                                 std::span<const DirectX::XMFLOAT4X4> parts,
                             std::span<const ActorMaterial> materials, float opacity) const {
    if (!m_mesh.IsValid() || parts.empty()) return 0;
    // 影は深度だけ（PS なし）。本描画はシーンの HDR へ。回転体の巻き順を揃える約束を作らないよう、
    // 裏面を落とさない（生成メッシュと同じ）。
    rhi::GraphicsPipelineDesc desc;
    desc.shaderPath = L"Actor.hlsl";
    desc.vertexEntry = L"VsMain";
    desc.pixelEntry = frame.shadow ? L"" : L"PsMain";
    desc.layout = rhi::VertexLayout::MeshStandard;
    desc.rtvFormat = frame.shadow ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R16G16B16A16_FLOAT;
    desc.dsvFormat = DXGI_FORMAT_D32_FLOAT;
    desc.cullMode = D3D12_CULL_MODE_NONE;
    if (opacity < 1.0f) {
        desc.alphaBlend = true;
        desc.depthWrite = false;
    }
    ID3D12PipelineState* pipeline = pipelineCache.GetGraphics(desc);
    if (pipeline == nullptr) return 0;

    const auto cb = device.Upload().Allocate(sizeof(ActorConstants), 256);
    if (!cb.IsValid()) return 0;

    ActorConstants constants = {};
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
    std::copy_n(materials.begin(), std::min(materials.size(), kMaxMaterials), constants.materials);
    constants.opacity = opacity;
    constants.ambientLow = frame.ambient.low;
    constants.ambientHigh = frame.ambient.high;
    constants.ambientOcclusion = frame.ambient.occlusion;
    constants.clearIrradianceIndex = frame.ambient.clearIrradianceIndex;
    constants.cloudNoiseIndex = frame.cloudNoiseIndex;
    constants.atmosphericMode = frame.atmosphericMode;
    constants.shadows = frame.shadows;
    constants.atmosphere = frame.atmosphere;
    constants.lamps = frame.lamps;
    const size_t partCount = std::min(parts.size(), kMaxParts);
    constants.partCount = static_cast<uint32_t>(partCount);
    for (size_t i = 0; i < partCount; ++i) {
        DirectX::XMStoreFloat4x4(&constants.parts[i], DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(&parts[i])));
    }
    std::memcpy(cb.cpu, &constants, sizeof(constants));

    PIXBeginEvent(commandList, PIX_COLOR(200, 180, 120), frame.shadow ? "ActorShadow" : "Actor");
    commandList->SetGraphicsRootSignature(pipelineCache.GlobalRootSignature());
    commandList->SetPipelineState(pipeline);
    commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    commandList->SetGraphicsRootConstantBufferView(1, cb.gpuAddress);
    m_mesh.Draw(commandList);
    PIXEndEvent(commandList);
    return 1;
}

}  // namespace tg::renderer
