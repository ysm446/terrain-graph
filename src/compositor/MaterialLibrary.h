#pragma once
#include "graph/LayerMaterial.h"
#include "compositor/LayerMaterialGpu.h"

#include "compositor/MaterialLayer.h"
#include "compositor/TextureLibrary.h"
#include "rhi/Device.h"
#include "rhi/PipelineCache.h"

#include <string>
#include <vector>

namespace tg::compositor {

// **色むら（モデル用）。** 配置の点が持つ色むらの値（0〜1、0.5 が中立）に応じて、
// ベースカラーを寄せる。どこでどれだけ寄せるかはグラフ（散布の Variation）が決め、
// 何色へ寄せるかはここ（樹種のマテリアル）が決める。既定は何もしない。
//
// 値が 0.5 から 0 / 1 へ離れるほど、それぞれの端の調整（色相・彩度・明度）へ線形に寄る。
// 調整の式はベースカラーの調整（AdjustBaseColor）と同じで、テクスチャの明暗は残る。
// 描き方（不透明度の扱い）。road-material-editor の BlendMode と同じ並び。
enum class BlendMode : uint32_t {
    Opaque = 0,       // 不透明
    Masked = 1,       // 切り抜き（不透明度がしきい値未満の画素を描かない）
    Translucent = 2,  // 半透明（不透明度で混ぜる）
};

struct ColorVariation {
    float lowHueDegrees = 0.0f, lowSaturation = 1.0f, lowBrightness = 1.0f;     // 値 0 の端
    float highHueDegrees = 0.0f, highSaturation = 1.0f, highBrightness = 1.0f;  // 値 1 の端
    // 株ごとの乱数で値をずらす幅（±）。同じ場所に並んだ株にも個体差を付ける。
    float jitter = 0.0f;

    // 何もしない設定か。インポスターはこれが偽のパーツの画素だけに色むらを掛ける。
    bool IsIdentity() const {
        return lowHueDegrees == 0.0f && lowSaturation == 1.0f && lowBrightness == 1.0f &&
               highHueDegrees == 0.0f && highSaturation == 1.0f && highBrightness == 1.0f;
    }
};

// マテリアル 1 つぶん。PBR のマップ一式に名前を付けたもの。
//
// レイヤーはマテリアルを 1 つ参照する（Quixel Mixer と同じ形）。
// マップを個別に差し替えるのではなく、マテリアルを差し替えることで見た目を変える。
// マスクだけはレイヤー固有なので、ここには入れない。
inline constexpr float kMaxTranslucency = 2.0f;

struct MaterialAsset {
    MaterialAssetId id = kNoMaterialAsset;
    std::filesystem::path assetPath;
    std::string assetUid;
    std::optional<graph::LayerMaterial> layerMaterial;
    LayerMaterialGpu layerGpu;
    std::string layerError;
    std::string name;

    // **マテリアルグラフ（.sgraph）。** 空でなければ、下のマップはグラフを焼いた結果で、
    // MaterialGraphs::Sync が割り当てる（保存もしない）。画像のマップとは同時に使えない。
    std::filesystem::path graphPath;

    // 未指定のスロットは下の定数を使う。
    // ベースカラーと法線は RGB をそのまま使うのでチャンネル指定は要らない。
    TextureId baseColor = kNoTexture;  // sRGB として読む
    TextureId normal = kNoTexture;     // タンジェント空間法線（リニア）
    // スカラーのマップは「テクスチャ + チャンネル」で指定する。
    // Megascans の _ORD のように 1 枚へ詰めたテクスチャを使えるようにするため。
    MapSlot roughness;
    MapSlot metallic;
    MapSlot ambientOcclusion;
    MapSlot height;

    // **乗算の中立値なので 1.0。** マップがあるときは掛け算で効く
    // （`layerBaseColor *= テクスチャ`）ため、1 以外を既定にすると
    // 外から持ち込んだ素材のアルベドが黙って変わってしまう。
    // マップが無いスロットでは、この値がそのままベースカラーになる。
    DirectX::XMFLOAT3 baseColorTint = {1.0f, 1.0f, 1.0f};

    // **ベースカラーだけの調整。** ティントを掛けた**あと**に効く。
    //
    // ティント（掛ける色）では彩度を上げられず、色相も回せない。
    // スキャン素材を混ぜるときの「少し彩度を落として馴染ませる」「もう少し黄色へ」を
    // ここで行う。明るさはティストではなくティントの役目なので持たない
    // （両方が効くと、どちらで明るくしたのか分からなくなる）。
    //
    // 計算はリニア空間のまま（`AdjustBaseColor`）。色相は灰色の軸まわりの回転、
    // 彩度は輝度へ寄せる / 離す。法線やラフネスには掛けない（意味を持たないため）。
    float hueShiftDegrees = 0.0f;  // -180〜180
    float saturation = 1.0f;       // 0 で無彩色、1 でそのまま
    float brightness = 1.0f;       // ベースカラーに掛ける倍率。1 でそのまま

    float roughnessValue = 0.5f;
    float metallicValue = 0.0f;
    float ambientOcclusionValue = 1.0f;

    // **法線マップの緑を反転して読むか。**
    //
    // 法線マップには 2 つの規約がある。
    //   OpenGL 規約 : 緑 = 画像の上向き（−V）。Megascans などの既定
    //   DirectX 規約: 緑 = 画像の下向き（+V）
    // このアプリが自分で作る法線（ハイトの勾配）と、平面の接空間は
    // **DirectX 規約**に揃えてあるので、OpenGL 規約のマップはそのままだと
    // V 方向（平面では世界の Z）の陰影が反転する。
    //
    // **既定は反転する（＝ OpenGL 規約として読む）。** 手元の素材（Megascans）が
    // そちらで、既定を DirectX にすると読み込んだ素材が軒並み反転して見えるため。
    bool flipNormalGreen = true;

    // **不透明度（アルファ抜き）。** 描き方、切り抜きのしきい値、不透明度のマップと値。
    // マップが無ければベースカラーのアルファを使う（葉のカードの画像のアルファ）。
    // 地形のレイヤー合成には効かない。モデルは半透明を持たないので切り抜きとして描く。
    BlendMode blendMode = BlendMode::Opaque;
    float maskThreshold = 0.5f;
    MapSlot opacity;
    float opacityValue = 1.0f;  // マップもベースカラーのアルファも使わないときの不透明度（半透明用）
    // 切り抜きのしきい値。不透明なら 0（抜かない）。半透明もモデルでは切り抜きとして扱う。
    float AlphaCutoff() const { return blendMode == BlendMode::Opaque ? 0.0f : maskThreshold; }
    // 裏面も描く（モデル用）。裏から見たときは法線を反転して陰影を付ける。
    bool twoSided = false;
    // 透ける光（モデル用）。裏から当たった光に「ベースカラー × 色 × 強さ」を掛けて表へ出す。0 で透けない。
    float translucency = 0.0f;  // 0〜kMaxTranslucency
    DirectX::XMFLOAT3 translucencyColor{1.0f, 1.0f, 1.0f};  // リニア
    // 配置の点の色むらへの応え方（モデル用）。葉のマテリアルに設定し、幹は既定のままにする。
    ColorVariation colorVariation;

    // 一覧に出すサムネイル。マップかパラメータを変えたら作り直す。
    rhi::GpuTexture thumbnail;
    bool thumbnailDirty = true;
    // 球ではなく、マップ全体を正面から見た平面に描く（マテリアルグラフのサムネイル）。
    bool flatThumbnail = false;
};

// チャンネル指定をシェーダへ渡す形へ詰める。並びは TG_CHANNEL_SLOT_* と一致させること。
uint32_t PackMaterialChannels(const MaterialAsset& asset);

// マテリアルを保持し、サムネイルを作る。
class MaterialLibrary {
public:
    void Destroy(rhi::Device& device);

    LayerMaterialGpu CompileLayerMaterial(const MaterialAsset& asset, const TextureLibrary& textures, std::string& error) const;
    MaterialAssetId Add(const std::string& name);
    // ID を保ったまま作り直す。**アンドゥで削除を取り消すときに使う。**
    // Add で作ると新しい ID が振られ、レイヤーからの参照が切れてしまう。
    MaterialAsset& RestoreAsset(MaterialAssetId id, const std::string& name);
    MaterialAssetId Duplicate(const MaterialAsset& source);
    void Remove(rhi::Device& device, MaterialAssetId id);
    void Clear(rhi::Device& device);

    const std::vector<MaterialAsset>& Entries() const { return m_entries; }
    const MaterialAsset* Find(MaterialAssetId id) const;
    MaterialAsset* FindMutable(MaterialAssetId id);

    // サムネイルの作り直しを予約する。マップやパラメータを変えたら呼ぶ。
    void MarkThumbnailDirty(MaterialAssetId id);

    // 1 枚の ORD テクスチャを AO(R) / ラフネス(G) / ハイト(B) へまとめて割り当てる。
    // Megascans の `_ORD` の並びに合わせてある。
    void AssignOrdTexture(MaterialAssetId id, TextureId texture);

    // 予約された合成材質を組み直し、サムネイルを作る。**フレームの外で呼ぶこと。**
    // buildThumbnails を偽にすると組み直しだけを行い、サムネイルの要求は残す
    // （フレームの中で RenderPendingThumbnails に作らせるため）。
    void ProcessPendingWork(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                            const TextureLibrary& textures, bool buildThumbnails = true);

    // 予約されたサムネイルを、いま記録中のコマンドリストへ積む。**フレームの中で呼ぶ。**
    // GPU 待機を挟まないので、スライダーを離した拍子に画が止まらない。
    void RenderPendingThumbnails(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                                 ID3D12GraphicsCommandList* commandList,
                                 const TextureLibrary& textures);

    // 一覧で使うサムネイルのハンドル。まだ無ければ ptr が 0。
    D3D12_GPU_DESCRIPTOR_HANDLE ThumbnailHandle(MaterialAssetId id) const;

private:
    // 予約されているぶんをまとめて作る。commandList の扱いは BuildThumbnail と同じ。
    void BuildPendingThumbnails(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                                const TextureLibrary& textures,
                                ID3D12GraphicsCommandList* commandList);
    // commandList を渡すとそこへ積み、渡さなければ即時実行（GPU 待機あり）で作る。
    bool BuildThumbnail(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                        const TextureLibrary& textures, MaterialAsset& asset,
                        ID3D12GraphicsCommandList* commandList = nullptr);

    std::vector<MaterialAsset> m_entries;
    MaterialAssetId m_nextId = 1;
};

}  // namespace tg::compositor
