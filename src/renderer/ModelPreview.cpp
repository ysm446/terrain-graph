#include "renderer/ModelPreview.h"

#include <pix3.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <array>
#include "renderer/InstanceCulling.h"
namespace tg::renderer {
namespace {
constexpr uint32_t kOutputSize = 512;
constexpr float kPi = 3.14159265358979f;
// ModelPreview.hlsl と一致させる。
struct ModelConstants {
    uint32_t baseColorIndex, normalIndex, roughnessIndex, metallicIndex;
    uint32_t aoIndex, mapChannels, flipNormalGreen, irradianceIndex;
    uint32_t prefilteredIndex, brdfLutIndex, prefilteredMipCount, tonemapMode;
    float baseColorTint[3];
    float roughnessValue;
    float metallicValue, aoValue, colorAdjust[2];
    float brightness, ambientLow, ambientHigh, alphaCutoff;
    float cameraPosition[3];
    float exposure;
    float lightDirection[3];
    float lightIlluminance;
    float lightColor[3];
    float iblIntensity;
    DirectX::XMFLOAT4X4 viewProjection;
    uint32_t points, rows, visibleIndices, seed;
    float weightStart, weightEnd, scaleMin, scaleMax;
    float pivot[3], modelSize;
    float align, offset; uint32_t usePointSize, sceneMode;
    SceneShadowData shadows;
    AtmosphereSettings atmosphere;
    uint32_t cloudNoiseIndex, atmosphericMode, clearIrradianceIndex;
    float ambientOcclusion;
    // 可視リストの区画の先頭（インスタンス描画）。SV_InstanceID は StartInstance を含まないので定数で渡す。
    uint32_t visibleOffset;
    uint32_t lodView;  // 真ならベースカラーのマップを使わず、ティントを段の色にする
    uint32_t impostorColor, impostorNormal;
    float impostorCenter[3], impostorRadius;
    uint32_t impostorFrames, impostorFullSphere, impostorShadow;
    uint32_t impostorVariation;  // 色むらを受ける割合のアトラス。無効なら全画素 1
    // 色むら（ColorVariation）。pointAttributes は点の属性で、無効なら中立。
    uint32_t pointAttributes;
    float variationJitter;
    // 不透明度のマップ（切り抜き用）と読むチャンネル。無ければベースカラーのアルファを使う。
    uint32_t opacityIndex, opacityChannel;
    // 色相（ラジアン）, 彩度, 明度, 未使用。variationLow[3] だけは点の「大きさ」の属性で縮める割合、
    // variationHigh[3] は一様な環境光（正なら環境マップの代わりに使う）。
    float variationLow[4], variationHigh[4];
    float translucency[4];  // 裏から当たった光が表へ抜ける割合（リニア）。w は未使用
    SceneLamps lamps;
};
static_assert(sizeof(ModelConstants) == 1200);

// インポスターに掛ける色むらの応え方。焼き込み（Impostor.cpp）が重みを 1 にするのと同じ
// 「色むらを持つマテリアル」のうち、LOD0 で先に現れるもの。無ければ何もしない設定。
compositor::ColorVariation ImpostorColorVariation(const ModelAsset& model,
                                                  const compositor::MaterialLibrary& materials) {
    if (model.geometry && !model.geometry->lods.empty())
        for (const auto& part : model.geometry->lods[0].parts) {
            const auto* material = part.slot < model.materials.size() ? materials.Find(model.materials[part.slot]) : nullptr;
            if (material && !material->colorVariation.IsIdentity()) return material->colorVariation;
        }
    return {};
}

// インポスターの透ける光。色むらと同じく、LOD0 で先に現れる透けるマテリアルの設定を使う。
const compositor::MaterialAsset* ImpostorTranslucentMaterial(const ModelAsset& model,
                                                             const compositor::MaterialLibrary& materials) {
    if (model.geometry && !model.geometry->lods.empty())
        for (const auto& part : model.geometry->lods[0].parts) {
            const auto* material = part.slot < model.materials.size() ? materials.Find(model.materials[part.slot]) : nullptr;
            if (material && material->translucency > 0.0f) return material;
        }
    return nullptr;
}

void FillTranslucency(ModelConstants& constants, const compositor::MaterialAsset* asset) {
    if (asset == nullptr) return;
    constants.translucency[0] = asset->translucencyColor.x * asset->translucency;
    constants.translucency[1] = asset->translucencyColor.y * asset->translucency;
    constants.translucency[2] = asset->translucencyColor.z * asset->translucency;
}

// 色むらの設定を定数へ写す。点の属性が無い描画（モデルのプレビュー）では中立になる。
void FillColorVariation(ModelConstants& constants, const compositor::ColorVariation& variation,
                        uint32_t pointAttributes) {
    constants.pointAttributes = pointAttributes;
    constants.variationJitter = variation.jitter;
    constants.variationLow[0] = variation.lowHueDegrees * (kPi / 180.0f);
    constants.variationLow[1] = variation.lowSaturation;
    constants.variationLow[2] = variation.lowBrightness;
    constants.variationHigh[0] = variation.highHueDegrees * (kPi / 180.0f);
    constants.variationHigh[1] = variation.highSaturation;
    constants.variationHigh[2] = variation.highBrightness;
}

// モデルの外形がちょうど収まる既定の視点へ合わせる（プレビューの「全体を表示」とサムネイルで共通）。
void FrameGeometry(Camera& camera, const ModelGeometry& geometry) {
    using namespace DirectX;
    const XMVECTOR lo = XMLoadFloat3(&geometry.minimum), hi = XMLoadFloat3(&geometry.maximum);
    XMFLOAT3 center;
    XMStoreFloat3(&center, XMVectorScale(XMVectorAdd(lo, hi), 0.5f));
    const float radius = std::max(0.0001f, XMVectorGetX(XMVector3Length(XMVectorSubtract(hi, lo))) * 0.5f);
    camera.SetViewportSize(kOutputSize, kOutputSize);
    camera.SetSceneRadius(radius);
    camera.Frame(center, radius);
}

// インポスターの画像と撮った球を定数へ写す（配置のインポスター段と、プレビューの確認表示で共通）。
void FillImpostor(ModelConstants& constants, const ImpostorTextures& impostor) {
    constants.aoValue = 1.0f;
    constants.impostorColor = impostor.color.SrvIndex();
    constants.impostorNormal = impostor.normal.SrvIndex();
    constants.impostorCenter[0] = impostor.center.x;
    constants.impostorCenter[1] = impostor.center.y;
    constants.impostorCenter[2] = impostor.center.z;
    constants.impostorRadius = impostor.radius;
    constants.impostorFrames = impostor.settings.frames;
    constants.impostorFullSphere = impostor.settings.fullSphere ? 1u : 0u;
}

}  // namespace
void ModelPreview::Destroy(rhi::Device& device) {
    for (auto& mesh : m_meshes) mesh.Release(device);
    m_meshes.clear();
    m_geometry.reset();
    m_ready = false;
    m_impostorLevel = false;
    device.DeferRelease(m_impostorIndices);
    m_parts.clear();
    m_lodFirstPart.clear();
    m_segmentFirstArgument.clear();
    device.DeferRelease(m_output);
    device.DeferRelease(m_thumbnail);
    device.DeferRelease(m_depth);
    device.DeferRelease(m_visibleInstances);
    device.DeferRelease(m_indirectArguments);
    device.DeferRelease(m_statCounters);
    for (auto& readback : m_statReadback) device.DeferRelease(readback);
    for (auto& fence : m_statFence) fence = 0;
    m_statFrame = m_statCollected = 0;
    m_instanceStats = {};
    device.Defer(m_drawSignature);
    m_drawSignature.Reset();
}
void ModelPreview::ResetView() {
    m_camera.Reset();
    FrameView();
}
void ModelPreview::FocusView() {
    if (!m_geometry) return;
    using namespace DirectX;
    XMFLOAT3 center;
    XMStoreFloat3(&center, XMVectorScale(XMVectorAdd(XMLoadFloat3(&m_geometry->minimum),
                                                   XMLoadFloat3(&m_geometry->maximum)), 0.5f));
    m_camera.Focus(center);
}
void ModelPreview::FrameView() {
    if (!m_geometry) return;
    FrameGeometry(m_camera, *m_geometry);
}
bool ModelPreview::Prepare(rhi::Device& device, const ModelAsset& asset, int lod, bool impostorLevel, bool keepView) {
    if (!asset.geometry) {
        if (m_geometry) Destroy(device);
        return false;
    }
    const size_t lodCount = asset.geometry->lods.size();
    const bool all = lod == kAllLods;
    if (!all) lod = std::clamp(lod, 0, static_cast<int>(lodCount) - 1);
    impostorLevel = impostorLevel && all;
    if (m_ready && m_geometry == asset.geometry && m_requestedLod == lod && m_requestedImpostor == impostorLevel)
        return true;
    for (auto& mesh : m_meshes) mesh.Release(device);
    m_meshes.clear();
    m_parts.clear();
    m_lodFirstPart.clear();
    m_segmentFirstArgument.clear();
    const bool resetView = m_geometry != asset.geometry && !(keepView && m_geometry);
    m_geometry = asset.geometry;
    m_ready = false;
    m_requestedLod = lod;
    m_requestedImpostor = impostorLevel;
    m_impostorLevel = impostorLevel;
    m_firstLod = all ? 0 : static_cast<size_t>(lod);
    const size_t lastLod = all ? std::min(lodCount, kMaxInstanceLods - (impostorLevel ? 1 : 0)) : m_firstLod + 1;
    for (size_t level = m_firstLod; level < lastLod; ++level) {
        m_lodFirstPart.push_back(m_meshes.size());
        for (const auto& part : m_geometry->lods[level].parts) {
            m_meshes.emplace_back();
            if (!m_meshes.back().Create(device, part.mesh, L"ModelPreviewMesh")) return false;
            m_parts.push_back({static_cast<uint32_t>(level - m_firstLod), part.slot});
        }
    }
    if (impostorLevel) {
        // インポスター段は四角形 1 枚。頂点は SV_VertexID から作るのでインデックスだけ持つ。
        m_lodFirstPart.push_back(m_meshes.size());
        m_parts.push_back({static_cast<uint32_t>(lastLod - m_firstLod), kImpostorSlot});
        if (!m_impostorIndices.IsValid()) {
            constexpr uint32_t kIndices[6] = {0, 1, 2, 3, 4, 5};
            if (!device.Allocator().CreateUploadBuffer(sizeof(kIndices), L"ImpostorIndices", m_impostorIndices)) return false;
            void* mapped = nullptr;
            const D3D12_RANGE none{0, 0};
            if (!TG_CHECK_HR(m_impostorIndices.resource->Map(0, &none, &mapped))) return false;
            std::memcpy(mapped, kIndices, sizeof(kIndices));
            m_impostorIndices.resource->Unmap(0, nullptr);
            m_impostorIndexView = {m_impostorIndices.GpuAddress(), sizeof(kIndices), DXGI_FORMAT_R32_UINT};
        }
    }
    m_lodFirstPart.push_back(m_parts.size());
    // 区画ごとの描画引数。区画 s の段は s % L、各段のパーツ数ぶん並べる。
    const size_t lods = LodCount();
    uint32_t argument = 0;
    for (size_t segment = 0; segment < SegmentCount(); ++segment) {
        const size_t level = segment % lods;
        m_segmentFirstArgument.push_back(argument);
        argument += static_cast<uint32_t>(m_lodFirstPart[level + 1] - m_lodFirstPart[level]);
    }
    m_ready = true;
    if (resetView) ResetView();
    return true;
}
bool ModelPreview::CullInstances(rhi::Device& device, rhi::PipelineCache& cache,
                                 ID3D12GraphicsCommandList* list, const ModelAsset& model,
                                 const ModelInstanceDraw& draw) {
    if (!draw.count || m_meshes.empty()) return false;
    auto* cull = cache.GetCompute(L"InstanceCulling.hlsl", L"CsCull");
    auto* finish = cache.GetCompute(L"InstanceCulling.hlsl", L"CsFinish");
    auto* accumulate = cache.GetCompute(L"InstanceCulling.hlsl", L"CsAccumulate");
    if (!cull || !finish || !accumulate) return false;
    if (!m_statCounters.IsValid() &&
        !device.Allocator().CreateStructuredBuffer(kStatSlots,sizeof(uint32_t),L"InstanceStats",m_statCounters,true)) return false;
    const uint32_t frame = device.FrameIndex();
    if (!m_statReadback[frame].IsValid() &&
        !device.Allocator().CreateReadbackBuffer(kStatSlots*sizeof(uint32_t),L"InstanceStatsReadback",m_statReadback[frame])) return false;
    if (!m_drawSignature) {
        D3D12_INDIRECT_ARGUMENT_DESC argument{};
        argument.Type = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
        D3D12_COMMAND_SIGNATURE_DESC desc{};
        desc.ByteStride = sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
        desc.NumArgumentDescs = 1; desc.pArgumentDescs = &argument;
        if (!TG_CHECK_HR(device.GetDevice()->CreateCommandSignature(&desc,nullptr,IID_PPV_ARGS(&m_drawSignature)))) return false;
    }
    const size_t lods = LodCount(), segments = SegmentCount();
    // 区画ごとに候補数ぶんの枠を取る。要素は（元ID, 切り替えの進み具合）。
    const uint64_t visibleCount = uint64_t(draw.count) * segments;
    constexpr uint32_t kVisibleStride = sizeof(uint32_t) * 2;
    if (m_visibleInstances.sizeInBytes < visibleCount * kVisibleStride) {
        device.DeferRelease(m_visibleInstances);
        if (!device.Allocator().CreateStructuredBuffer(static_cast<uint32_t>(visibleCount),kVisibleStride,L"VisibleInstances",m_visibleInstances,true)) return false;
    }
    uint32_t argumentCount = 0;
    for (size_t segment = 0; segment < segments; ++segment) {
        const size_t level = segment % lods;
        argumentCount += static_cast<uint32_t>(m_lodFirstPart[level + 1] - m_lodFirstPart[level]);
    }
    const uint64_t argumentBytes = uint64_t(argumentCount)*sizeof(D3D12_DRAW_INDEXED_ARGUMENTS);
    if (m_indirectArguments.sizeInBytes != argumentBytes) {
        device.DeferRelease(m_indirectArguments);
        if (!device.Allocator().CreateStructuredBuffer(argumentCount,sizeof(D3D12_DRAW_INDEXED_ARGUMENTS),L"InstanceArguments",m_indirectArguments,true)) return false;
    }
    const auto upload = device.Upload().Allocate(argumentBytes,16);
    if (!upload.IsValid()) return false;
    auto* arguments = static_cast<D3D12_DRAW_INDEXED_ARGUMENTS*>(upload.cpu);
    for (size_t segment = 0, index = 0; segment < segments; ++segment) {
        const size_t level = segment % lods;
        for (size_t part = m_lodFirstPart[level]; part < m_lodFirstPart[level + 1]; ++part)
            arguments[index++] = {PartIndexCount(part),0,0,0,0};
    }
    struct CullConstants {
        std::array<DirectX::XMFLOAT4,6> planes;
        uint32_t points, visible, arguments, count;
        uint32_t seed, argumentCount; float weightStart, weightEnd;
        float scaleMin, scaleMax, modelSize, radius;
        DirectX::XMFLOAT3 camera; float maxDistance;
        float offset; uint32_t usePointSize; uint32_t lodCount; float fadeBand;
        float lodStart[kMaxInstanceLods];
        uint32_t segmentFirst[kMaxInstanceLods * 2];
        uint32_t segmentCount, statCounters, statOffset; float sizeShrink;
        uint32_t attributes; uint32_t padding[3]{};
    } constants{};
    static_assert(sizeof(CullConstants)==256);
    constants.sizeShrink = draw.sizeShrink; constants.attributes = draw.attributes;
    constants.planes = InstanceFrustumPlanes(draw.viewProjection);
    constants.points = draw.points; constants.visible = m_visibleInstances.uav.index;
    constants.arguments = m_indirectArguments.uav.index; constants.count = draw.count;
    constants.seed = draw.seed; constants.argumentCount = argumentCount;
    constants.weightStart = draw.weightStart; constants.weightEnd = draw.weightEnd;
    constants.scaleMin = draw.scaleMin; constants.scaleMax = draw.scaleMax;
    const auto& lo = m_geometry->minimum; const auto& hi = m_geometry->maximum;
    const float x = (hi.x-lo.x)*0.5f, y = hi.y-lo.y, z = (hi.z-lo.z)*0.5f;
    constants.modelSize = std::max({x*2,y,z*2,0.0001f});
    constants.radius = std::sqrt(x*x+y*y+z*z);
    constants.camera = draw.cameraPosition; constants.maxDistance = draw.maxDistance;
    constants.offset = draw.offset; constants.usePointSize = draw.exactPlacement ? 2u : (draw.usePointSize ? 1u : 0u);
    constants.lodCount = static_cast<uint32_t>(lods);
    // 影は硬く切り替える（重ね合わせの区画を描かない）。
    constants.fadeBand = draw.shadow ? 0.0f : std::max(draw.fadeBand, 0.0f);
    // インポスター段はモデルの最後のメッシュ段の次（メッシュ段を詰めて省いた段があっても同じ距離）。
    for (size_t level = 1; level < lods; ++level) {
        const bool impostor = m_impostorLevel && level + 1 == lods;
        const size_t modelLevel = impostor ? m_geometry->lods.size() : m_firstLod + level;
        constants.lodStart[level] = LodStartDistance(model, modelLevel, draw.fovY) * std::max(draw.lodBias, 0.0f);
    }
    for (size_t segment = 0; segment < segments; ++segment)
        constants.segmentFirst[segment] = m_segmentFirstArgument[segment];
    constants.segmentCount = static_cast<uint32_t>(segments);
    constants.statCounters = m_statCounters.uav.index;
    constants.statOffset = draw.shadow ? kMaxInstanceLods * 2 : 0;
    const auto cb = device.Upload().Allocate(sizeof(constants),256);
    if (!cb.IsValid()) return false;
    std::memcpy(cb.cpu,&constants,sizeof(constants));
    PIXBeginEvent(list, PIX_COLOR(120,200,200), "CullModelInstances");
    // フレームの最初の使用で集計を 0 に戻す。
    if (m_statFrame != device.NextFenceValue()) {
        const auto zeros = device.Upload().Allocate(kStatSlots*sizeof(uint32_t),16);
        if (!zeros.IsValid()) { PIXEndEvent(list); return false; }
        std::memset(zeros.cpu,0,kStatSlots*sizeof(uint32_t));
        rhi::TransitionIfNeeded(list, m_statCounters, D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyBufferRegion(m_statCounters.resource.Get(),0,zeros.resource,zeros.offset,kStatSlots*sizeof(uint32_t));
        m_statFrame = device.NextFenceValue();
    }
    rhi::TransitionIfNeeded(list, m_indirectArguments, D3D12_RESOURCE_STATE_COPY_DEST);
    list->CopyBufferRegion(m_indirectArguments.resource.Get(),0,upload.resource,upload.offset,argumentBytes);
    rhi::TransitionIfNeeded(list, m_indirectArguments, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    rhi::TransitionIfNeeded(list, m_visibleInstances, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    list->SetComputeRootSignature(cache.GlobalRootSignature());
    list->SetComputeRootConstantBufferView(1,cb.gpuAddress);
    list->SetPipelineState(cull); list->Dispatch((draw.count+63)/64,1,1);
    const auto barrier = CD3DX12_RESOURCE_BARRIER::UAV(nullptr);
    list->ResourceBarrier(1,&barrier);
    // 区画の先頭の件数を、同じ区画の他のパーツへ写す。
    if (argumentCount > segments) {
        list->SetPipelineState(finish); list->Dispatch((argumentCount+63)/64,1,1);
        list->ResourceBarrier(1,&barrier);
    }
    // 区画ごとの件数を足し込み、このフレームの読み戻し先へ写す（後の使用で上書きされ、最後が合計）。
    if (draw.countStats) {
        rhi::TransitionIfNeeded(list, m_statCounters, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->SetPipelineState(accumulate); list->Dispatch(1,1,1);
        rhi::TransitionIfNeeded(list, m_statCounters, D3D12_RESOURCE_STATE_COPY_SOURCE);
        list->CopyBufferRegion(m_statReadback[frame].resource.Get(),0,m_statCounters.resource.Get(),0,kStatSlots*sizeof(uint32_t));
        m_statFence[frame] = device.NextFenceValue();
        m_statLodCount[frame] = lods;
    }
    rhi::TransitionIfNeeded(list, m_visibleInstances, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    rhi::TransitionIfNeeded(list, m_indirectArguments, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT);
    PIXEndEvent(list);
    return true;
}

void ModelPreview::CollectInstanceStats(rhi::Device& device) {
    // 完了したうち最も新しいフレームを読む。
    const uint64_t completed = device.CompletedFenceValue();
    int newest = -1;
    for (uint32_t i = 0; i < rhi::kFrameCount; ++i)
        if (m_statFence[i] && m_statFence[i] <= completed && m_statFence[i] > m_statCollected &&
            (newest < 0 || m_statFence[i] > m_statFence[newest]))
            newest = static_cast<int>(i);
    if (newest < 0) return;
    m_statCollected = m_statFence[newest];
    const size_t lods = m_statLodCount[newest];
    if (lods != LodCount() || !lods) return;
    uint32_t counts[kStatSlots] = {};
    void* mapped = nullptr;
    const D3D12_RANGE range{0,sizeof(counts)};
    if (!TG_CHECK_HR(m_statReadback[newest].resource->Map(0,&range,&mapped))) return;
    std::memcpy(counts,mapped,sizeof(counts));
    const D3D12_RANGE written{0,0};
    m_statReadback[newest].resource->Unmap(0,&written);
    InstanceStats stats;
    const size_t segments = SegmentCount();
    for (size_t pass = 0; pass < 2; ++pass)
        for (size_t segment = 0; segment < segments; ++segment) {
            const size_t level = segment % lods;
            const uint64_t instances = counts[pass*kMaxInstanceLods*2+segment];
            uint64_t indices = 0;
            for (size_t part = m_lodFirstPart[level]; part < m_lodFirstPart[level+1]; ++part)
                indices += PartIndexCount(part);
            stats.vertices += instances*indices;
            stats.triangles += instances*(indices/3);
            if (pass == 0 && m_firstLod + level < kMaxInstanceLods) stats.instances[m_firstLod+level] += instances;
        }
    m_instanceStats = stats;
}

uint32_t ModelPreview::Render(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                          ID3D12GraphicsCommandList* commandList, const ModelAsset& model,
                          const compositor::MaterialLibrary& materials,
                          const compositor::TextureLibrary& textures,
                          const Environment& environment, float iblIntensity,
                          const LightSettings& light, float exposure, TonemapMode tonemap, const ModelInstanceDraw* instances,
                          const ImpostorTextures* impostor, bool thumbnail) {
    if (!m_geometry || !m_ready) return 0;
    // 描く先と視点。サムネイルは決まった向き（全体が入る既定の視点）で別の画像へ描き、
    // プレビューで回した視点には引きずられない。
    rhi::GpuTexture& output = thumbnail ? m_thumbnail : m_output;
    Camera thumbnailCamera;
    if (thumbnail) {
        thumbnailCamera.Reset();
        FrameGeometry(thumbnailCamera, *m_geometry);
    }
    const Camera& camera = thumbnail ? thumbnailCamera : m_camera;
    // パーツのマテリアルごとに PSO を選ぶ。アルファ抜きは早期深度テストが効きにくいので、
    // 使うパーツだけ clip 付きの PS にする。影は不透明なら PS なしの深度だけで描く。
    // GetGraphics はキーの文字列を組み立てて引くので、パーツ×区画ごとに呼ばず、
    // この描画で最初に使うときに 1 回だけ引いて配列に持つ（変種は cutout | twoSided << 1 | fade << 2 の 8 通り）。
    std::array<ID3D12PipelineState*, 8> meshPipelines{};
    std::array<bool, 8> meshPipelineResolved{};
    const auto pipelineFor = [&](bool cutout, bool twoSided, bool fade) {
        const size_t variant = (cutout ? 1u : 0u) | (twoSided ? 2u : 0u) | (fade ? 4u : 0u);
        if (!meshPipelineResolved[variant]) {
            meshPipelineResolved[variant] = true;
            rhi::GraphicsPipelineDesc desc;
            desc.shaderPath = L"ModelPreview.hlsl";
            desc.vertexEntry = L"VsMain";
            desc.pixelEntry = L"PsMain";
            desc.layout = rhi::VertexLayout::MeshStandard;
            desc.rtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.dsvFormat = DXGI_FORMAT_D32_FLOAT;
            desc.cullMode = twoSided ? D3D12_CULL_MODE_NONE : D3D12_CULL_MODE_BACK;
            if (instances) {
                desc.rtvFormat = instances->shadow ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R16G16B16A16_FLOAT;
                if (instances->shadow) desc.pixelEntry = cutout ? L"PsShadow" : L"";
                else if (fade) desc.pixelEntry = L"PsDither";
                desc.cullMode = D3D12_CULL_MODE_NONE;
            }
            meshPipelines[variant] = pipelineCache.GetGraphics(desc);
        }
        return meshPipelines[variant];
    };
    if (!pipelineFor(false, false, false)) return 0;
    // インポスターの変種は fade の 2 通り（影かどうかはこの描画で固定）。
    std::array<ID3D12PipelineState*, 2> impostorPipelines{};
    std::array<bool, 2> impostorPipelineResolved{};
    if (!instances) {
    if (!output.IsValid()) {
        rhi::TextureDesc target;
        target.width = kOutputSize;
        target.height = kOutputSize;
        target.allowRenderTarget = true;
        // 背景は透明（アルファ 0）。サムネイルでは一覧の地の色が透け、モデルだけが見える。
        // 色は暗いままにしておく（縮小で縁の画素に混ざるので、明るいと縁が白く浮く）。
        target.clearColor[0] = target.clearColor[1] = target.clearColor[2] = 0.025f;
        target.clearColor[3] = 0.0f;
        target.debugName = thumbnail ? L"ModelThumbnail" : L"ModelPreview";
        if (!device.Allocator().CreateTexture2D(target, output)) return 0;
    }
    if (!m_depth.IsValid()) {
        rhi::TextureDesc depth;
        depth.width = kOutputSize;
        depth.height = kOutputSize;
        depth.format = DXGI_FORMAT_D32_FLOAT;
        depth.allowDepthStencil = true;
        depth.createSrv = false;
        depth.debugName = L"ModelPreviewDepth";
        if (!device.Allocator().CreateTexture2D(depth, m_depth)) return 0;
    }
    PIXBeginEvent(commandList, PIX_COLOR(120, 200, 200), "ModelPreview");
    rhi::TransitionIfNeeded(commandList, output, D3D12_RESOURCE_STATE_RENDER_TARGET);
    rhi::TransitionIfNeeded(commandList, m_depth, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    const float clear[4] = {0.025f, 0.025f, 0.025f, 0};
    commandList->ClearRenderTargetView(output.rtv.cpu, clear, 0, nullptr);
    commandList->ClearDepthStencilView(m_depth.dsv.cpu, D3D12_CLEAR_FLAG_DEPTH, 1, 0, 0, nullptr);
    commandList->OMSetRenderTargets(1, &output.rtv.cpu, FALSE, &m_depth.dsv.cpu);
    const D3D12_VIEWPORT viewport = {0, 0, float(kOutputSize), float(kOutputSize), 0, 1};
    const D3D12_RECT scissor = {0, 0, kOutputSize, kOutputSize};
    commandList->RSSetViewports(1, &viewport);
    commandList->RSSetScissorRects(1, &scissor);
    } else {
        PIXBeginEvent(commandList, PIX_COLOR(120, 200, 200), "ModelInstances");
    }
    if (instances && !CullInstances(device, pipelineCache, commandList, model, *instances)) { PIXEndEvent(commandList); return 0; }
    commandList->SetGraphicsRootSignature(pipelineCache.GlobalRootSignature());
    ID3D12PipelineState* current = nullptr;
    uint32_t drawCalls = 0;
    // カメラ・ライト・環境。メッシュとインポスターで共通なので 1 回だけ組み、パーツごとに写す。
    ModelConstants sceneConstants = {};
    sceneConstants.pointAttributes = sceneConstants.impostorVariation = sceneConstants.opacityIndex = compositor::kInvalidTextureIndex;
    {
        ModelConstants& constants = sceneConstants;
        const auto position = camera.Position();
        std::memcpy(constants.cameraPosition, &position, sizeof(position));
        DirectX::XMStoreFloat4x4(
            &constants.viewProjection,
            DirectX::XMMatrixTranspose(camera.ViewMatrix() * camera.ProjectionMatrix()));
        const DirectX::XMFLOAT3 lightDirection = light.Direction();
        constants.lightDirection[0] = lightDirection.x;
        constants.lightDirection[1] = lightDirection.y;
        constants.lightDirection[2] = lightDirection.z;
        constants.lightIlluminance = light.illuminance;
        constants.lightColor[0] = light.color.x;
        constants.lightColor[1] = light.color.y;
        constants.lightColor[2] = light.color.z;

        const bool hasEnvironment = environment.IsReady();
        constants.iblIntensity = hasEnvironment ? iblIntensity : 0.0f;
        constants.irradianceIndex =
            hasEnvironment ? environment.IrradianceSrvIndex() : compositor::kInvalidTextureIndex;
        constants.prefilteredIndex = environment.PrefilteredSrvIndex();
        constants.brdfLutIndex = environment.BrdfLutSrvIndex();
        constants.prefilteredMipCount = environment.PrefilteredMipCount();
        constants.exposure = exposure;
        constants.tonemapMode = static_cast<uint32_t>(tonemap);
        if (instances) {
            // 配置では視点が描画の指定で決まる。
            DirectX::XMStoreFloat4x4(&constants.viewProjection,
                DirectX::XMMatrixTranspose(DirectX::XMLoadFloat4x4(&instances->viewProjection)));
            std::memcpy(constants.cameraPosition, &instances->cameraPosition, sizeof(constants.cameraPosition));
            // 配置の指定のうち、パーツにも区画にも依らない値。影・雲影の入力（合わせて 700 バイト超）を
            // 含むので、パーツ × 区画ごとに詰め直さず、ここで 1 回だけ詰める。
            const auto& draw = *instances;
            constants.points = draw.points; constants.rows = draw.rows;
            constants.visibleIndices = m_visibleInstances.srv.index; constants.seed = draw.seed;
            constants.scaleMin = draw.scaleMin; constants.scaleMax = draw.scaleMax;
            constants.align = draw.align; constants.offset = draw.offset;
            constants.usePointSize = draw.exactPlacement ? 2u : (draw.usePointSize ? 1u : 0u); constants.sceneMode = 1;
            constants.shadows = draw.shadows;
            constants.lamps = draw.lamps;
            constants.atmosphere = draw.atmosphere;
            constants.cloudNoiseIndex = draw.cloudNoiseIndex;
            constants.atmosphericMode = draw.atmosphericMode;
            constants.clearIrradianceIndex = draw.ambient.clearIrradianceIndex;
            constants.ambientLow = draw.ambient.low;
            constants.ambientHigh = draw.ambient.high;
            constants.ambientOcclusion = draw.ambient.occlusion;
            const auto& lo = m_geometry->minimum; const auto& hi = m_geometry->maximum;
            constants.pivot[0] = (lo.x+hi.x)*0.5f; constants.pivot[1] = lo.y; constants.pivot[2] = (lo.z+hi.z)*0.5f;
            constants.modelSize = std::max({hi.x-lo.x,hi.y-lo.y,hi.z-lo.z,0.0001f});
            constants.variationLow[3] = draw.sizeShrink;
            constants.variationHigh[3] = draw.uniformAmbient;
        }
    }
    // LOD の色分け表示。ベースカラーを段の色にする（メッシュ段とインポスター段で共通）。
    const auto applyLodTint = [&](ModelConstants& constants, size_t part) {
        const size_t lod = std::min<size_t>(m_firstLod + m_parts[part].lod, std::size(kLodDebugColors) - 1);
        constants.lodView = 1;
        constants.baseColorTint[0] = kLodDebugColors[lod].x;
        constants.baseColorTint[1] = kLodDebugColors[lod].y;
        constants.baseColorTint[2] = kLodDebugColors[lod].z;
    };
    // インポスターは 1 枚に全パーツを焼くので、色むらの応え方は 1 つ（焼いたときに
    // 色むらを持っていたマテリアルの先頭）。マテリアル表を引くので描画ごとに求めず 1 回にする。
    const compositor::ColorVariation impostorVariation =
        impostor ? ImpostorColorVariation(model, materials) : compositor::ColorVariation{};
    const compositor::MaterialAsset* impostorTranslucent = impostor ? ImpostorTranslucentMaterial(model, materials) : nullptr;
    // segment / argument はインスタンス描画のときだけ使う。fade は切り替え中の区画。
    // インポスター段の 1 回の描画（配置のときだけ）。影パスでは光源へ向けた板で深度だけを書く。
    const auto drawImpostor = [&](size_t i, bool fade, size_t segment, size_t argument) {
        if (!impostor) return;
        const bool shadow = instances->shadow;
        const size_t variant = fade ? 1 : 0;
        if (!impostorPipelineResolved[variant]) {
            impostorPipelineResolved[variant] = true;
            rhi::GraphicsPipelineDesc desc;
            desc.shaderPath = L"ModelPreview.hlsl";
            desc.vertexEntry = L"VsImpostor";
            desc.pixelEntry = shadow ? L"PsImpostorShadow" : fade ? L"PsImpostorDither" : L"PsImpostor";
            desc.rtvFormat = shadow ? DXGI_FORMAT_UNKNOWN : DXGI_FORMAT_R16G16B16A16_FLOAT;
            desc.dsvFormat = DXGI_FORMAT_D32_FLOAT;
            desc.cullMode = D3D12_CULL_MODE_NONE;
            impostorPipelines[variant] = pipelineCache.GetGraphics(desc);
        }
        auto* pipeline = impostorPipelines[variant];
        const auto cb = device.Upload().Allocate(sizeof(ModelConstants), 256);
        if (!pipeline || !cb.IsValid()) return;
        if (pipeline != current) {
            commandList->SetPipelineState(pipeline);
            current = pipeline;
        }
        const auto& draw = *instances;
        ModelConstants constants = sceneConstants;
        constants.visibleOffset = static_cast<uint32_t>(segment * draw.count);
        if (draw.lodView) applyLodTint(constants, i);
        FillImpostor(constants, *impostor);
        constants.impostorShadow = shadow ? 1u : 0u;
        constants.impostorVariation = impostor->variation.IsValid() ? impostor->variation.SrvIndex()
                                                                    : compositor::kInvalidTextureIndex;
        // 受ける画素は重みのアトラスで絞る。
        FillTranslucency(constants, impostorTranslucent);
        FillColorVariation(constants, impostorVariation, draw.attributes);
        std::memcpy(cb.cpu, &constants, sizeof(constants));
        commandList->SetGraphicsRootConstantBufferView(1, cb.gpuAddress);
        commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        commandList->IASetIndexBuffer(&m_impostorIndexView);
        commandList->ExecuteIndirect(m_drawSignature.Get(), 1, m_indirectArguments.resource.Get(),
                                     argument * sizeof(D3D12_DRAW_INDEXED_ARGUMENTS), nullptr, 0);
        ++drawCalls;
    };
    const auto drawPart = [&](size_t i, bool fade, size_t segment, size_t argument) {
        if (m_parts[i].slot == kImpostorSlot) return drawImpostor(i, fade, segment, argument);
        const auto slot = m_parts[i].slot;
        const auto* material =
            slot < model.materials.size() ? materials.Find(model.materials[slot]) : nullptr;
        // 既定のマテリアルは不変なので 1 つを使い回す（パーツ × 区画 × 影の段ごとに作り直さない）。
        static const compositor::MaterialAsset fallback;
        const auto& asset = material ? *material : fallback;
        // 不透明度は不透明度のマップ（無ければベースカラーのアルファ）から読むので、
        // どちらも無ければ抜かない。半透明もモデルでは切り抜きとして描く。
        const uint32_t opacityIndex = textures.SrvIndex(asset.opacity.texture, false);
        // ベースカラーだけ sRGB として読む。それ以外はリニア（サムネイルと同じ）。
        const uint32_t baseColorIndex = textures.SrvIndex(asset.baseColor, true);
        const bool cutout = asset.AlphaCutoff() > 0.0f &&
                            (opacityIndex != compositor::kInvalidTextureIndex ||
                             baseColorIndex != compositor::kInvalidTextureIndex);
        auto* pipeline = pipelineFor(cutout, asset.twoSided, fade);
        if (!pipeline) return;
        if (pipeline != current) {
            commandList->SetPipelineState(pipeline);
            current = pipeline;
        }
        ModelConstants constants = sceneConstants;
        constants.baseColorIndex = baseColorIndex;
        constants.normalIndex = textures.SrvIndex(asset.normal, false);
        constants.roughnessIndex = textures.SrvIndex(asset.roughness.texture, false);
        constants.metallicIndex = textures.SrvIndex(asset.metallic.texture, false);
        constants.aoIndex = textures.SrvIndex(asset.ambientOcclusion.texture, false);
        constants.mapChannels = compositor::PackMaterialChannels(asset);
        constants.baseColorTint[0] = asset.baseColorTint.x;
        constants.baseColorTint[1] = asset.baseColorTint.y;
        constants.baseColorTint[2] = asset.baseColorTint.z;
        constants.roughnessValue = asset.roughnessValue;
        constants.metallicValue = asset.metallicValue;
        constants.aoValue = asset.ambientOcclusionValue;
        constants.colorAdjust[0] = asset.hueShiftDegrees * (kPi / 180.0f);
        constants.colorAdjust[1] = asset.saturation;
        constants.brightness = asset.brightness;
        constants.flipNormalGreen = asset.flipNormalGreen ? 1u : 0u;
        constants.alphaCutoff = cutout ? asset.AlphaCutoff() : 0.0f;
        constants.opacityIndex = opacityIndex;
        constants.opacityChannel = static_cast<uint32_t>(asset.opacity.channel);
        FillTranslucency(constants, &asset);
        if (instances) {
            const auto& draw = *instances;
            // 株をモデルへ振り分ける重みの範囲は、インポスター段には渡さない（従来どおり 0 のまま）。
            constants.weightStart = draw.weightStart; constants.weightEnd = draw.weightEnd;
            constants.visibleOffset = static_cast<uint32_t>(segment * draw.count);
            FillColorVariation(constants, asset.colorVariation, draw.attributes);
            if (draw.lodView) {
                applyLodTint(constants, i);
                constants.colorAdjust[0] = 0.0f;
                constants.colorAdjust[1] = 1.0f;
                constants.brightness = 1.0f;
            }
        }


        const auto cb = device.Upload().Allocate(sizeof(constants), 256);
        if (!cb.IsValid()) return;
        std::memcpy(cb.cpu, &constants, sizeof(constants));
        commandList->SetGraphicsRootConstantBufferView(1, cb.gpuAddress);
        if (instances) m_meshes[i].DrawIndirect(commandList, m_drawSignature.Get(),
            m_indirectArguments.resource.Get(), argument*sizeof(D3D12_DRAW_INDEXED_ARGUMENTS));
        else m_meshes[i].Draw(commandList);
        ++drawCalls;
    };
    if (!instances && impostor) {
        // インポスターの確認表示。カメラを向く四角形 1 枚（頂点は SV_VertexID から作る）。
        rhi::GraphicsPipelineDesc desc;
        desc.shaderPath = L"ModelPreview.hlsl";
        desc.vertexEntry = L"VsImpostor";
        desc.pixelEntry = L"PsImpostor";
        desc.rtvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.dsvFormat = DXGI_FORMAT_D32_FLOAT;
        desc.cullMode = D3D12_CULL_MODE_NONE;
        auto* pipeline = pipelineCache.GetGraphics(desc);
        const auto cb = device.Upload().Allocate(sizeof(ModelConstants), 256);
        if (pipeline && cb.IsValid()) {
            ModelConstants constants = sceneConstants;
            FillImpostor(constants, *impostor);
            constants.impostorVariation = impostor->variation.IsValid() ? impostor->variation.SrvIndex()
                                                                        : compositor::kInvalidTextureIndex;
            FillTranslucency(constants, impostorTranslucent);
            std::memcpy(cb.cpu, &constants, sizeof(constants));
            commandList->SetPipelineState(pipeline);
            commandList->SetGraphicsRootConstantBufferView(1, cb.gpuAddress);
            commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            commandList->DrawInstanced(6, 1, 0, 0);
            ++drawCalls;
        }
    } else if (!instances) {
        for (size_t i = 0; i < m_meshes.size(); ++i) drawPart(i, false, 0, 0);
    } else {
        const size_t lods = LodCount();
        for (size_t segment = 0; segment < SegmentCount(); ++segment) {
            const bool fade = segment >= lods;
            // 影と重ね合わせ無しでは切り替え中の区画は空なので描かない。
            if (fade && (instances->shadow || instances->fadeBand <= 0)) continue;
            const size_t level = segment % lods;
            for (size_t part = m_lodFirstPart[level]; part < m_lodFirstPart[level + 1]; ++part)
                drawPart(part, fade, segment,
                         m_segmentFirstArgument[segment] + (part - m_lodFirstPart[level]));
        }
    }
    if (!instances) rhi::TransitionIfNeeded(commandList, output, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    PIXEndEvent(commandList);
    return drawCalls;
}
}  // namespace tg::renderer
