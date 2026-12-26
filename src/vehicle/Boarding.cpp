#include "vehicle/Boarding.h"

#include <algorithm>
#include <cmath>
#include <utility>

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
constexpr float kStandHip = character::kAnkleHeight + character::kShinLength + character::kThighLength;

constexpr float kPedalPitch = -22.0f * kDegree;  // ペダルに載せた足の傾き

// 乗る動きの時刻（秒）。
constexpr float kReach = 0.40f;                       // 取っ手に手が届く
constexpr float kOpened = 1.15f;                      // ドアが開ききる
constexpr float kLetGo = 0.80f;                       // 取っ手を放す
constexpr float kPull = 2.45f, kShut = 3.00f;         // 内側から引き、閉まる
constexpr float kSeated = 3.35f;                      // ハンドルを握る
constexpr float kSlide = 1.10f;                       // 助手席から運転席へ移る

// 乗り降りできる、立つ所の地面の高さの範囲と、両足の高さの差の限り（m。車の座標）。車の傾きの限り（車体の上向き）。
constexpr float kLowestStand = -0.30f, kHighestStand = 0.35f, kFootStep = 0.22f, kMinUpright = 0.8f;
// 開いたドアの下の、地面の高さの限り（m。車の座標）。
constexpr float kDoorGround = 0.36f;
// 地形の端から離す幅（m）。
constexpr float kEdge = 1.0f;

struct Foot {
    XMFLOAT3 ankle{};
    float yaw = 0.0f, pitch = 0.0f;  // 爪先の向きと、踵の上がり（正で踵が上）
};
// 姿勢を決める量。番号は 0 が左、1 が右。
struct Figure {
    XMFLOAT3 pelvis{};
    float yaw = 0.0f;
    XMFLOAT3 up{0.0f, 1.0f, 0.0f};     // 骨盤の上向き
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
float Smooth(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}
float Ramp(float t, float a, float b) { return Smooth((t - a) / (b - a)); }
XMFLOAT3 Lerp(const XMFLOAT3& a, const XMFLOAT3& b, float t) { return Store(XMVectorLerp(Load(a), Load(b), t)); }
Foot Lerp(const Foot& a, const Foot& b, float t) {
    return {Lerp(a.ankle, b.ankle, t), std::lerp(a.yaw, b.yaw, t), std::lerp(a.pitch, b.pitch, t)};
}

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
    const XMVECTOR waist = XMVectorAdd(pelvis, XMVectorScale(XMVector3Normalize(XMVectorAdd(Load(f.up), XMVectorScale(spine, 2.0f))), kWaistUp));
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

// 左右を裏返す。
Pose Mirrored(const Pose& pose) {
    Pose out = pose;
    const auto flip = [](const XMFLOAT3& v) { return XMFLOAT3{-v.x, v.y, v.z}; };
    constexpr size_t firstJoint = static_cast<size_t>(Joint::ShoulderL), firstPart = static_cast<size_t>(Part::UpperArmL);
    constexpr size_t sideParts = static_cast<size_t>(Part::UpperArmR) - firstPart;
    for (size_t i = 0; i < character::kJointCount; ++i) {
        const size_t from = i < firstJoint ? i : i < firstJoint + character::kSideJointCount ? i + character::kSideJointCount : i - character::kSideJointCount;
        out.joints[i] = flip(pose.joints[from]);
    }
    for (size_t i = 0; i < character::kPartCount; ++i) {
        const size_t from = i < firstPart ? i : i < firstPart + sideParts ? i + sideParts : i - sideParts;
        out.hints[i] = flip(pose.hints[from]);
    }
    return out;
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

float DoorAngle(const CarShape& shape, float t) {
    if (t < kPull) return shape.doorOpen * Ramp(t, kReach + 0.05f, kOpened);
    const float shut = std::clamp((t - kPull) / (kShut - kPull), 0.0f, 1.0f);
    return shape.doorOpen * (1.0f - shut * shut * (1.6f - 0.6f * shut));  // 引いてから勢いがつく
}

XMFLOAT3 OnDoor(const CarShape& shape, const XMFLOAT3& point, float angle) {
    return Store(XMVector3TransformCoord(Load(point), DoorTransform(shape, false, angle)));
}

// 乗り込む前に、右足を寄せる所（右のドア）。
XMFLOAT2 StepPoint(const CarShape& shape) { return {shape.seat.x - 0.74f, shape.seat.z + 0.06f}; }

// 右のドアから乗る動き。seat は座ったときの姿勢。
// 途中の場所は、座席から見た位置で決める。
Figure FromRight(const CarShape& shape, float t, const Figure& seat, const BoardingGround& ground) {
    const float standYaw = StandHeading(false);
    const XMFLOAT2 stand = StandPoint(shape, false);
    const float outside = 1.0f - Ramp(t, 1.30f, 1.80f);  // 外の地面に立っている割合
    // 斜面で真上へ立つための傾き。脚を上げる前に、車の傾きへ合わせ終える（残っていると、上げた脚の膝が詰まる）。
    const float upright = 1.0f - Ramp(t, 0.70f, 1.40f);
    const XMFLOAT3 tilt{ground.up.x * upright, (ground.up.y - 1.0f) * upright, ground.up.z * upright};

    // 時刻の表を、行き過ぎの少ない 3 次の線でつなぐ。
    struct Key {
        float t;
        XMFLOAT3 value;
    };
    const auto along = [t](const auto& keys) {
        const size_t count = std::size(keys);
        size_t i = 0;
        while (i + 2 < count && t > keys[i + 1].t) ++i;
        const Key &a = keys[i], &b = keys[i + 1];
        const auto slope = [&](size_t k) {
            if (k == 0 || k + 1 == count) return XMVectorZero();
            return XMVectorScale(XMVectorSubtract(Load(keys[k + 1].value), Load(keys[k - 1].value)), 0.8f / (keys[k + 1].t - keys[k - 1].t));
        };
        const float span = b.t - a.t, u = std::clamp((t - a.t) / span, 0.0f, 1.0f);
        return Store(XMVectorHermite(Load(a.value), XMVectorScale(slope(i), span), Load(b.value), XMVectorScale(slope(i + 1), span), u));
    };

    const float sx = shape.seat.x, sz = shape.seat.z;
    const float low = shape.seat.y - 0.51f;       // 腰の高さの表は、座席の高さ 0.51 m のもの
    const float stoop = 0.80f - shape.outerHandle.y;  // 低い取っ手には、腰を落として手を伸ばす

    Figure f;
    const Key pelvis[] = {{0.0f, {stand.x, kStandHip, stand.y}},  {0.42f, {stand.x + 0.02f, kStandHip - 0.05f - stoop * 0.7f, stand.y + 0.03f}}, {0.95f, {stand.x, kStandHip - 0.01f, stand.y + 0.01f}},
                          {1.30f, {sx - 0.74f, 0.84f + low * 0.15f, sz - 0.20f}}, {1.56f, {sx - 0.64f, 0.67f + low * 0.5f, sz - 0.12f}}, {1.80f, {sx - 0.44f, 0.60f + low * 0.85f, sz - 0.04f}},
                          {2.15f, {sx - 0.05f, 0.545f + low, sz + 0.01f}},       {2.45f, seat.pelvis}};
    f.pelvis = along(pelvis);
    f.pelvis.y += ground.height * outside + tilt.y * kStandHip;
    f.pelvis.x += tilt.x * kStandHip;
    f.pelvis.z += tilt.z * kStandHip;
    f.yaw = std::lerp(std::lerp(standYaw, 40.0f * kDegree, Ramp(t, 0.95f, 1.40f)), 0.0f, Ramp(t, 1.35f, 2.15f));
    // 屋根をくぐる間は、上体を車の中と前へ倒す。閉めるときは、少し外へ乗り出す。
    const Key spine[] = {{0.0f, {0, 1, 0}},           {0.42f, {0.30f + stoop * 1.5f, 1, 0.18f + stoop}},  {1.00f, {0, 1, 0.02f}},   {1.30f, XMFLOAT3(0.24f, 0.92f, 0.24f)}, {1.56f, XMFLOAT3(0.46f, 0.72f, 0.46f)},
                         {1.80f, XMFLOAT3(0.62f, 0.70f, 0.36f)}, {2.15f, XMFLOAT3(0.22f, 0.90f, 0.26f)}, {2.45f, {-0.08f, 0.95f, -0.22f}}, {2.65f, {-0.12f, 0.95f, -0.16f}},
                         {3.05f, seat.spine}};
    f.spine = along(spine);
    const auto standUp = [&](XMFLOAT3& v) { v = {v.x + tilt.x, v.y * (1.0f + tilt.y), v.z + tilt.z}; };
    standUp(f.spine);
    standUp(f.up);
    const Key head[] = {{0.0f, {0, 1, 0}}, {1.30f, {0.15f, 1, 0.20f}}, {1.56f, XMFLOAT3(0.45f, 0.75f, 0.50f)}, {1.80f, XMFLOAT3(0.50f, 0.75f, 0.50f)}, {2.25f, XMFLOAT3(0.10f, 0.90f, 0.42f)}, {2.65f, seat.head}};
    f.head = along(head);
    standUp(f.head);
    f.grip = seat.grip * Ramp(t, kShut, kSeated);

    // 足。1 歩ごとに持ち上げて運ぶ。
    const auto step = [t](const Foot& from, const Foot& to, float start, float end, float lift) {
        const float u = std::clamp((t - start) / (end - start), 0.0f, 1.0f);
        Foot out = Lerp(from, to, Smooth(u));
        out.ankle.y += lift * std::sin(kPi * u);
        return out;
    };
    const float standLeftX = std::cos(standYaw) * kHipOut, standLeftZ = -std::sin(standYaw) * kHipOut;
    const float ankle = character::kAnkleHeight;
    const Foot leftOut{{stand.x + standLeftX, ground.feet[0] + ankle, stand.y + standLeftZ}, standYaw, 0.0f};
    const Foot rightOut{{stand.x - standLeftX, ground.feet[1] + ankle, stand.y - standLeftZ}, standYaw, 0.0f};
    const XMFLOAT2 beside = StepPoint(shape);
    const Foot rightNear{{beside.x, ground.step + ankle, beside.y}, 25.0f * kDegree, 0.0f};
    // 床の高い車では、足をそのぶん高く運び、早めに上げ始める。
    const float raise = std::max(shape.pedalY - 0.345f, 0.0f);
    const Foot leftOver{{sx - 0.56f, 0.44f + raise, sz + 0.12f}, 20.0f * kDegree, 0.2f};
    const Foot leftIn{{sx - 0.04f, shape.pedalY, sz + 0.40f}, 5.0f * kDegree, 0.0f};
    if (t < 1.60f) {
        f.feet[0] = step(leftOut, leftOver, 1.25f, 1.60f, 0.06f);
    } else if (t < 1.90f) {
        f.feet[0] = step(leftOver, leftIn, 1.60f, 1.90f, 0.03f);
    } else {
        f.feet[0] = step(leftIn, seat.feet[0], 1.95f, 2.25f, 0.03f);
    }
    const Foot rightOver{{sx - 0.48f, 0.47f + raise, sz + 0.36f}, 10.0f * kDegree, 0.1f};
    if (t < 1.80f) {
        f.feet[1] = step(rightOut, rightNear, 0.95f, 1.28f, 0.07f);
    } else if (t < 2.25f) {
        f.feet[1] = step(rightNear, rightOver, 2.00f - 0.5f * raise, 2.25f, 0.04f);
    } else {
        f.feet[1] = step(rightOver, seat.feet[1], 2.25f, 2.50f, 0.03f);
    }

    // 外に立っている間は、低いほうの足にも脚が届くまで、腰を下げる（斜面）。
    float reachable = f.pelvis.y;
    for (int side = 0; side < 2; ++side) {
        const float sign = (side == 0) ? kHipOut : -kHipOut;
        const float dx = f.feet[side].ankle.x - (f.pelvis.x + sign * std::cos(f.yaw)), dz = f.feet[side].ankle.z - (f.pelvis.z - sign * std::sin(f.yaw));
        const float leg = character::kThighLength + character::kShinLength;
        reachable = std::min(reachable, f.feet[side].ankle.y + std::sqrt(std::max(leg * leg - dx * dx - dz * dz, 0.0f)));
    }
    f.pelvis.y = std::lerp(f.pelvis.y, reachable, outside);

    // 手。立っているときは体の横に下げる。
    const float door = DoorAngle(shape, t);
    const auto hanging = [&](float sign) {
        const float c = std::cos(f.yaw), s = std::sin(f.yaw);
        return XMFLOAT3{f.pelvis.x + sign * 0.235f * c + 0.03f * s - 0.145f * tilt.x, f.pelvis.y - 0.145f, f.pelvis.z - sign * 0.235f * s + 0.03f * c - 0.145f * tilt.z};
    };
    const XMFLOAT3 outer = OnDoor(shape, shape.outerHandle, door);   // 外の取っ手
    const XMFLOAT3 inner = OnDoor(shape, shape.innerHandle, door);    // 内の取っ手
    f.hands[1] = Lerp(hanging(-1.0f), outer, Ramp(t, 0.05f, kReach) * (1.0f - Ramp(t, kLetGo, kLetGo + 0.35f)));
    f.hands[1] = Lerp(f.hands[1], inner, Ramp(t, 1.75f, kPull - 0.05f));
    f.hands[1] = Lerp(f.hands[1], seat.hands[1], Ramp(t, kShut, kSeated));
    // 左手は、体の前へ上げてから車に入れる（後ろの柱を抜けないように）。
    const XMFLOAT3 raised{f.pelvis.x + 0.30f * std::sin(f.yaw) + 0.10f, f.pelvis.y + 0.22f, f.pelvis.z + 0.30f * std::cos(f.yaw)};
    f.hands[0] = Lerp(Lerp(hanging(1.0f), raised, Ramp(t, 1.05f, 1.45f)), seat.hands[0], Ramp(t, 1.50f, 2.05f));
    return f;
}

// 車を囲む四角（車の座標）。margin だけ広げる。
bool Crosses(const CarShape& shape, const XMFLOAT2& a, const XMFLOAT2& b, float margin) {
    const float low[] = {-shape.halfWidth - margin, shape.rearZ - margin}, high[] = {shape.halfWidth + margin, shape.frontZ + margin};
    const float from[] = {a.x, a.y}, delta[] = {b.x - a.x, b.y - a.y};
    float enter = 0.0f, leave = 1.0f;
    for (int i = 0; i < 2; ++i) {
        if (std::abs(delta[i]) < 1.0e-6f) {
            if (from[i] <= low[i] || from[i] >= high[i]) return false;
            continue;
        }
        float t0 = (low[i] - from[i]) / delta[i], t1 = (high[i] - from[i]) / delta[i];
        if (t0 > t1) std::swap(t0, t1);
        enter = std::max(enter, t0);
        leave = std::min(leave, t1);
    }
    return leave - enter > 1.0e-4f;
}

}  // namespace

XMFLOAT2 StandPoint(const CarShape& shape, bool left) { return {(left ? 0.84f : -0.84f) - (left ? shape.seat.x : -shape.seat.x), shape.seat.z - 0.36f}; }

float StandHeading(bool left) { return (left ? -75.0f : 75.0f) * kDegree; }

XMMATRIX DoorTransform(const CarShape& shape, bool left, float angle) {
    const float x = left ? shape.hingeX : -shape.hingeX;
    return XMMatrixMultiply(XMMatrixMultiply(XMMatrixTranslation(-x, 0, -shape.hingeZ), XMMatrixRotationY(left ? -angle : angle)),
                            XMMatrixTranslation(x, 0, shape.hingeZ));
}

XMMATRIX SteeringTransform(const CarShape& shape, float wheelAngle) {
    // ハンドルの +Z が運転者（後ろ）を向くように返し、上を前へ倒す。
    const XMMATRIX turned = XMMatrixMultiply(XMMatrixRotationZ(-wheelAngle), XMMatrixRotationY(kPi));
    return XMMatrixMultiply(turned, XMMatrixMultiply(XMMatrixRotationX(shape.steeringTilt), XMMatrixTranslation(shape.steeringWheel.x, shape.steeringWheel.y, shape.steeringWheel.z)));
}

bool ChooseDoor(const CarShape& shape, const XMFLOAT4X4& body, const std::function<float(float x, float z)>& ground, float halfExtent, bool& left, BoardingGround& out) {
    const XMMATRIX toWorld = XMLoadFloat4x4(&body), toCar = XMMatrixInverse(nullptr, toWorld);
    XMFLOAT3 up;
    XMStoreFloat3(&up, XMVector3TransformNormal(XMVectorSet(0, 1, 0, 0), toCar));
    if (up.y < kMinUpright) return false;
    const float limit = halfExtent - kEdge;
    // 車の座標の (x, z) を通る、車の上向きの線が、地面と交わる高さ。
    const auto heightAt = [&](float x, float z, float& height) {
        height = 0.0f;
        for (int i = 0; i < 6; ++i) {
            const XMFLOAT3 at = Store(XMVector3TransformCoord(XMVectorSet(x, height, z, 1.0f), toWorld));
            if (std::abs(at.x) > limit || std::abs(at.z) > limit) return false;
            height += std::clamp((ground(at.x, at.z) - at.y) * up.y, -1.0f, 1.0f);
        }
        return true;
    };
    for (const bool side : {left, !left}) {
        const float sign = side ? -1.0f : 1.0f;  // 右の側の場所を、左へ裏返す
        const XMFLOAT2 stand = StandPoint(shape, false), beside = StepPoint(shape);
        const float footX = std::cos(StandHeading(false)) * kHipOut, footZ = -std::sin(StandHeading(false)) * kHipOut;
        BoardingGround found;
        found.up = up;
        if (!heightAt(sign * stand.x, stand.y, found.height) || !heightAt(sign * (stand.x + footX), stand.y + footZ, found.feet[0]) ||
            !heightAt(sign * (stand.x - footX), stand.y - footZ, found.feet[1]) || !heightAt(sign * beside.x, beside.y, found.step)) continue;
        bool open = found.height > kLowestStand && found.height < kHighestStand;
        for (const float foot : {found.feet[0], found.feet[1], found.step}) open = open && std::abs(foot - found.height) < kFootStep;
        // ドアが開いていく間に通る所。
        for (const float turn : {0.35f, 0.7f, 1.0f}) {
            for (const float part : {0.55f, 0.95f}) {
                const float angle = turn * shape.doorOpen, reach = part * shape.doorLength;
                float height = 0.0f;
                open = open && heightAt(sign * -(shape.hingeX + reach * std::sin(angle)), shape.hingeZ - reach * std::cos(angle), height) && height < kDoorGround;
            }
        }
        if (!open) continue;
        left = side;
        out = found;
        return true;
    }
    return false;
}

float BoardingSeconds(bool left) { return kSeated + (left ? kSlide : 0.0f); }

BoardingFrame Board(const CarShape& shape, float t, bool left, const BoardingGround& ground) {
    BoardingFrame frame;
    if (!left) {
        frame.pose = Solve(FromRight(shape, t, Seated(shape, shape.seat.x, 1.0f, 0.0f), ground));
        frame.door = DoorAngle(shape, t);
        return frame;
    }
    BoardingGround flipped = ground;
    flipped.up.x = -flipped.up.x;
    frame.door = DoorAngle(shape, t);
    if (t < kSeated) {
        frame.pose = Mirrored(Solve(FromRight(shape, t, Seated(shape, shape.seat.x, 0.0f, 0.0f), flipped)));
        return frame;
    }
    // 助手席から運転席へ。腰を少し浮かせ、足は体より先と後に分けて運ぶ。
    const float u = std::clamp((t - kSeated) / kSlide, 0.0f, 1.0f);
    const float shift = Smooth(u / 0.8f);
    Figure f = Seated(shape, std::lerp(-shape.seat.x, shape.seat.x, shift), Ramp(u, 0.65f, 1.0f), 0.0f);
    const float hump = std::sin(kPi * std::clamp(u / 0.8f, 0.0f, 1.0f));
    // 天井に当たらないようにかがむ。
    f.pelvis.y += 0.06f * hump * hump;
    f.spine.z += 1.05f * hump;
    f.head.z += 0.75f * hump;
    for (int side = 0; side < 2; ++side) {
        const float own = Smooth((u - (side == 1 ? 0.0f : 0.25f)) / 0.55f);
        const float sign = (side == 0) ? 1.0f : -1.0f;
        f.feet[side].ankle.x = std::lerp(-shape.seat.x, shape.seat.x, own) + sign * 0.10f;
        f.feet[side].ankle.y += 0.16f * std::sin(kPi * own);
    }
    frame.pose = Solve(f);
    return frame;
}

Pose DrivingPose(const CarShape& shape, float wheelAngle) { return Solve(Seated(shape, shape.seat.x, 1.0f, wheelAngle)); }

float DistanceToCar(const CarShape& shape, const XMFLOAT2& p) {
    return std::hypot(std::max(std::abs(p.x) - shape.halfWidth, 0.0f), std::max({shape.rearZ - p.y, p.y - shape.frontZ, 0.0f}));
}

XMFLOAT2 PushFromCar(const CarShape& shape, const XMFLOAT2& p, float radius) {
    const float x = shape.halfWidth + radius, front = shape.frontZ + radius, rear = shape.rearZ - radius;
    const float toSide = x - std::abs(p.x), toFront = front - p.y, toRear = p.y - rear;
    if (toSide <= 0.0f || toFront <= 0.0f || toRear <= 0.0f) return p;
    if (toSide <= std::min(toFront, toRear)) return {p.x < 0.0f ? -x : x, p.y};
    return {p.x, toFront < toRear ? front : rear};
}

std::vector<XMFLOAT2> RouteAround(const CarShape& shape, const XMFLOAT2& from, const XMFLOAT2& to) {
    // 体が触れない余り。角では、もう少し離れて回る。
    constexpr float kClear = 0.32f, kCorner = 0.48f;
    if (!Crosses(shape, from, to, kClear)) return {to};
    const float x = shape.halfWidth + kCorner, front = shape.frontZ + kCorner, rear = shape.rearZ - kCorner;
    const XMFLOAT2 corners[] = {{x, front}, {-x, front}, {-x, rear}, {x, rear}};
    // 触れるほど近くに立っていたら、はじめの 1 区間だけは余りを見ない。
    const float start = std::min(kClear, DistanceToCar(shape, from) - 0.01f);
    std::vector<XMFLOAT2> best;
    float shortest = 1.0e9f;
    for (int first = 0; first < 4; ++first) {
        if (Crosses(shape, from, corners[first], start)) continue;
        for (const int turn : {1, 3}) {
            std::vector<XMFLOAT2> route;
            XMFLOAT2 at = from;
            float length = 0.0f;
            const auto go = [&](const XMFLOAT2& next) {
                length += std::hypot(next.x - at.x, next.y - at.y);
                route.push_back(next);
                at = next;
            };
            for (int k = 0, corner = first; k < 4; ++k, corner = (corner + turn) % 4) {
                go(corners[corner]);
                if (Crosses(shape, at, to, kClear)) continue;
                go(to);
                if (length < shortest) {
                    shortest = length;
                    best = std::move(route);
                }
                break;
            }
        }
    }
    if (best.empty()) best = {to};
    return best;
}

Pose Transformed(const Pose& pose, FXMMATRIX matrix) {
    Pose out;
    for (size_t i = 0; i < character::kJointCount; ++i) XMStoreFloat3(&out.joints[i], XMVector3TransformCoord(Load(pose.joints[i]), matrix));
    for (size_t i = 0; i < character::kPartCount; ++i) XMStoreFloat3(&out.hints[i], XMVector3TransformNormal(Load(pose.hints[i]), matrix));
    return out;
}

Pose Blend(const Pose& a, const Pose& b, float t) {
    Pose out;
    for (size_t i = 0; i < character::kJointCount; ++i) out.joints[i] = Lerp(a.joints[i], b.joints[i], t);
    for (size_t i = 0; i < character::kPartCount; ++i) out.hints[i] = Lerp(a.hints[i], b.hints[i], t);
    return out;
}

}  // namespace tg::vehicle
