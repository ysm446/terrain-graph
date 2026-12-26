// ファイルメニュー、ショートカット、ドロップの受け付けと、
// フレームの外で処理する保留ファイル作業（開く / 保存 / 削除）。

#include "app/Application.h"

#include "app/ApplicationUiHelpers.h"
#include "core/FileDialog.h"
#include "core/Log.h"
#include "core/Shell.h"
#include "io/ProjectIo.h"
#include "io/SceneComponents.h"
#include "ui/UiStyle.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <DirectXMath.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace tg {

// ファイルメニュー。ここでは要求を積むだけで、実際の読み書きは
// ProcessPendingFileWork がフレームの外で行う（GPU 待機を伴うため）。
void Application::RequestOpenProject() {
    const std::filesystem::path path =
        ShowPickFolderDialog(ui::Tr(L"プロジェクトのルートフォルダを開く", L"Open Project Root Folder"), m_workspace.Root());
    if (!path.empty()) {
        m_pendingRoot = path;
    }
}

// saveAs が偽でも、まだ一度も保存していなければ保存先を聞く。
void Application::RequestSaveProject(bool saveAs) {
    CommitMaterialEdit();
    if (m_componentPreview >= 0) {
        m_pendingProjectSave = m_workspace.Root() / L".terrain-graph/editor/Preview.tgscene";
        return;
    }
    if (!saveAs && m_projectPath.extension() == L".tgscene") {
        m_pendingProjectSave = m_projectPath;
        return;
    }
    const std::filesystem::path path = ShowSaveFileDialog(
        ui::Tr(L"シーンを保存", L"Save Scene"), {{ui::Tr(L"Terrain Graph シーン", L"Terrain Graph Scene"), L"*.tgscene"}}, L"tgscene",
        m_projectPath.extension() == L".tgscene" ? m_projectPath :
            m_workspace.Root() / L"Scenes" / (m_projectPath.empty() ? L"Untitled.tgscene" : m_projectPath.stem().wstring() + L".tgscene"));
    if (!path.empty() && m_workspace.Contains(path)) {
        m_pendingProjectSave = path;
        m_pendingProjectSave.replace_extension(L".tgscene");
    } else if (!path.empty()) {
        TG_LOG_ERROR(ui::Tr("シーンはプロジェクトルート内に保存してください", "Save the scene inside the project root"));
    }
}

void Application::RequestComponentSave(int item) {
    CommitMaterialEdit();
    // 保存先の無いシーンと旧形式のシーンは、項目に分けて書けない。通常の保存へ回す。
    if (m_componentPreview >= 0 || m_projectPath.extension() != L".tgscene" || !m_sceneComponents.is_array()) {
        RequestSaveProject(false);
        return;
    }
    // まだファイルの無い部品は、単独では作れない（シーンが参照を持てない）。シーン本体の保存で作る。
    if (item == 2 && m_sceneAtmosphere.is_null()) item = 3;
    if (item >= 0 && item < 2) {
        bool placed = false;
        for (const auto& entry : m_sceneComponents)
            if (io::ProjectWorkspace::String(entry, "role") == (item == 1 ? "cloud" : "terrain")) placed = true;
        if (!placed) item = 3;
    }
    m_pendingComponentSave = item;
}

// --- 未保存の判定 -----------------------------------------------------------

void Application::RefreshSceneDirty() {
    io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
                         m_skyLibrary,     m_renderer,       m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
    io::SceneFingerprint now = io::FingerprintScene(refs);
    m_currentFingerprint = now;
    if (DetachedTerrain()) {
        // 単独で開いている地形はシーンの外。シーンの未保存の印は、控えてある元のグラフと部品で決める
        // （開いたアセットの未保存は IsAssetDirty が m_currentFingerprint から見る）。
        io::ProjectRefs original{m_textureLibrary, m_materialLibrary, m_paintMasks, m_skyLibrary, m_renderer,
                                 m_previewOriginalGraph, &m_models, &m_previewOriginalComponents, -1, &m_sceneAtmosphere};
        now = io::FingerprintScene(original);
    }
    unsigned dirty = 0;
    if (now.terrain != m_savedFingerprint.terrain || (m_paintDirty & 1u)) dirty |= kDirtyTerrain;
    if (now.cloud != m_savedFingerprint.cloud || (m_paintDirty & 2u)) dirty |= kDirtyCloud;
    if (now.atmosphere != m_savedFingerprint.atmosphere) dirty |= kDirtyAtmosphere;
    if (now.scene != m_savedFingerprint.scene) dirty |= kDirtyScene;
    RememberAssetStates();
    for (const auto& [path, state] : m_assetStates)
        if (m_savedAssetStates.at(path) != state) { dirty |= kDirtyShared; break; }
    if (m_materialGraphEditor.dirty) dirty |= kDirtyMaterialGraph;
    if (m_vegetationGraphEditor.dirty) dirty |= kDirtyVegetationGraph;
    if (m_buildingGraphEditor.dirty) dirty |= kDirtyBuildingGraph;
    if (dirty != m_sceneDirty) {
        m_sceneDirty = dirty;
        UpdateWindowTitle();
    }
}

void Application::MarkSceneSaved(unsigned mask) {
    io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
                         m_skyLibrary,     m_renderer,       m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
    const io::SceneFingerprint now = io::FingerprintScene(refs);
    if (mask & kDirtyTerrain) { m_savedFingerprint.terrain = now.terrain; m_paintDirty &= ~1u; }
    if (mask & kDirtyCloud) { m_savedFingerprint.cloud = now.cloud; m_paintDirty &= ~2u; }
    if (mask & kDirtyAtmosphere) m_savedFingerprint.atmosphere = now.atmosphere;
    if (mask & kDirtyScene) m_savedFingerprint.scene = now.scene;
    if (mask & kDirtyShared) { m_savedFingerprint.shared = now.shared; RememberAssetStates(true); }
    RefreshSceneDirty();
}

std::string Application::UnsavedItemNames() const {
    std::string names;
    const auto add = [&names](const char* name) {
        if (!names.empty()) names += ui::Tr("、", ", ");
        names += name;
    };
    // 旧形式のシーンは全部が 1 つのファイルなので、シーンとしてまとめる。
    if (!m_sceneComponents.is_array()) {
        if (m_sceneDirty & ~(kDirtyShared | kDirtyGraphEditors)) add(ui::Tr("シーン", "Scene"));
    } else {
        if (m_sceneDirty & kDirtyScene) add(ui::Tr("シーン", "Scene"));
        if (m_sceneDirty & kDirtyTerrain) add(ui::Tr("地形グラフ", "Terrain Graph"));
        if (m_sceneDirty & kDirtyCloud) add(ui::Tr("雲グラフ", "Cloud Graph"));
        if (m_sceneDirty & kDirtyAtmosphere) add(ui::Tr("大気散乱スカイ", "Atmospheric Sky"));
    }
    if (m_sceneDirty & kDirtyShared) add(ui::Tr("マテリアル・モデル・作業用IBL", "Materials / Models / Work IBL"));
    if (m_sceneDirty & kDirtyMaterialGraph) add(ui::Tr("マテリアルグラフ", "Material Graph"));
    if (m_sceneDirty & kDirtyVegetationGraph) add(ui::Tr("植生グラフ", "Vegetation Graph"));
    if (m_sceneDirty & kDirtyBuildingGraph) add(ui::Tr("建物グラフ", "Building Graph"));
    return names;
}

// 保存ボタンを押した時点で画面に表示していたビューポートを残す。
// フレーム外で完了させ、保存後に別シーンへ切り替わっても混ざらないようにする。
void Application::SaveSceneThumbnail(const std::filesystem::path& path) {
    if (path.extension() != L".tgscene" || !m_renderer.HasOutput()) return;
    const auto thumbnail = io::SceneThumbnailPath(m_workspace, path);
    if (thumbnail.empty()) { TG_LOG_WARN(ui::Tr("シーンサムネイルの保存先がルート外です", "The scene thumbnail path is outside the root")); return; }
    std::error_code error;
    std::filesystem::create_directories(thumbnail.parent_path(), error);
    if (error || !m_renderer.SaveOutputToPng(m_device, thumbnail, 256))
        TG_LOG_WARN(ui::Tr("シーンは保存しましたが、サムネイルを保存できませんでした", "Saved the scene, but could not save its thumbnail"));
    m_assetThumbnails.Invalidate();
}

// キーボードショートカット。メニューと同じ入口（Request*）を通す。
//
// テキスト入力中でも効かせる（Ctrl + S は入力欄が食う操作ではない）。
// 実際の読み書きはどれも保留されるので、押された時点では要求が積まれるだけ。
void Application::HandleShortcuts() {
    const ImGuiIO& io = ImGui::GetIO();

    // F12 はコンテンツ領域のスクリーンショット。修飾キーは要らないので先に見る。
    // 実際の撮影はフレームの終わり（EndFrame）で行う。
    // Shift + F12 は UI を 100% で描いた大きさで撮る（ProcessUnscaledScreenshot）。
    // その撮影の途中（ウィンドウを縮めている間）は、どちらも受け付けない。
    if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F12, false) &&
        m_unscaledScreenshot.stage == UnscaledScreenshotStage::None) {
        if (io.KeyShift) {
            m_unscaledScreenshot.stage = UnscaledScreenshotStage::Requested;
        } else {
            m_screenshotPending = true;
        }
    }
    // F9 はビューポートだけ（UI なし）のスクリーンショット。
    if (!io.WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F9, false)) {
        m_viewportScreenshotPending = true;
    }

    if (!io.KeyCtrl || io.KeyAlt) {
        return;
    }
    // グラフエディタ（マテリアル・植生・建物）に焦点があるときの保存と履歴は、そのグラフに効く（履歴はエディタごとに持つ）。
    const bool materialGraph = m_materialGraphEditor.focused && !m_materialGraphEditor.path.empty();
    const bool buildingGraph = m_buildingGraphEditor.focused && !m_buildingGraphEditor.path.empty();
    if (materialGraph || buildingGraph || (m_vegetationGraphEditor.focused && !m_vegetationGraphEditor.path.empty())) {
        if (ImGui::IsKeyPressed(ImGuiKey_S, false)) {
            if (materialGraph) SaveMaterialGraphEditor();
            else if (buildingGraph) SaveBuildingGraphEditor();
            else SaveVegetationGraphEditor();
            return;
        }
        const bool undo = ImGui::IsKeyPressed(ImGuiKey_Z, false), redo = ImGui::IsKeyPressed(ImGuiKey_Y, false);
        if (undo || redo) {
            // 入力欄の編集中は、入力欄の中のアンドゥに任せる。
            const int step = redo || io.KeyShift ? 1 : -1;
            if (io.WantTextInput) return;
            if (materialGraph) StepMaterialGraphHistory(step);
            else if (buildingGraph) StepBuildingGraphHistory(step);
            else StepVegetationGraphHistory(step);
            return;
        }
    }
    // 歩行モードでは Ctrl が高速移動なので、Ctrl + S（後ろへ高速移動）などをショートカットとして拾わない。
    // カーソルを放してグラフなどのパネルを選んでいる間は、キーを歩行に使わないので拾う。
    if (WalkModeTakesKeys()) {
        return;
    }

    // 新規 / 開くもテキスト入力中は効かせない（B / Z / Y と同じ）。
    if (ImGui::IsKeyPressed(ImGuiKey_N, false) && !io.WantTextInput) {
        m_pendingProjectNew = true;
    } else if (ImGui::IsKeyPressed(ImGuiKey_B, false) && !io.WantTextInput) {
        // 下のパネルを畳む / 戻す（ウィンドウメニューと同じ）。
        m_settings.Display().showAssetBand = !m_settings.Display().showAssetBand;
        m_settings.Save();
    } else if (ImGui::IsKeyPressed(ImGuiKey_G, false) && !io.WantTextInput && !io.KeyShift) {
        // グラフエディタを開く / 前へ出す（ウィンドウメニューと同じ）。
        ShowGraphEditor();
    } else if (ImGui::IsKeyPressed(ImGuiKey_O, false) && !io.WantTextInput) {
        RequestOpenProject();
    } else if (ImGui::IsKeyPressed(ImGuiKey_S, false)) {
        // Ctrl + Shift + S は「名前を付けて保存」。
        if (io.KeyShift) RequestSaveProject(true);
        else RequestSaveSelection();
    } else if (ImGui::IsKeyPressed(ImGuiKey_Z, false)) {
        // テキスト入力中は InputText 内部のアンドゥに任せる。
        // 文書のアンドゥまで同時に走ると、無関係な編集が巻き戻る。
        if (io.WantTextInput) {
            return;
        }
        // Ctrl + Shift + Z も「やり直す」。Ctrl + Y と同じ。
        if (io.KeyShift) {
            if (m_undoHistory.CanRedo()) {
                m_pendingHistoryStep = 1;
            }
        } else if (m_undoHistory.CanUndo()) {
            m_pendingHistoryStep = -1;
        }
    } else if (ImGui::IsKeyPressed(ImGuiKey_Y, false) && !io.WantTextInput &&
               m_undoHistory.CanRedo()) {
        m_pendingHistoryStep = 1;
    }
}

// 最近使ったシーン。名前を項目に、置き場所を右の列に出す。
// 同じ名前のシーンが別の場所にあっても見分けられるようにするため。
void Application::DrawRecentMenu() {
    const auto& roots = m_recentProjects.Roots();
    if (ImGui::BeginMenu(ui::Tr("最近使ったルートフォルダ", "Recent Root Folders"), !roots.empty())) {
        for (size_t i = 0; i < roots.size(); ++i) {
            const auto& root = roots[i];
            ImGui::PushID(static_cast<int>(i));
            if (ImGui::BeginMenu(ToUtf8Display(root.path).c_str())) {
                if (ImGui::MenuItem(ui::Tr("このルートを開く", "Open This Root"))) m_pendingRoot = root.path;
                ImGui::Separator();
                if (root.scenes.empty()) ImGui::MenuItem(ui::Tr("最近使ったシーンはありません", "No recent scenes"), nullptr, false, false);
                for (const auto& scene : root.scenes) {
                    ImGui::PushID(ToUtf8Portable(scene).c_str());
                    if (ImGui::MenuItem(ToUtf8Display(scene.filename()).c_str(), ToUtf8Display(scene.parent_path()).c_str())) {
                        m_pendingRoot = root.path;
                        m_pendingProjectOpen = scene;
                    }
                    ImGui::PopID();
                }
                ImGui::EndMenu();
            }
            ImGui::PopID();
        }
        ImGui::Separator();
        if (ImGui::MenuItem(ui::Tr("ルートとシーンの履歴を消す", "Clear Root and Scene History"))) m_recentProjects.ClearRoots();
        ImGui::EndMenu();
    }
    const std::vector<std::filesystem::path>& entries = m_recentProjects.Entries(m_workspace.Root());
    if (!ImGui::BeginMenu(ui::Tr("最近使ったシーン", "Recent Scenes"), !entries.empty())) {
        return;
    }

    for (size_t i = 0; i < entries.size(); ++i) {
        const std::filesystem::path& path = entries[i];
        ImGui::PushID(static_cast<int>(i));

        const std::string name = ToUtf8Display(path.filename());
        const std::string directory = ToUtf8Display(path.parent_path());
        if (ImGui::MenuItem(name.c_str(), directory.c_str())) {
            m_pendingProjectOpen = path;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", ToUtf8Display(path).c_str());
        }

        ImGui::PopID();
    }

    ImGui::Separator();
    if (ImGui::MenuItem(ui::Tr("履歴を消す", "Clear History"))) {
        m_recentProjects.Clear(m_workspace.Root());
    }
    ImGui::EndMenu();
}

void Application::DrawFileMenu() {
    if (!ImGui::BeginMenu(ui::Tr("ファイル", "File"))) {
        return;
    }

    if (ImGui::MenuItem(ui::Tr("新規シーン", "New Scene"), "Ctrl+N")) {
        m_pendingProjectNew = true;
    }
    if (ImGui::MenuItem(ui::Tr("ルートフォルダを開く…", "Open Root Folder…"), "Ctrl+O")) {
        RequestOpenProject();
    }
    if (ImGui::MenuItem(ui::Tr("シーンを開く…", "Open Scene…"))) {
        m_pendingProjectOpen = ShowOpenFileDialog(ui::Tr(L"シーンを開く", L"Open Scene"), {{ui::Tr(L"シーン / 旧プロジェクト", L"Scene / Legacy Project"), L"*.tgscene;*.tgproj;*.mmproj"}});
    }
    DrawRecentMenu();
    if (ImGui::MenuItem(ui::Tr("保存済みシーンを部品に分離…", "Split Saved Scene into Components…"), nullptr, false,
                        m_projectPath.extension() == L".tgscene" && !m_sceneComponents.is_array()))
        m_pendingComponentMigration = true;
    if (ImGui::MenuItem(ui::Tr("保存", "Save"), "Ctrl+S")) {
        RequestSaveSelection();
    }
    if (ImGui::MenuItem(ui::Tr("名前を付けて保存…", "Save As…"), "Ctrl+Shift+S")) {
        RequestSaveProject(true);
    }
    // 未保存のプロジェクトには場所が無いので、項目は出したまま無効にする。
    if (ImGui::MenuItem(ui::Tr("ファイルの場所を開く", "Show in Explorer"), nullptr, false, !m_projectPath.empty())) {
        RevealFileInExplorer(m_projectPath);
    }

    ImGui::Separator();
    if (ImGui::MenuItem(ui::Tr("テクスチャを書き出す…", "Export Textures…"))) {
        // 書き出し先が未設定なら、プロジェクトの隣を初期値にする。
        if (m_exportSettings.directory.empty() && !m_projectPath.empty()) {
            m_exportSettings.directory = m_projectPath.parent_path();
        }
        if (m_exportSettings.baseName.empty() && !m_projectPath.empty()) {
            m_exportSettings.baseName = ToUtf8Display(m_projectPath.stem());
        }
        m_showExport = true;
    }

    ImGui::Separator();
    if (ImGui::MenuItem(ui::Tr("終了", "Exit"))) {
        m_window.RequestClose();
    }
    ImGui::EndMenu();
}

void Application::HandleDroppedFiles(const std::vector<std::filesystem::path>& paths) {
    size_t images = 0;
    for (const std::filesystem::path& path : paths) {
        std::string extension = path.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        // 拡張子で行き先を決める。読み込み自体はどれも保留し、フレームの外で処理する。
        // 旧拡張子 (.mmproj / .mmmat) は material-mixer 時代のファイル。読み込みだけ受け付ける。
        if (extension == ".tgscene" || extension == ".tgproj" || extension == ".mmproj") {
            m_pendingProjectOpen = path;
        } else if (extension == ".tgsky" || extension == ".tgmodel" || extension == ".tgatmosphere") {
            m_pendingAssetOpen = path;
        } else if (extension == ".tgmat" || extension == ".tglayer" || extension == ".mmmat") {
            m_pendingMaterialImport = path;
        } else if (extension == ".fbx" || extension == ".tgvegetation" || extension == ".tgbuilding") {
            m_pendingModels.push_back(path);
        } else if (extension == ".hdr") {
            // 選択中の天球へ入れる。天球は必ず 1 つあるので、行き先は常に決まる。
            m_skyLibrary.EnsureDefault();
            if (renderer::SkyAsset* sky = m_skyLibrary.ActiveMutable(); sky != nullptr) {
                sky->sky.source = renderer::SkySource::Hdri;
                sky->sky.hdriPath = path;
                m_skyLibrary.MarkThumbnailDirty(sky->id);
                TG_LOG_INFO(ui::Tr("天球「%s」に %s を割り当てました", "Sky \"%s\" now uses %s"), sky->name.c_str(),
                            ToUtf8Display(path.filename()).c_str());
            }
        } else if (extension == ".png" || extension == ".jpg" || extension == ".jpeg" ||
                   extension == ".tga" || extension == ".bmp" || extension == ".exr") {
            m_pendingTexturePaths.push_back(path);
            ++images;
        } else {
            TG_LOG_WARN(ui::Tr("扱えない形式です: %s", "Unsupported format: %s"), ToUtf8Display(path.filename()).c_str());
        }
    }
    if (images > 0) {
        TG_LOG_INFO(ui::Tr("%zu 枚の画像を読み込みます", "Loading %zu images"), images);
    }
}

void Application::FinishComponentPreview(bool place) {
    if (m_componentPreview < 0) return;
    if (place) {
        // 差し替えで、元グラフの未保存編集を失わない。
        const auto path = m_projectPath.extension() == L".tgscene" ? m_projectPath :
            m_workspace.Root() / L"Scenes/Untitled.tgscene";
        io::ProjectRefs previous{m_textureLibrary, m_materialLibrary, m_paintMasks,
            m_skyLibrary, m_renderer, m_previewOriginalGraph, &m_models, &m_previewOriginalComponents, m_componentPreview, &m_sceneAtmosphere};
        if (!io::SaveProject(path, m_device, previous, &m_workspace)) {
            TG_LOG_ERROR(ui::Tr("元のグラフを保存できないため、差し替えを中止しました", "Could not save the original graph. Replacement canceled"));
            return;
        }
    }
    if (!place) {
        // 版は戻さない（開いていたグラフの版で控えた結果を、元のグラフが同じ版になったときに使い回さないため）。
        const uint64_t revision = m_graph.Revision(), terrainRevision = m_graph.TerrainRevision();
        m_graph = std::move(m_previewOriginalGraph); m_sceneComponents = m_previewOriginalComponents;
        m_graph.AdvanceRevisionsPast(revision, terrainRevision);
    }
    m_previewOriginalGraph = graph::NodeGraph{}; m_previewOriginalComponents = nullptr;
    m_hiddenOutputs.clear();
    m_referenceOutputs.clear();
    const int previewed = m_componentPreview;
    m_componentPreview = -1; m_componentPreviewPath.clear();
    m_undoHistory.Clear(); m_documentDirty = false; m_committed = CaptureDocument();
    // 破棄して戻したときは、開く前のシーンのアンドゥ履歴も戻す。
    if (!place) m_undoHistory = std::move(m_previewOriginalUndo);
    m_previewOriginalUndo.Clear();
    // エディタの評価器が持っている結果は、開いていたグラフのもの。サムネイルに使い回さない。
    if (m_editorPreview) { m_editorPreview->sources.clear(); m_editorPreview->graphRevision = 0; m_editorPreview->detached = false; }
    m_previewGraphNode = 0; m_previewGraphPin = 0;
    // 配置したグラフはファイルから読んだままなので保存済み。シーン本体は参照が変わるので未保存になる。
    // 破棄して戻したときは、元グラフの未保存の編集をそのまま未保存として扱う。
    if (place) MarkSceneSaved(previewed == 1 ? kDirtyCloud : kDirtyTerrain);
    else RefreshSceneDirty();
    m_compiledGraphRevision = 0; m_graphStack.MarkDirty();
    // グラフを丸ごと入れ替えたので、版で控えた雲と雪煙のコンパイル結果も捨てる。
    m_compiledCloudRevision = 0; m_snowPlumesRevision = 0;
    for (auto& slot : m_cloudMasks) slot.graphRevision = 0;
    const int component = m_editComponent;
    m_editComponent = -1; OpenComponentEditor(component);
}

bool Application::LeaveCleanComponentPreview() {
    if (m_componentPreview < 0) return true;
    RefreshSceneDirty();
    if (IsAssetDirty(m_componentPreviewPath)) {
        ShowGraphEditor();  // 保存・破棄のボタンはグラフエディタにある
        TG_LOG_WARN(ui::Tr("プレビュー中のグラフに未保存の編集があります。グラフエディタで保存するか破棄してください",
                           "The previewed graph has unsaved edits. Save or discard them in the Graph Editor"));
        return false;
    }
    FinishComponentPreview(false);
    return m_componentPreview < 0;
}

void Application::ResetProject() {
    m_savedAssetStates.clear(); m_assetStates.clear();
    m_selectedAssets.clear(); m_pendingSelectedAssetSave.clear();
    m_componentPreview = -1; m_componentPreviewPath.clear();
    m_previewOriginalGraph = graph::NodeGraph{}; m_previewOriginalComponents = nullptr;
    m_previewOriginalUndo.Clear();
    m_sceneComponents = nlohmann::json::array();
    m_sceneAtmosphere = nullptr;
    m_editComponent = 0;
    m_materialEditPending = false;
    m_materialEditAppearanceChanged = false;
    // どれも GPU 待機を伴う。フレームの外から呼ぶこと。
    m_paintMasks.Clear(m_device);
    m_models.clear();
    m_selectedModel = 0;
    m_modelLod = 0;
    m_renderedModelThumbnails.clear();
    m_materialLibrary.Clear(m_device);
    m_skyLibrary.Clear(m_device);
    m_skyLibrary.EnsureDefault();
    m_textureLibrary.Clear(m_device);
    // 境界マテリアルの控えはテクスチャの ID を持つので、ライブラリと一緒に捨てる。
    m_boundaries.clear();

    // グラフを既定（ベース → 出力）へ戻す。位置はエディタへ流し込み直す。
    // m_graphStack は代入で作り直さず MarkDirty で改版する（revision が戻ると
    // 評価器が「変わっていない」と判断してしまう）。
    m_graph = graph::NodeGraph::CreateDefault();
    m_selectedGraphNode = 0;
    m_previewGraphNode = 0;
    m_previewGraphPin = 0;
    m_hiddenOutputs.clear();
    m_referenceOutputs.clear();
    m_compiledGraphRevision = 0;
    m_compiledCloudRevision = 0;
    m_snowPlumesRevision = 0;
    for (auto& slot : m_cloudMasks) slot.graphRevision = 0;
    m_graphStack.MarkDirty();
    RequestGraphNodePlacement();

    // **プレビュー設定も既定へ戻す。** 形状・変位量・カメラ・ライト・露出・
    // 被写界深度はプロジェクトが持つ値なので、戻さないと前の中身が残る。
    m_renderer.ResetSettings();
    {
        io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
            m_skyLibrary, m_renderer, m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
        if (!io::LoadWorkEnvironment(m_workspace, m_device, m_pipelineCache, refs))
            TG_LOG_WARN(ui::Tr("作業用IBLを読み込めませんでした", "Could not load the work IBL"));
    }

    m_selectedMaterial = 0;
    m_selectedTexture = 0;
    m_ordTexture = compositor::kNoTexture;
    m_paintMode = false;
    m_strokeActive = false;

    // 別の文書になるので履歴は捨てる。戻せてしまうと中身が混ざる。
    m_undoHistory.Clear();
    m_documentDirty = false;
    m_pendingHistoryStep = 0;
    m_committed = CaptureDocument();
    ResetMaterialGraphEditorForScene();
    ResetVegetationGraphEditorForScene();
    ResetBuildingGraphEditorForScene();
    MarkSceneSaved(~0u);
}

void Application::UpdateWindowTitle() {
    std::wstring title;
    if (!m_projectPath.empty()) {
        title = m_projectPath.filename().wstring();
        // 未保存の変更がある間は名前の後ろに * を付ける（一般的なエディタと同じ印）。
        if (m_sceneDirty != 0) title += L"*";
        title += L" - ";
    } else if (m_sceneDirty != 0) {
        title = (ui::CurrentLanguage() == ui::Language::English) ? L"New Scene* - " : L"新規シーン* - ";
    }
    title += L"Terrain Graph";
    m_window.SetTitle(title.c_str());
}

void Application::ProcessPendingFileWork() {
    if (m_pendingPreviewFinish) { FinishComponentPreview(m_pendingPreviewFinish == 1); m_pendingPreviewFinish = 0; }
    // 別のシーンやルートを開くときは、未保存の編集が無いかぎり単独の編集を黙って終える。
    if (m_componentPreview >= 0 && (!m_pendingRoot.empty() || !m_pendingProjectOpen.empty() || m_pendingProjectNew))
        LeaveCleanComponentPreview();
    if (m_componentPreview >= 0 && (!m_pendingRoot.empty() || !m_pendingProjectOpen.empty() || m_pendingProjectNew)) {
        m_pendingRoot.clear(); m_pendingProjectOpen.clear(); m_pendingProjectNew = false; m_pendingSceneCreate.clear();
        TG_LOG_WARN(ui::Tr("先にグラフの一時プレビューを終了してください", "Finish the temporary graph preview first"));
    }
    if (m_pendingAssetOpen.extension() == L".tgscene" || m_pendingAssetOpen.extension() == L".tgproj" ||
        m_pendingAssetOpen.extension() == L".mmproj") {
        m_pendingProjectOpen = std::move(m_pendingAssetOpen); m_pendingAssetOpen.clear();
    }
    // 対話中のシーン/ルート切り替えは、保存の機会を設けてから実行する。
    // 未保存の変更が無ければ確認を挟まずに切り替える。
    const bool switching = !m_pendingRoot.empty() || !m_pendingProjectOpen.empty() || m_pendingProjectNew;
    if (switching && m_frameCounter > 1 && !Headless() && !m_allowSceneSwitch) RefreshSceneDirty();
    if (switching && m_frameCounter > 1 && !Headless() && !m_allowSceneSwitch && m_sceneDirty != 0) {
        m_deferredRoot = std::move(m_pendingRoot); m_pendingRoot.clear();
        m_deferredScene = std::move(m_pendingProjectOpen); m_pendingProjectOpen.clear();
        m_deferredNew = m_pendingProjectNew; m_pendingProjectNew = false;
        m_sceneSwitchDialog = true;
    }
    // 読み込みは同期で、その間は画面が止まる。読む前に 1 フレームだけ描いて
    // 「読み込み中」を見せてから、次のフレームの頭で実際に読む。
    if ((!m_pendingRoot.empty() || !m_pendingProjectOpen.empty()) && !m_sceneLoadAnnounced &&
        !Headless()) {
        m_sceneLoadAnnounced = true;
        m_allowSceneSwitch = true;  // 次のフレームで保存の確認を出し直さない
        return;
    }
    m_allowSceneSwitch = false;
    const auto loadStart = std::chrono::steady_clock::now();
    ProcessAssetWork();
    if (m_pendingComponentMigration) {
        m_pendingComponentMigration = false;
        const auto migrated = io::MigrateSceneComponents(m_workspace, m_projectPath);
        if (!migrated.empty()) {
            m_pendingProjectOpen = migrated;
            m_assetRefresh = true;
            TG_LOG_INFO(ui::Tr("保存済みの元シーンを保持して分離しました: %s", "Split the scene into components, keeping the saved original: %s"), ToUtf8Display(migrated).c_str());
        } else TG_LOG_ERROR(ui::Tr("シーンを分離できませんでした。元データは保持しています", "Could not split the scene. The original data is kept"));
        return;
    }
    // どれもリソースの生成・破棄と GPU 待機を伴う。フレームの外で処理すること。

    // アンドゥ / リドゥ。マテリアルの破棄を伴うのでここで処理する。
    if (m_pendingHistoryStep != 0) {
        const int step = m_pendingHistoryStep;
        m_pendingHistoryStep = 0;

        const DocumentSnapshot current = CaptureDocument();
        if (step < 0 && m_undoHistory.CanUndo()) {
            ApplyDocument(m_undoHistory.Undo(current));
        } else if (step > 0 && m_undoHistory.CanRedo()) {
            ApplyDocument(m_undoHistory.Redo(current));
        }
        m_committed = CaptureDocument();
        m_pendingPaintSweep = true;
        RefreshSceneDirty();
    }

    if (m_pendingPaintSweep) {
        m_pendingPaintSweep = false;
        SweepPaintMasks();
    }

    if (m_pendingProjectNew) {
        m_pendingProjectNew = false;
        ResetProject();
        m_projectPath.clear();
        m_sceneLoadSeconds = -1.0f;
        UpdateWindowTitle();
        // 「シーンを作成」は空のシーンをすぐ保存してファイルにする。部品（地形・雲・スカイ）は
        // まだ無いので、この保存で同じフォルダに作られる。
        if (!m_pendingSceneCreate.empty()) {
            m_pendingProjectSave = std::exchange(m_pendingSceneCreate, {});
            m_pendingAssetReveal = m_pendingProjectSave;
        }
    }

    if (!m_pendingProjectOpen.empty()) {
        const std::filesystem::path path = m_pendingProjectOpen;
        m_pendingProjectOpen.clear();

        io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
                             m_skyLibrary,     m_renderer,       m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
        if (io::LoadProject(path, m_device, m_pipelineCache, refs,
                            path.extension() == L".tgscene" ? &m_workspace : nullptr)) {
            m_editComponent = m_sceneComponents.is_array() ? 0 : -1;
            m_materialEditPending = false;
            m_materialEditAppearanceChanged = false;
            // 比較用の起動引数は保存された品質設定より優先する。
            if (m_options.referenceCloudLighting) m_renderer.CloudLightingCache() = false;
            if (m_options.fullResolutionClouds) m_renderer.FullResolutionClouds() = true;
            if (m_options.disableTemporalClouds) m_renderer.TemporalClouds() = false;
            m_recentProjects.Add(m_workspace.Root(), path);
            m_projectPath = path;
            m_assetRefresh = true;
            ResetMaterialGraphEditorForScene();
            ResetVegetationGraphEditorForScene();
            ResetBuildingGraphEditorForScene();
            m_selectedGraphNode = m_graph.FindNode(m_options.selectNode) ? m_options.selectNode : 0;
            m_pendingSelectGraphNode = m_selectedGraphNode;
            if (m_sceneComponents.is_array() && m_selectedGraphNode) {
                const int component = m_graph.FindNode(m_selectedGraphNode)->component;
                if (component != m_editComponent) { m_editComponent = -1; OpenComponentEditor(component); }
            }
            m_previewGraphNode = 0;
            m_previewGraphPin = 0;
            m_hiddenOutputs.clear();
            m_referenceOutputs.clear();
            m_compiledGraphRevision = 0;
            for (auto& slot : m_cloudMasks) slot.graphRevision = 0;
            m_graphStack.MarkDirty();
            RequestGraphNodePlacement();
            m_selectedModel = m_models.empty() ? 0 : m_models.front().id;
            m_modelLod = 0;
            m_renderedModelThumbnails.clear();
            m_selectedMaterial = 0;
            m_selectedTexture = 0;
            m_ordTexture = compositor::kNoTexture;
            m_paintMode = false;
            m_strokeActive = false;
            // 読み込んだ文書が新しい起点になる。前の文書の履歴は捨てる。
            m_undoHistory.Clear();
            m_documentDirty = false;
            m_pendingHistoryStep = 0;
            m_committed = CaptureDocument();
            MarkSceneSaved(~0u);
            if (m_options.showUnsaved) {
                // 保存済みの指紋を空にして、比較の経路そのものを通して全項目を未保存にする。
                m_savedFingerprint = {};
                RefreshSceneDirty();
            }
            UpdateWindowTitle();
            // ルートの切り替えも含めた、このフレームで読み込みに掛かった時間。
            m_sceneLoadSeconds =
                std::chrono::duration<float>(std::chrono::steady_clock::now() - loadStart).count();
            TG_LOG_INFO(ui::Tr("シーンを読み込みました: %s（%.2f 秒）", "Loaded scene: %s (%.2f s)"),
                        ToUtf8Display(path.filename()).c_str(), m_sceneLoadSeconds);
        } else {
            // 消えた / 壊れたプロジェクトを履歴に残しても、選べるだけで意味がない。
            m_recentProjects.Remove(m_workspace.Root(), path);
        }
    }
    m_sceneLoadAnnounced = false;

    if (!m_pendingProjectSave.empty()) {
        const std::filesystem::path path = m_pendingProjectSave;
        m_pendingProjectSave.clear();

        io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
                             m_skyLibrary,     m_renderer,       m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
        if (m_componentPreview >= 0) refs.componentOnly = m_componentPreview;
        // 変更の無い部品は書き直さない。共有アセットへの余計な上書きとバックアップを避ける。
        RefreshSceneDirty();
        refs.componentWrite = static_cast<int>(m_sceneDirty & (kDirtyTerrain | kDirtyCloud | kDirtyAtmosphere));
        // 単独で開いている地形は、シーンの未保存の印に映らない。そのグラフだけを書く。
        if (DetachedTerrain()) refs.componentWrite = io::kWriteTerrain;
        if (io::SaveProject(path, m_device, refs, &m_workspace)) {
            if (m_componentPreview >= 0) {
                m_assetRefresh = true;
                m_previewSavedFingerprint = io::FingerprintScene(refs);
                RememberAssetStates(true);
                TG_LOG_INFO(ui::Tr("グラフアセットを保存しました: %s", "Saved the graph asset: %s"), ToUtf8Display(m_componentPreviewPath).c_str());
                return;
            }
            SaveSceneThumbnail(path);
            m_assetRefresh = true;
            m_recentProjects.Add(m_workspace.Root(), path);
            m_projectPath = path;
            // 編集中のマテリアルグラフと植生グラフも一緒に書く。書けなければ、切り替えや終了はやめる。
            const bool graphSaved = SaveGraphEditors();
            MarkSceneSaved(~0u);
            UpdateWindowTitle();
            if (!graphSaved) {
                m_saveThenSwitch = false;
                m_deferredRoot.clear(); m_deferredScene.clear(); m_deferredNew = false; m_deferredExit = false;
            }
            if (m_saveThenSwitch) { m_saveThenSwitch = false; ResumeSceneSwitch(); }
        } else {
            m_saveThenSwitch = false;
            m_deferredRoot.clear(); m_deferredScene.clear(); m_deferredNew = false; m_deferredExit = false;
            TG_LOG_ERROR(ui::Tr("シーンの保存に失敗しました。現在の作業を保持しています", "Could not save the scene. Your current work is kept"));
        }
    }

    // 階層の項目 1 つだけの保存。共有アセット（マテリアル・モデル）は通常の保存と同じく一緒に書く。
    if (m_pendingComponentSave >= 0) {
        const int item = m_pendingComponentSave;
        m_pendingComponentSave = -1;
        static const ui::LocalizedText kItemNames[] = {{"地形グラフ", "terrain graph"}, {"雲グラフ", "cloud graph"}, {"大気散乱スカイ", "atmospheric sky"}, {"シーン", "scene"}};
        io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
                             m_skyLibrary,     m_renderer,       m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
        unsigned saved = kDirtyShared;
        if (item < 3) {
            refs.componentOnly = item;
            saved |= 1u << item;
        } else {
            // シーン本体だけ。部品はまだファイルの無いものだけ作られる。
            refs.componentWrite = 0;
            saved |= kDirtyScene;
            const auto hasComponent = [&](const char* role) {
                for (const auto& entry : m_sceneComponents)
                    if (io::ProjectWorkspace::String(entry, "role") == role) return true;
                return false;
            };
            if (!hasComponent("terrain")) saved |= kDirtyTerrain;
            if (!hasComponent("cloud")) saved |= kDirtyCloud;
            if (m_sceneAtmosphere.is_null()) saved |= kDirtyAtmosphere;
        }
        if (io::SaveProject(m_projectPath, m_device, refs, &m_workspace)) {
            if (item == 3) SaveSceneThumbnail(m_projectPath);
            m_assetRefresh = true;
            MarkSceneSaved(saved);
            TG_LOG_INFO(ui::Tr("%sを保存しました", "Saved the %s"), kItemNames[item].Get());
        } else {
            TG_LOG_ERROR(ui::Tr("%sの保存に失敗しました。現在の作業を保持しています", "Could not save the %s. Your current work is kept"), kItemNames[item].Get());
        }
    }

    if (!m_pendingMaterialExport.empty()) {
        const std::filesystem::path path = m_pendingMaterialExport;
        const compositor::MaterialAssetId id = m_pendingExportMaterial;
        m_pendingMaterialExport.clear();
        m_pendingExportMaterial = compositor::kNoMaterialAsset;

        if (const compositor::MaterialAsset* asset = m_materialLibrary.Find(id);
            asset != nullptr) {
            io::SaveMaterial(path, *asset, m_textureLibrary);
        }
    }

    if (!m_pendingMaterialImport.empty()) {
        const std::filesystem::path path = m_pendingMaterialImport;
        m_pendingMaterialImport.clear();

        nlohmann::json assetDocument;
        if (io::ProjectWorkspace::ReadJson(path, assetDocument) &&
            (io::ProjectWorkspace::String(assetDocument, "format") == "terrain-graph.material-asset" ||
             io::ProjectWorkspace::String(assetDocument, "format") == "terrain-graph.layer-material-asset")) {
            m_pendingAssetOpen = path;
            return;
        }
        const compositor::MaterialAssetId id = io::LoadMaterial(
            path, m_device, m_pipelineCache, m_textureLibrary, m_materialLibrary);
        if (id != compositor::kNoMaterialAsset) {
            m_selectedMaterial = static_cast<int>(m_materialLibrary.Entries().size()) - 1;
            m_pendingAssetsSave = true;
        }
    }

    if (m_pendingExport) {
        m_pendingExport = false;
        SyncGraphStack();
        // プレビューと同じくグラフのコンパイル結果を書き出す。
        const io::ExportRefs refs{m_graphStack, m_textureLibrary, m_materialLibrary,
                                  m_paintMasks};
        const uint32_t written =
            io::ExportMaterialTextures(m_device, m_pipelineCache, refs, m_exportSettings);
        if (written > 0) {
            m_toasts.Push(ui::CurrentLanguage() == ui::Language::English
                              ? "Exported " + std::to_string(written) + " textures"
                              : "テクスチャを " + std::to_string(written) + " 枚書き出しました");
            m_showExport = false;
        }
    }

}

}  // namespace tg
