#include "vehicle/Vehicle.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

using namespace DirectX;

namespace tg::vehicle {
namespace {

constexpr float kGravity = 9.81f;
constexpr float kPi = 3.14159265358979f;
// 重心の、前後の車軸の真ん中からのずれ（m。高さは形ごと）。
constexpr float kCenterZ = 0.05f;
// 重心まわりの回りにくさ（kg m²）。車の座標の X（前後の傾き）・Y（向き）・Z（左右の傾き）の軸。質量 1300 kg のとき。
constexpr XMFLOAT3 kInertia{2000.0f, 2150.0f, 600.0f};
constexpr float kReferenceMass = 1300.0f;
// 底づきのばね（N/m）。ほかのサスペンションの値は、形ごと（CarShape::suspension）。
constexpr float kBumpSpring = 160000.0f;
// 地面の段で車輪が跳ね上がる速さを、ダンパーがどこまで受けるか（m/s）。
constexpr float kDamperLimit = 1.2f;
// タイヤ。横の力が最大になるまでの立ち上がり、力を掛ける高さ（路面から。重心に寄せて転びにくくする）。
constexpr float kTireStiffness = 9.0f, kTireShape = 1.5f;
constexpr float kForceHeight = 0.18f;
// 後輪の摩擦の割り増し。前輪が先に滑り、離せば収まる側へ寄せる。
constexpr float kRearGrip = 1.03f;
// 後輪を止めたときの摩擦の割合。
constexpr float kLockedGrip = 0.62f;
// 駆動力の上限（N。出力 120 kW のとき。出力に比例させ、重い車ほど出足が鈍るようにする）と、
// ブレーキ力の上限（N。質量 1300 kg のとき。よく食いつくタイヤでは、そのぶん強く効かせる）、ブレーキの前輪の割合。
constexpr float kReferencePower = 120000.0f;
constexpr float kMaxDrive = 6800.0f, kMaxBrake = 13500.0f, kFrontBrake = 0.62f;
constexpr float kReverseSpeed = 9.0f;  // 後退の速さの上限（m/s）
// 転がり抵抗とエンジンブレーキ（重さに対する割合）。
constexpr float kRolling = 0.013f, kEngineBrake = 0.045f;
// 前輪の切れる角度（ラジアン）と、ハンドルを切る・戻す速さ（いっぱいまでの割合 / 秒）。
constexpr float kMaxSteer = 0.6f, kSteerRate = 2.6f, kSteerReturn = 4.5f;
// キーで切るときの、速さによる遅れ。この速さ（m/s）で、切る速さが半分になる。横滑り防止装置が働く車は、速く切れる。
constexpr float kKeySteerSpeed = 32.0f, kAssistedKeySteerSpeed = 60.0f;
// 速いときの切れ角の余裕（ラジアン）。タイヤの力がいちばん出る横すべりは約 0.19。横滑り防止装置が働く車では、
// 切り始めの効きを良くするために広げる。装置の無い車で広げると、切り返しで後ろが流れて戻らない。
constexpr float kSteerMargin = 0.07f, kAssistedSteerMargin = 0.07f;
// 横滑り防止装置。働き始める速さ（m/s）、見逃す向きの回りすぎ（ラジアン / 秒）と車体の横滑り（ラジアン）、それぞれの効かせ方、
// 1 輪に掛けるブレーキの上限（その車輪の摩擦に対する割合）。
constexpr float kStabilitySpeed = 6.0f, kYawSlack = 0.08f, kSlideSlack = 0.05f;
constexpr float kYawGain = 2.5f, kSlideGain = 6.0f, kStabilityBrake = 0.7f;
// 後退へ切り替わる速さ（m/s）と、止まったとみなす速さ。
constexpr float kReverseBelow = 0.6f, kStopped = 0.12f;
// 壁との当たり。跳ね返りの割合と、こすれる摩擦。
constexpr float kBounce = 0.12f, kScrape = 0.25f;

// 車体を覆う縦の円柱（車の座標の位置と半径）。角は小さい円柱で埋める。
struct Bumper {
    float x, z, radius;
};
std::array<Bumper, 8> Bumpers(const CarShape& shape) {
    constexpr float kCorner = 0.36f;
    const float end = shape.halfWidth - 0.04f, middle = shape.halfWidth - 0.02f, side = shape.halfWidth - kCorner;
    const float front = shape.frontZ - 0.02f, rear = shape.rearZ + 0.02f;
    return {{{0.0f, front - end, end},
             {0.0f, 0.45f, middle},
             {0.0f, -0.45f, middle},
             {0.0f, rear + end, end},
             {side, front - kCorner - 0.01f, kCorner},
             {-side, front - kCorner - 0.01f, kCorner},
             {side, rear + kCorner - 0.01f, kCorner},
             {-side, rear + kCorner - 0.01f, kCorner}}};
}
// ひっくり返ったときに地面で支える、車体の点。
std::array<XMFLOAT3, 10> HullPoints(const CarShape& shape) {
    const float x = shape.halfWidth - 0.08f, front = shape.frontZ - 0.25f, rear = shape.rearZ + 0.15f, top = shape.height - 0.02f, middle = shape.halfWidth - 0.03f;
    const float floor = shape.suspension.floor;
    return {{{x, floor, front}, {-x, floor, front}, {x, floor, rear}, {-x, floor, rear},
             {0.55f, top, shape.seat.z + 0.5f}, {-0.55f, top, shape.seat.z + 0.5f}, {0.55f, top, shape.seat.z - 0.8f}, {-0.55f, top, shape.seat.z - 0.8f},
             {middle, 0.8f, 0.0f}, {-middle, 0.8f, 0.0f}}};
}

// 重心（車の座標）。
XMFLOAT3 CenterOf(const CarShape& shape) { return {0.0f, shape.suspension.center, kCenterZ}; }

// 車輪の付く所（車の座標。基準の高さでの、車輪の中心）。左前・右前・左後・右後。左が +X。
XMFLOAT3 WheelMount(const CarShape& shape, int wheel) {
    return {(wheel % 2 == 0) ? shape.wheelX : -shape.wheelX, shape.wheelRadius, (wheel < 2) ? shape.wheelBase * 0.5f : -shape.wheelBase * 0.5f};
}

XMVECTOR Load(const XMFLOAT3& v) { return XMLoadFloat3(&v); }
XMFLOAT3 Store(FXMVECTOR v) {
    XMFLOAT3 out;
    XMStoreFloat3(&out, v);
    return out;
}
float Dot(FXMVECTOR a, FXMVECTOR b) { return XMVectorGetX(XMVector3Dot(a, b)); }

// 横すべりの角度（ラジアン）に対する、横の力の割合（-1〜1）。小さいうちは比例し、最大を過ぎると少し下がる。
float TireCurve(float slip) { return std::sin(kTireShape * std::atan(kTireStiffness * slip)); }

// 0 から slack までは見逃し、超えた分だけを返す。
float Beyond(float value, float slack) { return std::copysign(std::max(std::abs(value) - slack, 0.0f), value); }

float Approach(float value, float target, float step) { return value + std::clamp(target - value, -step, step); }

}  // namespace

float Vehicle::Heading() const {
    const XMFLOAT3 forward = Store(XMVector3Rotate(XMVectorSet(0, 0, 1, 0), XMLoadFloat4(&m_state.rotation)));
    return std::atan2(forward.x, forward.z);
}

float Vehicle::Upright() const {
    return XMVectorGetY(XMVector3Rotate(XMVectorSet(0, 1, 0, 0), XMLoadFloat4(&m_state.rotation)));
}

float Vehicle::ForwardSpeed() const {
    return Dot(Load(m_state.velocity), XMVector3Rotate(XMVectorSet(0, 0, 1, 0), XMLoadFloat4(&m_state.rotation)));
}

float Vehicle::SideSpeed() const {
    return Dot(Load(m_state.velocity), XMVector3Rotate(XMVectorSet(-1, 0, 0, 0), XMLoadFloat4(&m_state.rotation)));
}

int Vehicle::WheelsOnGround() const { return static_cast<int>(std::count(m_grounded.begin(), m_grounded.end(), true)); }

void Vehicle::Place(float x, float y, float z, float heading, const Surroundings& world) {
    // 4 輪の下の高さから、地面の傾きを求めて沿わせる（急な斜面に水平に置くと、山側がめり込んで跳ね上がる）。
    constexpr float kReach = 4.0f;  // 上下に面を探す範囲（m）
    const XMVECTOR ahead = XMVectorSet(std::sin(heading), 0.0f, std::cos(heading), 0.0f);
    const XMVECTOR left = XMVectorSet(std::cos(heading), 0.0f, -std::sin(heading), 0.0f);
    std::array<float, 4> ground{};
    for (int i = 0; i < 4; ++i) {
        const XMFLOAT3 mount = WheelMount(*shape, i);
        const XMFLOAT3 at = Store(XMVectorAdd(XMVectorScale(left, mount.x), XMVectorScale(ahead, mount.z)));
        float h = 0.0f;
        ground[static_cast<size_t>(i)] = (world.height && world.height(x + at.x, z + at.z, y - kReach, y + kReach, h)) ? h : y;
    }
    const float rise = (ground[0] + ground[1] - ground[2] - ground[3]) * 0.5f / shape->wheelBase;
    const float bank = (ground[0] + ground[2] - ground[1] - ground[3]) * 0.25f / shape->wheelX;
    const XMVECTOR forward = XMVector3Normalize(XMVectorSetY(ahead, rise));
    const XMVECTOR up = XMVector3Normalize(XMVector3Cross(forward, XMVectorSetY(left, bank)));
    const XMMATRIX rotation(XMVector3Cross(up, forward), up, forward, XMVectorSet(0, 0, 0, 1));
    m_state = {};
    XMStoreFloat4(&m_state.rotation, XMQuaternionNormalize(XMQuaternionRotationMatrix(rotation)));
    const XMFLOAT3 center = Store(XMVector3Rotate(Load(CenterOf(*shape)), XMLoadFloat4(&m_state.rotation)));
    m_state.position = {x + center.x, (ground[0] + ground[1] + ground[2] + ground[3]) * 0.25f + center.y + 0.03f, z + center.z};
    m_previous = m_state;
    m_steer = m_leftover = m_impact = 0.0f;
    m_grounded = {};
    m_braking = m_reversing = false;
    m_stability = 0.0f;
}

void Vehicle::Settle(const Surroundings& world) {
    const XMFLOAT3 heart = CenterOf(*shape);
    constexpr int kLongest = 240;  // 2 秒
    m_previous = m_state;
    m_leftover = 0.0f;
    const XMFLOAT3 start = Position();
    const float heading = Heading();
    // 落ち着くまでは、坂を壁とみなして押し出さない。
    const Surroundings ground{world.height, {}};
    for (int i = 0; i < kLongest; ++i) {
        Step({}, ground);
        // 傾きと高さだけを落ち着かせる。坂では、水平に置いた車が着地で流れるので、位置と向きは留める。
        const XMVECTOR back = XMQuaternionRotationAxis(XMVectorSet(0, 1, 0, 0), std::remainder(heading - Heading(), 2.0f * kPi));
        XMStoreFloat4(&m_state.rotation, XMQuaternionNormalize(XMQuaternionMultiply(XMLoadFloat4(&m_state.rotation), back)));
        const XMFLOAT3 arm = Store(XMVector3Rotate(Load(heart), XMLoadFloat4(&m_state.rotation)));
        m_state.position.x = start.x + arm.x;
        m_state.position.z = start.z + arm.z;
        m_state.velocity.x = m_state.velocity.z = 0.0f;
        const float moving = XMVectorGetX(XMVector3Length(Load(m_state.velocity))) + XMVectorGetX(XMVector3Length(Load(m_state.spin)));
        if (i > 30 && moving < 0.002f) break;
    }
    m_state.velocity = m_state.spin = {0.0f, 0.0f, 0.0f};
    m_previous = m_state;
    m_impact = 0.0f;
}

void Vehicle::Recover(const Surroundings& world) {
    const XMFLOAT3 at = Position();
    Place(at.x, at.y + 0.3f, at.z, Heading(), world);
}

void Vehicle::Advance(float deltaSeconds, const DriveInput& input, const Surroundings& world) {
    m_impact = 0.0f;
    m_leftover += std::clamp(deltaSeconds, 0.0f, 0.1f);
    while (m_leftover >= kStep) {
        m_leftover -= kStep;
        Step(input, world);
    }
}

float Vehicle::TopSpeed() const { return std::cbrt(tuning.power / shape->drag); }

float Vehicle::SteerLimit(float speed) const {
    // すべる路面では広げない（グリップ 1 で全部、0.5 で無し）。
    const float margin = kSteerMargin + (tuning.stability ? kAssistedSteerMargin * std::clamp(2.0f * tuning.grip - 1.0f, 0.0f, 1.0f) : 0.0f);
    const float turnable = std::atan(shape->wheelBase * 0.9f * tuning.grip * kGravity / std::max(speed * speed, 1.0f));
    return std::min(kMaxSteer, turnable + margin);
}

void Vehicle::Step(const DriveInput& input, const Surroundings& world) {
    const XMFLOAT3 heart = CenterOf(*shape);
    m_previous = m_state;
    const float dt = kStep;
    const float mass = std::max(tuning.mass, 100.0f);
    const float massScale = mass / kReferenceMass;

    const XMVECTOR rotation = XMLoadFloat4(&m_state.rotation);
    const XMVECTOR up = XMVector3Rotate(XMVectorSet(0, 1, 0, 0), rotation);
    const XMVECTOR forward = XMVector3Rotate(XMVectorSet(0, 0, 1, 0), rotation);
    const XMVECTOR right = XMVector3Rotate(XMVectorSet(-1, 0, 0, 0), rotation);
    const XMVECTOR position = Load(m_state.position);
    XMVECTOR velocity = Load(m_state.velocity);
    XMVECTOR spin = Load(m_state.spin);
    const float speed = Dot(velocity, forward);
    const Suspension& legs = shape->suspension;
    const float upY = XMVectorGetY(up);

    // --- 操作 ---
    const float throttle = std::clamp(input.throttle, -1.0f, 1.0f);
    // 進んでいる向きと逆へ入れたらブレーキ。ほぼ止まってから、その向きへ走り出す。
    if (throttle < 0.0f && speed < kReverseBelow) m_reversing = true;
    if (throttle > 0.0f && speed > -kReverseBelow) m_reversing = false;
    const float gear = m_reversing ? -1.0f : 1.0f;
    float drive = std::max(throttle * gear, 0.0f);
    const float brake = std::max(-throttle * gear, 0.0f);
    m_braking = brake > 0.0f;
    if (m_reversing && speed < -kReverseSpeed) drive = 0.0f;
    const float target = std::clamp(input.steer, -1.0f, 1.0f);
    const bool returning = std::abs(target) < std::abs(m_steer) || target * m_steer < 0.0f;
    const float keySpeed = tuning.stability ? kAssistedKeySteerSpeed : kKeySteerSpeed;
    const float slower = input.keys ? 1.0f / (1.0f + std::max(speed, 0.0f) / keySpeed) : 1.0f;
    m_steer = Approach(m_steer, target, (returning ? kSteerReturn : kSteerRate * slower) * dt);
    m_state.steer = m_steer * SteerLimit(speed);

    // --- サスペンション ---
    std::array<float, 4> load{};
    std::array<float, 4> compression{};
    for (int i = 0; i < 4; ++i) {
        // 基準の高さでの車輪の中心から見た、地面の高さ。車輪の丸みに沿って前後を何点か調べ、段の角をなめらかに乗り越える。
        const XMFLOAT3 mount = WheelMount(*shape, i);
        const XMFLOAT3 local{mount.x - heart.x, mount.y - heart.y, mount.z - heart.z};
        const XMVECTOR center = XMVectorAdd(position, XMVector3Rotate(Load(local), rotation));
        const XMFLOAT3 at = Store(center);
        const XMFLOAT3 along = Store(XMVector3Normalize(XMVectorSetY(forward, 0.0f)));
        float raise = -FLT_MAX;  // 車輪の中心が居られる一番低い高さ
        if (upY > 0.3f && world.height) {
            for (int s = -3; s <= 3; ++s) {
                const float d = shape->wheelRadius * 0.3f * static_cast<float>(s);
                float h = 0.0f;
                const float reach = std::sqrt(shape->wheelRadius * shape->wheelRadius - d * d);
                const float low = at.y - shape->wheelRadius - legs.droop - 0.1f, high = at.y - shape->wheelRadius + legs.climb;
                if (world.height(at.x + along.x * d, at.z + along.z * d, low, high, h)) raise = std::max(raise, h + reach);
            }
        }
        const float before = m_state.travel[i];
        const float travel = (raise == -FLT_MAX) ? -legs.droop : (raise - at.y) / upY;
        m_grounded[i] = travel > -legs.droop;
        compression[i] = std::clamp(travel, -legs.droop, 0.3f);
        if (m_grounded[i]) {
            const float rate = std::clamp((compression[i] - before) / dt, -kDamperLimit, kDamperLimit);
            const float still = mass * kGravity * ((i < 2) ? 0.5f + heart.z / shape->wheelBase : 0.5f - heart.z / shape->wheelBase) * 0.5f;
            load[i] = still + (legs.spring * compression[i] + legs.damper * rate) * massScale;
            if (compression[i] > legs.bump) load[i] += kBumpSpring * massScale * (compression[i] - legs.bump);
        }
        m_state.travel[i] = std::min(compression[i], legs.bump + 0.03f);
    }
    for (int axle = 0; axle < 2; ++axle) {
        const int left = axle * 2, other = left + 1;
        const float twist = legs.antiRoll * massScale * (compression[left] - compression[other]);
        if (m_grounded[left]) load[left] += twist;
        if (m_grounded[other]) load[other] -= twist;
    }

    XMVECTOR force = XMVectorSet(0.0f, -mass * kGravity, 0.0f, 0.0f);
    XMVECTOR torque = XMVectorZero();
    const auto apply = [&](FXMVECTOR f, FXMVECTOR arm) {
        force = XMVectorAdd(force, f);
        torque = XMVectorAdd(torque, XMVector3Cross(arm, f));
    };

    // --- タイヤ ---
    const int grounded = WheelsOnGround();
    // 横滑り防止装置。ハンドルの角度から求めた曲がり方より回りすぎたら外側の前輪、足りなければ内側の後輪にブレーキを掛け、
    // エンジンの力も絞る。わざと滑らせるサイドブレーキの間は働かない。
    std::array<float, 4> correction{};
    m_stability = 0.0f;
    if (tuning.stability && !input.handbrake && speed > kStabilitySpeed && grounded >= 3) {
        const float yaw = -Dot(spin, up);  // 右へ回るのが正
        const float reach = 0.95f * tuning.grip * kGravity / speed;
        const float wanted = std::clamp(speed * std::tan(m_state.steer) / shape->wheelBase, -reach, reach);
        const float sliding = std::atan2(Dot(velocity, right), speed);
        const float turn = std::clamp(kSlideGain * Beyond(sliding, kSlideSlack) - kYawGain * Beyond(yaw - wanted, kYawSlack), -1.0f, 1.0f);
        const bool spinning = turn * yaw < 0.0f;
        const int side = (turn > 0.0f) ? 1 : 0;  // 回したい側の車輪
        m_stability = std::abs(turn);
        correction[static_cast<size_t>(side)] = spinning ? m_stability : 0.0f;
        correction[static_cast<size_t>(side + 2)] = spinning ? 0.0f : m_stability * 0.5f;
        drive *= 1.0f - m_stability;
    }
    const bool hold = throttle == 0.0f && std::abs(speed) < 0.6f;  // 離していれば、坂でも止まっている
    const float available = (drive > 0.0f)
                                ? std::min(shape->pull * kMaxDrive * tuning.power / kReferencePower, tuning.power / std::max(std::abs(speed), 1.0f)) * drive * gear
                                : 0.0f;
    float pressed = 0.0f;
    for (int i = 0; i < 4; ++i) pressed += m_grounded[i] ? std::max(load[i], 0.0f) : 0.0f;
    for (int i = 0; i < 4; ++i) {
        const float normal = std::max(load[i], 0.0f);
        const XMFLOAT3 mount = WheelMount(*shape, i);
        const XMFLOAT3 local{mount.x - heart.x, m_state.travel[i] - heart.y, mount.z - heart.z};
        const XMVECTOR contact = XMVector3Rotate(Load(local), rotation);
        const float angle = (i < 2) ? m_state.steer : 0.0f;
        const XMVECTOR ahead = XMVectorAdd(XMVectorScale(forward, std::cos(angle)), XMVectorScale(right, std::sin(angle)));
        const XMVECTOR side = XMVectorSubtract(XMVectorScale(right, std::cos(angle)), XMVectorScale(forward, std::sin(angle)));
        const XMVECTOR contactVelocity = XMVectorAdd(velocity, XMVector3Cross(spin, contact));
        const float vx = Dot(contactVelocity, ahead), vy = Dot(contactVelocity, side);
        const bool locked = input.handbrake && i >= 2;
        // 車輪の回転（見た目）。
        if (!locked) m_state.roll[i] = std::remainder(m_state.roll[i] + vx / shape->wheelRadius * dt, 2.0f * kPi);
        if (!m_grounded[i] || normal <= 0.0f) continue;
        apply(XMVectorScale(up, normal), contact);

        // 1 刻みで消せる速さの分を上限にする（止まるところで行き過ぎて震えない）。
        const float stopping = mass * 0.25f / dt;
        const float limit = tuning.grip * normal * ((i >= 2) ? kRearGrip : 1.0f);
        float fx = 0.0f, fy = 0.0f;
        if (locked) {
            const float sliding = std::hypot(vx, vy);
            const float amount = std::min(limit * kLockedGrip, stopping * sliding * 0.6f);
            if (sliding > 1.0e-4f) {
                fx = -vx / sliding * amount;
                fy = -vy / sliding * amount;
            }
        } else {
            const float slip = std::atan2(vy, std::abs(vx) + 0.4f);
            fy = -limit * TireCurve(slip);
            fy = std::clamp(fy, -stopping * 0.5f * std::abs(vy), stopping * 0.5f * std::abs(vy));
            // 前後の力は、横の力の残りの中で出す（空転と、車輪が止まるのを防ぐ装置があるのと同じ）。
            // 防止装置のブレーキは横の力より優先し、その車輪の横の力を減らす。
            const float corrected = std::min(correction[static_cast<size_t>(i)] * kStabilityBrake * limit, stopping * std::abs(vx) * 0.6f);
            const float sideways = std::sqrt(limit * limit - corrected * corrected);
            fy = std::clamp(fy, -sideways, sideways);
            const float room = std::sqrt(std::max(limit * limit - fy * fy, 0.04f * limit * limit));
            float resist = (kRolling + ((drive > 0.0f) ? 0.0f : kEngineBrake)) * normal;
            resist += brake * kMaxBrake * massScale * std::max(tuning.grip, 1.0f) * ((i < 2) ? kFrontBrake : 1.0f - kFrontBrake) * 0.5f;
            if (hold) resist = limit;
            // 駆動力は、地面に着いている車輪へ、押し付ける力に応じて分ける。浮いた車輪で空回りしない。
            const float share = normal / std::max(pressed, 1.0f);
            fx = available * share - std::copysign(std::min(resist, stopping * std::abs(vx) * 0.6f), vx);
            fx = std::clamp(fx, -room, room);
            // 踏んでいるブレーキのほうが強ければ、それを使う。
            if (corrected > 0.0f && fx * std::copysign(1.0f, vx) > -corrected) fx = -std::copysign(corrected, vx);
        }
        const XMVECTOR arm = XMVectorAdd(contact, XMVectorScale(up, kForceHeight));
        apply(XMVectorAdd(XMVectorScale(ahead, fx), XMVectorScale(side, fy)), arm);
    }
    // 空気抵抗。
    const float airSpeed = XMVectorGetX(XMVector3Length(velocity));
    force = XMVectorSubtract(force, XMVectorScale(velocity, shape->drag * airSpeed));

    // --- 車体が地面へ当たる（ひっくり返った、段から落ちた） ---
    if (world.height) {
        for (const XMFLOAT3& point : HullPoints(*shape)) {
            const XMVECTOR arm = XMVector3Rotate(XMVectorSet(point.x - heart.x, point.y - heart.y, point.z - heart.z, 0), rotation);
            const XMFLOAT3 at = Store(XMVectorAdd(position, arm));
            float h = 0.0f;
            if (!world.height(at.x, at.z, at.y, at.y + 0.5f, h)) continue;
            const XMVECTOR v = XMVectorAdd(velocity, XMVector3Cross(spin, arm));
            const float push = std::max(70000.0f * massScale * (h - at.y) - 6000.0f * massScale * XMVectorGetY(v), 0.0f);
            const XMVECTOR flat = XMVectorSetY(v, 0.0f);
            const float sliding = XMVectorGetX(XMVector3Length(flat));
            const float drag = std::min(0.5f * push, mass * 0.1f / dt * sliding) / std::max(sliding, 1.0e-4f);
            apply(XMVectorSubtract(XMVectorSet(0.0f, push, 0.0f, 0.0f), XMVectorScale(flat, drag)), arm);
        }
    }

    // --- 進める（速度を先に更新してから、位置を動かす） ---
    velocity = XMVectorAdd(velocity, XMVectorScale(force, dt / mass));
    XMVECTOR localTorque = XMVector3InverseRotate(torque, rotation);
    localTorque = XMVectorDivide(localTorque, XMVectorScale(XMVectorSet(kInertia.x, kInertia.y, kInertia.z, 1.0f), massScale));
    spin = XMVectorAdd(spin, XMVectorScale(XMVector3Rotate(localTorque, rotation), dt));
    spin = XMVectorScale(spin, std::exp(-0.25f * dt));
    // 離して止まりかけたら、完全に止める（ゆっくりずり落ちない）。
    if (hold && grounded == 4 && std::hypot(XMVectorGetX(velocity), XMVectorGetZ(velocity)) < kStopped) {
        velocity = XMVectorSet(0.0f, XMVectorGetY(velocity), 0.0f, 0.0f);
        spin = XMVectorSetY(spin, 0.0f);
    }
    XMVECTOR turned = rotation;
    if (const float rate = XMVectorGetX(XMVector3Length(spin)); rate > 1.0e-6f) {
        turned = XMQuaternionMultiply(rotation, XMQuaternionRotationAxis(spin, rate * dt));
    }
    XMStoreFloat4(&m_state.rotation, XMQuaternionNormalize(turned));
    m_state.velocity = Store(velocity);
    m_state.spin = Store(spin);
    m_state.position = Store(XMVectorAdd(position, XMVectorScale(velocity, dt)));
    CollideWithWalls(world);
}

void Vehicle::CollideWithWalls(const Surroundings& world) {
    const XMFLOAT3 heart = CenterOf(*shape);
    if (!world.push) return;
    const float climb = shape->suspension.climb;
    const float mass = std::max(tuning.mass, 100.0f);
    const float yawInertia = kInertia.y * mass / kReferenceMass;
    const XMVECTOR rotation = XMLoadFloat4(&m_state.rotation);
    const XMFLOAT3 before = m_state.position;
    // 坂では、円柱の上り側の端が地面に触れないように、傾きのぶん下の端を上げる。
    const float upY = std::max(Upright(), 0.5f);
    const float lean = std::sqrt(1.0f - std::min(upY * upY, 1.0f)) / upY;
    bool stuck = false, touched = false;
    for (const Bumper& bumper : Bumpers(*shape)) {
        const XMFLOAT3 arm = Store(XMVector3Rotate(XMVectorSet(bumper.x - heart.x, climb - heart.y, bumper.z - heart.z, 0), rotation));
        const float centerX = m_state.position.x + arm.x, centerZ = m_state.position.z + arm.z;
        const float low = m_state.position.y + arm.y + bumper.radius * lean;
        float x = centerX, z = centerZ;
        bool moved = false;
        if (!world.push(x, z, bumper.radius, low, low + (shape->height - climb) * 0.85f, moved)) stuck = true;
        if (!moved) continue;
        const float dx = x - centerX, dz = z - centerZ;
        const float depth = std::hypot(dx, dz);
        if (depth < 1.0e-5f) continue;
        touched = true;
        m_state.position.x += dx;
        m_state.position.z += dz;
        // 押し出された向きが壁の法線。当たった点の速さのうち、壁へ向かう分を消す（向きの回転だけに効かせ、傾けない）。
        const float nx = dx / depth, nz = dz / depth;
        const float rx = arm.x - nx * bumper.radius, rz = arm.z - nz * bumper.radius;
        const float vx = m_state.velocity.x + m_state.spin.y * rz, vz = m_state.velocity.z - m_state.spin.y * rx;
        const float into = vx * nx + vz * nz;
        if (into >= 0.0f) continue;
        const float turn = rz * nx - rx * nz;  // 上向きの軸まわりの腕
        const float impulse = -(1.0f + kBounce) * into / (1.0f / mass + turn * turn / yawInertia);
        const float tx = -nz, tz = nx;
        const float along = vx * tx + vz * tz;
        const float scrapeTurn = rz * tx - rx * tz;
        const float scrape = -std::copysign(
            std::min(kScrape * impulse, std::abs(along) / (1.0f / mass + scrapeTurn * scrapeTurn / yawInertia)), along);
        m_state.velocity.x += (nx * impulse + tx * scrape) / mass;
        m_state.velocity.z += (nz * impulse + tz * scrape) / mass;
        m_state.spin.y += (turn * impulse + scrapeTurn * scrape) / yawInertia;
        m_impact = std::max(m_impact, -into);
    }
    // 両側から挟まれて出られない。食い込まないように、動く前へ戻して止める。
    if (stuck && touched) {
        m_state.position.x = before.x - m_state.velocity.x * kStep;
        m_state.position.z = before.z - m_state.velocity.z * kStep;
        m_state.velocity.x *= 0.5f;
        m_state.velocity.z *= 0.5f;
        m_state.spin.y *= 0.5f;
    }
}

Vehicle::State Vehicle::Blend(const State& a, const State& b, float t) {
    State out = b;
    XMStoreFloat3(&out.position, XMVectorLerp(XMLoadFloat3(&a.position), XMLoadFloat3(&b.position), t));
    XMStoreFloat4(&out.rotation, XMQuaternionSlerp(XMLoadFloat4(&a.rotation), XMLoadFloat4(&b.rotation), t));
    for (size_t i = 0; i < 4; ++i) {
        out.travel[i] = std::lerp(a.travel[i], b.travel[i], t);
        out.roll[i] = a.roll[i] + std::remainder(b.roll[i] - a.roll[i], 2.0f * kPi) * t;
    }
    out.steer = std::lerp(a.steer, b.steer, t);
    return out;
}

XMFLOAT3 Vehicle::Position() const {
    const XMFLOAT3 heart = CenterOf(*shape);
    const State state = Blend(m_previous, m_state, m_leftover / kStep);
    return Store(XMVectorSubtract(Load(state.position), XMVector3Rotate(Load(heart), XMLoadFloat4(&state.rotation))));
}

VehiclePose Vehicle::Pose() const {
    const XMFLOAT3 heart = CenterOf(*shape);
    const State state = Blend(m_previous, m_state, m_leftover / kStep);
    const XMMATRIX body = XMMatrixMultiply(
        XMMatrixTranslation(-heart.x, -heart.y, -heart.z),
        XMMatrixMultiply(XMMatrixRotationQuaternion(XMLoadFloat4(&state.rotation)),
                         XMMatrixTranslation(state.position.x, state.position.y, state.position.z)));
    VehiclePose pose;
    pose.steerAngle = state.steer;
    XMStoreFloat4x4(&pose.body, body);
    for (int i = 0; i < 4; ++i) {
        const XMFLOAT3 mount = WheelMount(*shape, i);
        // 右の車輪は、外側（+X）が車の右（-X）を向くように裏返す。
        XMMATRIX wheel = (i % 2 == 0) ? XMMatrixIdentity() : XMMatrixRotationY(kPi);
        wheel = XMMatrixMultiply(wheel, XMMatrixRotationX(state.roll[static_cast<size_t>(i)]));
        if (i < 2) wheel = XMMatrixMultiply(wheel, XMMatrixRotationY(-state.steer));
        wheel = XMMatrixMultiply(wheel, XMMatrixTranslation(mount.x, mount.y + state.travel[static_cast<size_t>(i)], mount.z));
        XMStoreFloat4x4(&pose.wheels[static_cast<size_t>(i)], XMMatrixMultiply(wheel, body));
    }
    return pose;
}

}  // namespace tg::vehicle
