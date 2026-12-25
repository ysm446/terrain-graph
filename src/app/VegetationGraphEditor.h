#pragma once

#include "app/GraphCanvasEditor.h"
#include "app/GraphHistory.h"
#include "renderer/ModelPreview.h"
#include "vegetation/Graph.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <string>

namespace tg {

// 植生グラフから作った形。どの版のグラフから作ったかを持つ。
struct VegetationBuild {
    int variant = 1;
    uint64_t revision = 0;
    std::shared_ptr<const renderer::ModelGeometry> geometry;  // 失敗なら null
    std::string error;
};

// 植生グラフエディタの状態。開くグラフは同時に 1 つ。
struct VegetationGraphEditorState {
    graphui::GraphCanvasState canvas;
    bool show = false;
    bool focus = false;
    bool focused = false;  // 直前のフレームで焦点があったか（Ctrl+S / Ctrl+Z の宛先）

    // 開いているグラフ。path が空なら何も開いていない。
    std::filesystem::path path;
    vegetation::Graph graph;
    vegetation::Graph saved;  // 最後に読んだ / 保存した中身
    uint64_t revision = 1;  // graph を変えるたびに増やす
    uint64_t loadedRevision = 1;  // ファイルを読んだときの revision。同じなら、まだ何も変えていない
    bool dirty = false;
    GraphHistory<vegetation::Graph> history;
    std::filesystem::file_time_type writeTime{};
    double nextPoll = 0.0;
    bool changedOutside = false;  // 未保存の変更があるうちに、ファイルがほかで書き換えられた

    // 未保存のまま閉じる・別のグラフを開くときの確認。
    bool confirm = false;
    std::filesystem::path pendingPath;  // 空なら閉じる

    // --- 形 ---
    // 1 株に Release で 0.1 秒、Debug で 1 秒ほどかかるので、別スレッドで 1 つずつ作る。
    std::future<VegetationBuild> build;
    std::chrono::steady_clock::time_point buildStart{};
    std::map<int, VegetationBuild> builds;  // 変種ごとの、最後に作った形
    bool loadModels = false;    // このグラフのモデルを、フレームの外で読み込む
    bool createModels = false;  // 足りない変種のモデルを、フレームの外で作る

    // --- 右の列 ---
    float panelWidth = 0.0f;  // 0 なら既定
    int variant = 1;
    int lod = 0;
    bool previewVisible = false;  // このフレームにプレビューを描くか
    renderer::ModelPreview preview;
    renderer::ModelAsset previewAsset;  // 編集中の形と、シーンのモデルから借りたマテリアル
};

}  // namespace tg
