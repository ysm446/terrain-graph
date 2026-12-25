#pragma once

#include "app/GraphCanvas.h"
#include "ui/UiStyle.h"

#include <imgui-node-editor/imgui_node_editor.h>
#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

// ノードグラフのキャンバスの操作（選択、リンク、ノードの追加・削除、コピーと貼り付け）。
// マテリアルグラフエディタと植生グラフエディタが使う。グラフの型ごとの違いは Traits に置く。
namespace tg::graphui {

struct GraphCanvasState {
    ax::NodeEditor::EditorContext* nodeEditor = nullptr;
    bool positionsDirty = false;  // グラフの位置をノードエディタへ流し込む
    bool clearSelection = false;
    int navigate = 0;  // このフレーム数の後に全体を収める
    uint64_t selectedNode = 0;            // 1 つだけ選んでいるとき、そのノード
    std::vector<uint64_t> selectRequest;  // 次に描くとき、これらのノードを選ぶ
    uint64_t pressedPin = 0;
    // ノードを足すメニュー。ピンから開いたときは、足したノードをそのピンに繋ぐ。
    ImVec2 addPosition{0.0f, 0.0f};
    PinRef addLink;
    char addFilter[64] = {};

    void Destroy() {
        if (nodeEditor != nullptr) ax::NodeEditor::DestroyEditor(nodeEditor);
        nodeEditor = nullptr;
    }
    // 中身を入れ替えた。same は、同じファイルを読み直しただけのとき（見ている場所と選択を残す）。
    void OnLoad(bool same) {
        positionsDirty = true;
        pressedPin = 0;
        if (same) return;
        navigate = 2;
        clearSelection = true;
        selectedNode = 0;
        selectRequest.clear();
    }
};

struct GraphCanvasResult {
    bool edited = false;  // changed に、変更後のグラフが入っている
    bool moved = false;   // graph のノードの位置を書き換えた（履歴には積まない）
};

inline bool ContainsIgnoreCase(std::string_view text, std::string_view needle) {
    return std::search(text.begin(), text.end(), needle.begin(), needle.end(), [](char a, char b) {
        return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
    }) != text.end();
}

// 窓の残り全体にキャンバスを描き、操作を graph への 1 回の編集にまとめて返す。focused は、窓に焦点があるか。
//
// Traits に要るもの:
//   NodeView View(const Node&)                 ノードの見た目
//   ImVec4 LinkColor(const Link&)
//   const std::vector<NodeDef>& Defs()
//   int CategoryCount() / const char* CategoryLabel(int) / int Category(const NodeDef&)
//   const char* Label(const NodeDef&) / const char* Tooltip(const NodeDef&)   説明が無ければ null
//   bool Offers(const NodeDef&, PinRef)        そのピンに繋げられるノードか
//   void Connect(Graph&, PinRef, uint64_t id)  足したノード id を、そのピンに繋ぐ
//   std::string Error(uint64_t node)           ノードに載せたとき出すエラー。無ければ空
//   void ClickOutput(PinRef)                   出力ピンを押して放した
//   std::string Copy(const Graph&, const std::vector<uint64_t>&)
//   std::vector<uint64_t> Paste(Graph&, const std::string&, float offset)
template <class Graph, class Traits>
GraphCanvasResult DrawGraphCanvas(const char* id, GraphCanvasState& s, Graph& graph, bool focused, Traits& traits, Graph& changed) {
    namespace ed = ax::NodeEditor;
    constexpr const char* kAddNodePopup = "graphAddNode";
    constexpr const char* kNodeMenuPopup = "graphNodeMenu";
    // 貼り付け・複製したノードを、元の位置からずらす量（キャンバス座標）。
    constexpr float kPasteOffset = 40.0f;
    GraphCanvasResult result;
    if (s.nodeEditor == nullptr) {
        ed::Config config;
        config.SettingsFile = nullptr;   // ノードの位置はグラフが持つ
        config.NavigateButtonIndex = 2;  // 中ドラッグで移動
        s.nodeEditor = ed::CreateEditor(&config);
    }

    // グラフへの変更は、キャンバスを描き終えてから 1 回の編集として反映する。足したノードの ID は added に入れる
    // （次のフレームで選ぶ）。
    std::vector<uint64_t> added;
    std::vector<std::function<void(Graph&)>> edits;
    const bool canvasHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    const ImGuiIO& io = ImGui::GetIO();

    ed::SetCurrentEditor(s.nodeEditor);
    BeginCanvas(id, ImGui::GetContentRegionAvail());

    const bool pushPositions = s.positionsDirty;
    if (pushPositions) {
        s.positionsDirty = false;
        for (const auto& node : graph.nodes) ed::SetNodePosition(ed::NodeId(node.id), ImVec2(node.pos[0], node.pos[1]));
    }
    if (s.clearSelection) {
        ed::ClearSelection();
        s.clearSelection = false;
    }

    for (const auto& node : graph.nodes) DrawNode(traits.View(node));

    if (!s.selectRequest.empty() && !pushPositions) {
        ed::ClearSelection();
        for (const uint64_t node : s.selectRequest)
            if (graph.FindNode(node) != nullptr) ed::SelectNode(ed::NodeId(node), true);
        s.selectRequest.clear();
    }

    for (const auto& link : graph.links) {
        ed::Link(ed::LinkId(link.id), ed::PinId(MakePinId(link.fromNode, true, link.fromPin)),
                 ed::PinId(MakePinId(link.toNode, false, link.toPin)), traits.LinkColor(link), kLinkThickness);
    }

    // --- リンクを張る -----------------------------------------------------------
    bool openAddNode = false;
    if (ed::BeginCreate(kPinLabel, kLinkThickness)) {
        ed::PinId a, b;
        if (ed::QueryNewLink(&a, &b) && a && b) {
            PinRef from = DecodePin(a.Get());
            PinRef to = DecodePin(b.Get());
            if (!from.output) std::swap(from, to);
            const bool valid = from.output && !to.output && graph.CanLink(from.node, from.index, to.node, to.index);
            if (!valid) {
                ed::RejectNewItem(kLinkReject, 2.0f);
            } else if (ed::AcceptNewItem(kPinLabel, 3.0f)) {
                edits.push_back([from, to](Graph& g) { g.AddLink(from.node, from.index, to.node, to.index); });
            }
        }
        // 空白へ落としたら、そのピンに繋げるノードを足すメニューを開く。
        ed::PinId source;
        if (ed::QueryNewNode(&source) && source && ed::AcceptNewItem()) {
            s.addLink = DecodePin(source.Get());
            s.addPosition = ImGui::GetMousePos();  // エディタの中なので、すでにキャンバス座標
            openAddNode = true;
        }
    }
    ed::EndCreate();

    // --- 消す（Delete）----------------------------------------------------------
    if (ed::BeginDelete()) {
        ed::LinkId deletedLink;
        while (ed::QueryDeletedLink(&deletedLink)) {
            if (ed::AcceptDeletedItem())
                edits.push_back([link = static_cast<uint64_t>(deletedLink.Get())](Graph& g) { g.RemoveLink(link); });
        }
        ed::NodeId deletedNode;
        while (ed::QueryDeletedNode(&deletedNode)) {
            if (ed::AcceptDeletedItem())
                edits.push_back([node = static_cast<uint64_t>(deletedNode.Get())](Graph& g) { g.RemoveNode(node); });
        }
    }
    ed::EndDelete();

    // --- 出力ピンのクリック -----------------------------------------------------
    {
        const uint64_t hoveredPin = static_cast<uint64_t>(ed::GetHoveredPin().Get());
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) s.pressedPin = hoveredPin;
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            const bool clicked = s.pressedPin != 0 && s.pressedPin == hoveredPin &&
                                 io.MouseDragMaxDistanceSqr[ImGuiMouseButton_Left] < io.MouseDragThreshold * io.MouseDragThreshold;
            if (const PinRef pin = DecodePin(hoveredPin); clicked && pin.output) traits.ClickOutput(pin);
            s.pressedPin = 0;
        }
    }

    // --- メニュー ---------------------------------------------------------------
    if (ed::ShowBackgroundContextMenu()) {
        s.addPosition = ed::ScreenToCanvas(ImGui::GetMousePosOnOpeningCurrentPopup());
        s.addLink = {};
        openAddNode = true;
    }
    ed::NodeId contextNode;
    const bool openNodeMenu = ed::ShowNodeContextMenu(&contextNode);
    if (openNodeMenu && !ed::IsNodeSelected(contextNode)) {
        ed::ClearSelection();
        ed::SelectNode(contextNode);
    }
    const uint64_t hoveredNode = static_cast<uint64_t>(ed::GetHoveredNode().Get());
    std::vector<uint64_t> selected;
    if (const int count = ed::GetSelectedObjectCount(); count > 0) {
        std::vector<ed::NodeId> ids(static_cast<size_t>(count));
        ids.resize(static_cast<size_t>(ed::GetSelectedNodes(ids.data(), count)));
        for (const ed::NodeId node : ids)
            if (graph.FindNode(static_cast<uint64_t>(node.Get())) != nullptr) selected.push_back(static_cast<uint64_t>(node.Get()));
    }
    bool copy = false, duplicate = false;

    ed::Suspend();
    if (const std::string error = hoveredNode != 0 ? traits.Error(hoveredNode) : std::string{}; !error.empty() && ImGui::BeginTooltip()) {
        ImGui::PushTextWrapPos(ImGui::GetFontSize() * 40.0f);
        ImGui::TextUnformatted(error.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }
    if (openAddNode) {
        s.addFilter[0] = '\0';
        ImGui::OpenPopup(kAddNodePopup);
    }
    if (ImGui::BeginPopup(kAddNodePopup)) {
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
        ImGui::SetNextItemWidth(ui::TextScaled(ui::kTextInputWidth));
        const bool enter = ImGui::InputTextWithHint("##filter", ui::Tr("ノードを探す", "Find a node"), s.addFilter, sizeof(s.addFilter),
                                                    ImGuiInputTextFlags_EnterReturnsTrue);
        // ピンから開いたときは、そのピンに繋げるノードだけ。
        const auto& defs = traits.Defs();
        const auto offered = [&](const auto& def) { return s.addLink.node == 0 || traits.Offers(def, s.addLink); };
        decltype(defs.data()) chosen = nullptr;
        const auto item = [&](const auto& def) {
            if (ImGui::MenuItem(traits.Label(def))) chosen = &def;
            if (const char* tooltip = traits.Tooltip(def)) ImGui::SetItemTooltip("%s", tooltip);
        };
        if (s.addFilter[0] != '\0') {
            decltype(defs.data()) first = nullptr;
            for (const auto& def : defs) {
                if (!offered(def) || (!ContainsIgnoreCase(traits.Label(def), s.addFilter) && !ContainsIgnoreCase(def.type, s.addFilter))) continue;
                if (first == nullptr) first = &def;
                item(def);
            }
            if (first == nullptr) ui::HintText("%s", ui::Tr("該当するノードがありません", "No matching nodes"));
            if (enter) chosen = first;
        } else {
            for (int category = 0; category < traits.CategoryCount(); ++category) {
                if (!ImGui::BeginMenu(traits.CategoryLabel(category))) continue;
                for (const auto& def : defs)
                    if (traits.Category(def) == category && offered(def)) item(def);
                ImGui::EndMenu();
            }
        }
        if (chosen != nullptr) {
            edits.push_back([&added, &traits, chosen, position = s.addPosition, link = s.addLink](Graph& g) {
                const uint64_t node = g.AddNode(chosen->type, position.x, position.y)->id;
                if (link.node != 0) traits.Connect(g, link, node);
                added.push_back(node);
            });
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (openNodeMenu) ImGui::OpenPopup(kNodeMenuPopup);
    if (ImGui::BeginPopup(kNodeMenuPopup)) {
        if (ImGui::MenuItem(ui::Tr("コピー", "Copy"), "Ctrl+C")) copy = true;
        if (ImGui::MenuItem(ui::Tr("複製", "Duplicate"), "Ctrl+D")) duplicate = true;
        if (ImGui::MenuItem(ui::Tr("削除", "Delete"), "Delete")) {
            edits.push_back([selected](Graph& g) {
                for (const uint64_t node : selected) g.RemoveNode(node);
            });
        }
        ImGui::EndPopup();
    }
    ed::Resume();

    // --- ショートカット ---------------------------------------------------------
    // クリップボードには JSON で入れる（別のグラフとも行き来できる）。
    const auto paste = [&](std::string json) {
        edits.push_back([&added, &traits, json = std::move(json)](Graph& g) { added = traits.Paste(g, json, kPasteOffset); });
    };
    if (canvasHovered && focused && !io.WantTextInput) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C)) copy = true;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) duplicate = true;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)) {
            if (const char* text = ImGui::GetClipboardText()) paste(text);
        }
        if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) ed::NavigateToContent();
    }
    if (copy && !selected.empty()) ImGui::SetClipboardText(traits.Copy(graph, selected).c_str());
    if (duplicate && !selected.empty()) paste(traits.Copy(graph, selected));
    if (s.navigate > 0 && --s.navigate == 0) ed::NavigateToContent(0.0f);

    s.selectedNode = (selected.size() == 1) ? selected.front() : 0;
    EndCanvas();

    // ノードを動かした結果をグラフへ写す。位置は評価に関わらないので、履歴には積まない。
    if (!pushPositions) {
        for (auto& node : graph.nodes) {
            const ImVec2 position = ed::GetNodePosition(ed::NodeId(node.id));
            if (!std::isfinite(position.x) || !std::isfinite(position.y) || std::abs(position.x) > 1.0e7f) continue;
            if (position.x == node.pos[0] && position.y == node.pos[1]) continue;
            node.pos[0] = position.x;
            node.pos[1] = position.y;
            result.moved = true;
        }
    }
    ed::SetCurrentEditor(nullptr);

    if (edits.empty()) return result;
    changed = graph;
    for (const auto& apply : edits) apply(changed);
    result.edited = true;
    if (!added.empty()) {
        s.selectRequest = added;
        s.positionsDirty = true;
    }
    return result;
}

}  // namespace tg::graphui
