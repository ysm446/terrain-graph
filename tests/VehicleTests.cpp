// 運転モードの車: 物理、地形との当たり、建物・幹・岩への当たり、線に沿って走る操縦、車の形のアセット、乗り降り。
#include "BuildingTestSupport.h"

#include "vehicle/Boarding.h"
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

    explicit Car(TerrainContact::Ground ground, float halfExtent = 1000.0f, tg::character::Obstacles* obstacles = nullptr)
        : contact(std::move(ground), halfExtent, obstacles), around(contact.Around()) {}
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

// --- 建物・木の幹・岩への当たり ---
using tg::character::Obstacles;
using tg::character::ObstacleShape;
using tg::renderer::MeshData;

XMFLOAT4X4 At(float x, float y, float z, float scale = 1.0f) {
    XMFLOAT4X4 out;
    XMStoreFloat4x4(&out, XMMatrixScaling(scale, scale, scale) * XMMatrixTranslation(x, y, z));
    return out;
}

// 底面が原点の箱。
MeshData BoxMesh(float halfX, float height, float halfZ) {
    MeshData mesh;
    for (int i = 0; i < 8; ++i) {
        mesh.vertices.push_back({{(i & 1) ? halfX : -halfX, (i & 2) ? height : 0.0f, (i & 4) ? halfZ : -halfZ}, {}, {}, {}});
    }
    mesh.indices = {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4, 2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5};
    return mesh;
}

ObstacleShape BoxShape(float halfX, float height, float halfZ) {
    ObstacleShape shape;
    tg::character::AppendTriangles(shape, BoxMesh(halfX, height, halfZ), {0, 0, 0}, 1.0f, 0);
    tg::character::ComputeBounds(shape, height);
    return shape;
}

// 円柱の側面（継ぎ目の頂点は重複させる）。
void AddTube(MeshData& mesh, XMFLOAT3 from, XMFLOAT3 to, float radius) {
    constexpr int kSides = 24;
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
    for (int i = 0; i <= kSides; ++i) {
        const float angle = 6.2831853f * static_cast<float>(i % kSides) / kSides;
        for (const XMFLOAT3& p : {from, to}) mesh.vertices.push_back({{p.x + std::cos(angle) * radius, p.y, p.z + std::sin(angle) * radius}, {}, {}, {}});
    }
    for (uint32_t i = 0; i < kSides; ++i) {
        const uint32_t a = base + i * 2;
        for (const uint32_t index : {a, a + 1, a + 2, a + 2, a + 1, a + 3}) mesh.indices.push_back(index);
    }
}

TG_TEST("木の幹と岩から、当たりの形を作り、描画と同じ所に置く") {
    // 幹 1 本と、断面を横切らない高さの枝、細すぎる枝。
    MeshData tree;
    AddTube(tree, {5.0f, 0.0f, 2.0f}, {5.6f, 6.0f, 2.0f}, 0.2f);
    AddTube(tree, {5.0f, 4.0f, 2.0f}, {8.0f, 5.0f, 2.0f}, 0.1f);
    AddTube(tree, {4.0f, 0.0f, 2.0f}, {4.0f, 2.0f, 2.0f}, 0.01f);
    const auto posts = tg::character::MeasurePosts(tree, {5.0f, 0.0f, 2.0f});
    Check(posts.size() == 4, "幹は、切った高さごとに 1 本の柱になり、細い枝と高い枝は入らない");
    bool measured = true;
    for (const auto& post : posts) measured = measured && Near(post.radius, 0.2f, 0.01f) && Near(post.z, 0.0f, 0.01f) && post.x > 0.0f && post.x < 0.3f;
    Check(measured, "柱の太さと位置が、幹の断面と合う（傾いた幹）");

    ObstacleShape coarse;
    MeshData fine;
    AddTube(fine, {0, 0, 0}, {0, 2, 0}, 1.0f);
    tg::character::AppendTriangles(coarse, fine, {0, 0, 0}, 2.0f, 4);
    Check(!coarse.triangles.empty() && coarse.triangles.size() < fine.indices.size(), "粗くすると三角形が減る");

    // 描画の式と同じ置き方。
    tg::character::ScatterPlacement placement{.seed = 7, .weightStart = 0.0f, .weightEnd = 0.5f, .scaleMin = 0.8f, .scaleMax = 1.2f, .align = 1.0f, .offset = 0.5f};
    tg::character::ScatterPlacement other = placement;
    other.weightStart = 0.5f;
    other.weightEnd = 1.0f;
    int chosen = 0;
    bool once = true, scaled = true, seated = true;
    for (uint32_t i = 0; i < 1000; ++i) {
        XMFLOAT4X4 a, b;
        float scaleA = 0.0f, scaleB = 0.0f;
        const XMFLOAT4 point{3, 4, 5, 1}, up{0.6f, 0.8f, 0.0f, 0.3f};
        const bool first = tg::character::PlaceScattered(placement, i, point, up, nullptr, a, scaleA);
        once = once && first != tg::character::PlaceScattered(other, i, point, up, nullptr, b, scaleB);
        if (!first) continue;
        ++chosen;
        scaled = scaled && scaleA >= 0.8f && scaleA <= 1.2f && Near(std::sqrt(a._21 * a._21 + a._22 * a._22 + a._23 * a._23), scaleA, 1.0e-4f);
        seated = seated && Near(a._41, 3.3f, 1.0e-4f) && Near(a._42, 4.4f, 1.0e-4f) && Near(a._21 / scaleA, 0.6f, 1.0e-4f);
    }
    Check(once && chosen > 400 && chosen < 600, "どの点も、重みに応じて 1 つのモデルだけが選ばれる");
    Check(scaled && seated, "倍率は範囲の中で、法線に沿って傾き、上へずれる");
    XMFLOAT4X4 matrix;
    float scale = 0.0f;
    placement.weightEnd = 1.0f;
    Check(!tg::character::PlaceScattered(placement, 0, {0, 0, 0, 0}, {0, 1, 0, 0}, nullptr, matrix, scale), "間引いた点には置かない");
}

TG_TEST("建物と幹の、上の面・押し出し・視線") {
    Obstacles world;
    float y = 0.0f, x = 0.0f, z = 0.0f;
    bool moved = false;
    Check(!world.Height(0, 0, -1, 1, y) && world.Push(x, z, 1, 0, 1, moved) && !moved, "何も無ければ当たらない");
    // 区画の境目（x = 0）をまたぐ箱と、離れた柱。
    world.PlaceLarge(BoxShape(3.0f, 2.0f, 3.0f), At(0, 1, 0), 1.0f);
    ObstacleShape trunk;
    trunk.posts = {{0, 0, 0.3f, -1.0f, 3.5f}};
    trunk.minHeight = 3.0f;
    tg::character::ComputeBounds(trunk, 10.0f);
    const uint32_t tree = world.AddShape(trunk);
    world.Place(tree, At(20, 0, 0), 1.0f);
    world.Place(tree, At(30, 0, 0, 0.2f), 0.2f);
    world.Build();
    Check(world.Count() == 1, "低い木は入れない");
    Check(world.Height(1, 1, 0, 4, y) && Near(y, 3.0f, 1.0e-4f), "箱の上に乗れる");
    Check(!world.Height(1, 1, 0, 0.5f, y), "上限より高い面は返さない");
    x = -3.2f, z = 0.5f;
    Check(world.Push(x, z, 0.5f, 1.5f, 2.5f, moved) && moved && Near(x, -3.5f, 0.01f) && Near(z, 0.5f, 0.01f), "壁の外へ押し出す");
    x = -3.2f, z = 0.5f;
    Check(world.Push(x, z, 0.5f, 3.1f, 4.0f, moved) && !moved, "上を越えていれば当たらない");
    x = 20.1f, z = 0.0f;
    Check(world.Push(x, z, 0.5f, 0.5f, 1.5f, moved) && moved && Near(x, 20.8f, 0.01f), "幹の外へ押し出す");
    Check(Near(world.Ray({-10, 2, 0}, {1, 0, 0}, 50), 7.0f, 0.01f), "視線は箱で止まる");
    Check(Near(world.Ray({10, 2, 0}, {1, 0, 0}, 50), 50.0f, 0.01f), "視線は幹では止まらない");
}

TG_TEST("幹と岩に当たり、低い岩は乗り越える") {
    // 幹へ正面から。止まって、すり抜けない。
    {
        Obstacles world;
        ObstacleShape trunk;
        trunk.posts = {{0, 0, 0.2f, -1.0f, 3.5f}};
        tg::character::ComputeBounds(trunk, 10.0f);
        world.Place(world.AddShape(trunk), At(0, 0, 20), 1.0f);
        world.Build();
        Car car(Flat, 1000.0f, &world);
        car.Start();
        car.input.throttle = 1.0f;
        float fastest = 0.0f;
        for (int i = 0; i < 80; ++i) {
            car.Run(0.1f);
            fastest = std::max(fastest, car.vehicle.ForwardSpeed());
        }
        const XMFLOAT3 at = car.vehicle.Position();
        Check(fastest > 6.0f && (at.z < 18.5f || std::abs(at.x) > 0.8f), "幹をすり抜けない");
        Check(car.vehicle.Upright() > 0.9f, "幹に当たっても転ばない");
    }
    // 低い岩は乗り越え、高い岩には止められる。
    const auto drive = [](float height) {
        Obstacles world;
        world.PlaceLarge(BoxShape(4.0f, height, 0.6f), At(0, 0, 15), 1.0f);
        world.Build();
        Car car(Flat, 1000.0f, &world);
        car.Start();
        car.input.throttle = 0.5f;
        float upright = 1.0f;
        for (int i = 0; i < 80; ++i) {
            car.Run(0.1f);
            upright = std::min(upright, car.vehicle.Upright());
        }
        return XMFLOAT2{car.vehicle.Position().z, upright};
    };
    const XMFLOAT2 low = drive(0.2f), high = drive(1.2f);
    Check(low.x > 20.0f && low.y > 0.8f, "低い岩は乗り越える");
    Check(high.x < 13.5f && high.y > 0.9f, "高い岩には止められる");
    // 台の上に置くと、台の高さに立つ。
    Obstacles world;
    world.PlaceLarge(BoxShape(5.0f, 1.0f, 5.0f), At(0, 0, 0), 1.0f);
    world.Build();
    TerrainContact contact(Flat, 1000.0f, &world);
    Vehicle vehicle;
    vehicle.Place(0, 1.0f, 0, 0, contact.Around());
    vehicle.Settle(contact.Around());
    Check(Near(vehicle.Position().y, 1.0f, 0.1f), "建物の床の上に立てる");
}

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
    const auto &right = parts[static_cast<size_t>(ModelPart::RightDoor)], &left = parts[static_cast<size_t>(ModelPart::LeftDoor)];
    Check(Near(right.boundsMin.x, -left.boundsMax.x, 0.002f) && right.boundsMax.x < 0.0f && left.boundsMin.x > 0.0f, "ドアは左右で対");
    Check(right.boundsMin.z > kShape.hingeZ - kShape.doorLength - 0.06f && Near(right.boundsMax.z, kShape.hingeZ, 0.08f), "ドアは蝶番から後ろへ延びる");
    Check(right.boundsMin.y > 0.36f, "ドアの下の隙間");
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

TG_TEST("乗り降り: 骨の長さを保ち、手が取っ手とハンドルに届き、なめらかに動く") {
    using tg::character::Joint;
    using tg::character::Pose;
    const auto at = [](const Pose& pose, Joint joint) { return XMLoadFloat3(&pose.joints[static_cast<size_t>(joint)]); };
    const auto distance = [](FXMVECTOR a, FXMVECTOR b) { return XMVectorGetX(XMVector3Length(XMVectorSubtract(a, b))); };
    const Pose rest = tg::character::RestPose();
    const std::pair<Joint, Joint> bones[] = {{Joint::HipL, Joint::KneeL}, {Joint::KneeL, Joint::AnkleL}, {Joint::HipR, Joint::KneeR}, {Joint::KneeR, Joint::AnkleR},
                                             {Joint::ShoulderL, Joint::ElbowL}, {Joint::ShoulderR, Joint::ElbowR}, {Joint::ElbowL, Joint::WristL},
                                             {Joint::ElbowR, Joint::WristR}, {Joint::HeadBase, Joint::HeadTop}, {Joint::ShoulderL, Joint::ShoulderR}};
    {
        const CarShape& shape = kShape;
        for (const bool left : {false, true}) {
            const float seconds = BoardingSeconds(left);
            BoardingFrame before = Board(shape, 0.0f, left, {});
            Check(before.door == 0.0f, "はじめは閉じている");
            bool lengths = true, smooth = true, above = true, under = true;
            float widest = 0.0f, fastest = 0.0f;
            const int frames = static_cast<int>(seconds * 60.0f);
            for (int i = 1; i <= frames; ++i) {
                const BoardingFrame frame = Board(shape, seconds * static_cast<float>(i) / static_cast<float>(frames), left, {});
                for (const auto& [a, b] : bones) lengths = lengths && Near(distance(at(frame.pose, a), at(frame.pose, b)), distance(at(rest, a), at(rest, b)), 0.01f);
                for (size_t j = 0; j < tg::character::kJointCount; ++j) {
                    const float speed = distance(XMLoadFloat3(&frame.pose.joints[j]), XMLoadFloat3(&before.pose.joints[j])) * 60.0f;
                    fastest = std::max(fastest, speed);
                    above = above && frame.pose.joints[j].y > 0.0f;
                }
                const XMFLOAT3& head = frame.pose.joints[static_cast<size_t>(Joint::HeadTop)];
                under = under && (std::abs(head.x) > 0.55f || head.y < shape.height - 0.035f);
                smooth = smooth && std::abs(frame.door - before.door) < 0.12f;
                widest = std::max(widest, frame.door);
                before = frame;
            }
            Check(lengths, "骨の長さ");
            Check(smooth && fastest < 6.0f, "飛ばない");
            Check(above, "地面に潜らない");
            Check(under, "車の中では、頭が屋根より下");
            Check(Near(widest, shape.doorOpen, 0.01f) && std::abs(before.door) < 1.0e-4f, "開ききって、閉まる");
            const Pose driving = DrivingPose(shape, 0.0f);
            for (size_t j = 0; j < tg::character::kJointCount; ++j) {
                Check(distance(XMLoadFloat3(&before.pose.joints[j]), XMLoadFloat3(&driving.joints[j])) < 0.01f, "終わりは運転の姿勢");
            }
        }
        // 取っ手に触れているとき（手首から 8 cm 先が握る所）。
        const auto palm = [&](const Pose& pose, Joint wrist, Joint elbow) {
            return XMVectorAdd(at(pose, wrist), XMVectorScale(XMVector3Normalize(XMVectorSubtract(at(pose, wrist), at(pose, elbow))), 0.08f));
        };
        Check(distance(palm(Board(shape, 0.42f, false, {}).pose, Joint::WristR, Joint::ElbowR), XMLoadFloat3(&shape.outerHandle)) < 0.03f, "外の取っ手に届く");
        Check(distance(palm(Board(shape, 2.95f, false, {}).pose, Joint::WristR, Joint::ElbowR), XMLoadFloat3(&shape.innerHandle)) < 0.08f, "内の取っ手に届く");
        for (const float turn : {-3.0f, 0.0f, 3.0f}) {
            const Pose pose = DrivingPose(shape, turn);
            for (const auto& [wrist, elbow] : {std::pair{Joint::WristL, Joint::ElbowL}, std::pair{Joint::WristR, Joint::ElbowR}}) {
                Check(Near(distance(palm(pose, wrist, elbow), XMLoadFloat3(&shape.steeringWheel)), shape.steeringRadius, 0.03f), "ハンドルの輪を握る");
            }
            Check(pose.joints[static_cast<size_t>(Joint::HeadTop)].y < shape.height - 0.045f, "頭が天井に当たらない");
        }
    }
    // 地面の高さに合わせて立つ。
    BoardingGround curb;
    curb.height = curb.feet[0] = curb.feet[1] = curb.step = 0.15f;
    Check(Near(Board(kShape, 0.0f, false, curb).pose.joints[static_cast<size_t>(Joint::AnkleL)].y, 0.23f, 0.01f), "高い地面の上に立つ");
}

TG_TEST("乗り降り: 車をよけてドアの横へ回り込む") {
    {
        const CarShape& shape = kShape;
        for (const bool left : {false, true}) {
            const XMFLOAT2 stand = StandPoint(shape, left);
            Check(DistanceToCar(shape, stand) > 0.3f, "立つ所は車の外");
            for (int i = 0; i < 72; ++i) {
                const float angle = static_cast<float>(i) * XM_2PI / 72.0f;
                XMFLOAT2 from{3.0f * std::sin(angle), 4.5f * std::cos(angle)};
                const float direct = std::hypot(stand.x - from.x, stand.y - from.y);
                float length = 0.0f, nearest = 10.0f;
                const std::vector<XMFLOAT2> route = RouteAround(shape, from, stand);
                for (const XMFLOAT2& next : route) {
                    for (int k = 0; k <= 20; ++k) {
                        const float t = static_cast<float>(k) / 20.0f;
                        nearest = std::min(nearest, DistanceToCar(shape, {std::lerp(from.x, next.x, t), std::lerp(from.y, next.y, t)}));
                    }
                    length += std::hypot(next.x - from.x, next.y - from.y);
                    from = next;
                }
                Check(nearest > 0.29f, "車に触れない");
                Check(length < direct + 6.5f, "遠回りしすぎない");
            }
        }
    }
}

TG_TEST("乗り降り: 傾いた地面と凹凸の上でも、足が地面に着き、ドアを選ぶ") {
    using tg::character::Joint;
    const auto choose = [](Car& car, bool& left, BoardingGround& ground) {
        return ChooseDoor(kShape, car.vehicle.Pose().body, [&](float x, float z) { return car.Ground(x, z); }, 1000.0f, left, ground);
    };
    int boarded = 0;
    for (const float degrees : {0.0f, 15.0f, 25.0f, 33.0f}) {
        for (int turn = 0; turn < 8; ++turn) {
            const float grade = std::tan(XMConvertToRadians(degrees));
            Car car([grade](float x, float z) { return grade * z + 0.05f * std::sin(x * 1.7f) * std::cos(z * 1.3f); });
            car.Start(3.0f, 5.0f, static_cast<float>(turn) * XM_PIDIV4);
            bool left = false;
            BoardingGround ground;
            if (!choose(car, left, ground)) {
                Check(false, "緩い凹凸の斜面では、どちらかのドアが使える");
                continue;
            }
            ++boarded;
            const XMFLOAT4X4 body = car.vehicle.Pose().body;
            const auto pose = Transformed(Board(kShape, 0.0f, left, ground).pose, XMLoadFloat4x4(&body));
            for (const Joint joint : {Joint::AnkleL, Joint::AnkleR}) {
                const XMFLOAT3& at = pose.joints[static_cast<size_t>(joint)];
                Check(Near((at.y - car.Ground(at.x, at.z)) * std::cos(std::atan(grade)), tg::character::kAnkleHeight, 0.03f), "足首が地面の少し上");
            }
            const XMFLOAT3 &pelvis = pose.joints[static_cast<size_t>(Joint::Pelvis)], &head = pose.joints[static_cast<size_t>(Joint::HeadTop)];
            Check(std::hypot(head.x - pelvis.x, head.z - pelvis.z) < 0.12f, "真っすぐ立つ");
            BoardingFrame before = Board(kShape, 0.0f, left, ground);
            float fastest = 0.0f;
            for (float t = 1.0f / 60.0f; t < BoardingSeconds(left); t += 1.0f / 60.0f) {
                const BoardingFrame frame = Board(kShape, t, left, ground);
                for (size_t j = 0; j < tg::character::kJointCount; ++j) {
                    const float v = 60.0f * XMVectorGetX(XMVector3Length(XMVectorSubtract(XMLoadFloat3(&frame.pose.joints[j]), XMLoadFloat3(&before.pose.joints[j]))));
                    fastest = std::max(fastest, v);
                }
                before = frame;
            }
            Check(fastest < 6.5f, "飛ばない");
        }
    }
    Check(boarded == 32, "どの向きでも乗れる");
    // 右（-X）が土手なら左から、両側が土手なら乗れない。
    bool left = false;
    BoardingGround ground;
    Car bank([](float x, float) { return std::max(-x - 0.95f, 0.0f) * 1.1f; });
    bank.Start();
    Check(choose(bank, left, ground) && left, "右がふさがっていれば左");
    Car ditch([](float x, float) { return std::max(std::abs(x) - 0.95f, 0.0f) * 1.1f; });
    ditch.Start();
    Check(!choose(ditch, left, ground), "両側がふさがっていれば乗れない");
    Car ridge([](float x, float) { return -std::max(std::abs(x) - 0.95f, 0.0f) * 2.0f; });
    ridge.Start();
    Check(!choose(ridge, left, ground), "両側が落ちていれば降りられない");
}

TG_TEST("歩く人形は、車の外へ押し出される") {
    for (float x = -2.0f; x <= 2.0f; x += 0.13f) {
        for (float z = -3.0f; z <= 3.0f; z += 0.17f) {
            const XMFLOAT2 out = PushFromCar(kShape, {x, z}, 0.25f);
            Check(std::max(std::abs(out.x) - kShape.halfWidth, std::abs(out.y) - kShape.frontZ) > 0.249f, "重ならない");
            if (std::abs(x) > kShape.halfWidth + 0.25f || std::abs(z) > kShape.frontZ + 0.25f) Check(out.x == x && out.y == z, "離れていれば動かない");
        }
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
