// ビューポートパネルと、その上の入力（軌道 / ライトドラッグ / ブラシ）、
// 重ねて描くギズモ類。

#include "app/Application.h"

#include "app/ApplicationUiHelpers.h"
#include "core/FileDialog.h"
#include "core/Log.h"
#include "io/ProjectIo.h"
#include "ui/UiStyle.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <DirectXMath.h>
#include <Windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

namespace tg {

compositor::MaterialLayer* Application::CurrentPaintLayer() {
    if (!m_paintMode) {
        return nullptr;
    }

    // 選択中ノードのレイヤーがペイントの対象。
    // 単独で開いた地形はメインのビューポートに出ていないので、そこでは塗らない。
    graph::Node* node = m_graph.FindMutableNode(m_selectedGraphNode);
    if (node != nullptr && node->component == 0 && DetachedTerrain()) return nullptr;
    auto* settings =
        (node != nullptr) ? std::get_if<graph::LayerNodeSettings>(&node->settings) : nullptr;
    compositor::MaterialLayer* layer = (settings != nullptr) ? &settings->layer : nullptr;

    if (layer == nullptr || layer->mask.source != compositor::MaskSource::Paint ||
        layer->mask.paint == compositor::kNoPaintMask) {
        return nullptr;
    }
    return layer;
}

namespace {
// ビューポートに重ねる描き込み（統計・凡例）の下地と文字。明るい素材の上でも読めるように暗く敷く。
constexpr ImU32 kOverlayBackground = IM_COL32(8, 10, 12, 190);
constexpr ImU32 kOverlayText = IM_COL32(235, 235, 235, 255);

// 3 桁ごとに区切る。**桁数の多い数はそのままだと読めない。**
std::string GroupDigits(uint64_t value) {
    std::string digits = std::to_string(value);
    for (int i = static_cast<int>(digits.size()) - 3; i > 0; i -= 3) {
        digits.insert(static_cast<size_t>(i), ",");
    }
    return digits;
}
}  // namespace

// ビューポートに重ねる操作。表示モードの切り替えと、重ねる情報の切り替え。
//
// トップメニューではなくビューポートの中に置く。見ている場所から目を離さずに
// 切り替えられ、いまどの表示なのかも常に見える。
void Application::DrawViewportOverlay(const ImVec2& viewportMin, const ImVec2& viewportMax) {
    const float margin = ui::Scaled(10.0f);
    ImGui::SetCursorScreenPos(ImVec2(viewportMin.x + margin, viewportMin.y + margin));

    renderer::DebugView& current = m_renderer.Debug();
    const char* label = kDebugViewLabels[static_cast<size_t>(current)].Get();

    // 既定以外の表示は見落としやすいので、ボタンの文字を強調する。
    const bool highlighted = (current != renderer::DebugView::Shaded);
    if (highlighted) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::WarnColor());
    }
    // ビューポートに重ねる 2 つのボタンは、メニューバーと同じ暗さの地にする（ユーザー指定 2026-11-24）。
    // 明るい 3D の上でも浮きすぎない。ホバー・押下の色はテーマのまま。
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
    const bool viewClicked = ImGui::Button(label);
    ImGui::PopStyleColor();
    if (viewClicked) {
        ImGui::OpenPopup("##viewportViewMenu");
    }
    if (highlighted) {
        ImGui::PopStyleColor();
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", ui::Tr("ビューポートに何を表示するか", "What the viewport shows"));
    }

    if (ImGui::BeginPopup("##viewportViewMenu")) {
        for (int i = 0; i < IM_ARRAYSIZE(kDebugViewLabels); ++i) {
            const auto view = static_cast<renderer::DebugView>(i);
            if (ImGui::Selectable(kDebugViewLabels[i].Get(), current == view)) {
                current = view;
            }
        }
        ImGui::EndPopup();
    }

    // --- 重ねる情報の切り替え ------------------------------------------------
    // FPS / 統計 / ハイトの範囲。どれもビューポートに重ねて出すものなので、
    // トップメニューではなくここに置く。切り替えたその場で設定に覚える。
    // 出口ノードの表示フラグで隠しているものがあれば、ボタンの文字を強調して隠したまま忘れないようにし、
    // メニューに「すべて表示」を出す。フラグは作業中だけの切り替えで、シーンにもアプリの設定にも保存しない。
    const size_t hiddenOutputs = HiddenOutputCount();
    ImGui::SameLine();
    const bool hiding = hiddenOutputs > 0;
    if (hiding) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::WarnColor());
    }
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
    const bool displayClicked = ImGui::Button(ui::Tr("表示", "Display"));
    ImGui::PopStyleColor();
    if (displayClicked) {
        ImGui::OpenPopup("##viewportDisplayMenu");
    }
    if (hiding) {
        ImGui::PopStyleColor();
    }
    if (ImGui::IsItemHovered()) {
        if (hiding) {
            ImGui::SetTooltip(ui::Tr("ビューポートに重ねる情報と、出口の表示。\nいま %zu 個の出口ノードを表示フラグで隠しています",
                                     "Overlays on the viewport and output display.\n%zu output nodes are hidden by their display flags"),
                              hiddenOutputs);
        } else {
            ImGui::SetTooltip("%s", ui::Tr("ビューポートに重ねる情報と、出口の表示", "Overlays on the viewport and output display"));
        }
    }
    if (ImGui::BeginPopup("##viewportDisplayMenu")) {
        io::DisplaySettings& settings = m_settings.Display();
        bool changed = false;
        changed |= ImGui::MenuItem("FPS", nullptr, &settings.showFps);
        changed |= ImGui::MenuItem(ui::Tr("統計", "Stats"), nullptr, &settings.showStats);
        changed |= ImGui::MenuItem(ui::Tr("ハイトの範囲", "Height Range"), nullptr, &settings.showHeightGuide);
        if (changed) {
            m_settings.Save();
        }
        ImGui::Separator();
        if (ImGui::MenuItem(ui::Tr("すべて表示", "Show All"), nullptr, false, hiding)) {
            m_hiddenOutputs.clear();
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", ui::Tr("出口ノード（Output / Mesh Output / Model Output / Snow Plume / Cloud Output）の\n"
                                           "表示フラグを全部上げる。フラグはシーン階層の目で切り替える",
                                           "Turn on the display flags of all output nodes\n"
                                           "(Output / Mesh Output / Model Output / Snow Plume / Cloud Output).\n"
                                           "Each flag is toggled by its eye in the Scene Hierarchy"));
        }
        ImGui::EndPopup();
    }

    // --- 歩行モード ----------------------------------------------------------
    // 入っている間は文字を強調する。Tab でカーソルを出せば、このボタンでも抜けられる（ふだんは Esc で抜ける）。
    ImGui::SameLine();
    const bool walking = WalkModeActive();
    if (walking) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::WarnColor());
    }
    ImGui::PushStyleColor(ImGuiCol_Button, ImGui::GetStyleColorVec4(ImGuiCol_MenuBarBg));
    const bool walkClicked = ImGui::Button(DriveModeActive() ? ui::Tr("運転中", "Driving")
                                           : walking           ? ui::Tr("歩行中", "Walking")
                                                               : ui::Tr("歩く", "Walk"));
    ImGui::PopStyleColor();
    if (walking) {
        ImGui::PopStyleColor();
    }
    if (walkClicked) {
        RequestWalkMode(!walking);
    }
    if (!walking && ImGui::IsItemHovered()) {
        ImGui::SetTooltip("%s", ui::Tr("注視点の場所に人形（身長 1.8 m）を置き、地形の上を歩く（場所を指すなら、地形を右クリック →「ここから歩く」）。\n"
                                       "WASD: 歩く / Shift: 走る / Ctrl: 高速移動 / Space: ジャンプ / マウス: 見回す / Tab: カーソルを出す / Esc: 終了",
                                       "Place a mannequin (1.8 m tall) at the camera target and walk on the terrain.\n"
                                       "WASD: walk / Shift: run / Ctrl: fast travel / Space: jump / Mouse: look / Tab: free cursor / Esc: exit"));
    }

    // --- LOD の凡例 ----------------------------------------------------------
    // 色分け表示のときだけ、ボタンの右に段の色を並べる。色は描画と同じ定数から取る。
    if (current == renderer::DebugView::Lod) {
        const ImVec2 buttonMin = ImGui::GetItemRectMin(), buttonMax = ImGui::GetItemRectMax();
        const float swatch = ImGui::GetTextLineHeight();
        const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
        const ImVec2 legendPadding(ui::Scaled(8.0f), ui::Scaled(4.0f));
        const float left = buttonMax.x + ImGui::GetStyle().ItemSpacing.x;
        const float top = buttonMin.y + (buttonMax.y - buttonMin.y - swatch) * 0.5f;
        char name[8] = {};
        float width = 0.0f;
        for (size_t lod = 0; lod < renderer::kMaxInstanceLods; ++lod) {
            std::snprintf(name, sizeof(name), "LOD%zu", lod);
            width += (lod ? gap * 3.0f : 0.0f) + swatch + gap + ImGui::CalcTextSize(name).x;
        }
        ImDrawList* legendList = ImGui::GetWindowDrawList();
        legendList->AddRectFilled(ImVec2(left, top - legendPadding.y),
                                  ImVec2(left + width + legendPadding.x * 2.0f, top + swatch + legendPadding.y),
                                  kOverlayBackground, ui::Scaled(4.0f));
        float x = left + legendPadding.x;
        for (size_t lod = 0; lod < renderer::kMaxInstanceLods; ++lod) {
            const auto& color = renderer::kLodDebugColors[lod];
            legendList->AddRectFilled(ImVec2(x, top), ImVec2(x + swatch, top + swatch),
                                      ImGui::ColorConvertFloat4ToU32(ImVec4(color.x, color.y, color.z, 1.0f)));
            x += swatch + gap;
            std::snprintf(name, sizeof(name), "LOD%zu", lod);
            legendList->AddText(ImVec2(x, top), kOverlayText, name);
            x += ImGui::CalcTextSize(name).x + gap * 3.0f;
        }
    }

    // --- FPS と描画の量 ------------------------------------------------------
    // **右上へ置く。** 左上は表示モードの切り替えとライトの数値で埋まっている。
    // ボタンではなく描き込みにする。押すものではないので、枠を持たせない。
    const io::DisplaySettings& display = m_settings.Display();
    if (!display.showFps && !display.showStats) {
        return;
    }

    // 行を組み立ててから 1 つの下地にまとめて描く。**枠を 2 つ並べない。**
    // FPS と統計で別々の箱にすると、片方だけ出したときに位置が揃わない。
    std::vector<std::string> lines;
    if (display.showFps) {
        // 1 桁台では小数まで出す。整数だけだと 0.8fps が「0 FPS」になり、
        // 止まっているのか極端に遅いのかが読めない。
        const float framerate = ImGui::GetIO().Framerate;
        char text[32] = {};
        std::snprintf(text, sizeof(text), (framerate < 10.0f) ? "%.1f FPS" : "%.0f FPS",
                      framerate);
        lines.emplace_back(text);
    }
    if (display.showStats) {
        const renderer::RenderStats& stats = m_renderer.Stats();
        char text[96] = {};
        const double gpuMilliseconds = m_device.GpuFrameMilliseconds();
        if (gpuMilliseconds >= 0.0) {
            std::snprintf(text, sizeof(text), ui::Tr("GPU 処理 %.2f ms", "GPU %.2f ms"), gpuMilliseconds);
        } else {
            std::snprintf(text, sizeof(text), "%s", ui::Tr("GPU 処理 -- ms", "GPU -- ms"));
        }
        lines.emplace_back(text);
        // 描画解像度（ビューポートの画素数）。GPU 時間はこの画素数に対するものなので、
        // 並べて出す。ウィンドウの大きさで変わるため、比べるときの前提になる。
        std::snprintf(text, sizeof(text), ui::Tr("解像度 %u x %u", "Resolution %u x %u"), m_renderer.Width(), m_renderer.Height());
        lines.emplace_back(text);
        std::snprintf(text, sizeof(text), ui::Tr("ドローコール %u", "Draw calls %u"), stats.drawCalls);
        lines.emplace_back(text);
        std::snprintf(text, sizeof(text), ui::Tr("頂点 %s", "Vertices %s"), GroupDigits(stats.vertices).c_str());
        lines.emplace_back(text);
        // テセレーション中は、三角形はドメインシェーダが決めるので CPU では分からない。
        // **数えられないものを数えたふりをしない。** 投入したパッチ数と上限を出す。
        if (stats.tessellation) {
            std::snprintf(text, sizeof(text), ui::Tr("パッチ %s（x%.0f まで）", "Patches %s (up to x%.0f)"),
                          GroupDigits(stats.patches).c_str(), stats.tessellationFactor);
        } else {
            std::snprintf(text, sizeof(text), ui::Tr("三角形 %s", "Triangles %s"), GroupDigits(stats.triangles).c_str());
        }
        lines.emplace_back(text);
        // 配置モデルの株数（本描画）を段ごとに。使っていない末尾の段は出さない。
        // 段は 1 行ずつ縦に並べる。1 行にまとめると箱が横に伸びて画面を塞ぐ。
        if (stats.instances) {
            size_t levels = stats.instancesPerLod.size();
            while (levels > 1 && stats.instancesPerLod[levels - 1] == 0) --levels;
            uint64_t total = 0;
            for (size_t lod = 0; lod < levels; ++lod) {
                total += stats.instancesPerLod[lod];
            }
            lines.emplace_back(ui::Tr("インスタンス ", "Instances ") + GroupDigits(total));
            for (size_t lod = 0; lod < levels; ++lod) {
                lines.emplace_back("LOD" + std::to_string(lod) + " " + GroupDigits(stats.instancesPerLod[lod]));
            }
        }
        // VRAM はプロセス全体の使用量とバジェット。合成の解像度を上げたときに
        // どれだけ余裕が残っているかを、その場で見えるようにする。
        const rhi::Device::VideoMemory vram = m_device.QueryVideoMemory();
        constexpr double kMegaBytes = 1024.0 * 1024.0;
        std::snprintf(text, sizeof(text), "VRAM %.0f / %.0f MB",
                      static_cast<double>(vram.usage) / kMegaBytes,
                      static_cast<double>(vram.budget) / kMegaBytes);
        lines.emplace_back(text);
    }

    const ImVec2 padding(ui::Scaled(8.0f), ui::Scaled(4.0f));
    const float lineHeight = ImGui::GetTextLineHeight();
    const float spacing = ImGui::GetStyle().ItemSpacing.y * 0.5f;
    float widest = 0.0f;
    for (const std::string& line : lines) {
        widest = std::max(widest, ImGui::CalcTextSize(line.c_str()).x);
    }
    const float height = lineHeight * static_cast<float>(lines.size()) +
                         spacing * static_cast<float>(lines.size() - 1);

    const ImVec2 boxMax(viewportMax.x - margin,
                        viewportMin.y + margin + height + padding.y * 2.0f);
    const ImVec2 boxMin(boxMax.x - widest - padding.x * 2.0f, viewportMin.y + margin);

    // 明るい素材の上でも読めるように、暗い下地を敷く。
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(boxMin, boxMax, kOverlayBackground, ui::Scaled(4.0f));

    float y = boxMin.y + padding.y;
    for (const std::string& line : lines) {
        // **右へ揃える。** 桁数が変わるたびに数字の頭が動くと、目で追えない。
        const float width = ImGui::CalcTextSize(line.c_str()).x;
        drawList->AddText(ImVec2(boxMax.x - padding.x - width, y),
                          kOverlayText, line.c_str());
        y += lineHeight + spacing;
    }
}

namespace {

int DaysInMonth(int year, int month) {
    static constexpr int kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    const bool leap = (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
    return (month == 2 && leap) ? 29 : kDays[std::clamp(month, 1, 12) - 1];
}

// 時刻を 0〜24 時に収め、はみ出したぶんだけ日付を進める / 戻す。
void NormalizeCelestialTime(renderer::CelestialSettings& c) {
    while (c.hour >= 24.0f) {
        c.hour -= 24.0f;
        if (++c.day > DaysInMonth(c.year, c.month)) {
            c.day = 1;
            if (++c.month > 12) { c.month = 1; ++c.year; }
        }
    }
    while (c.hour < 0.0f) {
        c.hour += 24.0f;
        if (--c.day < 1) {
            if (--c.month < 1) { c.month = 12; --c.year; }
            c.day = DaysInMonth(c.year, c.month);
        }
    }
}

}  // namespace

// L + 左ドラッグでライトの向きを変える。
// 「緯度経度と日時」のときは向きを直接動かせない（毎フレーム日時から計算される）ので、
// 横ドラッグで時刻を進める。縦は使わない。
//
// 修飾キー（Ctrl / Shift / Alt）は付けない。Alt は軌道、Ctrl は数値の直接入力に
// 使っているので、それらと重ならないようにする。
bool Application::HandleLightDrag(bool itemActive) {
    const ImGuiIO& io = ImGui::GetIO();
    const bool shortcut =
        ImGui::IsKeyDown(ImGuiKey_L) && !io.KeyCtrl && !io.KeyShift && !io.KeyAlt;
    if (!shortcut || !itemActive || !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        // 離したときにまとめて 1 段。ドラッグ中に毎フレーム積むと履歴が埋まる。
        if (m_lightDragChangedTime) MarkDocumentChanged(false);
        m_lightDragChangedTime = false;
        m_lightDragActive = false;
        return false;
    }

    m_lightDragActive = true;
    m_lightGizmoUntil = ImGui::GetTime() + kLightGizmoFadeSeconds;

    if (m_renderer.AtmosphericMode() && m_renderer.Celestial().mode == 1) {
        if (io.MouseDelta.x != 0.0f) {
            auto& celestial = m_renderer.Celestial();
            celestial.hour += io.MouseDelta.x * kLightMinutesPerPixel / 60.0f;
            NormalizeCelestialTime(celestial);
            // 次のフレームを待たず、掴んだまま太陽が動くようにする。
            ApplyCelestialSettings();
            m_lightDragChangedTime = true;
        }
        return true;
    }

    renderer::LightSettings& light = m_renderer.Light();
    const float step = DegreesToRadians(kLightDegreesPerPixel);
    // 方位角は一周させる。仰角は UI のスライダーと同じ範囲に収める。
    light.azimuth = WrapAngle(light.azimuth + io.MouseDelta.x * step);
    // 真下からの光も見たいので、下は -89 度まで許す。
    light.elevation = std::clamp(light.elevation - io.MouseDelta.y * step,
                                 DegreesToRadians(-89.0f), DegreesToRadians(89.0f));
    return true;
}

float Application::FlySpeed() const {
    // 基準は被写体の半径の 1 %（2 km 角の地形で約 14 m/s）。素材の 2 m 角でも止まらないよう下限を置く。
    const float base = std::max(m_renderer.BoundingRadius() * 0.01f, 0.5f);
    return base * m_fly.speedScale;
}

// ビューポートの右クリックのメニュー。カーソルの下の地形を指して「ここから歩く」「ここから運転」「ここを注視」。
// 右ボタンを押している間はフライになりうるので、動かさずに放したときに開く（パスのメニューと同じ）。
// 地形に当たらない所（空、地形の外）では開かない。
void Application::HandleViewportContextMenu(bool itemHovered, bool enabled, const ImVec2& viewportMin,
                                            const ImVec2& viewportMax) {
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        m_viewportMenu.pressed = itemHovered && enabled;
    }
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
        const bool clicked = m_viewportMenu.pressed && itemHovered && enabled && !m_fly.flew;
        m_viewportMenu.pressed = false;
        float u = 0.0f, v = 0.0f;
        if (clicked && m_renderer.Evaluator().Heightfield().IsValid() &&
            PickTerrainUv(io.MousePos, viewportMin, viewportMax, u, v)) {
            const float size = m_renderer.PlaneSize();
            m_viewportMenu.point = {(u - 0.5f) * size,
                                    (m_renderer.Evaluator().Heightfield().Sample(u, v) - 0.5f) * m_renderer.DisplacementScale(),
                                    (v - 0.5f) * size};
            ImGui::OpenPopup("##viewportContextMenu");
        }
    }
    if (ImGui::BeginPopup("##viewportContextMenu")) {
        // 歩行モードは、シーンの地形を表示しているときだけ（地形グラフの単独編集では入れない）。
        if (ImGui::MenuItem(ui::Tr("ここから歩く", "Walk from here"), nullptr, false, !DetachedTerrain())) {
            RequestWalkModeAt(m_viewportMenu.point.x, m_viewportMenu.point.z);
        }
        if (ImGui::MenuItem(ui::Tr("ここから運転", "Drive from here"), nullptr, false, !DetachedTerrain())) {
            RequestDriveModeAt(m_viewportMenu.point.x, m_viewportMenu.point.z);
        }
        if (ImGui::MenuItem(ui::Tr("ここを注視", "Look at here"))) {
            m_renderer.GetCamera().Focus(m_viewportMenu.point);
        }
        ImGui::EndPopup();
    }
}

// フライ（UE5 のビューポートと同じ）。右ボタンを押している間:
// - マウスで見回す（目の位置は動かない）。カーソルは押した位置へ戻して隠し、画面の端で止まらないようにする。
// - W / S で前後（見ている向き）、A / D で左右、Q / E で下 / 上（ワールドの上下）。Shift で 4 倍。
// - ホイールで速さを変える（放しても覚えておく）。
// 押してから動かさずに放したら右クリック（パスのメニューなど）として扱う（m_fly.flew が偽）。
bool Application::HandleFlyCamera(bool itemActive, bool enabled) {
    return HandleFlyCamera(m_renderer.GetCamera(), m_fly, FlySpeed() / std::max(m_fly.speedScale, 1e-6f), itemActive, enabled);
}

// カメラとフライの状態を指定する版（メインのビューポートとグラフエディタのビューポートで共通）。
// baseSpeed は倍率を掛ける前の速さ（m/s）。
bool Application::HandleFlyCamera(renderer::Camera& camera, FlyCamera& fly, float baseSpeed, bool itemActive, bool enabled) {
    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        fly.held = itemActive && enabled;
        fly.active = false;
        fly.flew = false;
        fly.dragPixels = 0.0f;
        POINT cursor{};
        if (fly.held && ::GetCursorPos(&cursor)) {
            fly.anchorX = cursor.x;
            fly.anchorY = cursor.y;
        }
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Right) || !enabled) {
        fly.held = false;
        fly.active = false;
        return false;
    }
    if (!fly.held) return false;

    // 見回す量。フライになった後は Win32 のカーソルの位置で測り、押した位置へ戻す。
    float dx = io.MouseDelta.x, dy = io.MouseDelta.y;
    const ImGuiKey moveKeys[] = {ImGuiKey_W, ImGuiKey_A, ImGuiKey_S, ImGuiKey_D, ImGuiKey_Q, ImGuiKey_E};
    bool anyKey = false;
    for (const ImGuiKey key : moveKeys) anyKey |= ImGui::IsKeyDown(key);
    if (!fly.active) {
        fly.dragPixels += std::abs(dx) + std::abs(dy);
        // 少し動かすか移動のキーを押したらフライ。それまでは右クリックの候補。
        if (fly.dragPixels > 3.0f || anyKey) {
            fly.active = true;
            fly.flew = true;
        } else {
            return false;
        }
    } else {
        POINT cursor{};
        if (::GetCursorPos(&cursor)) {
            dx = static_cast<float>(cursor.x - fly.anchorX);
            dy = static_cast<float>(cursor.y - fly.anchorY);
        }
    }
    ::SetCursorPos(fly.anchorX, fly.anchorY);
    ImGui::SetMouseCursor(ImGuiMouseCursor_None);

    // 見回す。0.003 rad / px（Alt + 左ドラッグの軌道より少し遅い）。
    camera.Look(dx * 0.003f, dy * 0.003f);

    // 速さ。ホイールで 1 刻み 1.25 倍（0.01〜100 倍）。
    if (io.MouseWheel != 0.0f) {
        fly.speedScale = std::clamp(fly.speedScale * std::pow(1.25f, io.MouseWheel), 0.01f, 100.0f);
        fly.speedShownUntil = ImGui::GetTime() + 1.5;
    }

    // 移動。前は見ている向き（上下も含む）、右は水平、上下はワールドの Y。
    const renderer::CameraBasis basis = camera.Basis();
    float forward = 0.0f, right = 0.0f, up = 0.0f;
    if (ImGui::IsKeyDown(ImGuiKey_W)) forward += 1.0f;
    if (ImGui::IsKeyDown(ImGuiKey_S)) forward -= 1.0f;
    if (ImGui::IsKeyDown(ImGuiKey_D)) right += 1.0f;
    if (ImGui::IsKeyDown(ImGuiKey_A)) right -= 1.0f;
    if (ImGui::IsKeyDown(ImGuiKey_E)) up += 1.0f;
    if (ImGui::IsKeyDown(ImGuiKey_Q)) up -= 1.0f;
    if (forward != 0.0f || right != 0.0f || up != 0.0f) {
        const float horizontal = std::hypot(basis.right.x, basis.right.z);
        const float rx = horizontal > 1e-5f ? basis.right.x / horizontal : 0.0f;
        const float rz = horizontal > 1e-5f ? basis.right.z / horizontal : 0.0f;
        DirectX::XMFLOAT3 move{basis.forward.x * forward + rx * right, basis.forward.y * forward + up,
                               basis.forward.z * forward + rz * right};
        const float length = std::sqrt(move.x * move.x + move.y * move.y + move.z * move.z);
        const float step = baseSpeed * fly.speedScale * (io.KeyShift ? 4.0f : 1.0f) * io.DeltaTime / std::max(length, 1e-5f);
        camera.Translate(DirectX::XMFLOAT3{move.x * step, move.y * step, move.z * step});
    }
    return true;
}

// F でメッシュを画面の中心へ戻し、A でさらに全体が収まる距離まで引く。
// DCC の「選択をフレーム / 全体をフレーム」に倣った割り当て。
//
// 修飾キーは付けない（Ctrl は数値の直接入力、Alt は軌道に使っている）。
// カーソルがビューポートの上にあるときだけ効かせ、
// **テキスト入力中は無視する**。レイヤー名を打っている最中に視点が飛ぶのを防ぐ。
//
// 数字キーはカメラのブックマーク（Unreal Engine と同じ操作）。
// Ctrl + 数字で今の視点を保存し、数字だけで呼び出す。
void Application::HandleCameraShortcuts(bool itemHovered) {
    const ImGuiIO& io = ImGui::GetIO();
    if (!itemHovered || io.WantTextInput || io.KeyShift || io.KeyAlt) {
        return;
    }

    renderer::Camera& camera = m_renderer.GetCamera();
    renderer::CameraBookmarks& bookmarks = m_renderer.GetCameraBookmarks();
    for (int i = 0; i < renderer::kCameraBookmarkCount; ++i) {
        if (!ImGui::IsKeyPressed(static_cast<ImGuiKey>(ImGuiKey_0 + i), false)) continue;
        if (io.KeyCtrl) {
            bookmarks[i] = camera.State();
            TG_LOG_INFO(ui::Tr("カメラのブックマーク %d に保存しました", "Saved camera bookmark %d"), i);
        } else if (bookmarks[i]) {
            // 呼び出すのは視点（注視点・距離・向き・画角）だけ。クリップの設定（自動 / ニア / ファー）は
            // プレビュー設定の値で、ブックマークを保存したときの値で上書きしない。
            renderer::CameraState state = *bookmarks[i];
            state.autoClip = camera.AutoClip();
            state.nearZ = camera.State().nearZ;
            state.farZ = camera.State().farZ;
            camera.SetState(state);
        } else {
            TG_LOG_INFO(ui::Tr("ブックマーク %d は空です（Ctrl + %d で保存）", "Bookmark %d is empty (Ctrl + %d to save)"), i, i);
        }
        return;
    }
    if (io.KeyCtrl) {
        return;
    }

    // プレビューのメッシュはどれも原点中心（モデル行列は単位行列）。
    constexpr DirectX::XMFLOAT3 kMeshCenter{0.0f, 0.0f, 0.0f};

    if (ImGui::IsKeyPressed(ImGuiKey_F, false)) {
        // パスの点（か鎖）を選んでいれば、その重心へ（DCC の「選択をフレーム」）。無ければメッシュの中心へ。
        DirectX::XMFLOAT3 center = kMeshCenter;
        SelectedPathWorldCenter(center);
        camera.Focus(center);
    } else if (ImGui::IsKeyPressed(ImGuiKey_A, false)) {
        camera.Frame(kMeshCenter, m_renderer.BoundingRadius());
    }
}

// ライトの向きを示すギズモ。地面のリング、水平方向、仰角の弧、光が来る向きの矢印。
//
// 色はテーマから引かない。座標軸ギズモと同じく「意味を持つ色」として固定する。
void Application::DrawCloudShapeGizmo(const ImVec2& viewportMin, const ImVec2& viewportMax) {
    const auto* node=m_graph.FindNode(m_selectedGraphNode);
    if (!node) return;
    using namespace DirectX;
    const auto& camera=m_renderer.GetCamera();
    const XMMATRIX viewProjection=camera.ViewMatrix()*camera.ProjectionMatrix();
    const ImVec2 size(viewportMax.x-viewportMin.x,viewportMax.y-viewportMin.y);
    if (size.x<=0 || size.y<=0) return;
    ImDrawList* drawList=ImGui::GetWindowDrawList();
    const ImU32 color=ImGui::GetColorU32(ImGuiCol_PlotLinesHovered);
    drawList->PushClipRect(viewportMin,viewportMax,true);
    const auto segment=[&](const XMFLOAT3& a,const XMFLOAT3& b) {
        const auto pa=ProjectToViewport(viewProjection,a,viewportMin,size);
        const auto pb=ProjectToViewport(viewProjection,b,viewportMin,size);
        if (pa.visible && pb.visible) drawList->AddLine(pa.screen,pb.screen,color,ui::Scaled(1.25f));
    };
    if (const auto* animation=std::get_if<graph::CloudAnimationSettings>(&node->settings)) {
        // 版ごとの控えを使う（選んでいる間、毎フレームコンパイルし直さない）。
        const graph::CompiledCloud& cloud=CompiledCloudNow();
        if (cloud.connected && cloud.sourceId==node->id) {
            const float x=animation->centerX,z=animation->centerZ,w=animation->width*0.5f,d=animation->depth*0.5f;
            const float bottom=cloud.cloud.centerY-cloud.cloud.thickness*0.5f,top=bottom+cloud.cloud.thickness;
            const XMFLOAT3 corners[]{{x-w,bottom,z-d},{x+w,bottom,z-d},{x+w,bottom,z+d},{x-w,bottom,z+d},
                {x-w,top,z-d},{x+w,top,z-d},{x+w,top,z+d},{x-w,top,z+d}};
            for (int i=0;i<4;++i) {
                segment(corners[i],corners[(i+1)%4]);
                segment(corners[i+4],corners[(i+1)%4+4]);
                segment(corners[i],corners[i+4]);
            }
        }
        drawList->PopClipRect();
        return;
    }
    // Wind Field は地表直上の風を矢印で示す。読み戻した格子（最後に走った Wind の op）を
    // 使うので、どこにも繋いでいない Wind Field は評価されず矢印も出ない。
    if (node->kind==graph::NodeKind::WindField) {
        const auto* settings=std::get_if<graph::MaskNodeSettings>(&node->settings);
        const compositor::CpuWindField* field=nullptr;
        for (const compositor::CpuWindField* candidate : {&m_renderer.Evaluator().WindField(),
                                                          &m_cloudMasks[0].evaluator.WindField(),
                                                          &m_cloudMasks[1].evaluator.WindField()}) {
            if (candidate->IsValid()) { field=candidate; break; }
        }
        if (settings && field) {
            const char* legend=ui::Tr("空中の風（最後の評価）\n根元：取得位置 / 向き：風向 / 長さ：風速（上限あり）",
                                     "Wind aloft (last evaluation)\nBase: sample point / Direction: wind direction / Length: wind speed (capped)");
            const ImVec2 legendMin(viewportMin.x+ui::Scaled(12.0f),
                                   viewportMin.y+ImGui::GetFrameHeight()+ui::Scaled(20.0f));
            const ImVec2 legendSize=ImGui::CalcTextSize(legend);
            const float padding=ui::Scaled(6.0f);
            drawList->AddRectFilled(ImVec2(legendMin.x-padding,legendMin.y-padding),
                                    ImVec2(legendMin.x+legendSize.x+padding,legendMin.y+legendSize.y+padding),
                                    ImGui::GetColorU32(ImGuiCol_WindowBg),ui::Scaled(4.0f));
            drawList->AddText(legendMin,ImGui::GetColorU32(ImGuiCol_Text),legend);
            const ImVec4 guideColor=ImGui::GetStyleColorVec4(ImGuiCol_PlotLinesHovered);
            m_renderer.SetGuideLineColor(guideColor.x,guideColor.y,guideColor.z);
            const float planeSize=std::max(m_renderer.PlaneSize(),1e-3f);
            const float displacement=m_renderer.DisplacementScale();
            constexpr int kArrows=28;
            const float cell=planeSize/float(kArrows);
            const float reference=std::max(field->windSpeed,1e-3f);
            for (int gy=0;gy<kArrows;++gy) for (int gx=0;gx<kArrows;++gx) {
                const float u=(float(gx)+0.5f)/float(kArrows), v=(float(gy)+0.5f)/float(kArrows);
                const uint32_t sx=std::min<uint32_t>(uint32_t(u*float(field->resolution)),field->resolution-1);
                const uint32_t sy=std::min<uint32_t>(uint32_t(v*float(field->resolution)),field->resolution-1);
                const XMFLOAT4 sample=field->values[size_t(sy)*field->resolution+sx];
                const float speed=std::sqrt(sample.x*sample.x+sample.y*sample.y+sample.z*sample.z);
                if (speed<1e-3f) continue;
                // 長さは風速に比例（一様風で格子の 0.8 倍、2 倍で頭打ち）。
                const float length=cell*0.8f*std::min(speed/reference,2.0f);
                const XMFLOAT3 direction{sample.x/speed,sample.y/speed,sample.z/speed};
                // 取得した格子点の位置と高さに描く。地面へ移すと別の高さの風に見えてしまう。
                const float sampleU=(float(sx)+0.5f)/float(field->resolution);
                const float sampleV=(float(sy)+0.5f)/float(field->resolution);
                const XMFLOAT3 origin{(sampleU-0.5f)*planeSize,sample.w-0.5f*displacement,(sampleV-0.5f)*planeSize};
                const XMFLOAT3 tip{origin.x+direction.x*length,origin.y+direction.y*length,origin.z+direction.z*length};
                m_renderer.AddGuideLine(origin,tip,1.0f);
                // 進行方向に直交する 2 軸で立体の矢じりを作る。鉛直の風でも消えない。
                const XMVECTOR forward=XMLoadFloat3(&direction);
                const XMVECTOR referenceAxis=std::abs(direction.y)<0.9f ? XMVectorSet(0,1,0,0) : XMVectorSet(1,0,0,0);
                const XMVECTOR side=XMVector3Normalize(XMVector3Cross(forward,referenceAxis));
                const XMVECTOR up=XMVector3Cross(forward,side);
                const XMVECTOR headBase=XMVectorSubtract(XMLoadFloat3(&tip),XMVectorScale(forward,length*0.25f));
                for (int wing=0;wing<4;++wing) {
                    const XMVECTOR axis=wing<2 ? side : up;
                    XMFLOAT3 end;
                    XMStoreFloat3(&end,XMVectorAdd(headBase,XMVectorScale(axis,(wing%2==0 ? 1.0f : -1.0f)*length*0.12f)));
                    m_renderer.AddGuideLine(tip,end,1.0f);
                }
            }
        }
        drawList->PopClipRect();
        return;
    }
    // 天候層は範囲（幅 × 奥行き）と雲底〜雲底 + 最大厚さの直方体で示す。
    // 球殻の沈み（遠方で層が下がるぶん）は描かない。設定した値がそのまま読める箱にする。
    // **ImGui ではなくレンダラのガイド線で描く。** 深度でテストするので地形の向こう側は隠れ、
    // カメラの後ろに端点がある辺も切れない（雲層は視点を囲む大きさになりがち）。
    if (const auto* weather=std::get_if<graph::CloudWeatherSettings>(&node->settings)) {
        const float x=weather->centerX,z=weather->centerZ,w=weather->width*0.5f,d=weather->depth*0.5f;
        const float bottom=weather->bottomHeight,top=bottom+weather->maxThickness;
        const XMFLOAT3 corners[]{{x-w,bottom,z-d},{x+w,bottom,z-d},{x+w,bottom,z+d},{x-w,bottom,z+d},
            {x-w,top,z-d},{x+w,top,z-d},{x+w,top,z+d},{x-w,top,z+d}};
        const ImVec4 guide=ImGui::GetStyleColorVec4(ImGuiCol_PlotLinesHovered);
        m_renderer.SetGuideLineColor(guide.x,guide.y,guide.z);
        for (int i=0;i<4;++i) {
            m_renderer.AddGuideLine(corners[i],corners[(i+1)%4]);
            m_renderer.AddGuideLine(corners[i+4],corners[(i+1)%4+4]);
            m_renderer.AddGuideLine(corners[i],corners[i+4]);
        }
        drawList->PopClipRect();
        return;
    }
    if (const auto* map=std::get_if<graph::CloudMapSettings>(&node->settings)) {
        if (map->showGuides) {
            const float x=map->centerX,z=map->centerZ,w=map->width*0.5f,d=map->depth*0.5f,y=map->bottomHeight;
            const XMFLOAT3 corners[]{{x-w,y,z-d},{x+w,y,z-d},{x+w,y,z+d},{x-w,y,z+d}};
            for (int i=0;i<4;++i) segment(corners[i],corners[(i+1)%4]);
            const auto generated=m_graph.CompileCloudShapes(node->id);
            if (generated.mapGuide) {
                const auto& guide=*generated.mapGuide;
                const size_t stride=std::max(size_t(1),(guide.points.size()+1023)/1024);
                for (size_t i=0;i<guide.points.size();i+=stride) {
                    if (map->removeIsolated && !guide.pointConnected[i]) continue;
                    const auto& point=guide.points[i];
                    const auto projected=ProjectToViewport(viewProjection,{point.x,point.y,point.z},viewportMin,size);
                    if (projected.visible) drawList->AddCircleFilled(projected.screen,ui::Scaled(2.5f),color);
                }
                for (const auto& edge:guide.edges) {
                    const auto& a=guide.points[edge.a]; const auto& b=guide.points[edge.b];
                    segment({a.x,a.y,a.z},{b.x,b.y,b.z});
                }
                for (const auto& line:guide.columns) segment({line.start.x,line.start.y,line.start.z},{line.end.x,line.end.y,line.end.z});
            }
        }
        drawList->PopClipRect();
        return;
    }
    // Cloud Shape Generate / Cloud Transform は「配置ガイド」を切れる（オフでも軸ギズモは残る）。
    if (const auto* generate=std::get_if<graph::CloudShapeGenerateSettings>(&node->settings); generate && !generate->showGuides) { drawList->PopClipRect(); return; }
    if (const auto* transform=std::get_if<graph::CloudTransformSettings>(&node->settings); transform && !transform->showGuides) { drawList->PopClipRect(); return; }
    const auto shapes=m_graph.CompileCloudShapes(node->id);
    // 配置ガイドだけを間引く。生成・ベイクには全形状を使う。
    const size_t stride=std::max(size_t(1),(shapes.primitives.size()+255)/256);
    for (size_t i=0;i<shapes.primitives.size();i+=stride) {
        const auto& shape=shapes.primitives[i];
        // 元形状を3つの大円で表示。ノイズ適用後の輪郭とは独立した配置ガイド。
        for (int plane=0;plane<3;++plane) {
            XMFLOAT3 previous{};
            for (int sample=0;sample<=64;++sample) {
                const float angle=XM_2PI*float(sample)/64;
                const float c=std::cos(angle),v=std::sin(angle);
                XMFLOAT3 point{shape.centerX,shape.centerY,shape.centerZ};
                if (plane==0) { point.x+=shape.radiusX*c; point.y+=shape.radiusY*v; }
                if (plane==1) { point.x+=shape.radiusX*c; point.z+=shape.radiusZ*v; }
                if (plane==2) { point.y+=shape.radiusY*c; point.z+=shape.radiusZ*v; }
                if (sample>0) segment(previous,point);
                previous=point;
            }
        }
    }
    drawList->PopClipRect();
}

bool Application::HandleCloudTransformGizmo(bool itemActive, bool itemHovered, const ImVec2& viewportMin, const ImVec2& viewportMax) {
    auto* node=m_graph.FindMutableNode(m_selectedGraphNode);
    auto* transform=node ? std::get_if<graph::CloudTransformSettings>(&node->settings) : nullptr;
    auto& drag=m_cloudTransformDrag;
    const auto& io=ImGui::GetIO();
    if (!transform || drag.node!=m_selectedGraphNode) drag={};
    if (!transform) return false;
    float* values[]{&transform->translateX,&transform->translateY,&transform->translateZ};
    const bool cancel=drag.axis>=0 && ImGui::IsKeyPressed(ImGuiKey_Escape);
    if (drag.Update(io.MousePos,ImGui::IsMouseDown(ImGuiMouseButton_Left),cancel,io.KeyAlt,values)) {
        m_graph.MarkCloudDirty(); MarkDocumentChanged(false);
    }
    if (cancel) return true;
    const auto shapes=m_graph.CompileCloudShapes(node->id);
    if (!shapes.connected || shapes.primitives.empty()) { drag={}; return false; }
    using namespace DirectX;
    XMFLOAT3 lower{FLT_MAX,FLT_MAX,FLT_MAX},upper{-FLT_MAX,-FLT_MAX,-FLT_MAX};
    for (const auto& p:shapes.primitives) {
        lower.x=std::min(lower.x,p.centerX-p.radiusX); upper.x=std::max(upper.x,p.centerX+p.radiusX);
        lower.y=std::min(lower.y,p.centerY-p.radiusY); upper.y=std::max(upper.y,p.centerY+p.radiusY);
        lower.z=std::min(lower.z,p.centerZ-p.radiusZ); upper.z=std::max(upper.z,p.centerZ+p.radiusZ);
    }
    const XMFLOAT3 center{(lower.x+upper.x)*0.5f,(lower.y+upper.y)*0.5f,(lower.z+upper.z)*0.5f};
    const auto& camera=m_renderer.GetCamera();
    const XMMATRIX vp=camera.ViewMatrix()*camera.ProjectionMatrix();
    const ImVec2 size{viewportMax.x-viewportMin.x,viewportMax.y-viewportMin.y};
    if (size.x<=0 || size.y<=0) return false;
    const auto projected=ProjectToViewport(vp,center,viewportMin,size);
    if (!projected.visible) return drag.axis>=0;
    XMFLOAT3 viewCenter;
    XMStoreFloat3(&viewCenter,XMVector3TransformCoord(XMLoadFloat3(&center),camera.ViewMatrix()));
    const float worldLength=std::max(0.001f,std::abs(viewCenter.z)*2*std::tan(camera.FovY()*0.5f)*ui::Scaled(90)/size.y);
    ImVec2 tips[3]{},directions[3]{};
    float lengths[3]{};
    int hover=-1;
    float best=ui::Scaled(9);
    for (int axis=0;axis<3;++axis) {
        XMFLOAT3 endpoint=center;
        if (axis==0) endpoint.x+=worldLength;
        if (axis==1) endpoint.y+=worldLength;
        if (axis==2) endpoint.z+=worldLength;
        const auto tip=ProjectToViewport(vp,endpoint,viewportMin,size);
        if (!tip.visible) continue;
        const float x=tip.screen.x-projected.screen.x,y=tip.screen.y-projected.screen.y;
        const float length=std::sqrt(x*x+y*y);
        // 視線に重なった軸は操作できないため表示しない。視点を回すか数値欄を使う。
        if (length<ui::Scaled(12)) continue;
        tips[axis]=tip.screen; lengths[axis]=length; directions[axis]={x/length,y/length};
        const float mx=io.MousePos.x-projected.screen.x,my=io.MousePos.y-projected.screen.y;
        const float t=std::clamp((mx*x+my*y)/(length*length),0.15f,1.0f);
        const float distance=std::hypot(mx-t*x,my-t*y);
        if (itemHovered && !io.KeyAlt && !ImGui::IsKeyDown(ImGuiKey_L) && distance<best) { best=distance; hover=axis; }
    }
    if (drag.axis<0 && hover>=0 && itemActive && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        drag.node=node->id; drag.axis=hover; drag.press=io.MousePos;
        drag.direction=directions[hover]; drag.metersPerPixel=worldLength/lengths[hover]; drag.start=*values[hover];
    }
    auto* draw=ImGui::GetWindowDrawList();
    draw->PushClipRect(viewportMin,viewportMax,true);
    const char* labels[]{"X","Y","Z"};
    for (int axis=0;axis<3;++axis) {
        if (lengths[axis]==0) continue;
        const bool active=drag.axis==axis || hover==axis;
        const ImU32 color=active ? ImGui::GetColorU32(ImGuiCol_PlotLinesHovered) : ui::TransformAxisColor(axis);
        draw->AddLine(projected.screen,tips[axis],color,ui::Scaled(active?4:2.5f));
        const auto d=directions[axis]; const auto tip=tips[axis]; const float arrow=ui::Scaled(9);
        draw->AddTriangleFilled(tip,{tip.x-d.x*arrow-d.y*arrow*0.45f,tip.y-d.y*arrow+d.x*arrow*0.45f},
            {tip.x-d.x*arrow+d.y*arrow*0.45f,tip.y-d.y*arrow-d.x*arrow*0.45f},color);
        draw->AddText({tip.x+d.x*ui::Scaled(7),tip.y+d.y*ui::Scaled(7)},color,labels[axis]);
    }
    draw->PopClipRect();
    if (hover>=0 || drag.axis>=0) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return drag.axis>=0 || hover>=0;
}

// ライトの向きを示すギズモ。**絵は素材プレビューと共有する**（`DrawLightGizmoOverlay`）。
void Application::DrawLightGizmo(const ImVec2& viewportMin, const ImVec2& viewportMax) {
    const double now = ImGui::GetTime();
    if (!m_lightDragActive && now >= m_lightGizmoUntil) {
        return;
    }
    const float fade =
        m_lightDragActive
            ? 1.0f
            : static_cast<float>(std::clamp((m_lightGizmoUntil - now) / kLightGizmoFadeSeconds,
                                            0.0, 1.0));

    using namespace DirectX;
    const renderer::Camera& camera = m_renderer.GetCamera();
    const XMMATRIX viewProjection = camera.ViewMatrix() * camera.ProjectionMatrix();
    const renderer::LightSettings& light = m_renderer.Light();

    // **見ているものの実寸に合わせる。** 素材（2m 角）でも地形（2km 角）でも
    // 同じ見え方になるよう、平面の一辺（m）から決める。固定値にすると、
    // 地形では原点の一点に潰れて見えなくなる。
    // 包む球（対角）ではなく**辺の半分**にしてあるのは、対角だと視界からはみ出して
    // リングが読めなくなるため。地形の縁に接するくらいがちょうどいい。
    const float gizmoRadius = m_renderer.PlaneSize() * 0.5f;

    // いまの値。掴んだまま数字を確かめられるようにする。
    // 日時モードでは動かしているのが時刻なので、日付と時刻を先頭に出す。
    char text[96] = {};
    if (m_renderer.AtmosphericMode() && m_renderer.Celestial().mode == 1) {
        const auto& c = m_renderer.Celestial();
        const int minutes = static_cast<int>(std::lround(c.hour * 60.0f));
        std::snprintf(text, sizeof(text), ui::Tr("%d/%d %02d:%02d   方位角 %.0f 度   仰角 %.0f 度", "%d/%d %02d:%02d   Azimuth %.0f°   Elevation %.0f°"),
                      c.month, c.day, (minutes / 60) % 24, minutes % 60,
                      RadiansToDegrees(light.azimuth), RadiansToDegrees(light.elevation));
    } else {
        std::snprintf(text, sizeof(text), ui::Tr("方位角 %.0f 度   仰角 %.0f 度", "Azimuth %.0f°   Elevation %.0f°"),
                      RadiansToDegrees(light.azimuth), RadiansToDegrees(light.elevation));
    }
    // 左上には表示モードのボタンがあるので、その下へ置く。
    const ImVec2 textMin(viewportMin.x + ui::Scaled(10.0f),
                         viewportMin.y + ui::Scaled(10.0f) + ImGui::GetFrameHeight() +
                             ui::Scaled(6.0f));

    DrawLightGizmoOverlay(viewProjection, viewportMin, viewportMax, gizmoRadius, light.azimuth,
                          light.elevation, light.Direction(), fade, text, textMin);
}

// ハイトの範囲のラベル（0.0 / 0.5 / 1.0）。
//
// **枠の線はレンダラが描く**（`PreviewRenderer::DrawHeightGuideOverlay`）。
// シーンの深度でテストしてメッシュの向こう側を隠すためで、ImGui の
// オーバーレイでは深度が使えない。文字だけは ImGui で重ねる
// （手前の角に添えるので、隠れてもラベルの意味は保たれる）。
void Application::DrawHeightGuide(const ImVec2& viewportMin, const ImVec2& viewportMax) {
    if (!m_settings.Display().showHeightGuide) {
        return;
    }
    using namespace DirectX;
    const renderer::Camera& camera = m_renderer.GetCamera();
    const XMMATRIX viewProjection = camera.ViewMatrix() * camera.ProjectionMatrix();
    const ImVec2 size(viewportMax.x - viewportMin.x, viewportMax.y - viewportMin.y);
    if (size.x <= 0.0f || size.y <= 0.0f) {
        return;
    }

    const float planeSize = m_renderer.PlaneSize();
    const float half = planeSize * 0.5f;
    const float scale = m_renderer.DisplacementScale();
    // 地形の実寸を持つノード（Heightmap）があれば、その最低標高で高さを標高にする。
    // 無ければ底からの高さ（最低標高 0 と同じ）。
    const graph::TerrainScale* terrainScale = SceneGraph().FindChainScale(DetachedTerrain() ? 0 : m_previewGraphNode);
    const float baseElevation = terrainScale != nullptr ? terrainScale->baseElevationMeters : 0.0f;

    // 実寸の書式。地形の大きさ（数百 m〜数 km）は桁区切りの整数、素材の大きさ（数 m 以下）は小数。
    const auto formatMeters = [](float meters, char* out, size_t outSize) {
        if (std::abs(meters) < 100.0f) {
            std::snprintf(out, outSize, std::abs(meters) < 10.0f ? "%.2f m" : "%.1f m", meters);
            return;
        }
        const long long rounded = std::llround(meters);
        const std::string grouped = GroupDigits(static_cast<uint64_t>(rounded < 0 ? -rounded : rounded));
        std::snprintf(out, outSize, "%s%s m", rounded < 0 ? "-" : "", grouped.c_str());
    };

    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->PushClipRect(viewportMin, viewportMax, true);
    // 雲や明るい地面の上でも読めるよう、1 px の暗い影を敷いてから文字を置く。
    const auto addLabel = [drawList](const ImVec2& position, ImU32 color, const char* text) {
        drawList->AddText(ImVec2(position.x + 1.0f, position.y + 1.0f), IM_COL32(0, 0, 0, 150), text);
        drawList->AddText(position, color, text);
    };

    // ラベルは**画面に収まる角のうち、カメラに一番近いもの**へ寄せる。奥の角は地形に
    // 隠れやすく、一番近い角は寄ったときに画面の外へ出やすい。
    const XMFLOAT3 eye = camera.Position();
    float cornerX = eye.x >= 0.0f ? half : -half;
    float cornerZ = eye.z >= 0.0f ? half : -half;
    {
        struct Corner {
            float x, z, distance;
        };
        Corner corners[4] = {{half, half, 0}, {-half, half, 0}, {half, -half, 0}, {-half, -half, 0}};
        for (Corner& corner : corners) {
            corner.distance = std::hypot(corner.x - eye.x, corner.z - eye.z);
        }
        std::sort(std::begin(corners), std::end(corners),
                  [](const Corner& a, const Corner& b) { return a.distance < b.distance; });
        const auto onScreen = [&](const XMFLOAT3& point) {
            const ProjectedPoint projected = ProjectToViewport(viewProjection, point, viewportMin, size);
            return projected.visible && projected.screen.x >= viewportMin.x &&
                   projected.screen.x <= viewportMax.x && projected.screen.y >= viewportMin.y &&
                   projected.screen.y <= viewportMax.y;
        };
        for (const Corner& corner : corners) {
            if (onScreen(XMFLOAT3{corner.x, -0.5f * scale, corner.z}) &&
                onScreen(XMFLOAT3{corner.x, 0.5f * scale, corner.z})) {
                cornerX = corner.x;
                cornerZ = corner.z;
                break;
            }
        }
    }

    struct Level {
        float height;
        ImU32 color;
        const char* label;
    };
    // 0.5（元の面）は基準なので、レンダラの線と同じく少し落とした色にする。
    const Level levels[] = {
        {0.0f, IM_COL32(150, 160, 175, 200), "0.0"},
        {0.5f, IM_COL32(150, 160, 175, 110), "0.5"},
        {1.0f, IM_COL32(150, 160, 175, 200), "1.0"},
    };

    for (const Level& level : levels) {
        const float y = (level.height - 0.5f) * scale;
        // 線と重ならないよう少し外へずらす。正規化した値（マスクのパラメータで使う）と標高を並べる。
        const ProjectedPoint corner =
            ProjectToViewport(viewProjection, XMFLOAT3{cornerX, y, cornerZ}, viewportMin, size);
        if (corner.visible) {
            char meters[32] = {};
            formatMeters(baseElevation + level.height * scale, meters, sizeof(meters));
            char text[64] = {};
            std::snprintf(text, sizeof(text), "%s  %s", level.label, meters);
            addLabel(ImVec2(corner.screen.x + ui::Scaled(6.0f),
                            corner.screen.y - ImGui::GetTextLineHeight() * 0.5f),
                     level.color, text);
        }
    }

    // 底の枠の手前の 2 辺に一辺の長さ。辺の中央に、文字の中心を合わせて置く。
    {
        char length[32] = {};
        formatMeters(planeSize, length, sizeof(length));
        const float bottom = -0.5f * scale;
        const XMFLOAT3 midpoints[2] = {XMFLOAT3{0.0f, bottom, cornerZ},
                                       XMFLOAT3{cornerX, bottom, 0.0f}};
        const ImVec2 textSize = ImGui::CalcTextSize(length);
        for (const XMFLOAT3& midpoint : midpoints) {
            const ProjectedPoint projected =
                ProjectToViewport(viewProjection, midpoint, viewportMin, size);
            if (projected.visible) {
                addLabel(ImVec2(projected.screen.x - textSize.x * 0.5f,
                                projected.screen.y + ui::Scaled(4.0f)),
                         IM_COL32(150, 160, 175, 200), length);
            }
        }
    }

    drawList->PopClipRect();
}

void Application::HandlePaintInput(compositor::MaterialLayer& layer, bool itemActive,
                                   const ImVec2& imageOrigin, const ImVec2& imageSize) {
    const ImGuiIO& io = ImGui::GetIO();

    const bool addPressed = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    const bool erasePressed = ImGui::IsMouseDown(ImGuiMouseButton_Right);
    if (!itemActive || (!addPressed && !erasePressed)) {
        m_strokeActive = false;
        return;
    }

    // 画像はコンテンツ領域に合わせて拡縮して描いているため、
    // ImGui の座標をレンダーターゲットのピクセル座標へ換算する。
    const float scaleX = (imageSize.x > 0.0f)
                             ? (static_cast<float>(m_renderer.Width()) / imageSize.x)
                             : 1.0f;
    const float scaleY = (imageSize.y > 0.0f)
                             ? (static_cast<float>(m_renderer.Height()) / imageSize.y)
                             : 1.0f;
    const float x = (io.MousePos.x - imageOrigin.x) * scaleX;
    const float y = (io.MousePos.y - imageOrigin.y) * scaleY;

    if (!m_strokeActive) {
        // ストロークを始める前の内容をアンドゥ履歴へ積む。
        // アンドゥの単位は「1 ストローク」で、押しっぱなしの間は 1 段に収まる。
        m_paintMasks.QueueSnapshot(m_device, layer.mask.paint);
        m_strokeActive = true;
        m_strokeLastX = x;
        m_strokeLastY = y;
        // 筆跡は GPU 上にあって文書の指紋に映らない。塗ったグラフを未保存として覚える。
        // 対象は選択中ノードのレイヤー（CurrentPaintLayer と同じ）。
        if (const graph::Node* node = m_graph.FindNode(m_selectedGraphNode); node != nullptr) {
            m_paintDirty |= node->component == 1 ? 2u : 1u;
            RefreshSceneDirty();
        }
    }

    compositor::BrushStroke stroke;
    stroke.target = layer.mask.paint;
    stroke.fromX = m_strokeLastX;
    stroke.fromY = m_strokeLastY;
    stroke.toX = x;
    stroke.toY = y;
    stroke.brush = m_brush;
    // 右ドラッグは加算 / 減算を入れ替える。消しゴムへ切り替えずに消せるようにするため。
    stroke.brush.erase = erasePressed ? !m_brush.erase : m_brush.erase;
    m_paintMasks.QueueStroke(stroke);

    m_strokeLastX = x;
    m_strokeLastY = y;
}

void Application::DrawViewportPanel() {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    // ホイールでウィンドウがスクロールしないようにする（ズームに使うため）。
    const bool open = ImGui::Begin(ui::Tr("ビューポート###Viewport", "Viewport###Viewport"), nullptr,
                                   ImGuiWindowFlags_NoScrollbar |
                                       ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();
    // 「チャンネル」パネルを同じ枠へタブで入れるために控える。
    m_viewportDockId = ImGui::GetWindowDockID();

    if (open) {
        const ImVec2 available = ImGui::GetContentRegionAvail();
        // 8 の倍数に丸め、ドラッグ中の作り直しを減らす。
        const auto snap = [](float value) {
            const int clamped = std::clamp(static_cast<int>(value), 64, 4096);
            return static_cast<uint32_t>((clamped / 8) * 8);
        };
        m_requestedViewportWidth = snap(available.x);
        m_requestedViewportHeight = snap(available.y);

        if (m_renderer.HasOutput()) {
            // テクスチャの実サイズではなくコンテンツ領域に合わせて描く。
            // 実サイズで描くとパネルからはみ出し、スクロールバーの出入りで
            // 要求サイズが振動してしまう。作り直しは 1 フレーム遅れる。
            const ImVec2 imageOrigin = ImGui::GetCursorScreenPos();
            ImGui::Image(static_cast<ImTextureID>(m_renderer.OutputHandle().ptr), available);

            // ImGui::Image は入力を消費しないため、そのままだと画像上のドラッグが
            // 「ウィンドウの余白のドラッグ」と解釈されてパネルごと動いてしまう。
            // 同じ矩形に不可視ボタンを重ねてドラッグを受け止める。
            ImGui::SetCursorScreenPos(imageOrigin);
            // ビューポート内に重ねるボタン（表示モード）へ入力を譲る。
            ImGui::SetNextItemAllowOverlap();
            ImGui::InvisibleButton("##viewportInput", available,
                                   ImGuiButtonFlags_MouseButtonLeft |
                                       ImGuiButtonFlags_MouseButtonMiddle |
                                       ImGuiButtonFlags_MouseButtonRight);

            const ImGuiIO& io = ImGui::GetIO();
            renderer::Camera& camera = m_renderer.GetCamera();
            const bool itemActive = ImGui::IsItemActive();
            const bool itemHovered = ImGui::IsItemHovered();
            const ImGuiID viewportInputId = ImGui::GetItemID();

            // L + 左ドラッグはライトの向き。ブラシや軌道より先に見る。
            const ImVec2 imageMax(imageOrigin.x + available.x, imageOrigin.y + available.y);
            // 歩行モード。入っている間は、マウスとキーをほかの視点操作・編集へ渡さない。
            const bool walking = HandleWalkMode(itemHovered, imageOrigin, imageMax);
            UpdateCarLamps();
            const bool lightDragging = HandleLightDrag(itemActive && !walking);
            // 右ボタンのフライ（UE5 と同じ）。ペイント中は右ボタンが消しゴムなので出さない。
            const bool flying =
                HandleFlyCamera(itemActive, CurrentPaintLayer() == nullptr && !lightDragging && !io.KeyAlt && !walking);
            // ガイド線は毎フレーム積み直す（選択を外したら消える）。
            m_renderer.ClearGuideLines();
            DrawCloudShapeGizmo(imageOrigin, imageMax);
            const bool cloudDragging=HandleCloudTransformGizmo(itemActive && !lightDragging && !walking,itemHovered && !lightDragging && !walking,imageOrigin,imageMax);

            // ペイントモードの間は左 / 右ドラッグをブラシが受け取る。
            // 視点操作を残すため、軌道は Alt + 左ドラッグへ移す。
            compositor::MaterialLayer* paintLayer = CurrentPaintLayer();
            const bool brushEnabled = (paintLayer != nullptr) && !io.KeyAlt && !lightDragging && !cloudDragging && !walking;

            if (brushEnabled) {
                HandlePaintInput(*paintLayer, itemActive, imageOrigin, available);
            } else {
                m_strokeActive = false;
            }

            // Path ノードを選んでいる間は、左クリック / ドラッグと右クリックがパスの編集。
            // ペイントと同じく、視点は Alt を押している間だけ動く。
            graph::Node* pathNode = CurrentPathNode();
            const bool pathEnabled = (pathNode != nullptr) && !brushEnabled && !lightDragging && !walking;
            if (pathEnabled && !io.KeyAlt) {
                // Road Path の縦断ポイント（菱形）が先。掴んでいる / カーソルの下にある間はパスの編集に渡さない。
                const bool profileTaken = pathNode->kind == graph::NodeKind::RoadPath &&
                                          HandleRoadProfileInput(*pathNode, itemHovered, imageOrigin, imageMax);
                if (profileTaken) {
                    m_pathEdit.hoverPoint = 0;
                    m_pathEdit.hoverEdge = 0;
                } else {
                    HandlePathInput(*pathNode, itemActive, itemHovered, imageOrigin, imageMax);
                }
            } else if (!pathEnabled) {
                m_pathEdit.dragging = false;
                m_pathEdit.dragPoint = 0;
            }

            // 右クリックのメニュー。右ボタンをブラシ（消す）・パスの編集（パスのメニュー）が使う間と、歩行中は出さない。
            HandleViewportContextMenu(itemHovered,
                                      !walking && !brushEnabled && !pathEnabled && !lightDragging && !cloudDragging &&
                                          !io.KeyAlt,
                                      imageOrigin, imageMax);

            // 視点操作は Alt を押している間だけ受ける（Maya と同じ割り当て）。
            //
            // Alt なしのドラッグは、将来の選択や範囲選択のために空けてある。
            // Alt を押している間はブラシもライトも無効になる（上の brushEnabled と
            // HandleLightDrag が !io.KeyAlt を見る）ので、ここで競合は起きない。
            if (itemActive && io.KeyAlt && !walking) {
                // Alt をビューポートの持ち物にする。持ち主がいないと、ドラッグを終えた後の
                // Alt の離し方で ImGui のナビがメニュー層へ切り替わり、ビューポートの
                // ホバーが外れる（クリックするまで F / A / 数字キーが効かなくなる）。
                // 持ち主は Alt を離すと自動で外れる。
                ImGui::SetKeyOwner(ImGuiMod_Alt, viewportInputId);
                if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
                    camera.Orbit(io.MouseDelta.x * 0.006f, io.MouseDelta.y * 0.006f);
                } else if (ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
                    camera.Pan(io.MouseDelta.x, io.MouseDelta.y);
                } else if (ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
                    // 右へ引くと寄る。縦は見ない（斜めに引いたときに暴れるため）。
                    camera.Dolly(io.MouseDelta.x);
                }
            }

            if (itemHovered && !cloudDragging && !m_fly.held && !walking && io.MouseWheel != 0.0f) {
                // カーソルの下の点へ寄る・離れる（地図アプリと同じ）。注視点はその点の奥行きへ移るので、
                // 回転の中心とピント面も寄った場所になる。当たる所が無ければ注視点へ。
                DirectX::XMFLOAT3 zoomPoint;
                if (PickZoomPoint(io.MousePos, imageOrigin, imageMax, zoomPoint)) {
                    camera.ZoomAbout(zoomPoint, io.MouseWheel);
                } else {
                    camera.Zoom(io.MouseWheel);
                }
            }

            // フライ中の WASD / Q / E を、F / A などの視点のショートカットに渡さない。
            if (!flying && !walking) HandleCameraShortcuts(itemHovered);

            DrawAxisGizmo(camera, imageOrigin, imageMax);
            DrawHeightGuide(imageOrigin, imageMax);
            DrawLightGizmo(imageOrigin, imageMax);
            if (pathNode != nullptr) {
                // Road Path は縦断を反映した中心線を先に描き、点と線（編集の手がかり）を上に重ねる。
                if (pathNode->kind == graph::NodeKind::RoadPath) {
                    DrawRoadPathOverlay(*pathNode, imageOrigin, imageMax);
                }
                DrawPathOverlay(*pathNode, imageOrigin, imageMax);
            }

            // ビューポートに重ねる操作。左上に表示モードの切り替え、右上に FPS。
            DrawViewportOverlay(imageOrigin, imageMax);

            // フライの速さ（ホイールで変えた直後だけ、下の中央に出す）。
            if (ImGui::GetTime() < m_fly.speedShownUntil) {
                char text[64] = {};
                const float speed = FlySpeed();
                std::snprintf(text, sizeof(text), speed < 10.0f ? ui::Tr("フライの速さ %.1f m/s", "Fly speed %.1f m/s")
                                                                 : ui::Tr("フライの速さ %.0f m/s", "Fly speed %.0f m/s"), speed);
                const ImVec2 size = ImGui::CalcTextSize(text);
                const float pad = ui::Scaled(6.0f);
                const ImVec2 min((imageOrigin.x + imageMax.x - size.x) * 0.5f - pad,
                                 imageMax.y - size.y - pad * 2.0f - ui::Scaled(16.0f));
                const ImVec2 max(min.x + size.x + pad * 2.0f, min.y + size.y + pad * 2.0f);
                ImDrawList* drawList = ImGui::GetWindowDrawList();
                drawList->AddRectFilled(min, max, ImGui::GetColorU32(ImGuiCol_PopupBg), ImGui::GetStyle().FrameRounding);
                drawList->AddText(ImVec2(min.x + pad, min.y + pad), ImGui::GetColorU32(ImGuiCol_Text), text);
            }

            // ブラシの当たる範囲を円で示す。半径はビューポートのピクセル単位なので、
            // 表示倍率で割って ImGui の座標へ戻す。
            if (brushEnabled && itemHovered && available.x > 0.0f) {
                const float displayScale =
                    available.x / static_cast<float>(std::max(m_renderer.Width(), 1u));
                const float radius = m_brush.radiusPixels * displayScale;
                ImDrawList* drawList = ImGui::GetWindowDrawList();
                drawList->AddCircle(io.MousePos, radius + 1.0f, IM_COL32(0, 0, 0, 140), 0, 3.0f);
                drawList->AddCircle(io.MousePos, radius, IM_COL32(235, 235, 235, 200), 0, 1.5f);
            }
        }
    }
    ImGui::End();
}

}  // namespace tg
