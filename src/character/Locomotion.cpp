#include "character/Locomotion.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace tg::character {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kTwoPi = 2.0f * kPi;

// --- 人形の寸法（RestPose と同じ値。m） ---
constexpr float kHipHalfWidth = 0.09f;
constexpr float kFootLength = 0.26f;      // 踵から爪先
constexpr float kTipHeight = 0.035f;      // 爪先の関節の、足の裏からの高さ
constexpr float kAnkleAlong = 0.07f;      // 足首の、踵から爪先の向きへの位置
constexpr float kAnkleAbove = 0.045f;     // 足首の、踵から爪先の線からの高さ
constexpr float kRestTipAhead = kFootLength - kAnkleAlong;  // 直立のとき、爪先が股関節より前に出る量
constexpr float kRestHipHeight = kAnkleHeight + kShinLength + kThighLength;
// 脚を伸ばしきる手前で止める（伸びきると膝の向きが決まらず、弾けて見える）。
constexpr float kLegReach = (kThighLength + kShinLength) * 0.995f;
constexpr float kLegMinReach = 0.25f;

// --- 歩容 ---
// これより遅ければ「止まっている」（足を揃えに行く）。
constexpr float kMovingSpeed = 0.01f;
// 歩幅と歩調を速さに正直に合わせる上限（m/s）。
constexpr float kMaxGaitSpeed = 6.0f;
// これより速い移動（高速移動）は、短距離走の歩容（kSprintGaitSpeed の速さ、1 周 kSprintCycle 秒）へ寄せ、
// 足りない分は接地した足を一定の速さで滑らせる。kSprintFullSpeed で寄せきる。
constexpr float kSprintFullSpeed = 18.0f, kSprintGaitSpeed = 9.0f, kSprintCycle = 0.40f;
// 歩きから走りへ移る速さの範囲（m/s）。
constexpr float kRunStartSpeed = 2.2f, kRunFullSpeed = 3.6f;
// 1 周（左右 1 歩ずつ）の長さ（m）= kStrideBase + kStridePerSpeed × 速さ。歩き 1.4 m/s で 1.4 m（1 周 1 秒）、
// 走り 5 m/s で 3.5 m（1 周 0.7 秒）。傾斜では 1 / (1 + kStrideSlope × |勾配|) に縮める。
constexpr float kStrideBase = 0.6f, kStridePerSpeed = 0.58f, kStrideSlope = 1.2f;
// 1 周の時間の範囲（秒）。
constexpr float kMinCycle = 0.5f, kMaxCycle = 1.4f;
// 1 周のうち片足が接地している割合。歩きは両足が着く時間があり、走りは両足が離れる時間がある。
constexpr float kWalkDuty = 0.59f, kRunDuty = 0.26f;
// 接地の間に体が進む距離の上限（m）。脚の長さで決まる。
constexpr float kWalkStanceTravel = 0.85f, kRunStanceTravel = 0.80f;
// 接地の範囲の中心が、股関節の真下より前に出る量（爪先で測る。m）。止まると直立の位置になる。
constexpr float kWalkStanceCenter = 0.080f, kRunStanceCenter = -0.01f;
// 走りでは足を体の中心へ寄せて置く。
constexpr float kRunHipHalfWidth = 0.060f;
// 靴の最大半幅は約 55 mm。爪先と踵の両方を体の中心線から離す。
constexpr float kFootMargin = 0.058f, kMaxFootSide = 0.19f;
// 止まった後、足を揃えに行く 1 歩の周期（秒）と、揃っているとみなすずれ（m / rad）。
constexpr float kSettleCycle = 0.7f, kSettleDistance = 0.07f, kSettleYaw = 0.10f;
// 遊脚を始められる位相の上限（これより後ろは、次の周まで待つ。一瞬で運ぶ足を作らない）。
constexpr float kLatestLiftPhase = 0.85f;
// 接地した爪先が股関節から離れられる水平距離（m）。超えたら引きずる（高速移動、急な向き変え）。
constexpr float kMaxStanceReach = 0.72f;
// 遊脚の高さ（m）。登り段差があればその分も足す。
constexpr float kWalkClearance = 0.042f, kRunClearance = 0.21f, kStepClearance = 0.24f;
// 遊脚の中ほどで踵を引き上げる量（rad）。歩きは滑らかに足首を起こし、走りは踵を尻の近くまで畳む。
constexpr float kWalkTuck = 0.14f, kRunTuck = 0.9f;
// 踵からの着地（歩き）。着地のとき爪先を上げておく量（rad）と、足の裏が着くまでの速さ（1 / 秒）。
// 走りは足の裏の全体で着く。登りでは小さく、下りでは大きくなる。
constexpr float kHeelStrike = 0.24f, kStrikeResponse = 12.0f;
// 足の裏の横の傾き（斜面を横切るとき）。測る幅（m）と上限（rad）。
constexpr float kRollSpan = 0.08f, kMaxRoll = 0.5f;
// 蹴り出しの踵の上がり（rad）と、それが出始める / 出きる「爪先が股関節より後ろにある距離」（m）。
constexpr float kWalkHeelLift = 0.82f, kHeelLift = 0.95f, kHeelLiftStart = 0.04f, kHeelLiftFull = 0.35f;
// 股関節の高さ（m。体の真下の地面から）。立つ / 歩く / 走る。走りは膝を曲げて低く構える。
constexpr float kStandHipHeight = 0.935f, kWalkHipHeight = 0.926f, kRunHipHeight = 0.89f;
// 腰の上下動の下端と振れ幅（m）。下端を保ち、強さに応じて上端だけを変える。
constexpr float kWalkLow = 0.893f, kRunLow = 0.843f;
// 接地した脚が届かないとき、骨盤を下げられる量（m）。それでも届かなければ足を地面から浮かせる。
constexpr float kMaxHipDrop = 0.12f;
// 足元の地面の段差を骨盤の高さで受けられる量（m）。これより大きい段差は、体ごと動く。
constexpr float kMaxGroundStep = 0.3f;
// 骨盤の高さと踵の上がりがなめらかに追う速さ（1 / 秒）。
constexpr float kHipResponse = 25.0f, kPitchResponse = 30.0f;
// 腕の振り（rad）。歩きと走り。脚と逆の位相で振る。走りでは少し後ろ寄りに振る。
constexpr float kWalkArmSwing = 0.39f, kRunArmSwing = 0.80f;
constexpr float kWalkArmBias = -0.13f, kRunArmBias = -0.43f;
// 直立の腕（RestPose と同じ）。上腕の前への角度と、肘の曲げ（rad）。
constexpr float kRestArmAngle = -0.034f, kRestElbow = 0.15f;
// 肘の曲げ（rad）。歩きと走り。前へ振ったときに kElbowSwing だけ深く曲げる。
constexpr float kWalkElbow = 0.34f, kRunElbow = 1.32f, kElbowSwing = 0.22f;
// 上腕を外へ開く量と、走りで前腕を体の中心へ寄せる量（向きの横成分）。
constexpr float kArmOut = 0.086f, kRunForearmIn = 0.22f;
// 骨盤の左右の揺れ（m）。接地している足の側へ寄る。
constexpr float kWalkSway = 0.022f, kRunSway = 0.010f;
// 骨盤のひねり（rad。踏み出す側の股関節が前へ出る）と、肩の逆向きのひねり。
constexpr float kWalkPelvisYaw = 0.085f, kRunPelvisYaw = 0.13f;
constexpr float kWalkShoulderYaw = 0.06f, kRunShoulderYaw = 0.13f;
// 前傾（rad）。動いていれば kLeanBase、速さ 1 m/s ごとに kLeanPerSpeed、登りは斜面の角度の kLeanUphill 倍だけ前へ、
// 下りは kLeanDownhill 倍だけ後ろへ。頭は前傾の kHeadLevel 倍だけ起こす（前を見る）。
constexpr float kLeanBase = 0.02f, kLeanPerSpeed = 0.035f, kLeanUphill = 0.5f, kLeanDownhill = 0.25f;
constexpr float kMinLean = -0.15f, kMaxLean = 0.45f, kLeanResponse = 6.0f, kHeadLevel = 0.6f;

// --- 跳躍 ---
// 上昇 / 下降の度合いを測る速さ（m/s）。
constexpr float kAirRiseSpeed = 3.0f;
// 頂点の近くで足を引き上げる動きが出きる地面からの高さ（m）。
constexpr float kAirTuckHeight = 0.25f;
// 空中の足が望みの位置（体から見た位置）へ寄る速さ（1 / 秒）。
constexpr float kAirFootResponse = 16.0f;
// 空中の骨盤の高さ（原点から。m）と、頂点で縮める量。
constexpr float kAirHipHeight = 0.935f, kAirHipTuck = 0.03f;
// 着地で腰を沈める量（落ちてきた速さ 1 m/s あたりの m。停止 / 走り）、その上限、戻る速さ（停止 / 移動。1 / 秒）。
constexpr float kStandLandingCrouch = 0.044f, kRunLandingCrouch = 0.036f;
constexpr float kMaxLandingCrouch = 0.26f, kStandLandingRecovery = 8.5f, kMoveLandingRecovery = 12.0f;
// 空中の腕の横への開き（rad）。
constexpr float kAirArmSpread = 0.34f;

float Saturate(float value) { return std::clamp(value, 0.0f, 1.0f); }
float Lerp(float a, float b, float t) { return a + (b - a) * t; }
float Smoothstep(float edge0, float edge1, float value) {
    const float t = Saturate((value - edge0) / (edge1 - edge0));
    return t * t * (3.0f - 2.0f * t);
}
float Frac(float value) { return value - std::floor(value); }

struct Vec3 {
    float x, y, z;
};
Vec3 operator+(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 operator-(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 operator*(Vec3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
float Dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float Length(Vec3 a) { return std::sqrt(Dot(a, a)); }

// 足（踵・足首）を爪先・向き・踵の上がり・横の傾きから組む。up は足の裏の法線。
struct FootJoints {
    Vec3 heel, ankle, tip, up;
};
FootJoints BuildFoot(const XMFLOAT3& tip, float yaw, float pitch, float roll) {
    const float fx = std::sin(yaw), fz = std::cos(yaw);
    const float c = std::cos(pitch), s = std::sin(pitch);
    // 踵から爪先の向き（踵が上がると爪先へ下る）と、それに直交する上向き。
    const Vec3 axis{fx * c, -s, fz * c};
    // 横の傾き（正で左が高い）は、上向きを右へ倒す。
    const Vec3 left{fz, 0.0f, -fx};
    const Vec3 normal = Vec3{fx * s, c, fz * s} * std::cos(roll) - left * std::sin(roll);
    FootJoints foot;
    foot.up = normal;
    foot.tip = {tip.x, tip.y, tip.z};
    foot.heel = foot.tip - axis * kFootLength;
    foot.ankle = foot.heel + axis * kAnkleAlong + normal * kAnkleAbove;
    return foot;
}

}  // namespace

void Locomotion::Reset(const BodyState& body, const GroundHeight& ground) {
    const float fx = std::sin(body.heading), fz = std::cos(body.heading);
    const float lx = std::cos(body.heading), lz = -std::sin(body.heading);
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? 1.0f : -1.0f;
        Foot& foot = m_feet[i];
        foot = {};
        foot.tip.x = body.x + lx * side * kHipHalfWidth + fx * kRestTipAhead;
        foot.tip.z = body.z + lz * side * kHipHalfWidth + fz * kRestTipAhead;
        foot.tip.y = ground(foot.tip.x, foot.tip.z) + kTipHeight;
        foot.yaw = body.heading;
    }
    m_phase = 0.0f;
    m_moving = false;
    m_lastHeading = body.heading;
    m_grade = m_crossGrade = m_balance = m_twist = 0.0f;
    m_turn = m_armSwing = m_armRun = m_armBias = m_breath = 0.0f;
    m_elbow = kRestElbow;
    m_hipHeight = kStandHipHeight;
    m_lean = 0.0f;
    m_groundY = ground(body.x, body.z);
    m_airborne = false;
    m_air = m_airRise = m_landing = m_fallSpeed = 0.0f;
    m_airLead = 0;
    m_lastX = body.x;
    m_lastZ = body.z;
    m_originY = m_groundY;
    m_valid = true;
}

Pose Locomotion::Update(float deltaSeconds, const BodyState& body, const GroundHeight& ground) {
    if (!m_valid) Reset(body, ground);
    const float dt = std::clamp(deltaSeconds, 0.0f, 0.1f);

    // --- 体の向きと進む向き ---
    const float fx = std::sin(body.heading), fz = std::cos(body.heading);  // 正面
    const float lx = std::cos(body.heading), lz = -std::sin(body.heading); // 左
    const float speed = std::hypot(body.velocityX, body.velocityZ);
    const bool moving = speed > kMovingSpeed;
    const float dx = moving ? body.velocityX / speed : fx, dz = moving ? body.velocityZ / speed : fz;
    const float sprint = Smoothstep(kMaxGaitSpeed, kSprintFullSpeed, speed);
    const float gaitSpeed = Lerp(std::min(speed, kMaxGaitSpeed), kSprintGaitSpeed, sprint);
    const float run = Smoothstep(kRunStartSpeed, kRunFullSpeed, gaitSpeed);
    // 角度の折り返しをまたいでも旋回方向を保つ。頭と胸を先に向ける。
    const float deltaYaw = std::remainder(body.heading - m_lastHeading, kTwoPi);
    m_lastHeading = body.heading;
    const float turn = dt > 0.0f ? std::clamp(deltaYaw / (8.0f * dt), -1.0f, 1.0f) : 0.0f;
    m_turn = Lerp(m_turn, turn, 1.0f - std::exp(-16.0f * dt));
    m_breath = std::remainder(m_breath + dt * 1.65f, kTwoPi);
    const float groundY = ground(body.x, body.z);
    // 足元の地面が上下したぶん、骨盤の高さ（地面から測る）を逆へ動かす。骨盤はワールドでは同じ高さに残り、
    // そこから望みの高さへなめらかに戻る（路面の縁のような段差で、体ごと跳ねない）。
    // 跳んでいる間は原点が放物線で動き、骨盤もそれに付いていく（打ち消さない）。
    const bool takeoff = body.airborne && !m_airborne, touchdown = !body.airborne && m_airborne;
    const float originY = groundY + (body.airborne ? std::max(body.height, 0.0f) : 0.0f);
    if (!body.airborne && !m_airborne) {
        m_hipHeight = std::clamp(m_hipHeight + m_groundY - groundY, kStandHipHeight - kMaxGroundStep, kStandHipHeight + kMaxGroundStep);
    }
    m_groundY = groundY;
    const float airRise = body.airborne ? std::clamp(body.velocityY / kAirRiseSpeed, -1.0f, 1.0f) : 0.0f;
    // 着地したら空中の腕を素早く歩行・走行の腕振りへ戻し、前のめりの残りを作らない。
    const float airRate = body.airborne ? 14.0f : 24.0f;
    m_air = Lerp(m_air, body.airborne ? 1.0f : 0.0f, 1.0f - std::exp(-airRate * dt));
    m_airRise = Lerp(m_airRise, airRise, 1.0f - std::exp(-12.0f * dt));
    if (body.airborne) {
        m_fallSpeed = std::max(0.0f, -body.velocityY);
        m_landing = 0.0f;
    } else {
        const float recovery = Lerp(kStandLandingRecovery, kMoveLandingRecovery, Saturate(speed / kWalkSpeed));
        m_landing *= std::exp(-recovery * dt);
    }

    // --- 歩幅・歩調・接地の割合 ---
    float cycle = kSettleCycle, duty = kWalkDuty, travel = 0.0f, stride = 0.0f, grade = 0.0f;
    if (moving) {
        grade = (ground(body.x + dx * 0.4f, body.z + dz * 0.4f) - ground(body.x - dx * 0.4f, body.z - dz * 0.4f)) / 0.8f;
        const float wanted = (kStrideBase + kStridePerSpeed * gaitSpeed) / (1.0f + kStrideSlope * std::abs(grade));
        cycle = Lerp(std::clamp(wanted / gaitSpeed, kMinCycle, kMaxCycle), kSprintCycle, sprint);
        stride = gaitSpeed * cycle;
        // 速歩から走りに移る前に接地時間を縮め、踏み込む側の膝に余裕を残す。
        const float stanceTravel = Lerp(kWalkStanceTravel, kRunStanceTravel, Smoothstep(kWalkSpeed, kRunFullSpeed, gaitSpeed));
        duty = std::min(Lerp(kWalkDuty, kRunDuty, run), stanceTravel / stride);
        travel = duty * stride;
    }
    // 斜面では移動が遅くても踏み込む力は弱くならない。進行方向と横断方向を分ける。
    const float crossGrade = moving ? (ground(body.x + lx * 0.25f, body.z + lz * 0.25f) -
                                       ground(body.x - lx * 0.25f, body.z - lz * 0.25f)) / 0.5f : 0.0f;
    const float terrainBlend = 1.0f - std::exp(-9.0f * dt);
    m_grade = Lerp(m_grade, std::clamp(grade, -0.8f, 0.8f), terrainBlend);
    m_crossGrade = Lerp(m_crossGrade, std::clamp(crossGrade, -0.6f, 0.6f), terrainBlend);
    // 跳んでいる間は地面を踏んでいないので、斜面に合わせた姿勢は取らない。
    const float stepping = body.airborne ? 0.0f : Smoothstep(0.0f, 0.24f, gaitSpeed);
    const float climb = stepping * Smoothstep(0.04f, 0.44f, m_grade);
    const float descent = stepping * Smoothstep(0.04f, 0.44f, -m_grade);
    const float traverse = stepping * Smoothstep(0.06f, 0.46f, std::abs(m_crossGrade));
    const float effort = std::max(Saturate(gaitSpeed), 0.85f * (climb + descent));

    // 着地のとき、爪先が股関節より前に出る量と、足を置く横の位置。登りでは後ろへ偏らないよう前へ踏み出す。
    const float walkCenter = kWalkStanceCenter + 0.040f * climb;
    const float center = Lerp(kRestTipAhead, Lerp(walkCenter, kRunStanceCenter, run), Saturate(travel / 0.6f));
    // 急旋回では小股で早く踏み替える。体と速度の向きが違う間は前進成分だけを歩幅に使う。
    const float pivot = Smoothstep(0.12f, 0.9f, std::abs(m_turn));
    const float forwardAlign = Saturate(dx * fx + dz * fz);
    const float strideScale = forwardAlign * (1.0f - 0.55f * pivot);
    const float ahead = Lerp(kRestTipAhead, travel * 0.5f + center, strideScale);
    const float halfWidth = Lerp(kHipHalfWidth, Lerp(0.064f, kRunHipHalfWidth, run), effort) +
                            0.035f * std::max(descent, traverse) + 0.045f * pivot * stepping;
    cycle = Lerp(cycle, std::min(cycle, 0.52f), pivot);

    // 踵からの着地の深さ。歩きだけ。登りでは足の裏の前から、下りでは踵から深く着く。
    const float strikeAmount = moving ? kHeelStrike * (1.0f - run) * Saturate(speed / 0.8f) * std::clamp(1.0f - 2.5f * grade, 0.0f, 1.3f) : 0.0f;

    if (touchdown) {
        // 着地。移動中は前の足だけを接地させ、後ろの足は空中の位置のまま次の遊脚へつなぐ
        // （両足を地面へ揃えて落とすと、後ろ足が瞬間移動し、直後の歩行・走行の歩幅と位相が崩れる）。
        if (speed > 0.25f) {
            const int lead = m_airLead, trail = 1 - lead;
            m_phase = lead == 0 ? 0.0f : 0.5f;
            Foot& leadFoot = m_feet[lead];
            leadFoot.stance = true;
            leadFoot.tip.y = ground(leadFoot.tip.x, leadFoot.tip.z) + kTipHeight;
            leadFoot.strike = strikeAmount;

            Foot& trailFoot = m_feet[trail];
            const float trailSide = trail == 0 ? 1.0f : -1.0f;
            const float ox = trailFoot.tip.x - body.x, oz = trailFoot.tip.z - body.z;
            trailFoot.stance = false;
            trailFoot.targetX = trailSide * halfWidth;
            trailFoot.targetZ = ahead;
            trailFoot.swingSpeed = gaitSpeed;
            trailFoot.liftRelX = trailSide * std::clamp(trailSide * (ox * lx + oz * lz), kFootMargin, kMaxFootSide);
            trailFoot.liftRelZ = ox * fx + oz * fz;
            trailFoot.liftY = std::max(trailFoot.tip.y, ground(trailFoot.tip.x, trailFoot.tip.z) + kTipHeight);
            trailFoot.liftYaw = std::remainder(trailFoot.yaw - body.heading, kTwoPi);
            trailFoot.liftPitch = trailFoot.pitch;
            trailFoot.liftRoll = trailFoot.roll;
            trailFoot.liftPhase = 0.5f;
            const float rawTravel = std::min(gaitSpeed * cycle * 0.5f, 2.4f) * strideScale;
            trailFoot.liftTravel = rawTravel * 0.25f;
            trailFoot.landTravel = rawTravel * Lerp(0.35f, 0.82f, run);
        } else {
            for (Foot& foot : m_feet) {
                foot.stance = true;
                foot.tip.y = ground(foot.tip.x, foot.tip.z) + kTipHeight;
                foot.strike = 0.0f;
            }
            const float gap = (m_feet[0].tip.x - m_feet[1].tip.x) * dx + (m_feet[0].tip.z - m_feet[1].tip.z) * dz;
            m_phase = gap >= 0.0f ? 0.0f : 0.5f;
        }
        m_moving = moving;
        const float crouchScale = Lerp(kStandLandingCrouch, kRunLandingCrouch, Saturate(speed / kRunSpeed));
        m_landing = std::min(crouchScale * m_fallSpeed, kMaxLandingCrouch);
    }

    // --- 位相。動いているか、どちらかの足が宙にある間だけ進める ---
    const bool anySwing = !m_feet[0].stance || !m_feet[1].stance;
    if (body.airborne) {
        // 空中では歩容を止める（着地で踏み出し直す）。
    } else if (moving && !m_moving && !anySwing) {
        // 停止時の位相に関係なく、進行方向に対して後ろの足からすぐ踏み出す。
        const float gap = (m_feet[0].tip.x - m_feet[1].tip.x) * dx + (m_feet[0].tip.z - m_feet[1].tip.z) * dz;
        m_phase = Frac(duty - (gap > 0.0f ? 0.5f : 0.0f));
    }
    if (!body.airborne) m_moving = moving;
    if (body.airborne) {
    } else if (!moving && !anySwing) {
        // 止まっている。揃っていない足があれば、その足が遊脚を始める位相へ合わせる（1 本ずつ）。
        for (int i = 0; i < 2; ++i) {
            const float side = i == 0 ? 1.0f : -1.0f;
            const float relX = lx * side * halfWidth + fx * ahead;
            const float relZ = lz * side * halfWidth + fz * ahead;
            const Foot& foot = m_feet[i];
            const float off = std::hypot(foot.tip.x - (body.x + relX), foot.tip.z - (body.z + relZ));
            if (off > kSettleDistance || std::abs(std::remainder(foot.yaw - body.heading, kTwoPi)) > kSettleYaw) {
                m_phase = Frac(duty + 1.0e-3f - 0.5f * static_cast<float>(i));
                break;
            }
        }
    } else if (!touchdown) {
        m_phase = Frac(m_phase + dt / cycle);
    }
    // 足の裏の横の傾き（足の中ほどで、左右の地面の高さの差から）。
    const auto rollAt = [&](float tipX, float tipZ, float yaw) {
        const float ax = std::sin(yaw), az = std::cos(yaw);
        const float midX = tipX - ax * kFootLength * 0.5f, midZ = tipZ - az * kFootLength * 0.5f;
        const float halfX = az * kRollSpan * 0.5f, halfZ = -ax * kRollSpan * 0.5f;  // 左へ
        return std::clamp(std::atan2(ground(midX + halfX, midZ + halfZ) - ground(midX - halfX, midZ - halfZ), kRollSpan),
                          -kMaxRoll, kMaxRoll);
    };

    // 爪先を軸に回せる範囲を、踵が体の中心を越えない角度に制限する。
    const auto pivotYaw = [&](float yaw, float side, float lateral) {
        const float limit = std::asin(Saturate((lateral - kFootMargin) / kFootLength));
        const float angle = side * std::remainder(yaw - body.heading, kTwoPi);
        return body.heading + side * std::clamp(angle, -0.12f, std::min(0.26f, limit));
    };

    // --- 足（空中）。その場では踵を少し後ろへ畳み、移動中は前足を着地点へ伸ばして後ろ足を残す ---
    if (takeoff) {
        if (m_feet[0].stance != m_feet[1].stance) {
            m_airLead = !m_feet[0].stance ? 0 : 1;
        } else {
            const float gap = (m_feet[0].tip.x - m_feet[1].tip.x) * fx + (m_feet[0].tip.z - m_feet[1].tip.z) * fz;
            m_airLead = gap >= 0.0f ? 0 : 1;
        }
    }
    const float moveAir = Smoothstep(0.15f, 2.0f, speed) * forwardAlign;
    const float runAir = Smoothstep(1.4f, kRunSpeed, speed) * forwardAlign;
    for (int i = 0; body.airborne && i < 2; ++i) {
        Foot& foot = m_feet[i];
        const float side = i == 0 ? 1.0f : -1.0f;
        const bool lead = i == m_airLead;
        const float apex = (1.0f - std::abs(airRise)) * Saturate(body.height / kAirTuckHeight);
        const float up = std::max(airRise, 0.0f);
        const float down = std::max(-airRise, 0.0f);
        const float wantedX = side * Lerp(kHipHalfWidth, halfWidth, moveAir);
        const float standZ = kRestTipAhead - 0.16f * apex - 0.06f * up;
        const float backSpan = std::clamp(travel * 0.78f, 0.34f, 0.66f) * strideScale;
        const float leadZ = Lerp(Lerp(kRestTipAhead, ahead, 0.68f) + 0.05f * strideScale, ahead, down);
        const float trailZ = Lerp(ahead - backSpan, ahead - backSpan * 0.78f, down);
        const float wantedZ = Lerp(standZ, lead ? leadZ : trailZ, moveAir);
        const float standY = -0.14f * up + 0.12f * apex;
        const float moveY = -(lead ? 0.08f : 0.15f) * up +
                            (lead ? 0.19f + 0.06f * runAir : 0.14f + 0.08f * runAir) * apex +
                            (lead ? 0.0f : (0.06f + 0.08f * runAir) * down);
        const float wantedY = kTipHeight + Lerp(standY, moveY, moveAir);
        const float standPitch = 0.62f * up + 0.48f * apex + 0.12f * down;
        const float leadPitch = 0.28f * up + 0.12f * apex - strikeAmount * Smoothstep(0.2f, 0.9f, down);
        const float trailPitch = 0.68f * up + 0.58f * apex + 0.42f * down;
        const float wantedPitch = Lerp(standPitch, lead ? leadPitch : trailPitch, moveAir);
        // 足は前のフレームの体に対する位置を持っている。そこから望みの位置へ寄せ、今の体の位置へ置き直す。
        const float ox = foot.tip.x - m_lastX, oz = foot.tip.z - m_lastZ;
        const float follow = 1.0f - std::exp(-kAirFootResponse * dt);
        const float localX = Lerp(ox * lx + oz * lz, wantedX, follow);
        const float localZ = Lerp(ox * fx + oz * fz, wantedZ, follow);
        const float localY = Lerp(foot.tip.y - m_originY, wantedY, follow);
        foot.stance = false;
        foot.tip.x = body.x + lx * localX + fx * localZ;
        foot.tip.z = body.z + lz * localX + fz * localZ;
        foot.tip.y = std::max(originY + localY, ground(foot.tip.x, foot.tip.z) + kTipHeight);
        foot.yaw = body.heading + std::remainder(foot.yaw - body.heading, kTwoPi) * (1.0f - follow);
        foot.pitch = Lerp(foot.pitch, wantedPitch, follow);
        foot.roll = Lerp(foot.roll, 0.0f, follow);
        foot.strike = 0.0f;
        const FootJoints air = BuildFoot(foot.tip, foot.yaw, foot.pitch, foot.roll);
        const float deficit = ground(air.heel.x, air.heel.z) + kTipHeight - air.heel.y;
        if (deficit > 0.0f) foot.tip.y += deficit;
    }

    // --- 足 ---
    for (int i = 0; !body.airborne && i < 2; ++i) {
        Foot& foot = m_feet[i];
        const Foot& other = m_feet[1 - i];
        const float side = i == 0 ? 1.0f : -1.0f;
        const float phase = Frac(m_phase + 0.5f * static_cast<float>(i));
        const float hipX = body.x + lx * side * kHipHalfWidth, hipZ = body.z + lz * side * kHipHalfWidth;

        bool landed = touchdown && foot.stance;
        if (!touchdown) {
            if (foot.stance) {
                // 接地が半周期未満なら両足が離れる。反対の足を待つと、切り替わりの速さで脚が伸び切る。
                if (phase >= duty && phase < kLatestLiftPhase && (other.stance || duty < 0.5f)) {
                    foot.stance = false;
                    // 遊脚の始点・終点は人形の座標系に保つ。旋回で左右が反転しない。
                    foot.targetX = side * halfWidth;
                    foot.targetZ = ahead;
                    foot.swingSpeed = gaitSpeed;
                    const float ox = foot.tip.x - body.x, oz = foot.tip.z - body.z;
                    foot.liftRelX = side * std::clamp(side * (ox * lx + oz * lz), kFootMargin, kMaxFootSide);
                    foot.liftRelZ = ox * fx + oz * fz;
                    foot.liftY = foot.tip.y;
                    foot.liftYaw = std::remainder(foot.yaw - body.heading, kTwoPi);
                    foot.liftPitch = foot.pitch;
                    foot.liftRoll = foot.roll;
                    foot.liftPhase = phase;
                    const float rawTravel = std::min(gaitSpeed * cycle * (1.0f - phase), 2.4f) * strideScale;
                    foot.liftTravel = rawTravel * Lerp(0.80f, 0.92f, run);
                    foot.landTravel = rawTravel * Lerp(0.35f, 0.82f, run);
                }
            } else if (phase < foot.liftPhase) {
                // 位相が一巡した。着地する。
                foot.stance = true;
                landed = true;
                foot.tip.x = body.x + lx * foot.targetX + fx * foot.targetZ;
                foot.tip.z = body.z + lz * foot.targetX + fz * foot.targetZ;
                foot.tip.y = ground(foot.tip.x, foot.tip.z) + kTipHeight;
                foot.yaw = body.heading;
                foot.strike = strikeAmount;
            }
        }

        if (foot.stance) {
            // 爪先はワールドに固定。高速移動では、歩容の速さを超える分だけ一定の速さで前へ滑らせる
            // （体から見ると、短距離走の速さで後ろへ流れる）。股関節から届かないほど離れたら引きずる。
            if (speed > gaitSpeed) {
                foot.tip.x += dx * (speed - gaitSpeed) * dt;
                foot.tip.z += dz * (speed - gaitSpeed) * dt;
            }
            const float offX = foot.tip.x - hipX, offZ = foot.tip.z - hipZ;
            const float distance = std::hypot(offX, offZ);
            if (distance > kMaxStanceReach) {
                foot.tip.x = hipX + offX * (kMaxStanceReach / distance);
                foot.tip.z = hipZ + offZ * (kMaxStanceReach / distance);
                foot.tip.y = ground(foot.tip.x, foot.tip.z) + kTipHeight;
            }
            // まず接地点を軸に足を回す。体が足をまたぐときだけ爪先も同じ側へ戻す。
            const float lateral = side * ((foot.tip.x - body.x) * lx + (foot.tip.z - body.z) * lz);
            const float bounded = std::clamp(lateral, kFootMargin, kMaxFootSide);
            foot.yaw = pivotYaw(foot.yaw, side, bounded);
            const float shift = side * (bounded - lateral);
            foot.tip.x += lx * shift;
            foot.tip.z += lz * shift;
            // 足の裏を地形の傾きに合わせ、体が前へ抜けたら踵を上げる（蹴り出し）。
            const float footX = std::sin(foot.yaw), footZ = std::cos(foot.yaw);
            const float tipGround = ground(foot.tip.x, foot.tip.z);
            const float heelGround = ground(foot.tip.x - footX * kFootLength, foot.tip.z - footZ * kFootLength);
            const float slopePitch = std::atan2(heelGround - tipGround, kFootLength);
            const float behind = -((foot.tip.x - hipX) * dx + (foot.tip.z - hipZ) * dz);
            // 速足では角度が追いつく間に腰が先へ進むため、その分だけ早く踵を上げる。
            const float lead = 0.035f * Smoothstep(1.3f, 2.2f, gaitSpeed) + std::max(0.0f, gaitSpeed - kWalkSpeed) * 0.018f;
            const float lift = moving ? Lerp(kWalkHeelLift, kHeelLift, run) * Smoothstep(kHeelLiftStart, kHeelLiftFull, behind + lead) *
                                            Saturate(speed / 0.6f)
                                      : 0.0f;
            // 踵から着いた足は、爪先を下ろしていく。
            if (!landed) foot.strike *= std::exp(-kStrikeResponse * dt);
            const float wanted = std::clamp(slopePitch + lift - foot.strike, -0.8f, 1.3f);
            // 着地した瞬間は地形の傾きへ合わせる（遊脚の角度から追わせると、その間だけ踵が潜る）。
            const float follow = 1.0f - std::exp(-kPitchResponse * dt);
            foot.pitch = landed ? wanted : foot.pitch + (wanted - foot.pitch) * follow;
            // 爪先の高さ。爪先が上がっている間（踵からの着地）は、踵が地面に着く高さまで上げる。水平には動かさない。
            foot.tip.y = std::max(tipGround, heelGround - kFootLength * std::sin(foot.pitch)) + kTipHeight;
            const float wantedRoll = rollAt(foot.tip.x, foot.tip.z, foot.yaw);
            foot.roll = landed ? wantedRoll : foot.roll + (wantedRoll - foot.roll) * follow;
        } else {
            // 体から見た位置を、離れた所から次の置き場所へ運ぶ。高さは両端の地面をつないだ線に弧を足す。
            const float u = Saturate((phase - foot.liftPhase) / (1.0f - foot.liftPhase));
            const float ease = u * u * (3.0f - 2.0f * u);
            // 急停止・切り返しで遊脚が瞬間移動しないよう、着地点を追従させる。
            const float follow = 1.0f - std::exp(-18.0f * dt);
            foot.targetX = Lerp(foot.targetX, side * halfWidth, follow);
            foot.targetZ = Lerp(foot.targetZ, ahead, follow);
            const float relX = lx * foot.targetX + fx * foot.targetZ;
            const float relZ = lz * foot.targetX + fz * foot.targetZ;
            // 走りから手を離した瞬間も、既に上げた足は弧を描いて下ろす。
            foot.swingSpeed = Lerp(foot.swingSpeed, gaitSpeed, 1.0f - std::exp(-9.0f * dt));
            const float swingRun = Smoothstep(kRunStartSpeed, kRunFullSpeed, foot.swingSpeed);
            // 離地直後は静かに地面から剥がし、歩きでは着地前に空中で止まりすぎない程度に減速して踵へつなぐ。
            // 切り返しでも蹴り出し側の接線は保ち、着地側だけを進行方向へ追従させる。
            const float travelDuringSwing = std::min(gaitSpeed * cycle * (1.0f - foot.liftPhase), 2.4f);
            foot.landTravel = Lerp(foot.landTravel, travelDuringSwing * strideScale * Lerp(0.35f, 0.82f, swingRun), follow);
            const float localX = Lerp(foot.liftRelX, foot.targetX, ease) + side * 0.035f * pivot * std::sin(kPi * u);
            const float localZ = Lerp(foot.liftRelZ, foot.targetZ, ease) +
                                 u * (1.0f - u) * (u * foot.landTravel - (1.0f - u) * foot.liftTravel);
            foot.tip.x = body.x + lx * localX + fx * localZ;
            foot.tip.z = body.z + lz * localX + fz * localZ;
            const float landY = ground(body.x + relX, body.z + relZ) + kTipHeight;
            const float landHeel = ground(body.x + relX - fx * kFootLength, body.z + relZ - fz * kFootLength) + kTipHeight;
            const float landPitch = std::atan2(landHeel - landY, kFootLength);
            // 歩きは離地から着地まで足首を止めずに連続で起こし、走りは踵を畳んでから振り出す。
            // 終盤にかけて爪先を上げ、爪先が上がるぶんだけ爪先の軌道も持ち上げて踵が着地の瞬間に接地するようにする。
            const float arc = std::sin(kPi * u);
            const float recovery = arc * (1.0f + (0.14f + 0.32f * swingRun) * std::cos(kPi * u));
            const float tuck = Lerp(kWalkTuck, kRunTuck, swingRun) * Saturate(foot.swingSpeed / 0.6f);
            const float unfold = Smoothstep(0.04f * swingRun, Lerp(0.72f, 0.84f, swingRun), u);
            const float strikeNow = strikeAmount * Smoothstep(0.48f, 1.0f, u);
            foot.pitch = Lerp(foot.liftPitch, landPitch, unfold) + Lerp(0.25f, 0.45f, swingRun) * tuck * arc * (1.0f - unfold) -
                         strikeNow;
            const float stepDiff = landY - foot.liftY;
            const float stepExtra = kStepClearance * std::max(0.0f, stepDiff) + 0.06f * std::max(0.0f, -stepDiff);
            const float clearance = Lerp(0.025f, Lerp(kWalkClearance, kRunClearance, swingRun), Saturate(foot.swingSpeed / 0.8f)) +
                                    stepExtra + 0.028f * climb + 0.02f * traverse;
            const float strikeLift = std::max(0.0f, landHeel - landY - kFootLength * std::sin(landPitch - strikeNow));
            const float rise = landY > foot.liftY ? Smoothstep(0.0f, 0.78f, u) : Smoothstep(0.10f, 1.0f, u);
            foot.tip.y = std::max(Lerp(foot.liftY, landY, rise) + strikeLift + clearance * recovery,
                                  ground(foot.tip.x, foot.tip.z) + kTipHeight + 0.012f * arc);
            foot.yaw = pivotYaw(body.heading + foot.liftYaw * (1.0f - ease), side, side * localX);
            foot.roll = Lerp(foot.liftRoll, rollAt(body.x + relX, body.z + relZ, body.heading), ease);
            // 踵が地面に潜るなら、足ごと上げる（下りでは踵の側の地面が高い。踵から着くときも）。
            const FootJoints swing = BuildFoot(foot.tip, foot.yaw, foot.pitch, foot.roll);
            const float deficit = ground(swing.heel.x, swing.heel.z) + kTipHeight - swing.heel.y;
            if (deficit > 0.0f) foot.tip.y += deficit;
        }
    }

    // --- 骨盤の揺れとひねり ---
    // 接地している足の側へ寄り、踏み出す側の股関節が前へ出る。肩は逆へひねる（腕の振りと同じ向き）。
    // 走りでは着地より前に膝が最も前へ出る。骨盤と逆側の肩もそれに合わせる。
    const float strideAngle = kTwoPi * (m_phase + 0.115f * run);
    const float support = std::cos(kTwoPi * (m_phase - 0.5f * duty + 0.055f));
    const float weightBlend = 1.0f - std::exp(-18.0f * dt);
    const float grounded = body.airborne ? 0.0f : 1.0f;
    m_balance = Lerp(m_balance, support * effort * grounded, weightBlend);
    m_twist = Lerp(m_twist, effort * std::cos(strideAngle + 0.32f) * grounded, weightBlend);
    const float sway = (Lerp(kWalkSway, kRunSway, run) + 0.014f * climb + 0.01f * descent) * m_balance;
    const float pelvisYaw = -Lerp(kWalkPelvisYaw, kRunPelvisYaw, run) * m_twist;
    const float shoulderYaw = Lerp(kWalkShoulderYaw, kRunShoulderYaw, run) * m_twist + 0.12f * m_turn;
    // 支持脚の側の腰を残し、遊脚側を少し下げる。横断中は山側の腰を上げる。
    const float hipTilt = 0.005f * m_balance + 0.024f * m_crossGrade;
    // 股関節の水平位置（人形の座標系。+X が左、+Z が正面）。
    float hipLocalX[2] = {}, hipLocalZ[2] = {};
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? 1.0f : -1.0f;
        hipLocalX[i] = sway + side * kHipHalfWidth * std::cos(pelvisYaw);
        hipLocalZ[i] = -side * kHipHalfWidth * std::sin(pelvisYaw);
    }

    // --- 骨盤の高さ。接地している脚が届く高さまで下げる ---
    const FootJoints joints[2] = {BuildFoot(m_feet[0].tip, m_feet[0].yaw, m_feet[0].pitch, m_feet[0].roll),
                                  BuildFoot(m_feet[1].tip, m_feet[1].yaw, m_feet[1].pitch, m_feet[1].roll)};
    // 歩きは両足が着く頃、走りは片足で体重を受ける頃に最低点を通る。
    // 脚が伸び切る前から腰を下ろし、着地した瞬間に高さを切り詰める量を減らす。
    const float wave = 2.0f * kTwoPi * m_phase;
    // 後ろ脚が最も伸びる位相（着地の少し前）に追従の遅れを含めて合わせる。
    const float walkWave = 0.5f - 0.5f * std::cos(wave + 2.0f * kTwoPi * 0.09f);
    const float runWave = 0.5f - 0.5f * std::cos(wave - kTwoPi * duty);
    const float walkHeight = kWalkLow + (kWalkHipHeight - kWalkLow) * body.bounce * walkWave;
    const float runHeight = kRunLow + 2.0f * (kRunHipHeight - kRunLow) * body.bounce * runWave;
    const float groundHeight = Lerp(kStandHipHeight, Lerp(walkHeight, runHeight, run), Smoothstep(0.0f, 0.85f, gaitSpeed));
    const float airHeight = kAirHipHeight - kAirHipTuck * (1.0f - std::abs(airRise)) * Saturate(body.height / kAirTuckHeight);
    const float wantedHeight = body.airborne ? airHeight : groundHeight;
    float reachable = kStandHipHeight + kMaxGroundStep;
    for (int i = 0; i < 2; ++i) {
        if (!m_feet[i].stance) continue;
        const float hipX = body.x + lx * hipLocalX[i] + fx * hipLocalZ[i], hipZ = body.z + lz * hipLocalX[i] + fz * hipLocalZ[i];
        const float horizontal = std::hypot(joints[i].ankle.x - hipX, joints[i].ankle.z - hipZ);
        if (horizontal >= kLegReach) continue;  // どう下げても届かない（IK が足を浮かせる）
        const float ankleHeight = joints[i].ankle.y - originY - (i == 0 ? hipTilt : -hipTilt);
        reachable = std::min(reachable, ankleHeight + std::sqrt(kLegReach * kLegReach - horizontal * horizontal));
    }
    reachable = std::max(reachable, wantedHeight - kMaxHipDrop);
    // 目標の下降も上昇と同じ時定数で追う。脚の長さによる上限だけは即時に守る。
    const float crouch = 0.045f * climb + 0.065f * descent + 0.025f * traverse;
    m_hipHeight = Lerp(m_hipHeight, std::min(wantedHeight - crouch - m_landing, reachable), 1.0f - std::exp(-kHipResponse * dt));
    m_hipHeight = std::min(m_hipHeight, reachable);

    // --- 前傾。速いほど、登りほど前へ。下りは少し後ろへ。跳躍の上昇では体を起こし、着地で少し受ける ---
    const float slopeAngle = std::atan(m_grade);
    const float groundLean = std::clamp(kLeanBase * effort + kLeanPerSpeed * gaitSpeed + 0.07f * climb +
                                            (slopeAngle > 0.0f ? kLeanUphill : kLeanDownhill) * slopeAngle * stepping,
                                        kMinLean, kMaxLean);
    const float airLean = -0.05f * std::max(m_airRise, 0.0f) + 0.08f * std::max(-m_airRise, 0.0f) * moveAir;
    const float wantedLean = groundLean * (1.0f - 0.35f * m_air) + airLean * m_air + 0.35f * m_landing;
    m_lean += (wantedLean - m_lean) * (1.0f - std::exp(-8.0f * dt));

    // --- 姿勢を人形の座標系で組む ---
    Pose pose = RestPose();
    const Pose rest = pose;
    const auto at = [&](Joint joint) -> XMFLOAT3& { return pose.joints[static_cast<size_t>(joint)]; };
    // 全身が骨盤と一緒に上下し、左右へ揺れる（脚は後で IK が置き直す）。
    const float lift = m_hipHeight - kRestHipHeight;
    for (XMFLOAT3& joint : pose.joints) {
        joint.x += sway;
        joint.y += lift;
    }
    const float pivotY = at(Joint::Pelvis).y;
    pose.hints[static_cast<size_t>(Part::Pelvis)] = {std::sin(pelvisYaw), 0.0f, std::cos(pelvisYaw)};
    pose.hints[static_cast<size_t>(Part::Torso)] = {std::sin(shoulderYaw), 0.0f, std::cos(shoulderYaw)};
    const float gaze = 0.32f * m_turn;
    pose.hints[static_cast<size_t>(Part::Head)] = {std::sin(gaze), 0.0f, std::cos(gaze)};

    // 頭は前傾のぶんを起こす（前を見る）。
    {
        const XMFLOAT3 base = at(Joint::HeadBase);
        XMFLOAT3& top = at(Joint::HeadTop);
        const float height = top.y - base.y, angle = kHeadLevel * m_lean - 0.16f * descent;
        top.y = base.y + height * std::cos(angle);
        top.z = base.z - height * std::sin(angle);
    }
    // 上半身の点を、背骨の周りにひねってから、骨盤を支点に前へ倒す。
    const float lean = m_lean + 0.009f * std::sin(m_breath) * (1.0f - effort) +
                       (0.012f + 0.035f * climb) * (2.0f * m_balance * m_balance - effort * effort);
    const float leanCos = std::cos(lean), leanSin = std::sin(lean);
    const float bank = 0.13f * m_turn * Saturate(gaitSpeed / kRunSpeed) +
                       0.16f * m_crossGrade + (0.012f + 0.035f * climb) * m_balance;
    const float bankCos = std::cos(bank), bankSin = std::sin(bank);
    const auto bend = [&](XMFLOAT3& point, float yaw) {
        const float c = std::cos(yaw), s = std::sin(yaw);
        const float x = point.x - sway, y = point.y - pivotY, z = point.z;
        const float twistedX = x * c + z * s, twistedZ = -x * s + z * c;
        const float bentY = y * leanCos - twistedZ * leanSin;
        point.x = sway + twistedX * bankCos + bentY * bankSin;
        point.y = pivotY + bentY * bankCos - twistedX * bankSin;
        point.z = y * leanSin + twistedZ * leanCos;
    };
    for (const Joint joint : {Joint::Waist, Joint::NeckBase, Joint::HeadBase, Joint::HeadTop}) bend(at(joint), 0.0f);
    bend(at(Joint::ShoulderL), shoulderYaw);
    bend(at(Joint::ShoulderR), shoulderYaw);

    // 腕は脚と逆の位相で、肩から前後に振る。胴が前へ傾いても腕は下がったまま（重さで垂れる）。
    // 肘は歩きで軽く、走りで直角近くまで曲げ、前へ振ったときに深くなる。
    const float armSwing = Lerp(kWalkArmSwing, kRunArmSwing, run) * effort * (1.0f - 0.3f * descent) * (1.0f + 0.15f * sprint) * grounded;
    const float elbowBase = Lerp(kRestElbow, Lerp(kWalkElbow, kRunElbow, run), effort) + 0.26f * climb;
    // 歩調の切り替えや停止で腕が跳ねないよう、肘は上腕より少し遅れて追う。
    const float armBlend = 1.0f - std::exp(-20.0f * dt);
    m_armSwing = Lerp(m_armSwing, armSwing * std::cos(strideAngle + 0.29f), armBlend);
    m_armRun = Lerp(m_armRun, run * effort, armBlend);
    m_armBias = Lerp(m_armBias, Lerp(kWalkArmBias, kRunArmBias, run) * effort - 0.12f * climb, armBlend);
    m_elbow = Lerp(m_elbow, elbowBase, 1.0f - std::exp(-13.0f * dt));
    const auto restLength = [&](Joint from, Joint to) {
        const XMFLOAT3 a = rest.joints[static_cast<size_t>(from)], b = rest.joints[static_cast<size_t>(to)];
        return Length(Vec3{b.x - a.x, b.y - a.y, b.z - a.z});
    };
    const float upperLength = restLength(Joint::ShoulderL, Joint::ElbowL), foreLength = restLength(Joint::ElbowL, Joint::WristL),
                handLength = restLength(Joint::WristL, Joint::HandTipL);
    const size_t sideParts = static_cast<size_t>(Part::UpperArmR) - static_cast<size_t>(Part::UpperArmL);
    for (int i = 0; i < 2; ++i) {
        const float side = i == 0 ? 1.0f : -1.0f;
        const size_t offset = i == 0 ? 0 : kSideJointCount;
        const size_t partOffset = i == 0 ? 0 : sideParts;
        // 後ろへ引く腕は肘を開く。下りと斜面の横断では腕を広げ、谷側を大きく開く。
        // 跳んでいる間は、その場では上昇で軽く振り上げて横へ開き、移動中は前の足と逆の腕を前へ振り上げて釣り合いを取る。
        const float swing = -side * m_armSwing * (1.0f - m_air);
        const float oppLead = (i != m_airLead) ? 1.0f : -1.0f;
        const float standArm = Lerp(-0.12f, 0.52f, Saturate(m_airRise));
        const float strideArm = Lerp(-0.22f, 0.10f, Saturate(m_airRise)) +
                                oppLead * Lerp(0.34f, 0.58f, Saturate(m_airRise * 0.5f + 0.5f));
        const float airAngle = Lerp(standArm, strideArm, moveAir);
        const float airElbow = Lerp(0.40f, Lerp(0.65f, 1.10f, runAir), moveAir);
        const float angle = Lerp(kRestArmAngle + m_armBias, airAngle, m_air) + swing;
        const float elbowSwing = Lerp(kElbowSwing, 0.16f, m_armRun);
        const float fore = angle + Lerp(m_elbow, airElbow, m_air) + elbowSwing * swing / Lerp(kWalkArmSwing, kRunArmSwing, m_armRun);
        const float spread = 0.24f * descent + traverse * (0.20f - side * 0.27f * m_crossGrade) +
                             kAirArmSpread * m_air * (0.35f + 0.65f * (1.0f - Saturate(m_airRise)));
        Vec3 upper{side * (kArmOut + spread), -std::cos(angle), std::sin(angle)};
        upper = upper * (1.0f / Length(upper));
        Vec3 lower{side * (spread - kRunForearmIn * m_armRun - 0.13f * swing), -std::cos(fore), std::sin(fore)};
        lower = lower * (1.0f / Length(lower));
        const XMFLOAT3 shoulderStored = pose.joints[static_cast<size_t>(Joint::ShoulderL) + offset];
        const Vec3 elbow = Vec3{shoulderStored.x, shoulderStored.y, shoulderStored.z} + upper * upperLength;
        const Vec3 wrist = elbow + lower * foreLength;
        const Vec3 hand = wrist + lower * handLength;
        pose.joints[static_cast<size_t>(Joint::ElbowL) + offset] = {elbow.x, elbow.y, elbow.z};
        pose.joints[static_cast<size_t>(Joint::WristL) + offset] = {wrist.x, wrist.y, wrist.z};
        pose.joints[static_cast<size_t>(Joint::HandTipL) + offset] = {hand.x, hand.y, hand.z};
        // ねじれの向きは、腕を下げたときに正面を向く側（骨と平行にならないように、骨と一緒に回す）。
        pose.hints[static_cast<size_t>(Part::UpperArmL) + partOffset] = {0.0f, std::sin(angle), std::cos(angle)};
        pose.hints[static_cast<size_t>(Part::ForearmL) + partOffset] = {0.0f, std::sin(fore), std::cos(fore)};
        pose.hints[static_cast<size_t>(Part::HandL) + partOffset] = {0.0f, std::sin(fore), std::cos(fore)};
    }

    // 脚。ワールドの足を人形の座標系へ移し、股関節から足首へ 2 ボーン IK。
    const auto toLocal = [&](Vec3 world) {
        const float ox = world.x - body.x, oz = world.z - body.z;
        return Vec3{ox * lx + oz * lz, world.y - originY, ox * fx + oz * fz};
    };
    for (int i = 0; i < 2; ++i) {
        const size_t offset = i == 0 ? 0 : kSideJointCount;
        const size_t partOffset = i == 0 ? 0 : sideParts;
        const auto sideJoint = [&](Joint left) -> XMFLOAT3& { return pose.joints[static_cast<size_t>(left) + offset]; };
        const Vec3 hip{hipLocalX[i], pivotY + (i == 0 ? hipTilt : -hipTilt), hipLocalZ[i]};
        sideJoint(Joint::HipL) = {hip.x, hip.y, hip.z};
        Vec3 ankle = toLocal(joints[i].ankle), heel = toLocal(joints[i].heel), tip = toLocal(joints[i].tip);
        Vec3 toAnkle = ankle - hip;
        float distance = Length(toAnkle);
        if (distance < 1.0e-4f) {
            toAnkle = {0.0f, -1.0f, 0.0f};
            distance = 1.0f;
        }
        const Vec3 direction = toAnkle * (1.0f / distance);
        // 届かない / 近すぎるときは、足ごと届く所へ寄せる（接地した足は地面から少し浮く）。
        const float reach = std::clamp(distance, kLegMinReach, kLegReach);
        if (reach != distance) {
            const Vec3 shift = direction * (reach - distance);
            ankle = ankle + shift;
            heel = heel + shift;
            tip = tip + shift;
        }
        // 膝は、体の正面と足の向きの間へ曲げる（向きを変えている間、置いたままの足へ膝が向く）。股関節での角度は余弦定理。
        const float cosHip = std::clamp((kThighLength * kThighLength + reach * reach - kShinLength * kShinLength) /
                                            (2.0f * kThighLength * reach), -1.0f, 1.0f);
        const float sinHip = std::sqrt(1.0f - cosHip * cosHip);
        const float kneeYaw = 0.5f * std::clamp(std::remainder(m_feet[i].yaw - body.heading, kTwoPi), -1.0f, 1.0f);
        Vec3 pole{std::sin(kneeYaw), 0.0f, std::cos(kneeYaw)};
        pole = pole - direction * Dot(pole, direction);
        const float poleLength = Length(pole);
        pole = poleLength > 1.0e-4f ? pole * (1.0f / poleLength) : Vec3{0.0f, 1.0f, 0.0f};
        const Vec3 knee = hip + direction * (kThighLength * cosHip) + pole * (kThighLength * sinHip);

        sideJoint(Joint::KneeL) = {knee.x, knee.y, knee.z};
        sideJoint(Joint::AnkleL) = {ankle.x, ankle.y, ankle.z};
        sideJoint(Joint::HeelL) = {heel.x, heel.y, heel.z};
        sideJoint(Joint::ToeL) = {tip.x, tip.y, tip.z};
        // 足の裏の法線（横の傾きを含む）を、足のねじれの向きにする。
        const Vec3 up = joints[i].up;
        pose.hints[static_cast<size_t>(Part::FootL) + partOffset] = {up.x * lx + up.z * lz, up.y, up.x * fx + up.z * fz};
    }
    m_airborne = body.airborne;
    m_lastX = body.x;
    m_lastZ = body.z;
    m_originY = originY;
    return pose;
}

}  // namespace tg::character
