#include "vehicle/DrivingPose.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace tg::vehicle {
namespace {

using character::Joint;
using character::Part;
using character::Pose;

constexpr float kPi = 3.14159265358979f;
constexpr float kDegree = kPi / 180.0f;

// 人形の寸法（character::RestPose と同じ。m）。
constexpr float kWaistUp = 0.14f, kSpine = 0.40f, kNeck = 0.08f, kHead = 0.24f;
constexpr float kShoulderDown = 0.06f, kShoulderOut = 0.19f, kHipOut = 0.09f;
constexpr float kUpperArm = 0.291f, kForearm = 0.262f, kHandLength = 0.171f;
constexpr float kPalm = 0.08f;  // 手首から、握る所まで
constexpr float kHeelBack = 0.07f, kToeAhead = 0.19f, kSoleBelow = 0.045f;

constexpr float kPedalPitch = -22.0f * kDegree;  // ペダルに載せた足の傾き

struct Foot {
    XMFLOAT3 ankle{};
    float yaw = 0.0f, pitch = 0.0f;  // 爪先の向きと、踵の上がり（正で踵が上）
};
// 姿勢を決める量。番号は 0 が左、1 が右。
struct Figure {
    XMFLOAT3 pelvis{};
    float yaw = 0.0f;
    XMFLOAT3 spine{0.0f, 1.0f, 0.0f};  // 腰から首への向き
    XMFLOAT3 head{0.0f, 1.0f, 0.0f};
    Foot feet[2];
    XMFLOAT3 hands[2]{};  // 握る所
    float grip = 0.0f;    // 1 で、ハンドルの輪に指を巻く
};

XMVECTOR Load(const XMFLOAT3& v) { return XMLoadFloat3(&v); }
XMFLOAT3 Store(FXMVECTOR v) {
    XMFLOAT3 out;
    XMStoreFloat3(&out, v);
    return out;
}
float Length(FXMVECTOR v) { return XMVectorGetX(XMVector3Length(v)); }
XMFLOAT3 Lerp(const XMFLOAT3& a, const XMFLOAT3& b, float t) { return Store(XMVectorLerp(Load(a), Load(b), t)); }

// 2 本の骨の、間の関節。届かない先は、届く所まで縮めて end を書き換える。
XMVECTOR Bend(FXMVECTOR root, XMVECTOR& end, float upper, float lower, FXMVECTOR pole) {
    XMVECTOR axis = XMVectorSubtract(end, root);
    float distance = Length(axis);
    axis = distance > 1.0e-5f ? XMVectorScale(axis, 1.0f / distance) : XMVectorSet(0, -1, 0, 0);
    distance = std::clamp(distance, std::abs(upper - lower) + 0.01f, (upper + lower) * 0.9995f);
    end = XMVectorAdd(root, XMVectorScale(axis, distance));
    const float along = (upper * upper - lower * lower + distance * distance) / (2.0f * distance);
    const float aside = std::sqrt(std::max(upper * upper - along * along, 0.0f));
    XMVECTOR side = XMVectorSubtract(pole, XMVectorScale(axis, XMVectorGetX(XMVector3Dot(pole, axis))));
    side = XMVector3Normalize(side);
    return XMVectorAdd(root, XMVectorAdd(XMVectorScale(axis, along), XMVectorScale(side, aside)));
}

Pose Solve(const Figure& f) {
    Pose pose = character::RestPose();
    const auto set = [&](Joint joint, FXMVECTOR v) { XMStoreFloat3(&pose.joints[static_cast<size_t>(joint)], v); };
    const auto sided = [](Joint left, int side) {
        return static_cast<Joint>(static_cast<size_t>(left) + static_cast<size_t>(side) * character::kSideJointCount);
    };
    const auto hint = [&](Part left, int side, FXMVECTOR v) {
        constexpr size_t kSideParts = static_cast<size_t>(Part::UpperArmR) - static_cast<size_t>(Part::UpperArmL);
        XMStoreFloat3(&pose.hints[static_cast<size_t>(left) + static_cast<size_t>(side) * kSideParts], v);
    };
    const XMVECTOR up = XMVectorSet(0, 1, 0, 0);
    const XMVECTOR forward = XMVectorSet(std::sin(f.yaw), 0, std::cos(f.yaw), 0);
    const XMVECTOR left = XMVector3Cross(up, forward);
    const XMVECTOR pelvis = Load(f.pelvis);
    const XMVECTOR spine = XMVector3Normalize(Load(f.spine));
    const XMVECTOR head = XMVector3Normalize(Load(f.head));
    // 腰は、骨盤の真上と上体の向きの間。
    const XMVECTOR waist = XMVectorAdd(pelvis, XMVectorScale(XMVector3Normalize(XMVectorAdd(up, XMVectorScale(spine, 2.0f))), kWaistUp));
    const XMVECTOR neck = XMVectorAdd(waist, XMVectorScale(spine, kSpine));
    const XMVECTOR headBase = XMVectorAdd(neck, XMVectorScale(XMVector3Normalize(XMVectorAdd(spine, head)), kNeck));
    set(Joint::Pelvis, pelvis);
    set(Joint::Waist, waist);
    set(Joint::NeckBase, neck);
    set(Joint::HeadBase, headBase);
    set(Joint::HeadTop, XMVectorAdd(headBase, XMVectorScale(head, kHead)));
    const XMVECTOR shoulderAxis = XMVector3Normalize(XMVectorSubtract(left, XMVectorScale(spine, XMVectorGetX(XMVector3Dot(left, spine)))));
    const XMVECTOR chest = XMVector3Cross(shoulderAxis, spine);
    for (const Part part : {Part::Pelvis, Part::Torso, Part::Neck, Part::Head}) hint(part, 0, chest);

    for (int side = 0; side < 2; ++side) {
        const float sign = (side == 0) ? 1.0f : -1.0f;
        // --- 腕 ---
        const XMVECTOR shoulder = XMVectorAdd(XMVectorSubtract(neck, XMVectorScale(spine, kShoulderDown)), XMVectorScale(shoulderAxis, sign * kShoulderOut));
        XMVECTOR palm = Load(f.hands[side]);
        const XMVECTOR elbowPole = XMVectorAdd(XMVectorScale(up, -1.0f), XMVectorAdd(XMVectorScale(left, sign * 0.45f), XMVectorScale(forward, -0.35f)));
        const XMVECTOR elbow = Bend(shoulder, palm, kUpperArm, kForearm + kPalm, elbowPole);
        const XMVECTOR along = XMVector3Normalize(XMVectorSubtract(palm, elbow));
        const XMVECTOR wrist = XMVectorAdd(elbow, XMVectorScale(along, kForearm));
        const XMVECTOR curled = XMVector3Normalize(XMVectorAdd(XMVectorScale(along, 0.6f), XMVectorAdd(XMVectorScale(left, -sign * 0.5f), XMVectorScale(up, 0.45f))));
        set(sided(Joint::ShoulderL, side), shoulder);
        set(sided(Joint::ElbowL, side), elbow);
        set(sided(Joint::WristL, side), wrist);
        set(sided(Joint::HandTipL, side), XMVectorAdd(wrist, XMVectorScale(XMVector3Normalize(XMVectorLerp(along, curled, f.grip)), kHandLength)));
        for (const Part part : {Part::UpperArmL, Part::ForearmL, Part::HandL}) hint(part, side, XMVectorAdd(forward, XMVectorScale(up, 0.3f)));
        // --- 脚 ---
        const Foot& foot = f.feet[side];
        const XMVECTOR hip = XMVectorAdd(pelvis, XMVectorScale(left, sign * kHipOut));
        XMVECTOR ankle = Load(foot.ankle);
        const XMVECTOR kneePole = XMVectorAdd(XMVectorAdd(forward, XMVectorScale(up, 0.6f)), XMVectorScale(left, sign * 0.12f));
        const XMVECTOR knee = Bend(hip, ankle, character::kThighLength, character::kShinLength, kneePole);
        set(sided(Joint::HipL, side), hip);
        set(sided(Joint::KneeL, side), knee);
        set(sided(Joint::AnkleL, side), ankle);
        const XMVECTOR toe = XMVectorSet(std::sin(foot.yaw) * std::cos(foot.pitch), -std::sin(foot.pitch), std::cos(foot.yaw) * std::cos(foot.pitch), 0);
        const XMVECTOR top = XMVectorSet(std::sin(foot.yaw) * std::sin(foot.pitch), std::cos(foot.pitch), std::cos(foot.yaw) * std::sin(foot.pitch), 0);
        const XMVECTOR sole = XMVectorSubtract(ankle, XMVectorScale(top, kSoleBelow));
        set(sided(Joint::HeelL, side), XMVectorSubtract(sole, XMVectorScale(toe, kHeelBack)));
        set(sided(Joint::ToeL, side), XMVectorAdd(sole, XMVectorScale(toe, kToeAhead)));
        hint(Part::ThighL, side, kneePole);
        hint(Part::ShinL, side, XMVectorAdd(kneePole, forward));
        hint(Part::FootL, side, top);
    }
    return pose;
}

// 握っている所（0 が左手）。回しても、手が交わらない所で輪を滑らせる。
XMFLOAT3 RimPoint(const CarShape& shape, int hand, float wheelAngle) {
    const float angle = (hand == 0 ? -0.30f : kPi + 0.30f) + std::clamp(wheelAngle, -0.9f, 0.9f);
    const float x = std::cos(angle) * shape.steeringRadius, y = std::sin(angle) * shape.steeringRadius;
    return {shape.steeringWheel.x + x, shape.steeringWheel.y + y * std::cos(shape.steeringTilt), shape.steeringWheel.z + y * std::sin(shape.steeringTilt)};
}

// 座った姿勢。x は座る所、wheel が 1 ならハンドルを握り、0 なら膝に手を置く。
Figure Seated(const CarShape& shape, float x, float wheel, float wheelAngle) {
    Figure f;
    f.pelvis = {x, shape.seat.y, shape.seat.z};
    f.spine = {0.0f, std::cos(shape.recline), -std::sin(shape.recline)};
    f.head = {0.0f, 1.0f, 0.03f};
    for (int side = 0; side < 2; ++side) {
        const float sign = (side == 0) ? 1.0f : -1.0f;
        f.feet[side] = {{x + sign * 0.10f, shape.pedalY, shape.pedalZ}, 0.0f, kPedalPitch};
        const XMFLOAT3 lap{x + sign * 0.13f, shape.seat.y + 0.19f, shape.seat.z + 0.24f};
        f.hands[side] = Lerp(lap, RimPoint(shape, side, wheelAngle), wheel);
    }
    f.grip = wheel;
    return f;
}

}  // namespace

XMMATRIX SteeringTransform(const CarShape& shape, float wheelAngle) {
    // ハンドルの +Z が運転者（後ろ）を向くように返し、上を前へ倒す。
    const XMMATRIX turned = XMMatrixMultiply(XMMatrixRotationZ(-wheelAngle), XMMatrixRotationY(kPi));
    return XMMatrixMultiply(turned, XMMatrixMultiply(XMMatrixRotationX(shape.steeringTilt), XMMatrixTranslation(shape.steeringWheel.x, shape.steeringWheel.y, shape.steeringWheel.z)));
}

Pose DrivingPose(const CarShape& shape, float wheelAngle) { return Solve(Seated(shape, shape.seat.x, 1.0f, wheelAngle)); }

}  // namespace tg::vehicle
