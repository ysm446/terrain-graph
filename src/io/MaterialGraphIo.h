#pragma once

#include "material/Graph.h"

#include <filesystem>
#include <string>

namespace tg::io {

class ProjectWorkspace;

// 選んだマテリアルグラフ（.sgraph）をプロジェクトで使える場所に置き、そのパスを返す。
// ルートの中ならそのまま使う。外なら MaterialGraphs/ へ写し、グラフが読む画像も Imported/ へ写して
// グラフの中のパスを書き直す。取り込めなければ空を返し、error に理由を入れる。
// hasOpacity には、不透明度が繋がっているかを返す。
std::filesystem::path ImportMaterialGraph(ProjectWorkspace& workspace, const std::filesystem::path& picked,
                                          bool& hasOpacity, std::string& error);

// 画像 1 枚をプロジェクトで使える場所に置き、グラフのファイルから見た相対パスを返す（Image ノードに入れる）。
// 取り込めなければ空を返し、error に理由を入れる。
std::string ImportGraphImage(ProjectWorkspace& workspace, const std::filesystem::path& graphPath,
                             const std::filesystem::path& picked, std::string& error);

// 新しいグラフの元にするマテリアルのマップ。パスが空のものは繋がない。
struct MaterialGraphSource {
    struct Channel {
        std::filesystem::path image;
        int channel = 0;  // 0〜3 = R / G / B / A
    };
    std::filesystem::path baseColor;
    float color[3] = {0.5f, 0.5f, 0.5f};  // ベースカラーの画像が無いときの色（表示色）
    bool alphaOpacity = false;            // ベースカラーのアルファを不透明度に繋ぐ
    std::filesystem::path normal;
    bool normalOpenGl = false;
    Channel roughness, metallic, ambientOcclusion, height, opacity;
};
material::Graph BuildMaterialGraph(const std::string& name, const std::filesystem::path& directory,
                                   const MaterialGraphSource& source);
// directory に、重ならない名前でグラフを作る。作れなければ空を返す。
std::filesystem::path CreateMaterialGraph(ProjectWorkspace& workspace, const std::filesystem::path& directory,
                                          const std::string& name, const MaterialGraphSource& source);

}  // namespace tg::io
