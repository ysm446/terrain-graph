#pragma once

#include "vehicle/Vehicle.h"

#include <DirectXMath.h>

#include <cstddef>
#include <vector>

namespace tg::vehicle {

// 線に沿って車を走らせる（コースを自動で 1 周する確認に使う）。少し先の点へハンドルを向け、
// 先の曲がりのきつさに合わせて速さを落とす。
class PathPilot {
public:
    // points は水平の点の並び（ワールドの X と Z）。closed なら終わりから始まりへ続く。
    PathPilot(std::vector<DirectX::XMFLOAT2> points, bool closed, float topSpeed);
    PathPilot() = default;

    bool Empty() const { return m_points.size() < 2; }
    DriveInput Drive(const Vehicle& vehicle);
    // 始めた所から線に沿って進んだ距離（m）と、線の全長。
    float Travelled() const { return m_travelled; }
    float Length() const { return m_length; }
    // 開いた線の終わりまで来たか、閉じた線を 1 周したか。
    bool Finished() const { return m_length > 0.0f && m_travelled >= m_length - 4.0f; }
    // 車から線までの水平の距離（m）。
    float Offset() const { return m_offset; }
    // 線の始まりから distance 進んだ所。
    DirectX::XMFLOAT2 At(float distance) const;

private:
    std::vector<DirectX::XMFLOAT2> m_points;
    std::vector<float> m_distance;  // 点までの長さ
    bool m_closed = false;
    float m_topSpeed = 14.0f;
    float m_length = 0.0f;
    float m_travelled = 0.0f, m_offset = 0.0f;
    float m_start = -1.0f;  // 走り始めた所の、線の上の距離。負なら、まだ
};

}  // namespace tg::vehicle
