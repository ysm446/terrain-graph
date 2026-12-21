#include "character/Mannequin.h"

#include <cmath>

using namespace DirectX;

namespace tg::character {
namespace {

constexpr float kPi = 3.14159265358979f;
constexpr float kHalfPi = kPi * 0.5f;
constexpr uint32_t kAroundSegments = 16;
constexpr uint32_t kCapRings = 5;

// 色の区別（頂点の uv.y）。
constexpr float kBodyTint = 0.0f;
constexpr float kJointTint = 1.0f;

// パーツが付く骨（根元と先の関節）と、ねじれを決める向き。
struct Bone {
    Joint from, to;
    bool hintUp;  // 偽なら正面（+Z）、真なら上（+Y）を骨のローカル +Z に寄せる。足だけ真
};

Joint Right(Joint left) {
    return static_cast<Joint>(static_cast<uint32_t>(left) + kSideJointCount);
}

Bone BoneOf(Part part) {
    const uint32_t index = static_cast<uint32_t>(part);
    const uint32_t firstSide = static_cast<uint32_t>(Part::UpperArmL);
    const uint32_t sideParts = static_cast<uint32_t>(Part::UpperArmR) - firstSide;
    if (index < firstSide) {
        switch (part) {
            case Part::Pelvis: return {Joint::Pelvis, Joint::Waist, false};
            case Part::Torso: return {Joint::Waist, Joint::NeckBase, false};
            case Part::Neck: return {Joint::NeckBase, Joint::HeadBase, false};
            default: return {Joint::HeadBase, Joint::HeadTop, false};
        }
    }
    const bool right = index >= firstSide + sideParts;
    Bone bone{};
    switch (static_cast<Part>(right ? index - sideParts : index)) {
        case Part::UpperArmL: bone = {Joint::ShoulderL, Joint::ElbowL, false}; break;
        case Part::ForearmL: bone = {Joint::ElbowL, Joint::WristL, false}; break;
        case Part::HandL: bone = {Joint::WristL, Joint::HandTipL, false}; break;
        case Part::ThighL: bone = {Joint::HipL, Joint::KneeL, false}; break;
        case Part::ShinL: bone = {Joint::KneeL, Joint::AnkleL, false}; break;
        default: bone = {Joint::HeelL, Joint::ToeL, true}; break;
    }
    if (right) {
        bone.from = Right(bone.from);
        bone.to = Right(bone.to);
    }
    return bone;
}

XMVECTOR JointAt(const Pose& pose, Joint joint) {
    return XMLoadFloat3(&pose.joints[static_cast<size_t>(joint)]);
}

float BoneLength(const Pose& pose, Part part) {
    const Bone bone = BoneOf(part);
    return XMVectorGetX(XMVector3Length(XMVectorSubtract(JointAt(pose, bone.to), JointAt(pose, bone.from))));
}

// 回転体の断面の 1 点。y は軸上の位置、r は半径、(ny, nr) は断面の中での法線。
struct ProfilePoint {
    float y, r, ny, nr;
};

// 断面を骨（+Y）の周りに回して足す。断面は x / z に scaleX / scaleZ で潰せる（胴・手・足）。
void AddRevolution(renderer::MeshData& mesh, const std::vector<ProfilePoint>& profile, float scaleX, float scaleZ,
                   Part part, float tint) {
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
    const uint32_t stride = kAroundSegments + 1;
    for (const ProfilePoint& point : profile) {
        for (uint32_t j = 0; j <= kAroundSegments; ++j) {
            const float angle = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(kAroundSegments);
            const float c = std::cos(angle), s = std::sin(angle);
            renderer::MeshVertex vertex{};
            vertex.position = {point.r * c * scaleX, point.y, point.r * s * scaleZ};
            // 潰した断面の法線は、位置の逆の比で伸ばす。
            XMStoreFloat3(&vertex.normal,
                          XMVector3Normalize(XMVectorSet(point.nr * c / scaleX, point.ny, point.nr * s / scaleZ, 0.0f)));
            vertex.tangent = {1.0f, 0.0f, 0.0f, 1.0f};
            vertex.uv = {static_cast<float>(static_cast<uint32_t>(part)), tint};
            mesh.vertices.push_back(vertex);
        }
    }
    for (uint32_t i = 0; i + 1 < profile.size(); ++i) {
        for (uint32_t j = 0; j < kAroundSegments; ++j) {
            const uint32_t a = base + i * stride + j, b = a + 1, c = a + stride, d = c + 1;
            mesh.indices.insert(mesh.indices.end(), {a, c, b, b, c, d});
        }
    }
}

// 先細りのカプセル。y0（半径 r0）から y1（半径 r1）までの胴と、両端の半球。y0 == y1 なら球。
void AddCapsule(renderer::MeshData& mesh, Part part, float y0, float y1, float r0, float r1, float scaleX = 1.0f,
                float scaleZ = 1.0f, float tint = kBodyTint) {
    std::vector<ProfilePoint> profile;
    for (uint32_t i = 0; i <= kCapRings; ++i) {
        const float phi = -kHalfPi + kHalfPi * static_cast<float>(i) / static_cast<float>(kCapRings);
        profile.push_back({y0 + r0 * std::sin(phi), r0 * std::cos(phi), std::sin(phi), std::cos(phi)});
    }
    if (y1 - y0 > 1.0e-4f) {
        // 胴の法線は、先細りのぶんだけ軸の向きへ傾く。
        const float slope = (r0 - r1) / (y1 - y0);
        const float inverse = 1.0f / std::sqrt(1.0f + slope * slope);
        profile.push_back({y0, r0, slope * inverse, inverse});
        profile.push_back({y1, r1, slope * inverse, inverse});
    }
    for (uint32_t i = 0; i <= kCapRings; ++i) {
        const float phi = kHalfPi * static_cast<float>(i) / static_cast<float>(kCapRings);
        profile.push_back({y1 + r1 * std::sin(phi), r1 * std::cos(phi), std::sin(phi), std::cos(phi)});
    }
    AddRevolution(mesh, profile, scaleX, scaleZ, part, tint);
}

// 楕円体。中心は骨の上の y、半径は (rx, ry, rz)。
void AddEllipsoid(renderer::MeshData& mesh, Part part, float y, float rx, float ry, float rz, float tint = kBodyTint) {
    AddCapsule(mesh, part, y, y, ry, ry, rx / ry, rz / ry, tint);
}

// 関節の球（骨の根元）。
void AddJoint(renderer::MeshData& mesh, Part part, float radius) {
    AddCapsule(mesh, part, 0.0f, 0.0f, radius, radius, 1.0f, 1.0f, kJointTint);
}

void AddSide(renderer::MeshData& mesh, const Pose& rest, bool right) {
    const uint32_t offset = right ? static_cast<uint32_t>(Part::UpperArmR) - static_cast<uint32_t>(Part::UpperArmL) : 0u;
    const auto side = [&](Part left) { return static_cast<Part>(static_cast<uint32_t>(left) + offset); };

    const Part upperArm = side(Part::UpperArmL);
    AddJoint(mesh, upperArm, 0.058f);
    AddCapsule(mesh, upperArm, 0.03f, BoneLength(rest, upperArm) - 0.02f, 0.047f, 0.040f);

    const Part forearm = side(Part::ForearmL);
    AddJoint(mesh, forearm, 0.045f);
    AddCapsule(mesh, forearm, 0.03f, BoneLength(rest, forearm) - 0.02f, 0.040f, 0.031f);

    // 手は掌を体へ向けて下げる（左右に薄く、前後に広い）。
    const Part hand = side(Part::HandL);
    const float handLength = BoneLength(rest, hand);
    AddJoint(mesh, hand, 0.033f);
    AddEllipsoid(mesh, hand, handLength * 0.55f, 0.022f, handLength * 0.48f, 0.045f);

    const Part thigh = side(Part::ThighL);
    AddJoint(mesh, thigh, 0.082f);
    AddCapsule(mesh, thigh, 0.04f, BoneLength(rest, thigh) - 0.03f, 0.074f, 0.055f);

    const Part shin = side(Part::ShinL);
    const float shinLength = BoneLength(rest, shin);
    AddJoint(mesh, shin, 0.060f);
    AddCapsule(mesh, shin, 0.04f, shinLength - 0.03f, 0.052f, 0.037f);
    // 足首の球は脛の先に付ける（足のパーツは踵から爪先の骨で、足首を通らないため）。
    AddCapsule(mesh, shin, shinLength, shinLength, 0.045f, 0.045f, 1.0f, 1.0f, kJointTint);

    // 足。骨は踵から爪先（水平）で、ローカル +Z が上。底が地面（骨の 0.035 m 下）に付く厚さにする。
    const Part foot = side(Part::FootL);
    const float footRadius = 0.045f;
    AddCapsule(mesh, foot, footRadius, BoneLength(rest, foot) - footRadius, footRadius, footRadius * 0.9f, 1.0f,
               0.035f / footRadius);
}

// 骨の向きからパーツの座標系（人形の座標系での行列）を作る。ローカル +Y が骨、+Z が hint に寄る。
XMMATRIX BoneFrame(FXMVECTOR from, FXMVECTOR to, FXMVECTOR hint) {
    const XMVECTOR y = XMVector3Normalize(XMVectorSubtract(to, from));
    XMVECTOR z = XMVectorSubtract(hint, XMVectorScale(y, XMVectorGetX(XMVector3Dot(hint, y))));
    if (XMVectorGetX(XMVector3LengthSq(z)) < 1.0e-6f) {
        // 骨が hint と平行。別の軸で代える。
        const XMVECTOR other = std::abs(XMVectorGetX(y)) < 0.9f ? XMVectorSet(1, 0, 0, 0) : XMVectorSet(0, 0, 1, 0);
        z = XMVectorSubtract(other, XMVectorScale(y, XMVectorGetX(XMVector3Dot(other, y))));
    }
    z = XMVector3Normalize(z);
    const XMVECTOR x = XMVector3Cross(y, z);
    XMMATRIX frame;
    frame.r[0] = XMVectorSetW(x, 0.0f);
    frame.r[1] = XMVectorSetW(y, 0.0f);
    frame.r[2] = XMVectorSetW(z, 0.0f);
    frame.r[3] = XMVectorSetW(from, 1.0f);
    return frame;
}

}  // namespace

Pose RestPose() {
    Pose pose{};
    const auto set = [&](Joint joint, float x, float y, float z) { pose.joints[static_cast<size_t>(joint)] = {x, y, z}; };
    const float hipHeight = kAnkleHeight + kShinLength + kThighLength;
    set(Joint::Pelvis, 0.0f, hipHeight, 0.0f);
    set(Joint::Waist, 0.0f, 1.08f, 0.0f);
    set(Joint::NeckBase, 0.0f, 1.48f, 0.0f);
    set(Joint::HeadBase, 0.0f, 1.56f, 0.0f);
    set(Joint::HeadTop, 0.0f, kHeight, 0.0f);
    // 左（+X）。右は x を返す。
    const auto setSides = [&](Joint left, float x, float y, float z) {
        set(left, x, y, z);
        set(Right(left), -x, y, z);
    };
    setSides(Joint::ShoulderL, 0.190f, 1.42f, 0.0f);
    setSides(Joint::ElbowL, 0.215f, 1.13f, -0.01f);
    setSides(Joint::WristL, 0.225f, 0.87f, 0.02f);
    setSides(Joint::HandTipL, 0.225f, 0.70f, 0.04f);
    setSides(Joint::HipL, 0.090f, hipHeight, 0.0f);
    setSides(Joint::KneeL, 0.090f, kAnkleHeight + kShinLength, 0.0f);
    setSides(Joint::AnkleL, 0.090f, kAnkleHeight, 0.0f);
    setSides(Joint::HeelL, 0.090f, 0.035f, -0.07f);
    setSides(Joint::ToeL, 0.090f, 0.035f, 0.19f);
    for (size_t i = 0; i < kPartCount; ++i) {
        pose.hints[i] = BoneOf(static_cast<Part>(i)).hintUp ? XMFLOAT3{0.0f, 1.0f, 0.0f} : XMFLOAT3{0.0f, 0.0f, 1.0f};
    }
    return pose;
}

renderer::MeshData BuildMesh() {
    const Pose rest = RestPose();
    renderer::MeshData mesh;

    // 骨盤と胴は左右に広く、前後に薄い。
    AddCapsule(mesh, Part::Pelvis, 0.0f, BoneLength(rest, Part::Pelvis), 0.112f, 0.105f, 1.45f, 0.92f);
    const float torsoLength = BoneLength(rest, Part::Torso);
    AddCapsule(mesh, Part::Torso, 0.02f, torsoLength - 0.125f, 0.105f, 0.125f, 1.38f, 0.85f);
    AddCapsule(mesh, Part::Neck, 0.0f, BoneLength(rest, Part::Neck), 0.050f, 0.046f, 1.0f, 1.0f, kJointTint);
    const float headLength = BoneLength(rest, Part::Head);
    AddEllipsoid(mesh, Part::Head, headLength * 0.5f, 0.085f, headLength * 0.5f, 0.100f);

    AddSide(mesh, rest, false);
    AddSide(mesh, rest, true);
    return mesh;
}

std::array<XMFLOAT4X4, kPartCount> PartTransforms(const Pose& pose, FXMMATRIX root) {
    std::array<XMFLOAT4X4, kPartCount> transforms{};
    for (size_t i = 0; i < kPartCount; ++i) {
        const Bone bone = BoneOf(static_cast<Part>(i));
        const XMMATRIX frame = BoneFrame(JointAt(pose, bone.from), JointAt(pose, bone.to), XMLoadFloat3(&pose.hints[i]));
        XMStoreFloat4x4(&transforms[i], XMMatrixMultiply(frame, root));
    }
    return transforms;
}

}  // namespace tg::character
