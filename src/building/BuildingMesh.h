#pragma once

#include "renderer/MeshData.h"

#include <cstdint>
#include <string>
#include <vector>

namespace tg::building {

// マテリアル 1 つぶんの三角形の範囲。
struct SubMesh {
    uint32_t indexOffset = 0;
    uint32_t indexCount = 0;
    std::string material;  // グラフのマテリアル名。モデルのスロット名になる
};

// 別のアセットを部品として置く場所（part.asset）。形状は複製しない。
struct PartInstance {
    std::string assetId;
    DirectX::XMFLOAT4X4 local;  // 部品の座標 → このメッシュの座標（行ベクトル規約。等倍率だけ）
    int variant = 0;            // 変種の番号（1 から）。0 なら variantKey から決める
    uint32_t variantKey = 0;
};

// 建物グラフを評価したメッシュ。頂点は全マテリアルで共有し、範囲で分ける。
struct BuildingMesh {
    std::vector<renderer::MeshVertex> vertices;
    std::vector<uint32_t> indices;
    std::vector<SubMesh> subMeshes;
    // ベイク用の UV（uv.atlas）。無ければ空、あれば vertices と同じ数。
    std::vector<DirectX::XMFLOAT2> bakeUvs;
    // 置いた部品。boundsMin / boundsMax には含めない。
    std::vector<PartInstance> parts;
    DirectX::XMFLOAT3 boundsMin{0.0f, 0.0f, 0.0f};
    DirectX::XMFLOAT3 boundsMax{0.0f, 0.0f, 0.0f};
};

}  // namespace tg::building
