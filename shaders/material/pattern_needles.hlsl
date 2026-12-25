// pattern.needles: 針葉の付いた小枝 1 本。出力 0 は高さ、出力 1 は針葉ごとの乱数、出力 2 は枝の見えている所、出力 3 は形。
// params: int needles; float needleLength; float tipLength; float needleWidth; float needleAngle; float flatness;
//         float span; float bend; int sideTwigs; float sideLength; float sideAngle; float thickness; float jitter;
//         float luminanceRandom; int subTwigs; float subLength; float subAngle; int tufts;
//         float needleStart
// Twig と違い、単位タイルではなく画像の全体に 1 本を描く（1:2 の画像なら縦長の小枝になる）。
#include "material/sg_common.hlsli"

static const int kAxisSegments = 8;
static const float kStemHeight = 0.5;
static const float kRootMargin = 0.01;  // 付け根を画像の下端から離す。端で折り返して、上端へ枝がにじむのを防ぐ
static const float kNeedleTip = 0.5;    // 先の太さ（付け根に対する割合）

// 枝の軸 1 本。付け根から先まで、少し曲がった線。
struct Axis {
    float2 base;
    float2 direction;  // 付け根での向き（長さ 1）
    float size;        // 長さ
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
    float cover;
};

// 丸い断面の線分。戻り値は覆い、bulge は断面の盛り上がり（中央で 1、縁で 0）。
float Stroke(float2 p, float2 a, float2 b, float r0, float r1, out float along, out float bulge) {
    const float2 ab = b - a;
    along = saturate(dot(p - a, ab) / max(dot(ab, ab), 1e-10));
    const float d = length(p - a - ab * along);
    const float r = lerp(r0, r1, along);
    bulge = sqrt(saturate(1.0 - d * d / max(r * r, 1e-10)));
    return saturate((r - d) / sg_texel() + 0.5);
}

// groups が 1 以上なら、針葉を枝の上の点へ集める（短枝の房）。
void AddNeedle(Axis axis, int i, int count, int groups, uint index, float2 p, inout Hit hit) {
    const float3 h = sg_hash3(uint3(uint(i), index, sgSeed));
    const float3 g = sg_hash3(uint3(uint(i) + 65536u, index, sgSeed));
    float t = saturate((float(i) + 0.5 + (h.x - 0.5) * jitter) / float(count));
    // 枝のまわりのどちら側に付くか。up は手前（正）か奥（負）で、寝かせるほど左右だけになる。
    const float around = h.y * SG_TAU;
    float up = cos(around) * (1.0 - flatness);
    const float lateral = sqrt(max(1.0 - up * up, 0.0)) * ((sin(around) < 0.0) ? -1.0 : 1.0);
    // 開きぶんだけ枝から離れ、手前や奥へ倒れたものは短く見える。
    float s, c;
    sincos(needleAngle * SG_TAU * (1.0 + (h.z - 0.5) * jitter * 0.9), s, c);
    float random = g.z;
    float squash = 1.0;
    if (groups > 0) {
        const int group = min(i * groups / count, groups - 1);
        const float3 r = sg_hash3(uint3(uint(group) + 131072u, index, sgSeed));
        t = saturate((float(group) + 0.5 + (r.x - 0.5) * jitter * 0.6) / float(groups));
        up = h.z * 2.0 - 1.0;
        squash = 1.0 - 0.55 * r.y;             // 房は枝を横切る円盤なので、枝の向きには潰れて見える
        random = lerp(r.z, g.z, 0.3);          // 色は房ごとに揃える
    }
    t = lerp(needleStart, 1.0, t);             // 付け根の側を空ける
    const float2 ahead = DirectionAt(axis, t);
    const float size = needleLength * lerp(1.0, tipLength, t) * (1.0 - 0.4 * jitter * g.x);
    const float2 base = PointAt(axis, t);
    const float2 open = (groups > 0) ? ahead * (cos(around) * squash) + Side(ahead) * sin(around) : ahead * c + Side(ahead) * (s * lateral);
    const float2 tip = base + open * size;
    float along, bulge;
    const float cover = Stroke(p, base, tip, needleWidth * 0.5, needleWidth * 0.5 * kNeedleTip, along, bulge);
    if (cover <= 0.0) return;
    // 手前の針葉は枝より高く、奥の針葉は枝の下に隠れる。
    const float layer = kStemHeight + ((up >= 0.0) ? 0.06 : -0.06) + 0.28 * up * (0.3 + 0.7 * along) + (g.y - 0.5) * 0.24 * luminanceRandom;
    const float value = cover * layer * (0.82 + 0.18 * bulge);
    hit.cover = max(hit.cover, cover);
    if (value > hit.height) {
        hit.height = value;
        hit.random = random;
        hit.stem = 0.0;
    }
}

void AddAxis(Axis axis, uint index, float mainSize, float2 p, inout Hit hit) {
    // いちばん近い所を探す。枝を描くのと、届く針葉だけを調べるのに使う。
    float best = 1e9;
    float t = 0.0;
    float2 a = axis.base;
    for (int k = 0; k < kAxisSegments; ++k) {
        const float2 b = PointAt(axis, float(k + 1) / float(kAxisSegments));
        const float2 ab = b - a;
        const float s = saturate(dot(p - a, ab) / max(dot(ab, ab), 1e-10));
        const float d = length(p - a - ab * s);
        if (d < best) {
            best = d;
            t = (float(k) + s) / float(kAxisSegments);
        }
        a = b;
    }
    const float reach = needleLength * max(1.0, tipLength) + needleWidth + sg_texel();
    if (best > reach + axis.radius) return;

    const float radius = axis.radius * lerp(1.0, 0.4, t);
    const float cover = saturate((radius - best) / sg_texel() + 0.5);
    const float height = cover * kStemHeight * (0.85 + 0.15 * sqrt(saturate(1.0 - best * best / max(radius * radius, 1e-10))));
    hit.cover = max(hit.cover, cover);
    if (height > hit.height) {
        hit.height = height;
        hit.stem = cover;
        hit.random = 0.0;
    }

    // 針葉の数は枝の長さに比例させ、長さあたりの密度を揃える。
    const float bearing = axis.size * (1.0 - needleStart);
    const int count = max(int(round(float(needles) * bearing / max(mainSize, 1e-4))), 1);
    const float pitch = bearing / float(count);
    const int groups = (tufts > 0) ? max(int(round(float(tufts) * bearing / max(mainSize, 1e-4))), 1) : 0;
    const int extra = (groups > 0) ? count / groups + 1 : 1;  // 房へ寄せたぶん、本来の位置からずれる
    // 曲がりと、軸の先より外の画素のぶんだけ広めに取る。
    const float at = (t - needleStart) * axis.size;
    const int first = max(int(floor((at - reach * 1.2) / pitch)) - extra, 0);
    const int last = min(int(ceil((at + reach * 1.2) / pitch)) + extra, count - 1);
    for (int i = first; i <= last; ++i) AddNeedle(axis, i, count, groups, index, p, hit);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    // 距離の 1 は短い辺。原点は下端の中央、上が +Y。
    const float2 extent = sg_aspect();
    const float2 uv = sg_uv(id.xy);
    const float2 p = float2(uv.x - 0.5, 1.0 - uv.y) * extent;
    Hit hit;
    hit.height = 0.0;
    hit.random = 0.0;
    hit.stem = 0.0;
    hit.cover = 0.0;

    Axis main_;
    main_.base = float2(0.0, kRootMargin);
    main_.direction = float2(0.0, 1.0);
    main_.size = span * extent.y;
    main_.curve = bend * 0.35;
    main_.radius = thickness * 0.5;
    AddAxis(main_, 0u, main_.size, p, hit);
    for (int k = 0; k < sideTwigs; ++k) {
        // 側枝は左右交互に出て、先ほど短い。
        const float3 h = sg_hash3(uint3(uint(k), 7919u, sgSeed)) - 0.5;
        const float t = saturate(lerp(0.04, 0.9, (float(k) + 0.25) / float(sideTwigs)) + h.x * jitter * 0.4 / float(sideTwigs));
        const float way = (k % 2 == 0) ? 1.0 : -1.0;
        Axis axis;
        axis.base = PointAt(main_, t);
        axis.direction = Turn(DirectionAt(main_, t), way * sideAngle + h.z * jitter * 0.05);
        axis.size = main_.size * sideLength * (1.0 - 0.5 * t) * (1.0 + h.y * jitter * 0.6);
        axis.curve = -way * 0.08;  // 先は主軸の向きへ起き上がる
        axis.radius = main_.radius * 0.7;
        AddAxis(axis, uint(k) + 1u, main_.size, p, hit);
        for (int m = 0; m < subTwigs; ++m) {
            // 小枝は側枝の途中から、左右どちらかへ出る。番号は主軸・側枝（0〜16）と重ならないようにする。
            const uint index = 32u + uint(k) * 8u + uint(m);
            const float3 g = sg_hash3(uint3(index, 7919u, sgSeed)) - 0.5;
            const float3 r = sg_hash3(uint3(index, 104729u, sgSeed)) - 0.5;
            const float s = saturate(lerp(0.15, 0.85, (float(m) + 0.5) / float(subTwigs)) + g.x * jitter * 0.7 / float(subTwigs));
            const float turn = ((r.x < 0.0) ? -1.0 : 1.0) * subAngle * (1.0 + g.z * jitter * 0.9);
            Axis sub;
            sub.base = PointAt(axis, s);
            sub.direction = Turn(DirectionAt(axis, s), turn);
            sub.size = axis.size * subLength * (1.0 + g.y * jitter * 0.8);
            sub.curve = 0.0;
            sub.radius = axis.radius * 0.8;
            AddAxis(sub, index, main_.size, p, hit);
        }
    }
    sg_write_gray(id.xy, saturate(hit.height));
    sg_write_n(1, id.xy, float4(hit.random.xxx, 1.0));
    sg_write_n(2, id.xy, float4(hit.stem.xxx, 1.0));
    sg_write_n(3, id.xy, float4(hit.cover.xxx, 1.0));
}
