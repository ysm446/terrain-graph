#include "vehicle/PathPilot.h"

#include <algorithm>
#include <cfloat>
#include <cmath>

using namespace DirectX;

namespace tg::vehicle {
namespace {

// 曲がるときに許す横の加速度と、曲がりの手前での減速（m/s²）。
constexpr float kCorner = 3.5f, kSlowdown = 3.0f;

}  // namespace

PathPilot::PathPilot(std::vector<XMFLOAT2> points, bool closed, float topSpeed)
    : m_points(std::move(points)), m_closed(closed), m_topSpeed(topSpeed) {
    if (m_closed && m_points.size() > 1) m_points.push_back(m_points.front());
    for (size_t i = 0; i < m_points.size(); ++i) {
        if (i > 0) m_length += std::hypot(m_points[i].x - m_points[i - 1].x, m_points[i].y - m_points[i - 1].y);
        m_distance.push_back(m_length);
    }
}

XMFLOAT2 PathPilot::At(float distance) const {
    if (m_closed) {
        distance = std::fmod(distance, m_length);
        if (distance < 0.0f) distance += m_length;
    }
    distance = std::clamp(distance, 0.0f, m_length);
    const size_t next = std::clamp<size_t>(
        static_cast<size_t>(std::upper_bound(m_distance.begin(), m_distance.end(), distance) - m_distance.begin()), 1, m_points.size() - 1);
    const float span = std::max(m_distance[next] - m_distance[next - 1], 1.0e-4f);
    const float t = (distance - m_distance[next - 1]) / span;
    return {std::lerp(m_points[next - 1].x, m_points[next].x, t), std::lerp(m_points[next - 1].y, m_points[next].y, t)};
}

DriveInput PathPilot::Drive(const Vehicle& vehicle) {
    DriveInput input;
    if (Empty()) return input;
    const XMFLOAT3 at = vehicle.Position();
    // 線の上の一番近い所。走り出した後は、いまの所のまわりだけを探す（線が交わる所で飛ばない）。
    const float now = m_start + m_travelled;
    float best = FLT_MAX, along = 0.0f;
    for (size_t i = 1; i < m_points.size(); ++i) {
        const XMFLOAT2 &a = m_points[i - 1], &b = m_points[i];
        const float ex = b.x - a.x, ez = b.y - a.y, lengthSq = std::max(ex * ex + ez * ez, 1.0e-8f);
        const float t = std::clamp(((at.x - a.x) * ex + (at.z - a.y) * ez) / lengthSq, 0.0f, 1.0f);
        float distance = std::lerp(m_distance[i - 1], m_distance[i], t);
        if (m_start >= 0.0f) {
            const float ahead = m_closed ? std::remainder(distance - now, m_length) : distance - now;
            if (ahead < -5.0f || ahead > 25.0f) continue;
            distance = now + ahead;
        }
        const float d = std::hypot(a.x + ex * t - at.x, a.y + ez * t - at.z);
        if (d < best) {
            best = d;
            along = distance;
        }
    }
    if (best == FLT_MAX) along = now;
    if (m_start < 0.0f) m_start = along;
    m_travelled = along - m_start;
    m_offset = best;
    if (Finished()) {
        input.throttle = (vehicle.ForwardSpeed() > 0.5f) ? -1.0f : 0.0f;
        return input;
    }

    const float speed = std::max(vehicle.ForwardSpeed(), 0.0f);
    // 少し先の点を通る円に沿って曲がる。
    const float look = 4.5f + 0.45f * speed;
    const XMFLOAT2 aim = At(along + look);
    const float heading = vehicle.Heading();
    const float dx = aim.x - at.x, dz = aim.y - at.z;
    const float side = -(dx * std::cos(heading) - dz * std::sin(heading));  // 右が正
    const float lengthSq = std::max(dx * dx + dz * dz, 1.0f);
    const float wanted = std::atan(vehicle.shape->wheelBase * 2.0f * side / lengthSq);
    // 切れ角の上限は速さで変わるので、割合に直す。
    const float limit = vehicle.SteerLimit(speed);
    input.steer = std::clamp(wanted / limit, -1.0f, 1.0f);

    // すべる路面では、曲がりも減速も控えめにする。
    const float room = std::min(1.0f, vehicle.tuning.grip / 0.7f);
    float allowed = m_topSpeed;
    for (float ahead = 0.0f; ahead < 80.0f; ahead += 4.0f) {
        const XMFLOAT2 a = At(along + ahead - 6.0f), b = At(along + ahead), c = At(along + ahead + 6.0f);
        const float turn = std::abs(std::remainder(std::atan2(c.x - b.x, c.y - b.y) - std::atan2(b.x - a.x, b.y - a.y), 6.2831853f));
        const float corner = std::sqrt(kCorner * room * 6.0f / std::max(turn, 1.0e-3f));
        allowed = std::min(allowed, std::sqrt(corner * corner + 2.0f * kSlowdown * room * ahead));
    }
    input.throttle = std::clamp((allowed - speed) * 0.6f, -1.0f, 1.0f);
    // 止まりかけで後退へ入らないように。
    if (speed < 2.0f) input.throttle = std::max(input.throttle, 0.2f);
    return input;
}

}  // namespace tg::vehicle
