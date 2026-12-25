// マテリアルグラフの評価結果を、ほかの素材と同じ形のテクスチャへ焼く（ミップ付き）。
//   CsBaseColor: RGB = Albedo（表示色のまま。読む側の SRV が sRGB）、A = 不透明度
//   CsNormal:    法線（DirectX の向きに揃える）
//   CsOrm:       R = AO、G = ラフネス、B = メタルネス
//   CsHeight:    R16F のハイト
//   CsMip / CsMipHeight: 1 つ上のミップを 2×2 で縮める
//   CsFill:      抜けた画素（A が 0）を、まわりの覆いのある画素の色で埋める
//   CsCoverage:  不透明度が 0.5 以上の画素を数える
// 定数は src/compositor/MaterialGraphs.cpp の BakeConstants と並びを合わせること。

cbuffer BakeConstants : register(b0)
{
    uint3 g_inputs;    // 入力の SRV
    uint g_output;     // 出力の UAV
    uint g_connected;  // ビット i が立っていれば入力 i は繋がっている
    uint g_colorMask;  // ビット i が立っていれば入力 i は Color（立っていなければ Gray）
    uint g_flags;      // kFlag*
    uint g_width;      // 出力の大きさ
    uint g_height;
};

SamplerState g_linearWrap : register(s2);

static const uint kFlagNormalOpenGl = 1u;  // CsNormal: 入力の緑が画像の上を向く
static const uint kFlagMipSrgb = 2u;       // CsMip: リニアで平均して sRGB で書く
static const uint kFlagMipNormal = 4u;     // CsMip: 法線として平均し、長さを 1 に戻す
static const uint kFlagMipCoverage = 8u;   // CsMip: 色を不透明度で重み付けして平均する

float4 ReadInput(uint i, uint2 pixel, float4 fallback)
{
    if (((g_connected >> i) & 1u) == 0u)
    {
        return fallback;
    }
    // ノードごとに解像度が違うことがあるので UV で引く（同じ大きさなら画素の中心に当たる）。
    const float2 uv = (float2(pixel) + 0.5f) / float2(g_width, g_height);
    Texture2D<float4> tex = ResourceDescriptorHeap[g_inputs[i]];
    const float4 v = tex.SampleLevel(g_linearWrap, uv, 0.0f);
    return ((g_colorMask >> i) & 1u) != 0u ? v : float4(v.rrr, 1.0f);
}

float ReadGray(uint i, uint2 pixel, float fallback)
{
    const float3 v = ReadInput(i, pixel, float4(fallback.xxx, 1.0f)).rgb;
    const bool color = (((g_colorMask & g_connected) >> i) & 1u) != 0u;
    return color ? dot(v, float3(0.2126f, 0.7152f, 0.0722f)) : v.r;
}

bool Inside(uint2 pixel) { return all(pixel < uint2(g_width, g_height)); }

void Write(uint2 pixel, float3 value, float alpha)
{
    if (Inside(pixel))
    {
        RWTexture2D<unorm float4> output = ResourceDescriptorHeap[g_output];
        output[pixel] = float4(saturate(value), saturate(alpha));
    }
}

[numthreads(8, 8, 1)]
void CsBaseColor(uint3 id : SV_DispatchThreadID)
{
    // Albedo が無ければ白。マテリアルのティントがそのまま色になる。
    Write(id.xy, ReadInput(0, id.xy, 1.0f).rgb, ReadGray(1, id.xy, 1.0f));
}

[numthreads(8, 8, 1)]
void CsNormal(uint3 id : SV_DispatchThreadID)
{
    float3 n = ReadInput(0, id.xy, float4(0.5f, 0.5f, 1.0f, 1.0f)).rgb;
    if ((g_flags & kFlagNormalOpenGl) != 0u)
    {
        n.g = 1.0f - n.g;
    }
    Write(id.xy, n, 1.0f);
}

[numthreads(8, 8, 1)]
void CsOrm(uint3 id : SV_DispatchThreadID)
{
    Write(id.xy, float3(ReadGray(0, id.xy, 1.0f), ReadGray(1, id.xy, 0.5f), ReadGray(2, id.xy, 0.0f)), 1.0f);
}

[numthreads(8, 8, 1)]
void CsHeight(uint3 id : SV_DispatchThreadID)
{
    if (Inside(id.xy))
    {
        RWTexture2D<float> output = ResourceDescriptorHeap[g_output];
        output[id.xy] = saturate(ReadGray(0, id.xy, 0.5f));
    }
}

float3 SrgbToLinear(float3 c)
{
    return select(c <= 0.04045f, c / 12.92f, pow((c + 0.055f) / 1.055f, 2.4f));
}

float3 LinearToSrgb(float3 c)
{
    return select(c <= 0.0031308f, c * 12.92f, 1.055f * pow(max(c, 1e-6f), 1.0f / 2.4f) - 0.055f);
}

[numthreads(8, 8, 1)]
void CsMip(uint3 id : SV_DispatchThreadID)
{
    Texture2D<float4> source = ResourceDescriptorHeap[g_inputs[0]];
    uint width, height;
    source.GetDimensions(width, height);
    const uint2 last = uint2(width, height) - 1u;
    float4 sum = 0.0f;
    float weights = 0.0f;
    for (uint i = 0; i < 4; ++i)
    {
        float4 texel = source.Load(int3(min(id.xy * 2u + uint2(i & 1u, i >> 1u), last), 0));
        if ((g_flags & kFlagMipNormal) != 0u) texel.rgb = texel.rgb * 2.0f - 1.0f;
        if ((g_flags & kFlagMipSrgb) != 0u) texel.rgb = SrgbToLinear(texel.rgb);
        // すべて抜けている所は、ただの平均になる（CsFill が埋める）。
        const float weight = (g_flags & kFlagMipCoverage) != 0u ? texel.a + 1e-4f : 1.0f;
        sum += float4(texel.rgb * weight, texel.a * 0.25f);
        weights += weight;
    }
    float3 value = sum.rgb / weights;
    if ((g_flags & kFlagMipNormal) != 0u) value = value / max(length(value), 1e-4f) * 0.5f + 0.5f;
    if ((g_flags & kFlagMipSrgb) != 0u) value = LinearToSrgb(value);
    Write(id.xy, value, sum.a);
}

// 粗いミップから細かいミップへ順に呼ぶ。粗いミップは色を不透明度で重み付けして縮めてあるので、
// 抜けた画素には「近くの覆いのある画素の平均色」が入る。縁の補間とミップで、抜けた所の色が混ざるのを防ぐ。
[numthreads(8, 8, 1)]
void CsFill(uint3 id : SV_DispatchThreadID)
{
    if (!Inside(id.xy)) return;
    RWTexture2D<unorm float4> output = ResourceDescriptorHeap[g_output];
    const float4 own = output[id.xy];
    if (own.a > 0.0f) return;
    Texture2D<float4> coarse = ResourceDescriptorHeap[g_inputs[0]];
    const float2 uv = (float2(id.xy) + 0.5f) / float2(g_width, g_height);
    output[id.xy] = float4(coarse.SampleLevel(g_linearWrap, uv, 0.0f).rgb, 0.0f);
}

groupshared uint gs_covered;

[numthreads(8, 8, 1)]
void CsCoverage(uint3 id : SV_DispatchThreadID, uint index : SV_GroupIndex)
{
    if (index == 0) gs_covered = 0;
    GroupMemoryBarrierWithGroupSync();
    if (Inside(id.xy))
    {
        Texture2D<float4> source = ResourceDescriptorHeap[g_inputs[0]];
        if (source.Load(int3(id.xy, 0)).a >= 0.5f) InterlockedAdd(gs_covered, 1u);
    }
    GroupMemoryBarrierWithGroupSync();
    if (index == 0)
    {
        RWStructuredBuffer<uint> count = ResourceDescriptorHeap[g_output];
        InterlockedAdd(count[0], gs_covered);
    }
}

[numthreads(8, 8, 1)]
void CsMipHeight(uint3 id : SV_DispatchThreadID)
{
    if (!Inside(id.xy)) return;
    Texture2D<float> source = ResourceDescriptorHeap[g_inputs[0]];
    uint width, height;
    source.GetDimensions(width, height);
    const uint2 last = uint2(width, height) - 1u;
    float sum = 0.0f;
    for (uint i = 0; i < 4; ++i)
    {
        sum += source.Load(int3(min(id.xy * 2u + uint2(i & 1u, i >> 1u), last), 0)) * 0.25f;
    }
    RWTexture2D<float> output = ResourceDescriptorHeap[g_output];
    output[id.xy] = sum;
}
