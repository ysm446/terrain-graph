// shape.leaf: 葉 1 枚の形。出力 0 は形、出力 1 は高さ（形の中は 0.5 以上）、出力 2 は葉脈。
// params: int form (0 葉身 / 1 扇形 / 2 掌状); float span; float width; float widest; float sharpness; float bend;
//         int teeth; float toothDepth; int lobes; float lobeDepth; float petiole; int veins; float veinDepth
#include "material/sg_common.hlsli"

struct Leaf {
    float inside;  // 正なら葉の中
    float camber;  // 反り（葉の中央で 1、縁で 0）
    float vein;    // いちばん近い葉脈までの距離（タイルの一辺を 1 とする）
};

static const float kVeinWidth = 0.006;
static const float kPalmAngle = 2.2;  // 掌状の、中央から端の裂片の外側まで（ラジアン）
static const float kPalmReach = 0.75;  // 掌状の、裂片の集まる所から先までの長さの割合

// 付け根から先への割合 t での幅（いちばん広い peak の所で 1）。先と付け根の細り方は、ベータ分布の形。
// ぎざぎざは先を向く（付け根の側からなだらかに広がり、先の側で切れ込む）。
float Profile(float t, float peak) {
    const float along = clamp(t, 1e-5, 1.0 - 1e-5);
    const float k = lerp(1.0, 2.4, sharpness);
    const float w = pow(along / peak, k * peak) * pow((1.0 - along) / (1.0 - peak), k * (1.0 - peak));
    return (teeth > 0) ? w * (1.0 - toothDepth * (1.0 - frac(along * float(teeth)))) : w;
}

// 葉身。t は付け根から先への割合。
Leaf Blade(float2 p, float size, float halfWidth) {
    Leaf leaf;
    const float t = p.y / size;
    const float edge = halfWidth * Profile(t, widest);
    const float x = abs(p.x);
    leaf.inside = edge - x - max(max(-t, t - 1.0), 0.0) * size;
    leaf.camber = 1.0 - saturate(x / max(edge, 1e-4));
    leaf.vein = x;
    if (veins > 0) {
        const float pitch = size / float(veins);
        const float s = (p.y - x * 0.9) / pitch;  // 側脈は斜め上へ伸びる
        if (s > 0.0) leaf.vein = min(leaf.vein, abs(frac(s) - 0.5) * pitch * 0.74);
    }
    return leaf;
}

// 扇形。付け根を中心にした扇で、外の縁に切れ込みが入る。
Leaf Fan(float2 p, float size, float halfWidth) {
    Leaf leaf;
    const float r = max(length(p), 1e-5);
    const float angle = atan2(p.x, p.y);
    const float spread = asin(min(halfWidth / size, 1.0));
    float rim = size * (1.0 - 0.1 * pow(abs(angle) / max(spread, 1e-3), 2.0));
    if (teeth > 0) rim *= 1.0 - toothDepth * 0.25 * (0.5 + 0.5 * cos(angle / max(spread, 1e-3) * float(teeth) * SG_PI));
    // 横の縁は、付け根では狭く、外へ行くほど開く。
    const float side = spread * lerp(0.6, 1.0, saturate(r / size));
    leaf.inside = min((side - abs(angle)) * r, rim - r);
    for (int i = 1; i < lobes; ++i) {
        const float slit = spread * (2.0 * float(i) / float(lobes) - 1.0);
        const float start = size * (1.0 - lobeDepth);
        if (r > start) leaf.inside = min(leaf.inside, abs(angle - slit) * r - 0.12 * (r - start));
    }
    leaf.camber = saturate((rim - r) / size * 2.0);
    leaf.vein = 1.0;
    if (veins > 0) {
        const float pitch = 2.0 * spread / float(veins);
        leaf.vein = abs(frac(angle / pitch) - 0.5) * pitch * r;
    }
    return leaf;
}

// 掌状。付け根の少し上を中心に、裂片が放射状に伸びる。
Leaf Palm(float2 p, float size, float halfWidth) {
    Leaf leaf;
    const float reach = size * kPalmReach;
    p.y -= size - reach;
    p.x *= reach / max(halfWidth, 1e-3);
    const float r = max(length(p), 1e-5);
    const float angle = atan2(p.x, p.y);
    const float count = float(max(lobes, 1));
    const float pitch = 2.0 * kPalmAngle / count;
    const float index = clamp(floor((angle + kPalmAngle) / pitch), 0.0, count - 1.0);
    const float center = (index + 0.5) * pitch - kPalmAngle;
    const float tip = reach * lerp(1.0, 0.5, pow(abs(center) / kPalmAngle, 1.5));
    // 裂片 1 つは葉身と同じ輪郭。隣の裂片と重なる太さにして、根元の側を 1 枚につなげる。
    const float along = r * cos(angle - center);
    const float across = r * abs(sin(angle - center));
    const float peak = clamp(1.0 - lobeDepth, 0.1, 0.9);
    const float edge = 1.35 * tip * peak * tan(min(pitch * 0.5, 1.2)) * Profile(along / tip, peak);
    leaf.inside = edge - across - max(max(-along, along - tip), 0.0);
    leaf.camber = 1.0 - saturate(across / max(edge, 1e-4));
    leaf.vein = across;
    if (veins > 0) {
        const float gap = reach / float(veins);
        const float s = (along - across * 0.9) / gap;
        if (s > 0.0) leaf.vein = min(leaf.vein, abs(frac(s) - 0.5) * gap * 0.74);
    }
    return leaf;
}

// p はタイルの中の座標（中央下が原点、上が +Y、一辺が 1）。
Leaf Evaluate(float2 p, out bool stalk) {
    const float total = max(span, 0.05);
    p.y -= (1.0 - total) * 0.5;
    const float t = p.y / total;
    p.x -= bend * 0.25 * total * t * t;
    const float stem = total * petiole;
    const float size = total - stem;
    // 葉柄は葉の中まで入れて、つなぎ目を隠す（掌状では、裂片の集まる所まで）。
    const float joint = stem + ((form == 2) ? size * (1.0 - kPalmReach) : 0.0) + total * 0.05;
    stalk = petiole > 0.0 && p.y > 0.0 && p.y < joint && abs(p.x) < 0.012;
    const float halfWidth = width * 0.5;
    p.y -= stem;
    if (form == 1) return Fan(p, size, halfWidth);
    if (form == 2) return Palm(p, size, halfWidth);
    return Blade(p, size, halfWidth);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    const float2 uv = sg_tile_uv(sg_uv(id.xy));
    const float2 p = float2(uv.x - 0.5, 1.0 - uv.y);
    // 縁の形が複雑なので、距離から滑らかにせず、画素の中の 16 点で数える。
    float cover = 0.0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            bool stalk;
            const float2 offset = (float2(x, y) - 1.5) * 0.25 * sg_texel();
            const Leaf leaf = Evaluate(p + offset, stalk);
            cover += (leaf.inside > 0.0 || stalk) ? 1.0 / 16.0 : 0.0;
        }
    }
    bool onStalk;
    const Leaf leaf = Evaluate(p, onStalk);
    const float line_ = saturate((kVeinWidth - leaf.vein) / max(sg_texel(), kVeinWidth * 0.5) + 0.5);
    const float vein = (leaf.inside > 0.0) ? line_ : (onStalk ? 1.0 : 0.0);
    const float surface = 0.8 + 0.2 * saturate(leaf.camber) - 0.3 * veinDepth * vein;
    sg_write_n(0, id.xy, float4(cover, cover, cover, 1.0));
    sg_write_n(1, id.xy, float4((cover * surface).xxx, 1.0));
    sg_write_n(2, id.xy, float4((cover * vein).xxx, 1.0));
}
