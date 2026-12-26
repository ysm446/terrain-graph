#ifndef NOMINMAX
#define NOMINMAX
#endif
// 歩行モードの人形（関節とパーツの行列）と移動（速さ・向き・地形への吸着）を確かめる。

#include "app/WalkGamepad.h"
#include "app/WalkMouse.h"
#include "character/Locomotion.h"
#include "character/Mannequin.h"
#include "character/WalkController.h"
#include "character/WalkSurface.h"

#include "TestSupport.h"

#include <algorithm>
#include <cmath>
#include <map>

namespace {

using namespace tg::character;
using namespace DirectX;
using tg::tests::Check;
using tg::tests::Section;

bool Near(float a, float b, float tolerance) { return std::abs(a - b) <= tolerance; }

float Distance(const Pose& pose, Joint a, Joint b) {
    return XMVectorGetX(XMVector3Length(XMVectorSubtract(XMLoadFloat3(&pose.joints[static_cast<size_t>(a)]),
                                                         XMLoadFloat3(&pose.joints[static_cast<size_t>(b)]))));
}

}  // namespace

void RunWalkModeTests() {
    Section("歩行モード: 人形");
    {
        const Pose rest = RestPose();
        Check(Near(rest.joints[static_cast<size_t>(Joint::HeadTop)].y, kHeight, 1e-4f), "頭の先が身長（1.8 m）");
        Check(Near(Distance(rest, Joint::HipL, Joint::KneeL), kThighLength, 1e-4f) &&
                  Near(Distance(rest, Joint::KneeR, Joint::AnkleR), kShinLength, 1e-4f),
              "腿と脛の長さが IK の寸法と同じ");
        Check(Near(rest.joints[static_cast<size_t>(Joint::HipL)].x, -rest.joints[static_cast<size_t>(Joint::HipR)].x, 1e-6f) &&
                  rest.joints[static_cast<size_t>(Joint::HipL)].x > 0.0f,
              "左が +X、右はその鏡");

        const tg::renderer::MeshData mesh = BuildMesh();
        bool partsInRange = !mesh.vertices.empty() && mesh.indices.size() % 3 == 0;
        bool uniformHead = true;
        float lowest = 1.0e9f, highest = -1.0e9f;
        const auto transforms = PartTransforms(rest, XMMatrixIdentity());
        for (const auto& vertex : mesh.vertices) {
            const size_t part = static_cast<size_t>(vertex.uv.x + 0.5f);
            if (part == static_cast<size_t>(Part::Head)) uniformHead &= vertex.uv.y == 0.0f;
            if (part >= kPartCount) {
                partsInRange = false;
                break;
            }
            const XMVECTOR world = XMVector3Transform(XMLoadFloat3(&vertex.position), XMLoadFloat4x4(&transforms[part]));
            lowest = std::min(lowest, XMVectorGetY(world));
            highest = std::max(highest, XMVectorGetY(world));
        }
        Check(partsInRange, "頂点のパーツ番号が範囲内");
        Check(uniformHead, "顔を含む頭部全体が本体色");
        Check(Near(lowest, 0.0f, 0.005f), "直立で足の裏が地面（高さ 0）に付く");
        Check(Near(highest, kHeight, 0.005f), "直立でメッシュの上端が身長と同じ");

        // 継ぎ目と両端を共有する閉じた面。隣り合う三角形が辺を逆向きに 1 回ずつ使う。
        std::map<std::pair<uint32_t, uint32_t>, int> edges;
        std::array<int, kPartCount> vertices{}, faces{};
        bool clean = partsInRange;
        for (const auto& vertex : mesh.vertices) {
            clean &= Near(XMVectorGetX(XMVector3Length(XMLoadFloat3(&vertex.normal))), 1.0f, 1e-4f);
            if (partsInRange) ++vertices[static_cast<size_t>(vertex.uv.x)];
        }
        for (size_t i = 0; clean && i < mesh.indices.size(); i += 3) {
            const auto a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
            if (std::max({a, b, c}) >= mesh.vertices.size()) {
                clean = false;
                break;
            }
            const auto& va = mesh.vertices[a];
            const auto& vb = mesh.vertices[b];
            const auto& vc = mesh.vertices[c];
            clean &= va.uv.x == vb.uv.x && va.uv.x == vc.uv.x;
            const XMVECTOR ab = XMLoadFloat3(&vb.position) - XMLoadFloat3(&va.position);
            const XMVECTOR ac = XMLoadFloat3(&vc.position) - XMLoadFloat3(&va.position);
            clean &= XMVectorGetX(XMVector3LengthSq(XMVector3Cross(ab, ac))) > 0.0f;
            ++faces[static_cast<size_t>(va.uv.x)];
            ++edges[{a, b}];
            ++edges[{b, c}];
            ++edges[{c, a}];
        }
        Check(clean, "人形の各面は一つのパーツに属し、面積があり、頂点法線が単位長");
        for (const auto& [edge, count] : edges) {
            clean &= count == 1 && edges.contains({edge.second, edge.first});
        }
        Check(clean, "人形の面に穴や辺の重複がない");
        // 閉じた三角形メッシュでは辺数は面数の 3/2。各パーツのオイラー標数は 2。
        for (size_t i = 0; i < kPartCount; ++i) clean &= 2 * vertices[i] - faces[i] == 4;
        Check(clean, "各パーツが球面と同じオイラー標数を持つ");

        // 行列は回転と平行移動だけ（法線を同じ行列で回せる）。
        bool rigid = true;
        const XMMATRIX root = XMMatrixRotationY(0.7f) * XMMatrixTranslation(10.0f, 5.0f, -3.0f);
        for (const XMFLOAT4X4& stored : PartTransforms(rest, root)) {
            const XMMATRIX m = XMLoadFloat4x4(&stored);
            for (int axis = 0; axis < 3; ++axis) rigid &= Near(XMVectorGetX(XMVector3Length(m.r[axis])), 1.0f, 1e-4f);
            rigid &= Near(XMVectorGetX(XMMatrixDeterminant(m)), 1.0f, 1e-3f);
        }
        Check(rigid, "パーツの行列は拡大も鏡映も含まない");
    }

    Section("歩行モード: 移動");
    {
        // 進む向き（X）には平らで、横（Z）へ傾いた地面。速さは変わらず、高さだけ地形に付く。
        const GroundHeight slope = [](float, float z) { return z * 0.1f; };
        WalkController walker;
        walker.Place(0.0f, 0.0f, 0.0f, slope);
        WalkInput input;
        input.moveX = 2.0f;  // 長さは見ない（向きだけ）
        for (int i = 0; i < 600; ++i) walker.Update(1.0f / 60.0f, input, slope, 1000.0f);
        Check(Near(walker.Speed(), kWalkSpeed, 0.01f), "歩きの速さへ落ち着く（1.4 m/s）");
        Check(walker.X() > 13.0f && walker.X() < 14.0f, "10 秒でおよそ 14 m 進む");
        walker.Place(walker.X(), 20.0f, walker.Heading(), slope);
        Check(Near(walker.Y(), 2.0f, 1e-4f), "高さは地形に付く");
        for (int i = 0; i < 120; ++i) walker.Update(1.0f / 60.0f, input, slope, 1000.0f);
        Check(Near(walker.Heading(), 3.14159265f * 0.5f, 0.01f), "進む向き（+X）を向く");

        input.gait = Gait::Run;
        for (int i = 0; i < 120; ++i) walker.Update(1.0f / 60.0f, input, slope, 1000.0f);
        Check(Near(walker.Speed(), kRunSpeed, 0.05f), "走りの速さへ移る（5 m/s）");

        input = {};
        for (int i = 0; i < 120; ++i) walker.Update(1.0f / 60.0f, input, slope, 1000.0f);
        Check(walker.Speed() < 0.01f, "入力を離すと止まる");
        Check(Near(walker.Heading(), 3.14159265f * 0.5f, 0.01f), "止まっても向きは残る");

        input.moveX = 1.0f;
        input.gait = Gait::FastTravel;
        for (int i = 0; i < 6000; ++i) walker.Update(1.0f / 60.0f, input, slope, 50.0f);
        Check(Near(walker.X(), 50.0f, 1e-3f), "歩ける範囲の端で止まる");
        Check(walker.Speed() == 0.0f, "範囲の端へ押し続けても足踏みしない");

        const float before = walker.X();
        walker.Update(5.0f, WalkInput{-1.0f, 0.0f, Gait::FastTravel}, slope, 50.0f);
        Check(before - walker.X() < kFastTravelSpeed * 0.11f, "長く止まったフレームの後でも跳ばない");
    }

    Section("歩行モード: カーソルを放す・留める");
    {
        using tg::WalkMouse;
        WalkMouse mouse;
        WalkMouse::Input idle;
        idle.seconds = 0.1f;
        const auto with = [&](auto set) {
            WalkMouse::Input in = idle;
            set(in);
            return in;
        };
        mouse.Update(idle);
        Check(mouse.Looking() && !mouse.released, "はじめは、マウスで見回す");
        mouse.Update(with([](auto& in) { in.toggle = true; }));
        Check(mouse.released && !mouse.Looking(), "Tab でカーソルを放す");
        mouse.Update(with([](auto& in) { in.moved = true; in.hovered = true; }));
        mouse.Update(with([](auto& in) { in.leftClicked = true; }));
        Check(mouse.released, "動かしても、パネルをクリックしても、放したまま");
        mouse.Update(with([](auto& in) { in.rightClicked = in.rightDown = true; }));
        Check(!mouse.Looking(), "パネルの上から始めた右ドラッグでは見回さない");
        mouse.Update(idle);
        mouse.Update(with([](auto& in) { in.hovered = in.rightClicked = in.rightDown = true; }));
        mouse.Update(with([](auto& in) { in.rightDown = in.moved = true; }));
        Check(mouse.Looking() && mouse.released, "ビューポートの右ドラッグで、放したまま見回す（外へ出ても続く）");
        mouse.Update(idle);
        Check(!mouse.Looking(), "右ボタンを放すと、カーソルが戻る");
        mouse.Update(with([](auto& in) { in.hovered = in.leftClicked = true; }));
        Check(mouse.Looking() && !mouse.released, "ビューポートのクリックで、見回しに戻る");

        mouse.Update(with([](auto& in) { in.pad = in.moved = true; }));
        Check(!mouse.released, "マウスを動かしている間は、ゲームパッドに触れても放さない");
        for (int i = 0; i < 6; ++i) mouse.Update(with([](auto& in) { in.pad = true; }));
        Check(mouse.released && mouse.Hidden(true, true) && !mouse.Hidden(true, false), "ゲームパッドで放したカーソルは、動かすまで隠す（パネルの上では隠さない）");
        mouse.Update(with([](auto& in) { in.pad = in.moved = true; }));
        Check(mouse.released && !mouse.Hidden(true, true), "動かすと、すぐ出る");
        for (int i = 0; i < 21; ++i) mouse.Update(with([](auto& in) { in.pad = true; }));
        Check(mouse.Hidden(true, true) && !mouse.Hidden(false, true), "2 秒触らなければ隠す。キーボードで歩いている間は隠さない");
    }

    Section("歩行モード: Xbox コントローラー");
    {
        tg::WalkGamepad gamepad;
        XINPUT_GAMEPAD raw{};
        bool connected = false;
        int reads = 0;
        const auto read = [&](DWORD slot, XINPUT_STATE* state) -> DWORD {
            ++reads;
            if (!connected || slot != 2) return ERROR_DEVICE_NOT_CONNECTED;
            state->Gamepad = raw;
            return ERROR_SUCCESS;
        };
        const float dt = 1.0f / 60.0f;
        gamepad.Poll(dt, read);
        const int initialReads = reads;
        Check(!gamepad.Poll(dt, read).Active() && reads == initialReads, "未接続時は毎フレーム探索しない");
        connected = true;
        raw.sThumbLX = XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE;
        raw.sThumbRY = -XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE;
        raw.bRightTrigger = XINPUT_GAMEPAD_TRIGGER_THRESHOLD;
        raw.wButtons = XINPUT_GAMEPAD_B;
        Check(!gamepad.Poll(1.0f, read).Active() && gamepad.Connected(), "途中接続時の B 長押しとデッドゾーン内の入力を無視する");
        raw = {};
        raw.sThumbLY = (32767 + XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE) / 2;
        const auto half = gamepad.Poll(dt, read);
        WalkController walker;
        for (int i = 0; i < 60; ++i) walker.Update(dt, {half.right, half.forward}, {}, 100.0f);
        Check(Near(walker.Speed(), kWalkSpeed * 0.5f, 0.001f), "左スティックの有効範囲の半分で歩行速度も半分になる");
        raw.sThumbLX = -32768;
        raw.sThumbLY = 32767;
        raw.sThumbRX = raw.sThumbRY = 32767;
        raw.bRightTrigger = 255;
        raw.wButtons = XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_B | XINPUT_GAMEPAD_A;
        const auto diagonal = gamepad.Poll(dt, read);
        Check(diagonal.jump && !gamepad.Poll(dt, read).jump, "A は押した瞬間にだけ跳ぶ");
        Check(Near(std::hypot(diagonal.right, diagonal.forward), 1.0f, 1e-5f) && diagonal.right < 0 && diagonal.forward > 0,
              "左上へ倒し切っても移動量は 1");
        Check(diagonal.yaw < 0 && diagonal.pitch < 0 && diagonal.zoom > 0, "右スティックの右上で右上を向き、十字キー上で寄る");
        Check(diagonal.run == 1 && diagonal.fast && diagonal.exit && !gamepad.Poll(dt, read).exit,
              "RT と RB を読み、B は押した瞬間にだけ終了する");
        raw = {};
        gamepad.Poll(dt, read);
        raw.bLeftTrigger = 255;
        raw.wButtons = XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_X | XINPUT_GAMEPAD_Y | XINPUT_GAMEPAD_DPAD_LEFT;
        const auto drive = gamepad.Poll(dt, read);
        const auto held = gamepad.Poll(dt, read);
        Check(drive.brake == 1 && held.brake == 1 && drive.handbrake && held.handbrake,
              "LT はブレーキ、A は押している間サイドブレーキになる");
        Check(drive.view && drive.recover && drive.board && !held.view && !held.recover && !held.board && drive.lamps && !held.lamps,
              "LB の視点の切り替え、X の起こす操作、Y の乗り降り、十字キー左の前照灯は、押した瞬間にだけ効く");
        connected = false;
        Check(!gamepad.Poll(dt, read).Active() && !gamepad.Connected(), "切断したフレームで移動・視点・ボタンの入力が消える");
    }

    Section("歩行モード: 操作への応答");
    {
        const GroundHeight flat = [](float, float) { return 0.0f; };
        for (const int fps : {20, 60, 120}) {
            const float dt = 1.0f / static_cast<float>(fps);
            WalkController walker;
            walker.Place(0.0f, 0.0f, 0.0f, flat);
            const WalkInput run{0.0f, 1.0f, Gait::Run};
            for (int i = 0; i < fps / 10; ++i) walker.Update(dt, run, flat, 100.0f);
            Check(walker.Speed() > 0.7f * kRunSpeed, "走り出しの 0.1 秒で目標の 7 割を超える");
            for (int i = 0; i < fps; ++i) walker.Update(dt, run, flat, 100.0f);
            const float start = walker.Z();
            for (int i = 0; i < fps / 2; ++i) walker.Update(dt, {}, flat, 100.0f);
            Check(walker.Speed() == 0.0f && Near(walker.Z() - start, 0.192f, 0.002f),
                  "走りから離したときの停止距離は FPS によらず約 19 cm");
        }
        WalkController walker;
        Locomotion motion;
        const float dt = 1.0f / 60.0f;
        walker.Place(0.0f, 0.0f, 0.0f, flat);
        motion.Reset({}, flat);
        const auto advance = [&](float direction) {
            walker.Update(dt, {0.0f, direction, Gait::Walk}, flat, 100.0f);
            return motion.Update(dt, {walker.X(), walker.Z(), walker.Heading(), walker.VelocityX(), walker.VelocityZ()}, flat);
        };
        advance(1.0f);
        Check(motion.InStance(0) != motion.InStance(1), "最初の入力で片足を踏み出す");
        for (int i = 0; i < 60; ++i) advance(1.0f);
        const Pose turning = advance(-1.0f);
        Check(std::abs(walker.Heading()) > 0.2f && walker.VelocityZ() > 0.0f, "反転入力で速度より先に向きを変える");
        Check(turning.hints[static_cast<size_t>(Part::Head)].x * walker.Heading() > 0.0f, "顔が旋回方向を先に向く");
        for (int i = 0; i < 15; ++i) advance(-1.0f);
        Check(std::abs(walker.Heading()) > 3.13f && walker.VelocityZ() < -1.3f, "切り返しから約 0.25 秒で反対を向く");
        motion.Reset({}, flat);
        motion.Update(dt, {0.0f, 0.001f, 0.0f, 0.0f, 0.06f}, flat);
        Check(motion.InStance(0) != motion.InStance(1), "急坂での低速移動でも遊脚を始める");
        walker.Place(0.0f, 0.0f, 0.0f, flat);
        motion.Reset({}, flat);
        float maxDrop = 0.0f;
        for (int i = 0; i < 180; ++i) {
            const float previous[2] = {motion.FootTip(0).y, motion.FootTip(1).y};
            walker.Update(dt, i < 90 ? WalkInput{0.0f, 1.0f, Gait::Run} : WalkInput{}, flat, 100.0f);
            motion.Update(dt, {walker.X(), walker.Z(), walker.Heading(), walker.VelocityX(), walker.VelocityZ()}, flat);
            if (i >= 90) {
                for (int foot = 0; foot < 2; ++foot) maxDrop = std::max(maxDrop, previous[foot] - motion.FootTip(foot).y);
            }
        }
        Check(maxDrop < 0.06f && motion.InStance(0) && motion.InStance(1), "走りから止まるときに足を徐々に下ろして両足で立つ");
    }

    Section("歩行モード: 旋回中の脚の間隔");
    {
        const GroundHeight flat = [](float, float) { return 0.0f; };
        const float dt = 1.0f / 60.0f;
        for (const auto gait : {Gait::Walk, Gait::Run}) {
            float feet = 1, knees = 1, ankles = 1;
            for (const float turn : {1.5707963f, -1.5707963f, 3.1415926f, -3.1415926f}) {
                // 踏み出す側、着地直前、両足支持など異なるタイミングで向きを変える。
                for (int start = 0; start < 63; start += 3) {
                    WalkController walker;
                    Locomotion motion;
                    walker.Place(0, 0, 0, flat);
                    motion.Reset({}, flat);
                    for (int i = -start; i < 90; ++i) {
                        const float angle = i < 0 ? 0.0f : turn;
                        const WalkInput input{std::sin(angle), std::cos(angle), gait};
                        walker.Update(dt, i < 42 ? input : WalkInput{}, flat, 100.0f);
                        const Pose pose = motion.Update(dt, {walker.X(), walker.Z(), walker.Heading(),
                                                            walker.VelocityX(), walker.VelocityZ()}, flat);
                        if (i < 0) continue;
                        const auto x = [&](Joint joint) { return pose.joints[static_cast<size_t>(joint)].x; };
                        feet = std::min(feet, std::min(x(Joint::ToeL), x(Joint::HeelL)) - std::max(x(Joint::ToeR), x(Joint::HeelR)));
                        ankles = std::min(ankles, x(Joint::AnkleL) - x(Joint::AnkleR));
                        knees = std::min(knees, x(Joint::KneeL) - x(Joint::KneeR));
                    }
                }
            }
            // 靴の最大幅（約 11 cm）を確保する。
            Check(feet > 0.11f && ankles > 0.11f, "直角・反転・停止で左右の靴と足首が交差しない");
            Check(knees > 0.105f, "踏み替え中も左右の膝が交差しない");
        }
    }

    Section("歩行モード: 傾斜と速さ");
    {
        Check(Near(SlopeSpeedFactor(0.0f), 1.0f, 1e-5f), "平地は 1 倍");
        Check(SlopeSpeedFactor(-0.05f) > SlopeSpeedFactor(0.0f) && SlopeSpeedFactor(-0.05f) > SlopeSpeedFactor(-0.10f),
              "緩い下り（-5 %）が一番速い");
        Check(Near(SlopeSpeedFactor(0.3f), std::exp(-3.5f * 0.35f) / std::exp(-3.5f * 0.05f), 1e-5f),
              "30 % の登りは Tobler の関数どおり（0.35 倍）");
        Check(SlopeSpeedFactor(kSlopeLimitEnd) == 0.0f && SlopeSpeedFactor(-kSlopeLimitEnd) == 0.0f,
              "40° から先は登れず、下れない");

        // X 方向に 30 % の登り。
        const GroundHeight climb = [](float x, float) { return x * 0.3f; };
        WalkController walker;
        walker.Place(0.0f, 0.0f, 0.0f, climb);
        WalkInput input;
        input.moveX = 1.0f;
        for (int i = 0; i < 300; ++i) walker.Update(1.0f / 60.0f, input, climb, 1000.0f);
        Check(Near(walker.Speed(), kWalkSpeed * SlopeSpeedFactor(0.3f), 0.01f) && Near(walker.Grade(), 0.3f, 1e-3f),
              "登りでは遅くなる");
        input.moveX = 0.0f;
        input.moveZ = 1.0f;
        for (int i = 0; i < 300; ++i) walker.Update(1.0f / 60.0f, input, climb, 1000.0f);
        Check(Near(walker.Speed(), kWalkSpeed, 0.01f), "斜面を横切るなら平地と同じ速さ");

        // 45° の壁。
        const GroundHeight wall = [](float x, float) { return x; };
        walker.Place(0.0f, 0.0f, 0.0f, wall);
        input = {};
        input.moveX = 1.0f;
        input.gait = Gait::Run;
        for (int i = 0; i < 300; ++i) walker.Update(1.0f / 60.0f, input, wall, 1000.0f);
        Check(walker.X() < 0.01f, "45° の斜面は登れない");
        input.gait = Gait::FastTravel;
        for (int i = 0; i < 60; ++i) walker.Update(1.0f / 60.0f, input, wall, 1000.0f);
        Check(walker.X() > 20.0f, "高速移動は傾斜に依らず進む");
    }

    Section("歩行モード: ジャンプ");
    {
        const GroundHeight flat = [](float, float) { return 0.0f; };
        const float dt = 1.0f / 60.0f;
        for (const float height : {0.5f, 3.0f}) {
            WalkController walker;
            walker.Place(0.0f, 0.0f, 0.0f, flat);
            WalkInput input;
            input.jump = true;
            input.jumpHeight = height;
            float top = 0.0f;
            int frames = 0;
            walker.Update(dt, input, flat, 100.0f);
            input.jump = false;
            while (walker.Airborne() && frames < 600) {
                top = std::max(top, walker.Y());
                walker.Update(dt, input, flat, 100.0f);
                ++frames;
            }
            const float airTime = 2.0f * std::sqrt(2.0f * height / kGravity);
            Check(Near(top, height, 0.02f), "指定した高さまで上がる");
            Check(Near(static_cast<float>(frames + 1) * dt, airTime, 2.5f * dt) && walker.Y() == 0.0f && walker.VelocityY() == 0.0f,
                  "放物線の時間で地面へ戻り、着地で止まる");
        }
        {
            // 助走つき。空中では入力を離しても水平の速度を保ち、着地してから止まる。
            WalkController walker;
            walker.Place(0.0f, 0.0f, 0.0f, flat);
            WalkInput run{0.0f, 1.0f, Gait::Run};
            for (int i = 0; i < 60; ++i) walker.Update(dt, run, flat, 100.0f);
            WalkInput jump;
            jump.jump = true;
            walker.Update(dt, jump, flat, 100.0f);
            for (int i = 0; i < 10; ++i) walker.Update(dt, {}, flat, 100.0f);
            Check(walker.Airborne() && Near(walker.Speed(), kRunSpeed, 0.05f), "空中では踏み切ったときの速さを保つ");
            for (int i = 0; i < 60; ++i) walker.Update(dt, {}, flat, 100.0f);
            Check(!walker.Airborne() && walker.Speed() == 0.0f, "着地してから止まる");
            // 登りの斜面へ跳び込んでも潜らない。
            const GroundHeight ramp = [](float, float z) { return std::max(0.0f, z - 2.0f); };
            walker.Place(0.0f, 0.0f, 0.0f, ramp);
            for (int i = 0; i < 60; ++i) walker.Update(dt, run, ramp, 100.0f);
            bool above = true;
            walker.Update(dt, jump, ramp, 100.0f);
            for (int i = 0; i < 120; ++i) {
                walker.Update(dt, run, ramp, 100.0f);
                above &= walker.Y() >= ramp(walker.X(), walker.Z()) - 1e-4f;
            }
            Check(above && !walker.Airborne(), "斜面へ跳び込んでも地面より下へ行かない");
        }
        {
            // 床の縁から踏み出すと、吸い付かずに落ちる。急な下り坂を走っても落ちた扱いにはならない。
            const GroundHeight deck = [](float, float z) { return z < 2.0f ? 1.5f : 0.0f; };
            const GroundHeight steep = [](float, float z) { return -0.6f * z; };
            WalkController walker;
            walker.Place(0.0f, 0.0f, 0.0f, deck);
            const WalkInput run{0.0f, 1.0f, Gait::Run};
            int falling = 0;
            float highest = 0.0f;
            for (int i = 0; i < 120; ++i) {
                walker.Update(dt, run, deck, 100.0f);
                if (walker.Airborne()) {
                    if (falling++ == 0) highest = walker.Y();
                }
            }
            Check(Near(falling * dt, std::sqrt(2.0f * 1.5f / 9.8f), 0.06f) && highest > 1.4f && !walker.Airborne() && walker.Y() == 0.0f,
                  "床の縁から踏み出すと、高さに応じた時間をかけて落ちる");
            walker.Place(0.0f, 0.0f, 0.0f, steep);
            bool grounded = true;
            for (int i = 0; i < 120; ++i) {
                walker.Update(dt, run, steep, 100.0f);
                grounded &= !walker.Airborne();
            }
            grounded &= walker.Z() > 0.5f;
            Check(grounded, "急な下り坂を走っても足が地面から離れない");
            // 壁に当たると、壁へ向かう速度だけが消える。
            const float along = walker.VelocityX();
            walker.Block(0.0f, -1.0f);
            Check(walker.Speed() < 1e-4f && Near(walker.VelocityX(), along, 1e-6f), "壁へ向かう速度を消す");
            for (int i = 0; i < 60; ++i) walker.Update(dt, run, flat, 100.0f);
            const float speed = walker.Speed();
            walker.Block(0.0f, 1.0f);
            Check(Near(walker.Speed(), speed, 1e-6f), "壁から離れる速度は残す");
        }
        for (const bool running : {false, true}) {
            // 姿勢。空中では両足が離れ、足は地面に潜らず、脚の長さは変わらない。着地で腰が沈んで戻る。
            WalkController walker;
            Locomotion motion;
            walker.Place(0.0f, 0.0f, 0.0f, flat);
            motion.Reset({}, flat);
            const WalkInput move = running ? WalkInput{0.0f, 1.0f, Gait::Run} : WalkInput{};
            bool lifted = true, clear = true, rigid = true, landed = false, continuous = true;
            float lowest = 10.0f, apexToe = 0.0f, previousPelvis = 0.0f;
            const auto step = [&](WalkInput input) {
                walker.Update(dt, input, flat, 100.0f);
                const Pose pose = motion.Update(dt, {walker.X(), walker.Z(), walker.Heading(), walker.VelocityX(), walker.VelocityZ(),
                                                     BodyState{}.bounce, walker.Height(), walker.VelocityY(), walker.Airborne()}, flat);
                rigid &= Near(Distance(pose, Joint::HipL, Joint::KneeL), kThighLength, 2e-3f) &&
                         Near(Distance(pose, Joint::KneeR, Joint::AnkleR), kShinLength, 2e-3f);
                for (const Joint joint : {Joint::ToeL, Joint::ToeR, Joint::HeelL, Joint::HeelR}) {
                    clear &= pose.joints[static_cast<size_t>(joint)].y + walker.Y() > 0.02f;
                }
                return pose.joints[static_cast<size_t>(Joint::Pelvis)].y + walker.Y();
            };
            for (int i = 0; i < 90; ++i) previousPelvis = step(move);
            const float standing = previousPelvis;
            WalkInput jump = move;
            jump.jump = true;
            for (int i = 0; i < 120; ++i) {
                const bool wasAirborne = walker.Airborne();
                const float pelvis = step(i == 0 ? jump : move);
                continuous &= std::abs(pelvis - previousPelvis) < 0.09f;
                previousPelvis = pelvis;
                if (walker.Airborne()) {
                    lifted &= !motion.InStance(0) && !motion.InStance(1);
                    if (std::abs(walker.VelocityY()) < 0.3f) apexToe = std::min(motion.FootTip(0).y, motion.FootTip(1).y);
                } else if (wasAirborne) {
                    // 走りながらの着地は、同じフレームで後ろの足が次の 1 歩を踏み出す。
                    landed = running ? motion.InStance(0) || motion.InStance(1) : motion.InStance(0) && motion.InStance(1);
                } else if (i > 0) {
                    lowest = std::min(lowest, pelvis);
                }
            }
            Check(lifted && landed, "空中では両足が離れ、着地で足が着く");
            Check(clear && rigid, "跳んでいる間も足が地面に潜らず、腿と脛の長さが変わらない");
            Check(apexToe > 0.4f, "頂点では足が体と一緒に上がっている");
            Check(continuous, "踏み切りと着地で骨盤が跳ばない");
            Check(lowest < standing - (running ? 0.04f : 0.06f) && (running || Near(previousPelvis, standing, 0.01f)),
                  "着地で腰を沈めて受け、元の高さへ戻る");
        }
        for (const Gait gait : {Gait::Walk, Gait::Run}) {
            // 移動中のジャンプ。空中で前足と逆の腕を振り出し、着地で後ろ足を地面へ瞬間移動させずそのまま次の歩へつなぐ。
            WalkController walker;
            Locomotion motion;
            walker.Place(0.0f, 0.0f, 0.0f, flat);
            motion.Reset({}, flat);
            const WalkInput move{0.0f, 1.0f, gait};
            Pose lastPose{};
            for (int i = 0; i < 90; ++i) {
                walker.Update(dt, move, flat, 100.0f);
                lastPose = motion.Update(dt, {walker.X(), walker.Z(), walker.Heading(), walker.VelocityX(), walker.VelocityZ(),
                                              BodyState{}.bounce, walker.Height(), walker.VelocityY(), walker.Airborne()}, flat);
            }
            WalkInput jump = move;
            jump.jump = true;
            float armOpposition = 0.0f, maxFootDrop = 0.0f;
            bool singlePlant = false, resumedAlternating = false;
            int postLandLifts = 0;
            bool prevStance[2] = {true, true};
            for (int i = 0; i < 120; ++i) {
                const bool wasAirborne = walker.Airborne();
                const float prevTipY[2] = {motion.FootTip(0).y, motion.FootTip(1).y};
                walker.Update(dt, i == 0 ? jump : move, flat, 100.0f);
                lastPose = motion.Update(dt, {walker.X(), walker.Z(), walker.Heading(), walker.VelocityX(), walker.VelocityZ(),
                                              BodyState{}.bounce, walker.Height(), walker.VelocityY(), walker.Airborne()}, flat);
                const auto z = [&](Joint joint) { return lastPose.joints[static_cast<size_t>(joint)].z; };
                if (walker.Airborne()) {
                    armOpposition += (z(Joint::HandTipL) - z(Joint::HandTipR)) * (z(Joint::ToeL) - z(Joint::ToeR));
                } else if (wasAirborne) {
                    singlePlant = motion.InStance(0) != motion.InStance(1);
                    for (int foot = 0; foot < 2; ++foot) {
                        if (!motion.InStance(foot)) maxFootDrop = std::max(maxFootDrop, std::abs(prevTipY[foot] - motion.FootTip(foot).y));
                    }
                } else if (i > 5) {
                    for (int foot = 0; foot < 2; ++foot) {
                        if (!motion.InStance(foot) && prevStance[foot]) ++postLandLifts;
                    }
                    if (std::abs(z(Joint::ToeL) - z(Joint::ToeR)) > 0.35f) resumedAlternating = true;
                }
                prevStance[0] = motion.InStance(0);
                prevStance[1] = motion.InStance(1);
            }
            Check(armOpposition < -0.5f, "移動ジャンプの空中では前足と逆の腕を前へ振り出す");
            Check(singlePlant && maxFootDrop < 0.04f, "移動ジャンプの着地では前足で受け、後ろ足が空中で跳ばずに遊脚へ移る");
            Check(postLandLifts >= 2 && resumedAlternating, "移動ジャンプの着地後に歩幅を保って交互の歩容へ戻る");
        }
    }

    Section("歩行モード: 高速移動の歩調");
    {
        const GroundHeight flat = [](float, float) { return 0.0f; };
        const float dt = 1.0f / 60.0f;
        const auto cycles = [&](float speed, bool& sound) {
            Locomotion motion;
            motion.Reset({}, flat);
            float z = 0.0f, previous = 0.0f;
            int wraps = 0;
            for (int i = 0; i < 240; ++i) {
                z += speed * dt;
                const Pose pose = motion.Update(dt, {0, z, 0, 0, speed}, flat);
                if (i >= 120 && motion.Phase() < previous) ++wraps;
                previous = motion.Phase();
                sound &= Near(Distance(pose, Joint::HipL, Joint::KneeL), kThighLength, 2e-3f) &&
                         Near(Distance(pose, Joint::KneeR, Joint::AnkleR), kShinLength, 2e-3f);
                for (int foot = 0; foot < 2; ++foot) sound &= motion.FootTip(foot).y > 0.02f;
            }
            return wraps;
        };
        bool sound = true;
        const int run = cycles(6.0f, sound), fast = cycles(kFastTravelSpeed, sound);
        Check(run == 3, "走り 6 m/s は 2 秒で約 3 周");
        Check(fast == 5, "高速移動は 1 周 0.4 秒（2 秒で 5 周）まで歩調を詰める");
        Check(sound, "高速移動でも脚の長さが変わらず、足が地面に潜らない");
    }

    Section("歩行モード: 歩ける面");
    {
        // 高さ 1 m の水平な四角（0〜4 m）、その上に傾いた四角（X とともに 2 → 4 m）、立った壁。
        tg::renderer::MeshData mesh;
        const auto vertex = [&](float x, float y, float z) {
            tg::renderer::MeshVertex v{};
            v.position = {x, y, z};
            mesh.vertices.push_back(v);
        };
        const auto quad = [&](uint32_t base) {
            for (const uint32_t i : {0u, 1u, 2u, 2u, 1u, 3u}) mesh.indices.push_back(base + i);
        };
        vertex(0, 1, 0); vertex(0, 1, 4); vertex(4, 1, 0); vertex(4, 1, 4);
        quad(0);
        vertex(0, 2, 0); vertex(0, 2, 4); vertex(4, 4, 0); vertex(4, 4, 4);
        quad(4);
        vertex(10, 0, 0); vertex(10, 0, 4); vertex(10, 5, 0); vertex(10, 5, 4);
        quad(8);
        WalkSurface surface;
        float y = 0.0f;
        Check(surface.Empty() && !surface.Height(1.0f, 1.0f, -10.0f, 10.0f, y), "作る前は面が無い");
        surface.Add(mesh);
        surface.Build();
        Check(surface.TriangleCount() == 4, "立った三角形は入れない");
        Check(surface.Height(1.0f, 1.0f, 0.0f, 1.5f, y) && Near(y, 1.0f, 1e-4f), "範囲の中の面の高さを返す");
        Check(surface.Height(1.0f, 3.0f, 0.0f, 10.0f, y) && Near(y, 2.5f, 1e-4f), "重なっていれば高いほう（傾いた面は補間）");
        Check(!surface.Height(1.0f, 1.0f, 1.2f, 2.0f, y), "範囲の外の面は返さない");
        Check(!surface.Height(5.0f, 1.0f, -10.0f, 10.0f, y) && !surface.Height(-1.0f, 1.0f, -10.0f, 10.0f, y) &&
                  !surface.Height(10.0f, 2.0f, -10.0f, 10.0f, y), "面の外では返さない");
        Check(surface.Height(4.0f, 4.0f, 0.0f, 1.5f, y) && Near(y, 1.0f, 1e-4f), "縁の上でも返す");
        surface.Clear();
        Check(surface.Empty() && !surface.Height(1.0f, 1.0f, -10.0f, 10.0f, y), "消すと面が無い");
    }

    Section("歩行モード: 歩容");
    {
        // 歩容を 1 つの条件で回して、数を数える。
        struct Result {
            float maxSlide = 0.0f;       // 接地中の爪先が動いた量の最大（m）
            float maxBoneError = 0.0f;   // 腿・脛の長さの狂いの最大（m）
            float lowestFoot = 1.0e9f;   // 足の関節の、地面からの高さの最小（m）
            float minKnee = 1.0e9f, maxKnee = 0.0f;  // 膝の、体の真下の地面からの高さ
            int lifts = 0;               // 遊脚を始めた回数
            int bothSwing = 0, bothStance = 0, frames = 0;
            bool kneesForward = true;
            float lean = 0.0f;           // 終わりの前傾（rad）
            float maxElbow = 0.0f;       // 肘の曲げの最大（rad）
            float maxArmError = 0.0f;    // 上腕・前腕の長さの狂いの最大（m）
            float opposition = 0.0f;     // 手の前後の差 × 足の前後の差の合計（腕が脚と逆なら負）
            float handBack = 0.0f, elbowBack = 0.0f;
            float handWidth = 0.0f, hipHeight = 0.0f, chestSide = 0.0f;
            float kneeOpposition = 0.0f;
            int toeUpStance = 0;         // 接地した足の爪先が踵より 2 cm 以上高いフレーム（踵からの着地）
            int swingHeelScrapes = 0;    // 遊脚中に踵が地面を擦るフレーム
            float maxMidSwingHeel = 0.0f;  // 支持脚の横から前へ振り出す間の、踵の地面からの高さの最大（m）
            float footSide = 0.0f;       // 左足のねじれの向きの横成分の平均（足の裏が横へ傾くと 0 から外れる）
            float headForward = 0.0f;    // 頭の骨（付け根から頭頂）の前への傾きの最大（rad）
        };
        const auto run = [](const GroundHeight& ground, float moveX, float moveZ, Gait gait, int warmup, int frames) {
            WalkController walker;
            Locomotion gaitState;
            walker.Place(0.0f, 0.0f, std::atan2(moveX, moveZ), ground);
            gaitState.Reset({0.0f, 0.0f, walker.Heading()}, ground);
            WalkInput input{moveX, moveZ, gait};
            Result result;
            bool wasStance[2] = {true, true};
            XMFLOAT3 lastTip[2] = {gaitState.FootTip(0), gaitState.FootTip(1)};
            for (int frame = 0; frame < warmup + frames; ++frame) {
                walker.Update(1.0f / 60.0f, input, ground, 10000.0f);
                const BodyState body{walker.X(), walker.Z(), walker.Heading(), walker.VelocityX(), walker.VelocityZ()};
                const Pose pose = gaitState.Update(1.0f / 60.0f, body, ground);
                const bool measure = frame >= warmup;
                for (int foot = 0; foot < 2; ++foot) {
                    const bool stance = gaitState.InStance(foot);
                    const XMFLOAT3 tip = gaitState.FootTip(foot);
                    if (measure && stance && wasStance[foot]) {
                        result.maxSlide = std::max(result.maxSlide, std::hypot(tip.x - lastTip[foot].x, tip.z - lastTip[foot].z));
                    }
                    if (measure && !stance && wasStance[foot]) ++result.lifts;
                    wasStance[foot] = stance;
                    lastTip[foot] = tip;
                }
                if (!measure) continue;
                ++result.frames;
                if (!gaitState.InStance(0) && !gaitState.InStance(1)) ++result.bothSwing;
                if (gaitState.InStance(0) && gaitState.InStance(1)) ++result.bothStance;
                // 姿勢は人形の座標系（+Z が正面、原点は体の真下の地面）。ワールドへ戻して地面と比べる。
                const float fx = std::sin(body.heading), fz = std::cos(body.heading);
                const float lx = std::cos(body.heading), lz = -std::sin(body.heading);
                const float baseY = ground(body.x, body.z);
                {
                    const auto at = [&](Joint joint) { return pose.joints[static_cast<size_t>(joint)]; };
                    result.opposition += (at(Joint::HandTipL).z - at(Joint::HandTipR).z) * (at(Joint::ToeL).z - at(Joint::ToeR).z);
                    result.kneeOpposition += (at(Joint::HandTipL).z - at(Joint::HandTipR).z) * (at(Joint::KneeL).z - at(Joint::KneeR).z);
                    result.handBack = std::max(result.handBack, at(Joint::Pelvis).z - at(Joint::HandTipL).z);
                    result.elbowBack = std::max(result.elbowBack, at(Joint::Pelvis).z - at(Joint::ElbowL).z);
                    result.handWidth += (at(Joint::HandTipL).x - at(Joint::HandTipR).x) / static_cast<float>(frames);
                    result.hipHeight += at(Joint::Pelvis).y / static_cast<float>(frames);
                    result.chestSide += (at(Joint::NeckBase).x - at(Joint::Pelvis).x) / static_cast<float>(frames);
                    result.footSide += pose.hints[static_cast<size_t>(Part::FootL)].x / static_cast<float>(frames);
                    const XMFLOAT3 headBase = at(Joint::HeadBase), headTop = at(Joint::HeadTop);
                    result.headForward = std::max(result.headForward, std::atan2(headTop.z - headBase.z, headTop.y - headBase.y));
                }
                result.lean = gaitState.Lean();
                for (int foot = 0; foot < 2; ++foot) {
                    const size_t offset = foot == 0 ? 0 : kSideJointCount;
                    const auto joint = [&](Joint left) { return pose.joints[static_cast<size_t>(left) + offset]; };
                    const auto length = [](const XMFLOAT3& a, const XMFLOAT3& b) {
                        return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
                    };
                    {
                        const XMFLOAT3 shoulder = joint(Joint::ShoulderL), elbow = joint(Joint::ElbowL), wrist = joint(Joint::WristL);
                        const float upper = length(shoulder, elbow), lower = length(elbow, wrist);
                        result.maxArmError = std::max({result.maxArmError, std::abs(upper - 0.2912f), std::abs(lower - 0.2619f)});
                        const float cosine = ((elbow.x - shoulder.x) * (wrist.x - elbow.x) + (elbow.y - shoulder.y) * (wrist.y - elbow.y) +
                                              (elbow.z - shoulder.z) * (wrist.z - elbow.z)) / (upper * lower);
                        result.maxElbow = std::max(result.maxElbow, std::acos(std::clamp(cosine, -1.0f, 1.0f)));
                    }
                    if (gaitState.InStance(foot) && joint(Joint::ToeL).y > joint(Joint::HeelL).y + 0.02f) ++result.toeUpStance;
                    if (!gaitState.InStance(foot)) {
                        const XMFLOAT3 heelLocal = joint(Joint::HeelL), toeLocal = joint(Joint::ToeL);
                        const float heelWorldX = body.x + lx * heelLocal.x + fx * heelLocal.z;
                        const float heelWorldZ = body.z + lz * heelLocal.x + fz * heelLocal.z;
                        const float toeWorldX = body.x + lx * toeLocal.x + fx * toeLocal.z;
                        const float toeWorldZ = body.z + lz * toeLocal.x + fz * toeLocal.z;
                        const float heelClear = baseY + heelLocal.y - ground(heelWorldX, heelWorldZ) - 0.035f;
                        const float toeClear = baseY + toeLocal.y - ground(toeWorldX, toeWorldZ) - 0.035f;
                        if (heelLocal.z > -0.10f) result.maxMidSwingHeel = std::max(result.maxMidSwingHeel, heelClear);
                        if (heelClear < 5.0e-4f && toeClear > 0.01f) ++result.swingHeelScrapes;
                    }
                    result.maxBoneError = std::max({result.maxBoneError,
                                                    std::abs(length(joint(Joint::HipL), joint(Joint::KneeL)) - kThighLength),
                                                    std::abs(length(joint(Joint::KneeL), joint(Joint::AnkleL)) - kShinLength)});
                    result.minKnee = std::min(result.minKnee, joint(Joint::KneeL).y);
                    result.maxKnee = std::max(result.maxKnee, joint(Joint::KneeL).y);
                    // 膝は股関節と足首を結ぶ線より前にある（逆に折れない）。
                    const XMFLOAT3 hip = joint(Joint::HipL), knee = joint(Joint::KneeL), ankle = joint(Joint::AnkleL);
                    const float t = std::clamp((knee.y - hip.y) / std::min(ankle.y - hip.y, -1e-3f), 0.0f, 1.0f);
                    result.kneesForward &= knee.z >= hip.z + (ankle.z - hip.z) * t - 1e-3f;
                    for (const Joint left : {Joint::HeelL, Joint::ToeL}) {
                        const XMFLOAT3 local = joint(left);
                        const float worldX = body.x + lx * local.x + fx * local.z, worldZ = body.z + lz * local.x + fz * local.z;
                        result.lowestFoot = std::min(result.lowestFoot, baseY + local.y - ground(worldX, worldZ));
                    }
                }
            }
            return result;
        };
        const GroundHeight flat = [](float, float) { return 0.0f; };

        const Result walk = run(flat, 0.0f, 1.0f, Gait::Walk, 180, 600);
        Check(walk.maxSlide < 1e-4f, "歩き: 接地した足は滑らない");
        Check(walk.maxBoneError < 1e-3f, "歩き: 腿と脛の長さが変わらない");
        Check(walk.lifts >= 19 && walk.lifts <= 21, "歩き: 10 秒で 20 歩（1 周 1 秒）");
        Check(walk.bothSwing == 0 && walk.bothStance > walk.frames / 10, "歩き: 両足が離れる時間が無く、両足が着く時間がある");
        Check(walk.lowestFoot > 0.03f, "歩き: 足が地面に潜らない");
        Check(walk.kneesForward, "歩き: 膝が前へ曲がる");
        Check(walk.swingHeelScrapes <= 5 && walk.maxMidSwingHeel < 0.10f,
              "歩き: 遊脚中に足首を起こして低く通し、着地前に踵が地面を擦らない");

        const Result jog = run(flat, 0.0f, 1.0f, Gait::Run, 180, 600);
        Check(jog.maxSlide < 1e-4f, "走り: 接地した足は滑らない");
        Check(jog.maxBoneError < 1e-3f, "走り: 腿と脛の長さが変わらない");
        Check(jog.lifts >= 27 && jog.lifts <= 30, "走り: 10 秒でおよそ 28 歩（1 周 0.7 秒）");
        Check(jog.bothSwing > jog.frames / 5 && jog.bothStance == 0, "走り: 両足が離れる時間があり、両足が着く時間が無い");
        Check(jog.lowestFoot > 0.03f && jog.kneesForward, "走り: 足が地面に潜らず、膝が前へ曲がる");
        Check(jog.maxKnee > walk.maxKnee + 0.05f, "走りは歩きより膝が高く上がる");

        // X 方向に 40 % の登り（22°）。登り・下り・横切り。
        const GroundHeight hill = [](float x, float) { return x * 0.4f; };
        const Result up = run(hill, 1.0f, 0.0f, Gait::Walk, 180, 600);
        const Result down = run(hill, -1.0f, 0.0f, Gait::Walk, 180, 600);
        const Result across = run(hill, 0.0f, 1.0f, Gait::Walk, 180, 600);
        Check(up.maxSlide < 1e-4f && down.maxSlide < 1e-4f && across.maxSlide < 1e-4f, "斜面: 接地した足は滑らない");
        Check(up.maxBoneError < 1e-3f && down.maxBoneError < 1e-3f && across.maxBoneError < 1e-3f,
              "斜面: 腿と脛の長さが変わらない");
        Check(up.lowestFoot > 0.03f && down.lowestFoot > 0.03f && across.lowestFoot > 0.03f, "斜面: 足が地面に潜らない");
        Check(up.lifts < walk.lifts && up.minKnee < walk.minKnee - 0.03f, "登り: 歩みが遅くなり、後ろの脚を低い所まで伸ばす");
        Check(up.kneesForward && down.kneesForward && across.kneesForward, "斜面: 膝が前へ曲がる");
        Check(down.swingHeelScrapes <= 5 && down.maxMidSwingHeel < 0.12f,
              "下り: 遊脚を過剰に持ち上げず、着地前に踵が地面を擦らない");

        // 上半身。
        Check(walk.maxArmError < 1e-3f && jog.maxArmError < 1e-3f, "上腕と前腕の長さが変わらない");
        Check(walk.opposition < 0.0f && jog.opposition < 0.0f, "腕は脚と逆に振る");
        Check(walk.kneeOpposition < 0.0f && jog.kneeOpposition < 0.0f, "膝が前に出る時に反対の腕を振り出す");
        Check(walk.handBack > 0.24f && jog.handBack > 0.15f && jog.elbowBack > 0.17f,
              "歩きは手を腰の後ろへ振り、走りは肘ごと後ろへ引く");
        Check(down.handWidth > walk.handWidth + 0.2f && down.hipHeight < walk.hipHeight - 0.02f,
              "下りでは腰を落とし両腕を広げて支える");
        Check(across.chestSide > 0.02f && across.handWidth > walk.handWidth + 0.1f,
              "斜面横断では上体を山側へ寄せて腕を開く");
        Check(walk.maxElbow > 0.3f && walk.maxElbow < 0.9f && jog.maxElbow > 1.3f, "肘は歩きで軽く、走りで深く曲がる");
        Check(walk.lean > 0.03f && jog.lean > walk.lean + 0.05f && jog.lean < 0.35f, "走りは歩きより前へ傾く");
        Check(up.lean > walk.lean + 0.08f && down.lean < walk.lean, "登りは前へ、下りは後ろへ傾く");
        Check(jog.headForward < jog.lean * 0.6f, "頭は前傾より起きている");
        Check(walk.toeUpStance > 20 && jog.toeUpStance == 0, "歩きは踵から着き、走りは足の裏で着く");
        // 横切り（+Z へ歩く。左 = +X が高い）: 足の裏の法線が谷側（右）へ傾く。
        Check(across.footSide < -0.2f && std::abs(walk.footSide) < 1e-3f, "斜面を横切ると足の裏が横へ傾く");

        // 平地の定速移動。歩きと走りの中間でも、脚が伸び切って腰が急落しないこと。
        const auto hipRange = [&](float speed, float bounce) {
            Locomotion motion;
            motion.Reset({}, flat);
            float last = 0, velocity = 0, jump = 0, acceleration = 0, low = 2, high = 0, contactError = 0;
            for (int i = 1; i <= 600; ++i) {
                const float z = speed * static_cast<float>(i) / 60.0f;
                const Pose pose = motion.Update(1.0f / 60.0f, {0, z, 0, 0, speed, bounce}, flat);
                const float y = pose.joints[static_cast<size_t>(Joint::Pelvis)].y;
                if (i > 120) {
                    jump = std::max(jump, std::abs(y - last));
                    acceleration = std::max(acceleration, std::abs(y - last - velocity));
                    low = std::min(low, y);
                    high = std::max(high, y);
                    if (motion.InStance(0)) {
                        const float sole = std::min(pose.joints[static_cast<size_t>(Joint::ToeL)].y,
                                                    pose.joints[static_cast<size_t>(Joint::HeelL)].y);
                        contactError = std::max(contactError, std::abs(sole - 0.035f));
                    }
                }
                velocity = y - last;
                last = y;
            }
            Check(jump < 0.008f && acceleration < 0.004f, "60 FPS で腰が 1 フレームに 8 mm 以上跳ねず、速度も急変しない");
            Check(contactError < 0.001f, "腰の上下動を調整しても接地中の足裏が浮かない");
            return high - low;
        };
        for (const float speed : {0.6f, 1.4f, 1.8f, 2.5f, 3.6f, 4.27f, 5.0f, 6.0f}) {
            const float range = hipRange(speed, BodyState{}.bounce);
            if (speed == kWalkSpeed || speed == kRunSpeed) {
                Check(range < (speed == kWalkSpeed ? 0.02f : 0.05f) && hipRange(speed, 0.0f) < range * 0.25f,
                      "腰の上下動を 0 にすると平地の振れ幅が既定の 1/4 未満になる");
            }
        }
        // 段差（路面の縁。Z = 3 m から先が 10 cm 高い）を越えても、骨盤が跳ねない。
        {
            const GroundHeight step = [](float, float z) { return z > 3.0f ? 0.1f : 0.0f; };
            WalkController walker;
            Locomotion gaitState;
            walker.Place(0.0f, 0.0f, 0.0f, step);
            gaitState.Reset({0.0f, 0.0f, 0.0f}, step);
            const WalkInput input{0.0f, 1.0f, Gait::Walk};
            float lastPelvis = 0.0f, maxJump = 0.0f, lowest = 1.0e9f;
            for (int frame = 0; frame < 420; ++frame) {
                walker.Update(1.0f / 60.0f, input, step, 10000.0f);
                const Pose pose = gaitState.Update(1.0f / 60.0f, {walker.X(), walker.Z(), walker.Heading(), walker.VelocityX(), walker.VelocityZ()}, step);
                const float baseY = step(walker.X(), walker.Z());
                const float pelvis = baseY + pose.joints[static_cast<size_t>(Joint::Pelvis)].y;
                if (frame > 0) maxJump = std::max(maxJump, std::abs(pelvis - lastPelvis));
                lastPelvis = pelvis;
                for (const Joint joint : {Joint::HeelL, Joint::ToeL, Joint::HeelR, Joint::ToeR}) {
                    const XMFLOAT3 local = pose.joints[static_cast<size_t>(joint)];
                    lowest = std::min(lowest, baseY + local.y - step(walker.X() + local.x, walker.Z() + local.z));
                }
            }
            // 段差は 10 cm。骨盤は 1 フレームに 5 cm も動かない（受けなければ 10 cm 跳ねる）。
            Check(walker.Z() > 4.0f && maxJump < 0.05f, "段差を越えても骨盤が跳ねない");
            Check(lowest > 0.03f, "段差で足が潜らない");
        }

        // 止まると足を揃える。
        WalkController walker;
        Locomotion gaitState;
        walker.Place(0.0f, 0.0f, 0.0f, flat);
        gaitState.Reset({0.0f, 0.0f, 0.0f}, flat);
        WalkInput input{0.0f, 1.0f, Gait::Walk};
        const auto step = [&] {
            walker.Update(1.0f / 60.0f, input, flat, 10000.0f);
            gaitState.Update(1.0f / 60.0f, {walker.X(), walker.Z(), walker.Heading(), walker.VelocityX(), walker.VelocityZ()}, flat);
        };
        for (int i = 0; i < 200; ++i) step();
        input = {};
        for (int i = 0; i < 240; ++i) step();
        const XMFLOAT3 left = gaitState.FootTip(0), right = gaitState.FootTip(1);
        Check(gaitState.InStance(0) && gaitState.InStance(1), "止まると両足が着く");
        Check(Near(left.z, right.z, 0.08f) && Near(left.z - walker.Z(), 0.19f, 0.08f) && Near(left.x - right.x, 0.18f, 0.08f),
              "止まると足を股関節の下へ揃える");
        const XMFLOAT3 settled = gaitState.FootTip(0);
        for (int i = 0; i < 120; ++i) step();
        Check(Near(gaitState.FootTip(0).z, settled.z, 1e-5f), "揃えた後は足踏みしない");
    }
}
