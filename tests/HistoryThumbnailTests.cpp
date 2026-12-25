#include "io/RecentFiles.h"
#include "io/ThumbnailStore.h"
#include "io/AssetRelations.h"
#include "core/PathUtf8.h"
#include <fstream>
#include <iostream>
namespace fs = std::filesystem;
namespace tg::io { fs::path AppDataDirectory() { return {}; } }
int main() {
    // 毎回同じ場所を使い、前回の残骸を消してから始める（実行ごとに増やさない）。
    const auto directory = fs::path(TG_TEST_DATA_DIR) / "history-thumbnail-tests";
    std::error_code error;
    fs::remove_all(directory, error);
    fs::create_directories(directory, error);
    int failures = 0;
    const auto check = [&](bool value, const char* name) { if (!value) { ++failures; std::cerr << "FAIL: " << name << '\n'; } };
    tg::io::RecentFiles history;
    const auto storage = directory / "recent.json", a = directory / "A", b = directory / "B";
    history.Load(storage);
    history.Add(a, a / "same.tgscene"); history.Add(b, b / "same.tgscene");
    check(history.Entries(a).size() == 1 && history.Entries(b).size() == 1, "root isolation");
    history.Add(a, a / "SAME.tgscene");
    check(history.Entries(a).size() == 1 && history.Roots().front().path == a, "case insensitive dedup and root order");
    for (int i = 0; i < 12; ++i) history.Add(a, a / (std::to_string(i) + ".tgscene"));
    check(history.Entries(a).size() == 10 && history.Entries(a).front().filename() == "11.tgscene", "scene limit and order");
    tg::io::RecentFiles loaded; loaded.Load(storage);
    check(loaded.Entries(a) == history.Entries(a) && loaded.Entries(b).size() == 1, "persistence");
    loaded.Clear(a); check(loaded.Entries(a).empty() && loaded.Entries(b).size() == 1, "scoped clear");
    for (int i = 0; i < 12; ++i) loaded.AddRoot(directory / std::to_string(i));
    check(loaded.Roots().size() == 10, "root limit");
    tg::io::ProjectWorkspace::WriteJson(storage, {{"format", "terrain-graph.recent"}, {"version", 1},
        {"projects", {tg::ToUtf8Portable(a / "legacy.tgscene"), tg::ToUtf8Portable(b / "legacy.tgscene")}}});
    loaded.Load(storage); loaded.AddRoot(a);
    check(loaded.Entries(a).size() == 1 && loaded.Entries(b).empty(), "legacy migration scope");
    loaded.Load(storage); loaded.AddRoot(b);
    check(loaded.Entries(a).size() == 1 && loaded.Entries(b).size() == 1, "unassigned legacy retained");
    loaded.ClearRoots(); loaded.Load(storage); check(loaded.Roots().empty(), "clear all persists");
    tg::io::ProjectWorkspace workspace;
    check(workspace.Open(a), "workspace open");
    tg::io::ProjectWorkspace::WriteJson(storage, {{"format", "terrain-graph.recent"},
        {"projects", {tg::ToUtf8Portable(a / "nested.tgscene")}}});
    loaded.Load(storage); loaded.AddRoot(directory);
    check(loaded.Entries(directory).empty(), "nested workspace is not assigned to parent");
    loaded.AddRoot(a); check(loaded.Entries(a).size() == 1, "nested workspace migration");
    const auto image = a / "source.png";
    std::ofstream(image).put('a');
    const auto source = workspace.Reference(image);
    auto material = a / "material.tgmat";
    nlohmann::json materialBody = {{"maps", {{"baseColor", source}}}};
    check(workspace.SaveAsset(material, "material-asset", materialBody), "material fixture");
    const auto original = tg::io::AssetThumbnailRecord(workspace, material);
    fs::create_directories(original.image.parent_path(), error); std::ofstream(original.image).put('x');
    check(tg::io::CommitThumbnail(original) && tg::io::ThumbnailIsCurrent(original), "persistent cache record");
    std::ofstream(a / "unrelated.png").put('z');
    check(tg::io::ThumbnailIsCurrent(tg::io::AssetThumbnailRecord(workspace, material)), "unrelated file preserves cache");
    std::ofstream(image, std::ios::app).put('b');
    const auto changed = tg::io::AssetThumbnailRecord(workspace, material);
    check(original.image == changed.image && !tg::io::ThumbnailIsCurrent(changed), "dependency change invalidates same cache slot");
    fs::remove(image, error);
    check(changed.stamp != tg::io::AssetThumbnailRecord(workspace, material).stamp, "missing dependency invalidates");
    // マテリアルグラフは、グラフ自身と、参照する画像（相対パスの文字列）の変更で作り直す。
    const auto graph = a / "graph.sgraph", graphImage = a / "graph.png";
    std::ofstream(graphImage).put('a');
    std::ofstream(graph) << R"({"nodes":[{"params":{"path":"graph.png"}}]})";
    const auto graphRecord = tg::io::AssetThumbnailRecord(workspace, graph);
    check(graphRecord.stamp == tg::io::AssetThumbnailRecord(workspace, graph).stamp, "material graph stamp is stable");
    std::ofstream(graphImage, std::ios::app).put('b');
    check(graphRecord.stamp != tg::io::AssetThumbnailRecord(workspace, graph).stamp, "material graph image invalidates");
    const auto scene = a / "scene.tgscene";
    nlohmann::json sceneDocument = {{"textures", nlohmann::json::array()}, {"materials", nlohmann::json::array()},
        {"models", nlohmann::json::array()}, {"skies", nlohmann::json::array()}};
    check(workspace.SaveScene(scene, sceneDocument), "scene save with ID");
    const auto uid = sceneDocument["sceneUid"];
    const auto thumbnail = tg::io::SceneThumbnailPath(workspace, scene);
    check(thumbnail.parent_path() == a / ".terrain-graph" / "scene-thumbnails", "central scene thumbnail");
    fs::create_directories(a / "scene.assets", error);
    std::ofstream(a / "scene.assets/thumbnail.png").put('p');
    std::ofstream(a / "scene.assets/paint.png").put('m');
    tg::io::MigrateSceneThumbnails(workspace);
    check(fs::exists(thumbnail) && !fs::exists(a / "scene.assets/thumbnail.png") && fs::exists(a / "scene.assets/paint.png"), "migration preserves paint");
    check(workspace.SaveScene(scene, sceneDocument) && sceneDocument["sceneUid"] == uid, "overwrite preserves scene ID");
    const auto renamedScene = a / "renamed.tgscene";
    fs::rename(scene, renamedScene, error);
    check(tg::io::SceneThumbnailPath(workspace, renamedScene) == thumbnail, "rename preserves thumbnail");
    const auto otherScene = a / "copy.tgscene";
    check(workspace.SaveScene(otherScene, sceneDocument) && sceneDocument["sceneUid"] != uid, "save as gets separate scene ID");
    // 削除検査は別ルートで行い、上の欠落ファイルのテストと分離する。
    tg::io::ProjectWorkspace deletion;
    const auto deleteRoot = directory / "delete-root";
    check(deletion.Open(deleteRoot), "deletion root");
    const auto texture = deleteRoot / "image.png";
    std::ofstream(texture).put('t');
    const auto textureRef = deletion.Reference(texture);
    auto materialFile = deleteRoot / "shared.tgmat";
    nlohmann::json dependency = {{"maps", {{"baseColor", textureRef}}}};
    check(deletion.SaveAsset(materialFile, "material-asset", dependency), "deletion material");
    auto report = tg::io::InspectAssetRelations(deletion, texture);
    check(report.complete && report.referencers.size() == 1 && report.referencers[0] == materialFile && report.companions.size() == 1, "reference and metadata warning");
    std::ofstream(texture.wstring() + L".meta", std::ios::app).put(' ');
    check(!tg::io::RetireAsset(deletion, report) && fs::exists(texture), "changed metadata requires reconfirmation");
    report = tg::io::InspectAssetRelations(deletion, texture);
    const auto materialReport = tg::io::InspectAssetRelations(deletion, materialFile);
    check(materialReport.related.size() == 1 && materialReport.related[0] == texture, "outgoing dependency warning");
    // 同じ確認データを再利用し、.meta付き／なしを往復しても安全に置き換えられる。
    for (int i = 0; i < 3; ++i) {
        report = tg::io::InspectAssetRelations(deletion, materialFile);
        check(report.complete && report.companionVersions.empty(), "repeat inspection without metadata");
        report = tg::io::InspectAssetRelations(deletion, texture);
        check(report.complete && report.companionVersions.size() == 1, "repeat inspection with metadata");
    }
    auto secondMaterial = deleteRoot / "second.tgmat";
    dependency.erase("uid");
    check(deletion.SaveAsset(secondMaterial, "material-asset", dependency), "new reference after confirmation");
    check(!tg::io::RetireAsset(deletion, report) && fs::exists(texture), "changed references require reconfirmation");
    const auto updated = tg::io::InspectAssetRelations(deletion, texture);
    check(tg::io::RetireAsset(deletion, updated), "confirmed asset is retired");
    check(!fs::exists(texture) && !fs::exists(texture.wstring() + L".meta") && fs::exists(materialFile), "no cascading deletion");
    bool recoverable = false;
    for (const auto& entry : fs::recursive_directory_iterator(deleteRoot / ".terrain-graph/trash"))
        if (entry.path().filename() == "image.png") recoverable = true;
    check(recoverable, "retired source remains recoverable");
    std::ofstream(deleteRoot / "broken.tgmat") << "{broken";
    check(!tg::io::InspectAssetRelations(deletion, materialFile).complete, "incomplete scan blocks deletion");
    check(!tg::io::InspectAssetRelations(deletion, deleteRoot / "project.tgproj").complete, "workspace file protected");
    // 移動はIDで参照を保つ。付随する.metaとシーンのペイントデータも一緒に動く。
    tg::io::ProjectWorkspace moving;
    const auto moveRoot = directory / "move-root";
    check(moving.Open(moveRoot), "move root");
    const auto movedImage = moveRoot / "image.png";
    std::ofstream(movedImage).put('t');
    const auto movedRef = moving.Reference(movedImage);
    fs::create_directories(moveRoot / "Textures", error);
    const auto imageDestination = tg::io::MoveAsset(moving, movedImage, moveRoot / "Textures");
    check(imageDestination == moveRoot / "Textures" / "image.png" && fs::exists(imageDestination), "asset moved");
    check(!fs::exists(movedImage) && !fs::exists(movedImage.wstring() + L".meta") &&
          fs::exists(imageDestination.wstring() + L".meta"), "metadata moved with asset");
    check(moving.Resolve(movedRef) == imageDestination, "reference follows moved asset");
    check(tg::io::MoveAsset(moving, imageDestination, moveRoot / "Textures") == imageDestination, "same folder is a no-op");
    // 複数選択と同じ連続移動。未登録素材も旧パスで保存し直せ、再起動後もIDを維持する。
    std::vector<nlohmann::json> batchRefs;
    for (const auto* name : {"first.png", "second.png", "third.png"}) {
        const auto batchSource = moveRoot / name;
        std::ofstream(batchSource).put('b');
        const auto destination = tg::io::MoveAsset(moving, batchSource, moveRoot / "Textures");
        const auto reference = moving.Reference(batchSource);
        check(!reference.is_null() && moving.Resolve(reference) == destination &&
              destination == moveRoot / "Textures" / name, "unregistered batch asset follows old path");
        check(!fs::exists(batchSource.wstring() + L".meta") && fs::exists(destination.wstring() + L".meta"),
              "batch metadata exists only at destination");
        batchRefs.push_back(reference);
    }
    tg::io::ProjectWorkspace reopenedMoves;
    check(reopenedMoves.Open(moveRoot), "reopen after batch move");
    for (const auto& reference : batchRefs)
        check(!reference.is_null() && fs::is_regular_file(reopenedMoves.Resolve(reference)), "batch reference survives reopen");
    const auto missingSource = moveRoot / "missing.png";
    check(reopenedMoves.Reference(missingSource).is_null() && !fs::exists(missingSource.wstring() + L".meta"),
          "missing source does not create orphan metadata");
    std::ofstream(moveRoot / "image.png").put('x');
    check(tg::io::MoveAsset(moving, imageDestination, moveRoot).empty() && fs::exists(imageDestination), "name clash refused");
    const auto movedScene = moveRoot / "scene.tgscene";
    nlohmann::json movedDocument = {{"textures", nlohmann::json::array()}, {"materials", nlohmann::json::array()},
        {"models", nlohmann::json::array()}, {"skies", nlohmann::json::array()}};
    check(moving.SaveScene(movedScene, movedDocument), "scene for move");
    fs::create_directories(moveRoot / "scene.assets", error);
    std::ofstream(moveRoot / "scene.assets/paint.png").put('m');
    fs::create_directories(moveRoot / "Scenes", error);
    const auto sceneDestination = tg::io::MoveAsset(moving, movedScene, moveRoot / "Scenes");
    check(sceneDestination == moveRoot / "Scenes" / "scene.tgscene" && fs::exists(moveRoot / "Scenes/scene.assets/paint.png") &&
          !fs::exists(moveRoot / "scene.assets"), "paint data moves with scene");
    check(tg::io::MoveAsset(moving, moveRoot / "project.tgproj", moveRoot / "Scenes").empty(), "workspace file cannot move");
    check(tg::io::MoveAsset(moving, sceneDestination, directory).empty() && fs::exists(sceneDestination), "outside root refused");
    // 改名も同じ仕組み。付随物は新しい名前に揃い、フォルダはそのまま改名できる。
    const auto renamedImage = tg::io::RenameAsset(moving, imageDestination, "ground.png");
    check(renamedImage == moveRoot / "Textures" / "ground.png" && fs::exists(renamedImage) &&
          fs::exists(renamedImage.wstring() + L".meta") && !fs::exists(imageDestination.wstring() + L".meta"), "rename keeps metadata");
    check(moving.Resolve(movedRef) == renamedImage, "reference follows renamed asset");
    check(tg::io::RenameAsset(moving, renamedImage, "bad/name.png").empty() && tg::io::RenameAsset(moving, renamedImage, "").empty(), "invalid names refused");
    const auto mainScene = tg::io::RenameAsset(moving, sceneDestination, "main.tgscene");
    check(mainScene == moveRoot / "Scenes" / "main.tgscene" && fs::exists(moveRoot / "Scenes/main.assets/paint.png") &&
          !fs::exists(moveRoot / "Scenes/scene.assets"), "paint data follows renamed scene");
    const auto renamedFolder = tg::io::RenameAsset(moving, moveRoot / "Textures", "Images");
    check(renamedFolder == moveRoot / "Images" && moving.Resolve(movedRef) == moveRoot / "Images" / "ground.png", "folder rename keeps references");
    check(tg::io::RenameAsset(moving, moveRoot, "Other").empty() && fs::exists(moveRoot / "project.tgproj"), "root cannot be renamed");
    // 大文字・小文字だけの改名（Windows では同じ場所を指すが、綴りは変わること）。
    const auto spelledOnDisk = [](const fs::path& path) {
        std::error_code ignored;
        for (const auto& entry : fs::directory_iterator(path.parent_path(), ignored))
            if (_wcsicmp(entry.path().filename().c_str(), path.filename().c_str()) == 0) return entry.path().filename().wstring();
        return std::wstring();
    };
    const auto lowerFolder = tg::io::RenameAsset(moving, renamedFolder, "images");
    check(lowerFolder == moveRoot / "images" && spelledOnDisk(lowerFolder) == L"images" &&
          moving.Resolve(movedRef) == moveRoot / "images" / "ground.png", "case-only folder rename");
    const auto upperImage = tg::io::RenameAsset(moving, lowerFolder / "ground.png", "Ground.png");
    check(upperImage == lowerFolder / "Ground.png" && spelledOnDisk(upperImage) == L"Ground.png" &&
          spelledOnDisk(fs::path(upperImage.wstring() + L".meta")) == L"Ground.png.meta", "case-only file rename keeps metadata");
    // フォルダの移動。中身ごと動き、IDの参照も、IDを持たない素のパスの参照も切れない。
    {
        tg::io::ProjectWorkspace folders;
        const auto folderRoot = directory / "folder-root";
        check(folders.Open(folderRoot), "folder root");
        const auto pack = folderRoot / "Pack";
        fs::create_directories(pack / "Textures", error);
        fs::create_directories(folderRoot / "Library" / "Sub", error);
        std::ofstream(pack / "Textures" / "rock.png").put('r');
        std::ofstream(folderRoot / "outside.png").put('o');
        const auto rockRef = folders.Reference(pack / "Textures" / "rock.png");
        // 中の文書: 中への相対パス（変わらない）と、外への相対パス（変わる）を持つ。
        check(tg::io::ProjectWorkspace::WriteJson(pack / "inner.mmmat",
              {{"inside", "Textures/rock.png"}, {"outside", "../outside.png"}, {"byId", rockRef}}), "inner document");
        // 外の文書: 参照元からの相対、ルートからの相対、IDが空の参照で中を指す。
        check(tg::io::ProjectWorkspace::WriteJson(folderRoot / "Library" / "outer.mmmat",
              {{"relative", "../Pack/Textures/rock.png"}, {"rooted", "Pack/Textures/rock.png"},
               {"noId", {{"uid", ""}, {"path", "Pack/Textures/rock.png"}}}, {"label", "Pack"}}), "outer document");
        // 保存済みのサムネイルは移動先へ引き継ぐ。
        const auto thumbnailBefore = tg::io::AssetThumbnailRecord(folders, pack / "Textures" / "rock.png");
        fs::create_directories(thumbnailBefore.image.parent_path(), error);
        std::ofstream(thumbnailBefore.image).put('i');
        check(tg::io::CommitThumbnail(thumbnailBefore), "thumbnail before folder move");

        check(tg::io::MoveAssetFolder(folders, pack, pack).empty(), "folder cannot move into itself");
        check(tg::io::MoveAssetFolder(folders, pack, pack / "Textures").empty() && fs::exists(pack), "folder cannot move into its child");
        check(tg::io::MoveAssetFolder(folders, pack, folderRoot) == pack, "same parent is a no-op");
        check(tg::io::MoveAssetFolder(folders, folderRoot, folderRoot / "Library").empty(), "root cannot move");
        check(tg::io::MoveAssetFolder(folders, pack, directory).empty() && fs::exists(pack), "folder cannot leave root");
        fs::create_directories(folderRoot / "Library" / "Sub" / "Pack", error);
        check(tg::io::MoveAssetFolder(folders, pack, folderRoot / "Library" / "Sub").empty() && fs::exists(pack), "folder name clash refused");
        fs::remove(folderRoot / "Library" / "Sub" / "Pack", error);

        const auto movedPack = tg::io::MoveAssetFolder(folders, pack, folderRoot / "Library");
        const auto movedRock = folderRoot / "Library" / "Pack" / "Textures" / "rock.png";
        check(movedPack == folderRoot / "Library" / "Pack" && !fs::exists(pack) && fs::exists(movedRock) &&
              fs::exists(movedRock.wstring() + L".meta"), "folder moved with contents");
        check(folders.Resolve(rockRef) == movedRock, "id reference follows moved folder");
        nlohmann::json inner, outer;
        check(tg::io::ProjectWorkspace::ReadJson(movedPack / "inner.mmmat", inner) &&
              inner["inside"] == "Textures/rock.png" && inner["outside"] == "../../outside.png" &&
              fs::exists(movedPack / "../../outside.png"), "paths inside moved document");
        check(tg::io::ProjectWorkspace::ReadJson(folderRoot / "Library" / "outer.mmmat", outer) &&
              outer["relative"] == "Pack/Textures/rock.png" && outer["rooted"] == "Library/Pack/Textures/rock.png" &&
              outer["noId"]["path"] == "Library/Pack/Textures/rock.png" && outer["label"] == "Pack", "paths into moved folder");
        const auto thumbnailAfter = tg::io::AssetThumbnailRecord(folders, movedRock);
        check(thumbnailAfter.image != thumbnailBefore.image && fs::exists(thumbnailAfter.image) &&
              !fs::exists(thumbnailBefore.image), "thumbnail follows moved folder");
        tg::io::ProjectWorkspace reopenedFolders;
        check(reopenedFolders.Open(folderRoot) && reopenedFolders.Resolve(rockRef) == movedRock, "moved folder resolves after reopen");
        // ペイントデータのフォルダは本体を置いたまま単独では動かさない。
        std::ofstream(folderRoot / "scene.tgscene") << "{}";
        fs::create_directories(folderRoot / "scene.assets", error);
        check(tg::io::MoveAssetFolder(folders, folderRoot / "scene.assets", folderRoot / "Library").empty() &&
              fs::exists(folderRoot / "scene.assets"), "paint folder stays with its scene");
    }
    // 削除前の付け替え。参照元の文書が代わりのIDへ書き換わり、以後は参照元が無くなる。
    tg::io::ProjectWorkspace replacing;
    const auto replaceRoot = directory / "replace-root";
    check(replacing.Open(replaceRoot), "replace root");
    const auto oldImage = replaceRoot / "old.png", newImage = replaceRoot / "new.png";
    auto other = replaceRoot / "other.tgmat";
    std::ofstream(oldImage).put('o'); std::ofstream(newImage).put('n');
    const auto oldRef = replacing.Reference(oldImage);
    auto user = replaceRoot / "user.tgmat";
    nlohmann::json userBody = {{"maps", {{"baseColor", oldRef}, {"normal", nlohmann::json()}}}};
    check(replacing.SaveAsset(user, "material-asset", userBody), "referencing material");
    auto userReport = tg::io::InspectAssetRelations(replacing, oldImage);
    check(userReport.complete && userReport.referencers.size() == 1 && !userReport.uid.empty(), "replacement report");
    nlohmann::json otherBody = {{"maps", nlohmann::json::object()}};
    check(replacing.SaveAsset(other, "material-asset", otherBody), "other kind");
    check(!tg::io::ReplaceAssetReferences(replacing, userReport, other), "different kind refused");
    check(!tg::io::ReplaceAssetReferences(replacing, userReport, oldImage), "self refused");
    check(tg::io::ReplaceAssetReferences(replacing, userReport, newImage), "references replaced");
    nlohmann::json rewritten;
    check(tg::io::ProjectWorkspace::ReadJson(user, rewritten) && replacing.Resolve(rewritten["maps"]["baseColor"]) == newImage, "document points to replacement");
    const auto afterReplace = tg::io::InspectAssetRelations(replacing, oldImage);
    check(afterReplace.complete && afterReplace.referencers.empty(), "no referencers after replacement");
    check(!tg::io::RetireAsset(replacing, userReport) && tg::io::RetireAsset(replacing, afterReplace) && !fs::exists(oldImage), "retire after re-inspection");
    std::cout << failures << " failures\n";
    return failures ? 1 : 0;
}
