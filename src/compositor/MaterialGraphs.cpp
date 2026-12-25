#include "compositor/MaterialGraphs.h"

#include "core/Log.h"
#include "core/PathUtf8.h"
#include "material/GraphJson.h"
#include "rhi/Device.h"
#include "rhi/PipelineCache.h"
#include "ui/Localization.h"

#include <pix3.h>

#include <algorithm>
#include <cstring>
#include <initializer_list>
#include <set>

namespace tg::compositor {
namespace {

using material::MaterialChannel;

constexpr const wchar_t* kBakeShader = L"MaterialGraphBake.hlsl";
constexpr D3D12_RESOURCE_STATES kReadState =
    D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
constexpr auto kPollInterval = std::chrono::milliseconds(500);
// 外したテクスチャを残しておく Sync の回数（1 フレームに 1 回呼ばれる）。
constexpr uint32_t kRetireSyncs = 240;

constexpr uint32_t kFlagNormalOpenGl = 1u;
constexpr uint32_t kFlagMipSrgb = 2u;
constexpr uint32_t kFlagMipNormal = 4u;
constexpr uint32_t kFlagMipCoverage = 8u;

// shaders/MaterialGraphBake.hlsl の BakeConstants と一致させる。
struct BakeConstants {
    uint32_t inputs[3] = {};
    uint32_t output = 0;
    uint32_t connected = 0;
    uint32_t colorMask = 0;
    uint32_t flags = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};
static_assert(sizeof(BakeConstants) / sizeof(uint32_t) <= rhi::kRootConstantCount);

// 焼く途中の作業用。ミップごとのビューはここだけが持ち、焼き終えたらコピーして捨てる。
bool CreateScratch(rhi::Device& device, material::TextureSize size, uint32_t mipLevels,
                   DXGI_FORMAT format, rhi::GpuTexture& texture) {
    rhi::TextureDesc desc;
    desc.width = size.width;
    desc.height = size.height;
    desc.mipLevels = mipLevels;
    desc.format = format;
    if (format == DXGI_FORMAT_R8G8B8A8_TYPELESS) {
        desc.srvFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.uavFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    }
    desc.allowUnorderedAccess = true;
    desc.createMipUavs = true;
    desc.createMipSrvs = true;
    desc.debugName = L"MaterialGraphScratch";
    return device.Allocator().CreateTexture2D(desc, texture);
}

}  // namespace

void MaterialGraphs::Destroy(rhi::Device& device, TextureLibrary& textures) {
    for (auto& [path, entry] : m_entries)
        for (TextureId* id : {&entry.baseColor, &entry.normal, &entry.orm, &entry.height}) Retire(*id);
    m_entries.clear();
    for (const auto& [id, remaining] : m_retired) textures.RemoveGenerated(device, id);
    m_retired.clear();
    if (m_created) m_evaluator.Destroy();
    if (m_editCreated) m_editEvaluator.Destroy();
    m_created = m_editCreated = false;
    m_editing.clear();
    m_editGraph = nullptr;
}

void MaterialGraphs::Retire(TextureId& id) {
    if (id != kNoTexture) m_retired.emplace_back(id, kRetireSyncs);
    id = kNoTexture;
}

void MaterialGraphs::Invalidate() {
    if (m_created) m_evaluator.InvalidateAll();
    if (m_editCreated) m_editEvaluator.InvalidateAll();
    for (auto& [path, entry] : m_entries) entry.needsBake = entry.loaded;
}

void MaterialGraphs::SetEditing(const std::filesystem::path& path, const material::Graph* graph,
                                uint64_t revision, bool settled) {
    m_editGraph = graph;
    m_editRevision = revision;
    m_editSettled = settled;
    if (path == m_editing) return;
    // 編集を終えたグラフは、ファイルの中身へ戻す（保存していない変更は消える）。
    if (const auto it = m_entries.find(m_editing); it != m_entries.end()) it->second.writeTime = {};
    m_nextPoll = {};
    m_editing = path;
    m_editRead = false;
    m_editUnreported = false;
    // ノードの ID はグラフの中でだけ一意なので、前のグラフの結果は捨てる。
    if (m_editCreated) {
        m_editEvaluator.Clear();
        m_editEvaluator.ReleasePool();
    }
}

bool MaterialGraphs::AssignMaps(const std::filesystem::path& graphPath, MaterialAsset& asset) const {
    const auto it = m_entries.find(graphPath);
    if (it == m_entries.end() || !it->second.loaded) return false;
    Assign(it->second, asset);
    return true;
}

float MaterialGraphs::OpacityCoverage(const std::filesystem::path& graphPath) const {
    const auto it = m_entries.find(graphPath);
    return it != m_entries.end() ? it->second.coverage : -1.0f;
}

std::string MaterialGraphs::Error(const std::filesystem::path& graphPath) const {
    const auto it = m_entries.find(graphPath);
    if (it == m_entries.end()) return {};
    return it->second.error.empty() ? it->second.bakeError : it->second.error;
}

// ファイルを見て、変わっていれば読み直す。読めないあいだは前の結果を使い続ける
// （外のエディタが書いている途中でも、画が消えないようにする）。
void MaterialGraphs::Poll(const std::filesystem::path& path, Entry& entry) {
    std::error_code ec;
    const auto writeTime = std::filesystem::last_write_time(path, ec);
    const std::string previousError = entry.error;
    if (ec) {
        entry.error = ui::Tr("グラフのファイルが見つかりません", "Graph file not found");
        entry.writeTime = {};
    } else if (writeTime != entry.writeTime) {
        entry.writeTime = writeTime;
        material::Graph graph;
        std::string error;
        std::vector<std::string> warnings;
        if (!material::LoadGraph(path, graph, error, &warnings)) {
            entry.error = error.empty() ? "invalid graph" : error;
        } else if (graph.FindMaterialNode() == nullptr) {
            entry.error = ui::Tr("Material Output がありません", "No Material Output node");
        } else {
            for (const std::string& warning : warnings)
                TG_LOG_WARN("%s: %s", ToUtf8Display(path).c_str(), warning.c_str());
            // 位置やメモだけの変更では焼き直さない。
            entry.needsBake = !entry.loaded || !entry.bakeError.empty() ||
                              material::Hash(graph) != material::Hash(entry.graph);
            entry.graph = std::move(graph);
            entry.loaded = true;
            entry.error.clear();
        }
    }
    if (!entry.error.empty() && entry.error != previousError)
        TG_LOG_ERROR(ui::Tr("マテリアルグラフを読めません: %s（%s）", "Cannot read the material graph: %s (%s)"),
                     ToUtf8Display(path).c_str(), entry.error.c_str());
}

// 編集中のグラフを、ファイルの代わりに読む。
void MaterialGraphs::ReadEditing(Entry& entry) {
    if (m_editGraph == nullptr || (m_editRead && m_editBakedRevision == m_editRevision)) return;
    // 編集を始めたときは、中身が同じでも全ノードの結果を作る。
    entry.needsBake = !m_editRead || !entry.loaded || !entry.bakeError.empty() ||
                      material::Hash(*m_editGraph) != material::Hash(entry.graph);
    entry.graph = *m_editGraph;
    entry.loaded = true;
    entry.error = entry.graph.FindMaterialNode() != nullptr
                      ? std::string() : ui::Tr("Material Output がありません", "No Material Output node");
    m_editRead = true;
    m_editBakedRevision = m_editRevision;
}

bool MaterialGraphs::Sync(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                          MaterialLibrary& materials, TextureLibrary& textures) {
    std::erase_if(m_retired, [&](auto& retired) {
        if (retired.second-- > 0) return false;
        textures.RemoveGenerated(device, retired.first);
        return true;
    });

    std::set<std::filesystem::path> used;
    for (const MaterialAsset& asset : materials.Entries())
        if (!asset.graphPath.empty() && !asset.layerMaterial) used.insert(asset.graphPath);
    if (!m_editing.empty()) used.insert(m_editing);
    std::erase_if(m_entries, [&](auto& item) {
        if (used.contains(item.first)) return false;
        for (TextureId* id : {&item.second.baseColor, &item.second.normal, &item.second.orm, &item.second.height})
            Retire(*id);
        return true;
    });
    if (used.empty()) return false;

    const auto now = std::chrono::steady_clock::now();
    const bool poll = now >= m_nextPoll;
    if (poll) m_nextPoll = now + kPollInterval;

    std::set<std::filesystem::path> baked;
    for (const auto& path : used) {
        const auto [it, inserted] = m_entries.try_emplace(path);
        Entry& entry = it->second;
        const bool editing = path == m_editing;
        if (editing) ReadEditing(entry);
        else if (inserted || poll) Poll(path, entry);
        // シーンを開き直すとライブラリごと空になる。無くなっていたら焼き直す。
        for (TextureId* id : {&entry.baseColor, &entry.normal, &entry.orm, &entry.height}) {
            if (*id != kNoTexture && textures.Find(*id) == nullptr) {
                *id = kNoTexture;
                entry.needsBake = true;
            }
        }
        if (!entry.needsBake) continue;
        entry.needsBake = false;  // 失敗しても毎フレームはやり直さない
        Bake(device, pipelineCache, textures, path, entry, editing);
        if (editing && !m_editSettled) m_editUnreported = true;
        else baked.insert(path);
    }
    if (m_editUnreported && m_editSettled) {
        m_editUnreported = false;
        baked.insert(m_editing);
    }

    bool changed = false;
    std::vector<MaterialAssetId> ids;
    for (const MaterialAsset& asset : materials.Entries())
        if (used.contains(asset.graphPath) && !asset.layerMaterial) ids.push_back(asset.id);
    for (const MaterialAssetId id : ids) {
        MaterialAsset& asset = *materials.FindMutable(id);
        if (!Assign(m_entries.at(asset.graphPath), asset) && !baked.contains(asset.graphPath)) continue;
        materials.MarkThumbnailDirty(id);
        changed = true;
    }
    return changed;
}

bool MaterialGraphs::Assign(const Entry& entry, MaterialAsset& asset) {
    bool changed = false;
    const auto set = [&](auto& target, auto value) {
        if (target == value) return;
        target = value;
        changed = true;
    };
    const auto slot = [&](MapSlot& target, TextureId texture, TextureChannel channel) {
        set(target.texture, texture);
        set(target.channel, channel);
    };
    set(asset.baseColor, entry.baseColor);
    set(asset.normal, entry.normal);
    set(asset.flipNormalGreen, false);  // 焼いた法線は DirectX の向き
    slot(asset.ambientOcclusion, entry.hasAo ? entry.orm : kNoTexture, TextureChannel::R);
    slot(asset.roughness, entry.hasRoughness ? entry.orm : kNoTexture, TextureChannel::G);
    slot(asset.metallic, entry.hasMetallic ? entry.orm : kNoTexture, TextureChannel::B);
    slot(asset.height, entry.height, TextureChannel::R);
    slot(asset.opacity, kNoTexture, TextureChannel::R);  // 不透明度はベースカラーの A
    return changed;
}

void MaterialGraphs::Bake(rhi::Device& device, rhi::PipelineCache& pipelineCache, TextureLibrary& textures,
                          const std::filesystem::path& path, Entry& entry, bool editing) {
    const std::string name = ToUtf8Display(path.filename());
    const std::string previousError = std::exchange(entry.bakeError, {});
    const auto fail = [&](const std::string& reason) {
        entry.bakeError = reason;
        // 編集中は同じエラーのまま何度も焼くので、変わったときだけ記録する。
        if (reason != previousError) TG_LOG_ERROR(ui::Tr("マテリアルグラフを焼けません: %s（%s）", "Cannot bake the material graph: %s (%s)"),
                     name.c_str(), reason.c_str());
    };
    material::Evaluator& evaluator = editing ? m_editEvaluator : m_evaluator;
    if (bool& created = editing ? m_editCreated : m_created; !created) {
        if (pipelineCache.Compiler() == nullptr ||
            !evaluator.Create(device, pipelineCache, *pipelineCache.Compiler()))
            return fail("evaluator");
        created = true;
    }
    evaluator.SetBaseDirectory(path.parent_path());
    material::EvaluateRequest request;
    request.graph = &entry.graph;

    // 編集中は出力ノードが無いこともある。ノードの結果だけ作り、焼いたマップは前のまま残す。
    if (entry.graph.FindMaterialNode() == nullptr) {
        device.WaitForGpu();
        device.Upload().BeginFrame(0);
        if (!device.ExecuteImmediate([&](ID3D12GraphicsCommandList* list) { evaluator.Evaluate(list, request); }))
            fail("ExecuteImmediate");
        return;
    }

    const material::Node& output = *entry.graph.FindMaterialNode();
    const auto linked = [&](MaterialChannel channel) {
        return entry.graph.InputLink(output.id, static_cast<int>(channel)) != nullptr;
    };
    entry.hasAo = linked(MaterialChannel::AO);
    entry.hasRoughness = linked(MaterialChannel::Roughness);
    entry.hasMetallic = linked(MaterialChannel::Metalness);
    const bool cutout = linked(MaterialChannel::Opacity);

    // 大きさが同じテクスチャは中身だけ差し替える（SRV の番号が変わらない）。
    const material::TextureSize size = material::GraphSize(entry.graph);
    const auto prepare = [&](TextureId& id, bool wanted, bool isFloat, const char* suffix) {
        if (const LibraryTexture* current = textures.Find(id);
            current != nullptr && (!wanted || current->texture.width != size.width ||
                                   current->texture.height != size.height))
            Retire(id);
        if (wanted && id == kNoTexture)
            id = textures.CreateGenerated(device, name + suffix, size.width, size.height, isFloat);
        return !wanted || id != kNoTexture;
    };
    if (!prepare(entry.baseColor, linked(MaterialChannel::Albedo) || linked(MaterialChannel::Opacity), false, " BaseColor") ||
        !prepare(entry.normal, linked(MaterialChannel::Normal), false, " Normal") ||
        !prepare(entry.orm, entry.hasAo || entry.hasRoughness || entry.hasMetallic, false, " ORM") ||
        !prepare(entry.height, linked(MaterialChannel::Displacement), true, " Height"))
        return fail(ui::Tr("テクスチャを確保できません", "Cannot allocate textures"));

    struct Target {
        TextureId id;
        const wchar_t* entryPoint;
        std::vector<MaterialChannel> channels;
        uint32_t flags, mipFlags;
        ID3D12PipelineState* pipeline = nullptr;
    };
    const bool openGl = output.params[material::kMaterialParamNormalFormat].i == 1;
    Target targets[] = {
        {entry.baseColor, L"CsBaseColor", {MaterialChannel::Albedo, MaterialChannel::Opacity}, 0,
         kFlagMipSrgb | (cutout ? kFlagMipCoverage : 0u)},
        {entry.normal, L"CsNormal", {MaterialChannel::Normal}, openGl ? kFlagNormalOpenGl : 0u, kFlagMipNormal},
        {entry.orm, L"CsOrm", {MaterialChannel::AO, MaterialChannel::Roughness, MaterialChannel::Metalness}, 0, 0},
        {entry.height, L"CsHeight", {MaterialChannel::Displacement}, 0, 0},
    };
    for (Target& target : targets) {
        target.pipeline = pipelineCache.GetCompute(kBakeShader, target.entryPoint);
        if (target.pipeline == nullptr) return fail("MaterialGraphBake.hlsl");
    }
    ID3D12PipelineState* const mipPipeline = pipelineCache.GetCompute(kBakeShader, L"CsMip");
    ID3D12PipelineState* const mipHeightPipeline = pipelineCache.GetCompute(kBakeShader, L"CsMipHeight");
    ID3D12PipelineState* const fillPipeline = pipelineCache.GetCompute(kBakeShader, L"CsFill");
    ID3D12PipelineState* const coveragePipeline = pipelineCache.GetCompute(kBakeShader, L"CsCoverage");
    if (mipPipeline == nullptr || mipHeightPipeline == nullptr || fillPipeline == nullptr || coveragePipeline == nullptr) return fail("MaterialGraphBake.hlsl");

    rhi::GpuTexture colorScratch, heightScratch;
    rhi::GpuBuffer coverageCount, coverageReadback;
    const auto release = [&] {
        device.DeferRelease(colorScratch);
        device.DeferRelease(heightScratch);
        device.DeferRelease(coverageCount);
        device.DeferRelease(coverageReadback);
    };
    const uint32_t mipLevels = TextureLibrary::MipCount(size.width, size.height);
    if (!CreateScratch(device, size, mipLevels, DXGI_FORMAT_R8G8B8A8_TYPELESS, colorScratch) ||
        (entry.height != kNoTexture &&
         !CreateScratch(device, size, mipLevels, DXGI_FORMAT_R16_FLOAT, heightScratch)) ||
        (cutout && (!device.Allocator().CreateStructuredBuffer(1, sizeof(uint32_t), L"MaterialGraphCoverage", coverageCount, true) ||
                    !device.Allocator().CreateReadbackBuffer(sizeof(uint32_t), L"MaterialGraphCoverageReadback", coverageReadback)))) {
        release();
        return fail(ui::Tr("テクスチャを確保できません", "Cannot allocate textures"));
    }

    // ノードの ID はグラフの中でだけ一意なので、別のグラフの結果が残っていないようにする。
    if (!editing) {
        evaluator.Clear();
        request.targets = {output.id};
    }

    const auto bake = [&](ID3D12GraphicsCommandList* list, const Target& target) {
        LibraryTexture* const destination = textures.FindMutable(target.id);
        if (destination == nullptr) return;
        rhi::GpuTexture& scratch = destination->isFloat ? heightScratch : colorScratch;
        BakeConstants constants;
        constants.flags = target.flags;
        for (uint32_t i = 0; i < target.channels.size(); ++i) {
            const material::Link* link = entry.graph.InputLink(output.id, static_cast<int>(target.channels[i]));
            material::NodeResult* result = link != nullptr ? evaluator.Result(link->fromNode) : nullptr;
            // 評価に失敗したノードの出力は書かれていないので、繋いでいないときの値で焼く。
            if (result == nullptr || !result->error.empty() ||
                link->fromPin >= static_cast<int>(result->outputs.size()))
                continue;
            material::NodeOutput& source = result->outputs[static_cast<size_t>(link->fromPin)];
            if (!source.texture.IsValid()) continue;
            rhi::TransitionIfNeeded(list, source.texture.texture, kReadState);
            constants.inputs[i] = source.texture.texture.SrvIndex();
            constants.connected |= 1u << i;
            if (source.type == material::PinType::Color) constants.colorMask |= 1u << i;
        }
        const auto dispatch = [&](uint32_t mip) {
            constants.output = scratch.MipUavIndex(mip);
            constants.width = std::max(1u, scratch.width >> mip);
            constants.height = std::max(1u, scratch.height >> mip);
            list->SetComputeRoot32BitConstants(0, sizeof(constants) / sizeof(uint32_t), &constants, 0);
            list->Dispatch(rhi::DispatchCount(constants.width), rhi::DispatchCount(constants.height), 1);
        };
        rhi::TransitionIfNeeded(list, scratch, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        list->SetPipelineState(target.pipeline);
        dispatch(0);
        list->SetPipelineState(destination->isFloat ? mipHeightPipeline : mipPipeline);
        constants.flags = target.mipFlags;
        for (uint32_t mip = 1; mip < scratch.mipLevels; ++mip) {
            rhi::TransitionMip(list, scratch, mip - 1, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kReadState);
            constants.inputs[0] = scratch.MipSrvIndex(mip - 1);
            dispatch(mip);
        }
        rhi::TransitionMip(list, scratch, scratch.mipLevels - 1, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kReadState);
        scratch.state = kReadState;

        if (cutout && target.id == entry.baseColor) {
            // 粗いほうから順に、抜けた画素を 1 つ粗いミップの色で埋める。
            list->SetPipelineState(fillPipeline);
            for (uint32_t mip = scratch.mipLevels - 1; mip-- > 0;) {
                rhi::TransitionMip(list, scratch, mip, kReadState, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                constants.inputs[0] = scratch.MipSrvIndex(mip + 1);
                dispatch(mip);
                rhi::TransitionMip(list, scratch, mip, D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kReadState);
            }
            const auto zero = device.Upload().Allocate(sizeof(uint32_t), 256);
            if (zero.IsValid()) {
                std::memset(zero.cpu, 0, sizeof(uint32_t));
                rhi::TransitionIfNeeded(list, coverageCount, D3D12_RESOURCE_STATE_COPY_DEST);
                list->CopyBufferRegion(coverageCount.resource.Get(), 0, zero.resource, zero.offset, sizeof(uint32_t));
                rhi::TransitionIfNeeded(list, coverageCount, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
                list->SetPipelineState(coveragePipeline);
                constants.inputs[0] = scratch.MipSrvIndex(0);
                constants.output = coverageCount.uav.index;
                constants.width = scratch.width;
                constants.height = scratch.height;
                list->SetComputeRoot32BitConstants(0, sizeof(constants) / sizeof(uint32_t), &constants, 0);
                list->Dispatch(rhi::DispatchCount(constants.width), rhi::DispatchCount(constants.height), 1);
                rhi::TransitionIfNeeded(list, coverageCount, D3D12_RESOURCE_STATE_COPY_SOURCE);
                list->CopyBufferRegion(coverageReadback.resource.Get(), 0, coverageCount.resource.Get(), 0, sizeof(uint32_t));
            }
        }

        rhi::TransitionIfNeeded(list, scratch, D3D12_RESOURCE_STATE_COPY_SOURCE);
        rhi::TransitionIfNeeded(list, destination->texture, D3D12_RESOURCE_STATE_COPY_DEST);
        list->CopyResource(destination->texture.resource.Get(), scratch.resource.Get());
        rhi::TransitionIfNeeded(list, destination->texture, kReadState);
        ++destination->version;
    };

    // ノードの定数はアップロードリングから取る。フレームの外なので、GPU が使い終えるのを待って巻き戻す。
    // この待ちは別キューの合成の評価も含むので、読まれている途中のテクスチャを書き換えることもない。
    const auto start = std::chrono::steady_clock::now();
    device.WaitForGpu();
    device.Upload().BeginFrame(0);
    const bool executed = device.ExecuteImmediate([&](ID3D12GraphicsCommandList* list) {
        evaluator.Evaluate(list, request);
        PIXBeginEvent(list, PIX_COLOR(96, 160, 96), "BakeMaterialGraph");
        list->SetComputeRootSignature(pipelineCache.GlobalRootSignature());
        for (const Target& target : targets) bake(list, target);
        PIXEndEvent(list);
    });
    // ExecuteImmediate は GPU の完了まで待つので、数えた結果をここで読める。
    entry.coverage = -1.0f;
    if (void* mapped = nullptr; executed && cutout) {
        const D3D12_RANGE range{0, sizeof(uint32_t)}, written{0, 0};
        if (TG_CHECK_HR(coverageReadback.resource->Map(0, &range, &mapped))) {
            entry.coverage = static_cast<float>(*static_cast<const uint32_t*>(mapped)) /
                             (static_cast<float>(size.width) * static_cast<float>(size.height));
            coverageReadback.resource->Unmap(0, &written);
        }
    }
    release();
    if (executed) {
        for (const uint64_t id : entry.graph.EvaluationOrder({output.id})) {
            const material::NodeResult* result = evaluator.Result(id);
            if (result == nullptr || result->error.empty()) continue;
            fail(std::string(entry.graph.FindNode(id)->def->label) + ": " + result->error);
        }
    }
    // 途中の結果は大きい（1 枚あたり 1K で最大 8 MB）ので、編集中のグラフのほかは持ち続けない。
    if (!editing) evaluator.Clear();
    if (!editing || m_editSettled) evaluator.ReleasePool();
    if (!executed) return fail("ExecuteImmediate");
    if (editing) return;  // 編集のたびに記録しない
    const float ms = std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count();
    TG_LOG_INFO(ui::Tr("マテリアルグラフを焼きました: %s（%u x %u、%.0f ms）", "Baked the material graph: %s (%u x %u, %.0f ms)"),
                name.c_str(), size.width, size.height, ms);
}

}  // namespace tg::compositor
