// アセット欄の選択保存、保存済みの内容との比較、未保存の変更を捨てて戻す処理。
#include "app/Application.h"
#include "core/Log.h"
#include "core/PathUtf8.h"
#include "io/ProjectIo.h"
#include <utility>

namespace tg {
void Application::RememberAssetStates(bool saved) {
    io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
        m_skyLibrary, m_renderer, m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
    m_assetStates = io::FingerprintAssets(refs);
    // 前のシーンのものは捨てる。中身の比較に使う ID は読み込むたびに変わるので、残しておくと、
    // 後で同じアセットを読んだだけで未保存に見える。
    if (saved) m_savedAssetStates = m_assetStates;
    else for (const auto& [path, state] : m_assetStates) m_savedAssetStates.try_emplace(path, state);
}

bool Application::IsAssetDirty(const std::filesystem::path& path) const {
    if (m_materialGraphEditor.dirty && path == m_materialGraphEditor.path) return true;
    if (m_vegetationGraphEditor.dirty && path == m_vegetationGraphEditor.path) return true;
    if (m_buildingGraphEditor.dirty && path == m_buildingGraphEditor.path) return true;
    if (const auto found = m_assetStates.find(path); found != m_assetStates.end()) {
        const auto saved = m_savedAssetStates.find(path);
        if (saved != m_savedAssetStates.end() && saved->second != found->second) return true;
    }
    if (path == m_projectPath) return (m_sceneDirty & kDirtyScene) != 0;
    if (path == m_componentPreviewPath && m_componentPreview >= 0)
        return m_componentPreview == 1 ? m_currentFingerprint.cloud != m_previewSavedFingerprint.cloud :
            m_currentFingerprint.terrain != m_previewSavedFingerprint.terrain;
    if (m_sceneComponents.is_array()) for (const auto& component : m_sceneComponents) {
        if (!component.contains("asset") || m_workspace.Resolve(component["asset"]) != path) continue;
        const auto role = io::ProjectWorkspace::String(component, "role");
        return (m_sceneDirty & (role == "cloud" ? kDirtyCloud : kDirtyTerrain)) != 0;
    }
    return !m_sceneAtmosphere.is_null() && m_workspace.Resolve(m_sceneAtmosphere) == path &&
        (m_sceneDirty & kDirtyAtmosphere) != 0;
}

void Application::RevertAsset(const std::filesystem::path& path) {
    if (!m_workspace.Contains(path) || !IsAssetDirty(path)) return;
    // 編集中の作業用コピーを本体へ確定してから捨てる（戻した内容を上書きさせない）。
    CommitMaterialEdit();
    const auto name = ToUtf8Display(path.filename());
    if (path == m_materialGraphEditor.path) {
        if (LoadMaterialGraphEditor(path)) m_toasts.Push(ui::Tr("変更前に戻しました", "Reverted changes"), name);
        return;
    }
    if (path == m_vegetationGraphEditor.path) {
        if (LoadVegetationGraphEditor(path)) m_toasts.Push(ui::Tr("変更前に戻しました", "Reverted changes"), name);
        return;
    }
    if (path == m_buildingGraphEditor.path) {
        if (LoadBuildingGraphEditor(path)) m_toasts.Push(ui::Tr("変更前に戻しました", "Reverted changes"), name);
        return;
    }
    // シーン本体は読み込みの経路をそのまま通す。捨てる確認はここで済ませてある。
    if (path == m_projectPath) {
        m_pendingProjectOpen = path;
        m_allowSceneSwitch = true;
        return;
    }
    io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
        m_skyLibrary, m_renderer, m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
    if (!io::LoadSharedAsset(m_workspace, path, m_device, m_pipelineCache, refs, true)) {
        TG_LOG_ERROR(ui::Tr("アセットを戻せませんでした: %s", "Could not revert the asset: %s"), ToUtf8Display(path).c_str());
        m_toasts.Push(ui::Tr("アセットを戻せませんでした", "Could not revert the asset"), name);
        return;
    }
    const auto ext = path.extension();
    if (ext == L".tgterrain" || ext == L".tgcloud") {
        // グラフは丸ごと入れ替わる。ノードIDも振り直されるので履歴は引き継げない。
        const unsigned mask = ext == L".tgcloud" ? kDirtyCloud : kDirtyTerrain;
        m_compiledGraphRevision = 0; m_graphStack.MarkDirty();
        for (auto& slot : m_cloudMasks) slot.graphRevision = 0;
        m_undoHistory.Clear(); m_documentDirty = false; m_committed = CaptureDocument();
        RequestGraphNodePlacement();
        if (path == m_componentPreviewPath && m_componentPreview >= 0) m_previewSavedFingerprint = io::FingerprintScene(refs);
        else MarkSceneSaved(mask);
    } else if (ext == L".tgatmosphere") {
        MarkSceneSaved(kDirtyAtmosphere);
        m_pendingWorkEnvironmentSave = true;
    } else {
        // 素材・モデル・天球は ID を保ったまま中身だけ戻る。描画キャッシュを作り直し、
        // 戻す前の状態を 1 段の履歴として積む（Ctrl+Z で戻す前へ戻れる）。
        MarkDocumentChanged();
        if (ext == L".tgsky") m_pendingWorkEnvironmentSave = true;
    }
    RememberAssetStates();
    if (const auto state = m_assetStates.find(path); state != m_assetStates.end())
        m_savedAssetStates[path] = state->second;
    RefreshSceneDirty();
    m_assetRefresh = true;
    m_assetThumbnails.Invalidate();
    m_toasts.Push(ui::Tr("変更前に戻しました", "Reverted changes"), name);
    TG_LOG_INFO(ui::Tr("アセットを変更前に戻しました: %s", "Reverted the asset: %s"), ToUtf8Display(path).c_str());
}

void Application::RequestSaveSelection() {
    CommitMaterialEdit();
    if (m_selectedAssets.empty()) { RequestSaveProject(false); return; }
    m_pendingSelectedAssetSave = m_selectedAssets;
}

void Application::ProcessSelectedAssetSave() {
    if (m_pendingSelectedAssetSave.empty()) return;
    const auto paths = std::exchange(m_pendingSelectedAssetSave, {});
    CommitMaterialEdit();
    RefreshSceneDirty();
    io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
        m_skyLibrary, m_renderer, m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
    refs.saveSharedAssets = false;
    size_t savedCount = 0, failedCount = 0;
    // 保存できた共有アセット。指紋の控えは 1 件ごとではなく、ループのあとにまとめて採る。
    std::vector<std::filesystem::path> savedShared;
    for (const auto& path : paths) {
        if (!m_workspace.Contains(path) || !IsAssetDirty(path)) continue;
        bool saved = false;
        if (path == m_materialGraphEditor.path) {
            saved = SaveMaterialGraphEditor();
        } else if (path == m_vegetationGraphEditor.path) {
            saved = SaveVegetationGraphEditor();
        } else if (path == m_buildingGraphEditor.path) {
            saved = SaveBuildingGraphEditor();
        } else if (m_assetStates.contains(path)) {
            saved = io::SaveSharedAssets(m_workspace, refs, &path);
            if (saved) savedShared.push_back(path);
        } else {
            int component = -1;
            if (path == m_componentPreviewPath && m_componentPreview >= 0) component = m_componentPreview;
            if (component < 0 && m_sceneComponents.is_array()) for (const auto& entry : m_sceneComponents)
                if (entry.contains("asset") && m_workspace.Resolve(entry["asset"]) == path)
                    component = io::ProjectWorkspace::String(entry, "role") == "cloud" ? 1 : 0;
            if (!m_sceneAtmosphere.is_null() && m_workspace.Resolve(m_sceneAtmosphere) == path) component = 2;
            if (component >= 0) {
                refs.componentOnly = component;
                saved = io::SaveProject(m_workspace.Root() / L".terrain-graph/editor/Selection.tgscene", m_device, refs, &m_workspace);
                if (saved) {
                    if (path == m_componentPreviewPath) m_previewSavedFingerprint = io::FingerprintScene(refs);
                    else MarkSceneSaved(1u << component);
                }
            } else if (path == m_projectPath) {
                refs.componentOnly = -1; refs.componentWrite = 0;
                saved = io::SaveProject(path, m_device, refs, &m_workspace);
                if (saved) { MarkSceneSaved(kDirtyScene); SaveSceneThumbnail(path); }
            }
        }
        if (saved) ++savedCount;
        else { ++failedCount; TG_LOG_ERROR(ui::Tr("アセットを保存できませんでした: %s", "Could not save the asset: %s"), ToUtf8Display(path).c_str()); }
    }
    // RememberAssetStates はすべてのアセットの指紋を採り直すので、保存の回数だけ呼ばずに 1 度で済ます。
    if (!savedShared.empty()) {
        RememberAssetStates();
        for (const auto& path : savedShared)
            if (const auto state = m_assetStates.find(path); state != m_assetStates.end()) m_savedAssetStates[path] = state->second;
    }
    RefreshSceneDirty();
    m_assetRefresh = true;
    if (savedCount) {
        m_assetThumbnails.Invalidate();
        m_toasts.Push(std::to_string(savedCount) + ui::Tr(" 件のアセットを保存しました", " asset(s) saved"));
    } else if (!failedCount) m_toasts.Push(ui::Tr("選択したアセットに保存する変更はありません", "The selected assets have no changes to save"));
    if (failedCount)
        m_toasts.Push(ui::Tr("保存に失敗したアセットがあります", "Some assets failed to save"),
                      ui::Tr("変更は未保存のまま保持しています", "The changes are kept unsaved"));
}
} // namespace tg
