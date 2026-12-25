// pattern.scatter: 形状の入力を、格子に縛られない位置へばらまく。出力 0 は形、出力 1 は形ごとの乱数。
// params: int density; int perCell; float size; float sizeRandom; float rotation; float rotationRandom;
//         float luminanceRandom; float mask; int blend (0 Max / 1 Add); float avoidOverlap
#include "material/sg_common.hlsli"

struct ScatterInstance {
    bool alive;       // 間引きと密度の入力で消えていない
    float2 center;    // マス単位
    float size;       // 形状のタイルの一辺（マス単位）
    float turns;      // 回転
    float luminance;  // 輝度の倍率
    float random;     // 形ごとの一様乱数（位置・大きさ・輝度とは独立）
};

// マス cell の k 番目の形。乱数はマスの位置とシードだけで決まるので、どのピクセルから見ても同じ。
ScatterInstance scatter_instance(int2 cell, int k, int2 gridI, bool hasDensity) {
    ScatterInstance inst;
    const uint seed = sgSeed + uint(k) * 747796405u;
    const float3 h0 = sg_cell_hash(cell, gridI, seed);
    const float3 h1 = sg_cell_hash(cell, gridI, seed + 0x9E3779B9u);
    const float3 h2 = sg_cell_hash(cell, gridI, seed + 0x85EBCA6Bu);
    inst.center = float2(cell) + h0.xy;
    inst.size = max(size * (1.0 - sizeRandom * h1.x), 1e-4);
    inst.turns = rotation + (h0.z - 0.5) * rotationRandom;
    inst.luminance = 1.0 - luminanceRandom * h1.y;
    inst.random = h2.y;
    inst.alive = h1.z >= mask;
    if (inst.alive && hasDensity) {
        // 密度の入力が明るいところほど残す。
        inst.alive = h2.x < sg_sample_gray(1, inst.center / float2(gridI));
    }
    return inst;
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
    // マスは正方形（長い辺には縦横比のぶん多く並べる）。
    const int2 gridI = max(density, 1) * sg_aspect_i();
    const float2 grid = float2(gridI);
    const float2 g = sg_uv(id.xy) * grid;
    const int2 base = int2(floor(g));
    Texture2D<float4> pattern = ResourceDescriptorHeap[sg_input_index(0)];
    const bool hasPattern = sg_connected(0);
    const bool hasDensity = sg_connected(1);
    const int instances = clamp(perCell, 1, 4);

    float result = 0.0;
    float top = 0.0;     // いちばん上に見えている形の値
    float random = 0.0;  // その形の乱数
    // 形はマスの 2 倍まで大きくでき、位置もマスの中で自由なので、周囲 5×5 のマスを調べる。
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            const int2 cell = base + int2(dx, dy);
            for (int k = 0; k < instances; ++k) {
                const ScatterInstance inst = scatter_instance(cell, k, gridI, hasDensity);
                if (!inst.alive) continue;
                float2 local = sg_rotate(g - inst.center, inst.turns);
                local /= inst.size;
                // 元の大きさのタイルの外なら、縮めた後も外。
                if (abs(local.x) > 0.5 || abs(local.y) > 0.5) continue;

                if (avoidOverlap > 0.0) {
                    // 形を、タイルに内接する円とみなす。隣の形と円が重なるなら、接するところまで
                    // 大きさの比で分け合って縮める。どの形も縮むだけなので、順番に依らず重ならない。
                    // 円が重なりうるのは中心の距離が 2 マス未満のときなので、周囲 5×5 のマスで足りる。
                    float fit = 1.0;
                    for (int ny = -2; ny <= 2; ++ny) {
                        for (int nx = -2; nx <= 2; ++nx) {
                            for (int nk = 0; nk < instances; ++nk) {
                                if (nx == 0 && ny == 0 && nk == k) continue;
                                const ScatterInstance other = scatter_instance(cell + int2(nx, ny), nk, gridI, hasDensity);
                                if (!other.alive) continue;
                                fit = min(fit, 2.0 * distance(inst.center, other.center) / (inst.size + other.size));
                            }
                        }
                    }
                    local /= max(lerp(1.0, fit, avoidOverlap), 1e-4);
                }

                const float2 patternUv = local + 0.5;
                if (patternUv.x < 0.0 || patternUv.x > 1.0 || patternUv.y < 0.0 || patternUv.y > 1.0) continue;
                float value;
                if (hasPattern) {
                    const float4 v = pattern.SampleLevel(sgLinearClamp, patternUv, 0);
                    value = sg_is_color(0) ? sg_luma(v.rgb) : v.r;
                } else {
                    // 形状が繋がっていなければ、縁のなだらかな丸。
                    value = saturate((0.5 - length(local)) * 6.0);
                }
                value *= inst.luminance;
                result = (blend == 1) ? result + value : max(result, value);
                if (value > top) {
                    top = value;
                    random = inst.random;
                }
            }
        }
    }
    sg_write_gray(id.xy, saturate(result));
    // 形の外は 0。形の中は、いちばん上に見えている形の乱数。
    sg_write_n(1, id.xy, float4(random, random, random, 1.0));
}
