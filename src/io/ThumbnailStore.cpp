#include "io/ThumbnailStore.h"
#include "core/PathUtf8.h"
#include "core/Log.h"
#include "ui/Localization.h"
#include <unordered_set>
#include <functional>
namespace tg::io {
namespace fs = std::filesystem;
namespace {
uint64_t Hash(std::string_view text, uint64_t hash = 14695981039346656037ull) {
    for (unsigned char c : text) { hash ^= c; hash *= 1099511628211ull; }
    return hash;
}
}
fs::path SceneThumbnailPath(const ProjectWorkspace& workspace, const fs::path& scene) {
    if (!workspace.Contains(scene)) return {};
    nlohmann::json document;
    const auto uid = ProjectWorkspace::ReadJson(scene, document) ? ProjectWorkspace::String(document, "sceneUid") : "";
    const auto key = uid.empty() ? "legacy-" + std::to_string(Hash(ToUtf8Portable(scene.lexically_relative(workspace.Root())))) :
                                  "scene-" + std::to_string(Hash(uid));
    const auto target = workspace.Root() / L".terrain-graph" / L"scene-thumbnails" / FromUtf8(key + ".png");
    return workspace.Contains(target) ? target : fs::path{};
}
void MigrateSceneThumbnails(const ProjectWorkspace& workspace) {
    std::error_code error;
    fs::recursive_directory_iterator it(workspace.Root(), fs::directory_options::skip_permission_denied, error), end;
    std::vector<fs::path> scenes;
    for (; it != end && !error; it.increment(error)) {
        if (it->is_symlink(error)) { it.disable_recursion_pending(); continue; }
        if (it->is_directory(error)) {
            nlohmann::json nested;
            if (it->path().filename().wstring().starts_with(L".") ||
                (ProjectWorkspace::ReadJson(it->path() / L"project.tgproj", nested) &&
                 ProjectWorkspace::String(nested, "format") == "terrain-graph.workspace"))
                it.disable_recursion_pending();
            continue;
        }
        if (it->path().extension() == L".tgscene") scenes.push_back(it->path());
    }
    for (const auto& scene : scenes) {
        const auto target = SceneThumbnailPath(workspace, scene);
        if (target.empty()) continue;
        const auto old = scene.parent_path() / (scene.stem().wstring() + L".assets") / L"thumbnail.png";
        if (!workspace.Contains(old) || !workspace.Contains(target) || !fs::is_regular_file(old, error) || fs::exists(target, error)) continue;
        fs::create_directories(target.parent_path(), error);
        if (!error) fs::rename(old, target, error);
        if (error) TG_LOG_WARN(ui::Tr("シーンサムネイルを移行できません: %s", "Cannot migrate the scene thumbnail: %s"), ToUtf8Display(old).c_str());
        else {
            // ペイント等が残るフォルダは消さない。
            if (fs::is_empty(old.parent_path(), error)) fs::remove(old.parent_path(), error);
        }
    }
}
namespace {
// 保存済みのサムネイルの名前。ルートからの相対パスで決まる。
std::wstring AssetThumbnailKey(const ProjectWorkspace& workspace, const fs::path& path) {
    return std::to_wstring(Hash(ToUtf8Portable(path.lexically_relative(workspace.Root()))));
}
}
void CarryAssetThumbnail(const ProjectWorkspace& workspace, const fs::path& from, const fs::path& to) {
    const auto directory = workspace.Root() / L".terrain-graph" / L"thumbnails";
    const auto oldKey = AssetThumbnailKey(workspace, from), newKey = AssetThumbnailKey(workspace, to);
    if (oldKey == newKey) return;
    for (const auto* extension : {L".png", L".json"}) {
        std::error_code error;
        const auto source = directory / (oldKey + extension), target = directory / (newKey + extension);
        if (fs::is_regular_file(source, error) && !fs::exists(target, error)) fs::rename(source, target, error);
    }
}
ThumbnailRecord AssetThumbnailRecord(ProjectWorkspace& workspace, const fs::path& path) {
    const auto directory = workspace.Root() / L".terrain-graph" / L"thumbnails";
    const auto key = AssetThumbnailKey(workspace, path);
    // 形式・描画条件の変更時に版を上げて古いキャッシュを無効化する。
    uint64_t stamp = Hash(path.extension() == L".tglayer"      ? "thumbnail-layer-quarter-v3"
                          : path.extension() == L".tgboundary" ? "thumbnail-boundary-v2"
                          // モデルは背景を透明にした（v2）。前の版の画像は「古いもの」として出る。
                          : path.extension() == L".tgmodel" || path.extension() == L".fbx" || path.extension() == L".tgvegetation" || path.extension() == L".tgbuilding" ? "thumbnail-model-v2"
                          : path.extension() == L".sgraph" ? "thumbnail-material-graph-v1"
                                                               : "thumbnail-v1");
    std::unordered_set<std::string> visited;
    std::function<void(const fs::path&)> visit;
    visit = [&](const fs::path& file) {
        const auto name = ToUtf8Portable(file.lexically_normal());
        if (!visited.insert(name).second) return;
        std::error_code error;
        const auto time = fs::last_write_time(file, error);
        stamp = Hash(name, stamp);
        stamp = Hash(error ? "missing" : std::to_string(time.time_since_epoch().count()), stamp);
        const auto size = fs::file_size(file, error);
        if (!error) stamp = Hash(std::to_string(size), stamp);
        const auto extension = file.extension().wstring();
        if (_wcsicmp(extension.c_str(), L".tgmat") && _wcsicmp(extension.c_str(), L".tglayer") && _wcsicmp(extension.c_str(), L".tgsky") && _wcsicmp(extension.c_str(), L".tgmodel") &&
            _wcsicmp(extension.c_str(), L".tgboundary") && _wcsicmp(extension.c_str(), L".sgraph")) return;
        nlohmann::json document;
        if (!ProjectWorkspace::ReadJson(file, document)) return;
        const auto refs = [&](auto&& self, const nlohmann::json& value) -> void {
            if (value.is_object() && value.contains("uid") && value.contains("path")) {
                const auto dependency = workspace.Resolve(value);
                if (!dependency.empty()) visit(dependency);
                else stamp = Hash("missing-reference", stamp);
                return;
            }
            if (value.is_structured()) { for (const auto& child : value) self(self, child); }
            else if (value.is_string()) {
                // 旧単体マテリアルの相対パス参照。
                const auto candidate = file.parent_path() / FromUtf8(value.get<std::string>());
                std::error_code existsError;
                if (fs::is_regular_file(candidate, existsError)) visit(candidate);
            }
        };
        refs(refs, document);
    };
    visit(path);
    return {directory / (key + L".png"), directory / (key + L".json"), std::to_string(stamp)};
}
bool ThumbnailIsCurrent(const ThumbnailRecord& record) {
    std::error_code error;
    if (!fs::is_regular_file(record.image, error) || !fs::is_regular_file(record.metadata, error)) return false;
    nlohmann::json metadata;
    return ProjectWorkspace::ReadJson(record.metadata, metadata) && ProjectWorkspace::String(metadata, "stamp") == record.stamp;
}
bool CommitThumbnail(const ThumbnailRecord& record) {
    return ProjectWorkspace::WriteJson(record.metadata, {{"stamp", record.stamp}});
}
}
