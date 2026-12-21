#include "character/WalkController.h"

#include <algorithm>
#include <cmath>

namespace tg::character {
namespace {

constexpr float kPi = 3.14159265358979f;
// 速度が目標へ寄る速さ（1 / 秒）。歩き出しと止まるときの間。
constexpr float kVelocityResponse = 8.0f;
// 体が進む向きへ回る速さ（ラジアン / 秒）。
constexpr float kTurnRate = 10.0f;
// これより遅ければ向きを変えない（止まる寸前に向きが暴れないように）。
constexpr float kTurnMinSpeed = 0.2f;
// 1 回に進める時間の上限（秒）。評価などでフレームが止まった後に跳ばない。
constexpr float kMaxStep = 0.1f;
// 進む向きの勾配を測る幅（m。前後にこの半分ずつ）。足元の細かい凹凸で速さが暴れないよう、1 歩より広く取る。
constexpr float kGradeSpan = 1.0f;

float TargetSpeed(Gait gait) {
    switch (gait) {
        case Gait::Run: return kRunSpeed;
        case Gait::FastTravel: return kFastTravelSpeed;
        default: return kWalkSpeed;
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
    SnapToGround(ground);
}

void WalkController::SnapToGround(const GroundHeight& ground) {
    if (ground) m_y = ground(m_x, m_z);
}

float WalkController::Speed() const {
    return std::hypot(m_velocityX, m_velocityZ);
}

void WalkController::Update(float deltaSeconds, const WalkInput& input, const GroundHeight& ground, float halfExtent) {
    const float dt = std::clamp(deltaSeconds, 0.0f, kMaxStep);
    if (dt <= 0.0f) return;

    float targetX = 0.0f, targetZ = 0.0f;
    const float length = std::hypot(input.moveX, input.moveZ);
    m_grade = 0.0f;
    if (length > 1.0e-4f) {
        const float directionX = input.moveX / length, directionZ = input.moveZ / length;
        float speed = TargetSpeed(input.gait);
        if (ground) {
            const float half = kGradeSpan * 0.5f;
            m_grade = (ground(m_x + directionX * half, m_z + directionZ * half) -
                       ground(m_x - directionX * half, m_z - directionZ * half)) / kGradeSpan;
            // 高速移動は確かめて回るためのものなので、傾斜で遅くせず、どこへでも行ける。
            if (input.gait != Gait::FastTravel) speed *= SlopeSpeedFactor(m_grade);
        }
        targetX = directionX * speed;
        targetZ = directionZ * speed;
    }
    // 目標の速度へ指数的に寄せる（フレームレートに依らない）。
    const float blend = 1.0f - std::exp(-kVelocityResponse * dt);
    m_velocityX += (targetX - m_velocityX) * blend;
    m_velocityZ += (targetZ - m_velocityZ) * blend;

    m_x = std::clamp(m_x + m_velocityX * dt, -halfExtent, halfExtent);
    m_z = std::clamp(m_z + m_velocityZ * dt, -halfExtent, halfExtent);
    SnapToGround(ground);

    // 進む向きへ体を回す。近い側へ回る。
    if (Speed() > kTurnMinSpeed) {
        const float wanted = std::atan2(m_velocityX, m_velocityZ);
        const float difference = std::remainder(wanted - m_heading, 2.0f * kPi);
        const float step = kTurnRate * dt;
        m_heading = std::remainder(m_heading + std::clamp(difference, -step, step), 2.0f * kPi);
    }
}

}  // namespace tg::character
