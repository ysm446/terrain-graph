#pragma once

#include "renderer/Atmosphere.h"
#include "renderer/Mesh.h"
#include "renderer/ShadowCascades.h"
#include "rhi/Device.h"
#include "rhi/PipelineCache.h"

#include <DirectXMath.h>

#include <cstdint>
#include <span>

namespace tg::renderer {

class Environment;

// 1 回の描画（本描画か影）で共通の値。GeneratedMeshFrame と同じ中身。
struct CharacterFrame {
    float bodyColor[3]{}, jointColor[3]{};
    float roughness = 0.0f;
    DirectX::XMFLOAT4X4 viewProjection;
    DirectX::XMFLOAT3 cameraPosition{};
    bool shadow = false;
    const Environment* environment = nullptr;
    float iblIntensity = 1.0f;
    DirectX::XMFLOAT3 lightDirection{0, 1, 0};
    DirectX::XMFLOAT3 lightColor{1, 1, 1};
    float lightIlluminance = 0.0f;
    SceneShadowData shadows;
    AtmosphereSettings atmosphere;
    uint32_t cloudNoiseIndex = 0, atmosphericMode = 0;
    Atmosphere::AmbientBlend ambient;
};

// 歩行モードの人形の GPU 側。剛体のパーツを 1 つのメッシュにまとめ、パーツごとの行列を定数で渡して
// 1 回で描く（Character.hlsl）。描くのは配置モデルや道路と同じ所（影の段と本描画）。
class CharacterRenderer {
public:
    // Character.hlsl の kMaxCharacterParts と同じ。
    static constexpr size_t kMaxParts = 16;

    // メッシュを上げる。**フレームの外で呼ぶこと**（Mesh::Create は ExecuteImmediate）。
    // 頂点の uv.x がパーツの番号、uv.y が色の区別（0 = 体、1 = 関節）。
    bool Create(rhi::Device& device, const MeshData& mesh);
    void Destroy(rhi::Device& device);
    bool IsValid() const { return m_mesh.IsValid(); }

    // parts はパーツのローカル → ワールド（回転と平行移動だけ）。発行した描画の回数を返す。
    uint32_t Draw(rhi::Device& device, rhi::PipelineCache& pipelineCache, ID3D12GraphicsCommandList* commandList,
                  const CharacterFrame& frame, std::span<const DirectX::XMFLOAT4X4> parts) const;

private:
    Mesh m_mesh;
};

}  // namespace tg::renderer
