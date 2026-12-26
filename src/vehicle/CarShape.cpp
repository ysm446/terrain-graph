#include "vehicle/CarShape.h"

namespace tg::vehicle {
namespace {

constexpr float kDegree = 3.14159265358979f / 180.0f;

constexpr CarShape kOffroad{
    .model = "offroad",
    .wheelBase = 2.30f,
    .wheelX = 0.690f,
    .wheelRadius = 0.37f,
    .frontZ = 1.80f,
    .rearZ = -1.80f,
    .halfWidth = 0.82f,
    .height = 1.80f,
    .hingeX = 0.730f,
    .hingeZ = 0.540f,
    .doorLength = 0.98f,
    .doorOpen = 1.10f,
    .outerHandle = {-0.785f, 0.96f, -0.27f},
    .innerHandle = {-0.600f, 0.97f, 0.06f},
    .steeringWheel = {-0.35f, 1.170f, 0.320f},
    .steeringTilt = 0.46f,
    .steeringRadius = 0.17f,
    .seat = {-0.35f, 0.81f, -0.13f},
    .recline = 14.0f * kDegree,
    .pedalY = 0.590f,
    .pedalZ = 0.47f,
    .headlight = {0.53f, 0.87f, 1.76f},
    .driverEye = {-0.35f, 1.48f, -0.12f},
    // 重心は、実際の車（0.6〜0.7 m）より低くしてある。山の急な斜面では、転がるより先に滑るようにするため。
    .suspension = {.spring = 21000.0f, .damper = 2700.0f, .bump = 0.17f, .droop = 0.21f, .antiRoll = 2000.0f, .climb = 0.42f, .center = 0.46f, .floor = 0.40f},
    .drag = 0.75f,
    .pull = 2.7f,
};

}  // namespace

const CarShape& OffroadShape() { return kOffroad; }

}  // namespace tg::vehicle
