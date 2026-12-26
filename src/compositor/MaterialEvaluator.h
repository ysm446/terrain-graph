#pragma once

#include "compositor/MaterialLibrary.h"
#include "compositor/MaterialStack.h"
#include "compositor/MeshFootprint.h"
#include "compositor/PaintMask.h"
#include "compositor/TextureLibrary.h"

#include <array>
#include <unordered_map>
#include <vector>
#include "rhi/ComputeQueue.h"
#include "rhi/Device.h"
#include "rhi/PipelineCache.h"

namespace tg::compositor {

// 合成結果のチャンネルセット。plan.md の定義に対応する。
// Surface ごとの重みに記録できる ID の上限（6 ビット。0 は「なし」）。これを超えた Surface は上限の ID に重なる。
inline constexpr uint32_t kMaxSurfaceLayerId = 63;

// 近景マテリアルを貼れる Surface の ID の上限（地形の描画の定数に並べる数。これ以上の ID は近景なし）。
inline constexpr uint32_t kNearLayerCount = 32;

// 近景マテリアルの表の 1 行（Surface の ID ごと）。地形の描画が、Surface ごとの重み（layers）と
// 合わせて、同じマテリアルを人間のスケールで貼り直すのに使う。
struct NearLayer {
    uint32_t baseColorSrv = kInvalidTextureIndex;  // 無ければ近景なし
    uint32_t normalSrv = kInvalidTextureIndex;
    float tileMeters = 0.0f;  // 近景の 1 周の長さ（m）
    uint32_t flags = 0;       // bit0: 法線マップの緑を反転して読む
};
using NearLayerTable = std::array<NearLayer, kNearLayerCount>;

struct MaterialTextureSet {
    rhi::GpuTexture baseColor;  // R11G11B10_FLOAT
    rhi::GpuTexture normal;     // R16G16_FLOAT（xy のみ、z は再構成）
    rhi::GpuTexture surface;    // R8G8B8A8_UNORM（R=Roughness, G=Metallic, B=AO）
    // R32_FLOAT。R16 だと 0〜1 の全幅が標高差なので、600 m の地形で 1 ULP が約 0.3 m。
    // ブラー / 堆積の後にここから作り直す法線が階段になるため 32bit にした。
    rhi::GpuTexture height;
    // --- 水チャンネル（水の場と流れの場）。水を張るノード（Liquid / Lake / River）が書く ---
    // 水の場（R16G16B16A16_FLOAT）。x = 水際からの符号付き距離（m。水の中が正）、
    // y = 符号付きの水深（m）、z = 波の強さ（0〜1）、w = 波打ち際を出す度合い。
    // 水が無ければ x / y は「水なし」（大きな負の値）。
    rhi::GpuTexture water;
    // 流れの場（R16G16B16A16_FLOAT）。xy = 流れの速度（m/s。x が +U、y が +V の向き。ワールドでは
    // +X / +Z）、z = 水面の被覆（どの水でも）、w = 早瀬の度合い（0〜1）。無ければ全面 0。
    rhi::GpuTexture flow;
    // Surface ごとの重み（R32_UINT。上位 3 つの Surface の ID と重み。shaders/LayerWeights.hlsli）。
    // 色を塗る Surface が積む。地形の描画が近景マテリアルを貼り直すのに使う（design/near-material.md）。
    // ID は地形グラフの Surface を下から数えた番号（1〜kMaxSurfaceLayerId）。
    rhi::GpuTexture layers;

    bool IsValid() const { return baseColor.IsValid(); }
};

// 風の場（Wind Field）の作業用。1 組を順に使い回す。構造化バッファに
// (k * res + j) * res + i の並びで置く。
struct WindResources {
    rhi::GpuBuffer velocity;    // float4（xyz: 速度 m/s、w: 固体フラグ）
    rhi::GpuBuffer pressureA;   // float（ヤコビの ping-pong）
    rhi::GpuBuffer pressureB;
    rhi::GpuBuffer divergence;  // float
    uint32_t resolution = 0;
    uint32_t layers = 0;

    bool IsValid() const { return velocity.IsValid(); }
};

struct FluvialResources {
    // 作業用。**川筋 1 本ずつ順に使い回す**（同時に 2 本は走らない）ので 1 組でよい。
    // 一番大きいグリッドに合わせて作り、小さい川筋はその左上だけを使う。
    rhi::GpuTexture heights;         // R32_FLOAT 解析用ハイト
    rhi::GpuTexture heightsScratch;  // R32_FLOAT ぼかし / 窪み埋めの二重バッファ
    rhi::GpuTexture weights0;        // RGBA32_FLOAT 配分重み k=0..3
    rhi::GpuTexture weights1;        // RGBA32_FLOAT 配分重み k=4..7
    rhi::GpuTexture accumA;          // R32_FLOAT 流量（ヤコビ反復の ping-pong）
    rhi::GpuTexture accumB;
    rhi::GpuTexture maxScratch;      // R32_UINT 1x1 正規化用の最大値（InterlockedMax）
    uint32_t workResolution = 0;

    bool IsValid() const { return heights.IsValid(); }
};

// 堆積（Sediment）の作業リソース。**合成解像度とは別のグリッド**で回し、
// 結果は差分として合成解像度へ足し戻す（反復回数がそのまま効くため）。
struct SedimentResources {
    rhi::GpuTexture bedrock;    // R32_FLOAT 動かない基盤
    rhi::GpuTexture sediment;   // R32_FLOAT 可動な土砂（Mask 出力の元）
    rhi::GpuTexture outgoing;   // RGBA32_FLOAT 4 方向への流出
    rhi::GpuTexture original;   // R32_FLOAT 始まりの高さ（差分を出すため）
    rhi::GpuTexture maxScratch; // R32_UINT 1x1 厚みの最大値（正規化に使う）
    uint32_t resolution = 0;

    bool IsValid() const { return sediment.IsValid(); }
};

// 積雪（Snow）の作業リソース。堆積と同じく**合成解像度とは別のグリッド**で回し、
// 結果は積雪厚として合成解像度へ足し戻す。雪は下地を削らないので、
// 「元の高さ」は基盤そのもの（堆積の original に当たる枚は要らない）。
struct SnowResources {
    rhi::GpuTexture base;       // R32_FLOAT 下地のハイト（雪を除いた面）
    rhi::GpuTexture thickness;  // R32_FLOAT 積雪厚（Mask 出力の元）
    rhi::GpuTexture outflow;    // RG32_FLOAT 流出（x = 量、y = 向き + 1）
    rhi::GpuTexture scratch;    // RG32_FLOAT ならしの作業用（x = 雪面、y = 元の厚み）
    uint32_t resolution = 0;

    bool IsValid() const { return thickness.IsValid(); }
};

// 河川（River）の作業リソース。川筋と同じく**合成解像度とは別のグリッド**で回し、
// 掘った河床は差分として、水面は置き換えとして合成解像度へ書き戻す。
// マスクの元になる値（水面高 / 水際からの距離 / 掘った地形 / 湖の深さ / 半幅）は
// 解析グリッドの R32 で持つ（合成の Height は R16 で、水面の勾配を持てない）。
// 水面の被覆と水深だけは合成解像度で持つ（島の縁を合成解像度で出すため）。
struct RiverResources {
    rhi::GpuTexture heights;     // R32_FLOAT 解析用ハイト（ならした地形）
    rhi::GpuTexture scratch;     // R32_FLOAT ぼかし / 窪み埋めの二重バッファ
    rhi::GpuTexture surface;     // R32_FLOAT 窪みを埋めた面 = 水面高
    rhi::GpuTexture weights0;    // RGBA32_FLOAT 配分重み k=0..3
    rhi::GpuTexture weights1;    // RGBA32_FLOAT 配分重み k=4..7
    rhi::GpuTexture accumA;      // R32_FLOAT 流量（ヤコビ反復の ping-pong）
    rhi::GpuTexture accumB;
    rhi::GpuTexture width;       // R32_FLOAT 中心線セルの半幅（セル）。川でなければ 0
    rhi::GpuTexture jfaA;        // RGBA32_FLOAT JFA（xy = 種の座標, z = 評価値, w = 有効）
    rhi::GpuTexture jfaB;
    rhi::GpuTexture maxScratch;  // R32_UINT 1x1 流量の最大値
    rhi::GpuTexture waterLevel;  // R32_FLOAT 水面高（川の外は最寄りの川の水面高）
    rhi::GpuTexture distance;    // R32_FLOAT 水際からの距離（m。内側は負）
    rhi::GpuTexture ground;      // R32_FLOAT 掘った後の地形
    rhi::GpuTexture lakeDepth;   // R32_FLOAT 埋めた面 − 地形（湖の深さ）
    rhi::GpuTexture halfWidth;   // R32_FLOAT 最寄りの川の半幅（m）
    rhi::GpuTexture waterFine;   // R16_FLOAT 水面の被覆（合成解像度）
    rhi::GpuTexture depthFine;   // R16_FLOAT 水深（合成解像度。河床の深さで 1）
    uint32_t resolution = 0;
    uint32_t fineResolution = 0;

    bool IsValid() const { return surface.IsValid(); }
};

// 論文に基づく多段侵食。レベルはテクスチャの左上 n×n を使う。
struct MultiScaleBreachCache {
    rhi::GpuBuffer readback;
    rhi::GpuBuffer upload;
    rhi::ComPtr<ID3D12Fence> fence;
    uint64_t fenceValue = 0;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint = {};
    uint64_t bytes = 0;
    bool ready = false;
};

struct MultiScaleErosionResources {
    rhi::GpuTexture state[2]; // RGBA32: 高さ(m)、集水面積(m²)、浮遊土砂、流出重みの分母
    uint32_t resolution = 0;
};

// 水滴侵食の作業リソース。差分 / 流量 / 堆積は固定小数点の int で積む。
struct DropletResources {
    rhi::GpuTexture heights;     // R32_FLOAT 作業ハイト（m）
    rhi::GpuTexture source;      // R32_FLOAT レベル間の拡大元
    rhi::GpuTexture original;    // R32_FLOAT 解析グリッドに落とした元の高さ（差分用）
    rhi::GpuTexture delta;       // R32_SINT  1 反復の差分（固定小数）
    rhi::GpuTexture flow;        // R32_SINT  流量（Flow マスクの元）
    rhi::GpuTexture deposit;     // R32_SINT  堆積量（Deposit マスクの元）
    rhi::GpuTexture maxScratch;  // R32_UINT 1x1 マスクの正規化用の最大値
    uint32_t resolution = 0;

    bool IsValid() const { return heights.IsValid(); }
};

// 崩落（Crumbling）の作業リソース。**合成解像度で回す**（岩片は m 単位の
// 小さな形なので、粗いグリッドでは形にならない）。
//
// 積む先は 1 枚の R32_UINT にパックする。上位 20 bit が岩屑の高さ、
// 下位 12 bit がその岩片ごとの乱数。`InterlockedMax` 1 回で
// 「一番高い岩片が勝ち、その乱数も一緒に残る」が成り立つ。
struct CrumblingResources {
    rhi::GpuTexture packed;  // R32_UINT （高さ 20bit | 乱数 12bit）
    uint32_t resolution = 0;

    bool IsValid() const { return packed.IsValid(); }
};

// 散布（Scatter）の作業リソース。**合成解像度で回す**（形は m 単位の小さなものなので、
// 粗いグリッドでは形にならない。崩落と同じ理由）。
//
// 形と個体ごとの乱数は 1 枚の R32_UINT にパックする（上位 16 bit / 下位 16 bit）。
// 高さは別に積む。**Height は読みと書きで状態を分ける**ので、
// 散布のパスでは差分だけを書き、足し戻しは別のパスで行う。
struct ScatterResources {
    rhi::GpuTexture packed;  // R32_UINT （形 16bit | 乱数 16bit）
    rhi::GpuTexture delta;   // R32_FLOAT 高さの差分（正規化ハイト）
    uint32_t resolution = 0;

    bool IsValid() const { return packed.IsValid() && delta.IsValid(); }
};

// Model Scatter へ渡す配置の点 1 組（散布 / 崩落のレイヤー 1 枚ぶん）。
// 候補（格子の全マス / 全試行）を作り、間引いた結果を points に詰める。
// 実際に残った数は GPU で数え、フェンスを待って読み戻す。
struct PlacementPointSet {
    rhi::GpuTexture candidates;  // RGBA32_FLOAT 位置と直径 / 法線と向き（2 行で 1 点）
    rhi::GpuTexture points;      // 間引いた後（同じ並び）
    rhi::GpuTexture grid;        // R32_UINT 重なり判定の格子と、残った数
    // RGBA16_FLOAT 点ごとの属性（候補と同じ並びで 1 行 1 点。間引いても番号は変わらない）。
    // x = 色むら（散布の Variation。0.5 が中立）、yzw は予約。作らない元（崩落）は無効のまま。
    rhi::GpuTexture attributes;
    rhi::GpuBuffer countReadback;
    ID3D12Fence* countFence = nullptr;
    uint64_t countFenceValue = 0;
    uint32_t count = 0;          // 候補の数（描画はこの数ぶん回して、間引いた点を飛ばす）
    uint32_t activeCount = 0;    // 間引いた後に残った数（読み戻しが済んでから有効）
    bool countReady = false;
    bool touched = false;        // 今回の評価で作り直したか
};

// 合成の Height を小さなグリッドで CPU へ写したもの。
//
// ビューポートでパスを地形に沿って編集するのに使う（クリック位置の投影、点の表示）。
// 評価のたびに、評価と同じキューで縮小 → 読み戻しバッファへコピーし、
// フェンスが立ったら写す。**評価が終わるまでは前回の中身のまま。**
struct CpuHeightfield {
    uint32_t resolution = 0;
    std::vector<float> values;  // 行優先、resolution^2。0〜1 の正規化ハイト

    bool IsValid() const {
        return resolution > 0 && values.size() == static_cast<size_t>(resolution) * resolution;
    }
    // 正規化 UV（0〜1）で双線形に引く。範囲外はクランプ。無効なら 0.5。
    float Sample(float u, float v) const;
};

// Wind Field の地表直上の風を小さな格子で CPU へ写したもの。ビューポートの矢印表示に使う。
// 最後に走った Wind の op の結果（評価が終わるまでは前回の中身のまま）。
struct CpuWindField {
    uint32_t resolution = 0;
    std::vector<DirectX::XMFLOAT4> values;  // 行優先。xyz: 速度（m/s）、w: 取得高さ（ハイト 0 基準の m）
    float windSpeed = 0.0f;                 // 焼いたときの一様風の速さ（矢印の長さの基準）

    bool IsValid() const {
        return resolution > 0 && values.size() == static_cast<size_t>(resolution) * resolution;
    }
};

// 評価する出力領域。全体を 1 回で評価するときは矩形に全体を渡す。
struct TileRect {
    uint32_t x = 0;
    uint32_t y = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

// レイヤースタックを GPU で評価する。
//
// 評価は「出力タイル矩形と解像度」を引数に取る形で固定する。
// 編集中はプレビュー解像度で全体を 1 パス、エクスポート時はフル解像度を
// タイル分割して順に評価する、という二段構えを最初から通すため。
//
// **プレビューの評価は非同期。** `asynchronous` で作ると出力を 2 組持ち、
// 評価は専用のコンピュートキュー（`rhi::ComputeQueue`）へ流す。描画は前回の結果
// （表側）を読み続け、終わった時点で裏側と入れ替える（`Update`）。
// 河川のように数千回ディスパッチする加工でも UI が止まらない。
// 書き出し用は同期（`Evaluate` を直接呼び、1 組だけ持つ）。
class MaterialEvaluator {
public:
    // asynchronous: 出力を 2 組持ち、評価をコンピュートキューへ流す（プレビュー用）。
    bool Create(rhi::Device& device, uint32_t resolution, bool asynchronous = false);
    void Destroy(rhi::Device& device);

    bool Resize(rhi::Device& device, uint32_t resolution);

    // 指定したタイル群を評価する。呼び出し前後の状態遷移もここで行う。
    //
    // ループはレイヤー優先。1 レイヤーぶんを全タイルで終えてから次へ進む。
    // 中間結果由来のマスクは近傍を参照するため、タイル優先で回すと
    // まだ評価されていない隣のタイルを読んでしまい、境界に継ぎ目が出る。
    // 記録できたら true。CPU 後処理の途中は HasPendingPostprocess() が true になる。
    // その場合は記録したリストを投入し、完了後に同じスタックで再評価すること。
    // false は記録失敗。投入せず再試行すること。別のスタックを同じ改版番号で
    // 渡す呼び出し側は、事前に Invalidate() して後処理キャッシュを破棄する。
    bool Evaluate(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                  ID3D12GraphicsCommandList* commandList, const MaterialStack& stack,
                  const TextureLibrary& textures, const MaterialLibrary& materials,
                  const PaintMaskStore& paintMasks, const std::vector<TileRect>& tiles);

    // 毎フレーム呼ぶ。スタックに変更があれば評価を投入し、終わった評価があれば
    // 結果を表側へ入れ替える。全体はタイルに分割して評価する。エクスポート時と
    // 同じ経路を常に通しておくことで、タイル評価が壊れたままになるのを防ぐ。
    //
    // 非同期で作ってあれば評価はコンピュートキューへ流し、commandList には
    // 引き渡しの状態遷移だけを記録する。まだ結果が 1 つも無いとき（起動直後や
    // 解像度変更の直後）だけは、その場で同期評価して最初のフレームから絵を出す。
    void Update(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                ID3D12GraphicsCommandList* commandList, const MaterialStack& stack,
                const TextureLibrary& textures, const MaterialLibrary& materials,
                const PaintMaskStore& paintMasks);

    // 非同期の評価が走っている最中か（UI の「評価中」表示と、開発用の撮影の待ちに使う）。
    bool IsEvaluating() const;
    // このフレームで Update を呼ぶと、評価（または後処理の続き）を記録するか。
    // 評価器を何本も持つ呼び出し側が、同じフレームに重い評価を重ねないよう順番を決めるのに使う。
    bool WillRecordEvaluation(const MaterialStack& stack) const;
    bool HasPendingPostprocess() const { return m_postprocessPending; }
    // 合成の Height の CPU 側の写し（プレビュー用。書き出し用の評価器は持たない）。
    // 評価が 1 度も終わっていなければ IsValid() が偽。
    const CpuHeightfield& Heightfield() const { return m_heightfield; }
    const CpuWindField& WindField() const { return m_windField; }
    // 走っている評価の完了を CPU で待つ。
    void WaitForEvaluation();
    // 評価先の Height をその場で CPU へ読み戻す（同期。**フレームの外で呼ぶこと**）。
    // 経路探索のように、プレビューとは別の評価器で焼いた地形を読むためのもの。
    // 解像度は評価器のもの。
    bool ReadbackHeight(rhi::Device& device, CpuHeightfield& out);
    // マスクの op の結果をその場で CPU へ読み戻す（同期。**フレームの外で呼ぶこと**）。
    // 解像度は op のもの（川筋は自前の解像度を持つ）。値は 0〜1。
    bool ReadbackMaskOp(rhi::Device& device, size_t opIndex, CpuHeightfield& out);

    // 配置の点の組。`MaterialLayer::pointsId` を持つレイヤーが評価のたびに作る。
    // まだ無ければ nullptr。
    // 配置の点と属性（無ければ空）を CPU へ読む。ReadbackHeight と同じく、フレームの外で、評価が走っていないときに呼ぶ。
    // points は位置と直径が count 個、その後に法線と向きが count 個。
    bool ReadbackPlacementPoints(rhi::Device& device, uint32_t pointsId, std::vector<DirectX::XMFLOAT4>& points,
                                 std::vector<DirectX::XMFLOAT4>& attributes);
    const PlacementPointSet* PlacementPoints(uint32_t pointsId) const {
        const auto found = m_placementPoints.find(pointsId);
        return found == m_placementPoints.end() ? nullptr : &found->second;
    }
    void SetTileSize(uint32_t tileSize) { m_tileSize = (tileSize > 0) ? tileSize : 1; }
    uint32_t EvaluatedTileCount() const { return m_evaluatedTileCount; }

    // 描画が読む結果。非同期なら表側（評価済みで入れ替えたもの）、同期なら評価先そのもの。
    const MaterialTextureSet& Textures() const {
        return m_frontTextures.IsValid() ? m_frontTextures : m_textures;
    }
    // 近景マテリアルの表（Textures() と同じ評価の結果）。
    const NearLayerTable& NearLayers() const {
        return m_frontTextures.IsValid() ? m_frontNearLayers : m_nearLayers;
    }
    // 読み戻しのように、状態遷移を伴う操作から触るためのもの。
    // GpuTexture は自分の状態を持つので、遷移させる側は非 const 参照が要る。
    MaterialTextureSet& TexturesMutable() {
        return m_frontTextures.IsValid() ? m_frontTextures : m_textures;
    }
    uint32_t Resolution() const { return m_resolution; }
    uint32_t EvaluatedLayerCount() const { return m_evaluatedLayerCount; }

    // --- ノードのマスクサムネイル ------------------------------------------
    // マスクの op ごとの結果を小さく落としたもの。グラフのノードに出す。
    // 添字は op の添字（評価したスタックの MaskOps）。評価は非同期なので、
    // 表側の結果がどの版のスタックかは EvaluatedRevision() で見分ける。
    // ImGui へ渡すハンドル。まだ無ければ ptr が 0。
    D3D12_GPU_DESCRIPTOR_HANDLE MaskOpThumbnailHandle(size_t opIndex) const;
    // そのレイヤーまで合成した結果（アルベド + Height の勾配の陰影）の 64² のサムネイル。
    // 添字は評価したスタックのレイヤーの添字。まだ無ければ ptr が 0。
    D3D12_GPU_DESCRIPTOR_HANDLE LayerThumbnailHandle(size_t layerIndex) const;
    // 表側の結果が、どの版のスタックを評価したものか。
    uint64_t EvaluatedRevision() const { return m_evaluatedRevision; }

    // メッシュの足跡（Mask Mesh の op が読む）。アプリが持つ置き場を指す。評価器より長生きすること。
    // 無ければ Mesh の op は足跡の無いマスク（全面 0。反転なら 1）になる。
    void SetMeshFootprints(const MeshFootprintStore* footprints) { m_meshFootprints = footprints; }

    // 変更を検知していなくても次回に評価し直す。
    void Invalidate() {
        for (auto& [id, set] : m_placementPoints) {
            set.countReady = false;
            set.countFence = nullptr;
            set.count = 0;
        }
        m_evaluatedRevision = 0;
        m_postprocessRevision = 0;
    }

private:
    // ブラーレイヤー 1 枚ぶん。Height を分離型ガウスでならし、
    // ぼかした形から法線を作り直す。**1 パスを全タイル終えてから次のパスへ進む**
    // （近傍を読むため、タイル優先で回すと継ぎ目が出る）。
    // マスクの op を 1 つ焼く。**タイルには分けない**（マスク全体で 1 枚）。
    bool RunMaskOp(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                   ID3D12GraphicsCommandList* commandList, const MaskProgram& ops, size_t index,
                   const MaterialStack& stack, const TextureLibrary& textures);
    // 川筋マスクを作る。反復が要るので専用のパイプライン。
    bool ApplyWindMask(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                       ID3D12GraphicsCommandList* commandList, const MaskOp& op,
                       const MaterialStack& stack, rhi::GpuTexture& target);
    bool EnsureWindResources(rhi::Device& device, uint32_t resolution, uint32_t layers);
    void ReleaseWindResources(rhi::Device& device);
    // 地表風の読み戻し（ハイトの読み戻しと同じ仕組み）。
    bool EnsureWindReadbackResources(rhi::Device& device);
    void RecordWindReadback(rhi::Device& device, ID3D12GraphicsCommandList* commandList,
                            float windSpeed);
    void CollectWindReadback();
    bool ApplyFluvialMask(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                          ID3D12GraphicsCommandList* commandList, const MaskOp& op,
                          const MaterialStack& stack, rhi::GpuTexture& target);
    // マスクをぼかす。近傍を読むので、1 ディスパッチでは書けない
    // （分離型ガウスの水平 / 垂直パスに分け、作業用テクスチャを挟む）。
    bool ApplyMaskBlur(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                       ID3D12GraphicsCommandList* commandList, const MaskOp& op,
                       const MaterialStack& stack, uint32_t resolution,
                       rhi::GpuTexture& target);
    // op ごとの結果テクスチャを用意する。数や解像度が変わった枚だけ作り直す。
    bool EnsureMaskOpTextures(rhi::Device& device, const MaskProgram& ops);
    // パスの足跡を焼く。線分は定数バッファに入るぶんずつ流す。
    // パスの線分列を op のバッファへ写す（足りなければ作り直す）。SRV の添字を返す。
    // 失敗なら kInvalidTextureIndex。
    uint32_t UploadPathSegments(rhi::Device& device, size_t index,
                                const std::vector<PathSegment>& segments);
    // 線分列を指定のバッファへ写す（op とレイヤーで共用の実体）。
    uint32_t UploadPathSegmentsTo(rhi::Device& device, rhi::GpuBuffer& buffer,
                                  const std::vector<PathSegment>& segments);
    bool ApplyPathMask(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                       ID3D12GraphicsCommandList* commandList, const MaskOp& op, size_t index,
                       const MaterialStack& stack, rhi::GpuTexture& target);
    // 任意のバイト列を op のバッファへ写す（足りなければ作り直す）。SRV（RAW）の添字を返す。
    // 失敗なら kInvalidTextureIndex。メッシュの足跡の三角形列が使う。
    uint32_t UploadBytesTo(rhi::Device& device, rhi::GpuBuffer& buffer, const void* data,
                           uint64_t bytes, uint64_t minimumCapacity, const wchar_t* name);
    // メッシュの足跡を焼く。三角形列は m_meshFootprints から op.meshSource で引く。
    bool ApplyMeshMask(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                       ID3D12GraphicsCommandList* commandList, const MaskOp& op, size_t index,
                       const MaterialStack& stack, rhi::GpuTexture& target);
    // 川筋の作業リソース（1 組を使い回す）。
    bool EnsureFluvialResources(rhi::Device& device, uint32_t workResolution);
    // --- CPU 側のハイト -----------------------------------------------------
    // 評価の末尾で Height を縮小して読み戻しバッファへ写す（同じコマンドリストに記録）。
    void RecordHeightfieldReadback(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                                   ID3D12GraphicsCommandList* commandList);
    // 読み戻しが終わっていれば CPU へ写す。
    void CollectHeightfieldReadback();
    bool EnsureHeightfieldResources(rhi::Device& device);
    void ReleaseHeightfieldResources(rhi::Device& device);
    void ReleaseFluvialResources(rhi::Device& device);
    // 標高マスクの「全範囲」で使う、地形の最低 / 最高をためる 1 枚。
    // 2 テクセルだけ使う（(0,0) が最低、(1,0) が最高）。使うときだけ作る。
    bool EnsureMaskHeightRange(rhi::Device& device);

    // 堆積レイヤー 1 枚ぶん。土砂を重力で再分配し、差分を Height へ足し戻して
    // 法線を作り直す。**タイルには分けない**（グリッド全体を何度も舐めるため）。
    // emissionIndex は供給元のマスク（Emission 入力）の SRV。無ければ全面へ一様に供給する。
    bool ApplySediment(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                       ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer,
                       const MaterialStack& stack, uint32_t emissionIndex);
    bool EnsureSedimentResources(rhi::Device& device, uint32_t resolution);
    void ReleaseSedimentResources(rhi::Device& device);
    // 直前の堆積レイヤーが積もらせた厚みを、マスクとして焼く。
    // **堆積レイヤーの直後にしか使えない**（作業用テクスチャを使い回すため）。
    bool ApplySedimentMask(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                           ID3D12GraphicsCommandList* commandList, const MaskOp& op,
                           const MaterialStack& stack, rhi::GpuTexture& target);
    // ぼかし / 堆積のあと、Height から法線を作り直す（形と陰影を合わせる）。
    void RebuildNormalsFromHeight(rhi::Device& device, ID3D12PipelineState* pipeline,
                                  ID3D12GraphicsCommandList* commandList,
                                  const MaterialStack& stack);

    // 崩落レイヤー 1 枚ぶん。発生源のマスクから岩片を生み、斜面を下らせて積む。
    // emissionIndex は発生源マスクの SRV（無ければ kInvalidTextureIndex 相当）。
    bool ApplyCrumbling(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                        ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer,
                        const MaterialStack& stack, uint32_t emissionIndex);
    bool EnsureCrumblingResources(rhi::Device& device, uint32_t resolution);
    void ReleaseCrumblingResources(rhi::Device& device);
    // 直前の崩落レイヤーが積んだ岩屑を、マスクとして焼く。
    // **崩落レイヤーの直後にしか使えない**（作業用テクスチャを使い回すため）。
    bool ApplyCrumblingMask(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                            ID3D12GraphicsCommandList* commandList, const MaskOp& op,
                            rhi::GpuTexture& target);

    // 積雪レイヤー 1 枚ぶん。雪を降らせて滑らせ、積雪厚を Height へ足し戻して
    // 法線を作り直す。**タイルには分けない**（堆積と同じ理由）。
    // maskIndex は降らせる場所のマスク（Mask 入力）の SRV。無ければ全面へ一様に降らせる。
    bool ApplySnow(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                   ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer,
                   const MaterialStack& stack, uint32_t maskIndex);
    bool EnsureSnowResources(rhi::Device& device, uint32_t resolution);
    void ReleaseSnowResources(rhi::Device& device);
    // 直前の積雪レイヤーが積もらせた厚みを、被覆のマスクとして焼く。
    // **積雪レイヤーの直後にしか使えない**（作業用テクスチャを使い回すため）。
    bool ApplySnowMask(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                       ID3D12GraphicsCommandList* commandList, const MaskOp& op,
                       const MaterialStack& stack, rhi::GpuTexture& target);

    // 河川レイヤー 1 枚ぶん。川筋から河床を掘り、水面を張って Height へ書き戻し、
    // 法線を作り直す。seedIndex は Seed マスクの SRV（無ければ kInvalidTextureIndex）。
    // **タイルには分けない**（川筋と同じ理由）。
    bool ApplyRiver(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                    ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer,
                    const MaterialStack& stack, uint32_t seedIndex);
    bool EnsureRiverResources(rhi::Device& device, uint32_t resolution,
                              uint32_t fineResolution);
    void ReleaseRiverResources(rhi::Device& device);
    // 直前の河川レイヤーが残した水面 / 河原 / 水深を、マスクとして焼く。
    // **河川レイヤーの直後にしか使えない**（作業用テクスチャを使い回すため）。
    bool ApplyRiverMask(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                        ID3D12GraphicsCommandList* commandList, const MaskOp& op,
                        const MaterialStack& stack, rhi::GpuTexture& target);

    // 水滴侵食レイヤー 1 枚ぶん。解析グリッドで水滴を流し、差分を Height へ足し戻して
    // 法線を作り直す。**タイルには分けない**（堆積と同じ理由）。
    // `maskIndex` は Mask 入力（効かせる範囲）の SRV。無ければ kInvalidTextureIndex。
    bool ApplyDroplet(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                      ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer,
                      const MaterialStack& stack, uint32_t maskIndex);
    bool EnsureDropletResources(rhi::Device& device, uint32_t resolution);
    void ReleaseDropletResources(rhi::Device& device);
    // 直前の水滴侵食レイヤーが残した流量 / 堆積を、マスクとして焼く。
    // **水滴侵食レイヤーの直後にしか使えない**（作業用テクスチャを使い回すため）。
    bool ApplyDropletMask(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                          ID3D12GraphicsCommandList* commandList, const MaskOp& op,
                          rhi::GpuTexture& target);

    // 散布レイヤー 1 枚ぶん。近くの散布点から形を決めて Height へ足し戻し、
    // 法線を作り直す。placementIndex は配置マスクの SRV（無ければ kInvalidTextureIndex）。
    // variationIndex は点へ書く色むらのマスクの SRV（無ければ kInvalidTextureIndex で中立）。
    bool ApplyScatter(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                      ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer,
                      const MaterialStack& stack, uint32_t placementIndex,
                      uint32_t variationIndex, uint32_t sizeIndex);
    bool EnsureScatterResources(rhi::Device& device, uint32_t resolution);
    void ReleaseScatterResources(rhi::Device& device);
    // 直前の散布レイヤーが置いた形 / 乱数を、マスクとして焼く。
    // **散布レイヤーの直後にしか使えない**（作業用テクスチャを使い回すため）。
    bool ApplyScatterMask(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                          ID3D12GraphicsCommandList* commandList, const MaskOp& op,
                          rhi::GpuTexture& target);

    // ハイトをぼかす。maskIndex は**どこをぼかすか**のマスクの SRV
    // （無ければ kInvalidTextureIndex。0 の所は元の高さがそのまま残る）。
    bool ApplyHeightBlur(rhi::Device& device, ID3D12GraphicsCommandList* commandList,
                         ID3D12PipelineState* blurPipeline,
                         ID3D12PipelineState* normalPipeline, const MaterialLayer& layer,
                         const MaterialStack& stack, const std::vector<TileRect>& tiles,
                         uint32_t maskIndex);

    FluvialResources m_fluvial;
    WindResources m_wind;
    CpuWindField m_windField;
    rhi::GpuTexture m_windSurfaceTexture;  // RGBA32_FLOAT 地表風（小さな格子）
    rhi::GpuBuffer m_windReadback;         // READBACK ヒープ
    uint64_t m_windReadbackBytes = 0;
    uint32_t m_windRowPitch = 0;
    ID3D12Fence* m_windFence = nullptr;
    uint64_t m_windFenceValue = 0;
    bool m_windPending = false;
    float m_windPendingSpeed = 0.0f;
    // 標高マスクの「全範囲」用（R32_UINT）。InterlockedMin / Max でためる。
    rhi::GpuTexture m_maskHeightRange;
    // Height Levels の「自動」の範囲用（R32_UINT 2×1）。標高マスクの集計とは別に持つ
    // （マスクの評価と順番が入れ替わっても値を取り違えないように）。
    rhi::GpuTexture m_heightLevelsRange;
    SedimentResources m_sediment;
    CrumblingResources m_crumbling;
    // 候補の置き場を用意する（数が変わったら作り直す）。
    bool EnsurePointCandidates(rhi::Device& device, PlacementPointSet& set, uint32_t count,
                               const wchar_t* name);
    bool FilterCrumblingPoints(rhi::Device& device, rhi::PipelineCache& cache,
        ID3D12GraphicsCommandList* list, PlacementPointSet& set, float maxDiameter, bool avoidOverlap);
    void CollectPlacementPointCount();
    std::unordered_map<uint32_t, PlacementPointSet> m_placementPoints;
    SnowResources m_snow;
    struct SnowCoverResources {
        rhi::GpuTexture state[2], output, weather, particles, sums;
        uint32_t allocation = 0;
    } m_snowCover;
    bool ApplySnowCover(rhi::Device& device, rhi::PipelineCache& cache,
        ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer,
        const MaterialStack& stack, uint32_t maskIndex);
    bool ApplySnowCoverMask(rhi::Device& device, rhi::PipelineCache& cache,
        ID3D12GraphicsCommandList* commandList, const MaskOp& op, rhi::GpuTexture& target, bool enabled);
    struct MeanderingRiversResources {
        rhi::GpuTexture points[2], original, nearest[2], basin, output;
        uint32_t allocation = 0;
    } m_meanderingRivers;
    bool ApplyMeanderingRivers(rhi::Device& device, rhi::PipelineCache& cache,
        ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer, const MaterialStack& stack);
    bool ApplyMeanderingRiversMask(rhi::Device& device, rhi::PipelineCache& cache,
        ID3D12GraphicsCommandList* commandList, rhi::GpuTexture& target, bool enabled);
    struct LakeResources {
        rhi::GpuTexture state[2], output;
        uint32_t allocation = 0;
    } m_lake;
    bool ApplyLake(rhi::Device& device, rhi::PipelineCache& cache,
        ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer,
        const MaterialStack& stack, uint32_t maskIndex);
    // Liquid が書いた水の場から、水面の範囲 / 水深 / 水際の帯をマスクとして焼く。
    bool ApplyLiquidMask(rhi::Device& device, rhi::PipelineCache& cache,
        ID3D12GraphicsCommandList* commandList, const MaskOp& op, rhi::GpuTexture& target, bool enabled);
    bool ApplyLakeMask(rhi::Device& device, rhi::PipelineCache& cache,
        ID3D12GraphicsCommandList* commandList, const MaskOp& op, rhi::GpuTexture& target, bool enabled);
    struct FlowlineResources {
        rhi::GpuTexture particles, strength, additions, deposits;
        uint32_t resolution = 0, particleResolution = 0;
    } m_flowline;
    bool ApplyFlowlineMask(rhi::Device& device, rhi::PipelineCache& cache,
        ID3D12GraphicsCommandList* commandList, const MaskOp& op,
        const MaterialStack& stack, rhi::GpuTexture& target);
    RiverResources m_river;
    DropletResources m_droplet;
    MultiScaleErosionResources m_multiScaleErosion;
    struct FluvialErosionResources {
        rhi::GpuTexture state[2], force, sums, owner, count;
        uint32_t allocation = 0, resolution = 0, current = 0;
        float cellMeters = 1.0f;
    } m_fluvialErosion;
    bool ApplyFluvialErosion(rhi::Device& device, rhi::PipelineCache& pipelineCache,
        ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer,
        const MaterialStack& stack, uint32_t maskIndex);
    bool ApplyFluvialErosionMask(rhi::Device& device, rhi::PipelineCache& pipelineCache,
        ID3D12GraphicsCommandList* commandList, const MaskOp& op, rhi::GpuTexture& target, bool enabled);
    // River / Lake が水の色と水チャンネルを書く（CompositeWaterPaint.hlsl）。lake が真なら Lake。
    // coverage は被覆（River）か湖の出力（Lake）の UAV、depth は水深の UAV（River だけ）。
    bool ApplyWaterPaint(rhi::Device& device, rhi::PipelineCache& pipelineCache,
        ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer, const MaterialStack& stack,
        bool lake, uint32_t coverageUav, uint32_t depthUav, float depthScaleMeters);
    // 水の場の水深から、水際からの距離を焼く（CompositeWater.hlsl）。
    bool ApplyWaterDistance(rhi::Device& device, rhi::PipelineCache& pipelineCache,
        ID3D12GraphicsCommandList* commandList, const MaterialStack& stack);
    // 道路の均し（CompositeRoadGrading.hlsl）。道路メッシュは m_meshFootprints から layer.meshSource で引く。
    bool ApplyRoadGrading(rhi::Device& device, rhi::PipelineCache& pipelineCache,
        ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer, const MaterialStack& stack);
    // 直前の Road Grading が残した 路面の下 / 切土 / 盛土 をマスクとして焼く。
    bool ApplyRoadGradingMask(rhi::Device& device, rhi::PipelineCache& pipelineCache,
        ID3D12GraphicsCommandList* commandList, const MaskOp& op, rhi::GpuTexture& target, bool enabled);
    bool ApplyFlattenBorders(rhi::Device& device, rhi::PipelineCache& pipelineCache,
        ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer,
        const MaterialStack& stack, uint32_t maskIndex);
    bool ApplyHeightLevels(rhi::Device& device, rhi::PipelineCache& pipelineCache,
        ID3D12GraphicsCommandList* commandList, const MaterialLayer& layer,
        const MaterialStack& stack, uint32_t maskIndex);

    std::vector<MultiScaleBreachCache> m_breachCaches;
    uint64_t m_postprocessRevision = 0;
    bool m_postprocessPending = false;
    bool ApplyMultiScaleErosion(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                               ID3D12GraphicsCommandList* commandList,
                               const MaterialLayer& layer, const MaterialStack& stack,
                               uint32_t maskIndex);
    ScatterResources m_scatter;
    // 散布の点の数が GPU の予算を超えて縮めたときの警告を 1 回に抑える。
    bool m_scatterBudgetWarned = false;
    // マスクの op の結果。添字は MaskProgram と同じ。
    std::vector<rhi::GpuTexture> m_maskOpTextures;
    // パスの線分列（Path / Area の op だけ持つ。他は空）。アップロードヒープのバッファに
    // 置き、ByteAddressBuffer として読む。焼き直すときに書き換える。
    std::vector<rhi::GpuBuffer> m_maskOpBuffers;
    // Surface のパス UV の線分列（レイヤーごと。UV Path を繋いだものだけ持つ）。
    // 中身のハッシュが変わったときだけ書き直す。
    std::vector<rhi::GpuBuffer> m_layerPathBuffers;
    std::vector<uint64_t> m_layerPathHashes;
    std::vector<uint32_t> m_maskOpResolutions;
    // 前回焼いたときの入力ハッシュ。**変わっていない op は焼き直さない。**
    // 川筋のように重い op を、無関係な編集のたびに走らせないための仕組み。
    std::vector<uint64_t> m_maskOpHashes;

    void ReleaseTextures(rhi::Device& device);
    // レイヤー枚数ぶんのマスクサムネイルを用意する。増減した枚数だけ作る / 捨てる。
    // op の数ぶんのノード用サムネイル（評価先＝裏側）を用意する。
    void EnsureMaskOpThumbnails(rhi::Device& device, size_t opCount);
    // 焼き終えた op を全部サムネイルへ落とす。評価の最後に呼ぶ。
    void BakeMaskOpThumbnails(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                              ID3D12GraphicsCommandList* commandList, size_t opCount);
    // ノード用のサムネイル 1 枚。マスクは 1 チャンネルなので、ImGui へは
    // R を RGB へ配った SRV（grayView）を渡す。既定の SRV では赤一色になる。
    struct MaskOpThumbnail {
        rhi::GpuTexture texture;
        rhi::DescriptorHandle grayView;
    };
    void ReleaseMaskOpThumbnails(rhi::Device& device, std::vector<MaskOpThumbnail>& thumbnails);
    // レイヤーの数ぶんの結果サムネイル（評価先＝裏側）を用意する。
    void EnsureLayerThumbnails(rhi::Device& device, size_t layerCount);
    // そのレイヤーまで合成した BaseColor と Height から結果サムネイルを焼く。
    // 合成ループの中で、レイヤーを走らせた直後に呼ぶ。
    void BakeLayerThumbnail(rhi::Device& device, ID3D12PipelineState* pipeline,
                            ID3D12GraphicsCommandList* commandList, const MaterialStack& stack,
                            size_t layerIndex);
    const std::vector<rhi::GpuTexture>& DisplayedLayerThumbnails() const {
        return m_frontTextures.IsValid() ? m_frontLayerThumbnails : m_layerThumbnails;
    }
    const std::vector<MaskOpThumbnail>& DisplayedMaskOpThumbnails() const {
        return m_frontTextures.IsValid() ? m_frontMaskOpThumbnails : m_maskOpThumbnails;
    }

    // 定数バッファの置き場。コンピュートキューへ記録している間はそのキューの
    // 置き場から、それ以外（同期評価 / 書き出し）はフレームのアップロードリングから取る。
    // **評価器の中で device.Upload() を直接呼ばない**（キューの仕事はフレームより長生きする）。
    rhi::UploadAllocation AllocateConstants(rhi::Device& device, uint64_t size);
    // 定数を置き場（AllocateConstants）へ写し、その GPU アドレスを返す。確保できなければ 0。
    D3D12_GPU_VIRTUAL_ADDRESS UploadConstants(rhi::Device& device, const void* data,
                                              uint64_t size);
    // 単発のマスク焼きの共通部分。作業用テクスチャは UAV のまま読み、target の全面へ
    // 1 ディスパッチで書いて、下流が SRV で読める状態にして返す。
    bool RunMaskDispatch(rhi::Device& device, ID3D12GraphicsCommandList* commandList,
                         ID3D12PipelineState* pass, rhi::GpuTexture& target,
                         const void* constants, uint64_t constantsSize, const char* marker);
    // いま記録している仕事が終わると立つフェンスと値（読み戻しの完了待ちに使う）。
    // 非同期ならコンピュートキューの次の値、同期ならこのフレームの値。
    void RecordingFence(rhi::Device& device, ID3D12Fence*& outFence, uint64_t& outValue) const;
    // 多段侵食の読み戻しがまだ GPU で終わっていないか。終わるまでは評価を記録し直しても
    // 同じ所で止まるだけなので、Update は待つ。
    bool WaitingForPostprocess(const MaterialStack& stack) const;
    // 全体をタイルに分ける。
    std::vector<TileRect> MakeTiles() const;
    // 描画（頂点 / ドメイン / ピクセル）から読める状態へ。**グラフィックスキューでだけ**
    // 記録できる（PIXEL_SHADER_RESOURCE はコンピュートキューでは使えない）。
    void TransitionForDisplay(ID3D12GraphicsCommandList* commandList, MaterialTextureSet& set);
    // ノード用のサムネイルも ImGui（ピクセルシェーダ）が読むので同じ扱い。
    void TransitionThumbnailsForDisplay(ID3D12GraphicsCommandList* commandList,
                                        std::vector<MaskOpThumbnail>& thumbnails);
    void TransitionThumbnailsForDisplay(ID3D12GraphicsCommandList* commandList,
                                        std::vector<rhi::GpuTexture>& thumbnails);

    // 評価先。非同期のときは裏側で、終わったら m_frontTextures と入れ替わる。
    MaterialTextureSet m_textures;
    // 描画が読む表側。同期（書き出し用）のときは持たない。
    MaterialTextureSet m_frontTextures;
    // 近景マテリアルの表。評価のたびに作り、テクスチャと一緒に表側と入れ替える。
    NearLayerTable m_nearLayers{};
    NearLayerTable m_frontNearLayers{};
    // 近傍を読むパスの作業用。マスク生成（合成パスがここを読む）と、
    // ブラーの水平パスが使う。Height と同じ形式。評価先と一緒に使うので 1 枚でよい。
    rhi::GpuTexture m_scratch;
    // 水際からの距離のジャンプフラッディング用（R32G32_FLOAT、合成解像度以下）。Liquid があるときだけ作る。
    rhi::GpuTexture m_waterWork[2];
    // 道路の均しの作業用（合成解像度。Road Grading があるときだけ作る）。
    // 路面の高さ（R32F）、ジャンプフラッディングの種（R32_UINT × 2）、マスク（RGBA8。路面の下 / 切土 / 盛土）。
    struct RoadGradingResources {
        rhi::GpuTexture roadHeight;
        rhi::GpuTexture seeds[2];
        rhi::GpuTexture masks;
        rhi::GpuBuffer triangles;
        uint32_t allocation = 0;
    };
    RoadGradingResources m_roadGrading;
    // ノード用のマスクサムネイル。評価先（裏側）と描画が読む表側を、
    // 合成結果と一緒に入れ替える（評価中に ImGui が読む側へ書かないため）。
    std::vector<MaskOpThumbnail> m_maskOpThumbnails;
    std::vector<MaskOpThumbnail> m_frontMaskOpThumbnails;
    // レイヤーごとの結果サムネイル（RGBA8）。扱いはマスクの op のサムネイルと同じ。
    std::vector<rhi::GpuTexture> m_layerThumbnails;
    std::vector<rhi::GpuTexture> m_frontLayerThumbnails;
    uint32_t m_resolution = 0;
    uint64_t m_evaluatedRevision = 0;
    uint32_t m_evaluatedLayerCount = 0;
    uint32_t m_evaluatedTileCount = 0;
    uint32_t m_tileSize = 512;

    // --- 非同期評価 ---------------------------------------------------------
    rhi::ComputeQueue m_compute;
    bool m_asynchronous = false;
    // いまコンピュートキューへ記録している最中か（AllocateConstants の振り分け）。
    bool m_recordingAsync = false;
    // 投入済みで、まだ結果を回収していない評価があるか。
    bool m_asyncInFlight = false;
    // 投入した評価が対応するスタックの版。回収時に m_evaluatedRevision へ写す。
    uint64_t m_asyncRevision = 0;
    // 表側に描ける結果があるか。無いうちは同期で評価する。
    bool m_hasResult = false;

    // メッシュの足跡の置き場（アプリが持つ）。SetMeshFootprints で指す。
    const MeshFootprintStore* m_meshFootprints = nullptr;

    // --- CPU 側のハイト -----------------------------------------------------
    CpuHeightfield m_heightfield;
    rhi::GpuTexture m_heightfieldTexture;   // R32_FLOAT 縮小先
    rhi::GpuBuffer m_heightfieldReadback;   // READBACK ヒープ
    uint64_t m_heightfieldReadbackBytes = 0;
    uint32_t m_heightfieldRowPitch = 0;
    // 読み戻しを記録したコマンドリストの完了を待つフェンス。null なら待つものなし。
    // 評価器のキューか Device のフレームのフェンスで、どちらも評価器より長生きする。
    ID3D12Fence* m_heightfieldFence = nullptr;
    uint64_t m_heightfieldFenceValue = 0;
    bool m_heightfieldPending = false;
};

// スタックのうち **Height に効く状態**のハッシュ（レイヤーの高さ関連と、マスクの op）。
// 「同じ地形か」を評価せずに見分けるためのもの（経路探索の地形の使い回しに使う）。
uint64_t HashStackHeightState(const MaterialStack& stack);

}  // namespace tg::compositor
