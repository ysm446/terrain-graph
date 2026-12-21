#include "character/Mannequin.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace tg::character {
namespace {

constexpr float kPi = 3.14159265358979f;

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

// 骨に沿う断面の制御点（mm）。+Y は骨の先、+Z は前（足だけ上）。
// 最初と最後は幅 0 の一点。断面を 2 次 B スプラインでつなぎ、パーツごとに閉じた面を作る。
struct Section {
    float y, width, back, front;
    float tint = 0.0f;
};

Section Sample(const Section& a, const Section& b, const Section& c, float t) {
    const float u = 0.5f * (1.0f - t) * (1.0f - t);
    const float w = 0.5f * t * t;
    const auto mix = [&](float x, float y, float z) { return x * u + y * (1.0f - u - w) + z * w; };
    return {mix(a.y, b.y, c.y), mix(a.width, b.width, c.width), mix(a.back, b.back, c.back),
            mix(a.front, b.front, c.front), mix(a.tint, b.tint, c.tint)};
}

// 中心から離れるにつれて滑らかに消える起伏。筋肉の境目も同じ面の上で作る。
float Falloff(float distance, float scale) {
    const float t = distance / scale;
    return std::exp(-t * t);
}

void Sculpt(Part part, float c, float s, float& x, float y, float& z) {
    const float a = std::abs(x);
    const float face = s * s;
    if (part == Part::Torso && s < 0) {
        // 肩甲骨と背骨だけに浅い起伏を付け、胸の前面は断面をそのままつなぐ。
        z += face * (6 * Falloff(x, 17) - 11 * Falloff(a - 84, 60) * Falloff(y - 285, 80));
    } else if (part == Part::Neck && s > 0) {
        // 耳の下から鎖骨へ斜めに下りる首筋。
        z += 6 * s * Falloff(a - 12 - 0.34f * y, 11);
    } else if (part == Part::Pelvis && s < 0) {
        z += face * (9 * Falloff(x, 14) - 19 * Falloff(a - 65, 56)) * Falloff(y - 19, 67);
    } else if (part >= Part::UpperArmL) {
        // 手足の骨は下向きのため、左肢の外側はローカル -X。左右で同じ輪郭を鏡映する。
        const float side = part >= Part::UpperArmR ? 1.0f : -1.0f;
        const float outer = side * c;
        if (part == Part::ThighL || part == Part::ThighR) {
            // 外側広筋の長い張りと、膝の少し上まで下がる内側広筋。
            const float lateral = Falloff(y - 190, 116);
            const float medial = Falloff(y - 347, 55);
            x += side * (10 * lateral * Falloff(outer - 1, 0.55f) - 8 * medial * Falloff(outer + 1, 0.55f));
            if (s > 0) {
                z += face * (8 * lateral * Falloff(outer - 0.25f, 0.56f)
                             + 13 * medial * Falloff(outer + 0.56f, 0.4f));
            } else {
                // 腿裏は二つの腱の間を膝裏にかけて浅くくぼませる。
                z += face * (8 * Falloff(x, 21) * Falloff(y - 375, 84)
                             - 8 * Falloff(outer - 0.42f, 0.45f) * Falloff(y - 204, 112));
            }
        } else if (part == Part::ShinL || part == Part::ShinR) {
            // 腓腹筋の内側頭は外側頭より下まで張り出す。前面には脛骨の稜を残す。
            const float inside = Falloff(y - 163, 76);
            const float outside = Falloff(y - 121, 67);
            x += side * (7 * outside * Falloff(outer - 1, 0.6f) - 9 * inside * Falloff(outer + 1, 0.6f));
            if (s < 0) {
                z -= face * (16 * inside * Falloff(outer + 0.43f, 0.48f)
                             + 11 * outside * Falloff(outer - 0.48f, 0.48f)
                             + 6 * Falloff(x, 12) * Falloff(y - 330, 75));
            } else {
                z += face * 5 * Falloff(outer + 0.13f, 0.23f) * Falloff(y - 187, 130);
            }
        }
    }
}

template <size_t N>
void AddSurface(renderer::MeshData& mesh, Part part, const Section (&profile)[N], float box = 0.0f) {
    constexpr size_t steps = 4;
    const uint32_t segments = part == Part::Torso || part == Part::Head ? 64u : 32u;
    const uint32_t base = static_cast<uint32_t>(mesh.vertices.size());
    const auto emit = [&](const Section& p, float c, float s) {
        // 角を少し残す断面。前後の中心線も高さに応じて移動する。
        float x = p.width * c * (1 + box * s * s);
        float z = 0.5f * (p.front + p.back + (p.front - p.back) * s * (1 + box * c * c));
        float sculptX = x, sculptZ = z;
        Sculpt(part, c, s, sculptX, p.y, sculptZ);
        // 端点では周方向の凹凸を消す。
        const float weight = std::min(p.width / 32.0f, 1.0f);
        x += weight * (sculptX - x);
        z += weight * (sculptZ - z);
        renderer::MeshVertex vertex{};
        vertex.position = {x * 0.001f, p.y * 0.001f, z * 0.001f};
        vertex.uv = {static_cast<float>(part), p.tint};
        vertex.tangent = {1, 0, 0, 1};
        mesh.vertices.push_back(vertex);
    };
    emit(profile[0], 0, 0);
    for (size_t i = 1; i < N * steps; ++i) {
        const size_t k = i / steps;
        const Section p = Sample(profile[k == 0 ? 0 : k - 1], profile[k], profile[k + 1 < N ? k + 1 : k],
                                 static_cast<float>(i % steps) / steps);
        for (uint32_t j = 0; j < segments; ++j) {
            const float angle = 2.0f * kPi * static_cast<float>(j) / static_cast<float>(segments);
            emit(p, std::cos(angle), std::sin(angle));
        }
    }
    const uint32_t end = static_cast<uint32_t>(mesh.vertices.size());
    emit(profile[N - 1], 0, 0);

    // 端点も周方向の継ぎ目も共有し、変形後の面から面積で重み付けした法線を作る。
    const auto triangle = [&](uint32_t a, uint32_t b, uint32_t c) {
        mesh.indices.insert(mesh.indices.end(), {a, b, c});
        const XMVECTOR origin = XMLoadFloat3(&mesh.vertices[a].position);
        const XMVECTOR normal = XMVector3Cross(XMLoadFloat3(&mesh.vertices[b].position) - origin,
                                               XMLoadFloat3(&mesh.vertices[c].position) - origin);
        for (uint32_t index : {a, b, c}) {
            auto& sum = mesh.vertices[index].normal;
            XMStoreFloat3(&sum, XMLoadFloat3(&sum) + normal);
        }
    };
    for (uint32_t j = 0; j < segments; ++j) {
        const uint32_t next = (j + 1) % segments;
        triangle(base, base + 1 + j, base + 1 + next);
        for (uint32_t row = base + 1; row + segments < end; row += segments) {
            const uint32_t a = row + j, b = row + next;
            triangle(a, a + segments, b);
            triangle(b, a + segments, b + segments);
        }
        triangle(end - segments + j, end, end - segments + next);
    }
    for (uint32_t i = base; i <= end; ++i) {
        auto& normal = mesh.vertices[i].normal;
        XMStoreFloat3(&normal, XMVector3Normalize(XMLoadFloat3(&normal)));
    }
}

void AddSide(renderer::MeshData& mesh, const Pose& rest, bool right) {
    const uint32_t offset = right ? static_cast<uint32_t>(Part::UpperArmR) - static_cast<uint32_t>(Part::UpperArmL) : 0u;
    const auto side = [&](Part left) { return static_cast<Part>(static_cast<uint32_t>(left) + offset); };

    // 三角筋から上腕、肘から手首へ。関節色は骨の境目の断面にだけ付ける。
    AddSurface(mesh, side(Part::UpperArmL), {
        {-57, 0, -6, -6}, {-52, 45, -53, 43}, {-16, 68, -78, 64}, {38, 68, -76, 67},
        {87, 55, -64, 57}, {147, 53, -60, 65}, {197, 49, -57, 58}, {249, 41, -49, 35},
        {269, 40, -46, 34}, {274, 39, -45, 32, 1}, {310, 34, -36, 25, 1}, {321, 0, -6, -6, 1}});
    AddSurface(mesh, side(Part::ForearmL), {
        {-30, 0, -4, -4, 1}, {-20, 37, -40, 29, 1}, {9, 41, -43, 37, 1}, {16, 42, -44, 38},
        {54, 50, -51, 50}, {104, 47, -45, 48}, {178, 34, -32, 35}, {233, 28, -29, 30},
        {251, 29, -30, 31}, {255, 28, -29, 30, 1}, {277, 22, -21, 20, 1}, {284, 0, 0, 0, 1}});
    AddSurface(mesh, side(Part::HandL), {
        {-15, 0, 0, 0, 1}, {2, 24, -27, 28, 1}, {15, 25, -32, 34}, {48, 28, -42, 58},
        {83, 24, -45, 55}, {100, 23, -44, 39}, {141, 19, -36, 32}, {165, 13, -25, 19}, {172, 0, -4, -4}}, 0.24f);

    const float knee = 1000 * BoneLength(rest, side(Part::ThighL));
    AddSurface(mesh, side(Part::ThighL), {
        {-73, 0, 0, 0, 1}, {-55, 64, -73, 66, 1}, {1, 79, -90, 83, 1}, {27, 80, -94, 88},
        {92, 84, -95, 98}, {155, 78, -88, 94}, {240, 68, -76, 85}, {308, 58, -63, 70},
        {364, 54, -55, 57}, {knee - 31, 50, -49, 53}, {knee - 23, 49, -47, 51, 1},
        {knee + 22, 44, -45, 45, 1}, {knee + 46, 0, 0, 0, 1}});
    const float ankle = 1000 * BoneLength(rest, side(Part::ShinL));
    AddSurface(mesh, side(Part::ShinL), {
        {-44, 0, 18, 18, 1}, {-32, 41, -34, 53, 1}, {-19, 49, -43, 58},
        {9, 53, -51, 61}, {49, 50, -52, 49}, {105, 53, -64, 42}, {159, 54, -68, 37},
        {212, 48, -60, 32}, {277, 36, -43, 29}, {345, 29, -36, 27},
        {ankle - 38, 31, -35, 29}, {ankle - 25, 36, -38, 32, 1},
        {ankle + 15, 35, -38, 34, 1}, {ankle + 35, 0, 0, 0, 1}});

    // 足は踵から爪先が +Y。甲の頂点を足首の下に置き、底を -35 mm に揃える。
    AddSurface(mesh, side(Part::FootL), {
        {0, 0, 5, 5}, {3, 34, -31, 55}, {23, 42, -35, 67}, {68, 44, -35, 86},
        {98, 43, -34, 78}, {136, 44, -32, 41}, {181, 54, -35, 28}, {216, 55, -35, 19},
        {250, 39, -32, 13}, {260, 0, -7, -7}}, 0.38f);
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

    // 胸郭全体を一つの緩い曲面にし、肩から腰への絞りで体格を表す。
    AddSurface(mesh, Part::Pelvis, {
        {-87, 0, -14, -14}, {-75, 89, -82, 57}, {-42, 145, -105, 85}, {12, 169, -111, 104},
        {69, 163, -105, 107}, {112, 143, -88, 98}, {123, 136, -83, 94, 1},
        {158, 121, -79, 88, 1}, {181, 0, 0, 0, 1}}, 0.12f);
    AddSurface(mesh, Part::Torso, {
        {-34, 0, 0, 0, 1}, {-23, 119, -75, 84, 1}, {-6, 129, -85, 96, 1}, {0, 131, -86, 98},
        {49, 127, -88, 92}, {108, 132, -97, 94}, {162, 146, -107, 101},
        {221, 169, -114, 113}, {277, 185, -116, 116}, {326, 190, -107, 103},
        {356, 190, -98, 80}, {380, 166, -89, 66}, {399, 101, -75, 52},
        {432, 54, -56, 36}, {437, 0, -12, -12}}, 0.23f);
    AddSurface(mesh, Part::Neck, {
        {-24, 0, -12, -12}, {-11, 78, -79, 52}, {39, 59, -65, 50}, {73, 54, -55, 55},
        {91, 54, -52, 57, 1}, {132, 53, -50, 60, 1}, {145, 0, 6, 6, 1}});
    // 目鼻の凹凸を持たない外殻。顎先から額までなだらかに反らせる。
    AddSurface(mesh, Part::Head, {
        {0, 0, 72, 72}, {1, 28, 45, 89}, {12, 47, 9, 98}, {34, 61, -32, 102},
        {72, 73, -81, 107}, {111, 80, -98, 109}, {145, 81, -101, 106},
        {175, 80, -94, 97}, {201, 74, -83, 84}, {222, 58, -65, 64},
        {236, 34, -38, 38}, {240, 0, 0, 0}}, 0.22f);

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
