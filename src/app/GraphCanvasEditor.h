#pragma once

#include "app/GraphCanvas.h"
#include "building/GraphLayout.h"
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
#include <unordered_map>
#include <utility>
#include <vector>

// ノードグラフのキャンバスの操作（選択、リンク、ノードの追加・削除、コピーと貼り付け）。
// マテリアル・植生・建物のグラフエディタが使う。グラフの型ごとの違いは Traits に置く。
// ノードをまとめる枠（groups）を持つグラフ（建物）では、枠の表示・畳む操作・並べ直しも付く。
namespace tg::graphui {

// ノードエディタの中での枠の ID。開いた枠と畳んだ枠は作りが違うので、別の ID にする
// （ノード・リンクの ID とも、ピンの ID（1 << 40）とも重ならない）。
inline constexpr uint64_t kFrameIdBase = 1ull << 60;
inline constexpr uint64_t kFoldedIdBase = 1ull << 61;
inline bool IsGroupEditorId(uint64_t id) { return (id & (kFrameIdBase | kFoldedIdBase)) != 0; }
inline uint64_t GroupFromEditorId(uint64_t id) { return id & ~(kFrameIdBase | kFoldedIdBase); }

struct GraphCanvasState {
    ax::NodeEditor::EditorContext* nodeEditor = nullptr;
    bool positionsDirty = false;  // グラフの位置をノードエディタへ流し込む
    bool clearSelection = false;
    int navigate = 0;  // このフレーム数の後に全体を収める
    uint64_t selectedNode = 0;            // 1 つだけ選んでいるとき、そのノード
    std::vector<uint64_t> selectRequest;  // 次に描くとき、これらのノード（か枠）を選ぶ
    uint64_t pressedPin = 0;
    // ノードを足すメニュー。ピンから開いたときは、足したノードをそのピンに繋ぐ。
    ImVec2 addPosition{0.0f, 0.0f};
    PinRef addLink;
    char addFilter[64] = {};
    bool openAdd = false;  // 次に描くとき、ノードを足すメニューを開く
    // エディタへ渡した位置。エディタは位置を整数に丸めるので、丸めた差を、動かした結果と取り違えないように控える。
    std::unordered_map<uint64_t, ImVec2> placed;
    // --- 枠を持つグラフだけ ---
    uint64_t selectedGroup = 0;  // ノードを選ばずに枠を 1 つだけ選んでいるとき、その枠
    uint64_t toggleGroup = 0;    // 次に描くとき、この枠を畳む / 開く
    uint64_t menuGroup = 0;      // 右クリックのメニューを開いた枠
    std::vector<uint64_t> moved;  // 掴んで動かしているノード。離した所の枠に入れる

    void Destroy() {
        if (nodeEditor != nullptr) ax::NodeEditor::DestroyEditor(nodeEditor);
        nodeEditor = nullptr;
    }
    // 中身を入れ替えた。same は、同じファイルを読み直しただけのとき（見ている場所と選択を残す）。
    void OnLoad(bool same) {
        positionsDirty = true;
        pressedPin = 0;
        moved.clear();
        if (same) return;
        navigate = 2;
        clearSelection = true;
        selectedNode = selectedGroup = toggleGroup = 0;
        selectRequest.clear();
    }
};

struct GraphCanvasResult {
    bool edited = false;  // changed に、変更後のグラフが入っている
    bool moved = false;   // graph のノードの位置を書き換えた（履歴には積まない）
    bool arranged = false;  // 位置を持たないファイルなので、開いたときに並べた（未保存の変更とはみなさない）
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
// 枠を持つグラフ（groups がある）では、次も要る:
//   std::string FoldedPin(const Node&, const NodeView&, bool output, int pin)   畳んだ枠に出すピンの名前
template <class Graph, class Traits>
GraphCanvasResult DrawGraphCanvas(const char* id, GraphCanvasState& s, Graph& graph, bool focused, Traits& traits, Graph& changed) {
    namespace ed = ax::NodeEditor;
    constexpr const char* kAddNodePopup = "graphAddNode";
    constexpr const char* kNodeMenuPopup = "graphNodeMenu";
    // 貼り付け・複製したノードを、元の位置からずらす量（キャンバス座標）。
    constexpr float kPasteOffset = 40.0f;
    constexpr bool kGroups = requires { graph.groups; };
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

    // 描く中身を先に作る（枠を持つグラフでは、大きさを測って枠と並べ直しに使う）。
    std::vector<NodeView> views;
    views.reserve(graph.nodes.size());
    for (const auto& node : graph.nodes) views.push_back(traits.View(node));
    building::LayoutSizes sizes;
    std::unordered_map<uint64_t, NodeView> folded;  // 畳んだ枠
    const auto isHidden = [&]([[maybe_unused]] const auto& node) {
        if constexpr (kGroups) {
            const auto* group = node.group != 0 ? graph.FindGroup(node.group) : nullptr;
            return group != nullptr && group->collapsed;
        } else {
            return false;
        }
    };
    if constexpr (kGroups) {
        std::unordered_map<uint64_t, size_t> indices;
        const auto measure = [&sizes](uint64_t key, const NodeView& view) {
            const ImVec2 size = MeasureNode(view);
            sizes[key] = {size.x, size.y};
        };
        for (size_t i = 0; i < views.size(); ++i) {
            measure(views[i].id, views[i]);
            indices[views[i].id] = i;
        }
        for (const auto& group : graph.groups) {
            NodeView& view = folded[group.id];
            view.id = kFoldedIdBase | group.id;
            view.group = true;
            view.mark = kGroupBorder;
            const auto count = std::count_if(graph.nodes.begin(), graph.nodes.end(), [&](const auto& node) { return node.group == group.id; });
            view.title = (group.name.empty() ? ui::Tr("枠", "Group") : group.name) + ui::Tr("（", " (") + std::to_string(count) +
                         ui::Tr(" ノード）", count == 1 ? " node)" : " nodes)");
        }
        // 外と繋がっているピンだけを、中のノードのピンの ID のまま並べる
        // （リンクはそのままここへ繋がり、出力ピンのクリックや繋ぎ替えもそのまま効く）。
        for (const bool output : {false, true}) {
            for (const auto& link : graph.links) {
                const size_t inner = indices.at(output ? link.fromNode : link.toNode), outer = indices.at(output ? link.toNode : link.fromNode);
                const auto& node = graph.nodes[inner];
                if (node.group == 0 || node.group == graph.nodes[outer].group) continue;
                const int index = output ? link.fromPin : link.toPin;
                PinView pin = (output ? views[inner].outputs : views[inner].inputs)[static_cast<size_t>(index)];
                pin.pinId = MakePinId(node.id, output, index);
                auto& pins = output ? folded[node.group].outputs : folded[node.group].inputs;
                if (std::any_of(pins.begin(), pins.end(), [&](const PinView& other) { return other.pinId == pin.pinId; })) continue;
                pin.label = traits.FoldedPin(node, views[inner], output, index);
                pins.push_back(std::move(pin));
            }
        }
        for (const auto& [group, view] : folded) measure(group, view);
        // 位置の決まっていないグラフ（スクリプトで書いたもの）は、開いたときに並べる。
        if (IsUnplaced(graph)) {
            LayoutGraph(graph, sizes);
            s.positionsDirty = result.arranged = true;
        }
    }

    ed::SetCurrentEditor(s.nodeEditor);
    const ImVec2 canvasMin = ImGui::GetCursorScreenPos(), canvasSize = ImGui::GetContentRegionAvail();
    BeginCanvas(id, canvasSize);

    const bool pushPositions = s.positionsDirty;
    if (pushPositions) {
        s.positionsDirty = false;
        s.placed.clear();
        const auto place = [&](uint64_t editorId, float x, float y) {
            ed::SetNodePosition(ed::NodeId(editorId), ImVec2(x, y));
            s.placed[editorId] = ed::GetNodePosition(ed::NodeId(editorId));
        };
        for (const auto& node : graph.nodes)
            if (!isHidden(node)) place(node.id, node.pos[0], node.pos[1]);
        if constexpr (kGroups) {
            for (const auto& group : graph.groups) {
                if (!group.collapsed) continue;
                const building::LayoutBox box = GroupBox(graph, group.id, sizes);
                place(kFoldedIdBase | group.id, box.x, box.y);
            }
        }
    }
    if (s.clearSelection) {
        ed::ClearSelection();
        s.clearSelection = false;
    }

    // 引いて見ているときだけ、枠の名前を大きく重ねる。
    std::vector<std::pair<std::string, ImVec2>> groupLabels;
    if constexpr (kGroups) {
        constexpr float kLabelZoom = 0.75f;
        const bool showLabels = ed::GetCurrentZoom() * kLabelZoom > 1.0f;  // GetCurrentZoom は倍率の逆数
        for (const auto& group : graph.groups) {
            const building::LayoutBox box = GroupBox(graph, group.id, sizes);
            const std::string name = group.name.empty() ? ui::Tr("枠", "Group") : group.name;
            if (showLabels) groupLabels.push_back({name, ed::CanvasToScreen(ImVec2(box.x, box.y))});
            if (group.collapsed) DrawNode(folded[group.id]);
            else DrawGroupFrame(kFrameIdBase | group.id, name, ImVec2(box.x, box.y), ImVec2(box.x + box.w, box.y + box.h));
        }
    }
    for (size_t i = 0; i < views.size(); ++i)
        if (!isHidden(graph.nodes[i])) DrawNode(views[i]);

    if (!s.selectRequest.empty() && !pushPositions) {
        ed::ClearSelection();
        for (const uint64_t item : s.selectRequest) {
            uint64_t editorId = item;
            if constexpr (kGroups) {
                // 畳んだ枠の中にあれば、その枠を選ぶ。
                const auto* node = graph.FindNode(item);
                const auto* group = graph.FindGroup(node == nullptr ? item : isHidden(*node) ? node->group : 0);
                if (group != nullptr) editorId = (group->collapsed ? kFoldedIdBase : kFrameIdBase) | group->id;
            }
            if (IsGroupEditorId(editorId) || graph.FindNode(item) != nullptr) ed::SelectNode(ed::NodeId(editorId), true);
        }
        s.selectRequest.clear();
    }

    for (const auto& link : graph.links) {
        // 畳んだ枠の中で閉じているリンクは描かない。
        if constexpr (kGroups) {
            const auto *from = graph.FindNode(link.fromNode), *to = graph.FindNode(link.toNode);
            if (from->group == to->group && isHidden(*from)) continue;
        }
        ed::Link(ed::LinkId(link.id), ed::PinId(MakePinId(link.fromNode, true, link.fromPin)),
                 ed::PinId(MakePinId(link.toNode, false, link.toPin)), traits.LinkColor(link), kLinkThickness);
    }

    // --- リンクを張る -----------------------------------------------------------
    bool openAddNode = std::exchange(s.openAdd, false);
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
            if constexpr (kGroups) {
                // 枠を消しても、中のノードとリンクは残す。畳んでいたら、開いてから枠だけを消す。
                if (const auto item = static_cast<uint64_t>(deletedNode.Get()); IsGroupEditorId(item)) {
                    if (ed::AcceptDeletedItem(false)) {
                        edits.push_back([group = GroupFromEditorId(item), &sizes](Graph& g) {
                            SetGroupCollapsed(g, group, false, sizes);
                            g.RemoveGroup(group);
                        });
                    }
                    continue;
                }
            }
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
        s.addPosition = ImGui::GetMousePos();  // エディタの中なので、すでにキャンバス座標
        s.addLink = {};
        openAddNode = true;
    }
    ed::NodeId contextNode;
    const bool openNodeMenu = ed::ShowNodeContextMenu(&contextNode);
    if (openNodeMenu && !ed::IsNodeSelected(contextNode)) {
        ed::ClearSelection();
        ed::SelectNode(contextNode);
    }
    if (openNodeMenu) {
        s.menuGroup = IsGroupEditorId(static_cast<uint64_t>(contextNode.Get())) ? GroupFromEditorId(static_cast<uint64_t>(contextNode.Get())) : 0;
        s.addPosition = ImGui::GetMousePos();  // エディタの中なので、すでにキャンバス座標
        s.addLink = {};
    }
    const uint64_t hoveredNode = static_cast<uint64_t>(ed::GetHoveredNode().Get());
    std::vector<uint64_t> selected, selectedGroups;
    if (const int count = ed::GetSelectedObjectCount(); count > 0) {
        std::vector<ed::NodeId> ids(static_cast<size_t>(count));
        ids.resize(static_cast<size_t>(ed::GetSelectedNodes(ids.data(), count)));
        for (const ed::NodeId item : ids) {
            const auto key = static_cast<uint64_t>(item.Get());
            if (const auto* node = graph.FindNode(key)) {
                // 畳んで見えなくなったノードは選ばない（Delete で気付かずに消さないように）。
                if (isHidden(*node)) ed::DeselectNode(item);
                else selected.push_back(key);
            } else if constexpr (kGroups) {
                if (IsGroupEditorId(key) && graph.FindGroup(GroupFromEditorId(key)) != nullptr) selectedGroups.push_back(GroupFromEditorId(key));
            }
        }
    }
    bool copy = false, duplicate = false;

    // --- 枠と並べ直し -----------------------------------------------------------
    // その場所にある、開いた枠。無ければ 0。
    const auto groupAt = [&]([[maybe_unused]] float x, [[maybe_unused]] float y) -> uint64_t {
        if constexpr (kGroups) {
            for (const auto& group : graph.groups) {
                const building::LayoutBox box = GroupBox(graph, group.id, sizes);
                if (!group.collapsed && x >= box.x && x < box.x + box.w && y >= box.y && y < box.y + box.h) return group.id;
            }
        }
        return 0;
    };
    // 開いた枠の中に足したノードは、その枠に入れる。
    const auto joinGroups = [&]([[maybe_unused]] Graph& g) {
        if constexpr (kGroups) {
            for (const uint64_t item : added)
                if (const auto* node = g.FindNode(item)) g.SetNodeGroup(item, groupAt(node->pos[0], node->pos[1]));
        }
    };
    const auto setCollapsed = [&]([[maybe_unused]] uint64_t group, [[maybe_unused]] bool collapsed) {
        if constexpr (kGroups) {
            // 開いた枠と畳んだ枠は、エディタの中では別のノード。選んだままにする。
            edits.push_back([&added, &sizes, group, collapsed](Graph& g) {
                SetGroupCollapsed(g, group, collapsed, sizes);
                added.push_back(group);
            });
        }
    };
    const auto groupSelection = [&] {
        if constexpr (kGroups) {
            if (selected.empty()) return;
            // 作った枠をすぐ選ぶ（パラメータ欄で名前を付けられる）。
            edits.push_back([&added, selected](Graph& g) {
                added.push_back(g.AddGroup(ui::Tr("枠 ", "Group ") + std::to_string(g.groups.size() + 1), selected));
            });
        }
    };
    const auto wholeGraphItems = [&] {
        if constexpr (kGroups) {
            if (ImGui::MenuItem(ui::Tr("グラフ全体を並べ直す", "Arrange Whole Graph"))) {
                edits.push_back([&sizes](Graph& g) { LayoutGraph(g, sizes); });
                s.navigate = 3;  // 並べた位置をエディタへ渡してから、全体を収める
            }
            const auto any = [&](bool collapsed) {
                return std::any_of(graph.groups.begin(), graph.groups.end(), [&](const auto& group) { return group.collapsed == collapsed; });
            };
            for (const bool collapse : {true, false}) {
                const char* label = collapse ? ui::Tr("枠をすべて畳む", "Collapse All Groups") : ui::Tr("枠をすべて開く", "Expand All Groups");
                if (!ImGui::MenuItem(label, nullptr, false, any(!collapse))) continue;
                s.clearSelection = true;
                edits.push_back([collapse, &sizes](Graph& g) {
                    const auto groups = g.groups;
                    for (const auto& group : groups) SetGroupCollapsed(g, group.id, collapse, sizes);
                });
            }
        }
    };
    if constexpr (kGroups) {
        uint64_t toggle = std::exchange(s.toggleGroup, 0);
        if (const auto item = static_cast<uint64_t>(ed::GetDoubleClickedNode().Get()); IsGroupEditorId(item)) toggle = GroupFromEditorId(item);
        if (const auto* group = graph.FindGroup(toggle)) setCollapsed(group->id, !group->collapsed);
    }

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
            if constexpr (kGroups) {
                if (s.addLink.node == 0) {
                    ImGui::Separator();
                    wholeGraphItems();
                }
            }
        }
        if (chosen != nullptr) {
            edits.push_back([&added, &traits, &joinGroups, chosen, position = s.addPosition, link = s.addLink](Graph& g) {
                const uint64_t node = g.AddNode(chosen->type, position.x, position.y)->id;
                if (link.node != 0) traits.Connect(g, link, node);
                added.push_back(node);
                joinGroups(g);
            });
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    if (openNodeMenu) ImGui::OpenPopup(kNodeMenuPopup);
    if (ImGui::BeginPopup(kNodeMenuPopup)) {
        if constexpr (kGroups) {
            if (const auto* group = graph.FindGroup(s.menuGroup)) {
                if (ImGui::MenuItem(group->collapsed ? ui::Tr("枠を開く", "Expand Group") : ui::Tr("枠を畳む", "Collapse Group"),
                                    ui::Tr("ダブルクリック", "Double-click"))) setCollapsed(group->id, !group->collapsed);
                if (ImGui::MenuItem(ui::Tr("枠の中を並べ直す", "Arrange Inside Group"), nullptr, false, !group->collapsed))
                    edits.push_back([&sizes, target = group->id](Graph& g) { LayoutGraph(g, sizes, target); });
                if (ImGui::MenuItem(ui::Tr("枠の中にノードを足す...", "Add Node Inside Group..."), nullptr, false, !group->collapsed)) s.openAdd = true;
                if (ImGui::MenuItem(ui::Tr("枠を解く", "Ungroup"), "Delete")) {
                    edits.push_back([&sizes, target = group->id](Graph& g) {
                        SetGroupCollapsed(g, target, false, sizes);
                        g.RemoveGroup(target);
                    });
                }
            } else {
                const auto moveTo = [&](uint64_t target) {
                    edits.push_back([selected, target](Graph& g) {
                        for (const uint64_t item : selected) g.SetNodeGroup(item, target);
                    });
                };
                if (ImGui::MenuItem(ui::Tr("選択したノードを枠にまとめる", "Group Selected Nodes"), "G", false, !selected.empty())) groupSelection();
                if (ImGui::BeginMenu(ui::Tr("枠へ移す", "Move to Group"), !graph.groups.empty() && !selected.empty())) {
                    for (const auto& target : graph.groups) {
                        ImGui::PushID(static_cast<int>(target.id));
                        if (ImGui::MenuItem(target.name.empty() ? ui::Tr("枠", "Group") : target.name.c_str())) moveTo(target.id);
                        ImGui::PopID();
                    }
                    ImGui::EndMenu();
                }
                const bool grouped = std::any_of(selected.begin(), selected.end(), [&](uint64_t item) { return graph.FindNode(item)->group != 0; });
                if (ImGui::MenuItem(ui::Tr("枠から出す", "Remove from Group"), nullptr, false, grouped)) moveTo(0);
            }
            ImGui::Separator();
        }
        if (ImGui::MenuItem(ui::Tr("コピー", "Copy"), "Ctrl+C")) copy = true;
        if (ImGui::MenuItem(ui::Tr("複製", "Duplicate"), "Ctrl+D")) duplicate = true;
        // 枠を選んでいるときの Delete は、上の「枠を解く」。
        if (!selected.empty() && ImGui::MenuItem(ui::Tr("削除", "Delete"), "Delete")) {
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
        edits.push_back([&added, &traits, &joinGroups, json = std::move(json)](Graph& g) {
            added = traits.Paste(g, json, kPasteOffset);
            joinGroups(g);
        });
    };
    if (canvasHovered && focused && !io.WantTextInput) {
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_C)) copy = true;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_D)) duplicate = true;
        if (ImGui::IsKeyChordPressed(ImGuiMod_Ctrl | ImGuiKey_V)) {
            if (const char* text = ImGui::GetClipboardText()) paste(text);
        }
        if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) ed::NavigateToContent();
        if (!io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_G, false)) groupSelection();
    }
    // 枠を選んでコピーすると、中のノードを写す。
    if constexpr (kGroups) {
        if (copy || duplicate) {
            for (const auto& node : graph.nodes)
                if (std::find(selectedGroups.begin(), selectedGroups.end(), node.group) != selectedGroups.end() &&
                    std::find(selected.begin(), selected.end(), node.id) == selected.end()) selected.push_back(node.id);
        }
    }
    if (copy && !selected.empty()) ImGui::SetClipboardText(traits.Copy(graph, selected).c_str());
    if (duplicate && !selected.empty()) paste(traits.Copy(graph, selected));
    if (s.navigate > 0 && --s.navigate == 0) ed::NavigateToContent(0.0f);

    s.selectedNode = (selected.size() == 1) ? selected.front() : 0;
    s.selectedGroup = (selected.empty() && selectedGroups.size() == 1) ? selectedGroups.front() : 0;
    EndCanvas();
    DrawGroupLabels(groupLabels, canvasMin, ImVec2(canvasMin.x + canvasSize.x, canvasMin.y + canvasSize.y));

    // ノードを動かした結果をグラフへ写す。位置は評価に関わらないので、履歴には積まない。
    if (!pushPositions) {
        // 前に渡した位置から動いていれば、動かした先を返す。
        const auto movedTo = [&](uint64_t editorId, ImVec2& position) {
            position = ed::GetNodePosition(ed::NodeId(editorId));
            if (!std::isfinite(position.x) || !std::isfinite(position.y) || std::abs(position.x) > 1.0e7f) return false;
            const auto placed = s.placed.find(editorId);
            if (placed != s.placed.end() && placed->second.x == position.x && placed->second.y == position.y) return false;
            s.placed[editorId] = position;
            return true;
        };
        ImVec2 position;
        if constexpr (kGroups) {
            // 畳んだ枠は、中のノードを同じだけ動かす。
            for (const auto& group : graph.groups) {
                if (!group.collapsed) continue;
                const building::LayoutBox box = GroupBox(graph, group.id, sizes);
                if (!movedTo(kFoldedIdBase | group.id, position)) continue;
                MoveGroup(graph, group.id, position.x - box.x, position.y - box.y);
                result.moved = true;
            }
        }
        for (auto& node : graph.nodes) {
            if (isHidden(node) || !movedTo(node.id, position)) continue;
            node.pos[0] = position.x;
            node.pos[1] = position.y;
            result.moved = true;
            if constexpr (kGroups) {
                if (std::find(s.moved.begin(), s.moved.end(), node.id) == s.moved.end()) s.moved.push_back(node.id);
            }
        }
    }
    ed::SetCurrentEditor(nullptr);

    // 枠の外のノードを、開いた枠の中で離したら、その枠に入れる。
    if constexpr (kGroups) {
        if (!s.moved.empty() && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            for (const uint64_t item : std::exchange(s.moved, {})) {
                const auto* node = graph.FindNode(item);
                if (node == nullptr || node->group != 0 || !sizes.contains(item)) continue;
                if (const uint64_t group = groupAt(node->pos[0] + sizes[item].w * 0.5f, node->pos[1] + sizes[item].h * 0.5f))
                    edits.push_back([item, group](Graph& g) { g.SetNodeGroup(item, group); });
            }
        }
    }

    if (edits.empty()) return result;
    changed = graph;
    for (const auto& apply : edits) apply(changed);
    result.edited = true;
    if (!added.empty()) s.selectRequest = added;
    // 枠を畳む・開く・解く操作は、触っていないノードの位置も変える。
    if (kGroups || !added.empty()) s.positionsDirty = true;
    return result;
}

}  // namespace tg::graphui
