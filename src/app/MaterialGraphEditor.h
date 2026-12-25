#pragma once

#include "app/MaterialGraphHistory.h"
#include "compositor/MaterialLibrary.h"
#include "material/Graph.h"
#include "renderer/MaterialSphere.h"

#include <imgui.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace ax::NodeEditor {
struct EditorContext;
}

namespace tg {

// マテリアルグラフエディタの状態。開くグラフは同時に 1 つ。
struct MaterialGraphEditorState {
    ax::NodeEditor::EditorContext* nodeEditor = nullptr;
    bool show = false;
    bool focus = false;
    bool focused = false;  // 直前のフレームで焦点があったか（Ctrl+S / Ctrl+Z の宛先）

    // 開いているグラフ。path が空なら何も開いていない。
    std::filesystem::path path;
    material::Graph graph;
    material::Graph saved;  // 最後に読んだ / 保存した中身
    uint64_t revision = 1;  // graph を変えるたびに増やす
    bool dirty = false;
    MaterialGraphHistory history;
    std::filesystem::file_time_type writeTime{};
    double nextPoll = 0.0;
    bool changedOutside = false;  // 未保存の変更があるうちに、ファイルがほかで書き換えられた

    // 未保存のまま閉じる・別のグラフを開くときの確認。
    bool confirm = false;
    std::filesystem::path pendingPath;  // 空なら閉じる

    // --- キャンバス ---
    bool positionsDirty = false;  // グラフの位置をノードエディタへ流し込む
    bool clearSelection = false;
    int navigate = 0;  // このフレーム数の後に全体を収める
    uint64_t selectedNode = 0;            // 1 つだけ選んでいるとき、そのノード
    std::vector<uint64_t> selectRequest;  // 次に描くとき、これらのノードを選ぶ
    uint64_t pressedPin = 0;
    // ノードを足すメニュー。ピンから開いたときは、足したノードをそのピンに繋ぐ。
    ImVec2 addPosition{0.0f, 0.0f};
    uint64_t addLinkNode = 0;
    int addLinkPin = 0;
    bool addLinkOutput = false;
    char addFilter[64] = {};

    // --- 右の列 ---
    float panelWidth = 0.0f;  // 0 なら既定
    uint64_t stageNode = 0;   // プレビューに平らに出す出力ピン。0 なら球・平面
    int stagePin = 0;
    bool sphereVisible = false;  // このフレームに球・平面を描くか
    renderer::MaterialSphere sphere;
    compositor::MaterialAsset sphereAsset;  // 焼いたマップだけを持つ、値は既定のマテリアル
};

}  // namespace tg
