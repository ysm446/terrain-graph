// 歩行モードの人形と運転モードの車が当たる物（配置したモデル）を集める。
//
// - Model Place（建物など）は CPU の設定から、Model Scatter（木・岩）は点を GPU から読み戻して置き場所を決める。
//   置き方の式は、描画（ModelPreview.hlsl の LoadInstance と InstanceCulling.hlsl の CsCull）と同じ。
// - 植生グラフのモデルは幹だけ、ほかは不透明な部品だけを当たりにする（葉や草には当たらない）。
// - 表示フラグで隠した出力の物には当たらない。
// 当たりの計算は character/Obstacles。設計は docs/design/drive-mode.md の「当たり」。

#include "app/Application.h"

#include "core/Log.h"
#include "ui/UiStyle.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>

using namespace DirectX;

namespace tg {
namespace {

// 散布した岩を粗くする格子の分割数と、ほかの形の三角形が多すぎるときの分割数とその枚数。
constexpr uint32_t kRockCells = 8, kLargeCells = 48;
constexpr size_t kMaxExactTriangles = 200000;
// 当たる高さの下限（m）。これより低い岩は踏み越え、低い木（低木とハイマツ）は押し分けて進む。
constexpr float kRockHeight = 0.15f, kTreeHeight = 3.0f;
// 人形が踏み上がれる段の高さ、体の半径、当たりを調べる頭の高さ（m）。
constexpr float kStepUp = 0.45f, kBodyRadius = 0.25f, kBodyTop = 1.7f;
// 1 回に動かす距離の上限（m）。速く動いても、薄い壁を抜けない。
constexpr float kSlideStep = 0.2f;
// 当たった物に沿って進む速さがこれより遅ければ、止められたとみなす（m/s）。
constexpr float kBlockedSpeed = 0.3f;

struct Hash {
    uint64_t value = 1469598103934665603ull;
    void Bytes(const void* data, size_t size) {
        const auto* bytes = static_cast<const unsigned char*>(data);
        for (size_t i = 0; i < size; ++i) value = (value ^ bytes[i]) * 1099511628211ull;
    }
    template <typename T>
    void Add(const T& item) {
        static_assert(std::is_arithmetic_v<T> || std::is_pointer_v<T>);
        Bytes(&item, sizeof(item));
    }
};

XMFLOAT3 PivotOf(const renderer::ModelGeometry& geometry) {
    return {(geometry.minimum.x + geometry.maximum.x) * 0.5f, geometry.minimum.y, (geometry.minimum.z + geometry.maximum.z) * 0.5f};
}
float SizeOf(const renderer::ModelGeometry& geometry) {
    return std::max({geometry.maximum.x - geometry.minimum.x, geometry.maximum.y - geometry.minimum.y, geometry.maximum.z - geometry.minimum.z, 0.0001f});
}

}  // namespace

const character::ObstacleShape& Application::ObstacleShapeOf(const renderer::ModelAsset& model, bool scattered) {
    ObstacleSet::Shape& entry = m_obstacles.shapes[{model.id, scattered}];
    // 切り抜く材質かどうかも形に効く。
    uint64_t cutouts = 0;
    for (size_t i = 0; i < model.materials.size() && i < 64; ++i) {
        const auto* material = m_materialLibrary.Find(model.materials[i]);
        if (material != nullptr && material->AlphaCutoff() > 0.0f) cutouts |= 1ull << i;
    }
    if (entry.geometry == model.geometry && entry.cutouts == cutouts) return entry.shape;
    entry.geometry = model.geometry;
    entry.cutouts = cutouts;
    entry.shape = {};
    const renderer::ModelGeometry& geometry = *model.geometry;
    if (geometry.lods.empty()) return entry.shape;
    const XMFLOAT3 pivot = PivotOf(geometry);
    if (renderer::IsVegetationSource(model.path)) {
        // スロット 0 が幹。
        for (const renderer::ModelPart& part : geometry.lods.front().parts) {
            if (part.slot != 0) continue;
            const std::vector<character::Post> posts = character::MeasurePosts(part.mesh, pivot);
            entry.shape.posts.insert(entry.shape.posts.end(), posts.begin(), posts.end());
        }
        entry.shape.minHeight = kTreeHeight;
    } else {
        const renderer::ModelLod& lod = scattered ? geometry.lods.back() : geometry.lods.front();
        const uint32_t cells = scattered && !renderer::IsBuildingSource(model.path) ? kRockCells : lod.triangles > kMaxExactTriangles ? kLargeCells : 0;
        for (const renderer::ModelPart& part : lod.parts) {
            if (part.slot < 64 && (cutouts & (1ull << part.slot)) != 0) continue;
            character::AppendTriangles(entry.shape, part.mesh, pivot, SizeOf(geometry), cells);
        }
        entry.shape.minHeight = scattered ? kRockHeight : 0.0f;
    }
    character::ComputeBounds(entry.shape, geometry.maximum.y - geometry.minimum.y);
    return entry.shape;
}

void Application::ClearObstacles() {
    m_obstacles = {};
}

void Application::UpdateObstacles() {
    const auto modelOf = [&](uint64_t id) -> const renderer::ModelAsset* {
        const auto found = std::find_if(m_models.begin(), m_models.end(), [&](const auto& m) { return m.id == id; });
        return found != m_models.end() && found->geometry ? &*found : nullptr;
    };
    const auto hidden = [&](const std::vector<graph::GraphId>& outputs) {
        return std::all_of(outputs.begin(), outputs.end(), [&](graph::GraphId output) { return OutputHidden(output); });
    };
    const float sizeMeters = m_renderer.PlaneSize();
    const float zeroElevation = TerrainBaseElevation() + m_renderer.DisplacementScale() * 0.5f;

    // --- 何も変わっていなければ、前に集めたものを使う ---
    Hash hash;
    const auto addModel = [&](uint64_t id) {
        const renderer::ModelAsset* model = modelOf(id);
        hash.Add(id);
        hash.Add(model != nullptr ? model->geometry.get() : nullptr);
        if (model == nullptr) return;
        for (const compositor::MaterialAssetId material : model->materials) {
            const auto* asset = m_materialLibrary.Find(material);
            hash.Add(asset != nullptr && asset->AlphaCutoff() > 0.0f);
        }
    };
    hash.Add(sizeMeters);
    hash.Add(zeroElevation);
    for (const auto& scatter : m_modelScatters) {
        if (hidden(scatter.outputs)) continue;
        const compositor::PlacementPointSet* points = nullptr;
        const PlacementPointsState state = PlacementPointsOf(scatter.source, &points);
        if (state == PlacementPointsState::Evaluating) return;  // 終わるまで、前のものを使う
        if (state != PlacementPointsState::Ready || points == nullptr) continue;
        const graph::ModelScatterSettings& s = scatter.settings;
        hash.Add(scatter.node);
        hash.Add(scatter.source);
        hash.Add(PlacementPointsRevision(scatter.source));
        for (const float value : {s.scaleMin, s.scaleMax, s.sizeAtZero, s.alignToNormal, s.offset}) hash.Add(value);
        hash.Add(s.seed);
        hash.Add(s.usePointSize);
        for (const graph::ModelChoice& choice : s.models) {
            addModel(choice.model);
            hash.Add(choice.weight);
        }
    }
    for (const auto& place : m_modelPlaces) {
        if (hidden(place.outputs)) continue;
        hash.Add(place.node);
        addModel(place.settings.model);
        hash.Add(place.settings.offset);
        for (const graph::ModelPlacement& p : place.settings.placements) {
            for (const float value : {p.u, p.v, p.elevationMeters, p.yawDegrees, p.scale}) hash.Add(value);
        }
    }
    if (m_obstacles.ready && hash.value == m_obstacles.key) return;

    // --- 集め直す ---
    const auto started = std::chrono::steady_clock::now();
    m_obstacles.key = hash.value;
    m_obstacles.ready = true;
    character::Obstacles& world = m_obstacles.world;
    world.Clear();
    for (const auto& place : m_modelPlaces) {
        const renderer::ModelAsset* model = hidden(place.outputs) ? nullptr : modelOf(place.settings.model);
        if (model == nullptr) continue;
        const character::ObstacleShape& shape = ObstacleShapeOf(*model, false);
        const uint32_t posts = shape.posts.empty() ? 0 : world.AddShape({.posts = shape.posts, .minHeight = shape.minHeight, .height = shape.height, .reach = shape.reach});
        for (const graph::ModelPlacement& p : place.settings.placements) {
            const float yaw = XMConvertToRadians(p.yawDegrees), scale = std::max(p.scale, graph::kModelPlaceScaleMin);
            const float c = std::cos(yaw) * scale, s = std::sin(yaw) * scale;
            const XMFLOAT4X4 matrix(c, 0, s, 0, 0, scale, 0, 0, -s, 0, c, 0, (p.u - 0.5f) * sizeMeters,
                                    p.elevationMeters - zeroElevation + place.settings.offset, (p.v - 0.5f) * sizeMeters, 1);
            world.PlaceLarge(shape, matrix, scale);
            if (!shape.posts.empty()) world.Place(posts, matrix, scale);
        }
    }
    std::vector<XMFLOAT4> points, attributes;
    for (const auto& scatter : m_modelScatters) {
        if (hidden(scatter.outputs)) continue;
        // 当たる形が 1 つも無い配置（草など）は、点を読まない。
        struct Choice {
            character::ScatterPlacement placement;
            uint32_t shape = 0;
        };
        std::vector<Choice> choices;
        const graph::ModelScatterSettings& s = scatter.settings;
        float total = 0.0f, cumulative = 0.0f;
        for (const graph::ModelChoice& choice : s.models) {
            if (modelOf(choice.model) != nullptr) total += std::max(choice.weight, 0.0f);
        }
        if (total <= 0.0f) continue;
        const float scaleMax = std::max(s.scaleMin, s.scaleMax);
        for (const graph::ModelChoice& choice : s.models) {
            const renderer::ModelAsset* model = modelOf(choice.model);
            if (model == nullptr || choice.weight <= 0.0f) continue;
            const float start = cumulative / total;
            cumulative += choice.weight;
            const character::ObstacleShape& shape = ObstacleShapeOf(*model, true);
            if (shape.Empty() || (!s.usePointSize && shape.height * scaleMax < shape.minHeight)) continue;
            choices.push_back({{.seed = static_cast<uint32_t>(s.seed), .weightStart = start, .weightEnd = cumulative / total,
                                .scaleMin = s.scaleMin, .scaleMax = scaleMax, .align = s.alignToNormal, .offset = s.offset,
                                .sizeShrink = 1.0f - std::clamp(s.sizeAtZero, 0.0f, 1.0f), .usePointSize = s.usePointSize,
                                .modelSize = SizeOf(*model->geometry)},
                               world.AddShape(shape)});
        }
        if (choices.empty() || !ReadbackPlacementPoints(scatter.source, points, attributes)) continue;
        const uint32_t count = static_cast<uint32_t>(points.size() / 2);
        for (uint32_t i = 0; i < count; ++i) {
            for (const Choice& choice : choices) {
                XMFLOAT4X4 matrix;
                float scale = 1.0f;
                if (!character::PlaceScattered(choice.placement, i, points[i], points[count + i], attributes.empty() ? nullptr : &attributes[i], matrix, scale)) continue;
                world.Place(choice.shape, matrix, scale);
                break;
            }
        }
    }
    world.Build();
    // 物が現れたか消えた。置いてある車の高さを確かめ直す。
    m_drive.groundChanged = true;
    TG_LOG_INFO(ui::Tr("歩行モード: 当たる物を集めました（木と岩 %zu 個、建物の三角形 %zu 枚、%.0f ms）",
                       "Walk mode: gathered the obstacles (%zu trees and rocks, %zu building triangles, %.0f ms)"),
                world.Count(), world.LargeTriangles(), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count());
}

float Application::StandingHeight(float x, float z, float feetY) {
    const float terrain = WalkGroundHeight(x, z);
    float top = 0.0f;
    return m_obstacles.world.Height(x, z, terrain, std::max(terrain, feetY) + kStepUp, top) ? top : terrain;
}

character::GroundHeight Application::WalkerGround() {
    return [this](float x, float z) { return StandingHeight(x, z, m_walk.controller.Y()); };
}

bool Application::KeepOutOfObstacles(float fromX, float fromZ) {
    if (m_obstacles.world.Empty()) return false;
    character::WalkController& walker = m_walk.controller;
    const float dx = walker.X() - fromX, dz = walker.Z() - fromZ;
    const int steps = std::max(1, static_cast<int>(std::ceil(std::hypot(dx, dz) / kSlideStep)));
    const float half = std::max(m_renderer.PlaneSize() * 0.5f - 1.0f, 0.0f);
    float x = fromX, z = fromZ;
    bool pushed = false;
    for (int i = 0; i < steps; ++i) {
        x += dx / static_cast<float>(steps);
        z += dz / static_cast<float>(steps);
        // 跳んでいる間は足の高さから、歩いている間は踏み上がれる高さから上を調べる。
        const float feet = walker.Airborne() ? walker.Y() : std::max(walker.Y(), StandingHeight(x, z, walker.Y()));
        bool moved = false;
        m_obstacles.world.Push(x, z, kBodyRadius, feet + (walker.Airborne() ? 0.05f : kStepUp), feet + kBodyTop, moved);
        pushed = pushed || moved;
    }
    if (!pushed) return false;
    const float pushX = x - walker.X(), pushZ = z - walker.Z(), length = std::hypot(pushX, pushZ);
    if (length > 1.0e-5f) walker.Block(pushX / length, pushZ / length);  // 壁の前で足踏みしない
    walker.Shift(std::clamp(x, -half, half), std::clamp(z, -half, half), WalkerGround());
    return walker.Speed() < kBlockedSpeed;
}

bool Application::SpaceIsFree(float x, float z, float radius, float minY, float maxY) {
    bool moved = false;
    m_obstacles.world.Push(x, z, radius, minY, maxY, moved);
    return !moved;
}

bool Application::CarFits() {
    const vehicle::CarShape& shape = *m_drive.car.shape;
    const XMFLOAT4X4 pose = m_drive.car.Pose().body;
    const XMMATRIX body = XMLoadFloat4x4(&pose);
    const float radius = shape.halfWidth, reach = shape.frontZ - radius;
    for (const float part : {-1.0f, -0.33f, 0.33f, 1.0f}) {
        XMFLOAT3 at;
        XMStoreFloat3(&at, XMVector3TransformCoord(XMVectorSet(0.0f, shape.suspension.climb, reach * part, 1.0f), body));
        if (!SpaceIsFree(at.x, at.z, radius, at.y, at.y + shape.height * 0.75f)) return false;
    }
    return true;
}

}  // namespace tg
