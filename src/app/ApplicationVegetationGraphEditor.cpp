// 植生グラフエディタ。植生グラフ（.tgvegetation）を編集する別ウィンドウ。
// 左にノードのグラフ、右に 3D のプレビューとパラメータを置く。作りはマテリアルグラフエディタに揃える。
//
// 編集中のグラフはメモリに持ち、別スレッドで形を作って、プレビューとシーンのモデルへ反映する。
// ファイルへは保存したときだけ書く。履歴はシーンと分ける。

#include "app/Application.h"

#include "core/Log.h"
#include "core/PathUtf8.h"
#include "ui/UiStyle.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace tg {

using namespace graphui;

namespace {

// ファイルがほかで書き換えられたかを見る間隔（秒）。
constexpr double kPollSeconds = 0.5;

std::filesystem::file_time_type WriteTime(const std::filesystem::path& path) {
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(path, ec);
    return ec ? std::filesystem::file_time_type{} : time;
}

const char* Text(const ui::LocalizedText& text) {
    const char* result = text.Get();
    return result != nullptr ? result : "";
}
const char* TooltipText(const ui::LocalizedText& text) {
    const char* result = Text(text);
    return result[0] != '\0' ? result : nullptr;
}

// ピンとリンクの色。軸 = 茶、葉カード = 緑、メッシュ = 灰。
ImVec4 PinColor(vegetation::PinType type) {
    switch (type) {
        case vegetation::PinType::Stems: return {0.78f, 0.62f, 0.46f, 1.0f};
        case vegetation::PinType::Cards: return {0.56f, 0.76f, 0.48f, 1.0f};
        default:                         return {0.72f, 0.72f, 0.72f, 1.0f};
    }
}
const char* PinLabel(vegetation::PinType type) {
    switch (type) {
        case vegetation::PinType::Stems: return ui::Tr("軸", "Axes");
        case vegetation::PinType::Cards: return ui::Tr("葉", "Leaves");
        default:                         return ui::Tr("メッシュ", "Mesh");
    }
}

// キャンバスの、植生グラフに固有の部分。
struct VegetationCanvas {
    const vegetation::Graph& graph;

    static ImVec4 CategoryColor(vegetation::NodeCategory category) {
        switch (category) {
            case vegetation::NodeCategory::Stem: return PinColor(vegetation::PinType::Stems);
            case vegetation::NodeCategory::Leaf: return PinColor(vegetation::PinType::Cards);
            case vegetation::NodeCategory::Mesh: return PinColor(vegetation::PinType::Mesh);
            default:                             return {0.84f, 0.84f, 0.80f, 1.0f};
        }
    }
    static int FindPin(const std::vector<vegetation::PinDef>& pins, vegetation::PinType type) {
        const auto found = std::find_if(pins.begin(), pins.end(), [&](const vegetation::PinDef& pin) { return pin.type == type; });
        return found == pins.end() ? -1 : static_cast<int>(found - pins.begin());
    }
    vegetation::PinType TypeOf(const PinRef& pin) const {
        const vegetation::NodeDef& def = *graph.FindNode(pin.node)->def;
        return (pin.output ? def.outputs : def.inputs)[static_cast<size_t>(pin.index)].type;
    }

    NodeView View(const vegetation::Node& node) const {
        NodeView view;
        view.id = node.id;
        view.title = node.name.empty() ? Text(node.def->label) : node.name;
        view.mark = CategoryColor(node.def->category);
        const auto linked = [&](bool output, int index) {
            return std::any_of(graph.links.begin(), graph.links.end(), [&](const vegetation::Link& link) {
                return output ? link.fromNode == node.id && link.fromPin == index : link.toNode == node.id && link.toPin == index;
            });
        };
        const auto pins = [&](const std::vector<vegetation::PinDef>& defs, bool output, std::vector<PinView>& out) {
            for (size_t i = 0; i < defs.size(); ++i)
                out.push_back({PinLabel(defs[i].type), PinColor(defs[i].type), linked(output, static_cast<int>(i)), false});
        };
        pins(node.def->inputs, false, view.inputs);
        pins(node.def->outputs, true, view.outputs);
        return view;
    }
    ImVec4 LinkColor(const vegetation::Link& link) const { return PinColor(TypeOf({link.fromNode, true, link.fromPin})); }
    const std::vector<vegetation::NodeDef>& Defs() const { return vegetation::AllNodeDefs(); }
    int CategoryCount() const { return static_cast<int>(vegetation::NodeCategory::Count); }
    const char* CategoryLabel(int category) const { return vegetation::CategoryLabel(static_cast<vegetation::NodeCategory>(category)).Get(); }
    int Category(const vegetation::NodeDef& def) const { return static_cast<int>(def.category); }
    const char* Label(const vegetation::NodeDef& def) const { return Text(def.label); }
    const char* Tooltip(const vegetation::NodeDef& def) const { return TooltipText(def.tooltip); }
    // 型の合うピンを持つノードだけ。
    bool Offers(const vegetation::NodeDef& def, const PinRef& pin) const {
        return graph.FindNode(pin.node) != nullptr && FindPin(pin.output ? def.inputs : def.outputs, TypeOf(pin)) >= 0;
    }
    void Connect(vegetation::Graph& target, const PinRef& pin, uint64_t node) const {
        const vegetation::NodeDef& def = *target.FindNode(node)->def;
        if (pin.output) target.AddLink(pin.node, pin.index, node, FindPin(def.inputs, TypeOf(pin)));
        else target.AddLink(node, FindPin(def.outputs, TypeOf(pin)), pin.node, pin.index);
    }
    std::string Error(uint64_t) const { return {}; }
    void ClickOutput(const PinRef&) const {}
    std::string Copy(const vegetation::Graph& source, const std::vector<uint64_t>& nodes) const { return vegetation::NodesToJson(source, nodes); }
    std::vector<uint64_t> Paste(vegetation::Graph& target, const std::string& json, float offset) const {
        return vegetation::PasteNodes(target, json, offset, offset);
    }
};

// パラメータ 1 つの行。value を書き換えたら true。
bool ParamRow(const vegetation::ParamDef& def, vegetation::ParamValue& value) {
    using enum vegetation::ParamType;
    const char* label = Text(def.label);
    const char* tooltip = TooltipText(def.tooltip);
    if (def.type == Enum) {
        std::vector<const char*> items;
        for (const ui::LocalizedText& item : def.enumLabels) items.push_back(Text(item));
        int index = std::clamp(static_cast<int>(value[0]), 0, static_cast<int>(items.size()) - 1);
        if (!ui::PropertyCombo(label, &index, items.data(), static_cast<int>(items.size()), static_cast<int>(def.defaultValue[0]), tooltip)) return false;
        value[0] = static_cast<float>(index);
        return true;
    }
    if (def.type == Int) {
        int number = static_cast<int>(std::lround(value[0]));
        if (!ui::PropertyInt(label, &number, static_cast<int>(def.minValue), static_cast<int>(def.maxValue), static_cast<int>(def.defaultValue[0]), tooltip)) return false;
        value[0] = static_cast<float>(number);
        return true;
    }
    // 桁の幅が広い値は対数のスライダーにする（細い枝の太さも、大木の高さも同じ行で狙えるように）。
    const bool integer = def.type == IntRange || def.type == LodInt;
    const bool wide = def.minValue > 0.0f ? def.maxValue / def.minValue >= 50.0f : def.minValue == 0.0f && def.maxValue >= 1000.0f;
    const ImGuiSliderFlags flags = wide ? ImGuiSliderFlags_Logarithmic : ImGuiSliderFlags_None;
    const char* format = integer ? "%.0f" : def.maxValue <= 0.5f ? "%.4f" : def.maxValue >= 80.0f ? "%.1f" : def.maxValue <= 1.0f ? "%.3f" : "%.2f";
    if (def.type == Float) return ui::PropertyFloat(label, &value[0], def.minValue, def.maxValue, def.defaultValue[0], tooltip, format, flags);
    return ui::PropertyFloats(label, value.data(), vegetation::ParamCount(def.type), def.minValue, def.maxValue, def.defaultValue.data(),
                              tooltip, format, flags);
}

}  // namespace

void Application::DestroyVegetationGraphEditor() {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    if (m.build.valid()) m.build.wait();
    m.preview.Destroy(m_device);
    m.canvas.Destroy();
}

// --- 開く・保存する --------------------------------------------------------------

void Application::OpenVegetationGraphEditor(const std::filesystem::path& path) {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    std::error_code ec;
    // モデルが持つパスと同じ書き方に揃える（反映する相手をパスで引くため）。
    std::filesystem::path target = std::filesystem::weakly_canonical(path, ec);
    if (ec) target = path;
    if (!m.path.empty() && m.path == target) {
        m.show = m.focus = true;
        return;
    }
    if (m.dirty) {
        m.show = m.focus = m.confirm = true;
        m.pendingPath = target;
        return;
    }
    LoadVegetationGraphEditor(target);
}

bool Application::LoadVegetationGraphEditor(const std::filesystem::path& path) {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    vegetation::Graph graph;
    std::string error;
    const auto writeTime = WriteTime(path);
    if (!vegetation::LoadGraph(path, graph, error)) {
        TG_LOG_ERROR(ui::Tr("植生グラフを開けません: %s（%s）", "Cannot open the vegetation graph: %s (%s)"),
                     ToUtf8Display(path).c_str(), error.c_str());
        m_toasts.Push(ui::Tr("植生グラフを開けません", "Cannot open the vegetation graph"), error);
        return false;
    }
    const bool same = path == m.path;
    m.path = path;
    m.graph = graph;
    m.saved = std::move(graph);
    m.writeTime = writeTime;
    m.changedOutside = false;
    m.history.Clear();
    m.loadedRevision = ++m.revision;
    m.canvas.OnLoad(same);
    m.loadModels = true;
    if (!same) {
        m.show = m.focus = true;
        m.variant = 1;
        m.lod = 0;
        m.builds.clear();
        m.previewAsset = {};
        m.preview.Destroy(m_device);  // 視点も戻る
    }
    UpdateVegetationGraphDirty();
    return true;
}

void Application::CloseVegetationGraphEditor() {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    m.show = m.focused = m.confirm = false;
    // シーンのモデルは、次の SyncVegetationModels が保存済みのファイルに合わせる。
    m.path.clear();
    m.pendingPath.clear();
    m.graph = m.saved = {};
    m.loadedRevision = ++m.revision;
    m.builds.clear();
    m.previewAsset = {};
    m.history.Clear();
    m.changedOutside = m.loadModels = m.createModels = false;
    UpdateVegetationGraphDirty();
}

bool Application::SaveVegetationGraphEditor() {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    if (!m.dirty) return true;
    if (!vegetation::SaveGraph(m.path, m.graph)) {
        TG_LOG_ERROR(ui::Tr("植生グラフを保存できません: %s", "Cannot save the vegetation graph: %s"), ToUtf8Display(m.path).c_str());
        m_toasts.Push(ui::Tr("植生グラフを保存できません", "Cannot save the vegetation graph"),
                      ui::Tr("変更は未保存のまま保持しています", "The changes are kept unsaved"));
        return false;
    }
    const auto previousTime = std::exchange(m.writeTime, WriteTime(m.path));
    // 動かしただけのときは形が変わらないので、作り直させない。
    if (!VegetationEditorOwns(m.path))
        for (auto& asset : m_models)
            if (asset.path == m.path && asset.sourceTime == previousTime) asset.sourceTime = m.writeTime;
    m.saved = m.graph;
    m.changedOutside = false;
    m_assetRefresh = true;
    UpdateVegetationGraphDirty();
    TG_LOG_INFO(ui::Tr("植生グラフを保存しました: %s", "Saved the vegetation graph: %s"), ToUtf8Display(m.path.filename()).c_str());
    return true;
}

bool Application::SaveGraphEditors() {
    const bool material = SaveMaterialGraphEditor();
    const bool vegetation = SaveVegetationGraphEditor();
    const bool building = SaveBuildingGraphEditor();
    return material && vegetation && building;
}

// 別のシーンやルートへ移った。確認は済んでいるので、保存していない変更は捨てる。
void Application::ResetVegetationGraphEditorForScene() {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    if (m.path.empty()) return;
    m.confirm = false;
    if (!m_workspace.Contains(m.path) || (m.dirty && !LoadVegetationGraphEditor(m.path))) {
        CloseVegetationGraphEditor();
        return;
    }
    m.loadModels = true;
}

void Application::UpdateVegetationGraphDirty() {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    m.dirty = !m.path.empty() && !(m.graph == m.saved);
    const unsigned dirty = (m_sceneDirty & ~kDirtyVegetationGraph) | (m.dirty ? kDirtyVegetationGraph : 0u);
    if (dirty == m_sceneDirty) return;
    m_sceneDirty = dirty;
    UpdateWindowTitle();
}

void Application::CommitVegetationGraph(vegetation::Graph&& changed, uint32_t editId) {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    if (changed == m.graph) return;
    m.history.Push(m.graph, editId);
    m.graph = std::move(changed);
    ++m.revision;
    UpdateVegetationGraphDirty();
}

void Application::StepVegetationGraphHistory(int step) {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    if (!(step < 0 ? m.history.Undo(m.graph) : m.history.Redo(m.graph))) return;
    ++m.revision;
    m.canvas.positionsDirty = true;
    UpdateVegetationGraphDirty();
}

void Application::NewVegetationGraph(const std::filesystem::path& directory) {
    const auto path = m_workspace.UniquePath(directory, ui::Tr("新規植生グラフ", "New Vegetation Graph"), ".tgvegetation");
    vegetation::Graph graph = vegetation::MakeDefaultGraph();
    graph.name = ToUtf8Display(path.stem());
    if (path.empty() || !vegetation::SaveGraph(path, graph)) {
        TG_LOG_ERROR(ui::Tr("グラフを作成できませんでした", "Could not create the graph"));
        return;
    }
    m_pendingAssetReveal = path;
    m_assetRefresh = true;
    OpenVegetationGraphEditor(path);
}

// --- 形の作成と反映 ----------------------------------------------------------------

bool Application::VegetationEditorOwns(const std::filesystem::path& path) const {
    const VegetationGraphEditorState& m = m_vegetationGraphEditor;
    // 開いただけなら、モデルの形はファイルと同じ。
    return !m.path.empty() && m.revision != m.loadedRevision && path == m.path;
}

void Application::LoadModelsOfGraph(const std::filesystem::path& path) {
    std::vector<std::filesystem::path> found;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(path.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
        const std::filesystem::path& file = it->path();
        if (file.extension() != L".tgmodel" ||
            std::any_of(m_models.begin(), m_models.end(), [&](const auto& model) { return model.assetPath == file; })) continue;
        nlohmann::json document;
        if (io::ProjectWorkspace::ReadJson(file, document) && document.contains("source") && m_workspace.Resolve(document["source"]) == path)
            found.push_back(file);
    }
    if (found.empty()) return;
    const io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks, m_skyLibrary,
                               m_renderer, m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
    for (const auto& file : found) io::LoadSharedAsset(m_workspace, file, m_device, m_pipelineCache, refs);
    MarkDocumentChanged(false);
}

void Application::UpdateVegetationGraphEditor() {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    if (m.build.valid() && m.build.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        VegetationBuild built = m.build.get();
        // 別のグラフを開く前に始めたものは捨てる。
        if (built.revision >= m.loadedRevision && !m.path.empty()) m.builds[built.variant] = std::move(built);
    }
    if (m.path.empty()) return;
    if (const double now = ImGui::GetTime(); now >= m.nextPoll) {
        m.nextPoll = now + kPollSeconds;
        const auto writeTime = WriteTime(m.path);
        if (writeTime != std::filesystem::file_time_type{} && writeTime != m.writeTime) {
            // 未保存の変更が無ければ読み直す。あれば編集中のものを残し、編集欄で知らせる。
            if (m.dirty) {
                m.writeTime = writeTime;
                m.changedOutside = true;
            } else if (!LoadVegetationGraphEditor(m.path)) {
                m.writeTime = writeTime;  // 書いている途中かもしれない。次に変わったときに読み直す
            }
        }
    }
    if (std::exchange(m.loadModels, false)) LoadModelsOfGraph(m.path);
    if (std::exchange(m.createModels, false)) CreateVegetationModels(m.path, m.graph);

    // シーンのモデルへの反映は、つまみを離してから（全部の変種を作り直すため）。プレビューはドラッグ中も追う。
    const bool apply = VegetationEditorOwns(m.path) && !ImGui::IsAnyItemActive();
    const auto current = [&](int variant) -> const VegetationBuild* {
        const auto it = m.builds.find(variant);
        return it != m.builds.end() && it->second.revision == m.revision ? &it->second : nullptr;
    };
    if (!m.build.valid()) {
        int next = m.show && current(m.variant) == nullptr ? m.variant : 0;
        if (next == 0 && apply)
            for (const auto& asset : m_models)
                if (asset.path == m.path && current(asset.sourceVariant) == nullptr) { next = asset.sourceVariant; break; }
        if (next != 0) {
            m.buildStart = std::chrono::steady_clock::now();
            m.build = std::async(std::launch::async, [graph = m.graph, next, revision = m.revision] {
                VegetationBuild built{next, revision};
                built.geometry = renderer::BuildVegetation(graph, next, built.error);
                return built;
            });
        }
    }
    if (VegetationEditorOwns(m.path)) {
        for (auto& asset : m_models) {
            if (asset.path != m.path) continue;
            const VegetationBuild* built = current(asset.sourceVariant);
            if (built == nullptr || !built->geometry) continue;
            if (asset.geometry != built->geometry) {
                if (!apply) continue;
                asset.geometry = built->geometry;
                asset.materials.resize(asset.geometry->slots.size());
                asset.error.clear();
                m_renderedModelThumbnails.erase(asset.id);
            }
            // 保存していない形なら時刻を消しておく。エディタを閉じると、保存済みのファイルから作り直される。
            asset.sourceTime = m.dirty ? std::filesystem::file_time_type{} : m.writeTime;
        }
    }

    if (!m.show) return;
    if (const auto it = m.builds.find(m.variant); it != m.builds.end()) {
        // 作れないグラフになっている間は、前の形を出しておく。
        m.previewAsset.error = it->second.error;
        if (it->second.geometry) m.previewAsset.geometry = it->second.geometry;
    }
    const renderer::ModelAsset* source = nullptr;
    for (const auto& asset : m_models)
        if (asset.path == m.path && (source == nullptr || asset.sourceVariant == m.variant)) source = &asset;
    if (source != nullptr) m.previewAsset.materials = source->materials;
    if (m.previewAsset.geometry) {
        m.previewAsset.materials.resize(m.previewAsset.geometry->slots.size());
        m.lod = std::clamp(m.lod, 0, static_cast<int>(m.previewAsset.geometry->lods.size()) - 1);
    }
    m.preview.Prepare(m_device, m.previewAsset, m.lod, false, true);
}

void Application::RenderVegetationGraphPreview(ID3D12GraphicsCommandList* commandList) {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    if (!m.previewVisible || !m.previewAsset.geometry) return;
    m.preview.Render(m_device, m_pipelineCache, commandList, m.previewAsset, m_materialLibrary, m_textureLibrary,
                     m_renderer.GetEnvironment(), m_renderer.EnvironmentIntensity(), m_renderer.EffectiveLight(),
                     m_renderer.Exposure().Exposure(), m_renderer.Tonemap());
}

// --- 窓 --------------------------------------------------------------------------

void Application::DrawVegetationGraphEditor() {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    m.previewVisible = false;
    if (!m.show) {
        m.focused = false;
        return;
    }
    const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(ui::Scaled(1200.0f), ui::Scaled(780.0f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(mainViewport->Pos.x + ui::Scaled(200.0f), mainViewport->Pos.y + ui::Scaled(100.0f)),
                            ImGuiCond_FirstUseEver);
    if (!Headless()) {
        // グラフエディタと同じ出し方（DrawGraphPanel）。撮影のときはメインウィンドウの中に描く。
        ImGuiWindowClass windowClass;
        windowClass.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge;
        windowClass.ViewportFlagsOverrideClear = ImGuiViewportFlags_NoTaskBarIcon;
        windowClass.ParentViewportId = 0;
        ImGui::SetNextWindowClass(&windowClass);
    }
    if (m.focus) {
        ImGui::SetNextWindowFocus();
        m.focus = false;
    }
    std::string title = ui::Tr("植生グラフエディタ", "Vegetation Graph Editor");
    if (!m.path.empty()) title += " - " + ToUtf8Display(m.path.stem()) + (m.dirty ? "*" : "");
    title += "###VegetationGraphEditor";
    // 余白を取らず、区画を 1 本の線で区切る（グラフエディタと同じ）。
    const ImVec2 panelPadding = ImGui::GetStyle().WindowPadding;
    bool open = true;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool visible = ImGui::Begin(title.c_str(), &open,
                                      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                                          (Headless() ? ImGuiWindowFlags_NoSavedSettings : ImGuiWindowFlags_None));
    ImGui::PopStyleVar();
    m.focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (!open) {
        // 未保存のまま閉じるときは、確認の答えが出るまで開いておく。
        if (m.dirty) {
            m.confirm = true;
            m.pendingPath.clear();
        } else {
            CloseVegetationGraphEditor();
        }
    }
    if (!visible || !m.show) {
        ImGui::End();
        return;
    }
    if (m.path.empty()) {
        ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + panelPadding.x, ImGui::GetCursorPosY() + panelPadding.y));
        ui::HintText("%s", ui::Tr("アセットブラウザで植生グラフ（.tgvegetation）を開くか、右クリックで作る",
                                  "Open a vegetation graph (.tgvegetation) in the asset browser, or right-click there to create one"));
        ImGui::End();
        return;
    }

    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float grab = ui::Scaled(ui::kSplitterGrabWidth);
    const float minPanel = ui::TextScaled(340.0f), minCanvas = ui::Scaled(240.0f);
    const float maxCanvas = std::max(minCanvas, available.x - grab - minPanel);
    if (m.panelWidth <= 0.0f) m.panelWidth = ui::TextScaled(430.0f);
    float canvasWidth = std::clamp(available.x - grab - m.panelWidth, minCanvas, maxCanvas);

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##vegetationCanvas", ImVec2(canvasWidth, available.y), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    {
        VegetationCanvas canvas{m.graph};
        vegetation::Graph changed;
        const GraphCanvasResult result = DrawGraphCanvas("vegetationGraphCanvas", m.canvas, m.graph, m.focused, canvas, changed);
        if (result.moved) UpdateVegetationGraphDirty();
        if (result.edited) CommitVegetationGraph(std::move(changed), 0);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::EndChild();
    ImGui::SameLine();
    const float previousWidth = canvasWidth;
    ui::FlushSplitter("vegetationSplitter", true, &canvasWidth, minCanvas, maxCanvas, available.y);
    if (canvasWidth != previousWidth) m.panelWidth = available.x - grab - canvasWidth;
    ImGui::SameLine();
    ImGui::PopStyleVar();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, panelPadding.y));
    ImGui::BeginChild("##vegetationPanel", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    const ImVec2 panel = ImGui::GetContentRegionAvail();
    DrawVegetationGraphPreview(ImVec2(std::floor(panel.x - panelPadding.x), std::floor(std::min(panel.x, panel.y * 0.5f))));
    ImGui::BeginChild("##vegetationParams", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    DrawVegetationGraphParams();
    ImGui::EndChild();
    ImGui::EndChild();

    DrawVegetationGraphConfirm();
    if (ImGui::GetActiveID() == 0) m.history.EndEdit();
    ImGui::End();
}

void Application::DrawVegetationGraphConfirm() {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    constexpr const char* kId = "###VegetationGraphConfirm";
    if (m.confirm && !ImGui::IsPopupOpen(kId)) ImGui::OpenPopup(kId);
    // このウィンドウの中央に出す（メインウィンドウの側に出すと、後ろに隠れることがある）。
    const ImVec2 position = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    ImGui::SetNextWindowPos(ImVec2(position.x + size.x * 0.5f, position.y + size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(ui::Tr("未保存の植生グラフ###VegetationGraphConfirm", "Unsaved Vegetation Graph###VegetationGraphConfirm"),
                                nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ui::HintText(ui::Tr("「%s」に未保存の変更があります。保存しますか？", "\"%s\" has unsaved changes. Save them?"),
                 ToUtf8Display(m.path.stem()).c_str());
    const auto proceed = [&] {
        m.confirm = false;
        ImGui::CloseCurrentPopup();
        const auto next = std::exchange(m.pendingPath, {});
        if (next.empty()) CloseVegetationGraphEditor();
        else LoadVegetationGraphEditor(next);
    };
    if (!m.confirm) ImGui::CloseCurrentPopup();  // シーンの切り替えなどで、確認が要らなくなった
    if (ui::Button(ui::Tr("保存", "Save"), ui::kWideButtonWidth) && SaveVegetationGraphEditor()) proceed();
    ImGui::SameLine();
    if (ui::Button(ui::Tr("保存しない", "Don't Save"), ui::kWideButtonWidth)) proceed();
    ImGui::SameLine();
    if (ui::Button(ui::Tr("キャンセル", "Cancel"), ui::kWideButtonWidth)) {
        m.confirm = false;
        m.pendingPath.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// --- プレビュー --------------------------------------------------------------------

void Application::DrawVegetationGraphPreview(const ImVec2& size) {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;
    if (size.x < 8.0f || size.y < 8.0f) return;
    m.previewVisible = true;
    const float side = std::min(size.x, size.y);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 min(std::floor(origin.x + (size.x - side) * 0.5f), origin.y), max(min.x + side, min.y + side);
    ImGui::SetCursorScreenPos(min);
    ImGui::InvisibleButton("##vegetationPreview", ImVec2(side, side), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
    // 操作はモデルプレビューと同じ。
    const ImGuiIO& io = ImGui::GetIO();
    renderer::Camera& camera = m.preview.GetCamera();
    if (ImGui::IsItemActive()) {
        constexpr float kOrbitRadiansPerPixel = 0.006f;
        if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || io.KeyShift) camera.Pan(io.MouseDelta.x, io.MouseDelta.y);
        else camera.Orbit(io.MouseDelta.x * kOrbitRadiansPerPixel, io.MouseDelta.y * kOrbitRadiansPerPixel);
    }
    if (ImGui::IsItemHovered()) {
        camera.Zoom(io.MouseWheel);
        if (!WalkModeTakesKeys() && !io.WantTextInput && !io.KeyCtrl && !io.KeyShift && !io.KeyAlt) {
            if (ImGui::IsKeyPressed(ImGuiKey_F, false)) m.preview.FocusView();
            else if (ImGui::IsKeyPressed(ImGuiKey_A, false)) m.preview.FrameView();
        }
    }
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float rounding = ImGui::GetStyle().FrameRounding;
    drawList->AddRectFilled(min, max, ImGui::GetColorU32(ImGuiCol_FrameBg), rounding);
    if (m.preview.HasOutput())
        drawList->AddImageRounded(static_cast<ImTextureID>(m.preview.OutputHandle().ptr), min, max, ImVec2(0.0f, 0.0f),
                                  ImVec2(1.0f, 1.0f), IM_COL32_WHITE, rounding);
    drawList->AddRect(min, max, ImGui::GetColorU32(ImGuiCol_Border), rounding, 0, ui::Scaled(1.0f));
    // すぐ終わるときは出さない（編集のたびに点滅しないように）。
    if (m.build.valid() && std::chrono::steady_clock::now() - m.buildStart > std::chrono::milliseconds(500))
        drawList->AddText(ImVec2(min.x + ui::Scaled(8.0f), min.y + ui::Scaled(6.0f)), ImGui::GetColorU32(ImGuiCol_TextDisabled),
                          ui::Tr("作成中…", "Building..."));
    ImGui::SetCursorScreenPos(ImVec2(origin.x, max.y + ImGui::GetStyle().ItemSpacing.y));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

// --- パラメータ --------------------------------------------------------------------

void Application::DrawVegetationGraphParams() {
    VegetationGraphEditorState& m = m_vegetationGraphEditor;

    // ノードを選んでいる間はその値を触りたいので、選んだノードを一番上に出す。
    if (const vegetation::Node* node = m.graph.FindNode(m.canvas.selectedNode)) {
        vegetation::Graph changed = m.graph;
        vegetation::Node& target = *changed.FindNode(node->id);
        const std::vector<vegetation::ParamDef>& params = node->def->params;
        bool edited = false;
        ImGui::PushID(static_cast<int>(node->id));
        ui::SectionHeader(Text(node->def->label), Text(node->def->tooltip));
        if (ui::BeginPropertyTable("vegetationNodeRows")) {
            char name[128];
            std::snprintf(name, sizeof(name), "%s", node->name.c_str());
            if (ui::PropertyTextInput(ui::Tr("名前", "Name"), name, sizeof(name),
                                      ui::Tr("グラフの見出しに出す名前。空なら種類の名前", "Shown as the node's title. Leave empty to use the node type"))) {
                target.name = name;
                edited = true;
            }
            if (node->def->category != vegetation::NodeCategory::Output)
                edited |= ui::PropertyInt(ui::Tr("シード", "Seed"), &target.seedOffset, 0, 99999, 0,
                                          ui::Tr("このノードだけ乱数を変える", "Changes the randomness of this node only"));
            ui::EndPropertyTable();
        }
        // 値の多いノードは、見出しごとに表を分ける。
        for (size_t i = 0; i < params.size();) {
            if (const char* group = Text(params[i].group); group[0] != '\0') ui::SectionHeader(group);
            ImGui::PushID(static_cast<int>(i));
            const bool open = ui::BeginPropertyTable("vegetationParamRows");
            do {
                if (open) edited |= ParamRow(params[i], target.params[i]);
                ++i;
            } while (i < params.size() && Text(params[i].group)[0] == '\0');
            if (open) ui::EndPropertyTable();
            ImGui::PopID();
        }
        ImGui::PopID();
        if (edited) CommitVegetationGraph(std::move(changed), static_cast<uint32_t>(ImGui::GetActiveID()));
    }

    ui::SectionHeader(ui::Tr("プレビュー", "Preview"),
                      ui::Tr("左ドラッグ: 回転 / 中・Shift+左ドラッグ: パン / ホイール: ズーム\nプレビュー上で F: 中央へフォーカス / A: 全体表示\n"
                             "マテリアルは、このグラフから作ったモデルのものを使う",
                             "Left-drag: orbit / Middle or Shift+left-drag: pan / Wheel: zoom\nOver the preview, F: focus center / A: frame all\n"
                             "Uses the materials of the models built from this graph"));
    if (!m.previewAsset.error.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::ErrorColor());
        ImGui::TextWrapped("%s", m.previewAsset.error.c_str());
        ImGui::PopStyleColor();
    }
    if (ui::BeginPropertyTable("vegetationPreviewRows")) {
        ui::PropertyInt(ui::Tr("変種", "Variant"), &m.variant, 1, vegetation::kMaxVariants, 1,
                        ui::Tr("プレビューに出す株の番号。番号ごとに形が違う。保存しない", "Plant shown in the preview. Each number has a different shape. Not saved"));
        if (m.previewAsset.geometry) {
            const renderer::ModelGeometry& geometry = *m.previewAsset.geometry;
            ui::PropertyInt("LOD", &m.lod, 0, static_cast<int>(geometry.lods.size()) - 1, 0,
                            ui::Tr("プレビューに出す段。0 が最も詳細。保存しない", "Level shown in the preview. 0 is the most detailed. Not saved"));
            std::string triangles;
            for (const renderer::ModelLod& lod : geometry.lods) triangles += (triangles.empty() ? "" : " / ") + std::to_string(lod.triangles);
            ui::PropertyValue(ui::Tr("三角形数", "Triangles"), "%s", triangles.c_str());
            ui::PropertyValue(ui::Tr("寸法 X / Y / Z", "Size X / Y / Z"), "%.2f / %.2f / %.2f m", geometry.maximum.x - geometry.minimum.x,
                              geometry.maximum.y - geometry.minimum.y, geometry.maximum.z - geometry.minimum.z);
        }
        ui::EndPropertyTable();
    }

    ui::SectionHeader(ui::Tr("グラフ", "Graph"),
                      ui::Tr("背景を右クリック: ノードを足す\nピンをドラッグ: 繋ぐ（空白に落とすとノードを足して繋ぐ）\n"
                             "中ドラッグ: 移動 / ホイール: 拡大縮小 / A: 全体を表示\n"
                             "Delete: 消す / Ctrl+C・V・D: コピー・貼り付け・複製\nCtrl+Z・Y: 元に戻す・やり直す / Ctrl+S: 保存",
                             "Right-click the background: add a node\nDrag a pin: connect (drop on empty space to add and connect a node)\n"
                             "Middle drag: pan / Wheel: zoom / A: show all\n"
                             "Delete: remove / Ctrl+C, V, D: copy, paste, duplicate\nCtrl+Z, Y: undo, redo / Ctrl+S: save"));
    if (m.changedOutside) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::WarnColor());
        ImGui::TextWrapped("%s", ui::Tr("ファイルがほかで書き換えられています。保存すると上書きします",
                                        "The file was changed elsewhere. Saving overwrites it"));
        ImGui::PopStyleColor();
    }
    if (ui::BeginPropertyTable("vegetationGraphRows")) {
        ui::PropertyValue(ui::Tr("ファイル", "File"), "%s", ToUtf8Display(m.path.filename()).c_str());
        ui::PropertyLabelEmpty("##saveButtons");
        ImGui::BeginDisabled(!m.dirty);
        if (ui::Button(ui::Tr("保存", "Save"))) SaveVegetationGraphEditor();
        ImGui::SetItemTooltip("Ctrl+S");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!m.history.CanUndo());
        if (ui::Button(ui::Tr("元に戻す", "Undo"))) StepVegetationGraphHistory(-1);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!m.history.CanRedo());
        if (ui::Button(ui::Tr("やり直す", "Redo"))) StepVegetationGraphHistory(1);
        ImGui::EndDisabled();
        ui::PropertyEnd();

        vegetation::Graph changed = m.graph;
        int seed = static_cast<int>(std::min(m.graph.seed, 99999u));
        bool edited = ui::PropertyInt(ui::Tr("シード", "Seed"), &seed, 0, 99999, 1,
                                      ui::Tr("グラフ全体の乱数の種。すべての変種の形が変わる", "Random seed of the whole graph. Changes the shape of every variant"));
        if (edited) changed.seed = static_cast<uint32_t>(std::max(seed, 0));
        edited |= ui::PropertyInt(ui::Tr("変種の数", "Variants"), &changed.variants, 1, vegetation::kMaxVariants, 3,
                                  ui::Tr("「モデルを作る」で作る、形違いの株の数", "Number of different plants made by Create Models"));
        if (edited) CommitVegetationGraph(std::move(changed), static_cast<uint32_t>(ImGui::GetActiveID()));
        ui::EndPropertyTable();
    }

    // --- モデル ---
    std::vector<uint64_t> models, baked;
    int missing = 0;
    for (int variant = 1; variant <= m.graph.variants; ++variant)
        missing += std::none_of(m_models.begin(), m_models.end(), [&](const auto& asset) { return asset.path == m.path && asset.sourceVariant == variant; });
    for (const auto& asset : m_models) {
        if (asset.path != m.path) continue;
        models.push_back(asset.id);
        if (asset.impostor.baked) baked.push_back(asset.id);
    }
    ui::SectionHeader(ui::Tr("モデル", "Models"),
                      ui::Tr("シーンに置くのは、グラフから作ったモデル（.tgmodel）。変種ごとに 1 つ作る。マテリアルとインポスターはモデルが持つ。\n"
                             "グラフの変更は、開いているシーンのモデルにすぐ反映される。インポスターは自動では変わらないので、形を決めたら作り直す",
                             "Scenes use models (.tgmodel) built from the graph, one per variant. Materials and impostors belong to the models.\n"
                             "Graph changes show up in the open scene right away. Impostors do not follow, so rebake them once the shape is settled"));
    if (ui::BeginPropertyTable("vegetationModelRows")) {
        ui::PropertyValue(ui::Tr("モデル", "Models"), ui::Tr("%d 個", "%d"), static_cast<int>(models.size()));
        ui::EndPropertyTable();
    }
    ImGui::BeginDisabled(missing == 0 || !m.previewAsset.error.empty());
    if (ui::Button(ui::Tr("モデルを作る", "Create Models"), ui::kWideButtonWidth)) m.createModels = true;
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", missing == 0 ? ui::Tr("すべての変種のモデルがある", "Every variant already has a model")
                                             : ui::Tr("足りない変種のモデルを、グラフと同じフォルダに作る", "Creates models for the missing variants next to the graph"));
    ImGui::SameLine();
    ImGui::BeginDisabled(baked.empty() || !m_pendingImpostorBakes.empty());
    if (ui::Button(ui::Tr("インポスターを作り直す", "Rebake Impostors"), ui::kWideButtonWidth * 1.4f)) m_pendingImpostorBakes = baked;
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", baked.empty() ? ui::Tr("インポスターを作ったモデルが無い。最初の 1 回はモデルプレビューで作る",
                                                       "No model has an impostor yet. Bake the first one in Model Preview")
                                              : ui::Tr("このグラフのモデルのうち、インポスターがあるものを今の形で作り直す",
                                                       "Rebakes the models of this graph that already have an impostor, using the current shape"));
}

}  // namespace tg
