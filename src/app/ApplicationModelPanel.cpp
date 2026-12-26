#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <tuple>

#include "app/Application.h"
#include "app/ApplicationUiHelpers.h"
#include "core/FileDialog.h"
#include "core/ImageIo.h"
#include "core/Log.h"
#include "io/AssetRelations.h"
#include "ui/UiStyle.h"

#include <pix3.h>

namespace tg {
namespace {
// 配置用メッシュの共有キー。自動 LOD は全段を持つので固定 LOD と分ける。
std::string InstanceMeshKey(uint64_t model, bool autoLod, int lod) {
    return std::to_string(model) + ":" + (autoLod ? std::string("auto") : std::to_string(lod));
}
std::string InstanceMeshKey(uint64_t model, const graph::ModelScatterSettings& settings) {
    return InstanceMeshKey(model, settings.autoLod, settings.lod);
}
// Model Place の点のテクスチャ。Model Scatter の点と同じ並び（1 行 1024 点、上の行が位置と倍率、
// 下の行が上向きと向き）。
constexpr uint32_t kPlacePointColumns = 1024;
// 点の列を 1 枚のテクスチャへ上げる。上げ終わるまで待つ（フレームの外で呼ぶこと）。
bool UploadPlacePoints(rhi::Device& device, const std::vector<float>& texels, rhi::GpuTexture& outTexture) {
    rhi::TextureDesc desc;
    desc.width = kPlacePointColumns;
    desc.height = 2;
    desc.format = DXGI_FORMAT_R32G32B32A32_FLOAT;
    desc.createSrv = true;
    desc.initialState = D3D12_RESOURCE_STATE_COPY_DEST;
    desc.debugName = L"ModelPlacePoints";
    if (!device.Allocator().CreateTexture2D(desc, outTexture)) return false;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    UINT rowCount = 0;
    UINT64 rowSizeInBytes = 0, totalBytes = 0;
    const D3D12_RESOURCE_DESC resourceDesc = outTexture.resource->GetDesc();
    device.GetDevice()->GetCopyableFootprints(&resourceDesc, 0, 1, 0, &footprint, &rowCount, &rowSizeInBytes, &totalBytes);
    rhi::GpuBuffer staging;
    void* mapped = nullptr;
    const D3D12_RANGE readRange = {0, 0};
    if (!device.Allocator().CreateUploadBuffer(totalBytes, L"ModelPlacePointsStaging", staging) ||
        !TG_CHECK_HR(staging.resource->Map(0, &readRange, &mapped))) {
        device.DeferRelease(staging);
        device.DeferRelease(outTexture);
        return false;
    }
    const size_t sourcePitch = static_cast<size_t>(kPlacePointColumns) * 4 * sizeof(float);
    for (uint32_t row = 0; row < rowCount; ++row)
        std::memcpy(static_cast<uint8_t*>(mapped) + footprint.Offset + static_cast<size_t>(row) * footprint.Footprint.RowPitch,
                    reinterpret_cast<const uint8_t*>(texels.data()) + row * sourcePitch, sourcePitch);
    staging.resource->Unmap(0, nullptr);
    const bool executed = device.ExecuteImmediate([&](ID3D12GraphicsCommandList* commandList) {
        PIXBeginEvent(commandList, PIX_COLOR(120, 180, 255), "ModelPlacePointsUpload");
        const CD3DX12_TEXTURE_COPY_LOCATION destinationLocation(outTexture.resource.Get(), 0);
        const CD3DX12_TEXTURE_COPY_LOCATION sourceLocation(staging.resource.Get(), footprint);
        commandList->CopyTextureRegion(&destinationLocation, 0, 0, 0, &sourceLocation, nullptr);
        rhi::TransitionIfNeeded(commandList, outTexture, D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
        PIXEndEvent(commandList);
    });
    // 実行に失敗しても、ステージングは必ず GPU の完了後に返す。
    device.DeferRelease(staging);
    return executed;
}
}  // namespace
void Application::PrepareModelScatters() {
    m_modelScatters = m_graph.CompileModelScatters();
    std::vector<graph::GraphId> sources;
    std::vector<std::string> meshKeys;
    for (const auto& scatter : m_modelScatters) {
        for (const auto& choice : scatter.settings.models) {
            const auto model = std::find_if(m_models.begin(),m_models.end(),[&](const auto& m) { return m.id == choice.model; });
            if (model == m_models.end() || !model->geometry || choice.weight <= 0) continue;
            const auto key = InstanceMeshKey(choice.model, scatter.settings);
            meshKeys.push_back(key);
            auto& mesh = m_instanceMeshes[key];
            if (!mesh) mesh = std::make_unique<renderer::ModelPreview>();
            // 自動 LOD でインポスターを焼いてあれば、最終段として使う。
            mesh->Prepare(m_device,*model,scatter.settings.autoLod ? renderer::kAllLods : scatter.settings.lod,
                          scatter.settings.autoLod && m_impostors.Find(model->id) != nullptr);
        }
        if (std::find(sources.begin(),sources.end(),scatter.source) != sources.end()) continue;
        // 本体の評価器が点まで作っていれば、元ごとの評価器は持たない（VRAM と GPU 時間の節約）。
        if (std::find(m_mainPointSources.begin(),m_mainPointSources.end(),scatter.source) != m_mainPointSources.end()) continue;
        sources.push_back(scatter.source);
        auto& slot = m_modelPoints[scatter.source];
        if (!slot) slot = std::make_unique<ModelPointSlot>();
        const uint32_t resolution = m_renderer.MaterialResolution();
        if (slot->evaluator.Resolution() == 0) {
            slot->evaluator.Create(m_device,resolution);
            slot->evaluator.SetMeshFootprints(&m_meshFootprints);
        }
        else if (slot->evaluator.Resolution() != resolution) slot->evaluator.Resize(m_device,resolution);
        const auto* scale = m_graph.FindChainScale(scatter.source);
        slot->stack.SetTerrainScale(scale ? scale->sizeMeters : m_renderer.PlaneSize(),
                                   scale ? scale->heightMeters : m_renderer.DisplacementScale());
        if (slot->graphRevision != m_graph.TerrainRevision() ||
            slot->documentRevision != m_graphStack.Revision() || slot->paintRevision != m_paintMasks.Revision() ||
            slot->footprintRevision != m_meshFootprints.Revision()) {
            auto compiled = m_graph.CompileLayersTo(scatter.source);
            for (size_t i=0;i<compiled.layerSources.size();++i)
                if (compiled.layerSources[i] == scatter.source) {
                    compiled.layers[i].maskOnly = true;
                    compiled.layers[i].pointsOnly = true;
                    compiled.layers[i].pointsId = static_cast<uint32_t>(scatter.source);
                }
            slot->stack.Layers() = std::move(compiled.layers);
            slot->stack.MaskOps() = std::move(compiled.maskOps);
            slot->stack.MarkDirty();
            slot->evaluator.Invalidate();
            slot->graphRevision = m_graph.TerrainRevision();
            slot->documentRevision = m_graphStack.Revision();
            slot->paintRevision = m_paintMasks.Revision();
            slot->footprintRevision = m_meshFootprints.Revision();
        }
    }
    PrepareModelPlaces(meshKeys);
    for (auto it=m_modelPoints.begin();it!=m_modelPoints.end();) {
        if (std::find(sources.begin(),sources.end(),it->first)==sources.end()) {
            it->second->evaluator.Destroy(m_device); it=m_modelPoints.erase(it);
        } else ++it;
    }
    for (auto it=m_instanceMeshes.begin();it!=m_instanceMeshes.end();) {
        if (std::find(meshKeys.begin(),meshKeys.end(),it->first)==meshKeys.end()) {
            it->second->Destroy(m_device); it=m_instanceMeshes.erase(it);
        } else ++it;
    }
    m_renderer.drawInstances = [this](auto* list,const auto& matrix,bool shadow) { DrawModelScatters(list,matrix,shadow); };
    // Mesh Output のユニークなメッシュ（道路）。描く所は配置と同じ。
    // 歩行モードの人形と車も同じ所で描く。
    m_renderer.drawMeshes = [this](auto* list,const auto& matrix,bool shadow) {
        DrawGeneratedMeshes(list,matrix,shadow);
        DrawWalkActors(list,matrix,shadow);
    };
    // 車の窓は、空と大気を合成した後に重ねる。運転席からは描かない（視界を曇らせない）。
    m_renderer.drawTransparent = nullptr;
    if (m_drive.present && !(m_drive.active && m_drive.driverView))
        m_renderer.drawTransparent = [this](auto* list,const auto& matrix) { DrawCar(list,MakeActorFrame(matrix,false),true); };
}
float Application::TerrainBaseElevation() const {
    const auto* scale = m_graph.FindChainScale(0);
    return scale ? scale->baseElevationMeters : 0.0f;
}
void Application::PrepareModelPlaces(std::vector<std::string>& meshKeys) {
    m_modelPlaces = m_graph.CompileModelPlaces();
    const float sizeMeters = m_renderer.PlaneSize();
    // 標高 → ワールドの y（ハイト 0.5 の基準面が 0）。
    const float zeroElevation = TerrainBaseElevation() + m_renderer.DisplacementScale() * 0.5f;
    std::vector<graph::GraphId> alive;
    for (const auto& place : m_modelPlaces) {
        const auto model = std::find_if(m_models.begin(), m_models.end(), [&](const auto& m) { return m.id == place.settings.model; });
        // 描くのは Model Output へ届く配置だけ（敷地だけ使う配置は点を作らない）。
        if (place.outputs.empty() || place.settings.placements.empty() || model == m_models.end() || !model->geometry) continue;
        const auto key = InstanceMeshKey(place.settings.model, place.settings.autoLod, place.settings.lod);
        meshKeys.push_back(key);
        auto& mesh = m_instanceMeshes[key];
        if (!mesh) mesh = std::make_unique<renderer::ModelPreview>();
        mesh->Prepare(m_device, *model, place.settings.autoLod ? renderer::kAllLods : place.settings.lod,
                      place.settings.autoLod && m_impostors.Find(model->id) != nullptr);

        const uint32_t count = static_cast<uint32_t>(std::min<size_t>(place.settings.placements.size(), kPlacePointColumns));
        std::vector<float> texels(static_cast<size_t>(kPlacePointColumns) * 2 * 4, 0.0f);
        for (uint32_t i = 0; i < count; ++i) {
            const graph::ModelPlacement& placement = place.settings.placements[i];
            float* position = &texels[static_cast<size_t>(i) * 4];
            position[0] = (placement.u - 0.5f) * sizeMeters;
            position[1] = placement.elevationMeters - zeroElevation;
            position[2] = (placement.v - 0.5f) * sizeMeters;
            position[3] = std::max(placement.scale, graph::kModelPlaceScaleMin);
            // 上向きは鉛直。向きは ModelPreview.hlsl の LoadInstance の基準（0 で -X / -Z）に合わせて半回転足す。
            float* orientation = &texels[(static_cast<size_t>(kPlacePointColumns) + i) * 4];
            orientation[1] = 1.0f;
            orientation[3] = DirectX::XMConvertToRadians(placement.yawDegrees) + DirectX::XM_PI;
        }
        uint64_t hash = 1469598103934665603ull;
        const auto mix = [&](const void* data, size_t size) {
            const auto* bytes = static_cast<const unsigned char*>(data);
            for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 1099511628211ull;
        };
        mix(&count, sizeof(count));
        mix(texels.data(), static_cast<size_t>(count) * 4 * sizeof(float));
        mix(texels.data() + static_cast<size_t>(kPlacePointColumns) * 4, static_cast<size_t>(count) * 4 * sizeof(float));
        ModelPlaceSlot& slot = m_modelPlaceSlots[place.node];
        if (slot.hash != hash || !slot.points.IsValid()) {
            // 描画中のフレームが前のテクスチャを読んでいるので、遅延破棄へ回す。
            m_device.DeferRelease(slot.points);
            slot = {};
            if (UploadPlacePoints(m_device, texels, slot.points)) {
                slot.hash = hash;
                slot.count = count;
            } else {
                TG_LOG_ERROR(ui::Tr("Model Place の配置を GPU へ上げられませんでした", "Could not upload the Model Place points to the GPU"));
            }
        }
        if (slot.points.IsValid()) alive.push_back(place.node);
    }
    for (auto it = m_modelPlaceSlots.begin(); it != m_modelPlaceSlots.end();) {
        if (std::find(alive.begin(), alive.end(), it->first) == alive.end()) {
            m_device.DeferRelease(it->second.points);
            it = m_modelPlaceSlots.erase(it);
        } else ++it;
    }
}
void Application::UpdateModelPlacePads(std::vector<graph::GraphId>& aliveFootprints) {
    const float sizeMeters = std::max(m_renderer.PlaneSize(), 1e-3f);
    const float heightMeters = std::max(m_renderer.DisplacementScale(), 1e-3f);
    const float baseElevation = TerrainBaseElevation();
    // 同じフレームの PrepareModelPlaces が組んだ結果を使う（PrepareRoadMeshes から呼ばれ、その間に
    // グラフは変わらない。毎フレーム 2 度コンパイルしない）。
    for (const auto& place : m_modelPlaces) {
        if (place.padReaders.empty()) continue;
        // 敷地の形（接地点を原点にしたモデル空間の x, z）。指定が無ければモデルの外形の矩形。
        std::vector<std::array<float, 2>> outline = place.settings.padPolygon;
        if (outline.size() < 3) {
            const auto model = std::find_if(m_models.begin(), m_models.end(), [&](const auto& m) { return m.id == place.settings.model; });
            if (model == m_models.end() || !model->geometry) continue;
            const float hx = (model->geometry->maximum.x - model->geometry->minimum.x) * 0.5f;
            const float hz = (model->geometry->maximum.z - model->geometry->minimum.z) * 0.5f;
            outline = {{{-hx, -hz}}, {{hx, -hz}}, {{hx, hz}}, {{-hx, hz}}};
        }
        // 回り方（符号付き面積）で外向きを決める。
        float area = 0.0f;
        for (size_t i = 0; i < outline.size(); ++i) {
            const auto& a = outline[i];
            const auto& b = outline[(i + 1) % outline.size()];
            area += a[0] * b[1] - b[0] * a[1];
        }
        const float outward = area >= 0.0f ? 1.0f : -1.0f;
        compositor::MeshFootprint footprint;
        for (const graph::ModelPlacement& placement : place.settings.placements) {
            const size_t n = outline.size();
            // 倍率を掛けてから、余白ぶん外へ広げる（凸の多角形の頂点を、両隣の辺の外向きの法線で押し出す）。
            std::vector<std::array<float, 2>> scaled(n), expanded(n);
            for (size_t i = 0; i < n; ++i) scaled[i] = {outline[i][0] * placement.scale, outline[i][1] * placement.scale};
            const auto normal = [&](size_t from, size_t to) {
                const float dx = scaled[to][0] - scaled[from][0], dz = scaled[to][1] - scaled[from][1];
                const float length = std::max(std::sqrt(dx * dx + dz * dz), 1e-6f);
                return std::array<float, 2>{dz / length * outward, -dx / length * outward};
            };
            for (size_t i = 0; i < n; ++i) {
                const auto n0 = normal((i + n - 1) % n, i), n1 = normal(i, (i + 1) % n);
                const float k = place.settings.padMarginMeters / std::max(1.0f + n0[0] * n1[0] + n0[1] * n1[1], 0.25f);
                expanded[i] = {scaled[i][0] + (n0[0] + n1[0]) * k, scaled[i][1] + (n0[1] + n1[1]) * k};
            }
            // モデルの +X が (cos, sin)、+Z が (-sin, cos)（ワールドの X, Z。配置の点の向きと同じ）。
            const float yaw = DirectX::XMConvertToRadians(placement.yawDegrees);
            const float c = std::cos(yaw), s = std::sin(yaw);
            const float originX = (placement.u - 0.5f) * sizeMeters, originZ = (placement.v - 0.5f) * sizeMeters;
            const uint32_t baseVertex = static_cast<uint32_t>(footprint.vertices.size());
            for (const auto& point : expanded) {
                compositor::MeshFootprintVertex vertex;
                vertex.u = (originX + point[0] * c - point[1] * s) / sizeMeters + 0.5f;
                vertex.v = (originZ + point[0] * s + point[1] * c) / sizeMeters + 0.5f;
                vertex.height = std::clamp((placement.elevationMeters - baseElevation) / heightMeters, 0.0f, 1.0f);
                footprint.vertices.push_back(vertex);
            }
            for (uint32_t i = 1; i + 1 < n; ++i) {
                footprint.indices.push_back(baseVertex);
                footprint.indices.push_back(baseVertex + i);
                footprint.indices.push_back(baseVertex + i + 1);
            }
        }
        if (footprint.indices.empty()) continue;
        for (const graph::GraphId reader : place.padReaders) {
            aliveFootprints.push_back(reader);
            m_meshFootprints.Set(static_cast<uint32_t>(reader), footprint);
        }
    }
}
Application::PlacementPointsState Application::PlacementPointsOf(
    graph::GraphId source, const compositor::PlacementPointSet** out) const {
    *out = nullptr;
    const compositor::MaterialEvaluator* evaluator = nullptr;
    bool current = false;
    if (std::find(m_mainPointSources.begin(), m_mainPointSources.end(), source) != m_mainPointSources.end()) {
        evaluator = &m_renderer.Evaluator();
        current = evaluator->EvaluatedRevision() == m_graphStack.Revision();
    } else if (const auto slot = m_modelPoints.find(source); slot != m_modelPoints.end()) {
        evaluator = &slot->second->evaluator;
        current = slot->second->graphRevision == m_graph.TerrainRevision() &&
                  evaluator->EvaluatedRevision() == slot->second->stack.Revision();
    } else {
        return PlacementPointsState::Missing;
    }
    if (!current || evaluator->HasPendingPostprocess()) return PlacementPointsState::Evaluating;
    *out = evaluator->PlacementPoints(static_cast<uint32_t>(source));
    return PlacementPointsState::Ready;
}
uint64_t Application::PlacementPointsRevision(graph::GraphId source) const {
    const auto slot = m_modelPoints.find(source);
    const bool main = std::find(m_mainPointSources.begin(), m_mainPointSources.end(), source) != m_mainPointSources.end();
    return main || slot == m_modelPoints.end() ? m_renderer.Evaluator().EvaluatedRevision() : slot->second->evaluator.EvaluatedRevision();
}
bool Application::ReadbackPlacementPoints(graph::GraphId source, std::vector<DirectX::XMFLOAT4>& points, std::vector<DirectX::XMFLOAT4>& attributes) {
    const uint32_t id = static_cast<uint32_t>(source);
    if (std::find(m_mainPointSources.begin(), m_mainPointSources.end(), source) != m_mainPointSources.end())
        return m_renderer.ReadbackPlacementPoints(m_device, id, points, attributes);
    const auto slot = m_modelPoints.find(source);
    return slot != m_modelPoints.end() && slot->second->evaluator.ReadbackPlacementPoints(m_device, id, points, attributes);
}
void Application::CollectModelScatterStats() {
    for (auto& [key, mesh] : m_instanceMeshes) mesh->CollectInstanceStats(m_device);
}
void Application::DrawModelScatters(ID3D12GraphicsCommandList* commandList,
                                   const DirectX::XMFLOAT4X4& viewProjection, bool shadow) {
    static_assert(renderer::kMaxInstanceLods == std::tuple_size_v<decltype(renderer::RenderStats::instancesPerLod)>);
    // 本描画で使ったメッシュ。複数の配置で共有していても、描画量は 1 回だけ足す（読み戻しは合計）。
    std::vector<const renderer::ModelPreview*> drawn;
    // 描いている視点（メインのビューポートか、グラフエディタのビュー）。
    const renderer::PreviewRenderer::InstancePass pass = m_renderer.CurrentInstancePass();
    for (const auto& scatter : m_modelScatters) {
        // 届く Model Output がどれも表示フラグで隠れていれば描かない（点の評価は続ける）。
        if (std::all_of(scatter.outputs.begin(), scatter.outputs.end(),
                        [&](graph::GraphId output) { return OutputHidden(output); })) continue;
        const compositor::PlacementPointSet* points = nullptr;
        if (PlacementPointsOf(scatter.source, &points) != PlacementPointsState::Ready || points == nullptr ||
            !points->points.IsValid() || points->count == 0) continue;
        float total = 0;
        for (const auto& choice : scatter.settings.models)
            if (std::any_of(m_models.begin(),m_models.end(),[&](const auto& m){return m.id==choice.model && m.geometry;})) total += std::max(choice.weight,0.0f);
        if (total <= 0) continue;
        float cumulative = 0;
        for (const auto& choice : scatter.settings.models) {
            const auto model=std::find_if(m_models.begin(),m_models.end(),[&](const auto& m){return m.id==choice.model;});
            if (model==m_models.end() || !model->geometry || choice.weight<=0) continue;
            const auto mesh=m_instanceMeshes.find(InstanceMeshKey(choice.model, scatter.settings));
            if (mesh==m_instanceMeshes.end()) continue;
            renderer::ModelInstanceDraw draw;
            draw.points=points->points.SrvIndex();
            draw.rows=points->points.height/2; draw.count=points->count;
            draw.attributes=points->attributes.IsValid() ? points->attributes.SrvIndex() : compositor::kInvalidTextureIndex;
            draw.seed=static_cast<uint32_t>(scatter.settings.seed);
            draw.weightStart=cumulative/total; cumulative+=choice.weight; draw.weightEnd=cumulative/total;
            draw.scaleMin=scatter.settings.scaleMin; draw.scaleMax=std::max(draw.scaleMin,scatter.settings.scaleMax);
            draw.align=scatter.settings.alignToNormal; draw.offset=scatter.settings.offset;
            draw.sizeShrink=1.0f-std::clamp(scatter.settings.sizeAtZero,0.0f,1.0f);
            draw.maxDistance=scatter.settings.maxDistance;
            draw.lodBias=scatter.settings.lodBias;
            draw.usePointSize=scatter.settings.usePointSize; draw.shadow=shadow;
            draw.lodView=pass.debugView==renderer::DebugView::Lod;
            draw.viewProjection=viewProjection; draw.cameraPosition=pass.cameraPosition;
            draw.fovY=pass.fovY;
            draw.countStats=!pass.editor; draw.uniformAmbient=pass.uniformAmbient; draw.lamps=pass.lamps;
            if (!shadow) {
                draw.shadows=m_renderer.InstanceShadows();
                const auto& clouds=m_renderer.InstanceClouds();
                draw.atmosphere=clouds.atmosphere; draw.cloudNoiseIndex=clouds.noiseIndex; draw.atmosphericMode=clouds.mode;
                draw.ambient=m_renderer.InstanceAmbient();
            }
            m_renderer.RecordInstanceDrawCalls(mesh->second->Render(m_device,m_pipelineCache,commandList,*model,
                m_materialLibrary,m_textureLibrary,m_renderer.GetEnvironment(),m_renderer.EnvironmentIntensity(),
                pass.light,m_renderer.Exposure().Exposure(),m_renderer.Tonemap(),&draw,
                m_impostors.Find(model->id)));
            if (!shadow && std::find(drawn.begin(),drawn.end(),mesh->second.get())==drawn.end())
                drawn.push_back(mesh->second.get());
        }
    }
    // 1 つずつ置いたモデル（Model Place）。点の向きと倍率をそのまま使う。
    for (const auto& place : m_modelPlaces) {
        if (std::all_of(place.outputs.begin(), place.outputs.end(),
                        [&](graph::GraphId output) { return OutputHidden(output); })) continue;
        const auto slot = m_modelPlaceSlots.find(place.node);
        const auto model = std::find_if(m_models.begin(), m_models.end(), [&](const auto& m) { return m.id == place.settings.model; });
        const auto mesh = m_instanceMeshes.find(InstanceMeshKey(place.settings.model, place.settings.autoLod, place.settings.lod));
        if (slot == m_modelPlaceSlots.end() || !slot->second.points.IsValid() || slot->second.count == 0 ||
            model == m_models.end() || !model->geometry || mesh == m_instanceMeshes.end()) continue;
        renderer::ModelInstanceDraw draw;
        draw.points = slot->second.points.SrvIndex();
        draw.rows = 1; draw.count = slot->second.count;
        draw.exactPlacement = true;
        draw.align = 0.0f; draw.offset = place.settings.offset;
        draw.maxDistance = place.settings.maxDistance;
        draw.lodBias = place.settings.lodBias;
        draw.shadow = shadow;
        draw.lodView = pass.debugView == renderer::DebugView::Lod;
        draw.viewProjection = viewProjection; draw.cameraPosition = pass.cameraPosition;
        draw.fovY = pass.fovY;
        draw.countStats = !pass.editor; draw.uniformAmbient = pass.uniformAmbient; draw.lamps = pass.lamps;
        if (!shadow) {
            draw.shadows = m_renderer.InstanceShadows();
            const auto& clouds = m_renderer.InstanceClouds();
            draw.atmosphere = clouds.atmosphere; draw.cloudNoiseIndex = clouds.noiseIndex; draw.atmosphericMode = clouds.mode;
            draw.ambient = m_renderer.InstanceAmbient();
        }
        m_renderer.RecordInstanceDrawCalls(mesh->second->Render(m_device, m_pipelineCache, commandList, *model,
            m_materialLibrary, m_textureLibrary, m_renderer.GetEnvironment(), m_renderer.EnvironmentIntensity(),
            pass.light, m_renderer.Exposure().Exposure(), m_renderer.Tonemap(), &draw,
            m_impostors.Find(model->id)));
        if (!shadow && std::find(drawn.begin(), drawn.end(), mesh->second.get()) == drawn.end())
            drawn.push_back(mesh->second.get());
    }
    // 影も含めた 1 フレームぶんの合計が、完了したフレームから読み戻してある。
    for (const auto* mesh : drawn) {
        const auto& stats = mesh->LatestInstanceStats();
        m_renderer.RecordInstanceStats(stats.vertices, stats.triangles, stats.instances);
    }
}

void Application::ProcessModelWork() {
    for (const auto& asset : m_models) m_nextModelId = std::max(m_nextModelId, asset.id + 1);
    for (const auto& inputPath : m_pendingModels) {
        const auto path = m_workspace.Import(inputPath, m_assetDirectory);
        if (path.empty()) continue;
        if (const auto loaded = std::find_if(m_models.begin(), m_models.end(), [&](const auto& a) { return a.path == path; }); loaded != m_models.end()) {
            m_selectedModel = loaded->id;
            m_showModelPreview = true;
            continue;
        }
        if (renderer::IsVegetationSource(path)) {
            ImportVegetationModels(path);
            continue;
        }
        renderer::ModelAsset asset;
        asset.id = m_nextModelId++;
        asset.name = ToUtf8Display(path.stem());
        asset.path = path;
        asset.assetPath = m_workspace.UniquePath(m_assetDirectory, asset.name, ".tgmodel");
        if (renderer::LoadModel(path, asset)) {
            m_selectedModel = asset.id;
            m_modelLod = 0;
            m_showModelPreview = true;
            m_models.push_back(std::move(asset));
            m_pendingAssetsSave = true;
            m_assetRefresh = true;
            MarkDocumentChanged(false);
            TG_LOG_INFO(ui::Tr("モデルを読み込みました: %s", "Loaded model: %s"), ToUtf8Display(path).c_str());
        } else
            TG_LOG_ERROR(ui::Tr("モデルの読み込みに失敗: %s", "Could not load the model: %s"), asset.error.c_str());
    }
    m_pendingModels.clear();
    ProcessModelSource();
    UpdateVegetationGraphEditor();
    UpdateBuildingGraphEditor();
    SyncVegetationModels();
    if (m_options.previewModel >= 0 && m_options.previewModel < static_cast<int>(m_models.size())) {
        m_selectedModel = m_models[m_options.previewModel].id;
        m_modelLod = m_options.previewModelLod;
        m_options.previewModel = -1;
        m_showModelPreview = true;
    }
    for (auto it = m_modelPreviews.begin(); it != m_modelPreviews.end();) {
        if (std::none_of(m_models.begin(), m_models.end(),
                         [&](const auto& a) { return a.id == it->first; })) {
            it->second->Destroy(m_device);
            m_renderedModelThumbnails.erase(it->first);
            m_impostors.Remove(m_device, it->first);
            it = m_modelPreviews.erase(it);
        } else
            ++it;
    }
    for (const auto& asset : m_models) {
        m_nextModelId = std::max(m_nextModelId, asset.id + 1);
        auto& preview = m_modelPreviews[asset.id];
        if (!preview) preview = std::make_unique<renderer::ModelPreview>();
        preview->Prepare(m_device, asset, asset.id == m_selectedModel ? m_modelLod : 0);
    }
    ProcessImpostorWork();
}
void Application::ImportVegetationModels(const std::filesystem::path& path) {
    vegetation::Graph graph;
    std::string error;
    if (!vegetation::LoadGraph(path, graph, error)) {
        TG_LOG_ERROR(ui::Tr("植生グラフの読み込みに失敗: %s", "Could not load the vegetation graph: %s"), error.c_str());
        return;
    }
    if (CreateVegetationModels(path, graph) == 0) return;
    m_modelLod = 0;
    m_showModelPreview = true;
}
int Application::CreateVegetationModels(const std::filesystem::path& path, const vegetation::Graph& graph) {
    int created = 0;
    for (int variant = 1; variant <= graph.variants; ++variant) {
        // 既にある番号は作らない。マテリアルは、同じグラフのほかのモデルに揃える。
        const renderer::ModelAsset* sibling = nullptr;
        bool exists = false;
        for (const auto& model : m_models) {
            if (model.path != path) continue;
            sibling = &model;
            exists = exists || model.sourceVariant == variant;
        }
        if (exists) continue;
        renderer::ModelAsset asset;
        asset.path = path;
        asset.sourceVariant = variant;
        asset.geometry = renderer::BuildVegetation(graph, variant, asset.error);
        if (!asset.geometry) {
            TG_LOG_ERROR(ui::Tr("植生グラフからモデルを作れません: %s", "Could not build a model from the vegetation graph: %s"), asset.error.c_str());
            break;
        }
        std::error_code ec;
        asset.sourceTime = std::filesystem::last_write_time(path, ec);
        if (sibling != nullptr) asset.materials = sibling->materials;
        asset.materials.resize(asset.geometry->slots.size());
        asset.id = m_nextModelId++;
        asset.name = ToUtf8Display(path.stem()) + "_Var" + std::to_string(variant);
        asset.assetPath = m_workspace.UniquePath(path.parent_path(), asset.name, ".tgmodel");
        if (created++ == 0) m_selectedModel = asset.id;
        m_models.push_back(std::move(asset));
    }
    if (created == 0) return 0;
    m_pendingAssetsSave = true;
    m_assetRefresh = true;
    MarkDocumentChanged(false);
    TG_LOG_INFO(ui::Tr("植生グラフから %d 本のモデルを作りました: %s", "Built %d models from the vegetation graph: %s"), created, ToUtf8Display(path).c_str());
    return created;
}
void Application::ProcessModelSource() {
    const auto request = std::exchange(m_pendingModelSource, {});
    const auto asset = std::find_if(m_models.begin(), m_models.end(), [&](const auto& a) { return a.id == request.model; });
    if (request.path.empty() || asset == m_models.end()) return;
    const auto path = m_workspace.Import(request.path, m_assetDirectory);
    if (path.empty()) return;
    renderer::ModelAsset replaced = *asset;
    if (!renderer::LoadModel(path, replaced)) {
        TG_LOG_ERROR(ui::Tr("モデルの読み込みに失敗: %s", "Could not load the model: %s"), replaced.error.c_str());
        return;
    }
    *asset = std::move(replaced);
    m_modelLod = 0;
    m_renderedModelThumbnails.erase(asset->id);
    m_assetRefresh = true;
    MarkDocumentChanged();
}
void Application::SyncVegetationModels() {
    // 変種の変更とアンドゥは、時刻を消すか古い時刻を戻すので、ファイルの更新と同じ判定で拾える。
    const auto now = std::chrono::steady_clock::now();
    const bool poll = now >= m_nextVegetationPoll;
    if (poll) m_nextVegetationPoll = now + std::chrono::milliseconds(500);
    for (auto& asset : m_models) {
        // 編集中のグラフの形は、エディタが反映する（ファイルにはまだ無い変更があるため）。
        if (!renderer::IsGraphSource(asset.path) || VegetationEditorOwns(asset.path) || BuildingEditorOwns(asset.path)) continue;
        const bool requested = asset.sourceTime == std::filesystem::file_time_type{};
        if (!requested && !poll) continue;
        std::error_code error;
        const auto time = std::filesystem::last_write_time(asset.path, error);
        if (error || (!requested && time == asset.sourceTime)) continue;
        const auto previousSlots = asset.materialSlots;
        if (renderer::LoadModel(asset.path, asset)) {
            // 建物グラフでスロットが増減したら、割り当ての並びも変わるので保存の対象にする。
            if (asset.materialSlots != previousSlots) MarkDocumentChanged(false);
            m_renderedModelThumbnails.erase(asset.id);
            m_graphStack.MarkDirty();
        } else {
            // 失敗しても時刻は進むので、書き直すまで同じエラーを繰り返さない。
            TG_LOG_ERROR(ui::Tr("%s をグラフから作り直せません: %s", "Could not rebuild %s from its graph: %s"),
                         asset.name.c_str(), asset.error.c_str());
        }
    }
}
bool Application::BakeRequestedImpostors() {
    std::vector<uint64_t> targets;
    for (const auto& request : m_options.bakeImpostors) {
        if (request == L"all") {
            for (const auto& asset : m_models) targets.push_back(asset.id);
            continue;
        }
        const auto path = std::filesystem::absolute(request);
        const auto matches = [&](const renderer::ModelAsset& asset) {
            std::error_code error;
            return !asset.assetPath.empty() && std::filesystem::equivalent(asset.assetPath, path, error);
        };
        auto found = std::find_if(m_models.begin(), m_models.end(), matches);
        if (found == m_models.end()) {
            // シーンで使っていないモデルは、その場で読み込む。
            const io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks, m_skyLibrary,
                                       m_renderer, m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
            if (!m_workspace.Contains(path) ||
                !io::LoadSharedAsset(m_workspace, path, m_device, m_pipelineCache, refs)) {
                TG_LOG_ERROR(ui::Tr("インポスターを焼くモデルを読み込めません: %s", "Could not load the model for impostor baking: %s"), ToUtf8Display(path).c_str());
                return false;
            }
            SyncMaterialGraphs();
            m_materialLibrary.ProcessPendingWork(m_device, m_pipelineCache, m_textureLibrary, false);
            found = std::find_if(m_models.begin(), m_models.end(), matches);
            if (found == m_models.end()) {
                TG_LOG_ERROR(ui::Tr("インポスターを焼くモデルが見つかりません: %s", "Model for impostor baking not found: %s"), ToUtf8Display(path).c_str());
                return false;
            }
        }
        targets.push_back(found->id);
    }
    std::sort(targets.begin(), targets.end());
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
    for (const uint64_t id : targets) {
        auto asset = std::find_if(m_models.begin(), m_models.end(), [&](const auto& a) { return a.id == id; });
        if (asset == m_models.end() || !asset->geometry || asset->assetPath.empty()) continue;
        // アプリの「作成」ボタン（ProcessImpostorWork）と同じ焼き方・置き場所。
        std::filesystem::path colorPath, normalPath, variationPath;
        renderer::ImpostorPaths(*asset, colorPath, normalPath, variationPath);
        renderer::ModelImpostor result;
        std::string error;
        if (!m_impostors.Bake(m_device, m_pipelineCache, *asset, m_materialLibrary, m_textureLibrary,
                              colorPath, normalPath, variationPath, result, error)) {
            TG_LOG_ERROR(ui::Tr("インポスターを作れませんでした: %s（%s）", "Could not create the impostor: %s (%s)"), asset->name.c_str(), error.c_str());
            return false;
        }
        asset->impostor = result;
        // .tgmodel だけを保存する（シーンや他のアセットは書かない）。
        io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks, m_skyLibrary,
                             m_renderer, m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
        refs.saveSharedAssets = false;
        const auto target = asset->assetPath;
        if (!io::SaveSharedAssets(m_workspace, refs, &target)) {
            TG_LOG_ERROR(ui::Tr("モデルを保存できませんでした: %s", "Could not save the model: %s"), ToUtf8Display(target).c_str());
            return false;
        }
    }
    TG_LOG_INFO(ui::Tr("インポスターを焼き直しました: %zu モデル", "Rebaked impostors: %zu models"), targets.size());
    return true;
}

void Application::ProcessImpostorWork() {
    const auto find = [&](uint64_t id) {
        const auto found = std::find_if(m_models.begin(), m_models.end(), [&](const auto& a) { return a.id == id; });
        return found == m_models.end() ? nullptr : &*found;
    };
    // 1 モデルに数秒かかるので、1 フレームに 1 つずつ作る。
    uint64_t bake = 0;
    if (!m_pendingImpostorBakes.empty()) {
        bake = m_pendingImpostorBakes.front();
        m_pendingImpostorBakes.erase(m_pendingImpostorBakes.begin());
    }
    if (auto* asset = find(bake)) {
        std::filesystem::path colorPath, normalPath, variationPath;
        renderer::ImpostorPaths(*asset, colorPath, normalPath, variationPath);
        renderer::ModelImpostor result;
        std::string error;
        if (m_impostors.Bake(m_device, m_pipelineCache, *asset, m_materialLibrary, m_textureLibrary,
                             colorPath, normalPath, variationPath, result, error)) {
            asset->impostor = result;
            m_modelShowImpostor = true;
            m_assetRefresh = true;
            MarkDocumentChanged(false);
        } else {
            TG_LOG_ERROR(ui::Tr("インポスターを作れませんでした: %s", "Could not create the impostor: %s"), error.c_str());
        }
    }
    if (auto* asset = find(std::exchange(m_pendingImpostorDelete, 0)); asset && asset->impostor.baked) {
        // 画像と .meta はアセットの削除と同じく、ルート内の退避フォルダへ移す（戻せる）。
        for (const auto& path : {asset->impostor.colorPath, asset->impostor.normalPath, asset->impostor.variationPath}) {
            std::error_code error;
            if (path.empty() || !std::filesystem::exists(path, error)) continue;
            if (!m_workspace.Contains(path) || !io::RetireAsset(m_workspace, io::InspectAssetRelations(m_workspace, path)))
                TG_LOG_WARN(ui::Tr("インポスターの画像を退避できませんでした: %s", "Could not move the impostor image aside: %s"), ToUtf8Display(path).c_str());
        }
        const auto settings = asset->impostor.settings;
        asset->impostor = {};
        asset->impostor.settings = settings;
        m_impostors.Remove(m_device, asset->id);
        m_modelShowImpostor = false;
        m_assetRefresh = true;
        MarkDocumentChanged(false);
    }
    // 焼いた画像を GPU へ（読み込み済みなら何もしない）。
    // まだ読んでいないモデルの画像（3072² の PNG が 1 モデル 2〜3 枚）は先にまとめて
    // 裏でデコードしておく。順に読むと数十本の木で数秒かかる。
    std::vector<std::filesystem::path> prefetch;
    for (const auto& asset : m_models) {
        if (!asset.impostor.baked || m_impostors.Find(asset.id) != nullptr) continue;
        prefetch.push_back(asset.impostor.colorPath);
        prefetch.push_back(asset.impostor.normalPath);
        if (!asset.impostor.variationPath.empty()) prefetch.push_back(asset.impostor.variationPath);
    }
    if (!prefetch.empty()) PrefetchImages(prefetch);
    for (const auto& asset : m_models) m_impostors.Sync(m_device, m_pipelineCache, asset);
    if (!prefetch.empty()) DiscardPrefetchedImages();
}
void Application::RenderModelPreviews(ID3D12GraphicsCommandList* commandList) {
    for (const auto& asset : m_models) {
        const auto found = m_modelPreviews.find(asset.id);
        if (found == m_modelPreviews.end()) continue;
        // サムネイルは決まった向きで 1 回だけ描く（中身が変わったら描き直す）。プレビューで回しても変わらない。
        if (!m_renderedModelThumbnails.contains(asset.id)) {
            found->second->Render(m_device, m_pipelineCache, commandList, asset, m_materialLibrary,
                                  m_textureLibrary, m_renderer.GetEnvironment(),
                                  m_renderer.EnvironmentIntensity(), m_renderer.EffectiveLight(),
                                  m_renderer.Exposure().Exposure(), m_renderer.Tonemap(), nullptr, nullptr, true);
            if (found->second->HasThumbnail()) m_renderedModelThumbnails.insert(asset.id);
        }
        // プレビューのウィンドウに出している間だけ、操作中の視点で毎フレーム描く。
        if (!(m_modelPreviewVisible && asset.id == m_selectedModel)) continue;
        const auto* impostor = m_modelShowImpostor ? m_impostors.Find(asset.id) : nullptr;
        found->second->Render(m_device, m_pipelineCache, commandList, asset, m_materialLibrary,
                              m_textureLibrary, m_renderer.GetEnvironment(),
                              m_renderer.EnvironmentIntensity(), m_renderer.EffectiveLight(),
                              m_renderer.Exposure().Exposure(), m_renderer.Tonemap(), nullptr, impostor);
    }
}
void Application::DrawModelPreviewWindow() {
    m_modelPreviewVisible = false;
    if (!m_showModelPreview || HiddenWithAssetBand("###ModelPreview")) return;
    ImGui::SetNextWindowSize(ImVec2(ui::Scaled(440), ui::Scaled(740)), ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(ui::Tr("モデルプレビュー###ModelPreview", "Model Preview###ModelPreview"), &m_showModelPreview,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImGui::End();
        return;
    }
    auto found = std::find_if(m_models.begin(), m_models.end(),
                              [&](const auto& a) { return a.id == m_selectedModel; });
    if (found == m_models.end()) {
        ui::HintText("%s", ui::Tr("モデルを選択してください", "Select a model"));
        ImGui::End();
        return;
    }
    auto& asset = *found;
    auto previewIt = m_modelPreviews.find(asset.id);
    auto* preview = previewIt != m_modelPreviews.end() ? previewIt->second.get() : nullptr;
    m_modelPreviewVisible = true;
    const float size = PreviewPaneSize();
    ImGui::BeginChild("modelPreviewPane", ImVec2(0, size), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    const float side = std::max(ui::Scaled(32), std::min(ImGui::GetContentRegionAvail().x, size));
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                         std::max(0.0f, (ImGui::GetContentRegionAvail().x - side) * 0.5f));
    const auto pos = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##mesh", ImVec2(side, side),
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
    if (preview) {
        if (ImGui::IsItemActive()) {
            const auto d = ImGui::GetIO().MouseDelta;
            // Camera::Orbit はラジアン。ビューポートと同じ感度でピクセルから変換する。
            constexpr float kOrbitRadiansPerPixel = 0.006f;
            if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || ImGui::GetIO().KeyShift)
                preview->GetCamera().Pan(d.x, d.y);
            else
                preview->GetCamera().Orbit(d.x * kOrbitRadiansPerPixel, d.y * kOrbitRadiansPerPixel);
        }
        if (ImGui::IsItemHovered()) {
            const auto& io = ImGui::GetIO();
            preview->GetCamera().Zoom(io.MouseWheel);
            if (!WalkModeTakesKeys() && !io.WantTextInput && !io.KeyCtrl && !io.KeyShift && !io.KeyAlt) {
                if (ImGui::IsKeyPressed(ImGuiKey_F, false)) preview->FocusView();
                else if (ImGui::IsKeyPressed(ImGuiKey_A, false)) preview->FrameView();
            }
        }
        // 画像の背景は透明なので、プレビューでは下に枠の地を敷く（サムネイルは一覧の地がそのまま透ける）。
        ImGui::GetWindowDrawList()->AddRectFilled(pos, ImVec2(pos.x + side, pos.y + side),
                                                  ImGui::GetColorU32(ImGuiCol_FrameBg));
        if (preview->HasOutput())
            ImGui::GetWindowDrawList()->AddImage(
                static_cast<ImTextureID>(preview->OutputHandle().ptr), pos,
                ImVec2(pos.x + side, pos.y + side));
    }
    ImGui::EndChild();
    ImGui::Separator();
    ImGui::BeginChild("modelProperties", ImVec2(0, 0));
    if (preview && ui::Button(ui::Tr("視点を戻す", "Reset View"), ui::kWideButtonWidth)) preview->ResetView();
    ImGui::SameLine();
    ui::HelpMarker(ui::Tr("左ドラッグ: 回転 / 中・Shift+左ドラッグ: パン / ホイール: ズーム" "\n"
                   "プレビュー上で F: 中央へフォーカス / A: 全体表示。寸法の単位はm",
                   "Left-drag: orbit / Middle or Shift+left-drag: pan / Wheel: zoom" "\n"
                   "Over the preview, F: focus center / A: frame all. Dimensions are in m"));
    bool changed = false;
    if (ui::BeginPropertyTable("modelBasic")) {
        char name[256];
        std::snprintf(name, sizeof(name), "%s", asset.name.c_str());
        if (ui::PropertyTextInput(ui::Tr("名前", "Name"), name, sizeof(name),
                                  ui::Tr("ファイル名（拡張子なし）と同じ。変えるとファイルも改名する",
                                         "Same as the file name (without extension). Changing it renames the file"))) {
            if (asset.assetPath.empty()) {
                asset.name = name;
                changed = true;
            } else {
                RequestAssetRename(asset.assetPath, name);
            }
        }
        const bool vegetationSource = renderer::IsVegetationSource(asset.path);
        DrawAssetPathRow(vegetationSource                          ? ui::Tr("植生グラフ", "Vegetation Graph")
                         : renderer::IsBuildingSource(asset.path) ? ui::Tr("建物グラフ", "Building Graph")
                                                                  : ui::Tr("ファイル", "File"), asset.path, m_pendingAssetReveal);
        if (renderer::IsGraphSource(asset.path)) {
            ui::PropertyLabelEmpty("##editGraph");
            if (ui::Button(ui::Tr("編集", "Edit"))) {
                if (vegetationSource) OpenVegetationGraphEditor(asset.path);
                else OpenBuildingGraphEditor(asset.path);
            }
            ui::PropertyEnd();
        }
        if (vegetationSource &&
            ui::PropertyInt(ui::Tr("変種", "Variant"), &asset.sourceVariant, 1, vegetation::kMaxVariants, 1,
                            ui::Tr("同じグラフから作る株の番号。番号ごとに形が違う。形を変えたらインポスターも作り直す",
                                   "Number of the plant built from the graph. Each number has a different shape. "
                                   "Rebake the impostor after changing the shape"))) {
            asset.sourceTime = {};  // 次のフレームの前に作り直す
            changed = true;
        }
        if (asset.geometry) {
            const auto& geo = *asset.geometry;
            ui::PropertyValue(ui::Tr("寸法 X / Y / Z", "Size X / Y / Z"), "%.4f / %.4f / %.4f m",
                              geo.maximum.x - geo.minimum.x, geo.maximum.y - geo.minimum.y,
                              geo.maximum.z - geo.minimum.z);
            m_modelLod = std::clamp(m_modelLod, 0, int(geo.lods.size()) - 1);
            ui::PropertyInt(ui::Tr("表示LOD", "Display LOD"), &m_modelLod, 0, int(geo.lods.size()) - 1, 0,
                            ui::Tr("0が最も詳細です。モデルに含まれるLODから選びます",
                                   "0 is the most detailed. Picks from the LODs in the model"));
            ui::PropertyValue(ui::Tr("三角形数", "Triangles"), "%u", geo.lods[m_modelLod].triangles);
        }
        ui::EndPropertyTable();
    }
    if (ui::Button(ui::Tr("形の元を選ぶ...", "Choose Source..."), ui::kWideButtonWidth)) {
        const auto picked = ShowOpenFileDialog(ui::Tr(L"モデルの形の元を選ぶ", L"Choose Model Source"),
                                               {{ui::Tr(L"FBX / 植生グラフ / 建物グラフ", L"FBX / Vegetation Graph / Building Graph"), L"*.fbx;*.tgvegetation;*.tgbuilding"}});
        if (!picked.empty()) m_pendingModelSource = {asset.id, picked};
    }
    ImGui::SameLine();
    ui::HelpMarker(ui::Tr("モデルの ID を保ったまま、形だけを別の FBX・植生グラフ・建物グラフに替えます。シーンの配置とマテリアルの割り当ては変わりません。"
                          "スロットの並び（植生なら幹・葉・芯）が同じものを選び、替えた後はインポスターを作り直します。"
                          "建物グラフのマテリアルは、並びではなく名前で対応します",
                          "Replaces only the shape with another FBX, vegetation graph or building graph and keeps the model ID, so placements and material "
                          "assignments stay. Pick one with the same slot order (bark, leaves, core for plants) and rebake the impostor afterwards. "
                          "Building graph materials match by name instead of order"));
    if (!asset.error.empty()) ui::HintText("%s", asset.error.c_str());
    // インポスターを焼いてあれば、メッシュの段の後ろにインポスターの段を足す。
    if (asset.geometry && (asset.geometry->lods.size() > 1 || asset.impostor.baked)) {
        const size_t count = asset.geometry->lods.size() + (asset.impostor.baked ? 1 : 0);
        ui::SectionHeader("LOD",
                          ui::Tr("Model Scatter の「LOD 自動」で使います", "Used by \"Auto LOD\" in Model Scatter"));
        if (ui::BeginPropertyTable("modelLods", ui::Tr("インポスターの画面サイズ", "Impostor Screen Size"))) {
            renderer::ModelAsset defaults;
            defaults.geometry = asset.geometry;
            defaults.path = asset.path;
            for (size_t lod = 1; lod < count; ++lod) {
                ImGui::PushID(static_cast<int>(lod));
                // 画面の高さに対する割合を % で見せる。
                float value = renderer::LodScreenSize(asset, lod) * 100.0f;
                const bool impostorLevel = asset.impostor.baked && lod + 1 == count;
                const std::string label = impostorLevel ? ui::Tr("インポスターの画面サイズ", "Impostor Screen Size")
                                                         : "LOD" + std::to_string(lod) + ui::Tr(" の画面サイズ", " Screen Size");
                if (ui::PropertyFloat(label.c_str(), &value, 0.01f, 100.0f,
                                      renderer::LodScreenSize(defaults, lod) * 100.0f,
                                      ui::Tr("モデルの最大寸法が画面の高さに占める割合がこれより小さくなると、"
                                             "この段階以降を使います。カメラの画角（焦点距離）を変えても同じ大きさで替わります",
                                             "When the model's largest dimension takes less than this share of the screen height, "
                                             "this level and beyond are used. Switches at the same size regardless of the field of view"),
                                      "%.2f %%", ImGuiSliderFlags_Logarithmic)) {
                    // 未設定の段も今の値で埋めてから書き換える。手前の段より大きくはしない。
                    std::vector<float> sizes(count - 1);
                    for (size_t i = 1; i < count; ++i) sizes[i - 1] = renderer::LodScreenSize(asset, i);
                    sizes[lod - 1] = std::min(value / 100.0f, lod > 1 ? sizes[lod - 2] : 1.0f);
                    asset.lodScreenSizes = std::move(sizes);
                    changed = true;
                }
                ImGui::PopID();
            }
            ui::EndPropertyTable();
        }
        // 今のカメラの画角で、等倍の株がどの距離で替わるかの目安。
        std::string distances = ui::Tr("今の画角での切り替え距離（等倍）:", "Switch distances at the current field of view (scale 1):");
        for (size_t lod = 1; lod < count; ++lod) {
            char text[32];
            std::snprintf(text, sizeof(text), "%s %.0f m", lod > 1 ? " /" : "",
                          renderer::LodStartDistance(asset, lod, m_renderer.GetCamera().FovY()));
            distances += text;
        }
        ui::HintText("%s", distances.c_str());
    }
    if (asset.geometry) DrawImpostorSection(asset);
    if (asset.geometry) {
        ui::SectionHeader(ui::Tr("マテリアルスロット", "Material Slots"),
                          ui::Tr("既存のマテリアルアセットを割り当てます。未割り当てはグレーで表示します",
                          "Assigns existing material assets. Unassigned slots show in gray"));
        if (ui::BeginPropertyTable("modelMaterials")) {
            for (size_t i = 0; i < asset.geometry->slots.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                // 建物グラフのスロットは並びが変わるので、番号ではなくグラフのマテリアル名で出す。
                const std::string label = renderer::IsBuildingSource(asset.path) ? asset.geometry->slots[i]
                                                                                 : ui::Tr("スロット ", "Slot ") + std::to_string(i + 1);
                changed |= DrawMaterialSlotRow(label.c_str(), asset.materials[i], m_materialLibrary, m_pendingAssetReveal, false);
                ImGui::PopID();
            }
            ui::EndPropertyTable();
        }
    }
    if (changed) {
        MarkDocumentChanged(false);
        m_renderedModelThumbnails.erase(asset.id);
    }
    ImGui::EndChild();
    ImGui::End();
}
// モデルプレビューのインポスター節。作成・作り直し・削除と、焼いた画像での表示の切り替え。
void Application::DrawImpostorSection(renderer::ModelAsset& asset) {
    auto& impostor = asset.impostor;
    bool changed = false;
    static constexpr uint32_t kFrames[] = {8, 12, 16};
    static const char* const kFrameLabels[] = {"8 × 8", "12 × 12", "16 × 16"};
    static constexpr uint32_t kSizes[] = {128, 256, 512};
    static const char* const kSizeLabels[] = {"128 px", "256 px", "512 px"};
    static const ui::LocalizedText kRangeLabels[] = {{"半球", "Hemisphere"}, {"全球", "Full Sphere"}};
    const auto indexOf = [](const auto& values, uint32_t value) {
        for (int i = 0; i < static_cast<int>(std::size(values)); ++i)
            if (values[i] == value) return i;
        return 1;
    };
    ui::SectionHeader(ui::Tr("インポスター", "Impostor"),
                      ui::Tr("画像はモデルの横に「名前_Impostor_C.png / _N.png / _V.png」で保存します",
                      "Images are saved next to the model as \"Name_Impostor_C.png / _N.png / _V.png\""));
    if (ui::BeginPropertyTable("modelImpostor", ui::Tr("インポスターで表示", "Show Impostor"))) {
        int range = impostor.settings.fullSphere ? 1 : 0;
        if (ui::PropertyCombo(ui::Tr("範囲", "Range"), &range, ui::Tr(kRangeLabels).data(), IM_ARRAYSIZE(kRangeLabels), 0,
                              ui::Tr("半球は上から見る物（地面に置く植生や岩）向けで、同じ方向数なら上からの解像度が倍になる。"
                                     "下からも見る物は全球",
                                     "Hemisphere suits things seen from above (vegetation or rocks on the ground) and doubles "
                                     "the resolution from above for the same view count. Use full sphere for things also seen from below"))) {
            impostor.settings.fullSphere = range == 1;
            changed = true;
        }
        int frames = indexOf(kFrames, impostor.settings.frames);
        if (ui::PropertyCombo(ui::Tr("方向数", "Views"), &frames, kFrameLabels, IM_ARRAYSIZE(kFrameLabels), 1,
                              ui::Tr("撮る方向の数。多いほど向きの変化が滑らかになるが、画像が大きくなる",
                                     "Number of capture directions. More gives smoother transitions but larger images"))) {
            impostor.settings.frames = kFrames[frames];
            changed = true;
        }
        int size = indexOf(kSizes, impostor.settings.frameSize);
        if (ui::PropertyCombo(ui::Tr("解像度", "Resolution"), &size, kSizeLabels, IM_ARRAYSIZE(kSizeLabels), 1,
                              ui::Tr("1 方向の画像の一辺。画面で大きく見える距離で使うなら上げる",
                                     "Side length of the image per view. Raise it if seen large on screen"))) {
            impostor.settings.frameSize = kSizes[size];
            changed = true;
        }
        if (impostor.baked) {
            const auto& baked = impostor.bakedSettings;
            const uint32_t atlas = baked.frames * baked.frameSize;
            ui::PropertyValue(ui::Tr("作成済み", "Baked"), ui::Tr("%s・%u×%u・%u px", "%s, %u×%u, %u px"),
                              baked.fullSphere ? ui::Tr("全球", "Full Sphere") : ui::Tr("半球", "Hemisphere"),
                              baked.frames, baked.frames, baked.frameSize);
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip(ui::Tr("作成したときの設定。画像は %u px 四方（色・法線・色むらの重みの 3 枚）",
                                         "Settings used when baked. Images are %u px square (color, normal and variation weight)"),
                                  atlas);
            ImGui::BeginDisabled(m_impostors.Find(asset.id) == nullptr);
            ui::PropertyBool(ui::Tr("インポスターで表示", "Show Impostor"), &m_modelShowImpostor, false,
                             ui::Tr("プレビューを焼いた画像で描き、元のメッシュと見比べる（保存しない）",
                                    "Draws the preview with the baked images to compare with the mesh (not saved)"));
            ImGui::EndDisabled();
        } else {
            ui::PropertyValue(ui::Tr("作成済み", "Baked"), "%s", ui::Tr("なし", "None"));
        }
        ui::EndPropertyTable();
    }
    const uint32_t atlas = impostor.settings.frames * impostor.settings.frameSize;
    const bool tooLarge = atlas > 8192;
    if (tooLarge) ui::HintText("%s", ui::Tr("画像が大きすぎます。方向数 × 解像度は 8192 px までにしてください",
                                            "Image too large. Keep views × resolution within 8192 px"));
    else if (impostor.baked && !(impostor.settings == impostor.bakedSettings))
        ui::HintText("%s", ui::Tr("設定が作成時と違います。作り直すと反映されます",
                                   "Settings differ from the bake. Rebake to apply them"));
    if (impostor.baked && !m_impostors.Find(asset.id))
        ui::HintText("%s", ui::Tr("焼いた画像を読み込めません。作り直してください",
                                   "Cannot load the baked images. Rebake them"));
    else if (impostor.baked && impostor.variationPath.empty())
        ui::HintText("%s", ui::Tr("色むらの重みがありません（幹にも色むらが掛かります）。作り直すと付きます",
                                   "No variation weight (trunks get color variation too). Rebake to add it"));
    ImGui::BeginDisabled(tooLarge);
    if (ui::Button(impostor.baked ? ui::Tr("作り直す", "Rebake") : ui::Tr("作成", "Bake"), ui::kButtonWidth)) m_pendingImpostorBakes.push_back(asset.id);
    ImGui::EndDisabled();
    if (impostor.baked) {
        ImGui::SameLine();
        if (ui::Button(ui::Tr("削除", "Delete"), ui::kButtonWidth)) ImGui::OpenPopup("###DeleteImpostor");
    }
    if (ImGui::BeginPopupModal(ui::Tr("インポスターの削除###DeleteImpostor", "Delete Impostor###DeleteImpostor"), nullptr,
                               ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::TextUnformatted(asset.name.c_str());
        ui::HintText("%s", ui::Tr("焼いた画像（色・法線・色むらの重み）と .meta を、ルート内の退避フォルダへ移します。",
                                   "Moves the baked images (color, normal, variation weight) and .meta to the backup folder in the root."));
        if (ui::Button(ui::Tr("削除", "Delete"), ui::kButtonWidth)) {
            m_pendingImpostorDelete = asset.id;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        if (ui::Button(ui::Tr("キャンセル", "Cancel"), ui::kButtonWidth) || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
    }
    if (changed) MarkDocumentChanged(false);
}
}  // namespace tg
