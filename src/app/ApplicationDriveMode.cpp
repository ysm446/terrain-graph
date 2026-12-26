// 運転モード。オフロード車を地形と道路の上で走らせ、後ろか運転席から見る。
//
// 歩行モードの一種として動く（足元の高さの写し、道路の面、カーソルとゲームパッド、出入りは ApplicationWalkMode.cpp の
// ものをそのまま使う）。ビューポートの右クリックの「ここから運転」で入り、Esc で抜ける。シーンには保存しない。
//
// - 物理は vehicle/Vehicle、地形との当たりは vehicle/TerrainContact。ここは入力・カメラ・描く部品の受け渡しだけを持つ。
// - 車の形は建物グラフ（assets/vehicles）。はじめて運転するときに評価してメッシュにする。
// - 建物・木の幹・岩に当たる（ApplicationObstacles.cpp。歩行モードと同じもの）。
// 設計は docs/design/drive-mode.md。

#include "app/Application.h"

#include "core/Log.h"
#include "ui/UiStyle.h"
#include "vehicle/Boarding.h"
#include "vehicle/TerrainContact.h"
#include "vehicle/VehicleModel.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>

using namespace DirectX;

namespace tg {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 2.0f * kPi;
// 後ろから追うカメラの、腕の長さの範囲（m）、仰角の範囲とふだんの仰角（rad）、軸の高さ（m）、焦点距離（mm）。
constexpr float kMinBoom = 3.5f, kMaxBoom = 60.0f;
constexpr float kMinPitch = -0.6f, kMaxPitch = 1.35f, kChasePitch = 0.19f;
constexpr float kChasePivotHeight = 1.35f, kChaseFocal = 26.0f, kDriverFocal = 21.0f;
// カメラが車の向きを追う速さと、縮めた腕・揺れをならした軸が戻る速さ（1 / 秒）。軸が車から離れられる高さ（m）。
constexpr float kChaseResponse = 3.5f, kBoomRecovery = 4.0f, kPivotResponse = 8.0f, kPivotMaxLag = 0.6f;
// 見回した後、触らずに走っているとカメラが後ろへ戻るまでの時間（秒）と、戻る速さ（1 / 秒）。
constexpr float kLookHold = 1.5f, kLookReturn = 2.5f;
// カメラを地形から離しておく高さと、腕を縮めるときに調べる刻み、一番短い腕（m）。
constexpr float kCameraClearance = 0.35f, kBoomProbeStep = 0.3f, kBlockedMinBoom = 1.0f;
// ハンドルの回る量の、前輪の向きに対する倍率。
constexpr float kSteeringRatio = 7.0f;
// 地形が変わったとき、車がこれより離れていれば置き直す（m）。
constexpr float kReplaceDistance = 0.3f;
// 車を置く場所に物があるとき、まわりを試す回数（2 m ごとの輪に 8 か所ずつ）。
constexpr int kPlaceTries = 32;
// 開発用の自動運転の 1 フレームの時間（秒）と、線に沿って走る速さ・まっすぐ走る速さ（m/s）。
constexpr float kAutoStepSeconds = 1.0f / 60.0f, kPilotSpeed = 16.0f, kStraightSpeed = 8.0f;
// 窓ガラスの濃さ（面 1 枚ぶん）と、ブレーキ灯の輝度（cd/m²）。暗い所では、露出が上がって白く飛ばないように下げる。
constexpr float kGlassOpacity = 0.24f;
constexpr float kBrakeLamp[3] = {9000.0f, 180.0f, 90.0f}, kBrakeLampDark[3] = {60.0f, 1.2f, 0.6f};
// 前照灯の光度（cd。1 灯）、光の下向きの傾き、点けたときのレンズと尾灯の輝度（cd/m²）。
constexpr float kLampIntensity = 9000.0f, kLampDip = 0.02f;
constexpr float kHeadLens[3] = {30000.0f, 28200.0f, 25200.0f}, kTailLamp[3] = {25.0f, 0.5f, 0.25f};
// 水平な地面の直射光がこれより暗ければ、前照灯が自動で点く（lux）。
constexpr float kDarkIlluminance = 1000.0f;
// 速度メーターの目盛りの端の、一番小さい値（km/h）。
constexpr float kMeterMin = 160.0f;
// これより傾いて（車体の上向きの割合）止まりかけていたら、起こす操作を案内する。速さは m/s。
constexpr float kTipped = 0.35f, kTippedSpeed = 1.5f;
// 降りられる速さ（m/s）。
constexpr float kExitSpeed = 0.15f;

std::vector<XMFLOAT2> ReadPath(const std::filesystem::path& path) {
    std::vector<XMFLOAT2> points;
    std::ifstream stream(path);
    float x = 0.0f, z = 0.0f;
    while (stream >> x >> z) points.push_back({x, z});
    return points;
}

std::array<renderer::ActorMaterial, vehicle::kSlotCount> CarMaterials(const io::VehicleSettings& settings, bool lamps, bool braking, bool dark) {
    using vehicle::Slot;
    std::array<renderer::ActorMaterial, vehicle::kSlotCount> out;
    const auto gray = [&](Slot slot, float value, float metallic, float roughness) {
        out[static_cast<size_t>(slot)] = {{value, value, value}, metallic, {}, roughness};
    };
    out[static_cast<size_t>(Slot::Paint)] = {{settings.color[0], settings.color[1], settings.color[2]}, settings.metallic, {}, settings.roughness};
    gray(Slot::Trim, 0.018f, 0.0f, 0.55f);
    gray(Slot::Chrome, 0.75f, 1.0f, 0.12f);
    gray(Slot::LampHead, 0.55f, 0.0f, 0.08f);
    out[static_cast<size_t>(Slot::LampTail)] = out[static_cast<size_t>(Slot::Gauge)] = {{0.22f, 0.010f, 0.008f}, 0.0f, {}, 0.15f};
    if (lamps) {
        std::copy_n(kHeadLens, 3, out[static_cast<size_t>(Slot::LampHead)].emission);
        std::copy_n(kTailLamp, 3, out[static_cast<size_t>(Slot::LampTail)].emission);
    }
    if (braking) std::copy_n(dark ? kBrakeLampDark : kBrakeLamp, 3, out[static_cast<size_t>(Slot::LampTail)].emission);
    gray(Slot::Plate, 0.72f, 0.0f, 0.45f);
    gray(Slot::Interior, 0.06f, 0.0f, 0.75f);
    gray(Slot::InteriorLight, 0.38f, 0.0f, 0.85f);
    gray(Slot::Tire, 0.02f, 0.0f, 0.85f);
    gray(Slot::Rim, 0.55f, 1.0f, 0.28f);
    gray(Slot::Hub, 0.10f, 0.8f, 0.45f);
    out[static_cast<size_t>(Slot::Glass)] = {{0.012f, 0.015f, 0.016f}, 0.0f, {}, 0.05f};
    return out;
}

vehicle::VehicleTuning TuningOf(const io::VehicleSettings& settings) {
    return {settings.mass, settings.power * 1000.0f, settings.grip, settings.stability};
}

}  // namespace

void Application::RequestDriveModeAt(float x, float z) {
    if (m_walk.active) return;
    RequestWalkModeAt(x, z);
    m_drive.requested = m_walk.enterRequested;
}

bool Application::CreateCarMeshes() {
    if (m_car.IsValid() && m_carGlass.IsValid()) return true;
    vehicle::ModelParts parts;
    vehicle::RenderMeshes meshes;
    std::string error;
    if (!vehicle::LoadModel(std::filesystem::path(TG_ASSET_DIR) / "vehicles", vehicle::OffroadShape(), parts, error) ||
        !vehicle::BuildRenderMeshes(parts, meshes, error)) {
        TG_LOG_ERROR(ui::Tr("車の形を読めませんでした: %s", "Failed to load the vehicle model: %s"), error.c_str());
        return false;
    }
    return m_car.Create(m_device, meshes.solid, L"VehicleMesh") && m_carGlass.Create(m_device, meshes.glass, L"VehicleGlassMesh");
}

vehicle::TerrainContact Application::DriveContact() {
    return {[this](float x, float z) { return WalkGroundHeight(x, z); }, m_renderer.PlaneSize() * 0.5f, &m_obstacles.world};
}

void Application::BeginDrive(float x, float z, float heading) {
    const vehicle::TerrainContact contact = DriveContact();
    const vehicle::Surroundings around = contact.Around();
    m_drive.pilot = {};
    if (!m_options.drivePath.empty()) {
        // 開発用: 線に沿って走らせる。線の始まりに、その向きで置く。
        std::vector<XMFLOAT2> points = ReadPath(m_options.drivePath);
        if (points.size() < 2) {
            TG_LOG_ERROR(ui::Tr("走らせる線を読めませんでした", "Failed to read the drive path"));
        } else {
            m_drive.pilot = vehicle::PathPilot(std::move(points), false, kPilotSpeed);
            const XMFLOAT2 first = m_drive.pilot.At(0.0f), aim = m_drive.pilot.At(6.0f);
            x = first.x;
            z = first.y;
            heading = std::atan2(aim.x - first.x, aim.y - first.y);
        }
    }
    m_drive.car = {};
    m_drive.car.tuning = TuningOf(m_settings.Vehicle());
    // 物に重なるなら、近くの空いた所へずらす。空いた所が無ければ、指定の場所に置く。
    const auto placeAt = [&](float px, float pz) {
        m_drive.car.Place(px, StandingHeight(px, pz, -1.0e9f), pz, heading, around);
        m_drive.car.Settle(around);
        return CarFits();
    };
    if (!placeAt(x, z)) {
        const float half = m_renderer.PlaneSize() * 0.5f - 3.0f;
        bool found = false;
        for (int i = 0; i < kPlaceTries && !found; ++i) {
            const float angle = kTwoPi * static_cast<float>(i) / 8.0f, distance = 2.0f * static_cast<float>(i / 8 + 1);
            const float px = x + std::cos(angle) * distance, pz = z + std::sin(angle) * distance;
            found = std::abs(px) < half && std::abs(pz) < half && placeAt(px, pz);
        }
        if (!found) placeAt(x, z);
    }
    m_drive.present = true;
    m_drive.lamps.reset();
    m_drive.exitQueued = false;
    m_board = {};
    m_drive.boom = m_drive.boomCurrent = kChaseEntryBoom;
    m_drive.chaseYaw = m_drive.car.Heading() + kPi;
    m_drive.pivotY = m_drive.car.Position().y;
    m_drive.orbitYaw = m_options.walkOrbitDegrees * (kTwoPi / 360.0f);
    m_drive.orbitPitch = 0.0f;
    m_drive.lookIdle = 0.0f;
    m_drive.driverView = m_options.driveFromSeat;
    m_drive.savedFovY = m_renderer.GetCamera().State().fovY;
    m_drive.groundChanged = false;
    m_drive.pilotWorst = m_drive.pilotUpright = 0.0f;
    m_drive.active = true;
    if (m_options.boardTime >= 0.0f) {
        // 開発用: 乗る動きの、決まった時刻の姿勢で止める。
        m_renderer.GetCamera().SetState(ChaseCamera());
        if (BeginExit()) {
            m_board.entering = true;
            ChooseBoardDoor(m_options.boardLeft);
            m_board.time = std::min(m_options.boardTime, vehicle::BoardingSeconds(m_board.left) - 0.01f);
            m_board.from.yaw += m_drive.orbitYaw;
            m_walk.frozen = true;
        }
    }
}

void Application::StartDriving(const renderer::CameraState& state) {
    m_drive.driverView = false;
    m_drive.exitQueued = false;
    m_drive.boomCurrent = state.distance;
    m_drive.chaseYaw = m_drive.car.Heading() + kPi;
    m_drive.pivotY = m_drive.car.Position().y;
    // 見回していた向きから、走り出すと後ろへ戻る。
    m_drive.orbitYaw = std::remainder(state.yaw - m_drive.chaseYaw, kTwoPi);
    m_drive.orbitPitch = state.pitch - ChaseCamera().pitch;
    m_drive.lookIdle = 0.0f;
    m_drive.active = true;
}

XMFLOAT3 Application::ChasePivot() const {
    const XMFLOAT3 at = m_drive.car.Position();
    return {at.x, at.y + kChasePivotHeight, at.z};
}

float Application::ChaseFovY() const { return renderer::FovYFromFocalLength(kChaseFocal); }

renderer::CameraState Application::ChaseCamera() const {
    renderer::CameraState state = m_renderer.GetCamera().State();
    state.target = ChasePivot();
    state.distance = m_drive.boom;
    state.yaw = m_drive.car.Heading() + kPi;
    // 坂では、前の上り下りに合わせて傾ける。
    state.pitch = kChasePitch - 0.8f * std::asin(std::clamp(m_drive.car.Pose().body._32, -0.55f, 0.55f));
    state.fovY = ChaseFovY();
    return state;
}

void Application::ReseatCar(const vehicle::Surroundings& around) {
    vehicle::Vehicle& car = m_drive.car;
    const XMFLOAT3 at = car.Position();
    const float ground = StandingHeight(at.x, at.z, at.y);
    if (std::abs(ground - at.y) <= kReplaceDistance) return;
    car.Place(at.x, ground, at.z, car.Heading(), around);
    car.Settle(around);
    m_drive.pivotY = car.Position().y;
}

// 歩行モードを抜けるときに呼ぶ。車も消える。
void Application::EndDrive() {
    const bool boarding = m_board.phase == BoardMode::Phase::Move;
    const bool restore = m_drive.active || boarding;
    m_board = {};
    m_drive.present = m_drive.callRequested = m_drive.exitQueued = false;
    if (!restore) return;
    m_drive.active = false;
    renderer::CameraState state = m_renderer.GetCamera().State();
    state.fovY = m_drive.savedFovY;
    if (m_drive.driverView) {
        // 運転席の目の位置はそのまま、注視点を前へ離す（目の前を軸に回らないように）。
        const float ahead = m_drive.boom - state.distance;
        state.target.x -= std::cos(state.pitch) * std::sin(state.yaw) * ahead;
        state.target.y -= std::sin(state.pitch) * ahead;
        state.target.z -= std::cos(state.pitch) * std::cos(state.yaw) * ahead;
        state.distance = m_drive.boom;
    }
    m_renderer.GetCamera().SetState(state);
}

void Application::UpdateDrive(const DriveModeInput& in, const ImVec2& viewportMin, const ImVec2& viewportMax) {
    const ImGuiIO& io = ImGui::GetIO();
    const WalkPadInput& pad = in.pad;
    vehicle::Vehicle& car = m_drive.car;
    const vehicle::TerrainContact contact = DriveContact();
    const vehicle::Surroundings around = contact.Around();
    // 性能の設定は、走っている間もすぐに効かせる。
    car.tuning = TuningOf(m_settings.Vehicle());
    if (m_drive.groundChanged) {
        m_drive.groundChanged = false;
        ReseatCar(around);
    }

    // --- 操作 ---
    vehicle::DriveInput input;
    float deltaSeconds = io.DeltaTime;
    bool advance = !m_walk.frozen;
    if (m_walk.autoFrames == 0) ++m_walk.framesActive;
    if (m_walk.autoFrames > 0) {
        // 開発用（--walk-forward）。決まったフレーム数だけ、線に沿うか、まっすぐ走らせて止める。
        --m_walk.autoFrames;
        deltaSeconds = kAutoStepSeconds;
        input = m_drive.pilot.Empty() ? vehicle::DriveInput{std::clamp((kStraightSpeed - car.ForwardSpeed()) * 0.6f, -1.0f, 1.0f), 0.0f, false, false} : m_drive.pilot.Drive(car);
        if (!m_drive.pilot.Empty()) m_drive.pilotWorst = std::max(m_drive.pilotWorst, m_drive.pilot.Offset());
        m_drive.pilotUpright = std::max(m_drive.pilotUpright, 1.0f - car.Upright());
        if (m_walk.autoFrames == 0) m_walk.frozen = true;
        if (m_walk.autoFrames % 300 == 0) {
            const XMFLOAT3 at = car.Position();
            TG_LOG_INFO("drive: x=%.1f y=%.1f z=%.1f speed=%.1f km/h travelled=%.0f / %.0f m offset max=%.1f m tilt max=%.0f deg wheels=%d", at.x,
                        at.y, at.z, car.ForwardSpeed() * 3.6f, m_drive.pilot.Travelled(), m_drive.pilot.Length(), m_drive.pilotWorst,
                        std::acos(std::clamp(1.0f - m_drive.pilotUpright, -1.0f, 1.0f)) * (360.0f / kTwoPi), car.WheelsOnGround());
            m_drive.pilotWorst = m_drive.pilotUpright = 0.0f;
        }
    } else if (in.focused) {
        const auto pressed = [&](ImGuiKey key) { return in.keys && !io.KeyCtrl && !io.KeyAlt && ImGui::IsKeyPressed(key, false); };
        const auto axis = [&](ImGuiKey positive, ImGuiKey positive2, ImGuiKey negative, ImGuiKey negative2) {
            if (!in.keys) return 0.0f;
            return (ImGui::IsKeyDown(positive) || ImGui::IsKeyDown(positive2) ? 1.0f : 0.0f) -
                   (ImGui::IsKeyDown(negative) || ImGui::IsKeyDown(negative2) ? 1.0f : 0.0f);
        };
        input.throttle = axis(ImGuiKey_W, ImGuiKey_UpArrow, ImGuiKey_S, ImGuiKey_DownArrow);
        input.steer = axis(ImGuiKey_D, ImGuiKey_RightArrow, ImGuiKey_A, ImGuiKey_LeftArrow);
        input.handbrake = in.keys && ImGui::IsKeyDown(ImGuiKey_Space);
        input.keys = true;
        const bool keyboard = input.throttle != 0.0f || input.steer != 0.0f || input.handbrake;
        if (!keyboard) input = {pad.run - pad.brake, pad.right, pad.handbrake, false};
        if (!m_walk.gamepad.Connected() || keyboard || in.lookX != 0.0f || in.lookY != 0.0f || in.wheel != 0.0f) {
            m_walk.showPadControls = false;
        } else if (pad.Active()) {
            m_walk.showPadControls = true;
        }
        if (pressed(ImGuiKey_C) || pad.view) {
            m_drive.driverView = !m_drive.driverView;
            m_drive.orbitYaw = m_drive.orbitPitch = 0.0f;
        }
        if (pressed(ImGuiKey_L) || pad.lamps) m_drive.lamps = !CarLampsOn();
        if (pressed(ImGuiKey_R) || pad.recover) {
            car.Recover(around);
            car.Settle(around);  // 斜面でも、その傾きに沿って止まったところから始める
        }
        if (pressed(ImGuiKey_F) || pad.board) {
            m_drive.exitQueued = !m_drive.exitQueued;
        } else if (input.throttle > 0.0f) {
            m_drive.exitQueued = false;  // 走り出したら、降りるのをやめる
        }
        if (m_drive.exitQueued) {
            // 止まってから降りる。
            const float speed = car.ForwardSpeed();
            input = {speed > 0.5f ? -1.0f : speed < -0.5f ? 1.0f : 0.0f, input.steer, std::abs(speed) < 1.0f, input.keys};
            const XMFLOAT3 velocity = car.Velocity();
            if (std::hypot(velocity.x, velocity.y, velocity.z) < kExitSpeed && BeginExit()) {
                UpdateBoarding(in, viewportMin, viewportMax);
                return;
            }
        }
    }
    if (advance) car.Advance(deltaSeconds, input, around);

    // --- 描く部品 ---
    const vehicle::VehiclePose pose = car.Pose();
    const XMMATRIX body = XMLoadFloat4x4(&pose.body);
    const float steering = pose.steerAngle * kSteeringRatio;
    m_drive.parts = vehicle::PartMatrices(*car.shape, pose, steering);
    m_walk.parts = character::PartTransforms(vehicle::DrivingPose(*car.shape, steering), body);
    if (m_drive.driverView) {
        // 自分の頭と胴は描かない（大きさ 0 に潰す）。
        for (const character::Part part : {character::Part::Head, character::Part::Neck, character::Part::Torso}) {
            m_walk.parts[static_cast<size_t>(part)] = {};
        }
    }

    // --- カメラ ---
    const float speed = car.ForwardSpeed();
    m_drive.orbitYaw = std::remainder(m_drive.orbitYaw - in.lookX + pad.yaw * in.seconds, kTwoPi);
    m_drive.orbitPitch += in.lookY + pad.pitch * in.seconds;
    const bool looked = in.lookX != 0.0f || in.lookY != 0.0f || pad.yaw != 0.0f || pad.pitch != 0.0f;
    m_drive.lookIdle = looked ? 0.0f : m_drive.lookIdle + deltaSeconds;
    if (m_drive.lookIdle > kLookHold && std::abs(speed) > 2.0f && m_options.walkOrbitDegrees == 0.0f) {
        const float keep = std::exp(-kLookReturn * deltaSeconds);
        m_drive.orbitYaw *= keep;
        m_drive.orbitPitch *= keep;
    }
    renderer::CameraState state = m_renderer.GetCamera().State();
    XMFLOAT3 forward;
    XMStoreFloat3(&forward, XMVector3TransformNormal(XMVectorSet(0.0f, 0.0f, 1.0f, 0.0f), body));
    const XMFLOAT3 at = car.Position();
    if (m_drive.driverView) {
        m_drive.orbitYaw = std::clamp(m_drive.orbitYaw, -2.6f, 2.6f);
        m_drive.orbitPitch = std::clamp(m_drive.orbitPitch, -0.9f, 0.9f);
        XMFLOAT3 eye;
        XMStoreFloat3(&eye, XMVector3TransformCoord(XMLoadFloat3(&car.shape->driverEye), body));
        state.yaw = std::atan2(-forward.x, -forward.z) + m_drive.orbitYaw;
        state.pitch = std::clamp(std::asin(std::clamp(-forward.y, -1.0f, 1.0f)) + 0.06f + m_drive.orbitPitch, -1.3f, 1.3f);
        state.distance = 1.0f;
        state.target = {eye.x - std::cos(state.pitch) * std::sin(state.yaw), eye.y - std::sin(state.pitch),
                        eye.z - std::cos(state.pitch) * std::cos(state.yaw)};
        state.fovY = renderer::FovYFromFocalLength(kDriverFocal);
        m_drive.chaseYaw = car.Heading() + kPi;
        m_drive.pivotY = at.y;
    } else {
        const float zoom = in.wheel + pad.zoom * in.seconds;
        if (in.focused && zoom != 0.0f) m_drive.boom = std::clamp(m_drive.boom * std::pow(1.1f, -zoom), kMinBoom, kMaxBoom);
        // 走っている向きへ、遅れて回り込む。横すべりの間は、車の向きと進む向きの間を見る。
        const XMFLOAT3 velocity = car.Velocity();
        float wanted = car.Heading();
        if (speed > 4.0f) wanted += 0.5f * std::remainder(std::atan2(velocity.x, velocity.z) - wanted, kTwoPi);
        m_drive.chaseYaw += std::remainder(wanted + kPi - m_drive.chaseYaw, kTwoPi) * (1.0f - std::exp(-kChaseResponse * deltaSeconds));
        m_drive.pivotY += (at.y - m_drive.pivotY) * (1.0f - std::exp(-kPivotResponse * deltaSeconds));
        m_drive.pivotY = std::clamp(m_drive.pivotY, at.y - kPivotMaxLag, at.y + kPivotMaxLag);
        // 坂では、前の上り下りに合わせてカメラも傾ける。
        const float slope = car.Upright() > 0.6f ? std::asin(std::clamp(forward.y, -0.55f, 0.55f)) : 0.0f;
        m_drive.orbitPitch = std::clamp(m_drive.orbitPitch, kMinPitch - kChasePitch, kMaxPitch - kChasePitch);
        state.yaw = std::remainder(m_drive.chaseYaw + m_drive.orbitYaw, kTwoPi);
        state.pitch = std::clamp(kChasePitch - slope * std::cos(m_drive.orbitYaw) * 0.8f + m_drive.orbitPitch, kMinPitch, kMaxPitch);
        const XMFLOAT3 pivot{at.x, m_drive.pivotY + kChasePivotHeight, at.z};
        const XMFLOAT3 toEye{std::cos(state.pitch) * std::sin(state.yaw), std::sin(state.pitch), std::cos(state.pitch) * std::cos(state.yaw)};
        const float allowed = CameraReach(pivot, toEye, m_drive.boom, kBoomProbeStep, kCameraClearance, kBlockedMinBoom);
        if (allowed < m_drive.boomCurrent) {
            m_drive.boomCurrent = allowed;
        } else {
            m_drive.boomCurrent += (allowed - m_drive.boomCurrent) * (1.0f - std::exp(-kBoomRecovery * deltaSeconds));
        }
        state.target = pivot;
        state.distance = m_drive.boomCurrent;
        // 速いほど少し広く写す。
        state.fovY = renderer::FovYFromFocalLength(kChaseFocal) * (1.0f + 0.18f * std::clamp(speed / 40.0f, 0.0f, 1.0f));
    }
    state.autoClip = true;
    m_renderer.GetCamera().SetState(state);

    // --- 操作の案内（下の中央）と速度メーター（右下） ---
    const bool tipped = car.Upright() < kTipped && std::abs(speed) < kTippedSpeed;
    const char* controls = ImGui::GetTime() < m_board.noticeUntil ? m_board.notice.c_str()
        : m_drive.exitQueued ? ui::Tr("止まったら降ります / Esc: 終了", "Getting out once stopped / Esc: exit")
        : tipped && m_walk.takesKeys
        ? (m_walk.showPadControls ? ui::Tr("X: 車を起こす / B: 終了", "X: recover the vehicle / B: exit")
                                  : ui::Tr("R: 車を起こす / Esc: 終了", "R: recover the vehicle / Esc: exit"))
        : m_walk.showPadControls
        ? ui::Tr("RT: 走る / LT: ブレーキ・後退 / 左スティック: ハンドル / A: サイドブレーキ / LB: 視点 / 十字キー左: 前照灯 / X: 起こす / Y: 降りる / B: 終了",
                 "RT: drive / LT: brake, reverse / Left stick: steer / A: handbrake / LB: view / D-pad left: headlights / X: recover / Y: get out / B: exit")
        : !m_walk.takesKeys
        ? ui::Tr("キーは選択中のパネルへ / ビューポートをクリックか Tab: 運転に戻る / Esc: 終了",
                 "Keys go to the selected panel / Click the viewport or Tab: back to driving / Esc: exit")
        : m_walk.mouse.released
        ? ui::Tr("W: 走る / S: ブレーキ・後退 / A D: ハンドル / 右ドラッグ: 見回す / クリックか Tab: マウスで見回す / Esc: 終了",
                 "W: drive / S: brake, reverse / A D: steer / Right-drag: look / Click or Tab: mouse look / Esc: exit")
        : ui::Tr("W: 走る / S: ブレーキ・後退 / A D: ハンドル / Space: サイドブレーキ / C: 視点 / L: 前照灯 / R: 起こす / F: 降りる / Tab: カーソルを出す / Esc: 終了",
                 "W: drive / S: brake, reverse / A D: steer / Space: handbrake / C: view / L: headlights / R: recover / F: get out / Tab: free cursor / Esc: exit");
    DrawWalkNote(controls, viewportMin, viewportMax);
    DrawSpeedometer(viewportMin, viewportMax);
}

// 速さは km/h。目盛りの端は、車の最高速に合わせて 40 km/h 刻みで決める。
void Application::DrawSpeedometer(const ImVec2& viewportMin, const ImVec2& viewportMax) const {
    constexpr float kFrom = 0.75f * kPi, kSweep = 1.5f * kPi;  // 左下から時計回りに 270 度
    const vehicle::Vehicle& car = m_drive.car;
    const float speed = std::abs(car.ForwardSpeed()) * 3.6f;
    const bool reversing = car.Reversing() && car.ForwardSpeed() < -0.1f;
    const float full = std::max(std::ceil(car.TopSpeed() * 3.6f / 40.0f) * 40.0f, kMeterMin);
    const float radius = ui::Scaled(66.0f), margin = ui::Scaled(16.0f);
    const ImVec2 center(viewportMax.x - margin - radius, viewportMax.y - margin * 3.0f - ImGui::GetTextLineHeight() - radius);
    if (center.x - radius < viewportMin.x || center.y - radius < viewportMin.y) return;  // 入らない大きさなら出さない
    ImDrawList* draw = ImGui::GetWindowDrawList();
    const auto at = [&](float angle, float r) { return ImVec2(center.x + std::cos(angle) * r, center.y + std::sin(angle) * r); };
    const ImU32 textColor = ImGui::GetColorU32(ImGuiCol_Text), dim = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    draw->AddCircleFilled(center, radius, ImGui::GetColorU32(ImGuiCol_PopupBg, 0.85f), 64);

    // 目盛り。20 km/h ごとに線、40 km/h ごとに長い線と数字。
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 0.72f);
    char text[16];
    for (int value = 0; value <= static_cast<int>(full); value += 20) {
        const float angle = kFrom + kSweep * static_cast<float>(value) / full;
        const bool major = value % 40 == 0;
        draw->AddLine(at(angle, radius - ui::Scaled(major ? 13.0f : 10.0f)), at(angle, radius - ui::Scaled(5.0f)), major ? textColor : dim,
                      ui::Scaled(major ? 1.6f : 1.0f));
        if (!major) continue;
        std::snprintf(text, sizeof(text), "%d", value);
        const ImVec2 size = ImGui::CalcTextSize(text), pos = at(angle, radius - ui::Scaled(23.0f));
        draw->AddText(ImVec2(pos.x - size.x * 0.5f, pos.y - size.y * 0.5f), dim, text);
    }
    const char* unit = reversing ? ui::Tr("後退  km/h", "Reverse  km/h") : "km/h";
    const ImVec2 unitSize = ImGui::CalcTextSize(unit);
    draw->AddText(ImVec2(center.x - unitSize.x * 0.5f, center.y + ui::Scaled(34.0f)), reversing ? textColor : dim, unit);
    ImGui::PopFont();

    // 針と、下の大きな数字。
    const float needle = kFrom + kSweep * std::clamp(speed / full, 0.0f, 1.0f);
    draw->AddLine(center, at(needle, radius - ui::Scaled(9.0f)), ImGui::GetColorU32(ImGuiCol_CheckMark), ui::Scaled(2.4f));
    draw->AddCircleFilled(center, ui::Scaled(4.0f), textColor);
    ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * 1.7f);
    std::snprintf(text, sizeof(text), "%.0f", speed);
    const ImVec2 size = ImGui::CalcTextSize(text);
    draw->AddText(ImVec2(center.x - size.x * 0.5f, center.y + ui::Scaled(8.0f)), textColor, text);
    ImGui::PopFont();
}

bool Application::DarkOutside() const {
    const renderer::LightSettings& light = m_renderer.EffectiveLight();
    return light.illuminance * std::max(light.Direction().y, 0.0f) < kDarkIlluminance;
}

bool Application::CarLampsOn() const {
    return m_walk.active && m_drive.present && m_drive.lamps.value_or(DarkOutside());
}

void Application::UpdateCarLamps() {
    renderer::SceneLamps lamps;
    if (CarLampsOn()) {
        const vehicle::VehiclePose pose = m_drive.car.Pose();
        const XMMATRIX body = XMLoadFloat4x4(&pose.body);
        const XMFLOAT3& at = m_drive.car.shape->headlight;
        XMStoreFloat3(&lamps.left, XMVector3TransformCoord(XMVectorSet(at.x, at.y, at.z, 1.0f), body));
        XMStoreFloat3(&lamps.right, XMVector3TransformCoord(XMVectorSet(-at.x, at.y, at.z, 1.0f), body));
        XMStoreFloat3(&lamps.direction, XMVector3Normalize(XMVector3TransformNormal(XMVectorSet(0.0f, -kLampDip, 1.0f, 0.0f), body)));
        lamps.intensity = kLampIntensity;
    }
    m_renderer.SetLamps(lamps);
}

void Application::DrawCar(ID3D12GraphicsCommandList* commandList, const renderer::ActorFrame& shared, bool glass) {
    // 灯体のすぐ前のバンパーなどが極端に明るくなるので、自分の車は前照灯で照らさない。
    renderer::ActorFrame frame = shared;
    frame.lamps = {};
    const auto materials = CarMaterials(m_settings.Vehicle(), CarLampsOn(), m_drive.active && m_board.phase == BoardMode::Phase::None && m_drive.car.Braking(),
                                        DarkOutside());
    const renderer::ActorRenderer& mesh = glass ? m_carGlass : m_car;
    m_renderer.RecordInstanceDrawCalls(
        mesh.Draw(m_device, m_pipelineCache, commandList, frame, m_drive.parts, materials, glass ? kGlassOpacity : 1.0f));
}

}  // namespace tg
