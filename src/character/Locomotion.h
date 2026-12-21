#pragma once

#include "character/Mannequin.h"
#include "character/WalkController.h"

#include <DirectXMath.h>

// 歩行モードの人形の歩容（足の置き場所から全身の姿勢を組み立てる）。
//
// 再生するアニメーションは持たない。片足ずつ「接地」と「遊脚」を切り替え、
// - 接地中の足は爪先をワールドに固定する（滑らない）。
// - 遊脚は体から見た次の置き場所へ弧を描いて運び、そこの地形の高さへ下ろす。
// - 骨盤の高さは、接地している脚が届く範囲で決める（踏み出した直後と蹴り出す直前に沈む）。
// - 脚は 2 ボーン IK（股関節と足首の位置から膝を余弦定理で決める）。
// 歩きと走りは同じ仕組みで、速さに応じて歩幅・歩調・接地の割合（走りでは両足が離れる）を連続に変える。
// 登りでは歩幅が縮んで前の膝が高く上がり、下りでは後ろの膝を曲げて受ける。どれも置き場所と IK の結果。
// 上半身は、速さと傾斜で前へ傾け、骨盤と肩を逆へひねり、肘を曲げた腕を脚と逆に振る。
// 高速移動（走りより速い）は、歩調を短距離走まで詰め、足りない分は接地した足を一定の速さで滑らせる。
// 跳んでいる間は両足を体から吊り、頂点で膝を畳み、着地で腰を沈めて受ける。
//
// UI にも D3D12 にも依存しない。
namespace tg::character {

// 体（移動の結果）。ワールド座標。
struct BodyState {
    float x = 0.0f, z = 0.0f;
    float heading = 0.0f;                        // 正面は (sin heading, 0, cos heading)
    float velocityX = 0.0f, velocityZ = 0.0f;    // 水平の速度（m/s）
    float bounce = 0.55f;                       // 歩幅に合わせた腰の上下動（0〜1）
    // 跳んでいる間（WalkController::Airborne）。足元の地面からの高さ（m）と上向きの速度（m/s）。
    float height = 0.0f, velocityY = 0.0f;
    bool airborne = false;
};

class Locomotion {
public:
    // 両足を揃えて立たせる。
    void Reset(const BodyState& body, const GroundHeight& ground);
    // 1 フレーム進めて、姿勢（人形の座標系。原点は体の真下の地面、+Z が heading）を返す。
    // 跳んでいる間の原点は、地面から body.height だけ上（WalkController の Y と同じ）。
    Pose Update(float deltaSeconds, const BodyState& body, const GroundHeight& ground);

    // 足の番号は 0 が左、1 が右。
    bool InStance(int foot) const { return m_feet[foot].stance; }
    // 爪先（ワールド）。接地中は動かない。
    DirectX::XMFLOAT3 FootTip(int foot) const { return m_feet[foot].tip; }
    // 歩容の位相（0〜1）。左足が 0 で着地する。
    float Phase() const { return m_phase; }
    // 上半身の前傾（rad。正で前）。
    float Lean() const { return m_lean; }

private:
    struct Foot {
        DirectX::XMFLOAT3 tip{};   // 爪先（踵から爪先の骨の先。足の裏から 0.035 m 上）
        float yaw = 0.0f;          // 足の向き
        float pitch = 0.0f;        // 踵の上がり（rad。正で踵が上）
        float roll = 0.0f;         // 足の裏の横の傾き（rad。正で左が高い）
        float strike = 0.0f;       // 踵からの着地で、まだ上がっている爪先の角度（rad）
        bool stance = true;
        // 遊脚の始まり。体から見た爪先（水平）、高さ、向き、踵の上がり、足の位相。
        float liftRelX = 0.0f, liftRelZ = 0.0f, liftY = 0.0f;
        float targetX = 0.0f, targetZ = 0.0f;
        float liftTravel = 0.0f, landTravel = 0.0f;
        float swingSpeed = 0.0f;
        float liftYaw = 0.0f, liftPitch = 0.0f, liftRoll = 0.0f, liftPhase = 0.0f;
    };
    Foot m_feet[2];
    float m_phase = 0.0f;
    bool m_moving = false;
    float m_lastHeading = 0.0f, m_turn = 0.0f;
    float m_grade = 0.0f, m_crossGrade = 0.0f;
    float m_balance = 0.0f, m_twist = 0.0f;
    float m_armSwing = 0.0f, m_elbow = 0.0f, m_armRun = 0.0f, m_armBias = 0.0f;
    float m_breath = 0.0f;
    // 股関節の、体の真下の地面からの高さ（m）。
    float m_hipHeight = 0.0f;
    // 上半身の前傾（rad。正で前）。
    float m_lean = 0.0f;
    // 前のフレームの、体の真下の地面の高さ（m）。段差で骨盤が跳ねないように、変わったぶんを骨盤の高さで受ける。
    float m_groundY = 0.0f;
    // 跳躍。跳んでいるか、空中の姿勢への寄り（0〜1）、上昇 / 下降（1〜-1）、着地で腰を沈める量（m）、落ちてきた速さ（m/s）。
    bool m_airborne = false;
    float m_air = 0.0f, m_airRise = 0.0f, m_landing = 0.0f, m_fallSpeed = 0.0f;
    // 踏み切ったときに前にあった足（空中で前に残す）。
    int m_airLead = 0;
    // 前のフレームの体の位置と、姿勢の原点の高さ（空中の足を体から見た位置で運ぶ）。
    float m_lastX = 0.0f, m_lastZ = 0.0f, m_originY = 0.0f;
    bool m_valid = false;
};

}  // namespace tg::character
