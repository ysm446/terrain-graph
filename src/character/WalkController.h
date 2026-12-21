#pragma once

#include <functional>

// 歩行モードの人形の移動。地形の高さを読む関数だけに頼り、UI にも D3D12 にも依存しない。
//
// 座標はワールド（m）。X 東・Y 上・Z 南。向き（heading）は +Z から +X へ回る角度（ラジアン）で、
// 正面は (sin heading, 0, cos heading)。
namespace tg::character {

// 歩く・走るの速さ（m/s）。歩きは人の平地の歩行速度、走りはジョギングの目安。
inline constexpr float kWalkSpeed = 1.4f;
inline constexpr float kRunSpeed = 5.0f;
// 広い地形を確かめて回るための高速移動（人の動きではない）。
inline constexpr float kFastTravelSpeed = 30.0f;

// 登れる / 下れる傾斜の限界（勾配 = 高さ / 水平距離）。35° から遅くなり始め、40° で進めなくなる。
// 手を使う岩登りは扱わない。斜面は斜めに横切れば（進む向きの勾配が緩ければ）進める。
inline constexpr float kSlopeLimitStart = 0.700f;  // tan 35°
inline constexpr float kSlopeLimitEnd = 0.839f;    // tan 40°

enum class Gait { Walk, Run, FastTravel };

// 進む向きの勾配（登りが正）から、平地に対する速さの倍率を返す。
//
// Tobler のハイキング関数（W = 6 exp(-3.5 |勾配 + 0.05|) km/h。登山の所要時間の見積もりに広く使われる）を
// 平地の値で割ったもの。緩い下り（-5 %）で一番速く（1.19 倍）、登りも急な下りも遅くなる。
// 平地の 5.04 km/h は kWalkSpeed（1.4 m/s）と同じ。限界の傾斜から先は 0 へ落とす。
float SlopeSpeedFactor(float grade);

struct WalkInput {
    // 進みたい向き（ワールドの XZ）。長さは速度の割合。斜め入力など 1 を超えたら 1 に丸める。
    float moveX = 0.0f, moveZ = 0.0f;
    Gait gait = Gait::Walk;
    float walkSpeed = kWalkSpeed, runSpeed = kRunSpeed;
};

// 地形の高さ（ワールドの Y）を返す。
using GroundHeight = std::function<float(float x, float z)>;

class WalkController {
public:
    // 立つ場所と向きを決める。速度は 0 に戻す。
    void Place(float x, float z, float heading, const GroundHeight& ground);
    // 1 フレーム進める。halfExtent は歩ける範囲（原点中心の正方形の半分の辺。m）。
    void Update(float deltaSeconds, const WalkInput& input, const GroundHeight& ground, float halfExtent);
    // 地形が変わった（評価し直した）ときに、足元の高さだけ取り直す。
    void SnapToGround(const GroundHeight& ground);

    float X() const { return m_x; }
    float Y() const { return m_y; }
    float Z() const { return m_z; }
    float Heading() const { return m_heading; }
    // 水平の速さ（m/s）。
    float Speed() const;
    float VelocityX() const { return m_velocityX; }
    float VelocityZ() const { return m_velocityZ; }
    // 進もうとしている向きの勾配（登りが正）。止まっていれば 0。
    float Grade() const { return m_grade; }

private:
    float m_x = 0.0f, m_y = 0.0f, m_z = 0.0f;
    float m_heading = 0.0f;
    float m_velocityX = 0.0f, m_velocityZ = 0.0f;
    float m_grade = 0.0f;
};

}  // namespace tg::character
