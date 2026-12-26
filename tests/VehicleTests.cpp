// 運転モードの車: 物理、地形との当たり、線に沿って走る操縦、車の形のアセット、座った人形。
#include "BuildingTestSupport.h"

#include "vehicle/DrivingPose.h"
#include "vehicle/PathPilot.h"
#include "vehicle/TerrainContact.h"
#include "vehicle/Vehicle.h"
#include "vehicle/VehicleModel.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <source_location>
#include <string>
#include <utility>
#include <vector>

using namespace DirectX;
using namespace tg::vehicle;
using tg::test::Near;

namespace {

void Check(bool condition, const char* what, std::source_location at = std::source_location::current()) {
    tg::test::Check(condition, what, at.file_name(), static_cast<int>(at.line()));
}

const CarShape& kShape = OffroadShape();

// 高さの関数で表した地形の上の車。
struct Car {
    TerrainContact contact;
    Surroundings around;
    Vehicle vehicle;
    DriveInput input;
    float deepest = 0.0f;  // 車輪の下端が地面に潜った最大の深さ（m）

    explicit Car(TerrainContact::Ground ground, float halfExtent = 1000.0f) : contact(std::move(ground), halfExtent), around(contact.Around()) {}
    Car(const Car&) = delete;
    Car& operator=(const Car&) = delete;

    float Ground(float x, float z) const {
        float y = 0.0f;
        contact.Height(x, z, -1.0e6f, 1.0e6f, y);
        return y;
    }
    void Start(float x = 0.0f, float z = 0.0f, float heading = 0.0f) {
        vehicle.Place(x, Ground(x, z), z, heading, around);
        vehicle.Settle(around);
    }
    void Run(float seconds) {
        for (int i = 0; i < static_cast<int>(seconds / kStep); ++i) {
            vehicle.Step(input, around);
            const XMFLOAT3 at = vehicle.Position();
            deepest = std::max(deepest, Ground(at.x, at.z) - at.y);
        }
    }
};
float Flat(float, float) { return 0.0f; }

}  // namespace

TG_TEST("平らな所に置くと、4 輪で止まっている") {
    Car car(Flat);
    car.Start(3.0f, 4.0f, 0.7f);
    car.Run(3.0f);
    const XMFLOAT3 at = car.vehicle.Position();
    Check(Near(at.x, 3.0f, 0.02f) && Near(at.z, 4.0f, 0.02f) && Near(at.y, 0.0f, 0.01f), "置いた所から動かない");
    Check(Near(car.vehicle.Heading(), 0.7f, 0.01f) && car.vehicle.Upright() > 0.9999f && car.vehicle.WheelsOnGround() == 4, "向きと水平を保つ");
    for (const XMFLOAT4X4& wheel : car.vehicle.Pose().wheels) Check(Near(wheel._42, kShape.wheelRadius, 0.012f), "車輪が地面に載る");
}

TG_TEST("加速し、止まり、後退する") {
    Car car(Flat);
    car.Start(0.0f, -500.0f);
    car.input.throttle = 1.0f;
    float to80 = 0.0f;
    while (car.vehicle.ForwardSpeed() < 80.0f / 3.6f && to80 < 40.0f) {
        car.Run(0.1f);
        to80 += 0.1f;
    }
    Check(to80 > 4.0f && to80 < 20.0f, "時速 80 km まで 4〜20 秒");
    Check(std::abs(car.vehicle.Position().x) < 0.3f, "まっすぐ走る");
    const float from = car.vehicle.Position().z;
    car.input.throttle = -1.0f;
    for (int i = 0; i < 400 && car.vehicle.ForwardSpeed() > 0.5f; ++i) car.Run(0.05f);
    const float distance = car.vehicle.Position().z - from;
    Check(distance > 20.0f && distance < 45.0f, "時速 80 km から 20〜45 m で止まる");
    car.Run(2.0f);
    Check(car.vehicle.ForwardSpeed() < -1.5f && car.vehicle.Reversing(), "踏み続けると後退する");
    car.input.throttle = 0.0f;
    car.Run(20.0f);
    Check(std::abs(car.vehicle.ForwardSpeed()) < 0.01f, "離すと止まる");
}

TG_TEST("33 度の坂を止まった所から登り、離すとその場で止まる") {
    const float slope = std::tan(33.0f * XM_PI / 180.0f);
    Car car([slope](float, float z) { return z * slope; });
    car.Start();
    car.Run(3.0f);
    Check(std::abs(car.vehicle.Position().z) < 0.1f, "ずり落ちない");
    car.input.throttle = 1.0f;
    car.Run(6.0f);
    Check(car.vehicle.Position().z > 8.0f, "登る");
    Check(Near(std::acos(car.vehicle.Upright()) * 180.0f / XM_PI, 33.0f, 4.0f), "坂に沿って傾く");
    // 横切っても転ばない。
    Car across([](float, float z) { return z * 0.45f; });
    across.Start(0.0f, 0.0f, XM_PIDIV2);
    across.input.throttle = 0.3f;
    across.Run(5.0f);
    Check(across.vehicle.Position().x > 8.0f && across.vehicle.Upright() > 0.85f, "24 度の斜面を横切っても転ばない");
}

TG_TEST("38 度の斜面を横切っても、転がるより先に滑る") {
    const float slope = std::tan(38.0f * XM_PI / 180.0f);
    Car car([slope](float x, float z) { return z * slope + 0.12f * std::sin(x * 1.1f + z * 0.4f); });
    car.Start(-80.0f, 0.0f, XM_PIDIV2);
    float tilt = 1.0f;
    for (int i = 0; i < 200; ++i) {
        car.input.throttle = std::clamp((6.0f - car.vehicle.ForwardSpeed()) * 0.6f, -1.0f, 1.0f);
        car.Run(0.1f);
        tilt = std::min(tilt, car.vehicle.Upright());
    }
    Check(tilt > 0.55f, "転がらない");
    // 起こして落ち着かせると、斜面に沿って止まる。
    car.vehicle.Recover(car.around);
    car.vehicle.Settle(car.around);
    car.input = {};
    car.Run(2.0f);
    Check(car.vehicle.Upright() > 0.6f && car.vehicle.WheelsOnGround() >= 3, "起こすと斜面に立つ");
}

TG_TEST("急な斜面のどの向きに置いても、斜面に沿って立つ") {
    for (const float degrees : {20.0f, 38.0f}) {
        for (int i = 0; i < 12; ++i) {
            const float slope = std::tan(degrees * XM_PI / 180.0f);
            Car car([slope](float x, float z) { return z * slope + 0.15f * std::sin(x * 0.9f); });
            car.Start(5.0f, 3.0f, static_cast<float>(i) * XM_2PI / 12.0f);
            car.Run(2.0f);
            const float tilt = std::acos(car.vehicle.Upright()) * 180.0f / XM_PI;
            Check(std::abs(tilt - degrees) < 12.0f && car.vehicle.WheelsOnGround() >= 3, "斜面に沿う");
            Check(std::hypot(car.vehicle.Position().x - 5.0f, car.vehicle.Position().z - 3.0f) < 0.5f, "その場に止まる");
        }
    }
}

TG_TEST("崖の下では止まり、登りもすり抜けもしない") {
    // z = 40 から、水平 1 m で 12 m 上がる壁。
    const auto cliff = [](float, float z) { return std::clamp(z - 40.0f, 0.0f, 1.0f) * 12.0f; };
    for (const float heading : {0.0f, 0.5f}) {
        for (const float speed : {3.0f, 12.0f, 28.0f}) {
            Car car(cliff);
            car.Start(0.0f, 40.0f - 4.0f - speed * speed * 0.35f, heading);
            float impact = 0.0f;
            for (int i = 0; i < 120 * 16; ++i) {
                car.input.throttle = (impact == 0.0f && car.vehicle.ForwardSpeed() < speed) ? 1.0f : 0.0f;
                car.vehicle.Advance(kStep, car.input, car.around);
                impact = std::max(impact, car.vehicle.Impact());
            }
            const XMFLOAT3 at = car.vehicle.Position();
            Check(at.z < 40.5f && at.y < 1.5f && at.y > -0.3f, "崖の手前に残る");
            Check(car.vehicle.Upright() > 0.7f, "立っている");
        }
    }
}

TG_TEST("でこぼこの地面を走っても、潜らず、転ばない") {
    // 波長 3〜11 m のうねりと、格子の三角形のような折れ目。
    const auto rough = [](float x, float z) {
        return 0.13f * std::sin(z * 2.1f) * std::cos(x * 1.3f) + 0.3f * std::sin(z * 0.57f + x * 0.4f) + 0.2f * std::abs(std::remainder(x + z, 6.5f)) / 3.25f;
    };
    for (const float speed : {4.0f, 9.0f}) {
        Car car(rough);
        car.Start(0.0f, -200.0f);
        for (int i = 0; i < 300; ++i) {
            car.input.throttle = std::clamp((speed - car.vehicle.ForwardSpeed()) * 0.6f, -1.0f, 1.0f);
            car.Run(0.1f);
        }
        const XMFLOAT3 at = car.vehicle.Position();
        Check(std::hypot(at.x, at.z + 200.0f) > speed * 20.0f, "進む");
        Check(car.vehicle.Upright() > 0.8f, "転ばない");
        Check(car.deepest < 0.4f, "潜らない");
    }
    // 左右で互い違いの 36 cm のこぶ。車輪が別々に動いて、地面に着いたまま越える。
    Car car([](float x, float z) { return 0.18f * (1.0f + std::sin(z * 1.4f + (x > 0.0f ? XM_PI : 0.0f))); });
    car.Start(0.0f, -20.0f);
    int touching = 0, steps = 0;
    for (; steps < 120 * 10; ++steps) {
        car.input.throttle = std::clamp((3.0f - car.vehicle.ForwardSpeed()) * 0.6f, -1.0f, 1.0f);
        car.vehicle.Step(car.input, car.around);
        touching += car.vehicle.WheelsOnGround();
    }
    Check(static_cast<float>(touching) / static_cast<float>(steps * 4) > 0.8f, "車輪が地面に着いている");
}

TG_TEST("崖から落ちてもすり抜けず、ひっくり返ったら起こせる") {
    Car car([](float, float z) { return std::clamp(10.0f - z, 0.0f, 0.5f) * 16.0f; });  // 高さ 8 m
    car.Start(0.0f, -30.0f);
    car.input.throttle = 1.0f;
    bool flew = false;
    for (int i = 0; i < 120 * 12; ++i) {
        if (car.vehicle.Position().z > 12.0f) car.input.throttle = 0.0f;
        car.vehicle.Step(car.input, car.around);
        flew = flew || car.vehicle.WheelsOnGround() == 0;
    }
    Check(flew && car.vehicle.Position().z > 10.0f, "端から飛ぶ");
    Check(car.vehicle.Position().y > -1.0f && car.vehicle.Position().y < 2.5f, "地面に着く");
    car.vehicle.Recover(car.around);
    car.input = {};
    car.Run(2.0f);
    Check(car.vehicle.Upright() > 0.99f && car.vehicle.WheelsOnGround() == 4, "起こすと 4 輪で立つ");
}

TG_TEST("地形の端から出ない") {
    Car car(Flat, 50.0f);
    car.Start(0.0f, 20.0f);
    car.input.throttle = 1.0f;
    car.Run(10.0f);
    Check(car.vehicle.Position().z < 50.0f - kShape.frontZ + 0.1f && car.vehicle.Position().z > 40.0f, "端で止まる");
}

TG_TEST("刻みを変えても同じ所へ着く") {
    const auto drive = [](float frame) {
        Car car([](float x, float z) { return 0.3f * std::sin(x * 0.3f + z * 0.2f); });
        car.Start();
        car.input = {0.8f, 0.3f, false, false};
        for (int i = 0; i < static_cast<int>(std::lround(4.0f / frame)); ++i) car.vehicle.Advance(frame, car.input, car.around);
        return car.vehicle.Position();
    };
    const XMFLOAT3 slow = drive(1.0f / 30.0f), fast = drive(1.0f / 144.0f);
    Check(Near(slow.x, fast.x, 0.3f) && Near(slow.z, fast.z, 0.3f), "30 FPS でも 144 FPS でも同じ走り");
}

TG_TEST("線に沿って、上り下りのあるつづら折りを走る") {
    std::vector<XMFLOAT2> points;
    // 半径 10 m の折り返しを挟む 3 本の直線。
    for (int leg = 0; leg < 3; ++leg) {
        const float side = leg % 2 == 0 ? 1.0f : -1.0f, x = static_cast<float>(leg) * 20.0f;
        for (int i = -40; i <= 40; i += 5) points.push_back({x, side * static_cast<float>(i)});
        for (int i = 1; i < 12 && leg < 2; ++i) {
            const float angle = XM_PI * static_cast<float>(i) / 12.0f;
            points.push_back({x + 10.0f - 10.0f * std::cos(angle), side * (40.0f + 10.0f * std::sin(angle))});
        }
    }
    Car car([](float x, float) { return x * 0.15f; });
    car.Start(points[0].x, points[0].y, 0.0f);
    PathPilot pilot(points, false, 14.0f);
    float worst = 0.0f, seconds = 0.0f;
    while (!pilot.Finished() && seconds < 120.0f) {
        car.vehicle.Advance(1.0f / 60.0f, pilot.Drive(car.vehicle), car.around);
        seconds += 1.0f / 60.0f;
        worst = std::max(worst, pilot.Offset());
    }
    Check(pilot.Finished(), "終わりまで走る");
    Check(worst < 1.5f, "線から外れない");
}

TG_TEST("車の形のアセットが読めて、寸法と材質が合う") {
    ModelParts parts;
    std::string error;
    Check(LoadModel(std::filesystem::path(TG_ASSET_DIR) / "vehicles", kShape, parts, error), error.c_str());
    const auto& body = parts[static_cast<size_t>(ModelPart::Body)];
    Check(Near(body.boundsMax.z, kShape.frontZ, 0.08f) && Near(body.boundsMin.z, kShape.rearZ, 0.08f), "車体の長さ");
    Check(Near(body.boundsMax.y, kShape.height, 0.08f) && body.boundsMin.y > 0.1f, "車体の高さと、床下の隙間");
    Check(body.boundsMax.x > kShape.halfWidth - 0.05f && body.boundsMax.x < kShape.halfWidth + 0.25f, "車体の幅");
    Check(Near(parts[static_cast<size_t>(ModelPart::Wheel)].boundsMax.y, kShape.wheelRadius, 0.01f), "車輪の半径");
    RenderMeshes meshes;
    Check(BuildRenderMeshes(parts, meshes, error), error.c_str());
    size_t indices = 0;
    for (size_t i = 0; i < kModelPartCount; ++i) {
        Check(!parts[i].indices.empty(), "形がある");
        indices += parts[i].indices.size() * (static_cast<ModelPart>(i) == ModelPart::Wheel ? 4 : 1);
    }
    Check(meshes.solid.indices.size() + meshes.glass.indices.size() == indices && !meshes.glass.indices.empty(), "三角形が欠けない");
    for (const auto* mesh : {&meshes.solid, &meshes.glass}) {
        for (const auto& vertex : mesh->vertices) {
            if (vertex.uv.x < kMovingPartCount && vertex.uv.y < static_cast<float>(kSlotCount)) continue;
            Check(false, "部品と材質の番号");
            break;
        }
    }
    parts[0].subMeshes[0].material = "unknown";
    Check(!BuildRenderMeshes(parts, meshes, error), "知らない材質は断る");
}

TG_TEST("座った人形が、ハンドルを握り、天井に当たらない") {
    using tg::character::Joint;
    const auto at = [](const tg::character::Pose& pose, Joint joint) { return XMLoadFloat3(&pose.joints[static_cast<size_t>(joint)]); };
    for (const float turn : {-3.0f, 0.0f, 3.0f}) {
        const auto pose = DrivingPose(kShape, turn);
        for (const auto& [wrist, elbow] : {std::pair{Joint::WristL, Joint::ElbowL}, std::pair{Joint::WristR, Joint::ElbowR}}) {
            const XMVECTOR palm = XMVectorAdd(at(pose, wrist), XMVectorScale(XMVector3Normalize(XMVectorSubtract(at(pose, wrist), at(pose, elbow))), 0.08f));
            Check(Near(XMVectorGetX(XMVector3Length(XMVectorSubtract(palm, XMLoadFloat3(&kShape.steeringWheel)))), kShape.steeringRadius, 0.03f), "輪を握る");
        }
        Check(pose.joints[static_cast<size_t>(Joint::HeadTop)].y < kShape.height - 0.045f, "頭が天井に当たらない");
    }
}

int main() {
    for (const auto& test : tg::test::Registry()) {
        std::cout << test.name << std::endl;
        test.body();
    }
    if (tg::test::g_failures != 0) std::cerr << tg::test::g_failures << " 件の失敗\n";
    return tg::test::g_failures == 0 ? 0 : 1;
}
