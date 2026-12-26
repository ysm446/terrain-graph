#pragma once

#include "renderer/MeshData.h"

#include <DirectXMath.h>

#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

// 歩行モードの人形と運転モードの車が当たる物（建物・木の幹・岩）。設計は docs/design/drive-mode.md の「当たり」。
//
// - 木は、幹の断面から測った柱の並び（Post）で表す。葉と細い枝は入れない。
// - 岩は形を粗くした三角形、建物は形そのままの三角形で表す。
// - 散布した物は十数万個になるので、置き場所だけを持っておき、調べた所の区画（4 m 四方）だけを三角形と柱に組み立てる。
//
// UI にも D3D12 にも依存しない。
namespace tg::character {

// 縦の柱の一区切り（モデルの座標。原点は底面の中心）。
struct Post {
    float x = 0.0f, z = 0.0f, radius = 0.0f;
    float low = 0.0f, high = 0.0f;
};

// モデル 1 つの当たりの形（モデルの座標。原点は底面の中心）。
struct ObstacleShape {
    std::vector<Post> posts;
    std::vector<DirectX::XMFLOAT3> triangles;  // 3 つで 1 枚
    // これより低い（大きさを掛けた後の高さ。m）物は当たらない。
    float minHeight = 0.0f;
    // モデルの大きさ。ComputeBounds で決める。
    float height = 0.0f, reach = 0.0f;
    bool Empty() const { return posts.empty() && triangles.empty(); }
};

// 幹のメッシュを水平に切り、断面ごとに柱を作る。origin は底面の中心。
std::vector<Post> MeasurePosts(const renderer::MeshData& mesh, const DirectX::XMFLOAT3& origin);
// 三角形を足す。cells は形を粗くする格子の、一番長い辺の分割数（0 なら粗くしない）。size は一番長い辺（m）。
void AppendTriangles(ObstacleShape& shape, const renderer::MeshData& mesh, const DirectX::XMFLOAT3& origin, float size, uint32_t cells);
// height は形の高さ（底面から。m）。柱と三角形を足し終えてから呼ぶ。
void ComputeBounds(ObstacleShape& shape, float height);

// 散布した点の置き方。ModelPreview.hlsl の LoadInstance と InstanceCulling.hlsl の CsCull に揃える。
struct ScatterPlacement {
    uint32_t seed = 1;
    float weightStart = 0.0f, weightEnd = 1.0f;
    float scaleMin = 1.0f, scaleMax = 1.0f;
    float align = 0.0f, offset = 0.0f;
    float sizeShrink = 0.0f;
    bool usePointSize = false;
    float modelSize = 1.0f;  // モデルの一番長い辺（m）
};
// 点 index の置き方（モデルの座標 → ワールド。倍率込み）。このモデルが選ばれない点と、間引いた点は偽。
// point は位置と直径、orientation は法線と向き、attribute は点の属性（無ければ null）。
bool PlaceScattered(const ScatterPlacement& placement, uint32_t index, const DirectX::XMFLOAT4& point, const DirectX::XMFLOAT4& orientation,
                    const DirectX::XMFLOAT4* attribute, DirectX::XMFLOAT4X4& matrix, float& scale);

class Obstacles {
public:
    void Clear();
    // 形を登録し、番号を返す。
    uint32_t AddShape(ObstacleShape shape);
    // 登録した形を置く。小さすぎて当たらない物は入れない。
    void Place(uint32_t shape, const DirectX::XMFLOAT4X4& matrix, float scale);
    // 大きな物（建物）は、置いたときに区画へ振り分ける。
    void PlaceLarge(const ObstacleShape& shape, const DirectX::XMFLOAT4X4& matrix, float scale);
    // 置き終えたら呼ぶ。
    void Build();
    bool Empty() const { return m_instances.empty() && m_large.empty(); }
    size_t Count() const { return m_instances.size(); }
    size_t LargeTriangles() const { return m_large.size(); }

    // (x, z) にある上を歩ける面のうち、高さが [minY, maxY] に入る一番高いもの。無ければ偽。
    bool Height(float x, float z, float minY, float maxY, float& outY);
    // 半径 radius、高さ [minY, maxY] の円柱を、当たっている物の外へ水平に押し出す。動かしたら moved を真にする。
    // 押し出しきれなければ偽。
    bool Push(float& x, float& z, float radius, float minY, float maxY, bool& moved);
    // direction は単位ベクトル。視線をさえぎる物（建物と大きな岩）に当たるまでの距離（当たらなければ maxDistance）。
    float Ray(const DirectX::XMFLOAT3& origin, const DirectX::XMFLOAT3& direction, float maxDistance);

private:
    struct Instance {
        DirectX::XMFLOAT4X4 matrix;
        uint32_t shape = 0;
        float scale = 1.0f, reach = 0.0f;
    };
    struct Triangle {
        DirectX::XMFLOAT3 p[3];
        float minX, maxX, minY, maxY, minZ, maxZ;
        bool walkable, blocksView;
    };
    struct Column {
        DirectX::XMFLOAT3 low, high;  // 軸の両端（ワールド）
        float radius;
    };
    struct Tile {
        std::vector<Triangle> triangles;
        std::vector<Column> columns;
    };
    static bool MakeTriangle(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b, const DirectX::XMFLOAT3& c, bool blocksView, Triangle& out);
    const Tile& TileAt(int x, int z);

    std::vector<ObstacleShape> m_shapes;
    std::vector<Instance> m_instances;
    // 置き場所の索引。区画より広いマスごとに、かかる物の番号を並べる。
    std::unordered_map<uint64_t, std::vector<uint32_t>> m_cells;
    std::vector<Triangle> m_large;
    std::unordered_map<uint64_t, std::vector<uint32_t>> m_largeTiles;
    // 組み立てた区画。
    std::unordered_map<uint64_t, Tile> m_tiles;
};

}  // namespace tg::character
