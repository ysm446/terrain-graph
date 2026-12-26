// ノードグラフパネル。imgui-node-editor によるエディタと、
// 選択中ノードのプロパティ（レイヤーパネルと共有）を持つ。
//
// エディタの作法（カード描画・丸ピン・ドット背景・リンクの作成 / 削除）は
// terrain-editor のノードエディタ UI から移植した。ノードそのものは
// このプロジェクト独自（サーフェス / シェイプ / 水面 / 出力）。

#include "app/Application.h"

#include "app/ApplicationUiHelpers.h"
#include "core/FileDialog.h"
#include "graph/GraphLayout.h"
#include "io/ProjectIo.h"
#include "io/SceneComponents.h"
#include "ui/UiStyle.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <imgui-node-editor/imgui_node_editor.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace ed = ax::NodeEditor;

namespace tg {
namespace {

// ノードに出すメモの行数の上限。長いメモは末尾を「…」にし、全文はツールチップで見せる。
constexpr int kNodeNoteLines = 3;
// メモの吹き出しの内側の余白と、ノード下端との隙間（キャンバス座標）。
// 整列でノードを縦に詰めるときも、この高さぶん下を空ける。
constexpr float kNotePaddingX = 6.0f;
constexpr float kNotePaddingY = 3.0f;
constexpr float kNoteGap = 4.0f;

// width で折り返した先頭の lines 行。収まらなければ最後の行の末尾を「…」にする。
// **自前で文字ごとに折り返す。** ImGui の折り返しは空白や句読点を区切りに使うので、
// 日本語の長い文では行の見積もりと描画が食い違う。改行はそのまま行の区切りにする。
std::string NoteExcerpt(const std::string& note, float width, int lines) {
    const auto advance = [](const std::string& text, size_t i) {
        const auto c = static_cast<unsigned char>(text[i]);
        return i + (c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4);
    };
    std::vector<std::string> wrapped;
    std::string line;
    for (size_t i = 0; i < note.size() && static_cast<int>(wrapped.size()) <= lines;) {
        if (note[i] == '\n') {
            wrapped.push_back(std::move(line));
            line.clear();
            ++i;
            continue;
        }
        const size_t next = std::min(advance(note, i), note.size());
        std::string candidate = line + note.substr(i, next - i);
        if (!line.empty() && ImGui::CalcTextSize(candidate.c_str()).x > width) {
            wrapped.push_back(std::move(line));
            line = note.substr(i, next - i);
        } else {
            line = std::move(candidate);
        }
        i = next;
    }
    if (!line.empty() || wrapped.empty()) wrapped.push_back(std::move(line));
    const bool truncated = static_cast<int>(wrapped.size()) > lines;
    wrapped.resize(std::min<size_t>(wrapped.size(), static_cast<size_t>(lines)));
    if (truncated) {
        // 末尾の「…」が入るまで、最後の行を文字の境目で削る。
        std::string& last = wrapped.back();
        while (!last.empty() && ImGui::CalcTextSize((last + "…").c_str()).x > width) {
            size_t cut = last.size() - 1;
            while (cut > 0 && (static_cast<unsigned char>(last[cut]) & 0xC0) == 0x80) --cut;
            last.resize(cut);
        }
        last += "…";
    }
    std::string result;
    for (size_t i = 0; i < wrapped.size(); ++i) {
        if (i) result += '\n';
        result += wrapped[i];
    }
    return result;
}

// メモがあることを示す小さな印（紙に罫線 3 本）。色はテーマの淡い文字色。
void DrawNoteIcon() {
    const ImVec2 size(10.0f, 12.0f);
    const ImVec2 min = ImGui::GetCursorScreenPos();
    ImGui::Dummy(size);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImU32 color = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const ImVec2 top(min.x, min.y + 2.0f);
    drawList->AddRect(top, ImVec2(top.x + size.x, top.y + size.y), color, 1.5f);
    for (int i = 0; i < 3; ++i) {
        const float y = top.y + 3.0f + 2.5f * static_cast<float>(i);
        drawList->AddLine(ImVec2(top.x + 2.5f, y), ImVec2(top.x + size.x - 2.5f, y), color);
    }
}

ImU32 ColorToU32(const ImVec4& color) {
    return ImGui::ColorConvertFloat4ToU32(color);
}

// 種類ごとのアクセント色。グレー基調を崩さないよう彩度は低め。
ImVec4 NodeAccentColor(graph::NodeKind kind) {
    switch (kind) {
        case graph::NodeKind::Missing:
            return ImGui::ColorConvertU32ToFloat4(ui::ErrorColor());
        case graph::NodeKind::Surface:
            return ImVec4(0.55f, 0.66f, 0.58f, 1.0f);
        case graph::NodeKind::Mountain:
        case graph::NodeKind::Heightmap:
            return ImVec4(0.72f, 0.66f, 0.50f, 1.0f);
        case graph::NodeKind::Shape:
            return ImVec4(0.66f, 0.62f, 0.52f, 1.0f);
        case graph::NodeKind::Liquid:
            return ImVec4(0.50f, 0.62f, 0.70f, 1.0f);
        case graph::NodeKind::Blur:
            return ImVec4(0.62f, 0.58f, 0.68f, 1.0f);
        case graph::NodeKind::Sediment:
            return ImVec4(0.70f, 0.62f, 0.52f, 1.0f);
        case graph::NodeKind::Crumbling:
            return ImVec4(0.74f, 0.58f, 0.50f, 1.0f);
        case graph::NodeKind::SnowCover:
        case graph::NodeKind::Snow:
            return ImVec4(0.72f, 0.76f, 0.82f, 1.0f);
        case graph::NodeKind::MeanderingRivers:
        case graph::NodeKind::Lake:
        case graph::NodeKind::River:
            return ImVec4(0.48f, 0.64f, 0.72f, 1.0f);
        case graph::NodeKind::FluvialErosion:
        case graph::NodeKind::FlattenBorders:
        case graph::NodeKind::HeightLevels:
        case graph::NodeKind::MultiScaleErosion:
        case graph::NodeKind::Droplet:
            return ImVec4(0.56f, 0.66f, 0.62f, 1.0f);
        case graph::NodeKind::Scatter:
            return ImVec4(0.60f, 0.70f, 0.52f, 1.0f);
        case graph::NodeKind::MaskImage:
            return ImVec4(0.72f, 0.72f, 0.72f, 1.0f);
        case graph::NodeKind::MaskNoise:
            return ImVec4(0.68f, 0.72f, 0.62f, 1.0f);
        case graph::NodeKind::MaskFlowline:
        case graph::NodeKind::MaskFluvial:
        case graph::NodeKind::WindField:
            return ImVec4(0.55f, 0.68f, 0.74f, 1.0f);
        case graph::NodeKind::SnowPlume:
            return ImVec4(0.72f, 0.76f, 0.82f, 1.0f);
        case graph::NodeKind::MaskHeight:
            return ImVec4(0.74f, 0.70f, 0.60f, 1.0f);
        case graph::NodeKind::MaskSlope:
            return ImVec4(0.60f, 0.70f, 0.66f, 1.0f);
        case graph::NodeKind::MaskCurvature:
            return ImVec4(0.66f, 0.68f, 0.74f, 1.0f);
        case graph::NodeKind::MaskLevels:
            return ImVec4(0.78f, 0.76f, 0.70f, 1.0f);
        case graph::NodeKind::MaskBlur:
            return ImVec4(0.76f, 0.72f, 0.64f, 1.0f);
        case graph::NodeKind::MaskBlend:
            return ImVec4(0.74f, 0.70f, 0.78f, 1.0f);
        case graph::NodeKind::Path:
            return ImVec4(0.52f, 0.74f, 0.84f, 1.0f);
        case graph::NodeKind::MaskPath:
        case graph::NodeKind::MaskArea:
            return ImVec4(0.58f, 0.74f, 0.82f, 1.0f);
        case graph::NodeKind::RoadPath:
        case graph::NodeKind::RoadMesh:
        case graph::NodeKind::MeshOutput:
        case graph::NodeKind::Shoulder:
        case graph::NodeKind::LaneMarking:
        case graph::NodeKind::MaskMesh:
        case graph::NodeKind::RoadGrading:
            return ImVec4(0.84f, 0.80f, 0.60f, 1.0f);
        case graph::NodeKind::Output:
        default:
            return ImVec4(0.59f, 0.64f, 0.68f, 1.0f);
    }
}

// ピンとリンクの色。**線が何を運んでいるかを色で見分ける。**
// 値は terrain-editor に合わせてある（あちらの HeightField がこちらの Material）。
// 緑とオレンジは明度が近く、色相だけが離れているので、
// 暗い盤面でどちらも同じ強さで読める。
ImVec4 PinTypeColor(graph::ValueType valueType) {
    switch (valueType) {
        // マスクはオレンジ。0〜1 の 1 チャンネル。
        case graph::ValueType::Points:
        case graph::ValueType::Instances:
        case graph::ValueType::CloudShape:
        case graph::ValueType::Volume:
            return ImGui::GetStyleColorVec4(ImGuiCol_Text);
        case graph::ValueType::Mask:
            return ImVec4(0.82f, 0.64f, 0.36f, 1.0f);
        // 風の場は薄い紫。3D の速度場が流れる。
        case graph::ValueType::Wind:
            return ImVec4(0.78f, 0.70f, 0.92f, 1.0f);
        // パスは水色。線（点とエッジ）が流れる。緑 / オレンジと色相が離れていて、
        // 明度は同じくらいなので暗い盤面で同じ強さで読める。
        case graph::ValueType::Path:
            return ImVec4(0.55f, 0.80f, 0.95f, 1.0f);
        // 道路の線形は淡い黄色（区画線の色）。Path の水色とは繋がらないので色を分ける。
        case graph::ValueType::RoadPath:
            return ImVec4(0.95f, 0.88f, 0.55f, 1.0f);
        // ユニークなメッシュは明るい灰色（形そのものが流れる）。
        case graph::ValueType::Mesh:
            return ImVec4(0.82f, 0.82f, 0.86f, 1.0f);
        // マテリアルは緑。4 チャンネル一式（ハイトを含む）。
        case graph::ValueType::Material:
        default:
            return ImVec4(0.70f, 0.93f, 0.78f, 1.0f);
    }
}

// ノードの地の色と余白。**余白は上下左右とも同じ幅にし、名前・ピン・ラベル・サムネイルは
// すべてその内側に収める**（ユーザー指定 2026-11-24）。
// 地は背景より暗い #1A1A1A（彩度なし）。既定の枠はこの色と同じにして見せない（ユーザー指定 2026-11-24）。
constexpr ImVec4 kNodeBackground(0.102f, 0.102f, 0.102f, 0.98f);
constexpr ImVec4 kNodeBorder(0.102f, 0.102f, 0.102f, 1.0f);
// ピンの丸は縁から余白の幅ぶん内側に置き、リンクの端はノードの縁で止める（ユーザー指定 2026-11-24）。
// ラベルは丸のすぐ横（丸の中心から kPinLabelOffset）に置く。
constexpr float kNodePadding = 14.0f;
constexpr float kPinLabelOffset = 12.0f;
// バイパス中のノードの地（格子が透ける）と中身（名前・サムネイル・ピン）の濃さ。
constexpr float kBypassBackgroundAlpha = 0.4f;
constexpr float kBypassContentAlpha = 0.4f;

// ピンの矩形。当たり判定をラベルまで広げるので、丸の位置は別に持つ。
struct PinGeometry {
    ImVec2 min;     // 縁から丸までの矩形（縦は行の高さ）
    ImVec2 max;
    ImVec2 center;  // 丸の中心
};

// 破線。バイパス中のノードの素通りの線に使う。線の端はピンの丸の縁から少し離す。
void DrawDashedLine(ImDrawList* drawList, ImVec2 from, ImVec2 to, ImU32 color) {
    constexpr float kDash = 6.0f, kGap = 4.0f, kInset = 8.0f, kThickness = 1.6f;
    const ImVec2 delta(to.x - from.x, to.y - from.y);
    const float length = std::sqrt(delta.x * delta.x + delta.y * delta.y);
    if (length <= kInset * 2.0f) return;
    const ImVec2 unit(delta.x / length, delta.y / length);
    for (float t = kInset; t < length - kInset; t += kDash + kGap) {
        const float end = std::min(t + kDash, length - kInset);
        drawList->AddLine(ImVec2(from.x + unit.x * t, from.y + unit.y * t),
                          ImVec2(from.x + unit.x * end, from.y + unit.y * end), color, kThickness);
    }
}

// 丸ピンを描いて矩形を返す。**当たり判定（ed::PinRect）は呼び出し側で決める。**
// ラベルまで含めて掴めるようにするため（出力ピンはクリックでプレビューも切り替える）。
// filled が真なら丸を塗る。**ビューポートに出ている出力**の印に使う。
//
// **丸は縁から余白の幅ぶん内側（center）に置き、リンクの端は縁（edgeX）で止める。**
// リンクはノードより下の層に描かれるので、端を丸にするとノードの下へ潜って見えなくなる。
// 縁と丸の間には何も描かない（ユーザー指定 2026-11-24「間は空けたまま」）。
// 丸は場所を取らない（Dummy を置かない）。ラベルは呼び出し側が丸の横に置く。
PinGeometry DrawRoundPin(const graph::Pin& pin, ImVec2 center, float edgeX, bool filled = false) {
    constexpr float kRadius = 4.3f;
    const ImVec2 halfSize(7.0f, 10.0f);
    PinGeometry geometry;
    geometry.center = center;
    // 当たり判定は縁から丸まで（縁の近くでも掴める）。
    geometry.min = ImVec2(std::min(edgeX, center.x) - halfSize.x, center.y - halfSize.y);
    geometry.max = ImVec2(std::max(edgeX, center.x) + halfSize.x, center.y + halfSize.y);
    // リンクの端は縁の上の 1 点。幅のある矩形にすると、相手に近い角へ端がずれて
    // 隣のピンとの見分けがつきにくくなる。
    const ImVec2 pivot(edgeX, center.y);
    ed::PinPivotRect(pivot, pivot);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImU32 pinColor = ColorToU32(PinTypeColor(pin.valueType));
    if (filled) {
        drawList->AddCircleFilled(geometry.center, kRadius + 0.8f, pinColor, 16);
    } else {
        // 中抜きの丸も中をノードの地で塗る。線の端が輪で止まって見える。
        drawList->AddCircleFilled(geometry.center, kRadius + 0.8f, ColorToU32(kNodeBackground), 16);
        drawList->AddCircle(geometry.center, kRadius, pinColor, 16, 1.6f);
    }
    return geometry;
}

}  // namespace

// ドットグリッドの背景。既定のグリッド線は消して自前で描く。
void DrawGraphDots(const ImVec2& screenMin, const ImVec2& screenMax) {
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 canvasMin = ed::ScreenToCanvas(screenMin);
    const ImVec2 canvasMax = ed::ScreenToCanvas(screenMax);
    constexpr float kBaseSpacing = 24.0f;
    // 背景 #242424。ドットは背景よりわずかに明るい #2B2B2B。彩度は持たせない（ユーザー指定 2026-11-24）。
    const ImU32 backgroundColor = ColorToU32(ImVec4(0.141f, 0.141f, 0.141f, 1.0f));
    const ImU32 dotColor = ColorToU32(ImVec4(0.169f, 0.169f, 0.169f, 1.0f));

    ed::Suspend();
    drawList->PushClipRect(screenMin, screenMax, true);
    drawList->AddRectFilled(screenMin, screenMax, backgroundColor);
    const ImVec2 screen0 = ed::CanvasToScreen(ImVec2(0.0f, 0.0f));
    const ImVec2 screenStep = ed::CanvasToScreen(ImVec2(kBaseSpacing, 0.0f));
    const float baseScreenSpacing = std::max(1.0f, std::abs(screenStep.x - screen0.x));
    // 引きで見たときにドットが密集しないよう、画面上の間隔が保たれる倍率へ広げる。
    const float spacing = kBaseSpacing * std::max(1.0f, std::ceil(12.0f / baseScreenSpacing));
    const float startX = std::floor(std::min(canvasMin.x, canvasMax.x) / spacing) * spacing;
    const float endX = std::ceil(std::max(canvasMin.x, canvasMax.x) / spacing) * spacing;
    const float startY = std::floor(std::min(canvasMin.y, canvasMax.y) / spacing) * spacing;
    const float endY = std::ceil(std::max(canvasMin.y, canvasMax.y) / spacing) * spacing;
    for (float y = startY; y <= endY; y += spacing) {
        for (float x = startX; x <= endX; x += spacing) {
            const ImVec2 screen = ed::CanvasToScreen(ImVec2(x, y));
            if (screen.x < screenMin.x || screen.x > screenMax.x || screen.y < screenMin.y ||
                screen.y > screenMax.y) {
                continue;
            }
            drawList->AddRectFilled(ImVec2(screen.x - 1.0f, screen.y - 1.0f),
                                    ImVec2(screen.x + 1.0f, screen.y + 1.0f), dotColor);
        }
    }
    drawList->PopClipRect();
    ed::Resume();
}

namespace {

// ノードの表示名。レイヤー設定を持つ種類はレイヤー名を出す。
const char* NodeDisplayName(const graph::Node& node) {
    if (const auto* settings = std::get_if<graph::LayerNodeSettings>(&node.settings)) {
        if (!settings->layer.name.empty()) {
            return settings->layer.name.c_str();
        }
    }
    const graph::NodeDefinition* definition = graph::FindNodeDefinition(node.kind);
    return (definition != nullptr) ? definition->title : "?";
}

int ToGraphId(uintptr_t id) {
    return static_cast<int>(id);
}

// グループ（枠）をエディタへ渡すときの ID。ノード・ピン・リンクの ID（1 から採番）と重ならない所に置く。
constexpr int kGroupEditorIdBase = 0x40000000;
// 畳んだグループは別の ID で渡す（同じ ID のまま枠と普通のノードを行き来させない）。
constexpr int kCollapsedEditorIdBase = 0x50000000;
bool IsGroupEditorId(int id) { return id >= kGroupEditorIdBase; }
int GroupIdFromEditorId(int id) {
    return id >= kCollapsedEditorIdBase ? id - kCollapsedEditorIdBase : id - kGroupEditorIdBase;
}
// 枠の内側の余白（囲むノードとの隙間）と、作れる枠の最小の大きさ。キャンバス座標。
constexpr float kGroupPadding = 28.0f;
constexpr float kGroupMinSize = 80.0f;

// 枠 inner が、枠 outer の中にある小さい枠か（左上が outer の中にあり、面積が小さい）。
// 畳んだ枠が中の小さい枠を隠す / 一緒に動かす判定で使う。title は見出しの高さ。
bool GroupNestedIn(const graph::NodeGroup& inner, const graph::NodeGroup& outer, float title) {
    if (inner.id == outer.id || inner.component != outer.component) return false;
    return inner.x >= outer.x && inner.x <= outer.x + outer.width && inner.y >= outer.y &&
           inner.y <= outer.y + title + outer.height && inner.width * inner.height < outer.width * outer.height;
}

// ノードを囲む箱（lo〜hi）に余白を付けて、枠の位置と大きさにする。
// メモの吹き出しがノードの下に出るので、下は広めに空ける。
void FitGroupToBounds(graph::NodeGroup& group, const ImVec2& lo, const ImVec2& hi, float title) {
    group.x = lo.x - kGroupPadding;
    group.y = lo.y - kGroupPadding - title;
    group.width = std::max(hi.x - lo.x + kGroupPadding * 2.0f, kGroupMinSize);
    group.height = std::max(hi.y - lo.y + kGroupPadding * 3.0f, kGroupMinSize);
}

// エディタへ渡してよい座標か。エディタは**知らないノードの位置を FLT_MAX で返す**ので、
// それを信じて書き戻す・流し込むとノードが無限遠へ飛び、キャンバスの座標計算が
// 壊れて操作できなくなる。読み込んだファイルの値の検証にも使う。
bool IsValidNodePosition(float x, float y) {
    constexpr float kMaxCoordinate = 1.0e6f;
    return std::isfinite(x) && std::isfinite(y) && std::abs(x) <= kMaxCoordinate &&
           std::abs(y) <= kMaxCoordinate;
}

// 雲の密度（消散係数）の行。Weather Layer と Cloud Noise で共通。**プロパティテーブルの中で呼ぶこと。**
bool DrawCloudDensityRow(float* extinction, float defaultExtinction) {
    bool changed = false;
    changed |= ui::PropertyFloat(ui::Tr("密度", "Density"), extinction, 0.0001f, 0.2f, defaultExtinction,
        ui::Tr("雲の中を進む光の減衰の強さ（消散係数、1/m）。密度 1 の場所で 1 m 進むごとに光がこの割合で失われます。\n"
               "大きいほど光を通しにくく、輪郭が硬く雲影が濃くなります。実際の積雲はおよそ 0.02〜0.1 /m。",
               "How strongly light is attenuated inside the cloud (extinction coefficient, 1/m). At density 1, this fraction of light is lost per meter.\nHigher values let less light through, with harder edges and darker cloud shadows. Real cumulus is about 0.02-0.1 /m."), "%.4f", ImGuiSliderFlags_Logarithmic);
    return changed;
}

// 雲の多重散乱の 2 行（Indirect Light / 多重散乱の広がり）。Weather Layer・Cloud Noise・雲のレイヤーで共通。
// **プロパティテーブルの中で呼ぶこと。**
bool DrawCloudScatterRows(float* indirectLight, float* scatterSpread, float defaultIndirectLight,
                          float defaultScatterSpread) {
    bool changed = false;
    changed |= ui::PropertyFloat("Indirect Light", indirectLight, 0.0f, 1.0f, defaultIndirectLight,
        ui::Tr("雲の中で繰り返し散乱する太陽光の反射率。1 で各次数のエネルギーが単散乱と同じ上限、\n"
               "0 は太陽光の多重散乱なし。光を足す方向には働かず、密度・透過率・地形への雲影は変えません。",
               "Albedo of sunlight scattered repeatedly inside the cloud. At 1 each order is capped at the single-scattering energy,\n0 disables multiple scattering of sunlight. It never adds light and leaves density, transmittance, and cloud shadows on the terrain unchanged."), "%.2f");
    changed |= ui::PropertyFloat(ui::Tr("多重散乱の広がり", "Scatter Spread"), scatterSpread, 0.05f, 0.9f, defaultScatterSpread,
        ui::Tr("多重散乱した光が雲の中へ行き渡る度合い。高次ほど太陽方向の減衰を (1-広がり) の累乗で縮めます。\n"
               "大きいほど陰の側まで光が回って柔らかく、小さいほど陰が締まります。エネルギーは増えません。",
               "How far multiply scattered light spreads through the cloud. Higher orders shrink the sunward attenuation by powers of (1 - spread).\nHigher values carry light into the shaded side for a softer look; lower values keep shadows crisp. Energy does not increase."), "%.2f");
    return changed;
}

}  // namespace

void Application::DestroyGraphEditor() {
    m_presetEditorId = 0;
    if (m_nodeEditor != nullptr) {
        ed::DestroyEditor(m_nodeEditor);
        m_nodeEditor = nullptr;
    }
}

void Application::RequestGraphNodePlacement(bool navigate) {
    m_graphNodesToPlace.clear();
    for (const graph::Node& node : m_graph.Nodes()) {
        m_graphNodesToPlace.push_back(node.id);
    }
    // ID ごとの控えを捨てる。ID は振り直されるので、消えたノードや枠の控えが新しいものに付かないように。
    // 枠の同期を捨てると、次の描画でモデルの位置と大きさがエディタへ流し込み直される。
    std::erase_if(m_graphNodeSizes, [&](const auto& entry) { return m_graph.FindNode(entry.first) == nullptr; });
    m_graphGroupSynced.clear();
    m_graphCollapsedSynced.clear();
    // グラフが丸ごと入れ替わったときは版が偶然一致し得るので、版で控えたコンパイル結果も捨てる。
    m_compiledCloudRevision = 0;
    m_snowPlumesRevision = 0;
    m_cloudShapeSummary.revision = 0;
    // 全体の流し込みの後だけ画面へ収め直す。1 個の追加やアンドゥでは
    // 視点を動かさない（そのたびに視点が飛ぶと編集にならない）。
    if (navigate) {
        m_graphNavigateCountdown = 3;
        // グラフが丸ごと入れ替わった。タブごとに覚えていた表示位置は別のグラフのもの。
        for (std::string& state : m_graphViewStates) state.clear();
    }
}

// ビューポートに出すノードを決める。**選択とは別**に持つので、
// 結果を見ながら別のノードのプロパティをいじれる。
void Application::SetPreviewGraphNode(graph::GraphId nodeId, graph::GraphId outputPin) {
    const graph::Node* node = m_graph.FindNode(nodeId);
    // 出力ノードと、プレビューできない種類は「出力ノードのチェーン」に落とす。
    const bool previewable = (node != nullptr && graph::IsPreviewableNodeKind(node->kind));
    m_previewGraphNode = previewable ? node->id : 0;
    // 見る出力。そのノードの出力ピンでなければ 0（＝最初の出力）に落とす。
    m_previewGraphPin = 0;
    if (previewable) {
        for (const graph::Pin& pin : node->outputs) {
            if (pin.id == outputPin) {
                m_previewGraphPin = pin.id;
                break;
            }
        }
    }
}

// 出口ノードの表示フラグ。Houdini の表示フラグに倣うが、既定は全部表示で、下ろしたものだけを持つ。
// solo（Ctrl+クリック）は「その出口だけを出す」。すでにその出口だけが出ていれば全部表示へ戻す。
// リファレンス表示の出口は solo でも隠さない（道路だけを出して、地形を線で下敷きにする使い方のため）。
void Application::ToggleOutputDisplay(graph::GraphId nodeId, bool solo) {
    const graph::Node* node = m_graph.FindNode(nodeId);
    if (node == nullptr || !graph::IsDisplayOutputKind(node->kind)) return;
    if (!solo) {
        if (!m_hiddenOutputs.erase(nodeId)) m_hiddenOutputs.insert(nodeId);
        return;
    }
    std::unordered_set<graph::GraphId> others;
    for (const graph::Node& other : m_graph.Nodes())
        if (other.id != nodeId && graph::IsDisplayOutputKind(other.kind) && !OutputReference(other.id))
            others.insert(other.id);
    const bool alreadySolo = !m_hiddenOutputs.contains(nodeId) && m_hiddenOutputs == others;
    m_hiddenOutputs = alreadySolo ? std::unordered_set<graph::GraphId>{} : std::move(others);
}

void Application::ToggleOutputReference(graph::GraphId nodeId) {
    const graph::Node* node = m_graph.FindNode(nodeId);
    if (node == nullptr || !graph::IsReferenceOutputKind(node->kind)) return;
    if (!m_referenceOutputs.erase(nodeId)) m_referenceOutputs.insert(nodeId);
}

size_t Application::HiddenOutputCount() {
    const auto stale = [&](graph::GraphId id, bool (*kindOk)(graph::NodeKind)) {
        const graph::Node* node = m_graph.FindNode(id);
        return node == nullptr || !kindOk(node->kind);
    };
    std::erase_if(m_hiddenOutputs, [&](graph::GraphId id) { return stale(id, graph::IsDisplayOutputKind); });
    std::erase_if(m_referenceOutputs, [&](graph::GraphId id) { return stale(id, graph::IsReferenceOutputKind); });
    return m_hiddenOutputs.size();
}

void Application::SyncOutputDisplay() {
    // 地形の面は、Output が 1 つ以上あってどれも隠れているときだけ隠す。
    // 見えている Output がどれもリファレンス表示なら、地形の面を線で描く。
    bool anyTerrain = false, allTerrainHidden = true, allShownReference = true, cloudHidden = false;
    for (const graph::Node& node : m_graph.Nodes()) {
        if (node.kind == graph::NodeKind::Output) {
            anyTerrain = true;
            const bool hidden = OutputHidden(node.id);
            allTerrainHidden = allTerrainHidden && hidden;
            if (!hidden) allShownReference = allShownReference && OutputReference(node.id);
        } else if (node.kind == graph::NodeKind::CloudOutput && OutputHidden(node.id)) {
            cloudHidden = true;
        }
    }
    renderer::PreviewRenderer::WorkHide& workHide = m_renderer.WorkHidden();
    workHide.terrain = anyTerrain && allTerrainHidden;
    workHide.terrainReference = anyTerrain && !allTerrainHidden && allShownReference;
    workHide.clouds = cloudHidden;
}

void Application::SyncGraphStack() {
    // プレビューの対象。**出力ピンのクリックで決める**（選択とは別）。
    // 0 のときは出力ノードのチェーン。
    graph::GraphId target = 0;
    if (const graph::Node* node = m_graph.FindNode(m_previewGraphNode);
        node != nullptr && graph::IsPreviewableNodeKind(node->kind)) {
        target = node->id;
    } else {
        m_previewGraphNode = 0;
        m_previewGraphPin = 0;
    }
    // グラフエディタのビューポートが出ている間は、プレビューはそちらが受け持つ。
    // 本体（メインのビューポート）はシーン全体なので、常に出力ノードのチェーンを描く。
    m_editorViewSplit = m_showGraphEditor && m_editorViewVisible;
    const graph::GraphId previewTarget = target;
    if (m_editorViewSplit) target = 0;
    const graph::GraphId targetPin = m_editorViewSplit ? 0 : m_previewGraphPin;
    // 地形の実寸はチェーンの根にある Heightmap ノードが持つ。
    // **読み込むときに一度決めたら、以後はプレビュー側で触らない。**
    // **シーンに置いていない地形を単独で開いている間は、本体（シーン）には何も渡さない。**
    const bool detached = DetachedTerrain();
    if (const graph::TerrainScale* scale = detached ? nullptr : m_graph.FindChainScale(target)) {
        m_renderer.PlaneSize() = scale->sizeMeters;
        m_renderer.DisplacementScale() = scale->heightMeters;
    }
    // 合成の法線は実寸の勾配から作るので、評価器にも同じ実寸を渡す。
    // ノードが実寸を持たないときはプレビュー設定がジオメトリを決めるので、
    // そちらに合わせる（押し出した形と陰影の起伏を一致させる）。
    // レイヤー列が変わらなくても実寸だけ動くことがあるため、早期 return より前に置く。
    if (!detached) m_graphStack.SetTerrainScale(m_renderer.PlaneSize(), m_renderer.DisplacementScale());

    // 描画側は「いまマスクを見ているか」を知らないと斜線を引けない。毎フレーム写す。
    bool maskPreview = false;
    if (const graph::Node* node = m_graph.FindNode(previewTarget); node != nullptr) {
        for (const graph::Pin& pin : node->outputs) {
            const bool isPreviewed =
                (pin.id == m_previewGraphPin) ||
                (m_previewGraphPin == 0 && pin.id == node->outputs.front().id);
            if (isPreviewed && pin.valueType == graph::ValueType::Mask) {
                maskPreview = true;
            }
        }
    }
    m_editorMaskPreview = maskPreview;
    if (detached) {
        // 本体のスタックは開く前のまま。開いたグラフはエディタの評価器だけが評価する。
        SyncEditorPreviewStack(previewTarget);
        return;
    }
    m_renderer.MaskPreviewActive() = maskPreview && !m_editorViewSplit;

    if (m_compiledGraphRevision == m_graph.TerrainRevision() && m_compiledGraphTarget == target &&
        m_compiledGraphTargetPin == targetPin) {
        SyncEditorPreviewStack(previewTarget);
        return;
    }
    m_compiledGraphRevision = m_graph.TerrainRevision();
    m_compiledGraphTarget = target;
    m_compiledGraphTargetPin = targetPin;
    // 出力のチェーンを見ているときは、配置の点もこの評価で作る（元ごとに評価器を持たない）。
    // 途中のノードをプレビューしている間は、チェーンが途中で切れるので元ごとの評価器に任せる。
    graph::CompiledGraph compiled = (target != 0)
                                        ? m_graph.CompileLayersTo(target, targetPin)
                                        : m_graph.CompileLayersWithPoints();
    m_mainPointSources.clear();
    for (const compositor::MaterialLayer& layer : compiled.layers) {
        if (layer.pointsId != 0) m_mainPointSources.push_back(static_cast<graph::GraphId>(layer.pointsId));
    }
    m_graphStack.Layers() = std::move(compiled.layers);
    m_graphStack.MaskOps() = std::move(compiled.maskOps);
    m_graphStack.MarkDirty();

    // op の出どころを版ごとに控える。評価が追いつくまでの数版ぶんあれば足りる。
    constexpr size_t kKeepRevisions = 4;
    GraphMaskOpSources sources;
    sources.revision = m_graphStack.Revision();
    sources.ops = std::move(compiled.maskOpSources);
    sources.layers = std::move(compiled.layerSources);
    m_graphMaskOpSources.push_back(std::move(sources));
    while (m_graphMaskOpSources.size() > kKeepRevisions) {
        m_graphMaskOpSources.erase(m_graphMaskOpSources.begin());
    }
    SyncEditorPreviewStack(previewTarget);
}

// グラフエディタのビューポート用に、プレビュー中のノードまでをコンパイルする。
// 評価器は PrepareEditorView がフレームの外で作る（無ければ、次のフレームまで本体の結果を出す）。
void Application::SyncEditorPreviewStack(graph::GraphId target) {
    const bool detached = DetachedTerrain();
    if (!m_editorPreview || (!detached && (!m_editorViewSplit || target == 0))) return;
    EditorPreviewSlot& slot = *m_editorPreview;
    // 地形の実寸。単独で開いたグラフは、自分の Heightmap ノードのものを使う（シーンの地形とは別）。
    float planeSize = m_renderer.PlaneSize(), heightMeters = m_renderer.DisplacementScale();
    if (const graph::TerrainScale* scale = detached ? m_graph.FindChainScale(target) : nullptr) {
        planeSize = scale->sizeMeters;
        heightMeters = scale->heightMeters;
    }
    slot.planeSize = planeSize;
    slot.heightMeters = heightMeters;
    slot.stack.SetTerrainScale(planeSize, heightMeters);
    const bool recompile = slot.graphRevision != m_graph.TerrainRevision() || slot.target != target ||
                           slot.pin != m_previewGraphPin || slot.detached != detached;
    // グラフは同じでも、本体のスタックが汚れた（ペイント、画像の読み込みなど）なら評価し直す。
    if (!recompile && slot.mainRevision != m_graphStack.Revision()) slot.stack.MarkDirty();
    slot.mainRevision = m_graphStack.Revision();
    if (!recompile) return;
    slot.graphRevision = m_graph.TerrainRevision();
    slot.target = target;
    slot.pin = m_previewGraphPin;
    slot.detached = detached;
    graph::CompiledGraph compiled = target != 0 ? m_graph.CompileLayersTo(target, m_previewGraphPin)
                                                : m_graph.CompileLayers();
    slot.stack.Layers() = std::move(compiled.layers);
    slot.stack.MaskOps() = std::move(compiled.maskOps);
    slot.stack.MarkDirty();

    constexpr size_t kKeepRevisions = 4;
    GraphMaskOpSources sources;
    sources.revision = slot.stack.Revision();
    sources.ops = std::move(compiled.maskOpSources);
    sources.layers = std::move(compiled.layerSources);
    slot.sources.push_back(std::move(sources));
    while (slot.sources.size() > kKeepRevisions) slot.sources.erase(slot.sources.begin());
}

bool Application::EditorPreviewActive() const {
    if (!m_editorPreview || m_editorPreview->target != m_previewGraphNode) return false;
    if (DetachedTerrain()) return m_editorPreview->detached;
    return m_editorViewSplit && m_previewGraphNode != 0 && !m_editorPreview->detached;
}

bool Application::EditorPreviewSettled() const {
    const bool detached = DetachedTerrain();
    // 評価器はビューポートが見えている間だけ持つ。見えていなければ待つものは無い。
    if (detached ? !(m_showGraphEditor && m_editorViewVisible) : (!m_editorViewSplit || m_previewGraphNode == 0)) return true;
    if (!EditorPreviewActive()) return false;
    const EditorPreviewSlot& slot = *m_editorPreview;
    return !slot.evaluator.IsEvaluating() && !slot.evaluator.HasPendingPostprocess() && slot.Current();
}

// フレームの外で呼ぶ。グラフエディタのビューポートの描画先と、プレビュー用の評価器を用意する。
void Application::PrepareEditorView() {
    // m_editorViewVisible は前のフレームの DrawUi が立てたもの。
    const bool visible = m_showGraphEditor && m_editorViewVisible;
    if (visible && m_requestedEditorWidth > 0 && m_requestedEditorHeight > 0) {
        if (m_requestedEditorWidth != m_renderer.EditorWidth() || m_requestedEditorHeight != m_renderer.EditorHeight()) {
            m_renderer.ResizeEditorView(m_device, m_requestedEditorWidth, m_requestedEditorHeight);
        }
        if (!m_editorCameraInitialized) {
            // 最初はメインのビューポートと同じ所から見る。以後は別々に動かす。
            m_renderer.EditorCamera().SetState(m_renderer.GetCamera().State());
            m_editorCameraInitialized = true;
        }
    } else if (!m_showGraphEditor && m_renderer.HasEditorOutput()) {
        m_renderer.ReleaseEditorView(m_device);
    }

    // 途中のノードを見ている間と、シーンに置いていない地形を単独で開いている間だけ評価器を持つ
    // （シーンの地形の出力を見ているときは本体の結果をそのまま貼る）。
    // 解像度は本体に合わせるが、メモリを倍にしないよう 2048 までにする。
    if (visible && m_editorCameraFramePending && m_editorPreview && m_editorPreview->detached &&
        m_editorPreview->planeSize > 0.0f) {
        // 単独で開いた地形は、シーンの地形と大きさが違うことがある。全体が入る所から見る。
        // 向きはそのまま、地形の中心を斜め上から見下ろす。クリップ面は被写体の大きさから決め直す
        // （メインの視点が固定のクリップ面を持っていると、離れた拍子に地形が丸ごと切れる）。
        renderer::CameraState state = m_renderer.EditorCamera().State();
        state.target = DirectX::XMFLOAT3{0.0f, 0.0f, 0.0f};
        state.distance = m_editorPreview->planeSize * 0.9f + m_editorPreview->heightMeters * 0.5f;
        state.pitch = 0.5f;
        state.autoClip = true;
        m_renderer.EditorCamera().SetState(state);
        m_editorCameraFramePending = false;
    }
    if (visible && (m_previewGraphNode != 0 || DetachedTerrain())) {
        const uint32_t resolution = std::min(m_renderer.MaterialResolution(), 2048u);
        if (!m_editorPreview) {
            m_editorPreview = std::make_unique<EditorPreviewSlot>();
            if (!m_editorPreview->evaluator.Create(m_device, resolution, true)) {
                TG_LOG_ERROR(ui::Tr("グラフエディタのプレビュー用の評価器を作れませんでした",
                                    "Could not create the evaluator for the graph editor preview"));
                m_editorPreview.reset();
                return;
            }
            m_editorPreview->evaluator.SetMeshFootprints(&m_meshFootprints);
        } else if (m_editorPreview->evaluator.Resolution() != resolution) {
            m_editorPreview->evaluator.Resize(m_device, resolution);
            m_editorPreview->evaluator.Invalidate();
        }
    } else if (m_editorPreview && !m_showGraphEditor) {
        // グラフエディタを閉じたら手放す（Destroy は走っている評価を待つ）。
        m_editorPreview->evaluator.Destroy(m_device);
        m_editorPreview.reset();
    }
}

// グラフエディタのビューポート。プレビュー中のノードまでの地形を、メインとは別のカメラで見る。
// グラフエディタの左上の区画。「ビューポート」と「チャンネル」をタブで切り替える。
void Application::DrawEditorViewArea(float width, float height) {
    // どちらのタブでも、エディタの評価（途中のノード・単独で開いた地形）は続ける。
    m_editorViewVisible = true;
    bool channels = false;
    if (ImGui::BeginTabBar("editorViewTabs")) {
        static const ui::LocalizedText kViewportTab{"ビューポート###EditorViewportTab", "Viewport###EditorViewportTab"};
        static const ui::LocalizedText kChannelTab{"チャンネル###EditorChannelTab", "Channels###EditorChannelTab"};
        if (ImGui::BeginTabItem(kViewportTab.Get())) ImGui::EndTabItem();
        // 開発用（--channel-preview）では、最初からチャンネルを前に出す。
        const ImGuiTabItemFlags channelFlags = (m_options.channelPreview >= 0 && m_frameCounter < 4)
            ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
        if (ImGui::BeginTabItem(kChannelTab.Get(), nullptr, channelFlags)) {
            channels = true;
            ImGui::EndTabItem();
        }
        ui::DrawCurrentTabBarBorder();
        ImGui::EndTabBar();
    }
    // タブの帯と中身の間は詰める（3D の絵が帯にぴったり付く）。
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y);
    const float contentHeight = height - (ImGui::GetCursorPosY() - ImGui::GetCursorStartPos().y);
    if (contentHeight < ui::Scaled(48.0f)) return;
    if (channels) {
        ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_WindowBg));
        ImGui::BeginChild("editorChannelPane", ImVec2(width, contentHeight), ImGuiChildFlags_AlwaysUseWindowPadding,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PopStyleColor();
        DrawChannelPreviewContent();
        ImGui::EndChild();
    } else {
        m_channelPreview.probeHovered = false;
        DrawEditorViewport(width, contentHeight);
    }
}

// ビューポートに重ねるボタン。メインのビューポートと同じ流儀（見ている場所から目を離さずに切り替える）。
void Application::DrawEditorViewportOverlay(const ImVec2& viewportMin, const ImVec2& viewportMax) {
    const float margin = ui::Scaled(10.0f);
    ImGui::SetCursorScreenPos(ImVec2(viewportMin.x + margin, viewportMin.y + margin));
    // ボタンの地はメニューバーと同じ暗さ（メインのビューポートのボタンと同じ）。既定以外は文字を強調する。
    const auto overlayButton = [](const char* label, bool highlighted) {
        if (highlighted) ImGui::PushStyleColor(ImGuiCol_Text, ui::WarnColor());
        ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
        const bool clicked = ImGui::Button(label);
        ImGui::PopStyleColor();
        if (highlighted) ImGui::PopStyleColor();
        return clicked;
    };

    // --- ライティング ---
    static const ui::LocalizedText kLightingNames[] = {
        {"スタジオ", "Studio"}, {"フラット", "Flat"}, {"シーンの光", "Scene Lighting"}};
    renderer::PreviewRenderer::EditorLighting& lighting = m_renderer.EditorLightingMode();
    ImGui::PushID("editorLighting");
    if (overlayButton(kLightingNames[static_cast<int>(lighting)].Get(), false)) ImGui::OpenPopup("##menu");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", ui::Tr("このビューポートの光。スタジオ: 斜め上からの固定の光と影（シーンの時刻に左右されない）\n"
                                       "フラット: 影のない一様な光（色とマスクの確認用）\n"
                                       "シーンの光: メインのビューポートと同じ太陽と空",
                                       "Lighting of this viewport. Studio: a fixed light from above with shadows "
                                       "(independent of the scene's time of day)\n"
                                       "Flat: uniform light without shadows (for checking colors and masks)\n"
                                       "Scene Lighting: the same sun and sky as the main viewport"));
    if (ImGui::BeginPopup("##menu")) {
        for (int i = 0; i < 3; ++i) {
            const auto mode = static_cast<renderer::PreviewRenderer::EditorLighting>(i);
            if (ImGui::Selectable(kLightingNames[i].Get(), lighting == mode)) lighting = mode;
        }
        ImGui::EndPopup();
    }
    ImGui::PopID();

    // --- 表示モード ---
    static const ui::LocalizedText kViewNames[] = {
        {"シェーディング", "Shaded"}, {"ベースカラー", "Base Color"}, {"法線", "Normal"},
        {"ラフネス", "Roughness"}, {"ハイト", "Height"}, {"ワイヤーフレーム", "Wireframe"}, {"クレイ", "Clay"}};
    static const renderer::DebugView kViews[] = {
        renderer::DebugView::Shaded, renderer::DebugView::BaseColor, renderer::DebugView::NormalWorld,
        renderer::DebugView::Roughness, renderer::DebugView::Height, renderer::DebugView::Wireframe,
        renderer::DebugView::Clay};
    renderer::DebugView& debugView = m_renderer.EditorDebug();
    int view = 0;
    for (int i = 0; i < IM_ARRAYSIZE(kViews); ++i) if (kViews[i] == debugView) view = i;
    ImGui::SameLine();
    ImGui::PushID("editorView");
    if (overlayButton(kViewNames[view].Get(), view != 0)) ImGui::OpenPopup("##menu");
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", ui::Tr("このビューポートに何を表示するか（メインのビューポートとは別）",
                                       "What this viewport shows (separate from the main viewport)"));
    if (ImGui::BeginPopup("##menu")) {
        for (int i = 0; i < IM_ARRAYSIZE(kViews); ++i)
            if (ImGui::Selectable(kViewNames[i].Get(), view == i)) debugView = kViews[i];
        ImGui::EndPopup();
    }
    ImGui::PopID();

    // --- インスタンス（配置モデル）の表示 ---
    // 押すたびに切り替える。隠している間は強調する（見えていないことに気づけるように）。
    bool& showInstances = m_renderer.EditorShowInstances();
    ImGui::SameLine();
    ImGui::PushID("editorInstances");
    if (overlayButton(showInstances ? ui::Tr("インスタンス: 表示", "Instances: Shown")
                                    : ui::Tr("インスタンス: 非表示", "Instances: Hidden"), !showInstances))
        showInstances = !showInstances;
    ImGui::PopID();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", ui::Tr("このビューポートに配置モデル（Model Scatter / Model Place）を描くか。クリックで切り替える\n"
                                       "メインのビューポートには効かない（保存しない）。出力を見ているときだけ描かれ、"
                                       "途中のノードのプレビューには出ない",
                                       "Whether this viewport draws placed models (Model Scatter / Model Place). Click to toggle\n"
                                       "Does not affect the main viewport (not saved). Drawn only while showing the output, "
                                       "not for intermediate node previews"));

    // --- プレビュー中のノード ---
    // **プレビュー対象は選択とは別。** どれが出ているかをここに出す。途中のノードを見ている間は強調し、
    // 押すと出力へ戻る。
    const graph::Node* previewNode = m_graph.FindNode(m_previewGraphNode);
    const graph::Pin* previewPin = m_graph.FindPin(m_previewGraphPin);
    char previewLabel[192];
    if (previewNode != nullptr && previewPin != nullptr && previewNode->outputs.size() > 1)
        std::snprintf(previewLabel, sizeof(previewLabel), ui::Tr("プレビュー: %s（%s）", "Preview: %s (%s)"),
                      NodeDisplayName(*previewNode), previewPin->label.c_str());
    else
        std::snprintf(previewLabel, sizeof(previewLabel), ui::Tr("プレビュー: %s", "Preview: %s"),
                      previewNode != nullptr ? NodeDisplayName(*previewNode) : "Output");
    ImGui::SameLine();
    ImGui::PushID("editorPreviewTarget");
    if (overlayButton(previewLabel, previewNode != nullptr) && previewNode != nullptr) SetPreviewGraphNode(0);
    ImGui::PopID();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("%s", previewNode != nullptr
            ? ui::Tr("途中のノードを表示中。クリックで出力へ戻す", "Showing an intermediate node. Click to return to the output")
            : ui::Tr("出力ピンをクリック（またはノードをダブルクリック）で、ここに出す出力を切り替える。\n"
                     "Mask の出力を選ぶと、そのマスクが白黒で貼られる",
                     "Click an output pin (or double-click a node) to switch the output shown here.\n"
                     "Choosing a Mask output shows that mask in black and white"));
    (void)viewportMax;
}

// グラフエディタのビューポート。プレビュー中のノードまでの地形を、メインとは別のカメラで見る。
void Application::DrawEditorViewport(float width, float height) {
    const auto snap = [](float value) {
        const int clamped = std::clamp(static_cast<int>(value), 64, 4096);
        return static_cast<uint32_t>((clamped / 8) * 8);
    };
    m_requestedEditorWidth = snap(width);
    m_requestedEditorHeight = snap(height);

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 size(width, height);
    ImGui::SetNextItemAllowOverlap();
    ImGui::InvisibleButton("##editorViewport", size,
                           ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle |
                           ImGuiButtonFlags_MouseButtonRight);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    if (m_renderer.HasEditorOutput()) {
        drawList->AddImage(static_cast<ImTextureID>(m_renderer.EditorOutputHandle().ptr), origin,
                           ImVec2(origin.x + size.x, origin.y + size.y));
    }
    // **操作はメインのビューポートと同じ**（ユーザー指定 2026-12-20）。Alt + 左 / 中 / 右ドラッグで軌道 / 平行移動 /
    // ドリー、ホイールでカーソルの下の点へズーム、右ドラッグでフライ（WASD / Q / E、ホイールで速さ）、
    // F で中心へ、A で全体を収める。
    renderer::Camera& camera = m_renderer.EditorCamera();
    const ImGuiIO& io = ImGui::GetIO();
    const bool viewActive = ImGui::IsItemActive();
    const bool viewHovered = ImGui::IsItemHovered();
    const ImGuiID viewInputId = ImGui::GetItemID();
    const ImVec2 viewMax(origin.x + size.x, origin.y + size.y);
    // このビューが見ている地形を包む球（単独で開いた地形は、その地形の大きさ）。
    float sceneRadius = m_renderer.BoundingRadius();
    if (EditorPreviewActive() && m_editorPreview->detached && m_editorPreview->planeSize > 0.0f)
        sceneRadius = m_editorPreview->planeSize * 0.5f * 1.41421356f + m_editorPreview->heightMeters * 0.5f;
    const bool flying = HandleFlyCamera(camera, m_editorFly, std::max(sceneRadius * 0.01f, 0.5f), viewActive, !io.KeyAlt);
    // メインのビューポートと同じ座標軸ギズモを左下に出す。
    DrawAxisGizmo(camera, origin, viewMax);
    DrawEditorViewportOverlay(origin, viewMax);
    // カーソルを絵の下へ戻す。SetCursorScreenPos だけで終えると ImGui が「項目を置かずに領域を広げた」と
    // 判定するので、絵と同じ大きさの Dummy を置いて戻す。
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(size);
    if (viewActive && io.KeyAlt) {
        // Alt をビューポートの持ち物にする（メインのビューポートと同じ理由。離した拍子にメニューへ移らせない）。
        ImGui::SetKeyOwner(ImGuiMod_Alt, viewInputId);
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            camera.Orbit(io.MouseDelta.x * 0.006f, io.MouseDelta.y * 0.006f);
        } else if (ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
            camera.Pan(io.MouseDelta.x, io.MouseDelta.y);
        } else if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
            camera.Dolly(io.MouseDelta.x);
        }
    }
    // ボタンの上では視点を動かさない。ビューポートの項目は重なりを許しているので（SetNextItemAllowOverlap）、
    // 上に載ったボタンへカーソルが行くと viewHovered が偽になる。IsAnyItemHovered はビューポート自身でも
    // 真になるので、ここでは使わない。
    const bool overView = viewHovered;
    if (overView && !m_editorFly.held && io.MouseWheel != 0.0f) {
        // カーソルの下の点へ寄る・離れる。高さ 0 の水平面（地形の中ほど）で受け、当たらなければ注視点へ。
        bool zoomed = false;
        DirectX::XMVECTOR determinant;
        const DirectX::XMMATRIX inverse =
            DirectX::XMMatrixInverse(&determinant, camera.ViewMatrix() * camera.ProjectionMatrix());
        if (DirectX::XMVectorGetX(determinant) != 0.0f && size.x > 0.0f && size.y > 0.0f) {
            const float ndcX = ((io.MousePos.x - origin.x) / size.x) * 2.0f - 1.0f;
            const float ndcY = 1.0f - ((io.MousePos.y - origin.y) / size.y) * 2.0f;
            DirectX::XMFLOAT3 nearPoint, farPoint;
            DirectX::XMStoreFloat3(&nearPoint, DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(ndcX, ndcY, 0.0f, 1.0f), inverse));
            DirectX::XMStoreFloat3(&farPoint, DirectX::XMVector3TransformCoord(DirectX::XMVectorSet(ndcX, ndcY, 1.0f, 1.0f), inverse));
            const float dy = farPoint.y - nearPoint.y;
            const float t = std::abs(dy) > 1.0e-9f ? -nearPoint.y / dy : -1.0f;
            if (t > 0.0f && t <= 1.0f) {
                camera.ZoomAbout(DirectX::XMFLOAT3{nearPoint.x + (farPoint.x - nearPoint.x) * t, 0.0f,
                                                   nearPoint.z + (farPoint.z - nearPoint.z) * t}, io.MouseWheel);
                zoomed = true;
            }
        }
        if (!zoomed) camera.Zoom(io.MouseWheel);
    }
    if (overView && !flying && !WalkModeTakesKeys() && !io.WantTextInput && !io.KeyShift && !io.KeyAlt && !io.KeyCtrl) {
        constexpr DirectX::XMFLOAT3 kCenter{0.0f, 0.0f, 0.0f};
        if (ImGui::IsKeyPressed(ImGuiKey_F, false)) camera.Focus(kCenter);
        else if (ImGui::IsKeyPressed(ImGuiKey_A, false)) camera.Frame(kCenter, sceneRadius);
    }
    // 評価が追いついていない間は、右上に印を出す。
    if (!EditorPreviewSettled()) {
        const char* text = ui::Tr("評価中…", "Evaluating…");
        const ImVec2 textSize = ImGui::CalcTextSize(text);
        const float pad = ui::Scaled(6.0f);
        drawList->AddText(ImVec2(origin.x + size.x - textSize.x - pad, origin.y + pad),
                          ImGui::GetColorU32(ImGuiCol_Text), text);
    }
}

D3D12_GPU_DESCRIPTOR_HANDLE Application::GraphLayerThumbnail(graph::GraphId nodeId) const {
    const compositor::MaterialEvaluator& evaluator = m_renderer.Evaluator();
    const uint64_t revision = evaluator.EvaluatedRevision();
    // 単独で開いている間、本体の評価はシーンの（別の）グラフのもの。ノードの ID が重なるので引かない。
    if (!DetachedTerrain()) for (const GraphMaskOpSources& sources : m_graphMaskOpSources) {
        if (sources.revision != revision) {
            continue;
        }
        // 同じノードが Mask だけの差し込み（maskOnly）で先に並ぶことがあるので、
        // 後ろから探して Result のほう（本流）を取る。
        for (size_t i = sources.layers.size(); i-- > 0;) {
            if (sources.layers[i] == nodeId) {
                return evaluator.LayerThumbnailHandle(i);
            }
        }
        break;
    }
    // 出力のチェーンに無いノードは、グラフエディタのプレビューの評価から引く。
    if (m_editorPreview) {
        const compositor::MaterialEvaluator& preview = m_editorPreview->evaluator;
        for (const GraphMaskOpSources& sources : m_editorPreview->sources) {
            if (sources.revision != preview.EvaluatedRevision()) continue;
            for (size_t i = sources.layers.size(); i-- > 0;) {
                if (sources.layers[i] == nodeId) return preview.LayerThumbnailHandle(i);
            }
            break;
        }
    }
    return D3D12_GPU_DESCRIPTOR_HANDLE{0};
}

D3D12_GPU_DESCRIPTOR_HANDLE Application::GraphMaskThumbnail(graph::GraphId nodeId,
                                                            size_t outputIndex) const {
    const compositor::MaterialEvaluator& evaluator = m_renderer.Evaluator();
    const uint64_t revision = evaluator.EvaluatedRevision();
    if (!DetachedTerrain()) for (const GraphMaskOpSources& sources : m_graphMaskOpSources) {
        if (sources.revision != revision) {
            continue;
        }
        for (size_t i = 0; i < sources.ops.size(); ++i) {
            if (sources.ops[i].nodeId == nodeId && sources.ops[i].outputIndex == outputIndex) {
                return evaluator.MaskOpThumbnailHandle(i);
            }
        }
        break;
    }
    if (m_editorPreview) {
        const compositor::MaterialEvaluator& preview = m_editorPreview->evaluator;
        for (const GraphMaskOpSources& sources : m_editorPreview->sources) {
            if (sources.revision != preview.EvaluatedRevision()) continue;
            for (size_t i = 0; i < sources.ops.size(); ++i) {
                if (sources.ops[i].nodeId == nodeId && sources.ops[i].outputIndex == outputIndex)
                    return preview.MaskOpThumbnailHandle(i);
            }
            break;
        }
    }
    for (const auto& slot : m_cloudMasks) {
        if (!slot.pin || !slot.Ready()) continue;
        for (size_t i=0; i<slot.sources.size(); ++i) {
            if (slot.sources[i].nodeId == nodeId && slot.sources[i].outputIndex == outputIndex)
                return slot.evaluator.MaskOpThumbnailHandle(i);
        }
    }
    return D3D12_GPU_DESCRIPTOR_HANDLE{0};
}

// 選択中のノードを控える。**出力ノードは対象外**（1 つだけ繋ぐ前提のノードで、
// 増やしても迷うだけなので）。
void Application::CopySelectedGraphNodes() {
    std::vector<const graph::Node*> nodes;
    for (const graph::GraphId id : m_selectedGraphNodes) {
        const graph::Node* node = m_graph.FindNode(id);
        if (node != nullptr && node->kind != graph::NodeKind::Output && node->kind != graph::NodeKind::CloudOutput) {
            nodes.push_back(node);
        }
    }
    if (nodes.empty()) {
        return;
    }

    m_graphClipboard.clear();
    m_graphPasteCount = 0;
    for (const graph::Node* node : nodes) {
        GraphClipboardNode entry;
        entry.kind = node->kind;
        entry.settings = node->settings;
        entry.posX = node->posX;
        entry.posY = node->posY;
        entry.note = node->note;
        entry.bypass = node->bypass;
        const ImVec2 size = ed::GetNodeSize(ed::NodeId(node->id));
        entry.sizeX = size.x;
        entry.sizeY = size.y;
        for (const graph::Pin& pin : node->inputs) {
            GraphClipboardNode::Source source;
            // この入力へ繋がっているリンクの「出力ピン」を覚える。
            for (const graph::Link& link : m_graph.Links()) {
                if (link.endPin != pin.id) {
                    continue;
                }
                const graph::Pin* startPin = m_graph.FindPin(link.startPin);
                if (startPin == nullptr) {
                    break;
                }
                // コピーした集合の中を指しているなら、貼った側どうしで繋ぎ直す。
                for (size_t i = 0; i < nodes.size(); ++i) {
                    if (nodes[i]->id == startPin->nodeId) {
                        source.copiedIndex = static_cast<int>(i);
                        break;
                    }
                }
                // 集合の外なら、**元の親へ繋いだまま**にする。
                if (source.copiedIndex < 0) {
                    source.externalPin = link.startPin;
                }
                break;
            }
            entry.inputs.push_back(source);
        }
        m_graphClipboard.push_back(std::move(entry));
    }

    // 別のシーンへ貼ったときに引き直せるよう、参照の中身（パス・uid）を控える。
    m_graphClipboardIdentity = m_graph.Identity();
    m_graphClipboardTextures.clear();
    m_graphClipboardMaterials.clear();
    m_graphClipboardModels.clear();
    io::NodeReferenceRemap collect;
    collect.texture = [this](compositor::TextureId id) {
        if (const compositor::LibraryTexture* texture = m_textureLibrary.Find(id))
            m_graphClipboardTextures[id] = {texture->path, {}, texture->name};
        return id;
    };
    collect.material = [this](compositor::MaterialAssetId id) {
        if (const compositor::MaterialAsset* material = m_materialLibrary.Find(id))
            m_graphClipboardMaterials[id] = {material->assetPath, material->assetUid, material->name};
        return id;
    };
    collect.model = [this](uint64_t id) {
        const auto model = std::find_if(m_models.begin(), m_models.end(),
                                         [id](const renderer::ModelAsset& asset) { return asset.id == id; });
        if (model != m_models.end()) m_graphClipboardModels[id] = {model->assetPath, model->assetUid, model->name};
        return id;
    };
    for (GraphClipboardNode& entry : m_graphClipboard) io::RemapNodeReferences(entry.settings, collect);
    TG_LOG_INFO(ui::Tr("ノードをコピーしました: %zu 個", "Copied nodes: %zu"), m_graphClipboard.size());
}

void Application::PasteGraphNodes(const ImVec2& viewCenter) {
    if (m_graphClipboard.empty()) {
        return;
    }
    // 別のシーンでコピーしたノードは、参照を読み込みながら貼るのでフレームの外へ回す。
    if (m_graphClipboardIdentity != m_graph.Identity()) {
        m_pendingGraphPaste = viewCenter;
        return;
    }
    PlaceGraphClipboard(viewCenter, false);
}

void Application::PlaceGraphClipboard(const ImVec2& viewCenter, bool foreign) {
    // 貼るたびに少しずらす。同じ場所に重ねると、貼れたのかどうか分からない。
    // **4 回で一巡させる。** 増やし続けると、貼るほど画面の中央から遠ざかる。
    ++m_graphPasteCount;
    const float offset = 28.0f * static_cast<float>(m_graphPasteCount % 4);

    // **貼る先は今見えている所**。コピー元が画面の外にあっても、貼ったノードが
    // どこかへ消えないように、集合の中心をキャンバスの中央へ持ってくる。
    // 集合の中の相対の配置はそのまま。
    float minX = m_graphClipboard.front().posX;
    float minY = m_graphClipboard.front().posY;
    float maxX = minX;
    float maxY = minY;
    for (const GraphClipboardNode& entry : m_graphClipboard) {
        minX = std::min(minX, entry.posX);
        minY = std::min(minY, entry.posY);
        maxX = std::max(maxX, entry.posX + entry.sizeX);
        maxY = std::max(maxY, entry.posY + entry.sizeY);
    }
    const float deltaX = viewCenter.x - (minX + maxX) * 0.5f + offset;
    const float deltaY = viewCenter.y - (minY + maxY) * 0.5f + offset;

    // 別のシーンから来たノードの参照を、このシーンのライブラリで引き直す。
    // ID はシーンを読むたびに振り直されるので、パス（テクスチャ）と uid（マテリアル・モデル）で探す。
    // このシーンに無ければ読み込み、読めなければ外す。ペイントの筆跡はシーンの外へ持ち出せない。
    io::NodeReferenceRemap remap;
    size_t unresolved = 0;
    size_t droppedPaint = 0;
    if (foreign) {
        const io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks, m_skyLibrary,
                                   m_renderer, m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
        // uid で探し、無ければアセットを読み込んでからもう一度探す。
        const auto resolveAsset = [&](const GraphClipboardAsset& asset, const auto& findByUid) {
            if (!asset.uid.empty()) {
                if (const auto id = findByUid(asset.uid)) return id;
                if (!asset.path.empty() && m_workspace.Contains(asset.path) &&
                    io::LoadSharedAsset(m_workspace, asset.path, m_device, m_pipelineCache, refs)) {
                    m_assetRefresh = true;
                    if (const auto id = findByUid(asset.uid)) return id;
                }
            }
            ++unresolved;
            TG_LOG_WARN(ui::Tr("貼り付けたノードの参照を外しました（このシーンで読み込めません）: %s", "Removed a reference from the pasted nodes (cannot be loaded in this scene): %s"), asset.name.c_str());
            return decltype(findByUid(asset.uid)){};
        };
        remap.texture = [&](compositor::TextureId id) {
            const auto found = m_graphClipboardTextures.find(id);
            if (found == m_graphClipboardTextures.end()) return compositor::kNoTexture;
            const GraphClipboardAsset& texture = found->second;
            const compositor::TextureId loaded = m_textureLibrary.Load(m_device, m_pipelineCache, texture.path);
            // プロジェクトを開くときと同じく、読めない画像はリンク切れとして参照を残す。
            return loaded != compositor::kNoTexture ? loaded : m_textureLibrary.AddMissing(texture.path, texture.name);
        };
        remap.material = [&](compositor::MaterialAssetId id) {
            const auto found = m_graphClipboardMaterials.find(id);
            if (found == m_graphClipboardMaterials.end()) return compositor::kNoMaterialAsset;
            return resolveAsset(found->second, [this](const std::string& uid) {
                for (const compositor::MaterialAsset& asset : m_materialLibrary.Entries())
                    if (asset.assetUid == uid) return asset.id;
                return compositor::kNoMaterialAsset;
            });
        };
        remap.model = [&](uint64_t id) {
            const auto found = m_graphClipboardModels.find(id);
            if (found == m_graphClipboardModels.end()) return uint64_t{0};
            return resolveAsset(found->second, [this](const std::string& uid) {
                for (const renderer::ModelAsset& asset : m_models)
                    if (asset.assetUid == uid) return asset.id;
                return uint64_t{0};
            });
        };
        remap.paint = [&](compositor::PaintMaskId) {
            ++droppedPaint;
            return compositor::kNoPaintMask;
        };
    }

    std::vector<graph::GraphId> created(m_graphClipboard.size(), 0);
    for (size_t i = 0; i < m_graphClipboard.size(); ++i) {
        const GraphClipboardNode& entry = m_graphClipboard[i];
        const graph::GraphId nodeId = m_graph.CreateNode(entry.kind);
        graph::Node* node = m_graph.FindMutableNode(nodeId);
        if (node == nullptr) {
            continue;
        }
        node->settings = entry.settings;
        if (foreign) io::RemapNodeReferences(node->settings, remap);
        node->note = entry.note;
        node->bypass = entry.bypass;
        node->component = std::max(0, m_editComponent);
        node->posX = entry.posX + deltaX;
        node->posY = entry.posY + deltaY;
        node->positionValid = true;
        created[i] = nodeId;
        m_graphNodesToPlace.push_back(nodeId);
    }

    // 接続を張り直す。集合の中どうしは貼った側で、外は**元の親のまま**繋ぐ。
    // 出力側（自分を使っていた下流）は繋がない。入力ピンは 1 本しか持てないので、
    // 繋ぐと元のノードから奪ってしまう。
    for (size_t i = 0; i < m_graphClipboard.size(); ++i) {
        const graph::Node* node = m_graph.FindNode(created[i]);
        if (node == nullptr) {
            continue;
        }
        const GraphClipboardNode& entry = m_graphClipboard[i];
        for (size_t pinIndex = 0; pinIndex < entry.inputs.size(); ++pinIndex) {
            if (node->kind!=graph::NodeKind::CloudMerge && node->kind!=graph::NodeKind::ModelMerge && pinIndex >= node->inputs.size()) {
                break;
            }
            const GraphClipboardNode::Source& source = entry.inputs[pinIndex];
            const graph::GraphId endPin = (node->kind==graph::NodeKind::CloudMerge || node->kind==graph::NodeKind::ModelMerge) ? node->inputs.back().id : node->inputs[pinIndex].id;
            if (source.copiedIndex >= 0 &&
                static_cast<size_t>(source.copiedIndex) < created.size()) {
                const graph::Node* upstream = m_graph.FindNode(created[source.copiedIndex]);
                if (upstream != nullptr && !upstream->outputs.empty()) {
                    m_graph.CreateLink(upstream->outputs.front().id, endPin);
                }
            } else if (source.externalPin != 0 && !foreign) {
                // 元のノードが消えていれば CanCreateLink が弾く（何も起きない）。
                // 別の文書では同じ番号のピンが無関係なノードを指しうるので繋がない。
                m_graph.CreateLink(source.externalPin, endPin);
            }
        }
    }

    for (const graph::GraphId id : created) {
        if (id != 0) {
            m_selectedGraphNode = id;
            break;
        }
    }
    MarkDocumentChanged();
    if (droppedPaint > 0) TG_LOG_WARN(ui::Tr("ペイントマスクは別のシーンへ持ち出せないため外しました: %zu 箇所", "Removed paint masks, which cannot be moved to another scene: %zu"), droppedPaint);
    if (unresolved > 0 || droppedPaint > 0) return;  // 警告をステータスバーに残す
    TG_LOG_INFO(ui::Tr("ノードを貼り付けました: %zu 個", "Pasted nodes: %zu"), m_graphClipboard.size());
}

// 選んでいる雲の形状ノードのプロパティに出す数。球の生成（CompileCloudShapes）は重いので、
// グラフの版とノードが同じ間は前の結果を返す。値を変えたフレームは版がまだ上がっていないので、
// 表示が追いつくのは次のフレーム。
const Application::CloudShapeSummary& Application::CloudShapeSummaryFor(graph::GraphId nodeId) {
    CloudShapeSummary& summary = m_cloudShapeSummary;
    if (summary.revision != m_graph.Revision() || summary.nodeId != nodeId) {
        const graph::CompiledCloud generated = m_graph.CompileCloudShapes(nodeId);
        summary = {};
        summary.revision = m_graph.Revision();
        summary.nodeId = nodeId;
        summary.smoothness = generated.smoothness;
        summary.primitiveCount = generated.primitives.size();
        summary.shapeOverflow = generated.shapeOverflow;
        if (generated.mapGuide) {
            summary.hasMapGuide = true;
            summary.edgeCount = generated.mapGuide->edgeCount;
            summary.columnCount = generated.mapGuide->columnCount;
        }
    }
    return summary;
}

const std::vector<graph::GraphId>& Application::GraphCycleNodes() {
    if (m_graphCycleRevision != m_graph.Revision()) {
        m_graphCycleRevision = m_graph.Revision();
        m_graphCycleNodes = m_graph.FindCycleNodes();
    }
    return m_graphCycleNodes;
}

void Application::DrawGraphNode(const graph::Node& node) {
    // ノードの幅。**ピンのラベルが重ならない幅まで広げる。**
    // 入力は左、出力は右へ寄せるので、同じ行に並ぶ 2 つのラベルの合計が要る幅になる。
    // 200px 固定にしていたときは、Mask Blend の Foreground / Background のような
    // 長い名前が出力の Mask と重なっていた。
    constexpr float kNodeMinWidth = 200.0f;
    // ピンの丸は中身の端（縁から余白の幅ぶん内側）に置き、ラベルはその横から始まる。
    float rowWidth = 0.0f;
    for (size_t row = 0; row < std::max(node.inputs.size(), node.outputs.size()); ++row) {
        float width = 0.0f;
        if (row < node.inputs.size()) {
            width += kPinLabelOffset + ImGui::CalcTextSize(node.inputs[row].label.c_str()).x;
        }
        if (row < node.outputs.size()) {
            width += ImGui::CalcTextSize(node.outputs[row].label.c_str()).x + kPinLabelOffset;
        }
        rowWidth = std::max(rowWidth, width);
    }
    // 入力と出力のラベルの間に隙間を空ける。詰まっていると 1 語に見える。
    const float kNodeWidth = std::max(kNodeMinWidth, rowWidth + 24.0f);
    const ImVec4 accent = NodeAccentColor(node.kind);
    // **プレビュー中のノードは枠を明るくする。** 選択（プロパティ）と
    // プレビューは別なので、どれが画面に出ているのかが分かるようにする。
    const bool isPreview = (node.id == m_previewGraphNode) ||
                           (m_previewGraphNode == 0 && node.kind == graph::NodeKind::Output);
    const auto* missingSettings = std::get_if<graph::MissingNodeSettings>(&node.settings);
    // 循環に入っているノード。接続では弾くので、壊れたファイルを読んだときだけ出る。
    const std::vector<graph::GraphId>& cycleNodes = GraphCycleNodes();
    const bool inCycle = std::binary_search(cycleNodes.begin(), cycleNodes.end(), node.id);
    // バイパス（左上の角の印）。レイヤーと雲は自前の「有効」と同じ値を指す（graph::IsBypassed）。
    const bool canBypass = graph::CanBypass(node);
    const bool bypassed = canBypass && graph::IsBypassed(node);
    // 扱えないノードと循環に入っているノードはエラー色の枠で目立たせる。
    // バイパス中は左上の印と同じ警告色の枠にし、地を透かして中身を薄くする（効いていないことを示す）。
    const ImVec4 nodeBorderColor = (missingSettings != nullptr || inCycle) ? ImGui::ColorConvertU32ToFloat4(ui::ErrorColor())
                                 : bypassed ? ImGui::ColorConvertU32ToFloat4(ui::WarnColor())
                                 : isPreview ? ImVec4(0.72f, 0.76f, 0.62f, 1.0f)
                                             : kNodeBorder;
    ImVec4 nodeBackground = kNodeBackground;
    if (bypassed) nodeBackground.w *= kBypassBackgroundAlpha;
    const ImVec4 activeNodeBorderColor(0.59f, 0.64f, 0.68f, 1.0f);
    ed::PushStyleVar(ed::StyleVar_NodePadding, ImVec4(kNodePadding, kNodePadding, kNodePadding, kNodePadding));
    ed::PushStyleVar(ed::StyleVar_NodeRounding, 6.0f);
    ed::PushStyleVar(ed::StyleVar_NodeBorderWidth, (isPreview || inCycle || bypassed) ? 2.0f : 1.0f);
    ed::PushStyleVar(ed::StyleVar_SelectedNodeBorderWidth, 1.8f);
    ed::PushStyleColor(ed::StyleColor_NodeBg, nodeBackground);
    ed::PushStyleColor(ed::StyleColor_NodeBorder, nodeBorderColor);
    ed::PushStyleColor(ed::StyleColor_HovNodeBorder, activeNodeBorderColor);
    ed::PushStyleColor(ed::StyleColor_SelNodeBorder, activeNodeBorderColor);

    ed::BeginNode(ed::NodeId(node.id));
    // ノードの左の縁（入力の丸を置く所）。右の縁は、見出しを描いた後に中身の幅から決める。
    const float nodeLeftX = ImGui::GetCursorScreenPos().x - kNodePadding;

    // ヘッダ: 種類色の印 + 名前。レイヤーが無効なら名前を落とした色で描く。
    const auto* layerSettings = std::get_if<graph::LayerNodeSettings>(&node.settings);
    // 出口ノードは表示フラグを持つ。隠している出口も、無効のレイヤーと同じく名前を落とした色で描く。
    const bool displayOutput = graph::IsDisplayOutputKind(node.kind);
    const bool outputHidden = displayOutput && OutputHidden(node.id);
    const bool enabled = !bypassed && !outputHidden;
    {
        const ImVec2 cursor = ImGui::GetCursorScreenPos();
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        // 種類色の印がバイパスのボタンを兼ねる（Houdini のノードの左端のフラグ）。
        // バイパス中は警告色で塗り、名前を落とした色にする。カーソルを載せると枠を出して押せることを示す。
        bool hovered = false;
        if (canBypass) {
            ImGui::PushID(static_cast<int>(node.id));
            if (ImGui::InvisibleButton("##bypass", ImVec2(16.0f, 16.0f))) {
                if (graph::Node* mutableNode = m_graph.FindMutableNode(node.id)) {
                    graph::SetBypassed(*mutableNode, !bypassed);
                    m_graph.MarkDirty();
                    MarkDocumentChanged();
                }
            }
            hovered = ImGui::IsItemHovered();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                ImGui::SetTooltip("%s", bypassed ? ui::Tr("バイパス中（このノードを飛ばしている）。クリックで戻す",
                                                          "Bypassed (this node is skipped). Click to restore")
                                                 : ui::Tr("バイパス。このノードを飛ばし、入力をそのまま下流へ通す\n"
                                                          "通す入力が無いノードは空（マスクは黒）を出す。保存する",
                                                          "Bypass. Skips this node and passes its input straight downstream\n"
                                                          "Nodes with no input to pass output empty (black for masks). Saved"));
            }
            ImGui::PopID();
        } else {
            ImGui::Dummy(ImVec2(16.0f, 16.0f));
        }
        const ImVec2 markMin(cursor.x, cursor.y + 3.0f), markMax(cursor.x + 10.0f, cursor.y + 13.0f);
        drawList->AddRectFilled(markMin, markMax, bypassed ? ui::WarnColor() : ColorToU32(accent), 2.0f);
        if (hovered) {
            drawList->AddRect(ImVec2(markMin.x - 2.0f, markMin.y - 2.0f), ImVec2(markMax.x + 2.0f, markMax.y + 2.0f),
                              ImGui::GetColorU32(ImGuiCol_Text), 3.0f);
        }
        // 印より後ろ（名前・サムネイル・ピン）をまとめて薄くする。素通りの線を描く前に戻す。
        if (bypassed) ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * kBypassContentAlpha);
        ImGui::SameLine();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - 2.0f);
        const ImVec4 titleColor =
            missingSettings != nullptr ? ImGui::ColorConvertU32ToFloat4(ui::ErrorColor())
            : enabled ? ImVec4(0.88f, 0.88f, 0.88f, 1.0f) : ImVec4(0.55f, 0.55f, 0.55f, 1.0f);
        ImGui::TextColored(titleColor, "%s", missingSettings != nullptr ? missingSettings->kindName.c_str() : NodeDisplayName(node));
        if (missingSettings != nullptr) {
            ImGui::TextColored(ImVec4(0.55f, 0.57f, 0.55f, 1.0f), "%s",
                               ui::Tr("扱えないノード（この版では未対応）", "Unsupported node (not in this version)"));
        }
        if (isPreview) {
            // ビューポートに出ている印。名前の右に小さく添える。
            ImGui::SameLine();
            ImGui::TextColored(ImVec4(0.72f, 0.76f, 0.62f, 1.0f), "●");
        }
        // メモの印。載せると全文をツールチップで見せる。
        if (!node.note.empty()) {
            ImGui::SameLine();
            DrawNoteIcon();
            if (ImGui::IsItemHovered()) m_graphNoteHover = node.id;
        }
        // 表示フラグ（目）とリファレンス表示のトグルは、シーン階層の出口の行に置く（ノードには置かない）。
        // 隠している出口は、上で名前を落とした色にして分かるようにしている。
        // 種類はヘッダの下に小さく添える。名前と種類の両方が分かるようにする。
        if (const graph::NodeDefinition* definition = graph::FindNodeDefinition(node.kind);
            definition != nullptr && layerSettings != nullptr) {
            ImGui::TextColored(ImVec4(0.55f, 0.57f, 0.55f, 1.0f), "%s%s", definition->title,
                               bypassed ? ui::Tr("（バイパス）", " (Bypassed)") : "");
        }
    }

    // 中身の幅。ピンの行・見出し・サムネイルのうち一番広いもの。**前のフレームの大きさは使わない**
    // （出力のラベルを右の縁に揃えるので、前の幅を使うと縮まなくなる）。
    // 見出しの右端は、ノードのグループの中で届いた一番右（BeginNode が BeginGroup するので見出しだけの範囲）。
    const float contentLeftX = nodeLeftX + kNodePadding;
    const float headerWidth = ImGui::GetCurrentWindow()->DC.CursorMaxPos.x - contentLeftX;
    float thumbnailRowWidth = 0.0f;
    if (graph::IsMaskNodeKind(node.kind) || layerSettings != nullptr) {
        const bool twoThumbnails = !graph::IsMaskNodeKind(node.kind) && graph::IsLayerMaskSourceKind(node.kind);
        thumbnailRowWidth = ui::Scaled(ui::kNodeThumbnail) * (twoThumbnails ? 2.0f : 1.0f) +
                            (twoThumbnails ? ImGui::GetStyle().ItemSpacing.x : 0.0f);
    }
    const float contentWidth = std::max({kNodeWidth, headerWidth, thumbnailRowWidth});
    // 右の縁（出力の丸を置く所）。
    const float nodeRightX = contentLeftX + contentWidth + kNodePadding;

    ImGui::Dummy(ImVec2(contentWidth, 8.0f));
    const float rowStartX = ImGui::GetCursorPosX();
    const float rowY = ImGui::GetCursorPosY();

    // **ラベルもピンの当たり判定に入れる。** 丸だけだと小さく、
    // 出力ピンのクリック（プレビューの切り替え）も接続も狙いにくい。
    const ImVec4 pinLabelColor(0.62f, 0.64f, 0.62f, 1.0f);
    // 丸の中心。バイパス中の素通りの線を引くのに使う（バイパスでなければ確保しない）。
    std::vector<ImVec2> inputCenters(bypassed ? node.inputs.size() : 0);
    std::vector<ImVec2> outputCenters(bypassed ? node.outputs.size() : 0);

    for (size_t inputIndex = 0; inputIndex < node.inputs.size(); ++inputIndex) {
        const graph::Pin& input = node.inputs[inputIndex];
        const float inputY = rowY + static_cast<float>(inputIndex) * 24.0f;
        // 丸は左の縁から余白の幅ぶん内側（中身の左端）、ラベルの縦の中央。ラベルは丸の横から。
        ImGui::SetCursorPos(ImVec2(rowStartX + kPinLabelOffset, inputY + 2.0f));
        ed::BeginPin(ed::PinId(input.id), ed::PinKind::Input);
        ImGui::TextColored(pinLabelColor, "%s", input.label.c_str());
        const ImVec2 labelMin = ImGui::GetItemRectMin(), labelMax = ImGui::GetItemRectMax();
        const PinGeometry geometry =
            DrawRoundPin(input, ImVec2(contentLeftX, (labelMin.y + labelMax.y) * 0.5f), nodeLeftX);
        if (bypassed) inputCenters[inputIndex] = geometry.center;
        // 丸からラベルの右端まで。**縦は丸の高さに揃える**（行が重ならないように）。
        ed::PinRect(geometry.min, ImVec2(labelMax.x, geometry.max.y));
        ed::EndPin();
    }

    for (size_t outputIndex = 0; outputIndex < node.outputs.size(); ++outputIndex) {
        const graph::Pin& output = node.outputs[outputIndex];
        // **どの出力を見ているか**を丸の塗りで示す。堆積のように出力が 2 つある
        // ノードでは、Result と Mask のどちらが画面に出ているのかが要る。
        const bool previewOutput = isPreview && ((output.id == m_previewGraphPin) ||
                                                 (m_previewGraphPin == 0 && outputIndex == 0));
        const float outputY = rowY + static_cast<float>(outputIndex) * 24.0f;
        const float labelWidth = ImGui::CalcTextSize(output.label.c_str()).x;
        // 丸は右の縁から余白の幅ぶん内側（中身の右端）。ラベルは丸の手前で終わる。
        ImGui::SetCursorPos(ImVec2(rowStartX + contentWidth - kPinLabelOffset - labelWidth, outputY + 2.0f));
        ed::BeginPin(ed::PinId(output.id), ed::PinKind::Output);
        ImGui::TextColored(pinLabelColor, "%s", output.label.c_str());
        const ImVec2 labelMin = ImGui::GetItemRectMin(), labelMax = ImGui::GetItemRectMax();
        const PinGeometry geometry =
            DrawRoundPin(output, ImVec2(nodeRightX - kNodePadding, (labelMin.y + labelMax.y) * 0.5f), nodeRightX,
                         previewOutput);
        if (bypassed) outputCenters[outputIndex] = geometry.center;
        // ラベルの左端から丸まで。
        ed::PinRect(ImVec2(labelMin.x, geometry.min.y), geometry.max);
        ed::EndPin();
    }
    // ピンの行の下端へカーソルを置き直す。ループの後のカーソルは**最後に描いた出力ラベルの下**に
    // あるので、そこから行数ぶん足すと出力の多いノードほど隙間が膨らむ。
    const size_t pinRowCount = std::max(node.inputs.size(), node.outputs.size());
    const float pinRowsBottom =
        (pinRowCount > 0)
            ? rowY + static_cast<float>(pinRowCount - 1) * 24.0f + 2.0f + ImGui::GetTextLineHeightWithSpacing()
            : rowY;
    ImGui::SetCursorPos(ImVec2(rowStartX, pinRowsBottom));
    ImGui::Dummy(ImVec2(contentWidth, 4.0f));

    // サムネイル。**繋ぎ替えずに中身が分かる**ようにするためのもの。ピンの行の下に置く（ユーザー指定 2026-11-24）。
    //   - レイヤーのノード（Heightmap / Shape / 加工…）: そのレイヤーまで
    //     合成した結果（アルベドに Height の勾配で陰影を付けたもの）。
    //   - Surface: 割り当てたマテリアルのサムネイル（未割り当てなら合成結果）。
    //     Mask 出力を持つ加工ノードは、隣に最初の Mask（白黒）も出す。
    //   - マスクのノード: 焼いたマスク（白黒）。
    //   - プレビューしていない枝は評価されないので、枠だけの空き（未評価）になる。
    {
        const float thumbnailSize = ui::Scaled(ui::kNodeThumbnail);
        if (graph::IsMaskNodeKind(node.kind)) {
            ImGui::Dummy(ImVec2(contentWidth, 2.0f));
            const D3D12_GPU_DESCRIPTOR_HANDLE handle = GraphMaskThumbnail(node.id, 0);
            ui::ThumbnailImage(static_cast<ImTextureID>(handle.ptr), thumbnailSize);
        } else if (layerSettings != nullptr) {
            ImGui::Dummy(ImVec2(contentWidth, 2.0f));
            // Surface は割り当てたマテリアル（レイヤーマテリアルを含む）のサムネイルを出す。
            // 何を貼っているかが一目で分かるように。未割り当てなら合成結果のまま。
            D3D12_GPU_DESCRIPTOR_HANDLE result{0};
            if (node.kind == graph::NodeKind::Surface &&
                layerSettings->layer.material != compositor::kNoMaterialAsset) {
                result = m_materialLibrary.ThumbnailHandle(layerSettings->layer.material);
            } else {
                result = GraphLayerThumbnail(node.id);
            }
            ui::ThumbnailImage(static_cast<ImTextureID>(result.ptr), thumbnailSize);
            // マテリアル一覧からサムネイルへ落とすと、そのノードに割り当たる
            // （Surface だけ）。ID の無いアイテムでも BeginDragDropTarget は矩形から
            // ID を作るので受けられる。
            if (node.kind == graph::NodeKind::Surface && ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* payload =
                        ImGui::AcceptDragDropPayload(kMaterialDragDropType);
                    payload != nullptr) {
                    const auto dropped =
                        *static_cast<const compositor::MaterialAssetId*>(payload->Data);
                    if (graph::Node* mutableNode = m_graph.FindMutableNode(node.id)) {
                        if (auto* mutableSettings =
                                std::get_if<graph::LayerNodeSettings>(&mutableNode->settings);
                            mutableSettings != nullptr &&
                            mutableSettings->layer.material != dropped) {
                            mutableSettings->layer.material = dropped;
                            m_graph.MarkDirty();
                            MarkDocumentChanged();
                        }
                    }
                }
                ImGui::EndDragDropTarget();
            }
            if (graph::IsLayerMaskSourceKind(node.kind)) {
                ImGui::SameLine();
                const D3D12_GPU_DESCRIPTOR_HANDLE mask = GraphMaskThumbnail(node.id, 0);
                ui::ThumbnailImage(static_cast<ImTextureID>(mask.ptr), thumbnailSize);
            }
        }
    }

    // バイパス中は、下流へ通している入力から出力まで、ノードを横切る警告色の破線を引く
    // （空を出す出力には引かない。通しているか空かの違いも見える）。
    if (bypassed) {
        ImGui::PopStyleVar();
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        const ImU32 color = ui::WarnColor();
        for (size_t outputIndex = 0; outputIndex < node.outputs.size(); ++outputIndex) {
            const graph::Pin* through = graph::BypassInputFor(node, node.outputs[outputIndex]);
            if (through == nullptr) continue;
            const size_t inputIndex = static_cast<size_t>(through - node.inputs.data());
            DrawDashedLine(drawList, inputCenters[inputIndex], outputCenters[outputIndex], color);
        }
    }

    ed::EndNode();
    ed::PopStyleColor(4);
    ed::PopStyleVar(4);
}

// 選んだノードを揃える / 並べる（ノードの右クリックの「整列」）。
//
// 位置はエディタが持つ値（ed::GetNodePosition / GetNodeSize）で計算してエディタへ書く。
// ノードへの書き戻しはパネルの最後の同期に任せる。
//
// **アンドゥは「揃える前」を 1 段にする。** 移動だけでは段を積まない作りなので、
// 最後に確定した状態（m_committed）は、その後に手で動かした位置を含まない。
// そのまま積むと、アンドゥで手の移動まで戻ってしまう。先に今の位置で取り直す。
void Application::AlignSelectedGraphNodes(GraphAlign mode) {
    struct Item {
        ed::NodeId id;
        ImVec2 pos;
        ImVec2 size;
        // 下に出すメモの吹き出しの高さ（隙間を含む）。縦に詰めるときはこのぶん下を空ける。
        float note = 0.0f;
        float Top() const { return pos.y; }
        float Bottom() const { return pos.y + size.y + note; }
        float Right() const { return pos.x + size.x; }
    };
    std::vector<ed::NodeId> selected(static_cast<size_t>(std::max(ed::GetSelectedObjectCount(), 0)));
    const int selectedCount = selected.empty() ? 0
        : ed::GetSelectedNodes(selected.data(), static_cast<int>(selected.size()));
    const bool showNotes = m_settings.Display().showNodeNotes;
    std::vector<Item> items;
    for (int i = 0; i < selectedCount; ++i) {
        Item item{selected[i], ed::GetNodePosition(selected[i]), ed::GetNodeSize(selected[i])};
        // エディタがまだ知らないノード（このフレームに作ったもの）は動かさない。
        if (!IsValidNodePosition(item.pos.x, item.pos.y) || item.size.x <= 0.0f) continue;
        const graph::Node* node = m_graph.FindNode(ToGraphId(selected[i].Get()));
        if (showNotes && node != nullptr && !node->note.empty()) {
            const std::string excerpt =
                NoteExcerpt(node->note, item.size.x - kNotePaddingX * 2.0f, kNodeNoteLines);
            item.note = ImGui::CalcTextSize(excerpt.c_str()).y + kNotePaddingY * 2.0f + kNoteGap;
        }
        items.push_back(item);
    }
    const bool distribute = (mode == GraphAlign::DistributeX || mode == GraphAlign::DistributeY);
    if (items.size() < (distribute ? 3u : 2u)) return;

    // 並べるときの隙間（キャンバス座標）。横はリンクが見える幅、縦はノードの間が詰まりすぎない幅。
    constexpr float kStackGapX = 48.0f;
    constexpr float kStackGapY = 24.0f;
    // 等間隔で端の間に収まらない（重なっている）ときも、最低この隙間は空ける。
    constexpr float kMinGap = 16.0f;

    float left = std::numeric_limits<float>::max(), top = left;
    float right = std::numeric_limits<float>::lowest(), bottom = right;
    for (const Item& item : items) {
        left = std::min(left, item.pos.x);
        top = std::min(top, item.pos.y);
        right = std::max(right, item.Right());
        bottom = std::max(bottom, item.Bottom());
    }

    // 縦 / 横に詰めて並べる。軸に交わる向きで重なるノードどうしを 1 列（1 行）にまとめ、
    // 列ごとに詰める。離れて並んでいる列は、それぞれの列のまま整う。
    const auto stack = [&](bool vertical) {
        std::sort(items.begin(), items.end(), [vertical](const Item& a, const Item& b) {
            return vertical ? (a.pos.x + a.size.x * 0.5f) < (b.pos.x + b.size.x * 0.5f)
                            : (a.Top() + a.Bottom()) < (b.Top() + b.Bottom());
        });
        std::vector<std::vector<Item*>> lanes;
        float laneMin = 0.0f, laneMax = 0.0f;
        for (Item& item : items) {
            const float lo = vertical ? item.pos.x : item.Top();
            const float hi = vertical ? item.Right() : item.Bottom();
            if (lanes.empty() || lo >= laneMax || hi <= laneMin) {
                lanes.emplace_back();
                laneMin = lo;
                laneMax = hi;
            } else {
                laneMin = std::min(laneMin, lo);
                laneMax = std::max(laneMax, hi);
            }
            lanes.back().push_back(&item);
        }
        for (std::vector<Item*>& lane : lanes) {
            std::sort(lane.begin(), lane.end(), [vertical](const Item* a, const Item* b) {
                return vertical ? a->Top() < b->Top() : a->pos.x < b->pos.x;
            });
            float edge = std::numeric_limits<float>::max();
            for (const Item* item : lane) edge = std::min(edge, vertical ? item->pos.x : item->pos.y);
            // 先頭のノードは動かさず（軸に交わる向きだけ揃える）、続くノードをその後ろへ詰める。
            float cursor = vertical ? lane.front()->Top() : lane.front()->pos.x;
            for (Item* item : lane) {
                if (vertical) {
                    item->pos = ImVec2(edge, cursor);
                    cursor = item->Bottom() + kStackGapY;
                } else {
                    item->pos = ImVec2(cursor, edge);
                    cursor = item->Right() + kStackGapX;
                }
            }
        }
    };
    // 端の 2 つを動かさず、間の隙間を等しくする。
    const auto spread = [&](bool vertical) {
        std::sort(items.begin(), items.end(), [vertical](const Item& a, const Item& b) {
            return vertical ? a.Top() < b.Top() : a.pos.x < b.pos.x;
        });
        float extent = 0.0f;
        for (const Item& item : items) extent += vertical ? item.Bottom() - item.Top() : item.size.x;
        const float span = vertical ? bottom - items.front().Top() : right - left;
        const float gap = std::max((span - extent) / static_cast<float>(items.size() - 1), kMinGap);
        float cursor = vertical ? items.front().Top() : left;
        for (Item& item : items) {
            if (vertical) {
                item.pos.y = cursor;
                cursor = item.Bottom() + gap;
            } else {
                item.pos.x = cursor;
                cursor = item.Right() + gap;
            }
        }
    };

    switch (mode) {
    case GraphAlign::Left: for (Item& item : items) item.pos.x = left; break;
    case GraphAlign::Right: for (Item& item : items) item.pos.x = right - item.size.x; break;
    case GraphAlign::Top: for (Item& item : items) item.pos.y = top; break;
    case GraphAlign::Bottom: for (Item& item : items) item.pos.y = bottom - item.size.y; break;
    case GraphAlign::CenterX:
        for (Item& item : items) item.pos.x = (left + right - item.size.x) * 0.5f;
        break;
    case GraphAlign::CenterY:
        for (Item& item : items) item.pos.y = (top + bottom - item.size.y) * 0.5f;
        break;
    case GraphAlign::DistributeX: spread(false); break;
    case GraphAlign::DistributeY: spread(true); break;
    case GraphAlign::StackX: stack(false); break;
    case GraphAlign::StackY: stack(true); break;
    }

    if (!m_documentDirty) m_committed = CaptureDocument();
    // 枠（グループ）は、動かした後の中身に合わせ直す。
    std::unordered_map<graph::GraphId, ImVec2> movedNodes;
    for (const Item& item : items) movedNodes[ToGraphId(item.id.Get())] = item.pos;
    RefitGraphGroups(movedNodes);
    for (const Item& item : items) ed::SetNodePosition(item.id, item.pos);
    MarkDocumentChanged(false);
}

// 編集中のグラフ（地形 / 雲）のノードを、どの接続も左から右へ向くように並べ直す
// （ノードと背景の右クリックの「グラフ全体を左から右へ並べ直す」）。計算は graph::ArrangeLeftToRight。
// 選択には依らない（何も選んでいなくても、編集中のグラフの全ノードが対象）。
//
// 位置と大きさはエディタが持つ値を使う（実際に描かれた大きさ。種類で高さが違う）。メモの吹き出しを
// 出している間は、その高さも箱に含める（縦にずらしたとき吹き出しが下のノードに重ならないように）。
// アンドゥの扱いは AlignSelectedGraphNodes と同じ（「並べ直す前」を 1 段にする）。
// グループ（枠）を描く。imgui-node-editor のグループノードを使うので、枠の見出しを掴むと中のノードも動き、
// 縁を掴むと大きさが変わる。位置と大きさはエディタが持つ値を毎フレーム読み戻す。
std::vector<graph::GraphId> Application::GraphGroupMembers(const graph::NodeGroup& group) const {
    const float title = ImGui::GetTextLineHeightWithSpacing();
    std::vector<graph::GraphId> members;
    for (const graph::Node& node : m_graph.Nodes()) {
        if (node.component != group.component || !node.positionValid) continue;
        // 中心で判定する。大きさは最後に描いたときのもの（一度も描いていなければ左上で判定）。
        ImVec2 point(node.posX, node.posY);
        if (const auto size = m_graphNodeSizes.find(node.id); size != m_graphNodeSizes.end()) {
            point.x += size->second.x * 0.5f;
            point.y += size->second.y * 0.5f;
        }
        if (point.x >= group.x && point.x <= group.x + group.width && point.y >= group.y &&
            point.y <= group.y + title + group.height) members.push_back(node.id);
    }
    return members;
}

void Application::UpdateGraphHiddenNodes() {
    m_graphHiddenNodes.clear();
    m_graphHiddenGroups.clear();
    const float title = ImGui::GetTextLineHeightWithSpacing();
    for (const graph::NodeGroup& group : m_graph.Groups()) {
        if (!group.collapsed || (m_editComponent >= 0 && group.component != m_editComponent)) continue;
        for (const graph::GraphId id : GraphGroupMembers(group)) m_graphHiddenNodes.emplace(id, group.id);
        // 畳んだ枠の中にある小さい枠も隠す。
        for (const graph::NodeGroup& other : m_graph.Groups()) {
            if (GroupNestedIn(other, group, title)) m_graphHiddenGroups.insert(other.id);
        }
    }
}

void Application::MoveCollapsedGraphGroup(graph::NodeGroup& group, const ImVec2& position) {
    const float dx = position.x - group.x, dy = position.y - group.y;
    if (dx == 0.0f && dy == 0.0f) return;
    const float title = ImGui::GetTextLineHeightWithSpacing();
    for (const graph::GraphId id : GraphGroupMembers(group)) {
        if (graph::Node* node = m_graph.FindMutableNode(id)) { node->posX += dx; node->posY += dy; }
    }
    for (graph::NodeGroup& other : m_graph.MutableGroups()) {
        if (GroupNestedIn(other, group, title)) { other.x += dx; other.y += dy; }
    }
    group.x = position.x;
    group.y = position.y;
}

void Application::ToggleGraphGroupCollapsed(int groupId) {
    for (graph::NodeGroup& group : m_graph.MutableGroups()) {
        if (group.id != groupId) continue;
        if (!m_documentDirty) m_committed = CaptureDocument();
        if (group.collapsed) {
            // 開く。隠していたノードの位置を、エディタへ流し込み直す（畳んだまま動かしたぶんを反映する）。
            for (const graph::GraphId id : GraphGroupMembers(group)) m_graphNodesToPlace.push_back(id);
        }
        group.collapsed = !group.collapsed;
        m_graphCollapsedSynced.erase(group.id);
        m_graphGroupSynced.erase(group.id);
        MarkDocumentChanged(false);
        return;
    }
}

// 畳んだグループ。外と繋がっているピンだけを、本物のピンの ID のまま並べる（線はそのままここへ繋がり、
// 出力ピンのクリックでのプレビューや、線の繋ぎ替えもそのまま効く）。
void Application::DrawCollapsedGraphGroup(graph::NodeGroup& group) {
    const ed::NodeId editorId(static_cast<uintptr_t>(kCollapsedEditorIdBase + group.id));
    const std::array<float, 2> model{group.x, group.y};
    if (const auto synced = m_graphCollapsedSynced.find(group.id);
        synced == m_graphCollapsedSynced.end() || synced->second != model) {
        ed::SetNodePosition(editorId, ImVec2(group.x, group.y));
        m_graphCollapsedSynced[group.id] = model;
    }
    // 中のノードのピンのうち、外のノードと繋がっているもの。
    struct Row { const graph::Pin* pin; std::string label; };
    std::vector<Row> inputs, outputs;
    size_t memberCount = 0;
    for (const auto& [nodeId, groupId] : m_graphHiddenNodes) memberCount += groupId == group.id ? 1 : 0;
    const auto inside = [&](const graph::Pin* pin) {
        const auto found = pin ? m_graphHiddenNodes.find(pin->nodeId) : m_graphHiddenNodes.end();
        return found != m_graphHiddenNodes.end() && found->second == group.id;
    };
    const auto add = [&](std::vector<Row>& rows, const graph::Pin* pin) {
        if (std::any_of(rows.begin(), rows.end(), [&](const Row& row) { return row.pin == pin; })) return;
        const graph::Node* owner = m_graph.FindNode(pin->nodeId);
        rows.push_back({pin, std::string(owner ? NodeDisplayName(*owner) : "?") + " · " + pin->label});
    };
    for (const graph::Link& link : m_graph.Links()) {
        const graph::Pin* start = m_graph.FindPin(link.startPin);
        const graph::Pin* end = m_graph.FindPin(link.endPin);
        if (start == nullptr || end == nullptr) continue;
        if (inside(start) && !inside(end)) add(outputs, start);
        if (inside(end) && !inside(start)) add(inputs, end);
    }
    float inputWidth = 0.0f, outputWidth = 0.0f;
    for (const Row& row : inputs) inputWidth = std::max(inputWidth, ImGui::CalcTextSize(row.label.c_str()).x);
    for (const Row& row : outputs) outputWidth = std::max(outputWidth, ImGui::CalcTextSize(row.label.c_str()).x);
    char title[192];
    std::snprintf(title, sizeof(title), ui::Tr("%s（%zu ノード）", "%s (%zu nodes)"),
                  group.name.empty() ? ui::Tr("グループ", "Group") : group.name.c_str(), memberCount);
    const float width = std::max({180.0f, inputWidth + outputWidth + 72.0f, ImGui::CalcTextSize(title).x + 8.0f});

    ed::PushStyleColor(ed::StyleColor_NodeBg, ImVec4(0.20f, 0.26f, 0.32f, 0.96f));
    ed::PushStyleColor(ed::StyleColor_NodeBorder, ImVec4(0.70f, 0.82f, 0.94f, 0.85f));
    ed::BeginNode(editorId);
    ImGui::PushID(kCollapsedEditorIdBase + group.id);
    ImGui::TextUnformatted(title);
    ImGui::Dummy(ImVec2(width, 4.0f));
    const float rowStartX = ImGui::GetCursorPosX();
    const float rowY = ImGui::GetCursorPosY();
    const ImVec4 labelColor(0.72f, 0.75f, 0.74f, 1.0f);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const auto circle = [&](const graph::Pin& pin) {
        ImGui::Dummy(ImVec2(14.0f, 20.0f));
        const ImVec2 min = ImGui::GetItemRectMin(), max = ImGui::GetItemRectMax();
        const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
        ed::PinPivotRect(center, center);
        const ImU32 color = ColorToU32(PinTypeColor(pin.valueType));
        // 見ている出力は塗りつぶす（普通のノードと同じ）。
        if (pin.id == m_previewGraphPin) drawList->AddCircleFilled(center, 5.1f, color, 16);
        else drawList->AddCircle(center, 4.3f, color, 16, 1.6f);
        return std::pair<ImVec2, ImVec2>(min, max);
    };
    for (size_t i = 0; i < inputs.size(); ++i) {
        ImGui::SetCursorPos(ImVec2(rowStartX, rowY + static_cast<float>(i) * 24.0f));
        ed::BeginPin(ed::PinId(inputs[i].pin->id), ed::PinKind::Input);
        const auto rect = circle(*inputs[i].pin);
        ImGui::SameLine();
        ImGui::SetCursorPosY(rowY + static_cast<float>(i) * 24.0f + 2.0f);
        ImGui::TextColored(labelColor, "%s", inputs[i].label.c_str());
        ed::PinRect(rect.first, ImVec2(ImGui::GetItemRectMax().x, rect.second.y));
        ed::EndPin();
    }
    for (size_t i = 0; i < outputs.size(); ++i) {
        const float labelWidth = ImGui::CalcTextSize(outputs[i].label.c_str()).x;
        ImGui::SetCursorPos(ImVec2(rowStartX + width - labelWidth - 22.0f, rowY + static_cast<float>(i) * 24.0f + 2.0f));
        ed::BeginPin(ed::PinId(outputs[i].pin->id), ed::PinKind::Output);
        ImGui::TextColored(labelColor, "%s", outputs[i].label.c_str());
        const ImVec2 labelMin = ImGui::GetItemRectMin();
        ImGui::SameLine();
        ImGui::SetCursorPosY(rowY + static_cast<float>(i) * 24.0f);
        const auto rect = circle(*outputs[i].pin);
        ed::PinRect(ImVec2(labelMin.x, rect.first.y), rect.second);
        ed::EndPin();
    }
    const size_t rows = std::max(inputs.size(), outputs.size());
    ImGui::SetCursorPos(ImVec2(rowStartX, rowY + static_cast<float>(rows) * 24.0f));
    ImGui::Dummy(ImVec2(width, 4.0f));
    ImGui::PopID();
    ed::EndNode();
    ed::PopStyleColor(2);
    // ドラッグで動かしたら、中のノードも同じだけ動かす。
    const ImVec2 position = ed::GetNodePosition(editorId);
    if (IsValidNodePosition(position.x, position.y) && (position.x != group.x || position.y != group.y)) {
        MoveCollapsedGraphGroup(group, position);
        m_graphCollapsedSynced[group.id] = {group.x, group.y};
        m_graphGroupMoved = true;
    }
}

void Application::DrawGraphGroups() {
    UpdateGraphHiddenNodes();
    std::vector<int> alive;
    for (graph::NodeGroup& group : m_graph.MutableGroups()) {
        if (m_editComponent >= 0 && group.component != m_editComponent) continue;
        if (m_graphHiddenGroups.contains(group.id)) continue;
        if (group.collapsed) {
            DrawCollapsedGraphGroup(group);
            continue;
        }
        alive.push_back(group.id);
        const ed::NodeId editorId(static_cast<uintptr_t>(kGroupEditorIdBase + group.id));
        const std::array<float, 4> model{group.x, group.y, group.width, group.height};
        const auto synced = m_graphGroupSynced.find(group.id);
        // 初めて描く枠と、アンドゥなどでモデルの値が変わった枠は、エディタへ流し込む。
        if (synced == m_graphGroupSynced.end() || synced->second != model) {
            ed::SetNodePosition(editorId, ImVec2(group.x, group.y));
            ed::SetGroupSize(editorId, ImVec2(group.width, group.height));
            m_graphGroupSynced[group.id] = model;
        }
        // 最初は 0.16 / 0.55 だったが、暗くて見分けにくいので明るくした（ユーザー指定）。
        ed::PushStyleColor(ed::StyleColor_NodeBg, ImVec4(0.58f, 0.70f, 0.82f, 0.26f));
        ed::PushStyleColor(ed::StyleColor_NodeBorder, ImVec4(0.70f, 0.82f, 0.94f, 0.85f));
        ed::BeginNode(editorId);
        ImGui::PushID(kGroupEditorIdBase + group.id);
        ImGui::TextUnformatted(group.name.empty() ? ui::Tr("グループ", "Group") : group.name.c_str());
        ed::Group(ImVec2(group.width, group.height));
        const ImVec2 inner = ImGui::GetItemRectSize();
        ImGui::PopID();
        ed::EndNode();
        ed::PopStyleColor(2);
        // エディタの値を読み戻す（ドラッグと縁の伸縮）。知らないノードの位置は FLT_MAX で返るので捨てる。
        const ImVec2 position = ed::GetNodePosition(editorId);
        if (!IsValidNodePosition(position.x, position.y) || inner.x <= 0.0f || inner.y <= 0.0f) continue;
        const std::array<float, 4> current{position.x, position.y, inner.x, inner.y};
        if (current != m_graphGroupSynced[group.id]) {
            group.x = current[0]; group.y = current[1]; group.width = current[2]; group.height = current[3];
            m_graphGroupSynced[group.id] = current;
            m_graphGroupMoved = true;
        }
    }
    std::erase_if(m_graphGroupSynced, [&](const auto& entry) {
        return std::find(alive.begin(), alive.end(), entry.first) == alive.end();
    });
    // 動かし終えたら未保存の判定へ映す（ドラッグ中の毎フレームは見ない）。
    // ノードのドラッグと同じく段は積まない（m_committed を控え直していないので、積むと動かす前の枠が段になる）。
    if (m_graphGroupMoved && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        m_graphGroupMoved = false;
        RefreshSceneDirty();
    }
}

void Application::RefitGraphGroups(const std::unordered_map<graph::GraphId, ImVec2>& moved) {
    const float title = ImGui::GetTextLineHeightWithSpacing();
    for (graph::NodeGroup& group : m_graph.MutableGroups()) {
        if (m_editComponent >= 0 && group.component != m_editComponent) continue;
        if (group.collapsed || m_graphHiddenGroups.contains(group.id)) continue;
        bool any = false, changed = false;
        ImVec2 lo(FLT_MAX, FLT_MAX), hi(-FLT_MAX, -FLT_MAX);
        for (const graph::Node& node : m_graph.Nodes()) {
            if (m_editComponent >= 0 && node.component != m_editComponent) continue;
            if (m_graphHiddenNodes.contains(node.id)) continue;
            const ImVec2 position = ed::GetNodePosition(ed::NodeId(node.id));
            const ImVec2 size = ed::GetNodeSize(ed::NodeId(node.id));
            if (!IsValidNodePosition(position.x, position.y) || size.x <= 0.0f) continue;
            // 中身は「いま枠の中に中心があるノード」。
            const ImVec2 center(position.x + size.x * 0.5f, position.y + size.y * 0.5f);
            if (center.x < group.x || center.x > group.x + group.width || center.y < group.y ||
                center.y > group.y + title + group.height) continue;
            const auto found = moved.find(node.id);
            const ImVec2 target = found != moved.end() ? found->second : position;
            changed |= target.x != position.x || target.y != position.y;
            lo = ImVec2(std::min(lo.x, target.x), std::min(lo.y, target.y));
            hi = ImVec2(std::max(hi.x, target.x + size.x), std::max(hi.y, target.y + size.y));
            any = true;
        }
        if (!any || !changed) continue;
        // CreateGraphGroup と同じ余白。エディタへは DrawGraphGroups が流し込む。
        FitGroupToBounds(group, lo, hi, title);
    }
}

// 選んだノードを囲む枠を作る。何も選んでいなければ、at（キャンバス座標）に空の枠を置く。
void Application::CreateGraphGroup(const ImVec2& at) {
    const float title = ImGui::GetTextLineHeightWithSpacing();
    bool any = false;
    ImVec2 lo(FLT_MAX, FLT_MAX), hi(-FLT_MAX, -FLT_MAX);
    for (const graph::GraphId id : m_selectedGraphNodes) {
        const graph::Node* node = m_graph.FindNode(id);
        if (node == nullptr || (m_editComponent >= 0 && node->component != m_editComponent)) continue;
        const ImVec2 position = ed::GetNodePosition(ed::NodeId(id));
        const ImVec2 size = ed::GetNodeSize(ed::NodeId(id));
        if (!IsValidNodePosition(position.x, position.y) || size.x <= 0.0f) continue;
        lo = ImVec2(std::min(lo.x, position.x), std::min(lo.y, position.y));
        hi = ImVec2(std::max(hi.x, position.x + size.x), std::max(hi.y, position.y + size.y));
        any = true;
    }
    graph::NodeGroup group;
    group.component = m_editComponent == 1 ? 1 : 0;
    if (any) {
        FitGroupToBounds(group, lo, hi, title);
    } else {
        group.x = at.x - group.width * 0.5f;
        group.y = at.y - group.height * 0.5f;
    }
    if (!m_documentDirty) m_committed = CaptureDocument();
    m_selectedGraphGroup = m_graph.AddGroup(std::move(group));
    MarkDocumentChanged(false);
    m_toasts.Push(ui::Tr("グループを作りました", "Group created"),
                  any ? ui::Tr("プロパティで名前を付けられます。枠の見出しを掴むと中のノードごと動きます",
                               "Name it in the properties. Drag the frame's title to move it with its nodes")
                      : ui::Tr("空の枠を置きました。ノードを中へ入れるか、縁を掴んで大きさを変えます",
                               "Placed an empty frame. Move nodes into it, or drag its edges to resize"));
}

size_t Application::ResolveGraphOverlapsWithGroups() {
    constexpr float kNodeMargin = 32.0f;   // ノードどうしの隙間
    constexpr float kGroupMargin = 56.0f;  // 枠どうし、枠と外のノードの隙間（引いたときの名前のぶん広め）
    const float title = ImGui::GetTextLineHeightWithSpacing();
    const bool showNotes = m_settings.Display().showNodeNotes;
    struct Item { graph::GraphId id; ImVec2 position, size; float note; int group; };
    std::vector<Item> items;
    for (const graph::Node& node : m_graph.Nodes()) {
        if (m_editComponent >= 0 && node.component != m_editComponent) continue;
        if (m_graphHiddenNodes.contains(node.id)) continue;
        const ImVec2 position = ed::GetNodePosition(ed::NodeId(node.id));
        const ImVec2 size = ed::GetNodeSize(ed::NodeId(node.id));
        if (!IsValidNodePosition(position.x, position.y) || size.x <= 0.0f) continue;
        float note = 0.0f;
        if (showNotes && !node.note.empty()) {
            const std::string excerpt = NoteExcerpt(node.note, size.x - kNotePaddingX * 2.0f, kNodeNoteLines);
            note = ImGui::CalcTextSize(excerpt.c_str()).y + kNotePaddingY * 2.0f + kNoteGap;
        }
        items.push_back({node.id, position, size, note, -1});
    }
    // 一番外側の開いた枠（ほかの大きい枠の中に入っていないもの）。中の枠は、外の枠の中身として一緒に動く。
    std::vector<graph::NodeGroup*> tops;
    const auto inside = [&](const graph::NodeGroup& outer, float x, float y) {
        return x >= outer.x && x <= outer.x + outer.width && y >= outer.y && y <= outer.y + title + outer.height;
    };
    for (graph::NodeGroup& group : m_graph.MutableGroups()) {
        if (m_editComponent >= 0 && group.component != m_editComponent) continue;
        if (group.collapsed || m_graphHiddenGroups.contains(group.id)) continue;
        bool nested = false;
        for (const graph::NodeGroup& other : m_graph.Groups()) {
            if (other.id == group.id || other.component != group.component || other.collapsed) continue;
            nested |= inside(other, group.x, group.y) && other.width * other.height > group.width * group.height;
        }
        if (!nested) tops.push_back(&group);
    }
    for (Item& item : items) {
        const ImVec2 center(item.position.x + item.size.x * 0.5f, item.position.y + item.size.y * 0.5f);
        for (size_t g = 0; g < tops.size() && item.group < 0; ++g)
            if (inside(*tops[g], center.x, center.y)) item.group = static_cast<int>(g);
    }
    std::unordered_map<graph::GraphId, ImVec2> target;
    for (const Item& item : items) target[item.id] = item.position;

    // 1) 枠の中のノードの重なりを解く。枠の新しい大きさは、解いた後の中身から決める。
    struct Rect { float x, y, width, height; bool any; };
    std::vector<Rect> rects(tops.size());
    for (size_t g = 0; g < tops.size(); ++g) {
        std::vector<size_t> members;
        std::vector<graph::LayoutBox> boxes;
        for (size_t i = 0; i < items.size(); ++i) {
            if (items[i].group != static_cast<int>(g)) continue;
            members.push_back(i);
            boxes.push_back({items[i].position.x, items[i].position.y, items[i].size.x, items[i].size.y + items[i].note});
        }
        graph::ResolveOverlaps(boxes, kNodeMargin);
        ImVec2 lo(FLT_MAX, FLT_MAX), hi(-FLT_MAX, -FLT_MAX);
        for (size_t k = 0; k < members.size(); ++k) {
            const Item& item = items[members[k]];
            target[item.id] = ImVec2(boxes[k].x, boxes[k].y);
            lo = ImVec2(std::min(lo.x, boxes[k].x), std::min(lo.y, boxes[k].y));
            hi = ImVec2(std::max(hi.x, boxes[k].x + item.size.x), std::max(hi.y, boxes[k].y + item.size.y));
        }
        const graph::NodeGroup& group = *tops[g];
        // RefitGraphGroups と同じ余白。中身の無い枠は今の大きさのまま。
        rects[g] = members.empty()
            ? Rect{group.x, group.y, group.width, group.height + title, false}
            : Rect{lo.x - kGroupPadding, lo.y - kGroupPadding - title,
                   std::max(hi.x - lo.x + kGroupPadding * 2.0f, kGroupMinSize),
                   std::max(hi.y - lo.y + kGroupPadding * 3.0f, kGroupMinSize) + title, true};
    }

    // 2) 枠・畳んだグループ・枠の外のノードを箱として、重なりを解く。
    enum class Kind { Group, Collapsed, Node };
    struct Top { Kind kind; size_t index; };
    std::vector<Top> order;
    std::vector<graph::LayoutBox> boxes;
    for (size_t g = 0; g < tops.size(); ++g) {
        order.push_back({Kind::Group, g});
        boxes.push_back({rects[g].x, rects[g].y, rects[g].width, rects[g].height});
    }
    std::vector<graph::NodeGroup*> collapsed;
    for (graph::NodeGroup& group : m_graph.MutableGroups()) {
        if (!group.collapsed || (m_editComponent >= 0 && group.component != m_editComponent)) continue;
        if (m_graphHiddenGroups.contains(group.id)) continue;
        const ed::NodeId editorId(static_cast<uintptr_t>(kCollapsedEditorIdBase + group.id));
        const ImVec2 position = ed::GetNodePosition(editorId);
        const ImVec2 size = ed::GetNodeSize(editorId);
        if (!IsValidNodePosition(position.x, position.y) || size.x <= 0.0f) continue;
        order.push_back({Kind::Collapsed, collapsed.size()});
        collapsed.push_back(&group);
        boxes.push_back({position.x, position.y, size.x, size.y});
    }
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].group >= 0) continue;
        order.push_back({Kind::Node, i});
        boxes.push_back({items[i].position.x, items[i].position.y, items[i].size.x, items[i].size.y + items[i].note});
    }
    const std::vector<graph::LayoutBox> before = boxes;
    graph::ResolveOverlaps(boxes, kGroupMargin);

    size_t moved = 0;
    std::vector<std::pair<graph::NodeGroup*, ImVec2>> collapsedMoves;
    std::vector<std::pair<graph::NodeGroup*, float>> emptyMoves;
    for (size_t b = 0; b < boxes.size(); ++b) {
        const float dy = boxes[b].y - before[b].y;
        if (order[b].kind == Kind::Group) {
            const size_t g = order[b].index;
            for (const Item& item : items)
                if (item.group == static_cast<int>(g)) target[item.id].y += dy;
            if (!rects[g].any && dy != 0.0f) emptyMoves.emplace_back(tops[g], dy);
        } else if (order[b].kind == Kind::Collapsed) {
            if (dy != 0.0f) collapsedMoves.emplace_back(collapsed[order[b].index], ImVec2(boxes[b].x, boxes[b].y));
        } else {
            target[items[order[b].index].id].y += dy;
        }
    }
    for (const Item& item : items) moved += (target[item.id].x != item.position.x || target[item.id].y != item.position.y) ? 1 : 0;
    moved += collapsedMoves.size() + emptyMoves.size();
    if (moved == 0) return 0;

    if (!m_documentDirty) m_committed = CaptureDocument();
    // 枠は動かした後の中身へ合わせ直す（中の枠も）。エディタの位置を読むので、ノードを動かす前に呼ぶ。
    RefitGraphGroups(target);
    for (const auto& [group, dy] : emptyMoves) group->y += dy;
    for (const auto& [group, position] : collapsedMoves) MoveCollapsedGraphGroup(*group, position);
    for (const Item& item : items) {
        const ImVec2 to = target[item.id];
        if (to.x != item.position.x || to.y != item.position.y) ed::SetNodePosition(ed::NodeId(item.id), to);
    }
    MarkDocumentChanged(false);
    return moved;
}

void Application::ArrangeGraphLeftToRight(bool overlapsOnly) {
    // 開いた枠があるとき（で、選んだノードだけを対象にしていないとき）は、枠ごと重なりを解く。
    if (overlapsOnly && m_selectedGraphNodes.size() < 2 &&
        std::any_of(m_graph.Groups().begin(), m_graph.Groups().end(), [&](const graph::NodeGroup& group) {
            return !group.collapsed && (m_editComponent < 0 || group.component == m_editComponent);
        })) {
        const size_t moved = ResolveGraphOverlapsWithGroups();
        if (moved == 0) {
            m_toasts.Push(ui::Tr("重なっているノードやグループはありません", "No overlapping nodes or groups"),
                          ui::Tr("編集中のグラフ全体を調べました", "Checked the whole graph being edited"));
        } else {
            char detail[96];
            std::snprintf(detail, sizeof(detail),
                          ui::Tr("%zu 個のノードとグループを動かしました（Ctrl+Z で戻せます）",
                                 "Moved %zu nodes and groups (Ctrl+Z to undo)"), moved);
            m_toasts.Push(ui::Tr("ノードとグループの重なりを解消しました", "Resolved node and group overlaps"), detail);
        }
        return;
    }
    // 直した接続の間に空ける幅、これより狭い接続も直す幅、縦にずらすときにほかのノードとの間に
    // 空ける幅（キャンバス座標）。最初は 40 / 0 / 16 だったが、詰まって見えるので広げた（ユーザー指定）。
    constexpr float kArrangeGap = 80.0f;
    constexpr float kArrangeMinGap = 40.0f;
    constexpr float kArrangeMargin = 32.0f;
    const bool showNotes = m_settings.Display().showNodeNotes;
    std::vector<graph::GraphId> ids;
    std::vector<float> notes;
    std::vector<graph::LayoutBox> boxes;
    std::unordered_map<graph::GraphId, size_t> indexOf;
    // 畳んだグループは 1 個の箱として扱う（ID は負のグループ ID）。中のノードへの接続は、その箱への接続になる。
    for (const graph::NodeGroup& group : m_graph.Groups()) {
        if (!group.collapsed || (m_editComponent >= 0 && group.component != m_editComponent)) continue;
        if (m_graphHiddenGroups.contains(group.id)) continue;
        const ed::NodeId editorId(static_cast<uintptr_t>(kCollapsedEditorIdBase + group.id));
        const ImVec2 position = ed::GetNodePosition(editorId);
        const ImVec2 size = ed::GetNodeSize(editorId);
        if (!IsValidNodePosition(position.x, position.y) || size.x <= 0.0f) continue;
        for (const auto& [nodeId, groupId] : m_graphHiddenNodes)
            if (groupId == group.id) indexOf[nodeId] = boxes.size();
        ids.push_back(-group.id);
        notes.push_back(0.0f);
        boxes.push_back({position.x, position.y, size.x, size.y});
    }
    for (const graph::Node& node : m_graph.Nodes()) {
        if (m_editComponent >= 0 && node.component != m_editComponent) continue;
        if (m_graphHiddenNodes.contains(node.id)) continue;
        const ImVec2 position = ed::GetNodePosition(ed::NodeId(node.id));
        const ImVec2 size = ed::GetNodeSize(ed::NodeId(node.id));
        // エディタがまだ知らないノード（このフレームに作ったもの）は対象にしない。
        if (!IsValidNodePosition(position.x, position.y) || size.x <= 0.0f) continue;
        float note = 0.0f;
        if (showNotes && !node.note.empty()) {
            const std::string excerpt = NoteExcerpt(node.note, size.x - kNotePaddingX * 2.0f, kNodeNoteLines);
            note = ImGui::CalcTextSize(excerpt.c_str()).y + kNotePaddingY * 2.0f + kNoteGap;
        }
        indexOf[node.id] = boxes.size();
        ids.push_back(node.id);
        notes.push_back(note);
        boxes.push_back({position.x, position.y, size.x, size.y + note});
    }
    std::vector<graph::LayoutEdge> edges;
    for (const graph::Link& link : m_graph.Links()) {
        const graph::Pin* start = m_graph.FindPin(link.startPin);
        const graph::Pin* end = m_graph.FindPin(link.endPin);
        if (start == nullptr || end == nullptr) continue;
        const auto from = indexOf.find(start->nodeId);
        const auto to = indexOf.find(end->nodeId);
        if (from == indexOf.end() || to == indexOf.end()) continue;
        edges.push_back({from->second, to->second});
    }
    const std::vector<graph::LayoutBox> before = boxes;
    size_t moved = 0;
    if (overlapsOnly) {
        // 2 個以上を選んでいれば、その中だけを動かす（ほかのノードは固定して避ける）。
        std::vector<bool> movable;
        if (m_selectedGraphNodes.size() >= 2) {
            movable.assign(boxes.size(), false);
            for (const graph::GraphId id : m_selectedGraphNodes) {
                if (const auto found = indexOf.find(id); found != indexOf.end()) movable[found->second] = true;
            }
        }
        moved = graph::ResolveOverlaps(boxes, kArrangeMargin, movable);
        if (moved == 0) {
            m_toasts.Push(ui::Tr("重なっているノードはありません", "No overlapping nodes"),
                          movable.empty() ? ui::Tr("編集中のグラフ全体を調べました", "Checked the whole graph being edited")
                                          : ui::Tr("選択したノードを調べました", "Checked the selected nodes"));
            return;
        }
    } else {
        moved = graph::ArrangeLeftToRight(boxes, edges, kArrangeGap, kArrangeMinGap, kArrangeMargin);
        if (moved == 0) {
            m_toasts.Push(ui::Tr("並べ直す所はありません", "Nothing to rearrange"),
                          ui::Tr("どの接続も左から右へ向いています", "Every connection already runs left to right"));
            return;
        }
    }
    if (!m_documentDirty) m_committed = CaptureDocument();
    // 枠（グループ）は、動かした後の中身に合わせ直す。
    std::unordered_map<graph::GraphId, ImVec2> movedNodes;
    for (size_t i = 0; i < boxes.size(); ++i) movedNodes[ids[i]] = ImVec2(boxes[i].x, boxes[i].y);
    RefitGraphGroups(movedNodes);
    for (size_t i = 0; i < boxes.size(); ++i) {
        if (boxes[i].x == before[i].x && boxes[i].y == before[i].y) continue;
        if (ids[i] < 0) {
            // 畳んだグループ。中のノードごと動かす（エディタへは DrawCollapsedGraphGroup が流し込む）。
            for (graph::NodeGroup& group : m_graph.MutableGroups())
                if (group.id == -ids[i]) MoveCollapsedGraphGroup(group, ImVec2(boxes[i].x, boxes[i].y));
            continue;
        }
        ed::SetNodePosition(ed::NodeId(ids[i]), ImVec2(boxes[i].x, boxes[i].y));
    }
    MarkDocumentChanged(false);
    char detail[96];
    std::snprintf(detail, sizeof(detail),
                  ui::Tr("%zu 個のノードを動かしました（Ctrl+Z で戻せます）", "Moved %zu nodes (Ctrl+Z to undo)"), moved);
    m_toasts.Push(overlapsOnly ? ui::Tr("ノードの重なりを解消しました", "Resolved node overlaps")
                               : ui::Tr("左から右へ並べ直しました", "Rearranged left to right"),
                  detail);
}

// ノードのメモの先頭を、ノードの下端のすぐ下に吹き出しとして出す（グラフパネルの「メモを表示」）。
// 最初は上に出していたが、ユーザー指定で下へ移した（上は、引いたときの名前の表示に使う）。
// **ノードの外に描く。** 中に描くとメモの有無や表示の切り替えでノードの高さが変わり、配置が崩れる。
// ed::Begin と ed::End の間で呼ぶ（キャンバス座標で描き、マウスもキャンバス座標で判定する）。
void Application::DrawGraphNodeNotes() {
    if (!m_settings.Display().showNodeNotes) return;
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    const ImVec2 padding(kNotePaddingX, kNotePaddingY);
    const ImU32 background = ImGui::GetColorU32(ImGuiCol_PopupBg, 0.92f);
    const ImU32 border = ImGui::GetColorU32(ImGuiCol_Border);
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    for (const graph::Node& node : m_graph.Nodes()) {
        if (node.note.empty() || (m_editComponent >= 0 && node.component != m_editComponent)) continue;
        if (m_graphHiddenNodes.contains(node.id)) continue;
        const ImVec2 position = ed::GetNodePosition(ed::NodeId(node.id));
        const ImVec2 size = ed::GetNodeSize(ed::NodeId(node.id));
        // エディタがまだ知らないノード（このフレームに作ったもの）は飛ばす。
        if (!IsValidNodePosition(position.x, position.y) || size.x <= 0.0f) continue;
        const std::string excerpt = NoteExcerpt(node.note, size.x - padding.x * 2.0f, kNodeNoteLines);
        const ImVec2 textSize = ImGui::CalcTextSize(excerpt.c_str());
        const ImVec2 boxMin(position.x, position.y + size.y + kNoteGap);
        const ImVec2 boxMax(position.x + size.x, boxMin.y + textSize.y + padding.y * 2.0f);
        drawList->AddRectFilled(boxMin, boxMax, background, 4.0f);
        drawList->AddRect(boxMin, boxMax, border, 4.0f);
        drawList->AddText(ImVec2(boxMin.x + padding.x, boxMin.y + padding.y), text, excerpt.c_str());
        if (excerpt != node.note && ImGui::IsMouseHoveringRect(boxMin, boxMax)) m_graphNoteHover = node.id;
    }
}

// グラフを引いて見たとき、ノードの名前をノードの上に大きく出す（画面上で文字の大きさを保つ）。
// 引くとノードの中の名前は潰れて読めなくなるので、どこに何があるかを名前で追えるようにする。
// メモの吹き出しはノードの下に出るので、上は名前だけになる。ed::Begin と ed::End の間で呼ぶ。
void Application::DrawGraphNodeTitles() {
    // 画面上の 1 キャンバス単位の大きさ（1 が等倍）。これより引いたら出し始め、少し引く間に濃くする。
    constexpr float kTitleShowScale = 0.75f;
    constexpr float kTitleFadeRange = 0.15f;
    const float scale = std::abs(ed::CanvasToScreen(ImVec2(1.0f, 0.0f)).x - ed::CanvasToScreen(ImVec2(0.0f, 0.0f)).x);
    if (scale <= 0.0f || scale >= kTitleShowScale) return;
    const float alpha = std::clamp((kTitleShowScale - scale) / kTitleFadeRange, 0.0f, 1.0f);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    ImFont* font = ImGui::GetFont();
    // キャンバス座標で描くので、画面上で等倍の文字になる大きさへ戻す。余白と角の丸みも同じ。
    const float fontSize = ImGui::GetFontSize() / scale;
    const ImVec2 padding(kNotePaddingX / scale, kNotePaddingY / scale);
    const ImU32 background = ImGui::GetColorU32(ImGuiCol_PopupBg, 0.85f * alpha);
    const ImU32 text = ImGui::GetColorU32(ImGuiCol_Text, alpha);
    const ImU32 textDisabled = ImGui::GetColorU32(ImGuiCol_TextDisabled, alpha);
    // 引くほど名前どうしが重なるので、先に置いた名前と重なるものは出さない。選んでいるノード、
    // 本流のレイヤーのノード（Surface・加工・水など）、そのほか（マスクなど）の順に場所を取る。
    struct Box { ImVec2 min, max; };
    std::vector<Box> placed;
    const auto draw = [&](const graph::Node& node) {
        const ImVec2 position = ed::GetNodePosition(ed::NodeId(node.id));
        const ImVec2 size = ed::GetNodeSize(ed::NodeId(node.id));
        if (!IsValidNodePosition(position.x, position.y) || size.x <= 0.0f) return;
        const float top = position.y - kNoteGap;
        const char* name = NodeDisplayName(node);
        const ImVec2 textSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, name);
        const float centerX = position.x + size.x * 0.5f;
        const Box box{ImVec2(centerX - textSize.x * 0.5f - padding.x, top - textSize.y - padding.y * 2.0f),
                      ImVec2(centerX + textSize.x * 0.5f + padding.x, top)};
        for (const Box& other : placed) {
            if (box.min.x < other.max.x && box.max.x > other.min.x && box.min.y < other.max.y && box.max.y > other.min.y) return;
        }
        placed.push_back(box);
        drawList->AddRectFilled(box.min, box.max, background, 4.0f / scale);
        drawList->AddText(font, fontSize, ImVec2(box.min.x + padding.x, box.min.y + padding.y),
                          graph::IsBypassed(node) ? textDisabled : text, name);
    };
    // グループ（枠）の名前を先に置く（ノードの名前より優先）。ノードの名前より一回り大きい文字で、
    // 開いた枠は左上の角の上、畳んだものはノードの中央の上に出す。
    {
        const float groupFontSize = fontSize * 1.25f;
        const ImU32 groupBackground = ImGui::GetColorU32(ImVec4(0.20f, 0.26f, 0.32f, 0.92f * alpha));
        const ImU32 groupBorder = ImGui::GetColorU32(ImVec4(0.70f, 0.82f, 0.94f, 0.85f * alpha));
        for (const graph::NodeGroup& group : m_graph.Groups()) {
            if (m_editComponent >= 0 && group.component != m_editComponent) continue;
            if (m_graphHiddenGroups.contains(group.id)) continue;
            const ed::NodeId editorId(static_cast<uintptr_t>((group.collapsed ? kCollapsedEditorIdBase : kGroupEditorIdBase) + group.id));
            const ImVec2 position = ed::GetNodePosition(editorId);
            const ImVec2 size = ed::GetNodeSize(editorId);
            if (!IsValidNodePosition(position.x, position.y) || size.x <= 0.0f) continue;
            const char* name = group.name.empty() ? ui::Tr("グループ", "Group") : group.name.c_str();
            const ImVec2 textSize = font->CalcTextSizeA(groupFontSize, FLT_MAX, 0.0f, name);
            const float top = position.y - kNoteGap;
            const float left = group.collapsed ? position.x + size.x * 0.5f - textSize.x * 0.5f - padding.x : position.x;
            const Box box{ImVec2(left, top - textSize.y - padding.y * 2.0f),
                          ImVec2(left + textSize.x + padding.x * 2.0f, top)};
            bool blocked = false;
            for (const Box& other : placed)
                blocked |= box.min.x < other.max.x && box.max.x > other.min.x && box.min.y < other.max.y && box.max.y > other.min.y;
            if (blocked) continue;
            placed.push_back(box);
            drawList->AddRectFilled(box.min, box.max, groupBackground, 4.0f / scale);
            drawList->AddRect(box.min, box.max, groupBorder, 4.0f / scale, 0, 1.0f / scale);
            drawList->AddText(font, groupFontSize, ImVec2(box.min.x + padding.x, box.min.y + padding.y), text, name);
        }
    }
    for (int pass = 0; pass < 3; ++pass) {
        for (const graph::Node& node : m_graph.Nodes()) {
            if (m_editComponent >= 0 && node.component != m_editComponent) continue;
            if (m_graphHiddenNodes.contains(node.id)) continue;
            const bool selected = ed::IsNodeSelected(ed::NodeId(node.id));
            const bool layer = std::holds_alternative<graph::LayerNodeSettings>(node.settings);
            if ((selected ? 0 : layer ? 1 : 2) == pass) draw(node);
        }
    }
}

void Application::DrawGraphEditor() {
    if (m_nodeEditor == nullptr) {
        ed::Config config{};
        // 位置は Node が持ち、プロジェクトに保存する。エディタ側の設定ファイルは使わない。
        config.SettingsFile = nullptr;
        config.NavigateButtonIndex = 2;
        // 表示位置とズームだけ、タブ（地形 / 雲）ごとにメモリへ覚える。ノードの位置と選択は
        // アプリが持つので、エディタの設定からは "view" だけを残す。
        config.UserPointer = this;
        config.SaveSettings = [](const char* data, size_t size, ed::SaveReasonFlags, void* user) {
            auto* self = static_cast<Application*>(user);
            if (self->m_editComponent < 0 || self->m_editComponent > 1) return true;
            const nlohmann::json parsed = nlohmann::json::parse(data, data + size, nullptr, false);
            if (!parsed.is_object() || !parsed.contains("view")) return true;
            nlohmann::json state;
            state["view"] = parsed["view"];
            self->m_graphViewStates[self->m_editComponent] = state.dump();
            return true;
        };
        config.LoadSettings = [](char* data, void* user) -> size_t {
            const auto* self = static_cast<const Application*>(user);
            if (self->m_editComponent < 0 || self->m_editComponent > 1) return 0;
            const std::string& state = self->m_graphViewStates[self->m_editComponent];
            if (data != nullptr) std::memcpy(data, state.data(), state.size());
            return state.size();
        };
        m_nodeEditor = ed::CreateEditor(&config);
        // 覚えた表示位置があればそれを出す。無ければ全体を画面へ収める。
        const bool remembered = m_editComponent >= 0 && m_editComponent <= 1 &&
                                !m_graphViewStates[m_editComponent].empty();
        RequestGraphNodePlacement(false);
        m_graphNavigateCountdown = remembered ? 0 : 3;
    }

    const ImVec2 canvasMin = ImGui::GetCursorScreenPos();
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 canvasMax(canvasMin.x + avail.x, canvasMin.y + avail.y);
    // ホバー判定は ed::Begin より前に取る。フレーム内では io.MousePos が
    // キャンバス座標に差し替えられていて、スクリーン座標の矩形と比べられない。
    const bool canvasHovered = ImGui::IsMouseHoveringRect(canvasMin, canvasMax);

    ed::SetCurrentEditor(m_nodeEditor);
    ed::PushStyleColor(ed::StyleColor_Bg, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ed::PushStyleColor(ed::StyleColor_Grid, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ed::Begin("terrainGraphEditor", avail);
    DrawGraphDots(canvasMin, canvasMax);


    // 積まれた位置要求をエディタへ流し込む。まだ位置を持たないノード
    // （と、壊れた座標を持つノード）には現在のビューの中央を与える。
    if (!m_graphNodesToPlace.empty()) {
        for (const graph::GraphId nodeId : m_graphNodesToPlace) {
            graph::Node* node = m_graph.FindMutableNode(nodeId);
            if (node == nullptr || (m_editComponent >= 0 && node->component != m_editComponent)) {
                continue;
            }
            if (!node->positionValid || !IsValidNodePosition(node->posX, node->posY)) {
                const ImVec2 center = ed::ScreenToCanvas(
                    ImVec2((canvasMin.x + canvasMax.x) * 0.5f, (canvasMin.y + canvasMax.y) * 0.5f));
                node->posX = center.x;
                node->posY = center.y;
                node->positionValid = true;
            }
            ed::SetNodePosition(ed::NodeId(node->id), ImVec2(node->posX, node->posY));
            // 追加やアンドゥで選ばれたノードは、エディタ側の選択も合わせる。
            // 合わせないと、次のフレームの選択同期（未選択 → 0）に消されてしまう。
            if (nodeId == m_selectedGraphNode) {
                ed::SelectNode(ed::NodeId(nodeId));
            }
        }
        m_graphNodesToPlace.clear();
    }

    DrawGraphGroups();
    for (const graph::Node& node : m_graph.Nodes()) {
        if (m_editComponent >= 0 && node.component != m_editComponent) continue;
        if (m_graphHiddenNodes.contains(node.id)) continue;  // 畳んだグループの中
        DrawGraphNode(node);
    }
    DrawGraphNodeNotes();
    DrawGraphNodeTitles();

    // A でグラフ全体を画面に収める（ビューポートの A と同じ作法）。
    // 内容の矩形は live なノードから計算されるため、描画の後に呼ぶ。
    const ImGuiIO& io = ImGui::GetIO();
    if (canvasHovered && !WalkModeTakesKeys() && !io.WantTextInput && !io.KeyCtrl &&
        ImGui::IsKeyPressed(ImGuiKey_A, false)) {
        ed::NavigateToContent();
    }
    // G で、選んだノードを囲むグループ（枠）を作る。選択が無ければカーソルの所に空の枠。
    // エディタのフレーム内では io.MousePos がキャンバス座標になっている。
    if (canvasHovered && !WalkModeTakesKeys() && !io.WantTextInput && !io.KeyCtrl && !io.KeyShift && !io.KeyAlt &&
        ImGui::IsKeyPressed(ImGuiKey_G, false)) {
        CreateGraphGroup(io.MousePos);
    }
    if (m_pendingGraphGroup) {
        m_pendingGraphGroup = false;
        // メニューを開いた位置は画面座標で控えてあるので、キャンバス座標へ直す。
        CreateGraphGroup(ed::ScreenToCanvas(m_pendingGraphGroupAt));
    }

    // Ctrl+C / Ctrl+V でノードをコピーする。**キャンバスの上にいるときだけ**
    // 拾う（名前の入力中や他のパネルの操作を横取りしない）。
    if (canvasHovered && !io.WantTextInput && io.KeyCtrl) {
        if (ImGui::IsKeyPressed(ImGuiKey_C, false)) {
            CopySelectedGraphNodes();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_V, false)) {
            PasteGraphNodes(ed::ScreenToCanvas(ImVec2((canvasMin.x + canvasMax.x) * 0.5f,
                                                      (canvasMin.y + canvasMax.y) * 0.5f)));
        }
    }

    // 位置を流し込んだ後の整列。**ノードを描いた後**でないと内容の矩形が空で
    // 何も起きない（live なノードから計算されるため）。さらに、エディタは
    // キャンバスのサイズ変化のたびに前の表示領域を復元する（ed::Begin 内）ので、
    // ドックの確定を待ってサイズが安定してから寄せる。
    const bool canvasStable =
        (avail.x == m_graphCanvasSize.x && avail.y == m_graphCanvasSize.y);
    m_graphCanvasSize = avail;
    if (m_graphNavigateCountdown > 0 && m_graphNodesToPlace.empty() && canvasStable) {
        if (--m_graphNavigateCountdown == 0) {
            ed::NavigateToContent(0.0f);
        }
    }

    for (const graph::Link& link : m_graph.Links()) {
        // ピンの検索は線ごとに 1 回ずつ（毎フレーム回るので重ねて引かない）。
        const graph::Pin* startPin = m_graph.FindPin(link.startPin);
        const graph::Pin* endPin = m_graph.FindPin(link.endPin);
        const auto* owner = startPin ? m_graph.FindNode(startPin->nodeId) : nullptr;
        if (m_editComponent >= 0 && (!owner || owner->component != m_editComponent)) continue;
        // 畳んだグループの中で閉じている線は描かない（両端のピンがどこにも出ていない）。
        if (owner != nullptr && endPin != nullptr) {
            const auto a = m_graphHiddenNodes.find(owner->id), b = m_graphHiddenNodes.find(endPin->nodeId);
            if (a != m_graphHiddenNodes.end() && b != m_graphHiddenNodes.end() && a->second == b->second) continue;
        }
        ImVec4 color(0.52f, 0.60f, 0.55f, 1.0f);
        if (startPin != nullptr) {
            color = PinTypeColor(startPin->valueType);
        }
        ed::Link(ed::LinkId(link.id), ed::PinId(link.startPin), ed::PinId(link.endPin), color,
                 2.5f);
    }

    // --- リンクの作成 -------------------------------------------------------
    if (ed::BeginCreate(ImVec4(0.52f, 0.70f, 0.59f, 1.0f), 2.5f)) {
        ed::PinId startPinId;
        ed::PinId endPinId;
        if (ed::QueryNewLink(&startPinId, &endPinId)) {
            const int startPin = ToGraphId(startPinId.Get());
            const int endPin = ToGraphId(endPinId.Get());
            if (m_graph.CanCreateLink(startPin, endPin)) {
                if (ed::AcceptNewItem(ImVec4(0.70f, 0.78f, 0.72f, 1.0f), 3.0f)) {
                    if (m_graph.CreateLink(startPin, endPin)) {
                        MarkDocumentChanged();
                    }
                }
            } else {
                ed::RejectNewItem(ImVec4(0.78f, 0.28f, 0.24f, 1.0f), 2.0f);
                // 繋げない理由。線が赤くなるだけだと、なぜ繋がらないのか分からない。
                const graph::LinkCheck check = m_graph.CheckLink(startPin, endPin);
                const char* reason = check == graph::LinkCheck::Cycle
                                         ? ui::Tr("繋ぐと接続が循環するため繋げません",
                                                  "Can't connect: it would create a cycle")
                                     : check == graph::LinkCheck::TypeMismatch
                                         ? ui::Tr("ピンの型が違うため繋げません",
                                                  "Can't connect: the pin types differ")
                                         : nullptr;
                if (reason != nullptr) {
                    ed::Suspend();
                    ImGui::SetTooltip("%s", reason);
                    ed::Resume();
                }
            }
        }
    }
    ed::EndCreate();

    // --- リンクとノードの削除 -----------------------------------------------
    if (ed::BeginDelete()) {
        ed::LinkId deletedLinkId;
        while (ed::QueryDeletedLink(&deletedLinkId)) {
            if (ed::AcceptDeletedItem()) {
                if (m_graph.DeleteLink(ToGraphId(deletedLinkId.Get()))) {
                    MarkDocumentChanged();
                }
            }
        }
        ed::NodeId deletedNodeId;
        while (ed::QueryDeletedNode(&deletedNodeId)) {
            if (ed::AcceptDeletedItem()) {
                const int nodeId = ToGraphId(deletedNodeId.Get());
                // 枠だけを消す（中のノードは残る）。
                if (IsGroupEditorId(nodeId)) {
                    const int groupId = GroupIdFromEditorId(nodeId);
                    // 畳んだまま消すときは、先に開いて中のノードを戻す。
                    for (const graph::NodeGroup& group : m_graph.Groups())
                        if (group.id == groupId && group.collapsed) ToggleGraphGroupCollapsed(groupId);
                    if (m_graph.RemoveGroup(groupId)) {
                        if (m_selectedGraphGroup == groupId) m_selectedGraphGroup = 0;
                        // 枠の ID は振り直されるので、控えを残さない。
                        m_graphGroupSynced.erase(groupId);
                        m_graphCollapsedSynced.erase(groupId);
                        MarkDocumentChanged(false);
                    }
                    continue;
                }
                if (m_graph.DeleteNode(nodeId)) {
                    m_graphNodeSizes.erase(nodeId);
                    MarkDocumentChanged();
                    if (m_previewGraphNode == nodeId) {
                        m_previewGraphNode = 0;
                        m_previewGraphPin = 0;
                    }
                    if (m_selectedGraphNode == nodeId) {
                        m_selectedGraphNode = 0;
                    }
                }
            }
        }
    }
    ed::EndDelete();

    // --- 背景の右クリックでノードを追加 -------------------------------------
    if (ed::ShowBackgroundContextMenu()) {
        // エディタのフレーム内では io.MousePos が**キャンバス座標に差し替えられている**
        // （imgui_canvas が Begin で変換する）。そのまま使う。ScreenToCanvas を
        // 重ねると二重変換になり、ノードが視界の外へ飛ぶ（実際に踏んだ）。
        m_graphAddNodeAt = ImGui::GetMousePos();
        // 念のため現在の視界へ収める。視界の外に生まれると見失う。
        // 深いズームでは上限が下限を割り得るので、max で順序を保証する。
        const ImVec2 viewMin = ed::ScreenToCanvas(canvasMin);
        const ImVec2 viewMax = ed::ScreenToCanvas(canvasMax);
        const float loX = viewMin.x + 16.0f;
        const float loY = viewMin.y + 16.0f;
        m_graphAddNodeAt.x = std::clamp(m_graphAddNodeAt.x, loX, std::max(loX, viewMax.x - 240.0f));
        m_graphAddNodeAt.y = std::clamp(m_graphAddNodeAt.y, loY, std::max(loY, viewMax.y - 120.0f));
        ed::Suspend();
        ImGui::OpenPopup("addGraphNode");
        ed::Resume();
    }
    // --- 全体の並べ直し（右クリックのメニューからの要求）。ノードを描いた後でないと大きさが取れない ---
    if (m_pendingGraphArrange) {
        m_pendingGraphArrange = false;
        ArrangeGraphLeftToRight();
    }
    if (m_options.resolveGraphOverlapsFrame > 0 &&
        m_frameCounter == static_cast<uint64_t>(m_options.resolveGraphOverlapsFrame)) {
        m_pendingGraphSpread = true;
    }
    if (m_pendingGraphSpread) {
        m_pendingGraphSpread = false;
        ArrangeGraphLeftToRight(true);
    }
    // --- ノードの右クリックで整列 -------------------------------------------
    // 右クリックしたノードが選択に入っていなければ、そのノードだけを選び直す
    // （選択の外で開いたメニューが、別の所にある選択へ効かないように）。
    ed::NodeId contextNodeId;
    if (ed::ShowNodeContextMenu(&contextNodeId)) {
        if (!ed::IsNodeSelected(contextNodeId)) ed::SelectNode(contextNodeId, false);
        ed::Suspend();
        ImGui::OpenPopup("graphNodeMenu");
        ed::Resume();
    }
    // グラフ全体の並べ直し・重なりの解消・グループの項目。ノードのメニューと背景のメニューの両方に置く。
    // **選択には依らない**（整列と違い、何も選んでいなくても効く）。ポップアップの中ではエディタを
    // 止めているので、要求だけ置いて次のフレームで実行する。
    const auto arrangeMenuItems = [&]() {
        ImGui::Separator();
        if (ImGui::MenuItem(ui::Tr("グラフ全体を左から右へ並べ直す", "Arrange Whole Graph Left to Right"))) m_pendingGraphArrange = true;
        if (ImGui::MenuItem(m_selectedGraphNodes.size() >= 2
                                ? ui::Tr("選択したノードの重なりを解消", "Resolve Overlaps in Selection")
                                : ui::Tr("ノードの重なりを解消", "Resolve Node Overlaps")))
            m_pendingGraphSpread = true;
        ImGui::SetItemTooltip("%s", ui::Tr("重なっているノードを縦にずらして離す（横には動かさない）。\n"
                                           "2 個以上を選んでいればその中だけ、そうでなければグラフ全体",
                                           "Moves overlapping nodes apart vertically (never horizontally).\n"
                                           "Only within the selection if 2 or more are selected, otherwise the whole graph"));
        if (ImGui::MenuItem(m_selectedGraphNodes.empty() ? ui::Tr("空のグループを作る", "Create Empty Group")
                                                         : ui::Tr("選択したノードをグループにまとめる", "Group Selected Nodes"),
                            "G")) {
            m_pendingGraphGroup = true;
            m_pendingGraphGroupAt = ImGui::GetMousePosOnOpeningCurrentPopup();
        }
        ImGui::SetItemTooltip("%s", ui::Tr("ノードを囲む枠を作る（表示だけ。評価には影響しない）。\n"
                                           "枠の見出しを掴むと中のノードごと動く",
                                           "Creates a frame around nodes (display only, no effect on evaluation).\n"
                                           "Drag the frame's title to move it with its nodes"));
    };
    ed::Suspend();
    if (ImGui::BeginPopup("graphNodeMenu")) {
        std::vector<ed::NodeId> selection(static_cast<size_t>(std::max(ed::GetSelectedObjectCount(), 0)));
        const int nodeCount = selection.empty() ? 0
            : ed::GetSelectedNodes(selection.data(), static_cast<int>(selection.size()));
        ImGui::TextDisabled(ui::Tr("整列（%d 個を選択中）", "Align (%d selected)"), nodeCount);
        ImGui::Separator();
        const auto alignItem = [&](const char* label, const char* shortcut, GraphAlign mode, int minimum) {
            if (ImGui::MenuItem(label, shortcut, false, nodeCount >= minimum)) AlignSelectedGraphNodes(mode);
        };
        alignItem(ui::Tr("縦に並べる", "Stack Vertically"), nullptr, GraphAlign::StackY, 2);
        alignItem(ui::Tr("横に並べる", "Stack Horizontally"), nullptr, GraphAlign::StackX, 2);
        ImGui::Separator();
        alignItem(ui::Tr("左揃え", "Align Left"), nullptr, GraphAlign::Left, 2);
        alignItem(ui::Tr("右揃え", "Align Right"), nullptr, GraphAlign::Right, 2);
        alignItem(ui::Tr("左右の中央揃え", "Align Horizontal Centers"), nullptr, GraphAlign::CenterX, 2);
        alignItem(ui::Tr("上揃え", "Align Top"), nullptr, GraphAlign::Top, 2);
        alignItem(ui::Tr("下揃え", "Align Bottom"), nullptr, GraphAlign::Bottom, 2);
        alignItem(ui::Tr("上下の中央揃え", "Align Vertical Centers"), nullptr, GraphAlign::CenterY, 2);
        ImGui::Separator();
        alignItem(ui::Tr("横に等間隔", "Distribute Horizontally"), nullptr, GraphAlign::DistributeX, 3);
        alignItem(ui::Tr("縦に等間隔", "Distribute Vertically"), nullptr, GraphAlign::DistributeY, 3);
        arrangeMenuItems();
        ImGui::EndPopup();
    }
    if (ImGui::BeginPopup("addGraphNode")) {
        ImGui::TextDisabled("%s", ui::Tr("ノードを追加", "Add Node"));
        ImGui::Separator();
        // 編集中のグラフ（地形 / 雲）に出す種類か。
        const auto offered = [&](graph::NodeKind kind) { return NodeKindOffered(kind, m_editComponent); };
        // Cloud Output は 1 つだけ。コンパイルは項目ごとではなくポップアップごとに 1 回。
        const bool cloudOutputExists = m_graph.HasCloudOutput();
        const auto addNodeMenuItem = [&](graph::NodeKind kind, const char* label) {
            if (!offered(kind)) return;
            const bool available = kind != graph::NodeKind::CloudOutput || !cloudOutputExists;
            if (!ImGui::MenuItem(label, nullptr, false, available)) {
                return;
            }
            const graph::GraphId nodeId = m_graph.CreateNode(kind);
            graph::Node* node = m_graph.FindMutableNode(nodeId);
            if (node == nullptr) {
                TG_LOG_WARN(ui::Tr("ノードを追加できませんでした（種類の定義が見つかりません）", "Could not add the node (type definition not found)"));
                return;
            }
            ApplyNewNodeDefaults(*node, m_graph.Nodes().size());
            node->component = std::max(0, m_editComponent);
            node->posX = m_graphAddNodeAt.x;
            node->posY = m_graphAddNodeAt.y;
            node->positionValid = true;
            m_graphNodesToPlace.push_back(nodeId);
            m_selectedGraphNode = nodeId;
            // 作った直後は、その結果を見たいはず。プレビューも移す。
            SetPreviewGraphNode(nodeId);
            MarkDocumentChanged();
            // ステータスバーに残す。追加が効いたかを画面で確かめられるようにする。
            TG_LOG_INFO(ui::Tr("ノードを追加しました: %s", "Added node: %s"), NodeDisplayName(*node));
        };
        // **まずセクションを出し、そこから種類を選ぶ。** 種類が増えて 1 本のリストでは
        // 探しきれなくなったため。編集中のグラフに出す種類が 1 つも無いセクションは出さない。
        // 項目は「表示名 — 説明」。どちらもノードの定義表（NodeDefinitions.cpp）が持つ。
        const auto section = [&](const char* title, std::initializer_list<graph::NodeKind> kinds) {
            if (std::none_of(kinds.begin(), kinds.end(), offered)) return;
            if (!ImGui::BeginMenu(title)) return;
            for (const graph::NodeKind kind : kinds) {
                const graph::NodeDefinition* definition = graph::FindNodeDefinition(kind);
                const std::string label = std::string(definition->title) + " — " + definition->description.Get();
                addNodeMenuItem(kind, label.c_str());
            }
            ImGui::EndMenu();
        };
        section(ui::Tr("入出力", "Input / Output"), {
            graph::NodeKind::Heightmap,
            graph::NodeKind::Mountain,
            graph::NodeKind::Output,
            graph::NodeKind::Terrain,
        });
        section(ui::Tr("合成", "Blend"), {
            graph::NodeKind::Surface,
            graph::NodeKind::Shape,
        });
        section(ui::Tr("侵食", "Erosion"), {
            graph::NodeKind::FluvialErosion,
            graph::NodeKind::MultiScaleErosion,
            graph::NodeKind::Droplet,
            graph::NodeKind::Sediment,
            graph::NodeKind::Crumbling,
        });
        section(ui::Tr("水", "Water"), {
            graph::NodeKind::Liquid,
            graph::NodeKind::River,
            graph::NodeKind::MeanderingRivers,
            graph::NodeKind::Lake,
        });
        section(ui::Tr("雪", "Snow"), {
            graph::NodeKind::SnowCover,
            graph::NodeKind::Snow,
            graph::NodeKind::SnowPlume,
        });
        section(ui::Tr("整形", "Shaping"), {
            graph::NodeKind::Blur,
            graph::NodeKind::FlattenBorders,
            graph::NodeKind::HeightLevels,
        });
        section(ui::Tr("マスク", "Mask"), {
            graph::NodeKind::MaskImage,
            graph::NodeKind::MaskNoise,
            graph::NodeKind::MaskFlowline,
            graph::NodeKind::MaskFluvial,
            graph::NodeKind::MaskHeight,
            graph::NodeKind::MaskSlope,
            graph::NodeKind::MaskCurvature,
            graph::NodeKind::MaskLevels,
            graph::NodeKind::MaskBlur,
            graph::NodeKind::MaskBlend,
            graph::NodeKind::WindField,
        });
        section(ui::Tr("パス", "Path"), {
            graph::NodeKind::Path,
            graph::NodeKind::MaskPath,
            graph::NodeKind::MaskArea,
        });
        section(ui::Tr("道路", "Road"), {
            graph::NodeKind::RoadPath,
            graph::NodeKind::RoadMesh,
            graph::NodeKind::Shoulder,
            graph::NodeKind::LaneMarking,
            graph::NodeKind::RoadGrading,
            graph::NodeKind::MaskMesh,
            graph::NodeKind::MeshOutput,
        });
        section(ui::Tr("配置", "Placement"), {
            graph::NodeKind::Scatter,
            graph::NodeKind::ModelScatter,
            graph::NodeKind::ModelPlace,
            graph::NodeKind::ModelMerge,
            graph::NodeKind::ModelOutput,
        });
        section(ui::Tr("雲", "Clouds"), {
            graph::NodeKind::CloudWeatherLayer,
            graph::NodeKind::CloudShapeGenerate,
            graph::NodeKind::CloudMapGenerate,
            graph::NodeKind::CloudMerge,
            graph::NodeKind::CloudTransform,
            graph::NodeKind::CloudAnimation,
            graph::NodeKind::CloudNoise,
            graph::NodeKind::CloudOutput,
        });
        // ノードを選んでいなくても並べ直せるよう、背景のメニューにも置く。
        arrangeMenuItems();
        // めったに触らない表示の切り替えなので、パネルに行を取らずここへ置く。
        if (ImGui::MenuItem(ui::Tr("ノードのメモを表示", "Show Node Notes"), nullptr, &m_settings.Display().showNodeNotes)) {
            m_settings.Save();
        }
        ImGui::SetItemTooltip("%s", ui::Tr("ノードのメモの先頭をノードに表示する。切るとメモの印だけになり、"
                                           "印に載せると全文が出る",
                                           "Shows the start of each node's note on the node. When off, only the note icon "
                                           "remains; hover it to see the full note"));
        ImGui::EndPopup();
    }
    ed::Resume();

    // --- プレビュー対象の切り替え -------------------------------------------
    // **選択とは別。** ノードを選んでプロパティをいじりながら、別のノードの
    // 出力をビューポートに出しておけるようにする（terrain-editor と同じ作法）。
    //
    // 出力ピンは押した瞬間からリンクのドラッグが始まるので、
    // **同じピンの上でほとんど動かずに離したとき**だけクリックとみなす。
    {
        const graph::GraphId hoveredPin = ToGraphId(ed::GetHoveredPin().Get());
        // ピンの説明のツールチップ用。載せ替えたら待ち時間を数え直す。
        if (hoveredPin != m_graphPinHover) {
            m_graphPinHover = hoveredPin;
            m_graphPinHoverTime = ImGui::GetTime();
        }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
            m_graphPressedPin = hoveredPin;
            m_graphPressedPinPos = ImGui::GetMousePos();
        }
        if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
            const ImVec2 released = ImGui::GetMousePos();
            const float moved = std::abs(released.x - m_graphPressedPinPos.x) +
                                std::abs(released.y - m_graphPressedPinPos.y);
            if (m_graphPressedPin != 0 && hoveredPin == m_graphPressedPin && moved < 6.0f) {
                if (const graph::Pin* pin = m_graph.FindPin(m_graphPressedPin);
                    pin != nullptr && pin->kind == graph::PinKind::Output) {
                    // 押したピンそのものを見る（堆積の Mask をクリックすれば
                    // 積もった厚みが白黒で出る）。
                    SetPreviewGraphNode(pin->nodeId, pin->id);
                }
            }
            m_graphPressedPin = 0;
        }
        // ノードのダブルクリックでも切り替える（ピンが小さいときの逃げ道）。
        if (const ed::NodeId doubleClicked = ed::GetDoubleClickedNode()) {
            // グループは、ダブルクリックで畳む / 開く。
            const int id = ToGraphId(doubleClicked.Get());
            if (IsGroupEditorId(id)) ToggleGraphGroupCollapsed(GroupIdFromEditorId(id));
            else SetPreviewGraphNode(id);
        }
        // 背景のダブルクリックで出力ノードのチェーンへ戻す。
        if (ed::IsBackgroundDoubleClicked()) {
            SetPreviewGraphNode(0);
        }
    }

    // --- 選択 ---------------------------------------------------------------
    // 選択はプロパティに出すノード。外したら 0 に戻す（プレビューには影響しない）。
    // **配置待ちのノードがある間は消さない。** 追加した直後のフレームは
    // エディタ側の選択がまだ無く、ここで 0 に戻すと「追加 → 選択」が消える
    // （エディタへの選択の反映は次のフレームの流し込みで行う）。
    // コピーは複数選択（枠で囲む）にも効かせたいので、全部控えておく。
    std::vector<ed::NodeId> selectedNodes(static_cast<size_t>(std::max(ed::GetSelectedObjectCount(), 0)));
    const int selectedCount = selectedNodes.empty() ? 0
        : ed::GetSelectedNodes(selectedNodes.data(), static_cast<int>(selectedNodes.size()));
    // 起動引数で指定したノード（--select-node）は、エディタがそのノードを選ぶまで
    // 毎フレーム選び直す。エディタがまだノードを知らないフレームでは選択が付かない。
    if (m_pendingSelectGraphNode != 0) {
        const auto* pending = m_graph.FindNode(m_pendingSelectGraphNode);
        if (pending == nullptr || (m_editComponent >= 0 && pending->component != m_editComponent)) {
            m_pendingSelectGraphNode = 0;
        } else if (m_pendingSelectReplace) {
            // 今の選択を外して選び直す。次のフレームで選択が付いていれば、下の分岐で要求を下ろす。
            m_pendingSelectReplace = false;
            ed::ClearSelection();
            ed::SelectNode(ed::NodeId(m_pendingSelectGraphNode));
        } else if (selectedCount > 0) {
            m_pendingSelectGraphNode = 0;
        } else {
            ed::SelectNode(ed::NodeId(m_pendingSelectGraphNode));
            m_selectedGraphNode = m_pendingSelectGraphNode;
        }
    }
    const graph::GraphId previousSelected = m_selectedGraphNode;
    if (selectedCount > 0) {
        m_selectedGraphNodes.clear();
        // 枠（グループ）はノードの選択に混ぜない。枠 1 つだけを選んでいるときは、その枠をプロパティに出す。
        int selectedGroup = 0, groupCount = 0;
        for (int i = 0; i < selectedCount; ++i) {
            const int id = ToGraphId(selectedNodes[i].Get());
            if (IsGroupEditorId(id)) { selectedGroup = GroupIdFromEditorId(id); ++groupCount; }
            else m_selectedGraphNodes.push_back(id);
        }
        m_selectedGraphNode = m_selectedGraphNodes.empty() ? 0 : m_selectedGraphNodes.front();
        m_selectedGraphGroup = (groupCount == 1 && m_selectedGraphNodes.empty()) ? selectedGroup : 0;
    } else if (m_graphNodesToPlace.empty() && m_pendingSelectGraphNode == 0) {
        m_selectedGraphNodes.clear();
        m_selectedGraphNode = 0;
        m_selectedGraphGroup = 0;
    }
    // Output は出力ピンを持たないので、選んだときにプレビューを出力へ戻す（ほかのノードは出力ピンの
    // クリックで切り替える）。選び替えた瞬間だけ。選んだまま別のピンを押したプレビューは奪わない。
    // 枠でまとめて選んだときは切り替えない。
    if (m_selectedGraphNode != previousSelected && m_selectedGraphNodes.size() == 1) {
        const graph::Node* node = m_graph.FindNode(m_selectedGraphNode);
        if (node != nullptr && node->kind == graph::NodeKind::Output) SetPreviewGraphNode(0);
    }

    ed::End();

    // ピンの説明。載せて少し待つと出す（リンクを引いている間は出さない）。
    if (const graph::Pin* pin = m_graph.FindPin(m_graphPinHover);
        pin != nullptr && !ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopup) &&
        ImGui::GetTime() - m_graphPinHoverTime > 0.35) {
        static const ui::LocalizedText kTypeNames[] = {
            {"地形", "Terrain"}, {"マスク", "Mask"}, {"パス", "Path"}, {"雲のボリューム", "Cloud Volume"}, {"", ""},
            {"雲の形状", "Cloud Shape"}, {"点", "Points"}, {"モデルの配置", "Model Instances"},
            {"風の場", "Wind Field"}, {"道路の線形", "Road Alignment"}, {"メッシュ", "Mesh"}};
        const auto typeIndex = static_cast<size_t>(pin->valueType);
        const char* typeName = typeIndex < std::size(kTypeNames) ? kTypeNames[typeIndex].Get() : "";
        const bool input = pin->kind == graph::PinKind::Input;
        const graph::Node* owner = m_graph.FindNode(pin->nodeId);
        const char* description = owner != nullptr ? graph::PinDescription(*owner, *pin) : "";
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ui::Scaled(360.0f));
        ImGui::Text(ui::Tr("%s（%s・%s）", "%s (%s, %s)"), pin->label.c_str(), typeName,
                    input ? ui::Tr("入力", "Input") : ui::Tr("出力", "Output"));
        if (description[0] != '\0') ImGui::TextUnformatted(description);
        else ImGui::TextDisabled("%s", input ? ui::Tr("同じ型の出力を繋ぐ", "Connect an output of the same type")
                                             : ui::Tr("同じ型の入力へ繋ぐ", "Connect to an input of the same type"));
        if (input) {
            // 何が繋がっているか。バイパスしたノードは飛ばして、実際に値を出すピンを示す。
            const graph::Pin* source = m_graph.ResolveSourcePin(pin->id);
            const graph::Node* sourceNode = source != nullptr ? m_graph.FindNode(source->nodeId) : nullptr;
            if (sourceNode != nullptr)
                ImGui::TextDisabled(ui::Tr("接続: %s の %s", "Connected: %s, %s"), NodeDisplayName(*sourceNode), source->label.c_str());
            else ImGui::TextDisabled("%s", ui::Tr("未接続", "Not connected"));
        } else if (owner != nullptr && graph::IsPreviewableNodeKind(owner->kind)) {
            ImGui::TextDisabled("%s", ui::Tr("クリックでこの出力をビューポートに出す", "Click to show this output in the viewport"));
        }
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }

    // メモの全文。ノードエディタの外（ed::End の後）でないとツールチップの位置がずれる。
    if (const graph::Node* noted = m_graph.FindNode(std::exchange(m_graphNoteHover, 0));
        noted != nullptr && !noted->note.empty()) {
        ImGui::BeginTooltip();
        ImGui::PushTextWrapPos(ui::Scaled(360.0f));
        ImGui::TextUnformatted(noted->note.c_str());
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }

    // エディタが持つ位置をノードへ書き戻す（保存はここから読む）。
    // **このフレーム中に作られたばかりでエディタが知らないノードは飛ばす。**
    // エディタは知らないノードに FLT_MAX を返すため、書き戻すと次の流し込みで
    // ノードが無限遠へ飛び、キャンバスが操作不能になる（実際に踏んだ）。
    for (graph::Node& node : m_graph.MutableNodes()) {
        if (m_editComponent >= 0 && node.component != m_editComponent) continue;
        // 畳んだグループの中のノードは、エディタの位置が古い（畳んだまま動かすとモデルだけが動く）。
        if (m_graphHiddenNodes.contains(node.id)) continue;
        const ImVec2 position = ed::GetNodePosition(ed::NodeId(node.id));
        if (!IsValidNodePosition(position.x, position.y)) {
            continue;
        }
        if (const ImVec2 size = ed::GetNodeSize(ed::NodeId(node.id)); size.x > 0.0f) m_graphNodeSizes[node.id] = size;
        node.posX = position.x;
        node.posY = position.y;
        node.positionValid = true;
    }
    ed::PopStyleColor(2);
    ed::SetCurrentEditor(nullptr);
}

void Application::OpenComponentEditor(int component) {
    if (m_editComponent == component && m_nodeEditor) return;
    // **編集対象を変える前に壊す。** エディタは壊すときに表示位置を保存する（今のタブの分として）。
    // 作り直しは DrawGraphEditor（覚えた表示位置があればそれを、無ければ全体を出す）。
    if (m_nodeEditor) { ed::DestroyEditor(m_nodeEditor); m_nodeEditor = nullptr; }
    m_editComponent = component;
    m_graphClipboard.clear();
    // 開くコンポーネントのノードを選んでいれば、その選択は保つ（--select-node や
    // 読み込み直後の選択がここで消えないように）。別のコンポーネントの選択は外す。
    const auto* selected = m_graph.FindNode(m_selectedGraphNode);
    if (selected == nullptr || selected->component != component) {
        m_selectedGraphNode = 0; m_selectedGraphNodes.clear();
    }
    m_previewGraphNode = 0; m_previewGraphPin = 0;
    m_presetEditorId = 0;
}

std::filesystem::path Application::SceneAssetDirectory() {
    if (m_projectPath.extension() == L".tgscene") return m_projectPath.parent_path();
    const auto directory = m_workspace.Root() / L"Scenes";
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    return error ? m_workspace.Root() : directory;
}

void Application::DrawSceneHierarchy() {
    if (!ImGui::Begin(ui::Tr("シーン階層###SceneHierarchy", "Scene Hierarchy###SceneHierarchy"))) { ImGui::End(); return; }
    const bool components = m_sceneComponents.is_array();
    // 一時プレビュー中は保存先がプレビューのグラフになるので、項目の印と保存は出さない。
    const bool previewing = m_componentPreview >= 0;
    // 旧形式のシーンは全部が 1 つのファイル。シーンの行にまとめて印を出す。
    const unsigned sceneDirty = components ? (m_sceneDirty & kDirtyScene) : (m_sceneDirty & ~(kDirtyShared | kDirtyGraphEditors));

    // 行の右端に置く「未保存の印 + 保存ボタン（フロッピー）」の幅。変更のある行にだけ出す。
    const ImGuiStyle& style = ImGui::GetStyle();
    // 印とアイコンは文字の高さの枠に収める。フレームの高さにすると、印の付いた行だけ
    // 縦に太り、目のアイコンや文字の位置が他の行とずれる。
    const float saveSize = ImGui::GetTextLineHeight();
    const float controlsWidth = saveSize + style.ItemSpacing.x + saveSize;
    const auto unsavedControls = [&](bool dirty, int item, const char* tooltip) {
        if (!dirty || previewing) return;
        ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - controlsWidth);
        ui::UnsavedMark(ui::Tr("未保存の変更があります", "Has unsaved changes"), saveSize);
        ImGui::SameLine();
        ImGui::PushID(item);
        if (ui::SaveIconButton("##save", saveSize, tooltip)) RequestComponentSave(item);
        ImGui::PopID();
    };
    // 見出しは Selectable の幅を控えの分だけ縮め、右端の操作を覆わないようにする。
    const auto rowWidth = [&](bool dirty) {
        return (dirty && !previewing) ? ImVec2(ImGui::GetContentRegionAvail().x - controlsWidth - style.ItemSpacing.x, 0.0f)
                                      : ImVec2(0.0f, 0.0f);
    };
    // 行の左端の目のアイコン。その部品の描画だけを切り替え、グラフやスカイの設定には触れない。
    // 値はプレビュー設定（雲を描画 / 背景を表示）と同じものなので、シーンに保存される。
    // 文字より少し小さくし、行の高さは変えない（縦は文字の中心に揃える）。
    const float eyeSize = ui::Scaled(14.0f);
    // 目の図形は当たり判定より小さく、色も控えめに描く（文字より目立たせない）。
    constexpr float kEyeIconScale = 0.8f;
    const auto eye =[&](const char* id, bool* value, const char* tooltip) {
        const float rowY = ImGui::GetCursorPosY();
        ImGui::SetCursorPosY(rowY + (ImGui::GetTextLineHeight() - eyeSize) * 0.5f);
        // 表示フラグはアンドゥの写しに入らないので段は積まず、未保存の判定だけ映す。
        if (ui::EyeToggle(id, value, eyeSize, kEyeIconScale, true)) RefreshSceneDirty();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", tooltip);
        ImGui::SameLine();
        ImGui::SetCursorPosY(rowY);
    };

    // 目の右の、出口の行を畳む三角。open が無い行（出口を持たない部品）は同じ幅を空けて見出しを揃える。
    const auto fold = [&](const char* id, bool* open) {
        const float rowY = ImGui::GetCursorPosY();
        ImGui::SetCursorPosY(rowY + (ImGui::GetTextLineHeight() - eyeSize) * 0.5f);
        const ImVec2 min = ImGui::GetCursorScreenPos();
        if (open == nullptr) {
            ImGui::Dummy(ImVec2(eyeSize, eyeSize));
        } else {
            if (ImGui::InvisibleButton(id, ImVec2(eyeSize, eyeSize))) *open = !*open;
            const ImU32 color = ImGui::GetColorU32(ImGui::IsItemHovered() ? ImGuiCol_Text : ImGuiCol_TextDisabled);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                ImGui::SetTooltip("%s", *open ? ui::Tr("出口ノードの行を畳む", "Collapse the output node rows")
                                              : ui::Tr("出口ノードの行を開く", "Expand the output node rows"));
            }
            const ImVec2 c(min.x + eyeSize * 0.5f, min.y + eyeSize * 0.5f);
            const float r = eyeSize * 0.3f;
            ImDrawList* draw = ImGui::GetWindowDrawList();
            if (*open) {
                draw->AddTriangleFilled(ImVec2(c.x - r, c.y - r * 0.6f), ImVec2(c.x + r, c.y - r * 0.6f),
                                        ImVec2(c.x, c.y + r * 0.8f), color);
            } else {
                draw->AddTriangleFilled(ImVec2(c.x - r * 0.6f, c.y - r), ImVec2(c.x + r * 0.8f, c.y),
                                        ImVec2(c.x - r * 0.6f, c.y + r), color);
            }
        }
        ImGui::SameLine();
        ImGui::SetCursorPosY(rowY);
    };
    // グラフの行の下に並べる出口ノードの行。目は出口ノードの表示フラグ、網はリファレンス表示
    // （Output / Mesh Output だけ。無い種類は同じ幅を空けて名前を揃える）。どちらも作業中だけの
    // 切り替えで保存しない。行のクリックで、そのグラフを開いてノードを選ぶ。
    const auto outputRows = [&](int component, const std::vector<const graph::Node*>& outputs) {
        ImGui::Indent(eyeSize + style.ItemSpacing.x);
        for (const graph::Node* node : outputs) {
            ImGui::PushID(static_cast<int>(node->id));
            const float rowY = ImGui::GetCursorPosY();
            ImGui::SetCursorPosY(rowY + (ImGui::GetTextLineHeight() - eyeSize) * 0.5f);
            bool shown = !OutputHidden(node->id);
            if (ui::EyeToggle("##outputDisplay", &shown, eyeSize, kEyeIconScale, true)) {
                ToggleOutputDisplay(node->id, ImGui::GetIO().KeyCtrl);
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                ImGui::SetTooltip("%s", ui::Tr("ビューポートへの表示。作業中だけの切り替えで、保存しない\n"
                                               "Ctrl+クリックでこの出口だけを表示 / もう一度で全部を表示",
                                               "Show in the viewport. A temporary toggle that is not saved\n"
                                               "Ctrl+click to show only this output / again to show all"));
            }
            ImGui::SameLine();
            if (graph::IsReferenceOutputKind(node->kind)) {
                bool reference = OutputReference(node->id);
                if (ui::WireframeToggle("##outputReference", &reference, eyeSize)) ToggleOutputReference(node->id);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                    ImGui::SetTooltip("%s", ui::Tr("リファレンス表示。灰色のワイヤーフレームで描き、影を落とさない\n"
                                                   "Ctrl+クリックの単独表示でも隠れない。作業中だけの切り替えで、保存しない",
                                                   "Reference display. Drawn as a gray wireframe that casts no shadow\n"
                                                   "Stays visible when soloing with Ctrl+click. A temporary toggle that is not saved"));
                }
            } else {
                ImGui::Dummy(ImVec2(eyeSize, eyeSize));
            }
            ImGui::SameLine();
            ImGui::SetCursorPosY(rowY);
            // 同じ名前の出口が並ぶときは、グラフの並び順の番号で区別する。
            std::string label = NodeDisplayName(*node);
            const std::string baseName = label;
            size_t same = 0, index = 0;
            for (const graph::Node* other : outputs) {
                if (baseName != NodeDisplayName(*other)) continue;
                ++same;
                if (other == node) index = same;
            }
            if (same > 1) label += " " + std::to_string(index);
            // 隠している出口は、名前を補助文字の色へ落とす（OutputHidden を読み直す。目を押した直後でも合う）。
            const bool hidden = OutputHidden(node->id);
            if (hidden) ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            const bool clicked = ImGui::Selectable(label.c_str(), m_selectedGraphNode == node->id);
            if (hidden) ImGui::PopStyleColor();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) ImGui::SetTooltip("%s", ui::Tr("クリックでグラフのこのノードを選ぶ", "Click to select this node in the graph"));
            if (clicked) {
                OpenComponentEditor(components ? component : -1);
                m_pendingSelectGraphNode = node->id;
                m_pendingSelectReplace = true;
            }
            ImGui::PopID();
        }
        ImGui::Unindent(eyeSize + style.ItemSpacing.x);
    };

    ImGui::TextUnformatted(m_projectPath.empty() ? ui::Tr("新規シーン", "New Scene") : ToUtf8Display(m_projectPath.stem()).c_str());
    unsavedControls(sceneDirty != 0, 3,
                    components ? ui::Tr("シーン本体だけを保存する。部品のファイルは書き換えない",
                                        "Save only the scene itself. Component files are not rewritten")
                               : ui::Tr("シーンを保存する", "Save the scene"));
    if (!components) {
        ui::HintText("%s", ui::Tr("旧形式のシーンです。保存済みの元データを残して部品へ分離できます。",
                                  "This scene uses the old format. It can be split into components, keeping the saved original."));
        if (ui::Button(ui::Tr("部品へ分離…", "Split Components…"), ui::kWideButtonWidth)) m_pendingComponentMigration = true;
    }
    // 行の右クリックに置く改名。ファイルがある行だけ。F2 でも同じ。
    const auto renameMenuItem = [&](const std::filesystem::path& file) {
        if (ImGui::MenuItem(ui::Tr("名前を変更…", "Rename…"), "F2", false, !file.empty())) {
            OpenAssetRename(file);
            m_assetRenameInHierarchy = true;
        }
    };

    // 部品 1 つにつき 1 行。「ファイル名（種類）」で並べ、ファイルがまだ無ければ種類だけ出す。
    // 地形・大気散乱スカイ・雲は「シーンが参照するアセット 1 つ」という同じ立場なので同列に置く。
    // 見出しは空の Selectable を敷いた上に文字を描く（ファイル名と種類で色を分けるため）。
    // 長いファイル名は種類と右端の操作を残して中央を省略する。戻り値はダブルクリックされたか。
    // 改名中の行は見出しの代わりにその場の入力欄を出す（アセットブラウザの F2 と同じ経路）。
    // 拡張子は変えられないので、欄には拡張子を除いた名前だけを入れる。
    const auto row = [&](const char* id, const std::filesystem::path& file, const char* kind,
                         bool selected, bool dirty, const char* tooltip) {
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        ImVec2 size = rowWidth(dirty);
        if (size.x <= 0.0f) size.x = ImGui::GetContentRegionAvail().x;
        if (m_assetRenameInHierarchy && !file.empty() && m_assetRenameTarget == file) {
            const auto edit = ui::InlineNameInput(id, m_assetRenameBuffer, sizeof(m_assetRenameBuffer),
                                                  size.x, &m_assetRenameFocus);
            if (edit != ui::CaptionEdit::Editing) FinishAssetRename(edit == ui::CaptionEdit::Commit);
            return false;
        }
        const bool doubleClicked =
            ImGui::Selectable(id, selected, ImGuiSelectableFlags_AllowDoubleClick, size) &&
            ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("%s", tooltip);
            if (!file.empty() && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
                OpenAssetRename(file);
                m_assetRenameInHierarchy = true;
            }
        }
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 textPos(origin.x + style.FramePadding.x, origin.y);
        const float innerWidth = size.x - style.FramePadding.x * 2.0f;
        if (file.empty()) {
            draw->AddText(textPos, ImGui::GetColorU32(ImGuiCol_Text), kind);
        } else {
            const std::string suffix = std::string(ui::Tr("（", " (")) + kind + ui::Tr("）", ")");
            const float suffixWidth = ImGui::CalcTextSize(suffix.c_str()).x;
            const std::string name = ui::EllipsizeMiddle(ToUtf8Display(file.filename()).c_str(),
                                                         innerWidth - suffixWidth);
            draw->AddText(textPos, ImGui::GetColorU32(ImGuiCol_Text), name.c_str());
            draw->AddText(ImVec2(textPos.x + ImGui::CalcTextSize(name.c_str()).x, textPos.y),
                          ImGui::GetColorU32(ImGuiCol_TextDisabled), suffix.c_str());
        }
        return doubleClicked;
    };

    ImGui::BeginDisabled(previewing);
    const auto graphEntry = [&](int component) {
        ImGui::PushID(component);
        const bool dirty = components && (m_sceneDirty & (component ? kDirtyCloud : kDirtyTerrain));
        // 出口ノードの表示フラグで隠しているときは、目が開いていても見えない理由を添える。
        bool flagHidden = false;
        std::vector<const graph::Node*> outputs;
        for (const graph::Node& node : SceneGraph().Nodes()) {
            if (node.component != component || !graph::IsDisplayOutputKind(node.kind)) continue;
            outputs.push_back(&node);
            flagHidden |= OutputHidden(node.id);
        }
        if (component) eye("##eyeCloud", &m_renderer.ShowClouds(),
                           flagHidden ? ui::Tr("雲と雲影の表示。雲グラフの設定は保持する\n"
                                               "いまは Cloud Output の表示フラグで一時的に隠しています",
                                               "Show clouds and cloud shadows. The cloud graph settings are kept\n"
                                               "Currently hidden temporarily by the Cloud Output display flag")
                                      : ui::Tr("雲と雲影の表示。雲グラフの設定は保持する",
                                               "Show clouds and cloud shadows. The cloud graph settings are kept"));
        else eye("##eyeTerrain", &m_renderer.ShowTerrain(),
                 flagHidden ? ui::Tr("地形と配置したモデルの表示。影も一緒に消える\n"
                                     "いまは一部の出口ノードを表示フラグで一時的に隠しています",
                                     "Show the terrain and placed models. Their shadows go too\n"
                                     "Some output nodes are currently hidden temporarily by their display flags")
                            : ui::Tr("地形と配置したモデルの表示。影も一緒に消える",
                                     "Show the terrain and placed models. Their shadows go too"));
        bool& outputsOpen = m_hierarchyOutputsOpen[component ? 1 : 0];
        fold("##foldOutputs", outputs.empty() ? nullptr : &outputsOpen);
        std::filesystem::path placed;
        if (components) for (const auto& entry : SceneComponents())
            if (io::ProjectWorkspace::String(entry, "role") == (component ? "cloud" : "terrain"))
                placed = m_workspace.Resolve(entry.value("asset", nlohmann::json::object()));
        if (row("##graphRow", placed,
                component ? ui::Tr("雲グラフ", "Cloud Graph") : ui::Tr("地形グラフ", "Terrain Graph"),
                m_editComponent == component, dirty,
                ui::Tr("ダブルクリックで編集。右クリックで改名・新規作成・入れ替え",
                       "Double-click to edit. Right-click to rename, create new, or replace"))) {
            OpenComponentEditor(components ? component : -1);
            ShowGraphEditor();
        }
        // 新規作成と入れ替え。差し替える部品に未保存の編集があれば一時プレビューへ回る。
        if (components && ImGui::BeginPopupContextItem("componentMenu")) {
            renameMenuItem(placed);
            ImGui::Separator();
            if (ImGui::MenuItem(ui::Tr("新規作成して配置", "Create New and Place"))) {
                const auto path = io::CreateGraphAsset(m_workspace, SceneAssetDirectory(), component == 1);
                if (path.empty()) TG_LOG_ERROR(ui::Tr("グラフを作成できませんでした", "Could not create the graph"));
                else { m_pendingComponentPlace = path; m_assetRefresh = true; }
            }
            if (ImGui::MenuItem(ui::Tr("入れ替え…", "Replace…"))) {
                const auto selected = component ? ShowOpenFileDialog(ui::Tr(L"雲グラフを選ぶ", L"Choose Cloud Graph"), {{ui::Tr(L"雲グラフ", L"Cloud Graph"), L"*.tgcloud"}})
                                               : ShowOpenFileDialog(ui::Tr(L"地形グラフを選ぶ", L"Choose Terrain Graph"), {{ui::Tr(L"地形グラフ", L"Terrain Graph"), L"*.tgterrain"}});
                if (!selected.empty()) m_pendingComponentPlace = selected;
            }
            if (ImGui::MenuItem(ui::Tr("アセットブラウザで表示", "Show in Asset Browser"), nullptr, false, !placed.empty())) m_pendingAssetReveal = placed;
            ImGui::EndPopup();
        }
        unsavedControls(dirty, component, ui::Tr("このグラフのファイルだけを保存する", "Save only this graph's file"));
        if (outputsOpen) outputRows(component, outputs);
        ImGui::PopID();
    };
    graphEntry(0);
    {
        const bool atmosphereDirty = components && (m_sceneDirty & kDirtyAtmosphere);
        eye("##eyeSky", &m_renderer.ShowSkybox(),
            ui::Tr("空の背景の表示。環境光と地形の手前の雲は残る",
                   "Show the sky background. Ambient light and clouds in front of the terrain remain"));
        fold("##foldSky", nullptr);
        const auto path = m_sceneAtmosphere.is_null() ? std::filesystem::path{} : m_workspace.Resolve(m_sceneAtmosphere);
        if (row("##atmosphereRow", path,
                path.empty() && components
                    ? ui::Tr("大気散乱スカイ（シーン保存時に作成）", "Atmospheric Sky (Created on Scene Save)")
                    : ui::Tr("大気散乱スカイ", "Atmospheric Sky"),
                false, atmosphereDirty,
                ui::Tr("ダブルクリックでライティングへ。右クリックで改名・新規作成・読み込み",
                       "Double-click to go to Lighting. Right-click to rename, create new, or load"))) {
            m_renderer.AtmosphericMode() = true; m_pendingWorkEnvironmentSave = true; m_focusLighting = true;
        }
        if (components && ImGui::BeginPopupContextItem("atmosphereMenu")) {
            renameMenuItem(path);
            ImGui::Separator();
            if (ImGui::MenuItem(ui::Tr("新規作成して配置", "Create New and Place"))) {
                auto created = m_workspace.UniquePath(SceneAssetDirectory(), ui::Tr("大気散乱スカイ", "Atmospheric Sky"), ".tgatmosphere");
                auto body = io::AtmosphereAssetBody(nlohmann::json::object(), ui::Tr("大気散乱スカイ", "Atmospheric Sky"));
                if (!created.empty() && m_workspace.SaveAsset(created, "atmosphere-sky", body)) {
                    m_pendingComponentPlace = created; m_assetRefresh = true;
                } else TG_LOG_ERROR(ui::Tr("大気散乱スカイを作成できませんでした", "Could not create the atmospheric sky"));
            }
            if (ImGui::MenuItem(ui::Tr("読み込む…", "Load…"))) {
                const auto selected = ShowOpenFileDialog(ui::Tr(L"大気散乱スカイを読み込む", L"Load Atmospheric Sky"), {{ui::Tr(L"大気散乱スカイ", L"Atmospheric Sky"), L"*.tgatmosphere"}});
                if (!selected.empty()) m_pendingComponentPlace = selected;
            }
            if (ImGui::MenuItem(ui::Tr("アセットブラウザで表示", "Show in Asset Browser"), nullptr, false, !path.empty())) m_pendingAssetReveal = path;
            ImGui::EndPopup();
        }
        unsavedControls(atmosphereDirty, 2, m_sceneAtmosphere.is_null()
                                                ? ui::Tr("スカイのアセットを作り、シーン本体と一緒に保存する",
                                                         "Create the sky asset and save it with the scene")
                                                : ui::Tr("大気散乱スカイのファイルだけを保存する",
                                                         "Save only the atmospheric sky file"));
    }
    graphEntry(1);
    ImGui::EndDisabled();
    if ((m_sceneDirty & kDirtyShared) && !previewing) {
        ui::HintText("%s", ui::Tr("マテリアル・モデルに未保存の変更があります（Ctrl+S でまとめて保存）。",
                                  "Materials or models have unsaved changes (Ctrl+S saves them all)."));
    }
    ui::HintText("%s", ui::Tr("編集は保存するまでファイルへ書き込まれません。Ctrl+S で変更のある項目をまとめて保存します。",
                              "Edits are not written to files until saved. Ctrl+S saves every changed item."));
    ImGui::End();
}

void Application::DrawGraphPanel() {
    // グラフエディタ。メインウィンドウ（シーン全体を見る場所）とは別の、OS のウィンドウとして出す。
    const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowSize(ImVec2(ui::Scaled(1280.0f), ui::Scaled(760.0f)), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(mainViewport->Pos.x + ui::Scaled(120.0f), mainViewport->Pos.y + ui::Scaled(90.0f)),
                            ImGuiCond_FirstUseEver);
    if (!Headless()) {
        // メインウィンドウに重なっていても別ウィンドウにする（別のモニタへ動かせる）。
        // 撮影のときはメインのバックバッファに写るよう、メインウィンドウの中に描く。
        ImGuiWindowClass windowClass;
        windowClass.ViewportFlagsOverrideSet = ImGuiViewportFlags_NoAutoMerge;
        // タスクバーにこのウィンドウのボタンを出す（ユーザー指定 2026-12-20。メインウィンドウの後ろへ回ったときに
        // 探せるように）。メインウィンドウの持ち物にもしない（持ち物はタスクバーに出ない）。
        windowClass.ViewportFlagsOverrideClear = ImGuiViewportFlags_NoTaskBarIcon;
        windowClass.ParentViewportId = 0;
        ImGui::SetNextWindowClass(&windowClass);
    }
    if (m_graphEditorFocus) {
        ImGui::SetNextWindowFocus();
        m_graphEditorFocus = false;
    }
    // パネルの余白は取らない。グラフとプロパティを 1 本の線で区切り、繋がった 1 枚に見せる
    // （グラフのキャンバスがパネルの端まで届く）。文字や行を置く所だけ、元の余白ぶん字下げする。
    const ImVec2 panelPadding = ImGui::GetStyle().WindowPadding;
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const bool panelOpen = ImGui::Begin(ui::Tr("グラフエディタ###GraphEditor", "Graph Editor###GraphEditor"),
                                        &m_showGraphEditor,
                                        // 撮影のときは保存した位置を使わない（別のモニタへ動かしてあると、メインの
                                        // バックバッファに写らない）。既定の位置でメインウィンドウの中に出し、位置も保存しない。
                                        ImGuiWindowFlags_NoCollapse |
                                            (Headless() ? ImGuiWindowFlags_NoSavedSettings : ImGuiWindowFlags_None));
    ImGui::PopStyleVar();
    if (!panelOpen) {
        ImGui::End();
        return;
    }
    // 別ウィンドウか、メインウィンドウの中（ドッキング中）かが変わったら記録する。
    if (const bool separate = ImGui::GetWindowViewport() != mainViewport; separate != m_graphEditorSeparate) {
        m_graphEditorSeparate = separate;
        TG_LOG_INFO(separate ? ui::Tr("グラフエディタを別ウィンドウで表示しました", "Showing the graph editor in a separate window")
                             : ui::Tr("グラフエディタをメインウィンドウの中に表示しました", "Showing the graph editor inside the main window"));
    }

    if (m_componentPreview >= 0) {
        ImGui::Indent(panelPadding.x);
        if (DetachedTerrain())
            ui::HintText("%s: %s%s", ui::Tr("シーンに置いていない地形グラフを編集中（シーンには反映されません）",
                                            "Editing a terrain graph that is not placed in the scene (the scene is not affected)"),
                         ToUtf8Display(m_componentPreviewPath.filename()).c_str(),
                         IsAssetDirty(m_componentPreviewPath) ? ui::Tr("（未保存）", " (unsaved)") : "");
        else
            ui::HintText("%s", ui::Tr("未配置のアセットをシーン内で一時プレビュー中",
                                      "Temporarily previewing an unplaced asset in the scene"));
        if (ui::Button(ui::Tr("保存", "Save"))) RequestSaveProject(false);
        ImGui::SameLine();
        if (ui::Button(ui::Tr("元を保存して配置", "Save and Place"), ui::kWideButtonWidth)) m_pendingPreviewFinish = 1;
        ImGui::SameLine();
        if (ui::Button(DetachedTerrain() ? ui::Tr("破棄して閉じる", "Discard & Close") : ui::Tr("破棄して戻る", "Discard & Return"),
                       ui::kWideButtonWidth)) m_pendingPreviewFinish = 2;
        ImGui::Unindent(panelPadding.x);
    }
    if (m_sceneComponents.is_array()) {
        // 編集するグラフはタブで選ぶ（選ばれているタブが「いま編集中」の表示を兼ねる）。
        // 中身はタブの中に描かず、下の区画が編集対象に合わせて切り替わる。
        ImGui::BeginDisabled(m_componentPreview >= 0);
        if (ImGui::BeginTabBar("graphComponentTabs")) {
            // タブは選択を持つので、### 以降を言語によらない固定の ID にする。
            static const ui::LocalizedText kTabNames[2] = {
                {"地形グラフ###TerrainGraphTab", "Terrain Graph###TerrainGraphTab"},
                {"雲グラフ###CloudGraphTab", "Cloud Graph###CloudGraphTab"},
            };
            // シーン階層などから編集対象が変わったときは、タブの側を選び直す。
            const bool reselect = (m_graphTabShown != m_editComponent);
            int shown = -1;
            for (int component = 0; component < 2; ++component) {
                const ImGuiTabItemFlags flags = (reselect && component == m_editComponent)
                    ? ImGuiTabItemFlags_SetSelected : ImGuiTabItemFlags_None;
                if (ImGui::BeginTabItem(kTabNames[component].Get(), nullptr, flags)) {
                    shown = component;
                    ImGui::EndTabItem();
                }
            }
            if (shown == m_editComponent) {
                m_graphTabShown = m_editComponent;
            } else if (!reselect && shown >= 0) {
                OpenComponentEditor(shown);  // タブをクリックした
            }
            ui::DrawCurrentTabBarBorder();
            ImGui::EndTabBar();
        }
        ImGui::EndDisabled();
    }
    if (const size_t cycleCount = GraphCycleNodes().size(); cycleCount > 0) {
        ImGui::Indent(panelPadding.x);
        ImGui::PushStyleColor(ImGuiCol_Text, ui::ErrorColor());
        ImGui::TextWrapped(ui::Tr("接続が循環しています（%zu 個のノード）。赤枠のノードの間の接続を 1 本外してください",
                                  "The connections form a cycle (%zu nodes). Remove one connection between the red-framed nodes"),
                           cycleCount);
        ImGui::PopStyleColor();
        ImGui::Unindent(panelPadding.x);
    }

    // 上の行（タブなど）とグラフの間は詰める。
    const float itemSpacingY = ImGui::GetStyle().ItemSpacing.y;
    if (ImGui::GetCursorPosY() > ImGui::GetCursorStartPos().y) ImGui::SetCursorPosY(ImGui::GetCursorPosY() - itemSpacingY);

    // 横に広い枠（下の帯など）へ置いたときは左右に割る（左がグラフ、右がプロパティ）。
    // 縦長の枠（右カラム）では上下のまま。プロパティは幅を取るので、狭い枠を左右に割ると成立しない。
    // 境界は余白なしの 1 本の線（ui::FlushSplitter）。グラフは線にぴったり付く。
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float minEditorWidth = ui::Scaled(320.0f);
    const float minPropertyWidth = ui::Scaled(280.0f);
    const float usableWidth = available.x - ui::Scaled(ui::kSplitterGrabWidth);
    const bool sideBySide =
        usableWidth >= minEditorWidth + minPropertyWidth && available.x > available.y * 1.2f;
    // 上の区画（ビューポート / チャンネル）を描く。高さは設定に覚える。小さくすると畳む。
    // グラフとの境界は線 1 本ぶんだけ空け、掴む帯はグラフを描いた後に重ねる（viewSplitter）。
    ImVec2 viewLineStart(0.0f, 0.0f);
    const auto viewArea = [&](float width, float maxHeight) {
        const float tabHeight = ImGui::GetFrameHeight();
        float viewHeight = std::clamp(ui::Scaled(m_settings.Ui().graphViewportHeight), tabHeight, std::max(tabHeight, maxHeight));
        ImGui::BeginChild("graphViewArea", ImVec2(width, viewHeight), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        DrawEditorViewArea(width, viewHeight);
        ImGui::EndChild();
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - itemSpacingY);
        viewLineStart = ImGui::GetCursorScreenPos();
        ImGui::Dummy(ImVec2(width, ui::Scaled(1.0f)));
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - itemSpacingY);
    };
    const auto viewSplitter = [&](float width, float maxHeight) {
        const float tabHeight = ImGui::GetFrameHeight();
        float viewHeight = std::clamp(ui::Scaled(m_settings.Ui().graphViewportHeight), tabHeight, std::max(tabHeight, maxHeight));
        const float previousHeight = viewHeight;
        const bool released = ui::OverlaySplitter("graphViewSplitter", false, &viewHeight, tabHeight,
                                                  std::max(tabHeight, maxHeight), width, viewLineStart);
        if (viewHeight != previousHeight) m_settings.Ui().graphViewportHeight = viewHeight / std::max(ui::Scaled(1.0f), 0.01f);
        if (released) m_settings.Save();
    };
    if (sideBySide) {
        const float propertyWidth = std::clamp(ui::Scaled(m_settings.Ui().graphPropertyWidth),
                                               minPropertyWidth, usableWidth - minEditorWidth);
        float editorWidth = usableWidth - propertyWidth;
        // 左の列: 上にビューポート、下にグラフ。
        ImGui::BeginChild("graphLeftColumn", ImVec2(editorWidth, available.y), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
        viewArea(editorWidth, available.y - ui::Scaled(160.0f));
        ImGui::BeginChild("graphEditorPane", ImVec2(editorWidth, 0.0f));
        DrawGraphEditor();
        ImGui::EndChild();
        viewSplitter(editorWidth, available.y - ui::Scaled(160.0f));
        ImGui::EndChild();

        ImGui::SameLine(0.0f, 0.0f);
        const float previousWidth = editorWidth;
        const bool released = ui::FlushSplitter("graphSplitterSide", true, &editorWidth, minEditorWidth,
                                                usableWidth - minPropertyWidth, available.y);
        if (editorWidth != previousWidth) {
            m_settings.Ui().graphPropertyWidth = (usableWidth - editorWidth) / ui::Scaled(1.0f);
        }
        if (released) m_settings.Save();
        ImGui::SameLine(0.0f, 0.0f);
    } else {
        // 縦長の枠では、上からビューポート・グラフ・プロパティを積む。
        viewArea(available.x, available.y - ui::Scaled(280.0f));
        const float remaining = ImGui::GetContentRegionAvail().y;
        const float maxHeight = std::max(ui::Scaled(160.0f), remaining - ui::Scaled(120.0f));
        float editorHeight = std::min(ui::Scaled(m_graphEditorHeight), maxHeight);
        ImGui::BeginChild("graphEditorPane", ImVec2(0.0f, editorHeight));
        DrawGraphEditor();
        ImGui::EndChild();
        {
            // 掴む帯を重ねたら、カーソルをグラフの下へ戻す（後ろに境界とプロパティが続く）。
            const ImVec2 afterEditor = ImGui::GetCursorScreenPos();
            viewSplitter(available.x, available.y - ui::Scaled(280.0f));
            ImGui::SetCursorScreenPos(afterEditor);
        }

        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - itemSpacingY);
        ui::FlushSplitter("graphSplitter", false, &editorHeight, ui::Scaled(160.0f), maxHeight, available.x);
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() - itemSpacingY);
        m_graphEditorHeight = editorHeight / std::max(ui::Scaled(1.0f), 0.01f);
    }

    // プロパティの中は元の余白で並べる（パネルの余白を消したぶんを、この区画の内側で取る）。
    // 地はプレビュー設定などのウィンドウと同じ（WindowBg）にする（ユーザー指定 2026-11-24）。
    // 子領域の既定（ChildBg）だと一段明るく、ほかのプロパティの窓と色が揃わない。
    // 色は BeginChild の時点で読まれるので、すぐ戻す（中の子領域は既定の色のまま）。
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, panelPadding);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ImGui::GetStyleColorVec4(ImGuiCol_WindowBg));
    ImGui::BeginChild("graphPropertyPane", ImVec2(0.0f, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();

    // 枠（グループ）を 1 つだけ選んでいるときは、その名前を出す。
    if (m_selectedGraphNode == 0 && m_selectedGraphGroup != 0) {
        for (graph::NodeGroup& group : m_graph.MutableGroups()) {
            if (group.id != m_selectedGraphGroup) continue;
            ui::SectionHeader(ui::Tr("グループ", "Group"),
                              ui::Tr("ダブルクリックで畳む / 開く。"
                              "枠の中にあるノードがこのグループの中身。見出しを掴むと中のノードごと動き、縁を掴むと大きさが変わる。"
                              "Delete で枠だけを消す（中のノードは残る）。評価には影響しない",
                              "Double-click to collapse / expand. "
                              "Nodes inside the frame belong to this group. Drag the title to move it with its nodes, "
                              "drag the edges to resize. "
                              "Delete removes only the frame (the nodes stay). No effect on evaluation"));
            if (ui::BeginPropertyTable("graphGroupRows")) {
                char name[128] = {};
                std::snprintf(name, sizeof(name), "%s", group.name.c_str());
                if (ui::PropertyTextInput(ui::Tr("名前", "Name"), name, sizeof(name),
                                          ui::Tr("枠の見出しに出す名前", "Name shown in the frame's title"))) {
                    group.name = name;
                    MarkDocumentChanged(false);
                }
                bool collapsed = group.collapsed;
                if (ui::PropertyBool(ui::Tr("畳む", "Collapse"), &collapsed, false,
                                     ui::Tr("中のノードを隠し、外と繋がるピンだけを持つ 1 個のノードにする。"
                                            "枠のダブルクリックでも切り替わる",
                                            "Hides the nodes inside and turns the group into one node with only the pins "
                                            "connected outside. Double-clicking the frame also toggles it"))) {
                    ToggleGraphGroupCollapsed(group.id);
                }
                ui::EndPropertyTable();
            }
        }
    }

    graph::Node* selected = m_graph.FindMutableNode(m_selectedGraphNode);
    // ノードの名前と、その横の「?」に説明（NodeHelpText）。説明の行を取らない。
    if (selected != nullptr) {
        const std::string help = NodeHelpText(*selected);
        ImGui::TextUnformatted(NodeDisplayName(*selected));
        if (!help.empty()) {
            ImGui::SameLine();
            ui::HelpMarker(help.c_str());
        }
    }
    // メモはどの種類のノードにも共通。評価には使わないので、確定しても再評価しない。
    if (selected != nullptr && ui::BeginPropertyTable("graphNodeNote")) {
        if (ui::PropertyTextMultiline(ui::Tr("メモ", "Note"), selected->note, 3,
                                      ui::Tr("なぜこのノードを置いたか、などのメモ。ノードビューに表示する"
                                             "（評価には影響しない）。欄の外をクリックで確定",
                                             "A note such as why this node is here. Shown in the node view "
                                             "(no effect on evaluation). Click outside the field to confirm"))) {
            MarkDocumentChanged(false);
        }
        ui::EndPropertyTable();
    }
    DrawNodeProperties(selected);
    ImGui::EndChild();

    ImGui::End();
}

bool Application::DrawModelSlotRow(const char* label, uint64_t& model, graph::GraphId nodeId, size_t choice) {
    bool changed = false;
    const renderer::ModelAsset* current = nullptr;
    for (const auto& asset : m_models) if (asset.id == model) current = &asset;
    const auto pathOf = [](const renderer::ModelAsset& asset) { return asset.assetPath.empty() ? asset.path : asset.assetPath; };
    const float thumbnailSize = ui::Scaled(40.0f);
    ui::PropertyLabel(label);
    // 割り当ててあるモデルのサムネイル（マテリアルの行と同じ並び）。
    const float rowY = ImGui::GetCursorPosY();
    ui::ThumbnailImage(current ? AssetThumbnailHandle(pathOf(*current)) : ImTextureID{}, thumbnailSize);
    ImGui::SameLine();
    ImGui::SetCursorPosY(rowY + (thumbnailSize - ImGui::GetFrameHeight()) * 0.5f);
    ImGui::SetNextItemWidth(AssetReferenceWidth(std::min(ui::Scaled(ui::kComboMaxWidth), ImGui::GetContentRegionAvail().x)));
    if (ImGui::BeginCombo("##model", current ? current->name.c_str()
                                             : (model ? ui::Tr("見つからないモデル", "Missing Model") : ui::Tr("未指定", "(None)")))) {
        ui::ComboFilterInput();
        // 絞り込み中は「未指定」を出さない。
        if (!ui::ComboFilterActive() && ImGui::Selectable(ui::Tr("未指定", "(None)"), model == 0)) { model = 0; changed = true; }
        // サムネイルと名前の行。行全体をサムネイルの高さの Selectable にして、その上へ画像と名前を描く。
        // 画面の外の行はサムネイルを頼まない（作るのは 1 フレームに 1 枚なので、見えているものを優先する）。
        const auto row = [&](const char* id, const std::filesystem::path& path, const char* name, const char* folder, bool picked) {
            ImGui::PushID(id);
            const ImVec2 rowPos = ImGui::GetCursorPos();
            const bool visible = ImGui::IsRectVisible(ImVec2(thumbnailSize, thumbnailSize));
            const bool clicked = ImGui::Selectable("##item", picked, ImGuiSelectableFlags_None, ImVec2(0.0f, thumbnailSize));
            const ImVec2 nextPos = ImGui::GetCursorPos();
            ImGui::SetCursorPos(rowPos);
            ui::ThumbnailImage(visible ? AssetThumbnailHandle(path) : ImTextureID{}, thumbnailSize);
            ImGui::SameLine();
            const float textY = rowPos.y + (thumbnailSize - ImGui::GetTextLineHeight()) * 0.5f;
            ImGui::SetCursorPosY(textY);
            ImGui::TextUnformatted(name);
            if (folder != nullptr && folder[0] != '\0') {
                ImGui::SameLine();
                ImGui::SetCursorPosY(textY);
                ImGui::TextDisabled("%s", folder);
            }
            ImGui::SetCursorPos(nextPos);
            ImGui::PopID();
            return clicked;
        };
        for (const auto& asset : m_models) {
            if (!ui::ComboFilterPass(asset.name)) continue;
            if (row(std::to_string(asset.id).c_str(), pathOf(asset), asset.name.c_str(), nullptr, asset.id == model)) {
                model = asset.id; changed = true;
            }
        }
        // プロジェクト内の未読み込みモデルも選べる。読み込みは描画の外で行う。
        for (const auto& path : DropdownFiles(L".tgmodel")) {
            if (std::any_of(m_models.begin(), m_models.end(), [&](const auto& asset) { return AssetSlotPathMatches(asset.assetPath, path); })) continue;
            const auto relative = ToUtf8Display(path.lexically_relative(m_workspace.Root()));
            if (!ui::ComboFilterPass(relative)) continue;
            const auto name = ToUtf8Display(path.stem());
            const auto folder = ToUtf8Display(path.parent_path().lexically_relative(m_workspace.Root()));
            if (row(relative.c_str(), path, name.c_str(), folder.c_str(), false)) {
                m_pendingScatterModel = path;
                m_pendingScatterNode = nodeId;
                m_pendingScatterChoice = choice;
            }
        }
        ImGui::Dummy(ImVec2(0, 0));  // SetCursorPos で戻した最終行の領域を確定。
        ImGui::EndCombo();
    }
    DrawAssetSourceButton(current ? pathOf(*current) : std::filesystem::path{}, m_pendingAssetReveal);
    ui::PropertyEnd();
    return changed;
}

// 選択したノードの説明。グラフのパネルでノード名の横の「?」に載せる（行を取らない）。
// 繋ぎ方・出力の意味・注意を書く。ここに無い種類は、定義の一文（追加メニューと同じ）を出す。
std::string Application::NodeHelpText(const graph::Node& node) const {
    std::string usage;
    switch (node.kind) {
        case graph::NodeKind::Mountain:
            usage = ui::Tr("画像なしで地形を生成する。Result を侵食・Surface・Output へ接続する",
                           "Generates terrain without an image. Connect Result to erosion, Surface, or Output");
            break;
        case graph::NodeKind::MaskImage:
            usage = ui::Tr("レイヤーの Mask 入力へ繋ぐと、白い所にだけそのレイヤーが乗る。"
                           "効き方（係数 / カーブ / レベル）はレイヤー側で決める",
                           "Connect to a layer's Mask input to apply that layer only where the mask is white. The layer decides how it applies (factor / curve / levels)");
            break;
        case graph::NodeKind::MaskNoise:
            usage = ui::Tr("下地に依らないノイズをマスクにする。"
                           "周波数は整数へ丸めて使うので、出力は必ずタイルする",
                           "Turns noise independent of the base into a mask. Frequencies are rounded to integers, so the output always tiles");
            break;
        case graph::NodeKind::MaskFlowline:
            usage = ui::Tr("Base の地形に沿って粒子を流し、通った場所をマスクにする。地形の高さは変えない。"
                           "Source は発生範囲と強さ、Outflow は途中で流れを弱める範囲を指定する",
                           "Flows particles over the Base terrain and masks where they pass. The terrain height is unchanged. Source sets where and how strongly they spawn; Outflow sets where the flow weakens along the way");
            break;
        case graph::NodeKind::WindField:
            usage = ui::Tr("Base の地形の周囲の風を粗い 3D 格子で近似する。Speed は地表から鉛直半セル上の風速、"
                           "Spindrift は風下の稜線で風速がしきい値を"
                           "超える所。Wind は 3D の速度場で、今は繋ぐ先がない。Spindrift を Snow Plume の Source に繋ぐと雪煙になる。"
                           "矢印の根元は風を取得した位置、向きは空中の風向、長さは風速（入力風速の 2 倍で頭打ち）。"
                           "斜面に沿う流れや粒子の軌跡ではない。最後に評価した風を表示する"
                           "（Speed か Spindrift の接続が必要）",
                           "Approximates the wind around the Base terrain on a coarse 3D grid. Speed is the wind speed half a cell above the ground; Spindrift is where the wind exceeds the threshold on leeward ridges. Wind is the 3D velocity field and has nothing to connect to yet. Connect Spindrift to a Snow Plume's Source for blowing snow. Arrows start where the wind was sampled, point in the wind direction aloft, and their length is the speed (capped at 2x the input speed). They are not flow along slopes or particle paths. Shows the last evaluated wind (needs Speed or Spindrift connected)");
            break;
        case graph::NodeKind::MaskFluvial:
            usage = ui::Tr("下地の高さから水の集まる所（川筋）を作る。"
                           "Base にどこまでのハイトを使うかを繋ぐ",
                           "Builds where water collects (channels) from the base height. Connect the height to use to Base");
            break;
        case graph::NodeKind::MaskHeight:
            usage = ui::Tr("下地の標高帯（m）をマスクにする。"
                           "0 m は地形の一番低い所で、標高差 m が一番高い所。"
                           "Base にどこまでのハイトを使うかを繋ぐ",
                           "Masks an elevation band (m) of the base. 0 m is the lowest point of the terrain and the elevation range in m is the highest. Connect the height to use to Base");
            break;
        case graph::NodeKind::MaskSlope:
            usage = ui::Tr("下地の傾斜（角度）をマスクにする。"
                           "Base にどこまでのハイトを使うかを繋ぐ",
                           "Masks the base slope (angle). Connect the height to use to Base");
            break;
        case graph::NodeKind::MaskCurvature:
            usage = ui::Tr("下地の凹凸をマスクにする。周りの平均と比べて、"
                           "高い所（尾根）か低い所（谷）を拾う。"
                           "Base にどこまでのハイトを使うかを繋ぐ",
                           "Masks the base relief. Picks points higher (ridges) or lower (valleys) than the surrounding average. Connect the height to use to Base");
            break;
        case graph::NodeKind::MaskLevels:
            usage = ui::Tr("入力のマスクの黒点 / 白点 / ガンマを整える", "Adjusts the black point / white point / gamma of the input mask");
            break;
        case graph::NodeKind::MaskBlur:
            usage = ui::Tr("入力のマスクをぼかす。境界のギザギザや、"
                           "しきい値で二値になったマスクを馴染ませるのに使う",
                           "Blurs the input mask. Use it to smooth jagged edges or masks made binary by a threshold");
            break;
        case graph::NodeKind::MaskBlend:
            usage = ui::Tr("マスク 2 枚を合成する。片方だけ繋いだときはそれを通す", "Blends two masks. With only one connected, it passes that one through");
            break;
        case graph::NodeKind::MaskPath:
            usage = ui::Tr("Path 入力の線を、点ごとの幅とフェザーでマスクにする。"
                           "形はパスの点が持ち、ここでは調整だけ",
                           "Masks the Path input's lines using each point's width and feather. The points hold the shape; this node only adjusts it");
            break;
        case graph::NodeKind::MaskArea:
            usage = ui::Tr("Path 入力の閉じた鎖を多角形とみなし、内側を 1 にする。"
                           "輪の中に輪を描けば穴になる。開いた鎖と点ごとの幅は読まない",
                           "Treats the Path input's closed chains as polygons and sets their inside to 1. A loop inside a loop makes a hole. Open chains and point widths are ignored");
            break;
        case graph::NodeKind::MaskMesh:
            usage = ui::Tr("Mesh 入力（Road Mesh か Shoulder）のメッシュを地形平面へ投影し、三角形の内側を 1 にする。"
                           "鎖のどこに繋いでも路面と路肩をまとめた足跡になる。反転して Model Scatter のマスクに掛けると、"
                           "道路の上に植生が生えなくなる",
                           "Projects the Mesh input (Road Mesh or Shoulder) onto the terrain plane and sets the inside of its triangles to 1. Wherever it connects in the chain, the footprint covers both road surface and shoulders. Invert it and use it as a Model Scatter mask to keep vegetation off the road");
            break;
        case graph::NodeKind::Sediment:
            usage = ui::Tr("重力で土砂を再分配する。谷底に厚く積もり、尾根は痩せる。"
                           "Emission 入力で供給する場所を絞れる（「地形を土砂にする」を切り、"
                           "粘性を下げると、注ぎ口から流した液体になる）。"
                           "Mask 出力は積もった厚みなので、堆積した所へ別のマテリアルを乗せられる",
                           "Redistributes sediment by gravity. It piles up in valley floors and thins the ridges. "
                           "The Emission input limits where it is supplied (turn off Convert Terrain "
                           "and lower Viscosity to get liquid poured from a spout). "
                           "The Mask output is the deposited thickness, so you can put another material on the deposits");
            break;
        case graph::NodeKind::MeanderingRivers:
            usage = ui::Tr("Base に地形、Path に上流から下流へ向く開いた線を接続する。"
                           "分岐・閉じた線・途中で向きが反転する線には対応しない。"
                           "Result は地形、River は河床の範囲。水面は生成しない。",
                           "Connect the terrain to Base and an open line running from upstream to downstream to Path. "
                           "Branches, closed lines, and lines that reverse direction are not supported. "
                           "Result is the terrain and River is the riverbed area. No water surface is generated.");
            break;
        case graph::NodeKind::Lake:
            usage = ui::Tr("窪みに水を溜めて水面の高さへ変形する。Lake は湖の範囲、Depth は水深（m）、"
                           "Water Level は周囲へ延長した水位（Height と同じ 0〜1 基準）。"
                           "「水を描く」が入なら、水の色・波・波打ち際はこのノードが付ける。"
                           "波の大きさや波打ち際の細かい設定は Sea のものを使う（Sea が無ければ既定）",
                           "Pools water in basins and raises the terrain to the water surface. Lake is the lake area, Depth is the water depth (m), "
                           "Water Level is the water level extended outward (same 0-1 scale as Height). "
                           "With Paint Water on, this node adds the water color, waves, and shoreline. "
                           "Wave size and detailed shoreline settings come from Sea (defaults if there is no Sea)");
            break;
        case graph::NodeKind::Snow:
            usage = ui::Tr("雪を降らせ、急な雪面から低い所へ滑らせて溜める。"
                           "Mask 入力で降らせる場所を絞れる（Mask Height を繋げば雪線になる。"
                           "滑った雪はマスクの外へも出る）。"
                           "Mask 出力は雪の被覆なので、積もった所へ雪のマテリアルを乗せられる",
                           "Drops snow and lets it slide from steep snow surfaces down to collect in low spots. "
                           "The Mask input limits where it falls (connect Mask Height for a snow line; "
                           "sliding snow can leave the mask). "
                           "The Mask output is the snow coverage, so you can put a snow material where it piled up");
            break;
        case graph::NodeKind::River:
            usage = ui::Tr("川筋から河床を掘り、下流へ単調に下がる水面を張る。盆地は湖になる。"
                           "Water は水面の被覆、Bank は河原（岩・砂利を置く帯）、Depth は水深。"
                           "「水を描く」が切のときは、後ろの Surface で水の色を付ける"
                           "（その Surface はハイトを定数にすること。水面の形は River が決める）。"
                           "水の上に Surface を重ねると、そこは陸として扱い、流れは消える",
                           "Carves a riverbed along the channels and fills it with water that steadily descends downstream. Basins become lakes. "
                           "Water is the water coverage, Bank is the shore (a band for rocks and gravel), Depth is the water depth. "
                           "With Paint Water off, color the water with a later Surface "
                           "(set that Surface's height to a constant; River decides the water shape). "
                           "Where a Surface is layered over the water, it is treated as land and the flow disappears");
            break;
        case graph::NodeKind::Scatter:
            usage = ui::Tr("群生は Points 出力だけに効く。地面に作る形と Mask 出力は親の点だけ",
                           "Clusters only affect the Points output. The ground shape and Mask output use parent points only");
            usage += "\n";
            usage += ui::Tr("Mask 入力で散布する範囲を絞れる（明るい所ほど置かれる）",
                            "The Mask input limits the scatter area (brighter areas get more)");
            usage += "\n";
            usage += ui::Tr("Mask 出力は分布、Unique は個体ごとの乱数。"
                            "高さ 0 のまま Mask だけを使ってもよい",
                            "The Mask output is the distribution; Unique is a random value per instance. "
                            "You can leave Height at 0 and use only the Mask");
            break;
        case graph::NodeKind::RoadGrading:
            usage = ui::Tr("Mesh 入力に Road Mesh / Shoulder か、Model Place の Pad（建物の敷地）を繋ぐ。"
                           "Road は路面や敷地の下（平らな幅まで）、Cut は切土の法面、Fill は盛土の法面。"
                           "Road Path の Base は、この Grading より手前の地形に繋ぐこと"
                           "（均した後の地形に繋ぐと、道路が自分で均した地形を読み直して循環する）",
                           "Connect Road Mesh / Shoulder or a Model Place Pad (building lot) to the Mesh input. "
                           "Road is under the road or pad (out to Flat Width), Cut is the cut embankment, Fill is the fill embankment. "
                           "Connect Road Path's Base to terrain before this Grading "
                           "(connecting it to the graded terrain makes the road re-read its own grading and loop)");
            break;
        case graph::NodeKind::HeightLevels:
            usage = ui::Tr("Mask の白い所だけに効く（黒い所は元の高さのまま）",
                           "Affects only the white areas of the Mask (black areas keep their original height)");
            break;
        case graph::NodeKind::MultiScaleErosion:
            usage = ui::Tr("粗い地形から段階的に谷筋を作る。開始解像度より細かな元の凹凸は再構成される。"
                           "Mask は結果を適用する範囲（白で適用）。",
                           "Builds valleys in stages starting from a coarse terrain. Original detail finer than Start Resolution is reconstructed. "
                           "The Mask is where the result applies (white applies).");
            break;
        case graph::NodeKind::Droplet:
            usage = ui::Tr("水滴を落として斜面を下らせ、運べる量より少なければ削り、多ければ積む"
                           "（terrain-editor の Droplet Erosion）。Flow は水の通った量（谷筋に砂利）、"
                           "Deposit は積もった量（谷底や扇状地に土）。地形の変更は差分で足すので、"
                           "素材の凹凸は壊さない",
                           "Drops droplets that run downhill, eroding when carrying less than capacity and depositing when carrying more "
                           "(terrain-editor's Droplet Erosion). Flow is how much water passed (gravel in valleys), "
                           "Deposit is how much settled (soil on valley floors and fans). Terrain changes are added as a difference, "
                           "so material detail is preserved");
            break;
        case graph::NodeKind::Crumbling:
            usage = ui::Tr("発生源（Emission 入力）の明るい所から岩片を生み、斜面を下らせて積む。"
                           "Mask は岩屑の厚み、Unique は岩片ごとの乱数を出す",
                           "Spawns rock fragments from bright areas of the source (Emission input) and lets them roll downhill and pile up. "
                           "Mask outputs the debris thickness; Unique outputs a random value per fragment");
            break;
        case graph::NodeKind::Blur:
            usage = ui::Tr("下地のハイトをぼかし、ぼかした形から法線を作り直す。"
                           "素材の法線ディテールを載せるなら、このノードより後ろに繋ぐ",
                           "Blurs the base height and rebuilds the normals from the blurred shape. "
                           "To add material normal detail, connect it after this node");
            break;
        case graph::NodeKind::Path:
            usage = ui::Tr("ビューポートで編集する（操作はビューポートの下に出る）。"
                           "地形はプレビュー中のものに沿う。Base に繋いだ地形を見るには、"
                           "このノードをダブルクリック",
                           "Edit in the viewport (the controls are shown at its bottom). "
                           "Points follow the previewed terrain. To see the terrain connected "
                           "to Base, double-click this node");
            break;
        case graph::NodeKind::RoadPath:
            usage = ui::Tr("ビューポートで編集する（操作はビューポートの下に出る）。"
                           "地形はプレビュー中のものに沿う。Base に繋いだ地形を見るには、"
                           "このノードをダブルクリック",
                           "Edit in the viewport (the controls are shown at its bottom). "
                           "Points follow the previewed terrain. To see the terrain connected "
                           "to Base, double-click this node");
            break;
        case graph::NodeKind::CloudMerge:
            usage = ui::Tr("接続した形状を同じ座標で統合します。接続すると次の空き入力が増えます。同じ形状の重複接続は1回だけ。入れ子の滑らかさは最大値を全体へ適用します。", "Merges the connected shapes in the same coordinates. Connecting adds the next free input. Duplicate connections of the same shape count once. For nested merges, the largest smoothness applies to all.");
            break;
        case graph::NodeKind::CloudWeatherLayer:
            usage = ui::Tr("雲量と雲種のマップで広域の雲層を作ります。Coverage / Type にマスクを接続すると場所ごとに変わり、未接続はスライダーの値を全域に使います。Volume を Cloud Output へ接続。", "Builds a wide cloud layer from coverage and cloud type maps. Connecting masks to Coverage / Type varies them by location; unconnected inputs use the slider value everywhere. Connect Volume to Cloud Output.");
            break;
        case graph::NodeKind::CloudShapeGenerate:
            usage = ui::Tr("単独の積雲を球の集合として生成。Shape を Cloud Replicate / Cloud Merge / Cloud Noise へ接続します。", "Generates a single cumulus as a set of spheres. Connect Shape to Cloud Replicate / Cloud Merge / Cloud Noise.");
            break;
        case graph::NodeKind::CloudMapGenerate:
            usage = ui::Tr("近傍点を結ぶ線から雲底と上向きの球列を生成。Shape を Cloud Replicate または Cloud Noise へ接続します。", "Generates cloud bases and upward sphere columns from lines joining nearby points. Connect Shape to Cloud Replicate or Cloud Noise.");
            break;
        case graph::NodeKind::CloudAnimation:
            usage = ui::Tr("Cloud Noise → Cloud Animation → Cloud Output と接続します。指定範囲の雲を水平に循環させます。範囲外の元形状は使いません。", "Connect Cloud Noise → Cloud Animation → Cloud Output. Cycles clouds horizontally within the range. Source shapes outside the range are not used.");
            usage += "\n";
            usage += ui::Tr("高さは入力の雲を維持します。複数接続時は出力に近い Animation の設定を使います。再生位置は保存しません。", "Keeps the input clouds' heights. With several connected, the Animation nearest the output wins. The playback position is not saved.");
            break;
        case graph::NodeKind::CloudTransform:
            usage = ui::Tr("Shape を接続すると、形状全体を移動できます。軸を左ドラッグで移動、Esc で取消。Alt + ドラッグは視点操作です。", "Connect Shape to move the whole shape. Left-drag an axis to move, Esc to cancel. Alt + drag controls the view.");
            break;
        case graph::NodeKind::CloudNoise:
            usage = ui::Tr("形状を一体にしてノイズと密度を評価します。Volume をCloud Output へ接続。", "Combines the shapes into one and evaluates noise and density. Connect Volume to Cloud Output.");
            break;
        case graph::NodeKind::Cloud:
            usage = ui::Tr("Volume をCloud Output へ接続して表示。太陽と照明はライティング設定を共有します", "Connect Volume to Cloud Output to display. Sun and lighting are shared with the lighting settings");
            break;
        case graph::NodeKind::CloudLayer:
            usage = ui::Tr("Distribution にマスクを接続：白に雲、黒は空。未接続は全面。マスク全体を雲層の範囲に割り当てます", "Connect a mask to Distribution: clouds where white, clear sky where black. Unconnected covers everywhere. Maps the whole mask to the cloud layer range");
            usage += "\n";
            usage += ui::Tr("Volume をCloud Output へ接続して表示。太陽と照明はライティング設定を共有します", "Connect Volume to Cloud Output to display. Sun and lighting are shared with the lighting settings");
            break;
        case graph::NodeKind::SnowPlume:
            usage = ui::Tr("Source のマスクが強い所から、風下へ半透明の帯を伸ばして雪煙を描く。"
                           "Wind Field の Spindrift を繋ぐと、稜線の風下から出て Wind Field の風に流れる。"
                           "ビューポートだけの表示で、合成結果や書き出しには入らない",
                           "Draws blowing snow as translucent ribbons stretching downwind from where the Source mask is strong. With a Wind Field's Spindrift connected, they start on the lee of ridges and follow the Wind Field. Viewport only; not included in the composite or exports");
            break;
        case graph::NodeKind::ModelScatter:
            usage = ui::Tr("Crumbling の Points を接続し、Instances をModel Outputへ接続します", "Connect Crumbling's Points, and connect Instances to Model Output");
            break;
        case graph::NodeKind::ModelPlace:
            usage = ui::Tr("建物などのモデルを 1 つずつ置く。Instances を Model Output（Model Merge を挟める）へ、"
                           "Pad（敷地）を Grading / Mask Mesh の Mesh へ繋ぐ",
                           "Places models such as buildings one by one. Connect Instances to Model Output (Model Merge can go in between), and Pad to the Mesh input of Grading / Mask Mesh");
            break;
        case graph::NodeKind::ModelMerge:
            usage = ui::Tr("複数のInstancesをまとめます。接続すると入力が増え、各Model Scatterの設定を保持します", "Combines several Instances. Connecting adds inputs, and each Model Scatter keeps its settings");
            break;
        case graph::NodeKind::ModelOutput:
            usage = ui::Tr("Model Scatter / Model Place / Model Merge のInstancesを接続します。ハイトマップとは独立してモデルを描画します", "Connect Instances from Model Scatter / Model Place / Model Merge. Models are drawn independently of the heightmap");
            break;
        case graph::NodeKind::Terrain:
            usage = ui::Tr("地形グラフの Output に繋いだ結果を Result に出します。Mask Slope / Mask Height などの "
                           "Base に繋ぐと、雲グラフのマスクを実際の地形から作れます",
                           "Outputs what is connected to the terrain graph's Output as Result. Connect it to the Base of Mask Slope / Mask Height and so on to build cloud graph masks from the actual terrain");
            break;
        case graph::NodeKind::CloudOutput:
            usage = ui::Tr("Cloud Noise の Volume を接続して表示します。Cloud Animation を挟むと移動できます。未接続なら雲は表示しません", "Connect Cloud Noise's Volume to display it. Insert Cloud Animation to move clouds. Nothing is shown when unconnected");
            usage += "\n";
            usage += ui::Tr("保存済みの Cloud / Cloud Layer (Legacy) も引き続き表示できます", "Saved Cloud / Cloud Layer (Legacy) nodes still display");
            break;
        case graph::NodeKind::Output:
            usage = ui::Tr("出力ノード。「マテリアル」へ繋いだチェーンがプレビューになる", "Output node. The chain connected to \"Material\" is previewed");
            break;
        default:
            break;
    }
    if (usage.empty()) {
        if (const graph::NodeDefinition* definition = graph::FindNodeDefinition(node.kind)) {
            usage = definition->description.Get();
        }
    }
    return usage;
}

// 選択したノードの設定の行。グラフのパネルのほか、ノードカタログと評価のレポートが
// ノードの複製を渡して描き、行の範囲と既定値を記録する（ui::SetPropertyRecorder）。
void Application::DrawNodeProperties(graph::Node* selected) {
    if (selected == nullptr) {
        ui::HintText("%s", ui::Tr("ノードを選ぶと設定が出る。背景の右クリックで追加、"
                                  "ピンをドラッグして接続、Ctrl+C / Ctrl+V でコピー",
                                  "Select a node to see its settings. Right-click the background to add, "
                                  "drag pins to connect, Ctrl+C / Ctrl+V to copy"));
    } else if (auto* settings = std::get_if<graph::LayerNodeSettings>(&selected->settings)) {
        bool changed = false;
        if (ui::BeginPropertyTable("graphNodeBasicRows")) {
            changed |= ui::PropertyBool(ui::Tr("有効", "Enabled"), &settings->layer.enabled, true,
                                        ui::Tr("無効にすると合成から外れる", "When disabled, left out of the blend"));
            ui::EndPropertyTable();
        }
        // 「下地」入力が繋がっていないノードは一番下のレイヤー扱い。
        // ソース（ハイトマップ）はそもそも入力を持たないので常にこちら。
        const bool isBase =
            selected->inputs.empty() ||
            m_graph.FindUpstreamNodeForPin(selected->inputs.front().id) == nullptr;
        const bool isSource = graph::IsSourceNodeKind(selected->kind);
        // Mask 入力にノードが繋がっていれば、マスクの出どころはそちら。
        bool maskFromNode = false;
        for (const graph::Pin& pin : selected->inputs) {
            if (pin.valueType == graph::ValueType::Mask &&
                m_graph.FindUpstreamNodeForPin(pin.id) != nullptr) {
                maskFromNode = true;
            }
        }
        if (selected->kind == graph::NodeKind::MeanderingRivers) {
            const auto* source = m_graph.FindUpstreamNodeForPin(selected->inputs[1].id);
            const auto* path = source ? std::get_if<graph::PathNodeSettings>(&source->settings) : nullptr;
            const auto* scale = m_graph.FindChainScale(selected->id);
            const auto& p = settings->layer.meanderingRivers;
            if (!path || graph::BuildMeanderPoints(path->path,
                scale ? scale->sizeMeters : graph::TerrainScale{}.sizeMeters,
                p.riverWidth * p.meanderScale * 2.0f).empty()) {
                ui::HintText("%s", ui::Tr("有効な川筋がないため地形は変わらず、River は空になる。"
                    "独立した開いた Path を矢印が揃う向きで接続する（合計 2048 標本まで）。",
                    "No valid channel, so the terrain is unchanged and River is empty. "
                    "Connect separate open Paths with their arrows facing the same way (up to 2048 samples in total)."));
            }
        }
        // Surface の UV Path に Path が繋がっていれば、帯の座標で貼る設定を出す。
        bool pathUvConnected = false;
        if (selected->kind == graph::NodeKind::Surface) {
            for (const graph::Pin& pin : selected->inputs) {
                if (pin.valueType == graph::ValueType::Path &&
                    m_graph.FindUpstreamNodeForPin(pin.id) != nullptr) {
                    pathUvConnected = true;
                }
            }
        }
        const bool isMountain = selected->kind == graph::NodeKind::Mountain;
        if (isMountain) {
            auto& p = settings->mountain;
            const compositor::MountainParams defaults;
            ui::SectionHeader(ui::Tr("山岳地形", "Mountain Terrain"));
            if (ui::BeginPropertyTable("mountainRows", ui::Tr("山並みの方向", "Range Elongation"))) {
                changed |= ui::PropertyFloat(ui::Tr("山の間隔", "Spacing"), &p.spacing, 50.0f, 16000.0f, defaults.spacing,
                    ui::Tr("起伏の基準となる長さ。大きくすると山の数が減る",
                           "Base length of the relief. Larger means fewer mountains"), "%.1f m", ImGuiSliderFlags_Logarithmic);
                changed |= ui::PropertyFloat(ui::Tr("尾根の強さ", "Ridge Strength"), &p.ridge, 0.0f, 1.0f, defaults.ridge,
                    ui::Tr("丸い起伏から連続した尾根へ変える", "Turns rounded relief into continuous ridges"));
                changed |= ui::PropertyFloat(ui::Tr("尖り具合", "Sharpness"), &p.sharpness, 0.5f, 4.0f, defaults.sharpness,
                    ui::Tr("大きいほど山頂が絞られ、裾野が広がる", "Higher narrows the peaks and widens the foothills"));
                changed |= ui::PropertyFloat(ui::Tr("山並みの方向", "Range Direction"), &p.direction, -180.0f, 180.0f, defaults.direction,
                    ui::Tr("山並みを伸ばす方向。0 度は X 方向", "Direction the ranges extend. 0 deg is the X axis"), "%.1f deg");
                changed |= ui::PropertyFloat(ui::Tr("山並みの長さ", "Range Elongation"), &p.elongation, 1.0f, 5.0f, defaults.elongation,
                    ui::Tr("1 は方向性なし。大きいほど指定方向へ山並みが伸びる",
                           "1 has no direction. Higher stretches the ranges further in the set direction"),
                    ui::Tr("%.2f 倍", "%.2fx"));
                changed |= ui::PropertyFloat(ui::Tr("うねり", "Warp"), &p.warp, 0.0f, 1.5f, defaults.warp,
                    ui::Tr("尾根の流れを曲げて規則的な形を崩す", "Bends the ridge lines to break up regular shapes"));
                changed |= ui::PropertyFloat(ui::Tr("細部の強さ", "Detail Strength"), &p.detail, 0.0f, 0.8f, defaults.detail,
                    ui::Tr("大きな山に重ねる細かな起伏。侵食は後ろのノードで加える",
                           "Fine relief layered on the large mountains. Add erosion with later nodes"));
                changed |= ui::PropertyInt(ui::Tr("シード", "Seed"), &p.seed, 0, 65535, defaults.seed,
                    ui::Tr("同じ設定とシードで同じ山並みを再生成する", "The same settings and seed regenerate the same ranges"));
                ui::EndPropertyTable();
            }
        } else {
            changed |= DrawLayerSettings(settings->layer, isBase, isSource, maskFromNode,
                                         m_graph.MaskSourceResolves(*selected), pathUvConnected);
        }

        // 地形の実寸。**ソースだけが持ち、読み込むときに一度だけ決める。**
        // プレビュー設定ではなくここに置くのは、実寸が見え方の設定ではなく
        // 読み込んだデータそのものの性質だから。
        if (isSource) {
            ui::SectionHeader(ui::Tr("スケール", "Scale"),
                              isMountain
                              ? ui::Tr("生成する地形の実寸。標高差はハイト 0〜1 の換算幅で、実際の起伏は形によって変わる",
                                       "Real size of the generated terrain. Elevation Range is the span of heights 0-1; "
                                       "the actual relief depends on the shape")
                              : ui::Tr("読み込んだ地形の実寸。プレビュー設定の平面のサイズと変位量はこれに従う",
                                       "Real size of the loaded terrain. Plane size and displacement in the preview settings follow it"));
            if (ui::BeginPropertyTable("graphNodeScaleRows")) {
                const graph::TerrainScale defaults = isMountain ? graph::MakeMountainNodeSettings().scale : graph::TerrainScale{};
                changed |= ui::PropertyFloat(
                    ui::Tr("サイズ", "Size"), &settings->scale.sizeMeters, 0.5f, 32768.0f, defaults.sizeMeters,
                    ui::Tr("地形の一辺の長さ（m）。カメラと影の範囲もこれに追従する",
                           "Side length of the terrain (m). The camera and shadow range follow it"), "%.1f m",
                    ImGuiSliderFlags_Logarithmic);
                changed |= ui::PropertyFloat(
                    ui::Tr("標高差", "Elevation Range"), &settings->scale.heightMeters, 0.0f,
                    std::max(1.0f, settings->scale.sizeMeters * 0.5f), defaults.heightMeters,
                    ui::Tr("ハイト 0〜1 の全幅が何 m になるか（最低地点から最高地点までの差）",
                           "How many meters the full 0-1 height range spans (lowest to highest point)"),
                    "%.1f m", ImGuiSliderFlags_Logarithmic);
                changed |= ui::PropertyFloat(
                    ui::Tr("最低標高", "Base Elevation"), &settings->scale.baseElevationMeters, -12000.0f, 9000.0f,
                    defaults.baseElevationMeters,
                    ui::Tr("ハイト 0 の所の標高（m）。ビューポートの Height Range のラベルを標高で出す。"
                           "形や評価には効かない",
                           "Elevation (m) at height 0. Labels the viewport's Height Range in elevation. "
                           "No effect on shape or evaluation"),
                    "%.1f m");
                ui::PropertyValue(ui::Tr("最高標高", "Max Elevation"), "%.1f m",
                                  settings->scale.baseElevationMeters + settings->scale.heightMeters);
                ui::EndPropertyTable();
            }

            // 現実の場所。記録だけで評価には効かない。外部のツールや LLM が
            // OSM などから周辺の情報を引く手がかりにする。
            ui::SectionHeader(ui::Tr("位置", "Location"));
            if (ui::BeginPropertyTable("graphNodeLocationRows")) {
                const graph::TerrainScale defaults;
                changed |= ui::PropertyBool(
                    ui::Tr("位置を持つ", "Has Location"), &settings->scale.hasLocation, defaults.hasLocation,
                    ui::Tr("地形の現実の場所（中心の緯度・経度）を記録する。形や評価には効かない",
                           "Records the terrain's real-world location (center latitude and longitude). "
                           "No effect on shape or evaluation"));
                if (settings->scale.hasLocation) {
                    // **スライダーではなく文字で入れる。** float のスライダーだと経度 138 度で
                    // 刻みが約 1.5 m になり、打った値がそのまま残らない。範囲いっぱいを
                    // ドラッグして合わせる値でもない。
                    // 緯度の行へ「36.0183, 138.3642」（地図アプリからのコピー）を入れると両方が入る。
                    char latitudeText[64] = {};
                    std::snprintf(latitudeText, sizeof(latitudeText), "%.6f", settings->scale.latitude);
                    if (ui::PropertyTextInput(ui::Tr("緯度", "Latitude"), latitudeText, sizeof(latitudeText),
                                              ui::Tr("地形の中心の緯度（度）。北緯が正。\n"
                                                     "「緯度, 経度」の形で貼ると経度も入る",
                                                     "Latitude of the terrain center (degrees). North is positive.\n"
                                                     "Pasting \"latitude, longitude\" fills in the longitude too"))) {
                        char* end = nullptr;
                        const double latitude = std::strtod(latitudeText, &end);
                        if (end != latitudeText) {
                            settings->scale.latitude = std::clamp(latitude, -90.0, 90.0);
                            changed = true;
                            while (*end == ' ' || *end == ',') {
                                ++end;
                            }
                            char* lonEnd = nullptr;
                            const double longitude = std::strtod(end, &lonEnd);
                            if (lonEnd != end) {
                                settings->scale.longitude = std::clamp(longitude, -180.0, 180.0);
                            }
                        }
                    }
                    char longitudeText[64] = {};
                    std::snprintf(longitudeText, sizeof(longitudeText), "%.6f", settings->scale.longitude);
                    if (ui::PropertyTextInput(ui::Tr("経度", "Longitude"), longitudeText, sizeof(longitudeText),
                                              ui::Tr("地形の中心の経度（度）。東経が正",
                                                     "Longitude of the terrain center (degrees). East is positive"))) {
                        char* end = nullptr;
                        const double longitude = std::strtod(longitudeText, &end);
                        if (end != longitudeText) {
                            settings->scale.longitude = std::clamp(longitude, -180.0, 180.0);
                            changed = true;
                        }
                    }
                }
                ui::EndPropertyTable();
            }
        }
        if (changed) {
            m_graph.MarkDirty();
            MarkDocumentChanged();
        }
    } else if (auto* mask = std::get_if<graph::MaskNodeSettings>(&selected->settings)) {
        bool changed = false;
        const char* header = ui::Tr("マスク画像", "Mask Image");
        switch (selected->kind) {
            case graph::NodeKind::MaskNoise:
                header = ui::Tr("ノイズ", "Noise");
                break;
            case graph::NodeKind::MaskFlowline:
                header = ui::Tr("流跡", "Flowline");
                break;
            case graph::NodeKind::WindField:
                header = ui::Tr("風の場", "Wind Field");
                break;
            case graph::NodeKind::MaskFluvial:
                header = ui::Tr("川筋", "Channels");
                break;
            case graph::NodeKind::MaskHeight:
                header = ui::Tr("標高", "Elevation");
                break;
            case graph::NodeKind::MaskSlope:
                header = ui::Tr("傾斜", "Slope");
                break;
            case graph::NodeKind::MaskCurvature:
                header = ui::Tr("曲率", "Curvature");
                break;
            case graph::NodeKind::MaskLevels:
                header = ui::Tr("レベル", "Levels");
                break;
            case graph::NodeKind::MaskBlur:
                header = ui::Tr("ぼかし", "Blur");
                break;
            case graph::NodeKind::MaskBlend:
                header = ui::Tr("合成", "Blend");
                break;
            case graph::NodeKind::MaskPath:
                header = ui::Tr("パスの足跡", "Path Footprint");
                break;
            case graph::NodeKind::MaskArea:
                header = ui::Tr("パスの面", "Path Area");
                break;
            case graph::NodeKind::MaskMesh:
                header = ui::Tr("メッシュの足跡", "Mesh Footprint");
                break;
            default:
                break;
        }
        ui::SectionHeader(header);
        if (ui::BeginPropertyTable("graphMaskRows")) {
            switch (selected->kind) {
                case graph::NodeKind::MaskNoise:
                    changed |= DrawNoiseRows(mask->noise, graph::MaskNodeSettings().noise);
                    break;
                case graph::NodeKind::MaskFlowline:
                    changed |= DrawFlowlineRows(mask->flowline);
                    break;
                case graph::NodeKind::MaskFluvial:
                    changed |= DrawFluvialRows(mask->fluvial);
                    break;
                case graph::NodeKind::WindField:
                    changed |= DrawWindRows(mask->wind);
                    break;
                case graph::NodeKind::MaskHeight:
                    changed |= DrawHeightMaskRows(mask->height);
                    break;
                case graph::NodeKind::MaskSlope:
                    changed |= DrawSlopeRows(mask->slope);
                    break;
                case graph::NodeKind::MaskCurvature:
                    changed |= DrawCurvatureRows(mask->curvature);
                    break;
                case graph::NodeKind::MaskLevels:
                    changed |= DrawLevelsRows(mask->levels);
                    break;
                case graph::NodeKind::MaskBlur:
                    changed |= DrawMaskBlurRows(mask->blur);
                    break;
                case graph::NodeKind::MaskBlend:
                    changed |= DrawBlendRows(mask->blend);
                    break;
                case graph::NodeKind::MaskPath:
                    changed |= DrawPathMaskRows(mask->pathMask);
                    break;
                case graph::NodeKind::MaskArea:
                    changed |= DrawAreaMaskRows(mask->areaMask);
                    break;
                case graph::NodeKind::MaskMesh:
                    changed |= DrawMeshMaskRows(mask->meshMask);
                    break;
                default:
                    changed |= DrawMapSlotRow(ui::Tr("画像", "Image"), mask->map, m_textureLibrary, m_pendingAssetReveal);
                    break;
            }
            ui::EndPropertyTable();
        }
        // Mask Mesh の足跡は、繋いだ鎖の形ができてから届く。何も繋いでいない / まだ無いときは知らせる。
        if (selected->kind == graph::NodeKind::MaskMesh) {
            const graph::Node* meshNode = m_graph.FindUpstreamNodeForPin(selected->inputs.front().id);
            const compositor::MeshFootprint* footprint =
                m_meshFootprints.Find(static_cast<uint32_t>(selected->id));
            ui::SectionHeader(ui::Tr("状態", "Status"));
            if (meshNode == nullptr) {
                ui::HintText("%s", ui::Tr("Mesh 入力が繋がっていないので、マスクは空になる", "The Mesh input isn't connected, so the mask is empty"));
            } else if (footprint == nullptr) {
                ui::HintText("%s", meshNode->kind == graph::NodeKind::ModelPlace
                                 ? ui::Tr("敷地の形がまだ無い（Model Place にモデルと配置が無いときは空のまま）",
                                          "No pad shape yet (stays empty while Model Place has no model or placement)")
                                 : ui::Tr("道路の形を組み立て中（Road Path に線が無い、または形を作れないときは空のまま）",
                                          "Building the road shape (stays empty if Road Path has no line or the shape can't be made)"));
            } else if (ui::BeginPropertyTable("maskMeshStatusRows")) {
                ui::PropertyValue(ui::Tr("足跡", "Footprint"), ui::Tr("三角形 %zu", "%zu triangles"), footprint->TriangleCount());
                ui::EndPropertyTable();
            }
        }
        // Mask Area は閉じた鎖しか読まない。無いと黙って空のマスクになるので注意書きを出す。
        if (selected->kind == graph::NodeKind::MaskArea) {
            const graph::Node* pathNode = m_graph.FindUpstreamNodeForPin(selected->inputs.front().id);
            const auto* pathSettings =
                (pathNode != nullptr) ? std::get_if<graph::PathNodeSettings>(&pathNode->settings)
                                      : nullptr;
            bool hasClosed = false;
            if (pathSettings != nullptr) {
                for (const graph::PathStrand& strand : graph::BuildPathStrands(pathSettings->path)) {
                    hasClosed |= strand.closed;
                }
            }
            if (pathSettings == nullptr) {
                ui::HintText("%s", ui::Tr("Path 入力が繋がっていないので、マスクは空になる", "The Path input isn't connected, so the mask is empty"));
            } else if (!hasClosed) {
                ui::HintText("%s", ui::Tr("閉じた鎖が無いので、マスクは空になる。端の点を始点へ重ねるか、"
                                          "鎖を右クリック → 閉じる",
                                          "There are no closed chains, so the mask is empty. Drag the end point onto the start point, or right-click the chain → Close"));
            }
        }
        if (changed) {
            m_graph.MarkDirty();
            MarkDocumentChanged();
        }
    } else if (const auto* missing = std::get_if<graph::MissingNodeSettings>(&selected->settings)) {
        ui::SectionHeader(ui::Tr("扱えないノード", "Unsupported Node"));
        if (ui::BeginPropertyTable("missingNodeRows")) {
            ui::PropertyValue(ui::Tr("保存名", "Saved Name"), "%s", missing->kindName.c_str());
            ui::EndPropertyTable();
        }
        ui::HintText("%s", ui::Tr("この版では扱えない種類のノードです。廃止された種類か、新しい版で追加された種類です。"
                                  "評価には使われず、保存時は元の種類名のまま書き戻します。不要なら削除してください。",
                                  "This version can't handle this kind of node. It was either removed or added in a newer version. It is not evaluated and is saved back under its original kind name. Delete it if you don't need it."));
    } else if (auto* cloudMerge = std::get_if<graph::CloudMergeSettings>(&selected->settings)) {
        const graph::CloudMergeSettings defaults;
        bool changed = false;
        if (ui::BeginPropertyTable("CloudMergeRows", ui::Tr("横方向のばらつき", "Join Smoothness"))) {
            changed |= ui::PropertyFloat(ui::Tr("つなぎの滑らかさ", "Join Smoothness"), &cloudMerge->smoothness, 0.0f, 500.0f, defaults.smoothness, ui::Tr("値はメートル単位。形状の膨らみは最大でこの1/4。", "In meters. Shapes swell by at most 1/4 of this."), "%.0f m");
            ui::EndPropertyTable();
        }
        if (changed) { m_graph.MarkCloudDirty(); MarkDocumentChanged(false); }
    } else if (auto* weather = std::get_if<graph::CloudWeatherSettings>(&selected->settings)) {
        const graph::CloudWeatherSettings defaults;
        bool changed=false;
        ui::SectionHeader(ui::Tr("動き", "Motion"));
        if (ui::BeginPropertyTable("CloudWeatherMotionRows", ui::Tr("積乱雲の広がり", "Pattern Speed Ratio"))) {
            float position = m_renderer.WeatherLoopPosition(static_cast<uint32_t>(selected->id), weather->loopPosition);
            if (ui::PropertyBool(ui::Tr("再生", "Play"), &weather->animate, defaults.animate, ui::Tr("指定した区間を繰り返し再生します。", "Plays the set range in a loop."))) {
                weather->loopPosition = position;
                changed = true;
            }
            if (ui::PropertyFloat(ui::Tr("ループ位置", "Loop Position"), &position, 0.0f, 1.0f, defaults.loopPosition,
                                  ui::Tr("0が開始、1が終端（開始と同じ状態）。再生中も操作でき、指定位置から続けます。", "0 is the start, 1 the end (same state as the start). Adjustable while playing; playback continues from there."), "%.3f")) {
                weather->loopPosition = position;
                m_renderer.SeekWeatherLoop(static_cast<uint32_t>(selected->id), position);
                changed = true;
            }
            changed |= ui::PropertyFloat(ui::Tr("ループ時間", "Loop Duration"), &weather->loopDuration, 0.1f, 3600.0f, defaults.loopDuration,
                                         ui::Tr("1周の秒数。終端で先頭へ戻ります。風向や模様の速度比によって継ぎ目が生じます。", "Seconds per loop. Returns to the start at the end. A seam can appear depending on wind direction and pattern speed ratio."), "%.1f s");
            changed |= ui::PropertyFloat(ui::Tr("風速", "Wind Speed"), &weather->windSpeed, 0.0f, 1000.0f, defaults.windSpeed, nullptr, "%.1f m/s");
            changed |= ui::PropertyFloat(ui::Tr("風向", "Wind Direction"), &weather->windDirection, 0.0f, 360.0f, defaults.windDirection, ui::Tr("0 は +Z、90 は +X。", "0 is +Z, 90 is +X."), "%.0f °");
            changed |= ui::PropertyBool(ui::Tr("模様を変化", "Evolve Pattern"), &weather->evolveNoise, defaults.evolveNoise, ui::Tr("オフでは現在の形を保ったまま移動します。オンでは雲量の分布は移動し、形状と細部の模様が別の速度で流れて形が変わります。", "When off, clouds move keeping their current shape. When on, the coverage moves while the shape and detail patterns flow at a different speed, so the shapes change."));
            if (weather->evolveNoise)
                changed |= ui::PropertyFloat(ui::Tr("模様の速度比", "Pattern Speed Ratio"), &weather->noiseSpeedRatio, 0.0f, 1.0f, defaults.noiseSpeedRatio, ui::Tr("1 で雲と同じ速度（形を維持）、0 で模様を空間に固定。小さいほど移動に伴う形の変化が速くなります。", "1 moves at the cloud speed (keeps the shape), 0 fixes the pattern in space. Lower values change the shape faster as clouds move."), "%.2f");
            ui::EndPropertyTable();
        }
        ui::SectionHeader(ui::Tr("雲種", "Cloud Type"));
        if (ui::BeginPropertyTable("CloudWeatherTypeRows", ui::Tr("積乱雲の広がり", "Clump Variation"))) {
            changed |= ui::PropertyFloat(ui::Tr("雲量", "Coverage"), &weather->coverage, 0.0f, 1.0f, defaults.coverage, ui::Tr("雲の占有率。Coverage マスクの値を掛けます。", "Fraction of sky covered by cloud. Multiplied by the Coverage mask."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("雲種", "Cloud Type"), &weather->cloudType, 0.0f, 1.0f, defaults.cloudType, ui::Tr("0 で層雲、0.5 で積雲、1 で積乱雲。高さプロファイルを連続的に補間します。Type マスクの値を掛けます。", "0 is stratus, 0.5 cumulus, 1 cumulonimbus. Interpolates the height profile continuously. Multiplied by the Type mask."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("積乱雲の広がり", "Anvil Spread"), &weather->anvil, 0.0f, 1.0f, defaults.anvil, ui::Tr("雲種 0.5 以上で上部を横へ広げます（かなとこ雲）。", "Spreads the top sideways for cloud type 0.5 and above (anvil cloud)."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("雲底のほつれ", "Base Wisps"), &weather->wisp, 0.0f, 1.0f, defaults.wisp, ui::Tr("雲底付近の細部の削りを強めます。", "Strengthens detail erosion near the cloud base."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("帯状の伸び", "Cloud Streets"), &weather->streets, 0.0f, 1.0f, defaults.streets, ui::Tr("雲量の分布を風向に沿って引き伸ばし、列状の並びを作ります。", "Stretches the coverage along the wind direction to form rows."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("塊の密度差", "Clump Variation"), &weather->variation, 0.0f, 1.0f, defaults.variation, ui::Tr("塊ごとに厚い雲と薄い雲を混ぜます。0 で均一。", "Mixes thick and thin clouds per clump. 0 is uniform."), "%.2f");
            ui::EndPropertyTable();
        }
        ui::SectionHeader(ui::Tr("範囲", "Range"));
        if (ui::BeginPropertyTable("CloudWeatherRangeRows", ui::Tr("積乱雲の広がり", "Cloud Base Height"))) {
            changed |= ui::PropertyFloat(ui::Tr("中心 X", "Center X"), &weather->centerX, -100000.0f, 100000.0f, defaults.centerX, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("中心 Z", "Center Z"), &weather->centerZ, -100000.0f, 100000.0f, defaults.centerZ, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("範囲幅", "Range Width"), &weather->width, 100.0f, 200000.0f, defaults.width, ui::Tr("マスク全体をこの範囲に割り当てます。範囲を広げると遠くの雲が地平線へ沈みます（100 km で約 800 m）。", "Maps the whole mask to this range. Widening it sinks distant clouds below the horizon (about 800 m at 100 km)."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("範囲奥行き", "Range Depth"), &weather->depth, 100.0f, 200000.0f, defaults.depth, ui::Tr("マスク全体をこの範囲に割り当てます。", "Maps the whole mask to this range."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("雲底高度", "Cloud Base Height"), &weather->bottomHeight, -10000.0f, 20000.0f, defaults.bottomHeight, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("最大厚さ", "Max Thickness"), &weather->maxThickness, 100.0f, 20000.0f, defaults.maxThickness, ui::Tr("雲種 1（積乱雲）で使う厚さ。層雲はこの約2割、積雲は約5割の高さまで。", "Thickness used for cloud type 1 (cumulonimbus). Stratus reaches about a fifth of it, cumulus about half."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("端のフェード", "Edge Fade"), &weather->edgeSoftness, 0.01f, 1.0f, defaults.edgeSoftness, ui::Tr("範囲の端で密度を落とす幅（範囲に対する比率）。", "Width over which density fades at the range edges (ratio of the range)."), "%.2f");
            ui::EndPropertyTable();
        }
        ui::SectionHeader(ui::Tr("形状と密度", "Shape and Density"));
        if (ui::BeginPropertyTable("CloudWeatherShapeRows", ui::Tr("積乱雲の広がり", "Far Start Distance"))) {
            static const char* const kNoise[]={"Perlin fBM","Perlin-Worley"};
            changed |= ui::PropertyCombo(ui::Tr("ノイズの種類", "Noise Type"), &weather->noiseType, kNoise, 2, defaults.noiseType);
            changed |= ui::PropertyFloat(ui::Tr("模様の大きさ", "Pattern Scale"), &weather->noiseScale, 100.0f, 50000.0f, defaults.noiseScale, ui::Tr("形状ノイズの周期。", "Period of the shape noise."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("細部の大きさ", "Detail Scale"), &weather->detailScale, 20.0f, 5000.0f, defaults.detailScale, ui::Tr("細部ノイズの周期。小さいほど縁が細かくなり、近景の刻み幅もこれに合わせて細かくなります。12〜30 km より遠くでは細部を省きます。", "Period of the detail noise. Smaller values make finer edges, and the near-field step size shrinks to match. Detail is skipped beyond 12-30 km."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("細部の削り", "Detail Erosion"), &weather->detailStrength, 0.0f, 1.0f, defaults.detailStrength, nullptr, "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("遠景の開始距離", "Far Start Distance"), &weather->farDistance, 0.0f, 200000.0f, defaults.farDistance, ui::Tr("この距離より先の雲を 1/4 解像度の別パスで描き、手前と合成します。0 で無効。層は地球と同心の球殻として扱い、遠くの雲は地平線へ沈みます。", "Clouds beyond this distance are drawn in a separate quarter-resolution pass and blended with the near ones. 0 disables it. The layer is treated as a shell concentric with the Earth, so distant clouds sink below the horizon."), "%.0f m");
            changed |= ui::PropertyBool(ui::Tr("距離 LOD", "Distance LOD"), &weather->distanceLod, defaults.distanceLod, ui::Tr("オンで遠景ほど刻みを伸ばし、刻みより細かいノイズを平均へ寄せ、25〜60 km より先で細部を省きます。オフは全距離を近景の刻みで評価するため負荷が上がります。", "When on, the step grows with distance, noise finer than the step fades to its average, and detail is skipped beyond 25-60 km. When off, every distance uses the near-field step, which costs more."));
            changed |= DrawCloudDensityRow(&weather->extinction, defaults.extinction);
            changed |= DrawCloudScatterRows(&weather->indirectLight, &weather->scatterSpread, defaults.indirectLight,
                                            defaults.scatterSpread);
            changed |= ui::PropertyFloat("Ambient Light", &weather->ambientLight, 0.0f, 5.0f, defaults.ambientLight, nullptr, "%.2f");
            changed |= ui::PropertyInt(ui::Tr("シード", "Seed"), &weather->seed, 0, 10000, defaults.seed);
            ui::EndPropertyTable();
        }
        if (changed) { m_graph.MarkCloudDirty(); MarkDocumentChanged(false); }
    } else if (auto* generate = std::get_if<graph::CloudShapeGenerateSettings>(&selected->settings)) {
        const graph::CloudShapeGenerateSettings defaults;
        bool changed=false;
        if (ui::BeginPropertyTable("CloudShapeGenerateRows", ui::Tr("二次形状の繰り返し", "Secondary Iterations"))) {
            static const ui::LocalizedText kSpecies[]={{"Humilis（扁平）", "Humilis (Flat)"},{"Mediocris（中程度）", "Mediocris (Medium)"},
                                                       {"Congestus（塔状）", "Congestus (Towering)"}};
            changed |= ui::PropertyCombo(ui::Tr("雲種", "Cloud Type"), &generate->species, ui::Tr(kSpecies).data(), 3, defaults.species,
                                         ui::Tr("土台の厚さと塔の高さ・本数を切り替えます。",
                                                "Switches the base thickness and the height and number of towers."));
            changed |= ui::PropertyInt(ui::Tr("シード", "Seed"), &generate->seed, 0, 10000, defaults.seed);
            changed |= ui::PropertyFloat(ui::Tr("中心 X", "Center X"), &generate->centerX, -100000.0f, 100000.0f, defaults.centerX, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("中心 Y", "Center Y"), &generate->centerY, -10000.0f, 20000.0f, defaults.centerY, ui::Tr("土台の中心高度。メートル単位。", "Center height of the base. In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("中心 Z", "Center Z"), &generate->centerZ, -100000.0f, 100000.0f, defaults.centerZ, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("サイズ", "Size"), &generate->size, 10.0f, 5000.0f, defaults.size, ui::Tr("基本半径。長さ・幅・球の間隔・塔の高さの基準になります。", "Base radius. The reference for length, width, sphere spacing, and tower height."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("長さ (X)", "Length (X)"), &generate->length, 0.1f, 5.0f, defaults.length, ui::Tr("サイズに対するX方向の倍率。", "Scale in X relative to the size."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("幅 (Z)", "Width (Z)"), &generate->width, 0.1f, 5.0f, defaults.width, ui::Tr("サイズに対するZ方向の倍率。", "Scale in Z relative to the size."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("球の間隔", "Sphere Spacing"), &generate->pointSeparation, 0.05f, 1.0f, defaults.pointSeparation, ui::Tr("サイズに対する比率。小さいほど細かく多数の球を敷き詰めます。", "Ratio to the size. Smaller values pack more, finer spheres."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("乱れ", "Turbulence"), &generate->distortion, 0.0f, 1.0f, defaults.distortion, ui::Tr("配置と半径のランダムな乱れ。", "Random jitter of placement and radius."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("下側の切り取り", "Bottom Cutoff"), &generate->flattenBottom, 0.0f, 0.9f, defaults.flattenBottom, ui::Tr("土台の高さに対する割合。平面より下の球を除き、かかる球を持ち上げます。", "Ratio to the base height. Removes spheres below the plane and lifts the ones crossing it."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("回転", "Rotation"), &generate->rotation, -180.0f, 180.0f, defaults.rotation, ui::Tr("上方向まわりの回転。", "Rotation around the up axis."), "%.0f °");
            changed |= ui::PropertyBool(ui::Tr("半径をランダム化", "Randomize Radius"), &generate->randomScale, defaults.randomScale, ui::Tr("球ごとに半径へ乱数倍率を掛けます。", "Multiplies each sphere's radius by a random factor."));
            if (generate->randomScale) {
                changed |= ui::PropertyFloat(ui::Tr("倍率 最小", "Min Scale"), &generate->scaleMin, 0.1f, 3.0f, defaults.scaleMin, nullptr, "%.2f");
                changed |= ui::PropertyFloat(ui::Tr("倍率 最大", "Max Scale"), &generate->scaleMax, 0.1f, 3.0f, defaults.scaleMax, nullptr, "%.2f");
            }
            changed |= ui::PropertyBool(ui::Tr("二次形状", "Secondary Shapes"), &generate->secondaryShapes, defaults.secondaryShapes, ui::Tr("既存の球の上側へ小さな球を積み、輪郭を細かくします。", "Stacks smaller spheres on top of the existing ones for a finer outline."));
            if (generate->secondaryShapes) {
                changed |= ui::PropertyInt(ui::Tr("二次形状の繰り返し", "Secondary Iterations"), &generate->iterations, 1, 3, defaults.iterations, ui::Tr("繰り返すごとに球数が約3倍になります。", "Each iteration roughly triples the sphere count."));
                changed |= ui::PropertyFloat(ui::Tr("押し出し", "Displacement"), &generate->displacement, 0.0f, 1.0f, defaults.displacement, ui::Tr("親の半径に対する子球の距離。", "Distance of child spheres relative to the parent radius."), "%.2f");
                changed |= ui::PropertyFloat(ui::Tr("広がり", "Spread"), &generate->spread, 0.0f, 1.0f, defaults.spread, ui::Tr("0で真上、1で水平まで方向が散らばります。", "0 points straight up; 1 scatters directions down to horizontal."), "%.2f");
            }
            changed |= ui::PropertyFloat(ui::Tr("つなぎの滑らかさ", "Join Smoothness"), &generate->smoothnessRatio, 0.0f, 3.0f, defaults.smoothnessRatio, ui::Tr("球の半径（サイズ×球の間隔）に対する比率。実際の値は下に表示します。球のくびれは最大で実際の値の1/4埋まります。", "Ratio to the sphere radius (size x sphere spacing). The actual value is shown below. Gaps between spheres fill by up to 1/4 of the actual value."), "%.2f");
            const CloudShapeSummary& generated = CloudShapeSummaryFor(selected->id);
            char text[48]; std::snprintf(text,sizeof(text),"%.0f m",generated.smoothness);
            ui::PropertyValue(ui::Tr("実際の滑らかさ", "Actual Smoothness"), "%s", text);
            std::snprintf(text,sizeof(text),ui::Tr("%zu 個", "%zu"),generated.primitiveCount);
            ui::PropertyValue(ui::Tr("合計形状数", "Total Shapes"), "%s", text);
            changed |= ui::PropertyBool(ui::Tr("配置ガイド", "Placement Guides"), &generate->showGuides, defaults.showGuides, ui::Tr("選択中に元形状の球を大円で表示します。多数の場合は表示のみ間引きます。", "While selected, shows the source spheres as great circles. With many spheres, only the display is thinned out."));
            ui::EndPropertyTable();
            if (generated.shapeOverflow) ui::HintText("%s", ui::Tr("作業メモリ予算を超えました。球の間隔を大きくするか二次形状の繰り返しを減らしてください。", "Exceeded the working memory budget. Increase the sphere spacing or reduce the secondary iterations."));
        }
        if (changed) { m_graph.MarkCloudDirty(); MarkDocumentChanged(false); }
    } else if (auto* map = std::get_if<graph::CloudMapSettings>(&selected->settings)) {
        const graph::CloudMapSettings defaults;
        bool changed=false;
        if (ui::BeginPropertyTable("CloudMapRows", ui::Tr("接続線 / 成長ライン", "Edges / Growth Lines"))) {
            changed |= ui::PropertyInt(ui::Tr("ポイント数", "Points"), &map->pointCount, 0, 10000, defaults.pointCount, ui::Tr("指定範囲へ一様ランダムに散布します。", "Scatters points uniformly at random over the range."));
            changed |= ui::PropertyInt(ui::Tr("シード", "Seed"), &map->seed, 0, 10000, defaults.seed);
            changed |= ui::PropertyFloat(ui::Tr("範囲幅", "Range Width"), &map->width, 100.0f, 100000.0f, defaults.width, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("範囲奥行き", "Range Depth"), &map->depth, 100.0f, 100000.0f, defaults.depth, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("中心 X", "Center X"), &map->centerX, -100000.0f, 100000.0f, defaults.centerX, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("中心 Z", "Center Z"), &map->centerZ, -100000.0f, 100000.0f, defaults.centerZ, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("接続距離", "Connect Distance"), &map->connectionDistance, 1.0f, 10000.0f, defaults.connectionDistance, ui::Tr("接続距離以内の全ペアを1回ずつ結びます。", "Joins every pair within the connect distance once."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("雲底高度", "Cloud Base Height"), &map->bottomHeight, -10000.0f, 20000.0f, defaults.bottomHeight, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("雲底の厚さ", "Base Thickness"), &map->bottomThickness, 2.0f, 2000.0f, defaults.bottomThickness, ui::Tr("厚さの半分が楕円体の垂直半径になります。", "Half the thickness becomes the ellipsoid's vertical radius."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("厚さ／横幅の上限", "Max Thickness Ratio"), &map->maxThicknessRatio, 0.01f, 1.0f, defaults.maxThicknessRatio, ui::Tr("雲底の厚さを水平直径×比率以下に抑えます。底面高度は共通。最小厚さは2mです。", "Limits the base thickness to the horizontal diameter x this ratio. The bottom height is shared. Minimum thickness is 2 m."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("成長ライン密度", "Growth Line Density"), &map->columnsPerKm, 0.0f, 50.0f, defaults.columnsPerKm, ui::Tr("線の長さに比例した本数。端数は確率で生成します。0で雲底のみ。", "Count proportional to line length. Fractions are generated by chance. 0 gives bases only."), ui::Tr("%.1f 本/km", "%.1f /km"));
            changed |= ui::PropertyFloat(ui::Tr("成長高さ 最小", "Min Growth Height"), &map->minGrowth, 0.0f, 5000.0f, defaults.minGrowth, ui::Tr("メートル単位。成長高さの最小・最大が逆の場合は入れ替えて評価します。", "In meters. If the min and max growth heights are reversed, they are swapped when evaluated."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("成長高さ 最大", "Max Growth Height"), &map->maxGrowth, 0.0f, 5000.0f, defaults.maxGrowth, ui::Tr("メートル単位。成長高さの最小・最大が逆の場合は入れ替えて評価します。", "In meters. If the min and max growth heights are reversed, they are swapped when evaluated."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("高さ／横幅の上限", "Max Height Ratio"), &map->maxHeightRatio, 0.0f, 1.0f, defaults.maxHeightRatio, ui::Tr("接続線の長さ×比率で成長ラインを制限します。成長高さの最小値より優先。0で成長なし。雲底の厚さ・球の半径は含みません。", "Limits growth lines to the edge length x this ratio. Takes priority over the min growth height. 0 means no growth. Excludes base thickness and sphere radius."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("成長球の半径", "Growth Radius"), &map->columnRadius, 10.0f, 1000.0f, defaults.columnRadius, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyBool(ui::Tr("孤立点を除外", "Remove Isolated"), &map->removeIsolated, defaults.removeIsolated, ui::Tr("他のポイントとつながらない点を雲形状と分布ガイドから除外します。", "Removes points not connected to any other point from the cloud shape and distribution guides."));
            if (!map->removeIsolated) changed |= ui::PropertyFloat(ui::Tr("孤立点の半径", "Isolated Radius"), &map->isolatedRadius, 1.0f, 1000.0f, defaults.isolatedRadius, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("つなぎの滑らかさ", "Join Smoothness"), &map->smoothness, 0.0f, 500.0f, defaults.smoothness, ui::Tr("メートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyBool(ui::Tr("分布ガイド", "Distribution Guides"), &map->showGuides, defaults.showGuides, ui::Tr("散布範囲・ポイント・接続線・成長ラインを表示します。多数の場合は表示のみ間引きます。", "Shows the scatter range, points, edges, and growth lines. With many, only the display is thinned out."));
            const CloudShapeSummary& generated = CloudShapeSummaryFor(selected->id);
            if (generated.hasMapGuide) {
                char text[96];
                std::snprintf(text,sizeof(text),"%u / %u",generated.edgeCount,generated.columnCount);
                ui::PropertyValue(ui::Tr("接続線 / 成長ライン", "Edges / Growth Lines"), "%s", text);
            }
            char text[48]; std::snprintf(text,sizeof(text),ui::Tr("%zu 個", "%zu"),generated.primitiveCount);
            ui::PropertyValue(ui::Tr("合計形状数", "Total Shapes"), "%s", text);
            ui::EndPropertyTable();
            if (generated.shapeOverflow) ui::HintText("%s", ui::Tr("作業メモリ予算を超えました。ポイント数・接続距離・成長ライン密度を下げてください。", "Exceeded the working memory budget. Lower the points, connect distance, or growth line density."));
        }
        if (changed) { m_graph.MarkCloudDirty(); MarkDocumentChanged(false); }
    } else if (auto* animation = std::get_if<graph::CloudAnimationSettings>(&selected->settings)) {
        const graph::CloudAnimationSettings defaults;
        bool changed=false;
        if (ui::BeginPropertyTable("CloudAnimationRows", ui::Tr("模様の速度比", "Pattern Speed Ratio"))) {
            changed |= ui::PropertyBool(ui::Tr("再生", "Play"), &animation->playing, defaults.playing, ui::Tr("オフで現在位置に一時停止します。", "When off, pauses at the current position."));
            changed |= ui::PropertyFloat(ui::Tr("中心 X", "Center X"), &animation->centerX, -100000, 100000, defaults.centerX, ui::Tr("方向は0°が+Z、90°が+X。範囲はワールド座標で指定します。", "Direction 0° is +Z, 90° is +X. The range is in world coordinates."), "%.1f m");
            changed |= ui::PropertyFloat(ui::Tr("中心 Z", "Center Z"), &animation->centerZ, -100000, 100000, defaults.centerZ, ui::Tr("方向は0°が+Z、90°が+X。範囲はワールド座標で指定します。", "Direction 0° is +Z, 90° is +X. The range is in world coordinates."), "%.1f m");
            changed |= ui::PropertyFloat(ui::Tr("幅", "Width"), &animation->width, 100, 100000, defaults.width, ui::Tr("方向は0°が+Z、90°が+X。範囲はワールド座標で指定します。", "Direction 0° is +Z, 90° is +X. The range is in world coordinates."), "%.1f m");
            changed |= ui::PropertyFloat(ui::Tr("奥行き", "Depth"), &animation->depth, 100, 100000, defaults.depth, ui::Tr("方向は0°が+Z、90°が+X。範囲はワールド座標で指定します。", "Direction 0° is +Z, 90° is +X. The range is in world coordinates."), "%.1f m");
            changed |= ui::PropertyFloat(ui::Tr("速度", "Speed"), &animation->speed, 0, 1000, defaults.speed, ui::Tr("方向は0°が+Z、90°が+X。範囲はワールド座標で指定します。", "Direction 0° is +Z, 90° is +X. The range is in world coordinates."), "%.1f m/s");
            changed |= ui::PropertyFloat(ui::Tr("方向", "Direction"), &animation->direction, 0, 360, defaults.direction, ui::Tr("方向は0°が+Z、90°が+X。範囲はワールド座標で指定します。", "Direction 0° is +Z, 90° is +X. The range is in world coordinates."), "%.1f °");
            changed |= ui::PropertyBool(ui::Tr("模様を変化", "Evolve Pattern"), &animation->evolveNoise, defaults.evolveNoise,
                ui::Tr("雲の移動に対して模様を遅く流します。オフにすると現在の模様を保って移動します。", "Flows the pattern slower than the clouds move. When off, clouds move keeping their current pattern."));
            if (animation->evolveNoise)
                changed |= ui::PropertyFloat(ui::Tr("模様の速度比", "Pattern Speed Ratio"), &animation->noiseSpeedRatio, 0, 1, defaults.noiseSpeedRatio,
                    ui::Tr("1で模様を維持。小さいほど移動に伴う変化が速くなります。再生停止中は模様も停止します。", "1 keeps the pattern. Lower values change it faster as clouds move. The pattern stops while playback is paused."), "%.2f");
            ui::PropertyLabelEmpty("resetCloudAnimation");
            if (ui::Button(ui::Tr("開始位置へ戻す", "Reset to Start"), ui::kWideButtonWidth)) {
                animation->playing=false;
                if (m_graph.CompileCloud().sourceId==selected->id) m_renderer.ResetCloudMotion();
                changed=true;
            }
            ui::PropertyEnd();
            ui::EndPropertyTable();
        }
        if (changed) { m_graph.MarkCloudDirty(); MarkDocumentChanged(false); }
    } else if (auto* transform = std::get_if<graph::CloudTransformSettings>(&selected->settings)) {
        const graph::CloudTransformSettings defaults;
        bool changed=false;
        if (ui::BeginPropertyTable("CloudTransformRows", ui::Tr("移動 X", "Placement Guides"))) {
            changed |= ui::PropertyFloat(ui::Tr("移動 X", "Offset X"), &transform->translateX, -10000, 10000, defaults.translateX, ui::Tr("元形状からの移動量。", "Offset from the source shape."), "%.1f m");
            changed |= ui::PropertyFloat(ui::Tr("移動 Y", "Offset Y"), &transform->translateY, -10000, 10000, defaults.translateY, ui::Tr("元形状からの移動量。", "Offset from the source shape."), "%.1f m");
            changed |= ui::PropertyFloat(ui::Tr("移動 Z", "Offset Z"), &transform->translateZ, -10000, 10000, defaults.translateZ, ui::Tr("元形状からの移動量。", "Offset from the source shape."), "%.1f m");
            changed |= ui::PropertyBool(ui::Tr("配置ガイド", "Placement Guides"), &transform->showGuides, defaults.showGuides, ui::Tr("選択中に移動後の球を大円で表示します。軸ギズモは残ります。", "While selected, shows the moved spheres as great circles. The axis gizmo remains."));
            ui::EndPropertyTable();
        }
        if (changed) { m_graph.MarkCloudDirty(); MarkDocumentChanged(false); }
    } else if (auto* cloudNoise = std::get_if<graph::CloudNoiseSettings>(&selected->settings)) {
        const graph::CloudNoiseSettings defaults;
        bool changed = false;
        if (ui::BeginPropertyTable("CloudNoiseRows", ui::Tr("横方向のばらつき", "Edge Displacement"))) {
            static const ui::LocalizedText kNoiseTypes[] = {{"Perlin（従来）", "Perlin (Legacy)"}, {"Perlin fBM", "Perlin fBM"},
                                                            {"Perlin-Worley", "Perlin-Worley"}};
            changed |= ui::PropertyCombo(ui::Tr("ノイズの種類", "Noise Type"), &cloudNoise->noiseType, ui::Tr(kNoiseTypes).data(), 3, defaults.noiseType,
                ui::Tr("Perlin は従来の輪郭。Perlin fBM は複数スケールの模様、Perlin-Worley は丸い膨らみと細部の削りを使います。雲本体と影に共通です。", "Perlin gives the legacy outline. Perlin fBM uses multi-scale patterns; Perlin-Worley uses round billows with detail erosion. Shared by the clouds and their shadows."));
            changed |= ui::PropertyFloat(ui::Tr("模様の大きさ", "Pattern Scale"), &cloudNoise->scale, 10.0f, 5000.0f, defaults.scale, ui::Tr("値はメートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("輪郭の変位", "Edge Displacement"), &cloudNoise->displacement, 0.0f, 500.0f, defaults.displacement, ui::Tr("値はメートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("細部の削り", "Detail Erosion"), &cloudNoise->detail, 0.0f, 200.0f, defaults.detail, ui::Tr("値はメートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("境界の柔らかさ", "Edge Softness"), &cloudNoise->feather, 1.0f, 300.0f, defaults.feather, ui::Tr("値はメートル単位。", "In meters."), "%.0f m");
            changed |= ui::PropertyBool(ui::Tr("雲底を平らにする", "Flatten Base"), &cloudNoise->flattenBottom, defaults.flattenBottom,
                ui::Tr("指定した高さより下の密度を削ります。球のない隙間を埋める機能ではありません。", "Removes density below the set height. It does not fill gaps between spheres."));
            if (cloudNoise->flattenBottom) {
                changed |= ui::PropertyFloat(ui::Tr("雲底の高さ", "Cloud Base Height"), &cloudNoise->bottomHeight, -20000.0f, 20000.0f, defaults.bottomHeight,
                    ui::Tr("ワールド座標の高さ。雲の内部を横切る高さに設定すると平らな雲底になります。", "Height in world coordinates. Set it to a height that cuts through the cloud for a flat base."), "%.0f m");
                changed |= ui::PropertyFloat(ui::Tr("雲底のぼかし幅", "Base Feather"), &cloudNoise->bottomFeather, 0.0f, 300.0f, defaults.bottomFeather,
                    ui::Tr("雲底から上方向に密度を立ち上げる幅。0では水平面で切り取ります。", "Height over which density ramps up from the base. 0 cuts flat at the plane."), "%.0f m");
            }
            changed |= DrawCloudDensityRow(&cloudNoise->extinction, defaults.extinction);
            changed |= DrawCloudScatterRows(&cloudNoise->indirectLight, &cloudNoise->scatterSpread, defaults.indirectLight,
                                            defaults.scatterSpread);
            changed |= ui::PropertyFloat("Ambient Light", &cloudNoise->ambientLight, 0.0f, 5.0f, defaults.ambientLight, ui::Tr("形状を一体にしてノイズと密度を評価します。Volume をCloud Output へ接続。", "Combines the shapes into one and evaluates noise and density. Connect Volume to Cloud Output."), "%.2f");
            changed |= ui::PropertyInt(ui::Tr("シード", "Seed"), &cloudNoise->seed, 0, 10000, defaults.seed, ui::Tr("形状を一体にしてノイズと密度を評価します。Volume をCloud Output へ接続。", "Combines the shapes into one and evaluates noise and density. Connect Volume to Cloud Output."));
            ui::EndPropertyTable();
        }
        const auto compiled = m_graph.CompileCloud();
        if (compiled.shapeOverflow) ui::HintText("%s", ui::Tr("形状生成の作業メモリ予算を超えています。球の数や配置密度を下げてください。", "Shape generation exceeds the working memory budget. Reduce the sphere count or placement density."));
        if (!m_renderer.AtmosphericMode() && ui::Button(ui::Tr("大気散乱へ切替", "Use Atmospheric"), ui::kWideButtonWidth)) {
            // ライティングの方式はアンドゥの写しに入らないので段は積まず、未保存の判定だけ映す。
            m_renderer.AtmosphericMode() = true;
            RefreshSceneDirty();
        }
        if (changed) { m_graph.MarkCloudDirty(); MarkDocumentChanged(false); }
    } else if (auto* cloud = std::get_if<graph::CloudNodeSettings>(&selected->settings)) {
        bool changed = false;
        graph::CloudNodeSettings defaults;
        const bool isCloudLayer = selected->kind == graph::NodeKind::CloudLayer;
        if (isCloudLayer) {
            defaults.width = defaults.depth = 12000.0f;
            defaults.thickness = 600.0f;
            defaults.centerY = 500.0f;
            defaults.noiseScale = 1500.0f;
            defaults.motionMode = 1;
        }
        ui::SectionHeader(ui::Tr("動き", "Motion"), ui::Tr("再生中の環境光・反射は固定し、停止後に更新します", "Ambient light and reflections are frozen during playback and update after it stops"));
        if (ui::BeginPropertyTable("cloudMotionRows")) {
            changed |= ui::PropertyBool(ui::Tr("再生", "Play"), &cloud->animate, defaults.animate,
                ui::Tr("風で雲を動かします。オフでその位置に一時停止します。", "Moves clouds with the wind. When off, pauses at the current position."));
            static const ui::LocalizedText kModes[] = {
                {"雲全体を移動", "Move Whole Cloud"}, {"範囲内で模様を流す", "Advect in Range"}, {"流れながら変化", "Evolve While Moving"}};
            changed |= ui::PropertyCombo(ui::Tr("動かし方", "Motion Mode"), &cloud->motionMode, ui::Tr(kModes).data(), 3, defaults.motionMode,
                ui::Tr("全体移動、範囲内の移流、流れながら変化を選べます。変化では模様を雲より遅く進めます。切替時は開始位置へ戻ります。", "Choose moving the whole cloud, advecting within the range, or evolving while moving. Evolving advances the pattern slower than the clouds. Switching resets to the start position."));
            if (cloud->motionMode == 2 || (isCloudLayer && cloud->motionMode == 1)) {
                changed |= ui::PropertyFloat(ui::Tr("模様の速度比", "Pattern Speed"), &cloud->noiseSpeedRatio, 0.0f, 1.0f, defaults.noiseSpeedRatio,
                    ui::Tr("1 で雲と同じ速度（形を維持）、0 で模様を空間に固定。小さいほど移動に伴う形の変化が速くなります。", "1 moves at the cloud speed (keeps the shape), 0 fixes the pattern in space. Lower values change the shape faster as clouds move."), "%.2f");
            }
            changed |= ui::PropertyFloat(ui::Tr("風速", "Wind Speed"), &cloud->windSpeed, 0.0f, 1000.0f, defaults.windSpeed,
                ui::Tr("雲が進む速さ（m/s）。大きいほど速く動きます。", "How fast clouds travel (m/s). Higher is faster."), "%.1f m/s");
            changed |= ui::PropertyFloat(ui::Tr("風向", "Wind Direction"), &cloud->windDirection, -180.0f, 180.0f, defaults.windDirection,
                ui::Tr("進行方向。0 度は +Z、90 度は +X です。", "Direction of travel. 0 deg is +Z, 90 deg is +X."), "%.0f deg");
            ui::PropertyLabelEmpty("resetCloudMotion");
            if (ui::Button(ui::Tr("開始位置へ戻す", "Reset to Start"), ui::kWideButtonWidth)) {
                cloud->animate = false;
                if (m_graph.CompileCloud().sourceId == selected->id)
                    m_renderer.ResetCloudMotion();
                changed = true;
            }
            ui::PropertyEnd();
            ui::EndPropertyTable();
        }
        ui::SectionHeader(ui::Tr("ライティング", "Lighting"));
        if (ui::BeginPropertyTable("cloudLightingRows")) {
            changed |= DrawCloudScatterRows(&cloud->indirectLight, &cloud->scatterSpread, defaults.indirectLight,
                                            defaults.scatterSpread);
            changed |= ui::PropertyFloat("Ambient Light", &cloud->ambientLight, 0.0f, 5.0f, defaults.ambientLight,
                ui::Tr("雲が空と地面反射から受ける環境光の倍率。スカイライト強度に掛け合わせます。\n"
                       "0 は影響なし、1 は従来どおり。地形のスカイライト強度や雲の太陽光・密度は変えません。",
                       "Multiplier for ambient light the clouds receive from the sky and ground reflection. Multiplies the skylight intensity.\n0 has no effect, 1 is the legacy look. Does not change the terrain skylight or the clouds' sunlight or density."), "%.2f");
            ui::EndPropertyTable();
        }
        ui::SectionHeader(ui::Tr("形と配置", "Shape and Placement"));
        if (ui::BeginPropertyTable("cloudNodeRows")) {
            changed |= ui::PropertyBool(ui::Tr("有効", "Enabled"), &cloud->enabled, defaults.enabled);
            changed |= ui::PropertyFloat(ui::Tr("中心 X", "Center X"), &cloud->centerX, -10000.0f, 10000.0f, defaults.centerX,
                                         ui::Tr("雲の中心位置（m）。地形原点からの位置です。", "Cloud center position (m), measured from the terrain origin."), "%.1f m");
            changed |= ui::PropertyFloat(ui::Tr("中心 Z", "Center Z"), &cloud->centerZ, -10000.0f, 10000.0f, defaults.centerZ,
                                         ui::Tr("雲の中心位置（m）。地形原点からの位置です。", "Cloud center position (m), measured from the terrain origin."), "%.1f m");
            changed |= ui::PropertyFloat(ui::Tr("中心高度", "Center Height"), &cloud->centerY, -10000.0f, 10000.0f, defaults.centerY,
                                         ui::Tr("雲の中心の高さ（m）。低くすると山腹や谷へ移ります。", "Height of the cloud center (m). Lower it to move clouds onto slopes or into valleys."), "%.1f m");
            changed |= ui::PropertyFloat(ui::Tr("横幅", "Width"), &cloud->width, 10.0f, 20000.0f, defaults.width,
                                         ui::Tr("雲の X 方向の全幅。大きくすると横へ広がります。", "Full width of the cloud in X. Larger spreads it sideways."), "%.1f m", ImGuiSliderFlags_Logarithmic);
            changed |= ui::PropertyFloat(ui::Tr("奥行き", "Depth"), &cloud->depth, 10.0f, 20000.0f, defaults.depth,
                                         ui::Tr("雲の Z 方向の全幅。大きくすると奥へ広がります。", "Full width of the cloud in Z. Larger spreads it in depth."), "%.1f m", ImGuiSliderFlags_Logarithmic);
            changed |= ui::PropertyFloat(ui::Tr("厚さ", "Thickness"), &cloud->thickness, 10.0f, 20000.0f, defaults.thickness,
                                         ui::Tr("雲の上下方向の全幅。中心高度の上下へ半分ずつ広がります。", "Full vertical extent of the cloud. Spreads half above and half below the center height."), "%.1f m", ImGuiSliderFlags_Logarithmic);
            changed |= ui::PropertyBool(ui::Tr("平らな雲底", "Flat Base"), &cloud->flatBottom, defaults.flatBottom,
                ui::Tr("底を中心高度 − 厚さの半分にそろえ、境界を薄くぼかします。上部の凹凸は残します。", "Aligns the bottom to center height − half the thickness and softens the boundary. The top relief is kept."));
            if (cloud->flatBottom) {
                changed |= ui::PropertyFloat(ui::Tr("雲底の平らさ", "Base Flatness"), &cloud->bottomFlatness, 0.0f, 1.0f, defaults.bottomFlatness,
                    ui::Tr("0 で丸い雲底、1 で従来の平らな雲底。中間値で底の丸みを調整します。", "0 gives a rounded base, 1 the legacy flat base. Values between adjust the roundness."), "%.2f");
            }
            changed |= ui::PropertyFloat(ui::Tr("消散係数", "Extinction"), &cloud->extinction, 0.0001f, 0.2f, defaults.extinction,
                ui::Tr("雲の中を進む光の減衰の強さ（消散係数、1/m）。密度 1 の場所で 1 m 進むごとに光がこの割合で失われます。\n"
                       "大きいほど光を通しにくく、輪郭が硬く雲影が濃くなります。実際の積雲はおよそ 0.02〜0.1 /m。",
                       "How strongly light is attenuated inside the cloud (extinction coefficient, 1/m). At density 1, this fraction of light is lost per meter.\nHigher values let less light through, with harder edges and darker cloud shadows. Real cumulus is about 0.02-0.1 /m."), "%.4f", ImGuiSliderFlags_Logarithmic);
            const char* noiseTypes[] = {"Perlin fBM", "Perlin-Worley"};
            changed |= ui::PropertyCombo(ui::Tr("ノイズの種類", "Noise Type"), &cloud->noiseType, noiseTypes, 2, defaults.noiseType,
                ui::Tr("Perlin fBM は従来の模様。Perlin-Worley は丸い細胞状の膨らみと、Worley による細部の崩しを使います。雲本体と影に共通です。", "Perlin fBM is the legacy pattern. Perlin-Worley uses round cellular billows with Worley detail breakup. Shared by the clouds and their shadows."));
            changed |= ui::PropertyFloat(ui::Tr("模様の大きさ", "Pattern Scale"), &cloud->noiseScale, 10.0f, 20000.0f, defaults.noiseScale,
                                         isCloudLayer
                                             ? ui::Tr("配置の1セルあたりの長さ（m）。繰り返しセル数との積が配置の周期になります。表面ノイズの大きさにも影響します。", "Length of one placement cell (m). Multiplied by the repeat cells, it gives the placement period. Also affects the surface noise size.")
                                             : ui::Tr("ノイズの基準となる長さ（m）。大きいほど大きな膨らみになります。", "Base length of the noise (m). Larger values make larger billows."),
                                         "%.1f m", ImGuiSliderFlags_Logarithmic);
            if (isCloudLayer) {
                changed |= ui::PropertyInt(ui::Tr("繰り返しセル数", "Repeat Cells"), &cloud->cellCount, 1, 32, defaults.cellCount,
                    ui::Tr("横・奥行きに共通の配置周期。範囲内の雲の個数ではありません。大きくすると配置が繰り返すまでの距離が長くなります。高さ方向のセルはありません。", "Placement period shared by width and depth. Not the number of clouds in the range. Larger values lengthen the distance before placement repeats. There are no cells in height."));
                changed |= ui::PropertyFloat(ui::Tr("雲量", "Coverage"), &cloud->coverage, 0.0f, 1.0f, defaults.coverage,
                    ui::Tr("分布の中を雲で覆う量。0 で雲なし、1 で隙間が少なくなります。", "How much of the distribution is covered by cloud. 0 is clear; 1 leaves few gaps."), "%.2f");
            } else changed |= ui::PropertyFloat(ui::Tr("形の崩し", "Shape Breakup"), &cloud->shapeStrength, 0.0f, 1.0f, defaults.shapeStrength,
                                         ui::Tr("楕円体の輪郭をノイズで削ります。大きいほど形が崩れます。", "Erodes the ellipsoid outline with noise. Higher breaks the shape up more."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("細部の崩し", "Detail Breakup"), &cloud->detailStrength, 0.0f, 1.0f, defaults.detailStrength,
                                         ui::Tr("細かな密度の抜けを加えます。大きいほど縁がほぐれます。", "Adds fine holes in density. Higher frays the edges more."), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("縁の柔らかさ", "Edge Softness"), &cloud->edgeSoftness, 0.02f, 1.0f, defaults.edgeSoftness,
                                         ui::Tr("輪郭から内側へ密度が増す幅の割合。大きいほど薄く柔らかくなります。", "Fraction over which density ramps up inward from the outline. Higher is thinner and softer."), "%.2f");
            changed |= ui::PropertyInt(ui::Tr("シード", "Seed"), &cloud->seed, 0, 10000, defaults.seed);
            ui::EndPropertyTable();
        }
        if (!m_renderer.AtmosphericMode() && ui::Button(ui::Tr("大気散乱へ切替", "Use Atmospheric"), ui::kWideButtonWidth)) {
            // ライティングの方式はアンドゥの写しに入らないので段は積まず、未保存の判定だけ映す。
            m_renderer.AtmosphericMode() = true;
            RefreshSceneDirty();
        }
        if (changed) {
            m_graph.MarkCloudDirty();
            MarkDocumentChanged(false);
        }
    } else if (auto* plume = std::get_if<graph::SnowPlumeSettings>(&selected->settings)) {
        const graph::SnowPlumeSettings defaults;
        bool changed = false;
        const auto compiled = m_graph.CompileSnowPlumes();
        const auto found = std::find_if(compiled.begin(), compiled.end(),
                                        [&](const auto& c) { return c.node == selected->id; });
        const bool fromWind = found != compiled.end() && found->fromWindField;
        if (found != compiled.end() && found->maskPin == 0) ui::HintText("%s", ui::Tr("Source が未接続なので何も出ない", "Source isn't connected, so nothing is shown"));
        ui::SectionHeader(ui::Tr("発生", "Emission"));
        if (ui::BeginPropertyTable("snowPlumeSource")) {
            changed |= ui::PropertyFloat(ui::Tr("しきい値", "Threshold"), &plume->threshold, 0.0f, 0.99f, defaults.threshold,
                                         ui::Tr("Source がこれ以下の所からは出さない。上の値ほど強い所に絞られる", "Nothing spawns where Source is at or below this. Higher values restrict it to stronger areas"), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("発生の割合", "Spawn Ratio"), &plume->coverage, 0.0f, 1.0f, defaults.coverage,
                                         ui::Tr("Source が 1 の所で帯が出る割合。下げると間引かれてまばらになる", "Fraction of ribbons that appear where Source is 1. Lower values thin them out"), "%.2f");
            changed |= ui::PropertyInt(ui::Tr("種の数（一辺）", "Seeds per Side"), &plume->seedsPerSide, 4, 256, defaults.seedsPerSide,
                                       ui::Tr("地形の一辺をこの数に分け、各マスから最大 1 本の帯を出す。多いほど密で重い", "Divides each side of the terrain into this many cells, each emitting at most one ribbon. More is denser and heavier"));
            changed |= ui::PropertyInt(ui::Tr("シード", "Seed"), &plume->seed, 0, 1000000, defaults.seed);
            ui::EndPropertyTable();
        }
        ui::SectionHeader(ui::Tr("形", "Shape"));
        if (ui::BeginPropertyTable("snowPlumeShape")) {
            changed |= ui::PropertyFloat(ui::Tr("長さ", "Length"), &plume->lengthMeters, 1.0f, 5000.0f, defaults.lengthMeters,
                                         ui::Tr("風下へ伸びる長さ。帯ごとに ±10% ばらつく", "Length stretching downwind. Each ribbon varies by ±10%"), "%.0f m", ImGuiSliderFlags_Logarithmic);
            changed |= ui::PropertyFloat(ui::Tr("根元の幅", "Root Width"), &plume->widthStart, 0.1f, 2000.0f, defaults.widthStart,
                                         ui::Tr("種の間隔（地形の一辺 ÷ 種の数）の 1.3 倍が下限。それより細くしても変わらない"
                                                "（隣の帯と必ず重ねるため）。細くしたいときは種の数を増やす",
                                                "The minimum is 1.3x the seed spacing (terrain side ÷ seeds). Narrower values have no effect (ribbons must overlap their neighbors). Increase the seeds to make them thinner"),
                                         "%.1f m", ImGuiSliderFlags_Logarithmic);
            changed |= ui::PropertyFloat(ui::Tr("先端の幅", "Tip Width"), &plume->widthEnd, 0.1f, 2000.0f, defaults.widthEnd,
                                         ui::Tr("風下へ行くほどこの幅まで広がる。根元の幅（下限を掛けた後）より細くはならない", "Widens to this toward the downwind end. Never narrower than the root width (after its minimum)"),
                                         "%.1f m", ImGuiSliderFlags_Logarithmic);
            changed |= ui::PropertyFloat(ui::Tr("持ち上がり", "Lift"), &plume->lift, 0.0f, 1000.0f, defaults.lift,
                                         ui::Tr("稜線を越えてから浮き上がる高さ", "Height the ribbon rises after crossing the ridge"), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("沈み込み", "Sink"), &plume->sink, 0.0f, 1000.0f, defaults.sink,
                                         ui::Tr("先端までに風下の斜面側へ下がる高さ。地形の下へは潜らない", "Height it drops toward the lee slope by the tip. Never goes below the terrain"), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("風上の助走", "Upwind Run-up"), &plume->upwind, 0.0f, 1000.0f, defaults.upwind,
                                         ui::Tr("稜線の風上側へ帯を延ばす長さ。斜面を這って立ち上がり、稜線でいちばん濃くなって剥がれる。"
                                                "0 だと稜線の風下から急に湧いて見える",
                                                "How far the ribbon extends upwind of the ridge. It creeps up the slope, is densest at the ridge, then lifts off. At 0 it appears to spring up suddenly on the lee side"), "%.0f m");
            changed |= ui::PropertyFloat(ui::Tr("斜面に沿う", "Follow Slope"), &plume->slopeFollow, 0.0f, 1.0f, defaults.slopeFollow,
                                         ui::Tr("風下の斜面が落ちるぶんを追う割合。0 でまっすぐ流れ、1 で斜面に沿って谷へ下りる。"
                                                "上のシートほど追わないので、谷へ覆いかぶさる楔の形になる",
                                                "How much it follows the lee slope downward. 0 flows straight, 1 follows the slope into the valley. Upper sheets follow less, forming a wedge that overhangs the valley"), "%.2f");
            changed |= ui::PropertyInt(ui::Tr("シートの数", "Sheets"), &plume->sheets, 1, 3, defaults.sheets,
                                       ui::Tr("1 本の帯に重ねる層の数。2 枚目以降は上に薄く広く重なり、厚みが出る", "Number of layers per ribbon. Later sheets stack above, thinner and wider, adding depth"));
            ui::EndPropertyTable();
        }
        ui::SectionHeader(ui::Tr("見え方", "Appearance"));
        if (ui::BeginPropertyTable("snowPlumeLook")) {
            changed |= ui::PropertyFloat(ui::Tr("不透明度", "Opacity"), &plume->opacity, 0.0f, 1.0f, defaults.opacity, nullptr, "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("塊の大きさ", "Puff Size"), &plume->puffSize, 1.0f, 1000.0f, defaults.puffSize,
                                         ui::Tr("雪煙の濃淡の基本の大きさ", "Base size of the density variation in the blowing snow"), "%.0f m", ImGuiSliderFlags_Logarithmic);
            changed |= ui::PropertyFloat(ui::Tr("乱れ", "Turbulence"), &plume->turbulence, 0.0f, 1.0f, defaults.turbulence,
                                         ui::Tr("帯の蛇行と、輪郭のちぎれ具合", "Meandering of the ribbons and how ragged their edges are"), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("前方散乱", "Forward Scatter"), &plume->anisotropy, 0.0f, 0.95f, defaults.anisotropy,
                                         ui::Tr("逆光で縁が光る強さ（位相関数の g）", "How strongly edges glow when backlit (phase function g)"), "%.2f");
            ui::EndPropertyTable();
        }
        ui::SectionHeader(ui::Tr("動き", "Motion"));
        if (ui::BeginPropertyTable("snowPlumeMotion")) {
            changed |= ui::PropertyFloat(ui::Tr("突風", "Gust"), &plume->gust, 0.0f, 1.0f, defaults.gust,
                                         ui::Tr("帯ごとに位相をずらして、長さと濃さを時間で揺らす", "Varies length and density over time, with a different phase per ribbon"), "%.2f");
            changed |= ui::PropertyFloat(ui::Tr("ループ長", "Loop Length"), &plume->loopSeconds, 1.0f, 600.0f, defaults.loopSeconds,
                                         ui::Tr("この秒数で動きが完全に一巡する（継ぎ目のないループ）", "The motion completes one full cycle in this many seconds (a seamless loop)"), ui::Tr("%.1f 秒", "%.1f s"));
            if (fromWind) {
                ui::PropertyValue(ui::Tr("風", "Wind"), ui::Tr("%.0f° / %.1f m/s（Wind Field）", "%.0f° / %.1f m/s (Wind Field)"), found->windDirection, found->windSpeed);
            } else {
                changed |= ui::PropertyFloat(ui::Tr("風向", "Wind Direction"), &plume->windDirection, 0.0f, 360.0f, defaults.windDirection,
                                             ui::Tr("Source の上流に Wind Field が無いときの風向。0 が +Z、90 が +X", "Wind direction when there is no Wind Field upstream of Source. 0 is +Z, 90 is +X"), "%.0f°");
                changed |= ui::PropertyFloat(ui::Tr("風速", "Wind Speed"), &plume->windSpeed, 0.0f, 100.0f, defaults.windSpeed,
                                             ui::Tr("雪煙の濃淡が流れる速さ", "Speed at which the density variation drifts"), "%.1f m/s");
            }
            ui::EndPropertyTable();
        }
        // 評価に効くのは Source の接続だけで、設定は描画の値。グラフの版は上げない。
        if (changed) MarkDocumentChanged(false);
    } else if (auto* scatter = std::get_if<graph::ModelScatterSettings>(&selected->settings)) {
        bool changed = false;
        if (ui::BeginPropertyTable("modelScatterSettings", ui::Tr("Scale マスクの最小倍率", "LOD Distance Scale"))) {
            changed |= ui::PropertyInt(ui::Tr("シード", "Seed"),&scatter->seed,0,1000000,1);
            changed |= ui::PropertyFloat(ui::Tr("描画距離", "Draw Distance"), &scatter->maxDistance, 0, 100000, 0,
                ui::Tr("この距離より遠いモデルを描画対象から外します。0は距離制限なし。影にも適用します", "Models farther than this are not drawn. 0 means no limit. Also applies to shadows"), "%.0f m");
            changed |= ui::PropertyBool(ui::Tr("点の直径に合わせる", "Fit Point Diameter"),&scatter->usePointSize,true,
                ui::Tr("モデルの最大寸法を、点の直径（Scatter / Crumbling の「最小の直径」〜「最大の直径」）に合わせます。"
                       "オフならモデルの実寸で置きます",
                       "Fits the model's largest dimension to the point diameter (between Scatter / Crumbling's minimum and maximum diameter). When off, models are placed at real size"));
            // 対数のスライダーにして 1.0 付近を細かく動かせるようにする。
            const char* kScaleTooltip = ui::Tr("株ごとの倍率はこの範囲から選ぶ。大きくすると描画と影の負荷が増える",
                                               "Each plant's scale is picked from this range. Larger values cost more to draw and shadow");
            changed |= ui::PropertyFloat(ui::Tr("最小スケール", "Min Scale"),&scatter->scaleMin,graph::kModelScatterScaleMin,graph::kModelScatterScaleMax,
                                         0.8f,kScaleTooltip,"%.2f",ImGuiSliderFlags_Logarithmic);
            changed |= ui::PropertyFloat(ui::Tr("最大スケール", "Max Scale"),&scatter->scaleMax,graph::kModelScatterScaleMin,graph::kModelScatterScaleMax,
                                         1.2f,kScaleTooltip,"%.2f",ImGuiSliderFlags_Logarithmic);
            changed |= ui::PropertyFloat(ui::Tr("Scale マスクの最小倍率", "Scale Mask Min"),&scatter->sizeAtZero,0.05f,1.0f,1.0f,
                ui::Tr("Scatter の Scale 入力に繋いだマスクが 0（黒）の所の、モデルの倍率。1（白）の所は等倍で、間はなめらかに変わる。"
                       "森林限界へ向かって木を低くする、などに使う。1 ならマスクを使わない。"
                       "下の最小・最大スケール（株ごとの乱数）にさらに掛かる",
                       "Model scale where the mask connected to Scatter's Scale input is 0 (black). Where it is 1 (white) the scale is 1x, blending smoothly in between. Use it to shrink trees toward the tree line, for example. At 1 the mask is unused. Multiplies the min / max scale below (random per plant)"),"%.2f");
            {
                // 今どう効いているかを 1 行で出す（マスクの 0 が何倍か、を値を読み替えずに分かるように）。
                const graph::Node* source = selected->inputs.empty() ? nullptr : m_graph.FindUpstreamNodeForPin(selected->inputs[0].id);
                const bool isScatter = source != nullptr && source->kind == graph::NodeKind::Scatter && source->inputs.size() > 3;
                const bool connected = isScatter && m_graph.FindUpstreamNodeForPin(source->inputs[3].id) != nullptr;
                if (!isScatter) ui::PropertyValue(ui::Tr("Scale マスク", "Scale Mask"), "%s", ui::Tr("なし（Scatter の点だけが持つ）", "None (only Scatter points have one)"));
                else if (!connected) ui::PropertyValue(ui::Tr("Scale マスク", "Scale Mask"), "%s", ui::Tr("未接続（等倍）", "Not connected (1x)"));
                else if (scatter->sizeAtZero >= 1.0f) ui::PropertyValue(ui::Tr("Scale マスク", "Scale Mask"), "%s", ui::Tr("接続中だが使わない（最小倍率が 1）", "Connected but unused (minimum is 1)"));
                else ui::PropertyValue(ui::Tr("Scale マスク", "Scale Mask"), ui::Tr("黒 %.2f 倍 → 白 等倍", "Black %.2fx → White 1x"), scatter->sizeAtZero);
            }
            changed |= ui::PropertyFloat(ui::Tr("地表に沿う", "Align to Surface"),&scatter->alignToNormal,0,1,1);
            changed |= ui::PropertyFloat(ui::Tr("接地オフセット", "Ground Offset"),&scatter->offset,-10000,10000,0,ui::Tr("負の値で地面へ埋め込みます", "Negative values sink models into the ground"),"%.3f m");
            changed |= ui::PropertyBool(ui::Tr("LOD 自動", "Auto LOD"),&scatter->autoLod,true,
                ui::Tr("画面に映る大きさで LOD を切り替えます。切り替えの画面サイズはモデルのプロパティで設定します", "Switches LOD by on-screen size. Set the switch sizes in the model's properties"));
            if (scatter->autoLod)
                changed |= ui::PropertyFloat(ui::Tr("LOD 距離の倍率", "LOD Distance Scale"),&scatter->lodBias,0.01f,100.0f,1.0f,
                    ui::Tr("切り替わる距離に掛けます。小さくすると近くから簡略な段階になり軽くなります", "Multiplies the switch distances. Lower values use simpler levels closer in, which is lighter"),"%.2f");
            else
                changed |= ui::PropertyInt("LOD",&scatter->lod,0,16,0,ui::Tr("モデルにないLODは最も近い段階を使います", "LODs the model doesn't have use the nearest level"));
            ui::EndPropertyTable();
        }
        int remove = -1;
        if (ui::BeginPropertyTable("scatterModels")) {
            for (size_t i=0;i<scatter->models.size();++i) {
                ImGui::PushID(static_cast<int>(i));
                auto& choice=scatter->models[i];
                const auto label=std::string(ui::Tr("モデル ", "Model "))+std::to_string(i+1);
                changed |= DrawModelSlotRow(label.c_str(), choice.model, selected->id, i);
                changed |= ui::PropertyFloat(ui::Tr("出現比率", "Weight"),&choice.weight,0,1000,1);
                ui::PropertyLabel(ui::Tr("候補", "Candidate")); if(ui::Button(ui::Tr("削除", "Delete"))) remove=static_cast<int>(i); ui::PropertyEnd();
                ImGui::PopID();
            }
            ui::EndPropertyTable();
        }
        if(remove>=0) { scatter->models.erase(scatter->models.begin()+remove); changed=true; }
        if(ui::Button(ui::Tr("モデルを追加", "Add Model"),ui::kWideButtonWidth)) {
            scatter->models.push_back({m_models.empty()?0:m_models.front().id,1}); changed=true;
        }
        if(changed) { m_graph.MarkDirty(); MarkDocumentChanged(false); }
    } else if (auto* place = std::get_if<graph::ModelPlaceSettings>(&selected->settings)) {
        bool changed = false;
        const graph::ModelPlaceSettings defaults;
        if (ui::BeginPropertyTable("modelPlaceSettings", ui::Tr("LOD 距離の倍率", "LOD Distance Scale"))) {
            changed |= DrawModelSlotRow(ui::Tr("モデル", "Model"), place->model, selected->id, 0);
            changed |= ui::PropertyFloat(ui::Tr("接地オフセット", "Ground Offset"), &place->offset, -10000, 10000, defaults.offset,
                ui::Tr("接地点（標高）からモデルを上下へずらす。負の値で基礎を地面へ埋めます", "Shifts the model up or down from the ground point (elevation). Negative values sink the foundation into the ground"), "%.3f m");
            changed |= ui::PropertyFloat(ui::Tr("描画距離", "Draw Distance"), &place->maxDistance, 0, 100000, defaults.maxDistance,
                ui::Tr("この距離より遠いモデルを描画対象から外します。0は距離制限なし。影にも適用します", "Models farther than this are not drawn. 0 means no limit. Also applies to shadows"), "%.0f m");
            changed |= ui::PropertyBool(ui::Tr("LOD 自動", "Auto LOD"), &place->autoLod, defaults.autoLod,
                ui::Tr("画面に映る大きさで LOD を切り替えます。切り替えの画面サイズはモデルのプロパティで設定します", "Switches LOD by on-screen size. Set the switch sizes in the model's properties"));
            if (place->autoLod)
                changed |= ui::PropertyFloat(ui::Tr("LOD 距離の倍率", "LOD Distance Scale"), &place->lodBias, 0.01f, 100.0f, defaults.lodBias,
                    ui::Tr("切り替わる距離に掛けます。小さくすると近くから簡略な段階になり軽くなります", "Multiplies the switch distances. Lower values use simpler levels closer in, which is lighter"), "%.2f");
            else
                changed |= ui::PropertyInt("LOD", &place->lod, 0, 16, defaults.lod, ui::Tr("モデルにないLODは最も近い段階を使います", "LODs the model doesn't have use the nearest level"));
            ui::EndPropertyTable();
        }
        // 位置は地形の UV で持ち、中心からの m（東が +X、南が +Z）で見せる。
        const float sizeMeters = std::max(m_renderer.PlaneSize(), 1e-3f);
        const float half = sizeMeters * 0.5f;
        const float baseElevation = TerrainBaseElevation();
        const auto terrainElevation = [&](float u, float v) {
            return m_renderer.Evaluator().Heightfield().Sample(u, v) * m_renderer.DisplacementScale() + baseElevation;
        };
        const auto atTarget = [&](graph::ModelPlacement& placement) {
            const auto& target = m_renderer.GetCamera().Target();
            placement.u = std::clamp(target.x / sizeMeters + 0.5f, 0.0f, 1.0f);
            placement.v = std::clamp(target.z / sizeMeters + 0.5f, 0.0f, 1.0f);
            placement.elevationMeters = terrainElevation(placement.u, placement.v);
        };
        int remove = -1;
        for (size_t i = 0; i < place->placements.size(); ++i) {
            ImGui::PushID(static_cast<int>(i));
            auto& placement = place->placements[i];
            ui::SectionHeader((std::string(ui::Tr("配置 ", "Placement ")) + std::to_string(i + 1)).c_str());
            if (ui::BeginPropertyTable("placementRows", ui::Tr("位置 X（東）", "Position Z (South)"))) {
                float x = (placement.u - 0.5f) * sizeMeters, z = (placement.v - 0.5f) * sizeMeters;
                if (ui::PropertyFloat(ui::Tr("位置 X（東）", "Position X (East)"), &x, -half, half, 0.0f, ui::Tr("地形の中心からの距離（m）。東が正", "Distance from the terrain center (m). East is positive"), "%.2f m")) {
                    placement.u = std::clamp(x / sizeMeters + 0.5f, 0.0f, 1.0f); changed = true;
                }
                if (ui::PropertyFloat(ui::Tr("位置 Z（南）", "Position Z (South)"), &z, -half, half, 0.0f, ui::Tr("地形の中心からの距離（m）。南が正", "Distance from the terrain center (m). South is positive"), "%.2f m")) {
                    placement.v = std::clamp(z / sizeMeters + 0.5f, 0.0f, 1.0f); changed = true;
                }
                changed |= ui::PropertyFloat(ui::Tr("標高", "Elevation"), &placement.elevationMeters, baseElevation - 100.0f,
                    baseElevation + m_renderer.DisplacementScale() + 100.0f, baseElevation,
                    ui::Tr("接地点（モデルの底面の中心）の標高。地形には追従しないので、敷地を Grading で均してこの高さに合わせる", "Elevation of the ground point (center of the model's bottom). It doesn't follow the terrain, so level the pad with Grading to match this height"), "%.2f m");
                changed |= ui::PropertyFloat(ui::Tr("方位", "Heading"), &placement.yawDegrees, -180.0f, 180.0f, 0.0f,
                    ui::Tr("上から見て時計回りの回転。0 でモデルの +X が東、+Z が南を向く", "Clockwise rotation seen from above. At 0 the model's +X faces east and +Z faces south"), "%.1f°");
                changed |= ui::PropertyFloat(ui::Tr("倍率", "Scale"), &placement.scale, graph::kModelPlaceScaleMin, graph::kModelPlaceScaleMax, 1.0f,
                    ui::Tr("モデルの実寸に掛ける倍率", "Multiplier on the model's real size"), "%.3f", ImGuiSliderFlags_Logarithmic);
                ui::PropertyValue(ui::Tr("地形の標高", "Terrain Elevation"), "%.2f m", terrainElevation(placement.u, placement.v));
                ui::PropertyLabel(ui::Tr("操作", "Actions"));
                if (ui::Button(ui::Tr("地形の高さへ", "To Terrain"))) { placement.elevationMeters = terrainElevation(placement.u, placement.v); changed = true; }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ui::Tr("標高を、今の地形（均した後）のこの位置の高さにする", "Sets the elevation to the current terrain height here (after leveling)"));
                ImGui::SameLine();
                if (ui::Button(ui::Tr("注視点へ", "To Target"))) { atTarget(placement); changed = true; }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", ui::Tr("ビューポートの注視点（回転の中心）の位置へ移し、標高を地形に合わせる", "Moves to the viewport's target (orbit center) and matches the elevation to the terrain"));
                ImGui::SameLine();
                if (ui::Button(ui::Tr("削除", "Delete"))) remove = static_cast<int>(i);
                ui::PropertyEnd();
                ui::EndPropertyTable();
            }
            ImGui::PopID();
        }
        if (remove >= 0) { place->placements.erase(place->placements.begin() + remove); changed = true; }
        ImGui::BeginDisabled(place->placements.size() >= graph::kModelPlaceMaxPlacements);
        if (ui::Button(ui::Tr("配置を追加", "Add Placement"), ui::kWideButtonWidth)) {
            graph::ModelPlacement placement;
            atTarget(placement);
            place->placements.push_back(placement); changed = true;
        }
        ImGui::EndDisabled();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
            ImGui::SetTooltip("%s", ui::Tr("ビューポートの注視点の位置に、地形の高さで置く", "Places at the viewport's target, at the terrain height"));
        ui::SectionHeader(ui::Tr("敷地（Pad）", "Pad"));
        if (ui::BeginPropertyTable("modelPlacePadRows", ui::Tr("余白", "Margin"))) {
            changed |= ui::PropertyFloat(ui::Tr("余白", "Margin"), &place->padMarginMeters, 0.0f, graph::kModelPlacePadMarginMax, defaults.padMarginMeters,
                ui::Tr("敷地を外へ広げる幅（m）。敷地は接地点の標高の平らな面で、Grading が地形をこれに合わせて均す", "Width (m) to extend the pad outward. The pad is a flat surface at the ground point's elevation; Grading levels the terrain to it"), "%.1f m");
            if (place->padPolygon.empty()) ui::PropertyValue(ui::Tr("形", "Shape"), "%s", ui::Tr("モデルの外形（矩形）", "Model bounds (rectangle)"));
            else {
                ui::PropertyValue(ui::Tr("形", "Shape"), ui::Tr("多角形（%zu 点）", "Polygon (%zu points)"), place->padPolygon.size());
                ui::PropertyLabel(ui::Tr("多角形", "Polygon"));
                if (ui::Button(ui::Tr("矩形に戻す", "Rectangle"))) { place->padPolygon.clear(); changed = true; }
                ui::PropertyEnd();
            }
            ui::EndPropertyTable();
        }
        if (changed) { m_graph.MarkDirty(); MarkDocumentChanged(false); }
    } else if (selected->kind == graph::NodeKind::ModelMerge || selected->kind == graph::NodeKind::ModelOutput) {
        // 設定を持たない。説明はノード名の横の「?」（NodeHelpText）。
    } else if (selected->kind == graph::NodeKind::Terrain) {
        // CompileLayers は何も繋がっていなくてもベースのレイヤーを 1 つ出す（空にはならない）ので、
        // 実寸を持つチェーンの根があるかで判定する。
        if (m_graph.FindChainScale(0) == nullptr) {
            ui::HintText("%s", ui::Tr("地形グラフの Output に何も繋がっていないので、Result は空になる", "Nothing is connected to the terrain graph's Output, so Result is empty"));
        }
    } else if (selected->kind == graph::NodeKind::CloudOutput) {
        if (!m_renderer.AtmosphericMode() && ui::Button(ui::Tr("大気散乱へ切替", "Use Atmospheric"), ui::kWideButtonWidth)) {
            // ライティングの方式はアンドゥの写しに入らないので段は積まず、未保存の判定だけ映す（他の切替と同じ）。
            m_renderer.AtmosphericMode() = true; m_pendingWorkEnvironmentSave = true;
            RefreshSceneDirty();
        }
    } else if (std::get_if<graph::PathNodeSettings>(&selected->settings) != nullptr) {
        if (DrawPathSettings(*selected)) {
            m_graph.MarkDirty();
            MarkDocumentChanged();
        }
    } else if (std::get_if<graph::ShoulderNodeSettings>(&selected->settings) != nullptr) {
        if (DrawShoulderSettings(*selected)) {
            m_graph.MarkDirty();
            MarkDocumentChanged(false);
        }
    } else if (std::get_if<graph::LaneMarkingNodeSettings>(&selected->settings) != nullptr) {
        if (DrawLaneMarkingSettings(*selected)) {
            m_graph.MarkDirty();
            MarkDocumentChanged(false);
        }
    } else if (std::get_if<graph::RoadMeshNodeSettings>(&selected->settings) != nullptr) {
        if (DrawRoadMeshSettings(*selected)) {
            m_graph.MarkDirty();
            MarkDocumentChanged(false);
        }
    } else if (std::get_if<graph::RoadPathNodeSettings>(&selected->settings) != nullptr) {
        // 平面の点とエッジは Path と同じ欄、その下に縦断とバンク角。
        // **縦断・バンクの編集ではグラフの版を上げない。** 読むのは路面（PrepareRoadMeshes が毎フレーム
        // ノードを直接読んでハッシュで作り直す）だけで、地形の評価には効かない。版を上げると Model Scatter
        // の点の評価器と本体のスタックが毎フレーム組み直され、縦断ポイントのドラッグが重くなっていた。
        const bool planarChanged = DrawPathSettings(*selected);
        const bool profileChanged = DrawRoadPathSettings(*selected);
        if (planarChanged) {
            m_graph.MarkDirty();
            MarkDocumentChanged();
        } else if (profileChanged) {
            MarkDocumentChanged(false);
        }
    } else {
    }
}

}  // namespace tg
