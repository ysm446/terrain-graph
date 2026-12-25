#pragma once

#include "app/GraphCanvasEditor.h"
#include "app/GraphHistory.h"
#include "building/Evaluator.h"
#include "building/Graph.h"
#include "renderer/ModelPreview.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <vector>

namespace tg {

// プレビューに出すもの。stageNode が 0 なら建物の出力、それ以外はそのノードの出力ピンの段階。
struct BuildingView {
    uint64_t revision = 0;
    uint64_t stageNode = 0;
    int stagePin = 0;
    uint64_t selectedNode = 0;  // 曲線を重ねて見せるノード

    bool operator==(const BuildingView&) const = default;
};

// 建物グラフから作った形。どの版のグラフの、どの段階かを持つ。
struct BuildingBuild {
    BuildingView view;
    std::shared_ptr<const renderer::ModelGeometry> geometry;  // 建物全体。失敗なら null
    std::string error;
    std::shared_ptr<const renderer::ModelGeometry> stage;  // 途中の段階。面が無ければ null
    std::string stageError;
    size_t stageCount = 0;  // その段階の形状の数
    std::vector<building::Curve> curves;  // プレビューに重ねる曲線
};

// 建物グラフエディタの状態。開くグラフは同時に 1 つ。
struct BuildingGraphEditorState {
    graphui::GraphCanvasState canvas;
    bool show = false;
    bool focus = false;
    bool focused = false;  // 直前のフレームで焦点があったか（Ctrl+S / Ctrl+Z の宛先）

    // 開いているグラフ。path が空なら何も開いていない。
    std::filesystem::path path;
    building::Graph graph;
    building::Graph saved;  // 最後に読んだ / 保存した中身
    uint64_t revision = 1;  // graph を変えるたびに増やす
    uint64_t loadedRevision = 1;  // ファイルを読んだときの revision。同じなら、まだ何も変えていない
    bool dirty = false;
    GraphHistory<building::Graph> history;
    std::filesystem::file_time_type writeTime{};
    double nextPoll = 0.0;
    bool changedOutside = false;  // 未保存の変更があるうちに、ファイルがほかで書き換えられた

    // 未保存のまま閉じる・別のグラフを開くときの確認。
    bool confirm = false;
    std::filesystem::path pendingPath;  // 空なら閉じる

    // --- 形 ---
    // 大きな建物では Debug で 1 秒ほどかかるので、別スレッドで作る。
    std::future<BuildingBuild> build;
    std::chrono::steady_clock::time_point buildStart{};
    BuildingBuild built;  // 最後に作った形
    bool loadModels = false;   // このグラフのモデルを、フレームの外で読み込む
    bool createModel = false;  // モデルを、フレームの外で作る

    // --- 右の列 ---
    float panelWidth = 0.0f;  // 0 なら既定
    int lod = 0;
    uint64_t stageNode = 0;  // プレビューに出している段階。0 なら建物の出力
    int stagePin = 0;
    bool previewVisible = false;  // このフレームにプレビューを描くか
    bool previewFramed = false;   // 面がまだ無いグラフで、曲線に視点を合わせたか
    renderer::ModelPreview preview;
    renderer::ModelAsset previewAsset;  // 編集中の形と、シーンのモデルから借りたマテリアル

    // プレビューの上での、曲線の点の編集。
    int curveIndex = -1;  // 掴んでいる点
    uint64_t curveNode = 0;
    bool curveLift = false;  // Shift: 面から離す
    bool curveMoved = false;
    ImVec2 curveMouse{};
    building::Vec3 curveStart;

    // パラメータ欄の図（敷地の頂点・断面・曲線と、線に沿った変化）。
    float pointsExtent = 5.0f;
    building::Point2 pointsCenter;
    int pointsIndex = -1;
    float rampLow = 0.0f, rampHigh = 1.0f;
    int rampIndex = -1;
};

}  // namespace tg
