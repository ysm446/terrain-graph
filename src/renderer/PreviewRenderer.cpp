#include "rhi/TextureReadback.h"
#include "../../shaders/AtmosphereIntegration.hlsli"
#include "renderer/PreviewRenderer.h"

#include "core/Log.h"
#include "ui/Localization.h"

#include <pix3.h>

#include <cmath>
#include <cstring>

using namespace DirectX;

namespace tg::renderer {
namespace {

constexpr DXGI_FORMAT kSceneColorFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;
constexpr DXGI_FORMAT kDepthFormat = DXGI_FORMAT_D32_FLOAT;
constexpr DXGI_FORMAT kOutputFormat = DXGI_FORMAT_R8G8B8A8_UNORM;

// ガイド線の端点の最大数。シェーダの TG_OVERLAY_MAX_VERTICES と一致させること。
constexpr uint32_t kOverlayLineMaxVertices = 128;

// GPU 側の OverlayLineConstants と一致させること。
struct OverlayLineConstants {
    DirectX::XMFLOAT4X4 viewProjection;
    float color[4];
    // xyz: ワールド座標、w: 端点ごとの不透明度。
    DirectX::XMFLOAT4 positions[kOverlayLineMaxVertices];
};
// マテリアル UV バッファ。UV はタイル 1 枚ぶんに畳んであるため半精度で足りる
// （1.0 付近でも刻みは 2^-11 で、2K のペイントマスクの 1 テクセルに収まる）。
constexpr DXGI_FORMAT kMaterialUvFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

// シャドウマップの解像度。プレビューの被写体 1 個ぶんなのでこれで足りる。
// 影のテクスチャの一辺として選べる値（UI の「影の解像度」）。
constexpr uint32_t kShadowResolutions[] = {2048, 4096};
uint32_t ValidShadowResolution(int value) {
    for (const uint32_t candidate : kShadowResolutions)
        if (value == int(candidate)) return candidate;
    return kShadowResolutions[0];
}

// 背景をぼかすときに引くプリフィルタ済みキューブのミップ。小数で指定する。
//
// **ミップ m はラフネス m / (段数 - 1) に対応する**（プリフィルタは 6 段）。
// 1.6 でおよそラフネス 0.32。空と地面の分かれ目や光の向きは残るが、
// 木立や建物の形は溶けて目に留まらなくなる、という強さ。
// 素材を見比べるときに背景が目移りの原因にならないことを優先している。
constexpr float kSkyboxBlurMip = 1.6f;
constexpr DXGI_FORMAT kShadowDsvFormat = DXGI_FORMAT_D32_FLOAT;
// 平面の一辺は PreviewRenderer::kPlaneMeshSize（ヘッダ。オーバーレイも参照する）。
// 実際の大きさはモデル行列の拡大で決まる。

// 影を落とす範囲。**被写体を包む球の半径に対する倍率**で持つ。
// 素材の 2m 角と地形の 2km 角では 1000 倍違うので、m の固定値では片方でしか使えない
// （地形では 4.4m 角の平行投影から完全にはみ出して影が消える）。
// 係数は、従来の固定値（半径 1.41 のときに 2.2m / 6.0m）と一致するよう選んである。
// **基準より小さい被写体では従来の固定値のまま**にする（下限で止める）。
// 狭めると影の解像度は上がるが、既存のプロジェクトの見え方が変わってしまう。
constexpr float kShadowRadiusMin = 2.2f;
constexpr float kShadowDistanceMin = 6.0f;
constexpr float kShadowRadiusRatio = 2.2f / 1.41421356f;
constexpr float kShadowDistanceRatio = 6.0f / 1.41421356f;
// 自己遮蔽（シャドウアクネ）を避けるための下駄。傾きに応じてシェーダ側で増やす。
constexpr float kShadowBias = 0.0018f;
// シェーダの「影を落とさない」印。
constexpr uint32_t kNoShadowIndex = 0xFFFFFFFFu;

// 深度とSRVで共有する影テクスチャ。
bool CreateShadowTexture(rhi::Device& device, rhi::GpuTexture& texture, const wchar_t* name, uint32_t resolution) {
    rhi::TextureDesc shadowDesc;
    shadowDesc.width = resolution;
    shadowDesc.height = resolution;
    shadowDesc.format = DXGI_FORMAT_R32_TYPELESS;
    shadowDesc.dsvFormat = kShadowDsvFormat;
    shadowDesc.srvFormat = DXGI_FORMAT_R32_FLOAT;
    shadowDesc.allowDepthStencil = true;
    shadowDesc.createSrv = true;
    shadowDesc.clearDepth = 1.0f;
    shadowDesc.initialState = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    shadowDesc.debugName = name;
    return device.Allocator().CreateTexture2D(shadowDesc, texture);
}

// GPU 側の MeshConstants と一致させること。
struct MeshConstants {
    XMFLOAT4X4 viewProjection;
    // 法線をカメラ空間で見るためのビュー行列。**HLSL 側と同じ並びにすること。**
    XMFLOAT4X4 view;
    XMFLOAT4X4 model;
    XMFLOAT4X4 normalMatrix;

    XMFLOAT3 cameraPosition;
    float waterTime;

    XMFLOAT3 lightDirection;
    float lightIlluminance;

    XMFLOAT3 lightColor;
    float waveStrength;

    XMFLOAT3 baseColor;
    float roughness;

    float metallic;
    float iblIntensity;
    uint32_t prefilteredMipCount;
    float waveScale;

    uint32_t irradianceIndex;
    uint32_t prefilteredIndex;
    uint32_t brdfLutIndex;
    uint32_t useMaterialTextures;

    uint32_t materialBaseColorIndex;
    uint32_t materialNormalIndex;
    uint32_t materialSurfaceIndex;
    uint32_t materialHeightIndex;

    uint32_t debugView;
    float displacementScale;
    // 環境光を雲あり / 雲なしで混ぜる高さの範囲（m）。**HLSL 側と同じ並びにすること。**
    float ambientLow;
    float ambientHigh;

    XMFLOAT4X4 lightViewProjection;

    uint32_t shadowIndex;  // 影を落とさないときは kNoShadowIndex
    float shadowTexelSize;
    float shadowBias;
    float waveSpeed;

    XMFLOAT4X4 cascadeViewProjections[kShadowCascadeCount];
    uint32_t cascadeShadowIndices[kShadowCascadeCount];
    float cascadeSplits[kShadowCascadeCount];
    float cascadeBiases[kShadowCascadeCount];
    float cascadeBlend;
    float cascadeNear;
    uint32_t shadowCascadeCount;
    float cascadePadding;

    XMFLOAT4X4 tessellationViewProjection;
    float viewportSize[2];
    float tessellationMaxFactor;
    float pad6;

    // マスクのプレビューで飽和した所へ斜線を引く。**HLSL 側と同じ並びにすること。**
    uint32_t maskPreviewHatch;
    float maskPreviewLow;
    float maskPreviewHigh;
    float waveDirection;
    AtmosphereSettings atmosphere;
    uint32_t cloudNoiseIndex;
    uint32_t atmosphericMode;
    uint32_t clearIrradianceIndex;
    float ambientOcclusion;

    uint32_t materialWaterIndex;  // 水の場（水際からの距離、水深）の SRV
    float shoreFoam;
    float shoreRunup;
    float shoreSpacing;

    float shoreWidth;
    float riverFoam;
    float waveFacetSize;
    float waveDirectional;

    uint32_t materialFlowIndex;  // 流れの場（速度、川の水面の被覆、早瀬）の SRV
    float riverWaveStrength;
    float riverWaveScale;
    float riverSpeed;

    // 近景マテリアル。Surface ごとの重み（R32_UINT）の SRV、合成結果へ入れ替わる距離の帯（m）、地形の一辺（m）。
    // nearFadeEnd が 0 なら近景なし（地形以外の描画は 0 のまま）。
    uint32_t materialLayersIndex;
    float nearFadeStart;
    float nearFadeEnd;
    float terrainSizeMeters;
    // 中景の段の倍率（1 なら中景なし）。HLSL 側と同じく 16 バイトの行に収める。
    float nearStageRatio;
    float uniformAmbient[3];  // 一様な環境光。どれかが正なら環境マップの代わりに使う
    // Surface の ID ごと: ベースカラーの SRV、法線の SRV、近景の 1 周の長さ（m。float のビット）、フラグ。
    uint32_t nearLayers[compositor::kNearLayerCount][4];
    SceneLamps lamps;
};

// GPU 側の SkyboxConstants と一致させること。
struct SkyboxConstants {
    XMFLOAT4X4 inverseViewProjection;

    XMFLOAT3 cameraPosition;
    float intensity;

    uint32_t environmentIndex;
    float mipLevel;
    float pad0[2];
};

// GPU 側の DofConstants と一致させること。
struct DofConstants {
    uint32_t sourceIndex;
    uint32_t depthIndex;
    uint32_t outputIndex;
    uint32_t width;

    uint32_t height;
    float focalLengthMm;
    float fStop;
    float focusDistance;

    float nearZ;
    float farZ;
    float maxBlurPixels;
    float apertureRotation;

    float apertureBlades;
    float blurScale;
    // シーンの距離に掛ける縮尺（1 / ミニチュアの縮尺）。1 で実物大。
    float sceneScale;
    float pad0;
};

// メッシュ 1 回ぶんの描画を数える。
void CountMeshDraw(RenderStats& stats, const Mesh& mesh, bool asPatches) {
    if (!mesh.IsValid()) {
        return;
    }
    ++stats.drawCalls;
    stats.vertices += mesh.IndexCount();
    if (asPatches) {
        // 3 制御点のパッチとして投入する。実際の三角形はドメインシェーダが決める。
        stats.patches += mesh.IndexCount() / 3;
    } else {
        stats.triangles += mesh.IndexCount() / 3;
    }
}

// 絞りの形から羽根の数へ。0 なら円。
float ApertureBladeCount(ApertureShape shape) {
    switch (shape) {
        case ApertureShape::Triangle: return 3.0f;
        case ApertureShape::Hexagon: return 6.0f;
        case ApertureShape::Octagon: return 8.0f;
        default: return 0.0f;
    }
}

struct TonemapConstants {
    uint32_t sourceIndex;
    uint32_t outputIndex;
    uint32_t width;
    uint32_t height;
    float exposure;
    uint32_t tonemapMode;
    // 0 以外なら、メッシュ側が書いた値をそのまま出す（チャンネルを覗く表示）。
    uint32_t passthrough;
};

// 陰影を付けて描く表示か。**クレイもこちら側**（テクスチャを貼らないだけで
// 陰影は本物なので、背景・被写界深度・露出・トーンマップはシェーディングと同じ）。
// チャンネルを覗く表示だけが、値をそのまま画面へ出す。
bool IsShadedView(DebugView view) {
    return view == DebugView::Shaded || view == DebugView::Clay || view == DebugView::Lod;
}

}  // namespace

float ExposureSettings::Ev100() const {
    if (automatic) {
        return std::clamp(autoEv100 + compensation, std::min(minEv100, maxEv100), std::max(minEv100, maxEv100));
    }
    if (useManualEv) {
        return manualEv100;
    }
    const float safeAperture = (aperture > 0.0f) ? aperture : 1.0f;
    const float safeShutter = (shutterSpeed > 0.0f) ? shutterSpeed : 1.0f;
    const float safeIso = (iso > 0.0f) ? iso : 100.0f;
    return std::log2((safeAperture * safeAperture) / safeShutter) - std::log2(safeIso / 100.0f);
}

float ExposureSettings::Exposure() const {
    return 1.0f / (1.2f * std::pow(2.0f, Ev100()));
}

XMFLOAT3 LightSettings::Direction() const {
    const float cosElevation = std::cos(elevation);
    return XMFLOAT3{cosElevation * std::sin(azimuth), std::sin(elevation),
                    cosElevation * std::cos(azimuth)};
}

bool PreviewRenderer::Initialize(rhi::Device& device, rhi::PipelineCache& pipelineCache) {
    // ディスプレイスメントを頂点で押し出すので、プレビューのメッシュは細かく割る。
    // 数万頂点はプレビュー 1 個ぶんとしては軽い。
    if (!m_plane.Create(device, MakePlane(kPlaneMeshSize, m_meshSubdivisions), L"PlaneMesh")) {
        return false;
    }
    if (!m_environment.Initialize(device, pipelineCache)) {
        return false;
    }
    // プレビューの評価は非同期（出力 2 組 + コンピュートキュー）。重い加工でも UI が止まらない。
    if (!m_evaluator.Create(device, m_materialResolution, /*asynchronous=*/true)) {
        return false;
    }

    m_shadowResolutionApplied = ValidShadowResolution(m_shadowResolution);
    if (!CreateShadowTexture(device, m_shadowMap, L"ShadowMap", m_shadowResolutionApplied)) return false;
    // 自動露出の測光バッファ。ヒストグラム 256 ビンと結果 4 要素、読み戻しはフレーム数ぶんの枠。
    if (!device.Allocator().CreateStructuredBuffer(256, sizeof(uint32_t), L"ExposureHistogram", m_meterHistogram, true) ||
        !device.Allocator().CreateStructuredBuffer(4, sizeof(float), L"ExposureMeterResult", m_meterResult, true) ||
        !device.Allocator().CreateReadbackBuffer(sizeof(float) * 4 * rhi::kFrameCount, L"ExposureMeterReadback", m_meterReadback)) {
        return false;
    }
    return true;
}

void PreviewRenderer::MeterExposure(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                                    ID3D12GraphicsCommandList* commandList) {
    ID3D12PipelineState* clearPipeline = pipelineCache.GetCompute(L"ExposureMeter.hlsl", L"CsClear");
    ID3D12PipelineState* histogramPipeline = pipelineCache.GetCompute(L"ExposureMeter.hlsl", L"CsHistogram");
    ID3D12PipelineState* resolvePipeline = pipelineCache.GetCompute(L"ExposureMeter.hlsl", L"CsResolve");
    if (!clearPipeline || !histogramPipeline || !resolvePipeline || !m_meterHistogram.IsValid()) return;
    PIXBeginEvent(commandList, PIX_COLOR(220, 170, 60), "PreviewExposureMeter");
    struct MeterConstants {
        uint32_t sourceIndex, histogramIndex, resultIndex, width, height;
        float minLog2, rangeLog2, lowFraction, highFraction, calibration;
    };
    // 対数輝度 2^-16〜2^34 cd/m^2 を 256 ビンで覆う（約 0.2 段刻み）。
    // 暗い側の半分と明るい側の 2% を捨て、黒い地形や太陽・月の円盤に引っ張られないようにする。
    const MeterConstants constants{m_sceneColor.SrvIndex(), m_meterHistogram.uav.index, m_meterResult.uav.index,
                                   m_width, m_height, -16.0f, 50.0f, 0.5f, 0.02f, 12.5f};
    rhi::TransitionIfNeeded(commandList, m_meterHistogram, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    rhi::TransitionIfNeeded(commandList, m_meterResult, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    commandList->SetComputeRootSignature(pipelineCache.GlobalRootSignature());
    commandList->SetComputeRoot32BitConstants(0, sizeof(constants) / sizeof(uint32_t), &constants, 0);
    commandList->SetPipelineState(clearPipeline);
    commandList->Dispatch(1, 1, 1);
    rhi::UavBarrier(commandList, m_meterHistogram);
    commandList->SetPipelineState(histogramPipeline);
    commandList->Dispatch(rhi::DispatchCount(m_width, 16), rhi::DispatchCount(m_height, 16), 1);
    rhi::UavBarrier(commandList, m_meterHistogram);
    commandList->SetPipelineState(resolvePipeline);
    commandList->Dispatch(1, 1, 1);
    rhi::TransitionIfNeeded(commandList, m_meterResult, D3D12_RESOURCE_STATE_COPY_SOURCE);
    const uint32_t slot = device.FrameIndex();
    commandList->CopyBufferRegion(m_meterReadback.resource.Get(), sizeof(float) * 4 * slot,
                                  m_meterResult.resource.Get(), 0, sizeof(float) * 4);
    m_meterPending[slot] = true;
    PIXEndEvent(commandList);
}

void PreviewRenderer::ReadExposureMeter(rhi::Device& device) {
    const uint32_t slot = device.FrameIndex();
    if (!m_meterPending[slot] || !m_meterReadback.IsValid()) return;
    m_meterPending[slot] = false;
    const SIZE_T offset = sizeof(float) * 4 * slot;
    const D3D12_RANGE readRange = {offset, offset + sizeof(float) * 4};
    void* mapped = nullptr;
    if (FAILED(m_meterReadback.resource->Map(0, &readRange, &mapped))) return;
    float values[4];
    std::memcpy(values, static_cast<const uint8_t*>(mapped) + offset, sizeof(values));
    const D3D12_RANGE writtenRange = {0, 0};
    m_meterReadback.resource->Unmap(0, &writtenRange);
    if (values[2] <= 0.0f || !std::isfinite(values[0])) return;
    const auto now = std::chrono::steady_clock::now();
    const float delta = m_meterTime.time_since_epoch().count() == 0 ? 0.0f :
        std::clamp(std::chrono::duration<float>(now - m_meterTime).count(), 0.0f, 0.25f);
    m_meterTime = now;
    if (!m_exposure.autoValid) {
        // 最初の測光は即座に採用する。起動直後やスクリーンショットで暗いままにしない。
        m_exposure.autoEv100 = values[0];
        m_exposure.autoValid = true;
        return;
    }
    const float weight = 1.0f - std::exp(-std::max(m_exposure.adaptationSpeed, 0.0f) * delta);
    m_exposure.autoEv100 += (values[0] - m_exposure.autoEv100) * weight;
}

// ライトから見たビュー×投影。プレビューの被写体を囲む平行投影で足りる。
XMMATRIX PreviewRenderer::LightViewProjection() const {
    return LightViewProjection(EffectiveLight().Direction());  // サーフェスから光源へ
}

XMMATRIX PreviewRenderer::LightViewProjection(const XMFLOAT3& direction) const {
    // 影の範囲は被写体の大きさに追従させる（平面のサイズと変位量で変わる）。
    const float radius = BoundingRadius();
    const float shadowRadius = std::max(kShadowRadiusMin, radius * kShadowRadiusRatio);
    const float shadowDistance = std::max(kShadowDistanceMin, radius * kShadowDistanceRatio);

    const XMVECTOR lightDirection = XMVector3Normalize(XMLoadFloat3(&direction));
    const XMVECTOR eye = XMVectorScale(lightDirection, shadowDistance);
    // 真上・真下からのときに上方向が縮退しないよう、軸を入れ替える。
    const XMVECTOR up = (std::abs(direction.y) > 0.99f) ? XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f)
                                                        : XMVectorSet(0.0f, 1.0f, 0.0f, 0.0f);
    const XMMATRIX view = XMMatrixLookAtRH(eye, XMVectorZero(), up);
    // 手前のクリップも比例させる。固定の 0.05m だと地形スケールで精度を使い切る。
    const XMMATRIX projection = XMMatrixOrthographicRH(
        shadowRadius * 2.0f, shadowRadius * 2.0f,
        std::max(0.05f, radius * 0.035f), shadowDistance + shadowRadius);
    return XMMatrixMultiply(view, projection);
}

void PreviewRenderer::Shutdown(rhi::Device& device) {
    device.DeferRelease(m_shadowMap);
    for (auto& cascade : m_shadowCascades) device.DeferRelease(cascade);
    m_evaluator.Destroy(device);
    m_environment.Shutdown(device);
    m_atmosphere.Shutdown(device);
    m_plane.Release(device);
    ReleaseTargets(device);
    ReleaseEditorView(device);
    device.DeferRelease(m_meterHistogram);
    device.DeferRelease(m_meterResult);
    device.DeferRelease(m_meterReadback);
    for (bool& pending : m_meterPending) pending = false;
}

uint32_t PreviewRenderer::ShadowCascadeSlots() const {
    const uint32_t count = uint32_t(std::clamp(m_shadowCascadeCount, 1, int(kShadowCascadeCount)));
    return m_nearShadowCascadeEnd > 0.0f && count >= 2 ? std::min(count + 1, kShadowCascadeCount) : count;
}

void PreviewRenderer::ProcessPendingWork(rhi::Device& device,
                                        rhi::PipelineCache& pipelineCache, const AtmosphereSettings* cloudOverride) {
    // UIで切り替えた資源の作り直しはフレームの外へ集める。
    m_shadowCascadeCount = std::clamp(m_shadowCascadeCount, 1, int(kShadowCascadeCount));
    // 影の解像度を変えたら、1 枚方式の影とカスケードをすべて作り直す（古いものは遅延解放）。
    if (const uint32_t resolution = ValidShadowResolution(m_shadowResolution); resolution != m_shadowResolutionApplied) {
        m_shadowResolution = int(resolution);
        device.DeferRelease(m_shadowMap);
        for (auto& texture : m_shadowCascades) device.DeferRelease(texture);
        m_shadowResolutionApplied = resolution;
        if (!CreateShadowTexture(device, m_shadowMap, L"ShadowMap", resolution) &&
            (m_shadowResolutionApplied = kShadowResolutions[0], m_shadowResolution = int(kShadowResolutions[0]),
             !CreateShadowTexture(device, m_shadowMap, L"ShadowMap", kShadowResolutions[0])))
            TG_LOG_WARN(ui::Tr("影のテクスチャを確保できません", "Could not allocate the shadow texture"));
    }
    for (uint32_t i = 0; i < kShadowCascadeCount; ++i) {
        auto& texture = m_shadowCascades[i];
        if (m_shadowEnabled && m_cascadedShadows && i < ShadowCascadeSlots()) {
            if (!texture.IsValid() && !CreateShadowTexture(device, texture, L"ShadowCascade", m_shadowResolutionApplied)) {
                m_cascadedShadows = false;
                TG_LOG_WARN(ui::Tr("CSMのテクスチャを確保できません。従来の影へ戻します", "Could not allocate the CSM textures. Falling back to the legacy shadow"));
            }
        } else device.DeferRelease(texture);
    }

    if (m_atmosphericMode) {
        m_atmosphereSettings.azimuth = m_atmosphericLight.azimuth;
        m_atmosphereSettings.elevation = m_atmosphericLight.elevation;
        m_atmosphereSettings.illuminance = m_atmosphericLight.illuminance;
        AtmosphereSettings effective = cloudOverride ? *cloudOverride : m_atmosphereSettings;
        effective.azimuth = m_atmosphericLight.azimuth;
        effective.elevation = m_atmosphericLight.elevation;
        effective.illuminance = m_atmosphericLight.illuminance;
        effective.cloudSkylightIntensity = m_atmosphericEnvironmentIntensity;
        // 曲率と遠景パスはプレビュー品質の設定。ノードの遠景の開始距離は残し、オフのときだけ 0 にする。
        if (!m_showClouds || m_workHide.clouds) effective.clouds = 0;
        effective.weatherCurvature = m_cloudCurvature ? 1.0f : 0.0f;
        if (!m_cloudFarPass) effective.weatherFar = 0.0f;
        m_atmosphere.Update(device, pipelineCache, effective);
    }
    if (m_requestedMeshSubdivisions != m_meshSubdivisions) {
        // 古い頂点バッファは GPU がまだ見ているかもしれないので、
        // Release（Defer）を通してから作り直す。
        Mesh plane;
        if (plane.Create(device, MakePlane(kPlaneMeshSize, m_requestedMeshSubdivisions),
                         L"PlaneMesh")) {
            m_plane.Release(device);
            m_plane = std::move(plane);
            m_meshSubdivisions = m_requestedMeshSubdivisions;
        } else {
            TG_LOG_WARN(ui::Tr("平面メッシュを作れませんでした（%u 分割）", "Could not create the plane mesh (%u subdivisions)"), m_requestedMeshSubdivisions);
            m_requestedMeshSubdivisions = m_meshSubdivisions;
        }
    }

    if (m_requestedMaterialResolution != m_materialResolution) {
        if (m_evaluator.Resize(device, m_requestedMaterialResolution)) {
            m_materialResolution = m_requestedMaterialResolution;
        } else {
            m_requestedMaterialResolution = m_materialResolution;
        }
    }

    if (m_skyRebuildRequested) {
        m_skyRebuildRequested = false;
        m_skyLuminanceRebuildRequested = false;
        ApplyActiveSky(device, pipelineCache);
        return;
    }

    // 較正倍率だけの変更。equirect は読み込んだままのものを使うので速い。
    if (m_skyLuminanceRebuildRequested) {
        m_skyLuminanceRebuildRequested = false;
        if (!m_loadedHdriPath.empty()) {
            m_environment.RebuildWithSkyLuminance(device, pipelineCache,
                                                  m_activeSky.skyLuminance);
        }
    }
}

LightSettings PreviewRenderer::EffectiveLight() const {
    if (!m_atmosphericMode) return m_light;
    const auto& p = m_atmosphereSettings;
    // 下の透過率の積分（32 区間の exp）は、配置モデルの描画ごと（影の段 × 配置の数）にも呼ばれる。
    // 結果を決める入力が前回と同じ間は、求めた値を使い回す。
    const EffectiveLightKey key{{m_atmosphericLight.azimuth, m_atmosphericLight.elevation, m_atmosphericLight.illuminance,
                                 m_atmosphericLight.color.x, m_atmosphericLight.color.y, m_atmosphericLight.color.z,
                                 p.moonAzimuth, p.moonElevation, p.moonIlluminance, p.moonPhase,
                                 p.altitude, p.density, p.mie},
                                p.nightEnabled};
    if (m_effectiveLightValid && std::memcmp(&key, &m_effectiveLightKey, sizeof(key)) == 0) return m_effectiveLight;
    m_effectiveLight = ComputeAtmosphericLight();
    m_effectiveLightKey = key;
    m_effectiveLightValid = true;
    return m_effectiveLight;
}

LightSettings PreviewRenderer::ComputeAtmosphericLight() const {
    LightSettings result = m_atmosphericLight;
    const auto& p = m_atmosphereSettings;
    if (p.nightEnabled && result.elevation < 0.0f) {
        const float blend = AtmosphereNightBlend(result.elevation);
        result.azimuth = p.moonAzimuth;
        result.elevation = p.moonElevation;
        result.illuminance = p.moonIlluminance * AtmosphereMoonPhase(p.moonPhase) * blend;
    }
    const double radius = 6360000.0, origin = radius + std::max(1.0f, p.altitude);
    const double mu = std::sin(result.elevation), b = origin * mu;
    const double groundD = b*b - (origin*origin-radius*radius);
    if (groundD >= 0.0 && -b-std::sqrt(groundD)>0.0) {
        result.illuminance = 0.0f;
        return result;
    }
    const double distance = -b + std::sqrt(b*b-origin*origin+6420000.0*6420000.0);
    double opticalR=0, opticalM=0;
    for (int i=0;i<32;++i) {
        const double start=distance*AtmosphereRayFraction(static_cast<float>(i)/32.0f);
        const double end=distance*AtmosphereRayFraction(static_cast<float>(i+1)/32.0f);
        const double t=(start+end)*0.5;
        const double height=std::sqrt(origin*origin+t*t+2*b*t)-radius;
        opticalR+=std::exp(-height/7994.0)*(end-start);
        opticalM+=std::exp(-height/1200.0)*(end-start);
    }
    result.color = {static_cast<float>(std::exp(-5.802e-6*p.density*opticalR-21e-6*p.mie*1.1*opticalM)),
                    static_cast<float>(std::exp(-13.558e-6*p.density*opticalR-21e-6*p.mie*1.1*opticalM)),
                    static_cast<float>(std::exp(-33.1e-6*p.density*opticalR-21e-6*p.mie*1.1*opticalM))};
    return result;
}

void PreviewRenderer::ResetSettings() {
    m_atmosphere.ResetAnimation();
    m_atmosphericMode = false;
    m_atmosphericEnvironmentIntensity = DefaultSkylightIntensity;
    m_atmosphereSettings = AtmosphereSettings{};
    GodRays() = GodRaySettings{};
    CloudAmbient() = CloudAmbientSettings{};
    FullResolutionClouds() = false;
    TemporalClouds() = true;
    m_cloudLightingCache = true;
    m_showClouds = kPreviewDefaults.showClouds;
    m_cloudCurvature = true;
    m_cloudFarPass = true;
    m_atmosphericLight = {0.9f, 0.9f, 120000.0f, {1.0f, 1.0f, 1.0f}};
    const PreviewDefaults& defaults = kPreviewDefaults;
    m_tonemap = defaults.tonemap;
    m_useMaterialTextures = defaults.useMaterialTextures;
    m_displacementScale = defaults.displacementScale;
    m_planeSize = defaults.planeSize;
    m_tessellationEnabled = defaults.tessellationEnabled;
    m_tessellationFactor = defaults.tessellationFactor;
    m_showSkybox = defaults.showSkybox;
    m_showTerrain = defaults.showTerrain;
    m_skyboxBlur = defaults.skyboxBlur;
    m_shadowEnabled = defaults.shadowEnabled;
    m_cascadedShadows = defaults.cascadedShadows;
    m_shadowCascadeCount = defaults.shadowCascadeCount;
    m_shadowSplitLambda = defaults.shadowSplitLambda;
    m_shadowResolution = defaults.shadowResolution;
    m_maskSaturationHatch = defaults.maskSaturationHatch;
    // 解像度の作り直しは GPU 待機を伴うので、要求だけ積む。
    RequestMaterialResolution(defaults.materialResolution);
    RequestMeshSubdivisions(defaults.meshSubdivisions);

    // 各節の既定値は構造体の初期値。数値を直接書かない。
    m_camera.SetState(CameraState{});
    m_cameraBookmarks = CameraBookmarks{};
    m_light = LightSettings{};
    m_exposure = ExposureSettings{};
    m_dof = DofSettings{};
    m_material = MaterialSettings{};

    // 表示モードはプロジェクトに保存しないが、ここでは戻す。
    // ハイトやラフネスを覗いたまま「新規」を押すと、
    // 真っ白な球が出て「何も描かれていない」ように見えるため。
    m_debugView = DebugView::Shaded;
}

void PreviewRenderer::SetActiveSky(const SkyDefinition& sky) {
    if (NeedsEnvironmentRebuild(m_activeSky, sky)) {
        m_skyRebuildRequested = true;
    } else if (NeedsLuminanceRebuild(m_activeSky, sky)) {
        m_skyLuminanceRebuildRequested = true;
    }
    // IBL の倍率は毎フレームそのまま使うので、作り直しは要らない。
    m_activeSky = sky;
}

void PreviewRenderer::ApplyActiveSky(rhi::Device& device, rhi::PipelineCache& pipelineCache) {
    if (m_activeSky.source == SkySource::Hdri && !m_activeSky.hdriPath.empty()) {
        if (m_environment.BuildFromHdrFile(device, pipelineCache, m_activeSky.hdriPath,
                                           m_activeSky.skyLuminance)) {
            m_loadedHdriPath = m_activeSky.hdriPath;
            return;
        }
        // 読み込みに失敗しても、天球アセットの中身は書き換えない（ユーザーの
        // 指定を黙って消さない）。環境だけを手続き的な空へ落とす。
        TG_LOG_WARN(ui::Tr("HDRI の読み込みに失敗したため、手続き的な空で描きます", "Failed to load the HDRI. Using the procedural sky"));
    }
    m_environment.BuildFromSky(device, pipelineCache, m_activeSky.procedural);
    m_loadedHdriPath.clear();
}

float PreviewRenderer::FocusDistance() const {
    // 軌道カメラなので、注視点までの距離がそのまま「見ているものまでの距離」。
    return m_dof.focusOnTarget ? m_camera.State().distance : m_dof.focusDistance;
}

// 現在のメッシュを包む球の半径。カメラの Frame()（A キー）が使う。
//
// ディスプレイスメントは頂点を法線方向へ (height - 0.5) * scale だけ動かすので、
// 外へ出る最大量 scale * 0.5 を足す。変位量を上げたときにはみ出さないようにするため。
float PreviewRenderer::BoundingRadius() const {
    // 平面は XZ に広がるので、対角の半分が包む球の半径になる。
    float radius = m_planeSize * 0.5f * 1.41421356f;

    if (m_useMaterialTextures) {
        radius += m_displacementScale * 0.5f;
    }
    return radius;
}

void PreviewRenderer::ReleaseTargets(rhi::Device& device) {
    rhi::GpuTexture* targets[] = {&m_sceneColor, &m_sceneColorDof, &m_materialUv, &m_depth,
                                  &m_output};
    for (rhi::GpuTexture* target : targets) {
        if (!target->IsValid()) {
            continue;
        }
        // ディスクリプタも含めてフレーム同期後に解放する。
        device.DeferRelease(*target);
    }
    m_width = 0;
    m_height = 0;
}

bool PreviewRenderer::SaveOutputToPng(rhi::Device& device, const std::filesystem::path& path, uint32_t maxSize) {
    return rhi::SaveTextureToPng(device, m_output, path, maxSize);
}

bool PreviewRenderer::Resize(rhi::Device& device, uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) {
        return false;
    }
    if (width == m_width && height == m_height) {
        return true;
    }

    // 古いターゲットは DeferRelease でフレーム同期後に返るので、ここで GPU を待たない。
    ReleaseTargets(device);

    rhi::TextureDesc colorDesc;
    colorDesc.width = width;
    colorDesc.height = height;
    colorDesc.format = kSceneColorFormat;
    colorDesc.allowRenderTarget = true;
    colorDesc.createSrv = true;
    colorDesc.initialState = D3D12_RESOURCE_STATE_RENDER_TARGET;
    colorDesc.debugName = L"SceneColor";
    if (!device.Allocator().CreateTexture2D(colorDesc, m_sceneColor)) {
        return false;
    }

    // 被写界深度の出力。シーンカラーと同じ形式で、コンピュートから書く。
    rhi::TextureDesc dofDesc;
    dofDesc.width = width;
    dofDesc.height = height;
    dofDesc.format = kSceneColorFormat;
    dofDesc.allowUnorderedAccess = true;
    dofDesc.createSrv = true;
    dofDesc.initialState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    dofDesc.debugName = L"SceneColorDof";
    if (!device.Allocator().CreateTexture2D(dofDesc, m_sceneColorDof)) {
        return false;
    }

    rhi::TextureDesc materialUvDesc;
    materialUvDesc.width = width;
    materialUvDesc.height = height;
    materialUvDesc.format = kMaterialUvFormat;
    materialUvDesc.allowRenderTarget = true;
    materialUvDesc.createSrv = true;
    // クリア値は実際のクリアと揃える。ずれるとデバッグレイヤーが警告する。
    materialUvDesc.clearColor[3] = 0.0f;
    materialUvDesc.initialState = D3D12_RESOURCE_STATE_RENDER_TARGET;
    materialUvDesc.debugName = L"MaterialUv";
    if (!device.Allocator().CreateTexture2D(materialUvDesc, m_materialUv)) {
        return false;
    }

    // **被写界深度が深度を読むので SRV も張る。** 深度として書き、SRV としても
    // 読むため TYPELESS で作る（シャドウマップと同じ作法）。
    rhi::TextureDesc depthDesc;
    depthDesc.width = width;
    depthDesc.height = height;
    depthDesc.format = DXGI_FORMAT_R32_TYPELESS;
    depthDesc.dsvFormat = kDepthFormat;
    depthDesc.srvFormat = DXGI_FORMAT_R32_FLOAT;
    depthDesc.allowDepthStencil = true;
    depthDesc.createSrv = true;
    depthDesc.clearDepth = 1.0f;
    depthDesc.initialState = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    depthDesc.debugName = L"SceneDepth";
    if (!device.Allocator().CreateTexture2D(depthDesc, m_depth)) {
        return false;
    }

    rhi::TextureDesc outputDesc;
    outputDesc.width = width;
    outputDesc.height = height;
    outputDesc.format = kOutputFormat;
    outputDesc.allowUnorderedAccess = true;
    // トーンマップ（コンピュート）後に、深度テスト付きのガイド線を
    // グラフィックスパスで重ねるため、RTV としても使えるようにする。
    outputDesc.allowRenderTarget = true;
    outputDesc.createSrv = true;
    outputDesc.initialState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    outputDesc.debugName = L"PreviewOutput";
    if (!device.Allocator().CreateTexture2D(outputDesc, m_output)) {
        return false;
    }

    // 新しいターゲットの初期化は 1 本のリストにまとめる（ExecuteImmediate は毎回 GPU 全体を待つ）。
    // - UV バッファ: リサイズ直後の最初のフレームには「前フレームの UV」がまだ無い。
    //   未初期化のままブラシが読むと、被覆フラグのゴミで意図しない位置に描いてしまう。
    // - 出力: RTV フラグ付きのリソースは、最初に Clear / Discard / Copy で初期化しないと
    //   デバッグレイヤーが「未初期化のまま描画に使った」というエラーを出す
    //   （NOT_ZEROED ヒープの規則）。中身はトーンマップが毎フレーム全画素を
    //   書き潰すので、Discard で十分。
    const float uvClearColor[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    device.ExecuteImmediate([&](ID3D12GraphicsCommandList* commandList) {
        PIXBeginEvent(commandList, PIX_COLOR(120, 180, 255), "PreviewResizeInit");
        commandList->ClearRenderTargetView(m_materialUv.rtv.cpu, uvClearColor, 0, nullptr);
        TransitionIfNeeded(commandList, m_output, D3D12_RESOURCE_STATE_RENDER_TARGET);
        commandList->DiscardResource(m_output.resource.Get(), nullptr);
        TransitionIfNeeded(commandList, m_output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        PIXEndEvent(commandList);
    });

    m_width = width;
    m_height = height;
    m_camera.SetViewportSize(width, height);
    return true;
}

compositor::PaintContext PreviewRenderer::PrepareUvBufferForRead(
    ID3D12GraphicsCommandList* commandList) {
    compositor::PaintContext context;
    if (!m_materialUv.IsValid()) {
        return context;
    }

    // 読むのは前フレームの内容。ブラシは 1 フレーム前のカーソル位置に対応する
    // UV を見ることになるが、描き味に影響が出るほどの差にはならない。
    TransitionIfNeeded(commandList, m_materialUv,
                       D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    context.uvBufferSrvIndex = m_materialUv.SrvIndex();
    context.viewportWidth = m_width;
    context.viewportHeight = m_height;
    return context;
}

void PreviewRenderer::Render(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                             ID3D12GraphicsCommandList* commandList,
                             const compositor::MaterialStack& stack,
                             const compositor::TextureLibrary& textures,
                             const compositor::MaterialLibrary& materials,
                             const compositor::PaintMaskStore& paintMasks) {
    if (!m_sceneColor.IsValid() || !m_output.IsValid()) {
        return;
    }
    // この枠の前回の測光値は、コマンドアロケータの再利用時点で完了している。
    ReadExposureMeter(device);

    // 軌道の距離とクリップ面を被写体の大きさへ合わせる。**毎フレーム渡してよい。**
    // 平面のサイズや変位量はいつでも変わるので、描く直前に見るのが確実。
    float sceneRadius = BoundingRadius();
    if (m_atmosphericMode && m_atmosphere.AppliedSettings().clouds &&
        (m_atmosphere.AppliedSettings().localCloud == 3 || m_atmosphere.AppliedSettings().localCloud == 4)) {
        const auto& cloud = m_atmosphere.AppliedSettings();
        // 小さな地面とkm単位の雲を組み合わせても逆投影の精度を保つ。
        const float verticalRadius = cloud.cloudThickness * 0.5f;
        sceneRadius = std::max(sceneRadius, std::sqrt(cloud.radiusX * cloud.radiusX +
            verticalRadius * verticalRadius + cloud.radiusZ * cloud.radiusZ));
    }
    m_camera.SetSceneRadius(sceneRadius);

    // 描画の量はフレームごとに数え直す。**描くところで足す**ので、
    // パスを増やしたときに数え漏らしても、増やした本人が気づきやすい。
    m_stats = RenderStats{};
    if (m_atmosphericMode) {
        if (m_cloudLightingCache) m_atmosphere.UpdateFrameLighting(device, pipelineCache, commandList);
        else m_atmosphere.UpdateFrameShape(device, pipelineCache, commandList);
    }

    // レイヤースタックに変更があれば評価を投入し、終わった評価があれば結果を受け取る。
    // 評価はコンピュートキューで走るので、このフレームは前回の結果を描く。
    // グラフエディタのプレビューの評価を先に通す間は、新しい評価を始めない（結果の受け取りは続ける）。
    if (!(m_holdEvaluation && m_evaluator.Textures().IsValid() && m_evaluator.WillRecordEvaluation(stack))) {
        m_evaluator.Update(device, pipelineCache, commandList, stack, textures, materials,
                           paintMasks);
    }

    rhi::GraphicsPipelineDesc meshPipelineDesc;
    meshPipelineDesc.shaderPath = L"MeshPbr.hlsl";
    meshPipelineDesc.vertexEntry = L"VsMain";
    meshPipelineDesc.pixelEntry = L"PsMain";
    meshPipelineDesc.rtvFormat = kSceneColorFormat;
    // 2 枚目にマテリアル UV を書く。ペイントのカーソル位置解決に使う。
    meshPipelineDesc.rtvFormat1 = kMaterialUvFormat;
    meshPipelineDesc.dsvFormat = kDepthFormat;
    meshPipelineDesc.layout = rhi::VertexLayout::MeshStandard;
    meshPipelineDesc.cullMode = D3D12_CULL_MODE_BACK;
    // テセレーションを使うときは、頂点シェーダを制御点の出力だけに差し替える。
    const bool useTessellation = m_tessellationEnabled;
    if (useTessellation) {
        meshPipelineDesc.vertexEntry = L"VsControl";
        meshPipelineDesc.hullEntry = L"HsMain";
        meshPipelineDesc.domainEntry = L"DsMain";
    }
    // ワイヤーフレーム表示と、地形のリファレンス表示のときだけラスタライザを切り替える。
    if (m_debugView == DebugView::Wireframe || m_workHide.terrainReference) {
        meshPipelineDesc.fillMode = D3D12_FILL_MODE_WIREFRAME;
    }

    ID3D12PipelineState* meshPipeline = pipelineCache.GetGraphics(meshPipelineDesc);
    ID3D12PipelineState* tonemapPipeline =
        pipelineCache.GetCompute(L"TonemapPass.hlsl", L"CsMain");
    if (meshPipeline == nullptr || tonemapPipeline == nullptr) {
        return;
    }

    const Mesh& mesh = m_plane;
    if (!mesh.IsValid()) {
        return;
    }

    // DirectXMath は行ベクトル規約、HLSL の行列は既定で列優先。
    // XMMATRIX をそのまま積むと HLSL 側では転置として解釈され、
    // mul(matrix, vector) が意図どおりの結果になる。転置は入れない。
    const XMMATRIX view = m_camera.ViewMatrix();
    const XMMATRIX projection = m_camera.ProjectionMatrix();
    // メッシュは作り直さず、モデル行列で実サイズ（m）へ広げる。
    // **Y は拡大しない。** 高さはディスプレイスメント（m）が世界空間で足すので、
    // ここで縦に伸ばすと二重に効く。
    const float planeScale = m_planeSize / kPlaneMeshSize;
    const XMMATRIX model = XMMatrixScaling(planeScale, 1.0f, planeScale);

    const XMMATRIX viewProjection = XMMatrixMultiply(view, projection);

    MeshConstants constants = {};
    constants.lamps = m_lamps;
    XMStoreFloat4x4(&constants.viewProjection, viewProjection);
    XMStoreFloat4x4(&constants.view, view);
    XMStoreFloat4x4(&constants.model, model);
    // 法線行列だけは (M^-1)^T が要るため、転置を明示する。
    XMStoreFloat4x4(&constants.normalMatrix,
                    XMMatrixTranspose(XMMatrixInverse(nullptr, model)));

    constants.atmosphere = m_atmosphere.AppliedSettings();
    if (!m_shadowEnabled) constants.atmosphere.clouds = 0;
    constants.cloudNoiseIndex = m_atmosphere.NoiseIndex();
    constants.atmosphericMode = m_atmosphericMode && m_atmosphere.IsReady() ? 1u : 0u;
    constants.cameraPosition = m_camera.Position();
    // 水面の波（Liquid）。時刻は雪煙と同じ起点。1 時間で巻く（float の桁を保つ。巻く瞬間に模様が跳ぶ）。
    constants.waterTime = static_cast<float>(std::fmod(
        std::chrono::duration<double>(std::chrono::steady_clock::now() - m_animationStart).count(), 3600.0));
    constants.waveStrength = m_water.waveStrength;
    constants.waveScale = m_water.waveScaleMeters;
    constants.waveSpeed = m_water.waveSpeed;
    constants.waveDirection = m_water.waveDirectionRadians;
    constants.waveFacetSize = m_water.waveFacetSizeMeters;
    constants.waveDirectional = m_water.waveDirectional;
    constants.shoreFoam = m_water.shoreFoam;
    constants.shoreRunup = m_water.shoreRunupMeters;
    constants.shoreSpacing = m_water.shoreSpacingMeters;
    constants.shoreWidth = m_water.shoreWidthMeters;
    constants.riverWaveStrength = m_water.riverWaveStrength;
    constants.riverWaveScale = m_water.riverWaveScaleMeters;
    constants.riverSpeed = m_water.riverSpeed;
    constants.riverFoam = m_water.riverFoam;
    const auto light = EffectiveLight();
    const auto& environment = GetEnvironment();
    constants.lightDirection = light.Direction();
    constants.lightIlluminance = light.illuminance;
    constants.lightColor = light.color;
    constants.baseColor = m_material.baseColor;
    constants.roughness = m_material.roughness;
    constants.metallic = m_material.metallic;
    constants.iblIntensity = environment.IsReady() ? EnvironmentIntensity() : 0.0f;
    constants.prefilteredMipCount = environment.PrefilteredMipCount();
    constants.irradianceIndex = environment.IrradianceSrvIndex();
    constants.prefilteredIndex = environment.PrefilteredSrvIndex();
    constants.brdfLutIndex = environment.BrdfLutSrvIndex();
    // 雲の上の地形は、雲なしの環境で照らす（大気モードで雲があるときだけ。それ以外は混ぜない）。
    const Atmosphere::AmbientBlend ambient =
        m_atmosphericMode ? m_atmosphere.CurrentAmbientBlend() : Atmosphere::AmbientBlend{};
    constants.clearIrradianceIndex = ambient.clearIrradianceIndex;
    constants.ambientLow = ambient.low;
    constants.ambientHigh = ambient.high;
    constants.ambientOcclusion = ambient.occlusion;
    m_instanceAmbient = ambient;

    const compositor::MaterialTextureSet& materialTextures = m_evaluator.Textures();
    const bool useMaterial = m_useMaterialTextures && materialTextures.IsValid();
    constants.useMaterialTextures = useMaterial ? 1u : 0u;
    constants.materialBaseColorIndex = materialTextures.baseColor.SrvIndex();
    constants.materialNormalIndex = materialTextures.normal.SrvIndex();
    constants.materialSurfaceIndex = materialTextures.surface.SrvIndex();
    constants.materialHeightIndex = materialTextures.height.SrvIndex();
    constants.materialWaterIndex = materialTextures.water.SrvIndex();
    constants.materialFlowIndex = materialTextures.flow.SrvIndex();
    // 近景マテリアル。合成結果を貼っているときだけ（マスクのプレビューなどでは出さない）。
    if (useMaterial && m_nearMaterial && materialTextures.layers.IsValid()) {
        constants.materialLayersIndex = materialTextures.layers.SrvIndex();
        constants.nearFadeEnd = std::max(m_nearFadeEnd, 1.0f);
        constants.nearFadeStart = std::clamp(m_nearFadeStart, 0.0f, constants.nearFadeEnd - 0.5f);
        constants.terrainSizeMeters = m_planeSize;
        constants.nearStageRatio = std::clamp(m_nearStageRatio, 1.0f, 16.0f);
        const compositor::NearLayerTable& nearLayers = m_evaluator.NearLayers();
        for (uint32_t id = 0; id < compositor::kNearLayerCount; ++id) {
            constants.nearLayers[id][0] = nearLayers[id].baseColorSrv;
            constants.nearLayers[id][1] = nearLayers[id].normalSrv;
            std::memcpy(&constants.nearLayers[id][2], &nearLayers[id].tileMeters, sizeof(float));
            constants.nearLayers[id][3] = nearLayers[id].flags;
        }
    }
    constants.debugView = static_cast<uint32_t>(m_debugView);
    constants.displacementScale = m_displacementScale;
    // 分割量はカメラから見た見え方で決める。本描画では viewProjection と同一で、
    // シャドウパスだけが viewProjection 側を上書きして分岐する。
    XMStoreFloat4x4(&constants.tessellationViewProjection, viewProjection);
    constants.viewportSize[0] = static_cast<float>(m_width);
    constants.viewportSize[1] = static_cast<float>(m_height);
    constants.tessellationMaxFactor = m_tessellationFactor;
    // マスクをプレビューしているときだけ斜線を引く（設定と両方が入のとき）。
    constants.maskPreviewHatch =
        (m_maskSaturationHatch && m_maskPreviewActive) ? 1u : 0u;
    constants.maskPreviewLow = compositor::kMaskPreviewLow;
    constants.maskPreviewHigh = compositor::kMaskPreviewHigh;

    // --- シャドウマップ ----------------------------------------------------
    // ライトから深度だけを描く。同じ頂点シェーダを通るので、
    // ディスプレイスメントで押し出した形がそのまま影になる。
    constants.shadowIndex = kNoShadowIndex;
    const uint32_t shadowResolution = std::max(m_shadowResolutionApplied, 8u);
    constants.shadowTexelSize = 1.0f / static_cast<float>(shadowResolution);
    constants.shadowBias = kShadowBias;
    std::fill_n(constants.cascadeShadowIndices, kShadowCascadeCount, kNoShadowIndex);
    uint32_t activeCascadeCount = 0;
    const uint32_t userCascadeCount = uint32_t(std::clamp(m_shadowCascadeCount,1,int(kShadowCascadeCount)));
    const uint32_t requestedCascadeCount = ShadowCascadeSlots();
    while (activeCascadeCount < requestedCascadeCount && m_shadowCascades[activeCascadeCount].IsValid())
        ++activeCascadeCount;
    // UIで増やした直後は、次のフレームで資源が揃うまで既存の枚数で描く。
    const bool useCascades = m_cascadedShadows && activeCascadeCount > 0;
    if (m_shadowEnabled && m_shadowMap.IsValid()) {
        rhi::GraphicsPipelineDesc shadowPipelineDesc;
        shadowPipelineDesc.shaderPath = L"MeshPbr.hlsl";
        shadowPipelineDesc.vertexEntry = L"VsMain";
        // ピクセルシェーダは要らない。深度だけ書く。
        shadowPipelineDesc.dsvFormat = kShadowDsvFormat;
        shadowPipelineDesc.layout = rhi::VertexLayout::MeshStandard;
        // 平面のような片面のメッシュも影を落とすので、両面を描く。
        shadowPipelineDesc.cullMode = D3D12_CULL_MODE_NONE;
        // 本描画と同じ分割で描く。違う形を影にすると自己遮蔽がずれる。
        if (m_tessellationEnabled) {
            shadowPipelineDesc.vertexEntry = L"VsControl";
            shadowPipelineDesc.hullEntry = L"HsMain";
            shadowPipelineDesc.domainEntry = L"DsMain";
        }

        ID3D12PipelineState* shadowPipeline = pipelineCache.GetGraphics(shadowPipelineDesc);

        const auto drawShadow = [&](rhi::GpuTexture& target, const XMFLOAT4X4& matrix,
                                    uint32_t cascadeIndex) -> uint32_t {
            const auto shadowCb = device.Upload().Allocate(sizeof(MeshConstants), 256);
            if (!shadowPipeline || !shadowCb.IsValid()) return kNoShadowIndex;
            MeshConstants shadowConstants = constants;
            shadowConstants.viewProjection = matrix;
            // tessellationViewProjectionは本描画と共通。分割による自己遮蔽のずれを防ぐ。
            std::memcpy(shadowCb.cpu, &shadowConstants, sizeof(shadowConstants));
            PIXBeginEvent(commandList, PIX_COLOR(220, 200, 120), "PreviewShadow %u", cascadeIndex);
            TransitionIfNeeded(commandList, target, D3D12_RESOURCE_STATE_DEPTH_WRITE);

            const D3D12_CPU_DESCRIPTOR_HANDLE shadowDsv = target.dsv.cpu;
            commandList->OMSetRenderTargets(0, nullptr, FALSE, &shadowDsv);
            commandList->ClearDepthStencilView(shadowDsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0,
                                               nullptr);

            const auto shadowViewport =
                CD3DX12_VIEWPORT(0.0f, 0.0f, static_cast<float>(shadowResolution),
                                 static_cast<float>(shadowResolution));
            const auto shadowScissor = CD3DX12_RECT(0, 0, static_cast<LONG>(shadowResolution),
                                                    static_cast<LONG>(shadowResolution));
            commandList->RSSetViewports(1, &shadowViewport);
            commandList->RSSetScissorRects(1, &shadowScissor);

            commandList->SetGraphicsRootSignature(pipelineCache.GlobalRootSignature());
            commandList->SetPipelineState(shadowPipeline);
            commandList->SetGraphicsRootConstantBufferView(1, shadowCb.gpuAddress);
            // 地形を隠しているときは影も落とさない（クリアだけ残す）。
            if (m_showTerrain) {
                if (!m_workHide.terrain && !m_workHide.terrainReference) {
                    mesh.Draw(commandList, m_tessellationEnabled);
                    CountMeshDraw(m_stats, mesh, m_tessellationEnabled);
                }
                if (drawInstances) drawInstances(commandList, matrix, true);
                if (drawMeshes) drawMeshes(commandList, matrix, true);
            }

            TransitionIfNeeded(commandList, target,
                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
                               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            PIXEndEvent(commandList);


            return target.SrvIndex();
        };
        if (useCascades) {
            // 近景の段（歩行モード）。足した段のテクスチャが揃うまでは、今までどおりに割る。
            const bool nearAdded = activeCascadeCount > userCascadeCount;
            const bool nearCascade = m_nearShadowCascadeEnd > 0.0f && userCascadeCount >= 2 &&
                                     (nearAdded || activeCascadeCount == kShadowCascadeCount);
            const auto cascades = BuildShadowCascades(m_camera, light.Direction(),
                BoundingRadius(), float(m_width) / float(std::max(m_height, 1u)), shadowResolution, activeCascadeCount,
                m_shadowSplitLambda, nearCascade ? m_nearShadowCascadeEnd : 0.0f, nearAdded);
            constants.shadowCascadeCount = activeCascadeCount;
            constants.cascadeBlend = kShadowCascadeBlend;
            constants.cascadeNear = cascades.nearDistance;
            for (uint32_t i = 0; i < constants.shadowCascadeCount; ++i) {
                constants.cascadeViewProjections[i] = cascades.matrices[i];
                constants.cascadeSplits[i] = cascades.splits[i];
                constants.cascadeBiases[i] = cascades.biases[i];
                constants.cascadeShadowIndices[i] = drawShadow(m_shadowCascades[i], cascades.matrices[i], i);
            }
        }
        // ゴッドレイは地形の視錐台外もサンプルするため、シーン全域の影を維持する。
        if (!useCascades || (m_atmosphericMode && GodRays().enabled && IsShadedView(m_debugView))) {
            XMStoreFloat4x4(&constants.lightViewProjection, LightViewProjection());
            constants.shadowIndex = drawShadow(m_shadowMap, constants.lightViewProjection, kShadowCascadeCount);
        }
    }

    PIXBeginEvent(commandList, PIX_COLOR(80, 200, 120), "PreviewScene");

    TransitionIfNeeded(commandList, m_sceneColor, D3D12_RESOURCE_STATE_RENDER_TARGET);
    TransitionIfNeeded(commandList, m_materialUv, D3D12_RESOURCE_STATE_RENDER_TARGET);
    TransitionIfNeeded(commandList, m_depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);

    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = m_sceneColor.rtv.cpu;
    const D3D12_CPU_DESCRIPTOR_HANDLE dsv = m_depth.dsv.cpu;
    const D3D12_CPU_DESCRIPTOR_HANDLE meshRtvs[] = {rtv, m_materialUv.rtv.cpu};
    commandList->OMSetRenderTargets(_countof(meshRtvs), meshRtvs, FALSE, &dsv);

    const float clearColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    // UV バッファの被覆は z に入る。0 クリアで「メッシュに当たっていない」を表す。
    const float clearUv[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    commandList->ClearRenderTargetView(rtv, clearColor, 0, nullptr);
    commandList->ClearRenderTargetView(m_materialUv.rtv.cpu, clearUv, 0, nullptr);
    commandList->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

    const auto viewport = CD3DX12_VIEWPORT(0.0f, 0.0f, static_cast<float>(m_width),
                                           static_cast<float>(m_height));
    const auto scissor = CD3DX12_RECT(0, 0, static_cast<LONG>(m_width),
                                      static_cast<LONG>(m_height));
    commandList->RSSetViewports(1, &viewport);
    commandList->RSSetScissorRects(1, &scissor);


    const rhi::UploadAllocation cb = device.Upload().Allocate(sizeof(MeshConstants), 256);
    if (!cb.IsValid()) {
        PIXEndEvent(commandList);
        return;
    }
    // 地形のリファレンス表示は、陰影を付ける表示ならクレイ（単色の陰影）の線にする。
    // 露出とトーンマップはそのまま掛かるので、明るさがシーンに馴染む。
    const uint32_t sceneDebugView = constants.debugView;
    if (m_workHide.terrainReference && IsShadedView(m_debugView)) {
        constants.debugView = static_cast<uint32_t>(DebugView::Clay);
    }
    std::memcpy(cb.cpu, &constants, sizeof(constants));
    constants.debugView = sceneDebugView;
    // グラフエディタのビューが、同じ光・水面・表示の設定で描けるように写しておく。
    m_sceneConstants.resize(sizeof(constants));
    std::memcpy(m_sceneConstants.data(), &constants, sizeof(constants));

    commandList->SetGraphicsRootSignature(pipelineCache.GlobalRootSignature());
    commandList->SetPipelineState(meshPipeline);
    commandList->SetGraphicsRootConstantBufferView(1, cb.gpuAddress);
    // 地形を隠しているときはメッシュを描かない。UV バッファは 0 クリアのままなので
    // ペイントの当たり判定も外れる。
    if (m_showTerrain && !m_workHide.terrain) {
        mesh.Draw(commandList, useTessellation);
        CountMeshDraw(m_stats, mesh, useTessellation);
    }
    m_stats.tessellation = useTessellation;
    m_stats.tessellationFactor = m_tessellationFactor;

    PIXEndEvent(commandList);

    // --- スカイボックス ----------------------------------------------------
    // メッシュのあとに描く。深度は書かず、まだ何も描かれていない画素だけを埋める。
    // UV バッファには書かないので、シーンカラーだけを束ね直す。
    commandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
    m_instanceShadows = {};
    m_instanceShadows.texel = 1.0f / static_cast<float>(shadowResolution);
    XMStoreFloat4x4(&m_instanceShadows.view, view);
    m_instanceShadows.count = constants.shadowCascadeCount;
    m_instanceShadows.nearDistance = constants.cascadeNear;
    for (uint32_t i = 0; i < kShadowCascadeCount; ++i) {
        m_instanceShadows.matrices[i] = constants.cascadeViewProjections[i];
        m_instanceShadows.indices[i] = constants.cascadeShadowIndices[i];
        m_instanceShadows.splits[i] = constants.cascadeSplits[i];
        m_instanceShadows.biases[i] = constants.cascadeBiases[i];
    }
    if (!constants.shadowCascadeCount && constants.shadowIndex != kNoShadowIndex) {
        m_instanceShadows.count = 1;
        m_instanceShadows.matrices[0] = constants.lightViewProjection;
        m_instanceShadows.indices[0] = constants.shadowIndex;
        m_instanceShadows.biases[0] = constants.shadowBias;
    }
    m_instanceClouds.atmosphere = constants.atmosphere;
    m_instanceClouds.noiseIndex = constants.cloudNoiseIndex;
    m_instanceClouds.mode = constants.atmosphericMode;
    if (m_showTerrain && IsShadedView(m_debugView)) {
        XMFLOAT4X4 instanceViewProjection;
        XMStoreFloat4x4(&instanceViewProjection, viewProjection);
        if (drawInstances) drawInstances(commandList, instanceViewProjection, false);
        if (drawMeshes) drawMeshes(commandList, instanceViewProjection, false);
    }


    // チャンネルを覗く表示のときは背景を描かない。値だけを見たいため。
    if (!m_atmosphericMode && m_showSkybox && m_environment.IsReady() && IsShadedView(m_debugView)) {
        rhi::GraphicsPipelineDesc skyboxPipelineDesc;
        skyboxPipelineDesc.shaderPath = L"Skybox.hlsl";
        skyboxPipelineDesc.vertexEntry = L"VsMain";
        skyboxPipelineDesc.pixelEntry = L"PsMain";
        skyboxPipelineDesc.rtvFormat = kSceneColorFormat;
        skyboxPipelineDesc.dsvFormat = kDepthFormat;
        skyboxPipelineDesc.layout = rhi::VertexLayout::None;
        skyboxPipelineDesc.cullMode = D3D12_CULL_MODE_NONE;
        skyboxPipelineDesc.depthTest = true;
        skyboxPipelineDesc.depthWrite = false;

        ID3D12PipelineState* skyboxPipeline = pipelineCache.GetGraphics(skyboxPipelineDesc);
        const rhi::UploadAllocation skyboxCb =
            device.Upload().Allocate(sizeof(SkyboxConstants), 256);

        if (skyboxPipeline != nullptr && skyboxCb.IsValid()) {
            PIXBeginEvent(commandList, PIX_COLOR(120, 160, 220), "PreviewSkybox");

            SkyboxConstants skyboxConstants = {};
            // メッシュ側と同じ理由で転置は入れない。
            XMStoreFloat4x4(&skyboxConstants.inverseViewProjection,
                            XMMatrixInverse(nullptr, viewProjection));
            skyboxConstants.cameraPosition = m_camera.Position();
            skyboxConstants.intensity = m_activeSky.iblIntensity;
            if (m_skyboxBlur) {
                // プリフィルタ済みキューブはラフネス別に GGX で畳み込んである。
                // 粗いミップを引けば、ぼかしパスを足さずに背景だけを柔らかくできる。
                // ミップを落とすだけの（箱フィルタの）環境キューブより滑らか。
                skyboxConstants.environmentIndex = m_environment.PrefilteredSrvIndex();
                skyboxConstants.mipLevel = std::min(
                    kSkyboxBlurMip, static_cast<float>(m_environment.PrefilteredMipCount() - 1));
            } else {
                skyboxConstants.environmentIndex = m_environment.EnvironmentSrvIndex();
                skyboxConstants.mipLevel = 0.0f;
            }
            std::memcpy(skyboxCb.cpu, &skyboxConstants, sizeof(skyboxConstants));

            commandList->SetPipelineState(skyboxPipeline);
            commandList->SetGraphicsRootConstantBufferView(1, skyboxCb.gpuAddress);
            commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            commandList->IASetVertexBuffers(0, 0, nullptr);
            commandList->IASetIndexBuffer(nullptr);
            commandList->DrawInstanced(3, 1, 0, 0);
            // 画面全体を覆う三角形 1 枚。頂点は頂点シェーダが作る。
            ++m_stats.drawCalls;
            m_stats.vertices += 3;
            m_stats.triangles += 1;

            PIXEndEvent(commandList);
        }
    }

    if (m_atmosphericMode && IsShadedView(m_debugView)) {
        XMFLOAT4X4 inverseViewProjection;
        XMStoreFloat4x4(&inverseViewProjection, XMMatrixInverse(nullptr, viewProjection));
        m_atmosphere.Render(device, pipelineCache, commandList, m_sceneColor, m_depth,
                            inverseViewProjection, m_camera.Position(), m_showSkybox,
                            constants.lightViewProjection, constants.shadowIndex,
                            constants.shadowTexelSize, constants.shadowBias);
    }

    // --- 半透明のもの --------------------------------------------------------
    if (drawTransparent && m_showTerrain && IsShadedView(m_debugView)) {
        TransitionIfNeeded(commandList, m_depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);
        commandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
        XMFLOAT4X4 matrix;
        XMStoreFloat4x4(&matrix, viewProjection);
        drawTransparent(commandList, matrix);
    }

    // --- 雪煙 --------------------------------------------------------------
    // 大気の合成は空の画素を上書きするので、その**後**に重ねる（稜線の上で空を背にした雪煙が主役）。
    // 深度は SRV として読み、地形との前後とソフトな縁をシェーダで決める。雲との前後は、大気の合成が
    // 残した半解像度の雲（透過率と平均距離）で決める（雲海の向こうの稜線の雪煙が、雲を突き抜けないように）。
    // 全解像度の雲では半解像度のバッファが無いので比べず、常に雲の手前に乗る。
    if (!m_snowPlumes.empty() && m_showTerrain && IsShadedView(m_debugView)) {
        TransitionIfNeeded(commandList, m_depth,
                           D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        commandList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
        SnowPlumeFrame frame;
        XMStoreFloat4x4(&frame.viewProjection, viewProjection);
        frame.cameraPosition = m_camera.Position();
        frame.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_animationStart).count();
        frame.lightDirection = light.Direction();
        frame.lightColor = light.color;
        frame.lightIlluminance = light.illuminance;
        frame.iblIntensity = constants.iblIntensity;
        frame.irradianceIndex = environment.IsReady() ? environment.IrradianceSrvIndex() : UINT32_MAX;
        frame.heightIndex = useMaterial ? materialTextures.height.SrvIndex() : UINT32_MAX;
        frame.planeSize = m_planeSize;
        frame.heightScale = m_displacementScale;
        frame.depthIndex = m_depth.SrvIndex();
        frame.nearZ = m_camera.NearZ();
        frame.farZ = m_camera.FarZ();
        frame.shadows = m_instanceShadows;
        frame.atmosphere = m_instanceClouds.atmosphere;
        frame.cloudNoiseIndex = m_instanceClouds.noiseIndex;
        frame.atmosphericMode = m_instanceClouds.mode;
        // 雲との前後。このフレームで大気の合成を走らせたときだけ、その雲を渡す。
        if (m_atmosphericMode) {
            const Atmosphere::CloudOcclusion& clouds = m_atmosphere.LastCloudOcclusion();
            frame.cloudIndex = clouds.cloudIndex;
            frame.cloudDepthIndex = clouds.depthIndex;
            frame.cloudFarDistance = clouds.farDistance;
        }
        frame.ambient = m_instanceAmbient;
        const uint32_t ribbons = DrawSnowPlumes(pipelineCache, device, commandList, kSceneColorFormat, frame, m_snowPlumes);
        if (ribbons) {
            ++m_stats.drawCalls;
            m_stats.vertices += uint64_t(ribbons) * kSnowPlumeVerticesPerRibbon;
            m_stats.triangles += uint64_t(ribbons) * kSnowPlumeVerticesPerRibbon / 3;
        }
    }

    TransitionIfNeeded(commandList, m_sceneColor, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);

    // --- 自動露出の測光 ------------------------------------------------------
    // 被写界深度と露出の前の線形 HDR を測る。結果は次のフレーム以降に CPU で読む。
    if (m_exposure.automatic && IsShadedView(m_debugView)) MeterExposure(device, pipelineCache, commandList);

    // --- 被写界深度 --------------------------------------------------------
    // **トーンマップの前に、線形 HDR のまま掛ける。** 露出後だと明るい点が
    // 飽和してから広がり、玉ボケの芯が白く潰れる。
    // チャンネルを覗く表示には掛けない（値そのものを見るための表示）。
    uint32_t tonemapSourceIndex = m_sceneColor.SrvIndex();
    ID3D12PipelineState* dofPipeline =
        (m_dof.enabled && IsShadedView(m_debugView) && m_sceneColorDof.IsValid())
            ? pipelineCache.GetCompute(L"DepthOfField.hlsl", L"CsMain")
            : nullptr;
    if (dofPipeline != nullptr) {
        PIXBeginEvent(commandList, PIX_COLOR(120, 160, 220), "PreviewDepthOfField");

        // 前段（雪煙）と同じ読み出し状態にそろえ、余計な遷移を挟まない。
        TransitionIfNeeded(commandList, m_depth,
                           D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        TransitionIfNeeded(commandList, m_sceneColorDof, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        DofConstants dofConstants = {};
        dofConstants.sourceIndex = m_sceneColor.SrvIndex();
        dofConstants.depthIndex = m_depth.SrvIndex();
        dofConstants.outputIndex = m_sceneColorDof.UavIndex();
        dofConstants.width = m_width;
        dofConstants.height = m_height;
        dofConstants.focalLengthMm = FocalLengthFromFovY(m_camera.FovY());
        // ミニチュアの縮尺は「1 : N」で持つ。シーンの距離を 1/N にして式へ入れる。
        dofConstants.sceneScale = 1.0f / std::max(m_dof.miniatureScale, 1.0f);
        dofConstants.fStop = m_exposure.aperture;
        dofConstants.focusDistance = FocusDistance();
        dofConstants.nearZ = m_camera.NearZ();
        dofConstants.farZ = m_camera.FarZ();
        dofConstants.maxBlurPixels = m_dof.maxBlurPixels;
        dofConstants.apertureRotation = m_dof.rotationDegrees * (3.14159265358979f / 180.0f);
        dofConstants.apertureBlades = ApertureBladeCount(m_dof.shape);
        dofConstants.blurScale = m_dof.blurScale;

        commandList->SetComputeRootSignature(pipelineCache.GlobalRootSignature());
        commandList->SetPipelineState(dofPipeline);
        commandList->SetComputeRoot32BitConstants(0, sizeof(dofConstants) / sizeof(uint32_t),
                                                  &dofConstants, 0);
        commandList->Dispatch(rhi::DispatchCount(m_width), rhi::DispatchCount(m_height), 1);

        TransitionIfNeeded(commandList, m_sceneColorDof,
                           D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        tonemapSourceIndex = m_sceneColorDof.SrvIndex();

        PIXEndEvent(commandList);
    }

    PIXBeginEvent(commandList, PIX_COLOR(200, 120, 80), "PreviewTonemap");

    TransitionIfNeeded(commandList, m_output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

    const TonemapConstants tonemapConstants{
        tonemapSourceIndex,    m_output.UavIndex(),
        m_width,               m_height,
        m_exposure.Exposure(), static_cast<uint32_t>(m_tonemap),
        IsShadedView(m_debugView) ? 0u : 1u};

    commandList->SetComputeRootSignature(pipelineCache.GlobalRootSignature());
    commandList->SetPipelineState(tonemapPipeline);
    commandList->SetComputeRoot32BitConstants(0, sizeof(tonemapConstants) / sizeof(uint32_t),
                                              &tonemapConstants, 0);

    commandList->Dispatch(rhi::DispatchCount(m_width), rhi::DispatchCount(m_height), 1);

    PIXEndEvent(commandList);

    // ハイトの範囲の枠と、選んだノードのガイド線。シーンの深度でテストするため、
    // ImGui ではなくここで描く。
    DrawHeightGuideOverlay(device, pipelineCache, commandList);
    DrawGuideLinesOverlay(device, pipelineCache, commandList);

    // ImGui から SRV として読むため、ピクセルシェーダ可視の状態へ移す。
    TransitionIfNeeded(commandList, m_output, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
}

// --- グラフエディタのビュー ------------------------------------------------

void PreviewRenderer::ReleaseEditorView(rhi::Device& device) {
    rhi::GpuTexture* targets[] = {&m_editorView.sceneColor, &m_editorView.materialUv, &m_editorView.depth,
                                  &m_editorView.output};
    for (rhi::GpuTexture* target : targets) {
        if (target->IsValid()) device.DeferRelease(*target);
    }
    m_editorView.width = 0;
    m_editorView.height = 0;
}

bool PreviewRenderer::SaveEditorOutputToPng(rhi::Device& device, const std::filesystem::path& path, uint32_t maxSize) {
    return m_editorView.output.IsValid() && rhi::SaveTextureToPng(device, m_editorView.output, path, maxSize);
}

bool PreviewRenderer::ResizeEditorView(rhi::Device& device, uint32_t width, uint32_t height) {
    if (width == 0 || height == 0) return false;
    if (width == m_editorView.width && height == m_editorView.height) return true;
    ReleaseEditorView(device);

    // 形式と初期状態は本体のビュー（Resize）と同じ。パイプラインを共有するため。
    rhi::TextureDesc colorDesc;
    colorDesc.width = width;
    colorDesc.height = height;
    colorDesc.format = kSceneColorFormat;
    colorDesc.allowRenderTarget = true;
    colorDesc.createSrv = true;
    colorDesc.initialState = D3D12_RESOURCE_STATE_RENDER_TARGET;
    colorDesc.debugName = L"EditorSceneColor";

    rhi::TextureDesc materialUvDesc = colorDesc;
    materialUvDesc.format = kMaterialUvFormat;
    materialUvDesc.clearColor[3] = 0.0f;
    materialUvDesc.debugName = L"EditorMaterialUv";

    rhi::TextureDesc depthDesc;
    depthDesc.width = width;
    depthDesc.height = height;
    depthDesc.format = DXGI_FORMAT_R32_TYPELESS;
    depthDesc.dsvFormat = kDepthFormat;
    depthDesc.srvFormat = DXGI_FORMAT_R32_FLOAT;
    depthDesc.allowDepthStencil = true;
    depthDesc.createSrv = true;
    depthDesc.clearDepth = 1.0f;
    depthDesc.initialState = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    depthDesc.debugName = L"EditorSceneDepth";

    rhi::TextureDesc outputDesc;
    outputDesc.width = width;
    outputDesc.height = height;
    outputDesc.format = kOutputFormat;
    outputDesc.allowUnorderedAccess = true;
    outputDesc.allowRenderTarget = true;
    outputDesc.createSrv = true;
    outputDesc.initialState = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    outputDesc.debugName = L"EditorOutput";

    if (!device.Allocator().CreateTexture2D(colorDesc, m_editorView.sceneColor) ||
        !device.Allocator().CreateTexture2D(materialUvDesc, m_editorView.materialUv) ||
        !device.Allocator().CreateTexture2D(depthDesc, m_editorView.depth) ||
        !device.Allocator().CreateTexture2D(outputDesc, m_editorView.output)) {
        ReleaseEditorView(device);
        return false;
    }

    // RTV 付きの出力は、最初に Discard で初期化する（本体のビューと同じ理由）。
    // 最初のフレームから ImGui が読めるよう、読み出しの状態で渡す。
    device.ExecuteImmediate([&](ID3D12GraphicsCommandList* commandList) {
        PIXBeginEvent(commandList, PIX_COLOR(120, 180, 255), "EditorViewResizeInit");
        TransitionIfNeeded(commandList, m_editorView.output, D3D12_RESOURCE_STATE_RENDER_TARGET);
        const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        commandList->ClearRenderTargetView(m_editorView.output.rtv.cpu, black, 0, nullptr);
        TransitionIfNeeded(commandList, m_editorView.output, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        PIXEndEvent(commandList);
    });

    m_editorView.width = width;
    m_editorView.height = height;
    m_editorCamera.SetViewportSize(width, height);
    return true;
}

PreviewRenderer::InstancePass PreviewRenderer::CurrentInstancePass() const {
    if (m_editorPassActive) return m_editorPass;
    InstancePass pass;
    pass.cameraPosition = m_camera.Position();
    pass.fovY = m_camera.FovY();
    pass.light = EffectiveLight();
    pass.debugView = m_debugView;
    pass.lamps = m_lamps;
    return pass;
}

void PreviewRenderer::RenderEditorView(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                                       ID3D12GraphicsCommandList* commandList,
                                       const compositor::MaterialEvaluator& evaluator, bool maskPreview,
                                       float planeSize, float displacementScale, bool drawPlaced) {
    // 別の実寸で描くときは、この関数の間だけ地形の大きさを差し替える（包む球と影の範囲が従う）。
    struct ScaleRestore {
        float& plane; float& displacement; float planeValue, displacementValue;
        ~ScaleRestore() { plane = planeValue; displacement = displacementValue; }
    } scaleRestore{m_planeSize, m_displacementScale, m_planeSize, m_displacementScale};
    const bool ownScale = planeSize > 0.0f;
    if (ownScale) {
        m_planeSize = planeSize;
        m_displacementScale = displacementScale;
    }
    ViewTargets& target = m_editorView;
    const Mesh& mesh = m_plane;
    if (!target.sceneColor.IsValid() || !target.output.IsValid() || !mesh.IsValid() ||
        m_sceneConstants.size() != sizeof(MeshConstants)) {
        return;
    }

    rhi::GraphicsPipelineDesc meshPipelineDesc;
    meshPipelineDesc.shaderPath = L"MeshPbr.hlsl";
    meshPipelineDesc.vertexEntry = L"VsMain";
    meshPipelineDesc.pixelEntry = L"PsMain";
    meshPipelineDesc.rtvFormat = kSceneColorFormat;
    meshPipelineDesc.rtvFormat1 = kMaterialUvFormat;
    meshPipelineDesc.dsvFormat = kDepthFormat;
    meshPipelineDesc.layout = rhi::VertexLayout::MeshStandard;
    meshPipelineDesc.cullMode = D3D12_CULL_MODE_BACK;
    // **テセレーションは使わない。** 影はシーン全域の 1 枚をライトから描くので、カメラの視錐台で
    // パッチが間引かれない。分割量はカメラからの見え方で決まるため、カメラの後ろや近くのパッチが
    // 軒並み最大の分割になり、GPU が応答しなくなる（デバイスが失われる）。影と本描画で形を揃えるため、
    // 本描画も素のメッシュ（頂点でのディスプレイスメント）で描く。
    const bool useTessellation = false;
    // 表示モードとライティングは、メインのビューポートとは別に持つ。
    const DebugView debugView = m_editorDebugView;
    const bool sceneLighting = m_editorLighting == EditorLighting::Scene;
    if (debugView == DebugView::Wireframe) meshPipelineDesc.fillMode = D3D12_FILL_MODE_WIREFRAME;
    ID3D12PipelineState* meshPipeline = pipelineCache.GetGraphics(meshPipelineDesc);
    ID3D12PipelineState* tonemapPipeline = pipelineCache.GetCompute(L"TonemapPass.hlsl", L"CsMain");
    if (meshPipeline == nullptr || tonemapPipeline == nullptr) return;

    m_editorCamera.SetSceneRadius(BoundingRadius());
    const XMMATRIX view = m_editorCamera.ViewMatrix();
    const XMMATRIX viewProjection = XMMatrixMultiply(view, m_editorCamera.ProjectionMatrix());

    // 光・水面・環境・表示モードは本体のビューが組んだ値のまま。ビューと合成結果だけ差し替える。
    MeshConstants constants;
    std::memcpy(&constants, m_sceneConstants.data(), sizeof(constants));
    constants.lamps = {};
    XMStoreFloat4x4(&constants.viewProjection, viewProjection);
    XMStoreFloat4x4(&constants.view, view);
    XMStoreFloat4x4(&constants.tessellationViewProjection, viewProjection);
    constants.cameraPosition = m_editorCamera.Position();
    constants.viewportSize[0] = static_cast<float>(target.width);
    constants.viewportSize[1] = static_cast<float>(target.height);
    // 地形だけを見るビューなので、雲の影は落とさない。
    constants.atmosphere.clouds = 0;
    constants.debugView = static_cast<uint32_t>(debugView);
    // シーンと切り離したライティング。明るさはシーンの露出の逆数で決め、露出がどう変わっても
    // 同じ明るさに見えるようにする（トーンマップはシーンと同じ露出を掛ける）。
    XMFLOAT3 lightDirection = constants.lightDirection;
    if (!sceneLighting) {
        const float inverseExposure = 1.0f / std::max(m_exposure.Exposure(), 1.0e-9f);
        const bool flat = m_editorLighting == EditorLighting::Flat;
        // スタジオ: 斜め上からの白い光 + 弱い一様な環境光。フラット: 一様な環境光だけ。
        XMStoreFloat3(&lightDirection, XMVector3Normalize(XMVectorSet(-0.45f, 0.72f, -0.52f, 0.0f)));
        constants.lightDirection = lightDirection;
        constants.lightColor = XMFLOAT3{1.0f, 1.0f, 1.0f};
        constants.lightIlluminance = flat ? 0.0f : 3.14159265f * 3.6f * inverseExposure;
        const float ambient = (flat ? 4.5f : 1.1f) * inverseExposure;
        constants.uniformAmbient[0] = constants.uniformAmbient[1] = constants.uniformAmbient[2] = ambient;
        constants.atmosphericMode = 0;
    }
    if (ownScale) {
        const float planeScale = m_planeSize / kPlaneMeshSize;
        const XMMATRIX model = XMMatrixScaling(planeScale, 1.0f, planeScale);
        XMStoreFloat4x4(&constants.model, model);
        XMStoreFloat4x4(&constants.normalMatrix, XMMatrixTranspose(XMMatrixInverse(nullptr, model)));
        constants.terrainSizeMeters = m_planeSize;
        constants.displacementScale = m_displacementScale;
    }

    const compositor::MaterialTextureSet& materialTextures = evaluator.Textures();
    const bool useMaterial = m_useMaterialTextures && materialTextures.IsValid();
    constants.useMaterialTextures = useMaterial ? 1u : 0u;
    constants.materialBaseColorIndex = materialTextures.baseColor.SrvIndex();
    constants.materialNormalIndex = materialTextures.normal.SrvIndex();
    constants.materialSurfaceIndex = materialTextures.surface.SrvIndex();
    constants.materialHeightIndex = materialTextures.height.SrvIndex();
    constants.materialWaterIndex = materialTextures.water.SrvIndex();
    constants.materialFlowIndex = materialTextures.flow.SrvIndex();
    // 近景マテリアルの表は本体の評価器のもの。別の評価器の結果には当てない。
    if (&evaluator != &m_evaluator) constants.nearFadeEnd = 0.0f;
    constants.maskPreviewHatch = (m_maskSaturationHatch && maskPreview) ? 1u : 0u;

    // 配置モデルと生成メッシュ（道路）。本体と同じコールバックを、このビューのカメラと光で呼ぶ。
    // 値を覗く表示では描かない（本体と同じ）。この関数の間だけ、コールバックが引く視点・影・雲影を差し替える。
    const bool placed = drawPlaced && m_showTerrain && IsShadedView(debugView);
    struct PassRestore {
        PreviewRenderer& self; SceneShadowData shadows; InstanceCloudShadow clouds;
        ~PassRestore() {
            self.m_editorPassActive = false;
            self.m_instanceShadows = shadows;
            self.m_instanceClouds = clouds;
        }
    } passRestore{*this, m_instanceShadows, m_instanceClouds};
    if (placed) {
        m_editorPass = {};
        m_editorPass.editor = true;
        m_editorPass.cameraPosition = m_editorCamera.Position();
        m_editorPass.fovY = m_editorCamera.FovY();
        m_editorPass.debugView = debugView;
        m_editorPass.light = EffectiveLight();
        if (!sceneLighting) {
            // LightSettings::Direction の逆（y = sin(仰角)、x / z = cos(仰角) * sin / cos(方位角)）。
            m_editorPass.light.elevation = std::asin(std::clamp(lightDirection.y, -1.0f, 1.0f));
            m_editorPass.light.azimuth = std::atan2(lightDirection.x, lightDirection.z);
            m_editorPass.light.color = constants.lightColor;
            m_editorPass.light.illuminance = constants.lightIlluminance;
            m_editorPass.uniformAmbient = constants.uniformAmbient[0];
        }
        m_editorPassActive = true;
        m_instanceShadows = {};
        m_instanceClouds.atmosphere = constants.atmosphere;
        m_instanceClouds.noiseIndex = constants.cloudNoiseIndex;
        m_instanceClouds.mode = constants.atmosphericMode;
    }

    // --- 影 ----------------------------------------------------------------
    // カスケードは本体のカメラに合わせてあるので使わない。シーン全域の 1 枚を、このビューの
    // 合成結果を押し出した地形で描き直す（本体のビューはこのフレームではもう読まない）。
    constants.shadowCascadeCount = 0;
    std::fill_n(constants.cascadeShadowIndices, kShadowCascadeCount, kNoShadowIndex);
    constants.shadowIndex = kNoShadowIndex;
    // スタジオは常に影を落とす（起伏を読むため）。フラットは落とさない。シーンの光はシーンの設定に従う。
    const bool castShadow = sceneLighting ? m_shadowEnabled : m_editorLighting == EditorLighting::Studio;
    if (castShadow && m_shadowMap.IsValid() && m_showTerrain) {
        rhi::GraphicsPipelineDesc shadowPipelineDesc;
        shadowPipelineDesc.shaderPath = L"MeshPbr.hlsl";
        shadowPipelineDesc.vertexEntry = L"VsMain";
        shadowPipelineDesc.dsvFormat = kShadowDsvFormat;
        shadowPipelineDesc.layout = rhi::VertexLayout::MeshStandard;
        shadowPipelineDesc.cullMode = D3D12_CULL_MODE_NONE;
        ID3D12PipelineState* shadowPipeline = pipelineCache.GetGraphics(shadowPipelineDesc);
        const auto shadowCb = device.Upload().Allocate(sizeof(MeshConstants), 256);
        if (shadowPipeline != nullptr && shadowCb.IsValid()) {
            const uint32_t shadowResolution = std::max(m_shadowResolutionApplied, 8u);
            XMStoreFloat4x4(&constants.lightViewProjection, LightViewProjection(lightDirection));
            MeshConstants shadowConstants = constants;
            shadowConstants.viewProjection = constants.lightViewProjection;
            std::memcpy(shadowCb.cpu, &shadowConstants, sizeof(shadowConstants));

            PIXBeginEvent(commandList, PIX_COLOR(220, 200, 120), "EditorViewShadow");
            TransitionIfNeeded(commandList, m_shadowMap, D3D12_RESOURCE_STATE_DEPTH_WRITE);
            const D3D12_CPU_DESCRIPTOR_HANDLE shadowDsv = m_shadowMap.dsv.cpu;
            commandList->OMSetRenderTargets(0, nullptr, FALSE, &shadowDsv);
            commandList->ClearDepthStencilView(shadowDsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
            const auto shadowViewport = CD3DX12_VIEWPORT(0.0f, 0.0f, static_cast<float>(shadowResolution),
                                                         static_cast<float>(shadowResolution));
            const auto shadowScissor = CD3DX12_RECT(0, 0, static_cast<LONG>(shadowResolution),
                                                    static_cast<LONG>(shadowResolution));
            commandList->RSSetViewports(1, &shadowViewport);
            commandList->RSSetScissorRects(1, &shadowScissor);
            commandList->SetGraphicsRootSignature(pipelineCache.GlobalRootSignature());
            commandList->SetPipelineState(shadowPipeline);
            commandList->SetGraphicsRootConstantBufferView(1, shadowCb.gpuAddress);
            mesh.Draw(commandList, useTessellation);
            if (placed) {
                if (drawInstances && m_editorShowInstances) drawInstances(commandList, constants.lightViewProjection, true);
                if (drawMeshes) drawMeshes(commandList, constants.lightViewProjection, true);
            }
            TransitionIfNeeded(commandList, m_shadowMap,
                               D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE |
                               D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
            PIXEndEvent(commandList);
            constants.shadowIndex = m_shadowMap.SrvIndex();
            if (placed) {
                // 配置モデルが受ける影も、この 1 枚（本体の m_instanceShadows の 1 枚方式と同じ詰め方）。
                m_instanceShadows.texel = 1.0f / static_cast<float>(shadowResolution);
                m_instanceShadows.count = 1;
                m_instanceShadows.matrices[0] = constants.lightViewProjection;
                m_instanceShadows.indices[0] = constants.shadowIndex;
                m_instanceShadows.biases[0] = constants.shadowBias;
            }
        }
    }
    if (placed) XMStoreFloat4x4(&m_instanceShadows.view, view);

    // --- 地形 --------------------------------------------------------------
    PIXBeginEvent(commandList, PIX_COLOR(80, 200, 120), "EditorViewScene");
    TransitionIfNeeded(commandList, target.sceneColor, D3D12_RESOURCE_STATE_RENDER_TARGET);
    TransitionIfNeeded(commandList, target.materialUv, D3D12_RESOURCE_STATE_RENDER_TARGET);
    TransitionIfNeeded(commandList, target.depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = target.sceneColor.rtv.cpu;
    const D3D12_CPU_DESCRIPTOR_HANDLE dsv = target.depth.dsv.cpu;
    const D3D12_CPU_DESCRIPTOR_HANDLE meshRtvs[] = {rtv, target.materialUv.rtv.cpu};
    commandList->OMSetRenderTargets(_countof(meshRtvs), meshRtvs, FALSE, &dsv);
    const float clearColor[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const float clearUv[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    commandList->ClearRenderTargetView(rtv, clearColor, 0, nullptr);
    commandList->ClearRenderTargetView(target.materialUv.rtv.cpu, clearUv, 0, nullptr);
    commandList->ClearDepthStencilView(dsv, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);
    const auto viewport = CD3DX12_VIEWPORT(0.0f, 0.0f, static_cast<float>(target.width),
                                           static_cast<float>(target.height));
    const auto scissor = CD3DX12_RECT(0, 0, static_cast<LONG>(target.width), static_cast<LONG>(target.height));
    commandList->RSSetViewports(1, &viewport);
    commandList->RSSetScissorRects(1, &scissor);

    const rhi::UploadAllocation cb = device.Upload().Allocate(sizeof(MeshConstants), 256);
    if (cb.IsValid() && m_showTerrain) {
        std::memcpy(cb.cpu, &constants, sizeof(constants));
        commandList->SetGraphicsRootSignature(pipelineCache.GlobalRootSignature());
        commandList->SetPipelineState(meshPipeline);
        commandList->SetGraphicsRootConstantBufferView(1, cb.gpuAddress);
        mesh.Draw(commandList, useTessellation);
    }
    if (placed) {
        // UV バッファには書かないので、シーンカラーだけを束ね直す（本体と同じ）。
        commandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
        XMFLOAT4X4 placedViewProjection;
        XMStoreFloat4x4(&placedViewProjection, viewProjection);
        if (drawInstances && m_editorShowInstances) drawInstances(commandList, placedViewProjection, false);
        if (drawMeshes) drawMeshes(commandList, placedViewProjection, false);
    }
    PIXEndEvent(commandList);

    // --- 背景 --------------------------------------------------------------
    // 大気の合成は通さない。照明に使っている環境（ぼかしたもの）を背景に置き、光の向きと色の手掛かりにする。
    const Environment& environment = GetEnvironment();
    if (environment.IsReady() && IsShadedView(debugView) && sceneLighting) {
        rhi::GraphicsPipelineDesc skyboxPipelineDesc;
        skyboxPipelineDesc.shaderPath = L"Skybox.hlsl";
        skyboxPipelineDesc.vertexEntry = L"VsMain";
        skyboxPipelineDesc.pixelEntry = L"PsMain";
        skyboxPipelineDesc.rtvFormat = kSceneColorFormat;
        skyboxPipelineDesc.dsvFormat = kDepthFormat;
        skyboxPipelineDesc.layout = rhi::VertexLayout::None;
        skyboxPipelineDesc.cullMode = D3D12_CULL_MODE_NONE;
        skyboxPipelineDesc.depthTest = true;
        skyboxPipelineDesc.depthWrite = false;
        ID3D12PipelineState* skyboxPipeline = pipelineCache.GetGraphics(skyboxPipelineDesc);
        const rhi::UploadAllocation skyboxCb = device.Upload().Allocate(sizeof(SkyboxConstants), 256);
        if (skyboxPipeline != nullptr && skyboxCb.IsValid()) {
            PIXBeginEvent(commandList, PIX_COLOR(120, 160, 220), "EditorViewBackground");
            commandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);
            SkyboxConstants skyboxConstants = {};
            XMStoreFloat4x4(&skyboxConstants.inverseViewProjection, XMMatrixInverse(nullptr, viewProjection));
            skyboxConstants.cameraPosition = m_editorCamera.Position();
            skyboxConstants.intensity = EnvironmentIntensity();
            skyboxConstants.environmentIndex = environment.PrefilteredSrvIndex();
            skyboxConstants.mipLevel = std::min(
                kSkyboxBlurMip, static_cast<float>(environment.PrefilteredMipCount() - 1));
            std::memcpy(skyboxCb.cpu, &skyboxConstants, sizeof(skyboxConstants));
            commandList->SetGraphicsRootSignature(pipelineCache.GlobalRootSignature());
            commandList->SetPipelineState(skyboxPipeline);
            commandList->SetGraphicsRootConstantBufferView(1, skyboxCb.gpuAddress);
            commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            commandList->IASetVertexBuffers(0, 0, nullptr);
            commandList->IASetIndexBuffer(nullptr);
            commandList->DrawInstanced(3, 1, 0, 0);
            PIXEndEvent(commandList);
        }
    }

    // --- トーンマップ ------------------------------------------------------
    PIXBeginEvent(commandList, PIX_COLOR(200, 120, 80), "EditorViewTonemap");
    TransitionIfNeeded(commandList, target.sceneColor, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    TransitionIfNeeded(commandList, target.output, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    const TonemapConstants tonemapConstants{
        target.sceneColor.SrvIndex(), target.output.UavIndex(),
        target.width,                 target.height,
        m_exposure.Exposure(),        static_cast<uint32_t>(m_tonemap),
        IsShadedView(debugView) ? 0u : 1u};
    commandList->SetComputeRootSignature(pipelineCache.GlobalRootSignature());
    commandList->SetPipelineState(tonemapPipeline);
    commandList->SetComputeRoot32BitConstants(0, sizeof(tonemapConstants) / sizeof(uint32_t),
                                              &tonemapConstants, 0);
    commandList->Dispatch(rhi::DispatchCount(target.width), rhi::DispatchCount(target.height), 1);
    TransitionIfNeeded(commandList, target.output, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    PIXEndEvent(commandList);
}

// ハイトの範囲の枠（height 0 / 0.5 / 1 の位置）。
//
// トーンマップ後の表示用テクスチャへ、露出を通さない表示色のまま描く
// （ギズモは画面上で一定の明るさに見えるべきもの）。深度は読むだけで書かない。
// ラベル（0.0 / 0.5 / 1.0 の文字）は Application 側の ImGui が重ねる。
void PreviewRenderer::DrawHeightGuideOverlay(rhi::Device& device,
                                             rhi::PipelineCache& pipelineCache,
                                             ID3D12GraphicsCommandList* commandList) {
    if (!m_showHeightGuide) {
        return;
    }
    std::vector<GuideLine> lines;
    lines.reserve(16);  // 矩形 3 枚（12 本）+ 縦の辺 4 本
    const float kHalf = m_planeSize * 0.5f;
    const XMFLOAT2 corners[4] = {{-kHalf, -kHalf}, {kHalf, -kHalf}, {kHalf, kHalf},
                                 {-kHalf, kHalf}};

    // height 0 / 0.5 / 1 の矩形。0.5（基準面）だけ薄くして区別する。
    const float levels[3] = {0.0f, 0.5f, 1.0f};
    const float levelAlphas[3] = {0.78f, 0.43f, 0.78f};
    for (int level = 0; level < 3; ++level) {
        const float y = (levels[level] - 0.5f) * m_displacementScale;
        for (int i = 0; i < 4; ++i) {
            const XMFLOAT2& a = corners[i];
            const XMFLOAT2& b = corners[(i + 1) % 4];
            lines.push_back({XMFLOAT3{a.x, y, a.y}, XMFLOAT3{b.x, y, b.y}, levelAlphas[level]});
        }
    }
    // 四隅の縦の辺（height 0 → 1）。
    for (const XMFLOAT2& corner : corners) {
        lines.push_back({XMFLOAT3{corner.x, -0.5f * m_displacementScale, corner.y},
                         XMFLOAT3{corner.x, 0.5f * m_displacementScale, corner.y}, 0.55f});
    }
    // ImGui のギズモと同じ無彩色（表示色）。
    const float color[3] = {150.0f / 255.0f, 160.0f / 255.0f, 175.0f / 255.0f};
    DrawOverlayLines(device, pipelineCache, commandList, color, lines, "PreviewHeightGuide");
}

void PreviewRenderer::DrawGuideLinesOverlay(rhi::Device& device,
                                            rhi::PipelineCache& pipelineCache,
                                            ID3D12GraphicsCommandList* commandList) {
    if (m_guideLines.empty()) {
        return;
    }
    const float color[3] = {m_guideLineColor.x, m_guideLineColor.y, m_guideLineColor.z};
    DrawOverlayLines(device, pipelineCache, commandList, color, m_guideLines, "PreviewGuideLines");
}

void PreviewRenderer::DrawOverlayLines(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                                       ID3D12GraphicsCommandList* commandList,
                                       const float color[3], const std::vector<GuideLine>& lines,
                                       const char* label) {
    if (lines.empty()) {
        return;
    }
    rhi::GraphicsPipelineDesc pipelineDesc;
    pipelineDesc.shaderPath = L"OverlayLines.hlsl";
    pipelineDesc.vertexEntry = L"VsMain";
    pipelineDesc.pixelEntry = L"PsMain";
    pipelineDesc.rtvFormat = kOutputFormat;
    pipelineDesc.dsvFormat = kDepthFormat;
    pipelineDesc.layout = rhi::VertexLayout::None;
    pipelineDesc.cullMode = D3D12_CULL_MODE_NONE;
    pipelineDesc.depthTest = true;
    pipelineDesc.depthWrite = false;
    pipelineDesc.lineTopology = true;
    pipelineDesc.alphaBlend = true;

    ID3D12PipelineState* pipeline = pipelineCache.GetGraphics(pipelineDesc);
    if (pipeline == nullptr) {
        return;
    }

    PIXBeginEvent(commandList, PIX_COLOR(160, 170, 190), label);

    TransitionIfNeeded(commandList, m_output, D3D12_RESOURCE_STATE_RENDER_TARGET);
    // DoF が有効なフレームでは深度が SRV になっている。DSV として束ね直す
    // （書き込みは PSO 側で無効にしてある）。
    TransitionIfNeeded(commandList, m_depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);

    const D3D12_CPU_DESCRIPTOR_HANDLE rtv = m_output.rtv.cpu;
    const D3D12_CPU_DESCRIPTOR_HANDLE dsv = m_depth.dsv.cpu;
    commandList->OMSetRenderTargets(1, &rtv, FALSE, &dsv);

    commandList->SetGraphicsRootSignature(pipelineCache.GlobalRootSignature());
    commandList->SetPipelineState(pipeline);
    commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
    commandList->IASetVertexBuffers(0, 0, nullptr);
    commandList->IASetIndexBuffer(nullptr);

    // 定数バッファは 128 端点（64 本）まで。超えるぶんは分けて流す。
    constexpr size_t kLinesPerBatch = kOverlayLineMaxVertices / 2;
    for (size_t begin = 0; begin < lines.size(); begin += kLinesPerBatch) {
        const size_t end = std::min(lines.size(), begin + kLinesPerBatch);
        const rhi::UploadAllocation cb =
            device.Upload().Allocate(sizeof(OverlayLineConstants), 256);
        if (!cb.IsValid()) {
            break;
        }
        OverlayLineConstants constants = {};
        XMStoreFloat4x4(&constants.viewProjection,
                        XMMatrixMultiply(m_camera.ViewMatrix(), m_camera.ProjectionMatrix()));
        constants.color[0] = color[0];
        constants.color[1] = color[1];
        constants.color[2] = color[2];
        constants.color[3] = 1.0f;
        uint32_t count = 0;
        for (size_t i = begin; i < end; ++i) {
            const GuideLine& line = lines[i];
            constants.positions[count++] = XMFLOAT4{line.a.x, line.a.y, line.a.z, line.alpha};
            constants.positions[count++] = XMFLOAT4{line.b.x, line.b.y, line.b.z, line.alpha};
        }
        std::memcpy(cb.cpu, &constants, sizeof(constants));
        commandList->SetGraphicsRootConstantBufferView(1, cb.gpuAddress);
        commandList->DrawInstanced(count, 1, 0, 0);
        ++m_stats.drawCalls;
        m_stats.vertices += count;
    }

    PIXEndEvent(commandList);
}

}  // namespace tg::renderer
