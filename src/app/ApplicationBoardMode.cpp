// 車への乗り降り。歩行モードと運転モードの間をつなぐ。
//
// 乗る: 車のそばで F。車をよけてドアの横まで歩き（ここまでは歩行モードの移動と歩容）、向きを合わせてから、乗る動きをする。
// 降りる: 運転中に F。止まってから、乗る動きを逆にたどり、ドアの横に立った所から歩行に戻る。
// 動きとドアの選び方は vehicle/Boarding。ここは、道筋、カメラ、モードの切り替え、置いてある車、車を呼ぶ操作を持つ。
// 設計は docs/design/drive-mode.md の「乗り降り」。

#include "app/Application.h"

#include "ui/UiStyle.h"
#include "vehicle/TerrainContact.h"
#include "vehicle/VehicleModel.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <utility>

using namespace DirectX;

namespace tg {
namespace {

constexpr float kTwoPi = 6.28318530717958648f;
// 乗れる距離（車の外形から。m）と、足元の高さの差の限り。
constexpr float kBoardReach = 3.5f, kBoardHeight = 2.0f;
// これより傾いた車には乗れない（車体の上向き）。
constexpr float kBoardUpright = 0.8f;
// 歩行の姿勢と、乗り降りの姿勢をなじませる時間（秒）。
constexpr float kPoseBlend = 0.30f;
// 道筋の点に着いたとみなす距離（m。最後の点と途中の点）、進めないとみなすまでの時間（秒）、向きを合わせる速さ（rad / 秒）。
constexpr float kArrive = 0.12f, kPassing = 0.35f, kStuckTime = 1.2f, kTurnRate = 5.0f;
// 車へ向かう速さの下限（m/s）。
constexpr float kApproachSpeed = 1.6f;
// 止まったとみなす速さ（m/s）と、置いた車を動かすのをやめるまでの時間（秒）。
constexpr float kStopped = 0.15f, kSleepTime = 0.5f;
// 歩く人形の体の半径（m）。
constexpr float kBodyRadius = 0.25f;
// 車を呼ぶ距離（人形から。m）と、試す向きの数。
constexpr float kCallDistance = 3.6f;
constexpr int kCallTries = 12;
constexpr float kMinPitch = -0.6f, kMaxPitch = 1.35f;
// 乗り降りのカメラの、地形からの余り、調べる刻み、一番短い腕（m）。
constexpr float kCameraClearance = 0.3f, kProbeStep = 0.25f, kMinBoom = 0.6f;

float Smooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

XMFLOAT3 Point(const XMFLOAT4X4& matrix, float x, float y, float z) {
    XMFLOAT3 out;
    XMStoreFloat3(&out, XMVector3TransformCoord(XMVectorSet(x, y, z, 1.0f), XMLoadFloat4x4(&matrix)));
    return out;
}

XMMATRIX Inverse(const XMFLOAT4X4& matrix) { return XMMatrixInverse(nullptr, XMLoadFloat4x4(&matrix)); }

XMMATRIX WalkerRoot(const character::WalkController& walker) {
    return XMMatrixRotationY(walker.Heading()) * XMMatrixTranslation(walker.X(), walker.Y(), walker.Z());
}

}  // namespace

float Application::CameraReach(const XMFLOAT3& pivot, const XMFLOAT3& toEye, float boom, float step, float clearance, float shortest) {
    for (float t = step; t <= boom + step * 0.5f; t += step) {
        const float reach = std::min(t, boom);
        if (pivot.y + toEye.y * reach < WalkGroundHeight(pivot.x + toEye.x * reach, pivot.z + toEye.z * reach) + clearance) {
            return std::max(reach - step, shortest);
        }
    }
    // 建物と大きな岩の手前で止める（細い幹では縮めない）。
    const float blocked = m_obstacles.world.Ray(pivot, toEye, boom + clearance);
    if (blocked >= boom + clearance) return boom;
    // 壁を背にしているときは、一番短い腕でも壁を突き抜けるので、壁までの半分にする。
    return std::max(blocked - clearance, std::min(shortest, blocked * 0.5f));
}

XMFLOAT3 Application::WalkerInCar() const {
    const vehicle::VehiclePose pose = m_drive.car.Pose();
    const character::WalkController& walker = m_walk.controller;
    XMFLOAT3 out;
    XMStoreFloat3(&out, XMVector3TransformCoord(XMVectorSet(walker.X(), walker.Y(), walker.Z(), 1.0f), Inverse(pose.body)));
    return out;
}

bool Application::NearCar() const {
    if (!m_drive.present || m_drive.active || m_walk.controller.Airborne()) return false;
    const XMFLOAT3 at = WalkerInCar();
    return vehicle::DistanceToCar(*m_drive.car.shape, {at.x, at.z}) < kBoardReach && std::abs(at.y) < kBoardHeight;
}

bool Application::ChooseBoardDoor(bool left) {
    const vehicle::CarShape& shape = *m_drive.car.shape;
    const XMFLOAT4X4 body = m_drive.car.Pose().body;
    const float level = m_drive.car.Position().y;
    for (const bool side : {left, !left}) {
        m_board.left = side;
        if (!vehicle::ChooseDoor(shape, body, [&](float x, float z) { return StandingHeight(x, z, level); }, m_renderer.PlaneSize() * 0.5f, m_board.left,
                                 m_board.ground)) return false;
        if (m_board.left != side) continue;
        // 立つ所と、開いたドアの先が、壁・幹・岩でふさがっていないか。
        const XMFLOAT2 stand = vehicle::StandPoint(shape, side);
        const XMFLOAT3 at = Point(body, stand.x, m_board.ground.height, stand.y);
        const float sign = side ? 1.0f : -1.0f;
        const XMFLOAT3 door = Point(body, sign * (shape.hingeX + 0.6f * shape.doorLength * std::sin(shape.doorOpen)), 0.9f,
                                    shape.hingeZ - 0.6f * shape.doorLength * std::cos(shape.doorOpen));
        if (SpaceIsFree(at.x, at.z, kBodyRadius, at.y + 0.45f, at.y + 1.7f) && SpaceIsFree(door.x, door.z, 0.3f, door.y - 0.35f, door.y + 0.6f)) return true;
    }
    return false;
}

void Application::NotifyBoard(const char* text) {
    m_board.notice = text;
    m_board.noticeUntil = ImGui::GetTime() + 4.0;
}

// 置いてある車。降りた直後や、地形が変わった後は、止まるまで動かす。
void Application::UpdateParkedCar(float deltaSeconds) {
    if (!m_drive.present || m_drive.active) return;
    const vehicle::TerrainContact contact = DriveContact();
    const vehicle::Surroundings around = contact.Around();
    if (std::exchange(m_drive.groundChanged, false)) {
        ReseatCar(around);
        m_drive.still = 0.0f;
    }
    if (m_drive.still < kSleepTime) {
        m_drive.car.Advance(deltaSeconds, {0.0f, 0.0f, true, false}, around);
        const XMFLOAT3 v = m_drive.car.Velocity();
        m_drive.still = std::hypot(v.x, v.y, v.z) < kStopped ? m_drive.still + deltaSeconds : 0.0f;
    }
    m_drive.parts = vehicle::PartMatrices(*m_drive.car.shape, m_drive.car.Pose(), 0.0f);
}

void Application::KeepOutOfCar() {
    if (!m_drive.present || m_drive.active || m_board.phase != BoardMode::Phase::None) return;
    const vehicle::CarShape& shape = *m_drive.car.shape;
    const XMFLOAT3 at = WalkerInCar();
    if (at.y > shape.height || at.y < -shape.height) return;  // 跳び越えている間と、離れた高さ
    const XMFLOAT2 out = vehicle::PushFromCar(shape, {at.x, at.z}, kBodyRadius);
    if (out.x == at.x && out.y == at.z) return;
    const XMFLOAT3 world = Point(m_drive.car.Pose().body, out.x, at.y, out.y);
    const float half = m_renderer.PlaneSize() * 0.5f - 1.0f;
    m_walk.controller.Shift(std::clamp(world.x, -half, half), std::clamp(world.z, -half, half),
                            WalkerGround());
}

// 歩いている人形のそばへ車を出す（1 台だけなので、ほかの場所にあれば移す）。フレームの外で呼ぶ。
void Application::CallCar() {
    if (m_drive.active || m_board.phase != BoardMode::Phase::None) return;
    if (!CreateCarMeshes()) {
        NotifyBoard(ui::Tr("車の形を用意できませんでした", "Failed to prepare the vehicle model"));
        return;
    }
    const vehicle::TerrainContact contact = DriveContact();
    const vehicle::Surroundings around = contact.Around();
    const character::WalkController& walker = m_walk.controller;
    const float half = m_renderer.PlaneSize() * 0.5f - 3.0f;
    const float yaw = m_renderer.GetCamera().State().yaw + 0.5f * kTwoPi;  // カメラの向いている方
    const vehicle::Vehicle before = m_drive.car;
    vehicle::Vehicle best;
    float bestScore = 0.0f;
    // 正面から左右へ順に試し、ドアを使える、平らな所へ置く。同じくらいなら正面に近いほうを選び、水平に近ければ、そこで決める。
    for (int i = 0; i < kCallTries && bestScore < 0.985f; ++i) {
        const float angle = yaw + static_cast<float>((i + 1) / 2) * (i % 2 == 0 ? 1.0f : -1.0f) * kTwoPi / static_cast<float>(kCallTries);
        const float x = walker.X() + std::sin(angle) * kCallDistance, z = walker.Z() + std::cos(angle) * kCallDistance;
        if (std::abs(x) > half || std::abs(z) > half) continue;
        const float ground = StandingHeight(x, z, walker.Y());
        if (std::abs(ground - walker.Y()) > kCallDistance) continue;  // 崖の上や下には出さない
        // 壁の向こう（建物の中など）には出さない。胸の高さで見通す。
        const XMVECTOR chest = XMVectorSet(walker.X(), walker.Y() + 1.2f, walker.Z(), 1.0f);
        const XMVECTOR toCar = XMVectorSubtract(XMVectorSet(x, ground + 1.2f, z, 1.0f), chest);
        const float gap = XMVectorGetX(XMVector3Length(toCar));
        XMFLOAT3 eye, sight;
        XMStoreFloat3(&eye, chest);
        XMStoreFloat3(&sight, XMVector3Normalize(toCar));
        if (m_obstacles.world.Ray(eye, sight, gap) < gap) continue;
        m_drive.car = {};
        m_drive.car.tuning = before.tuning;
        // 運転席のドア（車の右）を、人形の側へ向けて置く。
        m_drive.car.Place(x, ground, z, angle - 0.25f * kTwoPi, around);
        m_drive.car.Settle(around);
        const float upright = m_drive.car.Upright(), score = upright - 0.02f * static_cast<float>((i + 1) / 2);
        if (upright <= kBoardUpright || score <= bestScore || !CarFits() || !ChooseBoardDoor()) continue;
        best = m_drive.car;
        bestScore = score;
    }
    if (bestScore <= 0.0f) {
        m_drive.car = before;
        NotifyBoard(ui::Tr("ここには車を置けません（急な斜面か、凹凸が大きいか、物がある）", "No room for the vehicle here (too steep, too rough, or blocked)"));
        return;
    }
    m_drive.car = best;
    if (!m_drive.present) m_drive.lamps.reset();
    m_drive.present = true;
    m_drive.groundChanged = false;
    m_drive.still = 0.0f;
}

void Application::BeginEnter() {
    if (m_drive.car.Upright() < kBoardUpright) {
        // 転んだ車は、乗る前に起こす。
        const vehicle::TerrainContact contact = DriveContact();
        const vehicle::Surroundings around = contact.Around();
        m_drive.car.Recover(around);
        m_drive.car.Settle(around);
        m_drive.still = 0.0f;
        return;
    }
    if (!ChooseBoardDoor()) {
        NotifyBoard(ui::Tr("ドアの横に立てないので乗れません", "No room to stand beside the doors"));
        return;
    }
    const XMFLOAT3 at = WalkerInCar();
    m_board.phase = BoardMode::Phase::Approach;
    m_board.entering = true;
    m_board.route = vehicle::RouteAround(*m_drive.car.shape, {at.x, at.z}, vehicle::StandPoint(*m_drive.car.shape, m_board.left));
    m_board.step = 0;
    m_board.stuck = 0.0f;
    m_board.closest = 1.0e9f;
}

void Application::ApproachCar(float deltaSeconds, character::WalkInput& input) {
    // 自分で動かしたら、やめる。
    if (input.moveX != 0.0f || input.moveZ != 0.0f || m_walk.jumpQueued > 0.0f || !m_drive.present) {
        m_board.phase = BoardMode::Phase::None;
        return;
    }
    character::WalkController& walker = m_walk.controller;
    const vehicle::CarShape& shape = *m_drive.car.shape;
    const XMFLOAT4X4 body = m_drive.car.Pose().body;
    if (m_board.phase == BoardMode::Phase::Approach) {
        const XMFLOAT2 next = m_board.route[m_board.step];
        const XMFLOAT3 to = Point(body, next.x, 0.0f, next.y);
        const float dx = to.x - walker.X(), dz = to.z - walker.Z(), distance = std::hypot(dx, dz);
        const bool last = m_board.step + 1 == m_board.route.size();
        if (distance < (last ? kArrive : kPassing)) {
            m_board.stuck = 0.0f;
            m_board.closest = 1.0e9f;
            if (last) {
                m_board.phase = BoardMode::Phase::Turn;
            } else {
                ++m_board.step;
            }
            return;
        }
        // 近づいていなければ、急な斜面などで進めない。
        if (distance < m_board.closest - 0.02f) {
            m_board.closest = distance;
            m_board.stuck = 0.0f;
        } else if ((m_board.stuck += deltaSeconds) > kStuckTime) {
            m_board.phase = BoardMode::Phase::None;
            NotifyBoard(ui::Tr("ドアの横まで歩けませんでした", "Could not walk to the door"));
            return;
        }
        const float pace = last ? std::clamp(distance * 2.5f, 0.25f, 1.0f) : 1.0f;
        input.moveX = dx / distance * pace;
        input.moveZ = dz / distance * pace;
        input.gait = character::Gait::Walk;
        input.walkSpeed = std::max(input.walkSpeed, kApproachSpeed);
        return;
    }
    // ドアへ向き直りながら、立つ所へ寄せる。
    const XMFLOAT2 stand = vehicle::StandPoint(shape, m_board.left);
    const XMFLOAT3 at = Point(body, stand.x, m_board.ground.height, stand.y);
    const float turn = std::remainder(m_drive.car.Heading() + vehicle::StandHeading(m_board.left) - walker.Heading(), kTwoPi);
    const float limit = kTurnRate * deltaSeconds, pull = 1.0f - std::exp(-8.0f * deltaSeconds);
    walker.Place(std::lerp(walker.X(), at.x, pull), std::lerp(walker.Z(), at.z, pull), walker.Heading() + std::clamp(turn, -limit, limit),
                 WalkerGround());
    if (std::abs(turn) > limit) return;
    // ここからは UpdateBoarding。いまの姿勢から、なめらかにつなぐ。
    m_board.phase = BoardMode::Phase::Move;
    m_board.time = 0.0f;
    m_board.start = vehicle::Transformed(m_walk.pose, WalkerRoot(walker) * Inverse(body));
    m_board.from = m_renderer.GetCamera().State();
    m_board.fromBoom = m_walk.boomCurrent;
    m_drive.savedFovY = m_board.from.fovY;
}

bool Application::BeginExit() {
    m_drive.exitQueued = false;
    if (!ChooseBoardDoor()) {
        NotifyBoard(ui::Tr("ドアの横に立てないので、ここでは降りられません", "No room to stand beside the doors here"));
        return false;
    }
    m_board.phase = BoardMode::Phase::Move;
    m_board.entering = false;
    m_board.time = 0.0f;
    m_board.from = m_renderer.GetCamera().State();
    m_board.fromBoom = m_drive.boomCurrent;
    if (m_drive.driverView) {
        // 運転席の視点からは、車の後ろへ切り替える。
        m_drive.driverView = false;
        m_board.from = ChaseCamera();
        m_board.fromBoom = m_board.from.distance;
        m_renderer.GetCamera().SetState(m_board.from);
    }
    return true;
}

void Application::UpdateBoarding(const DriveModeInput& in, const ImVec2& viewportMin, const ImVec2& viewportMax) {
    const vehicle::CarShape& shape = *m_drive.car.shape;
    if (std::exchange(m_drive.groundChanged, false)) {
        // 途中で地形が変わった。車を置き直し、立つ所を取り直す。
        const vehicle::TerrainContact contact = DriveContact();
        const XMFLOAT3 before = m_drive.car.Position();
        const BoardMode board = m_board;
        ReseatCar(contact.Around());
        if (!ChooseBoardDoor(board.left) || m_board.left != board.left) {
            m_board.left = board.left;
            m_board.ground = board.ground;
        }
        const XMFLOAT3 after = m_drive.car.Position();
        m_board.from.target.x += after.x - before.x;
        m_board.from.target.y += after.y - before.y;
        m_board.from.target.z += after.z - before.z;
    }
    const float total = vehicle::BoardingSeconds(m_board.left);
    if (m_walk.autoFrames == 0) ++m_walk.framesActive;
    if (!m_walk.frozen) m_board.time = std::min(m_board.time + std::clamp(ImGui::GetIO().DeltaTime, 0.0f, 0.1f), total);
    // 降りるときは、逆にたどる。
    const vehicle::BoardingFrame frame = vehicle::Board(shape, m_board.entering ? m_board.time : total - m_board.time, m_board.left, m_board.ground);
    const vehicle::VehiclePose car = m_drive.car.Pose();
    character::Pose pose = frame.pose;
    if (m_board.entering && m_board.time < kPoseBlend && !m_walk.frozen) pose = vehicle::Blend(m_board.start, pose, Smooth(m_board.time / kPoseBlend));
    // 走っていたときのハンドルの向きは、降りる間に戻す。
    m_drive.parts = vehicle::PartMatrices(shape, car, 0.0f, m_board.left ? 0.0f : frame.door, m_board.left ? frame.door : 0.0f);
    m_walk.parts = character::PartTransforms(pose, XMLoadFloat4x4(&car.body));

    // --- カメラ。歩くときと運転するときの、軸と腕の長さの間をつなぐ。向きは、見回したまま ---
    renderer::CameraState state = m_renderer.GetCamera().State();
    if (m_walk.frozen) state = m_board.from;
    state.yaw = std::remainder(state.yaw - in.lookX + in.pad.yaw * in.seconds, kTwoPi);
    state.pitch = std::clamp(state.pitch + in.lookY + in.pad.pitch * in.seconds, kMinPitch, kMaxPitch);
    const XMFLOAT2 stand = vehicle::StandPoint(shape, m_board.left);
    const XMFLOAT3 onFoot = Point(car.body, stand.x, m_board.ground.height, stand.y);
    const XMFLOAT3 goal = m_board.entering ? ChasePivot() : XMFLOAT3{onFoot.x, onFoot.y + kWalkPivotHeight, onFoot.z};
    const float u = Smooth(m_board.time / total);
    XMStoreFloat3(&state.target, XMVectorLerp(XMLoadFloat3(&m_board.from.target), XMLoadFloat3(&goal), u));
    state.fovY = std::lerp(m_board.from.fovY, m_board.entering ? ChaseFovY() : m_drive.savedFovY, u);
    const float boom = std::lerp(m_board.fromBoom, m_board.entering ? m_drive.boom : m_walk.boom, u);
    const XMFLOAT3 toEye{std::cos(state.pitch) * std::sin(state.yaw), std::sin(state.pitch), std::cos(state.pitch) * std::cos(state.yaw)};
    state.distance = CameraReach(state.target, toEye, boom, kProbeStep, kCameraClearance, kMinBoom);
    state.autoClip = true;
    m_renderer.GetCamera().SetState(state);
    DrawWalkNote(m_board.entering ? ui::Tr("車に乗っています / Esc: 終了", "Getting in / Esc: exit") : ui::Tr("車から降りています / Esc: 終了", "Getting out / Esc: exit"),
                 viewportMin, viewportMax);
    if (m_board.time < total) return;

    // --- 終わり。もう一方のモードへ引き継ぐ ---
    m_board.phase = BoardMode::Phase::None;
    if (m_board.entering) {
        StartDriving(state);
        return;
    }
    m_drive.active = false;
    m_drive.still = 0.0f;
    const character::GroundHeight ground = WalkerGround();
    character::WalkController& walker = m_walk.controller;
    walker.Place(onFoot.x, onFoot.z, m_drive.car.Heading() + vehicle::StandHeading(m_board.left),
                 [&](float x, float z) { return StandingHeight(x, z, onFoot.y); });
    m_walk.locomotion.Reset({walker.X(), walker.Z(), walker.Heading()}, ground);
    m_walk.boomCurrent = state.distance;
    m_walk.pivotY = walker.Y();
    m_walk.jumpQueued = 0.0f;
    // 立った姿勢から、歩行の姿勢へなじませる。
    m_walk.blendFrom = vehicle::Transformed(pose, XMLoadFloat4x4(&car.body) * XMMatrixInverse(nullptr, WalkerRoot(walker)));
    m_walk.blendLeft = kPoseBlend;
}

character::Pose Application::BlendWalkPose(const character::Pose& pose, float deltaSeconds) {
    if (m_walk.blendLeft <= 0.0f) return pose;
    m_walk.blendLeft = std::max(m_walk.blendLeft - deltaSeconds, 0.0f);
    return vehicle::Blend(m_walk.blendFrom, pose, Smooth(1.0f - m_walk.blendLeft / kPoseBlend));
}

}  // namespace tg
