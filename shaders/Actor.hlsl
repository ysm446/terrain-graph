// シーンの外の動く物（歩行モードの人形、運転モードの車）。剛体のパーツを 1 回の描画で流す。
//
// 頂点はパーツのローカル座標で、uv.x のパーツ番号で行列を選ぶ（スキンのウェイトは持たない。
// 1 頂点 1 パーツ）。行列は回転と平行移動だけなので、法線も同じ行列で回せる。
//
// 陰影は GeneratedMesh.hlsl の ShadeGenerated と同じ式（直射光 × シャドウマップ × 雲影 + IBL）。
// シーンの HDR へ書くので、トーンマップはしない。
#include "AtmosphereCommon.hlsli"
#include "Brdf.hlsli"
#include "SceneLamps.hlsli"
#include "CompositeCommon.hlsli"
#include "SceneShadow.hlsli"

static const uint kMaxActorParts = 16;
static const uint kMaxActorMaterials = 16;

struct ActorMaterial { float3 color; float metallic; float3 emission; float roughness; };

// ActorRenderer.cpp の ActorConstants と同じ並び。
struct ActorConstants {
    float4x4 viewProjection;  // 転置済み（mul(float4(p, 1), M)）
    float3 cameraPosition; float iblIntensity;
    float3 lightDirection; float lightIlluminance;
    float3 lightColor; uint partCount;
    uint irradianceIndex, prefilteredIndex, brdfLutIndex, prefilteredMipCount;
    // 環境光を雲あり / 雲なしで混ぜる高さの範囲（m）と遮蔽の強さ（ModelPreview と同じ）。
    float ambientLow, ambientHigh, ambientOcclusion; uint clearIrradianceIndex;
    uint cloudNoiseIndex, atmosphericMode; float opacity; float padding0;
    float4x4 parts[kMaxActorParts];  // 転置済み。パーツのローカル → ワールド
    ActorMaterial materials[kMaxActorMaterials];
    SceneShadowData shadows;
    AtmosphericParameters atmosphere;
    SceneLampData lamps;  // 車の前照灯
};
ConstantBuffer<ActorConstants> g_actor : register(b1);

#define TG_SCENE_SHADOWS g_actor.shadows
#include "SceneShadow.hlsli"

struct VertexInput { float3 position : POSITION; float3 normal : NORMAL; float4 tangent : TANGENT; float2 uv : TEXCOORD0; };
struct PixelInput { float4 clip : SV_POSITION; float3 position : POSITION; float3 normal : NORMAL; float material : TEXCOORD0; };

PixelInput VsMain(VertexInput input) {
    const uint part = min((uint)(input.uv.x + 0.5f), kMaxActorParts - 1);
    const float4x4 world = g_actor.parts[part];
    PixelInput output;
    output.position = mul(float4(input.position, 1), world).xyz;
    output.normal = mul(float4(input.normal, 0), world).xyz;
    output.clip = mul(float4(output.position, 1), g_actor.viewProjection);
    output.material = input.uv.y;
    return output;
}

float4 PsMain(PixelInput input) : SV_TARGET {
    const float3 viewDirection = normalize(g_actor.cameraPosition - input.position);
    // 裏から見たら法線を返す（巻き順には頼らない。GeneratedMesh.hlsl と同じ）。
    float3 normal = normalize(input.normal);
    if (dot(normal, viewDirection) < 0) normal = -normal;

    // 番号の間の値は、前後の材質を混ぜる（人形の、体から関節への境目）。
    const float slot = clamp(input.material, 0, kMaxActorMaterials - 1);
    const ActorMaterial from = g_actor.materials[(uint)slot], to = g_actor.materials[min((uint)slot + 1, kMaxActorMaterials - 1)];
    const float blend = frac(slot);
    const float3 baseColor = lerp(from.color, to.color, blend);
    float3 diffuseColor;
    float3 f0;
    SplitBaseColor(baseColor, lerp(from.metallic, to.metallic, blend), diffuseColor, f0);
    const float roughness = clamp(lerp(from.roughness, to.roughness, blend), kMinPerceptualRoughness, 1.0f);
    const float3 lightDirection = normalize(g_actor.lightDirection);
    float visibility = SceneShadowVisibility(input.position, dot(normal, lightDirection));
    if (g_actor.atmosphericMode != 0)
        visibility *= CloudShadow(input.position, g_actor.atmosphere, g_actor.cloudNoiseIndex);
    float3 radiance = ShadeDirectionalLight(normal, viewDirection, lightDirection, g_actor.lightColor,
                                            g_actor.lightIlluminance, diffuseColor, f0, roughness) * visibility;
    radiance += ShadeSceneLamps(g_actor.lamps, input.position, normal, viewDirection, diffuseColor, f0, roughness);
    if (g_actor.irradianceIndex != kInvalidTextureIndex) {
        const float3 irradiance = SampleAmbientIrradiance(
            g_actor.irradianceIndex,
            g_actor.atmosphericMode != 0 ? g_actor.clearIrradianceIndex : kInvalidTextureIndex, normal,
            input.position.y, g_actor.ambientLow, g_actor.ambientHigh, g_actor.ambientOcclusion);
        radiance += ShadeIblSplitSum(normal, viewDirection, diffuseColor, f0, roughness, irradiance,
                                     g_actor.prefilteredIndex, g_actor.brdfLutIndex,
                                     g_actor.prefilteredMipCount) * g_actor.iblIntensity;
    }
    radiance += lerp(from.emission, to.emission, blend);
    if (g_actor.opacity >= 1) return float4(radiance, 1);
    // 半透明（窓ガラス）。映り込みは薄めずに足し、斜めから見るほど向こうが見えなくなる。
    const float alpha = lerp(g_actor.opacity, 1, pow(1 - saturate(dot(normal, viewDirection)), 5));
    return float4(radiance / alpha, alpha);
}
