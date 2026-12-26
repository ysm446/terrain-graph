#include "character/WalkController.h"

#include <algorithm>
#include <cmath>

namespace tg::character {
namespace {

constexpr float kPi = 3.14159265358979f;
// 入力を離したときと切り返しは、加速より早く元の速度を消す（1 / 秒）。
constexpr float kAcceleration = 14.0f, kBrake = 26.0f, kRedirect = 21.0f;
// 体が進む向きへ回る速さ（ラジアン / 秒）。
constexpr float kTurnRate = 14.0f;
// 1 回に進める時間の上限（秒）。評価などでフレームが止まった後に跳ばない。
constexpr float kMaxStep = 0.1f;
// 進む向きの勾配を測る幅（m。前後にこの半分ずつ）。足元の細かい凹凸で速さが暴れないよう、1 歩より広く取る。
constexpr float kGradeSpan = 1.0f;
// 跳んでいる間に、入力で水平の速度を変えられる速さ（1 / 秒）。入力が無ければ踏み切ったときの速度を保つ。
constexpr float kAirControl = 2.0f;
// 1 回の移動で足元がこれより下がったら（m）、縁から落ちたとみなす。急な下り坂を速く動くときは、進んだ距離のぶん広げる。
constexpr float kLedge = 0.5f, kLedgeGrade = 2.5f;

// 進む向きの傾斜（登りが正）。床や岩の縁の落差は下り坂とみなさない（縁の手前で止まってしまう）。
float GradeAhead(const GroundHeight& ground, float x, float z, float directionX, float directionZ) {
    const auto at = [&](float distance) { return ground(x + directionX * distance, z + directionZ * distance); };
    constexpr float kHalf = kGradeSpan * 0.5f;
    const float back = at(-kHalf), front = at(kHalf), drop = back - front;
    if (drop <= kLedge) return -drop / kGradeSpan;
    // 落差の大半が 1 区間に集まっていれば、縁。
    constexpr int kParts = 4;
    float steepest = 0.0f, previous = back;
    for (int i = 1; i <= kParts; ++i) {
        const float next = i == kParts ? front : at(kGradeSpan * static_cast<float>(i) / kParts - kHalf);
        steepest = std::max(steepest, previous - next);
        previous = next;
    }
    return -(steepest > drop * 0.7f ? drop - steepest : drop) / kGradeSpan;
}

float TargetSpeed(const WalkInput& input) {
    switch (input.gait) {
        case Gait::Run: return input.runSpeed;
        case Gait::FastTravel: return kFastTravelSpeed;
        default: return input.walkSpeed;
    }
}

}  // namespace

float SlopeSpeedFactor(float grade) {
    const float tobler = std::exp(-3.5f * std::abs(grade + 0.05f)) / std::exp(-3.5f * 0.05f);
    const float t = std::clamp((std::abs(grade) - kSlopeLimitStart) / (kSlopeLimitEnd - kSlopeLimitStart), 0.0f, 1.0f);
    return tobler * (1.0f - t * t * (3.0f - 2.0f * t));
}

void WalkController::Place(float x, float z, float heading, const GroundHeight& ground) {
    m_x = x;
    m_z = z;
    m_heading = heading;
    m_velocityX = 0.0f;
    m_velocityZ = 0.0f;
    m_grade = 0.0f;
    m_airborne = false;
    m_velocityY = m_height = 0.0f;
    SnapToGround(ground);
}

void WalkController::Shift(float x, float z, const GroundHeight& ground) {
    m_x = x;
    m_z = z;
    SnapToGround(ground);
}

void WalkController::Block(float normalX, float normalZ) {
    const float into = std::min(m_velocityX * normalX + m_velocityZ * normalZ, 0.0f);
    m_velocityX -= normalX * into;
    m_velocityZ -= normalZ * into;
}

void WalkController::SnapToGround(const GroundHeight& ground) {
    const float groundY = ground ? ground(m_x, m_z) : m_y;
    if (m_airborne && m_y > groundY) {
        // 跳んでいる間は吸着しない（地面が変わっても、潜らないことだけ確かめる）。
        m_height = m_y - groundY;
        return;
    }
    m_y = groundY;
    m_airborne = false;
    m_velocityY = m_height = 0.0f;
}

float WalkController::Speed() const {
    return std::hypot(m_velocityX, m_velocityZ);
}

void WalkController::Update(float deltaSeconds, const WalkInput& input, const GroundHeight& ground, float halfExtent) {
    const float dt = std::clamp(deltaSeconds, 0.0f, kMaxStep);
    if (dt <= 0.0f) return;

    // 踏み切り。高さ h まで上がる初速は √(2gh)。
    if (input.jump && !m_airborne && input.jumpHeight > 0.0f) {
        m_velocityY = std::sqrt(2.0f * kGravity * std::clamp(input.jumpHeight, kMinJumpHeight, kMaxJumpHeight));
        m_airborne = true;
    }

    float targetX = 0.0f, targetZ = 0.0f;
    const float length = std::hypot(input.moveX, input.moveZ);
    m_grade = 0.0f;
    if (length > 1.0e-4f) {
        const float directionX = input.moveX / length, directionZ = input.moveZ / length;
        float speed = TargetSpeed(input) * std::min(length, 1.0f);
        // 跳んでいる間は地面を踏んでいないので、傾斜は効かない。
        if (ground && !m_airborne) {
            m_grade = GradeAhead(ground, m_x, m_z, directionX, directionZ);
            // 高速移動は確かめて回るためのものなので、傾斜で遅くせず、どこへでも行ける。
            if (input.gait != Gait::FastTravel) speed *= SlopeSpeedFactor(m_grade);
        }
        targetX = directionX * speed;
        targetZ = directionZ * speed;
    }
    const float targetSpeed = std::hypot(targetX, targetZ);
    const float speed = Speed();
    if (m_airborne && targetSpeed == 0.0f) {
        // 空中では止まれない。踏み切ったときの速度のまま飛ぶ。
        targetX = m_velocityX;
        targetZ = m_velocityZ;
    }
    const bool redirect = targetX * m_velocityX + targetZ * m_velocityZ < 0.8f * speed * targetSpeed;
    const float response = m_airborne ? kAirControl : targetSpeed < speed ? kBrake : redirect ? kRedirect : kAcceleration;
    // 指数応答を時間積分する。低い FPS でも停止距離が変わらない。
    const float blend = 1.0f - std::exp(-response * dt);
    const float nextX = m_x + (targetX * dt + (m_velocityX - targetX) * (blend / response));
    const float nextZ = m_z + (targetZ * dt + (m_velocityZ - targetZ) * (blend / response));
    m_velocityX += (targetX - m_velocityX) * blend;
    m_velocityZ += (targetZ - m_velocityZ) * blend;

    m_x = std::clamp(nextX, -halfExtent, halfExtent);
    m_z = std::clamp(nextZ, -halfExtent, halfExtent);
    if (nextX != m_x) m_velocityX = 0.0f;
    if (nextZ != m_z) m_velocityZ = 0.0f;
    if (targetSpeed == 0.0f && Speed() < 0.01f) m_velocityX = m_velocityZ = 0.0f;
    if (m_airborne) {
        // 放物線。地面（登りの斜面へ跳び込んだときも）に届いたら着地する。
        m_y += m_velocityY * dt - 0.5f * kGravity * dt * dt;
        m_velocityY -= kGravity * dt;
    }
    if (!m_airborne && ground && m_y - ground(m_x, m_z) > kLedge + kLedgeGrade * std::hypot(m_velocityX, m_velocityZ) * dt) {
        // 床や岩の縁から踏み出した。吸着せずに落ちる。
        m_airborne = true;
        m_velocityY = 0.0f;
    }
    SnapToGround(ground);

    // 切り返しで速度が反転するのを待たず、入力の側へ向き始める。
    if (targetSpeed > 0.0f) {
        const float wanted = std::atan2(targetX, targetZ);
        const float difference = std::remainder(wanted - m_heading, 2.0f * kPi);
        const float step = kTurnRate * dt;
        m_heading = std::remainder(m_heading + std::clamp(difference, -step, step), 2.0f * kPi);
    }
}

}  // namespace tg::character
