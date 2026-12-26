#pragma once

#include <DirectXMath.h>

// 車の形の寸法。物理（Vehicle）、乗り降り（Boarding）、運転者の目が、同じ表を見る。
// assets/vehicles の形と揃える。いまはオフロード車（車高の高い 2 ドア）の 1 つだけ。
//
// 座標は車の座標（m。原点が前後の車軸の真ん中の地面、+Z が前、+Y が上、右が -X）。運転席は右。
namespace tg::vehicle {

// サスペンションと、床下。ばねとダンパーは、質量 1300 kg のときの 1 輪ぶん（重さに比例させる）。
struct Suspension {
    float spring = 32000.0f, damper = 3400.0f;  // N/m、N s/m
    float bump = 0.09f, droop = 0.11f;          // 縮み・伸びの限り（m）
    float antiRoll = 9000.0f;                   // 左右をつなぐばね（N/m）。強いほど傾かず、弱いほど左右が別々に動く
    float climb = 0.30f;                        // 車輪がそのまま乗り越えられる段の高さ（m）。これより高い所は、壁として車体が止まる
    float center = 0.50f;                       // 重心の高さ（m）
    float floor = 0.20f;                        // 前後の下の角の高さ（m）
};

struct CarShape {
    const char* model;  // 形の名前（assets/vehicles のファイル名の頭）

    float wheelBase;    // 前後の車軸の間
    float wheelX;       // 左右の車輪の、中心からの距離
    float wheelRadius;
    float frontZ, rearZ;  // 車体の前後の端
    float halfWidth, height;

    float hingeX, hingeZ;  // ドアの蝶番の軸
    float doorLength;
    float doorOpen;        // 開ききった角度（ラジアン）
    DirectX::XMFLOAT3 outerHandle, innerHandle;  // 右のドアの取っ手（閉じた所）

    DirectX::XMFLOAT3 steeringWheel;             // ハンドルの中心
    float steeringTilt, steeringRadius;
    DirectX::XMFLOAT3 seat;                      // 座ったときの骨盤
    float recline;                               // 上体の傾き（ラジアン）
    float pedalY, pedalZ;                        // 床の上の足首

    DirectX::XMFLOAT3 headlight;                 // 前照灯（左）
    DirectX::XMFLOAT3 driverEye;                 // 運転席の視点

    Suspension suspension;
    float drag = 0.42f;     // 空気抵抗（N / (m/s)²）
    float pull = 1.0f;      // 低いギアの強さ（出力から決まる駆動力の上限への倍率）
};

const CarShape& OffroadShape();

}  // namespace tg::vehicle
