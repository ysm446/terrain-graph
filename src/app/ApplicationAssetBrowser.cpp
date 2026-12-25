#include "rhi/TextureReadback.h"
#include "app/Application.h"
#include "app/ApplicationUiHelpers.h"
#include "core/FileDialog.h"
#include "core/Shell.h"
#include "core/Log.h"
#include "io/ProjectIo.h"
#include "io/SceneComponents.h"
#include "ui/UiStyle.h"

#include <imgui.h>
#include <algorithm>
#include <functional>
#include <string_view>
#include <utility>
#include <unordered_map>

namespace tg {
namespace fs = std::filesystem;
namespace {
std::string Extension(const fs::path& path) {
    auto ext = ToUtf8Portable(path.extension());
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return ext;
}
// パスの末尾のファイル名（最後の区切りの後ろ）。文字列を確保せずに比べるための view。
std::wstring_view FileNameView(const fs::path& path) {
    const std::wstring_view text = path.native();
    const size_t slash = text.find_last_of(L"\\/");
    return slash == std::wstring_view::npos ? text : text.substr(slash + 1);
}
bool IsImage(const std::string& ext) {
    return ext == ".png" || ext == ".jpg" || ext == ".jpeg" || ext == ".exr" ||
           ext == ".tga" || ext == ".bmp";
}
// サムネイル枠の中央へ、タブ付きフォルダの輪郭だけを描く。
void DrawFolderIcon(const ImVec2& min, const ImVec2& max) {
    const float size = std::min(max.x - min.x, max.y - min.y);
    const float left = (min.x + max.x) * 0.5f - size * 0.34f;
    const float top = (min.y + max.y) * 0.5f - size * 0.23f;
    const auto point = [&](float x, float y) { return ImVec2(left + size * x, top + size * y); };
    auto* draw = ImGui::GetWindowDrawList();
    // 閉じる位置は上辺の途中に置き、終点と始点の重複による線の歪みを避ける。
    draw->PathLineTo(point(0.12f, 0.0f));
    draw->PathLineTo(point(0.23f, 0.0f));
    draw->PathLineTo(point(0.31f, 0.08f));
    draw->PathLineTo(point(0.64f, 0.08f));
    draw->PathBezierCubicCurveTo(point(0.67f, 0.08f), point(0.68f, 0.09f), point(0.68f, 0.12f));
    draw->PathLineTo(point(0.68f, 0.44f));
    draw->PathBezierCubicCurveTo(point(0.68f, 0.47f), point(0.67f, 0.48f), point(0.64f, 0.48f));
    draw->PathLineTo(point(0.04f, 0.48f));
    draw->PathBezierCubicCurveTo(point(0.01f, 0.48f), point(0.0f, 0.47f), point(0.0f, 0.44f));
    draw->PathLineTo(point(0.0f, 0.04f));
    draw->PathBezierCubicCurveTo(point(0.0f, 0.01f), point(0.01f, 0.0f), point(0.04f, 0.0f));
    const auto color = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const float thickness = size / 42.0f;
    draw->PathStroke(color, ImDrawFlags_Closed, thickness);
    draw->AddLine(point(0.0f, 0.15f), point(0.68f, 0.15f), color, thickness);
}
}
bool Application::IsAssetLoaded(const fs::path& path) const {
    // 問い合わせたパスの正規化は 1 度だけ（ライブラリの項目ごとに繰り返さない。毎フレーム呼ばれる）。
    std::error_code eb;
    const auto b = fs::weakly_canonical(path, eb);
    const auto matches = [&](const fs::path& candidate) {
        if (eb || candidate.empty()) return false;
        std::error_code ea;
        const auto a = fs::weakly_canonical(candidate, ea);
        return !ea && _wcsicmp(a.c_str(), b.c_str()) == 0;
    };
    if (!m_sceneAtmosphere.is_null() && matches(m_workspace.Resolve(m_sceneAtmosphere))) return true;
    if (matches(m_projectPath) || matches(m_componentPreviewPath)) return true;
    for (const auto* components : {&m_sceneComponents, &m_previewOriginalComponents}) {
        if (!components->is_array()) continue;
        for (const auto& entry : *components) {
            const auto asset = m_workspace.Resolve(entry.value("asset", nlohmann::json::object()));
            if (matches(asset)) return true;
            if (asset.empty()) continue;
            const auto paintDirectory = asset.parent_path() / (asset.stem().wstring() + L".assets");
            for (auto parent = path.parent_path(); !parent.empty();) {
                std::error_code error;
                if (fs::equivalent(parent, paintDirectory, error)) return true;
                const auto next = parent.parent_path();
                if (next == parent) break;
                parent = next;
            }
        }
    }
    if (!m_projectPath.empty()) {
        const auto paintDirectory = m_projectPath.parent_path() / (m_projectPath.stem().wstring() + L".assets");
        for (auto parent = path.parent_path(); !parent.empty();) {
            std::error_code error;
            if (fs::equivalent(parent, paintDirectory, error)) return true;
            const auto next = parent.parent_path();
            if (next == parent) break;
            parent = next;
        }
    }
    for (const auto& a : m_textureLibrary.Entries()) if (matches(a.path)) return true;
    for (const auto& a : m_materialLibrary.Entries()) if (matches(a.assetPath) || matches(a.graphPath)) return true;
    for (const auto& a : m_skyLibrary.Entries()) if (matches(a.assetPath) || matches(a.sky.hdriPath)) return true;
    for (const auto& a : m_models) if (matches(a.assetPath) || matches(a.path)) return true;
    return false;
}
ImTextureID Application::AssetThumbnailHandle(const fs::path& path) {
    // 見えているアセットごとに毎フレーム呼ばれる。正規化（文字列の確保を伴う）は、問い合わせ側は 1 度だけ、
    // テクスチャ側はファイル名が同じものだけに絞る（正規化はファイル名を変えない）。
    const fs::path normalized = path.lexically_normal();
    const std::wstring_view name = FileNameView(normalized);
    for (const auto& a : m_textureLibrary.Entries())
        if (FileNameView(a.path) == name && a.path.lexically_normal() == normalized)
            return static_cast<ImTextureID>(a.PreviewHandle().ptr);
    for (const auto& a : m_materialLibrary.Entries())
        if (a.assetPath == path) return static_cast<ImTextureID>(a.thumbnail.srv.gpu.ptr);
    for (const auto& a : m_skyLibrary.Entries())
        if (a.assetPath == path) return static_cast<ImTextureID>(a.thumbnail.srv.gpu.ptr);
    for (const auto& a : m_models)
        if (a.assetPath == path || a.path == path) {
            const auto found = m_modelPreviews.find(a.id);
            return found != m_modelPreviews.end() && found->second->HasThumbnail()
                       ? static_cast<ImTextureID>(found->second->ThumbnailHandle().ptr) : ImTextureID{};
        }
    return static_cast<ImTextureID>(m_assetThumbnails.Request(path).ptr);
}

// 未保存のアセットを、保存されている内容へ戻す確認。
void Application::DrawAssetRevertDialog() {
    const char* title = ui::Tr("変更前に戻す###AssetRevert", "Revert Changes###AssetRevert");
    if (m_assetRevertDialog && !ImGui::IsPopupOpen("###AssetRevert")) ImGui::OpenPopup("###AssetRevert");
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const auto& path = m_assetRevertTarget;
    const float thumb = ui::Scaled(64);
    ui::ThumbnailImage(AssetThumbnailHandle(path), thumb);
    ImGui::SameLine();
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (thumb - ImGui::GetTextLineHeight()) * 0.5f);
    ImGui::TextUnformatted(ToUtf8Display(path.lexically_relative(m_workspace.Root())).c_str());
    ui::HintText("%s", ui::Tr("このアセットの未保存の変更を捨て、保存されている内容へ戻します。",
                              "Discards the unsaved changes to this asset and restores the saved contents."));
    ImGui::Separator();
    const bool dirty = IsAssetDirty(path);
    ImGui::BeginDisabled(!dirty);
    if (ImGui::Button(ui::Tr("戻す", "Revert"))) {
        m_pendingAssetRevert = path; m_assetRevertDialog = false; ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled(); ImGui::SameLine();
    if (ImGui::Button(ui::Tr("キャンセル", "Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        m_assetRevertDialog = false; ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// シーンを部品ごと複製する。新しい名前はフォルダ名とファイル名の頭になる。
void Application::DrawSceneDuplicateDialog() {
    const char* title = ui::Tr("シーンの複製###SceneDuplicate", "Duplicate Scene###SceneDuplicate");
    if (m_sceneDuplicateDialog && !ImGui::IsPopupOpen("###SceneDuplicate")) ImGui::OpenPopup("###SceneDuplicate");
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    const auto& source = m_sceneDuplicateSource;
    ImGui::TextUnformatted(ToUtf8Display(source.lexically_relative(m_workspace.Root())).c_str());
    if (ui::BeginPropertyTable("sceneDuplicateRows")) {
        ui::PropertyTextInput(ui::Tr("新しい名前", "New Name"), m_sceneDuplicateName, sizeof(m_sceneDuplicateName),
                              ui::Tr("フォルダ名になり、ファイル名の元のシーン名の部分もこの名前に置き換える",
                                     "Used as the folder name, and replaces the original scene name in the file names"));
        ui::EndPropertyTable();
    }
    const auto sceneDirectory = source.parent_path();
    std::error_code error;
    const bool atRoot = std::filesystem::equivalent(sceneDirectory, m_workspace.Root(), error) && !error;
    const auto folder = (atRoot ? sceneDirectory : sceneDirectory.parent_path()) / FromUtf8(m_sceneDuplicateName);
    ui::HintText(ui::Tr("作成先: %s", "Destination: %s"), ToUtf8Display(folder.lexically_relative(m_workspace.Root())).c_str());
    ui::HintText("%s", ui::Tr("シーンと同じフォルダにある地形・雲・空（とペイント）をコピーし、ID を振り直す。",
                              "Copies the terrain, clouds and sky (and paint) in the scene's folder, with new IDs."));
    ui::HintText("%s", ui::Tr("別のフォルダの部品、マテリアル・モデル・テクスチャは共有のまま。",
                              "Parts in other folders, materials, models and textures stay shared."));
    if (!m_sceneDuplicateError.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::WarnColor());
        ImGui::TextUnformatted(m_sceneDuplicateError.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::Separator();
    ImGui::BeginDisabled(m_sceneDuplicateName[0] == '\0');
    if (ImGui::Button(ui::Tr("複製", "Duplicate")) || (ImGui::IsKeyPressed(ImGuiKey_Enter, false) && m_sceneDuplicateName[0] != '\0')) {
        std::string reason;
        const auto created = io::DuplicateScene(m_workspace, source, m_sceneDuplicateName, reason);
        if (created.empty()) {
            m_sceneDuplicateError = reason;
            TG_LOG_ERROR(ui::Tr("シーンを複製できませんでした: %s", "Could not duplicate the scene: %s"), reason.c_str());
        } else {
            m_pendingAssetReveal = created;
            m_assetRefresh = true;
            m_sceneDuplicateDialog = false;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndDisabled(); ImGui::SameLine();
    if (ImGui::Button(ui::Tr("キャンセル", "Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        m_sceneDuplicateDialog = false; ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// 名前だけでは見分けにくいので、対象と関連ファイルにはサムネイルを添える。
// 絵の無いもの（.meta やフォルダ）も枠だけ出して行の高さを揃える。
bool Application::DrawAssetRow(const fs::path& path, float size, bool fullPath) {
    ImGui::BeginGroup();
    ui::ThumbnailImage(AssetThumbnailHandle(path), size);
    if (!AssetThumbnailCache::Supports(path) || m_assetThumbnails.Failed(path)) {
        const auto min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        std::error_code error;
        const char* type = fs::is_directory(path, error) ? ui::Tr("フォルダ", "Folder") : path.extension() == L".meta" ? "meta" : ui::Tr("ファイル", "File");
        const auto text = ImGui::CalcTextSize(type);
        if (text.x < size - ui::Scaled(4))
            ImGui::GetWindowDrawList()->AddText(ImVec2((min.x + max.x - text.x) * 0.5f, (min.y + max.y - text.y) * 0.5f),
                                                ImGui::GetColorU32(ImGuiCol_TextDisabled), type);
    }
    ImGui::SameLine();
    const auto label = ToUtf8Display(fullPath ? path : path.lexically_relative(m_workspace.Root()));
    // 文字は箱の上下中央へ。
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (size - ImGui::GetTextLineHeight()) * 0.5f);
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ui::Scaled(520) - size);
    ImGui::TextUnformatted(label.c_str());
    ImGui::PopTextWrapPos();
    ImGui::EndGroup();
    return ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
}

void Application::DrawAssetDeleteDialog() {
    if (m_assetDeleteDialog && !ImGui::IsPopupOpen("###AssetDelete")) ImGui::OpenPopup("###AssetDelete");
    if (!ImGui::BeginPopupModal(ui::Tr("アセットファイルの削除###AssetDelete", "Delete Asset File###AssetDelete"), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize)) return;
    const auto& report = m_assetDeleteRelations;
    const auto row = [&](const fs::path& path, float size, bool fullPath) { DrawAssetRow(path, size, fullPath); };
    row(report.target, ui::Scaled(64), true);
    ui::HintText("%s", ui::Tr("元ファイルと付随する.metaを、ルート内の退避フォルダへ移します。",
                              "Moves the file and its .meta to the retired folder inside the root."));
    const auto list = [&](const char* title, const std::vector<fs::path>& paths) {
        if (paths.empty()) return;
        ImGui::Separator(); ImGui::TextUnformatted(title);
        const float thumb = ui::Scaled(36);
        const float rowHeight = thumb + ImGui::GetStyle().ItemSpacing.y;
        if (ImGui::BeginChild(title, ImVec2(ui::Scaled(560), std::min(float(paths.size()), 4.0f) * rowHeight + ui::Scaled(12)), ImGuiChildFlags_Borders))
            for (const auto& path : paths) row(path, thumb, false);
        ImGui::EndChild();
    };
    list(ui::Tr("一緒に退避するファイル", "Files Moved Together"), report.companions);
    list(ui::Tr("直接の参照元（削除すると参照切れになります）", "Referenced By (deleting breaks these references)"), report.referencers);
    if (!report.referencers.empty() && io::KindOfAsset(report.target) != io::AssetKind::Other) {
        // 参照切れにしない道。同じ種類のアセットを選ぶと、参照元を書き換えてから退避する。
        ImGui::TextUnformatted(ui::Tr("代わりに割り当てる", "Assign Instead"));
        if (m_assetReplacement.empty()) {
            ImGui::TextDisabled("%s", ui::Tr("割り当てない（参照切れのまま）", "None (references stay broken)"));
        } else {
            row(m_assetReplacement, ui::Scaled(36), false);
        }
        if (ui::Button(ui::Tr("選ぶ…", "Choose…"))) {
            m_assetPickerPurpose = AssetPickerPurpose::Replacement;
            OpenAssetPicker(io::KindOfAsset(report.target), report.target.parent_path(), report.target);
            m_assetPickerSelection = m_assetReplacement;
        }
        if (!m_assetReplacement.empty()) {
            ImGui::SameLine();
            if (ui::Button(ui::Tr("解除", "Clear"))) m_assetReplacement.clear();
        }
        if (m_assetPickerPurpose == AssetPickerPurpose::Replacement) DrawAssetPicker();
    }
    list(ui::Tr("関連ファイル（削除せず残します）", "Related Files (kept)"), report.related);
    const bool loaded = IsAssetLoaded(report.target);
    if (!report.complete)
        ui::HintText("%s", ui::Tr("参照関係をすべて確認できませんでした。読めないファイルやリンクを確認してください。",
                                  "Could not check all references. Check for unreadable files or links."));
    if (loaded)
        ui::HintText("%s", ui::Tr("現在のシーンに読み込まれています。新規シーンなどへ切り替えてから削除してください。",
                                  "Loaded in the current scene. Switch to another scene (such as a new one) before deleting."));
    if (!m_assetDeleteQueue.empty())
        ImGui::TextDisabled(ui::Tr("このあと %zu 件を続けて確認します", "%zu more to review after this"), m_assetDeleteQueue.size());
    ImGui::Separator();
    ImGui::BeginDisabled(!report.complete || loaded);
    if (ImGui::Button(ui::Tr("削除する", "Delete"))) {
        m_pendingAssetDelete = true; m_assetDeleteDialog = false; ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled(); ImGui::SameLine();
    const char* skipLabel = m_assetDeleteQueue.empty() ? ui::Tr("キャンセル", "Cancel") : ui::Tr("スキップ", "Skip");
    // ピッカーを重ねている間の Esc はピッカーが受ける。
    const bool escape = !m_assetPickerOpen && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (ImGui::Button(skipLabel) || escape) {
        m_assetDeleteDialog = false; ImGui::CloseCurrentPopup();
        // Esc はまとめて止める。「スキップ」はこの 1 件を飛ばして次へ進む。
        if (escape || m_assetDeleteQueue.empty()) m_assetDeleteQueue.clear();
        else { m_pendingAssetDeleteInspect = m_assetDeleteQueue.front(); m_assetDeleteQueue.erase(m_assetDeleteQueue.begin()); }
    }
    ImGui::EndPopup();
}

void Application::OpenAssetPicker(io::AssetKind kind, const fs::path& folder, const fs::path& exclude) {
    m_assetPickerKind = kind;
    m_assetPickerFolder = folder.empty() ? m_workspace.Root() : folder;
    m_assetPickerExclude = exclude;
    m_assetPickerOpen = true; m_assetPickerRefresh = true;
    m_assetPickerFilter[0] = '\0';
}

void Application::OpenSkyPicker() {
    m_assetPickerPurpose = AssetPickerPurpose::SceneSky;
    const renderer::SkyAsset* active = m_skyLibrary.Active();
    const fs::path current = active ? active->assetPath : fs::path{};
    // いまの天球にファイルがあればそのフォルダ、無ければルートの Skies/ を起点にする。
    std::error_code error;
    fs::path folder = current.empty() ? m_workspace.Root() / L"Skies" : current.parent_path();
    if (!fs::is_directory(folder, error)) folder = m_workspace.Root();
    OpenAssetPicker(io::AssetKind::Sky, folder, current);
    m_assetPickerSelection.clear();
}

void Application::CollectAssetPickerCandidates() {
    m_assetPickerCandidates.clear();
    const auto kind = m_assetPickerKind;
    std::error_code error;
    const auto consider = [&](const fs::path& path) {
        if (io::KindOfAsset(path) != kind) return;
        if (!m_assetPickerExclude.empty() && path.lexically_normal() == m_assetPickerExclude.lexically_normal()) return;
        if (path.filename().wstring().starts_with(L".")) return;
        m_assetPickerCandidates.push_back(path);
    };
    if (m_assetPickerSameFolder) {
        fs::directory_iterator it(m_assetPickerFolder, fs::directory_options::skip_permission_denied, error), end;
        for (; it != end && !error; it.increment(error))
            if (it->is_regular_file(error) && !it->is_symlink(error)) consider(it->path());
    } else {
        fs::recursive_directory_iterator it(m_workspace.Root(), fs::directory_options::skip_permission_denied, error), end;
        for (; it != end && !error; it.increment(error)) {
            if (it->is_symlink(error)) { it.disable_recursion_pending(); continue; }
            if (it->is_directory(error)) {
                if (it->path().filename().wstring().starts_with(L".")) it.disable_recursion_pending();
                continue;
            }
            if (it->is_regular_file(error)) consider(it->path());
        }
    }
    std::sort(m_assetPickerCandidates.begin(), m_assetPickerCandidates.end(), [](const auto& a, const auto& b) {
        const int byName = _wcsicmp(a.filename().c_str(), b.filename().c_str());
        return byName != 0 ? byName < 0 : a < b;
    });
    m_assetPickerRefresh = false;
}

void Application::DrawAssetPicker() {
    const bool sceneSky = (m_assetPickerPurpose == AssetPickerPurpose::SceneSky);
    const char* id = sceneSky ? "###WorkIblPicker" : "###ReplacementPicker";
    const char* title = sceneSky ? ui::Tr("作業用IBLを選ぶ###WorkIblPicker", "Choose Work IBL###WorkIblPicker")
                                 : ui::Tr("代わりのアセットを選ぶ###ReplacementPicker", "Choose Replacement###ReplacementPicker");
    if (m_assetPickerOpen && !ImGui::IsPopupOpen(id)) ImGui::OpenPopup(id);
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    if (sceneSky)
        ui::HintText("%s", ui::Tr("作業用IBLを選択します。シーンの大気散乱スカイは変更しません",
                                  "Chooses the work IBL. The scene's atmospheric sky is not changed"));
    if (m_assetPickerRefresh) CollectAssetPickerCandidates();
    if (ui::BeginPropertyTable("assetPickerRows")) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ui::PropertyTextInput(ui::Tr("名前で絞る", "Filter by Name"), m_assetPickerFilter, sizeof(m_assetPickerFilter),
                              ui::Tr("部分一致。大文字と小文字は区別しません", "Partial match, case-insensitive"));
        if (ui::PropertyBool(ui::Tr("同じフォルダだけ", "Same Folder Only"), &m_assetPickerSameFolder, true,
                             ui::Tr("外すとルート全体から探します", "Uncheck to search the whole root")))
            m_assetPickerRefresh = true;
        ui::EndPropertyTable();
    }
    // 絞り込みは小文字にして部分一致。
    std::string filter = m_assetPickerFilter;
    std::transform(filter.begin(), filter.end(), filter.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    std::vector<const fs::path*> shown;
    for (const auto& path : m_assetPickerCandidates) {
        std::string name = ToUtf8Display(path.filename());
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
        if (filter.empty() || name.find(filter) != std::string::npos) shown.push_back(&path);
    }
    const float size = ui::Scaled(84);
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const int columns = 6;
    const float width = columns * (size + spacing) + ui::Scaled(16);
    bool chosen = false;
    if (ImGui::BeginChild("candidates", ImVec2(width, ui::Scaled(3.0f) * (size + ImGui::GetTextLineHeightWithSpacing() * 2.0f)), ImGuiChildFlags_Borders)) {
        if (shown.empty())
            ui::HintText("%s", m_assetPickerCandidates.empty() ? ui::Tr("同じ種類のアセットがありません", "No assets of the same kind")
                                                               : ui::Tr("一致するものがありません", "No matches"));
        int index = 0;
        for (const auto* pathPtr : shown) {
            const auto& path = *pathPtr;
            ImGui::PushID(ToUtf8Portable(path).c_str()); ImGui::BeginGroup();
            const ImTextureID handle = ImGui::IsRectVisible(ImVec2(size, size)) ? AssetThumbnailHandle(path) : ImTextureID{};
            const auto thumb = ui::ThumbnailButton("##candidate", handle, size, m_assetPickerSelection == path);
            if (!handle && m_assetThumbnails.Failed(path)) ui::MissingBadge(ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
            if (thumb.clicked) m_assetPickerSelection = path;
            if (thumb.doubleClicked) { m_assetPickerSelection = path; chosen = true; }
            if (thumb.hovered) ImGui::SetTooltip("%s", ToUtf8Display(path.lexically_relative(m_workspace.Root())).c_str());
            ui::GridCaption(ToUtf8Display(path.filename()).c_str(), size);
            ImGui::EndGroup(); ImGui::PopID();
            if (++index % columns && index < int(shown.size())) ImGui::SameLine();
        }
    }
    ImGui::EndChild();
    ImGui::TextDisabled(ui::Tr("%zu 件", "%zu items"), shown.size());
    ImGui::Separator();
    ImGui::BeginDisabled(m_assetPickerSelection.empty());
    if (ui::Button(ui::Tr("決定", "OK")) || chosen) {
        if (sceneSky) m_pendingAssetOpen = m_assetPickerSelection;  // 開く＝差し替え
        else m_assetReplacement = m_assetPickerSelection;
        m_assetPickerOpen = false; ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled(); ImGui::SameLine();
    if (ui::Button(ui::Tr("キャンセル", "Cancel")) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
        m_assetPickerOpen = false; ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Application::OpenAssetRename(const fs::path& path) {
    if (path.empty() || path.filename() == L"project.tgproj") return;
    std::error_code error;
    const auto name = fs::is_directory(path, error) ? path.filename() : path.stem();
    std::snprintf(m_assetRenameBuffer, sizeof(m_assetRenameBuffer), "%s", ToUtf8Portable(name).c_str());
    m_assetRenameTarget = path;
    m_assetRenameFocus = true;
    m_assetRenameInTree = false;
    m_assetRenameInHierarchy = false;
}

void Application::FinishAssetRename(bool commit) {
    const auto target = m_assetRenameTarget;
    m_assetRenameTarget.clear(); m_assetRenameFocus = false; m_assetRenameInTree = false;
    m_assetRenameInHierarchy = false;
    if (!commit || target.empty() || m_assetRenameBuffer[0] == '\0') return;
    std::error_code error;
    const auto extension = fs::is_directory(target, error) ? fs::path{} : target.extension();
    auto name = std::string(m_assetRenameBuffer) + ToUtf8Portable(extension);
    if (name == ToUtf8Portable(target.filename())) return;
    m_pendingAssetRename = target;
    m_pendingAssetRenameName = std::move(name);
}

// 名前欄からの改名。アセットブラウザの F2 と同じ経路（保留して ProcessAssetWork で処理）に乗せる。
void Application::RequestAssetRename(const fs::path& assetPath, const std::string& newStem) {
    if (assetPath.empty() || newStem.empty()) return;
    auto name = newStem + ToUtf8Portable(assetPath.extension());
    if (name == ToUtf8Portable(assetPath.filename())) return;
    m_pendingAssetRename = assetPath;
    m_pendingAssetRenameName = std::move(name);
}

void Application::SyncAssetNamesToFiles() {
    const auto sync = [](const fs::path& assetPath, std::string& name) {
        if (assetPath.empty()) return;
        auto stem = ToUtf8Display(assetPath.stem());
        if (name != stem) name = std::move(stem);
    };
    for (const auto& a : m_materialLibrary.Entries()) {
        auto* asset = m_materialLibrary.FindMutable(a.id);
        sync(asset->assetPath, asset->name);
    }
    for (const auto& a : m_skyLibrary.Entries()) {
        auto* sky = m_skyLibrary.FindMutable(a.id);
        sync(sky->assetPath, sky->name);
    }
    for (auto& a : m_models) sync(a.assetPath, a.name);
}

bool Application::IsAssetSelected(const fs::path& path) const {
    return std::find(m_selectedAssets.begin(), m_selectedAssets.end(), path) != m_selectedAssets.end();
}

void Application::SelectAsset(const fs::path& path, bool toggle, bool range) {
    const auto indexOf = [&](const fs::path& target) -> int {
        for (size_t i = 0; i < m_assetEntries.size(); ++i) if (m_assetEntries[i].path() == target) return int(i);
        return -1;
    };
    const int anchor = indexOf(m_assetSelectionAnchor), current = indexOf(path);
    if (range && anchor >= 0 && current >= 0) {
        if (!toggle) m_selectedAssets.clear();
        for (int i = std::min(anchor, current); i <= std::max(anchor, current); ++i)
            if (!IsAssetSelected(m_assetEntries[i].path())) m_selectedAssets.push_back(m_assetEntries[i].path());
        return;
    }
    if (toggle) {
        const auto found = std::find(m_selectedAssets.begin(), m_selectedAssets.end(), path);
        if (found != m_selectedAssets.end()) m_selectedAssets.erase(found);
        else m_selectedAssets.push_back(path);
    } else if (!IsAssetSelected(path)) {
        // 選択済みを普通にクリックしたときは残す（複数をそのままドラッグできるように）。
        m_selectedAssets.assign(1, path);
    }
    m_assetSelectionAnchor = path;
}

void Application::QueueAssetDelete() {
    m_assetDeleteQueue.clear();
    for (const auto& path : m_selectedAssets) {
        if (path.filename() != L"project.tgproj") m_assetDeleteQueue.push_back(path);
    }
    if (m_assetDeleteQueue.empty()) return;
    m_pendingAssetDeleteInspect = m_assetDeleteQueue.front();
    m_assetDeleteQueue.erase(m_assetDeleteQueue.begin());
}

void Application::RelinkAssetPaths(const fs::path& from, const fs::path& to) {
    const auto source = from.lexically_normal();
    const auto remap = [&](fs::path& path) {
        if (path.empty()) return;
        const auto relative = path.lexically_normal().lexically_relative(source);
        if (relative.empty() || *relative.begin() == L"..") return;
        path = relative == L"." ? to : to / relative;
    };
    for (const auto& a : m_textureLibrary.Entries()) remap(m_textureLibrary.FindMutable(a.id)->path);
    for (const auto& a : m_materialLibrary.Entries()) {
        auto* material = m_materialLibrary.FindMutable(a.id);
        remap(material->assetPath); remap(material->graphPath);
    }
    for (const auto& a : m_skyLibrary.Entries()) {
        auto* sky = m_skyLibrary.FindMutable(a.id);
        remap(sky->assetPath); remap(sky->sky.hdriPath);
    }
    for (auto& a : m_models) { remap(a.assetPath); remap(a.path); }
    const auto previousProject = m_projectPath;
    remap(m_projectPath);
    if (m_projectPath != previousProject) {
        m_recentProjects.Remove(m_workspace.Root(), previousProject);
        m_recentProjects.Add(m_workspace.Root(), m_projectPath);
        UpdateWindowTitle();
    } else {
        std::error_code error;
        if (!fs::is_directory(to, error)) m_recentProjects.Remove(m_workspace.Root(), from);
    }
    // フォルダごと動いたシーンは、履歴のパスも付け替える（後ろから入れ直して並びを保つ）。
    const auto recentScenes = m_recentProjects.Entries(m_workspace.Root());
    for (auto scene = recentScenes.rbegin(); scene != recentScenes.rend(); ++scene) {
        auto target = *scene;
        remap(target);
        if (target == *scene || target == m_projectPath) continue;
        m_recentProjects.Remove(m_workspace.Root(), *scene);
        m_recentProjects.Add(m_workspace.Root(), target);
    }
    std::map<fs::path, size_t> movedStates;
    for (const auto& [path, state] : m_savedAssetStates) { auto target = path; remap(target); movedStates[target] = state; }
    m_savedAssetStates = std::move(movedStates);
    for (auto& path : m_selectedAssets) remap(path);
    remap(m_assetSelectionAnchor);
    remap(m_assetDirectory);
    remap(m_componentPreviewPath);
    remap(m_materialGraphEditor.path);
    remap(m_vegetationGraphEditor.path);
    remap(m_buildingGraphEditor.path);
    remap(m_referenceCenter);
    // 境界マテリアルの控え（m_boundaries）も絶対パスを持つ。uid で引けるものはパスを付け替え、
    // パス文字列を鍵にしているものは動くと鍵が合わなくなるので捨てる（次に使うときに引き直す）。
    for (auto it = m_boundaries.begin(); it != m_boundaries.end();) {
        const auto previous = it->second.path;
        remap(it->second.path);
        if (it->second.uid.empty() && it->second.path != previous) it = m_boundaries.erase(it);
        else ++it;
    }
    m_referenceIndexDirty = true;
    m_assetThumbnails.Invalidate();
}

void Application::ResumeSceneSwitch() {
    m_sceneSwitchDialog = false;
    // 終了の確認だったなら、改めて閉じる。今度は確認を出さない。
    if (m_deferredExit) {
        m_deferredExit = false;
        m_allowClose = true;
        m_window.RequestClose();
        return;
    }
    m_pendingRoot = std::move(m_deferredRoot); m_deferredRoot.clear();
    m_pendingProjectOpen = std::move(m_deferredScene); m_deferredScene.clear();
    m_pendingProjectNew = m_deferredNew; m_deferredNew = false;
    m_allowSceneSwitch = true;
}
// 未保存の変更があるときだけ出す。切り替えと終了の両方で使う。
void Application::DrawSceneSwitchDialog() {
    const char* id = m_deferredExit ? "###ExitConfirm" : "###SceneSwitch";
    const char* title = m_deferredExit ? ui::Tr("終了の確認###ExitConfirm", "Confirm Exit###ExitConfirm")
                                       : ui::Tr("シーンの切り替え###SceneSwitch", "Switch Scene###SceneSwitch");
    if (m_sceneSwitchDialog && !ImGui::IsPopupOpen(id)) ImGui::OpenPopup(id);
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ui::HintText("%s", m_deferredExit ? ui::Tr("未保存の変更があります。保存してから終了しますか？",
                                               "There are unsaved changes. Save before exiting?")
                                      : ui::Tr("未保存の変更があります。保存してから切り替えますか？",
                                               "There are unsaved changes. Save before switching?"));
    if (ui::BeginPropertyTable("unsavedItems")) {
        ui::PropertyValue(ui::Tr("未保存", "Unsaved"), "%s", UnsavedItemNames().c_str());
        ui::EndPropertyTable();
    }
    const bool saveClicked = ImGui::Button(m_deferredExit ? ui::Tr("保存して終了", "Save and Exit") : ui::Tr("保存して切り替え", "Save and Switch"));
    if (saveClicked && (m_sceneDirty & ~kDirtyGraphEditors) == 0) {
        // 未保存なのがグラフエディタのグラフだけなら、シーンは書かない。
        if (SaveGraphEditors()) { ResumeSceneSwitch(); ImGui::CloseCurrentPopup(); }
    } else if (saveClicked) {
        RequestSaveProject(false);
        if (!m_pendingProjectSave.empty()) {
            m_saveThenSwitch = true;
            m_sceneSwitchDialog = false;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button(m_deferredExit ? ui::Tr("保存せず終了", "Exit Without Saving") : ui::Tr("保存せず切り替え", "Switch Without Saving"))) {
        ResumeSceneSwitch(); ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(ui::Tr("キャンセル", "Cancel"))) {
        m_sceneSwitchDialog = false; m_deferredRoot.clear(); m_deferredScene.clear(); m_deferredNew = false; m_pendingSceneCreate.clear();
        m_deferredExit = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}
void Application::RefreshAssetBrowser() {
    m_assetEntries.clear();
    // フォルダの作成・改名・移動・削除もここを通る。階層の子フォルダの控えも捨てる。
    m_assetFolderChildren.clear();
    std::error_code error;
    fs::directory_iterator it(m_assetDirectory, fs::directory_options::skip_permission_denied, error), end;
    for (; it != end && !error; it.increment(error)) {
        const auto& entry = *it;
        if (entry.is_symlink(error) || entry.path().filename().wstring().starts_with(L".")) continue;
        const auto ext = Extension(entry.path());
        if (!entry.is_directory(error) && !IsImage(ext) && ext != ".fbx" && ext != ".tgvegetation" && ext != ".tgbuilding" && ext != ".hdr" &&
            ext != ".tgmat" && ext != ".tglayer" && ext != ".tgsky" && ext != ".tgmodel" &&
            ext != ".tgterrain" && ext != ".tgcloud" && ext != ".tgatmosphere" && ext != ".tgboundary" && ext != ".tgscene" && ext != ".sgraph" && ext != ".tgproj" && ext != ".mmproj") continue;
        m_assetEntries.push_back(entry);
    }
    std::sort(m_assetEntries.begin(), m_assetEntries.end(), [](const auto& a, const auto& b) {
        std::error_code errorA, errorB;
        const bool directoryA = a.is_directory(errorA), directoryB = b.is_directory(errorB);
        if (directoryA != directoryB) return directoryA;
        return a.path().filename() < b.path().filename();
    });
    m_assetRefresh = false;
}

void Application::ProcessAssetSelections() {
    auto& request = m_assetSelections.request;
    if (request.path.empty() || request.ready) return;
    request.ready = true;
    if (!m_workspace.Contains(request.path)) return;
    const auto kind = io::KindOfAsset(request.path);
    if (kind == io::AssetKind::Image) {
        request.result = m_textureLibrary.Load(m_device, m_pipelineCache, request.path);
    } else if (kind == io::AssetKind::Material || kind == io::AssetKind::LayerMaterial) {
        io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
            m_skyLibrary, m_renderer, m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
        if (io::LoadSharedAsset(m_workspace, request.path, m_device, m_pipelineCache, refs)) {
            for (const auto& material : m_materialLibrary.Entries()) {
                std::error_code error;
                if (!material.assetPath.empty() && fs::equivalent(material.assetPath, request.path, error)) {
                    request.result = material.id; break;
                }
            }
        }
    }
    if (!request.result) TG_LOG_ERROR(ui::Tr("割り当てるアセットを読み込めません: %s", "Could not load the asset to assign: %s"), ToUtf8Display(request.path).c_str());
}

void Application::ProcessAssetWork() {
    io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
                         m_skyLibrary, m_renderer, m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
    if (m_pendingWorkEnvironmentSave && !ImGui::IsAnyItemActive()) {
        m_pendingWorkEnvironmentSave = false;
        if (!io::SaveWorkEnvironment(m_workspace, refs, false)) TG_LOG_ERROR(ui::Tr("作業用IBLの設定を保存できませんでした", "Could not save the work IBL settings"));
        m_pendingWorkSkySave = false;
    }
    if (m_pendingAtmosphereSave) {
        m_pendingAtmosphereSave = false;
        const auto directory = m_projectPath.empty() ? m_assetDirectory : m_projectPath.parent_path();
        if (!io::SaveAtmosphereAsset(m_workspace, refs, directory)) TG_LOG_ERROR(ui::Tr("大気散乱スカイを保存できませんでした", "Could not save the atmospheric sky"));
        else { m_assetRefresh = true; MarkDocumentChanged(); }
    }

    if (m_pendingAssetDelete) {
        m_pendingAssetDelete = false;
        const auto path = m_assetDeleteRelations.target;
        bool ready = !IsAssetLoaded(path);
        // 代わりを選んでいれば、先に参照元を書き換える。参照関係が変わるので確認データを取り直す。
        if (ready && !m_assetReplacement.empty()) {
            ready = io::ReplaceAssetReferences(m_workspace, m_assetDeleteRelations, m_assetReplacement);
            if (ready) m_assetDeleteRelations = io::InspectAssetRelations(m_workspace, path);
            m_assetReplacement.clear();
        }
        if (ready && io::RetireAsset(m_workspace, m_assetDeleteRelations)) {
            m_recentProjects.Remove(m_workspace.Root(), path);
            std::erase(m_selectedAssets, path);
            m_assetRefresh = true; m_assetThumbnails.Invalidate();
            if (!m_assetDeleteQueue.empty()) {
                m_pendingAssetDeleteInspect = m_assetDeleteQueue.front();
                m_assetDeleteQueue.erase(m_assetDeleteQueue.begin());
            }
        } else {
            TG_LOG_WARN(ui::Tr("削除できませんでした。対象と参照関係を再確認してください", "Could not delete. Check the targets and their references"));
            m_pendingAssetDeleteInspect = path;
        }
    }
    while (!m_pendingAssetDeleteInspect.empty()) {
        std::error_code error;
        const auto path = m_pendingAssetDeleteInspect;
        if (!fs::is_directory(path, error)) break;
        m_pendingAssetDeleteInspect.clear();
        if (!IsAssetLoaded(path) && io::RemoveEmptyAssetFolder(m_workspace, path)) {
            std::erase(m_selectedAssets, path);
            if (m_assetDirectory == path) m_assetDirectory = path.parent_path();
            m_assetRefresh = true;
        } else TG_LOG_WARN(ui::Tr("フォルダを削除できません。空で、使用中でないことを確認してください", "Could not delete the folder. Make sure it is empty and not in use"));
        if (!m_assetDeleteQueue.empty()) {
            m_pendingAssetDeleteInspect = m_assetDeleteQueue.front();
            m_assetDeleteQueue.erase(m_assetDeleteQueue.begin());
        }
    }
    // 参照ビューアの対応表。ワークスペース全体の文書を読むので、開いたときと「更新」のときだけ作り直す。
    if (m_showReferenceViewer && m_referenceIndexDirty) {
        m_referenceIndex = io::BuildAssetReferenceIndex(m_workspace);
        m_referenceIndexDirty = false;
        m_referenceLayoutDirty = true;
    }
    if (!m_pendingAssetDeleteInspect.empty()) {
        m_assetDeleteRelations = io::InspectAssetRelations(m_workspace, m_pendingAssetDeleteInspect);
        m_pendingAssetDeleteInspect.clear(); m_assetDeleteDialog = true;
        m_assetReplacement.clear();
    }
    if (!m_pendingAssetMoves.empty()) {
        const auto sources = std::move(m_pendingAssetMoves); m_pendingAssetMoves.clear();
        const auto directory = m_pendingAssetMoveTarget; m_pendingAssetMoveTarget.clear();
        size_t count = 0;
        for (const auto& source : sources) {
            std::error_code sourceError;
            const auto moved = fs::is_directory(source, sourceError) ? io::MoveAssetFolder(m_workspace, source, directory)
                                                                     : io::MoveAsset(m_workspace, source, directory);
            if (moved.empty() || moved == source) continue;
            // 読み込み済みのアセットは絶対パスを持つので、移動先へ付け替える。
            RelinkAssetPaths(source, moved);
            ++count;
        }
        if (count > 0)
            TG_LOG_INFO(ui::Tr("%zu 件を移動しました → %s", "Moved %zu items → %s"), count,
                        ToUtf8Display(directory.lexically_relative(m_workspace.Root())).c_str());
        m_assetRefresh = true;
    }
    if (!m_pendingAssetRename.empty()) {
        const auto source = m_pendingAssetRename; m_pendingAssetRename.clear();
        const auto renamed = io::RenameAsset(m_workspace, source, m_pendingAssetRenameName);
        if (!renamed.empty() && renamed != source) {
            RelinkAssetPaths(source, renamed);
            TG_LOG_INFO(ui::Tr("名前を変更しました: %s → %s", "Renamed: %s → %s"), ToUtf8Display(source.filename()).c_str(),
                        ToUtf8Display(renamed.filename()).c_str());
        }
        m_assetRefresh = true;
    }
    // 読み込み・保存・改名のどの経路を通っても、ファイルを持つアセットの名前はファイル名に揃える。
    SyncAssetNamesToFiles();
    // --projectには従来のシーンだけでなくルートと管理ファイルも渡せる。
    if (!m_pendingProjectOpen.empty()) {
        std::error_code error;
        nlohmann::json project;
        if (fs::is_directory(m_pendingProjectOpen, error)) {
            m_pendingRoot = m_pendingProjectOpen; m_pendingProjectOpen.clear();
        } else if (m_pendingProjectOpen.extension() == L".tgproj" &&
                   io::ProjectWorkspace::ReadJson(m_pendingProjectOpen, project) &&
                   io::ProjectWorkspace::String(project, "format") == "terrain-graph.workspace") {
            m_pendingRoot = m_pendingProjectOpen.parent_path(); m_pendingProjectOpen.clear();
        }
    }
    if (!m_pendingRoot.empty()) {
        const auto root = m_pendingRoot; m_pendingRoot.clear();
        io::ProjectWorkspace next;
        if (next.Open(root)) {
            // ルートの選択とシーンの選択を分ける。履歴から指定されたシーンだけ開く。
            if (!m_pendingProjectOpen.empty() && m_pendingProjectOpen.extension() == L".tgscene") {
                nlohmann::json validation;
                if (!next.ReadScene(m_pendingProjectOpen, validation)) {
                    TG_LOG_ERROR(ui::Tr("シーンを読み込めません。現在のプロジェクトを保持します", "Could not load the scene. Keeping the current project"));
                    m_pendingProjectOpen.clear();
                    return;
                }
            }
            m_workspace = std::move(next);
            io::MigrateSceneThumbnails(m_workspace);
            m_assetDirectory = m_workspace.Root();
            m_assetRefresh = true;
            if (!Headless()) m_recentProjects.AddRoot(m_workspace.Root());
            ResetProject(); m_projectPath.clear(); UpdateWindowTitle();
        } else {
            m_pendingProjectOpen.clear();
        }
    }

    if (m_pendingSkyKeepOnly) {
        m_pendingSkyKeepOnly = false;
        io::KeepOnlyActiveSky(m_device, m_skyLibrary);
    }
    if (m_pendingAssetsSave) {
        m_pendingAssetsSave = false;
        CommitMaterialEdit();
        // 新規作成だけを保存し、既存アセットの変更を巻き込まない。
        const fs::path newAssets;
        if (!io::SaveSharedAssets(m_workspace, refs, &newAssets)) TG_LOG_ERROR(ui::Tr("共有アセットを保存できませんでした", "Could not save the shared assets"));
        m_assetRefresh = true;
        m_assetThumbnails.Invalidate();
    }
    if (!m_pendingScatterModel.empty()) {
        const auto path = std::exchange(m_pendingScatterModel, {});
        auto* node = m_graph.FindMutableNode(m_pendingScatterNode);
        auto* scatter = node ? std::get_if<graph::ModelScatterSettings>(&node->settings) : nullptr;
        auto* place = node ? std::get_if<graph::ModelPlaceSettings>(&node->settings) : nullptr;
        if (place || (scatter && m_pendingScatterChoice < scatter->models.size())) {
            if (io::LoadSharedAsset(m_workspace, path, m_device, m_pipelineCache, refs)) {
                const auto model = std::find_if(m_models.begin(), m_models.end(), [&](const auto& asset) { return asset.assetPath == path; });
                if (model != m_models.end()) {
                    // 読み込みでノードの置き場が変わることは無いが、設定は引き直す。
                    if (place) place->model = model->id;
                    else scatter->models[m_pendingScatterChoice].model = model->id;
                    m_graph.MarkDirty(); MarkDocumentChanged(false);
                    m_assetRefresh = true;
                }
            } else TG_LOG_ERROR(ui::Tr("モデルを読み込めませんでした: %s", "Could not load the model: %s"), ToUtf8Display(path).c_str());
        }
    }
    // 別のシーンでコピーしたノードの貼り付け。参照の読み込みを伴うのでここで行う。
    if (m_pendingGraphPaste) {
        const ImVec2 center = *std::exchange(m_pendingGraphPaste, std::nullopt);
        PlaceGraphClipboard(center, m_graphClipboardIdentity != m_graph.Identity());
    }
    // 現在のシーンへの配置。差し替える部品が保存済みなら、一時プレビューを挟まずに差し替える
    // （元グラフを失わないので確認は要らない）。未保存の編集があれば従来のプレビューへ回す。
    if (!m_pendingComponentPlace.empty()) {
        const auto path = std::exchange(m_pendingComponentPlace, {});
        const auto ext = Extension(path);
        if (ext == ".tgatmosphere") m_pendingAssetOpen = path;  // 開く経路がそのまま差し替える
        else if (ext == ".tgterrain" || ext == ".tgcloud") {
            const int component = ext == ".tgcloud" ? 1 : 0;
            const char* name = component ? ui::Tr("雲グラフ", "cloud graph") : ui::Tr("地形グラフ", "terrain graph");
            // 一時プレビュー中でも、未保存の編集が無ければ黙って終えてから進む（警告は中で出す）。
            // シーンの部品が元へ戻るので、配置済みかどうかを見る前に済ませる。
            const bool canProceed = LeaveCleanComponentPreview();
            bool placed = false;
            if (m_sceneComponents.is_array()) for (const auto& entry : m_sceneComponents) {
                std::error_code error;
                if (fs::equivalent(path, m_workspace.Resolve(entry.value("asset", nlohmann::json::object())), error)) placed = true;
            }
            if (!canProceed) {}
            else if (!m_sceneComponents.is_array()) TG_LOG_WARN(ui::Tr("先にシーンを部品へ分離してください", "Split the scene into components first"));
            else if (placed) { m_editComponent = -1; OpenComponentEditor(component); ShowGraphEditor(); }
            else {
                RefreshSceneDirty();
                if (m_sceneDirty & (component ? kDirtyCloud : kDirtyTerrain)) {
                    TG_LOG_INFO(ui::Tr("%sに未保存の編集があるため、一時プレビューとして開きます", "The %s has unsaved edits. Opening it as a temporary preview"), name);
                    m_pendingAssetOpen = path;
                } else if (!io::LoadSharedAsset(m_workspace, path, m_device, m_pipelineCache, refs)) {
                    TG_LOG_ERROR(ui::Tr("%sを開けませんでした: %s", "Could not open the %s: %s"), name, ToUtf8Display(path).c_str());
                } else {
                    m_editComponent = -1; OpenComponentEditor(component); ShowGraphEditor();
                    m_compiledGraphRevision = 0; m_graphStack.MarkDirty();
                    for (auto& slot : m_cloudMasks) slot.graphRevision = 0;
                    // 別のグラフになるので履歴は捨てる。配置したグラフはファイルから読んだままなので
                    // 保存済み、シーン本体は参照が変わるので未保存になる。
                    m_undoHistory.Clear(); m_documentDirty = false; m_committed = CaptureDocument();
                    MarkSceneSaved(component ? kDirtyCloud : kDirtyTerrain);
                    m_assetRefresh = true;
                    TG_LOG_INFO(ui::Tr("%sを配置しました: %s", "Placed the %s: %s"), name, ToUtf8Display(path.filename()).c_str());
                }
            }
        }
    }
    if (!m_pendingAssetRevert.empty()) RevertAsset(std::exchange(m_pendingAssetRevert, {}));
    if (!m_pendingAssetOpen.empty()) {
        const auto path = m_pendingAssetOpen; m_pendingAssetOpen.clear();
        const auto ext = Extension(path);
        if (ext == ".tgterrain" || ext == ".tgcloud") {
            // いまプレビュー中のアセットなら、グラフエディタを前に出すだけ。別のアセットなら、
            // 未保存の編集が無いかぎりプレビューを終えて開き直す（開くたびに終了ボタンを押させない）。
            if (m_componentPreview >= 0) {
                std::error_code same;
                if (fs::equivalent(path, m_componentPreviewPath, same)) { ShowGraphEditor(); return; }
                if (!LeaveCleanComponentPreview()) return;
            }
            const int component = ext == ".tgcloud" ? 1 : 0;
            bool placed = false;
            if (m_sceneComponents.is_array()) for (const auto& entry : m_sceneComponents) {
                std::error_code error;
                if (fs::equivalent(path, m_workspace.Resolve(entry.value("asset", nlohmann::json::object())), error)) placed = true;
            }
            if (!placed) {
                if (!m_sceneComponents.is_array()) { TG_LOG_WARN(ui::Tr("先にシーンを部品へ分離してください", "Split the scene into components first")); return; }
                m_previewOriginalGraph = m_graph;
                m_previewOriginalComponents = m_sceneComponents;
                if (!io::LoadSharedAsset(m_workspace, path, m_device, m_pipelineCache, refs)) {
                    TG_LOG_ERROR(ui::Tr("グラフアセットを開けませんでした", "Could not open the graph asset")); return;
                }
                m_componentPreview = component; m_componentPreviewPath = path;
                m_previewSavedFingerprint = io::FingerprintScene(refs);
                RefreshSceneDirty();
                // シーンのアンドゥ履歴は控えておき、閉じたら戻す（開いている間の履歴は開いたグラフのもの）。
                m_previewOriginalUndo = std::move(m_undoHistory);
                m_undoHistory.Clear(); m_committed = CaptureDocument();
                if (m_editorPreview) { m_editorPreview->sources.clear(); m_editorPreview->graphRevision = 0; }
                m_editorCameraFramePending = component == 0;
            }
            m_editComponent = -1; OpenComponentEditor(component); ShowGraphEditor();
            // 単独で開いた地形はエディタの評価器だけが評価する。本体（シーン）は評価し直さない。
            if (!DetachedTerrain()) { m_compiledGraphRevision = 0; m_graphStack.MarkDirty(); }
            for (auto& slot : m_cloudMasks) slot.graphRevision = 0;
            return;
        }
        if (ext == ".tgatmosphere") {
            if (io::LoadSharedAsset(m_workspace, path, m_device, m_pipelineCache, refs)) {
                MarkSceneSaved(kDirtyAtmosphere);
                m_focusLighting = true; m_pendingWorkEnvironmentSave = true;
                MarkDocumentChanged();
            } else TG_LOG_ERROR(ui::Tr("大気散乱スカイを開けませんでした", "Could not open the atmospheric sky"));
            return;
        }
        if (ext == ".tgboundary") {
            OpenBoundaryPreview(path);
            return;
        }
        if (ext == ".sgraph") {
            OpenMaterialGraphEditor(path);
            return;
        }
        if (ext == ".tgvegetation") {
            OpenVegetationGraphEditor(path);
            return;
        }
        if (ext == ".tgbuilding") {
            OpenBuildingGraphEditor(path);
            return;
        }
        if (ext == ".tgmat" || ext == ".tglayer" || ext == ".tgsky" || ext == ".tgmodel") {
            nlohmann::json assetHeader;
            if (ext == ".tgmat" && io::ProjectWorkspace::ReadJson(path, assetHeader) &&
                io::ProjectWorkspace::String(assetHeader, "format") == "terrain-graph.material") {
                m_pendingMaterialImport = path;
                return;
            }
            if (io::LoadSharedAsset(m_workspace, path, m_device, m_pipelineCache, refs)) {
                if (ext == ".tgmat" || ext == ".tglayer") {
                    for (size_t i = 0; i < m_materialLibrary.Entries().size(); ++i)
                        if (m_materialLibrary.Entries()[i].assetPath == path) m_selectedMaterial = static_cast<int>(i);
                    m_showMaterialSphere = true;
                } else if (ext == ".tgsky") {
                    m_showSkyPreview = true; m_renderer.AtmosphericMode() = false; m_pendingWorkEnvironmentSave = true;
                }
                else {
                    for (const auto& a : m_models) if (a.assetPath == path) m_selectedModel = a.id;
                    m_modelLod = 0; m_showModelPreview = true;
                }
                if (ext != ".tgsky") MarkDocumentChanged();
            } else TG_LOG_ERROR(ui::Tr("アセットを開けません: %s", "Could not open the asset: %s"), ToUtf8Display(path).c_str());
        } else if (IsImage(ext)) {
            const auto id = m_textureLibrary.Load(m_device, m_pipelineCache, path);
            if (id) {
                for (size_t i = 0; i < m_textureLibrary.Entries().size(); ++i)
                    if (m_textureLibrary.Entries()[i].id == id) m_selectedTexture = static_cast<int>(i);
                m_showTexturePreview = true;
            }
        } else HandleDroppedFiles({path});
        m_assetRefresh = true;
    }
    if (!m_pendingAssetReveal.empty()) {
        const auto request = std::exchange(m_pendingAssetReveal, {});
        std::error_code error;
        const auto path = fs::weakly_canonical(request, error);
        if (!error && m_workspace.Contains(path) && fs::is_regular_file(path, error)) {
            m_assetDirectory = path.parent_path();
            RefreshAssetBrowser();
            const auto found = std::find_if(m_assetEntries.begin(), m_assetEntries.end(), [&](const auto& entry) {
                return fs::equivalent(entry.path(), path, error);
            });
            if (found != m_assetEntries.end()) {
                m_assetRevealTarget = found->path();
                m_selectedAssets.clear();
                SelectAsset(m_assetRevealTarget, false, false);
                m_settings.Display().showAssetBand = true;
            } else TG_LOG_WARN(ui::Tr("アセットブラウザで表示できないファイルです: %s", "This file cannot be shown in the asset browser: %s"), ToUtf8Display(path).c_str());
        } else TG_LOG_WARN(ui::Tr("参照元が見つからないか、現在のルート外にあります: %s", "The source was not found or is outside the current root: %s"), ToUtf8Display(request).c_str());
    }

    if (m_assetRefresh) RefreshAssetBrowser();
    SyncLoadedMaterialThumbnails();
    m_assetThumbnails.Process(m_device, m_pipelineCache, m_workspace, m_assetDirectory, m_renderer);
}

// 読み込み済みのマテリアルは、ライブラリが描いたサムネイルを既に持っている。保存などでアセットが
// 変わったら、それを保存済みのサムネイルとして書いておく（追加の読み込みなしで最新に保つ）。
// こうしておかないと、保存のたびに保存済みのサムネイルが古くなり、次にシーンの外から見たとき
// （別のシーンを開いているとき）に古い絵のままになる。1 フレームに 1 つずつ書く。
void Application::SyncLoadedMaterialThumbnails() {
    if (m_assetThumbnails.Invalidated()) {
        m_materialThumbnailSync.clear();
        for (const compositor::MaterialAsset& asset : m_materialLibrary.Entries()) {
            if (!asset.assetPath.empty()) m_materialThumbnailSync.push_back(asset.id);
        }
    }
    if (m_materialThumbnailSync.empty()) return;
    const compositor::MaterialAssetId id = m_materialThumbnailSync.back();
    compositor::MaterialAsset* asset = m_materialLibrary.FindMutable(id);
    // 描き直しが済んでいないものは次のフレームへ回す（列には残す）。
    if (asset != nullptr && asset->thumbnail.IsValid() && asset->thumbnailDirty) return;
    m_materialThumbnailSync.pop_back();
    // 未保存の変更があるものは書かない（絵がファイルの中身と合わない）。
    if (asset == nullptr || !asset->thumbnail.IsValid() || IsAssetDirty(asset->assetPath)) return;
    const io::ThumbnailRecord record = io::AssetThumbnailRecord(m_workspace, asset->assetPath);
    if (record.image.empty() || io::ThumbnailIsCurrent(record)) return;
    std::error_code error;
    fs::create_directories(record.image.parent_path(), error);
    if (!error && rhi::SaveTextureToPng(m_device, asset->thumbnail, record.image, 128)) io::CommitThumbnail(record);
}

const std::vector<fs::path>& Application::DropdownFiles(const wchar_t* extension) {
    // 開いているプルダウンは同時に 1 つなので、一覧は 1 つだけ持つ。
    if (!ImGui::IsWindowAppearing()) return m_dropdownFiles;
    m_dropdownFiles.clear();
    std::error_code error;
    fs::recursive_directory_iterator it(m_workspace.Root(), fs::directory_options::skip_permission_denied, error), end;
    for (; it != end && !error; it.increment(error)) {
        if (it->is_symlink(error)) { it.disable_recursion_pending(); continue; }
        if (it->is_directory(error)) {
            if (it->path().filename().wstring().starts_with(L".")) it.disable_recursion_pending();
            continue;
        }
        if (_wcsicmp(it->path().extension().c_str(), extension) == 0) m_dropdownFiles.push_back(it->path());
    }
    std::sort(m_dropdownFiles.begin(), m_dropdownFiles.end());
    return m_dropdownFiles;
}

void Application::AssetFolderDropTarget(const fs::path& directory) {
    if (!ImGui::BeginDragDropTarget()) return;
    // 読み込み済みのテクスチャ / マテリアルは ID で運ばれてくるので、パスへ引き直す。
    // 複数選択のパスは改行区切りで運ばれてくる。
    std::vector<fs::path> sources;
    if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(kAssetPathDragDropType);
        payload != nullptr && payload->DataSize > 0) {
        const std::string text(static_cast<const char*>(payload->Data), static_cast<size_t>(payload->DataSize));
        for (size_t begin = 0; begin < text.size();) {
            const size_t end = std::min(text.find('\n', begin), text.size());
            if (end > begin) sources.push_back(FromUtf8(text.substr(begin, end - begin)));
            begin = end + 1;
        }
    } else if (const ImGuiPayload* texture = ImGui::AcceptDragDropPayload(kTextureDragDropType);
               texture != nullptr && texture->DataSize == sizeof(compositor::TextureId)) {
        if (const auto* entry = m_textureLibrary.Find(*static_cast<const compositor::TextureId*>(texture->Data)))
            sources.push_back(entry->path);
    } else if (const ImGuiPayload* material = ImGui::AcceptDragDropPayload(kMaterialDragDropType);
               material != nullptr && material->DataSize == sizeof(compositor::MaterialAssetId)) {
        if (const auto* asset = m_materialLibrary.Find(*static_cast<const compositor::MaterialAssetId*>(material->Data)))
            sources.push_back(asset->assetPath);
    }
    std::error_code error;
    for (const auto& source : sources) {
        // フォルダを自分自身やその中へ落としたときは何もしない。
        const auto inside = directory.lexically_normal().lexically_relative(source.lexically_normal());
        if (!inside.empty() && *inside.begin() != L"..") continue;
        if (!source.empty() && m_workspace.Contains(source) &&
            !fs::equivalent(source.parent_path(), directory, error)) {
            m_pendingAssetMoves.push_back(source); m_pendingAssetMoveTarget = directory;
        }
    }
    ImGui::EndDragDropTarget();
}

void Application::DrawAssetBrowser() {
    if (!m_assetRevealTarget.empty()) { ImGui::SetNextWindowCollapsed(false); ImGui::SetNextWindowFocus(); }
    if (!ImGui::Begin(ui::Tr("アセット###Assets", "Assets###Assets"))) { ImGui::End(); return; }
    if (ImGui::Button(ui::Tr("ルートを開く…", "Open Root…"))) RequestOpenProject();
    ImGui::SameLine();
    if (ImGui::Button(ui::Tr("更新", "Refresh"))) { m_assetRefresh = true; m_workspace.Scan(); m_assetThumbnails.Invalidate(); }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", ToUtf8Display(m_assetDirectory).c_str());

    const auto available = ImGui::GetContentRegionAvail();
    const float margin = ui::Scaled(ui::kSplitterMargin);
    const float usable = std::max(2.0f, available.x - margin * 2.0f - ui::Scaled(ui::kSplitterGrabWidth));
    const float minimum = std::min(ui::Scaled(120.0f), usable * 0.5f);
    float folderWidth = std::clamp(ui::Scaled(m_settings.Ui().assetFolderWidth), minimum, usable - minimum);
    if (ImGui::BeginChild("folders", ImVec2(folderWidth, 0), ImGuiChildFlags_Borders)) {
        // 子フォルダの控えは 1 秒ごとに捨てる（エクスプローラなど、アプリの外で足したフォルダを拾うため）。
        constexpr double kFolderRescanSeconds = 1.0;
        if (ImGui::GetTime() - m_assetFolderChildrenTime > kFolderRescanSeconds) {
            m_assetFolderChildren.clear();
            m_assetFolderChildrenTime = ImGui::GetTime();
        }
        const auto tree = [&](auto&& self, const fs::path& directory, int depth) -> void {
            if (depth > 32) return;
            const auto label = ToUtf8Display(directory.filename());
            const bool root = directory == m_workspace.Root();
            // 改名中の行は名前の代わりに入力欄を並べる。行いっぱいに広げると入力欄と重なるので広げない。
            const bool renaming = m_assetRenameInTree && directory == m_assetRenameTarget;
            ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow;
            if (!renaming) flags |= ImGuiTreeNodeFlags_SpanAvailWidth;
            if (root) flags |= ImGuiTreeNodeFlags_DefaultOpen;
            if (directory == m_assetDirectory) flags |= ImGuiTreeNodeFlags_Selected;
            ImGui::PushID(ToUtf8Portable(directory).c_str());
            if (!m_assetRevealTarget.empty()) {
                const auto relative = m_assetDirectory.lexically_relative(directory);
                if (!relative.empty() && *relative.begin() != L"..") ImGui::SetNextItemOpen(true);
            }
            const bool open = ImGui::TreeNodeEx(renaming ? "##folder" : label.c_str(), flags);
            if (!m_assetRevealTarget.empty() && directory == m_assetDirectory) ImGui::SetScrollHereY(0.5f);
            if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen()) {
                m_assetDirectory = directory; m_assetRefresh = true;
            }
            // フォルダも掴んで別のフォルダへ移せる（ルートと改名中の行は除く）。
            if (!root && !renaming && ImGui::BeginDragDropSource()) {
                const auto utf8 = ToUtf8Portable(directory);
                ImGui::SetDragDropPayload(kAssetPathDragDropType, utf8.data(), utf8.size());
                ImGui::TextUnformatted(label.c_str());
                ImGui::EndDragDropSource();
            }
            AssetFolderDropTarget(directory);
            // 一覧のフォルダと同じ右クリックメニュー。ルートは改名・削除できない。
            if (ImGui::BeginPopupContextItem("folderMenu")) {
                if (ImGui::MenuItem(ui::Tr("開く", "Open"))) { m_assetDirectory = directory; m_assetRefresh = true; }
                if (ImGui::MenuItem(ui::Tr("エクスプローラで表示", "Show in Explorer"))) RevealFileInExplorer(directory);
                if (!root) {
                    if (ImGui::MenuItem(ui::Tr("名前を変更…", "Rename…"))) { OpenAssetRename(directory); m_assetRenameInTree = true; }
                    std::error_code folderError;
                    const bool empty = fs::is_empty(directory, folderError) && !folderError;
                    if (ImGui::MenuItem(ui::Tr("空のフォルダを削除", "Delete Empty Folder"), nullptr, false, empty && !IsAssetLoaded(directory))) {
                        m_selectedAssets.assign(1, directory); QueueAssetDelete();
                    }
                    if (!empty && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("%s", ui::Tr("ファイルやサブフォルダがあるため削除できません",
                                                       "Cannot delete: contains files or subfolders"));
                }
                ImGui::EndPopup();
            }
            if (renaming) {
                ImGui::SameLine();
                const float width = std::max(ui::Scaled(60.0f), ImGui::GetContentRegionAvail().x);
                const auto edit = ui::InlineNameInput("##rename", m_assetRenameBuffer, sizeof(m_assetRenameBuffer), width, &m_assetRenameFocus);
                if (edit != ui::CaptionEdit::Editing) FinishAssetRename(edit == ui::CaptionEdit::Commit);
            }
            if (open) {
                // 子フォルダは控えから引く（毎フレーム走査しない）。無ければ今だけ走査して控える。
                auto cached = m_assetFolderChildren.find(directory);
                if (cached == m_assetFolderChildren.end()) {
                    std::vector<fs::path> children;
                    std::error_code error;
                    fs::directory_iterator it(directory, fs::directory_options::skip_permission_denied, error), end;
                    for (; it != end && !error; it.increment(error))
                        if (it->is_directory(error) && !it->is_symlink(error) &&
                            !it->path().filename().wstring().starts_with(L".")) children.push_back(it->path());
                    cached = m_assetFolderChildren.emplace(directory, std::move(children)).first;
                }
                // 子の行を描く間に表へ項目が足されても、要素（vector）の場所は動かない。表を捨てるのは
                // 木を描く前と RefreshAssetBrowser（フレームの外）だけ。
                const std::vector<fs::path>& children = cached->second;
                for (const fs::path& child : children) self(self, child, depth + 1);
                ImGui::TreePop();
            }
            ImGui::PopID();
        };
        tree(tree, m_workspace.Root(), 0);
    }
    ImGui::EndChild(); ImGui::SameLine(0.0f, margin);
    const float previousWidth = folderWidth;
    const bool released = ui::VerticalSplitter("assetFolderSplitter", &folderWidth, minimum, usable - minimum, available.y);
    if (folderWidth != previousWidth) m_settings.Ui().assetFolderWidth = folderWidth / ui::Scaled(1.0f);
    if (released) m_settings.Save();
    ImGui::SameLine(0.0f, margin);
    if (ImGui::BeginChild("contents", ImVec2(0, 0), ImGuiChildFlags_Borders)) {
        if (m_assetDirectory != m_workspace.Root() && ImGui::Button(ui::Tr("上のフォルダ", "Up"))) {
            m_assetDirectory = m_assetDirectory.parent_path(); m_assetRefresh = true;
        }
        if (m_assetEntries.empty())
            ui::HintText("%s", ui::Tr("右クリックでアセットを作成、またはファイルを読み込みます",
                                      "Right-click to create an asset or import files"));
        // 一覧にフォーカスがあるときのキー操作。テキスト入力中やダイアログ表示中は効かせない。
        if ((ImGui::IsWindowFocused() || ImGui::IsWindowHovered()) && !ImGui::GetIO().WantTextInput &&
            !m_assetDeleteDialog && m_assetRenameTarget.empty() && !m_selectedAssets.empty()) {
            if (ImGui::IsKeyPressed(ImGuiKey_Delete, false)) QueueAssetDelete();
            else if (ImGui::IsKeyPressed(ImGuiKey_F2, false)) OpenAssetRename(m_selectedAssets.front());
        }
        // 一覧で改名中に別のフォルダへ移ったら、入力欄が描かれなくなるので取り消す。
        if (!m_assetRenameTarget.empty() && !m_assetRenameInTree && !m_assetRenameInHierarchy &&
            m_assetRenameTarget.parent_path() != m_assetDirectory)
            FinishAssetRename(false);
        // 別のアプリへ切り替えたら、入力中の名前で確定して抜ける（エクスプローラと同じ）。
        if (!m_assetRenameTarget.empty() && ImGui::GetIO().AppFocusLost) FinishAssetRename(true);
        // 名前の再クリックによる改名待ち。ダブルクリックの猶予が過ぎたら改名に入る。
        // 別のクリック・ドラッグ・選択の変化・フォルダの移動があれば取りやめる。
        if (!m_assetRenameArmed.empty()) {
            const auto& io = ImGui::GetIO();
            const bool stillValid = m_assetRenameTarget.empty() && !io.AppFocusLost && m_selectedAssets.size() == 1 &&
                                    m_selectedAssets.front() == m_assetRenameArmed &&
                                    m_assetRenameArmed.parent_path() == m_assetDirectory &&
                                    ImGui::GetDragDropPayload() == nullptr &&
                                    !ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
                                    !ImGui::IsMouseClicked(ImGuiMouseButton_Right);
            if (!stillValid) m_assetRenameArmed.clear();
            else if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
                     ImGui::GetTime() - m_assetRenameArmedTime > io.MouseDoubleClickTime) {
                const auto target = m_assetRenameArmed; m_assetRenameArmed.clear();
                OpenAssetRename(target);
            }
        }
        const float size = ui::Scaled(84);
        const int columns = std::max(1, int(ImGui::GetContentRegionAvail().x / (size + ImGui::GetStyle().ItemSpacing.x)));
        // 読み込み済みのものはパスで引く。項目ごとにライブラリを総なめすると
        // （項目数 × 登録数）のパス比較が毎フレーム走るので、先に表を作る。
        struct LoadedAsset {
            ImTextureID handle{};
            compositor::TextureId texture = 0;
            compositor::MaterialAssetId material = 0;
        };
        std::unordered_map<std::wstring, LoadedAsset> loaded;
        const auto key = [](const fs::path& path) { return path.lexically_normal().wstring(); };
        for (const auto& a : m_textureLibrary.Entries())
            loaded[key(a.path)] = {static_cast<ImTextureID>(a.PreviewHandle().ptr), a.id, 0};
        for (const auto& a : m_materialLibrary.Entries())
            loaded[key(a.assetPath)] = {static_cast<ImTextureID>(a.thumbnail.srv.gpu.ptr), 0, a.id};
        for (const auto& a : m_skyLibrary.Entries())
            loaded[key(a.assetPath)] = {static_cast<ImTextureID>(a.thumbnail.srv.gpu.ptr), 0, 0};
        for (const auto& a : m_models) {
            const auto found = m_modelPreviews.find(a.id);
            const ImTextureID handle = found != m_modelPreviews.end() && found->second->HasThumbnail()
                                           ? static_cast<ImTextureID>(found->second->ThumbnailHandle().ptr) : ImTextureID{};
            if (!a.assetPath.empty()) loaded[key(a.assetPath)] = {handle, 0, 0};
            if (!a.path.empty()) loaded[key(a.path)] = {handle, 0, 0};
        }
        int index = 0;
        for (const auto& entry : m_assetEntries) {
            const auto path = entry.path();
            const auto ext = Extension(path);
            std::error_code error;
            const bool folder = entry.is_directory(error);
            compositor::TextureId textureId = 0;
            compositor::MaterialAssetId materialId = 0;
            ImTextureID handle{};
            bool isLoaded = false;
            if (const auto found = loaded.find(key(path)); found != loaded.end()) {
                handle = found->second.handle; textureId = found->second.texture; materialId = found->second.material;
                isLoaded = true;
            }
            // 画面外の分は要求しない（生成は 1 フレームに 1 枚なので、見えているものを優先する）。
            if (!isLoaded && !folder && ImGui::IsRectVisible(ImVec2(size, size)))
                handle = static_cast<ImTextureID>(m_assetThumbnails.Request(path).ptr);
            ImGui::PushID(ToUtf8Portable(path).c_str()); ImGui::BeginGroup();
            // 名前の行もクリック・ドラッグ・右クリックの対象にする。改名中は入力欄が重なるので広げない。
            const bool renaming = path == m_assetRenameTarget && !m_assetRenameInTree && !m_assetRenameInHierarchy;
            const auto thumb = ui::ThumbnailButton("##asset", handle, size, IsAssetSelected(path), renaming ? 0 : 2);
            // 絵とアイコンは正方形の中に描く（当たり判定の矩形は名前の行まで伸びている）。
            const ImVec2 tileMin = ImGui::GetItemRectMin(), tileMax(tileMin.x + size, tileMin.y + size);
            if (folder) {
                DrawFolderIcon(tileMin, tileMax);
            } else if (!handle && (ext == ".tgatmosphere" || ext == ".tgterrain" || ext == ".tgcloud")) {
                const auto icon = ext == ".tgatmosphere" ? ui::AssetIcon::Atmosphere :
                                  ext == ".tgterrain" ? ui::AssetIcon::Terrain : ui::AssetIcon::Cloud;
                ui::DrawAssetIcon(icon, tileMin, tileMax);
            } else if (!handle) {
                const char* type = ext == ".tgterrain" ? ui::Tr("地形グラフ", "Terrain Graph") : ext == ".tgatmosphere" ? ui::Tr("大気散乱", "Atmosphere") : ext == ".tgcloud" ? ui::Tr("雲グラフ", "Cloud Graph") : ext == ".tgscene" ? ui::Tr("シーン", "Scene") : ext == ".tglayer" ? ui::Tr("レイヤーマテリアル", "Layered Material") : ext == ".tgmat" ? ui::Tr("マテリアル", "Material") : ext == ".tgboundary" ? ui::Tr("境界マテリアル", "Boundary Material") : ext == ".sgraph" ? ui::Tr("マテリアルグラフ", "Material Graph") : ext == ".tgvegetation" ? ui::Tr("植生グラフ", "Vegetation Graph") : ext == ".tgbuilding" ? ui::Tr("建物グラフ", "Building Graph") :
                    ext == ".tgsky" ? ui::Tr("作業用IBL", "Work IBL") : ext == ".tgmodel" || ext == ".fbx" ? ui::Tr("モデル", "Model") : IsImage(ext) ? ui::Tr("画像", "Image") : ui::Tr("ファイル", "File");
                const auto min = tileMin, max = tileMax;
                const auto text = ImGui::CalcTextSize(type);
                ImGui::GetWindowDrawList()->AddText(ImVec2((min.x + max.x - text.x) * 0.5f, (min.y + max.y - text.y) * 0.5f),
                                                    ImGui::GetColorU32(ImGuiCol_TextDisabled), type);
            }
            if (!handle && m_assetThumbnails.Failed(path))
                ui::MissingBadge(tileMin, tileMax);
            if (IsAssetDirty(path)) {
                const float radius = ui::Scaled(5);
                const ImVec2 center(tileMax.x - radius * 1.8f, tileMax.y - radius * 1.8f);
                ImGui::GetWindowDrawList()->AddCircleFilled(center, radius + ui::Scaled(2), ImGui::GetColorU32(ImGuiCol_WindowBg));
                ImGui::GetWindowDrawList()->AddCircleFilled(center, radius, ImGui::GetColorU32(ImGuiCol_CheckMark));
            }
            if (thumb.clicked) {
                const auto& io = ImGui::GetIO();
                // 1 つだけ選ばれている項目の名前をクリックし直したら改名待ちにする。
                // 絵の部分のクリックや、選んでいなかった項目へのクリックは選ぶだけ。
                const bool onCaption = io.MouseClickedPos[ImGuiMouseButton_Left].y > tileMax.y;
                const bool wasOnlySelected = m_selectedAssets.size() == 1 && m_selectedAssets.front() == path;
                if (onCaption && wasOnlySelected && !thumb.doubleClicked && !io.KeyCtrl && !io.KeyShift &&
                    m_assetRenameTarget.empty() && path.filename() != L"project.tgproj") {
                    m_assetRenameArmed = path; m_assetRenameArmedTime = ImGui::GetTime();
                }
                SelectAsset(path, io.KeyCtrl, io.KeyShift);
                // 古いサムネイルは、クリックしたものだけ作り直す（フォルダを開いただけでは作らない）。
                m_assetThumbnails.Refresh(path);
            }
            // どの種類もダブルクリックで開く（モデルも同じ。シングルクリックは選ぶだけ）。
            if (thumb.doubleClicked) {
                m_assetRenameArmed.clear();
                if (folder) { m_assetDirectory = path; m_assetRefresh = true; }
                else m_pendingAssetOpen = path;
            }
            // ImGui のペイロードは 1 つしか持てない。ノードやマップ欄へ割り当てられるものは
            // 従来どおり ID を積み、それ以外のファイルとフォルダはパスを積んでフォルダへ移せるようにする。
            const bool movable = path.filename() != L"project.tgproj";
            // 複数選んでいるうちの 1 つを掴んだら、選択全部をパスの一覧で運ぶ。
            std::vector<fs::path> dragged;
            if (movable && IsAssetSelected(path) && m_selectedAssets.size() > 1)
                for (const auto& selected : m_selectedAssets)
                    if (selected.filename() != L"project.tgproj") dragged.push_back(selected);
            if ((textureId || materialId || movable) && ImGui::BeginDragDropSource()) {
                if (dragged.size() > 1) {
                    std::string utf8;
                    for (const auto& selected : dragged) utf8 += ToUtf8Portable(selected) + "\n";
                    ImGui::SetDragDropPayload(kAssetPathDragDropType, utf8.data(), utf8.size());
                    ImGui::Text(ui::Tr("%zu 件", "%zu items"), dragged.size());
                } else {
                    if (materialId) ImGui::SetDragDropPayload(kMaterialDragDropType, &materialId, sizeof(materialId));
                    else if (textureId) ImGui::SetDragDropPayload(kTextureDragDropType, &textureId, sizeof(textureId));
                    else {
                        const auto utf8 = ToUtf8Portable(path);
                        ImGui::SetDragDropPayload(kAssetPathDragDropType, utf8.data(), utf8.size());
                    }
                    ImGui::TextUnformatted(ToUtf8Display(path.filename()).c_str());
                }
                ImGui::EndDragDropSource();
            }
            if (folder) AssetFolderDropTarget(path);
            // ドラッグ中は移動先を示すツールチップの邪魔になるので出さない。
            if (thumb.hovered && ImGui::GetDragDropPayload() == nullptr)
                ImGui::SetTooltip(ui::Tr("%s\n%s\nダブルクリックで開く\n選択中の名前をクリックで名前を変更\nCtrl / Shift + クリックで複数選択%s",
                                         "%s\n%s\nDouble-click to open\nClick the selected name to rename\nCtrl / Shift + click to select multiple%s"),
                                  ToUtf8Display(path).c_str(),
                                  IsAssetDirty(path) ? ui::Tr("未保存の変更あり（選択して Ctrl+S で保存）", "Unsaved changes (select and press Ctrl+S to save)")
                                                     : ui::Tr("選択して Ctrl+S で保存", "Select and press Ctrl+S to save"),
                                  m_assetThumbnails.Stale(path) ? ui::Tr("\nサムネイルは前に作ったもの（中身が変わっている。クリックで作り直す）",
                                                                         "\nThumbnail is out of date (contents changed; click to rebuild)") : "");
            if (ImGui::BeginPopupContextItem("assetMenu")) {
                if (!IsAssetSelected(path)) SelectAsset(path, false, false);
                if (ImGui::MenuItem(ui::Tr("開く", "Open"))) {
                    if (folder) { m_assetDirectory = path; m_assetRefresh = true; }
                    else m_pendingAssetOpen = path;
                }
                if (!folder && ImGui::MenuItem(ui::Tr("保存", "Save"), "Ctrl+S", false, IsAssetDirty(path))) RequestSaveSelection();
                // 未保存の編集を捨ててファイルの内容へ戻す。捨てるものがあるので確認を挟む。
                if (!folder && ImGui::MenuItem(ui::Tr("変更前に戻す", "Revert Changes"), nullptr, false, IsAssetDirty(path))) {
                    m_assetRevertTarget = path; m_assetRevertDialog = true;
                }
                if ((ext == ".tgterrain" || ext == ".tgcloud" || ext == ".tgatmosphere") &&
                    ImGui::MenuItem(ext == ".tgatmosphere" ? ui::Tr("シーンの空に設定", "Set as Scene Sky")
                                                           : ui::Tr("シーンに配置（入れ替え）", "Place in Scene (Replace)")))
                    m_pendingComponentPlace = path;
                // 複製は同じフォルダに「名前 コピー」で作る。ID は新しく振り直し、元のアセットは触らない。
                if ((ext == ".tgterrain" || ext == ".tgcloud" || ext == ".tgatmosphere" || ext == ".tgmat" || ext == ".tglayer") && ImGui::MenuItem(ui::Tr("複製", "Duplicate"))) {
                    nlohmann::json body;
                    const char* kind = ext == ".tgatmosphere" ? "atmosphere-sky" : ext == ".tgcloud" ? "cloud-graph" :
                                       ext == ".tglayer" ? "layer-material-asset" : ext == ".tgmat" ? "material-asset" : "terrain-graph";
                    if (m_workspace.ReadAsset(path, kind, body)) {
                        body.erase("uid");
                        auto name = io::ProjectWorkspace::String(body, "name");
                        if (name.empty()) name = ToUtf8Display(path.stem());
                        name += ui::Tr(" コピー", " Copy");
                        body["name"] = name;
                        auto copy = m_workspace.UniquePath(path.parent_path(), name, ext.c_str());
                        if (!copy.empty() && m_workspace.SaveAsset(copy, kind, body)) {
                            m_assetRefresh = true;
                            TG_LOG_INFO(ui::Tr("アセットを複製しました: %s", "Duplicated the asset: %s"), ToUtf8Display(copy.filename()).c_str());
                        } else TG_LOG_ERROR(ui::Tr("アセットを複製できませんでした", "Could not duplicate the asset"));
                    } else TG_LOG_ERROR(ui::Tr("複製できない形式です: %s", "This format cannot be duplicated: %s"), ToUtf8Display(path.filename()).c_str());
                }
                // シーンは部品（地形・雲・空）ごと、新しい名前のフォルダへ複製する。
                if (ext == ".tgscene" && ImGui::MenuItem(ui::Tr("シーンを複製…", "Duplicate Scene…"))) {
                    m_sceneDuplicateSource = path;
                    const std::string initial = ToUtf8Display(path.stem()) + "_copy";
                    std::snprintf(m_sceneDuplicateName, sizeof(m_sceneDuplicateName), "%s", initial.c_str());
                    m_sceneDuplicateError.clear();
                    m_sceneDuplicateDialog = true;
                }
                if (ImGui::MenuItem(ui::Tr("エクスプローラで表示", "Show in Explorer"))) RevealFileInExplorer(path);
                if (!folder && path.filename() != L"project.tgproj" && ImGui::MenuItem(ui::Tr("関連を表示…", "Show References…")))
                    OpenReferenceViewer(path);
                if (path.filename() != L"project.tgproj" && ImGui::MenuItem(ui::Tr("名前を変更…", "Rename…"), "F2")) OpenAssetRename(path);
                if (folder) {
                    std::error_code folderError;
                    const bool empty = fs::is_empty(path, folderError) && !folderError;
                    if (ImGui::MenuItem(ui::Tr("空のフォルダを削除", "Delete Empty Folder"), "Del", false, empty && !IsAssetLoaded(path))) QueueAssetDelete();
                    if (!empty && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                        ImGui::SetTooltip("%s", ui::Tr("ファイルやサブフォルダがあるため削除できません",
                                                       "Cannot delete: contains files or subfolders"));
                } else if (path.filename() != L"project.tgproj" && ImGui::MenuItem(ui::Tr("削除…", "Delete…"), "Del")) QueueAssetDelete();
                ImGui::EndPopup();
            }
            if (renaming) {
                const auto edit = ui::GridCaptionInput("##rename", m_assetRenameBuffer, sizeof(m_assetRenameBuffer), size, &m_assetRenameFocus);
                if (edit != ui::CaptionEdit::Editing) FinishAssetRename(edit == ui::CaptionEdit::Commit);
            } else {
                ui::GridCaption(ToUtf8Display(path.filename()).c_str(), size);
            }
            ImGui::EndGroup(); ImGui::PopID();
            if (path == m_assetRevealTarget) {
                const bool visible = ImGui::IsItemVisible();
                ImGui::SetScrollHereY(0.5f);
                if (visible) m_assetRevealTarget.clear();
            }
            if (++index % columns && index < int(m_assetEntries.size())) ImGui::SameLine();
        }
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
            !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemActive()) {
            m_selectedAssets.clear(); m_assetSelectionAnchor.clear();
        }
        if (ImGui::BeginPopupContextWindow("createAsset", ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems)) {
            if (ImGui::MenuItem(ui::Tr("フォルダを作成", "New Folder"))) {
                const auto path = m_workspace.UniquePath(m_assetDirectory, "NewFolder", "");
                std::error_code error;
                if (!path.empty()) fs::create_directory(path, error);
                if (error || path.empty()) TG_LOG_ERROR(ui::Tr("フォルダを作成できませんでした", "Could not create the folder"));
                else {
                    // 仮の名前で作ってすぐ改名に入る（エクスプローラと同じ）。
                    // 一覧は次のフレームで読み直され、その項目に入力欄が付く。
                    // Esc や名前を変えずに確定したときは仮の名前のまま残る。
                    m_selectedAssets.assign(1, path);
                    m_assetRevealTarget = path;
                    OpenAssetRename(path);
                }
                m_assetRefresh = true;
            }
            // 空のシーンを作って開く。地形・雲グラフと大気散乱スカイも同じフォルダに一緒に作る。
            if (ImGui::MenuItem(ui::Tr("シーンを作成", "New Scene"))) {
                const auto path = m_workspace.UniquePath(m_assetDirectory, ui::Tr("新規シーン", "New Scene"), ".tgscene");
                if (path.empty()) TG_LOG_ERROR(ui::Tr("シーンを作成できませんでした", "Could not create the scene"));
                else { m_pendingSceneCreate = path; m_pendingProjectNew = true; }
            }
            for (const bool cloud : {false, true}) {
                if (ImGui::MenuItem(cloud ? ui::Tr("雲グラフを作成", "New Cloud Graph") : ui::Tr("地形グラフを作成", "New Terrain Graph"))) {
                    const auto path = io::CreateGraphAsset(m_workspace, m_assetDirectory, cloud);
                    if (path.empty()) TG_LOG_ERROR(ui::Tr("グラフを作成できませんでした", "Could not create the graph"));
                    else { m_pendingAssetReveal = path; m_assetRefresh = true; }
                }
            }
            if (ImGui::MenuItem(ui::Tr("マテリアルグラフを作成", "New Material Graph"))) NewMaterialGraph(m_assetDirectory);
            if (ImGui::MenuItem(ui::Tr("植生グラフを作成", "New Vegetation Graph"))) NewVegetationGraph(m_assetDirectory);
            if (ImGui::BeginMenu(ui::Tr("建物グラフを作成", "New Building Graph"))) {
                const std::pair<const char*, building::Graph (*)()> starts[] = {
                    {ui::Tr("基本の建物", "Basic Building"), building::MakeDefaultGraph},
                    {ui::Tr("マンション", "Apartment Block"), building::MakeApartmentGraph},
                    {ui::Tr("タワーマンション", "Apartment Tower"), building::MakeTowerApartmentGraph},
                    {ui::Tr("工場", "Factory"), building::MakeFactoryGraph}};
                for (const auto& [label, make] : starts)
                    if (ImGui::MenuItem(label)) NewBuildingGraph(m_assetDirectory, make);
                ImGui::EndMenu();
            }
            if (ImGui::MenuItem(ui::Tr("レイヤーマテリアルを作成", "New Layered Material"))) {
                const auto id = m_materialLibrary.Add(ui::Tr("新規レイヤーマテリアル", "New Layered Material"));
                auto* asset = m_materialLibrary.FindMutable(id);
                asset->layerMaterial.emplace(); asset->layerMaterial->name = asset->name;
                asset->layerMaterial->materials.emplace_back();
                asset->assetPath = m_workspace.UniquePath(m_assetDirectory, asset->name, ".tglayer");
                m_selectedMaterial = static_cast<int>(m_materialLibrary.Entries().size()) - 1;
                m_showMaterialSphere = true; m_pendingAssetsSave = true; MarkDocumentChanged();
            }
            if (ImGui::MenuItem(ui::Tr("マテリアルを作成", "New Material"))) {
                const auto id = m_materialLibrary.Add(ui::Tr("新規マテリアル", "New Material"));
                auto* asset = m_materialLibrary.FindMutable(id);
                asset->assetPath = m_workspace.UniquePath(m_assetDirectory, asset->name, ".tgmat");
                m_selectedMaterial = static_cast<int>(m_materialLibrary.Entries().size()) - 1;
                m_showMaterialSphere = true; m_pendingAssetsSave = true; MarkDocumentChanged();
            }
            if (ImGui::MenuItem(ui::Tr("大気散乱スカイを作成", "New Atmospheric Sky"))) {
                auto path = m_workspace.UniquePath(m_assetDirectory, ui::Tr("大気散乱スカイ", "Atmospheric Sky"), ".tgatmosphere");
                auto body = io::AtmosphereAssetBody(nlohmann::json::object(), ui::Tr("大気散乱スカイ", "Atmospheric Sky"));
                if (!path.empty() && m_workspace.SaveAsset(path, "atmosphere-sky", body)) {
                    m_pendingAssetReveal = path; m_assetRefresh = true;
                } else TG_LOG_ERROR(ui::Tr("大気散乱スカイを作成できませんでした", "Could not create the atmospheric sky"));
            }
            if (ImGui::MenuItem(ui::Tr("作業用IBLを作成", "New Work IBL"))) {
                // 作業用IBLを差し替える。以前のアセットは残す。
                const auto id = m_skyLibrary.Add(ui::Tr("新規作業用IBL", "New Work IBL"));
                auto* asset = m_skyLibrary.FindMutable(id);
                asset->assetPath = m_workspace.UniquePath(m_assetDirectory, asset->name, ".tgsky");
                m_skyLibrary.SetActive(id); m_pendingSkyKeepOnly = true;
                m_showSkyPreview = true; m_pendingAssetsSave = true; m_renderer.AtmosphericMode() = false;
            }
            if (ImGui::MenuItem(ui::Tr("ファイルを読み込む…", "Import Files…"))) {
                const auto paths = ShowOpenFilesDialog(ui::Tr(L"アセットを読み込む", L"Import Assets"), {{ui::Tr(L"画像 / モデル / マテリアル", L"Images / Models / Materials"), L"*.png;*.jpg;*.jpeg;*.tga;*.bmp;*.exr;*.hdr;*.fbx;*.tgvegetation;*.tgbuilding;*.tgmat;*.tglayer"}});
                HandleDroppedFiles(paths);
            }
            ImGui::EndPopup();
        }
    }
    ImGui::EndChild(); ImGui::End();
}
}  // namespace tg
