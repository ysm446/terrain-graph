// マテリアルグラフエディタ。マテリアルグラフ（.sgraph）を編集する別ウィンドウ。
// 左にノードのグラフ、右にプレビューとパラメータを置く。作りは city-graph のマテリアルエディタに倣う。
//
// 編集中のグラフはメモリに持ち、SyncMaterialGraphs が焼いてシーンへ反映する。ファイルへは保存したときだけ書く。
// 履歴はシーンと分ける（焦点がこのウィンドウにあるときの Ctrl+Z / Ctrl+S はこちらに効く）。

#include "app/Application.h"

#include "app/GraphCanvas.h"
#include "core/ColorSpace.h"
#include "core/FileDialog.h"
#include "core/Log.h"
#include "core/PathUtf8.h"
#include "io/MaterialGraphIo.h"
#include "material/GraphJson.h"
#include "ui/UiStyle.h"

#include <imgui-node-editor/imgui_node_editor.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <iterator>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace ed = ax::NodeEditor;

namespace tg {

using namespace graphui;

namespace {

constexpr const char* kAddNodePopup = "materialAddNode";
constexpr const char* kNodeMenuPopup = "materialNodeMenu";
// 貼り付け・複製したノードを、元の位置からずらす量（キャンバス座標）。
constexpr float kPasteOffset = 40.0f;
// ファイルがほかで書き換えられたかを見る間隔（秒）。
constexpr double kPollSeconds = 0.5;

// ノードの定義（src/material/）はほかのプロジェクトと共通で、表示名は日本語だけを持つ。英語の表示名はここで引く。
// 表に無いものは日本語のまま出す。
const char* Label(const char* japanese) {
    if (ui::CurrentLanguage() != ui::Language::English) return japanese;
    static const std::unordered_map<std::string_view, const char*> kEnglish = {
        {"ノイズ", "Noise"}, {"形状", "Shape"}, {"パターン", "Pattern"}, {"調整", "Adjust"}, {"フィルタ", "Filter"},
        {"ブレンド", "Blend"}, {"カラー", "Color"}, {"導出", "Derive"}, {"入出力", "I/O"},
        {"ぎざぎざの数", "Teeth"}, {"ぎざぎざの深さ", "Tooth Depth"}, {"しきい値", "Threshold"}, {"ずらし", "Offset"},
        {"とがり", "Sharpness"}, {"ばらつき", "Jitter"}, {"ぼかし", "Blur"}, {"アルファ", "Alpha"}, {"オクターブ", "Octaves"},
        {"オフセット", "Offset"}, {"ガンマ", "Gamma"}, {"グラデーション", "Gradient"}, {"ゲイン", "Gain"},
        {"コントラスト", "Contrast"}, {"サイズ", "Size"}, {"サンプル数", "Samples"}, {"スケール", "Scale"},
        {"スケール Y", "Scale Y"}, {"スケールのばらつき", "Scale Jitter"}, {"タイル", "Tiling"}, {"ディテール", "Detail"},
        {"ファイル", "File"}, {"ベベル", "Bevel"}, {"ベース", "Base"}, {"マスあたりの数", "Count per Cell"}, {"マスク", "Mask"},
        {"モード", "Mode"}, {"上限", "Maximum"}, {"下限", "Minimum"}, {"不透明度", "Opacity"}, {"乱数", "Random"},
        {"互生", "Alternate"}, {"対生", "Opposite"}, {"束生", "Fascicled"}, {"付き方", "Arrangement"}, {"位置", "Position"},
        {"位置のばらつき", "Position Jitter"}, {"側枝の数", "Side Twigs"}, {"側枝の長さ", "Side Length"},
        {"側枝の開き", "Side Angle"}, {"傾斜", "Slope"}, {"先の葉の大きさ", "Tip Leaf Size"}, {"入力", "Input"},
        {"入力 白", "Input White"}, {"入力 黒", "Input Black"}, {"円", "Circle"}, {"出力", "Output"},
        {"出力 白", "Output White"}, {"出力 黒", "Output Black"}, {"切れ込み", "Notch"}, {"列", "Columns"}, {"行", "Rows"},
        {"前景", "Foreground"}, {"背景", "Background"}, {"勾配", "Gradient"}, {"半径", "Radius"}, {"取り出し方", "Method"},
        {"向き", "Direction"}, {"回転", "Rotation"}, {"回転のばらつき", "Rotation Jitter"}, {"多角形", "Polygon"},
        {"矩形", "Rectangle"}, {"大きさ", "Size"}, {"大きさのばらつき", "Size Jitter"}, {"太さ", "Thickness"}, {"密度", "Density"},
        {"幅", "Width"}, {"平均", "Average"}, {"広い所", "Widest Point"}, {"強さ", "Strength"}, {"形", "Shape"},
        {"形式", "Format"}, {"彩度", "Saturation"}, {"色相", "Hue"}, {"明度", "Brightness"}, {"輝度", "Luminance"},
        {"往復", "Mirrored"}, {"線形", "Linear"}, {"放射", "Radial"}, {"扇形", "Fan"}, {"掌状", "Palmate"}, {"葉身", "Blade"},
        {"曲がり", "Bend"}, {"最大", "Maximum"}, {"最小", "Minimum"}, {"本数", "Count"}, {"枝", "Stem"},
        {"枝の太さ", "Stem Thickness"}, {"枝の長さ", "Stem Length"}, {"横", "Horizontal"}, {"縦", "Vertical"},
        {"法線", "Normal"}, {"法線の形式", "Normal Format"}, {"目地", "Gap"}, {"破線の数", "Dashes"},
        {"破線の長さ", "Dash Length"}, {"種類", "Type"}, {"範囲", "Range"}, {"縦横比を保つ", "Keep Aspect"}, {"色", "Color"},
        {"葉", "Leaf"}, {"葉の大きさ", "Leaf Size"}, {"葉の数", "Leaves"}, {"葉の開き", "Leaf Angle"}, {"葉柄", "Petiole"},
        {"葉脈", "Veins"}, {"葉脈の数", "Vein Count"}, {"葉脈の深さ", "Vein Depth"}, {"裂片の数", "Lobes"},
        {"角の丸み", "Corner Radius"}, {"角度", "Angle"}, {"距離", "Distance"}, {"輝度のばらつき", "Luminance Jitter"},
        {"辺の数", "Sides"}, {"重なり", "Overlap"}, {"重なりを避ける", "Avoid Overlap"},
        {"針葉の数", "Needles"}, {"針葉の長さ", "Needle Length"}, {"先の針葉の長さ", "Tip Needle Length"},
        {"針葉の太さ", "Needle Thickness"}, {"針葉の開き", "Needle Angle"}, {"平たさ", "Flatness"}, {"長さ", "Length"},
        {"間引き", "Thinning"}, {"高さ", "Height"}, {"高さ A", "Height A"}, {"高さ B", "Height B"},
    };
    const auto it = kEnglish.find(japanese);
    return it != kEnglish.end() ? it->second : japanese;
}

// 説明は日本語だけなので、英語の表示では出さない。
const char* Tooltip(const char* japanese) {
    return (japanese[0] != '\0' && ui::CurrentLanguage() != ui::Language::English) ? japanese : nullptr;
}

// ピンの型ごとの色（Gray = 灰、Color = 水色）。リンクは繋ぎ元の型の色で描く（surface-graph と同じ）。
ImVec4 PinColor(material::PinType type) {
    return (type == material::PinType::Color) ? ImVec4(0.45f, 0.78f, 0.95f, 1.0f) : ImVec4(0.72f, 0.72f, 0.72f, 1.0f);
}

// ノードの見出しに置く、カテゴリごとの小さな色の印。
ImVec4 CategoryColor(material::NodeCategory category) {
    switch (category) {
        case material::NodeCategory::Noise:   return {0.55f, 0.66f, 0.78f, 1.0f};
        case material::NodeCategory::Shape:   return {0.62f, 0.74f, 0.60f, 1.0f};
        case material::NodeCategory::Pattern: return {0.74f, 0.70f, 0.52f, 1.0f};
        case material::NodeCategory::Adjust:  return {0.70f, 0.70f, 0.70f, 1.0f};
        case material::NodeCategory::Filter:  return {0.66f, 0.60f, 0.78f, 1.0f};
        case material::NodeCategory::Blend:   return {0.78f, 0.62f, 0.56f, 1.0f};
        case material::NodeCategory::Color:   return {0.80f, 0.70f, 0.40f, 1.0f};
        case material::NodeCategory::Derive:  return {0.52f, 0.74f, 0.74f, 1.0f};
        default:                              return {0.84f, 0.84f, 0.80f, 1.0f};
    }
}

bool ContainsIgnoreCase(std::string_view text, std::string_view needle) {
    return std::search(text.begin(), text.end(), needle.begin(), needle.end(), [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    }) != text.end();
}

// ノードの出力 1 つを ImGui で出すハンドル。無ければ無効。
ImTextureID OutputTexture(const material::NodeResult* result, int output) {
    if (result == nullptr || !result->error.empty() || output < 0 || output >= static_cast<int>(result->outputs.size()))
        return ImTextureID_Invalid;
    const material::PooledTexture& texture = result->outputs[static_cast<size_t>(output)].texture;
    if (!texture.IsValid() || !texture.display.IsValid()) return ImTextureID_Invalid;
    return static_cast<ImTextureID>(texture.display.gpu.ptr);
}

std::vector<uint64_t> SelectedNodes(const material::Graph& graph) {
    std::vector<uint64_t> result;
    const int count = ed::GetSelectedObjectCount();
    if (count <= 0) return result;
    std::vector<ed::NodeId> ids(static_cast<size_t>(count));
    const int nodeCount = ed::GetSelectedNodes(ids.data(), count);
    for (int i = 0; i < nodeCount; ++i) {
        const uint64_t id = static_cast<uint64_t>(ids[static_cast<size_t>(i)].Get());
        if (graph.FindNode(id) != nullptr) result.push_back(id);
    }
    return result;
}

std::filesystem::file_time_type WriteTime(const std::filesystem::path& path) {
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(path, ec);
    return ec ? std::filesystem::file_time_type{} : time;
}

}  // namespace

void Application::DestroyMaterialGraphEditor() {
    m_materialGraphEditor.sphere.Destroy(m_device);
    if (m_materialGraphEditor.nodeEditor != nullptr) {
        ed::DestroyEditor(m_materialGraphEditor.nodeEditor);
        m_materialGraphEditor.nodeEditor = nullptr;
    }
}

// --- 開く・保存する --------------------------------------------------------------

void Application::OpenMaterialGraphEditor(const std::filesystem::path& path) {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    std::error_code ec;
    // マテリアルが持つパスと同じ書き方に揃える（焼いた結果をパスで引くため）。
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
    LoadMaterialGraphEditor(target);
}

bool Application::LoadMaterialGraphEditor(const std::filesystem::path& path) {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    material::Graph graph;
    std::string error;
    std::vector<std::string> warnings;
    const auto writeTime = WriteTime(path);
    if (!material::LoadGraph(path, graph, error, &warnings) || !warnings.empty()) {
        // 読み飛ばしたノードがあるまま編集して保存すると、その部分が失われる。
        if (error.empty()) error = warnings.empty() ? "invalid graph" : warnings.front();
        TG_LOG_ERROR(ui::Tr("マテリアルグラフを開けません: %s（%s）", "Cannot open the material graph: %s (%s)"),
                     ToUtf8Display(path).c_str(), error.c_str());
        m_toasts.Push(ui::Tr("マテリアルグラフを開けません", "Cannot open the material graph"), error);
        return false;
    }
    const bool same = path == m.path;
    m.path = path;
    m.graph = graph;
    m.saved = std::move(graph);
    m.writeTime = writeTime;
    m.changedOutside = false;
    m.history.Clear();
    ++m.revision;
    m.positionsDirty = true;
    m.pressedPin = 0;
    if (!same) {
        m.show = m.focus = true;
        m.navigate = 2;
        m.clearSelection = true;
        m.selectedNode = m.stageNode = 0;
        m.selectRequest.clear();
    }
    UpdateMaterialGraphDirty();
    return true;
}

void Application::CloseMaterialGraphEditor() {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    m.show = m.focused = m.confirm = false;
    m.path.clear();
    m.pendingPath.clear();
    m.graph = m.saved = {};
    m.history.Clear();
    m.changedOutside = false;
    UpdateMaterialGraphDirty();
}

bool Application::SaveMaterialGraphEditor() {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    if (!m.dirty) return true;
    if (!material::SaveGraph(m.path, m.graph)) {
        TG_LOG_ERROR(ui::Tr("マテリアルグラフを保存できません: %s", "Cannot save the material graph: %s"), ToUtf8Display(m.path).c_str());
        m_toasts.Push(ui::Tr("マテリアルグラフを保存できません", "Cannot save the material graph"),
                      ui::Tr("変更は未保存のまま保持しています", "The changes are kept unsaved"));
        return false;
    }
    m.saved = m.graph;
    m.writeTime = WriteTime(m.path);
    m.changedOutside = false;
    m_assetRefresh = true;
    UpdateMaterialGraphDirty();
    TG_LOG_INFO(ui::Tr("マテリアルグラフを保存しました: %s", "Saved the material graph: %s"), ToUtf8Display(m.path.filename()).c_str());
    return true;
}

// 別のシーンやルートへ移った。確認は済んでいるので、保存していない変更は捨てる。
void Application::ResetMaterialGraphEditorForScene() {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    if (m.path.empty()) return;
    m.confirm = false;
    if (!m_workspace.Contains(m.path) || (m.dirty && !LoadMaterialGraphEditor(m.path))) CloseMaterialGraphEditor();
}

// 未保存の印を合わせる。シーン全体の指紋は採り直さない（ドラッグ中にも呼ぶため）。
void Application::UpdateMaterialGraphDirty() {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    m.dirty = !m.path.empty() && !(m.graph == m.saved);
    const unsigned dirty = (m_sceneDirty & ~kDirtyMaterialGraph) | (m.dirty ? kDirtyMaterialGraph : 0u);
    if (dirty == m_sceneDirty) return;
    m_sceneDirty = dirty;
    UpdateWindowTitle();
}

void Application::CommitMaterialGraph(material::Graph&& changed, uint32_t editId) {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    // 変わらない編集（ほかのアプリの文字を貼り付けたなど）は、履歴に積まない。
    if (changed == m.graph) return;
    m.history.Push(m.graph, editId);
    m.graph = std::move(changed);
    ++m.revision;
    UpdateMaterialGraphDirty();
}

void Application::StepMaterialGraphHistory(int step) {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    if (!(step < 0 ? m.history.Undo(m.graph) : m.history.Redo(m.graph))) return;
    ++m.revision;
    m.positionsDirty = true;
    UpdateMaterialGraphDirty();
}

// フレームの外で毎フレーム呼ぶ。ファイルの変更を見て、編集中のグラフを焼き込みへ渡す。
void Application::UpdateMaterialGraphEditor() {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    if (m.path.empty()) {
        m_materialGraphs.SetEditing({}, nullptr, 0, true);
        return;
    }
    if (const double now = ImGui::GetTime(); now >= m.nextPoll) {
        m.nextPoll = now + kPollSeconds;
        const auto writeTime = WriteTime(m.path);
        if (writeTime != std::filesystem::file_time_type{} && writeTime != m.writeTime) {
            // 未保存の変更が無ければ読み直す。あれば編集中のものを残し、編集欄で知らせる。
            if (m.dirty) {
                m.writeTime = writeTime;
                m.changedOutside = true;
            } else if (!LoadMaterialGraphEditor(m.path)) {
                m.writeTime = writeTime;  // 書いている途中かもしれない。次に変わったときに読み直す
            }
        }
    }
    m_materialGraphs.SetEditing(m.path, &m.graph, m.revision, !ImGui::IsAnyItemActive());
}

void Application::NewMaterialGraph(const std::filesystem::path& directory) {
    const auto path = io::CreateMaterialGraph(m_workspace, directory, ui::Tr("新規マテリアルグラフ", "New Material Graph"), {});
    if (path.empty()) {
        TG_LOG_ERROR(ui::Tr("グラフを作成できませんでした", "Could not create the graph"));
        return;
    }
    m_pendingAssetReveal = path;
    m_assetRefresh = true;
    OpenMaterialGraphEditor(path);
}

// いまのマップと色からグラフを作って付ける。見た目はなるべく変えない。
bool Application::CreateGraphForMaterial(compositor::MaterialAsset& asset) {
    const auto imagePath = [&](compositor::TextureId id) {
        const compositor::LibraryTexture* texture = m_textureLibrary.Find(id);
        return texture != nullptr ? texture->path : std::filesystem::path{};
    };
    const auto channel = [&](const compositor::MapSlot& slot) {
        return io::MaterialGraphSource::Channel{imagePath(slot.texture), static_cast<int>(slot.channel)};
    };
    io::MaterialGraphSource source;
    source.baseColor = imagePath(asset.baseColor);
    source.color[0] = std::min(LinearToSrgb(asset.baseColorTint.x), 1.0f);
    source.color[1] = std::min(LinearToSrgb(asset.baseColorTint.y), 1.0f);
    source.color[2] = std::min(LinearToSrgb(asset.baseColorTint.z), 1.0f);
    source.normal = imagePath(asset.normal);
    source.normalOpenGl = asset.flipNormalGreen;
    source.roughness = channel(asset.roughness);
    source.metallic = channel(asset.metallic);
    source.ambientOcclusion = channel(asset.ambientOcclusion);
    source.height = channel(asset.height);
    source.opacity = channel(asset.opacity);
    source.alphaOpacity = asset.blendMode != compositor::BlendMode::Opaque && source.opacity.image.empty();

    const auto directory = asset.assetPath.empty() ? m_workspace.Root() / L"MaterialGraphs" : asset.assetPath.parent_path();
    const auto path = io::CreateMaterialGraph(m_workspace, directory, asset.name, source);
    if (path.empty()) {
        TG_LOG_ERROR(ui::Tr("グラフを作成できませんでした", "Could not create the graph"));
        return false;
    }
    // 色はグラフへ移したので、二重に掛けない。
    if (source.baseColor.empty()) asset.baseColorTint = {1.0f, 1.0f, 1.0f};
    asset.graphPath = path;
    m_assetRefresh = true;
    OpenMaterialGraphEditor(path);
    return true;
}

// --- 窓 --------------------------------------------------------------------------

void Application::DrawMaterialGraphEditor() {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    m.sphereVisible = false;
    if (!m.show) {
        m.focused = false;
        return;
    }
    const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(ui::Scaled(1200.0f), ui::Scaled(740.0f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(mainViewport->Pos.x + ui::Scaled(160.0f), mainViewport->Pos.y + ui::Scaled(120.0f)),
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
    std::string title = ui::Tr("マテリアルグラフエディタ", "Material Graph Editor");
    if (!m.path.empty()) title += " - " + ToUtf8Display(m.path.stem()) + (m.dirty ? "*" : "");
    title += "###MaterialGraphEditor";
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
            CloseMaterialGraphEditor();
        }
    }
    if (!visible || !m.show) {
        ImGui::End();
        return;
    }
    if (m.path.empty()) {
        ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + panelPadding.x, ImGui::GetCursorPosY() + panelPadding.y));
        ui::HintText("%s", ui::Tr("アセットブラウザでマテリアルグラフ（.sgraph）を開くか、マテリアルの「グラフ」の「編集」を押す",
                                  "Open a material graph (.sgraph) in the asset browser, or press Edit in a material's Graph row"));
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
    ImGui::BeginChild("##materialCanvas", ImVec2(canvasWidth, available.y), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    DrawMaterialGraphCanvas();
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::EndChild();
    ImGui::SameLine();
    const float previousWidth = canvasWidth;
    ui::FlushSplitter("materialSplitter", true, &canvasWidth, minCanvas, maxCanvas, available.y);
    if (canvasWidth != previousWidth) m.panelWidth = available.x - grab - canvasWidth;
    ImGui::SameLine();
    ImGui::PopStyleVar();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, panelPadding.y));
    ImGui::BeginChild("##materialPanel", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    const ImVec2 panel = ImGui::GetContentRegionAvail();
    DrawMaterialGraphPreview(ImVec2(std::floor(panel.x - panelPadding.x), std::floor(std::min(panel.x * 0.85f, panel.y * 0.45f))));
    ImGui::BeginChild("##materialParams", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    DrawMaterialGraphParams();
    ImGui::EndChild();
    ImGui::EndChild();

    DrawMaterialGraphConfirm();
    if (ImGui::GetActiveID() == 0) m.history.EndEdit();
    ImGui::End();
}

void Application::DrawMaterialGraphConfirm() {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    constexpr const char* kId = "###MaterialGraphConfirm";
    if (m.confirm && !ImGui::IsPopupOpen(kId)) ImGui::OpenPopup(kId);
    // このウィンドウの中央に出す（メインウィンドウの側に出すと、後ろに隠れることがある）。
    const ImVec2 position = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    ImGui::SetNextWindowPos(ImVec2(position.x + size.x * 0.5f, position.y + size.y * 0.5f), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(ui::Tr("未保存のマテリアルグラフ###MaterialGraphConfirm", "Unsaved Material Graph###MaterialGraphConfirm"),
                                nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ui::HintText(ui::Tr("「%s」に未保存の変更があります。保存しますか？", "\"%s\" has unsaved changes. Save them?"),
                 ToUtf8Display(m.path.stem()).c_str());
    const auto proceed = [&] {
        m.confirm = false;
        ImGui::CloseCurrentPopup();
        const auto next = std::exchange(m.pendingPath, {});
        if (next.empty()) CloseMaterialGraphEditor();
        else LoadMaterialGraphEditor(next);
    };
    if (!m.confirm) ImGui::CloseCurrentPopup();  // シーンの切り替えなどで、確認が要らなくなった
    if (ui::Button(ui::Tr("保存", "Save"), ui::kWideButtonWidth) && SaveMaterialGraphEditor()) proceed();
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

void Application::DrawMaterialGraphPreview(const ImVec2& size) {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    if (size.x < 8.0f || size.y < 8.0f) return;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 after(origin.x, origin.y + size.y + ImGui::GetStyle().ItemSpacing.y);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float rounding = ImGui::GetStyle().FrameRounding;

    // 出力ピンを選んでいるときは、そのテクスチャを平らに出す。ノードかピンが無くなっていたら戻す。
    const material::Node* stage = m.stageNode != 0 ? m.graph.FindNode(m.stageNode) : nullptr;
    if (stage == nullptr || m.stagePin >= static_cast<int>(stage->def->outputs.size())) {
        m.stageNode = 0;
        m.stagePin = 0;
        stage = nullptr;
    }
    const material::NodeResult* result = stage != nullptr ? m_materialGraphs.EditingResult(stage->id) : nullptr;
    const float aspect = result != nullptr && result->height > 0 ? static_cast<float>(result->width) / static_cast<float>(result->height) : 1.0f;
    const float width = std::floor(std::min(size.x, size.y * aspect));
    const ImVec2 min(std::floor(origin.x + (size.x - width) * 0.5f), origin.y);
    const ImVec2 max(min.x + width, min.y + std::floor(width / aspect));
    if (stage != nullptr) {
        if (const ImTextureID texture = OutputTexture(result, m.stagePin); texture != ImTextureID_Invalid)
            drawList->AddImageRounded(texture, min, max, ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32_WHITE, rounding);
        drawList->AddRect(min, max, ImGui::GetColorU32(ImGuiCol_Border), rounding, 0, ui::Scaled(1.0f));
        const std::string label = std::string(stage->def->label) + " / " + Label(stage->def->outputs[static_cast<size_t>(m.stagePin)].label) +
                                  "  ×###materialStage";
        ImGui::SetCursorScreenPos(ImVec2(min.x + ui::Scaled(8.0f), min.y + ui::Scaled(8.0f)));
        if (ImGui::Button(label.c_str())) m.stageNode = 0;
        ImGui::SetItemTooltip("%s", ui::Tr("マテリアルのプレビューに戻す", "Back to the material preview"));
        ImGui::SetCursorScreenPos(after);
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
        return;
    }

    m.sphereVisible = true;
    // グラフが持つ形に合わせる。角丸の立方体（2）は無いので球で出す（グラフの値は変えない）。
    const int shape = m.graph.previewShape == 1 ? 1 : 0;
    if (m.sphere.Shape() != shape) m.sphere.SetShape(shape);
    ImGui::SetCursorScreenPos(min);
    ImGui::InvisibleButton("##materialGraphSphere", ImVec2(max.x - min.x, max.y - min.y), ImGuiButtonFlags_MouseButtonLeft);
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsItemActive()) {
        // 操作はマテリアルプレビューと同じ。
        if (ImGui::IsKeyDown(ImGuiKey_L) && !io.KeyCtrl && !io.KeyAlt && !io.KeyShift) m.sphere.RotateLight(io.MouseDelta.x, io.MouseDelta.y);
        else m.sphere.Orbit(io.MouseDelta.x * 0.35f, io.MouseDelta.y * 0.35f);
    }
    if (ImGui::IsItemHovered() && io.MouseWheel != 0.0f) m.sphere.Zoom(io.MouseWheel);
    if (m.sphere.HasOutput())
        drawList->AddImageRounded(static_cast<ImTextureID>(m.sphere.OutputHandle().ptr), min, max, ImVec2(0.0f, 0.0f),
                                  ImVec2(1.0f, 1.0f), IM_COL32_WHITE, rounding);
    drawList->AddRect(min, max, ImGui::GetColorU32(ImGuiCol_Border), rounding, 0, ui::Scaled(1.0f));
    ImGui::SetCursorScreenPos(after);
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

// 球・平面を描く。フレームの中で、ImGui を描く前に呼ぶ。
void Application::RenderMaterialGraphPreview(ID3D12GraphicsCommandList* commandList) {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    if (!m.sphereVisible || !m_materialGraphs.AssignMaps(m.path, m.sphereAsset)) return;
    m.sphere.Render(m_device, m_pipelineCache, commandList, m.sphereAsset, m_textureLibrary, m_renderer.GetEnvironment(),
                    m_renderer.EnvironmentIntensity(), m_renderer.EffectiveLight(), m_renderer.Exposure().Exposure(),
                    m_renderer.Tonemap());
}

// --- キャンバス --------------------------------------------------------------------

void Application::DrawMaterialGraphCanvas() {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    const material::Graph& graph = m.graph;
    if (m.nodeEditor == nullptr) {
        ed::Config config;
        config.SettingsFile = nullptr;   // ノードの位置はグラフが持つ
        config.NavigateButtonIndex = 2;  // 中ドラッグで移動
        m.nodeEditor = ed::CreateEditor(&config);
    }

    // グラフへの変更は、キャンバスを描き終えてから 1 回の編集として反映する。足したノードの ID は added に入れる
    // （次のフレームで選ぶ）。
    std::vector<uint64_t> added;
    std::vector<std::function<void(material::Graph&)>> edits;
    const bool canvasHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    const ImGuiIO& io = ImGui::GetIO();

    ed::SetCurrentEditor(m.nodeEditor);
    BeginCanvas("materialGraphCanvas", ImGui::GetContentRegionAvail());

    const bool pushPositions = m.positionsDirty;
    if (pushPositions) {
        m.positionsDirty = false;
        for (const material::Node& node : graph.nodes) ed::SetNodePosition(ed::NodeId(node.id), ImVec2(node.pos[0], node.pos[1]));
    }
    if (m.clearSelection) {
        ed::ClearSelection();
        m.clearSelection = false;
    }

    const auto isLinked = [&](uint64_t node, int pin) {
        return std::any_of(graph.links.begin(), graph.links.end(),
                           [&](const material::Link& link) { return link.fromNode == node && link.fromPin == pin; });
    };
    const material::TextureSize graphSize = material::GraphSize(graph);
    for (const material::Node& node : graph.nodes) {
        const material::NodeDef& def = *node.def;
        const material::NodeResult* result = m_materialGraphs.EditingResult(node.id);
        NodeView view;
        view.id = node.id;
        view.title = def.label;
        view.mark = CategoryColor(def.category);
        view.error = result != nullptr && !result->error.empty();
        for (size_t i = 0; i < def.inputs.size(); ++i) {
            const material::Link* link = graph.InputLink(node.id, static_cast<int>(i));
            material::PinType type = def.inputs[i].type;
            if (type == material::PinType::Auto)
                type = (link != nullptr) ? graph.ResolveOutputType(link->fromNode, link->fromPin) : material::PinType::Gray;
            view.inputs.push_back({Label(def.inputs[i].label), PinColor(type), link != nullptr, false});
        }
        for (size_t i = 0; i < def.outputs.size() && !def.hideOutputs; ++i) {
            const int index = static_cast<int>(i);
            view.outputs.push_back({Label(def.outputs[i].label), PinColor(graph.ResolveOutputType(node.id, index)),
                                    isLinked(node.id, index), node.id == m.stageNode && index == m.stagePin});
        }
        const material::TextureSize size = material::NodeSize(node, graphSize);
        view.showThumbnail = true;
        view.texture = OutputTexture(result, 0);
        view.aspect = static_cast<float>(size.width) / static_cast<float>(std::max(size.height, 1u));
        view.footer = std::to_string(size.width) + " x " + std::to_string(size.height);
        DrawNode(view);
    }

    if (!m.selectRequest.empty() && !pushPositions) {
        ed::ClearSelection();
        for (const uint64_t id : m.selectRequest)
            if (graph.FindNode(id) != nullptr) ed::SelectNode(ed::NodeId(id), true);
        m.selectRequest.clear();
    }

    for (const material::Link& link : graph.links) {
        ed::Link(ed::LinkId(link.id), ed::PinId(MakePinId(link.fromNode, true, link.fromPin)),
                 ed::PinId(MakePinId(link.toNode, false, link.toPin)),
                 PinColor(graph.ResolveOutputType(link.fromNode, link.fromPin)), kLinkThickness);
    }

    // --- リンクを張る -----------------------------------------------------------
    bool openAddNode = false;
    if (ed::BeginCreate(kPinLabel, kLinkThickness)) {
        ed::PinId a, b;
        if (ed::QueryNewLink(&a, &b) && a && b) {
            PinRef from = DecodePin(a.Get());
            PinRef to = DecodePin(b.Get());
            if (!from.output) std::swap(from, to);
            const bool valid = from.output && !to.output && graph.CanLink(from.node, from.index, to.node, to.index);
            if (!valid) {
                ed::RejectNewItem(kLinkReject, 2.0f);
            } else if (ed::AcceptNewItem(kPinLabel, 3.0f)) {
                edits.push_back([from, to](material::Graph& g) { g.AddLink(from.node, from.index, to.node, to.index); });
            }
        }
        // 空白へ落としたら、そのピンに繋げるノードを足すメニューを開く。
        ed::PinId source;
        if (ed::QueryNewNode(&source) && source && ed::AcceptNewItem()) {
            const PinRef pin = DecodePin(source.Get());
            m.addLinkNode = pin.node;
            m.addLinkPin = pin.index;
            m.addLinkOutput = pin.output;
            m.addPosition = ImGui::GetMousePos();  // エディタの中なので、すでにキャンバス座標
            openAddNode = true;
        }
    }
    ed::EndCreate();

    // --- 消す（Delete）----------------------------------------------------------
    if (ed::BeginDelete()) {
        ed::LinkId deletedLink;
        while (ed::QueryDeletedLink(&deletedLink)) {
            if (ed::AcceptDeletedItem())
                edits.push_back([id = static_cast<uint64_t>(deletedLink.Get())](material::Graph& g) { g.RemoveLink(id); });
        }
        ed::NodeId deletedNode;
        while (ed::QueryDeletedNode(&deletedNode)) {
            if (ed::AcceptDeletedItem())
                edits.push_back([id = static_cast<uint64_t>(deletedNode.Get())](material::Graph& g) { g.RemoveNode(id); });
        }
    }
    ed::EndDelete();

    // --- 出力ピンのクリック: その出力をプレビューに出す --------------------------
    {
        const uint64_t hoveredPin = static_cast<uint64_t>(ed::GetHoveredPin().Get());
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) m.pressedPin = hoveredPin;
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            const bool clicked = m.pressedPin != 0 && m.pressedPin == hoveredPin &&
                                 io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < io.MouseDragThreshold * io.MouseDragThreshold;
            const PinRef pin = DecodePin(hoveredPin);
            if (clicked && pin.output) {
                const bool same = pin.node == m.stageNode && pin.index == m.stagePin;
                m.stageNode = same ? 0 : pin.node;
                m.stagePin = same ? 0 : pin.index;
            }
            m.pressedPin = 0;
        }
    }

    // --- メニュー ---------------------------------------------------------------
    if (ed::ShowBackgroundContextMenu()) {
        m.addPosition = ed::ScreenToCanvas(ImGui::GetMousePosOnOpeningCurrentPopup());
        m.addLinkNode = 0;
        openAddNode = true;
    }
    ed::NodeId contextNode;
    const bool openNodeMenu = ed::ShowNodeContextMenu(&contextNode);
    if (openNodeMenu && !ed::IsNodeSelected(contextNode)) {
        ed::ClearSelection();
        ed::SelectNode(contextNode);
    }
    const uint64_t hoveredNode = static_cast<uint64_t>(ed::GetHoveredNode().Get());
    const std::vector<uint64_t> selected = SelectedNodes(graph);
    bool copy = false, duplicate = false;

    ed::Suspend();
    if (const material::NodeResult* result = (hoveredNode != 0) ? m_materialGraphs.EditingResult(hoveredNode) : nullptr;
        result != nullptr && !result->error.empty() && ImGui::BeginTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 40.0f);
        ImGui::TextUnformatted(result->error.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    if (openAddNode) {
        m.addFilter[0] = '\0';
        ImGui::OpenPopup(kAddNodePopup);
    }
    if (ImGui::BeginPopup(kAddNodePopup)) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(ui::TextScaled(ui::kTextInputWidth));
        const bool enter = ImGui::InputTextWithHint("##filter", ui::Tr("ノードを探す", "Find a node"), m.addFilter, sizeof(m.addFilter),
                                                    ImGuiInputTextFlags_EnterReturnsTrue);
        // 出力ピンから開いたときは、入力を持つノードだけ。入力ピンからなら、出力を繋げるノードだけ。
        const auto offered = [&](const material::NodeDef& def) {
            if (m.addLinkNode == 0) return true;
            return m.addLinkOutput ? !def.inputs.empty() : !def.hideOutputs;
        };
        const material::NodeDef* chosen = nullptr;
        const auto item = [&](const material::NodeDef& def) {
            if (ImGui::MenuItem(def.label)) chosen = &def;
            if (const char* tooltip = Tooltip(def.tooltip)) ImGui::SetItemTooltip("%s", tooltip);
        };
        if (m.addFilter[0] != '\0') {
            const material::NodeDef* first = nullptr;
            for (const material::NodeDef& def : material::AllNodeDefs()) {
                if (!offered(def) || (!ContainsIgnoreCase(def.label, m.addFilter) && !ContainsIgnoreCase(def.type, m.addFilter))) continue;
                if (first == nullptr) first = &def;
                item(def);
            }
            if (first == nullptr) ui::HintText("%s", ui::Tr("該当するノードがありません", "No matching nodes"));
            if (enter) chosen = first;
        } else {
            for (int c = 0; c < static_cast<int>(material::NodeCategory::Count); ++c) {
                const auto category = static_cast<material::NodeCategory>(c);
                if (!ImGui::BeginMenu(Label(material::CategoryLabel(category)))) continue;
                for (const material::NodeDef& def : material::AllNodeDefs())
                    if (def.category == category && offered(def)) item(def);
                ImGui::EndMenu();
            }
        }
        if (chosen != nullptr) {
            edits.push_back([&added, chosen, position = m.addPosition, node = m.addLinkNode, pin = m.addLinkPin,
                             output = m.addLinkOutput](material::Graph& g) {
                const uint64_t id = g.AddNode(chosen->type, position.x, position.y)->id;
                if (node != 0 && output) g.AddLink(node, pin, id, 0);
                if (node != 0 && !output) g.AddLink(id, 0, node, pin);
                added.push_back(id);
            });
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (openNodeMenu) ImGui::OpenPopup(kNodeMenuPopup);
    if (ImGui::BeginPopup(kNodeMenuPopup)) {
        if (ImGui::MenuItem(ui::Tr("コピー", "Copy"), "Ctrl+C")) copy = true;
        if (ImGui::MenuItem(ui::Tr("複製", "Duplicate"), "Ctrl+D")) duplicate = true;
        if (ImGui::MenuItem(ui::Tr("削除", "Delete"), "Delete")) {
            edits.push_back([selected](material::Graph& g) {
                for (const uint64_t id : selected) g.RemoveNode(id);
            });
        }
        ImGui::EndPopup();
    }
    ed::Resume();

    // --- ショートカット ---------------------------------------------------------
    if (canvasHovered && m.focused && !io.WantTextInput) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C)) copy = true;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) duplicate = true;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)) {
            if (const char* text = ImGui::GetClipboardText()) {
                edits.push_back([&added, json = std::string(text)](material::Graph& g) {
                    added = material::PasteNodes(g, json, kPasteOffset, kPasteOffset);
                });
            }
        }
        if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) ed::NavigateToContent();
    }
    // クリップボードには JSON で入れる（別のグラフや surface-graph とも行き来できる）。
    if (copy && !selected.empty()) ImGui::SetClipboardText(material::NodesToJson(graph, selected).c_str());
    if (duplicate && !selected.empty()) {
        edits.push_back([&added, json = material::NodesToJson(graph, selected)](material::Graph& g) {
            added = material::PasteNodes(g, json, kPasteOffset, kPasteOffset);
        });
    }
    if (m.navigate > 0 && --m.navigate == 0) ed::NavigateToContent(0.0f);

    m.selectedNode = (selected.size() == 1) ? selected.front() : 0;
    EndCanvas();

    // ノードを動かした結果をグラフへ写す。位置は評価に関わらないので、履歴には積まない。
    if (!pushPositions) {
        bool moved = false;
        for (material::Node& node : m.graph.nodes) {
            const ImVec2 position = ed::GetNodePosition(ed::NodeId(node.id));
            if (!std::isfinite(position.x) || !std::isfinite(position.y) || std::abs(position.x) > 1.0e7f) continue;
            if (position.x == node.pos[0] && position.y == node.pos[1]) continue;
            node.pos[0] = position.x;
            node.pos[1] = position.y;
            moved = true;
        }
        if (moved) UpdateMaterialGraphDirty();
    }
    ed::SetCurrentEditor(nullptr);

    if (edits.empty()) return;
    material::Graph changed = m.graph;
    for (const auto& apply : edits) apply(changed);
    CommitMaterialGraph(std::move(changed), 0);
    if (!added.empty()) {
        m.selectRequest = added;
        m.positionsDirty = true;
    }
}

// --- パラメータ --------------------------------------------------------------------

namespace {

// グラデーションの行（プロパティの表の中で呼ぶ）。見本の帯と、その下のつまみ、選んだ色の位置と色。変えたら true。
bool GradientRows(const material::ParamDef& def, material::ParamValue& value) {
    bool changed = false;
    std::vector<material::GradientStop>& stops = value.gradient;
    // 選んでいる色。ノードとパラメータごとに、ImGui の状態として覚える（保存はしない）。
    int* selected = ImGui::GetStateStorage()->GetIntRef(ImGui::GetID("##gradientSelected"), 0);
    *selected = std::clamp(*selected, 0, std::max(static_cast<int>(stops.size()) - 1, 0));

    // pos に、いまのその位置の色を足して選ぶ（足しても絵は変わらない）。
    const auto addStop = [&](float pos) {
        material::GradientStop stop;
        stop.position = std::clamp(pos, 0.0f, 1.0f);
        material::SampleGradient(stops, stop.position, stop.color);
        stops.push_back(stop);
        *selected = static_cast<int>(stops.size()) - 1;
        changed = true;
    };

    ui::PropertyLabel(Label(def.label),
                      ui::Tr("位置ごとの色。入力の値 0〜1 がこの色に置き換わる。\n"
                             "帯をクリックすると、その位置に色を足す。下のつまみはクリックで選び、ドラッグで動かす",
                             "Colors by position. Input values 0-1 are replaced with these colors.\n"
                             "Click the bar to add a color there. Click a handle below to select it, drag to move it"));
    {
        std::vector<material::GradientStop> sorted = stops;
        std::stable_sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) { return a.position < b.position; });
        const float width = std::min(ImGui::GetContentRegionAvail().x, ui::TextScaled(ui::kSliderMaxWidth));
        const ImVec2 min = ImGui::GetCursorScreenPos();
        const ImVec2 max(min.x + width, min.y + ImGui::GetFrameHeight());
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const auto colorOf = [](const material::GradientStop& stop) {
            return ImGui::ColorConvertFloat4ToU32(ImVec4(stop.color[0], stop.color[1], stop.color[2], 1.0f));
        };
        const auto positionAt = [&](float x) { return std::clamp((x - min.x) / std::max(width, 1.0f), 0.0f, 1.0f); };
        if (!sorted.empty()) {
            float previousX = min.x;
            ImU32 previousColor = colorOf(sorted.front());
            for (const material::GradientStop& stop : sorted) {
                const float x = min.x + width * std::clamp(stop.position, 0.0f, 1.0f);
                const ImU32 color = colorOf(stop);
                drawList->AddRectFilledMultiColor(ImVec2(previousX, min.y), ImVec2(x, max.y), previousColor, color, color, previousColor);
                previousX = x;
                previousColor = color;
            }
            drawList->AddRectFilled(ImVec2(previousX, min.y), max, previousColor);
        }
        drawList->AddRect(min, max, ImGui::GetColorU32(ImGuiCol_Border));

        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
        if (ImGui::InvisibleButton("##bar", ImVec2(width, ImGui::GetFrameHeight())) &&
            static_cast<int>(stops.size()) < material::kMaxGradientStops) {
            addStop(positionAt(ImGui::GetIO().MousePos.x));
        }

        // つまみ。上が尖った五角形で、中をその色で塗る。選んだものは最後に描き、当たり判定は先に置く
        // （重なっていても見えて、掴める）。
        const float halfWidth = ui::Scaled(5.0f), tip = ui::Scaled(5.0f), handleHeight = ui::Scaled(14.0f);
        const float top = max.y + ui::Scaled(1.0f);
        const auto handleX = [&](int index) {
            return min.x + width * std::clamp(stops[static_cast<size_t>(index)].position, 0.0f, 1.0f);
        };
        std::vector<int> order;
        if (!stops.empty()) order.push_back(*selected);
        for (int i = static_cast<int>(stops.size()) - 1; i >= 0; --i) {
            if (i != *selected) order.push_back(i);
        }
        for (const int index : order) {
            ImGui::PushID(index);
            ImGui::SetCursorScreenPos(ImVec2(handleX(index) - halfWidth, top));
            ImGui::SetNextItemAllowOverlap();
            ImGui::InvisibleButton("##handle", ImVec2(halfWidth * 2.0f, handleHeight));
            if (ImGui::IsItemActivated()) *selected = index;
            if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
                const float next = positionAt(ImGui::GetIO().MousePos.x);
                float& position = stops[static_cast<size_t>(index)].position;
                changed |= next != position;
                position = next;
            }
            ImGui::PopID();
        }
        for (auto it = order.rbegin(); it != order.rend(); ++it) {
            const float x = std::round(handleX(*it));
            const ImVec2 points[5] = {ImVec2(x, top), ImVec2(x + halfWidth, top + tip), ImVec2(x + halfWidth, top + handleHeight),
                                      ImVec2(x - halfWidth, top + handleHeight), ImVec2(x - halfWidth, top + tip)};
            const bool isSelected = *it == *selected;
            drawList->AddConvexPolyFilled(points, 5, colorOf(stops[static_cast<size_t>(*it)]));
            drawList->AddPolyline(points, 5, ImGui::GetColorU32(isSelected ? ImGuiCol_CheckMark : ImGuiCol_Border),
                                  ImDrawFlags_Closed, isSelected ? ui::Scaled(2.0f) : 1.0f);
        }
        ImGui::SetCursorScreenPos(ImVec2(min.x, top + handleHeight + ui::Scaled(1.0f)));
        ImGui::Dummy(ImVec2(width, 0.0f));
        ImGui::PopStyleVar();
    }
    ui::PropertyEnd();

    if (!stops.empty()) {
        material::GradientStop& stop = stops[static_cast<size_t>(*selected)];
        changed |= ui::PropertyFloat(ui::Tr("位置", "Position"), &stop.position, 0.0f, 1.0f, stop.position,
                                     ui::Tr("選んだ色の位置", "Position of the selected color"));
        const float current[3] = {stop.color[0], stop.color[1], stop.color[2]};
        changed |= ui::PropertyColor(ui::Tr("色", "Color"), stop.color, current, ui::Tr("選んだ位置の色", "Color at the selected position"));
    }
    ui::PropertyLabelEmpty("##stopButtons");
    ImGui::BeginDisabled(static_cast<int>(stops.size()) >= material::kMaxGradientStops);
    if (ui::Button(ui::Tr("追加", "Add"))) {
        // 一番広く空いている所の真ん中に足す。
        std::vector<float> positions;
        for (const material::GradientStop& stop : stops) positions.push_back(std::clamp(stop.position, 0.0f, 1.0f));
        std::sort(positions.begin(), positions.end());
        float best = 0.5f, bestGap = -1.0f;
        for (size_t i = 0; i + 1 < positions.size(); ++i) {
            if (positions[i + 1] - positions[i] <= bestGap) continue;
            bestGap = positions[i + 1] - positions[i];
            best = (positions[i] + positions[i + 1]) * 0.5f;
        }
        addStop(best);
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::BeginDisabled(stops.size() <= 2);
    if (ui::Button(ui::Tr("削除", "Delete"))) {
        stops.erase(stops.begin() + *selected);
        *selected = std::clamp(*selected, 0, static_cast<int>(stops.size()) - 1);
        changed = true;
    }
    ImGui::EndDisabled();
    ui::PropertyEnd();
    return changed;
}

// 2 のべきの大きさを選ぶ行。変えたら true。
bool ResolutionRow(const char* label, uint32_t* value, const char* tooltip) {
    static const char* const kItems[] = {"256", "512", "1024", "2048", "4096"};
    int index = 0;
    while (index + 1 < IM_ARRAYSIZE(kItems) && (material::kMinResolution << index) < *value) ++index;
    if (!ui::PropertyCombo(label, &index, kItems, IM_ARRAYSIZE(kItems), 2, tooltip)) return false;
    *value = material::kMinResolution << index;
    return true;
}

}  // namespace

// パラメータ 1 つの行。value を書き換えたら true。
bool Application::DrawMaterialGraphParamRow(const material::ParamDef& def, material::ParamValue& value) {
    const char* label = Label(def.label);
    const char* tooltip = Tooltip(def.tooltip);
    switch (def.type) {
        case material::ParamType::Float:
            // 範囲が狭いもの（UV 単位の半径など）は桁を増やす。
            return ui::PropertyFloat(label, &value.f[0], def.minValue, def.maxValue, def.defaultValue.f[0], tooltip,
                                     (def.maxValue - def.minValue <= 0.1f) ? "%.4f" : "%.3f");
        case material::ParamType::Int:
            return ui::PropertyInt(label, &value.i, static_cast<int>(def.minValue), static_cast<int>(def.maxValue),
                                   def.defaultValue.i, tooltip);
        case material::ParamType::Float2: {
            const std::string x = std::string(label) + " X", y = std::string(label) + " Y";
            bool changed = ui::PropertyFloat(x.c_str(), &value.f[0], def.minValue, def.maxValue, def.defaultValue.f[0], tooltip);
            changed |= ui::PropertyFloat(y.c_str(), &value.f[1], def.minValue, def.maxValue, def.defaultValue.f[1], tooltip);
            return changed;
        }
        case material::ParamType::Bool: {
            bool flag = value.i != 0;
            if (!ui::PropertyBool(label, &flag, def.defaultValue.i != 0, tooltip)) return false;
            value.i = flag ? 1 : 0;
            return true;
        }
        case material::ParamType::Enum: {
            std::vector<const char*> items;
            for (const char* item : def.enumItems) items.push_back(Label(item));
            value.i = std::clamp(value.i, 0, static_cast<int>(items.size()) - 1);
            return ui::PropertyCombo(label, &value.i, items.data(), static_cast<int>(items.size()), def.defaultValue.i, tooltip);
        }
        case material::ParamType::Color:
            // グラフの色は表示色（sRGB の値）のまま持つ。
            return ui::PropertyColor(label, value.f, def.defaultValue.f, tooltip);
        case material::ParamType::Gradient: return GradientRows(def, value);
        case material::ParamType::File: {
            bool changed = false;
            ui::PropertyValue(label, "%s", value.text.empty() ? ui::Tr("（なし）", "(None)")
                                                              : ToUtf8Display(FromUtf8(value.text).filename()).c_str());
            ui::PropertyLabelEmpty("##fileButtons");
            if (ui::Button(ui::Tr("選ぶ...", "Choose..."))) {
                const std::filesystem::path picked = ShowOpenFileDialog(
                    ui::Tr(L"画像を選ぶ", L"Choose Image"),
                    {{ui::Tr(L"画像 (*.png;*.jpg;*.jpeg;*.tga;*.bmp)", L"Images (*.png;*.jpg;*.jpeg;*.tga;*.bmp)"),
                      L"*.png;*.jpg;*.jpeg;*.tga;*.bmp"}});
                if (!picked.empty()) {
                    std::string error;
                    const std::string text = io::ImportGraphImage(m_workspace, m_materialGraphEditor.path, picked, error);
                    if (text.empty()) {
                        TG_LOG_ERROR("%s", error.c_str());
                        m_toasts.Push(ui::Tr("画像を付けられませんでした", "Could not use the image"), error);
                    } else {
                        value.text = text;
                        changed = true;
                        m_assetRefresh = true;
                    }
                }
            }
            if (!value.text.empty()) {
                ImGui::SameLine();
                if (ui::Button(ui::Tr("外す", "Clear"))) {
                    value.text.clear();
                    changed = true;
                }
            }
            ui::PropertyEnd();
            return changed;
        }
    }
    return false;
}

void Application::DrawMaterialGraphParams() {
    MaterialGraphEditorState& m = m_materialGraphEditor;
    const auto errorText = [](const std::string& text) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::ErrorColor());
        ImGui::TextWrapped("%s", text.c_str());
        ImGui::PopStyleColor();
    };

    // ノードを選んでいる間はその値を触りたいので、選んだノードを一番上に出す。
    if (const material::Node* node = m.graph.FindNode(m.selectedNode)) {
        ui::SectionHeader(node->def->label, Tooltip(node->def->tooltip));
        if (!node->note.empty()) ui::HintText(ui::Tr("メモ: %s", "Note: %s"), node->note.c_str());
        if (const material::NodeResult* result = m_materialGraphs.EditingResult(node->id); result != nullptr && !result->error.empty())
            errorText(result->error);
        ImGui::PushID(static_cast<int>(node->id));
        if (ui::BeginPropertyTable("materialNodeRows")) {
            material::Graph changed = m.graph;
            material::Node& target = *changed.FindNode(node->id);
            bool edited = false;
            for (size_t i = 0; i < node->def->params.size(); ++i) {
                ImGui::PushID(static_cast<int>(i));
                edited |= DrawMaterialGraphParamRow(node->def->params[i], target.params[i]);
                ImGui::PopID();
            }
            if (node->def->usesSeed)
                edited |= ui::PropertyInt(ui::Tr("シード", "Seed"), &target.seedOffset, 0, 99999, 0,
                                          ui::Tr("このノードだけ乱数を変える", "Changes the randomness of this node only"));
            const char* const kShiftItems[] = {"1/4", "1/2", ui::Tr("グラフと同じ", "Same as Graph"), ui::Tr("2 倍", "2x"), ui::Tr("4 倍", "4x")};
            const auto shiftRow = [&](const char* label, int& shift, const char* tooltip) {
                int index = std::clamp(shift, -2, 2) + 2;
                if (!ui::PropertyCombo(label, &index, kShiftItems, IM_ARRAYSIZE(kShiftItems), 2, tooltip)) return;
                shift = index - 2;
                edited = true;
            };
            shiftRow(ui::Tr("解像度 幅", "Resolution X"), target.resolutionShiftX,
                     ui::Tr("このノードだけ幅の解像度を変える。重いノードを軽くしたいときに下げる",
                            "Changes the horizontal resolution of this node only. Lower it to make a heavy node cheaper"));
            shiftRow(ui::Tr("解像度 高さ", "Resolution Y"), target.resolutionShiftY,
                     ui::Tr("このノードだけ高さの解像度を変える", "Changes the vertical resolution of this node only"));
            ui::EndPropertyTable();
            if (edited) CommitMaterialGraph(std::move(changed), static_cast<uint32_t>(ImGui::GetActiveID()));
        }
        ImGui::PopID();
    }

    ui::SectionHeader(ui::Tr("グラフ", "Graph"),
                      ui::Tr("背景を右クリック: ノードを足す\nピンをドラッグ: 繋ぐ（空白に落とすとノードを足して繋ぐ）\n"
                             "出力ピンをクリック: その出力をプレビューに出す\n中ドラッグ: 移動 / ホイール: 拡大縮小 / A: 全体を表示\n"
                             "Delete: 消す / Ctrl+C・V・D: コピー・貼り付け・複製\nCtrl+Z・Y: 元に戻す・やり直す / Ctrl+S: 保存\n"
                             "覆い率: 不透明度が 0.5 以上の画素の割合。葉のカードは 20〜30% が目安",
                             "Right-click the background: add a node\nDrag a pin: connect (drop on empty space to add and connect a node)\n"
                             "Click an output pin: show that output in the preview\nMiddle drag: pan / Wheel: zoom / A: show all\n"
                             "Delete: remove / Ctrl+C, V, D: copy, paste, duplicate\nCtrl+Z, Y: undo, redo / Ctrl+S: save\n"
                             "Coverage: share of pixels with opacity 0.5 or more. Aim for 20-30% on leaf cards"));
    if (const std::string error = m_materialGraphs.Error(m.path); !error.empty()) errorText(error);
    if (m.changedOutside) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::WarnColor());
        ImGui::TextWrapped("%s", ui::Tr("ファイルがほかで書き換えられています。保存すると上書きします",
                                        "The file was changed elsewhere. Saving overwrites it"));
        ImGui::PopStyleColor();
    }
    if (ui::BeginPropertyTable("materialGraphRows")) {
        ui::PropertyValue(ui::Tr("ファイル", "File"), "%s", ToUtf8Display(m.path.filename()).c_str());
        const auto users = std::count_if(m_materialLibrary.Entries().begin(), m_materialLibrary.Entries().end(),
                                         [&](const compositor::MaterialAsset& asset) { return asset.graphPath == m.path; });
        ui::PropertyValue(ui::Tr("使用中", "Used by"), ui::Tr("%d 個のマテリアル", "%d material(s)"), static_cast<int>(users));
        if (const float coverage = m_materialGraphs.OpacityCoverage(m.path); coverage >= 0.0f)
            ui::PropertyValue(ui::Tr("覆い率", "Coverage"), "%.1f %%", coverage * 100.0f);
        ui::PropertyLabelEmpty("##saveButtons");
        ImGui::BeginDisabled(!m.dirty);
        if (ui::Button(ui::Tr("保存", "Save"))) SaveMaterialGraphEditor();
        ImGui::SetItemTooltip("Ctrl+S");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!m.history.CanUndo());
        if (ui::Button(ui::Tr("元に戻す", "Undo"))) StepMaterialGraphHistory(-1);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!m.history.CanRedo());
        if (ui::Button(ui::Tr("やり直す", "Redo"))) StepMaterialGraphHistory(1);
        ImGui::EndDisabled();
        ui::PropertyEnd();

        material::Graph changed = m.graph;
        bool edited = ResolutionRow(ui::Tr("幅", "Width"), &changed.width, ui::Tr("焼くテクスチャの幅（px）", "Width of the baked textures (px)"));
        edited |= ResolutionRow(ui::Tr("高さ", "Height"), &changed.height, ui::Tr("焼くテクスチャの高さ（px）", "Height of the baked textures (px)"));
        int seed = static_cast<int>(std::min(m.graph.seed, 99999u));
        if (ui::PropertyInt(ui::Tr("シード", "Seed"), &seed, 0, 99999, 0,
                            ui::Tr("グラフ全体の乱数の種。同じグラフから別の模様を作る", "Random seed of the whole graph. Makes a different pattern from the same graph"))) {
            changed.seed = static_cast<uint32_t>(std::max(seed, 0));
            edited = true;
        }
        if (edited) CommitMaterialGraph(std::move(changed), static_cast<uint32_t>(ImGui::GetActiveID()));
        ui::EndPropertyTable();
    }

    ui::SectionHeader(ui::Tr("プレビュー", "Preview"),
                      ui::Tr("色味や抜き方などマテリアルの設定は反映しない。ドラッグ: 回転 / ホイール: ズーム / L＋ドラッグ: 光源",
                             "Material settings such as tint and blend mode are not applied. Drag: rotate / Wheel: zoom / L+Drag: light"));
    if (ui::BeginPropertyTable("materialPreviewRows")) {
        const char* const shapes[] = {ui::Tr("球", "Sphere"), ui::Tr("平面", "Plane")};
        int shape = m.graph.previewShape == 1 ? 1 : 0;
        if (ui::PropertyCombo(ui::Tr("形状", "Shape"), &shape, shapes, 2, 0, ui::Tr("プレビューの形。グラフに保存する", "Preview shape. Saved in the graph"))) {
            // 評価にも履歴にも関わらない。
            m.graph.previewShape = shape;
            UpdateMaterialGraphDirty();
        }
        ui::PropertyFloat(shape == 1 ? ui::Tr("一辺", "Side Length") : ui::Tr("直径", "Diameter"), &m.sphere.LengthMeters(), 0.1f, 100.0f, 2.0f,
                          ui::Tr("映す大きさ（m）。テクスチャ 1 枚が 1 m。保存しない", "Size shown (m). One texture tile is 1 m. Not saved"), "%.2f m");
        ui::PropertyFloat(ui::Tr("変位量", "Displacement"), &m.sphere.DisplacementMeters(), 0.0f, 1.0f, 0.1f,
                          ui::Tr("Displacement 0〜1 の高低差。保存しない", "Height difference for the 0-1 Displacement range. Not saved"), "%.3f m");
        ui::EndPropertyTable();
    }
}

}  // namespace tg
