// pattern.twig: 小枝 1 本に葉を並べる。出力 0 は高さ、出力 1 は葉ごとの乱数、出力 2 は枝の見えている所。
// params: int leaves; int arrangement (0 互生 / 1 対生 / 2 束生); float leafSize; float tipSize; float leafAngle;
//         float span; float bend; int sideTwigs; float sideLength; float sideAngle; float thickness; float jitter;
//         float luminanceRandom
#include "material/sg_common.hlsli"

static const int kAxisSegments = 8;
static const int kWhorl = 4;            // 束生で、1 か所に付く葉の数
static const float kStemHeight = 0.5;   // 枝の高さ。ふつうの葉より低く、葉の下に隠れる

// 枝の軸 1 本。付け根から先まで、少し曲がった線。
struct Axis {
    float2 base;
    float2 direction;  // 付け根での向き（長さ 1）
    float size;        // 長さ（タイルの一辺を 1 とする）
    float curve;       // 先での、横へのずれ（長さに対する割合）
    float radius;      // 付け根の太さの半分
};

float2 Side(float2 d) { return float2(d.y, -d.x); }  // d の右
float2 Turn(float2 d, float turns) {                 // 正で右へ回す
    float s, c;
    sincos(turns * SG_TAU, s, c);
    return d * c + Side(d) * s;
}
float2 PointAt(Axis axis, float t) { return axis.base + axis.size * (axis.direction * t + Side(axis.direction) * (axis.curve * t * t)); }
float2 DirectionAt(Axis axis, float t) { return normalize(axis.direction + Side(axis.direction) * (2.0 * axis.curve * t)); }

struct Hit {
    float height;
    float random;
    float stem;
};

void AddStem(Axis axis, float2 p, inout Hit hit) {
    float best = 1e9;
    float radius = 0.0;
    float2 a = axis.base;
    for (int i = 0; i < kAxisSegments; ++i) {
        const float2 b = PointAt(axis, float(i + 1) / float(kAxisSegments));
        const float2 ab = b - a;
        const float s = saturate(dot(p - a, ab) / max(dot(ab, ab), 1e-8));
        const float d = length(p - a - ab * s);
        if (d < best) {
            best = d;
            radius = axis.radius * lerp(1.0, 0.35, (float(i) + s) / float(kAxisSegments));
        }
        a = b;
    }
    const float cover = saturate((radius - best) / sg_texel() + 0.5);
    const float height = cover * kStemHeight * (0.8 + 0.2 * sqrt(saturate(1.0 - best * best / max(radius * radius, 1e-8))));
    if (height > hit.height) {
        hit.height = height;
        hit.stem = cover;
        hit.random = 0.0;
    }
}

void AddLeaf(float2 p, float2 base, float2 direction, float size, float3 h, inout Hit hit) {
    const float2 d = p - base;
    // 葉のタイルは、下端の中央が付け根、上が先。
    const float2 local = float2(dot(d, Side(direction)), dot(d, direction)) / max(size, 1e-4);
    if (abs(local.x) > 0.5 || local.y < 0.0 || local.y > 1.0) return;
    const float2 uv = float2(local.x + 0.5, 1.0 - local.y);
    float value;
    if (sg_connected(0)) {
        Texture2D<float4> pattern = ResourceDescriptorHeap[sg_input_index(0)];
        const float4 v = pattern.SampleLevel(sgLinearClamp, uv, 0);
        value = sg_is_color(0) ? sg_luma(v.rgb) : v.r;
    } else {
        // 葉が繋がっていなければ、縁のなだらかな楕円。
        value = saturate((0.5 - length(float2(local.x * 2.0, local.y - 0.5))) * 8.0);
    }
    value *= 1.0 - luminanceRandom * h.y;
    if (value > hit.height) {
        hit.height = value;
        hit.random = h.z;
        hit.stem = 0.0;
    }
}

void AddAxis(Axis axis, int index, int count, float2 p, inout Hit hit) {
    AddStem(axis, p, hit);
    const int perNode = (arrangement == 2) ? kWhorl : ((arrangement == 1) ? 2 : 1);
    const int nodes = max((count + perNode - 1) / perNode, 1);
    for (int i = 0; i < count; ++i) {
        const float3 h = sg_hash3(uint3(uint(i), uint(index), sgSeed));
        const float3 g = sg_hash3(uint3(uint(i) + 1000u, uint(index), sgSeed)) - 0.5;
        const int node = i / perNode;
        const bool last = (i == count - 1) && arrangement != 2;  // 先端の 1 枚は、枝の向きに付く
        float t = last ? 1.0 : lerp((index == 0) ? 0.25 : 0.2, 1.0, (float(node) + 0.5) / float(nodes));
        if (!last) t = saturate(t + g.x * jitter * 0.5 / float(nodes));
        float turn;
        if (arrangement == 2) {
            turn = leafAngle * (float(i % kWhorl) / float(kWhorl - 1) * 2.0 - 1.0);
        } else {
            const int parity = (arrangement == 1) ? (i % 2) : ((i + index) % 2);
            turn = last ? 0.0 : leafAngle * ((parity == 0) ? 1.0 : -1.0) * lerp(1.1, 0.75, t);
        }
        turn += g.y * jitter * 0.12;
        const float size = leafSize * lerp(1.0, tipSize, t) * (1.0 - 0.4 * jitter * h.x);
        AddLeaf(p, PointAt(axis, t), Turn(DirectionAt(axis, t), turn), size, h, hit);
    }
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const float2 uv = sg_tile_uv(sg_uv(id.xy));
    const float2 p = float2(uv.x - 0.5, 1.0 - uv.y);
    Hit hit;
    hit.height = 0.0;
    hit.random = 0.0;
    hit.stem = 0.0;

    Axis main_;
    main_.base = float2(0.0, 0.0);
    main_.direction = float2(0.0, 1.0);
    main_.size = span;
    main_.curve = bend * 0.35;
    main_.radius = thickness * 0.5;
    AddAxis(main_, 0, leaves, p, hit);
    for (int k = 0; k < sideTwigs; ++k) {
        // 側枝は左右交互に出て、先ほど短い。葉の数は長さに合わせて減らす。
        const float3 h = sg_hash3(uint3(uint(k), 7919u, sgSeed)) - 0.5;
        const float t = saturate(lerp(0.12, 0.8, (float(k) + 0.5) / float(sideTwigs)) + h.x * jitter * 0.4 / float(sideTwigs));
        const float way = (k % 2 == 0) ? -1.0 : 1.0;
        const float share = sideLength * lerp(1.0, 0.55, t) * (1.0 + h.y * jitter * 0.6);
        Axis axis;
        axis.base = PointAt(main_, t);
        axis.direction = Turn(DirectionAt(main_, t), way * sideAngle + h.z * jitter * 0.08);
        axis.size = span * share;
        axis.curve = -way * 0.12;  // 先は主軸の向きへ起き上がる
        axis.radius = main_.radius * 0.6;
        AddAxis(axis, k + 1, max(int(round(float(leaves) * share)), 1), p, hit);
    }
    sg_write_gray(id.xy, saturate(hit.height));
    sg_write_n(1, id.xy, float4(hit.random.xxx, 1.0));
    sg_write_n(2, id.xy, float4(hit.stem.xxx, 1.0));
}
