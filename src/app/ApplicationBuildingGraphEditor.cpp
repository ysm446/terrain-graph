// 建物グラフエディタ。建物グラフ（.tgbuilding）を編集する別ウィンドウ。
// 左にノードのグラフ、右に 3D のプレビューとパラメータを置く。作りは植生グラフエディタに揃える。
//
// 編集中のグラフはメモリに持ち、別スレッドで形を作って、プレビューとシーンのモデルへ反映する。
// ファイルへは保存したときだけ書く。履歴はシーンと分ける。
// 途中の段階の表示、曲線の編集、頂点と断面の図は city-graph の建物エディタから写した。

#include "app/Application.h"

#include "building/CurveEdit.h"
#include "building/GraphJson.h"
#include "core/Log.h"
#include "core/PathUtf8.h"
#include "ui/UiStyle.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace tg {

using namespace graphui;

namespace {

// ファイルがほかで書き換えられたかを見る間隔（秒）。
constexpr double kPollSeconds = 0.5;
// 別のアセットを置くノード。モデルにできないので、足すメニューには出さない（読み込んだグラフにあれば表示はする）。
constexpr const char* kUnsupportedNodeType = "part.asset";

std::filesystem::file_time_type WriteTime(const std::filesystem::path& path) {
    std::error_code ec;
    const auto time = std::filesystem::last_write_time(path, ec);
    return ec ? std::filesystem::file_time_type{} : time;
}

const char* Text(const ui::LocalizedText& text) {
    const char* result = text.Get();
    return result != nullptr ? result : "";
}
const char* TooltipText(const ui::LocalizedText& text) {
    const char* result = Text(text);
    return result[0] != '\0' ? result : nullptr;
}
bool IsType(const building::Node& node, const char* type) { return std::strcmp(node.def->type, type) == 0; }

// ピンとリンクの色。流れるのは形状の集合だけなので 1 色。
constexpr ImVec4 kShapePin = {0.76f, 0.64f, 0.88f, 1.0f};

ImVec4 CategoryColor(building::NodeCategory category) {
    switch (category) {
        case building::NodeCategory::Lot:     return {0.88f, 0.72f, 0.42f, 1.0f};
        case building::NodeCategory::Curve:   return {0.76f, 0.64f, 0.88f, 1.0f};
        case building::NodeCategory::Surface: return {0.52f, 0.66f, 0.86f, 1.0f};
        case building::NodeCategory::Shape:   return {0.62f, 0.74f, 0.60f, 1.0f};
        case building::NodeCategory::Part:    return {0.50f, 0.70f, 0.78f, 1.0f};
        case building::NodeCategory::Roof:    return {0.80f, 0.52f, 0.44f, 1.0f};
        case building::NodeCategory::Finish:  return {0.80f, 0.70f, 0.40f, 1.0f};
        case building::NodeCategory::Uv:      return {0.70f, 0.60f, 0.82f, 1.0f};
        default:                              return {0.84f, 0.84f, 0.80f, 1.0f};
    }
}

std::string NodeTitle(const building::Node& node) { return node.name.empty() ? Text(node.def->label) : node.name; }

const building::ParamValue& Param(const building::Node& node, const char* name) {
    static const building::ParamValue none;
    const int index = node.def->FindParam(name);
    return index >= 0 ? node.params[static_cast<size_t>(index)] : none;
}
std::string EnumText(const building::Node& node, const char* name) {
    const building::ParamDef& def = node.def->params[static_cast<size_t>(node.def->FindParam(name))];
    const int value = std::clamp(Param(node, name).i, 0, static_cast<int>(def.enumLabels.size()) - 1);
    return Text(def.enumLabels[static_cast<size_t>(value)]);
}

// ノードの見出しの下に出す 1 行。よく直すパラメータと、既定値から変えたパラメータを 3 つまで並べる。
std::string NodeSummary(const building::Node& node) {
    const auto points = [&](const char* name) {
        return std::to_string(building::ParsePoints(Param(node, name).text).size()) + ui::Tr(" 点", " points");
    };
    if (IsType(node, "mat.set")) {
        const std::string& alt = Param(node, "alt").text;
        return Param(node, "material").text + (alt.empty() ? "" : " / " + alt);
    }
    if (IsType(node, "shape.sweep")) return points("profile");
    if (IsType(node, "curve.draw")) return EnumText(node, "plane") + " · " + points("points") + " · " + EnumText(node, "closed");
    if (IsType(node, "lot.curve") || IsType(node, "lot.polygon")) return points("points");
    // 既定値のままでも出すもの（ノードの働きがこれで決まる）。
    static constexpr std::pair<const char*, const char*> kAlways[] = {
        {"shape.split", "axis"},  {"shape.split", "size"}, {"shape.extrude", "height"}, {"shape.push", "depth"},
        {"shape.select", "tag"},  {"shape.tag", "tag"},    {"shape.random", "ratio"},   {"lot.rect", "width"},
        {"lot.rect", "depth"},    {"lot.oval", "width"},   {"lot.oval", "depth"},       {"shape.along", "spacing"},
        {"shape.box", "height"},  {"curve.resample", "spacing"}, {"surface.skin", "order"}, {"surface.revolve", "angle"},
        {"surface.thicken", "thickness"}, {"surface.panel", "pattern"}, {"surface.lines", "direction"}, {"surface.lines", "count"},
    };
    std::string summary;
    int count = 0;
    for (size_t i = 0; i < node.def->params.size() && count < 3; ++i) {
        const building::ParamDef& def = node.def->params[i];
        const building::ParamValue& value = node.params[i];
        if (std::strcmp(def.name, "scales") == 0) continue;  // 点の並びは、要約には長い
        const bool always = std::any_of(std::begin(kAlways), std::end(kAlways), [&](const auto& entry) {
            return IsType(node, entry.first) && std::strcmp(entry.second, def.name) == 0;
        });
        if (!always && value == def.defaultValue) continue;
        std::string item;
        char number[32] = {};
        switch (def.type) {
            case building::ParamType::Float:
                std::snprintf(number, sizeof(number), " %g", std::round(value.f * 100.0f) / 100.0f);
                item = std::string(Text(def.label)) + number;
                break;
            case building::ParamType::Int: item = std::string(Text(def.label)) + " " + std::to_string(value.i); break;
            case building::ParamType::Enum: item = EnumText(node, def.name); break;
            case building::ParamType::Text: item = value.text; break;
        }
        summary += (summary.empty() ? "" : " · ") + item;
        ++count;
    }
    return summary;
}

// キャンバスの、建物グラフに固有の部分。
struct BuildingCanvas {
    const building::Graph& graph;
    uint64_t& stageNode;  // プレビューに出している段階
    int& stagePin;

    NodeView View(const building::Node& node) const {
        NodeView view;
        view.id = node.id;
        view.title = NodeTitle(node);
        view.subtitle = NodeSummary(node);
        view.mark = CategoryColor(node.def->category);
        view.error = IsType(node, kUnsupportedNodeType);
        const auto linked = [&](bool output, int index) {
            return std::any_of(graph.links.begin(), graph.links.end(), [&](const building::Link& link) {
                return output ? link.fromNode == node.id && link.fromPin == index : link.toNode == node.id && link.toPin == index;
            });
        };
        const auto pins = [&](const std::vector<building::PinDef>& defs, bool output, std::vector<PinView>& out) {
            for (int i = 0; i < static_cast<int>(defs.size()); ++i)
                out.push_back({Text(defs[static_cast<size_t>(i)].label), kShapePin, linked(output, i), output && node.id == stageNode && i == stagePin});
        };
        pins(node.def->inputs, false, view.inputs);
        pins(node.def->outputs, true, view.outputs);
        return view;
    }
    // 畳んだ枠のピンの名前。中のどのノードのピンかが分かるようにする。マテリアルはその名前、それ以外は種類で呼ぶ。
    std::string FoldedPin(const building::Node& node, const NodeView& view, bool output, int pin) const {
        std::string label = node.name.empty() && IsType(node, "mat.set") && !view.subtitle.empty() ? view.subtitle : view.title;
        const auto& pins = output ? node.def->outputs : node.def->inputs;
        if (pins.size() > 1) label += std::string(" · ") + Text(pins[static_cast<size_t>(pin)].label);
        return label;
    }
    ImVec4 LinkColor(const building::Link&) const { return kShapePin; }
    const std::vector<building::NodeDef>& Defs() const {
        static const std::vector<building::NodeDef> defs = [] {
            std::vector<building::NodeDef> result = building::AllNodeDefs();
            std::erase_if(result, [](const building::NodeDef& def) { return std::strcmp(def.type, kUnsupportedNodeType) == 0; });
            return result;
        }();
        return defs;
    }
    int CategoryCount() const { return static_cast<int>(building::NodeCategory::Count); }
    const char* CategoryLabel(int category) const { return building::CategoryLabel(static_cast<building::NodeCategory>(category)).Get(); }
    int Category(const building::NodeDef& def) const { return static_cast<int>(def.category); }
    const char* Label(const building::NodeDef& def) const { return Text(def.label); }
    const char* Tooltip(const building::NodeDef& def) const { return TooltipText(def.tooltip); }
    bool Offers(const building::NodeDef& def, const PinRef& pin) const { return !(pin.output ? def.inputs : def.outputs).empty(); }
    void Connect(building::Graph& target, const PinRef& pin, uint64_t node) const {
        if (pin.output) target.AddLink(pin.node, pin.index, node, 0);
        else target.AddLink(node, 0, pin.node, pin.index);
    }
    std::string Error(uint64_t id) const {
        const building::Node* node = graph.FindNode(id);
        if (node == nullptr || !IsType(*node, kUnsupportedNodeType)) return {};
        return ui::Tr("別のアセットを置くノードには対応していません。出力に届いていると、モデルを作れません",
                      "Nodes that place other assets are not supported. A model cannot be built while this reaches the output");
    }
    // 出力ピンのクリックで、その段階をプレビューに出す。もう一度押すと、建物の出力へ戻る。
    void ClickOutput(const PinRef& pin) const {
        const bool same = pin.node == stageNode && pin.index == stagePin;
        stageNode = same ? 0 : pin.node;
        stagePin = same ? 0 : pin.index;
    }
    std::string Copy(const building::Graph& source, const std::vector<uint64_t>& nodes) const { return building::NodesToJson(source, nodes); }
    std::vector<uint64_t> Paste(building::Graph& target, const std::string& json, float offset) const {
        return building::PasteNodes(target, json, offset, offset);
    }
};

// 建物全体と、見ている段階の形を作る（別スレッド）。whole は、同じ版の建物全体をもう作ってあればその結果。
BuildingBuild Build(const building::Graph& graph, const BuildingView& view, const BuildingBuild* whole) {
    BuildingBuild built;
    built.view = view;
    if (whole != nullptr) {
        built.geometry = whole->geometry;
        built.error = whole->error;
    } else {
        built.geometry = renderer::BuildBuilding(graph, built.error);
    }
    const auto collect = [&](const building::ShapeSet& shapes) {
        bool found = false;
        for (const building::Shape& shape : shapes) {
            if (!shape.IsCurve()) continue;
            built.curves.push_back(*shape.curve);
            found = true;
        }
        return found;
    };
    if (view.stageNode != 0) {
        const building::Graph staged = building::WithOutputFrom(graph, view.stageNode, view.stagePin);
        const building::ShapeSet shapes = building::EvaluateShapes(staged);
        built.stageCount = shapes.size();
        built.stage = renderer::BuildBuilding(staged, built.stageError);
        // 曲線だけの段階には面が無い。曲線を重ねて見せるので、エラーにはしない。
        if (collect(shapes)) built.stageError.clear();
    }
    const building::Node* selected = graph.FindNode(view.selectedNode);
    building::CurveLayout layout;
    // 点を編集できるノードの線は、プレビューの上で直に描く（EditBuildingPreviewCurve）。
    if (selected == nullptr || selected->id == view.stageNode || building::DescribeCurve(*selected, layout)) return built;
    bool found = false;
    for (size_t pin = 0; pin < selected->def->outputs.size(); ++pin)
        found = collect(building::EvaluateShapes(building::WithOutputFrom(graph, selected->id, static_cast<int>(pin)))) || found;
    if (found) return built;
    // 面を張るノードなどは、元になった曲線を見せる。
    for (const building::Link& link : graph.links)
        if (link.toNode == selected->id) collect(building::EvaluateShapes(building::WithOutputFrom(graph, link.fromNode, link.fromPin)));
    return built;
}

// 敷地（多角形）を上から見た図で編集する。+X が右、+Z（正面）が下。
// 頂点をドラッグで動かし、辺のダブルクリックで頂点を足し、頂点の右クリックで消す。変えたら true。
// 断面（shape.sweep）も同じ図で編集する。このときは横から見た図で、輪郭の外が右、上が上。
// 曲線（curve.draw）も同じで、上から・正面から・横からの 3 つの向きがある。開いた線では、空いた所のダブルクリックで先を延ばせる。
struct PointView {
    bool profile = false;  // 上が上の図（断面、正面から・横から描く曲線）。そうでなければ上から見た図
    bool open = false;     // 端が閉じていない
    int smooth = 0;        // 点の間をなめらかにする分割数。0 なら折れ線
    const char* label = "";
    bool Fine(float extent) const { return profile && extent < 12.0f; }
};
bool EditPoints(std::vector<building::Point2>& points, const PointView& view, float& viewExtent,
                building::Point2& viewCenter, int& dragIndex) {
    const bool profile = view.profile, open = view.open;
    const float kSnap = view.Fine(viewExtent) ? 0.1f : 0.5f;  // 頂点を合わせる間隔（m）
    const float vertical = profile ? -1.0f : 1.0f;  // 図の下向きが + か
    constexpr float kHandleRadius = 4.5f;
    constexpr float kPickRadius = 9.0f;   // 頂点・辺を掴める距離（px）
    const float size = std::floor(std::min(ImGui::GetContentRegionAvail().x, ui::TextScaled(300.0f)));
    if (size < 40.0f) return false;
    const ImVec2 min = ImGui::GetCursorScreenPos();
    const ImVec2 max(min.x + size, min.y + size);
    ImGui::InvisibleButton("##lotPolygon", ImVec2(size, size), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    if (!active) dragIndex = -1;

    // 表示する範囲は、掴んでいない間だけ多角形に合わせる（ドラッグ中に図が動かないように）。
    if (!active) {
        float extent = profile ? 1.0f : 5.0f;
        viewCenter = {};
        if (profile && !points.empty()) {
            // 断面は輪郭から離れていることもあるので、断面そのものを真ん中に置く。
            building::Point2 low = points.front(), high = low;
            for (const building::Point2& p : points) {
                low = {std::min(low.x, p.x), std::min(low.z, p.z)};
                high = {std::max(high.x, p.x), std::max(high.z, p.z)};
            }
            viewCenter = {(low.x + high.x) * 0.5f, (low.z + high.z) * 0.5f};
        }
        for (const building::Point2& p : points) {
            extent = std::max({extent, std::abs(p.x - viewCenter.x), std::abs(p.z - viewCenter.z)});
        }
        viewExtent = profile ? extent * 1.25f : std::ceil(extent * 1.25f / 5.0f) * 5.0f;
    }
    const float scale = size * 0.5f / viewExtent;
    const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
    auto toScreen = [&](const building::Point2& p) {
        return ImVec2(center.x + (p.x - viewCenter.x) * scale, center.y + (p.z - viewCenter.z) * vertical * scale);
    };

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImU32 lineColor = ImGui::ColorConvertFloat4ToU32(kShapePin);
    const ImU32 gridColor = ImGui::ColorConvertFloat4ToU32(kCanvasDot);
    const ImU32 axisColor = ImGui::GetColorU32(ImGuiCol_Border);
    const ImU32 textColor = ImGui::ColorConvertFloat4ToU32(kPinLabel);
    drawList->AddRectFilled(min, max, ImGui::ColorConvertFloat4ToU32(kCanvasBg), 3.0f);
    drawList->PushClipRect(min, max, true);
    // 格子は 5 m ごと（細かい断面は 1 m、大きな敷地は 50 m）。原点を通る線は少し濃くする。
    const float step = view.Fine(viewExtent) ? 1.0f : (viewExtent > 100.0f) ? 50.0f : 5.0f;
    for (float value = std::ceil((viewCenter.x - viewExtent) / step) * step; value <= viewCenter.x + viewExtent + 0.01f; value += step) {
        const float x = toScreen({value, 0.0f}).x;
        drawList->AddLine(ImVec2(x, min.y), ImVec2(x, max.y), (std::abs(value) < 0.01f) ? axisColor : gridColor);
    }
    for (float value = std::ceil((viewCenter.z - viewExtent) / step) * step; value <= viewCenter.z + viewExtent + 0.01f; value += step) {
        const float y = toScreen({0.0f, value}).y;
        drawList->AddLine(ImVec2(min.x, y), ImVec2(max.x, y), (std::abs(value) < 0.01f) ? axisColor : gridColor);
    }
    drawList->AddText(ImVec2(center.x - ImGui::CalcTextSize(view.label).x * 0.5f, max.y - ImGui::GetTextLineHeight() - 3.0f),
                      textColor, view.label);

    // マウスにいちばん近い頂点と辺。
    const ImVec2 mouse = ImGui::GetMousePos();
    int hoverVertex = -1, hoverEdge = -1;
    float bestVertex = kPickRadius * kPickRadius, bestEdge = kPickRadius * kPickRadius;
    ImVec2 edgePoint = mouse;
    const int count = static_cast<int>(points.size());
    for (int i = 0; i < count && hovered; ++i) {
        const ImVec2 a = toScreen(points[static_cast<size_t>(i)]);
        const ImVec2 b = toScreen(points[static_cast<size_t>((i + 1) % count)]);
        const float vertexDistance = (a.x - mouse.x) * (a.x - mouse.x) + (a.y - mouse.y) * (a.y - mouse.y);
        if (vertexDistance < bestVertex) {
            bestVertex = vertexDistance;
            hoverVertex = i;
        }
        const float dx = b.x - a.x, dy = b.y - a.y;
        const float lengthSq = dx * dx + dy * dy;
        if (lengthSq < 1.0f || (open && i + 1 == count)) continue;
        const float t = std::clamp(((mouse.x - a.x) * dx + (mouse.y - a.y) * dy) / lengthSq, 0.0f, 1.0f);
        const ImVec2 nearest(a.x + dx * t, a.y + dy * t);
        const float edgeDistance = (nearest.x - mouse.x) * (nearest.x - mouse.x) + (nearest.y - mouse.y) * (nearest.y - mouse.y);
        if (edgeDistance < bestEdge) {
            bestEdge = edgeDistance;
            hoverEdge = i;
            edgePoint = nearest;
        }
    }
    if (hoverVertex >= 0) hoverEdge = -1;

    auto snapped = [&](const ImVec2& screen) {
        building::Point2 p;
        p.x = std::round(((screen.x - center.x) / scale + viewCenter.x) / kSnap) * kSnap;
        p.z = std::round(((screen.y - center.y) / scale * vertical + viewCenter.z) / kSnap) * kSnap;
        return p;
    };

    bool changed = false;
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        if (hoverVertex >= 0) {
            dragIndex = hoverVertex;
        } else if (hoverEdge >= 0 && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            // 辺のダブルクリック: そこに頂点を足して、そのまま掴む。
            points.insert(points.begin() + hoverEdge + 1, snapped(edgePoint));
            dragIndex = hoverEdge + 1;
            changed = true;
        } else if (open && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            // 開いた線の空いた所: 近いほうの端から、そこまで延ばす。
            const auto distance = [&](const building::Point2& p) { return std::hypot(toScreen(p).x - mouse.x, toScreen(p).y - mouse.y); };
            const bool front = !points.empty() && distance(points.front()) < distance(points.back());
            dragIndex = front ? 0 : static_cast<int>(points.size());
            points.insert(front ? points.begin() : points.end(), snapped(mouse));
            changed = true;
        }
    }
    if (active && dragIndex >= 0 && dragIndex < static_cast<int>(points.size()) && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
        const building::Point2 target = snapped(mouse);
        building::Point2& point = points[static_cast<size_t>(dragIndex)];
        if (target.x != point.x || target.z != point.z) {
            point = target;
            changed = true;
        }
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && hoverVertex >= 0 && points.size() > (open ? 2u : 3u)) {
        points.erase(points.begin() + hoverVertex);
        hoverVertex = -1;
        changed = true;
    }

    // 多角形と頂点。掴める頂点・辺は明るくする。
    const ImU32 highlight = ImGui::ColorConvertFloat4ToU32(kNodeTitle);
    const bool curve = view.smooth > 0;
    for (size_t i = 0; i < points.size(); ++i) {
        if (open && i + 1 == points.size()) continue;
        const bool edgeHot = static_cast<int>(i) == hoverEdge;
        // 曲線では、点を結ぶ線は薄く出し、できあがる線を重ねる。
        drawList->AddLine(toScreen(points[i]), toScreen(points[(i + 1) % points.size()]),
                          edgeHot ? highlight : curve ? axisColor : lineColor, curve ? 1.0f : 2.0f);
    }
    if (curve) {
        const std::vector<building::Point2> smooth = building::CurvePoints(points, view.smooth, !open, true);
        for (size_t i = 0; i + (open ? 1 : 0) < smooth.size(); ++i) {
            drawList->AddLine(toScreen(smooth[i]), toScreen(smooth[(i + 1) % smooth.size()]), lineColor, 2.0f);
        }
    }
    for (size_t i = 0; i < points.size(); ++i) {
        const bool hot = static_cast<int>(i) == hoverVertex || static_cast<int>(i) == dragIndex;
        drawList->AddCircleFilled(toScreen(points[i]), kHandleRadius, hot ? highlight : lineColor, 16);
    }
    drawList->PopClipRect();
    return changed;
}

// 「位置,値」の並びを図で直す（曲線のうねり、断面の太さ）。横が線の始まりから終わり、縦が値。変えたら true。
// 点が無いときは fallback の水平な線を出し、ダブルクリックで点を足す。
bool EditRamp(std::vector<building::Point2>& keys, bool periodic, float fallback, float minValue, float snap, const char* unit,
              float& low, float& high, int& dragIndex) {
    const ImVec2 size(std::floor(std::min(ImGui::GetContentRegionAvail().x, ui::TextScaled(300.0f))), ui::Scaled(110.0f));
    if (size.x < 40.0f) return false;
    const ImVec2 min = ImGui::GetCursorScreenPos(), max(min.x + size.x, min.y + size.y);
    ImGui::InvisibleButton("##ramp", size, ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
    const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    const std::string text = building::FormatPoints(keys);
    const std::vector<building::Point2> line = building::RampPoints(text, periodic, fallback, 96);
    if (!active) {
        dragIndex = -1;
        // 縦の範囲は、掴んでいない間だけ線に合わせる。
        low = high = fallback;
        for (const building::Point2& p : line) {
            low = std::min(low, p.z);
            high = std::max(high, p.z);
        }
        const float margin = std::max((high - low) * 0.35f, 1.0f);
        low = std::max(low - margin, minValue);
        high += margin;
    }
    const float inset = ui::Scaled(8.0f);
    const auto toScreen = [&](const building::Point2& p) {
        return ImVec2(min.x + inset + (size.x - inset * 2.0f) * p.x, max.y - inset - (size.y - inset * 2.0f) * (p.z - low) / (high - low));
    };
    const ImVec2 mouse = ImGui::GetMousePos();
    const auto fromMouse = [&]() {
        building::Point2 p;
        p.x = std::clamp(std::round((mouse.x - min.x - inset) / (size.x - inset * 2.0f) * 100.0f) / 100.0f, 0.0f, 1.0f);
        p.z = std::max(std::round((low + (high - low) * (max.y - inset - mouse.y) / (size.y - inset * 2.0f)) / snap) * snap, minValue);
        return p;
    };
    int nearest = -1;
    float best = ui::Scaled(9.0f);
    for (size_t i = 0; i < keys.size() && hovered; ++i) {
        const ImVec2 at = toScreen(keys[i]);
        const float distance = std::hypot(at.x - mouse.x, at.y - mouse.y);
        if (distance >= best) continue;
        best = distance;
        nearest = static_cast<int>(i);
    }

    bool changed = false;
    if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
        if (nearest >= 0) {
            dragIndex = nearest;
        } else if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            const building::Point2 key = fromMouse();
            const auto at = std::find_if(keys.begin(), keys.end(), [&](const building::Point2& p) { return p.x > key.x; });
            dragIndex = static_cast<int>(at - keys.begin());
            keys.insert(at, key);
            changed = true;
        }
    }
    if (active && dragIndex >= 0 && dragIndex < static_cast<int>(keys.size()) && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
        building::Point2 target = fromMouse();
        // 隣の点を追い越さない。
        const size_t index = static_cast<size_t>(dragIndex);
        if (index > 0) target.x = std::max(target.x, keys[index - 1].x);
        if (index + 1 < keys.size()) target.x = std::min(target.x, keys[index + 1].x);
        if (target.x != keys[index].x || target.z != keys[index].z) {
            keys[index] = target;
            changed = true;
        }
    }
    if (ImGui::IsItemClicked(ImGuiMouseButton_Right) && nearest >= 0) {
        keys.erase(keys.begin() + nearest);
        nearest = -1;
        changed = true;
    }

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImU32 lineColor = ImGui::ColorConvertFloat4ToU32(kShapePin), highlight = ImGui::ColorConvertFloat4ToU32(kNodeTitle);
    drawList->AddRectFilled(min, max, ImGui::ColorConvertFloat4ToU32(kCanvasBg), 3.0f);
    drawList->PushClipRect(min, max, true);
    const ImVec2 zeroA = toScreen({0.0f, fallback}), zeroB = toScreen({1.0f, fallback});
    drawList->AddLine(zeroA, zeroB, ImGui::GetColorU32(ImGuiCol_Border));
    for (size_t i = 0; i + 1 < line.size(); ++i) drawList->AddLine(toScreen(line[i]), toScreen(line[i + 1]), lineColor, 2.0f);
    for (size_t i = 0; i < keys.size(); ++i) {
        const bool hot = static_cast<int>(i) == nearest || static_cast<int>(i) == dragIndex;
        drawList->AddCircleFilled(toScreen(keys[i]), 4.5f, hot ? highlight : lineColor, 16);
        if (hot) {
            char label[48] = {};
            std::snprintf(label, sizeof(label), "%.0f%%  %g%s", keys[i].x * 100.0f, std::round(keys[i].z * 100.0f) / 100.0f, unit);
            drawList->AddText(ImVec2(min.x + ui::Scaled(6.0f), min.y + ui::Scaled(4.0f)), ImGui::ColorConvertFloat4ToU32(kPinLabel), label);
        }
    }
    drawList->PopClipRect();
    return changed;
}

// パラメータ 1 つの行。value を書き換えたら true。
bool ParamRow(const building::ParamDef& def, building::ParamValue& value) {
    const char* label = Text(def.label);
    const char* tooltip = TooltipText(def.tooltip);
    switch (def.type) {
        case building::ParamType::Float: {
            // 桁の幅が広い長さは対数のスライダーにする（手すりの太さも、棟の高さも同じ行で狙えるように）。角度はそのまま。
            static constexpr const char* kAngles[] = {"rotateX", "rotateY", "rotateZ", "rotation", "rotationVariation", "twist", "angle", "start", "tilt"};
            const bool angle = std::any_of(std::begin(kAngles), std::end(kAngles), [&](const char* name) { return std::strcmp(def.name, name) == 0; });
            const bool wide = !angle && (def.minValue > 0.0f ? def.maxValue / def.minValue >= 50.0f : def.maxValue >= 100.0f);
            return ui::PropertyFloat(label, &value.f, def.minValue, def.maxValue, def.defaultValue.f, tooltip,
                                     def.maxValue <= 1.0f || (def.minValue > 0.0f && def.minValue < 0.01f) ? "%.3f" : "%.2f",
                                     wide ? ImGuiSliderFlags_Logarithmic : ImGuiSliderFlags_None);
        }
        case building::ParamType::Int:
            return ui::PropertyInt(label, &value.i, static_cast<int>(def.minValue), static_cast<int>(def.maxValue), def.defaultValue.i, tooltip);
        case building::ParamType::Enum: {
            std::vector<const char*> items;
            for (const ui::LocalizedText& item : def.enumLabels) items.push_back(Text(item));
            return ui::PropertyCombo(label, &value.i, items.data(), static_cast<int>(items.size()), def.defaultValue.i, tooltip);
        }
        default: {
            // 頂点の並びは長くなるので、今の長さに余裕を足して取る。
            std::vector<char> text(value.text.size() + 1024);
            std::memcpy(text.data(), value.text.c_str(), value.text.size() + 1);
            if (!ui::PropertyTextInput(label, text.data(), text.size(), tooltip)) return false;
            value.text = text.data();
            return true;
        }
    }
}

}  // namespace

void Application::DestroyBuildingGraphEditor() {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    if (m.build.valid()) m.build.wait();
    m.preview.Destroy(m_device);
    m.canvas.Destroy();
}

// --- 開く・保存する --------------------------------------------------------------

void Application::OpenBuildingGraphEditor(const std::filesystem::path& path) {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    std::error_code ec;
    // モデルが持つパスと同じ書き方に揃える（反映する相手をパスで引くため）。
    std::filesystem::path target = std::filesystem::weakly_canonical(path, ec);
    if (ec) target = path;
    if (!m.path.empty() && m.path == target) {
        m.show = m.focus = true;
        return;
    }
    if (m.dirty) {
        m.show = m.focus = m.confirm = true;
        m.pendingPath = target;
        return;
    }
    LoadBuildingGraphEditor(target);
}

bool Application::LoadBuildingGraphEditor(const std::filesystem::path& path) {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    building::Graph graph;
    std::string error;
    const auto writeTime = WriteTime(path);
    if (!building::LoadGraph(path, graph, error)) {
        TG_LOG_ERROR(ui::Tr("建物グラフを開けません: %s（%s）", "Cannot open the building graph: %s (%s)"),
                     ToUtf8Display(path).c_str(), error.c_str());
        m_toasts.Push(ui::Tr("建物グラフを開けません", "Cannot open the building graph"), error);
        return false;
    }
    const bool same = path == m.path;
    m.path = path;
    m.graph = graph;
    m.saved = std::move(graph);
    m.writeTime = writeTime;
    m.changedOutside = false;
    m.history.Clear();
    m.loadedRevision = ++m.revision;
    m.canvas.OnLoad(same);
    m.loadModels = true;
    if (!same) {
        m.show = m.focus = true;
        m.lod = 0;
        m.stageNode = 0;
        m.built = {};
        m.previewFramed = false;
        m.previewAsset = {};
        m.preview.Destroy(m_device);  // 視点も戻る
    }
    UpdateBuildingGraphDirty();
    return true;
}

void Application::CloseBuildingGraphEditor() {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    m.show = m.focused = m.confirm = false;
    // シーンのモデルは、次の SyncVegetationModels が保存済みのファイルに合わせる。
    m.path.clear();
    m.pendingPath.clear();
    m.graph = m.saved = {};
    m.loadedRevision = ++m.revision;
    m.built = {};
    m.previewAsset = {};
    m.history.Clear();
    m.changedOutside = m.loadModels = m.createModel = false;
    UpdateBuildingGraphDirty();
}

bool Application::SaveBuildingGraphEditor() {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    if (!m.dirty) return true;
    if (!building::SaveGraph(m.path, m.graph)) {
        TG_LOG_ERROR(ui::Tr("建物グラフを保存できません: %s", "Cannot save the building graph: %s"), ToUtf8Display(m.path).c_str());
        m_toasts.Push(ui::Tr("建物グラフを保存できません", "Cannot save the building graph"),
                      ui::Tr("変更は未保存のまま保持しています", "The changes are kept unsaved"));
        return false;
    }
    const auto previousTime = std::exchange(m.writeTime, WriteTime(m.path));
    // 動かしただけのときは形が変わらないので、作り直させない。
    if (!BuildingEditorOwns(m.path))
        for (auto& asset : m_models)
            if (asset.path == m.path && asset.sourceTime == previousTime) asset.sourceTime = m.writeTime;
    m.saved = m.graph;
    m.changedOutside = false;
    m_assetRefresh = true;
    UpdateBuildingGraphDirty();
    TG_LOG_INFO(ui::Tr("建物グラフを保存しました: %s", "Saved the building graph: %s"), ToUtf8Display(m.path.filename()).c_str());
    return true;
}

// 別のシーンやルートへ移った。確認は済んでいるので、保存していない変更は捨てる。
void Application::ResetBuildingGraphEditorForScene() {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    if (m.path.empty()) return;
    m.confirm = false;
    if (!m_workspace.Contains(m.path) || (m.dirty && !LoadBuildingGraphEditor(m.path))) {
        CloseBuildingGraphEditor();
        return;
    }
    m.loadModels = true;
}

void Application::UpdateBuildingGraphDirty() {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    m.dirty = !m.path.empty() && !(m.graph == m.saved);
    const unsigned dirty = (m_sceneDirty & ~kDirtyBuildingGraph) | (m.dirty ? kDirtyBuildingGraph : 0u);
    if (dirty == m_sceneDirty) return;
    m_sceneDirty = dirty;
    UpdateWindowTitle();
}

void Application::CommitBuildingGraph(building::Graph&& changed, uint32_t editId) {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    if (changed == m.graph) return;
    m.history.Push(m.graph, editId);
    m.graph = std::move(changed);
    ++m.revision;
    UpdateBuildingGraphDirty();
}

void Application::StepBuildingGraphHistory(int step) {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    if (!(step < 0 ? m.history.Undo(m.graph) : m.history.Redo(m.graph))) return;
    ++m.revision;
    m.canvas.positionsDirty = true;
    UpdateBuildingGraphDirty();
}

void Application::NewBuildingGraph(const std::filesystem::path& directory, building::Graph (*make)()) {
    const auto path = m_workspace.UniquePath(directory, ui::Tr("新規建物グラフ", "New Building Graph"), ".tgbuilding");
    building::Graph graph = make();
    graph.name = ToUtf8Display(path.stem());
    // 位置は決めずに渡し、開いたときにノードの大きさを測って並べる（言語や文字の大きさで幅が変わるため）。
    for (building::Node& node : graph.nodes) node.pos[0] = node.pos[1] = 0.0f;
    if (path.empty() || !building::SaveGraph(path, graph)) {
        TG_LOG_ERROR(ui::Tr("グラフを作成できませんでした", "Could not create the graph"));
        return;
    }
    m_pendingAssetReveal = path;
    m_assetRefresh = true;
    OpenBuildingGraphEditor(path);
}

// --- 形の作成と反映 ----------------------------------------------------------------

bool Application::BuildingEditorOwns(const std::filesystem::path& path) const {
    const BuildingGraphEditorState& m = m_buildingGraphEditor;
    // 開いただけなら、モデルの形はファイルと同じ。
    return !m.path.empty() && m.revision != m.loadedRevision && path == m.path;
}

void Application::CreateBuildingModel() {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    renderer::ModelAsset asset;
    asset.path = m.path;
    asset.geometry = m.built.view.revision == m.revision ? m.built.geometry : renderer::BuildBuilding(m.graph, asset.error);
    if (!asset.geometry) {
        TG_LOG_ERROR(ui::Tr("建物グラフからモデルを作れません: %s", "Could not build a model from the building graph: %s"), asset.error.c_str());
        return;
    }
    renderer::MatchMaterialSlots(asset);
    asset.sourceTime = m.dirty ? std::filesystem::file_time_type{} : m.writeTime;
    asset.id = m_nextModelId++;
    asset.name = ToUtf8Display(m.path.stem());
    asset.assetPath = m_workspace.UniquePath(m.path.parent_path(), asset.name, ".tgmodel");
    asset.name = ToUtf8Display(asset.assetPath.stem());
    m_selectedModel = asset.id;
    m_modelLod = 0;
    TG_LOG_INFO(ui::Tr("建物グラフからモデルを作りました: %s", "Built a model from the building graph: %s"), asset.name.c_str());
    m_models.push_back(std::move(asset));
    m_pendingAssetsSave = true;
    m_assetRefresh = true;
    MarkDocumentChanged(false);
}

void Application::UpdateBuildingGraphEditor() {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    if (m.build.valid() && m.build.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        BuildingBuild built = m.build.get();
        // 別のグラフを開く前に始めたものは捨てる。
        if (built.view.revision >= m.loadedRevision && !m.path.empty()) m.built = std::move(built);
    }
    if (m.path.empty()) return;
    if (const double now = ImGui::GetTime(); now >= m.nextPoll) {
        m.nextPoll = now + kPollSeconds;
        const auto writeTime = WriteTime(m.path);
        if (writeTime != std::filesystem::file_time_type{} && writeTime != m.writeTime) {
            // 未保存の変更が無ければ読み直す。あれば編集中のものを残し、編集欄で知らせる。
            if (m.dirty) {
                m.writeTime = writeTime;
                m.changedOutside = true;
            } else if (!LoadBuildingGraphEditor(m.path)) {
                m.writeTime = writeTime;  // 書いている途中かもしれない。次に変わったときに読み直す
            }
        }
    }
    if (std::exchange(m.loadModels, false)) LoadModelsOfGraph(m.path);
    if (std::exchange(m.createModel, false)) CreateBuildingModel();

    // 見ている段階のノードが無くなっていたら、建物の出力へ戻す。
    if (const building::Node* stage = m.graph.FindNode(m.stageNode);
        stage == nullptr || m.stagePin >= static_cast<int>(stage->def->outputs.size())) {
        m.stageNode = 0;
        m.stagePin = 0;
    }
    BuildingView view{m.revision};
    if (m.show) {
        view.stageNode = m.stageNode;
        view.stagePin = m.stagePin;
        view.selectedNode = m.canvas.selectedNode;
    }
    const bool owns = BuildingEditorOwns(m.path);
    if (!m.build.valid() && (m.show ? m.built.view != view : owns && m.built.view.revision != m.revision)) {
        m.buildStart = std::chrono::steady_clock::now();
        const bool reuse = m.built.view.revision == m.revision;
        m.build = std::async(std::launch::async, [graph = m.graph, view, reuse, whole = reuse ? m.built : BuildingBuild{}] {
            return Build(graph, view, reuse ? &whole : nullptr);
        });
    }
    // シーンのモデルへの反映は、つまみを離してから。プレビューはドラッグ中も追う。
    if (owns && m.built.view.revision == m.revision && m.built.geometry) {
        for (auto& asset : m_models) {
            if (asset.path != m.path) continue;
            if (asset.geometry != m.built.geometry) {
                if (ImGui::IsAnyItemActive()) continue;
                const auto previousSlots = asset.materialSlots;
                asset.geometry = m.built.geometry;
                renderer::MatchMaterialSlots(asset);
                // スロットが増減したら、割り当ての並びも変わるので保存の対象にする。
                if (asset.materialSlots != previousSlots) MarkDocumentChanged(false);
                asset.error.clear();
                m_renderedModelThumbnails.erase(asset.id);
            }
            // 保存していない形なら時刻を消しておく。エディタを閉じると、保存済みのファイルから作り直される。
            asset.sourceTime = m.dirty ? std::filesystem::file_time_type{} : m.writeTime;
        }
    }

    if (!m.show) return;
    // 作れないグラフになっている間は、前の形を出しておく。
    const bool staged = m.built.view.stageNode != 0;
    const auto& shown = staged ? m.built.stage : m.built.geometry;
    m.previewAsset.error = staged ? m.built.stageError : m.built.error;
    // 曲線だけの段階では、面を出さずに曲線だけを見せる。
    const bool curvesOnly = !shown && !m.built.curves.empty();
    if (shown || curvesOnly) m.previewAsset.geometry = shown;
    if (curvesOnly) {
        m.previewAsset.error.clear();
        // 面がまだ無いうちは、曲線が入るように視点を合わせる。
        if (!m.preview.HasOutput() && !std::exchange(m.previewFramed, true)) {
            building::Vec3 low = m.built.curves.front().points.front(), high = low;
            for (const building::Curve& curve : m.built.curves) {
                for (const building::Vec3& p : curve.points) {
                    low = {std::min(low.x, p.x), std::min(low.y, p.y), std::min(low.z, p.z)};
                    high = {std::max(high.x, p.x), std::max(high.y, p.y), std::max(high.z, p.z)};
                }
            }
            const float radius = std::max(std::hypot(high.x - low.x, high.y - low.y, high.z - low.z) * 0.5f, 1.0f);
            renderer::Camera& camera = m.preview.GetCamera();
            camera.SetViewportSize(1, 1);
            camera.SetSceneRadius(radius);
            camera.Frame({(low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f, (low.z + high.z) * 0.5f}, radius);
        }
    }
    if (!m.previewAsset.geometry) return;
    // マテリアルはシーンのモデルから借りる。途中の段階ではスロットの並びが変わるので、名前で合わせる。
    m.previewAsset.path = m.path;
    m.previewAsset.materials.clear();
    m.previewAsset.materialSlots.clear();
    for (const auto& asset : m_models) {
        if (asset.path != m.path) continue;
        m.previewAsset.materials = asset.materials;
        m.previewAsset.materialSlots = asset.materialSlots;
        break;
    }
    renderer::MatchMaterialSlots(m.previewAsset);
    m.lod = std::clamp(m.lod, 0, static_cast<int>(m.previewAsset.geometry->lods.size()) - 1);
    m.preview.Prepare(m_device, m.previewAsset, m.lod, false, true);
    // 視点を保ったまま建物が大きくなっても、奥が切れないようにする。
    if (const auto& whole = m.built.geometry)
        m.preview.GetCamera().SetSceneRadius(std::max(std::hypot(whole->maximum.x - whole->minimum.x, whole->maximum.y - whole->minimum.y,
                                                                 whole->maximum.z - whole->minimum.z) * 0.5f, 0.01f));
}

void Application::RenderBuildingGraphPreview(ID3D12GraphicsCommandList* commandList) {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    if (!m.previewVisible || !m.previewAsset.geometry) return;
    m.preview.Render(m_device, m_pipelineCache, commandList, m.previewAsset, m_materialLibrary, m_textureLibrary,
                     m_renderer.GetEnvironment(), m_renderer.EnvironmentIntensity(), m_renderer.EffectiveLight(),
                     m_renderer.Exposure().Exposure(), m_renderer.Tonemap());
}

// --- 窓 --------------------------------------------------------------------------

void Application::DrawBuildingGraphEditor() {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    m.previewVisible = false;
    if (!m.show) {
        m.focused = false;
        return;
    }
    const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(ui::Scaled(1200.0f), ui::Scaled(780.0f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(mainViewport->Pos.x + ui::Scaled(200.0f), mainViewport->Pos.y + ui::Scaled(100.0f)),
                            ImGuiCond_FirstUseEver);
    if (!Headless()) {
        // グラフエディタと同じ出し方（DrawGraphPanel）。撮影のときはメインウィンドウの中に描く。
        ImGuiWindowClass windowClass;
        windowClass.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge;
        windowClass.ViewportFlagsOverrideClear = ImGuiViewportFlags_NoTaskBarIcon;
        windowClass.ParentViewportId = 0;
        ImGui::SetNextWindowClass(&windowClass);
    }
    if (m.focus) {
        ImGui::SetNextWindowFocus();
        m.focus = false;
    }
    std::string title = ui::Tr("建物グラフエディタ", "Building Graph Editor");
    if (!m.path.empty()) title += " - " + ToUtf8Display(m.path.stem()) + (m.dirty ? "*" : "");
    title += "###BuildingGraphEditor";
    // 余白を取らず、区画を 1 本の線で区切る（グラフエディタと同じ）。
    const ImVec2 panelPadding = ImGui::GetStyle().WindowPadding;
    bool open = true;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool visible = ImGui::Begin(title.c_str(), &open,
                                      ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
                                          (Headless() ? ImGuiWindowFlags_NoSavedSettings : ImGuiWindowFlags_None));
    ImGui::PopStyleVar();
    m.focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
    if (!open) {
        // 未保存のまま閉じるときは、確認の答えが出るまで開いておく。
        if (m.dirty) {
            m.confirm = true;
            m.pendingPath.clear();
        } else {
            CloseBuildingGraphEditor();
        }
    }
    if (!visible || !m.show) {
        ImGui::End();
        return;
    }
    if (m.path.empty()) {
        ImGui::SetCursorPos(ImVec2(ImGui::GetCursorPosX() + panelPadding.x, ImGui::GetCursorPosY() + panelPadding.y));
        ui::HintText("%s", ui::Tr("アセットブラウザで建物グラフ（.tgbuilding）を開くか、右クリックで作る",
                                  "Open a building graph (.tgbuilding) in the asset browser, or right-click there to create one"));
        ImGui::End();
        return;
    }

    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float grab = ui::Scaled(ui::kSplitterGrabWidth);
    const float minPanel = ui::TextScaled(340.0f), minCanvas = ui::Scaled(240.0f);
    const float maxCanvas = std::max(minCanvas, available.x - grab - minPanel);
    if (m.panelWidth <= 0.0f) m.panelWidth = ui::TextScaled(430.0f);
    float canvasWidth = std::clamp(available.x - grab - m.panelWidth, minCanvas, maxCanvas);

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::BeginChild("##buildingCanvas", ImVec2(canvasWidth, available.y), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    {
        BuildingCanvas canvas{m.graph, m.stageNode, m.stagePin};
        building::Graph changed;
        const GraphCanvasResult result = DrawGraphCanvas("buildingGraphCanvas", m.canvas, m.graph, m.focused, canvas, changed);
        // 開いたときに並べただけなら、未保存にしない。
        if (result.arranged && !m.dirty) m.saved = m.graph;
        if (result.moved || result.arranged) UpdateBuildingGraphDirty();
        if (result.edited) CommitBuildingGraph(std::move(changed), 0);
    }
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 0.0f));
    ImGui::EndChild();
    ImGui::SameLine();
    const float previousWidth = canvasWidth;
    ui::FlushSplitter("buildingSplitter", true, &canvasWidth, minCanvas, maxCanvas, available.y);
    if (canvasWidth != previousWidth) m.panelWidth = available.x - grab - canvasWidth;
    ImGui::SameLine();
    ImGui::PopStyleVar();

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, panelPadding.y));
    ImGui::BeginChild("##buildingPanel", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    const ImVec2 panel = ImGui::GetContentRegionAvail();
    DrawBuildingGraphPreview(ImVec2(std::floor(panel.x - panelPadding.x), std::floor(std::min(panel.x, panel.y * 0.5f))));
    ImGui::BeginChild("##buildingParams", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
    DrawBuildingGraphParams();
    ImGui::EndChild();
    ImGui::EndChild();

    DrawBuildingGraphConfirm();
    if (ImGui::GetActiveID() == 0) m.history.EndEdit();
    ImGui::End();
}

void Application::DrawBuildingGraphConfirm() {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    constexpr const char* kId = "###BuildingGraphConfirm";
    if (m.confirm && !ImGui::IsPopupOpen(kId)) ImGui::OpenPopup(kId);
    // このウィンドウの中央に出す（メインウィンドウの側に出すと、後ろに隠れることがある）。
    const ImVec2 position = ImGui::GetWindowPos(), size = ImGui::GetWindowSize();
    ImGui::SetNextWindowPos(ImVec2(position.x + size.x * 0.5f, position.y + size.y * 0.5f), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (!ImGui::BeginPopupModal(ui::Tr("未保存の建物グラフ###BuildingGraphConfirm", "Unsaved Building Graph###BuildingGraphConfirm"),
                                nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ui::HintText(ui::Tr("「%s」に未保存の変更があります。保存しますか？", "\"%s\" has unsaved changes. Save them?"),
                 ToUtf8Display(m.path.stem()).c_str());
    const auto proceed = [&] {
        m.confirm = false;
        ImGui::CloseCurrentPopup();
        const auto next = std::exchange(m.pendingPath, {});
        if (next.empty()) CloseBuildingGraphEditor();
        else LoadBuildingGraphEditor(next);
    };
    if (!m.confirm) ImGui::CloseCurrentPopup();  // シーンの切り替えなどで、確認が要らなくなった
    if (ui::Button(ui::Tr("保存", "Save"), ui::kWideButtonWidth) && SaveBuildingGraphEditor()) proceed();
    ImGui::SameLine();
    if (ui::Button(ui::Tr("保存しない", "Don't Save"), ui::kWideButtonWidth)) proceed();
    ImGui::SameLine();
    if (ui::Button(ui::Tr("キャンセル", "Cancel"), ui::kWideButtonWidth)) {
        m.confirm = false;
        m.pendingPath.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// --- プレビュー --------------------------------------------------------------------

void Application::DrawBuildingGraphPreview(const ImVec2& size) {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    if (size.x < 8.0f || size.y < 8.0f) return;
    m.previewVisible = true;
    const float side = std::min(size.x, size.y);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 min(std::floor(origin.x + (size.x - side) * 0.5f), origin.y), max(min.x + side, min.y + side);
    ImGui::SetCursorScreenPos(min);
    ImGui::SetNextItemAllowOverlap();  // 上に重ねる「出力に戻す」を押せるように
    ImGui::InvisibleButton("##buildingPreview", ImVec2(side, side), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
    const bool hovered = ImGui::IsItemHovered(), active = ImGui::IsItemActive();
    renderer::Camera& camera = m.preview.GetCamera();
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float rounding = ImGui::GetStyle().FrameRounding;
    drawList->AddRectFilled(min, max, ImGui::GetColorU32(ImGuiCol_FrameBg), rounding);
    if (m.previewAsset.geometry && m.preview.HasOutput())
        drawList->AddImageRounded(static_cast<ImTextureID>(m.preview.OutputHandle().ptr), min, max, ImVec2(0.0f, 0.0f),
                                  ImVec2(1.0f, 1.0f), IM_COL32_WHITE, rounding);

    // 曲線は面の手前に重ねる。始まりに点を付けて、向きと対応が分かるようにする。
    if (!m.built.curves.empty()) {
        const DirectX::XMMATRIX viewProjection = DirectX::XMMatrixMultiply(camera.ViewMatrix(), camera.ProjectionMatrix());
        const auto toScreen = [&](const building::Vec3& p, ImVec2& out) {
            DirectX::XMFLOAT4 clip;
            DirectX::XMStoreFloat4(&clip, DirectX::XMVector4Transform(DirectX::XMVectorSet(p.x, p.y, p.z, 1.0f), viewProjection));
            if (clip.w <= 1e-3f) return false;
            out = ImVec2(min.x + (clip.x / clip.w * 0.5f + 0.5f) * side, min.y + (0.5f - clip.y / clip.w * 0.5f) * side);
            return true;
        };
        const ImU32 color = ImGui::ColorConvertFloat4ToU32(kShapePin);
        drawList->PushClipRect(min, max, true);
        for (const building::Curve& curve : m.built.curves) {
            const size_t count = curve.points.size();
            for (size_t i = 0; i + (curve.closed ? 0 : 1) < count; ++i) {
                ImVec2 a, b;
                if (toScreen(curve.points[i], a) && toScreen(curve.points[(i + 1) % count], b)) drawList->AddLine(a, b, color, ui::Scaled(1.5f));
            }
            ImVec2 start;
            if (m.built.curves.size() <= 64 && toScreen(curve.points.front(), start)) drawList->AddCircleFilled(start, ui::Scaled(3.0f), color);
        }
        drawList->PopClipRect();
    }

    // 操作はモデルプレビューと同じ。曲線の点を掴んでいる間は、視点を動かさない。
    const ImGuiIO& io = ImGui::GetIO();
    const bool editing = EditBuildingPreviewCurve(min, ImVec2(side, side), hovered);
    if (active && !editing) {
        constexpr float kOrbitRadiansPerPixel = 0.006f;
        if (ImGui::IsMouseDown(ImGuiMouseButton_Middle) || io.KeyShift) camera.Pan(io.MouseDelta.x, io.MouseDelta.y);
        else camera.Orbit(io.MouseDelta.x * kOrbitRadiansPerPixel, io.MouseDelta.y * kOrbitRadiansPerPixel);
    }
    if (hovered) {
        camera.Zoom(io.MouseWheel);
        if (!WalkModeTakesKeys() && !io.WantTextInput && !io.KeyCtrl && !io.KeyShift && !io.KeyAlt) {
            if (ImGui::IsKeyPressed(ImGuiKey_F, false)) m.preview.FocusView();
            else if (ImGui::IsKeyPressed(ImGuiKey_A, false)) m.preview.FrameView();
        }
    }
    drawList->AddRect(min, max, ImGui::GetColorU32(ImGuiCol_Border), rounding, 0, ui::Scaled(1.0f));
    const ImVec2 corner(min.x + ui::Scaled(8.0f), min.y + ui::Scaled(8.0f));
    // 途中の段階を見ているときは、どのノードのどの出力かを左上に重ねる。押すと建物の出力へ戻る。
    if (const building::Node* stage = m.graph.FindNode(m.stageNode); stage != nullptr && m.stagePin < static_cast<int>(stage->def->outputs.size())) {
        char count[48] = {};
        if (m.built.view.stageNode == m.stageNode && m.built.view.stagePin == m.stagePin)
            std::snprintf(count, sizeof(count), ui::Tr("（形状 %zu）", " (%zu shapes)"), m.built.stageCount);
        const std::string label = NodeTitle(*stage) + " › " + Text(stage->def->outputs[static_cast<size_t>(m.stagePin)].label) + count +
                                  ui::Tr("  × 出力に戻す", "  × Back to Output") + "###buildingStage";
        ImGui::SetCursorScreenPos(corner);
        if (ImGui::Button(label.c_str())) m.stageNode = 0;
    } else if (m.build.valid() && std::chrono::steady_clock::now() - m.buildStart > std::chrono::milliseconds(500)) {
        // すぐ終わるときは出さない（編集のたびに点滅しないように）。
        drawList->AddText(corner, ImGui::GetColorU32(ImGuiCol_TextDisabled), ui::Tr("作成中…", "Building..."));
    }
    ImGui::SetCursorScreenPos(ImVec2(origin.x, max.y + ImGui::GetStyle().ItemSpacing.y));
    ImGui::Dummy(ImVec2(0.0f, 0.0f));
}

bool Application::EditBuildingPreviewCurve(const ImVec2& imageMin, const ImVec2& size, bool hovered) {
    using namespace DirectX;
    constexpr float kSnap = 0.1f;        // 位置を合わせる間隔（m）
    constexpr float kPickRadius = 9.0f;  // 点と線を掴める距離（px）
    constexpr float kEdgeOn = 0.08f;     // 面をこれより真横から見ていると、面の上の位置が決まらない

    BuildingGraphEditorState& m = m_buildingGraphEditor;
    const renderer::Camera& camera = m.preview.GetCamera();
    const auto release = [&] {
        if (m.curveIndex >= 0) m.history.EndEdit();
        m.curveIndex = -1;
    };
    const building::Node* node = m.graph.FindNode(m.canvas.selectedNode);
    building::CurveLayout layout;
    if (node == nullptr || !building::DescribeCurve(*node, layout)) {
        release();
        return false;
    }
    const uint64_t nodeId = node->id;
    if (m.curveNode != nodeId || m.curveIndex >= static_cast<int>(layout.handles.size()) || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) release();

    const auto edit = [&](uint32_t editId, const std::function<void(building::Node&)>& apply) {
        building::Graph changed = m.graph;
        apply(*changed.FindNode(nodeId));
        CommitBuildingGraph(std::move(changed), editId);
        building::DescribeCurve(*m.graph.FindNode(nodeId), layout);
    };
    const auto dragId = static_cast<uint32_t>(ImGui::GetID("##previewCurve"));

    const auto load = [](const building::Vec3& p) { return XMVectorSet(p.x, p.y, p.z, 0.0f); };
    const auto dot = [](XMVECTOR a, XMVECTOR b) { return XMVectorGetX(XMVector3Dot(a, b)); };
    const auto along = [&](XMVECTOR p, const building::Vec3& axis) { return dot(p, load(axis)); };
    const XMMATRIX viewProjection = XMMatrixMultiply(camera.ViewMatrix(), camera.ProjectionMatrix());
    const auto toScreen = [&](XMVECTOR p, ImVec2& out) {
        XMFLOAT4 clip;
        XMStoreFloat4(&clip, XMVector4Transform(XMVectorSetW(p, 1.0f), viewProjection));
        if (clip.w <= 1e-3f) return false;
        out = ImVec2(imageMin.x + (clip.x / clip.w * 0.5f + 0.5f) * size.x, imageMin.y + (0.5f - clip.y / clip.w * 0.5f) * size.y);
        return true;
    };
    const XMFLOAT3 eyePosition = camera.Position();
    const XMVECTOR eye = XMLoadFloat3(&eyePosition), normal = load(layout.normal);
    const auto rayTo = [&](const ImVec2& mouse) {
        const renderer::CameraBasis basis = camera.Basis();
        const float tanY = std::tan(camera.FovY() * 0.5f), tanX = tanY * size.x / size.y;
        const float x = (mouse.x - imageMin.x) / size.x * 2.0f - 1.0f, y = 1.0f - (mouse.y - imageMin.y) / size.y * 2.0f;
        return XMVector3Normalize(XMVectorAdd(XMLoadFloat3(&basis.forward), XMVectorAdd(XMVectorScale(XMLoadFloat3(&basis.right), x * tanX),
                                                                                       XMVectorScale(XMLoadFloat3(&basis.up), y * tanY))));
    };
    // point を通る描いた面の上で、マウスの指す位置。真横から見ているときや、遠くへ飛ぶときは false。
    const auto onPlane = [&](const ImVec2& mouse, XMVECTOR point, XMVECTOR& out) {
        const XMVECTOR ray = rayTo(mouse);
        const float slope = dot(ray, normal);
        if (std::abs(slope) < kEdgeOn) return false;
        const float distance = dot(XMVectorSubtract(point, eye), normal) / slope;
        if (distance <= 0.0f || distance > XMVectorGetX(XMVector3Length(XMVectorSubtract(point, eye))) * 8.0f) return false;
        out = XMVectorAdd(eye, XMVectorScale(ray, distance));
        return true;
    };
    // origin から axis へ伸びる直線の上で、マウスの線にいちばん近い所までの距離。
    const auto onAxis = [&](const ImVec2& mouse, XMVECTOR origin, XMVECTOR axis, float& out) {
        const XMVECTOR ray = rayTo(mouse), offset = XMVectorSubtract(origin, eye);
        const float b = dot(axis, ray), spread = 1.0f - b * b;
        if (spread < kEdgeOn * kEdgeOn) return false;
        out = (b * dot(ray, offset) - dot(axis, offset)) / spread;
        return true;
    };
    const auto snapped = [](float value) { return std::round(value / kSnap) * kSnap; };

    const ImVec2 mouse = ImGui::GetMousePos();
    const auto distanceTo = [&](const ImVec2& p) { return std::hypot(p.x - mouse.x, p.y - mouse.y); };

    // マウスにいちばん近い点と線。
    int hot = m.curveIndex;
    float lineT = -1.0f;
    XMVECTOR linePoint = XMVectorZero();
    if (hovered && hot < 0) {
        float best = kPickRadius;
        for (size_t i = 0; i < layout.handles.size(); ++i) {
            ImVec2 p;
            if (!toScreen(load(layout.handles[i].position), p) || distanceTo(p) >= best) continue;
            best = distanceTo(p);
            hot = static_cast<int>(i);
        }
        const size_t count = layout.line.size();
        for (size_t i = 0; hot < 0 && i + (layout.closed ? 0 : 1) < count; ++i) {
            const XMVECTOR from = load(layout.line[i]), to = load(layout.line[(i + 1) % count]);
            const float length = XMVectorGetX(XMVector3Length(XMVectorSubtract(to, from)));
            ImVec2 a, b;
            if (length < 1e-4f || !toScreen(from, a) || !toScreen(to, b)) continue;
            const float dx = b.x - a.x, dy = b.y - a.y;
            const float k = std::clamp(((mouse.x - a.x) * dx + (mouse.y - a.y) * dy) / std::max(dx * dx + dy * dy, 1e-3f), 0.0f, 1.0f);
            if (distanceTo(ImVec2(a.x + dx * k, a.y + dy * k)) >= best) continue;
            best = distanceTo(ImVec2(a.x + dx * k, a.y + dy * k));
            // 画面の上の割合ではなく、空間での位置を使う（奥行きのある線でずれない）。
            const XMVECTOR direction = XMVectorScale(XMVectorSubtract(to, from), 1.0f / length);
            float reach = k * length;
            onAxis(mouse, from, direction, reach);
            reach = std::clamp(reach, 0.0f, length);
            linePoint = XMVectorAdd(from, XMVectorScale(direction, reach));
            lineT = layout.along[i] + (layout.along[i + 1] - layout.along[i]) * reach / length;
        }
    }

    const bool shift = ImGui::GetIO().KeyShift && layout.lifts;
    const auto grab = [&](int index) {
        m.curveIndex = index;
        m.curveNode = nodeId;
        m.curveLift = shift;
        m.curveMoved = false;
        m.curveMouse = mouse;
        m.curveStart = layout.handles[static_cast<size_t>(index)].position;
    };
    bool used = m.curveIndex >= 0;
    if (hovered && !used) {
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && hot >= 0) {
            grab(hot);
            used = true;
        } else if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && lineT >= 0.0f) {
            // 足した点は、そのまま掴んで動かせる。
            const building::Point2 at{snapped(along(linePoint, layout.axisU)), snapped(along(linePoint, layout.axisV))};
            int added = -1;
            edit(dragId, [&](building::Node& target) { added = building::InsertCurvePoint(target, lineT, at); });
            if (added >= 0) {
                grab(added);
                hot = added;
            }
            used = true;
        } else if (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && hot >= 0 && layout.handles.size() > (layout.closed ? 3u : 2u)) {
            edit(0, [&](building::Node& target) { building::RemoveCurvePoint(target, hot); });
            hot = -1;
        }
    }

    bool blocked = false;
    if (m.curveIndex >= 0) {
        // 途中で Shift を押したり離したりしたら、そこから動かし直す。
        if (shift != m.curveLift) grab(m.curveIndex);
        const XMVECTOR start = load(m.curveStart);
        if (distanceTo(m.curveMouse) > 3.0f) m.curveMoved = true;
        const building::CurveHandle handle = layout.handles[static_cast<size_t>(m.curveIndex)];
        const int index = m.curveIndex;
        if (m.curveLift) {
            float from = 0.0f, to = 0.0f;
            blocked = !onAxis(m.curveMouse, start, normal, from) || !onAxis(mouse, start, normal, to);
            const float base = along(load(handle.position), layout.normal) - handle.height;
            const float height = snapped(dot(start, normal) - base + to - from);
            if (!blocked && m.curveMoved && std::abs(height - handle.height) > 1e-3f) {
                edit(dragId, [&](building::Node& target) { building::SetCurveHeight(target, index, height); });
            }
        } else {
            XMVECTOR from = start, to = start;
            blocked = !onPlane(m.curveMouse, start, from) || !onPlane(mouse, start, to);
            const XMVECTOR target = XMVectorAdd(start, XMVectorSubtract(to, from)), now = load(handle.position);
            const building::Point2 at{snapped(along(target, layout.axisU)), snapped(along(target, layout.axisV))};
            if (!blocked && m.curveMoved && (std::abs(at.x - along(now, layout.axisU)) > 1e-3f || std::abs(at.z - along(now, layout.axisV)) > 1e-3f)) {
                edit(dragId, [&](building::Node& changed) { building::MoveCurvePoint(changed, index, at); });
            }
        }
    }

    // 点と線。形はほかのスレッドで作るので、掴んでいる間も遅れないように線もここで描く。
    const ImU32 lineColor = ImGui::ColorConvertFloat4ToU32(kShapePin), highlight = ImGui::ColorConvertFloat4ToU32(kNodeTitle);
    const ImU32 edgeColor = ImGui::ColorConvertFloat4ToU32(kCanvasBg);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(imageMin, ImVec2(imageMin.x + size.x, imageMin.y + size.y), true);
    const size_t count = layout.line.size();
    for (size_t i = 0; i + (layout.closed ? 0 : 1) < count; ++i) {
        ImVec2 a, b;
        if (toScreen(load(layout.line[i]), a) && toScreen(load(layout.line[(i + 1) % count]), b))
            drawList->AddLine(a, b, lineT >= 0.0f ? highlight : lineColor, ui::Scaled(1.5f));
    }
    for (size_t i = 0; i < layout.handles.size(); ++i) {
        const building::CurveHandle& handle = layout.handles[i];
        const XMVECTOR position = load(handle.position);
        ImVec2 p, foot;
        if (!toScreen(position, p)) continue;
        const bool isHot = static_cast<int>(i) == hot;
        // 面から離れた点には、面までの線を引く。
        if (std::abs(handle.height) > 0.01f && toScreen(XMVectorSubtract(position, XMVectorScale(normal, handle.height)), foot)) {
            drawList->AddLine(foot, p, isHot ? highlight : lineColor, 1.0f);
        }
        drawList->AddCircleFilled(p, ui::Scaled(5.0f), edgeColor, 16);
        drawList->AddCircleFilled(p, ui::Scaled(4.0f), isHot ? highlight : lineColor, 16);
    }
    if (hot >= 0 && hot < static_cast<int>(layout.handles.size())) {
        const building::Vec3& p = layout.handles[static_cast<size_t>(hot)].position;
        char label[96] = {};
        if (blocked) std::snprintf(label, sizeof(label), "%s", ui::Tr("視点を回すと動かせます", "Orbit the view to move this point"));
        else std::snprintf(label, sizeof(label), ui::Tr("X %.1f　高さ %.1f　Z %.1f m", "X %.1f  Height %.1f  Z %.1f m"), p.x, p.y, p.z);
        const ImVec2 textSize = ImGui::CalcTextSize(label), pad = ImGui::GetStyle().FramePadding;
        const ImVec2 at(imageMin.x + ui::Scaled(8.0f), imageMin.y + size.y - textSize.y - pad.y * 2.0f - ui::Scaled(8.0f));
        drawList->AddRectFilled(at, ImVec2(at.x + textSize.x + pad.x * 2.0f, at.y + textSize.y + pad.y * 2.0f), edgeColor, 3.0f);
        drawList->AddText(ImVec2(at.x + pad.x, at.y + pad.y), highlight, label);
    }
    drawList->PopClipRect();
    return used;
}

// --- パラメータ --------------------------------------------------------------------

void Application::DrawBuildingNodeParams(const building::Node& node) {
    BuildingGraphEditorState& m = m_buildingGraphEditor;
    building::Graph changed = m.graph;
    building::Node& target = *changed.FindNode(node.id);
    bool edited = false;
    ImGui::PushID(static_cast<int>(node.id));

    // 敷地の頂点・断面・曲線は図で編集する。数値は下の欄で直せる。
    const bool curve = IsType(node, "lot.curve"), sweep = IsType(node, "shape.sweep"), draw = IsType(node, "curve.draw");
    std::string help = Text(node.def->tooltip);
    if (curve || sweep || draw || IsType(node, "lot.polygon")) {
        PointView view;
        view.label = ui::Tr("正面", "Front");
        if (curve) view.smooth = std::max(Param(node, "segments").i, 1);
        if (sweep) {
            view.profile = true;
            view.open = Param(node, "closed").i != 0;
            view.label = ui::Tr("← 内側　外側 →", "< Inside   Outside >");
        }
        if (draw) {
            const int plane = Param(node, "plane").i;
            view.profile = plane != 0;
            view.open = Param(node, "closed").i == 0;
            view.smooth = Param(node, "shape").i == 0 ? std::max(Param(node, "segments").i, 1) : 0;
            if (plane == 1) view.label = ui::Tr("← 左　右 →", "< Left   Right >");
            else if (plane == 2) view.label = ui::Tr("← 奥　手前 →", "< Back   Front >");
        }
        help += ui::Tr("\n\n点をドラッグ: 動かす / 線をダブルクリック: 点を足す / 点を右クリック: 消す",
                       "\n\nDrag a point: move / Double-click the line: add a point / Right-click a point: remove");
        if (view.open) help += ui::Tr("\n空いた所をダブルクリック: 端を延ばす", "\nDouble-click empty space: extend the end");
        if (!sweep) help += ui::Tr("\n上のプレビューでも点を動かせる", "\nPoints can also be moved in the preview above");
        if (draw) help += ui::Tr("。Shift + ドラッグ: 面から離す（うねり）", ". Shift + drag: move off the plane (Undulation)");
        ui::SectionHeader(Text(node.def->label), help.c_str());
        std::string& text = building::Graph::Param(target, sweep ? "profile" : "points")->text;
        std::vector<building::Point2> points = building::ParsePoints(text);
        if (EditPoints(points, view, m.pointsExtent, m.pointsCenter, m.pointsIndex)) {
            if (sweep) text = building::FormatPoints(points);
            else building::SetCurvePoints(target, points);  // うねりは点と一緒に動く
            edited = true;
        }
    } else {
        ui::SectionHeader(Text(node.def->label), help.c_str());
    }

    if (ui::BeginPropertyTable("buildingNodeRows")) {
        char name[128];
        std::snprintf(name, sizeof(name), "%s", node.name.c_str());
        if (ui::PropertyTextInput(ui::Tr("名前", "Name"), name, sizeof(name),
                                  ui::Tr("グラフの見出しに出す名前。空なら種類の名前", "Shown as the node's title. Leave empty to use the node type"))) {
            target.name = name;
            edited = true;
        }
        for (size_t i = 0; i < node.def->params.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            edited |= ParamRow(node.def->params[i], target.params[i]);
            ImGui::PopID();
        }
        if (node.def->usesSeed)
            edited |= ui::PropertyInt(ui::Tr("シード", "Seed"), &target.seedOffset, 0, 999, 0,
                                      ui::Tr("このノードだけ乱数を変える", "Changes the randomness of this node only"));
        ui::EndPropertyTable();
    }

    // 線に沿った変化: 曲線のうねりと、通す断面の太さ。
    if (draw || IsType(node, "surface.sweep")) {
        const char* param = draw ? "heights" : "scales";
        const building::ParamDef& def = node.def->params[static_cast<size_t>(node.def->FindParam(param))];
        ui::SectionHeader(Text(def.label), ui::Tr("左が線の始まり、右が終わり\nダブルクリック: 点を足す / ドラッグ: 動かす / 右クリック: 消す",
                                                  "Left is the start of the line, right is the end\nDouble-click: add a point / Drag: move / Right-click: remove"));
        std::string& text = building::Graph::Param(target, param)->text;
        std::vector<building::Point2> keys = building::ParsePoints(text);
        if (EditRamp(keys, draw && Param(node, "closed").i == 1, draw ? 0.0f : 1.0f, draw ? -1000.0f : 0.0f, draw ? 0.1f : 0.05f,
                     draw ? " m" : ui::Tr(" 倍", "x"), m.rampLow, m.rampHigh, m.rampIndex)) {
            text = building::FormatPoints(keys);
            edited = true;
        }
    }
    ImGui::PopID();
    if (edited) CommitBuildingGraph(std::move(changed), static_cast<uint32_t>(ImGui::GetActiveID()));
}

void Application::DrawBuildingGraphParams() {
    BuildingGraphEditorState& m = m_buildingGraphEditor;

    // ノードや枠を選んでいる間はその値を触りたいので、一番上に出す。
    if (const building::Node* node = m.graph.FindNode(m.canvas.selectedNode)) {
        DrawBuildingNodeParams(*node);
    } else if (const building::NodeGroup* group = m.graph.FindGroup(m.canvas.selectedGroup)) {
        ui::SectionHeader(ui::Tr("枠", "Group"),
                          ui::Tr("ダブルクリック: 畳む / 開く。見出しを掴むと中のノードごと動く\nDelete: 枠だけを消す（ノードは残る）",
                                 "Double-click: collapse / expand. Drag the title to move the nodes inside\nDelete: removes only the group (the nodes stay)"));
        ImGui::PushID(static_cast<int>(group->id));
        if (ui::BeginPropertyTable("buildingGroupRows")) {
            char name[128];
            std::snprintf(name, sizeof(name), "%s", group->name.c_str());
            if (ui::PropertyTextInput(ui::Tr("名前", "Name"), name, sizeof(name))) {
                building::Graph changed = m.graph;
                changed.FindGroup(group->id)->name = name;
                CommitBuildingGraph(std::move(changed), 0);
            }
            const auto count = std::count_if(m.graph.nodes.begin(), m.graph.nodes.end(), [&](const auto& item) { return item.group == m.canvas.selectedGroup; });
            ui::PropertyValue(ui::Tr("ノードの数", "Nodes"), "%d", static_cast<int>(count));
            ui::EndPropertyTable();
        }
        const building::NodeGroup* current = m.graph.FindGroup(m.canvas.selectedGroup);
        if (ui::Button(current->collapsed ? ui::Tr("枠を開く", "Expand Group") : ui::Tr("枠を畳む", "Collapse Group"), ui::kWideButtonWidth))
            m.canvas.toggleGroup = current->id;
        ImGui::PopID();
    }

    ui::SectionHeader(ui::Tr("プレビュー", "Preview"),
                      ui::Tr("左ドラッグ: 回転 / 中・Shift+左ドラッグ: パン / ホイール: ズーム\nプレビュー上で F: 中央へフォーカス / A: 全体表示\n"
                             "グラフの出力ピンをクリック: その段階を出す\nマテリアルは、このグラフから作ったモデルのものを使う",
                             "Left-drag: orbit / Middle or Shift+left-drag: pan / Wheel: zoom\nOver the preview, F: focus center / A: frame all\n"
                             "Click an output pin in the graph: show that stage\nUses the materials of the model built from this graph"));
    if (!m.previewAsset.error.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::ErrorColor());
        ImGui::TextWrapped("%s", m.previewAsset.error.c_str());
        ImGui::PopStyleColor();
    }
    if (m.previewAsset.geometry && ui::BeginPropertyTable("buildingPreviewRows")) {
        const renderer::ModelGeometry& geometry = *m.previewAsset.geometry;
        if (geometry.lods.size() > 1)
            ui::PropertyInt("LOD", &m.lod, 0, static_cast<int>(geometry.lods.size()) - 1, 0,
                            ui::Tr("プレビューに出す段。0 が最も詳細。保存しない", "Level shown in the preview. 0 is the most detailed. Not saved"));
        std::string triangles;
        for (const renderer::ModelLod& lod : geometry.lods) triangles += (triangles.empty() ? "" : " / ") + std::to_string(lod.triangles);
        ui::PropertyValue(ui::Tr("三角形数", "Triangles"), "%s", triangles.c_str());
        ui::PropertyValue(ui::Tr("寸法 X / Y / Z", "Size X / Y / Z"), "%.2f / %.2f / %.2f m", geometry.maximum.x - geometry.minimum.x,
                          geometry.maximum.y - geometry.minimum.y, geometry.maximum.z - geometry.minimum.z);
        ui::EndPropertyTable();
    }

    ui::SectionHeader(ui::Tr("グラフ", "Graph"),
                      ui::Tr("背景を右クリック: ノードを足す、並べ直す\nピンをドラッグ: 繋ぐ（空白に落とすとノードを足して繋ぐ）\n"
                             "中ドラッグ: 移動 / ホイール: 拡大縮小 / A: 全体を表示\nG: 選んだノードを枠にまとめる / 枠をダブルクリック: 畳む・開く\n"
                             "Delete: 消す / Ctrl+C・V・D: コピー・貼り付け・複製\nCtrl+Z・Y: 元に戻す・やり直す / Ctrl+S: 保存",
                             "Right-click the background: add or arrange nodes\nDrag a pin: connect (drop on empty space to add and connect a node)\n"
                             "Middle drag: pan / Wheel: zoom / A: show all\nG: group the selected nodes / Double-click a group: collapse, expand\n"
                             "Delete: remove / Ctrl+C, V, D: copy, paste, duplicate\nCtrl+Z, Y: undo, redo / Ctrl+S: save"));
    if (m.changedOutside) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::WarnColor());
        ImGui::TextWrapped("%s", ui::Tr("ファイルがほかで書き換えられています。保存すると上書きします",
                                        "The file was changed elsewhere. Saving overwrites it"));
        ImGui::PopStyleColor();
    }
    if (ui::BeginPropertyTable("buildingGraphRows")) {
        ui::PropertyValue(ui::Tr("ファイル", "File"), "%s", ToUtf8Display(m.path.filename()).c_str());
        ui::PropertyLabelEmpty("##saveButtons");
        ImGui::BeginDisabled(!m.dirty);
        if (ui::Button(ui::Tr("保存", "Save"))) SaveBuildingGraphEditor();
        ImGui::SetItemTooltip("Ctrl+S");
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!m.history.CanUndo());
        if (ui::Button(ui::Tr("元に戻す", "Undo"))) StepBuildingGraphHistory(-1);
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(!m.history.CanRedo());
        if (ui::Button(ui::Tr("やり直す", "Redo"))) StepBuildingGraphHistory(1);
        ImGui::EndDisabled();
        ui::PropertyEnd();

        int seed = static_cast<int>(std::min(m.graph.seed, 99999u));
        if (ui::PropertyInt(ui::Tr("シード", "Seed"), &seed, 0, 99999, 0,
                            ui::Tr("グラフ全体の乱数の種。高さのばらつきや、明かりの点く窓が変わる",
                                   "Random seed of the whole graph. Changes height variations and which windows are lit"))) {
            building::Graph changed = m.graph;
            changed.seed = static_cast<uint32_t>(std::max(seed, 0));
            CommitBuildingGraph(std::move(changed), static_cast<uint32_t>(ImGui::GetActiveID()));
        }
        ui::EndPropertyTable();
    }

    // --- モデル ---
    std::vector<uint64_t> baked;
    const renderer::ModelAsset* model = nullptr;
    int count = 0;
    for (const auto& asset : m_models) {
        if (asset.path != m.path) continue;
        if (count++ == 0) model = &asset;
        if (asset.impostor.baked) baked.push_back(asset.id);
    }
    ui::SectionHeader(ui::Tr("モデル", "Model"),
                      ui::Tr("シーンに置くのは、グラフから作ったモデル（.tgmodel）。マテリアルとインポスターはモデルが持つ。\n"
                             "「マテリアル」ノードの名前ごとにスロットができ、割り当ては名前で決まる。\n"
                             "グラフの変更は、開いているシーンのモデルにすぐ反映される。インポスターは自動では変わらないので、形を決めたら作り直す",
                             "Scenes use the model (.tgmodel) built from the graph. Materials and impostors belong to the model.\n"
                             "Each name in the Material nodes becomes a slot, and assignments follow the name.\n"
                             "Graph changes show up in the open scene right away. Impostors do not follow, so rebake them once the shape is settled"));
    if (model != nullptr && model->geometry && ui::BeginPropertyTable("buildingModelRows")) {
        if (count > 1) ui::PropertyValue(ui::Tr("モデル", "Models"), ui::Tr("%d 個", "%d"), count);
        for (size_t i = 0; i < model->geometry->slots.size(); ++i) {
            const compositor::MaterialAsset* material = i < model->materials.size() ? m_materialLibrary.Find(model->materials[i]) : nullptr;
            ui::PropertyValue(model->geometry->slots[i].c_str(), "%s", material != nullptr ? material->name.c_str() : ui::Tr("（未設定）", "(Not set)"));
        }
        ui::EndPropertyTable();
    }
    if (model == nullptr) {
        ImGui::BeginDisabled(!m.built.geometry || m.built.view.revision != m.revision);
        if (ui::Button(ui::Tr("モデルを作る", "Create Model"), ui::kWideButtonWidth)) m.createModel = true;
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", ui::Tr("シーンに置くモデルを、グラフと同じフォルダに作る", "Creates a model to place in scenes, next to the graph"));
        return;
    }
    if (ui::Button(ui::Tr("モデルを開く", "Open Model"), ui::kWideButtonWidth)) {
        m_selectedModel = model->id;
        m_modelLod = 0;
        m_showModelPreview = true;
    }
    ImGui::SetItemTooltip("%s", ui::Tr("モデルプレビューを開く。マテリアルの割り当てとインポスターの作成はそこで行う",
                                       "Opens Model Preview, where materials are assigned and impostors are baked"));
    ImGui::SameLine();
    ImGui::BeginDisabled(baked.empty() || !m_pendingImpostorBakes.empty());
    if (ui::Button(ui::Tr("インポスターを作り直す", "Rebake Impostors"), ui::kWideButtonWidth * 1.4f)) m_pendingImpostorBakes = baked;
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", baked.empty() ? ui::Tr("インポスターを作ったモデルが無い。最初の 1 回はモデルプレビューで作る",
                                                       "No model has an impostor yet. Bake the first one in Model Preview")
                                              : ui::Tr("このグラフのモデルのうち、インポスターがあるものを今の形で作り直す",
                                                       "Rebakes the models of this graph that already have an impostor, using the current shape"));
}

}  // namespace tg
