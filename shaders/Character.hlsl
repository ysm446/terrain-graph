// 歩行モードの人形。剛体のパーツを 1 回の描画で流す。
//
// 頂点はパーツのローカル座標で、uv.x のパーツ番号で行列を選ぶ（スキンのウェイトは持たない。
// 1 頂点 1 パーツ）。行列は回転と平行移動だけなので、法線も同じ行列で回せる。
//
// 陰影は GeneratedMesh.hlsl の ShadeGenerated と同じ式（直射光 × シャドウマップ × 雲影 + IBL）。
// シーンの HDR へ書くので、トーンマップはしない。
#include "AtmosphereCommon.hlsli"
#include "Brdf.hlsli"
#include "CompositeCommon.hlsli"
#include "SceneShadow.hlsli"

static const uint kMaxCharacterParts = 16;

// CharacterRenderer.cpp の CharacterConstants と同じ並び。
struct CharacterConstants {
    float4x4 viewProjection;  // 転置済み（mul(float4(p, 1), M)）
    float3 cameraPosition; float iblIntensity;
    float3 lightDirection; float lightIlluminance;
    float3 lightColor; uint partCount;
    uint irradianceIndex, prefilteredIndex, brdfLutIndex, prefilteredMipCount;
    float3 bodyColor; float roughness;
    float3 jointColor; float padding0;
    // 環境光を雲あり / 雲なしで混ぜる高さの範囲（m）と遮蔽の強さ（ModelPreview と同じ）。
    float ambientLow, ambientHigh, ambientOcclusion; uint clearIrradianceIndex;
    uint cloudNoiseIndex, atmosphericMode; float2 padding1;
    float4x4 parts[kMaxCharacterParts];  // 転置済み。パーツのローカル → ワールド
    SceneShadowData shadows;
    AtmosphericParameters atmosphere;
};
ConstantBuffer<CharacterConstants> g_character : register(b1);

#define TG_SCENE_SHADOWS g_character.shadows
#include "SceneShadow.hlsli"

struct VertexInput { float3 position : POSITION; float3 normal : NORMAL; float4 tangent : TANGENT; float2 uv : TEXCOORD0; };
struct PixelInput { float4 clip : SV_POSITION; float3 position : POSITION; float3 normal : NORMAL; float tint : TEXCOORD0; };

PixelInput VsMain(VertexInput input) {
    const uint part = min((uint)(input.uv.x + 0.5f), kMaxCharacterParts - 1);
    const float4x4 world = g_character.parts[part];
    PixelInput output;
    output.position = mul(float4(input.position, 1), world).xyz;
    output.normal = mul(float4(input.normal, 0), world).xyz;
    output.clip = mul(float4(output.position, 1), g_character.viewProjection);
    output.tint = input.uv.y;
    return output;
}

float4 PsMain(PixelInput input) : SV_TARGET {
    const float3 viewDirection = normalize(g_character.cameraPosition - input.position);
    // 裏から見たら法線を返す（巻き順には頼らない。GeneratedMesh.hlsl と同じ）。
    float3 normal = normalize(input.normal);
    if (dot(normal, viewDirection) < 0) normal = -normal;

    const float3 baseColor = lerp(g_character.bodyColor, g_character.jointColor, saturate(input.tint));
    float3 diffuseColor;
    float3 f0;
    SplitBaseColor(baseColor, 0.0f, diffuseColor, f0);
    const float roughness = clamp(g_character.roughness, kMinPerceptualRoughness, 1.0f);
    const float3 lightDirection = normalize(g_character.lightDirection);
    float visibility = SceneShadowVisibility(input.position, dot(normal, lightDirection));
    if (g_character.atmosphericMode != 0)
        visibility *= CloudShadow(input.position, g_character.atmosphere, g_character.cloudNoiseIndex);
    float3 radiance = ShadeDirectionalLight(normal, viewDirection, lightDirection, g_character.lightColor,
                                            g_character.lightIlluminance, diffuseColor, f0, roughness) * visibility;
    if (g_character.irradianceIndex != kInvalidTextureIndex) {
        const float3 irradiance = SampleAmbientIrradiance(
            g_character.irradianceIndex,
            g_character.atmosphericMode != 0 ? g_character.clearIrradianceIndex : kInvalidTextureIndex, normal,
            input.position.y, g_character.ambientLow, g_character.ambientHigh, g_character.ambientOcclusion);
        radiance += ShadeIblSplitSum(normal, viewDirection, diffuseColor, f0, roughness, irradiance,
                                     g_character.prefilteredIndex, g_character.brdfLutIndex,
                                     g_character.prefilteredMipCount) * g_character.iblIntensity;
    }
    return float4(radiance, 1);
}
