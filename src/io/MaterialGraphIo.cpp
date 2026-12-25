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

std::string ImportGraphImage(ProjectWorkspace& workspace, const fs::path& graphPath, const fs::path& picked,
                             std::string& error) {
    const fs::path image = workspace.Import(picked, workspace.Root() / L"Imported");
    if (image.empty()) {
        error = ui::Tr("画像を写せません: ", "Cannot copy the image: ") + ToUtf8Display(picked);
        return {};
    }
    return ToUtf8Portable(image.lexically_relative(graphPath.parent_path()));
}

material::Graph BuildMaterialGraph(const std::string& name, const fs::path& directory, const MaterialGraphSource& source) {
    using material::MaterialChannel;
    material::Graph graph;
    graph.name = name;
    graph.previewShape = 1;  // マテリアルプレビューの既定と同じ平面
    const uint64_t output = graph.AddNode(material::kMaterialNodeType, 640.0f, 0.0f)->id;
    float y = 0.0f;  // 左の列に上から置いていく
    const auto connect = [&](uint64_t node, int pin, MaterialChannel channel) {
        graph.AddLink(node, pin, output, static_cast<int>(channel));
    };
    const auto place = [&](const char* type) -> material::Node& {
        material::Node& node = *graph.AddNode(type, 0.0f, y);
        y += 240.0f;
        return node;
    };
    // 同じ画像は 1 度だけ読む。1 枚にラフネスや AO が詰めてあれば、チャンネルに分けて使う。
    struct Image { fs::path path; uint64_t node = 0, split = 0; float y = 0.0f; };
    std::vector<Image> images;
    const auto image = [&](const fs::path& path) -> Image& {
        for (Image& item : images) if (item.path == path) return item;
        const float top = y;
        material::Node& node = place("io.image");
        node.params[static_cast<size_t>(node.def->FindParam("file"))].text = ToUtf8Portable(path.lexically_relative(directory));
        return images.emplace_back(Image{path, node.id, 0, top});
    };
    const auto connectChannel = [&](const MaterialGraphSource::Channel& map, MaterialChannel channel) {
        if (map.image.empty()) return;
        Image& item = image(map.image);
        if (item.split == 0) {
            item.split = graph.AddNode("color.channel_split", 320.0f, item.y)->id;
            graph.AddLink(item.node, 0, item.split, 0);
        }
        connect(item.split, map.channel, channel);
    };

    if (!source.baseColor.empty()) {
        const uint64_t node = image(source.baseColor).node;
        connect(node, 0, MaterialChannel::Albedo);
        if (source.alphaOpacity) connect(node, 1, MaterialChannel::Opacity);
    } else {
        material::Node& node = place("shape.uniform_color");
        float* color = node.params[static_cast<size_t>(node.def->FindParam("color"))].f;
        for (int i = 0; i < 3; ++i) color[i] = source.color[i];
        connect(node.id, 0, MaterialChannel::Albedo);
    }
    if (!source.normal.empty()) {
        connect(image(source.normal).node, 0, MaterialChannel::Normal);
        graph.FindNode(output)->params[material::kMaterialParamNormalFormat].i = source.normalOpenGl ? 1 : 0;
    }
    connectChannel(source.roughness, MaterialChannel::Roughness);
    connectChannel(source.metallic, MaterialChannel::Metalness);
    connectChannel(source.ambientOcclusion, MaterialChannel::AO);
    connectChannel(source.height, MaterialChannel::Displacement);
    connectChannel(source.opacity, MaterialChannel::Opacity);
    return graph;
}

fs::path CreateMaterialGraph(ProjectWorkspace& workspace, const fs::path& directory, const std::string& name,
                             const MaterialGraphSource& source) {
    std::error_code ec;
    fs::create_directories(directory, ec);
    if (ec) return {};
    const fs::path path = workspace.UniquePath(directory, name, ".sgraph");
    if (path.empty() || !material::SaveGraph(path, BuildMaterialGraph(ToUtf8Display(path.stem()), path.parent_path(), source)))
        return {};
    return path;
}

}  // namespace tg::io
