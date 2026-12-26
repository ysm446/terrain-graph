// 車の前照灯（左右 1 組）の直接光。地形（MeshPbr）・配置モデル（ModelPreview）・道路（GeneratedMesh）・
// 動く物（Actor）が共有する。C++ 側は renderer/SceneLamps.h。Brdf.hlsli を先に読み込むこと。
#ifndef TG_SCENE_LAMPS_HLSLI
#define TG_SCENE_LAMPS_HLSLI

struct SceneLampData
{
    float3 left;
    float intensity;   // 光度（cd）。0 なら点いていない
    float3 right;
    float range;       // 光が届く距離（m）
    float3 direction;  // 照らす向き（正規化済み）
    float padding0;
    float3 color;
    float padding1;
};

// 走行用の配光。横に広く縦に薄い。対向車はいないので、起伏が見えるように上へも広げる。away は光源から離れる向き。
float LampBeam(float3 away, float3 direction)
{
    const float forward = dot(away, direction);
    if (forward <= 0.0f)
    {
        return 0.0f;
    }
    const float up = away.y - direction.y;
    const float side = dot(away, normalize(float3(direction.z, 0.0f, -direction.x) + float3(1e-5f, 0.0f, 0.0f)));
    const float height = up / ((up > 0.0f) ? 0.11f : 0.30f);
    const float width = side / (0.60f * forward);  // 真横へ近づくほど 0 に落とす（境目を出さない）
    const float forward2 = forward * forward;
    return exp(-height * height - width * width) + 0.006f * forward2 * forward2;
}

float3 ShadeSceneLamps(SceneLampData lamps, float3 position, float3 normal, float3 viewDirection,
                       float3 diffuseColor, float3 f0, float roughness)
{
    float3 radiance = float3(0.0f, 0.0f, 0.0f);
    if (lamps.intensity <= 0.0f)
    {
        return radiance;
    }
    [unroll]
    for (int i = 0; i < 2; ++i)
    {
        const float3 toLamp = (i == 0 ? lamps.left : lamps.right) - position;
        const float distanceSq = dot(toLamp, toLamp);
        const float edge = distanceSq / (lamps.range * lamps.range);
        if (edge >= 1.0f)
        {
            continue;
        }
        const float3 lightDirection = toLamp / sqrt(max(distanceSq, 1e-6f));
        const float window = (1.0f - edge * edge) * (1.0f - edge * edge);
        // 灯体の大きさより近い所で発散させない。
        const float illuminance = lamps.intensity * LampBeam(-lightDirection, lamps.direction) * window / max(distanceSq, 0.09f);
        radiance += ShadeDirectionalLight(normal, viewDirection, lightDirection, lamps.color, illuminance,
                                          diffuseColor, f0, roughness);
    }
    // シーンの色は半精度で、上限（65504）を超えると無限大になって画面全体が壊れる。余裕を残して切る。
    return min(radiance, 30000.0f);
}

#endif
