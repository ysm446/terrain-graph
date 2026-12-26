#pragma once

#include <DirectXMath.h>

namespace tg::renderer {

// 車の前照灯（左右 1 組）。地形・配置モデル・道路・動く物のすべてを同じ値で照らす。SceneLamps.hlsli と同じ並び。
// intensity（光度。cd）が 0 なら点いていない。影は落とさない。
struct SceneLamps {
    DirectX::XMFLOAT3 left{};
    float intensity = 0.0f;
    DirectX::XMFLOAT3 right{};
    float range = 150.0f;  // 光が届く距離（m）。端では 0 へ落とす
    DirectX::XMFLOAT3 direction{0.0f, 0.0f, 1.0f};
    float padding0 = 0.0f;
    DirectX::XMFLOAT3 color{1.0f, 0.94f, 0.84f};
    float padding1 = 0.0f;
};
static_assert(sizeof(SceneLamps) == 64);

}  // namespace tg::renderer
