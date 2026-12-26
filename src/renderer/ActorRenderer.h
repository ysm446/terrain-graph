#pragma once

#include "renderer/Atmosphere.h"
#include "renderer/Mesh.h"
#include "renderer/SceneLamps.h"
#include "renderer/ShadowCascades.h"
#include "rhi/Device.h"
#include "rhi/PipelineCache.h"

#include <DirectXMath.h>

#include <cstdint>
#include <span>

namespace tg::renderer {

class Environment;

// 動く物の材質。色はリニア RGB、emission は輝度（cd/m²）。
struct ActorMaterial {
    float color[3]{};
    float metallic = 0.0f;
    float emission[3]{};
    float roughness = 0.5f;
};

// 1 回の描画（本描画か影）で共通の値。GeneratedMeshFrame と同じ中身。
struct ActorFrame {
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
    SceneLamps lamps;
};

// シーンの外の動く物（歩行モードの人形、運転モードの車）の GPU 側。剛体のパーツを 1 つのメッシュにまとめ、
// パーツごとの行列と材質を定数で渡して 1 回で描く（Actor.hlsl）。描くのは配置モデルや道路と同じ所（影の段と本描画）。
class ActorRenderer {
public:
    // Actor.hlsl の kMaxActorParts・kMaxActorMaterials と同じ。
    static constexpr size_t kMaxParts = 16, kMaxMaterials = 16;

    // メッシュを上げる。**フレームの外で呼ぶこと**（Mesh::Create は ExecuteImmediate）。
    // 頂点の uv.x がパーツの番号、uv.y が材質の番号（間の値は、前後の材質を混ぜる）。
    bool Create(rhi::Device& device, const MeshData& mesh, const wchar_t* debugName);
    void Destroy(rhi::Device& device);
    bool IsValid() const { return m_mesh.IsValid(); }

    // parts はパーツのローカル → ワールド（回転と平行移動だけ）。発行した描画の回数を返す。
    // opacity が 1 未満なら半透明に重ねる（窓ガラス。深度は書かず、斜めから見るほど濃くなる。影の段には使わない）。
    uint32_t Draw(rhi::Device& device, rhi::PipelineCache& pipelineCache, ID3D12GraphicsCommandList* commandList,
                  const ActorFrame& frame, std::span<const DirectX::XMFLOAT4X4> parts,
                  std::span<const ActorMaterial> materials, float opacity = 1.0f) const;

private:
    Mesh m_mesh;
};

}  // namespace tg::renderer
