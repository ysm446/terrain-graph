// 歩行モード。人形を地形の上で歩かせ、三人称のカメラで追う。
//
// 人の縮尺で地形・道路・植生・近景マテリアルを確かめるためのもので、シーンには保存しない。
// ビューポートの左上の「歩く」で入り、Esc で抜ける。入っている間はカーソルを隠してマウスで見回し、
// WASD でカメラの向きを基準に動く（ゲームエンジンの三人称と同じ）。Shift で走り、Ctrl で高速移動、Space で跳ぶ。
// Tab でカーソルを放すと、歩きながらパネルの設定を触れる（規則は app/WalkMouse.h）。
//
// - 人形の形と姿勢は character/Mannequin、移動は character/WalkController。ここは入力・カメラ・
//   地形の高さの受け渡しだけを持つ。
// - 足元の高さは、合成のハイトを合成の解像度のまま読み戻した写しから取る（評価器が持つ 512² の
//   写しは一辺 4〜8 km の地形で 1 マス 8〜16 m になり、足が浮き沈みする）。入るときと、評価が
//   終わって版が変わったときに読み直す。
// - 建物・木の幹・岩には当たる（ApplicationObstacles.cpp）。葉と草、低い木には当たらない。水面も歩いて入れる。

#include "app/Application.h"

#include "core/Log.h"
#include "ui/UiStyle.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace DirectX;

namespace tg {
namespace {

constexpr float kTwoPi = 6.28318530717958648f;
// マウスで見回す速さ（rad / px）。フライと同じ。
constexpr float kLookRadiansPerPixel = 0.003f;
// カメラの仰角の範囲（rad）。注視点から目への向きなので、正で見下ろす。
constexpr float kMinPitch = -0.45f;
constexpr float kMaxPitch = 1.35f;
// カメラの腕の長さの範囲（m）と、入った直後の長さ。
constexpr float kMinBoom = 1.2f;
constexpr float kMaxBoom = 60.0f;
// 入った直後の仰角（rad）。少し見下ろして、人形の全身と足元の地面が入る。
constexpr float kEntryPitch = 0.25f;
// カメラを地形から離しておく高さ（m）と、腕を縮めるときに調べる刻み（m）。
constexpr float kCameraClearance = 0.3f;
constexpr float kBoomProbeStep = 0.2f;
// 地形に当たって縮めた腕の、一番短い長さ（m）。
constexpr float kBlockedMinBoom = 0.5f;
// 壁を背にしてカメラがこれより近づいたら（m）、画面をふさぐ人形を描かない（影は残す）。
constexpr float kHideWalkerBoom = 0.45f;
// 縮めた腕が元の長さへ戻る速さ（1 / 秒）。縮めるのは即座。
constexpr float kBoomRecovery = 5.0f;
// 地形の端から内側へ残す幅（m）。端の外には高さが無い。
constexpr float kEdgeMargin = 1.0f;
// 道路の面を足元にする範囲（m）。地形の面からこれだけ下 / 上までにある面の上を歩く。
// 均した地形は路面の少し下にある。これより離れた面（橋、トンネルの天井）には乗らない。
constexpr float kSurfaceBelow = 1.0f, kSurfaceAbove = 2.0f;
// カメラの軸の高さが足元を追う速さ（1 / 秒）と、離れられる量（m）。
constexpr float kPivotResponse = 12.0f, kPivotMaxLag = 0.3f;
// 近景の影の段の終わり（視点からの距離 m）= カメラの腕の長さ × kNearShadowPerBoom。範囲と、丸める刻み（倍率）。
constexpr float kNearShadowPerBoom = 2.5f, kNearShadowMin = 6.0f, kNearShadowMax = 60.0f, kNearShadowStep = 1.25f;
// --walk-forward の 1 フレームの時間（秒）。実時間に依らず、同じ所まで進む。
constexpr float kAutoStepSeconds = 1.0f / 60.0f;
// --walk の撮影が、歩き終えてから待つフレーム数。
constexpr uint32_t kSettleFrames = 30;
// ジャンプの先行入力を覚えておく時間（秒）。
constexpr float kJumpBuffer = 0.15f;

// カーソルを放している間に選んでいるウィンドウが、歩行のキーと取り合わないものか。
// 設定を変えるだけのパネルでは歩き続けられる。グラフ・アセット・シーン階層などは、自分のキー操作を持つ。
bool FocusLeavesKeysToWalk() {
    const ImGuiWindow* window = ImGui::GetCurrentContext()->NavWindow;
    if (window == nullptr) return true;
    for (const char* name : {"###Viewport", "###Character", "###PreviewSettings", "###Lighting", "###Settings", "###Info"}) {
        const ImGuiWindow* allowed = ImGui::FindWindowByName(name);
        if (allowed != nullptr && window->RootWindow == allowed->RootWindow) return true;
    }
    return false;
}

}  // namespace

// 描いている地形の面の高さ。**ハイトの値そのものではなく、描画と同じ形で読む。**
// 地形のメッシュは平面を分割数で割った格子で、頂点だけがハイトを読み（MeshPbr.hlsl の
// ApplyDisplacement。線形・ミップ 0）、マスの中は 2 枚の三角形で繋ぐ。合成が 1 テクセル 1.6 m でも
// 格子が 6.5 m なら、面はハイトの細かい凹凸をなぞらない。ハイトを直接読むと、その差だけ足が浮き沈みする。
// テセレーションを使っているときは、近くの面が画面上の細かさまで割られてハイトに沿うので、直接読む。
float Application::WalkGroundHeight(float x, float z) {
    if (!m_renderer.UseMaterialTextures()) return 0.0f;
    const float size = std::max(m_renderer.PlaneSize(), 1.0e-3f);
    const float u = x / size + 0.5f, v = z / size + 0.5f;
    const compositor::CpuHeightfield& field = m_walk.heightfield;
    float height = 0.5f;
    if (m_renderer.TessellationEnabled()) {
        height = field.Sample(u, v);
    } else {
        const float cells = static_cast<float>(std::max(m_renderer.MeshSubdivisions(), 1u));
        const float gx = std::clamp(u, 0.0f, 1.0f) * cells, gz = std::clamp(v, 0.0f, 1.0f) * cells;
        const float cellX = std::min(std::floor(gx), cells - 1.0f), cellZ = std::min(std::floor(gz), cells - 1.0f);
        const float fx = gx - cellX, fz = gz - cellZ;
        const auto corner = [&](float dx, float dz) { return field.Sample((cellX + dx) / cells, (cellZ + dz) / cells); };
        // MakePlane の割り方: (x, z)-(x, z+1)-(x+1, z) と (x+1, z)-(x, z+1)-(x+1, z+1)。
        if (fx + fz <= 1.0f) {
            const float h00 = corner(0, 0);
            height = h00 + (corner(1, 0) - h00) * fx + (corner(0, 1) - h00) * fz;
        } else {
            const float h11 = corner(1, 1);
            height = h11 + (corner(0, 1) - h11) * (1.0f - fx) + (corner(1, 0) - h11) * (1.0f - fz);
        }
    }
    // PathWorldPosition と同じ換算（ハイト 0.5 がワールドの 0 m）。
    const float terrainY = (height - 0.5f) * m_renderer.DisplacementScale();
    // 道路の路面・路肩があれば、その上を歩く（地形のほうが高ければ地形。見えているのは高いほう）。
    float surfaceY = 0.0f;
    if (m_walk.surface.Height(x, z, terrainY - kSurfaceBelow, terrainY + kSurfaceAbove, surfaceY)) {
        return std::max(terrainY, surfaceY);
    }
    return terrainY;
}

void Application::UpdateWalkSurface(const std::vector<renderer::GeneratedMeshItem>& items) {
    if (!m_walk.active && !m_walk.enterRequested) {
        if (m_walk.surfaceKey != 0) {
            m_walk.surface.Clear();
            m_walk.surfaceKey = 0;
        }
        return;
    }
    // 上を歩くのは、見えている路面と路肩。区画線（路面に貼る帯）、隠したメッシュ、リファレンス表示は入れない。
    const auto walkable = [](const renderer::GeneratedMeshItem& item) {
        return item.geometry != nullptr && item.visible && !item.reference && !item.decal;
    };
    uint64_t key = 1469598103934665603ull;
    const auto mix = [&](uint64_t value) { key = (key ^ value) * 1099511628211ull; };
    for (const renderer::GeneratedMeshItem& item : items) {
        if (!walkable(item)) continue;
        mix(item.id);
        mix(item.geometryKey);
    }
    if (key == 0) key = 1;
    if (key == m_walk.surfaceKey) return;
    m_walk.surfaceKey = key;
    m_walk.surface.Clear();
    for (const renderer::GeneratedMeshItem& item : items) {
        if (walkable(item)) m_walk.surface.Add(*item.geometry);
    }
    m_walk.surface.Build();
    // 歩いている間に道路が変わった（編集、表示の切り替え）。足元の高さを取り直す。
    m_drive.groundChanged = true;
    if (m_walk.active && m_walk.heightRead) {
        m_walk.controller.SnapToGround(WalkerGround());
    }
}

void Application::RequestWalkMode(bool enter) {
    if (enter) {
        if (m_walk.active) return;
        if (DetachedTerrain()) {
            TG_LOG_WARN(ui::Tr("歩行モードは、シーンの地形を表示しているときだけ使えます",
                               "Walk mode is only available while the scene terrain is shown"));
            return;
        }
        m_walk.enterRequested = true;
        m_walk.exitRequested = false;
    } else {
        m_walk.enterRequested = m_drive.requested = false;
        if (m_walk.active) m_walk.exitRequested = true;
    }
}

void Application::ReleaseWalkCapture() {
    m_walk.mouse.active = false;
}

bool Application::WalkModeSettled() const {
    if (!m_options.walk) return true;
    // 入って、決まった歩数を進み終え、雲の蓄積や露出が落ち着くだけのフレームを描いた後。
    return m_walk.active && m_walk.autoFrames == 0 && m_walk.framesActive >= kSettleFrames;
}

void Application::RequestWalkModeAt(float x, float z) {
    if (m_walk.active) return;
    m_walk.placeSet = true;
    m_walk.placeX = x;
    m_walk.placeZ = z;
    RequestWalkMode(true);
    // 入れなかった（地形を表示していない）なら、場所の指定を残さない。
    if (!m_walk.enterRequested) m_walk.placeSet = false;
}

void Application::PrepareWalkMode() {
    renderer::Camera& camera = m_renderer.GetCamera();
    // 人形の影を細かく写すための近景の影の段。カメラの腕の長さ（望みの値。地形に当たって縮めた値ではない）から
    // 決め、段階的に丸める（腕の長さを変えるたびに影の細かさが連続に変わると、影がちらつく）。
    if (m_walk.active) {
        const float boom = !m_drive.active ? m_walk.boom : m_drive.driverView ? 0.0f : m_drive.boom;
        const float wanted = std::clamp(boom * kNearShadowPerBoom, kNearShadowMin, kNearShadowMax);
        m_renderer.SetNearShadowCascade(std::pow(kNearShadowStep, std::ceil(std::log(wanted) / std::log(kNearShadowStep))));
    } else {
        m_renderer.SetNearShadowCascade(0.0f);
    }
    if (m_options.walk && !m_walk.optionApplied) {
        m_walk.optionApplied = true;
        RequestWalkMode(true);
        m_drive.requested = m_options.drive && m_walk.enterRequested;
    }
    if (m_walk.exitRequested || (m_walk.active && DetachedTerrain())) {
        m_walk.exitRequested = false;
        if (m_walk.active) {
            m_walk.active = false;
            EndDrive();
            ReleaseWalkCapture();
            // 視点は歩いた先に残す（そこから編集を続けられるように）。クリップ面の設定だけ戻す。
            camera.SetClip(m_walk.savedAutoClip, m_walk.savedNearZ, m_walk.savedFarZ);
            // 写しは合成の解像度ぶん（4096² で 64 MB）あるので、抜けたら手放す。
            m_walk.heightfield = {};
            m_walk.surface.Clear();
            m_walk.surfaceKey = 0;
            m_walk.heightRead = false;
            ClearObstacles();
        }
    }

    const compositor::MaterialEvaluator& evaluator = m_renderer.Evaluator();
    // 評価の最中は読まない（コンピュートキューが合成結果に触っている）。終わるまで前の写しで歩く。
    const bool canRead = evaluator.Textures().IsValid() && !evaluator.IsEvaluating();
    const auto readHeight = [&] {
        if (!m_renderer.ReadbackTerrainHeight(m_device, m_walk.heightfield)) return false;
        m_walk.heightRevision = evaluator.EvaluatedRevision();
        m_walk.heightRead = true;
        return true;
    };
    const character::GroundHeight ground = WalkerGround();

    if ((m_walk.active || m_walk.enterRequested) && canRead) UpdateObstacles();
    if (m_walk.enterRequested && canRead) {
        m_walk.enterRequested = false;
        const bool drive = std::exchange(m_drive.requested, false);
        if (!m_character.IsValid() && !m_character.Create(m_device, character::BuildMesh(), L"CharacterMesh")) {
            TG_LOG_ERROR(ui::Tr("歩行モードの人形のメッシュを作れませんでした", "Failed to create the walk mode mannequin mesh"));
            return;
        }
        if (drive && !CreateCarMeshes()) return;
        if (!readHeight()) {
            TG_LOG_ERROR(ui::Tr("歩行モード: 地形の高さを読めませんでした", "Walk mode: failed to read the terrain height"));
            return;
        }
        // 注視点の真下の地形に、カメラの向いている方を向かせて置く。
        const renderer::CameraState state = camera.State();
        const float half = std::max(m_renderer.PlaneSize() * 0.5f - kEdgeMargin, 0.0f);
        // 開発用（--walk-heading）。人形の向きと自動で進む向きを、カメラの向きからこの角度だけ回す。
        const float walkYaw = state.yaw + m_options.walkHeadingDegrees * (kTwoPi / 360.0f);
        // 置く場所は、右クリックで指した所、開発用の --walk-at、注視点の順。
        const float placeX = m_walk.placeSet ? m_walk.placeX : m_options.walkAtSet ? m_options.walkAtX : state.target.x;
        const float placeZ = m_walk.placeSet ? m_walk.placeZ : m_options.walkAtSet ? m_options.walkAtZ : state.target.z;
        m_walk.placeSet = false;
        m_walk.controller.Place(std::clamp(placeX, -half, half), std::clamp(placeZ, -half, half),
                                std::atan2(-std::sin(walkYaw), -std::cos(walkYaw)),
                                [this](float x, float z) { return StandingHeight(x, z, -1.0e9f); });
        KeepOutOfObstacles(m_walk.controller.X(), m_walk.controller.Z());
        m_walk.locomotion.Reset({m_walk.controller.X(), m_walk.controller.Z(), m_walk.controller.Heading()}, ground);
        m_walk.autoX = -std::sin(walkYaw);
        m_walk.autoZ = -std::cos(walkYaw);
        m_walk.frozen = false;
        m_walk.savedAutoClip = state.autoClip;
        m_walk.savedNearZ = state.nearZ;
        m_walk.savedFarZ = state.farZ;
        m_walk.boom = m_settings.Character().cameraDistance;
        m_walk.boomCurrent = m_walk.boom;
        m_walk.pivotY = m_walk.controller.Y();
        m_walk.autoFrames = m_options.walkForwardFrames;
        m_walk.gamepad = {};
        m_walk.showPadControls = false;
        m_walk.jumpQueued = 0.0f;
        m_walk.blendLeft = 0.0f;
        m_drive.boom = kChaseEntryBoom;
        m_walk.mouse = {};
        m_walk.takesKeys = true;
        m_walk.wasFocused = false;
        m_walk.framesActive = 0;
        // 向きはそのまま、仰角だけ人形を追う高さへ直す（真上から見ていた視点のまま入ると、頭しか見えない）。
        renderer::CameraState entry = state;
        entry.pitch = kEntryPitch;
        // 開発用（--walk-orbit）。人形の向きはそのまま、カメラだけ回り込む。
        entry.yaw += m_options.walkOrbitDegrees * (kTwoPi / 360.0f);
        camera.SetState(entry);
        if (drive) BeginDrive(m_walk.controller.X(), m_walk.controller.Z(), m_walk.controller.Heading());
        m_walk.active = true;
    }
    if (std::exchange(m_drive.callRequested, false) && m_walk.active && m_walk.heightRead) CallCar();
    if (m_walk.active && canRead && evaluator.EvaluatedRevision() != m_walk.heightRevision) {
        // 地形が変わった。読み直して、足元の高さだけ取り直す。
        if (readHeight()) {
            m_drive.groundChanged = true;
            m_walk.controller.SnapToGround(ground);
            m_walk.locomotion.Reset({m_walk.controller.X(), m_walk.controller.Z(), m_walk.controller.Heading()}, ground);
        }
    }
}

bool Application::HandleWalkMode(bool hovered, const ImVec2& viewportMin, const ImVec2& viewportMax) {
    if (!m_walk.active || !m_walk.heightRead) return false;
    const ImGuiIO& io = ImGui::GetIO();
    renderer::Camera& camera = m_renderer.GetCamera();

    // 入力を受けるのは、アプリが前面にあって、文字入力もポップアップも無いとき。
    const bool focused = m_window.IsForeground() && !io.WantTextInput &&
                         !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);

    // 文字入力やポップアップを閉じる Esc では抜けない（ImGui は、この関数より先に閉じている）。
    if (focused && m_walk.wasFocused && ImGui::IsKeyPressed(ImGuiKey_Escape, false)) RequestWalkMode(false);
    m_walk.wasFocused = focused;

    // 自動撮影の移動には接続中のコントローラーを混ぜない。
    const float padDt = std::clamp(io.DeltaTime, 0.0f, 0.1f);
    WalkPadInput pad;
    if (focused && m_walk.autoFrames == 0 && !m_walk.frozen) {
        pad = m_walk.gamepad.Poll(io.DeltaTime, XInputGetState);
        if (pad.exit) RequestWalkMode(false);
    } else {
        m_walk.gamepad = {};
    }

    // --- 見回す。カーソルを隠し、同じ場所へ戻し続ける（画面の端で止まらないように）。Tab で放す ---
    WalkMouse& mouse = m_walk.mouse;
    POINT cursor{};
    const bool located = ::GetCursorPos(&cursor) != 0;
    float mouseX = io.MouseDelta.x, mouseY = io.MouseDelta.y;
    if (mouse.active) {
        mouseX = located ? static_cast<float>(cursor.x - mouse.anchorX) : 0.0f;
        mouseY = located ? static_cast<float>(cursor.y - mouse.anchorY) : 0.0f;
    }
    if (focused) {
        WalkMouse::Input state;
        state.seconds = padDt;
        state.toggle = ImGui::IsKeyPressed(ImGuiKey_Tab, false) && !io.KeyCtrl && !io.KeyAlt;
        state.hovered = hovered;
        state.leftClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Left);
        state.rightClicked = ImGui::IsMouseClicked(ImGuiMouseButton_Right);
        state.rightDown = ImGui::IsMouseDown(ImGuiMouseButton_Right);
        state.moved = mouseX != 0.0f || mouseY != 0.0f;
        state.pad = pad.Active();
        mouse.Update(state);
    }
    float lookX = 0.0f, lookY = 0.0f;
    if (focused && mouse.Looking()) {
        if (mouse.active) {
            lookX = mouseX;
            lookY = mouseY;
        } else {
            ImGui::SetWindowFocus();
        }
        if (mouse.dragging) {
            // 放したまま右ドラッグで見回すときは、押した場所に留める。
            if (!mouse.active && located) {
                mouse.anchorX = cursor.x;
                mouse.anchorY = cursor.y;
            }
        } else if (!mouse.active) {
            // ImGui の座標は、マルチビューポートでは画面座標、そうでなければクライアント座標。
            POINT center{static_cast<LONG>((viewportMin.x + viewportMax.x) * 0.5f),
                         static_cast<LONG>((viewportMin.y + viewportMax.y) * 0.5f)};
            if ((io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) == 0) ::ClientToScreen(m_window.Handle(), &center);
            mouse.anchorX = center.x;
            mouse.anchorY = center.y;
        }
        mouse.active = true;
        ::SetCursorPos(mouse.anchorX, mouse.anchorY);
        ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    } else {
        ReleaseWalkCapture();
    }
    m_walk.takesKeys = mouse.active || FocusLeavesKeysToWalk();
    const bool keys = focused && m_walk.takesKeys;
    if (!io.WantTextInput) {
        // 選んでいるパネルの項目へ、Tab（次の項目へ移る）と Space（項目を押す）が届かないようにする。
        const ImGuiID owner = ImGui::GetID("##walkKeys");
        ImGui::SetKeyOwner(ImGuiKey_Tab, owner);
        if (m_walk.takesKeys) ImGui::SetKeyOwner(ImGuiKey_Space, owner);
        // 運転は矢印キーも使う（ImGui の項目の移動へ渡さない）。
        if (m_walk.takesKeys && m_drive.active) {
            for (const ImGuiKey key : {ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow}) ImGui::SetKeyOwner(key, owner);
        }
    }
    const float wheel = mouse.active || hovered ? io.MouseWheel : 0.0f;

    const auto& settings = m_settings.Character();
    const float sensitivity = kLookRadiansPerPixel * settings.sensitivity;
    if (m_drive.active || m_board.phase == BoardMode::Phase::Move) {
        const DriveModeInput drive{lookX * sensitivity, lookY * sensitivity, wheel, padDt, focused, keys, pad};
        if (m_board.phase == BoardMode::Phase::Move) {
            UpdateBoarding(drive, viewportMin, viewportMax);
        } else {
            UpdateDrive(drive, viewportMin, viewportMax);
        }
        if (mouse.Hidden(m_walk.showPadControls, hovered)) ImGui::SetMouseCursor(ImGuiMouseCursor_None);
        return true;
    }

    renderer::CameraState state = camera.State();
    state.yaw = std::remainder(state.yaw - lookX * sensitivity + pad.yaw * padDt, kTwoPi);
    state.pitch = std::clamp(state.pitch + lookY * sensitivity + pad.pitch * padDt, kMinPitch, kMaxPitch);
    const float zoom = wheel + pad.zoom * padDt;
    if (focused && zoom != 0.0f) {
        m_walk.boom = std::clamp(m_walk.boom * std::pow(1.1f, -zoom), kMinBoom, kMaxBoom);
    }

    // --- 動く。前はカメラの向いている方（水平）、右はその右 ---
    const float forwardX = -std::sin(state.yaw), forwardZ = -std::cos(state.yaw);
    const float rightX = -forwardZ, rightZ = forwardX;
    character::WalkInput input;
    input.walkSpeed = settings.walkSpeed;
    input.runSpeed = settings.runSpeed;
    input.jumpHeight = settings.jumpHeight;
    float deltaSeconds = io.DeltaTime;
    // --walk-freeze で止めた後は、体も姿勢も進めない（カメラだけ動く）。
    const bool advance = !m_walk.frozen;
    if (m_walk.autoFrames == 0) ++m_walk.framesActive;
    if (m_walk.autoFrames > 0) {
        // 開発用（--walk-forward）。決まった歩数だけ走らせる。
        --m_walk.autoFrames;
        input.moveX = m_walk.autoX;
        input.moveZ = m_walk.autoZ;
        input.gait = m_options.walkAutoWalk ? character::Gait::Walk
                     : m_options.walkAutoFast ? character::Gait::FastTravel : character::Gait::Run;
        if (m_options.walkJumpFrames != 0 && m_walk.autoFrames == m_options.walkJumpFrames) m_walk.jumpQueued = kJumpBuffer;
        deltaSeconds = kAutoStepSeconds;
        if (m_walk.autoFrames == 0 && m_options.walkFreeze) m_walk.frozen = true;
    } else if (focused) {
        float forward = 0.0f, right = 0.0f;
        if (keys && ImGui::IsKeyDown(ImGuiKey_W)) forward += 1.0f;
        if (keys && ImGui::IsKeyDown(ImGuiKey_S)) forward -= 1.0f;
        if (keys && ImGui::IsKeyDown(ImGuiKey_D)) right += 1.0f;
        if (keys && ImGui::IsKeyDown(ImGuiKey_A)) right -= 1.0f;
        const bool keyboardMove = forward != 0.0f || right != 0.0f;
        if (!keyboardMove) {
            forward = pad.forward;
            right = pad.right;
        }
        if (!m_walk.gamepad.Connected() || keyboardMove || lookX != 0.0f || lookY != 0.0f || wheel != 0.0f) {
            m_walk.showPadControls = false;
        } else if (pad.Active()) {
            m_walk.showPadControls = true;
        }
        input.moveX = forwardX * forward + rightX * right;
        input.moveZ = forwardZ * forward + rightZ * right;
        if (settings.jump && ((keys && ImGui::IsKeyPressed(ImGuiKey_Space, false)) || pad.jump)) m_walk.jumpQueued = kJumpBuffer;
        if ((keys && io.KeyCtrl) || (!keyboardMove && pad.fast)) {
            input.gait = character::Gait::FastTravel;
        } else if ((keys && io.KeyShift) || (!keyboardMove && pad.run > 0.0f)) {
            input.gait = character::Gait::Run;
            if (!keys || !io.KeyShift) input.runSpeed = std::lerp(settings.walkSpeed, settings.runSpeed, pad.run);
        }
        const auto pressed = [&](ImGuiKey key) { return keys && !io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(key, false); };
        if (m_board.phase == BoardMode::Phase::None) {
            if ((pressed(ImGuiKey_F) || pad.board) && NearCar()) BeginEnter();
            if (pressed(ImGuiKey_G) || pad.recover) m_drive.callRequested = true;
        }
    }
    UpdateParkedCar(std::clamp(deltaSeconds, 0.0f, 0.1f));
    if (m_board.phase != BoardMode::Phase::None) ApproachCar(std::clamp(deltaSeconds, 0.0f, 0.1f), input);
    // ゲームパッドで歩いている間に放したカーソルは、触らなければ隠す。
    if (mouse.Hidden(m_walk.showPadControls, hovered)) ImGui::SetMouseCursor(ImGuiMouseCursor_None);
    const character::GroundHeight ground = WalkerGround();
    const float half = std::max(m_renderer.PlaneSize() * 0.5f - kEdgeMargin, 0.0f);
    character::WalkController& controller = m_walk.controller;
    if (advance) {
        // 重いシーンでも接地・蹴り出しを飛ばさないよう、移動と歩容を一緒に刻む。
        const float elapsed = std::clamp(deltaSeconds, 0.0f, 0.1f);
        const int steps = std::max(1, static_cast<int>(std::ceil(elapsed * 60.0f)));
        const float dt = elapsed / static_cast<float>(steps);
        character::Pose pose{};
        for (int step = 0; step < steps; ++step) {
            // 先行入力は、接地している最初の刻みで 1 回だけ使う。
            const bool wasAirborne = controller.Airborne();
            input.jump = m_walk.jumpQueued > 0.0f;
            const float fromX = controller.X(), fromZ = controller.Z();
            controller.Update(dt, input, ground, half);
            // 壁に向かって歩き続けている間は、立ち止まった姿勢にする。
            const float moving = KeepOutOfObstacles(fromX, fromZ) ? 0.0f : 1.0f;
            if (!wasAirborne && controller.Airborne()) m_walk.jumpQueued = 0.0f;
            m_walk.jumpQueued = std::max(0.0f, m_walk.jumpQueued - dt);
            const character::BodyState body{controller.X(), controller.Z(), controller.Heading(), controller.VelocityX() * moving,
                                            controller.VelocityZ() * moving, settings.bounce, controller.Height(),
                                            controller.VelocityY(), controller.Airborne()};
            pose = m_walk.locomotion.Update(dt, body, ground);
        }
        KeepOutOfCar();
        m_walk.pose = pose = BlendWalkPose(pose, elapsed);
        const XMMATRIX root = XMMatrixRotationY(controller.Heading()) *
                              XMMatrixTranslation(controller.X(), controller.Y(), controller.Z());
        m_walk.parts = character::PartTransforms(pose, root);
        if (m_walk.frozen) {
            TG_LOG_INFO("walk-freeze: x=%.2f z=%.2f y=%.2f speed=%.2f grade=%.3f phase=%.2f height=%.2f vy=%.2f", controller.X(),
                        controller.Z(), controller.Y(), controller.Speed(), controller.Grade(), m_walk.locomotion.Phase(),
                        controller.Height(), controller.VelocityY());
        }
    }

    // --- カメラ。人形の軸から腕を伸ばし、地形に潜る手前まで縮める ---
    m_walk.pivotY += (controller.Y() - m_walk.pivotY) * (1.0f - std::exp(-kPivotResponse * deltaSeconds));
    m_walk.pivotY = std::clamp(m_walk.pivotY, controller.Y() - kPivotMaxLag, controller.Y() + kPivotMaxLag);
    const XMFLOAT3 pivot{controller.X(), m_walk.pivotY + kWalkPivotHeight, controller.Z()};
    const XMFLOAT3 toEye{std::cos(state.pitch) * std::sin(state.yaw), std::sin(state.pitch),
                         std::cos(state.pitch) * std::cos(state.yaw)};
    const float allowed = CameraReach(pivot, toEye, m_walk.boom, kBoomProbeStep, kCameraClearance, kBlockedMinBoom);
    if (allowed < m_walk.boomCurrent) {
        m_walk.boomCurrent = allowed;
    } else {
        m_walk.boomCurrent += (allowed - m_walk.boomCurrent) * (1.0f - std::exp(-kBoomRecovery * deltaSeconds));
    }
    state.target = pivot;
    state.distance = m_walk.boomCurrent;
    // 手動のクリップ面はシーン全体を見るための値なので、歩行中は自動（距離に比例するニア）にする。
    state.autoClip = true;
    camera.SetState(state);

    // --- 操作の案内（下の中央） ---
    {
        char text[384] = {};
        const char* controls = m_walk.showPadControls
            ? ui::Tr("左スティック: 移動 / RT: 走る / RB: 高速移動 / A: ジャンプ / 右スティック: 見回す / 十字キー上下: 距離 / B: 終了",
                     "Left stick: move / RT: run / RB: fast travel / A: jump / Right stick: look / D-pad up/down: zoom / B: exit")
            : !m_walk.takesKeys
            ? ui::Tr("キーは選択中のパネルへ / ビューポートをクリックか Tab: 歩行に戻る / Esc: 終了",
                     "Keys go to the selected panel / Click the viewport or Tab: back to walking / Esc: exit")
            : mouse.released
            ? ui::Tr("WASD: 歩く / Shift: 走る / 右ドラッグ: 見回す / クリックか Tab: マウスで見回す / Esc: 終了",
                     "WASD: walk / Shift: run / Right-drag: look / Click or Tab: mouse look / Esc: exit")
            : ui::Tr("WASD: 歩く / Shift: 走る / Ctrl: 高速移動 / Space: ジャンプ / マウス: 見回す / ホイール: カメラの距離 / Tab: カーソルを出す / Esc: 終了",
                     "WASD: walk / Shift: run / Ctrl: fast travel / Space: jump / Mouse: look / Wheel: camera distance / Tab: free cursor / Esc: exit");
        const bool driving = m_board.phase != BoardMode::Phase::None, notice = ImGui::GetTime() < m_board.noticeUntil;
        const bool tipped = m_drive.present && m_drive.car.Upright() < 0.8f;
        const char* car = !m_walk.takesKeys ? "" : driving ? ui::Tr("車へ向かっています（動かすと、やめる） / ", "Walking to the vehicle (move to cancel) / ")
            : !NearCar() ? (m_walk.showPadControls ? ui::Tr("X: 車を呼ぶ / ", "X: call the vehicle / ") : ui::Tr("G: 車を呼ぶ / ", "G: call the vehicle / "))
            : tipped ? (m_walk.showPadControls ? ui::Tr("Y: 車を起こす / ", "Y: recover the vehicle / ") : ui::Tr("F: 車を起こす / ", "F: recover the vehicle / "))
                     : (m_walk.showPadControls ? ui::Tr("Y: 車に乗る / ", "Y: get in / ") : ui::Tr("F: 車に乗る / ", "F: get in / "));
        const std::string line = notice ? m_board.notice : std::string(car) + controls;
        controls = line.c_str();
        std::snprintf(text, sizeof(text), ui::Tr("歩行モード  %.1f m/s  傾斜 %+.0f°   %s", "Walk mode  %.1f m/s  slope %+.0f°   %s"),
                      controller.Speed(), std::atan(controller.Grade()) * (360.0f / kTwoPi), controls);
        DrawWalkNote(text, viewportMin, viewportMax);
    }
    return true;
}

void Application::DrawWalkNote(const char* text, const ImVec2& viewportMin, const ImVec2& viewportMax) const {
    const ImVec2 size = ImGui::CalcTextSize(text);
    const float padding = ui::Scaled(6.0f);
    const ImVec2 min((viewportMin.x + viewportMax.x - size.x) * 0.5f - padding,
                     viewportMax.y - size.y - padding * 2.0f - ui::Scaled(16.0f));
    const ImVec2 max(min.x + size.x + padding * 2.0f, min.y + size.y + padding * 2.0f);
    ImDrawList* drawList = ImGui::GetWindowDrawList();
    drawList->AddRectFilled(min, max, ImGui::GetColorU32(ImGuiCol_PopupBg), ImGui::GetStyle().FrameRounding);
    drawList->AddText(ImVec2(min.x + padding, min.y + padding), ImGui::GetColorU32(ImGuiCol_Text), text);
}

renderer::ActorFrame Application::MakeActorFrame(const XMFLOAT4X4& viewProjection, bool shadow) {
    renderer::ActorFrame frame;
    frame.viewProjection = viewProjection;
    frame.cameraPosition = m_renderer.GetCamera().Position();
    frame.shadow = shadow;
    frame.environment = &m_renderer.GetEnvironment();
    frame.iblIntensity = m_renderer.EnvironmentIntensity();
    const renderer::LightSettings& light = m_renderer.EffectiveLight();
    frame.lightDirection = light.Direction();
    frame.lightColor = light.color;
    frame.lightIlluminance = light.illuminance;
    frame.lamps = m_renderer.CurrentInstancePass().lamps;
    if (!shadow) {
        frame.shadows = m_renderer.InstanceShadows();
        const auto& clouds = m_renderer.InstanceClouds();
        frame.atmosphere = clouds.atmosphere;
        frame.cloudNoiseIndex = clouds.noiseIndex;
        frame.atmosphericMode = clouds.mode;
        frame.ambient = m_renderer.InstanceAmbient();
    }
    return frame;
}

void Application::DrawWalkActors(ID3D12GraphicsCommandList* commandList, const XMFLOAT4X4& viewProjection, bool shadow) {
    if (!m_walk.active || !m_walk.heightRead || !m_character.IsValid()) return;
    // メインのビューポートにだけ出す（グラフエディタのビューには描かない）。
    if (m_renderer.CurrentInstancePass().editor) return;
    const renderer::ActorFrame frame = MakeActorFrame(viewProjection, shadow);
    // 頂点の uv.y の 0 = 体、1 = 関節。
    const auto& settings = m_settings.Character();
    renderer::ActorMaterial materials[2];
    std::copy_n(settings.bodyColor, 3, materials[0].color);
    std::copy_n(settings.jointColor, 3, materials[1].color);
    materials[0].roughness = materials[1].roughness = settings.roughness;
    if (shadow || m_drive.active || m_walk.boomCurrent >= kHideWalkerBoom) {
        m_renderer.RecordInstanceDrawCalls(m_character.Draw(m_device, m_pipelineCache, commandList, frame, m_walk.parts, materials));
    }
    if (m_drive.present) DrawCar(commandList, frame, false);
}

}  // namespace tg
