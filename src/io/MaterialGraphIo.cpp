#include "io/MaterialGraphIo.h"

#include "core/PathUtf8.h"
#include "io/ProjectWorkspace.h"
#include "material/GraphJson.h"
#include "ui/Localization.h"

#include <vector>

namespace tg::io {
namespace fs = std::filesystem;

fs::path ImportMaterialGraph(ProjectWorkspace& workspace, const fs::path& picked, bool& hasOpacity,
                             std::string& error) {
    material::Graph graph;
    std::vector<std::string> warnings;
    error.clear();
    if (!material::LoadGraph(picked, graph, error, &warnings)) {
        if (error.empty()) error = "invalid graph";
        return {};
    }
    // 読み飛ばしたものがあるまま写すと、中身の欠けた別のグラフになる。
    if (!warnings.empty()) {
        error = warnings.front();
        return {};
    }
    const material::Node* output = graph.FindMaterialNode();
    if (output == nullptr) {
        error = ui::Tr("Material Output がありません", "No Material Output node");
        return {};
    }
    hasOpacity = graph.InputLink(output->id, static_cast<int>(material::MaterialChannel::Opacity)) != nullptr;
    std::error_code ec;
    if (workspace.Contains(picked)) {
        const fs::path path = fs::weakly_canonical(picked, ec);
        return ec ? picked : path;
    }

    // 画像の相対パスはグラフの場所から辿る。写した先からの相対パスへ書き直す。
    const fs::path directory = workspace.Root() / L"MaterialGraphs";
    std::vector<std::pair<std::string*, fs::path>> images;
    for (material::Node& node : graph.nodes) {
        for (size_t i = 0; i < node.params.size(); ++i) {
            std::string& text = node.params[i].text;
            if (node.def->params[i].type != material::ParamType::File || text.empty()) continue;
            fs::path source = FromUtf8(text);
            if (source.is_relative()) source = picked.parent_path() / source;
            source = source.lexically_normal();
            if (!fs::is_regular_file(source, ec)) {
                error = ui::Tr("グラフの画像が見つかりません: ", "Graph image not found: ") + ToUtf8Display(source);
                return {};
            }
            images.emplace_back(&text, source);
        }
    }
    // 全部あると確かめてから写す（途中で失敗して、使わない画像を残さない）。
    for (auto& [text, source] : images) {
        const fs::path image = workspace.Import(source, workspace.Root() / L"Imported");
        if (image.empty()) {
            error = ui::Tr("画像を写せません: ", "Cannot copy the image: ") + ToUtf8Display(source);
            return {};
        }
        *text = ToUtf8Portable(image.lexically_relative(directory));
    }

    // 前に取り込んだものと同じ内容なら、それを使う。違えば番号を付けて別のファイルにする。
    const std::string json = material::GraphToJson(graph);
    fs::create_directories(directory, ec);
    if (ec) {
        error = ec.message();
        return {};
    }
    const std::string stem = ToUtf8Display(picked.stem());
    const fs::path same = directory / (picked.stem().wstring() + L"." + material::kGraphFileExtension);
    if (fs::exists(same, ec)) {
        material::Graph existing;
        std::string ignored;
        if (material::LoadGraph(same, existing, ignored) && material::GraphToJson(existing) == json) return same;
    }
    const fs::path target = workspace.UniquePath(directory, stem, ".sgraph");
    if (target.empty() || !material::SaveGraph(target, graph)) {
        error = ui::Tr("グラフを写せません", "Cannot copy the graph");
        return {};
    }
    return target;
}

}  // namespace tg::io
