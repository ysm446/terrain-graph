#include <algorithm>
#include <cmath>
#include <cstring>

#include "TestSupport.h"
#include "renderer/ShadowCascades.h"
#include "renderer/InstanceCulling.h"

void RunShadowCascadeTests() {
    using namespace tg;
    using namespace DirectX;
    tests::Section("カスケードシャドウ — 分割と投影");
    renderer::Camera camera;
    camera.SetSceneRadius(25);
    renderer::CameraState state;
    state.distance = 8;
    state.pitch = 0.2f;
    camera.SetState(state);
    {
        // 分割の偏り: 対数寄りほど 1 段目が短く（近景が細かく）、最後の段はいつも同じ奥まで覆う。
        const XMFLOAT3 light{0.4f, 0.8f, 0.3f};
        const auto even = renderer::BuildShadowCascades(camera, light, 25, 1.5f, 2048, 4, 0.0f);
        const auto old = renderer::BuildShadowCascades(camera, light, 25, 1.5f, 2048, 4, 0.7f);
        const auto log = renderer::BuildShadowCascades(camera, light, 25, 1.5f, 2048, 4, 0.97f);
        tests::Check(log.splits[0] < old.splits[0] && old.splits[0] < even.splits[0],
                     "分割の偏りを上げるほど 1 段目の奥行きが短い");
        tests::Check(log.splits[3] == even.splits[3] && log.splits[3] == old.splits[3],
                     "分割の偏りを変えても最後の段は同じ奥まで覆う");
        tests::Check(log.biases[0] < old.biases[0], "1 段目が短いほど 1 画素が小さい（深度バイアスも小さい）");
    }
    {
        // 近景の段（歩行モード）。段を足すと、残りの段は足す前と同じ区切りのまま後ろへ並ぶ。
        const XMFLOAT3 light{0.4f, 0.8f, 0.3f};
        const auto base = renderer::BuildShadowCascades(camera, light, 25, 1.5f, 2048, 3, 0.97f);
        const auto added = renderer::BuildShadowCascades(camera, light, 25, 1.5f, 2048, 4, 0.97f, base.splits[0] * 0.25f, true);
        tests::Check(std::abs(added.splits[0] - base.splits[0] * 0.25f) < 1e-4f, "近景の段は指定した距離で終わる");
        tests::Check(added.splits[1] == base.splits[0] && added.splits[2] == base.splits[1] && added.splits[3] == base.splits[2],
                     "近景の段を足しても、残りの段の区切りは変わらない");
        tests::Check(added.biases[0] < base.biases[0] * 0.5f, "近景の段は 1 画素が小さい");
        // 段を足せないとき（上限）は、1 段目の終わりを縮めるだけ。伸ばしはしない。
        const auto full = renderer::BuildShadowCascades(camera, light, 25, 1.5f, 2048, 4, 0.97f);
        const auto shortened = renderer::BuildShadowCascades(camera, light, 25, 1.5f, 2048, 4, 0.97f, full.splits[0] * 0.5f, false);
        const auto longer = renderer::BuildShadowCascades(camera, light, 25, 1.5f, 2048, 4, 0.97f, full.splits[0] * 4.0f, false);
        tests::Check(std::abs(shortened.splits[0] - full.splits[0] * 0.5f) < 1e-4f && shortened.splits[1] == full.splits[1] &&
                         shortened.splits[3] == full.splits[3], "上限では 1 段目の終わりだけを縮める");
        tests::Check(longer.splits[0] == full.splits[0], "1 段目を伸ばしはしない");
        // 遠すぎる指定は、次の段の半分で止める。
        const auto far = renderer::BuildShadowCascades(camera, light, 25, 1.5f, 2048, 4, 0.97f, 1.0e6f, true);
        tests::Check(std::abs(far.splits[0] - far.splits[1] * 0.5f) < 1e-4f, "近景の段は次の段の半分より先へ伸びない");
        // 1 枚方式（1 段）には効かない。
        const auto single = renderer::BuildShadowCascades(camera, light, 25, 1.5f, 2048, 1, 0.97f);
        const auto singleNear = renderer::BuildShadowCascades(camera, light, 25, 1.5f, 2048, 1, 0.97f, 1.0f, false);
        tests::Check(std::memcmp(&single.matrices[0], &singleNear.matrices[0], sizeof(XMFLOAT4X4)) == 0, "1 段のときは近景の段を作らない");
    }
    for (const uint32_t count : {2u,3u,4u})
    for (const float aspect : {0.5f, 2.0f})
        for (const XMFLOAT3 light :
             {XMFLOAT3{0.4f, 0.8f, 0.3f}, XMFLOAT3{0, 1, 0}, XMFLOAT3{0, -1, 0}}) {
            const auto data = renderer::BuildShadowCascades(camera, light, 25, aspect, 2048, count);
            const auto inverseView = XMMatrixInverse(nullptr, camera.ViewMatrix());
            float previous = data.nearDistance;
            for (uint32_t i = 0; i < count; ++i) {
                tests::Check(data.splits[i] > previous && std::isfinite(data.biases[i]) &&
                                 data.biases[i] > 0,
                             "分割距離が単調増加し、深度バイアスが有限である");
                float start = previous;
                if (i)
                    start -= (previous - (i == 1 ? data.nearDistance : data.splits[i - 2])) *
                             renderer::kShadowCascadeBlend;
                const auto matrix = XMLoadFloat4x4(&data.matrices[i]);
                for (float distance : {start, data.splits[i]})
                    for (float x : {-1.0f, 1.0f})
                        for (float y : {-1.0f, 1.0f}) {
                            const float tangent = std::tan(camera.FovY() * 0.5f);
                            const auto world = XMVector3TransformCoord(
                                XMVectorSet(x * tangent * distance * aspect, y * tangent * distance,
                                            -distance, 1),
                                inverseView);
                            const auto clip = XMVector3TransformCoord(world, matrix);
                            tests::Check(std::isfinite(XMVectorGetX(clip)) &&
                                             std::isfinite(XMVectorGetY(clip)) &&
                                             std::abs(XMVectorGetX(clip)) <= 1 &&
                                             std::abs(XMVectorGetY(clip)) <= 1,
                                         "重複範囲を含む視錐台の8隅が影のXY範囲内に収まる");
                        }
                const auto lightAxis = XMVector3Normalize(XMLoadFloat3(&light));
                for (float sign : {-1.0f, 1.0f}) {
                    const auto clip =
                        XMVector3TransformCoord(XMVectorScale(lightAxis, 25 * sign), matrix);
                    tests::Check(XMVectorGetZ(clip) >= 0 && XMVectorGetZ(clip) <= 1,
                                 "画面外の遮蔽物も含むシーン全体の深度を保持する");
                }
                previous = data.splits[i];
            }
            const auto fine = renderer::BuildShadowCascades(camera, light, 25, aspect, 4096, count);
            tests::Check(fine.splits == data.splits && fine.biases[0] < data.biases[0],
                         "解像度で分割位置は変えず、バイアスをテクセルの大きさへ合わせる");
        }
    tests::Section("インスタンスの視錐台 — 透視・平行投影と境界");
    for (auto projection : {XMMatrixPerspectiveFovRH(1.0f,1.5f,1.0f,100.0f),
                            XMMatrixOrthographicRH(20,10,1,100)}) {
        const auto view = XMMatrixLookAtRH(XMVectorSet(10,5,20,1),XMVectorSet(0,0,0,1),XMVectorSet(0,1,0,0));
        const auto matrix = view*projection;
        XMFLOAT4X4 stored; XMStoreFloat4x4(&stored,matrix);
        const auto planes = renderer::InstanceFrustumPlanes(stored);
        const auto inverse = XMMatrixInverse(nullptr,matrix);
        for (auto clip : {XMVectorSet(0,0,0.5f,1),XMVectorSet(1.2f,0,0.5f,1),
                          XMVectorSet(0,-1.2f,0.5f,1),XMVectorSet(0,0,-0.1f,1),XMVectorSet(0,0,1.1f,1)}) {
            const auto world = XMVector3TransformCoord(clip,inverse);
            bool inside = true;
            for (const auto& plane : planes) inside &= XMVectorGetX(XMPlaneDotCoord(XMLoadFloat4(&plane),world)) >= 0;
            const bool expected = std::abs(XMVectorGetX(clip))<=1 && std::abs(XMVectorGetY(clip))<=1 &&
                                  XMVectorGetZ(clip)>=0 && XMVectorGetZ(clip)<=1;
            tests::Check(inside==expected,"CPUの抽出平面がDirectXクリップ範囲と一致する");
        }
        for (const auto& plane : planes) {
            const float length = std::sqrt(plane.x*plane.x+plane.y*plane.y+plane.z*plane.z);
            tests::Check(std::abs(length-1)<0.0001f,"包囲球の半径をm単位で比較できる正規化平面");
        }
    }
    const XMFLOAT3 light{0.4f, 0.8f, 0.3f};
    const auto before = renderer::BuildShadowCascades(camera, light, 25, 2, 2048);
    auto moved = camera.State();
    const auto right = camera.Basis().right;
    moved.target.x += right.x * 0.01f;
    moved.target.y += right.y * 0.01f;
    moved.target.z += right.z * 0.01f;
    camera.SetState(moved);
    const auto after = renderer::BuildShadowCascades(camera, light, 25, 2, 2048);
    const auto single = renderer::BuildShadowCascades(camera, light, 25, 2, 2048, 1);
    camera.SetState(state);
    const auto singleOtherCamera = renderer::BuildShadowCascades(camera, light, 25, 0.5f, 2048, 1);
    const auto singleMatrix = XMLoadFloat4x4(&single.matrices[0]);
    tests::Check(
        std::memcmp(&single.matrices[0], &singleOtherCamera.matrices[0], sizeof(XMFLOAT4X4)) == 0,
        "1枚方式の投影はカメラの移動・画角に依存しない");
    for (const XMFLOAT3 axis : {XMFLOAT3{25, 0, 0}, XMFLOAT3{0, 25, 0}, XMFLOAT3{0, 0, 25}}) {
        for (float sign : {-1.0f, 1.0f}) {
            const auto clip =
                XMVector3TransformCoord(XMVectorScale(XMLoadFloat3(&axis), sign), singleMatrix);
            tests::Check(std::abs(XMVectorGetX(clip)) <= 1 && std::abs(XMVectorGetY(clip)) <= 1 &&
                             XMVectorGetZ(clip) >= 0 && XMVectorGetZ(clip) <= 1,
                         "1枚方式がシーン全体を覆う");
        }
    }
    for (uint32_t i = 0; i < renderer::kShadowCascadeCount; ++i) {
        const float dx = (after.matrices[i]._41 - before.matrices[i]._41) * 1024;
        const float dy = (after.matrices[i]._42 - before.matrices[i]._42) * 1024;
        tests::Check(
            std::abs(dx - std::round(dx)) < 0.001f && std::abs(dy - std::round(dy)) < 0.001f,
            "微小なカメラ平行移動では投影がテクセル単位で動く");
    }

    tests::Section("カメラ — フライ（その場で見回す・平行移動）");
    {
        renderer::Camera fly;
        fly.SetSceneRadius(100);
        renderer::CameraState flyState;
        flyState.distance = 10;
        flyState.yaw = 0.0f;
        flyState.pitch = 0.0f;
        fly.SetState(flyState);
        const XMFLOAT3 eye = fly.Position();
        const renderer::CameraBasis lookBefore = fly.Basis();
        fly.Look(0.3f, -0.2f);
        const XMFLOAT3 eyeAfter = fly.Position();
        const renderer::CameraBasis lookAfter = fly.Basis();
        tests::Check(std::abs(eyeAfter.x - eye.x) < 1e-4f && std::abs(eyeAfter.y - eye.y) < 1e-4f &&
                         std::abs(eyeAfter.z - eye.z) < 1e-4f,
                     "見回しても目の位置は動かない");
        const float turnedRight = lookAfter.forward.x * lookBefore.right.x + lookAfter.forward.z * lookBefore.right.z;
        tests::Check(turnedRight > 0.2f, "右へ動かすと右を向く");
        tests::Check(lookAfter.forward.y > 0.1f, "上へ動かす（負の縦）と上を向く");
        fly.Translate(XMFLOAT3{1, 2, 3});
        const XMFLOAT3 flyMoved = fly.Position();
        tests::Check(std::abs(flyMoved.x - eye.x - 1) < 1e-4f && std::abs(flyMoved.y - eye.y - 2) < 1e-4f &&
                         std::abs(flyMoved.z - eye.z - 3) < 1e-4f,
                     "平行移動は目と注視点を一緒に動かす");
        const renderer::CameraBasis still = fly.Basis();
        tests::Check(std::abs(still.forward.x - lookAfter.forward.x) < 1e-5f && std::abs(still.forward.y - lookAfter.forward.y) < 1e-5f,
                     "平行移動で向きは変わらない");
    }
    {
        // カーソルの下の点へのズーム: その点は画面上で動かず、向きは変わらず、注視点はその点の奥行きへ移る。
        renderer::Camera zoom;
        zoom.SetSceneRadius(5000);
        zoom.SetViewportSize(1600, 900);
        renderer::CameraState zoomState;
        zoomState.target = {100.0f, 20.0f, -50.0f};
        zoomState.distance = 800;
        zoomState.yaw = 0.7f;
        zoomState.pitch = 0.4f;
        zoom.SetState(zoomState);
        const XMFLOAT3 point{-150.0f, 5.0f, 60.0f};  // 画面の中央から外れた、目の前の点
        const auto project = [&](const renderer::Camera& camera) {
            XMFLOAT3 ndc;
            XMStoreFloat3(&ndc, XMVector3TransformCoord(XMLoadFloat3(&point),
                                                        camera.ViewMatrix() * camera.ProjectionMatrix()));
            return ndc;
        };
        const auto depthOf = [&](const renderer::Camera& camera) {
            const XMFLOAT3 eye = camera.Position();
            const renderer::CameraBasis basis = camera.Basis();
            return (point.x - eye.x) * basis.forward.x + (point.y - eye.y) * basis.forward.y +
                   (point.z - eye.z) * basis.forward.z;
        };
        const XMFLOAT3 ndcBefore = project(zoom);
        const renderer::CameraBasis basisBefore = zoom.Basis();
        const float depthBefore = depthOf(zoom);
        zoom.ZoomAbout(point, 3.0f);
        const XMFLOAT3 ndcAfter = project(zoom);
        const renderer::CameraBasis basisAfter = zoom.Basis();
        tests::Check(std::abs(ndcBefore.x) > 0.05f && std::abs(ndcAfter.x - ndcBefore.x) < 1e-3f &&
                         std::abs(ndcAfter.y - ndcBefore.y) < 1e-3f,
                     "カーソルの下の点は、寄っても画面上で動かない");
        tests::Check(std::abs(basisAfter.forward.x - basisBefore.forward.x) < 1e-5f &&
                         std::abs(basisAfter.forward.y - basisBefore.forward.y) < 1e-5f,
                     "カーソルへのズームで向きは変わらない");
        const float depthAfter = depthOf(zoom);
        tests::Check(depthAfter < depthBefore * 0.8f, "ホイールを奥へ回すと、その点へ近づく");
        const XMFLOAT3 eyeAfterZoom = zoom.Position();
        const XMFLOAT3& targetAfter = zoom.Target();
        const float targetDistance = std::sqrt((targetAfter.x - eyeAfterZoom.x) * (targetAfter.x - eyeAfterZoom.x) +
                                               (targetAfter.y - eyeAfterZoom.y) * (targetAfter.y - eyeAfterZoom.y) +
                                               (targetAfter.z - eyeAfterZoom.z) * (targetAfter.z - eyeAfterZoom.z));
        tests::Check(std::abs(targetDistance - depthAfter) < depthAfter * 1e-3f,
                     "注視点は、その点と同じ奥行きへ移る（回転の中心とピント面になる）");
        zoom.ZoomAbout(point, -3.0f);
        const XMFLOAT3 back = project(zoom);
        tests::Check(std::abs(back.x - ndcBefore.x) < 1e-3f && std::abs(back.y - ndcBefore.y) < 1e-3f &&
                         std::abs(depthOf(zoom) - depthBefore) < depthBefore * 1e-3f,
                     "同じだけ戻すと元の距離に戻り、点は動かない");
        // 目の後ろの点は、今までどおり注視点へ寄る（距離だけが変わる）。
        const XMFLOAT3 eyeBehind = zoom.Position();
        const renderer::CameraBasis basisBehind = zoom.Basis();
        const XMFLOAT3 behind{eyeBehind.x - basisBehind.forward.x * 50.0f, eyeBehind.y - basisBehind.forward.y * 50.0f,
                              eyeBehind.z - basisBehind.forward.z * 50.0f};
        const XMFLOAT3 targetBefore = zoom.Target();
        zoom.ZoomAbout(behind, 1.0f);
        tests::Check(std::abs(zoom.Target().x - targetBefore.x) < 1e-4f &&
                         std::abs(zoom.Target().z - targetBefore.z) < 1e-4f,
                     "目の後ろの点へは寄らず、注視点へ寄る");
    }
}
