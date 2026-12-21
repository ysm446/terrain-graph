#pragma once

#include "renderer/MeshData.h"

#include <DirectXMath.h>

#include <array>
#include <cstdint>

// 歩行モードの人形（身長 1.8 m）。
//
// **関節の位置だけで姿勢を表す。** パーツ（剛体）は 2 つの関節を結ぶ骨に 1 つずつ付き、
// 骨の向きからパーツの行列を作る。スキンもボーンのウェイトも持たないので、脚の IK は
// 「膝と足首の位置を決める」だけで済む（歩行サイクルと IK はこの関節を動かす形で足す）。
//
// 人形の座標系は右手系 Y-up。原点は両足の間の地面、+Z が正面、+X が左。
namespace tg::character {

enum class Joint : uint32_t {
    Pelvis,    // 背骨の付け根（股関節の高さ）
    Waist,
    NeckBase,
    HeadBase,
    HeadTop,
    // ここから左右。左が先で、右は kSideJointCount だけ後ろ。
    ShoulderL, ElbowL, WristL, HandTipL, HipL, KneeL, AnkleL, HeelL, ToeL,
    ShoulderR, ElbowR, WristR, HandTipR, HipR, KneeR, AnkleR, HeelR, ToeR,
    Count,
};
inline constexpr size_t kJointCount = static_cast<size_t>(Joint::Count);
inline constexpr size_t kSideJointCount = 9;

// 剛体のパーツ。Character.hlsl の parts[] の添字（頂点の uv.x に入れる）。
enum class Part : uint32_t {
    Pelvis, Torso, Neck, Head,
    UpperArmL, ForearmL, HandL, ThighL, ShinL, FootL,
    UpperArmR, ForearmR, HandR, ThighR, ShinR, FootR,
    Count,
};
inline constexpr size_t kPartCount = static_cast<size_t>(Part::Count);

// 寸法（m）。脚の IK が使う。
inline constexpr float kHeight = 1.80f;
inline constexpr float kThighLength = 0.44f;
inline constexpr float kShinLength = 0.42f;
inline constexpr float kAnkleHeight = 0.08f;
// 目の高さ（三人称カメラの軸にする高さの目安）。
inline constexpr float kEyeHeight = 1.68f;

// 姿勢。関節の位置（人形の座標系）と、パーツのねじれを決める向き。
struct Pose {
    std::array<DirectX::XMFLOAT3, kJointCount> joints;
    // パーツのローカル +Z を寄せる向き（人形の座標系。骨に直交する成分だけが効く）。直立では、足は上、ほかは正面。
    // 骨の向きだけでは決まらない回り方（骨盤と胸のひねり、足の裏の横の傾き）をここで表す。
    std::array<DirectX::XMFLOAT3, kPartCount> hints;
};

// 直立の姿勢。
Pose RestPose();

// 全パーツを 1 つにまとめたメッシュ。頂点はパーツのローカル座標（骨の根元が原点、骨が +Y）で、
// uv.x にパーツの番号、uv.y に色の区別（0 = 体、1 = 関節）を入れる。
renderer::MeshData BuildMesh();

// パーツの行列（パーツのローカル → ワールド）。root は人形の座標系 → ワールド。
// どれも回転と平行移動だけ（拡大を含まない）。
std::array<DirectX::XMFLOAT4X4, kPartCount> PartTransforms(const Pose& pose, DirectX::FXMMATRIX root);

}  // namespace tg::character
