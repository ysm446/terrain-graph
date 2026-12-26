#pragma once
#include "renderer/SceneLamps.h"
#include "renderer/ShadowCascades.h"

#include <array>

#include "compositor/MaterialEvaluator.h"
#include "compositor/PaintMask.h"
#include "compositor/TextureLibrary.h"
#include "renderer/Camera.h"
#include "renderer/Environment.h"
#include "renderer/Atmosphere.h"
#include "renderer/Ephemeris.h"
#include "renderer/SkyLibrary.h"
#include "renderer/Mesh.h"
#include "renderer/SnowPlume.h"
#include "rhi/Device.h"
#include "rhi/PipelineCache.h"

#include <DirectXMath.h>
#include <chrono>
#include <functional>

namespace tg::renderer {

// ビューポートに何を出すか。シェーダの TG_VIEW_* と一致させること。
//
// チャンネルを覗く表示（ベースカラー〜ハイト）は「中身をそのまま見る」ためのもので、
// 露出もトーンマップも掛けない。**形を見る表示（ワイヤーフレーム / クレイ）は
// これに含まれない**（クレイは陰影を付けるので、シェーディングと同じ扱い）。
enum class DebugView : uint32_t {
    Shaded = 0,
    BaseColor = 1,
    // 陰影に使う向き（法線マップを当てたあと）を、カメラ空間とワールド空間で見る。
    // カメラ空間は「画面に対してどちらを向いているか」が読める（正面が水色）。
    NormalView = 2,
    NormalWorld = 3,
    Roughness = 4,
    Metallic = 5,
    AmbientOcclusion = 6,
    Height = 7,
    // **地形の大きな高さを引いた「その場の起伏」だけ**の表示。
    // 素材のハイトマップをそのまま貼ったように見える（Height だと
    // 標高差 600m の傾きに埋もれて、素材の凹凸が見えないため）。
    HeightLocal = 8,
    // 形だけを見る表示。ラスタライザをワイヤーフレームにする。
    Wireframe = 9,
    // **テクスチャを貼らない単色の陰影**（粘土模型のような見え方）。メッシュの確認用。
    // 形（ディスプレイスメント）はそのままで、色 / 法線 / サーフェスだけを
    // 合成結果から切り離し、単色マテリアルと**面の向き**（画面微分で起こした法線）
    // で陰影を付ける。法線マップに隠れない、実際のポリゴンの形が見える。
    Clay = 10,
    // **配置モデルの LOD を色分けする表示**（UE5 の LOD Coloration と同じ配色）。
    // 陰影は残し、ベースカラーだけを段の色にする。地形はクレイと同じ単色で塗り、株を目立たせる。
    Lod = 11,
};

enum class TonemapMode : uint32_t {
    None = 0,
    Reinhard = 1,
    Aces = 2,
};

// 物理カメラの露出設定。
//   EV100    = log2(N^2 / t) - log2(ISO / 100)
//   exposure = 1 / (1.2 * 2^EV100)
struct ExposureSettings {
    // 自動露出。シーンカラーの輝度ヒストグラムから測った EV100 に補正を足して使う。
    // 自動のときは useManualEv と物理カメラの値を露出には使わない（F 値は被写界深度に残る）。
    bool automatic = false;
    float compensation = 0.0f;           // 露出補正（EV）。
    float minEv100 = -4.0f, maxEv100 = 18.0f;
    float adaptationSpeed = 2.0f;        // 1 秒あたりの追従率。大きいほど速く追従する。
    float autoEv100 = 15.0f;             // 実行時のみ。平滑化した測光値。
    bool autoValid = false;              // 実行時のみ。測光値を一度でも受け取ったか。

    bool useManualEv = false;
    float manualEv100 = 15.0f;
    float aperture = 16.0f;              // N（F 値）
    float shutterSpeed = 1.0f / 250.0f;  // t（秒）
    float iso = 100.0f;

    float Ev100() const;
    float Exposure() const;
};

struct LightSettings {
    float azimuth = 0.9f;               // 方位角（ラジアン）
    float elevation = 0.9f;             // 仰角（ラジアン）
    float illuminance = 100000.0f;      // lux。晴天の直射日光がおよそ 100000
    DirectX::XMFLOAT3 color = {1.0f, 0.98f, 0.95f};

    // サーフェスから光源へ向かう正規化ベクトル。
    DirectX::XMFLOAT3 Direction() const;
};

// 1 フレームぶんの描画の量。ビューポートの右上に出す。
//
// **投入した量（IA が読む量）を数える。** テセレーションを入れると実際に
// 出る三角形はこれより多いが、CPU 側では分からないのでパッチ数と上限を添える。
struct RenderStats {
    uint32_t drawCalls = 0;
    // 投入した頂点とインデックス。インデックス付き描画では
    // 「頂点 = インデックス数」（IA がその回数だけ頂点を読む）。
    uint64_t vertices = 0;
    uint64_t triangles = 0;
    // テセレーションのパッチ数。使っていなければ 0。
    uint64_t patches = 0;
    bool tessellation = false;
    float tessellationFactor = 1.0f;
    // 配置モデル。GPU のカリングと LOD の選択の結果を読み戻した実数で、1〜2 フレーム遅れる。
    // 株の数は本描画だけを段（LOD 番号）ごとに数える。切り替え中の株は両方の段に入る。
    bool instances = false;
    std::array<uint64_t, 4> instancesPerLod{};  // renderer::kMaxInstanceLods と同じ段数
};

// 絞りの形。ボケの形になる。
enum class ApertureShape : uint32_t {
    Circle = 0,
    Triangle = 1,
    Hexagon = 2,
    Octagon = 3,
};

// 被写界深度。**ビューポートの見え方だけの設定**で、合成結果には一切効かない。
//
// レンズの値は増やさない。焦点距離はカメラの画角から、F 値は露出の絞りから取る。
// 被写界深度のためだけに同じ意味の値をもう一組持つと、どちらが効いているのか
// 分からなくなる（露出とレンズが食い違った絵になる）。
struct DofSettings {
    bool enabled = false;
    // **注視点までの距離をピント面にする。** 軌道カメラなので、見ているものが
    // 常に注視点にある。手で合わせ直す手間をなくすため既定でオン。
    bool focusOnTarget = true;
    // 手動のピント距離（メートル。ワールドの 1 単位を 1m とみなす）。
    float focusDistance = 3.2f;
    // 画面上のボケ半径の上限。現実の式のままだと極端なボケと負荷になるので、
    // 表示のための頭打ちとして持つ。
    float maxBlurPixels = 24.0f;
    // **ミニチュアの縮尺（1 : この値）。** 1 で実物大。
    //
    // 錯乱円は距離に反比例するので、実寸のまま 2km の地形を撮ると
    // ほぼ全部が無限遠の扱いになり、絞りを開けても 1 画素もボケない
    // （既定の 29mm・F16 でピント 2000m のとき、1000m の所で 0.0006 画素）。
    // ここを 1000 にすると「2km の地形を 2m の模型として撮る」計算になり、
    // 素材（2m 角）を撮ったときと同じくらいボケる。
    //
    // **UI の単位は現実のカメラのまま**にしてある（焦点距離 mm / F 値 / m）。
    // 縮めるのはシーンの距離だけで、レンズの側は触らない。
    float miniatureScale = 1.0f;
    // **ボケ量に掛ける誇張の倍率。** 1 で現実どおり。
    //
    // スケールの補正ではない。2m 角の地面を 3.2m から広角で撮れば、
    // **現実のカメラでも全域にピントが合う**（29mm・F1.8 で錯乱円が 1 画素に届かない）。
    // 物理的に正しくても素材の見せ方としては物足りないことがあるので、
    // 物理の関係を保ったまま量だけ持ち上げるための係数として持つ。
    // 倍率を使わずにボケを出したいなら、現実と同じく望遠へ寄せればよい
    // （100mm・F1.8 なら倍率 1 のまま半径 10 画素ほどになる）。
    float blurScale = 1.0f;
    ApertureShape shape = ApertureShape::Circle;
    // 多角形のボケの向き（度）。円のときは効かない。
    float rotationDegrees = 0.0f;
};

struct MaterialSettings {
    // 合成結果を使わないときの単色マテリアル。**18% グレー**にしてある
    // （MaterialLayer::baseColor と同じ基準）。ルックデブで使う
    // グレーボールと同じ明るさで、露出とライトの確認がしやすい。
    DirectX::XMFLOAT3 baseColor = {0.18f, 0.18f, 0.18f};
    float roughness = 0.35f;
    float metallic = 0.0f;
};

// シーンを HDR で描き、露出とトーンマップを通して表示用テクスチャへ書き出す。
// プレビュー設定の既定値。**メンバ初期化子・UI の既定値マーカー・
// プロジェクト読み込みのフォールバックの 3 か所で必ずこれを使う。**
// 数値を直接書くと、片方だけ変えたときに「既定値マーカーが点いたまま」
// 「読み込みで別の値に化ける」という食い違いが起きる。
struct PreviewDefaults {
    TonemapMode tonemap = TonemapMode::Aces;
    bool useMaterialTextures = true;
    float displacementScale = 0.0f;
    // 平面の一辺（m）。Megascans のサーフェスが 2m 角で作られていることに合わせた既定。
    float planeSize = 2.0f;
    bool tessellationEnabled = false;
    float tessellationFactor = 8.0f;
    uint32_t materialResolution = 1024;
    // 平面メッシュの分割数。**形の細かさの上限はここで決まる。**
    // 地形の一辺 ÷ 分割数 が 1 マスの大きさ（2048m を 256 分割で 8m）。
    uint32_t meshSubdivisions = 256;
    bool showSkybox = true;
    // 地形（メッシュと Model Scatter のインスタンス）を描くか。シーン階層の目のアイコン。
    bool showTerrain = true;
    bool skyboxBlur = false;
    bool shadowEnabled = true;
    bool cascadedShadows = true;
    int shadowCascadeCount = 4;
    float shadowSplitLambda = kDefaultShadowSplitLambda;  // カスケードの分割の偏り
    int shadowResolution = 2048;                           // 影のテクスチャの一辺（2048 / 4096）
    // 近景マテリアル（カメラの近くで、Surface のマテリアルを人間のスケールで貼り直す）。
    bool nearMaterial = true;
    float nearFadeStart = 40.0f;   // ここまでは近景だけ（m）
    float nearFadeEnd = 1000.0f;   // ここから先は合成結果だけ（m）
    // 中景の段の倍率。近景だけの距離から先は、距離がこの倍になるごとに模様の 1 周もこの倍にする
    // （40 m で 2 m、160 m で 8 m、640 m で 32 m）。1 なら中景なし。保存の無い古いシーンは 1。
    float nearStageRatio = 4.0f;
    bool showClouds = true;
    // マスクのプレビューで、0 か 1 に張り付いた所へ斜線を引くか。
    bool maskSaturationHatch = false;
};
inline constexpr PreviewDefaults kPreviewDefaults{};

class PreviewRenderer {
public:
    // 平面メッシュを作るときの一辺（XZ 平面、原点中心、Y = 0）。
    // **これは頂点データの基準サイズで、表示される大きさではない。**
    // 実際の大きさは PlaneSize()（m）で、モデル行列の拡大で合わせる。
    // メッシュを作り直さずに 2m の素材から 2km の地形まで扱えるようにするため。
    static constexpr float kPlaneMeshSize = 2.0f;

    bool Initialize(rhi::Device& device, rhi::PipelineCache& pipelineCache);
    void Shutdown(rhi::Device& device);

    // プロジェクトが持つ設定をすべて既定へ戻す。「新規」で使う。
    //
    // **対象は io::ReadPreview が読む項目と一致させること。**
    // 片方に足し忘れると、「新規にしたのに前のプロジェクトの値が残る」
    // （こちらの漏れ）か「開いても既定に戻らない」（あちらの漏れ）になる。
    // 天球は SkyLibrary が持つので、ここでは触らない。
    void ResetSettings();
    void SetCloudDistributionMask(uint32_t index, uint64_t revision) { m_atmosphere.SetDistributionMask(index, revision); }
    void SetCloudTypeMask(uint32_t index, uint64_t revision) { m_atmosphere.SetTypeMask(index, revision); }
    GodRaySettings& GodRays() { return m_atmosphere.GodRays(); }
    bool& CloudLightingCache() { return m_cloudLightingCache; }
    bool& ShowClouds() { return m_showClouds; }
    // 作業中だけ隠すもの（出口ノードの表示フラグ）。シーンの表示設定とは別に持ち、
    // 保存しない。シーンで表示していて、ここで隠していないものだけを描く。
    // 配置したモデル・道路・雪煙は出口ごとにアプリ側で除くので、ここには地形の面と雲だけを置く。
    struct WorkHide {
        bool terrain = false;  // 地形の面（本描画と影）。配置したモデルや道路は残す
        bool clouds = false;   // 雲と雲影
        // 地形の面をリファレンス表示にする（灰色のワイヤーフレーム。影を落とさない）。
        bool terrainReference = false;
    };
    WorkHide& WorkHidden() { return m_workHide; }
    bool& CloudCurvature() { return m_cloudCurvature; } // 天候層を球殻状に曲げる。
    bool& CloudFarPass() { return m_cloudFarPass; } // 遠景を 1/4 解像度の別パスで描く。
    bool& FullResolutionClouds() { return m_atmosphere.FullResolutionClouds(); }
    bool& TemporalClouds() { return m_atmosphere.TemporalClouds(); }
    void SetCloudPrimitives(std::span<const AtmosphereSettings::Primitive> primitives) { m_atmosphere.SetCloudPrimitives(primitives); }
    void InvalidateCloudLighting() { m_atmosphere.InvalidateFrameLighting(); }
    float WeatherLoopPosition(uint32_t source, float fallback) const { return m_atmosphere.WeatherLoopPosition(source, fallback); }
    void SetWeatherLoop(float position, float duration) { m_atmosphere.SetWeatherLoop(position, duration); }
    void SeekWeatherLoop(uint32_t source, float position) {
        if (m_atmosphere.AppliedSettings().localCloud == 4 && m_atmosphere.AppliedSettings().cloudSource == source)
            m_atmosphere.SeekWeatherLoop(position);
    }
    void ResetCloudMotion() { m_atmosphere.ResetCloudMotion(); }
    void ResetAtmosphereAnimation() { m_atmosphere.ResetAnimation(); }

    // ビューポートに適用する天球を渡す。**毎フレーム呼んでよい。**
    // 前回と中身が違えば、必要な作り直し（環境マップの再生成か、
    // 較正倍率だけの掛け直し）を予約する。実際の生成はフレームの外で行う。
    void SetActiveSky(const SkyDefinition& sky);
    const SkyDefinition& ActiveSky() const { return m_activeSky; }
    // 環境マップやマテリアル解像度の作り直しは GPU 待機を伴うため、
    // フレームの外でまとめて処理する。
    void ProcessPendingWork(rhi::Device& device, rhi::PipelineCache& pipelineCache, const AtmosphereSettings* cloudOverride = nullptr);

    // 表示先のサイズに合わせてレンダーターゲットを作り直す。
    bool Resize(rhi::Device& device, uint32_t width, uint32_t height);

    const SceneShadowData& InstanceShadows() const { return m_instanceShadows; }
    // 配置モデルに掛ける雲影の入力。本描画の直前に、地形へ渡したものと同じ値を写す。
    struct InstanceCloudShadow {
        AtmosphereSettings atmosphere;
        uint32_t noiseIndex = 0, mode = 0;
    };
    const InstanceCloudShadow& InstanceClouds() const { return m_instanceClouds; }
    // 配置モデルと雪煙に掛ける、環境光の雲あり / 雲なしの混ぜ方。地形へ渡したものと同じ値。
    const Atmosphere::AmbientBlend& InstanceAmbient() const { return m_instanceAmbient; }
    CloudAmbientSettings& CloudAmbient() { return m_atmosphere.CloudAmbient(); }
    // 配置モデルの描画回数（影を含め、発行したぶん）。
    // グラフエディタのビューへ描いたぶんは数えない（Stats はメインのビューポートの量）。
    void RecordInstanceDrawCalls(uint32_t drawCalls) {
        if (!m_editorPassActive) m_stats.drawCalls += drawCalls;
    }
    // 配置モデルが描いた量（読み戻した実数）。メッシュごとにフレーム 1 回だけ足す。
    void RecordInstanceStats(uint64_t vertices, uint64_t triangles,
                             const std::array<uint64_t, 4>& instancesPerLod) {
        if (m_editorPassActive) return;
        m_stats.instances = true;
        m_stats.vertices += vertices;
        m_stats.triangles += triangles;
        for (size_t i = 0; i < instancesPerLod.size(); ++i) m_stats.instancesPerLod[i] += instancesPerLod[i];
    }
    // drawInstances / drawMeshes が、いまどの視点へ描いているか。本描画ではメインのカメラとシーンの光、
    // グラフエディタのビューを描く間（RenderEditorView）はそちらのカメラとライティング。
    // 影・雲影（InstanceShadows / InstanceClouds）も、その間はエディタのビューのものを返す。
    struct InstancePass {
        DirectX::XMFLOAT3 cameraPosition{};
        float fovY = 0.0f;
        LightSettings light;
        // 正なら環境マップの代わりに一様な環境光で照らす（エディタのスタジオ / フラット。地形と同じ値）。
        float uniformAmbient = 0.0f;
        DebugView debugView = DebugView::Shaded;
        bool editor = false;
        SceneLamps lamps;  // エディタのビューでは点けない
    };
    // 車の前照灯。点いていなければ既定値を渡す。
    void SetLamps(const SceneLamps& lamps) { m_lamps = lamps; }
    InstancePass CurrentInstancePass() const;
    std::function<void(ID3D12GraphicsCommandList*, const DirectX::XMFLOAT4X4&, bool)> drawInstances;
    // ユニークなメッシュ（Mesh Output の道路など）。描く所はインスタンスと同じ（影の段と本描画）だが、
    // インスタンスではないので Display の「Hide Instances」では隠さない（地形の表示にだけ従う）。
    std::function<void(ID3D12GraphicsCommandList*, const DirectX::XMFLOAT4X4&, bool)> drawMeshes;
    // 半透明のもの（車の窓）。本描画で、背景と大気の合成の後に呼ぶ（空を背にしても残るように）。深度は読むだけにすること。
    std::function<void(ID3D12GraphicsCommandList*, const DirectX::XMFLOAT4X4&)> drawTransparent;
    // 雪煙（Snow Plume ノード）。Application が毎フレーム積み直す。大気の合成の後に重ねる。
    void SetSnowPlumes(std::vector<SnowPlumeDraw> plumes) { m_snowPlumes = std::move(plumes); }
    // 水面の波（Liquid ノード）。Application が毎フレーム写す。強さ 0 で波なし。
    // 水面の範囲は合成結果（Surface のアルファ）が持つので、ここは模様の設定だけ。
    struct WaterSettings {
        float waveStrength = 0.0f;
        float waveScaleMeters = 40.0f;
        float waveSpeed = 1.0f;
        float waveDirectionRadians = 0.0f;
        // 波が「向き」へ揃って進む度合い（1 = 海のうねり、0 = 向きを持たない湖の波）。
        float waveDirectional = 1.0f;
        // 太陽のきらめきを作る、一番小さな波面の大きさ（m）。0 で粒なし。
        float waveFacetSizeMeters = 0.0f;
        // 波打ち際（泡の量、寄せる高さ m、泡の筋の間隔 m、泡の筋が出る幅 m）。
        float shoreFoam = 0.0f;
        float shoreRunupMeters = 0.0f;
        float shoreSpacingMeters = 25.0f;
        float shoreWidthMeters = 80.0f;
        // 川の流れ（River ノード）。波の強さ、波の大きさ m、速さの倍率、早瀬の白波の量。
        float riverWaveStrength = 0.0f;
        float riverWaveScaleMeters = 6.0f;
        float riverSpeed = 1.0f;
        float riverFoam = 0.0f;
    };
    void SetWater(const WaterSettings& water) { m_water = water; }
    void Render(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                ID3D12GraphicsCommandList* commandList, const compositor::MaterialStack& stack,
                const compositor::TextureLibrary& textures,
                const compositor::MaterialLibrary& materials,
                const compositor::PaintMaskStore& paintMasks);

    // ペイントのブラシパスが UV バッファを読むための準備をする。
    // フレーム内、Render より前に呼ぶこと（読むのは前フレームの内容）。
    compositor::PaintContext PrepareUvBufferForRead(ID3D12GraphicsCommandList* commandList);

    Camera& GetCamera() { return m_camera; }
    const Camera& GetCamera() const { return m_camera; }

    // --- グラフエディタのビュー --------------------------------------------
    // グラフエディタ（別ウィンドウ）に出す 2 つ目のビュー。カメラと描画先を別に持ち、
    // 渡された評価器の合成結果（プレビュー中のノードまで）を貼る。雲・大気の合成・雪煙・
    // 被写界深度は描かない。配置モデルと道路メッシュは drawPlaced が真のときだけ描く
    // （出力ノードの結果を見ているとき。途中のノードの地形には、最終の地形で求めた配置が合わない）。
    // 描画先の作り直し。**フレームの外で呼ぶこと。**
    bool ResizeEditorView(rhi::Device& device, uint32_t width, uint32_t height);
    void ReleaseEditorView(rhi::Device& device);
    // planeSize が正なら、地形の実寸（一辺と標高差。m）をその値で描く（シーンの地形とは別のグラフを見るとき）。
    // **Render の後に呼ぶこと**（Render が組んだ定数を写して使う）。シーン全域の影のテクスチャを
    // このビューのために描き直すので、そのフレームで影を読むほかの描画より後に置く。
    void RenderEditorView(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                          ID3D12GraphicsCommandList* commandList,
                          const compositor::MaterialEvaluator& evaluator, bool maskPreview,
                          float planeSize = 0.0f, float displacementScale = 0.0f, bool drawPlaced = false);
    Camera& EditorCamera() { return m_editorCamera; }
    // グラフエディタのビューポートのライティング。シーンの時刻や天気に左右されずにアセットを見るため、
    // 既定はシーンと切り離す。Scene はメインのビューポートと同じ太陽・空。
    enum class EditorLighting { Studio, Flat, Scene };
    EditorLighting& EditorLightingMode() { return m_editorLighting; }
    // グラフエディタのビューポートの表示モード（メインのビューポートとは別に持つ）。
    DebugView& EditorDebug() { return m_editorDebugView; }
    // グラフエディタのビューポートに配置モデル（インスタンス）を描くか。地形を触る間は邪魔になるので
    // 切り替えられる（保存しない）。道路などの生成メッシュはこれに従わない（メインの表示と同じ流儀）。
    bool& EditorShowInstances() { return m_editorShowInstances; }
    bool HasEditorOutput() const { return m_editorView.output.IsValid(); }
    D3D12_GPU_DESCRIPTOR_HANDLE EditorOutputHandle() const { return m_editorView.output.srv.gpu; }
    uint32_t EditorWidth() const { return m_editorView.width; }
    uint32_t EditorHeight() const { return m_editorView.height; }
    bool SaveEditorOutputToPng(rhi::Device& device, const std::filesystem::path& path, uint32_t maxSize = 0);
    // 本体の評価を新しく始めるのを待たせる（グラフエディタのプレビューの評価を先に通すため）。
    // 走っている評価の受け取りは止めない。
    void SetEvaluationHold(bool hold) { m_holdEvaluation = hold; }
    CameraBookmarks& GetCameraBookmarks() { return m_cameraBookmarks; }
    const CameraBookmarks& GetCameraBookmarks() const { return m_cameraBookmarks; }
    ExposureSettings& Exposure() { return m_exposure; }
    LightSettings& Light() { return m_atmosphericMode ? m_atmosphericLight : m_light; }
    LightSettings& LegacyLight() { return m_light; }
    LightSettings& AtmosphericLight() { return m_atmosphericLight; }
    const LightSettings& AtmosphericLight() const { return m_atmosphericLight; }
    bool& AtmosphericMode() { return m_atmosphericMode; }
    AtmosphereSettings& AtmosphericSettings() { return m_atmosphereSettings; }
    const AtmosphereSettings& AtmosphericSettings() const { return m_atmosphereSettings; }
    // 観測地と日時。mode が 1 のとき Application が毎フレーム太陽・月・星空の回転へ書き込む。
    CelestialSettings& Celestial() { return m_celestial; }
    const CelestialSettings& Celestial() const { return m_celestial; }
    LightSettings EffectiveLight() const;
    static constexpr float DefaultSkylightIntensity = 1.0f;
    float& AtmosphericEnvironmentIntensity() { return m_atmosphericEnvironmentIntensity; }
    float AtmosphericEnvironmentIntensity() const { return m_atmosphericEnvironmentIntensity; }
    float EnvironmentIntensity() const { return m_atmosphericMode ? m_atmosphericEnvironmentIntensity : m_activeSky.iblIntensity; }
    const Environment& LegacyEnvironment() const { return m_environment; }
    MaterialSettings& Material() { return m_material; }
    // 平面を包む球の半径（原点中心）。カメラの Frame() が使う。
    float BoundingRadius() const;
    TonemapMode& Tonemap() { return m_tonemap; }
    DebugView& Debug() { return m_debugView; }
    DebugView Debug() const { return m_debugView; }
    const Environment& GetEnvironment() const { return m_atmosphericMode && m_atmosphere.IsReady() ? m_atmosphere.GetEnvironment() : m_environment; }
    bool& ShowSkybox() { return m_showSkybox; }
    // 地形の表示。オフでは本描画も影も描かないので、空と雲だけが残る。
    bool& ShowTerrain() { return m_showTerrain; }
    // 背景だけをぼかす。**IBL の寄与は変えない。**
    // プリフィルタ済みキューブの粗いミップを引くだけなので、追加のパスは要らない。
    bool& SkyboxBlur() { return m_skyboxBlur; }
    // ディレクショナルライトの影を落とすか。落とさないとシャドウパスも走らない。
    bool& ShadowEnabled() { return m_shadowEnabled; }
    bool& CascadedShadows() { return m_cascadedShadows; }
    int& ShadowCascadeCount() { return m_shadowCascadeCount; }
    // 近景だけを細かく写す影の段（歩行モードの人形の影）。視点からこの距離（m）までを 1 段目にする。0 で無し。
    // カスケード数の設定はそのままで、空きがあれば段を 1 つ足し、上限（4 段）なら 1 段目の終わりを縮める。
    // カスケードシャドウを使っていて、カスケード数が 2 以上のときだけ効く。
    void SetNearShadowCascade(float endDistance) { m_nearShadowCascadeEnd = std::max(endDistance, 0.0f); }
    float NearShadowCascade() const { return m_nearShadowCascadeEnd; }
    float& ShadowSplitLambda() { return m_shadowSplitLambda; }
    // 影のテクスチャの一辺。変えるとフレームの外で作り直す（ProcessPendingWork）。
    int& ShadowResolution() { return m_shadowResolution; }
    // 近景マテリアルの入切と、合成結果へ入れ替わる距離の帯（m）。
    bool& NearMaterial() { return m_nearMaterial; }
    float& NearFadeStart() { return m_nearFadeStart; }
    float& NearFadeEnd() { return m_nearFadeEnd; }
    float& NearStageRatio() { return m_nearStageRatio; }
    DofSettings& Dof() { return m_dof; }
    const DofSettings& Dof() const { return m_dof; }
    // 実際にピント面として使う距離。注視点に合わせる設定ならカメラの距離。
    float FocusDistance() const;
    // テセレーション（画面上の辺の長さに応じた分割）を使うか。
    bool& TessellationEnabled() { return m_tessellationEnabled; }
    // 1 辺あたりの分割の上限。
    float& TessellationFactor() { return m_tessellationFactor; }
    bool& UseMaterialTextures() { return m_useMaterialTextures; }
    // ハイトを形状に反映する量（0 で反映しない）。頂点シェーダで押し出す。
    // **単位は m。** ハイト 0〜1 の全幅がこの高さに対応する。
    float& DisplacementScale() { return m_displacementScale; }
    float DisplacementScale() const { return m_displacementScale; }
    // 平面の一辺（m）。**ジオメトリだけがメートルで、テクスチャは無次元のまま**
    // （1 UV が何 m かは決めない）。地形の実寸はここで決まる。
    float& PlaneSize() { return m_planeSize; }
    float PlaneSize() const { return m_planeSize; }
    // ハイトの範囲（height 0 / 0.5 / 1 の枠）を描くか。設定は AppSettings が持ち、
    // Application が毎フレーム写す。深度テストするためレンダラ側で描く。
    bool& ShowHeightGuide() { return m_showHeightGuide; }
    // ガイド線（選んだノードの範囲など）。ハイトの範囲と同じく、シーンの深度で
    // テストして地形の向こう側を隠す。Application が毎フレーム積み直す
    // （描くのは次の Render なので 1 フレーム遅れる）。色は表示色（露出を通さない）。
    struct GuideLine {
        DirectX::XMFLOAT3 a;
        DirectX::XMFLOAT3 b;
        float alpha = 1.0f;
    };
    void ClearGuideLines() { m_guideLines.clear(); }
    void AddGuideLine(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b, float alpha = 1.0f) {
        m_guideLines.push_back({a, b, alpha});
    }
    void SetGuideLineColor(float r, float g, float b) { m_guideLineColor = {r, g, b}; }
    // マスクのプレビューで、0 か 1 に張り付いた所へ斜線を引くか（設定）。
    bool& MaskSaturationHatch() { return m_maskSaturationHatch; }
    bool MaskSaturationHatch() const { return m_maskSaturationHatch; }
    // いまマスクをプレビューしているか。Application が毎フレーム写す。
    bool& MaskPreviewActive() { return m_maskPreviewActive; }
    const compositor::MaterialEvaluator& Evaluator() const { return m_evaluator; }
    // 表示している合成の Height を、合成の解像度のまま CPU へ読み戻す（同期。**フレームの外で、
    // 評価が走っていないときに呼ぶこと**）。歩行モードの足元の高さに使う。
    bool ReadbackTerrainHeight(rhi::Device& device, compositor::CpuHeightfield& out) {
        return m_evaluator.ReadbackHeight(device, out);
    }
    bool ReadbackPlacementPoints(rhi::Device& device, uint32_t pointsId, std::vector<DirectX::XMFLOAT4>& points,
                                 std::vector<DirectX::XMFLOAT4>& attributes) {
        return m_evaluator.ReadbackPlacementPoints(device, pointsId, points, attributes);
    }
    // メッシュの足跡の置き場（Mask Mesh の op が読む）。アプリが持ち、評価器より長生きすること。
    void SetMeshFootprints(const compositor::MeshFootprintStore* footprints) {
        m_evaluator.SetMeshFootprints(footprints);
    }
    // 直前のフレームの描画の量。
    const RenderStats& Stats() const { return m_stats; }
    uint32_t MaterialResolution() const { return m_materialResolution; }
    uint32_t RequestedMaterialResolution() const { return m_requestedMaterialResolution; }
    void RequestMaterialResolution(uint32_t resolution) { m_requestedMaterialResolution = resolution; }
    // 平面メッシュの分割数。作り直しは GPU 待機を伴うのでフレームの外で行う
    // （`ProcessPendingWork`）。合成解像度と同じ作法。
    uint32_t MeshSubdivisions() const { return m_meshSubdivisions; }
    uint32_t RequestedMeshSubdivisions() const { return m_requestedMeshSubdivisions; }
    void RequestMeshSubdivisions(uint32_t subdivisions) {
        m_requestedMeshSubdivisions = subdivisions;
    }

    // 表示用テクスチャを PNG に書き出す。フレームの外で呼ぶこと。
    bool SaveOutputToPng(rhi::Device& device, const std::filesystem::path& path, uint32_t maxSize = 0);

    bool HasOutput() const { return m_output.IsValid(); }
    D3D12_GPU_DESCRIPTOR_HANDLE OutputHandle() const { return m_output.srv.gpu; }
    uint32_t Width() const { return m_width; }
    uint32_t Height() const { return m_height; }

private:
    // 適用中の天球から環境マップを作り直す。HDRI の読み込みに失敗したら
    // 手続き的な空へ落とす（アセットの中身は書き換えない）。
    void ApplyActiveSky(rhi::Device& device, rhi::PipelineCache& pipelineCache);

    // 大気モードの実効ライト（夜は月へ切り替え、色は大気の透過率）を求める。EffectiveLight の中身。
    LightSettings ComputeAtmosphericLight() const;
    // ライトから見たビュー×投影。プレビューの被写体を囲む平行投影。
    DirectX::XMMATRIX LightViewProjection() const;
    // 向き（サーフェスから光源へ）を指定する版。
    DirectX::XMMATRIX LightViewProjection(const DirectX::XMFLOAT3& direction) const;
    void ReleaseTargets(rhi::Device& device);
    // 自動露出の測光。シーンカラーのヒストグラムから EV100 を求め、読み戻しバッファへ写す。
    void MeterExposure(rhi::Device& device, rhi::PipelineCache& pipelineCache, ID3D12GraphicsCommandList* commandList);
    // 前回この枠で記録した測光値を読み、順応の速さで平滑化して autoEv100 へ入れる。
    void ReadExposureMeter(rhi::Device& device);
    // ハイトの範囲の枠。トーンマップ後の表示用テクスチャへ、
    // シーンの深度でテストしながらラインを描く（平面のときだけ）。
    void DrawHeightGuideOverlay(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                                ID3D12GraphicsCommandList* commandList);
    // Application が積んだガイド線を同じ方式で描く。
    void DrawGuideLinesOverlay(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                               ID3D12GraphicsCommandList* commandList);
    // 線の列を 1 回の描画で流す共通部。128 端点を超えるぶんは複数回に分ける。
    void DrawOverlayLines(rhi::Device& device, rhi::PipelineCache& pipelineCache,
                          ID3D12GraphicsCommandList* commandList, const float color[3],
                          const std::vector<GuideLine>& lines, const char* label);

    Mesh m_plane;

    rhi::GpuTexture m_sceneColor;  // 線形 HDR
    // 被写界深度を掛けた結果。**トーンマップはこちらを読む。**
    // 元のシーンカラーを潰さないので、掛けるかどうかを毎フレーム選べる。
    rhi::GpuTexture m_sceneColorDof;
    // メッシュ描画の 2 枚目のターゲット。xy: マテリアル UV、z: メッシュに当たったか。
    // ビューポートのカーソル位置からマテリアルの UV を引くために使う。
    rhi::GpuTexture m_materialUv;
    rhi::GpuTexture m_depth;
    rhi::GpuTexture m_output;  // トーンマップ後の表示用
    // ディレクショナルライトから見た深度。ビューポートの大きさとは無関係に固定。
    rhi::GpuTexture m_shadowMap; // 従来方式と、視錐台の外も読むゴッドレイ用。
    std::array<rhi::GpuTexture, kShadowCascadeCount> m_shadowCascades;

    Camera m_camera;
    CameraBookmarks m_cameraBookmarks;
    ExposureSettings m_exposure;
    rhi::GpuBuffer m_meterHistogram, m_meterResult, m_meterReadback;
    bool m_meterPending[rhi::kFrameCount] = {};
    std::chrono::steady_clock::time_point m_meterTime{};
    LightSettings m_light;
    MaterialSettings m_material;
    Environment m_environment;
    Atmosphere m_atmosphere;
    bool m_cloudLightingCache = true;
    bool m_showClouds = kPreviewDefaults.showClouds;
    WorkHide m_workHide;
    bool m_cloudCurvature = true;
    bool m_cloudFarPass = true;
    AtmosphereSettings m_atmosphereSettings;
    CelestialSettings m_celestial;
    LightSettings m_atmosphericLight{0.9f, 0.9f, 120000.0f, {1.0f, 1.0f, 1.0f}};
    // EffectiveLight（大気モード）の結果と、それを決めた入力。設定は参照で外から書き換えられるので、
    // 汚れの印ではなく入力そのものを比べる（memcmp するため 4 バイトの値だけを並べ、詰め物を作らない）。
    struct EffectiveLightKey {
        float values[13];
        uint32_t nightEnabled;
    };
    mutable EffectiveLightKey m_effectiveLightKey{};
    mutable LightSettings m_effectiveLight;
    mutable bool m_effectiveLightValid = false;
    bool m_atmosphericMode = false;
    float m_atmosphericEnvironmentIntensity = DefaultSkylightIntensity;
    compositor::MaterialEvaluator m_evaluator;
    // ビューポートに適用している天球の中身。**Environment の元になっているもの。**
    // 既定値は Environment::Initialize が作る環境と一致させてあるので、
    // 起動直後は作り直しが要らない。
    SkyDefinition m_activeSky;
    TonemapMode m_tonemap = kPreviewDefaults.tonemap;
    DebugView m_debugView = DebugView::Shaded;
    bool m_skyLuminanceRebuildRequested = false;
    float m_displacementScale = kPreviewDefaults.displacementScale;
    float m_planeSize = kPreviewDefaults.planeSize;
    uint32_t m_materialResolution = kPreviewDefaults.materialResolution;
    uint32_t m_requestedMaterialResolution = kPreviewDefaults.materialResolution;
    uint32_t m_meshSubdivisions = kPreviewDefaults.meshSubdivisions;
    uint32_t m_requestedMeshSubdivisions = kPreviewDefaults.meshSubdivisions;
    bool m_useMaterialTextures = kPreviewDefaults.useMaterialTextures;
    bool m_showSkybox = kPreviewDefaults.showSkybox;
    bool m_showTerrain = kPreviewDefaults.showTerrain;
    bool m_skyboxBlur = kPreviewDefaults.skyboxBlur;
    bool m_shadowEnabled = kPreviewDefaults.shadowEnabled;
    bool m_cascadedShadows = kPreviewDefaults.cascadedShadows;
    int m_shadowCascadeCount = kPreviewDefaults.shadowCascadeCount;
    float m_shadowSplitLambda = kPreviewDefaults.shadowSplitLambda;
    float m_nearShadowCascadeEnd = 0.0f;
    // 影の段の数（設定の数に、近景の段を足したもの）。
    uint32_t ShadowCascadeSlots() const;
    int m_shadowResolution = kPreviewDefaults.shadowResolution;
    bool m_nearMaterial = kPreviewDefaults.nearMaterial;
    float m_nearFadeStart = kPreviewDefaults.nearFadeStart;
    float m_nearFadeEnd = kPreviewDefaults.nearFadeEnd;
    float m_nearStageRatio = kPreviewDefaults.nearStageRatio;
    uint32_t m_shadowResolutionApplied = 0;  // 今の影のテクスチャの一辺（0 はまだ作っていない）
    DofSettings m_dof;
    SceneShadowData m_instanceShadows;
    SceneLamps m_lamps;
    InstanceCloudShadow m_instanceClouds;
    Atmosphere::AmbientBlend m_instanceAmbient;
    RenderStats m_stats;
    bool m_tessellationEnabled = kPreviewDefaults.tessellationEnabled;
    float m_tessellationFactor = kPreviewDefaults.tessellationFactor;
    bool m_showHeightGuide = false;
    std::vector<GuideLine> m_guideLines;
    std::vector<SnowPlumeDraw> m_snowPlumes;
    WaterSettings m_water;
    // 雪煙の時間の起点。ループ位置はここからの秒をノードのループ長で巻いて決める。
    std::chrono::steady_clock::time_point m_animationStart = std::chrono::steady_clock::now();
    DirectX::XMFLOAT3 m_guideLineColor{150.0f / 255.0f, 160.0f / 255.0f, 175.0f / 255.0f};
    bool m_maskSaturationHatch = kPreviewDefaults.maskSaturationHatch;
    bool m_maskPreviewActive = false;
    bool m_skyRebuildRequested = false;
    // Environment がいま持っている HDRI。較正倍率だけを掛け直せるかの判断に使う。
    std::filesystem::path m_loadedHdriPath;

    uint32_t m_width = 0;
    uint32_t m_height = 0;

    // グラフエディタのビュー（2 つ目のビュー。地形と、出力を見ているときは配置モデル・生成メッシュ）。
    struct ViewTargets {
        rhi::GpuTexture sceneColor, materialUv, depth, output;
        uint32_t width = 0, height = 0;
    };
    ViewTargets m_editorView;
    Camera m_editorCamera;
    EditorLighting m_editorLighting = EditorLighting::Studio;
    DebugView m_editorDebugView = DebugView::Shaded;
    // RenderEditorView が配置モデルと生成メッシュを描いている間だけ真（CurrentInstancePass）。
    bool m_editorShowInstances = true;
    bool m_editorPassActive = false;
    InstancePass m_editorPass;
    // Render が最後に組んだ地形の定数（MeshConstants）の写し。RenderEditorView がビューごとの値だけ差し替える。
    std::vector<uint8_t> m_sceneConstants;
    bool m_holdEvaluation = false;
};

}  // namespace tg::renderer
