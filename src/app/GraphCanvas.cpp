#include "app/GraphCanvas.h"

#include "ui/UiStyle.h"

#include <imgui-node-editor/imgui_node_editor.h>

#include <algorithm>
#include <cmath>

namespace ed = ax::NodeEditor;

namespace tg::graphui {
namespace {

constexpr uint64_t kPinIdBase = 1ull << 40;

// 既定の枠は地と同じ色にして見せない。
constexpr ImVec4 kNodeBorder = {0.102f, 0.102f, 0.102f, 1.0f};
// 選択とホバーの枠は配色のアクセント（#96A3AD）。
constexpr ImVec4 kAccent = {0.59f, 0.64f, 0.68f, 1.0f};
// 余白は上下左右とも同じ幅。ピンの丸は中身の端に置き、ラベルは丸の中心からこれだけ離す。
constexpr float kNodePadding = 14.0f;
constexpr float kPinLabelOffset = 12.0f;
constexpr float kPinRadius = 4.3f;

// キャンバスの背景。無地の上に、拡大率に合わせて間引いた点を並べる。ed::Begin の直後に呼ぶ。
void DrawCanvasDots(const ImVec2& screenMin, const ImVec2& screenMax) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 canvasMin = ed::ScreenToCanvas(screenMin);
    const ImVec2 canvasMax = ed::ScreenToCanvas(screenMax);
    constexpr float kBaseSpacing = 24.0f;
    const ImU32 dotColor = ImGui::ColorConvertFloat4ToU32(kCanvasDot);

    ed::Suspend();
    drawList->PushClipRect(screenMin, screenMax, true);
    drawList->AddRectFilled(screenMin, screenMax, ImGui::ColorConvertFloat4ToU32(kCanvasBg));
    const ImVec2 origin = ed::CanvasToScreen(ImVec2(0.0f, 0.0f));
    const ImVec2 step = ed::CanvasToScreen(ImVec2(kBaseSpacing, 0.0f));
    const float screenSpacing = std::max(1.0f, std::abs(step.x - origin.x));
    const float spacing = kBaseSpacing * std::max(1.0f, std::ceil(12.0f / screenSpacing));
    const float startX = std::floor(std::min(canvasMin.x, canvasMax.x) / spacing) * spacing;
    const float endX = std::ceil(std::max(canvasMin.x, canvasMax.x) / spacing) * spacing;
    const float startY = std::floor(std::min(canvasMin.y, canvasMax.y) / spacing) * spacing;
    const float endY = std::ceil(std::max(canvasMin.y, canvasMax.y) / spacing) * spacing;
    for (float y = startY; y <= endY; y += spacing) {
        for (float x = startX; x <= endX; x += spacing) {
            const ImVec2 screen = ed::CanvasToScreen(ImVec2(x, y));
            if (screen.x < screenMin.x || screen.x > screenMax.x || screen.y < screenMin.y || screen.y > screenMax.y) continue;
            drawList->AddRectFilled(ImVec2(screen.x - 1.0f, screen.y - 1.0f), ImVec2(screen.x + 1.0f, screen.y + 1.0f), dotColor);
        }
    }
    drawList->PopClipRect();
    ed::Resume();
}

constexpr float kMark = 10.0f;
constexpr float kMarkGap = 6.0f;
constexpr float kSubtitleScale = 0.85f;  // 補助の情報なので、文字は一回り小さくする
constexpr float kFooterScale = 0.8f;

float PinRowHeight() {
    return std::max(20.0f, ImGui::GetTextLineHeight() + 4.0f);
}

ImVec2 SmallTextSize(const std::string& text, float scale) {
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * scale);
    const ImVec2 size = ImGui::CalcTextSize(text.c_str());
    ImGui::PopFont();
    return size;
}

// いまのフォントで width に収まる長さに切り、切ったら末尾に … を付ける。UTF-8 の文字の途中では切らない。
std::string FitText(const std::string& text, float width) {
    if (ImGui::CalcTextSize(text.c_str()).x <= width + 0.5f) return text;
    const char* const ellipsis = "…";
    const float available = width - ImGui::CalcTextSize(ellipsis).x;
    std::string result = text;
    while (!result.empty() && ImGui::CalcTextSize(result.c_str()).x > available) {
        while (!result.empty() && (static_cast<unsigned char>(result.back()) & 0xC0) == 0x80) result.pop_back();
        if (!result.empty()) result.pop_back();
    }
    return result + ellipsis;
}

// 中身の幅。最小幅・見出し・ピンの行（入力と出力のラベルが重ならない幅）のうち一番広いもの。
// 前のフレームの大きさは使わない（出力のラベルを右に揃えるので、使うと幅が縮まなくなる）。
float ContentWidth(const NodeView& node) {
    float width = std::max(ui::TextScaled(150.0f), kMark + kMarkGap + ImGui::CalcTextSize(node.title.c_str()).x);
    // 補助の 1 行は、少しだけノードを広げてよい。それより長ければ末尾を省く（FitText）。
    if (!node.subtitle.empty()) {
        width = std::max(width, std::min(SmallTextSize(node.subtitle, kSubtitleScale).x, ui::TextScaled(190.0f)));
    }
    const size_t rows = std::max(node.inputs.size(), node.outputs.size());
    for (size_t row = 0; row < rows; ++row) {
        float rowWidth = 0.0f;
        if (row < node.inputs.size()) rowWidth += kPinLabelOffset + ImGui::CalcTextSize(node.inputs[row].label.c_str()).x;
        if (row < node.outputs.size()) rowWidth += ImGui::CalcTextSize(node.outputs[row].label.c_str()).x + kPinLabelOffset + 12.0f;
        width = std::max(width, rowWidth);
    }
    if (node.showThumbnail) width = std::max(width, ui::Scaled(ui::kNodeThumbnail));
    return width;
}

}  // namespace

uint64_t MakePinId(uint64_t node, bool output, int index) {
    return kPinIdBase | (node << 8) | (output ? 0x80ull : 0ull) | static_cast<uint64_t>(index & 0x7F);
}

PinRef DecodePin(uint64_t id) {
    PinRef pin;
    pin.node = (id & ~kPinIdBase) >> 8;
    pin.output = (id & 0x80ull) != 0;
    pin.index = static_cast<int>(id & 0x7Full);
    return pin;
}

void BeginCanvas(const char* id, const ImVec2& size) {
    const ImVec2 screenMin = ImGui::GetCursorScreenPos();
    // 背景と格子は自前で描く（DrawCanvasDots）。選択とホバーの枠は ed::End で描かれるので、エディタ全体に掛ける。
    ed::PushStyleColor(ed::StyleColor_Bg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ed::PushStyleColor(ed::StyleColor_Grid, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ed::PushStyleColor(ed::StyleColor_HovNodeBorder, ImVec4(kAccent.x, kAccent.y, kAccent.z, 0.6f));
    ed::PushStyleColor(ed::StyleColor_SelNodeBorder, kAccent);
    ed::Begin(id, size);
    DrawCanvasDots(screenMin, ImVec2(screenMin.x + size.x, screenMin.y + size.y));
}

void EndCanvas() {
    ed::End();
    ed::PopStyleColor(4);
}

ImVec2 MeasureNode(const NodeView& node) {
    // DrawNode の行の並びと同じ順に足す。行の間には ItemSpacing が入る。
    const float spacing = ImGui::GetStyle().ItemSpacing.y;
    float height = ImGui::GetTextLineHeight() + spacing;  // 見出し
    if (!node.subtitle.empty()) height += SmallTextSize(node.subtitle, kSubtitleScale).y + spacing;
    height += 4.0f;
    const size_t rows = std::max(node.inputs.size(), node.outputs.size());
    if (rows > 0) height += spacing + PinRowHeight() * static_cast<float>(rows);
    if (node.showThumbnail) height += spacing * 2.0f + 6.0f + ui::Scaled(ui::kNodeThumbnail);
    if (!node.footer.empty()) height += spacing * 2.0f + 4.0f + SmallTextSize(node.footer, kFooterScale).y;
    return ImVec2(ContentWidth(node) + kNodePadding * 2.0f, height + kNodePadding * 2.0f);
}

void DrawGroupFrame(uint64_t editorId, const std::string& title, const ImVec2& min, const ImVec2& max) {
    const float headerHeight = ImGui::GetTextLineHeight() + ImGui::GetStyle().ItemSpacing.y;
    const ImVec2 size(std::floor(max.x - min.x - kNodePadding * 2.0f), std::floor(max.y - min.y - kNodePadding * 2.0f - headerHeight));
    const ed::NodeId id(editorId);
    ed::SetNodePosition(id, min);
    ed::SetGroupSize(id, size);
    ed::PushStyleVar(ed::StyleVar_NodePadding, ImVec4(kNodePadding, kNodePadding, kNodePadding, kNodePadding));
    ed::PushStyleVar(ed::StyleVar_NodeRounding, 6.0f);
    ed::PushStyleVar(ed::StyleVar_NodeBorderWidth, 1.0f);
    ed::PushStyleVar(ed::StyleVar_SelectedNodeBorderWidth, 1.8f);
    // 中の範囲を示す線は出さない（外の縁だけにする）。
    ed::PushStyleVar(ed::StyleVar_GroupBorderWidth, 0.0f);
    ed::PushStyleColor(ed::StyleColor_NodeBg, kGroupBg);
    ed::PushStyleColor(ed::StyleColor_NodeBorder, kGroupBorder);
    ed::PushStyleColor(ed::StyleColor_GroupBg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ed::BeginNode(id);
    ImGui::PushID(static_cast<int>(editorId));
    ImGui::TextColored(kNodeTitle, "%s", title.c_str());
    ed::Group(size);
    ImGui::PopID();
    ed::EndNode();
    ed::PopStyleColor(3);
    ed::PopStyleVar(5);
}

void DrawNode(const NodeView& node) {
    const float width = ContentWidth(node);
    const size_t rows = std::max(node.inputs.size(), node.outputs.size());
    const float thumbnail = ui::Scaled(ui::kNodeThumbnail);
    const ImVec4 background = node.group ? kGroupNodeBg : kNodeBg;

    ed::PushStyleVar(ed::StyleVar_NodePadding, ImVec4(kNodePadding, kNodePadding, kNodePadding, kNodePadding));
    ed::PushStyleVar(ed::StyleVar_NodeRounding, 6.0f);
    ed::PushStyleVar(ed::StyleVar_NodeBorderWidth, node.error ? 2.0f : 1.0f);
    ed::PushStyleVar(ed::StyleVar_SelectedNodeBorderWidth, 1.8f);
    ed::PushStyleColor(ed::StyleColor_NodeBg, background);
    ed::PushStyleColor(ed::StyleColor_NodeBorder, node.error   ? ImGui::ColorConvertU32ToFloat4(ui::ErrorColor())
                                                  : node.group ? kGroupBorder
                                                               : kNodeBorder);

    ed::BeginNode(ed::NodeId(node.id));
    ImGui::PushID(static_cast<int>(node.id));
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const float rowStartX = ImGui::GetCursorPosX();
    // 中身の左右の端（ピンの丸を置く所）と、ノードの左右の縁（リンクの端）。
    const float contentLeftX = ImGui::GetCursorScreenPos().x;
    const float contentRightX = contentLeftX + width;
    const float nodeLeftX = contentLeftX - kNodePadding;
    const float nodeRightX = contentRightX + kNodePadding;

    // 見出し: カテゴリの色の印と名前。
    {
        const ImVec2 min = ImGui::GetCursorScreenPos();
        const float textHeight = ImGui::GetTextLineHeight();
        const float offsetY = (textHeight - kMark) * 0.5f;
        drawList->AddRectFilled(ImVec2(min.x, min.y + offsetY), ImVec2(min.x + kMark, min.y + offsetY + kMark),
                                ImGui::ColorConvertFloat4ToU32(node.mark), 2.0f);
        ImGui::Dummy(ImVec2(kMark, textHeight));
        ImGui::SameLine(0.0f, kMarkGap);
        ImGui::TextColored(kNodeTitle, "%s", node.title.c_str());
    }
    if (!node.subtitle.empty()) {
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * kSubtitleScale);
        ImGui::TextColored(kPinLabel, "%s", FitText(node.subtitle, width).c_str());
        ImGui::PopFont();
    }
    ImGui::Dummy(ImVec2(width, 4.0f));

    // ピン。入力は左、出力は右に、同じ行へ並べる。繋がっていれば丸を塗り、いなければ中抜きにする。
    const float rowHeight = PinRowHeight();
    const auto pinId = [&](const PinView& pin, bool output, int index) {
        return ed::PinId(pin.pinId != 0 ? pin.pinId : MakePinId(node.id, output, index));
    };
    const auto drawCircle = [&](const ImVec2& center, const ImVec4& color, bool filled) {
        if (filled) {
            drawList->AddCircleFilled(center, kPinRadius, ImGui::ColorConvertFloat4ToU32(color), 16);
        } else {
            drawList->AddCircleFilled(center, kPinRadius, ImGui::ColorConvertFloat4ToU32(background), 16);
            drawList->AddCircle(center, kPinRadius, ImGui::ColorConvertFloat4ToU32(color), 16, 1.6f);
        }
    };
    for (size_t row = 0; row < rows; ++row) {
        const int index = static_cast<int>(row);
        const float rowY = ImGui::GetCursorPosY();
        const float rowScreenY = ImGui::GetCursorScreenPos().y;
        const float textY = rowY + (rowHeight - ImGui::GetTextLineHeight()) * 0.5f;
        if (row < node.inputs.size()) {
            ed::BeginPin(pinId(node.inputs[row], false, index), ed::PinKind::Input);
            const ImVec2 center(contentLeftX, rowScreenY + rowHeight * 0.5f);
            // リンクの端は縁の上の 1 点。縁と丸の間には何も描かない。
            const ImVec2 pivot(nodeLeftX, center.y);
            ed::PinPivotRect(pivot, pivot);
            drawCircle(center, node.inputs[row].color, node.inputs[row].filled);
            ImGui::SetCursorPos(ImVec2(rowStartX + kPinLabelOffset, textY));
            ImGui::TextColored(kPinLabel, "%s", node.inputs[row].label.c_str());
            // 縁から丸を経てラベルの右端までを掴める範囲にする。
            ed::PinRect(ImVec2(nodeLeftX - kPinRadius, rowScreenY), ImVec2(ImGui::GetItemRectMax().x, rowScreenY + rowHeight));
            ed::EndPin();
        }
        if (row < node.outputs.size()) {
            const char* label = node.outputs[row].label.c_str();
            ImGui::SetCursorPos(ImVec2(rowStartX + width - kPinLabelOffset - ImGui::CalcTextSize(label).x, textY));
            ed::BeginPin(pinId(node.outputs[row], true, index), ed::PinKind::Output);
            ImGui::TextColored(kPinLabel, "%s", label);
            const float labelMinX = ImGui::GetItemRectMin().x;
            const ImVec2 center(contentRightX, rowScreenY + rowHeight * 0.5f);
            const ImVec2 pivot(nodeRightX, center.y);
            ed::PinPivotRect(pivot, pivot);
            drawCircle(center, node.outputs[row].color, node.outputs[row].filled);
            // プレビューに出している段階のピンは、輪で囲む。
            if (node.outputs[row].ring) {
                drawList->AddCircle(center, kPinRadius + 3.5f, ImGui::ColorConvertFloat4ToU32(kNodeTitle), 20, 1.6f);
            }
            ed::PinRect(ImVec2(labelMinX, rowScreenY), ImVec2(nodeRightX + kPinRadius, rowScreenY + rowHeight));
            ed::EndPin();
        }
        ImGui::SetCursorPosY(rowY + rowHeight);
        ImGui::Dummy(ImVec2(width, 0.0f));
    }

    // サムネイルはピンの下の中央。正方形でない出力は、枠の中に縦横比を保って収める。
    if (node.showThumbnail) {
        ImGui::Dummy(ImVec2(width, 6.0f));
        const ImVec2 min(ImGui::GetCursorScreenPos().x + (width - thumbnail) * 0.5f, ImGui::GetCursorScreenPos().y);
        const ImVec2 size(node.aspect >= 1.0f ? thumbnail : thumbnail * node.aspect,
                          node.aspect >= 1.0f ? thumbnail / node.aspect : thumbnail);
        const ImVec2 imageMin(min.x + (thumbnail - size.x) * 0.5f, min.y + (thumbnail - size.y) * 0.5f);
        const float rounding = ImGui::GetStyle().FrameRounding;
        if (node.texture != ImTextureID_Invalid) {
            drawList->AddImageRounded(node.texture, imageMin, ImVec2(imageMin.x + size.x, imageMin.y + size.y),
                                      ImVec2(0.0f, 0.0f), ImVec2(1.0f, 1.0f), IM_COL32_WHITE, rounding);
        } else {
            drawList->AddRect(min, ImVec2(min.x + thumbnail, min.y + thumbnail), ImGui::GetColorU32(ImGuiCol_Border), rounding);
        }
        ImGui::Dummy(ImVec2(width, thumbnail));
    }
    if (!node.footer.empty()) {
        ImGui::Dummy(ImVec2(width, 4.0f));
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * kFooterScale);
        ImGui::TextDisabled("%s", node.footer.c_str());
        ImGui::PopFont();
    }

    ImGui::PopID();
    ed::EndNode();
    ed::PopStyleColor(2);
    ed::PopStyleVar(4);
}

void DrawGroupLabels(const std::vector<std::pair<std::string, ImVec2>>& anchors, const ImVec2& screenMin, const ImVec2& screenMax) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(screenMin, screenMax, true);
    const ImVec2 padding(ui::Scaled(6.0f), ui::Scaled(2.0f));
    std::vector<ImVec4> taken;
    for (const auto& [name, anchor] : anchors) {
        const ImVec2 text = ImGui::CalcTextSize(name.c_str());
        const ImVec4 rect(anchor.x, anchor.y - text.y - padding.y * 2.0f, anchor.x + text.x + padding.x * 2.0f, anchor.y);
        const bool hidden = std::any_of(taken.begin(), taken.end(), [&](const ImVec4& other) {
            return rect.x < other.z && other.x < rect.z && rect.y < other.w && other.y < rect.w;
        });
        if (hidden) continue;
        taken.push_back(rect);
        drawList->AddRectFilled(ImVec2(rect.x, rect.y), ImVec2(rect.z, rect.w), ImGui::ColorConvertFloat4ToU32(kGroupNodeBg), 3.0f);
        drawList->AddText(ImVec2(rect.x + padding.x, rect.y + padding.y), ImGui::ColorConvertFloat4ToU32(kNodeTitle), name.c_str());
    }
    drawList->PopClipRect();
}

}  // namespace tg::graphui
