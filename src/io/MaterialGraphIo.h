#pragma once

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

}  // namespace tg::io
