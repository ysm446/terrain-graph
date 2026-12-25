#pragma once
#include <filesystem>
#include <memory>
#include <string>

#include "compositor/MaterialLayer.h"
#include "renderer/MeshData.h"

namespace tg::building { struct Graph; }
namespace tg::vegetation { struct Graph; }
namespace tg::renderer {
struct ModelPart {
    MeshData mesh;
    uint32_t slot = 0;
};
struct ModelLod {
    std::vector<ModelPart> parts;
    uint32_t triangles = 0;
};
struct ModelGeometry {
    std::vector<ModelLod> lods;
    std::vector<std::string> slots;
    DirectX::XMFLOAT3 minimum{}, maximum{};
};
// インポスター（遠景用に多方向から焼いた画像）の設定。
struct ImpostorSettings {
    uint32_t frames = 12;      // 1 辺あたりの方向数（frames × frames 方向を撮る）
    uint32_t frameSize = 256;  // 1 方向の画像の一辺（px）
    bool fullSphere = false;   // 偽なら上半球だけ（地面に置く物向け。上からの解像度が倍）
    bool operator==(const ImpostorSettings&) const = default;
};
struct ModelImpostor {
    ImpostorSettings settings;  // 次に作るときの設定
    // 焼いた結果。画像はモデルの横に PNG で置く（色 / 法線 / 色むらの重み）。
    // variationPath は色むらを入れる前に焼いたものでは空（全画素が色むらを受ける扱い）。
    bool baked = false;
    ImpostorSettings bakedSettings;
    DirectX::XMFLOAT3 center{};  // 撮った球の中心と半径（モデル空間、m）
    float radius = 0;
    std::filesystem::path colorPath, normalPath, variationPath;
};
// CPU形状は不変・共有。履歴へ頂点配列を複製しない。
struct ModelAsset {
    uint64_t id = 0;
    std::filesystem::path assetPath;
    std::string assetUid;
    std::string name;
    // 形の元のファイル。FBX か植生グラフ（.tgvegetation）か建物グラフ（.tgbuilding）。
    std::filesystem::path path;
    // 植生グラフのときの株の番号（1 から）。同じグラフから形違いの株を作る。
    int sourceVariant = 1;
    // geometry を作ったときのグラフ（植生・建物）の更新時刻。変わっていたら作り直す。
    std::filesystem::file_time_type sourceTime{};
    std::shared_ptr<const ModelGeometry> geometry;
    std::vector<compositor::MaterialAssetId> materials;
    // materials の並びのスロット名。建物グラフだけが使う（スロットはグラフのマテリアル名で、編集で増減し、並びも変わる）。
    // 形に無くなったスロットの割り当ても、名前と一緒に後ろへ残す。
    std::vector<std::string> materialSlots;
    // LOD の切り替えの画面サイズ。画面の高さに対する、モデルの最大寸法（等倍のとき）の割合。
    // [i] が LOD i+1 に替わる大きさで、これより小さく映ると替わる。
    // 足りない段は LodScreenSize の既定値を使う。空なら全段が既定値。
    std::vector<float> lodScreenSizes;
    ModelImpostor impostor;
    std::string error;
};
// 形の元が植生グラフか、建物グラフか。IsGraphSource はそのどちらか（ファイルが変わったら作り直すもの）。
bool IsVegetationSource(const std::filesystem::path& path);
bool IsBuildingSource(const std::filesystem::path& path);
bool IsGraphSource(const std::filesystem::path& path);
// 植生グラフから variant（1 から）の株の形を作る。スロットは中身が無くても必ず幹・葉・芯の 3 つ（繋ぎ替えても、
// マテリアルの割り当てがずれない）。失敗したら null を返し、error に理由を入れる。別スレッドから呼んでよい。
std::shared_ptr<const ModelGeometry> BuildVegetation(const vegetation::Graph& graph, int variant, std::string& error);
// 建物グラフから形を作る。スロットはグラフのマテリアル名。LOD1 は浅い出入りを平らにし、細い立体を省いた形
// （三角形がほとんど減らなければ作らない）。失敗の扱いは BuildVegetation と同じ。
std::shared_ptr<const ModelGeometry> BuildBuilding(const building::Graph& graph, std::string& error);
// 建物グラフのモデルのマテリアルを、materialSlots の名前で形のスロットの並びに合わせる。ほかの形の元では何もしない。
void MatchMaterialSlots(ModelAsset& asset);
// 形の元を読む。植生グラフは asset.sourceVariant の株を作る。建物グラフは前の形のスロットと名前でマテリアルを合わせる。失敗したら geometry は変えず、error に理由を入れる。
bool LoadModel(const std::filesystem::path& path, ModelAsset& asset);
// 既定の画面サイズと、旧形式（切り替え距離）からの換算に使う縦の画角。カメラの既定と同じ 45°。
inline constexpr float kLodReferenceFovY = 0.7853981634f;
// LOD lod に替わる画面サイズ（画面の高さに対する割合）。lod 0 は 1。
float LodScreenSize(const ModelAsset& asset, size_t lod);
// 縦の画角 fovY で LOD lod に替わるカメラ距離（m、等倍のとき）。lod 0 は 0。
float LodStartDistance(const ModelAsset& asset, size_t lod, float fovY);
// 旧形式の切り替え距離（基準の画角での m、等倍のとき）を画面サイズへ換算する。
float LodScreenSizeFromDistance(const ModelAsset& asset, float distance);
}  // namespace tg::renderer
