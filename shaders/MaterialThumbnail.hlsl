// マテリアル一覧に出すサムネイルを描く。
//
// 通常素材は球、レイヤー素材は斜め上から見た平面、マテリアルグラフは正面から見た平面を解析的に描く。
// 見た目を比べるためのものなので、プレビュー本体と厳密に一致させる必要はない。
//
// **円の外はアルファ 0 で抜く。背景色を焼き込まない。**
// サムネイルはレイヤーパネル（#1E1E1E）とマテリアル一覧（#232323）の両方に出るので、
// 背景を塗ると必ずどちらかで四角い色違いの板に見える。
// 抜いておけば ImGui が置いた先の色に重ねてくれる。

#include "Brdf.hlsli"
#include "CompositeCommon.hlsli"
#include "LayerMaterial.hlsli"
#include "Tonemap.hlsli"

struct ThumbnailConstants
{
    uint outputIndex;
    uint size;
    uint baseColorIndex;   // sRGB の SRV。kInvalidTextureIndex なら定数
    uint normalIndex;

    uint roughnessIndex;
    uint metallicIndex;
    uint aoIndex;
    uint heightIndex;      // 今は使わない。将来の視差用に枠だけ確保する

    float3 baseColorTint;
    float roughnessValue;

    float metallicValue;
    float aoValue;
    float uvScale;
    // スカラーのマップのチャンネル指定。4bit ずつ TG_CHANNEL_SLOT_* の順。
    uint mapChannels;

    // ベースカラーの調整（ティントを掛けたあとに効く）。合成と同じ値を渡すこと。
    float2 colorAdjust;  // 色相（ラジアン）, 彩度
    float brightness;    // 明度（倍率）
    float flatAspect;    // 0 より大きければ、マップ全体を正面から見た平面に描く。値はマップの幅 / 高さ
    LayerMaterialData layerMaterial;
};

ConstantBuffer<ThumbnailConstants> g_thumbnail : register(b1);


float4 SampleMap(uint index, float2 uv)
{
    Texture2D<float4> map = ResourceDescriptorHeap[index];
    return map.SampleLevel(g_samplerLinearWrap, uv, 0.0f);
}

// スカラーのマップを 1 つ読む。指定されたチャンネルだけを取り出す。
float SampleScalarMap(uint index, uint channelSlot, float2 uv)
{
    return SelectChannel(SampleMap(index, uv),
                         UnpackChannel(g_thumbnail.mapChannels, channelSlot));
}

// 絵の 1 画素に近い大きさのミップを読む（平面はマップ全体を縮めて写すので、細い葉がちらつかないように）。
float4 SampleFlat(uint index, float2 uv, float pixels)
{
    Texture2D<float4> map = ResourceDescriptorHeap[index];
    uint width, height, levels;
    map.GetDimensions(0, width, height, levels);
    return map.SampleLevel(g_samplerLinearWrap, uv, max(0.0f, log2(max(width, height) / pixels)));
}

// 影を付けた色（リニア）。サムネイル専用の固定スタジオ光。
float3 ShadeStudio(float3 normal, float3 viewDirection, float3 keyDirection, float3 baseColor,
                   float roughness, float metallic, float ambientOcclusion)
{
    float3 diffuseColor;
    float3 f0;
    SplitBaseColor(baseColor, metallic, diffuseColor, f0);

    // 下限はビューポート（MeshPbr）と揃える。ずれていると、同じマテリアルが
    // サムネイルと本描画で違う粗さに見える。
    const float clampedRoughness = clamp(roughness, kMinPerceptualRoughness, 1.0f);
    const float3 fillDirection = normalize(float3(0.72f, 0.58f, 0.38f));
    float3 radiance = ShadeDirectionalLight(normal, viewDirection, keyDirection,
        float3(1.0f, 0.90f, 0.78f), 4.8f, diffuseColor, f0, clampedRoughness);
    radiance += ShadeDirectionalLight(normal, viewDirection, fillDirection,
        float3(0.94f, 0.97f, 1.0f), 2.0f, diffuseColor, f0, clampedRoughness);

    // 底面を明るく持ち上げず、上側だけに控えめな環境光を補う。
    const float hemisphere = saturate(normal.y * 0.5f + 0.5f);
    radiance += diffuseColor * lerp(0.012f, 0.065f, hemisphere) * ambientOcclusion;

    // 全方向のニュートラルな環境光。陰側の素材色を読みやすくし、
    // AOによる溝の暗さは残す。金属にも弱い環境反射を補う。
    radiance += (diffuseColor + f0) * 0.08f * ambientOcclusion;
    return radiance;
}

// マップ全体を正面から見た平面。長いほうの辺を枠に合わせる。不透明度（ベースカラーの A）で抜く。
float4 ShadeFlat(uint2 pixel)
{
    const float2 extent = g_thumbnail.flatAspect > 1.0f ? float2(1.0f, 1.0f / g_thumbnail.flatAspect)
                                                        : float2(g_thumbnail.flatAspect, 1.0f);
    const float2 uv = ((float2(pixel) + 0.5f) / float(g_thumbnail.size) - 0.5f) / extent + 0.5f;
    if (any(uv < 0.0f) || any(uv > 1.0f)) return 0.0f;
    const float pixels = float(g_thumbnail.size);

    float4 color = float4(g_thumbnail.baseColorTint, 1.0f);
    if (g_thumbnail.baseColorIndex != kInvalidTextureIndex) color *= SampleFlat(g_thumbnail.baseColorIndex, uv, pixels);
    float roughness = g_thumbnail.roughnessValue, metallic = g_thumbnail.metallicValue, ambientOcclusion = g_thumbnail.aoValue;
    if (g_thumbnail.roughnessIndex != kInvalidTextureIndex)
        roughness = SelectChannel(SampleFlat(g_thumbnail.roughnessIndex, uv, pixels), UnpackChannel(g_thumbnail.mapChannels, TG_CHANNEL_SLOT_ROUGHNESS));
    if (g_thumbnail.metallicIndex != kInvalidTextureIndex)
        metallic = SelectChannel(SampleFlat(g_thumbnail.metallicIndex, uv, pixels), UnpackChannel(g_thumbnail.mapChannels, TG_CHANNEL_SLOT_METALLIC));
    if (g_thumbnail.aoIndex != kInvalidTextureIndex)
        ambientOcclusion = SelectChannel(SampleFlat(g_thumbnail.aoIndex, uv, pixels), UnpackChannel(g_thumbnail.mapChannels, TG_CHANNEL_SLOT_AO));
    float3 normal = float3(0.0f, 0.0f, 1.0f);
    if (g_thumbnail.normalIndex != kInvalidTextureIndex)
    {
        // 焼いた法線は DirectX の向き（緑 = 画像の下）。絵の上を +Y にする。
        const float3 sampled = SampleFlat(g_thumbnail.normalIndex, uv, pixels).rgb * 2.0f - 1.0f;
        normal = normalize(float3(sampled.x, -sampled.y, max(sampled.z, 1e-3f)));
    }
    // 球のキー（左後ろ）では正面の平面に当たらないので、左上の手前から照らす。
    const float3 radiance = ShadeStudio(normal, float3(0.0f, 0.0f, 1.0f), normalize(float3(-0.6f, 0.55f, 0.58f)),
                                        color.rgb, roughness, metallic, ambientOcclusion);
    return float4(LinearToSrgb(ApplyTonemap(radiance, kTonemapAces)), saturate(color.a));
}

[numthreads(8, 8, 1)]
void CsMain(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    if (dispatchThreadId.x >= g_thumbnail.size || dispatchThreadId.y >= g_thumbnail.size)
    {
        return;
    }

    RWTexture2D<float4> output = ResourceDescriptorHeap[g_thumbnail.outputIndex];
    if (g_thumbnail.flatAspect > 0.0f)
    {
        output[dispatchThreadId.xy] = ShadeFlat(dispatchThreadId.xy);
        return;
    }

    // 出力の中心を原点、半径 1 の円に正規化する。y は上向きにする。
    const float2 uvCentered =
        ((float2(dispatchThreadId.xy) + 0.5f) / float(g_thumbnail.size)) * 2.0f - 1.0f;
    const float2 disc = float2(uvCentered.x, -uvCentered.y);
    const float radiusSq = dot(disc, disc);

    // 少し余白を取って球を収める。
    const float sphereRadius = 0.92f;
    const bool layered = g_thumbnail.layerMaterial.count > 0;
    // 方位45度・仰角35.3度の正投影。平面の四隅が菱形に収まる。
    // カメラの右=(1,0,-1)/sqrt(2)、上=(-1,2,-1)/sqrt(6)。
    const float2 planePoint = float2(disc.x - disc.y * 1.732051f,
                                     -disc.x - disc.y * 1.732051f);
    const float radius = layered ? max(abs(planePoint.x), abs(planePoint.y)) : sqrt(radiusSq);

    // 輪郭のジャギーを消すための幅。disc は size テクセルで [-1, 1] を張るので、
    // 1 テクセル = 2 / size。その 1.5 倍を半値幅にする（合わせて 3 テクセル）。
    const float aa = (layered ? 3.0f : 1.5f) / float(g_thumbnail.size);

    if (radius > sphereRadius + aa)
    {
        output[dispatchThreadId.xy] = float4(0.0f, 0.0f, 0.0f, 0.0f);
        return;
    }

    const float2 spherePoint = (layered ? planePoint : disc) / sphereRadius;
    const float3 geometricNormal = layered ? float3(0,1,0) :
        float3(spherePoint, sqrt(saturate(1.0f - dot(spherePoint, spherePoint))));

    // マップは円板の座標でそのまま引く。球へ厳密に貼るのではなく、
    // 「その素材がどう見えるか」を確かめられれば足りる。
    const float2 uv = (spherePoint * 0.5f + 0.5f) * g_thumbnail.uvScale;

    float3 baseColor = g_thumbnail.baseColorTint;
    if (g_thumbnail.baseColorIndex != kInvalidTextureIndex)
    {
        baseColor *= SampleMap(g_thumbnail.baseColorIndex, uv).rgb;
    }
    baseColor = AdjustBaseColor(baseColor, g_thumbnail.colorAdjust.x, g_thumbnail.colorAdjust.y,
                                g_thumbnail.brightness);

    float roughness = g_thumbnail.roughnessValue;
    if (g_thumbnail.roughnessIndex != kInvalidTextureIndex)
    {
        roughness = SampleScalarMap(g_thumbnail.roughnessIndex,
                                    TG_CHANNEL_SLOT_ROUGHNESS, uv);
    }

    float metallic = g_thumbnail.metallicValue;
    if (g_thumbnail.metallicIndex != kInvalidTextureIndex)
    {
        metallic = SampleScalarMap(g_thumbnail.metallicIndex, TG_CHANNEL_SLOT_METALLIC, uv);
    }

    float ambientOcclusion = g_thumbnail.aoValue;
    if (g_thumbnail.aoIndex != kInvalidTextureIndex)
    {
        ambientOcclusion = SampleScalarMap(g_thumbnail.aoIndex, TG_CHANNEL_SLOT_AO, uv);
    }

    // 球の接空間は、正面を向いているので x が接線、y が従法線でよい。
    float3 normal = geometricNormal;
    if (g_thumbnail.normalIndex != kInvalidTextureIndex)
    {
        const float3 sampled = SampleMap(g_thumbnail.normalIndex, uv).rgb * 2.0f - 1.0f;
        // 円板の左右端では法線がほぼ ±X になり、X 軸からの直交化が縮退して
        // NaN（輝点・黒点）が出る。BuildOrthonormalBasis と同じく軸を切り替える。
        const float3 axis = (abs(geometricNormal.x) < 0.999f) ? float3(1.0f, 0.0f, 0.0f)
                                                              : float3(0.0f, 1.0f, 0.0f);
        const float3 tangent =
            normalize(axis - geometricNormal * dot(geometricNormal, axis));
        const float3 bitangent = cross(geometricNormal, tangent);
        normal = normalize(tangent * sampled.x + bitangent * sampled.y +
                           geometricNormal * sampled.z);
    }

    if (g_thumbnail.layerMaterial.count > 0) {
        // 仮の道路（道路系のマスクがあるときだけ幅が入る）を平面の中央に置く。x を道路の左端からの横位置にずらす。
        float2 meters = uv;
        if (g_thumbnail.layerMaterial.road.x > 0) meters.x -= (g_thumbnail.uvScale - g_thumbnail.layerMaterial.road.x) * 0.5f;
        const LayerMaterialSample material = EvaluateLayerMaterial(g_thumbnail.layerMaterial, meters, uv, 1.732051f * g_thumbnail.uvScale / g_thumbnail.size, float2(1,1), float2(1,0), float2(0,1));
        baseColor = material.color; roughness = material.surface.x; metallic = material.surface.y; ambientOcclusion = material.surface.z;
        normal = normalize(float3(material.normal.x, material.normal.z, material.normal.y));
    }

    const float3 viewDirection = layered ? normalize(float3(1,1,1)) : float3(0.0f, 0.0f, 1.0f);

    // サムネイル専用の固定スタジオ光。横から凹凸を拾い、正面下部に陰を残す。
    // 左上の暖色キーと右上の弱い中性色フィル。強い青いリムは作らない。
    // カメラ正面(+Z)を0°として方位−120°、仰角27°。左斜め後ろから照らす。
    const float3 keyDirection = normalize(float3(-0.771634f, 0.453990f, -0.445503f));
    const float3 radiance = ShadeStudio(normal, viewDirection, keyDirection, baseColor, roughness, metallic, ambientOcclusion);

    // 輪郭は「縁を暗く落とす」のではなくアルファで抜く。
    // 落とすと、素材の色によっては濃いグレーの輪郭として見えてしまう。
    // 球らしさは斜めを向いた法線のシェーディングだけで足りる。
    const float coverage = 1.0f - smoothstep(sphereRadius - aa, sphereRadius + aa, radius);

    output[dispatchThreadId.xy] =
        float4(LinearToSrgb(ApplyTonemap(radiance, kTonemapAces)), coverage);
}
