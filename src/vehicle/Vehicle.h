#pragma once

#include "vehicle/CarShape.h"

#include <DirectXMath.h>

#include <array>
#include <functional>

// 運転モードの車の物理。UI にも D3D12 にも依存しない。設計は docs/design/drive-mode.md。
// city-graph の同名のファイルを写したもの。
//
// - 車体は 1 つの剛体。4 輪は、それぞれの真下の地面からばねとダンパーで車体を支える（車輪の重さは持たない）。
// - タイヤの力は、横すべりの角度から求めた横の力と、駆動・ブレーキの前後の力。合わせて摩擦の円を超えない。
// - 壁は、車体を覆う縦の円柱の並びで調べ、重なったら押し出して、向かう速さを消す。
// - 描画のフレームと切り離した一定の刻み（kStep）で進め、描く位置は前後の刻みの間を補う。
//
// 座標はワールド（m、右手系、Y 上）。車の座標は、原点が前後の車軸の真ん中の地面、+Z が前、+Y が上、右が -X。
// 向き（heading）は +Z から +X へ回る角度（ラジアン）で、人形と同じ。右へ曲がると減る。
namespace tg::vehicle {

inline constexpr float kStep = 1.0f / 120.0f;

// 性能の範囲（UI と設定の読み込みで使う）。
inline constexpr float kMinPower = 30.0f, kMaxPower = 300.0f;  // kW
inline constexpr float kMinMass = 700.0f, kMaxMass = 3000.0f;  // kg
inline constexpr float kMinGrip = 0.3f, kMaxGrip = 1.6f;

// 車の性能。四輪駆動だけを扱う。
struct VehicleTuning {
    float mass = 1150.0f;    // kg
    float power = 55000.0f;  // エンジンの出力（W）
    float grip = 0.95f;      // タイヤの摩擦係数
    bool stability = true;   // 横滑り防止装置
};

// 地面と壁。TerrainContact の Height・Push を渡す。
// height は、[minY, maxY] にある面の高さ。push は、円柱（半径 radius）を壁の外へ動かし、出られなければ偽。
struct Surroundings {
    std::function<bool(float x, float z, float minY, float maxY, float& outY)> height;
    std::function<bool(float& x, float& z, float radius, float minY, float maxY, bool& moved)> push;
};

struct DriveInput {
    float throttle = 0.0f;   // 1 で前へ全開、-1 でブレーキ（止まったら後退）
    float steer = 0.0f;      // 1 で右いっぱい、-1 で左
    bool handbrake = false;  // 後輪を止める
    bool keys = false;       // steer がキーの入力（倒した量を加減できないので、速いほどゆっくり切る）
};

// 部品の行列（部品 → ワールド。行ベクトル規約）。
struct VehiclePose {
    DirectX::XMFLOAT4X4 body;                   // 車の座標 → ワールド
    std::array<DirectX::XMFLOAT4X4, 4> wheels;  // 左前・右前・左後・右後。車輪の +X が外側
    float steerAngle = 0.0f;                    // 前輪の向き（ラジアン。右が正）
};

class Vehicle {
public:
    VehicleTuning tuning;
    const CarShape* shape = &OffroadShape();  // 寸法。Place の前に決める

    // 平地での最高速（m/s）。出力と空気抵抗の釣り合う速さ。
    float TopSpeed() const;
    // その速さでの、前輪の切れる角度の上限（ラジアン）。タイヤの出せる横の力で曲がれる角度に、少しすべらせる余裕を足す。
    float SteerLimit(float speed) const;

    // 地面の上に置く。y は、足元に面が無いときの高さ。
    void Place(float x, float y, float z, float heading, const Surroundings& world);
    // 置いた直後に、ばねが落ち着いて止まるまで進める。
    void Settle(const Surroundings& world);
    // その場で、いまの向きのまま起こす（ひっくり返ったとき）。
    void Recover(const Surroundings& world);
    // deltaSeconds だけ進める（kStep に刻む。余りは次へ持ち越す）。
    void Advance(float deltaSeconds, const DriveInput& input, const Surroundings& world);
    // 1 刻みだけ進める。
    void Step(const DriveInput& input, const Surroundings& world);

    // 描く姿勢（余った時間のぶんを補ったもの）。
    VehiclePose Pose() const;
    // 補った後の、車の座標の原点。
    DirectX::XMFLOAT3 Position() const;
    DirectX::XMFLOAT3 Velocity() const { return m_state.velocity; }
    float Heading() const;
    // 前へ進む速さ（m/s。後退は負）。
    float ForwardSpeed() const;
    // 横へすべる速さ（m/s。右が正）。
    float SideSpeed() const;
    bool Braking() const { return m_braking; }
    // 横滑り防止装置が、いま効いている強さ（0〜1）。
    float StabilityControl() const { return m_stability; }
    bool Reversing() const { return m_reversing; }
    int WheelsOnGround() const;
    // 直前の衝突の強さ（消した速さ。m/s）。Advance のたびに 0 から数え直す。
    float Impact() const { return m_impact; }
    // 車体の上向き（1 で水平、負ならひっくり返っている）。
    float Upright() const;

private:
    struct State {
        DirectX::XMFLOAT3 position{0, 0, 0};     // 重心（ワールド）
        DirectX::XMFLOAT4 rotation{0, 0, 0, 1};  // 四元数
        DirectX::XMFLOAT3 velocity{0, 0, 0};
        DirectX::XMFLOAT3 spin{0, 0, 0};         // 角速度（ワールド、ラジアン / 秒）
        std::array<float, 4> travel{};           // サスペンションの縮み（m。基準の高さから、縮む側が正）
        std::array<float, 4> roll{};             // 車輪の回転（ラジアン）
        float steer = 0.0f;                      // いまの前輪の向き（ラジアン。右が正）
    };
    void CollideWithWalls(const Surroundings& world);
    static State Blend(const State& a, const State& b, float t);

    State m_state, m_previous;
    float m_steer = 0.0f;  // ハンドルの量（-1〜1。急に切れないようにならす）
    float m_leftover = 0.0f;
    std::array<bool, 4> m_grounded{};
    bool m_braking = false, m_reversing = false;
    float m_impact = 0.0f;
    float m_stability = 0.0f;
};

}  // namespace tg::vehicle
