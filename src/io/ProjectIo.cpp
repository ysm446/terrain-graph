#include "io/ProjectIo.h"
#include "io/LayerMaterialIo.h"
#include "io/SceneComponents.h"
#include "io/GraphJson.h"
#include "io/JsonRead.h"
#include <set>
#include <map>

#include "core/PathUtf8.h"

#include "core/ImageIo.h"
#include "core/Log.h"
#include "ui/Localization.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <optional>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace tg::io {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

constexpr const char* kProjectFormat = "terrain-graph.project";
constexpr const char* kMaterialFormat = "terrain-graph.material";
// 形式を変えたら上げる。読み込み側は「これ以下なら読める」として扱う。
//
// 2: ハイトに gain を追加し、base の意味を変えた（h = base + (src - 0.5) * gain）。
//    キーが増えただけに見えるが base の解釈が変わっているので、古いビルドに
//    読ませると黙って違う絵が出る。それを断れるように版を上げている。
// 3: レイヤーに kind（surface / shape / liquid）を追加した。古いビルドはキーを
//    無視してシェイプや水面をサーフェスとして合成し、黙って違う絵を出すため版を上げる。
//    kind の無い旧ファイルは全レイヤーをサーフェスとして読む。
// プロジェクトの版。4 で `layers` 節を廃止し、グラフ (`graph`) を唯一の合成にした
// （旧ファイルの layers はグラフへ移行して読む）。
// 5: 再利用可能な合成材質を materials 内へ保存する。旧版の白い材質への誤読を防ぐ。
constexpr int kProjectFormatVersion = 5;
// マテリアル単体 (.tgmat) の版。中身は変わっていないので 3 のまま。
constexpr int kMaterialFormatVersion = 3;

// --- 文字列とパス ---------------------------------------------------------
//
// JSON は UTF-8。変換は core/PathUtf8.h に一本化してある。
// 保存する文字列は区切りを '/' に揃える（ToUtf8Portable）。

// baseDir から見た相対パスにする。ドライブが違うなど relative が使えないときは
// 絶対パスのまま書く。プロジェクトごと移動しても壊れないようにするため。
std::string RelativePathString(const fs::path& target, const fs::path& baseDir) {
    if (target.empty()) {
        return {};
    }
    std::error_code error;
    const fs::path absolute = fs::absolute(target, error);
    const fs::path& source = error ? target : absolute;

    std::error_code relativeError;
    const fs::path relative = fs::relative(source, baseDir, relativeError);
    if (relativeError || relative.empty()) {
        return ToUtf8Portable(source);
    }
    return ToUtf8Portable(relative);
}

// 相対パスなら baseDir から解決する。絶対パスならそのまま。
fs::path ResolvePath(const std::string& text, const fs::path& baseDir) {
    if (text.empty()) {
        return {};
    }
    const fs::path path = FromUtf8(text);
    if (path.is_absolute()) {
        return path;
    }
    return (baseDir / path).lexically_normal();
}

// --- JSON の読み書き（例外を投げない） ------------------------------------
//
// 型で落とさない読み取り（FindMember / ReadFloat / ReadInt / ReadString など）は
// io/JsonRead.h にあり、SceneComponents / GraphJson とも共有する。

json WriteFloat3(const DirectX::XMFLOAT3& value) {
    return json::array({value.x, value.y, value.z});
}

DirectX::XMFLOAT3 ReadFloat3(const json& node, const char* key,
                             const DirectX::XMFLOAT3& fallback) {
    const json* member = FindMember(node, key);
    if (member == nullptr || !member->is_array() || member->size() != 3) {
        return fallback;
    }
    DirectX::XMFLOAT3 value = fallback;
    float* components[3] = {&value.x, &value.y, &value.z};
    for (size_t i = 0; i < 3; ++i) {
        const json& element = (*member)[i];
        if (element.is_number()) {
            *components[i] = element.get<float>();
        }
    }
    return value;
}

// カメラの状態。現在の視点とブックマークで同じ形を使う。
json WriteCameraState(const renderer::CameraState& camera) {
    json node;
    node["target"] = WriteFloat3(camera.target);
    node["distance"] = camera.distance;
    node["yaw"] = camera.yaw;
    node["pitch"] = camera.pitch;
    node["fovY"] = camera.fovY;
    node["autoClip"] = camera.autoClip;
    node["nearZ"] = camera.nearZ;
    node["farZ"] = camera.farZ;
    return node;
}

renderer::CameraState ReadCameraState(const json& camera) {
    renderer::CameraState state;
    state.target = ReadFloat3(camera, "target", state.target);
    state.distance = ReadFloat(camera, "distance", state.distance);
    state.yaw = ReadFloat(camera, "yaw", state.yaw);
    state.pitch = ReadFloat(camera, "pitch", state.pitch);
    state.fovY = ReadFloat(camera, "fovY", state.fovY);
    // キーの無い既存ファイルは自動のまま（見え方を変えない）。
    state.autoClip = ReadBool(camera, "autoClip", state.autoClip);
    state.nearZ = ReadFloat(camera, "nearZ", state.nearZ);
    state.farZ = ReadFloat(camera, "farZ", state.farZ);
    return state;
}

// --- 列挙 -----------------------------------------------------------------
//
// 数値ではなく名前で書く。ファイルを直接読んだときに意味が分かるようにするため。
// 名前の並びは enum の値と一致させること。

const char* const kTextureChannelNames[] = {"r", "g", "b", "a"};
const char* const kValueSourceNames[] = {"constant", "noise", "texture"};
const char* const kNoiseTypeNames[] = {"fbm",    "ridged", "worley",
                                      "perlin", "billow", "cracks"};
// マスクのソース。`node` はグラフのマスクノードの結果を指す
// （どのノードかはグラフの繋ぎ方から決まるので、ここには書かない）。
const char* const kMaskSourceNames[] = {"constant", "noise",     "texture", "height",
                                        "slope",    "curvature", "cavity",  "paint",
                                        "node"};
const char* const kFluvialCurveNames[] = {"log", "threshold", "linear"};
// 曲率マスクの向き。compositor::CurvatureMode の並びと一致させること。
const char* const kCurvatureModeNames[] = {"ridges", "valleys", "absolute"};
const char* const kMaskBlendModeNames[] = {"add", "multiply", "min", "max", "subtract"};
const char* const kChannelNames[] = {"baseColor", "normal", "surface", "height"};
const char* const kLayerKindNames[] = {"surface",   "shape", "liquid", "blur",    "sediment",
                                       "crumbling", "snow",  "river",  "droplet", "scatter", "multiScaleErosion", "fluvialErosion", "flattenBorders", "snowCover", "lake", "meanderingRivers", "heightLevels", "roadGrading"};
// 散布の形 / 向き。compositor::ScatterShape / ScatterOrientation の並びと一致させること。
const char* const kScatterShapeNames[] = {"hemisphere", "cone"};
const char* const kScatterOrientationNames[] = {"flat", "followGround", "slopeOriented"};
// 岩片の形。compositor::RockStyle の並びと一致させること。
const char* const kRockStyleNames[] = {"classic", "polygonal", "shard"};
const char* const kTonemapNames[] = {"none", "reinhard", "aces"};
const char* const kSkySourceNames[] = {"procedural", "hdri"};
const char* const kCloudNoiseNames[] = {"perlinFbm", "perlinWorley"};
const char* const kCloudSpeciesNames[] = {"humilis", "mediocris", "congestus"};
const char* const kProceduralCloudNoiseNames[] = {"perlin", "perlinFbm", "perlinWorley"};
const char* const kApertureShapeNames[] = {"circle", "triangle", "hexagon", "octagon"};
// マテリアルの不透明度の扱い。compositor::BlendMode の並びと一致させること。
const char* const kBlendModeNames[] = {"opaque", "masked", "translucent"};
// パスの辺の曲線 / 経路探索。graph::PathCurve / graph::PathRoute の並びと一致させること。
const char* const kPathCurveNames[] = {"line", "quadratic", "cubic", "clothoid"};
const char* const kPathRouteNames[] = {"none", "road", "flow", "trail"};
// 路肩の側 / 形。graph::RoadShoulderSide / graph::RoadShoulderShape の並びと一致させること。
const char* const kShoulderSideNames[] = {"both", "left", "right"};
const char* const kShoulderShapeNames[] = {"slope", "section"};
// 車線の線のキー。graph::RoadMarkingSettings::lines の並びと一致させること。
const char* const kLineNames[] = {"center", "edge", "lane"};

// ノードカタログ（NodeCatalog）を作る間だけ、EnumName に渡った名前の表を記録する。
// 書いた値（chosen）と既定値の JSON の文字列を突き合わせて、どのキーがどの選択肢を取るかを出す。
struct RecordedEnum {
    std::vector<std::string> names;
    std::string chosen;
    bool set = false;  // 選択肢の部分集合を配列で書く（channels）
};
std::vector<RecordedEnum>* g_enumRecorder = nullptr;

template <size_t N>
const char* EnumName(const char* const (&names)[N], uint32_t value) {
    const char* chosen = (value < N) ? names[value] : names[0];
    if (g_enumRecorder != nullptr) g_enumRecorder->push_back({{std::begin(names), std::end(names)}, chosen});
    return chosen;
}

template <size_t N>
uint32_t EnumValue(const char* const (&names)[N], const json& node, const char* key,
                   uint32_t fallback) {
    const json* member = FindMember(node, key);
    if (member == nullptr || !member->is_string()) {
        return fallback;
    }
    const std::string text = member->get<std::string>();
    for (uint32_t i = 0; i < N; ++i) {
        if (text == names[i]) {
            return i;
        }
    }
    return fallback;
}

// --- テクスチャ参照 -------------------------------------------------------
//
// 参照の書き方は用途で変わる。
//   プロジェクト:   textures 配列の通し番号
//   マテリアル単体: 画像ファイルへの相対パス
// どちらも「参照が無い」は null で表す。

using TextureWriter = std::function<json(compositor::TextureId)>;
using TextureReader = std::function<compositor::TextureId(const json&)>;
// マテリアルグラフのファイルへの参照。シーンと単体ファイルでは相対パス、共有アセットでは ID とパスの組。
using GraphWriter = std::function<json(const fs::path&)>;

json WriteMapSlot(const compositor::MapSlot& slot, const TextureWriter& writeTexture) {
    json node;
    node["texture"] = writeTexture(slot.texture);
    node["channel"] = EnumName(kTextureChannelNames, static_cast<uint32_t>(slot.channel));
    return node;
}

compositor::MapSlot ReadMapSlot(const json& node, const char* key,
                                const TextureReader& readTexture) {
    compositor::MapSlot slot;
    const json* member = FindMember(node, key);
    if (member == nullptr || !member->is_object()) {
        return slot;
    }
    const json* texture = FindMember(*member, "texture");
    slot.texture = (texture != nullptr) ? readTexture(*texture) : compositor::kNoTexture;
    slot.channel = static_cast<compositor::TextureChannel>(
        EnumValue(kTextureChannelNames, *member, "channel", 0));
    return slot;
}

// --- ノイズ ---------------------------------------------------------------

json WriteNoise(const compositor::NoiseParams& noise) {
    json node;
    node["type"] = EnumName(kNoiseTypeNames, static_cast<uint32_t>(noise.type));
    node["scale"] = noise.scale;
    node["amount"] = noise.amount;
    node["octaves"] = noise.octaves;
    node["offset"] = noise.offset;
    return node;
}

compositor::NoiseParams ReadNoise(const json& node, const char* key,
                                  const compositor::NoiseParams& fallback) {
    const json* member = FindMember(node, key);
    if (member == nullptr || !member->is_object()) {
        return fallback;
    }
    compositor::NoiseParams noise;
    noise.type = static_cast<compositor::NoiseType>(
        EnumValue(kNoiseTypeNames, *member, "type", static_cast<uint32_t>(fallback.type)));
    noise.scale = ReadFloat(*member, "scale", fallback.scale);
    noise.amount = ReadFloat(*member, "amount", fallback.amount);
    noise.octaves = ReadInt(*member, "octaves", fallback.octaves);
    noise.offset = ReadFloat(*member, "offset", fallback.offset);
    return noise;
}

// --- モデル ---------------------------------------------------------------
//
// LOD の切り替えの画面サイズ。未設定（空）のときは書かず、読み手は既定値を使う。
void WriteModelLodScreenSizes(const renderer::ModelAsset& asset, json& node) {
    if (!asset.lodScreenSizes.empty()) node["lodScreenSizes"] = asset.lodScreenSizes;
}
// 植生グラフから作るときの株の番号。FBX では書かない。形状を読む前に呼ぶ（LoadModel が使う）。
void WriteModelVariant(const renderer::ModelAsset& asset, json& node) {
    if (renderer::IsVegetationSource(asset.path)) node["variant"] = asset.sourceVariant;
}
void ReadModelVariant(const json& node, renderer::ModelAsset& asset) {
    asset.sourceVariant = std::clamp(ReadInt(node, "variant", 1), 1, vegetation::kMaxVariants);
}
// 建物グラフのスロット名。materials と同じ並び。スロットはグラフの編集で並びが変わるので、番号ではなく名前で合わせる。
void WriteModelSlots(const renderer::ModelAsset& asset, json& node) {
    if (renderer::IsBuildingSource(asset.path)) node["slots"] = asset.materialSlots;
}
// 形状とマテリアルを読んだ後に呼ぶ。名前の無いファイルは、並びで対応しているものとして読む。
void ReadModelSlots(const json& node, renderer::ModelAsset& asset) {
    if (!renderer::IsBuildingSource(asset.path)) return;
    if (const json* slots = FindMember(node, "slots"); slots && slots->is_array()) {
        asset.materialSlots.clear();
        for (const auto& slot : *slots) asset.materialSlots.push_back(slot.is_string() ? slot.get<std::string>() : std::string{});
    }
    renderer::MatchMaterialSlots(asset);
}
// インポスター。画像のパスの書き方は file に任せる（文書では相対パス、.tgmodel では参照）。
// 既定の設定で焼いていなければ書かない。
using ImpostorFileWriter = std::function<json(const fs::path&)>;
using ImpostorFileReader = std::function<fs::path(const json&)>;
json WriteImpostorSettings(const renderer::ImpostorSettings& settings) {
    return {{"frames", settings.frames}, {"frameSize", settings.frameSize}, {"fullSphere", settings.fullSphere}};
}
renderer::ImpostorSettings ReadImpostorSettings(const json& node) {
    const renderer::ImpostorSettings defaults;
    renderer::ImpostorSettings settings;
    settings.frames = static_cast<uint32_t>(std::clamp(ReadInt(node, "frames", int(defaults.frames)), 2, 32));
    settings.frameSize = static_cast<uint32_t>(std::clamp(ReadInt(node, "frameSize", int(defaults.frameSize)), 32, 2048));
    settings.fullSphere = ReadBool(node, "fullSphere", defaults.fullSphere);
    return settings;
}
void WriteModelImpostor(const renderer::ModelAsset& asset, json& node, const ImpostorFileWriter& file) {
    const auto& impostor = asset.impostor;
    if (!impostor.baked && impostor.settings == renderer::ImpostorSettings{}) return;
    json value = WriteImpostorSettings(impostor.settings);
    if (impostor.baked) {
        json baked = WriteImpostorSettings(impostor.bakedSettings);
        baked["center"] = WriteFloat3(impostor.center);
        baked["radius"] = impostor.radius;
        baked["color"] = file(impostor.colorPath);
        baked["normal"] = file(impostor.normalPath);
        if (!impostor.variationPath.empty()) baked["variation"] = file(impostor.variationPath);
        value["baked"] = std::move(baked);
    }
    node["impostor"] = std::move(value);
}
void ReadModelImpostor(const json& node, renderer::ModelAsset& asset, const ImpostorFileReader& file) {
    asset.impostor = {};
    const json* value = FindMember(node, "impostor");
    if (value == nullptr || !value->is_object()) return;
    asset.impostor.settings = ReadImpostorSettings(*value);
    const json* baked = FindMember(*value, "baked");
    if (baked == nullptr || !baked->is_object()) return;
    const json* color = FindMember(*baked, "color");
    const json* normal = FindMember(*baked, "normal");
    // 画像の参照が切れていれば焼いていない扱い（作り直せばよい）。
    const auto colorPath = color ? file(*color) : fs::path{};
    const auto normalPath = normal ? file(*normal) : fs::path{};
    const float radius = ReadFloat(*baked, "radius", 0.0f);
    if (colorPath.empty() || normalPath.empty() || !(radius > 0.0f)) return;
    auto& impostor = asset.impostor;
    impostor.baked = true;
    impostor.bakedSettings = ReadImpostorSettings(*baked);
    impostor.center = ReadFloat3(*baked, "center", {});
    impostor.radius = radius;
    impostor.colorPath = colorPath;
    impostor.normalPath = normalPath;
    // 色むらの重みは後から足したので、無くても焼いた扱いのまま（作り直せば付く）。
    if (const json* variation = FindMember(*baked, "variation")) impostor.variationPath = file(*variation);
}
// 文書の中の文字列のパス（絶対、または base からの相対）。
fs::path ImpostorPathFromString(const json& value, const fs::path& base) {
    return value.is_string() && !value.get_ref<const std::string&>().empty()
               ? base / FromUtf8(value.get<std::string>())
               : fs::path{};
}
// 形状を読んだ後に呼ぶ。旧形式の切り替え距離（lodDistances、基準の画角での m）は
// モデルの寸法から画面サイズへ換算して読む（基準の画角なら同じ距離で替わる）。
void ReadModelLodScreenSizes(const json& node, renderer::ModelAsset& asset) {
    asset.lodScreenSizes.clear();
    if (const json* values = FindMember(node, "lodScreenSizes"); values != nullptr && values->is_array()) {
        for (const json& value : *values)
            asset.lodScreenSizes.push_back(value.is_number() ? std::clamp(value.get<float>(), 1.0e-6f, 10.0f) : 1.0f);
        return;
    }
    const json* values = FindMember(node, "lodDistances");
    if (values == nullptr || !values->is_array()) return;
    for (const json& value : *values)
        asset.lodScreenSizes.push_back(std::clamp(renderer::LodScreenSizeFromDistance(
            asset, value.is_number() ? std::clamp(value.get<float>(), 0.0f, 1.0e6f) : 0.0f), 1.0e-6f, 10.0f));
}

// --- マテリアル -----------------------------------------------------------
//
// プロジェクトへの埋め込みと .tgmat で同じ形を使う。違うのはテクスチャ参照の書き方だけ。

json WriteMaterialBody(const compositor::MaterialAsset& asset, const TextureWriter& writeTexture,
                       const GraphWriter& writeGraph) {
    if (asset.layerMaterial) { auto body = WriteLayerMaterial(*asset.layerMaterial); body["name"] = asset.name; body["_layerMaterial"] = true; return body; }
    json node;
    node["name"] = asset.name;
    node["baseColorTint"] = WriteFloat3(asset.baseColorTint);
    node["hueShift"] = asset.hueShiftDegrees;
    node["saturation"] = asset.saturation;
    node["brightness"] = asset.brightness;
    node["roughness"] = asset.roughnessValue;
    node["metallic"] = asset.metallicValue;
    node["ambientOcclusion"] = asset.ambientOcclusionValue;
    // 不透明度。キーは road-material-editor の .tgmat と同じ。旧版の alphaCutoff は書かない。
    node["blendMode"] = EnumName(kBlendModeNames, static_cast<uint32_t>(asset.blendMode));
    node["maskThreshold"] = asset.maskThreshold;
    node["opacity"] = asset.opacityValue;
    node["twoSided"] = asset.twoSided;
    // 透ける光も既定（透けない）なら書かない。
    if (asset.translucency > 0.0f) {
        node["translucency"] = asset.translucency;
        node["translucencyColor"] = WriteFloat3(asset.translucencyColor);
    }
    // 色むらは既定（何もしない）なら書かない。
    if (const auto& variation = asset.colorVariation; !variation.IsIdentity() || variation.jitter != 0.0f) {
        node["colorVariation"] = {
            {"lowHue", variation.lowHueDegrees}, {"lowSaturation", variation.lowSaturation},
            {"lowBrightness", variation.lowBrightness}, {"highHue", variation.highHueDegrees},
            {"highSaturation", variation.highSaturation}, {"highBrightness", variation.highBrightness},
            {"jitter", variation.jitter}};
    }

    // グラフを使うマテリアルのマップは焼いた結果なので書かない（法線の向きも決まっている）。
    if (!asset.graphPath.empty()) {
        node["graph"] = writeGraph(asset.graphPath);
        return node;
    }

    json maps;
    maps["baseColor"] = writeTexture(asset.baseColor);
    maps["normal"] = writeTexture(asset.normal);
    // 法線マップの規約（緑の向き）。既定は OpenGL（反転して読む）。
    node["flipNormalGreen"] = asset.flipNormalGreen;
    maps["roughness"] = WriteMapSlot(asset.roughness, writeTexture);
    maps["metallic"] = WriteMapSlot(asset.metallic, writeTexture);
    maps["ambientOcclusion"] = WriteMapSlot(asset.ambientOcclusion, writeTexture);
    maps["height"] = WriteMapSlot(asset.height, writeTexture);
    maps["opacity"] = WriteMapSlot(asset.opacity, writeTexture);
    node["maps"] = std::move(maps);
    return node;
}

void ReadMaterialBody(const json& node, compositor::MaterialAsset& asset,
                      const TextureReader& readTexture, const fs::path& baseDir) {
    asset.layerMaterial.reset();
    asset.graphPath.clear();
    if (node.contains("materials")) {
        graph::LayerMaterial layer; std::string error;
        if (ReadLayerMaterial(node, layer, error)) { asset.name = layer.name; asset.layerMaterial = std::move(layer); }
        else TG_LOG_ERROR("%s", error.c_str());
        return;
    }
    const compositor::MaterialAsset defaults;
    asset.name = ReadString(node, "name", defaults.name);
    asset.baseColorTint = ReadFloat3(node, "baseColorTint", defaults.baseColorTint);
    asset.hueShiftDegrees = ReadFloat(node, "hueShift", defaults.hueShiftDegrees);
    asset.saturation = ReadFloat(node, "saturation", defaults.saturation);
    asset.brightness = ReadFloat(node, "brightness", defaults.brightness);
    asset.roughnessValue = ReadFloat(node, "roughness", defaults.roughnessValue);
    asset.metallicValue = ReadFloat(node, "metallic", defaults.metallicValue);
    asset.ambientOcclusionValue =
        ReadFloat(node, "ambientOcclusion", defaults.ambientOcclusionValue);
    // 不透明度。blendMode が無い旧版は alphaCutoff（0 より大きければ切り抜き、値がしきい値）から読む。
    if (FindMember(node, "blendMode") != nullptr) {
        asset.blendMode = static_cast<compositor::BlendMode>(
            EnumValue(kBlendModeNames, node, "blendMode", static_cast<uint32_t>(defaults.blendMode)));
        asset.maskThreshold = std::clamp(ReadFloat(node, "maskThreshold", defaults.maskThreshold), 0.0f, 1.0f);
    } else {
        const float cutoff = std::clamp(ReadFloat(node, "alphaCutoff", 0.0f), 0.0f, 1.0f);
        asset.blendMode = cutoff > 0.0f ? compositor::BlendMode::Masked : compositor::BlendMode::Opaque;
        asset.maskThreshold = cutoff > 0.0f ? cutoff : defaults.maskThreshold;
    }
    asset.opacityValue = std::clamp(ReadFloat(node, "opacity", defaults.opacityValue), 0.0f, 1.0f);
    asset.twoSided = ReadBool(node, "twoSided", defaults.twoSided);
    asset.translucency = std::clamp(ReadFloat(node, "translucency", defaults.translucency), 0.0f, compositor::kMaxTranslucency);
    asset.translucencyColor = ReadFloat3(node, "translucencyColor", defaults.translucencyColor);
    asset.colorVariation = defaults.colorVariation;
    if (const json* variation = FindMember(node, "colorVariation"); variation && variation->is_object()) {
        auto& target = asset.colorVariation;
        const compositor::ColorVariation none;
        target.lowHueDegrees = std::clamp(ReadFloat(*variation, "lowHue", none.lowHueDegrees), -180.0f, 180.0f);
        target.lowSaturation = std::clamp(ReadFloat(*variation, "lowSaturation", none.lowSaturation), 0.0f, 2.0f);
        target.lowBrightness = std::clamp(ReadFloat(*variation, "lowBrightness", none.lowBrightness), 0.0f, 2.0f);
        target.highHueDegrees = std::clamp(ReadFloat(*variation, "highHue", none.highHueDegrees), -180.0f, 180.0f);
        target.highSaturation = std::clamp(ReadFloat(*variation, "highSaturation", none.highSaturation), 0.0f, 2.0f);
        target.highBrightness = std::clamp(ReadFloat(*variation, "highBrightness", none.highBrightness), 0.0f, 2.0f);
        target.jitter = std::clamp(ReadFloat(*variation, "jitter", none.jitter), 0.0f, 0.5f);
    }

    // 法線の規約はノード直下に書いてある。maps の無いマテリアルでも読む。
    asset.flipNormalGreen = ReadBool(node, "flipNormalGreen", defaults.flipNormalGreen);
    // マテリアルグラフ。マップは MaterialGraphs::Sync が焼いて割り当てる。
    if (const std::string graph = ReadString(node, "graph"); !graph.empty()) {
        asset.graphPath = ResolvePath(graph, baseDir);
        asset.baseColor = asset.normal = compositor::kNoTexture;
        asset.roughness = asset.metallic = asset.ambientOcclusion = asset.height = asset.opacity = {};
        return;
    }
    const json* maps = FindMember(node, "maps");
    if (maps == nullptr || !maps->is_object()) {
        return;
    }
    const json* baseColor = FindMember(*maps, "baseColor");
    asset.baseColor = (baseColor != nullptr) ? readTexture(*baseColor) : compositor::kNoTexture;
    const json* normal = FindMember(*maps, "normal");
    asset.normal = (normal != nullptr) ? readTexture(*normal) : compositor::kNoTexture;
    asset.roughness = ReadMapSlot(*maps, "roughness", readTexture);
    asset.metallic = ReadMapSlot(*maps, "metallic", readTexture);
    asset.ambientOcclusion = ReadMapSlot(*maps, "ambientOcclusion", readTexture);
    asset.height = ReadMapSlot(*maps, "height", readTexture);
    asset.opacity = ReadMapSlot(*maps, "opacity", readTexture);
}

// --- レイヤー -------------------------------------------------------------

json WriteChannelMask(uint32_t channelMask) {
    if (g_enumRecorder != nullptr) {
        g_enumRecorder->push_back({{std::begin(kChannelNames), std::end(kChannelNames)}, "", true});
    }
    json channels = json::array();
    for (uint32_t i = 0; i < static_cast<uint32_t>(compositor::Channel::Count); ++i) {
        if ((channelMask & (1u << i)) != 0) {
            channels.push_back(kChannelNames[i]);
        }
    }
    return channels;
}

uint32_t ReadChannelMask(const json& node, const char* key, uint32_t fallback) {
    const json* member = FindMember(node, key);
    if (member == nullptr || !member->is_array()) {
        return fallback;
    }
    uint32_t mask = 0;
    for (const json& element : *member) {
        if (!element.is_string()) {
            continue;
        }
        const std::string text = element.get<std::string>();
        for (uint32_t i = 0; i < static_cast<uint32_t>(compositor::Channel::Count); ++i) {
            if (text == kChannelNames[i]) {
                mask |= (1u << i);
            }
        }
    }
    return mask;
}

json WriteFlowline(const compositor::FlowlineParams& params) {
    json value;
    value["scatteringMode"] = params.scatteringMode;
    value["numberOfFlows"] = params.numberOfFlows;
    value["density"] = params.density;
    value["lengthMeters"] = params.lengthMeters;
    value["friction"] = params.friction;
    value["reflectVelocity"] = params.reflectVelocity;
    value["reflectionAmount"] = params.reflectionAmount;
    value["allowPooling"] = params.allowPooling;
    value["strength"] = params.strength;
    value["volume"] = params.volume;
    value["talusAngle"] = params.talusAngle;
    value["talusFalloff"] = params.talusFalloff;
    value["clampSource"] = params.clampSource;
    value["showOutflow"] = params.showOutflow;
    value["normalize"] = params.normalize;
    return value;
}

compositor::FlowlineParams ReadFlowline(const json& parent) {
    compositor::FlowlineParams params;
    const auto* value = FindMember(parent, "flowline");
    if (!value || !value->is_object()) return params;
    params.scatteringMode = std::clamp(ReadInt(*value, "scatteringMode", params.scatteringMode), 0, 1);
    params.numberOfFlows = std::clamp(ReadInt(*value, "numberOfFlows", params.numberOfFlows), 1, 1000000);
    params.density = std::clamp(ReadFloat(*value, "density", params.density), 0.0f, 1.0f);
    params.lengthMeters = std::clamp(ReadFloat(*value, "lengthMeters", params.lengthMeters), 0.0f, 1024.0f);
    params.friction = std::clamp(ReadFloat(*value, "friction", params.friction), 0.01f, 1.0f);
    params.reflectVelocity = ReadBool(*value, "reflectVelocity", params.reflectVelocity);
    params.reflectionAmount = std::clamp(ReadFloat(*value, "reflectionAmount", params.reflectionAmount), 0.0f, 1.0f);
    params.allowPooling = ReadBool(*value, "allowPooling", params.allowPooling);
    params.strength = std::clamp(ReadFloat(*value, "strength", params.strength), 0.0f, 1.0f);
    params.volume = std::clamp(ReadFloat(*value, "volume", params.volume), 0.0f, 1.0f);
    params.talusAngle = std::clamp(ReadFloat(*value, "talusAngle", params.talusAngle), 0.0f, 90.0f);
    params.talusFalloff = std::clamp(ReadFloat(*value, "talusFalloff", params.talusFalloff), 0.0f, 90.0f);
    params.clampSource = ReadBool(*value, "clampSource", params.clampSource);
    params.showOutflow = ReadBool(*value, "showOutflow", params.showOutflow);
    params.normalize = ReadBool(*value, "normalize", params.normalize);
    return params;
}

json WriteFluvial(const compositor::FluvialParams& fluvial) {
    json node;
    node["curve"] = EnumName(kFluvialCurveNames, static_cast<uint32_t>(fluvial.curve));
    node["threshold"] = fluvial.threshold;
    node["gamma"] = fluvial.gamma;
    node["softness"] = fluvial.softness;
    node["edgePower"] = fluvial.edgePower;
    node["detail"] = fluvial.detailMeters;
    node["concentration"] = fluvial.concentration;
    node["resolution"] = fluvial.resolution;
    return node;
}

json WriteWind(const compositor::WindParams& wind) {
    json node;
    node["direction"] = wind.directionDegrees;
    node["speed"] = wind.speedMetersPerSecond;
    node["height"] = wind.heightMeters;
    node["resolution"] = wind.resolution;
    node["layers"] = wind.layers;
    node["iterations"] = wind.iterations;
    node["spindriftThreshold"] = wind.spindriftThreshold;
    node["spindriftRange"] = wind.spindriftRange;
    node["leeSlope"] = wind.leeSlope;
    return node;
}

compositor::WindParams ReadWind(const json& parent, const char* key) {
    const compositor::WindParams defaults;
    const json* node = FindMember(parent, key);
    if (node == nullptr || !node->is_object()) {
        return defaults;
    }
    compositor::WindParams wind;
    wind.directionDegrees = ReadFloat(*node, "direction", defaults.directionDegrees);
    wind.speedMetersPerSecond = ReadFloat(*node, "speed", defaults.speedMetersPerSecond);
    wind.heightMeters = ReadFloat(*node, "height", defaults.heightMeters);
    wind.resolution = static_cast<uint32_t>(std::clamp(ReadInt(*node, "resolution", static_cast<int>(defaults.resolution)), 32, 512));
    wind.layers = static_cast<uint32_t>(std::clamp(ReadInt(*node, "layers", static_cast<int>(defaults.layers)), 4, 128));
    wind.iterations = std::clamp(ReadInt(*node, "iterations", defaults.iterations), 2, 512);
    wind.spindriftThreshold = ReadFloat(*node, "spindriftThreshold", defaults.spindriftThreshold);
    wind.spindriftRange = ReadFloat(*node, "spindriftRange", defaults.spindriftRange);
    wind.leeSlope = ReadFloat(*node, "leeSlope", defaults.leeSlope);
    return wind;
}

compositor::FluvialParams ReadFluvial(const json& parent, const char* key) {
    const compositor::FluvialParams defaults;
    const json* node = FindMember(parent, key);
    if (node == nullptr || !node->is_object()) {
        return defaults;
    }
    compositor::FluvialParams fluvial;
    fluvial.curve = static_cast<compositor::FluvialCurve>(
        EnumValue(kFluvialCurveNames, *node, "curve", static_cast<uint32_t>(defaults.curve)));
    fluvial.threshold = ReadFloat(*node, "threshold", defaults.threshold);
    fluvial.gamma = ReadFloat(*node, "gamma", defaults.gamma);
    fluvial.softness = ReadFloat(*node, "softness", defaults.softness);
    fluvial.edgePower = ReadFloat(*node, "edgePower", defaults.edgePower);
    fluvial.detailMeters = ReadFloat(*node, "detail", defaults.detailMeters);
    fluvial.concentration = ReadFloat(*node, "concentration", defaults.concentration);
    fluvial.resolution =
        static_cast<uint32_t>(ReadInt(*node, "resolution", static_cast<int>(defaults.resolution)));
    return fluvial;
}

json WriteHeightMask(const compositor::HeightParams& height) {
    json node;
    node["fullRange"] = height.useFullRange;
    node["min"] = height.minMeters;
    node["max"] = height.maxMeters;
    node["feather"] = height.featherMeters;
    node["gamma"] = height.gamma;
    node["invert"] = height.invert;
    return node;
}

compositor::HeightParams ReadHeightMask(const json& parent, const char* key) {
    const compositor::HeightParams defaults;
    const json* node = FindMember(parent, key);
    if (node == nullptr || !node->is_object()) {
        return defaults;
    }
    compositor::HeightParams height;
    height.useFullRange = ReadBool(*node, "fullRange", defaults.useFullRange);
    height.minMeters = ReadFloat(*node, "min", defaults.minMeters);
    height.maxMeters = ReadFloat(*node, "max", defaults.maxMeters);
    height.featherMeters = ReadFloat(*node, "feather", defaults.featherMeters);
    height.gamma = ReadFloat(*node, "gamma", defaults.gamma);
    height.invert = ReadBool(*node, "invert", defaults.invert);
    return height;
}

json WriteSlope(const compositor::SlopeParams& slope) {
    json node;
    node["detail"] = slope.detailMeters;
    node["min"] = slope.minDegrees;
    node["max"] = slope.maxDegrees;
    node["gamma"] = slope.gamma;
    node["invert"] = slope.invert;
    return node;
}

json WriteCurvature(const compositor::CurvatureParams& curvature) {
    json node;
    node["mode"] = EnumName(kCurvatureModeNames, static_cast<uint32_t>(curvature.mode));
    node["detail"] = curvature.detailMeters;
    node["sensitivity"] = curvature.sensitivityMeters;
    node["threshold"] = curvature.threshold;
    node["gamma"] = curvature.gamma;
    return node;
}

compositor::CurvatureParams ReadCurvature(const json& parent, const char* key) {
    const compositor::CurvatureParams defaults;
    const json* node = FindMember(parent, key);
    if (node == nullptr || !node->is_object()) {
        return defaults;
    }
    compositor::CurvatureParams curvature;
    curvature.mode = static_cast<compositor::CurvatureMode>(
        EnumValue(kCurvatureModeNames, *node, "mode", static_cast<uint32_t>(defaults.mode)));
    curvature.detailMeters = ReadFloat(*node, "detail", defaults.detailMeters);
    curvature.sensitivityMeters = ReadFloat(*node, "sensitivity", defaults.sensitivityMeters);
    curvature.threshold = ReadFloat(*node, "threshold", defaults.threshold);
    curvature.gamma = ReadFloat(*node, "gamma", defaults.gamma);
    return curvature;
}

compositor::SlopeParams ReadSlope(const json& parent, const char* key) {
    const compositor::SlopeParams defaults;
    const json* node = FindMember(parent, key);
    if (node == nullptr || !node->is_object()) {
        return defaults;
    }
    compositor::SlopeParams slope;
    slope.detailMeters = ReadFloat(*node, "detail", defaults.detailMeters);
    slope.minDegrees = ReadFloat(*node, "min", defaults.minDegrees);
    slope.maxDegrees = ReadFloat(*node, "max", defaults.maxDegrees);
    slope.gamma = ReadFloat(*node, "gamma", defaults.gamma);
    slope.invert = ReadBool(*node, "invert", defaults.invert);
    return slope;
}

json WriteLevels(const compositor::LevelsParams& levels) {
    json node;
    node["black"] = levels.blackPoint;
    node["white"] = levels.whitePoint;
    node["gamma"] = levels.gamma;
    node["invert"] = levels.invert;
    return node;
}

compositor::LevelsParams ReadLevels(const json& parent, const char* key) {
    const compositor::LevelsParams defaults;
    const json* node = FindMember(parent, key);
    if (node == nullptr || !node->is_object()) {
        return defaults;
    }
    compositor::LevelsParams levels;
    levels.blackPoint = ReadFloat(*node, "black", defaults.blackPoint);
    levels.whitePoint = ReadFloat(*node, "white", defaults.whitePoint);
    levels.gamma = ReadFloat(*node, "gamma", defaults.gamma);
    levels.invert = ReadBool(*node, "invert", defaults.invert);
    return levels;
}

json WriteMaskBlur(const compositor::MaskBlurParams& blur) {
    json node = json::object();
    node["radius"] = blur.radiusMeters;
    node["strength"] = blur.strength;
    node["iterations"] = blur.iterations;
    return node;
}

compositor::MaskBlurParams ReadMaskBlur(const json& parent, const char* key) {
    const compositor::MaskBlurParams defaults;
    const json* node = FindMember(parent, key);
    if (node == nullptr || !node->is_object()) {
        return defaults;
    }
    compositor::MaskBlurParams blur;
    blur.radiusMeters = ReadFloat(*node, "radius", defaults.radiusMeters);
    blur.strength = ReadFloat(*node, "strength", defaults.strength);
    blur.iterations = ReadInt(*node, "iterations", defaults.iterations);
    return blur;
}

json WriteBlend(const compositor::BlendParams& blend) {
    json node;
    node["mode"] = EnumName(kMaskBlendModeNames, static_cast<uint32_t>(blend.mode));
    node["intensity"] = blend.intensity;
    return node;
}

compositor::BlendParams ReadBlend(const json& parent, const char* key) {
    const compositor::BlendParams defaults;
    const json* node = FindMember(parent, key);
    if (node == nullptr || !node->is_object()) {
        return defaults;
    }
    compositor::BlendParams blend;
    blend.mode = static_cast<compositor::MaskBlendMode>(
        EnumValue(kMaskBlendModeNames, *node, "mode", static_cast<uint32_t>(defaults.mode)));
    blend.intensity = ReadFloat(*node, "intensity", defaults.intensity);
    return blend;
}

json WritePathMask(const compositor::PathMaskParams& params) {
    json node;
    node["gamma"] = params.gamma;
    node["invert"] = params.invert;
    return node;
}

json WriteMeshMask(const compositor::MeshMaskParams& params) {
    json node;
    node["margin"] = params.marginMeters;
    node["feather"] = params.featherMeters;
    node["gamma"] = params.gamma;
    node["invert"] = params.invert;
    return node;
}

compositor::MeshMaskParams ReadMeshMask(const json& parent, const char* key) {
    const compositor::MeshMaskParams defaults;
    const json* node = FindMember(parent, key);
    if (node == nullptr || !node->is_object()) {
        return defaults;
    }
    compositor::MeshMaskParams params;
    params.marginMeters = ReadFloat(*node, "margin", defaults.marginMeters);
    params.featherMeters = ReadFloat(*node, "feather", defaults.featherMeters);
    params.gamma = ReadFloat(*node, "gamma", defaults.gamma);
    params.invert = ReadBool(*node, "invert", defaults.invert);
    return params;
}

compositor::PathMaskParams ReadPathMask(const json& parent, const char* key) {
    const compositor::PathMaskParams defaults;
    const json* node = FindMember(parent, key);
    if (node == nullptr || !node->is_object()) {
        return defaults;
    }
    compositor::PathMaskParams params;
    params.gamma = ReadFloat(*node, "gamma", defaults.gamma);
    params.invert = ReadBool(*node, "invert", defaults.invert);
    return params;
}

json WriteAreaMask(const compositor::AreaMaskParams& params) {
    json node;
    node["feather"] = params.featherMeters;
    node["offset"] = params.offsetMeters;
    node["gamma"] = params.gamma;
    node["invert"] = params.invert;
    return node;
}

compositor::AreaMaskParams ReadAreaMask(const json& parent, const char* key) {
    const compositor::AreaMaskParams defaults;
    const json* node = FindMember(parent, key);
    if (node == nullptr || !node->is_object()) {
        return defaults;
    }
    compositor::AreaMaskParams params;
    params.featherMeters = ReadFloat(*node, "feather", defaults.featherMeters);
    params.offsetMeters = ReadFloat(*node, "offset", defaults.offsetMeters);
    params.gamma = ReadFloat(*node, "gamma", defaults.gamma);
    params.invert = ReadBool(*node, "invert", defaults.invert);
    return params;
}

// パス（Path ノード）。点とエッジをそのまま書く。座標は正規化 UV、寸法は m。
json WritePath(const graph::PathSettings& path) {
    json node;
    json points = json::array();
    for (const graph::PathPoint& point : path.points) {
        json item;
        item["id"] = point.id;
        item["u"] = point.u;
        item["v"] = point.v;
        item["width"] = point.widthMeters;
        item["feather"] = point.featherMeters;
        item["intensity"] = point.intensity;
        item["heightOffset"] = point.heightOffsetMeters;
        points.push_back(std::move(item));
    }
    node["points"] = std::move(points);
    json edges = json::array();
    for (const graph::PathEdge& edge : path.edges) {
        json item;
        item["id"] = edge.id;
        item["from"] = edge.from;
        item["to"] = edge.to;
        item["curve"] = EnumName(kPathCurveNames, static_cast<uint32_t>(edge.curve));
        item["rounding"] = edge.rounding;
        item["clothoidRatio"] = edge.clothoidRatio;
        // 幅の上書き。切っているときは書かない（点の値を使う）。
        if (edge.overrideValues) {
            item["overrideValues"] = true;
            item["width"] = edge.widthMeters;
            item["feather"] = edge.featherMeters;
            item["intensity"] = edge.intensity;
        }
        if (edge.meanderMeters > 0.0f) {
            item["meander"] = edge.meanderMeters;
            item["meanderWavelength"] = edge.meanderWavelengthMeters;
        }
        // 経路探索。内部点は導出したものだが保存する（地形を評価しないと作れないため）。
        if (edge.route != graph::PathRoute::None) {
            item["route"] = EnumName(kPathRouteNames, static_cast<uint32_t>(edge.route));
            item["maxGrade"] = edge.maxGradePercent;
            if (edge.route == graph::PathRoute::Trail) {
                item["ridgeWeight"] = edge.ridgeWeight;
                item["avoidWeight"] = edge.avoidWeight;
            }
            if (edge.routed) {
                item["routedFrom"] = json::array({edge.routedFromU, edge.routedFromV});
                item["routedTo"] = json::array({edge.routedToU, edge.routedToV});
                json waypoints = json::array();
                for (const graph::PathRouteWaypoint& waypoint : edge.waypoints) {
                    waypoints.push_back(waypoint.u);
                    waypoints.push_back(waypoint.v);
                }
                item["waypoints"] = std::move(waypoints);
            }
        }
        edges.push_back(std::move(item));
    }
    node["edges"] = std::move(edges);
    node["defaultWidth"] = path.defaultWidthMeters;
    node["defaultFeather"] = path.defaultFeatherMeters;
    node["defaultIntensity"] = path.defaultIntensity;
    node["nextId"] = path.nextId;
    return node;
}

graph::PathSettings ReadPath(const json& parent, const char* key) {
    graph::PathSettings path;
    const json* node = FindMember(parent, key);
    if (node == nullptr || !node->is_object()) {
        return path;
    }
    const graph::PathSettings defaults;
    path.defaultWidthMeters = ReadFloat(*node, "defaultWidth", defaults.defaultWidthMeters);
    path.defaultFeatherMeters = ReadFloat(*node, "defaultFeather", defaults.defaultFeatherMeters);
    path.defaultIntensity = ReadFloat(*node, "defaultIntensity", defaults.defaultIntensity);
    graph::PathElementId maxId = 0;
    if (const json* points = FindMember(*node, "points"); points != nullptr && points->is_array()) {
        for (const json& item : *points) {
            if (!item.is_object()) {
                continue;
            }
            graph::PathPoint point;
            point.id = ReadInt(item, "id", 0);
            if (point.id <= 0) {
                continue;
            }
            point.u = std::clamp(ReadFloat(item, "u", 0.5f), 0.0f, 1.0f);
            point.v = std::clamp(ReadFloat(item, "v", 0.5f), 0.0f, 1.0f);
            point.widthMeters = ReadFloat(item, "width", path.defaultWidthMeters);
            point.featherMeters = ReadFloat(item, "feather", path.defaultFeatherMeters);
            point.intensity = ReadFloat(item, "intensity", path.defaultIntensity);
            point.heightOffsetMeters = ReadFloat(item, "heightOffset", 0.0f);
            maxId = std::max(maxId, point.id);
            path.points.push_back(point);
        }
    }
    if (const json* edges = FindMember(*node, "edges"); edges != nullptr && edges->is_array()) {
        for (const json& item : *edges) {
            if (!item.is_object()) {
                continue;
            }
            graph::PathEdge edge;
            edge.id = ReadInt(item, "id", 0);
            edge.from = ReadInt(item, "from", 0);
            edge.to = ReadInt(item, "to", 0);
            edge.curve = static_cast<graph::PathCurve>(EnumValue(
                kPathCurveNames, item, "curve", static_cast<uint32_t>(graph::PathCurve::Line)));
            edge.rounding = std::clamp(ReadFloat(item, "rounding", 1.0f), 0.0f, 1.0f);
            edge.clothoidRatio = std::clamp(ReadFloat(item, "clothoidRatio", 0.5f), 0.0f, 1.0f);
            if (const json* override = FindMember(item, "overrideValues");
                override != nullptr && override->is_boolean() && override->get<bool>()) {
                edge.overrideValues = true;
                edge.widthMeters = ReadFloat(item, "width", path.defaultWidthMeters);
                edge.featherMeters = ReadFloat(item, "feather", path.defaultFeatherMeters);
                edge.intensity = ReadFloat(item, "intensity", path.defaultIntensity);
            }
            edge.meanderMeters = std::clamp(ReadFloat(item, "meander", 0.0f), 0.0f, 100.0f);
            edge.meanderWavelengthMeters =
                std::clamp(ReadFloat(item, "meanderWavelength", 20.0f), 1.0f, 1000.0f);
            edge.route = static_cast<graph::PathRoute>(EnumValue(
                kPathRouteNames, item, "route", static_cast<uint32_t>(graph::PathRoute::None)));
            edge.maxGradePercent = std::clamp(ReadFloat(item, "maxGrade", 10.0f), 0.1f, 100.0f);
            edge.ridgeWeight = std::clamp(ReadFloat(item, "ridgeWeight", 1.0f), 0.0f, 10.0f);
            edge.avoidWeight = std::clamp(ReadFloat(item, "avoidWeight", 4.0f), 0.0f, 100.0f);
            // 内部点は「計算時の両端」が揃っているときだけ生かす。
            const json* routedFrom = FindMember(item, "routedFrom");
            const json* routedTo = FindMember(item, "routedTo");
            const json* waypoints = FindMember(item, "waypoints");
            const auto isPair = [](const json* value) {
                return value != nullptr && value->is_array() && value->size() == 2 &&
                       (*value)[0].is_number() && (*value)[1].is_number();
            };
            if (edge.route != graph::PathRoute::None && isPair(routedFrom) && isPair(routedTo)) {
                edge.routed = true;
                edge.routedFromU = (*routedFrom)[0].get<float>();
                edge.routedFromV = (*routedFrom)[1].get<float>();
                edge.routedToU = (*routedTo)[0].get<float>();
                edge.routedToV = (*routedTo)[1].get<float>();
                if (waypoints != nullptr && waypoints->is_array()) {
                    for (size_t i = 0; i + 1 < waypoints->size(); i += 2) {
                        const json& u = (*waypoints)[i];
                        const json& v = (*waypoints)[i + 1];
                        if (!u.is_number() || !v.is_number()) {
                            continue;
                        }
                        edge.waypoints.push_back({std::clamp(u.get<float>(), 0.0f, 1.0f),
                                                  std::clamp(v.get<float>(), 0.0f, 1.0f)});
                    }
                }
            }
            // 端点が無い / 自分へ戻るエッジは捨てる（壊れたファイルの安全網）。
            if (edge.id <= 0 || edge.from == edge.to || path.FindPoint(edge.from) == nullptr ||
                path.FindPoint(edge.to) == nullptr) {
                continue;
            }
            maxId = std::max(maxId, edge.id);
            path.edges.push_back(edge);
        }
    }
    path.nextId = std::max(ReadInt(*node, "nextId", 1), maxId + 1);
    return path;
}

// Road Path の縦断とバンク角。平面の点とエッジは "path"（WritePath）に書き、ここは "roadProfile"。
// キーは road-material-editor の Path の道路線形に合わせてある。
json WriteRoadProfile(const graph::RoadPathSettings& road) {
    json node;
    json vertical = json::array();
    for (const graph::RoadVerticalPoint& point : road.verticalPoints) {
        vertical.push_back({{"id", point.id}, {"u", point.u}, {"vcl", point.vclMeters},
                            {"offset", point.offsetMeters}});
    }
    node["verticalPoints"] = std::move(vertical);
    json bank = json::array();
    for (const graph::RoadBankPoint& point : road.bankPoints) {
        json item{{"id", point.id}, {"u", point.u}, {"designSpeed", point.designSpeedKmh}};
        if (point.manual) {
            item["manual"] = true;
            item["angle"] = point.angleDegrees;
        }
        bank.push_back(std::move(item));
    }
    node["bankPoints"] = std::move(bank);
    node["bankEnabled"] = road.bankEnabled;
    node["designSpeed"] = road.designSpeedKmh;
    node["friction"] = road.frictionCoefficient;
    node["smoothBank"] = road.smoothBank;
    node["bankSmoothDistance"] = road.bankSmoothMeters;
    return node;
}

graph::RoadPathSettings ReadRoadPath(const json& item) {
    graph::RoadPathSettings road;
    road.path = ReadPath(item, "path");
    if (FindMember(item, "path") == nullptr) {
        road.path.defaultWidthMeters = graph::kRoadDefaultWidthMeters;
        road.path.defaultFeatherMeters = graph::kRoadDefaultFeatherMeters;
    }
    const json* node = FindMember(item, "roadProfile");
    if (node == nullptr || !node->is_object()) {
        return road;
    }
    const graph::RoadPathSettings defaults;
    graph::PathElementId maxId = 0;
    if (const json* points = FindMember(*node, "verticalPoints"); points != nullptr && points->is_array()) {
        for (const json& value : *points) {
            if (!value.is_object()) continue;
            graph::RoadVerticalPoint point;
            point.id = ReadInt(value, "id", 0);
            if (point.id <= 0) continue;
            point.u = std::clamp(ReadFloat(value, "u", 0.0f), 0.0f, 1.0f);
            point.vclMeters = std::max(0.0f, ReadFloat(value, "vcl", point.vclMeters));
            point.offsetMeters = ReadFloat(value, "offset", 0.0f);
            maxId = std::max(maxId, point.id);
            road.verticalPoints.push_back(point);
        }
    }
    if (const json* points = FindMember(*node, "bankPoints"); points != nullptr && points->is_array()) {
        for (const json& value : *points) {
            if (!value.is_object()) continue;
            graph::RoadBankPoint point;
            point.id = ReadInt(value, "id", 0);
            if (point.id <= 0) continue;
            point.u = std::clamp(ReadFloat(value, "u", 0.0f), 0.0f, 1.0f);
            point.designSpeedKmh = std::max(0.0f, ReadFloat(value, "designSpeed", point.designSpeedKmh));
            point.manual = ReadBool(value, "manual", false);
            point.angleDegrees = std::clamp(ReadFloat(value, "angle", 0.0f), -90.0f, 90.0f);
            maxId = std::max(maxId, point.id);
            road.bankPoints.push_back(point);
        }
    }
    road.bankEnabled = ReadBool(*node, "bankEnabled", defaults.bankEnabled);
    road.designSpeedKmh = std::max(0.0f, ReadFloat(*node, "designSpeed", defaults.designSpeedKmh));
    road.frictionCoefficient = std::max(0.0f, ReadFloat(*node, "friction", defaults.frictionCoefficient));
    road.smoothBank = ReadBool(*node, "smoothBank", defaults.smoothBank);
    road.bankSmoothMeters = std::max(0.0f, ReadFloat(*node, "bankSmoothDistance", defaults.bankSmoothMeters));
    // 縦断・バンクのポイントも path.nextId の番号の空間を使う。
    road.path.nextId = std::max(road.path.nextId, maxId + 1);
    return road;
}

json WriteMask(const compositor::LayerMask& mask, const TextureWriter& writeTexture,
               const std::function<json(compositor::PaintMaskId)>& writePaint) {
    json node;
    node["source"] = EnumName(kMaskSourceNames, static_cast<uint32_t>(mask.source));
    node["constant"] = mask.constant;
    node["noise"] = WriteNoise(mask.noise);
    node["derivedScale"] = mask.derivedScale;
    node["contrast"] = mask.contrast;
    node["levelsLow"] = mask.levelsLow;
    node["levelsHigh"] = mask.levelsHigh;
    node["invert"] = mask.invert;
    node["paint"] = writePaint(mask.paint);
    node["texture"] = WriteMapSlot(mask.texture, writeTexture);
    return node;
}

void ReadMask(const json& node, compositor::LayerMask& mask, const TextureReader& readTexture,
              const std::function<compositor::PaintMaskId(const json&)>& readPaint) {
    const compositor::LayerMask defaults;
    mask.source = static_cast<compositor::MaskSource>(
        EnumValue(kMaskSourceNames, node, "source", static_cast<uint32_t>(defaults.source)));
    mask.constant = ReadFloat(node, "constant", defaults.constant);
    mask.noise = ReadNoise(node, "noise", defaults.noise);
    mask.derivedScale = ReadFloat(node, "derivedScale", defaults.derivedScale);
    mask.contrast = ReadFloat(node, "contrast", defaults.contrast);
    mask.levelsLow = ReadFloat(node, "levelsLow", defaults.levelsLow);
    mask.levelsHigh = ReadFloat(node, "levelsHigh", defaults.levelsHigh);
    mask.invert = ReadBool(node, "invert", defaults.invert);
    const json* paint = FindMember(node, "paint");
    mask.paint = (paint != nullptr) ? readPaint(*paint) : compositor::kNoPaintMask;
    mask.texture = ReadMapSlot(node, "texture", readTexture);
}

json WriteLayer(const compositor::MaterialLayer& layer, const TextureWriter& writeTexture,
                const std::function<json(compositor::MaterialAssetId)>& writeMaterial,
                const std::function<json(compositor::PaintMaskId)>& writePaint) {
    json node;
    node["name"] = layer.name;
    node["enabled"] = layer.enabled;
    node["kind"] = EnumName(kLayerKindNames, static_cast<uint32_t>(layer.kind));
    node["channels"] = WriteChannelMask(layer.channelMask);
    node["material"] = writeMaterial(layer.material);

    // マテリアルを割り当てているレイヤーでは使われない値だが、
    // 「なし」へ戻したときに元の値が消えていると驚くので、そのまま持ち回る。
    node["baseColor"] = WriteFloat3(layer.baseColor);
    node["roughness"] = layer.roughness;
    node["metallic"] = layer.metallic;
    node["ambientOcclusion"] = layer.ambientOcclusion;

    json height;
    height["source"] = EnumName(kValueSourceNames, static_cast<uint32_t>(layer.heightSource));
    height["base"] = layer.heightBase;
    height["gain"] = layer.heightGain;
    height["noise"] = WriteNoise(layer.heightNoise);
    // レイヤー直結のハイトマップ（シェイプ用）。マテリアルがあれば使われない。
    height["texture"] = WriteMapSlot(layer.heightTexture, writeTexture);
    node["height"] = std::move(height);

    // 種類ごとの設定は、その種類のレイヤーだけに書く（全部書くと地形ファイルが数 MB になる）。
    // 読む側（ReadLayer）は無い節を既定値にする。
    // 堆積（堆積レイヤーだけが使う）。
    if (layer.kind == compositor::LayerKind::Sediment) {
        json sediment;
        sediment["emission"] = layer.sediment.emissionMeters;
        sediment["emissionTime"] = layer.sediment.emissionTime;
        sediment["detail"] = layer.sediment.detailMeters;
        sediment["iterations"] = layer.sediment.iterations;
        sediment["stabilization"] = layer.sediment.stabilization;
        sediment["viscosity"] = layer.sediment.viscosity;
        sediment["convertTerrain"] = layer.sediment.convertTerrain;
        sediment["resolution"] = layer.sediment.resolution;
        sediment["maskContrast"] = layer.sediment.maskContrast;
        sediment["maskThicknessMeters"] = layer.sediment.maskThicknessMeters;
        node["sediment"] = std::move(sediment);
    }

    // 崩落（崩落レイヤーだけが使う）。
    if (layer.kind == compositor::LayerKind::Crumbling) {
        json crumbling;
        crumbling["avoidPointOverlap"] = layer.crumbling.avoidPointOverlap;
        crumbling["physicsCount"] = layer.crumbling.physicsCount;
        crumbling["amount"] = layer.crumbling.amount;
        crumbling["sizeMin"] = layer.crumbling.sizeMinMeters;
        crumbling["sizeMax"] = layer.crumbling.sizeMaxMeters;
        crumbling["style"] = EnumName(kRockStyleNames, static_cast<uint32_t>(layer.crumbling.style));
        crumbling["gravity"] = layer.crumbling.gravity;
        crumbling["spread"] = layer.crumbling.spread;
        crumbling["seed"] = layer.crumbling.seed;
        node["crumbling"] = std::move(crumbling);
    }

    // 蛇行河川 / 湖 / 積雪（それぞれの種類のレイヤーだけが使う）。
    if (layer.kind == compositor::LayerKind::MeanderingRivers) {
        node["meanderingRivers"] = {
            {"iterations", layer.meanderingRivers.iterations},
            {"riverWidth", layer.meanderingRivers.riverWidth},
            {"meanderScale", layer.meanderingRivers.meanderScale},
            {"intensity", layer.meanderingRivers.intensity},
            {"heightInfluence", layer.meanderingRivers.heightInfluence},
            {"smoothing", layer.meanderingRivers.smoothing},
            {"riverDepth", layer.meanderingRivers.riverDepth},
            {"basinWidth", layer.meanderingRivers.basinWidth},
            {"basinDepth", layer.meanderingRivers.basinDepth},
            {"bankNoise", layer.meanderingRivers.bankNoise},
            {"seed", layer.meanderingRivers.seed},
            {"basinEnabled", layer.meanderingRivers.basinEnabled},
            {"flattenUphill", layer.meanderingRivers.flattenUphill}
        };
    }
    if (layer.kind == compositor::LayerKind::Lake) {
        node["lake"] = {{"optimizationSteps", layer.lake.optimizationSteps},
                        {"waterAmount", layer.lake.waterAmount},
                        {"allowOutflow", layer.lake.allowOutflow},
                        {"referenceDetailScale", layer.lake.referenceDetailScale},
                        {"areaMode", layer.lake.areaMode},
                        {"areaDepthMeters", layer.lake.areaDepthMeters}};
    }
    if (layer.kind == compositor::LayerKind::SnowCover) {
        json snowCover;
        snowCover["erodeDusting"] = layer.snowCover.erodeDusting;
        snowCover["advectionLength"] = layer.snowCover.advectionLength;
        snowCover["advectionVolume"] = layer.snowCover.advectionVolume;
        snowCover["advectionStrength"] = layer.snowCover.advectionStrength;
        snowCover["valuePreservation"] = layer.snowCover.valuePreservation;

        snowCover["deepSnow"] = layer.snowCover.deepSnow;
        snowCover["featureSize"] = layer.snowCover.featureSize;
        snowCover["settleIterations"] = layer.snowCover.settleIterations;
        snowCover["snowfallDepth"] = layer.snowCover.snowfallDepth;
        snowCover["flowVolume"] = layer.snowCover.flowVolume;
        snowCover["maxSlope"] = layer.snowCover.maxSlope;
        snowCover["melt"] = layer.snowCover.melt;
        snowCover["multigrid"] = layer.snowCover.multigrid;
        snowCover["referenceDetailScale"] = layer.snowCover.referenceDetailScale;
        snowCover["snowLine"] = layer.snowCover.snowLine;
        snowCover["snowLineStrength"] = layer.snowCover.snowLineStrength;
        snowCover["snowLineHeight"] = layer.snowCover.snowLineHeight;
        snowCover["snowLineFalloff"] = layer.snowCover.snowLineFalloff;
        snowCover["wind"] = layer.snowCover.wind;
        snowCover["windX"] = layer.snowCover.windX;
        snowCover["windY"] = layer.snowCover.windY;
        snowCover["windZ"] = layer.snowCover.windZ;
        snowCover["windStrength"] = layer.snowCover.windStrength;
        snowCover["blurWind"] = layer.snowCover.blurWind;
        snowCover["windBlurRadius"] = layer.snowCover.windBlurRadius;
        snowCover["dusting"] = layer.snowCover.dusting;
        snowCover["dustingIntensity"] = layer.snowCover.dustingIntensity;
        snowCover["slipoffAngle"] = layer.snowCover.slipoffAngle;
        snowCover["slipoffFalloff"] = layer.snowCover.slipoffFalloff;
        snowCover["curvatureInfluence"] = layer.snowCover.curvatureInfluence;
        snowCover["noise"] = layer.snowCover.noise;
        snowCover["noiseStrength"] = layer.snowCover.noiseStrength;
        snowCover["noiseScale"] = layer.snowCover.noiseScale;
        snowCover["noiseRoughness"] = layer.snowCover.noiseRoughness;
        snowCover["noiseOctaves"] = layer.snowCover.noiseOctaves;
        snowCover["ramp"] = json::array();
        for (int i = 0; i < std::clamp(layer.snowCover.rampCount, 2, 8); ++i) {
            const auto& point = layer.snowCover.ramp[i];
            snowCover["ramp"].push_back({{"position", point.position}, {"value", point.value},
                                          {"interpolation", point.interpolation}});
        }
        node["snowCover"] = std::move(snowCover);
    }
    if (layer.kind == compositor::LayerKind::Snow) {
        json snow;
        snow["emission"] = layer.snow.emissionMeters;
        snow["emissionTime"] = layer.snow.emissionTime;
        snow["iterations"] = layer.snow.iterations;
        snow["settlingPasses"] = layer.snow.settlingPasses;
        snow["motionSlopeDegrees"] = layer.snow.motionSlopeDegrees;
        snow["transportRate"] = layer.snow.transportRate;
        snow["surfaceSmoothing"] = layer.snow.surfaceSmoothing;
        snow["detail"] = layer.snow.detailMeters;
        snow["resolution"] = layer.snow.resolution;
        snow["maskThresholdMeters"] = layer.snow.maskThresholdMeters;
        snow["maskFeatherMeters"] = layer.snow.maskFeatherMeters;
        node["snow"] = std::move(snow);
    }

    // 河川（河川レイヤーだけが使う）。
    if (layer.kind == compositor::LayerKind::River) {
        json river;
        river["threshold"] = layer.river.threshold;
        river["detail"] = layer.river.detailMeters;
        river["concentration"] = layer.river.concentration;
        river["resolution"] = layer.river.resolution;
        river["mainWidth"] = layer.river.mainWidthMeters;
        river["minWidth"] = layer.river.minWidthMeters;
        river["widthExponent"] = layer.river.widthExponent;
        river["bedDepth"] = layer.river.bedDepthMeters;
        river["bankWidth"] = layer.river.bankWidthMeters;
        river["bankHardness"] = layer.river.bankHardness;
        river["fillWater"] = layer.river.fillWater;
        river["minSlope"] = layer.river.minSlope;
        river["shoreWidth"] = layer.river.shoreWidthMeters;
        river["shoreHeight"] = layer.river.shoreHeightMeters;
        river["shoreFeather"] = layer.river.shoreFeather;
        river["flowWaveStrength"] = layer.river.flowWaveStrength;
        river["flowWaveScale"] = layer.river.flowWaveScaleMeters;
        river["flowSpeed"] = layer.river.flowSpeed;
        river["flowFoam"] = layer.river.flowFoam;
        node["river"] = std::move(river);
    }

    // 水滴侵食（水滴侵食レイヤーだけが使う）。
    if (layer.kind == compositor::LayerKind::FluvialErosion) {
        json fluvialErosion;
        fluvialErosion["resolution"] = layer.fluvialErosion.resolution;
        fluvialErosion["iterations"] = layer.fluvialErosion.iterations;
        fluvialErosion["featureSize"] = layer.fluvialErosion.featureSize;
        fluvialErosion["geologicalAge"] = layer.fluvialErosion.geologicalAge;
        fluvialErosion["channelLength"] = layer.fluvialErosion.channelLength;
        fluvialErosion["strength"] = layer.fluvialErosion.strength;
        fluvialErosion["channeling"] = layer.fluvialErosion.channeling;
        fluvialErosion["friction"] = layer.fluvialErosion.friction;
        fluvialErosion["wearAngle"] = layer.fluvialErosion.wearAngle;
        fluvialErosion["depositAngle"] = layer.fluvialErosion.depositAngle;
        fluvialErosion["maxAngle"] = layer.fluvialErosion.maxAngle;
        fluvialErosion["granularity"] = layer.fluvialErosion.granularity;
        fluvialErosion["flowVolume"] = layer.fluvialErosion.flowVolume;
        fluvialErosion["smallChannels"] = layer.fluvialErosion.smallChannels;
        fluvialErosion["velocity"] = layer.fluvialErosion.velocity;
        fluvialErosion["detailMeters"] = layer.fluvialErosion.detailMeters;
        fluvialErosion["detailSmoothing"] = layer.fluvialErosion.detailSmoothing;
        fluvialErosion["forceX"] = layer.fluvialErosion.forceX;
        fluvialErosion["forceZ"] = layer.fluvialErosion.forceZ;
        fluvialErosion["shearX"] = layer.fluvialErosion.shearX;
        fluvialErosion["shearZ"] = layer.fluvialErosion.shearZ;
        fluvialErosion["hardness"] = layer.fluvialErosion.hardness;
        node["fluvialErosion"] = std::move(fluvialErosion);
    }

    if (layer.kind == compositor::LayerKind::FlattenBorders) {
        json flattenBorders;
        flattenBorders["falloffMeters"] = layer.flattenBorders.falloffMeters;
        flattenBorders["elevationMeters"] = layer.flattenBorders.elevationMeters;
        flattenBorders["liftMeters"] = layer.flattenBorders.liftMeters;
        flattenBorders["strength"] = layer.flattenBorders.strength;
        flattenBorders["lowerX"] = layer.flattenBorders.lowerX;
        flattenBorders["upperX"] = layer.flattenBorders.upperX;
        flattenBorders["lowerZ"] = layer.flattenBorders.lowerZ;
        flattenBorders["upperZ"] = layer.flattenBorders.upperZ;
        node["flattenBorders"] = std::move(flattenBorders);
    }

    // 道路の均しの設定も、その種類のレイヤーだけに書く。
    if (layer.kind == compositor::LayerKind::RoadGrading) {
        json roadGrading;
        roadGrading["clearanceMeters"] = layer.roadGrading.clearanceMeters;
        roadGrading["vergeMeters"] = layer.roadGrading.vergeMeters;
        roadGrading["cutRatio"] = layer.roadGrading.cutRatio;
        roadGrading["fillRatio"] = layer.roadGrading.fillRatio;
        roadGrading["maxRunMeters"] = layer.roadGrading.maxRunMeters;
        roadGrading["maskSoftMeters"] = layer.roadGrading.maskSoftMeters;
        node["roadGrading"] = std::move(roadGrading);
    }

    // Height Levels の設定は、その種類のレイヤーだけに書く（ほかのレイヤーの保存内容を変えない）。
    if (layer.kind == compositor::LayerKind::HeightLevels) {
        json heightLevels;
        heightLevels["autoInput"] = layer.heightLevels.autoInput;
        heightLevels["inputMinMeters"] = layer.heightLevels.inputMinMeters;
        heightLevels["inputMaxMeters"] = layer.heightLevels.inputMaxMeters;
        heightLevels["fullOutput"] = layer.heightLevels.fullOutput;
        heightLevels["outputMinMeters"] = layer.heightLevels.outputMinMeters;
        heightLevels["outputMaxMeters"] = layer.heightLevels.outputMaxMeters;
        heightLevels["gamma"] = layer.heightLevels.gamma;
        node["heightLevels"] = std::move(heightLevels);
    }

    if (layer.kind == compositor::LayerKind::MultiScaleErosion) {
        json multiScaleErosion;
        multiScaleErosion["resolution"] = layer.multiScaleErosion.resolution;
        multiScaleErosion["baseResolution"] = layer.multiScaleErosion.baseResolution;
        multiScaleErosion["erosionIterations"] = layer.multiScaleErosion.erosionIterations;
        multiScaleErosion["thermalIterations"] = layer.multiScaleErosion.thermalIterations;
        multiScaleErosion["depositionIterations"] = layer.multiScaleErosion.depositionIterations;
        multiScaleErosion["coarseDepthMeters"] = layer.multiScaleErosion.coarseDepthMeters;
        multiScaleErosion["detailDecay"] = layer.multiScaleErosion.detailDecay;
        multiScaleErosion["flowExponent"] = layer.multiScaleErosion.flowExponent;
        multiScaleErosion["slopeExponent"] = layer.multiScaleErosion.slopeExponent;
        multiScaleErosion["drainageExponent"] = layer.multiScaleErosion.drainageExponent;
        multiScaleErosion["maximumSlope"] = layer.multiScaleErosion.maximumSlope;
        multiScaleErosion["maximumDrainageArea"] = layer.multiScaleErosion.maximumDrainageArea;
        multiScaleErosion["talusDegrees"] = layer.multiScaleErosion.talusDegrees;
        multiScaleErosion["thermalStepMeters"] = layer.multiScaleErosion.thermalStepMeters;
        multiScaleErosion["sedimentCreation"] = layer.multiScaleErosion.sedimentCreation;
        multiScaleErosion["depositionRate"] = layer.multiScaleErosion.depositionRate;
        multiScaleErosion["sedimentHeightScale"] = layer.multiScaleErosion.sedimentHeightScale;
        multiScaleErosion["ridgeRestoration"] = layer.multiScaleErosion.ridgeRestoration;
        multiScaleErosion["ridgeAreaThreshold"] = layer.multiScaleErosion.ridgeAreaThreshold;
        multiScaleErosion["restorationIterations"] = layer.multiScaleErosion.restorationIterations;
        multiScaleErosion["drainageCorrection"] = layer.multiScaleErosion.drainageCorrection;
        multiScaleErosion["breachingRadius"] = layer.multiScaleErosion.breachingRadius;
        node["multiScaleErosion"] = std::move(multiScaleErosion);
    }

    if (layer.kind == compositor::LayerKind::Droplet) {
        json droplet;
        droplet["density"] = layer.droplet.dropletDensity;
        droplet["travel"] = layer.droplet.travelMeters;
        droplet["erosion"] = layer.droplet.erosionStrength;
        droplet["deposition"] = layer.droplet.depositionStrength;
        droplet["inertia"] = layer.droplet.inertia;
        droplet["minSlope"] = layer.droplet.minSlope;
        droplet["capacity"] = layer.droplet.sedimentCapacity;
        droplet["evaporation"] = layer.droplet.evaporationPerMeter;
        droplet["gravity"] = layer.droplet.gravity;
        droplet["multigrid"] = layer.droplet.multigrid;
        droplet["iterations"] = layer.droplet.iterations;
        droplet["seed"] = layer.droplet.seed;
        droplet["resolution"] = layer.droplet.resolution;
        node["droplet"] = std::move(droplet);
    }

    // 散布（散布レイヤーだけが使う）。
    if (layer.kind == compositor::LayerKind::Scatter) {
        json scatter;
        scatter["shape"] = EnumName(kScatterShapeNames, static_cast<uint32_t>(layer.scatter.shape));
        scatter["orientation"] =
            EnumName(kScatterOrientationNames, static_cast<uint32_t>(layer.scatter.orientation));
        scatter["seed"] = layer.scatter.seed;
        scatter["density"] = layer.scatter.densityMeters;
        scatter["coverage"] = layer.scatter.coverage;
        scatter["sizeMin"] = layer.scatter.sizeMinMeters;
        scatter["sizeMax"] = layer.scatter.sizeMaxMeters;
        scatter["height"] = layer.scatter.heightMeters;
        scatter["heightJitter"] = layer.scatter.heightJitter;
        scatter["rotationVariation"] = layer.scatter.rotationVariation;
        scatter["aspectVariation"] = layer.scatter.aspectVariation;
        scatter["smoothness"] = layer.scatter.smoothness;
        scatter["clusterCount"] = layer.scatter.clusterCount;
        scatter["clusterRadius"] = layer.scatter.clusterRadiusMeters;
        scatter["clusterScale"] = layer.scatter.clusterScale;
        node["scatter"] = std::move(scatter);
    }

    // ぼかし（ブラーレイヤーだけが使う）。
    if (layer.kind == compositor::LayerKind::Blur) {
        json blur;
        blur["radius"] = layer.blur.radiusMeters;
        blur["strength"] = layer.blur.strength;
        blur["iterations"] = layer.blur.iterations;
        node["blur"] = std::move(blur);
    }

    // 水の見た目と水チャンネル（Liquid / Lake / River が使う）。
    if (layer.kind == compositor::LayerKind::Liquid || layer.kind == compositor::LayerKind::Lake ||
        layer.kind == compositor::LayerKind::River) {
        json liquid;
        liquid["paintWater"] = layer.liquid.paintWater;
        liquid["shallowColor"] = WriteFloat3(layer.liquid.shallowColor);
        liquid["colorDepthMeters"] = layer.liquid.colorDepthMeters;
        liquid["clarityMeters"] = layer.liquid.clarityMeters;
        liquid["waveStrength"] = layer.liquid.waveStrength;
        liquid["waveScaleMeters"] = layer.liquid.waveScaleMeters;
        liquid["waveSpeed"] = layer.liquid.waveSpeed;
        liquid["waveDirectionDegrees"] = layer.liquid.waveDirectionDegrees;
        liquid["waveDirectional"] = layer.liquid.waveDirectional;
        liquid["waveFacetSizeMeters"] = layer.liquid.waveFacetSizeMeters;
        liquid["shoreFoam"] = layer.liquid.shoreFoam;
        liquid["shoreRunupMeters"] = layer.liquid.shoreRunupMeters;
        liquid["shoreSpacingMeters"] = layer.liquid.shoreSpacingMeters;
        liquid["shoreWidthMeters"] = layer.liquid.shoreWidthMeters;
        liquid["maskDepthMeters"] = layer.liquid.maskDepthMeters;
        liquid["maskShoreMeters"] = layer.liquid.maskShoreMeters;
        node["liquid"] = std::move(liquid);
    }

    node["mask"] = WriteMask(layer.mask, writeTexture, writePaint);
    node["blendRange"] = layer.blendRange;
    node["wrapToUnderlying"] = layer.wrapToUnderlying;
    node["tileMeters"] = layer.tileMeters;
    node["nearTileMeters"] = layer.nearTileMeters;
    // 換算できなかった古い値は、そのまま書き戻す（次に開いたときに換算をやり直せる）。
    if (layer.legacyUvScale > 0.0f) node["uvScale"] = layer.legacyUvScale;
    // パス UV（Surface の UV Path）。線分列はグラフから決まるので書かない。
    if (layer.kind == compositor::LayerKind::Surface) {
        json pathUv;
        pathUv["repeatMeters"] = layer.pathUv.repeatMeters;
        pathUv["widthRepeat"] = layer.pathUv.widthRepeat;
        pathUv["offsetMeters"] = layer.pathUv.offsetMeters;
        pathUv["alongU"] = layer.pathUv.alongU;
        pathUv["edgeGamma"] = layer.pathUv.edgeGamma;
        pathUv["mask"] = WriteMapSlot(layer.pathUv.mask, writeTexture);
        pathUv["maskRepeatMeters"] = layer.pathUv.maskRepeatMeters;
        pathUv["maskWidthRepeat"] = layer.pathUv.maskWidthRepeat;
        pathUv["maskInvert"] = layer.pathUv.maskInvert;
        pathUv["usePointIntensity"] = layer.pathUv.usePointIntensity;
        node["pathUv"] = std::move(pathUv);
    }
    return node;
}

compositor::MaterialLayer ReadLayer(
    const json& node, const TextureReader& readTexture,
    const std::function<compositor::MaterialAssetId(const json&)>& readMaterial,
    const std::function<compositor::PaintMaskId(const json&)>& readPaint) {
    const compositor::MaterialLayer defaults;
    compositor::MaterialLayer layer;
    layer.name = ReadString(node, "name", defaults.name);
    layer.enabled = ReadBool(node, "enabled", defaults.enabled);
    // kind の無い旧形式（版 2 以前）はサーフェスとして読む。
    layer.kind = static_cast<compositor::LayerKind>(
        EnumValue(kLayerKindNames, node, "kind", static_cast<uint32_t>(defaults.kind)));
    layer.channelMask = ReadChannelMask(node, "channels", defaults.channelMask);
    const json* material = FindMember(node, "material");
    layer.material =
        (material != nullptr) ? readMaterial(*material) : compositor::kNoMaterialAsset;

    layer.baseColor = ReadFloat3(node, "baseColor", defaults.baseColor);
    layer.roughness = ReadFloat(node, "roughness", defaults.roughness);
    layer.metallic = ReadFloat(node, "metallic", defaults.metallic);
    layer.ambientOcclusion = ReadFloat(node, "ambientOcclusion", defaults.ambientOcclusion);

    if (const json* height = FindMember(node, "height");
        height != nullptr && height->is_object()) {
        layer.heightSource = static_cast<compositor::ValueSource>(EnumValue(
            kValueSourceNames, *height, "source", static_cast<uint32_t>(defaults.heightSource)));
        layer.heightBase = ReadFloat(*height, "base", defaults.heightBase);
        layer.heightNoise = ReadNoise(*height, "noise", defaults.heightNoise);
        layer.heightTexture = ReadMapSlot(*height, "texture", readTexture);

        if (FindMember(*height, "gain") != nullptr) {
            layer.heightGain = ReadFloat(*height, "gain", defaults.heightGain);
        } else {
            // gain を分離する前の形式。起伏の強さはノイズの amount が兼ねていて、
            // 式は h = base + src * amount だった。基準面を挟む式へ寄せる。
            //
            //   base + src * gain == base' + (src - kHeightPivot) * gain
            //   ただし base' = base + kHeightPivot * gain
            //
            // これは近似ではなく厳密に同じ値になる。定数は src の項がないので触らない。
            layer.heightGain = layer.heightNoise.amount;
            if (layer.heightSource != compositor::ValueSource::Constant) {
                layer.heightBase += compositor::kHeightPivot * layer.heightGain;
            }
        }
    }

    if (const json* sediment = FindMember(node, "sediment");
        sediment != nullptr && sediment->is_object()) {
        layer.sediment.emissionMeters =
            ReadFloat(*sediment, "emission", defaults.sediment.emissionMeters);
        layer.sediment.emissionTime =
            ReadFloat(*sediment, "emissionTime", defaults.sediment.emissionTime);
        layer.sediment.detailMeters =
            ReadFloat(*sediment, "detail", defaults.sediment.detailMeters);
        layer.sediment.iterations =
            ReadInt(*sediment, "iterations", defaults.sediment.iterations);
        layer.sediment.stabilization =
            ReadInt(*sediment, "stabilization", defaults.sediment.stabilization);
        layer.sediment.viscosity =
            ReadFloat(*sediment, "viscosity", defaults.sediment.viscosity);
        layer.sediment.convertTerrain =
            ReadBool(*sediment, "convertTerrain", defaults.sediment.convertTerrain);
        layer.sediment.resolution = static_cast<uint32_t>(ReadInt(
            *sediment, "resolution", static_cast<int>(defaults.sediment.resolution)));
        layer.sediment.maskContrast =
            ReadFloat(*sediment, "maskContrast", defaults.sediment.maskContrast);
        layer.sediment.maskThicknessMeters = ReadFloat(*sediment, "maskThicknessMeters",
                                                       defaults.sediment.maskThicknessMeters);
    }

    // 無ければ構造体の既定（単色・不透明。これらを持たない頃のファイルと同じ見た目）。
    if (const json* liquid = FindMember(node, "liquid"); liquid != nullptr && liquid->is_object()) {
        layer.liquid.paintWater = ReadBool(*liquid, "paintWater", defaults.liquid.paintWater);
        layer.liquid.shallowColor = ReadFloat3(*liquid, "shallowColor", defaults.liquid.shallowColor);
        layer.liquid.colorDepthMeters =
            ReadFloat(*liquid, "colorDepthMeters", defaults.liquid.colorDepthMeters);
        layer.liquid.clarityMeters = ReadFloat(*liquid, "clarityMeters", defaults.liquid.clarityMeters);
        layer.liquid.waveStrength = ReadFloat(*liquid, "waveStrength", defaults.liquid.waveStrength);
        layer.liquid.waveScaleMeters = ReadFloat(*liquid, "waveScaleMeters", defaults.liquid.waveScaleMeters);
        layer.liquid.waveSpeed = ReadFloat(*liquid, "waveSpeed", defaults.liquid.waveSpeed);
        layer.liquid.waveDirectionDegrees =
            ReadFloat(*liquid, "waveDirectionDegrees", defaults.liquid.waveDirectionDegrees);
        layer.liquid.waveDirectional = ReadFloat(*liquid, "waveDirectional", defaults.liquid.waveDirectional);
        layer.liquid.waveFacetSizeMeters =
            ReadFloat(*liquid, "waveFacetSizeMeters", defaults.liquid.waveFacetSizeMeters);
        layer.liquid.shoreFoam = ReadFloat(*liquid, "shoreFoam", defaults.liquid.shoreFoam);
        layer.liquid.shoreRunupMeters =
            ReadFloat(*liquid, "shoreRunupMeters", defaults.liquid.shoreRunupMeters);
        layer.liquid.shoreSpacingMeters =
            ReadFloat(*liquid, "shoreSpacingMeters", defaults.liquid.shoreSpacingMeters);
        layer.liquid.shoreWidthMeters =
            ReadFloat(*liquid, "shoreWidthMeters", defaults.liquid.shoreWidthMeters);
        layer.liquid.maskDepthMeters =
            ReadFloat(*liquid, "maskDepthMeters", defaults.liquid.maskDepthMeters);
        layer.liquid.maskShoreMeters =
            ReadFloat(*liquid, "maskShoreMeters", defaults.liquid.maskShoreMeters);
    }

    if (const json* value = FindMember(node, "meanderingRivers"); value != nullptr && value->is_object()) {
        layer.meanderingRivers.iterations = std::clamp(ReadInt(*value, "iterations", defaults.meanderingRivers.iterations), 0, 512);
        layer.meanderingRivers.riverWidth = std::clamp(ReadFloat(*value, "riverWidth", defaults.meanderingRivers.riverWidth), 0.1f, 1000.0f);
        layer.meanderingRivers.meanderScale = std::clamp(ReadFloat(*value, "meanderScale", defaults.meanderingRivers.meanderScale), 0.1f, 10.0f);
        layer.meanderingRivers.intensity = std::clamp(ReadFloat(*value, "intensity", defaults.meanderingRivers.intensity), 0.0f, 2.0f);
        layer.meanderingRivers.heightInfluence = std::clamp(ReadFloat(*value, "heightInfluence", defaults.meanderingRivers.heightInfluence), 0.0f, 10.0f);
        layer.meanderingRivers.smoothing = std::clamp(ReadFloat(*value, "smoothing", defaults.meanderingRivers.smoothing), 0.0f, 1.0f);
        layer.meanderingRivers.riverDepth = std::clamp(ReadFloat(*value, "riverDepth", defaults.meanderingRivers.riverDepth), 0.0f, 2.0f);
        layer.meanderingRivers.basinWidth = std::clamp(ReadFloat(*value, "basinWidth", defaults.meanderingRivers.basinWidth), 0.0f, 5000.0f);
        layer.meanderingRivers.basinDepth = std::clamp(ReadFloat(*value, "basinDepth", defaults.meanderingRivers.basinDepth), 0.0f, 1000.0f);
        layer.meanderingRivers.bankNoise = std::clamp(ReadFloat(*value, "bankNoise", defaults.meanderingRivers.bankNoise), 0.0f, 0.5f);
        layer.meanderingRivers.seed = std::clamp(ReadInt(*value, "seed", defaults.meanderingRivers.seed), 0, 1000000);
        layer.meanderingRivers.basinEnabled = ReadBool(*value, "basinEnabled", defaults.meanderingRivers.basinEnabled);
        layer.meanderingRivers.flattenUphill = ReadBool(*value, "flattenUphill", defaults.meanderingRivers.flattenUphill);
    }
    if (const json* value = FindMember(node, "lake"); value != nullptr && value->is_object()) {
        layer.lake.optimizationSteps = std::clamp(ReadInt(*value, "optimizationSteps", defaults.lake.optimizationSteps), 0, 10);
        layer.lake.waterAmount = std::clamp(ReadFloat(*value, "waterAmount", defaults.lake.waterAmount), 0.0f, 100.0f);
        layer.lake.allowOutflow = ReadBool(*value, "allowOutflow", defaults.lake.allowOutflow);
        layer.lake.referenceDetailScale = std::clamp(ReadFloat(*value, "referenceDetailScale", defaults.lake.referenceDetailScale), 0.01f, 100.0f);
        layer.lake.areaMode = ReadBool(*value, "areaMode", defaults.lake.areaMode);
        layer.lake.areaDepthMeters = std::clamp(ReadFloat(*value, "areaDepthMeters", defaults.lake.areaDepthMeters), 0.0f, 500.0f);
    }
    if (const json* value = FindMember(node, "snowCover"); value != nullptr && value->is_object()) {
        layer.snowCover.erodeDusting = ReadBool(*value, "erodeDusting", defaults.snowCover.erodeDusting);
        layer.snowCover.advectionLength = ReadFloat(*value, "advectionLength", defaults.snowCover.advectionLength);
        layer.snowCover.advectionVolume = ReadFloat(*value, "advectionVolume", defaults.snowCover.advectionVolume);
        layer.snowCover.advectionStrength = ReadFloat(*value, "advectionStrength", defaults.snowCover.advectionStrength);
        layer.snowCover.valuePreservation = ReadFloat(*value, "valuePreservation", defaults.snowCover.valuePreservation);
        layer.snowCover.deepSnow = ReadBool(*value, "deepSnow", defaults.snowCover.deepSnow);
        layer.snowCover.featureSize = ReadFloat(*value, "featureSize", defaults.snowCover.featureSize);
        layer.snowCover.settleIterations = ReadInt(*value, "settleIterations", defaults.snowCover.settleIterations);
        layer.snowCover.snowfallDepth = ReadFloat(*value, "snowfallDepth", defaults.snowCover.snowfallDepth);
        layer.snowCover.flowVolume = ReadFloat(*value, "flowVolume", defaults.snowCover.flowVolume);
        layer.snowCover.maxSlope = ReadFloat(*value, "maxSlope", defaults.snowCover.maxSlope);
        layer.snowCover.melt = ReadFloat(*value, "melt", defaults.snowCover.melt);
        layer.snowCover.multigrid = ReadBool(*value, "multigrid", defaults.snowCover.multigrid);
        layer.snowCover.referenceDetailScale = ReadFloat(*value, "referenceDetailScale", defaults.snowCover.referenceDetailScale);
        layer.snowCover.snowLine = ReadBool(*value, "snowLine", defaults.snowCover.snowLine);
        layer.snowCover.snowLineStrength = ReadFloat(*value, "snowLineStrength", defaults.snowCover.snowLineStrength);
        layer.snowCover.snowLineHeight = ReadFloat(*value, "snowLineHeight", defaults.snowCover.snowLineHeight);
        layer.snowCover.snowLineFalloff = ReadFloat(*value, "snowLineFalloff", defaults.snowCover.snowLineFalloff);
        layer.snowCover.wind = ReadBool(*value, "wind", defaults.snowCover.wind);
        layer.snowCover.windX = ReadFloat(*value, "windX", defaults.snowCover.windX);
        layer.snowCover.windY = ReadFloat(*value, "windY", defaults.snowCover.windY);
        layer.snowCover.windZ = ReadFloat(*value, "windZ", defaults.snowCover.windZ);
        layer.snowCover.windStrength = ReadFloat(*value, "windStrength", defaults.snowCover.windStrength);
        layer.snowCover.blurWind = ReadBool(*value, "blurWind", defaults.snowCover.blurWind);
        layer.snowCover.windBlurRadius = ReadFloat(*value, "windBlurRadius", defaults.snowCover.windBlurRadius);
        layer.snowCover.dusting = ReadBool(*value, "dusting", defaults.snowCover.dusting);
        layer.snowCover.dustingIntensity = ReadFloat(*value, "dustingIntensity", defaults.snowCover.dustingIntensity);
        layer.snowCover.slipoffAngle = ReadFloat(*value, "slipoffAngle", defaults.snowCover.slipoffAngle);
        layer.snowCover.slipoffFalloff = ReadFloat(*value, "slipoffFalloff", defaults.snowCover.slipoffFalloff);
        layer.snowCover.curvatureInfluence = ReadFloat(*value, "curvatureInfluence", defaults.snowCover.curvatureInfluence);
        layer.snowCover.noise = ReadBool(*value, "noise", defaults.snowCover.noise);
        layer.snowCover.noiseStrength = ReadFloat(*value, "noiseStrength", defaults.snowCover.noiseStrength);
        layer.snowCover.noiseScale = ReadFloat(*value, "noiseScale", defaults.snowCover.noiseScale);
        layer.snowCover.noiseRoughness = ReadFloat(*value, "noiseRoughness", defaults.snowCover.noiseRoughness);
        layer.snowCover.noiseOctaves = ReadInt(*value, "noiseOctaves", defaults.snowCover.noiseOctaves);
        if (const json* ramp = FindMember(*value, "ramp"); ramp && ramp->is_array() && ramp->size() >= 2) {
            layer.snowCover.rampCount = static_cast<int>(std::min<size_t>(ramp->size(), 8));
            for (int i = 0; i < layer.snowCover.rampCount; ++i) {
                auto& point = layer.snowCover.ramp[i];
                point.position = std::clamp(ReadFloat((*ramp)[i], "position", point.position), 0.0f, 1.0f);
                point.value = std::clamp(ReadFloat((*ramp)[i], "value", point.value), 0.0f, 1.0f);
                point.interpolation = std::clamp(ReadInt((*ramp)[i], "interpolation", 1), 0, 2);
            }
        }
    }
    if (const json* snow = FindMember(node, "snow"); snow != nullptr && snow->is_object()) {
        layer.snow.emissionMeters = ReadFloat(*snow, "emission", defaults.snow.emissionMeters);
        layer.snow.emissionTime =
            ReadFloat(*snow, "emissionTime", defaults.snow.emissionTime);
        layer.snow.iterations = ReadInt(*snow, "iterations", defaults.snow.iterations);
        layer.snow.settlingPasses =
            ReadInt(*snow, "settlingPasses", defaults.snow.settlingPasses);
        layer.snow.motionSlopeDegrees =
            ReadFloat(*snow, "motionSlopeDegrees", defaults.snow.motionSlopeDegrees);
        layer.snow.transportRate =
            ReadFloat(*snow, "transportRate", defaults.snow.transportRate);
        layer.snow.surfaceSmoothing =
            ReadFloat(*snow, "surfaceSmoothing", defaults.snow.surfaceSmoothing);
        layer.snow.detailMeters = ReadFloat(*snow, "detail", defaults.snow.detailMeters);
        layer.snow.resolution = static_cast<uint32_t>(
            ReadInt(*snow, "resolution", static_cast<int>(defaults.snow.resolution)));
        layer.snow.maskThresholdMeters =
            ReadFloat(*snow, "maskThresholdMeters", defaults.snow.maskThresholdMeters);
        layer.snow.maskFeatherMeters =
            ReadFloat(*snow, "maskFeatherMeters", defaults.snow.maskFeatherMeters);
    }

    if (const json* river = FindMember(node, "river"); river != nullptr && river->is_object()) {
        layer.river.threshold = ReadFloat(*river, "threshold", defaults.river.threshold);
        layer.river.detailMeters = ReadFloat(*river, "detail", defaults.river.detailMeters);
        layer.river.concentration =
            ReadFloat(*river, "concentration", defaults.river.concentration);
        layer.river.resolution = static_cast<uint32_t>(
            ReadInt(*river, "resolution", static_cast<int>(defaults.river.resolution)));
        layer.river.mainWidthMeters =
            ReadFloat(*river, "mainWidth", defaults.river.mainWidthMeters);
        layer.river.minWidthMeters = ReadFloat(*river, "minWidth", defaults.river.minWidthMeters);
        layer.river.widthExponent =
            ReadFloat(*river, "widthExponent", defaults.river.widthExponent);
        layer.river.bedDepthMeters = ReadFloat(*river, "bedDepth", defaults.river.bedDepthMeters);
        layer.river.bankWidthMeters =
            ReadFloat(*river, "bankWidth", defaults.river.bankWidthMeters);
        layer.river.bankHardness = ReadFloat(*river, "bankHardness", defaults.river.bankHardness);
        layer.river.fillWater = ReadBool(*river, "fillWater", defaults.river.fillWater);
        layer.river.minSlope = ReadFloat(*river, "minSlope", defaults.river.minSlope);
        layer.river.shoreWidthMeters =
            ReadFloat(*river, "shoreWidth", defaults.river.shoreWidthMeters);
        layer.river.shoreHeightMeters =
            ReadFloat(*river, "shoreHeight", defaults.river.shoreHeightMeters);
        layer.river.shoreFeather = ReadFloat(*river, "shoreFeather", defaults.river.shoreFeather);
        layer.river.flowWaveStrength =
            ReadFloat(*river, "flowWaveStrength", defaults.river.flowWaveStrength);
        layer.river.flowWaveScaleMeters =
            ReadFloat(*river, "flowWaveScale", defaults.river.flowWaveScaleMeters);
        layer.river.flowSpeed = ReadFloat(*river, "flowSpeed", defaults.river.flowSpeed);
        layer.river.flowFoam = ReadFloat(*river, "flowFoam", defaults.river.flowFoam);
    }

    if (const json* crumbling = FindMember(node, "crumbling");
        crumbling != nullptr && crumbling->is_object()) {
        layer.crumbling.avoidPointOverlap = ReadBool(*crumbling, "avoidPointOverlap", false);
        layer.crumbling.physicsCount =
            ReadInt(*crumbling, "physicsCount", defaults.crumbling.physicsCount);
        layer.crumbling.amount = ReadFloat(*crumbling, "amount", defaults.crumbling.amount);
        layer.crumbling.sizeMinMeters =
            ReadFloat(*crumbling, "sizeMin", defaults.crumbling.sizeMinMeters);
        layer.crumbling.sizeMaxMeters =
            ReadFloat(*crumbling, "sizeMax", defaults.crumbling.sizeMaxMeters);
        layer.crumbling.style = static_cast<compositor::RockStyle>(EnumValue(
            kRockStyleNames, *crumbling, "style",
            static_cast<uint32_t>(defaults.crumbling.style)));
        layer.crumbling.gravity = ReadFloat(*crumbling, "gravity", defaults.crumbling.gravity);
        layer.crumbling.spread = ReadFloat(*crumbling, "spread", defaults.crumbling.spread);
        layer.crumbling.seed = ReadInt(*crumbling, "seed", defaults.crumbling.seed);
    }

    if (const json* value = FindMember(node, "fluvialErosion"); value != nullptr && value->is_object()) {
        layer.fluvialErosion.resolution = static_cast<uint32_t>(std::clamp(ReadInt(*value, "resolution", defaults.fluvialErosion.resolution), 64, 2048));
        layer.fluvialErosion.iterations = ReadInt(*value, "iterations", defaults.fluvialErosion.iterations);
        layer.fluvialErosion.featureSize = ReadFloat(*value, "featureSize", defaults.fluvialErosion.featureSize);
        layer.fluvialErosion.geologicalAge = ReadFloat(*value, "geologicalAge", defaults.fluvialErosion.geologicalAge);
        layer.fluvialErosion.channelLength = ReadFloat(*value, "channelLength", defaults.fluvialErosion.channelLength);
        layer.fluvialErosion.strength = ReadFloat(*value, "strength", defaults.fluvialErosion.strength);
        layer.fluvialErosion.channeling = ReadFloat(*value, "channeling", defaults.fluvialErosion.channeling);
        layer.fluvialErosion.friction = ReadFloat(*value, "friction", defaults.fluvialErosion.friction);
        layer.fluvialErosion.wearAngle = ReadFloat(*value, "wearAngle", defaults.fluvialErosion.wearAngle);
        layer.fluvialErosion.depositAngle = ReadFloat(*value, "depositAngle", defaults.fluvialErosion.depositAngle);
        layer.fluvialErosion.maxAngle = ReadFloat(*value, "maxAngle", defaults.fluvialErosion.maxAngle);
        layer.fluvialErosion.granularity = ReadFloat(*value, "granularity", defaults.fluvialErosion.granularity);
        layer.fluvialErosion.flowVolume = ReadFloat(*value, "flowVolume", defaults.fluvialErosion.flowVolume);
        layer.fluvialErosion.smallChannels = ReadFloat(*value, "smallChannels", defaults.fluvialErosion.smallChannels);
        layer.fluvialErosion.velocity = ReadFloat(*value, "velocity", defaults.fluvialErosion.velocity);
        layer.fluvialErosion.detailMeters = ReadFloat(*value, "detailMeters", defaults.fluvialErosion.detailMeters);
        layer.fluvialErosion.detailSmoothing = ReadFloat(*value, "detailSmoothing", defaults.fluvialErosion.detailSmoothing);
        layer.fluvialErosion.forceX = ReadFloat(*value, "forceX", defaults.fluvialErosion.forceX);
        layer.fluvialErosion.forceZ = ReadFloat(*value, "forceZ", defaults.fluvialErosion.forceZ);
        layer.fluvialErosion.shearX = ReadFloat(*value, "shearX", defaults.fluvialErosion.shearX);
        layer.fluvialErosion.shearZ = ReadFloat(*value, "shearZ", defaults.fluvialErosion.shearZ);
        layer.fluvialErosion.hardness = ReadFloat(*value, "hardness", defaults.fluvialErosion.hardness);
    }
    if (const json* value = FindMember(node, "flattenBorders"); value != nullptr && value->is_object()) {
        layer.flattenBorders.falloffMeters = ReadFloat(*value, "falloffMeters", defaults.flattenBorders.falloffMeters);
        layer.flattenBorders.elevationMeters = ReadFloat(*value, "elevationMeters", defaults.flattenBorders.elevationMeters);
        layer.flattenBorders.liftMeters = ReadFloat(*value, "liftMeters", defaults.flattenBorders.liftMeters);
        layer.flattenBorders.strength = ReadFloat(*value, "strength", defaults.flattenBorders.strength);
        layer.flattenBorders.lowerX = ReadBool(*value, "lowerX", defaults.flattenBorders.lowerX);
        layer.flattenBorders.upperX = ReadBool(*value, "upperX", defaults.flattenBorders.upperX);
        layer.flattenBorders.lowerZ = ReadBool(*value, "lowerZ", defaults.flattenBorders.lowerZ);
        layer.flattenBorders.upperZ = ReadBool(*value, "upperZ", defaults.flattenBorders.upperZ);
    }
    if (const json* value = FindMember(node, "roadGrading"); value != nullptr && value->is_object()) {
        const auto& d = defaults.roadGrading;
        layer.roadGrading.clearanceMeters = ReadFloat(*value, "clearanceMeters", d.clearanceMeters);
        layer.roadGrading.vergeMeters = ReadFloat(*value, "vergeMeters", d.vergeMeters);
        layer.roadGrading.cutRatio = ReadFloat(*value, "cutRatio", d.cutRatio);
        layer.roadGrading.fillRatio = ReadFloat(*value, "fillRatio", d.fillRatio);
        layer.roadGrading.maxRunMeters = ReadFloat(*value, "maxRunMeters", d.maxRunMeters);
        layer.roadGrading.maskSoftMeters = ReadFloat(*value, "maskSoftMeters", d.maskSoftMeters);
    }
    if (const json* value = FindMember(node, "heightLevels"); value != nullptr && value->is_object()) {
        const auto& d = defaults.heightLevels;
        layer.heightLevels.autoInput = ReadBool(*value, "autoInput", d.autoInput);
        layer.heightLevels.inputMinMeters = ReadFloat(*value, "inputMinMeters", d.inputMinMeters);
        layer.heightLevels.inputMaxMeters = ReadFloat(*value, "inputMaxMeters", d.inputMaxMeters);
        layer.heightLevels.fullOutput = ReadBool(*value, "fullOutput", d.fullOutput);
        layer.heightLevels.outputMinMeters = ReadFloat(*value, "outputMinMeters", d.outputMinMeters);
        layer.heightLevels.outputMaxMeters = ReadFloat(*value, "outputMaxMeters", d.outputMaxMeters);
        layer.heightLevels.gamma = std::clamp(ReadFloat(*value, "gamma", d.gamma), 0.1f, 10.0f);
    }
    if (const json* mse = FindMember(node, "multiScaleErosion"); mse != nullptr && mse->is_object()) {
        layer.multiScaleErosion.resolution = static_cast<uint32_t>(std::clamp(ReadInt(*mse, "resolution", defaults.multiScaleErosion.resolution), 16, 2048));
        layer.multiScaleErosion.baseResolution = static_cast<uint32_t>(std::clamp(ReadInt(*mse, "baseResolution", defaults.multiScaleErosion.baseResolution), 16, 2048));
        layer.multiScaleErosion.erosionIterations = ReadInt(*mse, "erosionIterations", defaults.multiScaleErosion.erosionIterations);
        layer.multiScaleErosion.thermalIterations = ReadInt(*mse, "thermalIterations", defaults.multiScaleErosion.thermalIterations);
        layer.multiScaleErosion.depositionIterations = ReadInt(*mse, "depositionIterations", defaults.multiScaleErosion.depositionIterations);
        layer.multiScaleErosion.coarseDepthMeters = ReadFloat(*mse, "coarseDepthMeters", defaults.multiScaleErosion.coarseDepthMeters);
        layer.multiScaleErosion.detailDecay = ReadFloat(*mse, "detailDecay", defaults.multiScaleErosion.detailDecay);
        layer.multiScaleErosion.flowExponent = ReadFloat(*mse, "flowExponent", defaults.multiScaleErosion.flowExponent);
        layer.multiScaleErosion.slopeExponent = ReadFloat(*mse, "slopeExponent", defaults.multiScaleErosion.slopeExponent);
        layer.multiScaleErosion.drainageExponent = ReadFloat(*mse, "drainageExponent", defaults.multiScaleErosion.drainageExponent);
        layer.multiScaleErosion.maximumSlope = ReadFloat(*mse, "maximumSlope", defaults.multiScaleErosion.maximumSlope);
        layer.multiScaleErosion.maximumDrainageArea = ReadFloat(*mse, "maximumDrainageArea", defaults.multiScaleErosion.maximumDrainageArea);
        layer.multiScaleErosion.talusDegrees = ReadFloat(*mse, "talusDegrees", defaults.multiScaleErosion.talusDegrees);
        layer.multiScaleErosion.thermalStepMeters = ReadFloat(*mse, "thermalStepMeters", defaults.multiScaleErosion.thermalStepMeters);
        layer.multiScaleErosion.sedimentCreation = ReadFloat(*mse, "sedimentCreation", defaults.multiScaleErosion.sedimentCreation);
        layer.multiScaleErosion.depositionRate = ReadFloat(*mse, "depositionRate", defaults.multiScaleErosion.depositionRate);
        layer.multiScaleErosion.sedimentHeightScale = ReadFloat(*mse, "sedimentHeightScale", defaults.multiScaleErosion.sedimentHeightScale);
        layer.multiScaleErosion.ridgeRestoration = ReadFloat(*mse, "ridgeRestoration", defaults.multiScaleErosion.ridgeRestoration);
        layer.multiScaleErosion.ridgeAreaThreshold = ReadFloat(*mse, "ridgeAreaThreshold", defaults.multiScaleErosion.ridgeAreaThreshold);
        layer.multiScaleErosion.restorationIterations = ReadInt(*mse, "restorationIterations", defaults.multiScaleErosion.restorationIterations);
        layer.multiScaleErosion.drainageCorrection = ReadBool(*mse, "drainageCorrection", defaults.multiScaleErosion.drainageCorrection);
        layer.multiScaleErosion.breachingRadius = ReadInt(*mse, "breachingRadius", defaults.multiScaleErosion.breachingRadius);
    }

    if (const json* droplet = FindMember(node, "droplet");
        droplet != nullptr && droplet->is_object()) {
        layer.droplet.dropletDensity =
            ReadFloat(*droplet, "density", defaults.droplet.dropletDensity);
        layer.droplet.travelMeters = ReadFloat(*droplet, "travel", defaults.droplet.travelMeters);
        layer.droplet.erosionStrength =
            ReadFloat(*droplet, "erosion", defaults.droplet.erosionStrength);
        layer.droplet.depositionStrength =
            ReadFloat(*droplet, "deposition", defaults.droplet.depositionStrength);
        layer.droplet.inertia = ReadFloat(*droplet, "inertia", defaults.droplet.inertia);
        layer.droplet.minSlope = ReadFloat(*droplet, "minSlope", defaults.droplet.minSlope);
        layer.droplet.sedimentCapacity =
            ReadFloat(*droplet, "capacity", defaults.droplet.sedimentCapacity);
        layer.droplet.evaporationPerMeter =
            ReadFloat(*droplet, "evaporation", defaults.droplet.evaporationPerMeter);
        layer.droplet.gravity = ReadFloat(*droplet, "gravity", defaults.droplet.gravity);
        layer.droplet.multigrid = ReadBool(*droplet, "multigrid", defaults.droplet.multigrid);
        layer.droplet.iterations = ReadInt(*droplet, "iterations", defaults.droplet.iterations);
        layer.droplet.seed = ReadInt(*droplet, "seed", defaults.droplet.seed);
        layer.droplet.resolution = static_cast<uint32_t>(
            ReadInt(*droplet, "resolution", static_cast<int>(defaults.droplet.resolution)));
    }

    if (const json* scatter = FindMember(node, "scatter");
        scatter != nullptr && scatter->is_object()) {
        layer.scatter.shape = static_cast<compositor::ScatterShape>(
            EnumValue(kScatterShapeNames, *scatter, "shape",
                      static_cast<uint32_t>(defaults.scatter.shape)));
        layer.scatter.orientation = static_cast<compositor::ScatterOrientation>(
            EnumValue(kScatterOrientationNames, *scatter, "orientation",
                      static_cast<uint32_t>(defaults.scatter.orientation)));
        layer.scatter.seed = ReadInt(*scatter, "seed", defaults.scatter.seed);
        layer.scatter.densityMeters =
            ReadFloat(*scatter, "density", defaults.scatter.densityMeters);
        layer.scatter.coverage = ReadFloat(*scatter, "coverage", defaults.scatter.coverage);
        layer.scatter.sizeMinMeters =
            ReadFloat(*scatter, "sizeMin", defaults.scatter.sizeMinMeters);
        layer.scatter.sizeMaxMeters =
            ReadFloat(*scatter, "sizeMax", defaults.scatter.sizeMaxMeters);
        layer.scatter.heightMeters = ReadFloat(*scatter, "height", defaults.scatter.heightMeters);
        layer.scatter.heightJitter =
            ReadFloat(*scatter, "heightJitter", defaults.scatter.heightJitter);
        layer.scatter.rotationVariation =
            ReadFloat(*scatter, "rotationVariation", defaults.scatter.rotationVariation);
        layer.scatter.aspectVariation =
            ReadFloat(*scatter, "aspectVariation", defaults.scatter.aspectVariation);
        layer.scatter.smoothness =
            ReadFloat(*scatter, "smoothness", defaults.scatter.smoothness);
        layer.scatter.clusterCount = std::clamp(ReadInt(*scatter, "clusterCount", defaults.scatter.clusterCount), 0, 8);
        layer.scatter.clusterRadiusMeters =
            std::clamp(ReadFloat(*scatter, "clusterRadius", defaults.scatter.clusterRadiusMeters), 0.0f, 200.0f);
        layer.scatter.clusterScale =
            std::clamp(ReadFloat(*scatter, "clusterScale", defaults.scatter.clusterScale), 0.05f, 1.0f);
    }

    if (const json* blur = FindMember(node, "blur"); blur != nullptr && blur->is_object()) {
        layer.blur.radiusMeters = ReadFloat(*blur, "radius", defaults.blur.radiusMeters);
        layer.blur.strength = ReadFloat(*blur, "strength", defaults.blur.strength);
        layer.blur.iterations = ReadInt(*blur, "iterations", defaults.blur.iterations);
    }

    if (const json* mask = FindMember(node, "mask"); mask != nullptr && mask->is_object()) {
        ReadMask(*mask, layer.mask, readTexture, readPaint);
    }
    layer.blendRange = ReadFloat(node, "blendRange", defaults.blendRange);
    layer.wrapToUnderlying = ReadBool(node, "wrapToUnderlying", defaults.wrapToUnderlying);
    // 模様の 1 周の長さ（m）。古いファイルは「UV スケール」（地形の一辺に並べる回数）を持つ。
    // 地形の実寸はここでは分からないので覚えておき、ReadGraph の最後で換算する。
    // 1 倍は「地形全体に 1 枚」で、tileMeters = 0 と同じ意味。
    layer.nearTileMeters = std::max(ReadFloat(node, "nearTileMeters", defaults.nearTileMeters), 0.0f);
    if (FindMember(node, "tileMeters") != nullptr) {
        layer.tileMeters = std::max(ReadFloat(node, "tileMeters", defaults.tileMeters), 0.0f);
    } else {
        const float legacy = ReadFloat(node, "uvScale", 1.0f);
        layer.legacyUvScale = (legacy > 0.0f && std::abs(legacy - 1.0f) > 1.0e-6f) ? legacy : 0.0f;
    }
    if (const json* pathUv = FindMember(node, "pathUv"); pathUv != nullptr && pathUv->is_object()) {
        layer.pathUv.repeatMeters = ReadFloat(*pathUv, "repeatMeters", defaults.pathUv.repeatMeters);
        layer.pathUv.widthRepeat = ReadFloat(*pathUv, "widthRepeat", defaults.pathUv.widthRepeat);
        layer.pathUv.offsetMeters = ReadFloat(*pathUv, "offsetMeters", defaults.pathUv.offsetMeters);
        layer.pathUv.alongU = ReadBool(*pathUv, "alongU", defaults.pathUv.alongU);
        layer.pathUv.edgeGamma = ReadFloat(*pathUv, "edgeGamma", defaults.pathUv.edgeGamma);
        layer.pathUv.mask = ReadMapSlot(*pathUv, "mask", readTexture);
        layer.pathUv.maskRepeatMeters =
            ReadFloat(*pathUv, "maskRepeatMeters", defaults.pathUv.maskRepeatMeters);
        layer.pathUv.maskWidthRepeat =
            ReadFloat(*pathUv, "maskWidthRepeat", defaults.pathUv.maskWidthRepeat);
        layer.pathUv.maskInvert = ReadBool(*pathUv, "maskInvert", defaults.pathUv.maskInvert);
        layer.pathUv.usePointIntensity =
            ReadBool(*pathUv, "usePointIntensity", defaults.pathUv.usePointIntensity);
    }
    return layer;
}

// --- ノードグラフ ---------------------------------------------------------
//
// ノードの kind は enum の数値ではなく定義テーブルの名前で書く
// （「列挙は名前で書く」）。ピンはノードの定義から再生成するので、
// ファイルには ID の並びだけを持つ（リンクがピン ID を参照するため）。

json WriteGraph(const graph::NodeGraph& graphData, const TextureWriter& writeTexture,
                const std::function<json(compositor::MaterialAssetId)>& writeMaterial,
                const std::function<json(compositor::PaintMaskId)>& writePaint) {
    json out;
    json nodes = json::array();
    for (const graph::Node& node : graphData.Nodes()) {
        const graph::NodeDefinition* definition = graph::FindNodeDefinition(node.kind);
        if (definition == nullptr) {
            continue;
        }
        json item;
        item["id"] = node.id;
        item["kind"] = definition->name;
        item["component"] = node.component;
        // 見つからなかった種類は元の保存名で書き戻し、別の版で開いたときに復元できるようにする。
        if (const auto* missing = std::get_if<graph::MissingNodeSettings>(&node.settings);
            missing != nullptr && !missing->kindName.empty()) {
            item["kind"] = missing->kindName;
        }
        item["position"] = json::array({node.posX, node.posY});
        if (!node.note.empty()) item["note"] = node.note;
        if (node.bypass) item["bypass"] = true;
        json inputs = json::array();
        for (const graph::Pin& pin : node.inputs) {
            inputs.push_back(pin.id);
        }
        item["inputs"] = std::move(inputs);
        json outputs = json::array();
        for (const graph::Pin& pin : node.outputs) {
            outputs.push_back(pin.id);
        }
        item["outputs"] = std::move(outputs);
        if (const auto* settings = std::get_if<graph::LayerNodeSettings>(&node.settings)) {
            item["layer"] = WriteLayer(settings->layer, writeTexture, writeMaterial, writePaint);
            if (node.kind == graph::NodeKind::Mountain) {
                const auto& p = settings->mountain;
                item["mountain"] = {{"spacing", p.spacing}, {"ridge", p.ridge},
                    {"sharpness", p.sharpness}, {"direction", p.direction},
                    {"elongation", p.elongation}, {"warp", p.warp}, {"detail", p.detail}, {"seed", p.seed}};
            }
            // 地形の実寸（m）。ソース（Heightmap）だけが持つ。
            if (graph::IsSourceNodeKind(node.kind)) {
                json scale;
                scale["size"] = settings->scale.sizeMeters;
                scale["height"] = settings->scale.heightMeters;
                // 最低標高は 0（未設定）なら書かない。古いファイルを開いただけで
                // 中身が変わった扱いにならないように。
                if (settings->scale.baseElevationMeters != 0.0f) {
                    scale["baseElevation"] = settings->scale.baseElevationMeters;
                }
                // 現実の場所（中心の緯度・経度）。持っていなければ書かない。
                if (settings->scale.hasLocation) {
                    json location;
                    location["latitude"] = settings->scale.latitude;
                    location["longitude"] = settings->scale.longitude;
                    scale["location"] = std::move(location);
                }
                item["scale"] = std::move(scale);
            }
        } else if (const auto* mask = std::get_if<graph::MaskNodeSettings>(&node.settings)) {
            // マスクのノードは種類ごとに使う設定が違うが、**全部書く**。
            // 種類を変えて戻したときに値が消えていると驚くため。
            item["map"] = WriteMapSlot(mask->map, writeTexture);
            item["noise"] = WriteNoise(mask->noise);
            item["fluvial"] = WriteFluvial(mask->fluvial);
            item["flowline"] = WriteFlowline(mask->flowline);
            item["wind"] = WriteWind(mask->wind);
            item["height"] = WriteHeightMask(mask->height);
            item["slope"] = WriteSlope(mask->slope);
            item["curvature"] = WriteCurvature(mask->curvature);
            item["levels"] = WriteLevels(mask->levels);
            item["blur"] = WriteMaskBlur(mask->blur);
            item["blend"] = WriteBlend(mask->blend);
            item["maskPath"] = WritePathMask(mask->pathMask);
            item["maskArea"] = WriteAreaMask(mask->areaMask);
            item["maskMesh"] = WriteMeshMask(mask->meshMask);
        } else if (const auto* cloudMerge = std::get_if<graph::CloudMergeSettings>(&node.settings)) {
            item["proceduralCloud"]["smoothness"] = cloudMerge->smoothness;
        } else if (const auto* map = std::get_if<graph::CloudMapSettings>(&node.settings)) {
            item["proceduralCloud"]["width"] = map->width;
            item["proceduralCloud"]["depth"] = map->depth;
            item["proceduralCloud"]["centerX"] = map->centerX;
            item["proceduralCloud"]["centerZ"] = map->centerZ;
            item["proceduralCloud"]["connectionDistance"] = map->connectionDistance;
            item["proceduralCloud"]["bottomHeight"] = map->bottomHeight;
            item["proceduralCloud"]["bottomThickness"] = map->bottomThickness;
            item["proceduralCloud"]["columnsPerKm"] = map->columnsPerKm;
            item["proceduralCloud"]["minGrowth"] = map->minGrowth;
            item["proceduralCloud"]["maxGrowth"] = map->maxGrowth;
            item["proceduralCloud"]["maxHeightRatio"] = map->maxHeightRatio;
            item["proceduralCloud"]["maxThicknessRatio"] = map->maxThicknessRatio;
            item["proceduralCloud"]["columnRadius"] = map->columnRadius;
            item["proceduralCloud"]["isolatedRadius"] = map->isolatedRadius;
            item["proceduralCloud"]["smoothness"] = map->smoothness;
            item["proceduralCloud"]["pointCount"] = map->pointCount;
            item["proceduralCloud"]["seed"] = map->seed;
            item["proceduralCloud"]["showGuides"] = map->showGuides;
            item["proceduralCloud"]["removeIsolated"] = map->removeIsolated;
        } else if (const auto* weather = std::get_if<graph::CloudWeatherSettings>(&node.settings)) {
            item["cloudWeather"]={{"centerX",weather->centerX},{"centerZ",weather->centerZ},
                {"width",weather->width},{"depth",weather->depth},
                {"bottomHeight",weather->bottomHeight},{"maxThickness",weather->maxThickness},
                {"coverage",weather->coverage},{"cloudType",weather->cloudType},{"anvil",weather->anvil},{"wisp",weather->wisp},
                {"streets",weather->streets},{"variation",weather->variation},
                {"noiseScale",weather->noiseScale},{"detailScale",weather->detailScale},{"distanceLod",weather->distanceLod},{"farDistance",weather->farDistance},{"noiseType",EnumName(kCloudNoiseNames,static_cast<uint32_t>(weather->noiseType))},
                {"detailStrength",weather->detailStrength},{"edgeSoftness",weather->edgeSoftness},
                {"extinction",weather->extinction},{"indirectLight",weather->indirectLight},{"ambientLight",weather->ambientLight},{"scatterSpread",weather->scatterSpread},
                {"loopPosition",weather->loopPosition},{"loopDuration",weather->loopDuration},
                {"seed",weather->seed},{"animate",weather->animate},{"windSpeed",weather->windSpeed},{"windDirection",weather->windDirection},
                {"evolveNoise",weather->evolveNoise},{"noiseSpeedRatio",weather->noiseSpeedRatio}};
        } else if (const auto* scatter = std::get_if<graph::ModelScatterSettings>(&node.settings)) {
            auto& values = item["modelScatter"];
            values = {{"maxDistance",scatter->maxDistance},{"seed",scatter->seed},{"scaleMin",scatter->scaleMin},{"scaleMax",scatter->scaleMax},
                      {"sizeAtZero",scatter->sizeAtZero},
                      {"alignToNormal",scatter->alignToNormal},{"offset",scatter->offset},
                      {"usePointSize",scatter->usePointSize},{"lod",scatter->lod},
                      {"autoLod",scatter->autoLod},{"lodBias",scatter->lodBias}};
            values["models"] = json::array();
            for (const auto& choice : scatter->models)
                values["models"].push_back({{"model",choice.model},{"weight",choice.weight}});
        } else if (const auto* place = std::get_if<graph::ModelPlaceSettings>(&node.settings)) {
            auto& values = item["modelPlace"];
            values = {{"model",place->model},{"offset",place->offset},{"maxDistance",place->maxDistance},
                      {"lod",place->lod},{"autoLod",place->autoLod},{"lodBias",place->lodBias},
                      {"padMargin",place->padMarginMeters}};
            values["placements"] = json::array();
            for (const auto& placement : place->placements)
                values["placements"].push_back({{"u",placement.u},{"v",placement.v},{"elevation",placement.elevationMeters},
                                                {"yaw",placement.yawDegrees},{"scale",placement.scale}});
            // 敷地の多角形は指定したときだけ書く（無ければモデルの外形の矩形）。
            if (!place->padPolygon.empty()) {
                values["padPolygon"] = json::array();
                for (const auto& point : place->padPolygon) values["padPolygon"].push_back({point[0], point[1]});
            }
        } else if (const auto* plume = std::get_if<graph::SnowPlumeSettings>(&node.settings)) {
            item["snowPlume"] = {{"seedsPerSide",plume->seedsPerSide},{"threshold",plume->threshold},{"coverage",plume->coverage},
                {"length",plume->lengthMeters},{"widthStart",plume->widthStart},{"widthEnd",plume->widthEnd},
                {"lift",plume->lift},{"sink",plume->sink},{"upwind",plume->upwind},{"slopeFollow",plume->slopeFollow},
                {"opacity",plume->opacity},{"puffSize",plume->puffSize},
                {"turbulence",plume->turbulence},{"gust",plume->gust},{"loopSeconds",plume->loopSeconds},
                {"sheets",plume->sheets},{"anisotropy",plume->anisotropy},{"seed",plume->seed},
                {"windDirection",plume->windDirection},{"windSpeed",plume->windSpeed}};
        } else if (const auto* generate = std::get_if<graph::CloudShapeGenerateSettings>(&node.settings)) {
            item["proceduralCloud"]={{"species",EnumName(kCloudSpeciesNames,static_cast<uint32_t>(generate->species))},
                {"centerX",generate->centerX},{"centerY",generate->centerY},{"centerZ",generate->centerZ},
                {"size",generate->size},{"length",generate->length},{"width",generate->width},
                {"pointSeparation",generate->pointSeparation},{"distortion",generate->distortion},
                {"flattenBottom",generate->flattenBottom},{"rotation",generate->rotation},
                {"randomScale",generate->randomScale},{"scaleMin",generate->scaleMin},{"scaleMax",generate->scaleMax},
                {"secondaryShapes",generate->secondaryShapes},{"iterations",generate->iterations},
                {"displacement",generate->displacement},{"spread",generate->spread},
                {"smoothnessRatio",generate->smoothnessRatio},{"seed",generate->seed},{"showGuides",generate->showGuides}};
        } else if (const auto* animation = std::get_if<graph::CloudAnimationSettings>(&node.settings)) {
            item["cloudAnimation"]={{"centerX",animation->centerX},{"centerZ",animation->centerZ},
                {"width",animation->width},{"depth",animation->depth},{"speed",animation->speed},
                {"direction",animation->direction},{"playing",animation->playing},
                {"evolveNoise",animation->evolveNoise},{"noiseSpeedRatio",animation->noiseSpeedRatio}};
        } else if (const auto* transform = std::get_if<graph::CloudTransformSettings>(&node.settings)) {
            item["proceduralCloud"]={{"translateX",transform->translateX},{"translateY",transform->translateY},{"translateZ",transform->translateZ},{"showGuides",transform->showGuides}};
        } else if (const auto* cloudNoise = std::get_if<graph::CloudNoiseSettings>(&node.settings)) {
            item["proceduralCloud"]["noiseType"] = EnumName(kProceduralCloudNoiseNames, static_cast<uint32_t>(cloudNoise->noiseType));
            item["proceduralCloud"]["scale"] = cloudNoise->scale;
            item["proceduralCloud"]["displacement"] = cloudNoise->displacement;
            item["proceduralCloud"]["detail"] = cloudNoise->detail;
            item["proceduralCloud"]["feather"] = cloudNoise->feather;
            item["proceduralCloud"]["flattenBottom"] = cloudNoise->flattenBottom;
            item["proceduralCloud"]["bottomHeight"] = cloudNoise->bottomHeight;
            item["proceduralCloud"]["bottomFeather"] = cloudNoise->bottomFeather;
            item["proceduralCloud"]["extinction"] = cloudNoise->extinction;
            item["proceduralCloud"]["indirectLight"] = cloudNoise->indirectLight;
            item["proceduralCloud"]["ambientLight"] = cloudNoise->ambientLight;
            item["proceduralCloud"]["scatterSpread"] = cloudNoise->scatterSpread;
            item["proceduralCloud"]["seed"] = cloudNoise->seed;
        } else if (const auto* cloud = std::get_if<graph::CloudNodeSettings>(&node.settings)) {
            item["cloud"]["enabled"] = cloud->enabled;
            item["cloud"]["coverage"] = cloud->coverage;
            item["cloud"]["centerX"] = cloud->centerX;
            item["cloud"]["centerY"] = cloud->centerY;
            item["cloud"]["centerZ"] = cloud->centerZ;
            item["cloud"]["width"] = cloud->width;
            item["cloud"]["thickness"] = cloud->thickness;
            item["cloud"]["depth"] = cloud->depth;
            item["cloud"]["extinction"] = cloud->extinction;
            item["cloud"]["noiseScale"] = cloud->noiseScale;
            item["cloud"]["shapeStrength"] = cloud->shapeStrength;
            item["cloud"]["detailStrength"] = cloud->detailStrength;
            item["cloud"]["cellCount"] = cloud->cellCount;
            item["cloud"]["noiseType"] = EnumName(kCloudNoiseNames, static_cast<uint32_t>(cloud->noiseType));
            item["cloud"]["edgeSoftness"] = cloud->edgeSoftness;
            item["cloud"]["flatBottom"] = cloud->flatBottom;
            item["cloud"]["bottomFlatness"] = cloud->bottomFlatness;
            item["cloud"]["indirectLight"] = cloud->indirectLight;
            item["cloud"]["ambientLight"] = cloud->ambientLight;
            item["cloud"]["scatterSpread"] = cloud->scatterSpread;
            item["cloud"]["seed"] = cloud->seed;
            item["cloud"]["animate"] = cloud->animate;
            item["cloud"]["motionMode"] = cloud->motionMode == 2 ? "drift" : cloud->motionMode == 1 ? "flow" : "translate";
            item["cloud"]["noiseSpeedRatio"] = cloud->noiseSpeedRatio;
            item["cloud"]["windSpeed"] = cloud->windSpeed;
            item["cloud"]["windDirection"] = cloud->windDirection;
        } else if (const auto* path = std::get_if<graph::PathNodeSettings>(&node.settings)) {
            item["path"] = WritePath(path->path);
        } else if (const auto* roadPath = std::get_if<graph::RoadPathNodeSettings>(&node.settings)) {
            item["path"] = WritePath(roadPath->road.path);
            item["roadProfile"] = WriteRoadProfile(roadPath->road);
        } else if (const auto* shoulder = std::get_if<graph::ShoulderNodeSettings>(&node.settings)) {
            const graph::RoadShoulderSettings& m = shoulder->shoulder;
            item["shoulder"] = {{"side", EnumName(kShoulderSideNames, static_cast<uint32_t>(m.side))},
                                {"width", m.widthMeters}, {"crossSlope", m.crossSlopePercent},
                                {"stepHeight", m.stepHeightMeters}, {"stepWidth", m.stepWidthMeters},
                                {"uvRepeat", m.uvRepeatMeters}, {"material", writeMaterial(m.material)}};
            if (!m.boundaryPath.empty() || !m.boundaryUid.empty())
                item["shoulder"]["boundary"] = {{"path", m.boundaryPath}, {"uid", m.boundaryUid}};
            item["shoulder"]["shape"] = EnumName(kShoulderShapeNames, static_cast<uint32_t>(m.shape));
            // 断面の点は勾配の形のときも残す（形を切り替えても失わない）。
            if (!m.section.empty()) {
                json section = json::array();
                for (const graph::RoadSectionPoint& point : m.section)
                    section.push_back(json::array({point.acrossMeters, point.heightMeters}));
                item["shoulder"]["section"] = std::move(section);
            }
            if (!m.switches.empty()) {
                json switches = json::array();
                for (const graph::RoadShoulderSwitch& change : m.switches) {
                    json entry = {{"at", change.atMeters}, {"transition", change.transitionMeters},
                                  {"material", writeMaterial(change.material)}, {"uvRepeat", change.uvRepeatMeters}};
                    if (!change.boundaryPath.empty() || !change.boundaryUid.empty())
                        entry["boundary"] = {{"path", change.boundaryPath}, {"uid", change.boundaryUid}};
                    switches.push_back(std::move(entry));
                }
                item["shoulder"]["switches"] = std::move(switches);
            }
        } else if (const auto* marking = std::get_if<graph::LaneMarkingNodeSettings>(&node.settings)) {
            const graph::RoadMarkingSettings& m = marking->marking;
            json values = {{"edgeInset", m.edgeInsetMeters}, {"dashLength", m.dashLengthMeters},
                           {"dashGap", m.dashGapMeters},     {"lift", m.liftMeters},
                           {"uvRepeat", m.uvRepeatMeters},   {"uvAlongU", m.uvAlongU}};
            for (size_t i = 0; i < m.lines.size(); ++i) {
                const graph::RoadMarkingLine& line = m.lines[i];
                values[kLineNames[i]] = {{"enabled", line.enabled}, {"dashed", line.dashed},
                                         {"width", line.widthMeters}, {"material", writeMaterial(line.material)}};
            }
            item["laneMarking"] = std::move(values);
        } else if (const auto* roadMesh = std::get_if<graph::RoadMeshNodeSettings>(&node.settings)) {
            const graph::RoadMeshSettings& m = roadMesh->mesh;
            item["roadMesh"] = {{"width", m.widthMeters}, {"lanesForward", m.lanesForward},
                                {"lanesBackward", m.lanesBackward}, {"leftHandTraffic", m.leftHandTraffic},
                                {"surfaceOffset", m.surfaceOffsetMeters},
                                {"uvRepeat", m.uvRepeatMeters}, {"material", writeMaterial(m.material)}};
        }
        nodes.push_back(std::move(item));
    }
    out["nodes"] = std::move(nodes);

    json links = json::array();
    for (const graph::Link& link : graphData.Links()) {
        json item;
        item["id"] = link.id;
        item["start"] = link.startPin;
        item["end"] = link.endPin;
        links.push_back(std::move(item));
    }
    out["links"] = std::move(links);
    // グループ（枠）。無ければキーごと書かない（古いファイルと同じ形のまま）。
    if (!graphData.Groups().empty()) {
        json groups = json::array();
        for (const graph::NodeGroup& group : graphData.Groups()) {
            json item = {{"id", group.id}, {"component", group.component}, {"name", group.name},
                         {"position", {group.x, group.y}}, {"size", {group.width, group.height}}};
            if (group.collapsed) item["collapsed"] = true;
            groups.push_back(std::move(item));
        }
        out["groups"] = std::move(groups);
    }
    return out;
}

// 戻り値はノードを 1 つ以上読めたか。空のグラフ節は「グラフ未使用」とみなし、
// 呼び出し側が旧 layers からの移行に切り替える。
// 評価のレポート用。読み込みで読まなかった / 直した値を記録する先（SetGraphReadIssueSink）。
std::vector<GraphReadIssue>* g_graphReadIssues = nullptr;
constexpr const char* kUnknownKeyMessage = "知らないキー（読まなかった）";

// ファイルに書いてあった値（input）と、読んだ設定を書き戻した値（written）を比べる。
// 書き戻しに無いキーは読んでいない、値が違えば読み込みで直した（範囲外・不正・型違い）。
void DiffReadGraphJson(const json& input, const json& written, const std::string& path,
                       graph::GraphId node, std::vector<GraphReadIssue>& issues) {
    const auto issue = [&](std::string message) { issues.push_back({node, path, std::move(message)}); };
    if (input.is_object()) {
        if (!written.is_object()) {
            issue("オブジェクトとしては読まない（無視した）");
            return;
        }
        for (const auto& [key, value] : input.items()) {
            const std::string child = path.empty() ? key : path + "." + key;
            if (!written.contains(key)) {
                issues.push_back({node, child, kUnknownKeyMessage});
            } else {
                DiffReadGraphJson(value, written[key], child, node, issues);
            }
        }
        return;
    }
    if (input.is_array()) {
        if (!written.is_array()) {
            issue("配列としては読まない（無視した）");
            return;
        }
        if (input.size() != written.size()) {
            issue("要素数 " + std::to_string(input.size()) + " を " + std::to_string(written.size()) + " として読んだ");
        }
        for (size_t i = 0; i < std::min(input.size(), written.size()); ++i) {
            DiffReadGraphJson(input[i], written[i], path + "." + std::to_string(i), node, issues);
        }
        return;
    }
    if (input.is_number() && written.is_number()) {
        const double a = input.get<double>(), b = written.get<double>();
        if (std::abs(a - b) > 1.0e-4 * std::max(1.0, std::abs(a))) {
            issue("値 " + input.dump() + " を " + written.dump() + " に直した（範囲外か不正）");
        }
        return;
    }
    if (input == written) return;
    if (input.type() != written.type()) {
        issue("型が違うので使わなかった（" + input.dump() + " → " + written.dump() + "）");
    } else {
        issue("値 " + input.dump() + " は使えないので " + written.dump() + " にした");
    }
}

bool ReadGraph(const json& source, graph::NodeGraph& graphData, const TextureReader& readTextureSource,
               const std::function<compositor::MaterialAssetId(const json&)>& readMaterialSource,
               const std::function<compositor::PaintMaskId(const json&)>& readPaintSource,
               const graph::TerrainScale& scaleFallback) {
    // ピンを名前で指したリンクや、ID を省いたピン / リンクを正規の形に直してから読む。
    json node = source;
    NormalizeGraphJson(node);
    // 参照（テクスチャ / マテリアル / ペイント）は、書き戻しで元の書き方に戻せるように覚えておく。
    std::unordered_map<compositor::TextureId, json> textureRefs;
    std::unordered_map<compositor::MaterialAssetId, json> materialRefs;
    std::unordered_map<compositor::PaintMaskId, json> paintRefs;
    const TextureReader readTexture = [&](const json& value) {
        const compositor::TextureId id = readTextureSource(value);
        textureRefs.emplace(id, value);
        return id;
    };
    const std::function<compositor::MaterialAssetId(const json&)> readMaterial = [&](const json& value) {
        const compositor::MaterialAssetId id = readMaterialSource(value);
        materialRefs.emplace(id, value);
        return id;
    };
    const std::function<compositor::PaintMaskId(const json&)> readPaint = [&](const json& value) {
        const compositor::PaintMaskId id = readPaintSource(value);
        paintRefs.emplace(id, value);
        return id;
    };
    std::vector<graph::Node> nodes;
    std::vector<graph::Link> links;
    graph::GraphId maxId = 0;

    // **リンクの ID を先に見ておく。** ノードの種類にピンを足した後で古いファイルを
    // 開くと、足りないピンへ「いまの最大 + 1」を振ることになる。リンクを読む前に
    // 振ると、既にあるリンクの ID とぶつかる（ノード / ピン / リンクは同じ ID 空間）。
    if (const json* items = FindMember(node, "links"); items != nullptr && items->is_array()) {
        for (const json& item : *items) {
            if (!item.is_object()) {
                continue;
            }
            maxId = std::max(maxId, static_cast<graph::GraphId>(ReadInt(item, "id", 0)));
            maxId = std::max(maxId, static_cast<graph::GraphId>(ReadInt(item, "start", 0)));
            maxId = std::max(maxId, static_cast<graph::GraphId>(ReadInt(item, "end", 0)));
        }
    }

    if (const json* items = FindMember(node, "nodes"); items != nullptr && items->is_array()) {
        for (const json& item : *items) {
            if (!item.is_object()) {
                continue;
            }
            const std::string kindName = ReadString(item, "kind");
            const graph::NodeDefinition* definition = graph::FindNodeDefinitionByName(kindName);
            const int id = ReadInt(item, "id", 0);
            if (id <= 0) {
                continue;
            }
            if (definition == nullptr || definition->kind == graph::NodeKind::Missing) {
                // 知らない種類（廃止した種類、または将来のビルドで増えた種類）は捨てずに
                // ピンのないエラー表示のノードとして残す。リンクは繋がらないまま消える。
                definition = graph::FindNodeDefinition(graph::NodeKind::Missing);
                TG_LOG_WARN(ui::Tr("扱えないノードの種類です: %s (id %d)", "Unsupported node type: %s (id %d)"), kindName.c_str(), id);
            }
            graph::Node created;
            created.component = ReadInt(item, "component", 0);
            created.id = id;
            created.kind = definition->kind;
            maxId = std::max(maxId, created.id);
            if (const json* position = FindMember(item, "position");
                position != nullptr && position->is_array() && position->size() >= 2 &&
                (*position)[0].is_number() && (*position)[1].is_number()) {
                created.posX = (*position)[0].get<float>();
                created.posY = (*position)[1].get<float>();
                // 壊れた座標（非有限・極端に大きい値）は「位置なし」へ落とす。
                // エディタへ流し込むとキャンバスの座標計算が壊れるため、
                // パネル側がビュー中央へ置き直す。
                created.positionValid = std::isfinite(created.posX) &&
                                        std::isfinite(created.posY) &&
                                        std::abs(created.posX) <= 1.0e6f &&
                                        std::abs(created.posY) <= 1.0e6f;
            }
            created.note = ReadString(item, "note", "");
            created.bypass = ReadBool(item, "bypass", false);

            // ピンは定義から再生成し、ID だけファイルの値を使う。
            // 欠けているぶんは後で maxId から振り直す（リンクは繋がらないまま消える）。
            const json* inputIds = FindMember(item, "inputs");
            const json* outputIds = FindMember(item, "outputs");
            size_t inputIndex = 0;
            size_t outputIndex = 0;
            for (const graph::PinDefinition& pin : definition->pins) {
                graph::Pin createdPin;
                createdPin.nodeId = created.id;
                createdPin.kind = pin.kind;
                createdPin.valueType = pin.valueType;
                createdPin.label = pin.label;
                const json* ids = (pin.kind == graph::PinKind::Input) ? inputIds : outputIds;
                size_t& index = (pin.kind == graph::PinKind::Input) ? inputIndex : outputIndex;
                if (ids != nullptr && ids->is_array() && index < ids->size() &&
                    (*ids)[index].is_number_integer()) {
                    createdPin.id = (*ids)[index].get<int>();
                }
                ++index;
                maxId = std::max(maxId, createdPin.id);
                if (pin.kind == graph::PinKind::Input) {
                    created.inputs.push_back(std::move(createdPin));
                } else {
                    created.outputs.push_back(std::move(createdPin));
                }
            }

            // Cloud Merge / Model Merge の可変入力をすべて復元してからリンクを解決する。
            // 旧形式の固定A/Bピンも同じIDで引き継ぐ。
            if ((created.kind==graph::NodeKind::CloudMerge || created.kind==graph::NodeKind::ModelMerge) && inputIds && inputIds->is_array()) {
                for (size_t i=created.inputs.size();i<inputIds->size();++i) {
                    graph::Pin pin;
                    pin.nodeId=created.id; pin.kind=graph::PinKind::Input;
                    pin.valueType=created.kind==graph::NodeKind::ModelMerge ? graph::ValueType::Instances : graph::ValueType::CloudShape;
                    if ((*inputIds)[i].is_number_integer()) pin.id=(*inputIds)[i].get<int>();
                    maxId=std::max(maxId,pin.id);
                    created.inputs.push_back(std::move(pin));
                }
            }

            if (created.kind == graph::NodeKind::ModelScatter) {
                graph::ModelScatterSettings settings;
                if (const auto* values = FindMember(item, "modelScatter"); values && values->is_object()) {
                    settings.seed = ReadInt(*values,"seed",1);
                    settings.scaleMin = std::clamp(ReadFloat(*values,"scaleMin",0.8f),graph::kModelScatterScaleMin,graph::kModelScatterScaleMax);
                    settings.scaleMax = std::clamp(ReadFloat(*values,"scaleMax",1.2f),settings.scaleMin,graph::kModelScatterScaleMax);
                    settings.maxDistance = std::clamp(ReadFloat(*values,"maxDistance",0),0.0f,100000.0f);
                    settings.sizeAtZero = std::clamp(ReadFloat(*values,"sizeAtZero",1),0.05f,1.0f);
                    settings.alignToNormal = std::clamp(ReadFloat(*values,"alignToNormal",1),0.0f,1.0f);
                    settings.offset = std::clamp(ReadFloat(*values,"offset",0),-10000.0f,10000.0f);
                    settings.usePointSize = ReadBool(*values,"usePointSize",true);
                    settings.lod = std::clamp(ReadInt(*values,"lod",0),0,16);
                    // キーの無い既存ファイルは固定 LOD のまま開く（見た目を変えない）。
                    settings.autoLod = ReadBool(*values,"autoLod",false);
                    settings.lodBias = std::clamp(ReadFloat(*values,"lodBias",1),0.01f,100.0f);
                    if (const auto* choices = FindMember(*values,"models"); choices && choices->is_array()) {
                        for (const auto& choice : *choices) {
                            if (!choice.is_object()) continue;
                            const auto* modelId = FindMember(choice,"model");
                            // コンポーネント展開で再採番したIDは符号付き整数になる。
                            if (modelId && modelId->is_number_integer() && *modelId >= 0)
                                settings.models.push_back({modelId->get<uint64_t>(),std::clamp(ReadFloat(choice,"weight",1),0.0f,1000.0f)});
                        }
                    }
                }
                created.settings = std::move(settings);
            } else if (created.kind == graph::NodeKind::ModelPlace) {
                graph::ModelPlaceSettings settings;
                if (const auto* values = FindMember(item, "modelPlace"); values && values->is_object()) {
                    // コンポーネント展開で再採番したIDは符号付き整数になる。
                    if (const auto* modelId = FindMember(*values,"model"); modelId && modelId->is_number_integer() && *modelId >= 0)
                        settings.model = modelId->get<uint64_t>();
                    settings.offset = std::clamp(ReadFloat(*values,"offset",0),-10000.0f,10000.0f);
                    settings.maxDistance = std::clamp(ReadFloat(*values,"maxDistance",0),0.0f,100000.0f);
                    settings.lod = std::clamp(ReadInt(*values,"lod",0),0,16);
                    settings.autoLod = ReadBool(*values,"autoLod",true);
                    settings.lodBias = std::clamp(ReadFloat(*values,"lodBias",1),0.01f,100.0f);
                    settings.padMarginMeters = std::clamp(ReadFloat(*values,"padMargin",2),0.0f,graph::kModelPlacePadMarginMax);
                    if (const auto* placements = FindMember(*values,"placements"); placements && placements->is_array()) {
                        for (const auto& entry : *placements) {
                            if (!entry.is_object() || settings.placements.size() >= graph::kModelPlaceMaxPlacements) continue;
                            graph::ModelPlacement placement;
                            placement.u = std::clamp(ReadFloat(entry,"u",0.5f),0.0f,1.0f);
                            placement.v = std::clamp(ReadFloat(entry,"v",0.5f),0.0f,1.0f);
                            placement.elevationMeters = std::clamp(ReadFloat(entry,"elevation",0),-20000.0f,20000.0f);
                            placement.yawDegrees = std::clamp(ReadFloat(entry,"yaw",0),-360.0f,360.0f);
                            placement.scale = std::clamp(ReadFloat(entry,"scale",1),graph::kModelPlaceScaleMin,graph::kModelPlaceScaleMax);
                            settings.placements.push_back(placement);
                        }
                    }
                    if (const auto* polygon = FindMember(*values,"padPolygon"); polygon && polygon->is_array()) {
                        for (const auto& point : *polygon)
                            if (point.is_array() && point.size() == 2 && point[0].is_number() && point[1].is_number())
                                settings.padPolygon.push_back({point[0].get<float>(), point[1].get<float>()});
                        if (settings.padPolygon.size() < 3) settings.padPolygon.clear();
                    }
                }
                created.settings = std::move(settings);
            } else if (graph::IsLayerNodeKind(created.kind)) {
                const bool isMountain = created.kind == graph::NodeKind::Mountain;
                graph::LayerNodeSettings settings = isMountain ? graph::MakeMountainNodeSettings() : graph::LayerNodeSettings{};
                if (isMountain) {
                    if (const json* values = FindMember(item, "mountain"); values && values->is_object()) {
                        auto& p = settings.mountain;
                        p.spacing = std::clamp(ReadFloat(*values, "spacing", p.spacing), 50.0f, 16000.0f);
                        p.ridge = std::clamp(ReadFloat(*values, "ridge", p.ridge), 0.0f, 1.0f);
                        p.sharpness = std::clamp(ReadFloat(*values, "sharpness", p.sharpness), 0.5f, 4.0f);
                        p.direction = std::clamp(ReadFloat(*values, "direction", p.direction), -180.0f, 180.0f);
                        p.elongation = std::clamp(ReadFloat(*values, "elongation", p.elongation), 1.0f, 5.0f);
                        p.warp = std::clamp(ReadFloat(*values, "warp", p.warp), 0.0f, 1.5f);
                        p.detail = std::clamp(ReadFloat(*values, "detail", p.detail), 0.0f, 0.8f);
                        p.seed = std::clamp(ReadInt(*values, "seed", p.seed), 0, 65535);
                    }
                }
                if (const json* layer = FindMember(item, "layer");
                    layer != nullptr && layer->is_object()) {
                    settings.layer = ReadLayer(*layer, readTexture, readMaterial, readPaint);
                }
                // scale を持たないのは、実寸をノードへ移す前に保存されたファイル。
                // **プレビュー設定の値を引き継ぐ**（既定値を入れると地形の
                // 大きさが勝手に変わってしまう）。
                const auto sourceScale = isMountain ? settings.scale : scaleFallback;
                settings.scale = sourceScale;
                if (const json* scale = FindMember(item, "scale");
                    scale != nullptr && scale->is_object()) {
                    settings.scale.sizeMeters =
                        ReadFloat(*scale, "size", sourceScale.sizeMeters);
                    settings.scale.heightMeters =
                        ReadFloat(*scale, "height", sourceScale.heightMeters);
                    settings.scale.baseElevationMeters =
                        std::clamp(ReadFloat(*scale, "baseElevation", 0.0f), -12000.0f, 9000.0f);
                    if (const json* location = FindMember(*scale, "location");
                        location != nullptr && location->is_object()) {
                        settings.scale.hasLocation = true;
                        settings.scale.latitude =
                            std::clamp(ReadDouble(*location, "latitude", 0.0), -90.0, 90.0);
                        settings.scale.longitude =
                            std::clamp(ReadDouble(*location, "longitude", 0.0), -180.0, 180.0);
                    }
                }
                // 種類とレイヤー種別は常に一致させる（ファイルの食い違いは種類を信じる）。
                settings.layer.kind = graph::LayerKindFor(created.kind);
                created.settings = std::move(settings);
            } else if (graph::IsMaskNodeKind(created.kind)) {
                graph::MaskNodeSettings settings;
                settings.map = ReadMapSlot(item, "map", readTexture);
                settings.noise = ReadNoise(item, "noise", graph::MaskNodeSettings().noise);
                settings.fluvial = ReadFluvial(item, "fluvial");
                settings.wind = ReadWind(item, "wind");
                settings.flowline = ReadFlowline(item);
                settings.height = ReadHeightMask(item, "height");
                settings.slope = ReadSlope(item, "slope");
                settings.curvature = ReadCurvature(item, "curvature");
                settings.levels = ReadLevels(item, "levels");
                settings.blur = ReadMaskBlur(item, "blur");
                settings.blend = ReadBlend(item, "blend");
                settings.pathMask = ReadPathMask(item, "maskPath");
                settings.areaMask = ReadAreaMask(item, "maskArea");
                settings.meshMask = ReadMeshMask(item, "maskMesh");
                created.settings = std::move(settings);
            } else if (created.kind == graph::NodeKind::CloudMerge) {
                graph::CloudMergeSettings settings;
                if (const auto* shape = FindMember(item, "proceduralCloud"); shape && shape->is_object()) {
                    settings.smoothness = std::clamp(ReadFloat(*shape, "smoothness", settings.smoothness), 0.0f, 500.0f);
                }
                created.settings = settings;
            } else if (created.kind == graph::NodeKind::CloudMapGenerate) {
                graph::CloudMapSettings settings;
                if (const auto* shape=FindMember(item,"proceduralCloud"); shape && shape->is_object()) {
                    settings.width=std::clamp(ReadFloat(*shape,"width",settings.width),100.0f,100000.0f);
                    settings.depth=std::clamp(ReadFloat(*shape,"depth",settings.depth),100.0f,100000.0f);
                    settings.centerX=std::clamp(ReadFloat(*shape,"centerX",settings.centerX),-100000.0f,100000.0f);
                    settings.centerZ=std::clamp(ReadFloat(*shape,"centerZ",settings.centerZ),-100000.0f,100000.0f);
                    settings.connectionDistance=std::clamp(ReadFloat(*shape,"connectionDistance",settings.connectionDistance),1.0f,10000.0f);
                    settings.bottomHeight=std::clamp(ReadFloat(*shape,"bottomHeight",settings.bottomHeight),-10000.0f,20000.0f);
                    settings.bottomThickness=std::clamp(ReadFloat(*shape,"bottomThickness",settings.bottomThickness),2.0f,2000.0f);
                    settings.columnsPerKm=std::clamp(ReadFloat(*shape,"columnsPerKm",settings.columnsPerKm),0.0f,50.0f);
                    settings.minGrowth=std::clamp(ReadFloat(*shape,"minGrowth",settings.minGrowth),0.0f,5000.0f);
                    settings.maxGrowth=std::clamp(ReadFloat(*shape,"maxGrowth",settings.maxGrowth),0.0f,5000.0f);
                    settings.maxHeightRatio=std::clamp(ReadFloat(*shape,"maxHeightRatio",settings.maxHeightRatio),0.0f,1.0f);
                    settings.maxThicknessRatio=std::clamp(ReadFloat(*shape,"maxThicknessRatio",settings.maxThicknessRatio),0.01f,1.0f);
                    settings.columnRadius=std::clamp(ReadFloat(*shape,"columnRadius",settings.columnRadius),10.0f,1000.0f);
                    settings.isolatedRadius=std::clamp(ReadFloat(*shape,"isolatedRadius",settings.isolatedRadius),1.0f,1000.0f);
                    settings.smoothness=std::clamp(ReadFloat(*shape,"smoothness",settings.smoothness),0.0f,500.0f);
                    settings.pointCount=std::clamp(ReadInt(*shape,"pointCount",settings.pointCount),0,10000);
                    settings.seed=std::clamp(ReadInt(*shape,"seed",settings.seed),0,10000);
                    settings.showGuides=ReadBool(*shape,"showGuides",settings.showGuides);
                    settings.removeIsolated=ReadBool(*shape,"removeIsolated",settings.removeIsolated);
                }
                created.settings=settings;
            } else if (created.kind == graph::NodeKind::CloudWeatherLayer) {
                graph::CloudWeatherSettings settings;
                if (const auto* value=FindMember(item,"cloudWeather"); value && value->is_object()) {
                    settings.centerX=std::clamp(ReadFloat(*value,"centerX",settings.centerX),-100000.0f,100000.0f);
                    settings.centerZ=std::clamp(ReadFloat(*value,"centerZ",settings.centerZ),-100000.0f,100000.0f);
                    settings.width=std::clamp(ReadFloat(*value,"width",settings.width),100.0f,200000.0f);
                    settings.depth=std::clamp(ReadFloat(*value,"depth",settings.depth),100.0f,200000.0f);
                    settings.bottomHeight=std::clamp(ReadFloat(*value,"bottomHeight",settings.bottomHeight),-10000.0f,20000.0f);
                    settings.maxThickness=std::clamp(ReadFloat(*value,"maxThickness",settings.maxThickness),100.0f,20000.0f);
                    settings.coverage=std::clamp(ReadFloat(*value,"coverage",settings.coverage),0.0f,1.0f);
                    settings.cloudType=std::clamp(ReadFloat(*value,"cloudType",settings.cloudType),0.0f,1.0f);
                    settings.anvil=std::clamp(ReadFloat(*value,"anvil",settings.anvil),0.0f,1.0f);
                    settings.wisp=std::clamp(ReadFloat(*value,"wisp",settings.wisp),0.0f,1.0f);
                    settings.streets=std::clamp(ReadFloat(*value,"streets",settings.streets),0.0f,1.0f);
                    settings.variation=std::clamp(ReadFloat(*value,"variation",settings.variation),0.0f,1.0f);
                    settings.noiseScale=std::clamp(ReadFloat(*value,"noiseScale",settings.noiseScale),100.0f,50000.0f);
                    settings.detailScale=std::clamp(ReadFloat(*value,"detailScale",settings.detailScale),20.0f,5000.0f);
                    settings.distanceLod=ReadBool(*value,"distanceLod",settings.distanceLod);
                    settings.farDistance=std::clamp(ReadFloat(*value,"farDistance",settings.farDistance),0.0f,200000.0f);
                    settings.noiseType=static_cast<int>(EnumValue(kCloudNoiseNames,*value,"noiseType",static_cast<uint32_t>(settings.noiseType)));
                    settings.detailStrength=std::clamp(ReadFloat(*value,"detailStrength",settings.detailStrength),0.0f,1.0f);
                    settings.edgeSoftness=std::clamp(ReadFloat(*value,"edgeSoftness",settings.edgeSoftness),0.01f,1.0f);
                    settings.extinction=std::clamp(ReadFloat(*value,"extinction",settings.extinction),0.0001f,0.2f);
                    settings.indirectLight=std::clamp(ReadFloat(*value,"indirectLight",settings.indirectLight),0.0f,1.0f);
                    settings.ambientLight=std::clamp(ReadFloat(*value,"ambientLight",settings.ambientLight),0.0f,5.0f);
                    settings.scatterSpread=std::clamp(ReadFloat(*value,"scatterSpread",settings.scatterSpread),0.05f,0.9f);
                    settings.seed=std::clamp(ReadInt(*value,"seed",settings.seed),0,10000);
                    settings.animate=ReadBool(*value,"animate",settings.animate);
                    settings.loopPosition=std::clamp(ReadFloat(*value,"loopPosition",settings.loopPosition),0.0f,1.0f);
                    settings.loopDuration=std::clamp(ReadFloat(*value,"loopDuration",settings.loopDuration),0.1f,3600.0f);
                    settings.windSpeed=std::clamp(ReadFloat(*value,"windSpeed",settings.windSpeed),0.0f,1000.0f);
                    settings.windDirection=std::clamp(ReadFloat(*value,"windDirection",settings.windDirection),0.0f,360.0f);
                    settings.evolveNoise=ReadBool(*value,"evolveNoise",settings.evolveNoise);
                    settings.noiseSpeedRatio=std::clamp(ReadFloat(*value,"noiseSpeedRatio",settings.noiseSpeedRatio),0.0f,1.0f);
                }
                created.settings=settings;
            } else if (created.kind == graph::NodeKind::CloudShapeGenerate) {
                graph::CloudShapeGenerateSettings settings;
                if (const auto* shape=FindMember(item,"proceduralCloud"); shape && shape->is_object()) {
                    settings.species=static_cast<int>(EnumValue(kCloudSpeciesNames,*shape,"species",static_cast<uint32_t>(settings.species)));
                    settings.centerX=std::clamp(ReadFloat(*shape,"centerX",settings.centerX),-100000.0f,100000.0f);
                    settings.centerY=std::clamp(ReadFloat(*shape,"centerY",settings.centerY),-10000.0f,20000.0f);
                    settings.centerZ=std::clamp(ReadFloat(*shape,"centerZ",settings.centerZ),-100000.0f,100000.0f);
                    settings.size=std::clamp(ReadFloat(*shape,"size",settings.size),10.0f,5000.0f);
                    settings.length=std::clamp(ReadFloat(*shape,"length",settings.length),0.1f,5.0f);
                    settings.width=std::clamp(ReadFloat(*shape,"width",settings.width),0.1f,5.0f);
                    settings.pointSeparation=std::clamp(ReadFloat(*shape,"pointSeparation",settings.pointSeparation),0.05f,1.0f);
                    settings.distortion=std::clamp(ReadFloat(*shape,"distortion",settings.distortion),0.0f,1.0f);
                    settings.flattenBottom=std::clamp(ReadFloat(*shape,"flattenBottom",settings.flattenBottom),0.0f,0.9f);
                    settings.rotation=std::clamp(ReadFloat(*shape,"rotation",settings.rotation),-180.0f,180.0f);
                    settings.randomScale=ReadBool(*shape,"randomScale",settings.randomScale);
                    settings.scaleMin=std::clamp(ReadFloat(*shape,"scaleMin",settings.scaleMin),0.1f,3.0f);
                    settings.scaleMax=std::clamp(ReadFloat(*shape,"scaleMax",settings.scaleMax),0.1f,3.0f);
                    settings.secondaryShapes=ReadBool(*shape,"secondaryShapes",settings.secondaryShapes);
                    settings.iterations=std::clamp(ReadInt(*shape,"iterations",settings.iterations),1,3);
                    settings.displacement=std::clamp(ReadFloat(*shape,"displacement",settings.displacement),0.0f,1.0f);
                    settings.spread=std::clamp(ReadFloat(*shape,"spread",settings.spread),0.0f,1.0f);
                    // 旧形式はメートル指定。球の半径で割って比率へ換算する。
                    const float sphereRadius=std::max(1.0f,settings.size*settings.pointSeparation);
                    const float legacyRatio=ReadFloat(*shape,"smoothness",settings.smoothnessRatio*sphereRadius)/sphereRadius;
                    settings.smoothnessRatio=std::clamp(ReadFloat(*shape,"smoothnessRatio",legacyRatio),0.0f,3.0f);
                    settings.seed=std::clamp(ReadInt(*shape,"seed",settings.seed),0,10000);
                    settings.showGuides=ReadBool(*shape,"showGuides",settings.showGuides);
                }
                created.settings=settings;
            } else if (created.kind == graph::NodeKind::CloudAnimation) {
                graph::CloudAnimationSettings settings;
                if (const auto* value=FindMember(item,"cloudAnimation");value && value->is_object()) {
                    settings.centerX=std::clamp(ReadFloat(*value,"centerX",settings.centerX),-100000.0f,100000.0f);
                    settings.centerZ=std::clamp(ReadFloat(*value,"centerZ",settings.centerZ),-100000.0f,100000.0f);
                    settings.width=std::clamp(ReadFloat(*value,"width",settings.width),100.0f,100000.0f);
                    settings.depth=std::clamp(ReadFloat(*value,"depth",settings.depth),100.0f,100000.0f);
                    settings.speed=std::clamp(ReadFloat(*value,"speed",settings.speed),0.0f,1000.0f);
                    settings.direction=std::clamp(ReadFloat(*value,"direction",settings.direction),0.0f,360.0f);
                    settings.playing=ReadBool(*value,"playing",settings.playing);
                    settings.evolveNoise=ReadBool(*value,"evolveNoise",settings.evolveNoise);
                    settings.noiseSpeedRatio=std::clamp(ReadFloat(*value,"noiseSpeedRatio",settings.noiseSpeedRatio),0.0f,1.0f);
                }
                created.settings=settings;
            } else if (created.kind == graph::NodeKind::CloudTransform) {
                graph::CloudTransformSettings settings;
                if (const auto* shape=FindMember(item,"proceduralCloud"); shape && shape->is_object()) {
                    settings.translateX=std::clamp(ReadFloat(*shape,"translateX",0),-10000.0f,10000.0f);
                    settings.translateY=std::clamp(ReadFloat(*shape,"translateY",0),-10000.0f,10000.0f);
                    settings.translateZ=std::clamp(ReadFloat(*shape,"translateZ",0),-10000.0f,10000.0f);
                    settings.showGuides=ReadBool(*shape,"showGuides",settings.showGuides);
                }
                created.settings=settings;
            } else if (created.kind == graph::NodeKind::CloudNoise) {
                graph::CloudNoiseSettings settings;
                if (const auto* shape = FindMember(item, "proceduralCloud"); shape && shape->is_object()) {
                    settings.noiseType = static_cast<int>(EnumValue(kProceduralCloudNoiseNames, *shape, "noiseType", 0));
                    settings.scale = std::clamp(ReadFloat(*shape, "scale", settings.scale), 10.0f, 5000.0f);
                    settings.displacement = std::clamp(ReadFloat(*shape, "displacement", settings.displacement), 0.0f, 500.0f);
                    settings.detail = std::clamp(ReadFloat(*shape, "detail", settings.detail), 0.0f, 200.0f);
                    settings.feather = std::clamp(ReadFloat(*shape, "feather", settings.feather), 1.0f, 300.0f);
                    settings.flattenBottom=ReadBool(*shape,"flattenBottom",settings.flattenBottom);
                    settings.bottomHeight=std::clamp(ReadFloat(*shape,"bottomHeight",settings.bottomHeight),-20000.0f,20000.0f);
                    settings.bottomFeather=std::clamp(ReadFloat(*shape,"bottomFeather",settings.bottomFeather),0.0f,300.0f);
                    settings.extinction = std::clamp(ReadFloat(*shape, "extinction", settings.extinction), 0.0001f, 0.2f);
                    settings.indirectLight = std::clamp(ReadFloat(*shape, "indirectLight", settings.indirectLight), 0.0f, 1.0f);
                    settings.ambientLight = std::clamp(ReadFloat(*shape, "ambientLight", settings.ambientLight), 0.0f, 5.0f);
                    settings.scatterSpread = std::clamp(ReadFloat(*shape, "scatterSpread", settings.scatterSpread), 0.05f, 0.9f);
                    settings.seed = std::clamp(ReadInt(*shape, "seed", settings.seed), 0, 10000);
                }
                created.settings = settings;
            } else if (created.kind == graph::NodeKind::Cloud || created.kind == graph::NodeKind::CloudLayer) {
                graph::CloudNodeSettings settings;
                settings.flatBottom = false; // 未指定の既存ノードは従来形状を維持する。
                if (const json* cloud = FindMember(item, "cloud"); cloud && cloud->is_object()) {
                    settings.enabled = ReadBool(*cloud, "enabled", settings.enabled);
                    settings.coverage = std::clamp(ReadFloat(*cloud, "coverage", settings.coverage), 0.0f, 1.0f);
                    settings.animate = ReadBool(*cloud, "animate", settings.animate);
                    const auto motionMode = ReadString(*cloud, "motionMode", "translate");
                    settings.motionMode = motionMode == "drift" ? 2 : motionMode == "flow" ? 1 : 0;
                    settings.noiseSpeedRatio = std::clamp(ReadFloat(*cloud, "noiseSpeedRatio", settings.noiseSpeedRatio), 0.0f, 1.0f);
                    settings.windSpeed = std::clamp(ReadFloat(*cloud, "windSpeed", settings.windSpeed), 0.0f, 1000.0f);
                    settings.windDirection = std::clamp(ReadFloat(*cloud, "windDirection", settings.windDirection), -180.0f, 180.0f);
                    settings.seed = std::clamp(ReadInt(*cloud, "seed", settings.seed), 0, 10000);
                    settings.centerX = std::clamp(ReadFloat(*cloud, "centerX", settings.centerX), -10000.0f, 10000.0f);
                    settings.centerY = std::clamp(ReadFloat(*cloud, "centerY", settings.centerY), -10000.0f, 10000.0f);
                    settings.centerZ = std::clamp(ReadFloat(*cloud, "centerZ", settings.centerZ), -10000.0f, 10000.0f);
                    settings.width = std::clamp(ReadFloat(*cloud, "width", settings.width), 10.0f, 20000.0f);
                    settings.thickness = std::clamp(ReadFloat(*cloud, "thickness", settings.thickness), 10.0f, 20000.0f);
                    settings.depth = std::clamp(ReadFloat(*cloud, "depth", settings.depth), 10.0f, 20000.0f);
                    settings.noiseScale = std::clamp(ReadFloat(*cloud, "noiseScale", settings.noiseScale), 10.0f, 20000.0f);
                    settings.extinction = std::clamp(ReadFloat(*cloud, "extinction", settings.extinction), 0.0001f, 0.2f);
                    settings.shapeStrength = std::clamp(ReadFloat(*cloud, "shapeStrength", settings.shapeStrength), 0.0f, 1.0f);
                    settings.detailStrength = std::clamp(ReadFloat(*cloud, "detailStrength", settings.detailStrength), 0.0f, 1.0f);
                    settings.cellCount = static_cast<int>(std::clamp(ReadUInt(*cloud, "cellCount", 10), 1u, 32u));
                    settings.noiseType = static_cast<int>(EnumValue(kCloudNoiseNames, *cloud, "noiseType", 0));
                    settings.edgeSoftness = std::clamp(ReadFloat(*cloud, "edgeSoftness", settings.edgeSoftness), 0.02f, 1.0f);
                    settings.flatBottom = ReadBool(*cloud, "flatBottom", false);
                    settings.bottomFlatness = std::clamp(ReadFloat(*cloud, "bottomFlatness", settings.bottomFlatness), 0.0f, 1.0f);
                    settings.indirectLight = std::clamp(ReadFloat(*cloud, "indirectLight", settings.indirectLight), 0.0f, 1.0f);
                    settings.ambientLight = std::clamp(ReadFloat(*cloud, "ambientLight", settings.ambientLight), 0.0f, 5.0f);
                    settings.scatterSpread = std::clamp(ReadFloat(*cloud, "scatterSpread", settings.scatterSpread), 0.05f, 0.9f);
                }
                created.settings = settings;
            } else if (created.kind == graph::NodeKind::Path) {
                graph::PathNodeSettings settings;
                settings.path = ReadPath(item, "path");
                created.settings = std::move(settings);
            } else if (created.kind == graph::NodeKind::RoadPath) {
                graph::RoadPathNodeSettings settings;
                settings.road = ReadRoadPath(item);
                created.settings = std::move(settings);
            } else if (created.kind == graph::NodeKind::Shoulder) {
                graph::ShoulderNodeSettings settings;
                graph::RoadShoulderSettings& m = settings.shoulder;
                if (const json* values = FindMember(item, "shoulder"); values != nullptr && values->is_object()) {
                    const graph::RoadShoulderSettings d;
                    m.side = static_cast<graph::RoadShoulderSide>(
                        EnumValue(kShoulderSideNames, *values, "side", static_cast<uint32_t>(d.side)));
                    m.widthMeters = std::clamp(ReadFloat(*values, "width", d.widthMeters), graph::kShoulderMinWidthMeters,
                                               graph::kShoulderMaxWidthMeters);
                    m.crossSlopePercent = std::clamp(ReadFloat(*values, "crossSlope", d.crossSlopePercent), -50.0f, 50.0f);
                    m.stepHeightMeters = std::clamp(ReadFloat(*values, "stepHeight", d.stepHeightMeters), 0.0f, 0.5f);
                    m.stepWidthMeters = std::clamp(ReadFloat(*values, "stepWidth", d.stepWidthMeters), 0.005f, 1.0f);
                    m.uvRepeatMeters = std::clamp(ReadFloat(*values, "uvRepeat", d.uvRepeatMeters), 0.1f, 100.0f);
                    if (const json* material = FindMember(*values, "material"); material != nullptr)
                        m.material = readMaterial(*material);
                    if (const json* boundary = FindMember(*values, "boundary"); boundary != nullptr && boundary->is_object()) {
                        m.boundaryPath = ReadString(*boundary, "path", "");
                        m.boundaryUid = ReadString(*boundary, "uid", "");
                    }
                    m.shape = static_cast<graph::RoadShoulderShape>(
                        EnumValue(kShoulderShapeNames, *values, "shape", static_cast<uint32_t>(d.shape)));
                    if (const json* section = FindMember(*values, "section"); section != nullptr && section->is_array()) {
                        for (const json& point : *section) {
                            if (m.section.size() >= graph::kShoulderMaxSectionPoints) break;
                            if (!point.is_array() || point.size() != 2 || !point[0].is_number() || !point[1].is_number())
                                continue;
                            m.section.push_back(
                                {std::clamp(point[0].get<float>(), 0.0f, graph::kShoulderMaxWidthMeters),
                                 std::clamp(point[1].get<float>(), -graph::kShoulderMaxSectionHeight,
                                            graph::kShoulderMaxSectionHeight)});
                        }
                    }
                    // 断面の点が無ければ勾配の形に戻す。
                    if (m.section.empty()) m.shape = graph::RoadShoulderShape::Slope;
                    if (const json* switches = FindMember(*values, "switches"); switches != nullptr && switches->is_array()) {
                        const graph::RoadShoulderSwitch sd;
                        for (const json& entry : *switches) {
                            if (m.switches.size() >= graph::kShoulderMaxSwitches) break;
                            if (!entry.is_object()) continue;
                            graph::RoadShoulderSwitch change;
                            change.atMeters = std::max(ReadFloat(entry, "at", sd.atMeters), 0.0f);
                            change.transitionMeters = std::clamp(ReadFloat(entry, "transition", sd.transitionMeters), 0.0f,
                                                                 graph::kShoulderMaxTransitionMeters);
                            change.uvRepeatMeters = std::clamp(ReadFloat(entry, "uvRepeat", sd.uvRepeatMeters), 0.1f, 100.0f);
                            if (const json* material = FindMember(entry, "material"); material != nullptr)
                                change.material = readMaterial(*material);
                            if (const json* boundary = FindMember(entry, "boundary"); boundary != nullptr && boundary->is_object()) {
                                change.boundaryPath = ReadString(*boundary, "path", "");
                                change.boundaryUid = ReadString(*boundary, "uid", "");
                            }
                            m.switches.push_back(std::move(change));
                        }
                    }
                }
                created.settings = std::move(settings);
            } else if (created.kind == graph::NodeKind::LaneMarking) {
                graph::LaneMarkingNodeSettings settings;
                graph::RoadMarkingSettings& m = settings.marking;
                if (const json* values = FindMember(item, "laneMarking"); values != nullptr && values->is_object()) {
                    const graph::RoadMarkingSettings d;
                    for (size_t i = 0; i < m.lines.size(); ++i) {
                        const json* line = FindMember(*values, kLineNames[i]);
                        if (line == nullptr || !line->is_object()) continue;
                        graph::RoadMarkingLine& l = m.lines[i];
                        l.enabled = ReadBool(*line, "enabled", d.lines[i].enabled);
                        l.dashed = ReadBool(*line, "dashed", d.lines[i].dashed);
                        l.widthMeters = std::clamp(ReadFloat(*line, "width", d.lines[i].widthMeters), 0.05f, 1.0f);
                        if (const json* material = FindMember(*line, "material"); material != nullptr)
                            l.material = readMaterial(*material);
                    }
                    m.edgeInsetMeters = std::clamp(ReadFloat(*values, "edgeInset", d.edgeInsetMeters), 0.0f, 30.0f);
                    m.dashLengthMeters = std::clamp(ReadFloat(*values, "dashLength", d.dashLengthMeters), 0.1f, 100.0f);
                    m.dashGapMeters = std::clamp(ReadFloat(*values, "dashGap", d.dashGapMeters), 0.0f, 100.0f);
                    m.liftMeters = std::clamp(ReadFloat(*values, "lift", d.liftMeters), 0.0f, 0.1f);
                    m.uvRepeatMeters = std::clamp(ReadFloat(*values, "uvRepeat", d.uvRepeatMeters), 0.1f, 100.0f);
                    m.uvAlongU = ReadBool(*values, "uvAlongU", d.uvAlongU);
                }
                created.settings = std::move(settings);
            } else if (created.kind == graph::NodeKind::RoadMesh) {
                graph::RoadMeshNodeSettings settings;
                graph::RoadMeshSettings& m = settings.mesh;
                if (const json* values = FindMember(item, "roadMesh"); values != nullptr && values->is_object()) {
                    const graph::RoadMeshSettings d;
                    m.widthMeters = std::clamp(ReadFloat(*values, "width", d.widthMeters), graph::kRoadMinWidthMeters,
                                               graph::kRoadMaxWidthMeters);
                    m.lanesForward = std::clamp(ReadInt(*values, "lanesForward", d.lanesForward), 1, 8);
                    m.lanesBackward = std::clamp(ReadInt(*values, "lanesBackward", d.lanesBackward), 0, 8);
                    m.leftHandTraffic = ReadBool(*values, "leftHandTraffic", d.leftHandTraffic);
                    m.surfaceOffsetMeters = std::clamp(ReadFloat(*values, "surfaceOffset", d.surfaceOffsetMeters), 0.0f, 5.0f);
                    m.uvRepeatMeters = std::clamp(ReadFloat(*values, "uvRepeat", d.uvRepeatMeters), 0.1f, 100.0f);
                    if (const json* material = FindMember(*values, "material"); material != nullptr)
                        m.material = readMaterial(*material);
                }
                created.settings = std::move(settings);
            } else if (created.kind == graph::NodeKind::Missing) {
                created.settings = graph::MissingNodeSettings{kindName};
            } else if (created.kind == graph::NodeKind::Terrain) {
                created.settings = graph::TerrainNodeSettings{};
            } else if (created.kind == graph::NodeKind::SnowPlume) {
                graph::SnowPlumeSettings settings;
                if (const auto* values = FindMember(item, "snowPlume"); values && values->is_object()) {
                    const graph::SnowPlumeSettings d;
                    settings.seedsPerSide = std::clamp(ReadInt(*values,"seedsPerSide",d.seedsPerSide),4,256);
                    settings.threshold = std::clamp(ReadFloat(*values,"threshold",d.threshold),0.0f,0.99f);
                    settings.coverage = std::clamp(ReadFloat(*values,"coverage",d.coverage),0.0f,1.0f);
                    settings.lengthMeters = std::clamp(ReadFloat(*values,"length",d.lengthMeters),1.0f,5000.0f);
                    settings.widthStart = std::clamp(ReadFloat(*values,"widthStart",d.widthStart),0.1f,2000.0f);
                    settings.widthEnd = std::clamp(ReadFloat(*values,"widthEnd",d.widthEnd),0.1f,2000.0f);
                    settings.lift = std::clamp(ReadFloat(*values,"lift",d.lift),0.0f,1000.0f);
                    settings.sink = std::clamp(ReadFloat(*values,"sink",d.sink),0.0f,1000.0f);
                    settings.upwind = std::clamp(ReadFloat(*values,"upwind",d.upwind),0.0f,1000.0f);
                    settings.slopeFollow = std::clamp(ReadFloat(*values,"slopeFollow",d.slopeFollow),0.0f,1.0f);
                    settings.opacity = std::clamp(ReadFloat(*values,"opacity",d.opacity),0.0f,1.0f);
                    settings.puffSize = std::clamp(ReadFloat(*values,"puffSize",d.puffSize),1.0f,1000.0f);
                    settings.turbulence = std::clamp(ReadFloat(*values,"turbulence",d.turbulence),0.0f,1.0f);
                    settings.gust = std::clamp(ReadFloat(*values,"gust",d.gust),0.0f,1.0f);
                    settings.loopSeconds = std::clamp(ReadFloat(*values,"loopSeconds",d.loopSeconds),1.0f,600.0f);
                    settings.sheets = std::clamp(ReadInt(*values,"sheets",d.sheets),1,3);
                    settings.anisotropy = std::clamp(ReadFloat(*values,"anisotropy",d.anisotropy),0.0f,0.95f);
                    settings.seed = ReadInt(*values,"seed",d.seed);
                    settings.windDirection = ReadFloat(*values,"windDirection",d.windDirection);
                    settings.windSpeed = std::clamp(ReadFloat(*values,"windSpeed",d.windSpeed),0.0f,100.0f);
                }
                created.settings = settings;
            } else {
                created.settings = graph::OutputNodeSettings{};
            }
            nodes.push_back(std::move(created));
        }
    }

    // ID が欠けていたピンへ新しい番号を振る（0 のままだと ID が衝突する）。
    for (graph::Node& created : nodes) {
        for (graph::Pin& pin : created.inputs) {
            if (pin.id <= 0) {
                pin.id = ++maxId;
            }
        }
        for (graph::Pin& pin : created.outputs) {
            if (pin.id <= 0) {
                pin.id = ++maxId;
            }
        }
    }

    if (const json* items = FindMember(node, "links"); items != nullptr && items->is_array()) {
        for (const json& item : *items) {
            if (!item.is_object()) {
                continue;
            }
            graph::Link link;
            link.id = ReadInt(item, "id", 0);
            link.startPin = ReadInt(item, "start", 0);
            link.endPin = ReadInt(item, "end", 0);
            if (link.id <= 0 || link.startPin <= 0 || link.endPin <= 0) {
                continue;
            }
            links.push_back(link);
        }
    }

    if (nodes.empty()) {
        return false;
    }
    // 評価のレポート用: 読んだ設定を書き戻して、ファイルの値と比べる。
    if (g_graphReadIssues != nullptr) {
        std::unordered_map<graph::GraphId, const json*> sourceItems;
        if (const json* items = FindMember(node, "nodes"); items != nullptr && items->is_array()) {
            for (const json& item : *items) {
                if (item.is_object() && item.contains("id") && item["id"].is_number_integer()) {
                    sourceItems[item["id"].get<int>()] = &item;
                }
            }
        }
        graph::NodeGraph readBack;
        readBack.Replace(nodes, {});
        const auto lookup = [](const auto& refs, auto id) {
            const auto found = refs.find(id);
            return found != refs.end() ? found->second : json();
        };
        const json written = WriteGraph(
            readBack, [&](compositor::TextureId id) { return lookup(textureRefs, id); },
            [&](compositor::MaterialAssetId id) { return lookup(materialRefs, id); },
            [&](compositor::PaintMaskId id) { return lookup(paintRefs, id); });
        std::unordered_set<graph::GraphId> missingNodes;
        for (const graph::Node& created : nodes) {
            if (created.kind == graph::NodeKind::Missing) missingNodes.insert(created.id);
        }
        for (const json& item : written["nodes"]) {
            const auto found = sourceItems.find(item["id"].get<int>());
            // 扱えない種類のノードは設定を読んでいないので比べない（別にエラーになる）。
            if (found == sourceItems.end() || missingNodes.contains(item["id"].get<int>())) continue;
            // グラフの構造（ID・ピン・位置など）は比べない。設定だけを見る。
            json input = *found->second;
            json output = item;
            for (const char* key : {"id", "kind", "component", "position", "inputs", "outputs", "note", "bypass"}) {
                input.erase(key);
                output.erase(key);
            }
            std::vector<GraphReadIssue> issues;
            DiffReadGraphJson(input, output, "", item["id"].get<int>(), issues);
            // 書き戻しに無いキーは、読まないキーとは限らない（既定値のときは書かないキーがある。
            // 例: scale.baseElevation は 0 なら書かない）。値を変えて読み直し、結果が変わるなら読んでいる。
            std::erase_if(issues, [&](const GraphReadIssue& issue) {
                if (issue.message != kUnknownKeyMessage) return false;
                // キーは入力ファイルのもの。'~' や '/' を含んでいても壊れないよう、区切りごとに
                // operator/= で足す（エスケープしてくれる。文字列から作ると '~' で例外になる）。
                // キー自身に '.' が入っていると分けられないが、その場合は contains が外れて issue を残すだけ。
                json::json_pointer at;
                for (size_t begin = 0; begin <= issue.path.size();) {
                    const size_t end = issue.path.find('.', begin);
                    const size_t stop = (end == std::string::npos) ? issue.path.size() : end;
                    at /= issue.path.substr(begin, stop - begin);
                    begin = stop + 1;
                }
                json changed = *found->second;
                if (!changed.contains(at)) return false;
                json& value = changed[at];
                if (value.is_number()) value = value.get<double>() + 1.0;
                else if (value.is_boolean()) value = !value.get<bool>();
                else return false;
                std::vector<GraphReadIssue>* const sink = g_graphReadIssues;
                g_graphReadIssues = nullptr;
                graph::NodeGraph reread;
                const bool read = ReadGraph({{"nodes", json::array({changed})}, {"links", json::array()}}, reread,
                                            readTexture, readMaterial, readPaint, scaleFallback);
                g_graphReadIssues = sink;
                if (!read) return false;
                json rewritten = WriteGraph(
                    reread, [&](compositor::TextureId id) { return lookup(textureRefs, id); },
                    [&](compositor::MaterialAssetId id) { return lookup(materialRefs, id); },
                    [&](compositor::PaintMaskId id) { return lookup(paintRefs, id); })["nodes"][0];
                for (const char* key : {"id", "kind", "component", "position", "inputs", "outputs", "note", "bypass"}) {
                    rewritten.erase(key);
                }
                return rewritten != output;
            });
            g_graphReadIssues->insert(g_graphReadIssues->end(), issues.begin(), issues.end());
        }
    }
    // Replace が壊れたリンクの除去と次の採番の再構築を行う。
    graphData.Replace(std::move(nodes), std::move(links));
    // グループ（枠）。壊れた項目は捨てる。
    graphData.MutableGroups().clear();
    if (const json* items = FindMember(node, "groups"); items != nullptr && items->is_array()) {
        for (const json& item : *items) {
            if (!item.is_object()) continue;
            graph::NodeGroup group;
            group.component = ReadInt(item, "component", 0) == 1 ? 1 : 0;
            group.name = ReadString(item, "name", group.name);
            group.collapsed = ReadBool(item, "collapsed", false);
            const auto pair = [&](const char* key, float& a, float& b) {
                const json* value = FindMember(item, key);
                if (value == nullptr || !value->is_array() || value->size() < 2 || !(*value)[0].is_number() ||
                    !(*value)[1].is_number()) return false;
                a = (*value)[0].get<float>();
                b = (*value)[1].get<float>();
                return std::isfinite(a) && std::isfinite(b) && std::abs(a) <= 1.0e6f && std::abs(b) <= 1.0e6f;
            };
            if (!pair("position", group.x, group.y) || !pair("size", group.width, group.height)) continue;
            group.width = std::max(group.width, 40.0f);
            group.height = std::max(group.height, 40.0f);
            graphData.AddGroup(std::move(group));
        }
    }
    // 古い「UV スケール」を 1 周の長さ（m）へ換算する: 地形の一辺 ÷ UV スケール。
    // 地形の実寸は、そのノードの鎖の根にあるソース（Heightmap / Mountain）が持つ。
    for (graph::Node& created : graphData.MutableNodes()) {
        auto* settings = std::get_if<graph::LayerNodeSettings>(&created.settings);
        if (settings == nullptr || settings->layer.legacyUvScale <= 0.0f) continue;
        const graph::TerrainScale* scale = graphData.FindChainScale(created.id);
        const float sizeMeters = (scale != nullptr) ? scale->sizeMeters : scaleFallback.sizeMeters;
        if (sizeMeters <= 0.0f) continue;
        settings->layer.tileMeters = sizeMeters / settings->layer.legacyUvScale;
        settings->layer.legacyUvScale = 0.0f;
    }
    // ファイルの ID は前の文書の ID と重なりうる。別の文書として扱わせる。
    graphData.RenewIdentity();
    return true;
}

// 旧形式（版 3 以前）の layers[] をグラフへ移行する。
// 下から上のレイヤー列を「下地」チェーンとして繋ぎ、末尾を出力ノードへ繋ぐ。
// CompileLayers() が同じ列を返すので、見た目は移行前と変わらない。
graph::NodeGraph MigrateLayersToGraph(std::vector<compositor::MaterialLayer> layers) {
    graph::NodeGraph migrated;
    if (layers.empty()) {
        return graph::NodeGraph::CreateDefault();
    }
    graph::GraphId previousOutput = 0;
    float x = 60.0f;
    for (compositor::MaterialLayer& layer : layers) {
        graph::NodeKind kind = graph::NodeKind::Surface;
        if (layer.kind == compositor::LayerKind::Shape) {
            kind = graph::NodeKind::Shape;
        } else if (layer.kind == compositor::LayerKind::Liquid) {
            kind = graph::NodeKind::Liquid;
        }
        const graph::GraphId nodeId = migrated.CreateNode(kind);
        graph::Node* node = migrated.FindMutableNode(nodeId);
        if (node == nullptr) {
            continue;
        }
        if (auto* settings = std::get_if<graph::LayerNodeSettings>(&node->settings)) {
            settings->layer = std::move(layer);
        }
        node->posX = x;
        node->posY = 120.0f;
        node->positionValid = true;
        x += 240.0f;
        if (previousOutput != 0 && !node->inputs.empty()) {
            migrated.CreateLink(previousOutput, node->inputs.front().id);
        }
        previousOutput = node->outputs.empty() ? 0 : node->outputs.front().id;
    }
    const graph::GraphId outputId = migrated.CreateNode(graph::NodeKind::Output);
    if (graph::Node* output = migrated.FindMutableNode(outputId)) {
        output->posX = x;
        output->posY = 120.0f;
        output->positionValid = true;
        if (previousOutput != 0 && !output->inputs.empty()) {
            migrated.CreateLink(previousOutput, output->inputs.front().id);
        }
    }
    return migrated;
}

// --- プレビューの設定 -----------------------------------------------------

// 天球アセット（M5b-2）で HDRI のパスが preview から抜けたため、パスの解決は不要になった。
json WritePreview(renderer::PreviewRenderer& renderer) {
    json node;
    node["tonemap"] = EnumName(kTonemapNames, static_cast<uint32_t>(renderer.Tonemap()));
    node["useMaterialTextures"] = renderer.UseMaterialTextures();
    node["maskSaturationHatch"] = renderer.MaskSaturationHatch();
    node["displacementScale"] = renderer.DisplacementScale();
    node["planeSize"] = renderer.PlaneSize();
    node["tessellation"] = renderer.TessellationEnabled();
    node["tessellationFactor"] = renderer.TessellationFactor();
    // 読み込み直後の保存でも、GPUへの適用待ちの設定値を失わない。
    node["materialResolution"] = renderer.RequestedMaterialResolution();
    node["meshSubdivisions"] = renderer.RequestedMeshSubdivisions();
    node["showSkybox"] = renderer.ShowSkybox();
    node["showTerrain"] = renderer.ShowTerrain();
    node["skyboxBlur"] = renderer.SkyboxBlur();
    node["shadow"] = renderer.ShadowEnabled();
    node["cascadedShadows"] = renderer.CascadedShadows();
    node["shadowCascadeCount"] = renderer.ShadowCascadeCount();
    node["shadowSplitLambda"] = renderer.ShadowSplitLambda();
    node["shadowResolution"] = renderer.ShadowResolution();
    node["nearMaterial"] = renderer.NearMaterial();
    node["nearFadeStart"] = renderer.NearFadeStart();
    node["nearFadeEnd"] = renderer.NearFadeEnd();
    node["nearStageRatio"] = renderer.NearStageRatio();
    node["lightingMode"] = renderer.AtmosphericMode() ? "atmospheric" : "ibl";
    const auto& atmosphere = renderer.AtmosphericSettings();
    const auto& sun = renderer.AtmosphericLight();
    json atmosphereNode;
    atmosphereNode["azimuth"] = sun.azimuth;
    atmosphereNode["elevation"] = sun.elevation;
    atmosphereNode["illuminance"] = sun.illuminance;
    atmosphereNode["density"] = atmosphere.density;
    atmosphereNode["mie"] = atmosphere.mie;
    atmosphereNode["eccentricity"] = atmosphere.eccentricity;
    atmosphereNode["altitude"] = atmosphere.altitude;
    atmosphereNode["groundAlbedo"] = atmosphere.groundAlbedo;
    atmosphereNode["nightEnabled"] = atmosphere.nightEnabled != 0;
    atmosphereNode["moonAzimuth"] = atmosphere.moonAzimuth;
    atmosphereNode["moonElevation"] = atmosphere.moonElevation;
    atmosphereNode["moonIlluminance"] = atmosphere.moonIlluminance;
    atmosphereNode["moonPhase"] = atmosphere.moonPhase;
    atmosphereNode["starIntensity"] = atmosphere.starIntensity;
    atmosphereNode["starRotation"] = atmosphere.starRotation;
    atmosphereNode["starLatitude"] = atmosphere.starLatitude;
    const auto& celestial = renderer.Celestial();
    atmosphereNode["celestialMode"] = celestial.mode == 1 ? "dateTime" : "manual";
    atmosphereNode["longitude"] = celestial.longitude;
    atmosphereNode["dateYear"] = celestial.year;
    atmosphereNode["dateMonth"] = celestial.month;
    atmosphereNode["dateDay"] = celestial.day;
    atmosphereNode["localHour"] = celestial.hour;
    atmosphereNode["utcOffset"] = celestial.utcOffset;
    atmosphereNode["lowerHemisphere"] = atmosphere.lowerHemisphere == 0 ? "skyExtension" : "groundReflection";
    atmosphereNode["clouds"] = atmosphere.clouds != 0;
    atmosphereNode["indirectLight"] = atmosphere.indirectLight;
    atmosphereNode["ambientLight"] = atmosphere.ambientLight;
    atmosphereNode["scatterSpread"] = atmosphere.scatterSpread;
    atmosphereNode["coverage"] = atmosphere.coverage;
    atmosphereNode["extinction"] = atmosphere.extinction;
    atmosphereNode["cloudBottom"] = atmosphere.cloudBottom;
    atmosphereNode["cloudThickness"] = atmosphere.cloudThickness;
    atmosphereNode["cloudScale"] = atmosphere.cloudScale;
    atmosphereNode["cloudNoiseType"] = EnumName(kCloudNoiseNames, atmosphere.cloudNoiseType);
    atmosphereNode["skylightIntensity"] = renderer.AtmosphericEnvironmentIntensity();
    atmosphereNode["animateClouds"] = atmosphere.animateClouds != 0;
    atmosphereNode["windSpeed"] = atmosphere.windSpeed;
    atmosphereNode["windDirection"] = atmosphere.windDirection;
    atmosphereNode["fieldCenterX"] = atmosphere.fieldCenterX;
    atmosphereNode["fieldCenterZ"] = atmosphere.fieldCenterZ;
    atmosphereNode["fieldRadius"] = atmosphere.fieldRadius;
    atmosphereNode["fieldFalloff"] = atmosphere.fieldFalloff;
    atmosphereNode["seed"] = atmosphere.seed;
    atmosphereNode["samples"] = atmosphere.samples;
    atmosphereNode["godRays"] = renderer.GodRays().enabled;
    atmosphereNode["godRayDensity"] = renderer.GodRays().density;
    atmosphereNode["godRayDistance"] = renderer.GodRays().distance;
    atmosphereNode["cloudAmbientOcclusion"] = renderer.CloudAmbient().occlusion;
    atmosphereNode["cloudAmbientTransition"] = renderer.CloudAmbient().transition;
    atmosphereNode["cloudAmbientHeightOffset"] = renderer.CloudAmbient().heightOffset;
    atmosphereNode["fullResolutionClouds"] = renderer.FullResolutionClouds();
    atmosphereNode["temporalClouds"] = renderer.TemporalClouds();
    atmosphereNode["cloudLightingCache"] = renderer.CloudLightingCache();
    atmosphereNode["showClouds"] = renderer.ShowClouds();
    atmosphereNode["cloudCurvature"] = renderer.CloudCurvature();
    atmosphereNode["cloudFarPass"] = renderer.CloudFarPass();
    node["atmosphere"] = std::move(atmosphereNode);


    // 被写界深度。見え方だけの設定だが、プロジェクトごとに変えるものなので残す。
    const renderer::DofSettings& dof = renderer.Dof();
    json dofNode;
    dofNode["enabled"] = dof.enabled;
    dofNode["focusOnTarget"] = dof.focusOnTarget;
    dofNode["focusDistance"] = dof.focusDistance;
    dofNode["blurScale"] = dof.blurScale;
    dofNode["miniatureScale"] = dof.miniatureScale;
    dofNode["maxBlurPixels"] = dof.maxBlurPixels;
    dofNode["shape"] = EnumName(kApertureShapeNames, static_cast<uint32_t>(dof.shape));
    dofNode["rotationDegrees"] = dof.rotationDegrees;
    node["depthOfField"] = std::move(dofNode);
    // 環境そのもの（HDRI・較正値・空のパラメータ）は天球アセットが持つ。
    // ここには「見え方」だけを書く。

    node["camera"] = WriteCameraState(renderer.GetCamera().State());
    // ブックマークは埋まっている番号だけを書く。キーは数字キーの文字（"1" など）。
    json bookmarksNode = json::object();
    const renderer::CameraBookmarks& bookmarks = renderer.GetCameraBookmarks();
    for (int i = 0; i < renderer::kCameraBookmarkCount; ++i) {
        if (bookmarks[i]) bookmarksNode[std::to_string(i)] = WriteCameraState(*bookmarks[i]);
    }
    if (!bookmarksNode.empty()) node["cameraBookmarks"] = std::move(bookmarksNode);

    const renderer::LightSettings& light = renderer.LegacyLight();
    json lightNode;
    lightNode["azimuth"] = light.azimuth;
    lightNode["elevation"] = light.elevation;
    lightNode["illuminance"] = light.illuminance;
    lightNode["color"] = WriteFloat3(light.color);
    node["light"] = std::move(lightNode);

    const renderer::ExposureSettings& exposure = renderer.Exposure();
    json exposureNode;
    exposureNode["automatic"] = exposure.automatic;
    exposureNode["compensation"] = exposure.compensation;
    exposureNode["minEv100"] = exposure.minEv100;
    exposureNode["maxEv100"] = exposure.maxEv100;
    exposureNode["adaptationSpeed"] = exposure.adaptationSpeed;
    exposureNode["useManualEv"] = exposure.useManualEv;
    exposureNode["manualEv100"] = exposure.manualEv100;
    exposureNode["aperture"] = exposure.aperture;
    exposureNode["shutterSpeed"] = exposure.shutterSpeed;
    exposureNode["iso"] = exposure.iso;
    node["exposure"] = std::move(exposureNode);

    const renderer::MaterialSettings& material = renderer.Material();
    json materialNode;
    materialNode["baseColor"] = WriteFloat3(material.baseColor);
    materialNode["roughness"] = material.roughness;
    materialNode["metallic"] = material.metallic;
    node["flatMaterial"] = std::move(materialNode);
    return node;
}

void ReadPreview(const json& node, renderer::PreviewRenderer& renderer) {
    renderer.ResetAtmosphereAnimation();
    // 既定値は renderer::kPreviewDefaults の一択。数値を直接書かない。
    // 名前は各節ローカルの defaults（LightSettings など）と衝突させない。
    const renderer::PreviewDefaults& previewDefaults = renderer::kPreviewDefaults;
    renderer.AtmosphericMode() = ReadString(node, "lightingMode", "ibl") == "atmospheric";
    {
        const json empty = json::object();
        const auto it = node.find("atmosphere");
        const json& source = it != node.end() && it->is_object() ? *it : empty;
        auto& atmosphere = renderer.AtmosphericSettings();
        auto& sun = renderer.AtmosphericLight();
        const renderer::AtmosphereSettings defaults;
        renderer.AtmosphericEnvironmentIntensity() = std::clamp(ReadFloat(source, "skylightIntensity", renderer::PreviewRenderer::DefaultSkylightIntensity), 0.0f, 8.0f);
        atmosphere.animateClouds = ReadBool(source, "animateClouds", false) ? 1u : 0u;
        atmosphere.windSpeed = std::clamp(ReadFloat(source, "windSpeed", defaults.windSpeed), 0.0f, 1000.0f);
        atmosphere.windDirection = std::clamp(ReadFloat(source, "windDirection", defaults.windDirection), -3.14159265f, 3.14159265f);
        sun.azimuth = std::clamp(ReadFloat(source, "azimuth", defaults.azimuth), -3.1415927f, 3.1415927f);
        sun.elevation = std::clamp(ReadFloat(source, "elevation", defaults.elevation), -1.55334f, 1.55334f);
        sun.illuminance = std::clamp(ReadFloat(source, "illuminance", defaults.illuminance), 0.0f, 200000.0f);
        sun.color = {1.0f, 1.0f, 1.0f};
        atmosphere.density = std::clamp(ReadFloat(source, "density", defaults.density), .1f, 3.0f);
        atmosphere.mie = std::clamp(ReadFloat(source, "mie", defaults.mie), 0.0f, 2.0f);
        atmosphere.eccentricity = std::clamp(ReadFloat(source, "eccentricity", defaults.eccentricity), 0.0f, .95f);
        atmosphere.altitude = std::clamp(ReadFloat(source, "altitude", defaults.altitude), 0.0f, 10000.0f);
        atmosphere.lowerHemisphere = ReadString(source, "lowerHemisphere", "groundReflection") == "skyExtension" ? 0u : 1u;
        atmosphere.groundAlbedo = std::clamp(ReadFloat(source, "groundAlbedo", defaults.groundAlbedo), 0.0f, 1.0f);
        atmosphere.nightEnabled = ReadBool(source, "nightEnabled", false) ? 1u : 0u;
        atmosphere.moonAzimuth = std::clamp(ReadFloat(source, "moonAzimuth", defaults.moonAzimuth), -3.1415927f, 3.1415927f);
        atmosphere.moonElevation = std::clamp(ReadFloat(source, "moonElevation", defaults.moonElevation), -1.55334f, 1.55334f);
        atmosphere.moonIlluminance = std::clamp(ReadFloat(source, "moonIlluminance", defaults.moonIlluminance), 0.0f, 1.0f);
        atmosphere.moonPhase = std::clamp(ReadFloat(source, "moonPhase", defaults.moonPhase), 0.0f, 1.0f);
        atmosphere.starIntensity = std::clamp(ReadFloat(source, "starIntensity", defaults.starIntensity), 0.0f, 100.0f);
        atmosphere.starRotation = std::clamp(ReadFloat(source, "starRotation", defaults.starRotation), -3.1415927f, 3.1415927f);
        atmosphere.starLatitude = std::clamp(ReadFloat(source, "starLatitude", defaults.starLatitude), -1.5707964f, 1.5707964f);
        {
            const renderer::CelestialSettings celestialDefaults;
            auto& celestial = renderer.Celestial();
            celestial.mode = ReadString(source, "celestialMode", "manual") == "dateTime" ? 1u : 0u;
            celestial.longitude = std::clamp(ReadFloat(source, "longitude", celestialDefaults.longitude), -3.1415927f, 3.1415927f);
            celestial.year = std::clamp(ReadInt(source, "dateYear", celestialDefaults.year), 1900, 2200);
            celestial.month = std::clamp(ReadInt(source, "dateMonth", celestialDefaults.month), 1, 12);
            celestial.day = std::clamp(ReadInt(source, "dateDay", celestialDefaults.day), 1, 31);
            celestial.hour = std::clamp(ReadFloat(source, "localHour", celestialDefaults.hour), 0.0f, 24.0f);
            celestial.utcOffset = std::clamp(ReadFloat(source, "utcOffset", celestialDefaults.utcOffset), -14.0f, 14.0f);
        }
        atmosphere.coverage = std::clamp(ReadFloat(source, "coverage", defaults.coverage), 0.0f, 1.0f);
        atmosphere.cloudNoiseType = EnumValue(kCloudNoiseNames, source, "cloudNoiseType", defaults.cloudNoiseType);
        atmosphere.extinction = std::clamp(ReadFloat(source, "extinction", defaults.extinction), .0001f, .2f);
        atmosphere.cloudBottom = std::clamp(ReadFloat(source, "cloudBottom", defaults.cloudBottom), -10000.0f, 10000.0f);
        atmosphere.indirectLight = std::clamp(ReadFloat(source, "indirectLight", defaults.indirectLight), 0.0f, 1.0f);
        atmosphere.ambientLight = std::clamp(ReadFloat(source, "ambientLight", defaults.ambientLight), 0.0f, 5.0f);
        atmosphere.scatterSpread = std::clamp(ReadFloat(source, "scatterSpread", defaults.scatterSpread), 0.05f, 0.9f);
        atmosphere.cloudThickness = std::clamp(ReadFloat(source, "cloudThickness", defaults.cloudThickness), 10.0f, 6000.0f);
        atmosphere.cloudScale = std::clamp(ReadFloat(source, "cloudScale", defaults.cloudScale), 10.0f, 40000.0f);
        atmosphere.fieldCenterX = std::clamp(ReadFloat(source, "fieldCenterX", defaults.fieldCenterX), -200000.0f, 200000.0f);
        atmosphere.fieldCenterZ = std::clamp(ReadFloat(source, "fieldCenterZ", defaults.fieldCenterZ), -200000.0f, 200000.0f);
        atmosphere.fieldRadius = std::clamp(ReadFloat(source, "fieldRadius", defaults.fieldRadius), 1.0f, 200000.0f);
        atmosphere.fieldFalloff = std::clamp(ReadFloat(source, "fieldFalloff", defaults.fieldFalloff), 1.0f, 50000.0f);
        atmosphere.clouds = ReadBool(source, "clouds", ReadUInt(source, "clouds", defaults.clouds) != 0) ? 1u : 0u;
        atmosphere.seed = std::min(ReadUInt(source, "seed", defaults.seed), 10000u);
        const renderer::GodRaySettings rayDefaults;
        auto& rays = renderer.GodRays();
        rays.enabled = ReadBool(source, "godRays", rayDefaults.enabled);
        rays.density = std::clamp(ReadFloat(source, "godRayDensity", rayDefaults.density), 0.0f, 0.0002f);
        rays.distance = std::clamp(ReadFloat(source, "godRayDistance", rayDefaults.distance), 100.0f, 20000.0f);
        const renderer::CloudAmbientSettings ambientDefaults;
        auto& ambient = renderer.CloudAmbient();
        ambient.occlusion = std::clamp(ReadFloat(source, "cloudAmbientOcclusion", ambientDefaults.occlusion), 0.0f, 1.0f);
        ambient.transition = std::clamp(ReadFloat(source, "cloudAmbientTransition", ambientDefaults.transition), 0.05f, 4.0f);
        ambient.heightOffset = std::clamp(ReadFloat(source, "cloudAmbientHeightOffset", ambientDefaults.heightOffset), -10000.0f, 10000.0f);
        renderer.FullResolutionClouds() = ReadBool(source, "fullResolutionClouds", false);
        renderer.TemporalClouds() = ReadBool(source, "temporalClouds", true);
        renderer.CloudLightingCache() = ReadBool(source, "cloudLightingCache", true);
        renderer.ShowClouds() = ReadBool(source, "showClouds", renderer::kPreviewDefaults.showClouds);
        renderer.CloudCurvature() = ReadBool(source, "cloudCurvature", true);
        renderer.CloudFarPass() = ReadBool(source, "cloudFarPass", true);
        const auto samples = ReadUInt(source, "samples", defaults.samples);
        atmosphere.samples = samples <= 32 ? 32u : samples <= 64 ? 64u : 128u;
    }

    renderer.Tonemap() = static_cast<renderer::TonemapMode>(
        EnumValue(kTonemapNames, node, "tonemap", static_cast<uint32_t>(previewDefaults.tonemap)));
    renderer.UseMaterialTextures() =
        ReadBool(node, "useMaterialTextures", previewDefaults.useMaterialTextures);
    renderer.MaskSaturationHatch() =
        ReadBool(node, "maskSaturationHatch", previewDefaults.maskSaturationHatch);
    renderer.DisplacementScale() =
        ReadFloat(node, "displacementScale", previewDefaults.displacementScale);
    // 平面のサイズ（m）。**カメラより先に読む。** 軌道の距離の範囲がこれで決まるので、
    // 後に読むと地形スケールのカメラ位置が素材スケールの範囲へ丸められる。
    renderer.PlaneSize() = ReadFloat(node, "planeSize", previewDefaults.planeSize);
    renderer.TessellationEnabled() =
        ReadBool(node, "tessellation", previewDefaults.tessellationEnabled);
    renderer.TessellationFactor() =
        ReadFloat(node, "tessellationFactor", previewDefaults.tessellationFactor);
    renderer.RequestMaterialResolution(
        ReadUInt(node, "materialResolution", previewDefaults.materialResolution));
    renderer.RequestMeshSubdivisions(
        ReadUInt(node, "meshSubdivisions", previewDefaults.meshSubdivisions));
    renderer.ShowSkybox() = ReadBool(node, "showSkybox", previewDefaults.showSkybox);
    renderer.ShowTerrain() = ReadBool(node, "showTerrain", previewDefaults.showTerrain);
    renderer.SkyboxBlur() = ReadBool(node, "skyboxBlur", previewDefaults.skyboxBlur);
    renderer.ShadowEnabled() = ReadBool(node, "shadow", previewDefaults.shadowEnabled);
    // 項目のない既存プロジェクトは従来の1枚方式を維持する。
    renderer.CascadedShadows() = ReadBool(node, "cascadedShadows", false);
    renderer.ShadowCascadeCount() = std::clamp(ReadInt(node, "shadowCascadeCount", 4), 1, 4);
    renderer.ShadowSplitLambda() = std::clamp(ReadFloat(node, "shadowSplitLambda", renderer::kPreviewDefaults.shadowSplitLambda), 0.0f, 1.0f);
    renderer.ShadowResolution() = ReadInt(node, "shadowResolution", renderer::kPreviewDefaults.shadowResolution) == 4096 ? 4096 : 2048;
    renderer.NearMaterial() = ReadBool(node, "nearMaterial", renderer::kPreviewDefaults.nearMaterial);
    renderer.NearFadeStart() = std::max(ReadFloat(node, "nearFadeStart", renderer::kPreviewDefaults.nearFadeStart), 0.0f);
    renderer.NearFadeEnd() = std::max(ReadFloat(node, "nearFadeEnd", renderer::kPreviewDefaults.nearFadeEnd), 1.0f);
    // 中景の段は後から足したので、保存の無い古いシーンは 1（中景なし。前と同じ見た目）。
    renderer.NearStageRatio() = std::clamp(ReadFloat(node, "nearStageRatio", 1.0f), 1.0f, 16.0f);

    // 節が丸ごと欠けていても既定値で埋める。file-format.md の「欠けているキーは
    // 既定値で埋める」に合わせる（節ごと飛ばすと前のプロジェクトの値が残る）。
    const json emptySection = json::object();
    const auto section = [&node, &emptySection](const char* key) -> const json& {
        const json* member = FindMember(node, key);
        return (member != nullptr && member->is_object()) ? *member : emptySection;
    };

    {
        renderer.GetCamera().SetState(ReadCameraState(section("camera")));
        // 無い番号は空に戻す（前のプロジェクトのブックマークを残さない）。
        const json& bookmarksNode = section("cameraBookmarks");
        renderer::CameraBookmarks& bookmarks = renderer.GetCameraBookmarks();
        for (int i = 0; i < renderer::kCameraBookmarkCount; ++i) {
            const json* bookmark = FindMember(bookmarksNode, std::to_string(i).c_str());
            bookmarks[i] = (bookmark != nullptr && bookmark->is_object())
                               ? std::optional(ReadCameraState(*bookmark))
                               : std::nullopt;
        }
    }

    {
        const json& light = section("light");
        renderer::LightSettings& target = renderer.LegacyLight();
        const renderer::LightSettings defaults;
        target.azimuth = ReadFloat(light, "azimuth", defaults.azimuth);
        target.elevation = ReadFloat(light, "elevation", defaults.elevation);
        target.illuminance = ReadFloat(light, "illuminance", defaults.illuminance);
        target.color = ReadFloat3(light, "color", defaults.color);
    }

    {
        const json& exposure = section("exposure");
        renderer::ExposureSettings& target = renderer.Exposure();
        const renderer::ExposureSettings defaults;
        target.automatic = ReadBool(exposure, "automatic", defaults.automatic);
        target.compensation = std::clamp(ReadFloat(exposure, "compensation", defaults.compensation), -5.0f, 5.0f);
        target.minEv100 = std::clamp(ReadFloat(exposure, "minEv100", defaults.minEv100), -10.0f, 20.0f);
        target.maxEv100 = std::clamp(ReadFloat(exposure, "maxEv100", defaults.maxEv100), -10.0f, 20.0f);
        target.adaptationSpeed = std::clamp(ReadFloat(exposure, "adaptationSpeed", defaults.adaptationSpeed), 0.1f, 20.0f);
        target.useManualEv = ReadBool(exposure, "useManualEv", defaults.useManualEv);
        target.manualEv100 = ReadFloat(exposure, "manualEv100", defaults.manualEv100);
        target.aperture = ReadFloat(exposure, "aperture", defaults.aperture);
        target.shutterSpeed = ReadFloat(exposure, "shutterSpeed", defaults.shutterSpeed);
        target.iso = ReadFloat(exposure, "iso", defaults.iso);
    }

    {
        const json& dofNode = section("depthOfField");
        renderer::DofSettings& target = renderer.Dof();
        const renderer::DofSettings defaults;
        target.enabled = ReadBool(dofNode, "enabled", defaults.enabled);
        target.focusOnTarget = ReadBool(dofNode, "focusOnTarget", defaults.focusOnTarget);
        target.focusDistance = ReadFloat(dofNode, "focusDistance", defaults.focusDistance);
        target.blurScale = ReadFloat(dofNode, "blurScale", defaults.blurScale);
        target.miniatureScale =
            ReadFloat(dofNode, "miniatureScale", defaults.miniatureScale);
        target.maxBlurPixels = ReadFloat(dofNode, "maxBlurPixels", defaults.maxBlurPixels);
        target.shape = static_cast<renderer::ApertureShape>(EnumValue(
            kApertureShapeNames, dofNode, "shape", static_cast<uint32_t>(defaults.shape)));
        target.rotationDegrees =
            ReadFloat(dofNode, "rotationDegrees", defaults.rotationDegrees);
    }

    {
        const json& flat = section("flatMaterial");
        renderer::MaterialSettings& target = renderer.Material();
        const renderer::MaterialSettings defaults;
        target.baseColor = ReadFloat3(flat, "baseColor", defaults.baseColor);
        target.roughness = ReadFloat(flat, "roughness", defaults.roughness);
        target.metallic = ReadFloat(flat, "metallic", defaults.metallic);
    }
}

// --- 天球 -----------------------------------------------------------------

json WriteSky(const renderer::SkyAsset& asset, const fs::path& baseDir) {
    json node;
    node["name"] = asset.name;
    node["source"] = EnumName(kSkySourceNames, static_cast<uint32_t>(asset.sky.source));
    // 画像はテクスチャと同じく相対パスの参照で持つ。使っていなければ null。
    node["hdri"] = asset.sky.hdriPath.empty()
                       ? json()
                       : json(RelativePathString(asset.sky.hdriPath, baseDir));
    node["skyLuminance"] = asset.sky.skyLuminance;
    node["iblIntensity"] = asset.sky.iblIntensity;

    const renderer::SkySettings& procedural = asset.sky.procedural;
    json proceduralNode;
    proceduralNode["zenithColor"] = WriteFloat3(procedural.zenithColor);
    proceduralNode["horizonColor"] = WriteFloat3(procedural.horizonColor);
    proceduralNode["groundColor"] = WriteFloat3(procedural.groundColor);
    proceduralNode["intensity"] = procedural.intensity;
    node["procedural"] = std::move(proceduralNode);
    return node;
}

// 天球 1 つを読み込んでライブラリへ足す。
renderer::SkyAssetId ReadSky(const json& node, renderer::SkyLibrary& skies,
                             const fs::path& baseDir) {
    const renderer::SkyDefinition defaults;
    std::string name = ReadString(node, "name");
    if (name.empty()) {
        name = ui::Tr("天球", "Sky");
    }
    const renderer::SkyAssetId id = skies.Add(name);
    renderer::SkyAsset* asset = skies.FindMutable(id);
    if (asset == nullptr) {
        return renderer::kNoSkyAsset;
    }

    asset->assetPath = FromUtf8(ReadString(node, "_assetPath"));
    asset->assetUid = ReadString(node, "uid");
    asset->sky.source = static_cast<renderer::SkySource>(
        EnumValue(kSkySourceNames, node, "source", static_cast<uint32_t>(defaults.source)));
    if (const std::string hdri = ReadString(node, "hdri"); !hdri.empty()) {
        asset->sky.hdriPath = ResolvePath(hdri, baseDir);
    }
    asset->sky.skyLuminance = ReadFloat(node, "skyLuminance", defaults.skyLuminance);
    asset->sky.iblIntensity = ReadFloat(node, "iblIntensity", defaults.iblIntensity);

    if (const json* procedural = FindMember(node, "procedural");
        procedural != nullptr && procedural->is_object()) {
        renderer::SkySettings& target = asset->sky.procedural;
        const renderer::SkySettings proceduralDefaults;
        target.zenithColor = ReadFloat3(*procedural, "zenithColor", proceduralDefaults.zenithColor);
        target.horizonColor =
            ReadFloat3(*procedural, "horizonColor", proceduralDefaults.horizonColor);
        target.groundColor = ReadFloat3(*procedural, "groundColor", proceduralDefaults.groundColor);
        target.intensity = ReadFloat(*procedural, "intensity", proceduralDefaults.intensity);
    }
    return id;
}

// 天球アセットが無いプロジェクト（天球を入れる前の形式）から 1 つ作る。
// 当時は環境がビューポートに 1 つしか無く、preview 節に直接書かれていた。
void MigrateSkyFromPreview(const json& preview, renderer::SkyLibrary& skies,
                           const fs::path& baseDir) {
    const renderer::SkyDefinition defaults;
    const std::string hdri = ReadString(preview, "hdri");
    const renderer::SkyAssetId id = skies.Add(ui::Tr("既定の空", "Default Sky"));
    renderer::SkyAsset* asset = skies.FindMutable(id);
    if (asset == nullptr) {
        return;
    }
    if (!hdri.empty()) {
        asset->sky.source = renderer::SkySource::Hdri;
        asset->sky.hdriPath = ResolvePath(hdri, baseDir);
        asset->name = ToUtf8Display(asset->sky.hdriPath.stem());
    }
    asset->sky.skyLuminance = ReadFloat(preview, "hdriSkyLuminance", defaults.skyLuminance);
    asset->sky.iblIntensity = ReadFloat(preview, "iblIntensity", defaults.iblIntensity);

    if (const json* sky = FindMember(preview, "sky"); sky != nullptr && sky->is_object()) {
        renderer::SkySettings& target = asset->sky.procedural;
        const renderer::SkySettings proceduralDefaults;
        target.zenithColor = ReadFloat3(*sky, "zenithColor", proceduralDefaults.zenithColor);
        target.horizonColor = ReadFloat3(*sky, "horizonColor", proceduralDefaults.horizonColor);
        target.groundColor = ReadFloat3(*sky, "groundColor", proceduralDefaults.groundColor);
        target.intensity = ReadFloat(*sky, "intensity", proceduralDefaults.intensity);
    }
    skies.SetActive(id);
}

// --- ファイル入出力 -------------------------------------------------------

bool WriteJsonFile(const fs::path& path, const json& document) {
    std::error_code error;
    if (const fs::path parent = path.parent_path(); !parent.empty()) {
        fs::create_directories(parent, error);
    }

    // いきなり上書きすると、ディスクフルなどで途中失敗したときに元のファイルが
    // 壊れたまま残る。一時ファイルへ書き切ってから rename で差し替える。
    const fs::path tempPath = path.wstring() + L".tmp";
    {
        std::ofstream stream(tempPath, std::ios::binary | std::ios::trunc);
        if (!stream.is_open()) {
            TG_LOG_ERROR(ui::Tr("ファイルを開けませんでした: %s", "Could not open the file: %s"), ToUtf8Portable(tempPath).c_str());
            return false;
        }
        // 人が読める形で書く。差分も取りやすい。壊れた文字列が混ざっていても
        // 例外を出さない（不正な UTF-8 は置換文字にする）。
        stream << document.dump(2, ' ', false, json::error_handler_t::replace) << '\n';
        // 末尾はバッファに残っている。閉じるまで書き切ってから確かめる（デストラクタに任せると、
        // 最後の書き込みの失敗を見落として、欠けたファイルで元を差し替えてしまう）。
        stream.close();
        if (stream.fail()) {
            TG_LOG_ERROR(ui::Tr("ファイルの書き込みに失敗しました: %s", "Failed to write the file: %s"), ToUtf8Portable(tempPath).c_str());
            std::error_code removeError;
            fs::remove(tempPath, removeError);
            return false;
        }
    }

    std::error_code renameError;
    fs::rename(tempPath, path, renameError);
    if (renameError) {
        TG_LOG_ERROR(ui::Tr("ファイルを差し替えられませんでした: %s", "Could not replace the file: %s"), ToUtf8Portable(path).c_str());
        std::error_code removeError;
        fs::remove(tempPath, removeError);
        return false;
    }
    return true;
}

bool ReadJsonFile(const fs::path& path, const char* expectedFormat, int maxVersion,
                  json& outDocument) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) {
        TG_LOG_ERROR(ui::Tr("ファイルを開けませんでした: %s", "Could not open the file: %s"), ToUtf8Portable(path).c_str());
        return false;
    }

    // 例外は使わない方針なので、パース失敗は discarded で受ける。
    outDocument = json::parse(stream, nullptr, false);
    if (outDocument.is_discarded() || !outDocument.is_object()) {
        TG_LOG_ERROR(ui::Tr("JSON として読めませんでした: %s", "Could not parse as JSON: %s"), ToUtf8Portable(path).c_str());
        return false;
    }

    // material-mixer 時代のファイルは "material-mixer.project" などの形式名を持つ。
    // 中身は同じなので、旧形式名は新形式名へ読み替えて受け付ける（書くのは新形式名のみ）。
    std::string format = ReadString(outDocument, "format");
    if (format.rfind("material-mixer.", 0) == 0) {
        format = "terrain-graph." + format.substr(std::string("material-mixer.").size());
    }
    if (format != expectedFormat) {
        TG_LOG_ERROR(ui::Tr("形式が違います（%s ではなく %s）: %s", "Wrong format (expected %s, got %s): %s"), expectedFormat, format.c_str(),
                     ToUtf8Portable(path).c_str());
        return false;
    }
    const int version = ReadInt(outDocument, "version", 0);
    if (version > maxVersion) {
        TG_LOG_ERROR(ui::Tr("このバージョンでは読めません（ファイル %d > 対応 %d）: %s", "Cannot read with this version (file %d > supported %d): %s"), version,
                     maxVersion, ToUtf8Portable(path).c_str());
        return false;
    }
    return true;
}

// ペイントマスクを置く場所。`<プロジェクト名>.assets/`。
fs::path PaintMaskDirectory(const fs::path& projectPath) {
    return projectPath.parent_path() / (projectPath.stem().wstring() + L".assets");
}

std::string PaintMaskFileName(size_t index) {
    char buffer[32] = {};
    std::snprintf(buffer, sizeof(buffer), "paint_%04zu.png", index);
    return buffer;
}

// 前回の保存で書いた PNG のうち、今回書かなかったものを消す。
// **自分が書いた名前（paint_*.png）だけ**を対象にし、他のファイルには触らない。
// 今回のぶんを書き終えてから呼ぶこと。先に消すと、書き出しに失敗したときに
// 元の PNG まで失われてしまう。
void RemoveStalePaintMasks(const fs::path& directory, const std::vector<fs::path>& keep) {
    std::error_code error;
    if (!fs::is_directory(directory, error)) {
        return;
    }
    // range-for の ++ は失敗すると例外を投げるので、increment(error) で回す。
    std::error_code iterateError;
    for (fs::directory_iterator it(directory, iterateError), end; !iterateError && it != end;
         it.increment(iterateError)) {
        const fs::directory_entry& entry = *it;
        if (!entry.is_regular_file(error)) {
            continue;
        }
        const fs::path& file = entry.path();
        if (file.extension() != L".png") {
            continue;
        }
        if (file.filename().wstring().rfind(L"paint_", 0) != 0) {
            continue;
        }
        bool kept = false;
        for (const fs::path& name : keep) {
            if (file.filename() == name) {
                kept = true;
                break;
            }
        }
        if (kept) {
            continue;
        }
        std::error_code removeError;
        fs::remove(file, removeError);
    }
}

}  // namespace

json WriteNodeJson(const graph::Node& node) {
    graph::NodeGraph single;
    single.Replace({node}, {});
    // 参照は ID をそのまま書く（比べるためだけで、ファイルには出さない）。
    json written = WriteGraph(
        single, [](compositor::TextureId id) { return json(id); },
        [](compositor::MaterialAssetId id) { return json(id); },
        [](compositor::PaintMaskId id) { return json(id); });
    json settings = json::object();
    if (written.contains("nodes") && !written["nodes"].empty()) {
        settings = std::move(written["nodes"][0]);
        for (const char* key : {"id", "kind", "component", "position", "inputs", "outputs", "note", "bypass"}) {
            settings.erase(key);
        }
    }
    return settings;
}

bool ReadNodeJson(const graph::Node& base, const json& settings, graph::Node& out) {
    const graph::NodeDefinition* definition = graph::FindNodeDefinition(base.kind);
    if (definition == nullptr || !settings.is_object()) return false;
    json item = settings;
    item["id"] = 1;
    item["kind"] = definition->name;
    const json graphJson = {{"nodes", json::array({item})}, {"links", json::array()}};
    // WriteNodeJson が ID のまま書いた参照を、そのまま ID として読む。
    const auto asId = [](const json& value) {
        return value.is_number_unsigned() ? value.get<uint32_t>() : 0u;
    };
    graph::NodeGraph graphData;
    if (!ReadGraph(graphJson, graphData, asId, asId, asId, graph::TerrainScale{}) || graphData.Nodes().empty()) {
        return false;
    }
    out = base;
    out.settings = graphData.Nodes().front().settings;
    return true;
}

json EnumFieldsOf(const graph::Node& node) {
    std::vector<RecordedEnum> recorded;
    g_enumRecorder = &recorded;
    const json settings = WriteNodeJson(node);
    g_enumRecorder = nullptr;
    // 文字列の値のうち、EnumName が書いた値と一致し、その表が 1 つに決まるものを列挙とみなす。
    // 配列の要素（"/layer/channels/2"）は 1 つの値ではないので、下で配列ごとに見る。
    json enums = json::object();
    const json flat = settings.flatten();
    const auto dotted = [](std::string pointer) {
        pointer.erase(0, 1);
        std::replace(pointer.begin(), pointer.end(), '/', '.');
        return pointer;
    };
    std::set<std::string> arrays;
    for (const auto& entry : flat.items()) {
        const std::string& key = entry.key();
        const std::string last = key.substr(key.rfind('/') + 1);
        if (!last.empty() && std::all_of(last.begin(), last.end(), [](char c) { return c >= '0' && c <= '9'; })) {
            arrays.insert(key.substr(0, key.rfind('/')));
            continue;
        }
        if (!entry.value().is_string()) continue;
        const std::string value = entry.value().get<std::string>();
        std::set<std::vector<std::string>> matches;
        for (const RecordedEnum& record : recorded) {
            if (!record.set && record.chosen == value) matches.insert(record.names);
        }
        if (matches.size() == 1) enums[dotted(key)] = *matches.begin();
    }
    // 選択肢の部分集合を持つ配列（layer.channels）。要素がすべて同じ表に入るもの。
    for (const std::string& pointer : arrays) {
        const json& values = settings.at(json::json_pointer(pointer));
        for (const RecordedEnum& record : recorded) {
            if (!record.set) continue;
            const bool subset = std::all_of(values.begin(), values.end(), [&](const json& value) {
                return value.is_string() &&
                       std::find(record.names.begin(), record.names.end(), value.get<std::string>()) != record.names.end();
            });
            if (subset) enums[dotted(pointer)] = record.names;
        }
    }
    // レイヤーの種類はノードの種類で決まり、読み込みでファイルの値を使わない。
    enums.erase("layer.kind");
    return enums;
}

void SetGraphReadIssueSink(std::vector<GraphReadIssue>* sink) {
    g_graphReadIssues = sink;
}

namespace {
const char* const kValueTypeNames[] = {"Material", "Mask", "Path", "Volume", "",
                                       "CloudShape", "Points", "Instances", "Wind",
                                       "RoadPath", "Mesh"};
}  // namespace

const char* ValueTypeName(graph::ValueType type) {
    const auto index = static_cast<size_t>(type);
    return index < std::size(kValueTypeNames) ? kValueTypeNames[index] : "";
}

json NodeCatalog() {
    const auto typeName = [](graph::ValueType type) { return ValueTypeName(type); };
    const TextureWriter noTexture = [](compositor::TextureId) { return json(); };
    const auto noMaterial = [](compositor::MaterialAssetId) { return json(); };
    const auto noPaint = [](compositor::PaintMaskId) { return json(); };

    json nodes = json::array();
    for (const graph::NodeDefinition& definition : graph::NodeDefinitions()) {
        if (definition.kind == graph::NodeKind::Missing) continue;
        json item;
        item["kind"] = definition.name;
        item["title"] = definition.title;
        item["description"] = definition.description.japanese;  // カタログは言語の設定によらず日本語
        json inputs = json::array(), outputs = json::array();
        for (const graph::PinDefinition& pin : definition.pins) {
            (pin.kind == graph::PinKind::Input ? inputs : outputs)
                .push_back({{"name", pin.label}, {"type", typeName(pin.valueType)}});
        }
        item["inputs"] = std::move(inputs);
        item["outputs"] = std::move(outputs);
        if (definition.kind == graph::NodeKind::CloudMerge || definition.kind == graph::NodeKind::ModelMerge) {
            item["variadicInputs"] = true;
        }

        // 既定の設定を保存と同じ書き方で出す。ファイルで省いた値はこの値になる。
        graph::NodeGraph graphData;
        graphData.CreateNode(definition.kind);
        json written = WriteGraph(graphData, noTexture, noMaterial, noPaint);
        json defaults = json::object();
        if (written.contains("nodes") && !written["nodes"].empty()) {
            defaults = written["nodes"][0];
            for (const char* key : {"id", "kind", "component", "position", "inputs", "outputs"}) defaults.erase(key);
        }
        const json enums = EnumFieldsOf(graphData.Nodes().front());
        item["defaults"] = std::move(defaults);
        if (!enums.empty()) item["enums"] = std::move(enums);
        nodes.push_back(std::move(item));
    }

    json catalog;
    catalog["format"] = "terrain-graph.node-catalog";
    catalog["version"] = 1;
    catalog["nodes"] = std::move(nodes);
    catalog["valueTypes"] = json::array();
    for (const char* name : kValueTypeNames) {
        if (*name != '\0') catalog["valueTypes"].push_back(name);
    }
    return catalog;
}

// ノードの設定が持つ参照を 1 つずつ置き換える。保存と同じ書き出し / 読み込みを
// 通すので、レイヤーの中に散らばった参照（マスク・ハイト・マテリアル）を漏れなく辿れる。
void RemapNodeReferences(graph::NodeSettings& settings, const NodeReferenceRemap& remap) {
    const auto texture = [&remap](compositor::TextureId id) {
        return (id != compositor::kNoTexture && remap.texture) ? remap.texture(id) : id;
    };
    if (auto* layer = std::get_if<graph::LayerNodeSettings>(&settings)) {
        const json body = WriteLayer(
            layer->layer, [](compositor::TextureId id) { return json(id); },
            [](compositor::MaterialAssetId id) { return json(id); },
            [](compositor::PaintMaskId id) { return json(id); });
        const auto id = [](const json& value) {
            return value.is_number_unsigned() ? value.get<uint32_t>() : 0u;
        };
        layer->layer = ReadLayer(
            body, [&](const json& value) { return texture(id(value)); },
            [&](const json& value) {
                const compositor::MaterialAssetId material = id(value);
                return (material != compositor::kNoMaterialAsset && remap.material)
                           ? remap.material(material) : material;
            },
            [&](const json& value) {
                const compositor::PaintMaskId paint = id(value);
                return (paint != compositor::kNoPaintMask && remap.paint) ? remap.paint(paint) : paint;
            });
    } else if (auto* mask = std::get_if<graph::MaskNodeSettings>(&settings)) {
        mask->map.texture = texture(mask->map.texture);
    } else if (auto* shoulder = std::get_if<graph::ShoulderNodeSettings>(&settings)) {
        if (shoulder->shoulder.material != compositor::kNoMaterialAsset && remap.material)
            shoulder->shoulder.material = remap.material(shoulder->shoulder.material);
        for (graph::RoadShoulderSwitch& change : shoulder->shoulder.switches)
            if (change.material != compositor::kNoMaterialAsset && remap.material)
                change.material = remap.material(change.material);
    } else if (auto* roadMesh = std::get_if<graph::RoadMeshNodeSettings>(&settings)) {
        if (roadMesh->mesh.material != compositor::kNoMaterialAsset && remap.material)
            roadMesh->mesh.material = remap.material(roadMesh->mesh.material);
    } else if (auto* marking = std::get_if<graph::LaneMarkingNodeSettings>(&settings)) {
        for (graph::RoadMarkingLine& line : marking->marking.lines)
            if (line.material != compositor::kNoMaterialAsset && remap.material) line.material = remap.material(line.material);
    } else if (auto* scatter = std::get_if<graph::ModelScatterSettings>(&settings)) {
        if (remap.model) {
            for (graph::ModelChoice& choice : scatter->models) choice.model = remap.model(choice.model);
        }
    } else if (auto* place = std::get_if<graph::ModelPlaceSettings>(&settings)) {
        if (remap.model) place->model = remap.model(place->model);
    }
}

bool SaveProject(const std::filesystem::path& path, rhi::Device& device,
                 const ProjectRefs& refs, ProjectWorkspace* workspace) {
    // 裸のファイル名（親ディレクトリ無し）で保存すると相対パスが作れず、
    // 全参照が絶対パスで書かれてしまう。先に絶対化してから基準を取る。
    std::error_code absoluteError;
    const fs::path absolutePath = fs::absolute(path, absoluteError);
    const fs::path& savePath = absoluteError ? path : absolutePath;
    const fs::path baseDir = savePath.parent_path();

    if (workspace && (savePath.extension() != L".tgscene" || !workspace->Contains(savePath) ||
                      (refs.saveSharedAssets && !SaveSharedAssets(*workspace, refs)))) return false;
    json document;
    document["format"] = kProjectFormat;
    document["version"] = kProjectFormatVersion;
    document["app"] = TG_APP_VERSION;

    // --- テクスチャ（画像は参照。パスはプロジェクトからの相対） -----------
    // ファイルの中では通し番号で参照する。実行中の ID をそのまま書くと、
    // 削除して番号が飛んだときにファイルが読みにくくなる。
    std::unordered_map<compositor::TextureId, int> textureIndex;
    json textures = json::array();
    for (const compositor::LibraryTexture& entry : refs.textures.Entries()) {
        const int index = static_cast<int>(textures.size()) + 1;
        textureIndex[entry.id] = index;

        json node;
        node["id"] = index;
        node["name"] = entry.name;
        node["path"] = RelativePathString(entry.path, baseDir);
        textures.push_back(std::move(node));
    }
    document["textures"] = std::move(textures);

    const TextureWriter writeTexture = [&textureIndex](compositor::TextureId id) {
        const auto it = textureIndex.find(id);
        return (it != textureIndex.end()) ? json(it->second) : json();
    };

    // --- マテリアル（構造ごと埋め込む） -----------------------------------
    std::unordered_map<compositor::MaterialAssetId, int> materialIndex;
    json materials = json::array();
    for (const compositor::MaterialAsset& asset : refs.materials.Entries()) {
        const int index = static_cast<int>(materials.size()) + 1;
        materialIndex[asset.id] = index;

        json node = WriteMaterialBody(asset, writeTexture, [&](const fs::path& path) { return json(RelativePathString(path, baseDir)); });
        node["id"] = index;
        if (workspace) { node["_assetPath"] = ToUtf8Portable(asset.assetPath); node["uid"] = asset.assetUid; }
        materials.push_back(std::move(node));
    }
    for (auto& node : materials) if (node.contains("_layerMaterial")) MapLayerMaterials(node, [&](const json& value) -> json {
        const auto found = materialIndex.find(value.is_number_unsigned() || value.is_number_integer() ? value.get<uint32_t>() : 0);
        return found == materialIndex.end() ? json(0) : json(found->second);
    });
    document["materials"] = std::move(materials);
    // FBXは参照パスを保存し、マテリアルIDは文書内の番号へ変換する。
    if (refs.models != nullptr) {
        json models = json::array();
        for (const auto& asset : *refs.models) {
            json slots = json::array();
            for (const auto id : asset.materials) {
                const auto found = materialIndex.find(id);
                slots.push_back(found == materialIndex.end() ? json() : json(found->second));
            }
            models.push_back({{"id", asset.id}, {"name", asset.name},
                              {"path", RelativePathString(asset.path, baseDir)},
                              {"materials", slots}});
            WriteModelVariant(asset, models.back());
            WriteModelSlots(asset, models.back());
            WriteModelLodScreenSizes(asset, models.back());
            WriteModelImpostor(asset, models.back(), [&](const fs::path& path) { return json(RelativePathString(path, baseDir)); });
            if (workspace) { models.back()["_assetPath"] = ToUtf8Portable(asset.assetPath); models.back()["uid"] = asset.assetUid; }
        }
        document["models"] = std::move(models);
    }

    // --- ペイントマスク（PNG でサイドカーへ） -----------------------------
    // 手続きで再現できないので画像として持ち出す。
    // 参照しているのはレイヤーだけなので、レイヤーから辿って集める。
    std::unordered_map<compositor::PaintMaskId, int> paintIndex;
    json paintMasks = json::array();
    const fs::path paintDir = PaintMaskDirectory(savePath);
    // 今回書いたファイル名を控えておき、書き終えてから前回の残りを片付ける。
    std::vector<fs::path> writtenPaintFiles;
    bool paintSaveFailed = false;
    const auto collectPaintMask = [&](compositor::PaintMaskId id) {
        if (id == compositor::kNoPaintMask || paintIndex.count(id) != 0) {
            return;
        }
        const std::vector<uint8_t> pixels = refs.paintMasks.ReadPixels(device, id);
        const uint32_t resolution = refs.paintMasks.Resolution();
        if (pixels.empty()) {
            TG_LOG_ERROR(ui::Tr("ペイントマスクを読み出せないため保存を中止します", "Cannot read back the paint masks. Save aborted"));
            paintSaveFailed = true;
            return;
        }

        const int index = static_cast<int>(paintMasks.size()) + 1;
        const std::string fileName = PaintMaskFileName(static_cast<size_t>(index));
        std::error_code error;
        fs::create_directories(paintDir, error);
        if (!SaveGray8Png(paintDir / FromUtf8(fileName), resolution, resolution, resolution,
                          pixels.data())) {
            TG_LOG_WARN(ui::Tr("ペイントマスクを書き出せませんでした: %s", "Could not write the paint mask: %s"), fileName.c_str());
            paintSaveFailed = true;
            return;
        }

        paintIndex[id] = index;
        writtenPaintFiles.push_back(FromUtf8(fileName));
        json node;
        node["id"] = index;
        node["resolution"] = resolution;
        // サイドカーの場所はプロジェクト名から決まるので、ファイル名だけ持つ。
        node["file"] = fileName;
        paintMasks.push_back(std::move(node));
    };
    // ペイントマスクはグラフのノードから辿って集める。
    for (const graph::Node& node : refs.graph.Nodes()) {
        if (const auto* settings = std::get_if<graph::LayerNodeSettings>(&node.settings)) {
            collectPaintMask(settings->layer.mask.paint);
        }
    }
    document["paintMasks"] = std::move(paintMasks);
    if (paintSaveFailed) return false;
    document["paintResolution"] = refs.paintMasks.Resolution();
    // マスクを減らしたときに前回の PNG が残らないよう、ここで片付ける。

    // --- ノードグラフ -----------------------------------------------------
    // 版 4 から layers 節は書かない。合成の構造はグラフだけが持つ。
    const std::function<json(compositor::MaterialAssetId)> writeMaterial =
        [&materialIndex](compositor::MaterialAssetId id) {
            const auto it = materialIndex.find(id);
            return (it != materialIndex.end()) ? json(it->second) : json();
        };
    const std::function<json(compositor::PaintMaskId)> writePaint =
        [&paintIndex](compositor::PaintMaskId id) {
            const auto it = paintIndex.find(id);
            return (it != paintIndex.end()) ? json(it->second) : json();
        };
    document["graph"] = WriteGraph(refs.graph, writeTexture, writeMaterial, writePaint);

    // 天球はマテリアルと同じく、構造ごと埋め込む（画像だけ相対パスの参照）。
    // **シーンが持つ天球は適用中の 1 つだけ。** 配列の形は旧シーンとの互換のために残す。
    json skies = json::array();
    if (const renderer::SkyAsset* asset = refs.skies.Active(); asset != nullptr) {
        skies.push_back(WriteSky(*asset, baseDir));
        if (workspace) { skies.back()["_assetPath"] = ToUtf8Portable(asset->assetPath); skies.back()["uid"] = asset->assetUid; }
    }
    document["skies"] = std::move(skies);
    document["activeSky"] = 0;

    document["preview"] = WritePreview(refs.renderer);

    if (workspace) {
        if (refs.components && refs.components->is_array()) document["_components"] = *refs.components;
        if (refs.componentOnly >= 0) document["_componentOnly"] = refs.componentOnly;
        document["_componentWrite"] = refs.componentWrite;
        if (refs.atmosphereAsset) document["_atmosphereAsset"] = *refs.atmosphereAsset;
        // 共有アセット（マテリアル / モデル / 天球）は上の SaveSharedAssets で書き終えている。
        // ここで書き直さない（uid の無い＝まだファイルを持たないものだけ SaveScene が作る）。
        if (!workspace->SaveScene(savePath, document, false)) return false;
        if (refs.components && refs.componentOnly < 0 && document.contains("components")) *refs.components = document["components"];
        if (refs.atmosphereAsset && refs.componentOnly < 0 && document.contains("atmosphere")) *refs.atmosphereAsset = document["atmosphere"];
        RemoveStalePaintMasks(paintDir, writtenPaintFiles);
        return true;
    }
    if (!WriteJsonFile(savePath, document)) {
        return false;
    }
    RemoveStalePaintMasks(paintDir, writtenPaintFiles);
    TG_LOG_INFO(ui::Tr("プロジェクトを保存しました: %s", "Saved the project: %s"), ToUtf8Portable(savePath).c_str());
    return true;
}

bool LoadProject(const std::filesystem::path& path, rhi::Device& device,
                 rhi::PipelineCache& pipelineCache, const ProjectRefs& refs, ProjectWorkspace* workspace) {
    json document;
    if (!(workspace ? workspace->ReadScene(path, document)
                    : ReadJsonFile(path, kProjectFormat, kProjectFormatVersion, document))) {
        if (workspace) TG_LOG_ERROR(ui::Tr("シーンまたは参照アセットを開けません: %s", "Cannot open the scene or its referenced assets: %s"), ToUtf8Portable(path).c_str());
        return false;
    }

    if (const auto* entries = FindMember(document, "materials"); entries && entries->is_array()) {
        for (const auto& entry : *entries) if (entry.is_object() && entry.contains("materials")) {
            graph::LayerMaterial candidate; std::string error;
            if (!ReadLayerMaterial(entry, candidate, error)) { TG_LOG_ERROR("%s", error.c_str()); return false; }
        }
    }
    if (refs.components) *refs.components = document.value("_components", json());
    if (refs.atmosphereAsset) *refs.atmosphereAsset = document.value("_atmosphereAsset", json());
    const fs::path baseDir = path.parent_path();
    const fs::path paintDir = PaintMaskDirectory(path);

    // ここから先は現在の中身を捨てて入れ替える。読み込みは GPU 待機を伴うため、
    // 呼び出し側がフレームの外で呼んでいること。
    refs.paintMasks.Clear(device);
    refs.materials.Clear(device);
    refs.skies.Clear(device);
    refs.textures.Clear(device);

    // --- テクスチャ -------------------------------------------------------
    std::unordered_map<int, compositor::TextureId> textureIds;
    if (const json* textures = FindMember(document, "textures");
        textures != nullptr && textures->is_array()) {
        // 画像は先にまとめて裏でデコードしておく。1 枚ずつ順に読むと、2K〜4K の EXR が
        // 数十枚あるシーンでは数秒かかる（読み込み時間の大半）。
        std::vector<fs::path> prefetch;
        for (const json& node : *textures) {
            if (!node.is_object() || ReadInt(node, "id", 0) <= 0) continue;
            const fs::path texturePath = ResolvePath(ReadString(node, "path"), baseDir);
            if (!texturePath.empty()) prefetch.push_back(texturePath);
        }
        PrefetchImages(prefetch);
        for (const json& node : *textures) {
            if (!node.is_object()) {
                continue;
            }
            const int index = ReadInt(node, "id", 0);
            const fs::path texturePath = ResolvePath(ReadString(node, "path"), baseDir);
            if (index <= 0 || texturePath.empty()) {
                continue;
            }
            const std::string name = ReadString(node, "name");
            compositor::TextureId id = refs.textures.Load(device, pipelineCache, texturePath);
            if (id == compositor::kNoTexture) {
                // 画像が見つからなくても、残りは読み込む。**参照は捨てない。**
                // パスと名前だけの「リンク切れ」として登録し、マテリアルやノードの
                // 割り当てはそこへ繋いでおく。消してしまうと、次に保存した時点で
                // どのファイルを指していたかが失われ、繋ぎ直せなくなる。
                TG_LOG_WARN(ui::Tr("テクスチャが見つかりません（リンク切れ）: %s", "Texture not found (broken link): %s"),
                            ToUtf8Portable(texturePath).c_str());
                id = refs.textures.AddMissing(texturePath, name);
                if (id == compositor::kNoTexture) {
                    continue;
                }
            }
            textureIds[index] = id;
            if (compositor::LibraryTexture* entry = refs.textures.FindMutable(id);
                entry != nullptr && !name.empty()) {
                entry->name = name;
            }
        }
        // 受け取られなかった先読み（リンク切れ等）を捨てる。
        DiscardPrefetchedImages();
    }
    const TextureReader readTexture = [&textureIds](const json& node) {
        if (!node.is_number_integer()) {
            return compositor::kNoTexture;
        }
        const auto it = textureIds.find(node.get<int>());
        return (it != textureIds.end()) ? it->second : compositor::kNoTexture;
    };

    // --- マテリアル -------------------------------------------------------
    std::unordered_map<int, compositor::MaterialAssetId> materialIds;
    if (const json* materials = FindMember(document, "materials");
        materials != nullptr && materials->is_array()) {
        for (const json& node : *materials) {
            if (!node.is_object()) {
                continue;
            }
            const int index = ReadInt(node, "id", 0);
            const compositor::MaterialAssetId id = refs.materials.Add(ui::Tr("マテリアル", "Material"));
            if (compositor::MaterialAsset* asset = refs.materials.FindMutable(id);
                asset != nullptr) {
                ReadMaterialBody(node, *asset, readTexture, baseDir);
                asset->assetPath = FromUtf8(ReadString(node, "_assetPath"));
                asset->assetUid = ReadString(node, "uid");
                asset->thumbnailDirty = true;
            }
            if (index > 0) {
                materialIds[index] = id;
            }
        }
    }

    for (const auto& entry : refs.materials.Entries()) if (entry.layerMaterial) {
        auto* asset = refs.materials.FindMutable(entry.id);
        const auto remap = [&](graph::PresetMaterial& layer) { const auto found = materialIds.find(static_cast<int>(layer.material)); layer.material = found == materialIds.end() ? 0 : found->second; };
        for (auto& layer : asset->layerMaterial->materials) remap(layer);
        if (asset->layerMaterial->materialGraph) for (auto& node : asset->layerMaterial->materialGraph->nodes) remap(node.settings);
    }
    // 欠けたFBXも参照を残す。別の場所へ保存し直しても割り当てを失わない。
    if (refs.models != nullptr) {
        refs.models->clear();
        if (const json* models = FindMember(document, "models"); models && models->is_array()) {
            for (const auto& node : *models) {
                if (!node.is_object()) continue;
                renderer::ModelAsset asset;
                asset.id = refs.models->size() + 1;
                if (const auto* savedId = FindMember(node,"id"); savedId && savedId->is_number_integer() && *savedId > 0)
                    asset.id = savedId->get<uint64_t>();
                while (std::any_of(refs.models->begin(),refs.models->end(),[&](const auto& existing){ return existing.id==asset.id; })) ++asset.id;
                asset.name = ReadString(node, "name");
                asset.assetPath = FromUtf8(ReadString(node, "_assetPath"));
                asset.assetUid = ReadString(node, "uid");
                asset.path = baseDir / FromUtf8(ReadString(node, "path"));
                ReadModelVariant(node, asset);
                if (!renderer::LoadModel(asset.path, asset)) {
                    TG_LOG_WARN(ui::Tr("モデルの読み込みに失敗: %s", "Failed to load the model: %s"), asset.error.c_str());
                }
                ReadModelLodScreenSizes(node, asset);
                ReadModelImpostor(node, asset, [&](const json& value) { return ImpostorPathFromString(value, baseDir); });
                if (const json* slots = FindMember(node, "materials"); slots && slots->is_array()) {
                    asset.materials.resize(std::max(asset.materials.size(), slots->size()));
                    for (size_t i = 0; i < slots->size(); ++i) {
                        if (!(*slots)[i].is_number_integer()) continue;
                        const auto found = materialIds.find((*slots)[i].get<int>());
                        if (found != materialIds.end()) asset.materials[i] = found->second;
                    }
                }
                ReadModelSlots(node, asset);
                refs.models->push_back(std::move(asset));
            }
        }
    }

    // --- ペイントマスク ---------------------------------------------------
    std::unordered_map<int, compositor::PaintMaskId> paintIds;
    uint32_t paintResolution = ReadUInt(document, "paintResolution", 1024);
    if (const json* paintMasks = FindMember(document, "paintMasks");
        paintMasks != nullptr && paintMasks->is_array()) {
        for (const json& node : *paintMasks) {
            if (!node.is_object()) {
                continue;
            }
            const int index = ReadInt(node, "id", 0);
            const std::string fileName = ReadString(node, "file");
            if (index <= 0 || fileName.empty()) {
                continue;
            }

            LdrImage image;
            if (!LoadLdrImage(paintDir / FromUtf8(fileName), image) || !image.IsValid()) {
                TG_LOG_WARN(ui::Tr("ペイントマスクを読み込めませんでした: %s", "Could not load the paint mask: %s"), fileName.c_str());
                continue;
            }
            if (image.width != image.height) {
                TG_LOG_WARN(ui::Tr("ペイントマスクが正方ではありません: %s", "Paint mask is not square: %s"), fileName.c_str());
                continue;
            }

            // LoadLdrImage は RGBA8 で返す。R だけ取り出す。
            std::vector<uint8_t> gray(static_cast<size_t>(image.width) * image.height);
            for (size_t i = 0; i < gray.size(); ++i) {
                gray[i] = image.pixels[i * 4];
            }
            const compositor::PaintMaskId id =
                refs.paintMasks.AddFromPixels(device, image.width, gray);
            if (id == compositor::kNoPaintMask) {
                continue;
            }
            paintIds[index] = id;
            paintResolution = image.width;
        }
    }
    // 解像度の要求も揃える。揃えないと、次の ProcessPendingWork が
    // 読み込む前の解像度へ戻そうとして全マスクをリサンプルしてしまう。
    refs.paintMasks.RequestResolution(paintResolution);

    // --- ノードグラフ（旧形式は layers[] から移行） -----------------------
    const std::function<compositor::MaterialAssetId(const json&)> readMaterial =
        [&materialIds](const json& value) {
            if (!value.is_number_integer()) {
                return compositor::kNoMaterialAsset;
            }
            const auto it = materialIds.find(value.get<int>());
            return (it != materialIds.end()) ? it->second : compositor::kNoMaterialAsset;
        };
    const std::function<compositor::PaintMaskId(const json&)> readPaint =
        [&paintIds](const json& value) {
            if (!value.is_number_integer()) {
                return compositor::kNoPaintMask;
            }
            const auto it = paintIds.find(value.get<int>());
            return (it != paintIds.end()) ? it->second : compositor::kNoPaintMask;
        };
    // 旧形式の layers[]（版 3 以前）。移行用に一旦読み込んでおく。
    std::vector<compositor::MaterialLayer> legacyLayers;
    if (const json* layers = FindMember(document, "layers");
        layers != nullptr && layers->is_array()) {
        for (const json& node : *layers) {
            if (!node.is_object()) {
                continue;
            }
            legacyLayers.push_back(ReadLayer(node, readTexture, readMaterial, readPaint));
        }
    }

    // 実寸（scale）を持たないソースが引き継ぐ値。実寸をノードへ移す前のファイルは、
    // プレビュー設定に平面のサイズと変位量を持っている。**そちらを正とする**
    // （既定値を入れると、開いただけで地形の大きさが変わってしまう）。
    graph::TerrainScale scaleFallback;
    if (const json* preview = FindMember(document, "preview");
        preview != nullptr && preview->is_object()) {
        const renderer::PreviewDefaults& previewDefaults = renderer::kPreviewDefaults;


        scaleFallback.sizeMeters = ReadFloat(*preview, "planeSize", previewDefaults.planeSize);
        scaleFallback.heightMeters =
            ReadFloat(*preview, "displacementScale", previewDefaults.displacementScale);
    }

    // グラフの決め方。
    //   版 4 以降: graph 節が唯一の合成（無ければ既定へ戻す）。
    //   版 3 以前: 「プレビューに適用」（apply）がオンで保存されていれば graph 節を、
    //             そうでなければ layers[] をグラフへ移行して使う
    //             （当時プレビューに出ていた側を正とする）。
    const int version = ReadInt(document, "version", 0);
    const json* graphNode = FindMember(document, "graph");
    bool graphLoaded = false;
    if (graphNode != nullptr && graphNode->is_object()) {
        const bool legacyApply = ReadBool(*graphNode, "apply", version >= 4);
        if (version >= 4 || legacyApply || legacyLayers.empty()) {
            graphLoaded =
                ReadGraph(*graphNode, refs.graph, readTexture, readMaterial, readPaint,
                          scaleFallback);
        }
    }
    if (!graphLoaded) {
        if (!legacyLayers.empty()) {
            TG_LOG_INFO(ui::Tr("旧形式のレイヤーをノードグラフへ移行しました（%zu 枚）", "Migrated legacy layers to the node graph (%zu layers)"),
                        legacyLayers.size());
            refs.graph = MigrateLayersToGraph(std::move(legacyLayers));
        } else {
            refs.graph = graph::NodeGraph::CreateDefault();
        }
    }

    // preview が無い（または壊れている）プロジェクトでも必ず既定値で埋める。
    // 呼ばないと、前のプロジェクトのカメラ・ライト・露出が残ってしまう。
    const json* preview = FindMember(document, "preview");
    const json emptyPreview = json::object();
    const json& previewNode =
        (preview != nullptr && preview->is_object()) ? *preview : emptyPreview;
    ReadPreview(previewNode, refs.renderer);

    // 天球。無ければ preview 節から 1 つ作る（天球を入れる前のプロジェクト）。
    if (const json* skies = FindMember(document, "skies");
        skies != nullptr && skies->is_array() && !skies->empty()) {
        std::vector<renderer::SkyAssetId> ids;
        for (const json& sky : *skies) {
            if (!sky.is_object()) {
                continue;
            }
            ids.push_back(ReadSky(sky, refs.skies, baseDir));
        }
        const auto activeIndex = static_cast<size_t>(ReadUInt(document, "activeSky", 0));
        if (activeIndex < ids.size()) {
            refs.skies.SetActive(ids[activeIndex]);
        }
    } else {
        MigrateSkyFromPreview(previewNode, refs.skies, baseDir);
    }
    refs.skies.EnsureDefault();
    // 旧シーンは天球を複数持っていた。適用中の 1 つだけを引き継ぐ。
    KeepOnlyActiveSky(device, refs.skies);

    if (workspace && document.contains("_atmosphereAsset")) {
        if (!LoadWorkEnvironment(*workspace, device, pipelineCache, refs))
            TG_LOG_WARN(ui::Tr("作業用IBLを読み込めません。既定の作業環境を使用します", "Cannot load the working IBL. Using the default working environment"));
    }

    TG_LOG_INFO(ui::Tr("プロジェクトを開きました: %s", "Opened the project: %s"), ToUtf8Portable(path).c_str());
    return true;
}


// 共有アセットは個別に保存する。シーンを切り替えても同じファイルを参照する。
bool SaveWorkEnvironment(ProjectWorkspace& workspace, const ProjectRefs& refs, bool saveAsset) {
    json settings = workspace.WorkEnvironment();
    const auto preview = WritePreview(refs.renderer);
    settings["lightingMode"] = preview["lightingMode"];
    settings["light"] = preview["light"];
    if (auto* asset = refs.skies.ActiveMutable()) {
        if (saveAsset || asset->assetPath.empty()) {
            auto body = WriteSky(*asset, workspace.Root());
            body["uid"] = asset->assetUid;
            body["hdri"] = nullptr;
            if (!asset->sky.hdriPath.empty()) {
                const auto source = workspace.Import(asset->sky.hdriPath, workspace.Root() / L"Imported");
                if (source.empty()) return false;
                body["hdri"] = workspace.Reference(source);
                if (body["hdri"].is_null()) return false;
            }
            auto path = asset->assetPath;
            if (path.empty()) {
                std::string uid;
                path = workspace.FindIdenticalAsset("sky-asset", body, uid);
                if (!path.empty()) body["uid"] = uid;
                else path = workspace.UniquePath(workspace.Root() / L"Skies", asset->name, ".tgsky");
            }
            if (!workspace.SaveAsset(path, "sky-asset", body)) return false;
            asset->assetPath = path; asset->assetUid = ReadString(body, "uid");
        }
        settings["sky"] = workspace.Reference(asset->assetPath);
    }
    return workspace.SetWorkEnvironment(settings);
}

bool LoadWorkEnvironment(ProjectWorkspace& workspace, rhi::Device& device,
                         rhi::PipelineCache& pipelineCache, const ProjectRefs& refs) {
    const auto settings = workspace.WorkEnvironment();
    bool ready = true;
    if (settings.contains("sky")) {
        const auto path = workspace.Resolve(settings["sky"]);
        ready = !path.empty() && LoadSharedAsset(workspace, path, device, pipelineCache, refs);
    }
    auto preview = WritePreview(refs.renderer);
    preview["lightingMode"] = ProjectWorkspace::String(settings, "lightingMode") == "ibl" ? "ibl" : "atmospheric";
    if (settings.contains("light")) preview["light"] = settings["light"];
    ReadPreview(preview, refs.renderer);
    return ready;
}

bool SaveAtmosphereAsset(ProjectWorkspace& workspace, const ProjectRefs& refs, const fs::path& directory) {
    if (!refs.atmosphereAsset) return false;
    auto body = AtmosphereAssetBody(WritePreview(refs.renderer), ui::Tr("大気散乱スカイ", "Atmospheric Sky"));
    fs::path path;
    if (!refs.atmosphereAsset->is_null()) {
        path = workspace.Resolve(*refs.atmosphereAsset);
        json existing;
        if (path.empty() || !workspace.ReadAsset(path, "atmosphere-sky", existing)) return false;
        body["uid"] = ReadString(existing, "uid"); body["name"] = ReadString(existing, "name", ui::Tr("大気散乱スカイ", "Atmospheric Sky"));
    } else path = workspace.UniquePath(directory, ui::Tr("大気散乱スカイ", "Atmospheric Sky"), ".tgatmosphere");
    if (!workspace.SaveAsset(path, "atmosphere-sky", body)) return false;
    *refs.atmosphereAsset = workspace.Reference(path);
    return !refs.atmosphereAsset->is_null();
}

bool SaveSharedAssets(ProjectWorkspace& workspace, const ProjectRefs& refs, const fs::path* only) {
    if (!workspace.Scan()) return false;
    bool valid = true;
    // **まだファイルを持たないアセットの保存先。** 同じ中身のファイルが既にあれば
    // それを使う。新規シーンの既定の天球のように、中身の同じアセットが保存のたびに
    // 「名前_1」「名前_2」と増えていくのを防ぐ。乗っ取らないよう ID も既存のものへ揃える。
    const auto destination = [&](json& body, const char* kind, const wchar_t* folder,
                                 const char* name, const char* extension) {
        std::string existingUid;
        if (ReadString(body, "uid").empty()) {
            const auto existing = workspace.FindIdenticalAsset(kind, body, existingUid);
            if (!existing.empty()) {
                body["uid"] = existingUid;
                return existing;
            }
        }
        return workspace.UniquePath(workspace.Root() / folder, name, extension);
    };
    const auto source = [&](const fs::path& path) -> json {
        if (path.empty()) return nullptr;
        const auto target = workspace.Import(path, workspace.Root() / L"Imported");
        const auto result = target.empty() ? json() : workspace.Reference(target);
        if (result.is_null()) valid = false;
        return result;
    };
    const TextureWriter texture = [&](compositor::TextureId id) -> json {
        const auto* entry = refs.textures.Find(id);
        return entry ? source(entry->path) : json();
    };
    std::unordered_map<compositor::MaterialAssetId, json> materials;
    for (int pass = 0; pass < 2; ++pass) for (const auto& entry : refs.materials.Entries()) {
        if (entry.layerMaterial.has_value() != (pass == 1)) continue;
        auto* asset = refs.materials.FindMutable(entry.id);
        if (only && (only->empty() ? !asset->assetUid.empty() : asset->assetPath != *only)) {
            materials[asset->id] = workspace.Reference(asset->assetPath);
            continue;
        }
        json body = WriteMaterialBody(*asset, texture, source);
        if (asset->layerMaterial) MapLayerMaterials(body, [&](const json& value) -> json {
            const auto found = materials.find(value.is_number_integer() ? value.get<uint32_t>() : 0);
            if (found == materials.end()) { if (value != 0) valid = false; return nullptr; } return found->second;
        });
        body.erase("_layerMaterial");
        const char* kind = asset->layerMaterial ? "layer-material-asset" : "material-asset";
        body["uid"] = asset->assetUid;
        auto path = asset->assetPath;
        if (path.empty()) path = destination(body, kind, L"Materials", asset->name.c_str(), asset->layerMaterial ? ".tglayer" : ".tgmat");
        if (!valid || !workspace.SaveAsset(path, kind, body)) return false;
        asset->assetPath = path; asset->assetUid = ReadString(body, "uid");
        materials[asset->id] = workspace.Reference(path);
    }
    if (refs.models) for (auto& asset : *refs.models) {
        if (only && (only->empty() ? !asset.assetUid.empty() : asset.assetPath != *only)) continue;
        json slots = json::array();
        for (const auto id : asset.materials) {
            const auto found = materials.find(id);
            slots.push_back(found == materials.end() ? json() : found->second);
        }
        json body = {{"name", asset.name}, {"uid", asset.assetUid},
                     {"source", source(asset.path)}, {"materials", slots}};
        WriteModelVariant(asset, body);
        WriteModelSlots(asset, body);
        WriteModelLodScreenSizes(asset, body);
        // 画像が消えていても保存は止めない（参照を落とし、読むときは焼いていない扱い）。
        WriteModelImpostor(asset, body, [&](const fs::path& path) {
            std::error_code error;
            return fs::is_regular_file(path, error) ? source(path) : json();
        });
        auto path = asset.assetPath;
        if (path.empty()) path = destination(body, "model-asset", L"Models", asset.name.c_str(), ".tgmodel");
        if (!valid || !workspace.SaveAsset(path, "model-asset", body)) return false;
        asset.assetPath = path; asset.assetUid = ReadString(body, "uid");
    }
    if (only) {
        const auto* sky = refs.skies.Active();
        return valid && (!sky || (only->empty() ? !sky->assetUid.empty() : sky->assetPath != *only) || SaveWorkEnvironment(workspace, refs));
    }
    return valid && SaveWorkEnvironment(workspace, refs);
}

bool LoadSharedAsset(ProjectWorkspace& workspace, const fs::path& path,
                     rhi::Device& device, rhi::PipelineCache& pipelineCache, const ProjectRefs& refs,
                     bool reload) {
    if (!workspace.Scan()) return false;
    // 読み込み・サムネイル表示でアセットの原本を書き換えない。
    json header;
    if (!workspace.Contains(path) || !ProjectWorkspace::ReadJson(path, header)) return false;
    const auto assetUid = ReadString(header, "uid");
    if (assetUid.empty()) return false;
    const json ref = {{"uid", assetUid}, {"path", RelativePathString(path, workspace.Root())}};
    const auto ext = path.extension();
    if (_wcsicmp(ext.c_str(), L".tgatmosphere") == 0) {
        json document = {{"atmosphere", ref}, {"preview", WritePreview(refs.renderer)}};
        if (!ExpandSceneAtmosphere(workspace, document)) return false;
        ReadPreview(document["preview"], refs.renderer);
        if (refs.atmosphereAsset) *refs.atmosphereAsset = ref;
        return true;
    }
    const bool graphAsset = ext == L".tgterrain" || ext == L".tgcloud";
    const int graphComponent = ext == L".tgcloud" ? 1 : 0;
    const char* key = (_wcsicmp(ext.c_str(), L".tgmat") == 0 || _wcsicmp(ext.c_str(), L".tglayer") == 0) ? "materials" :
                      _wcsicmp(ext.c_str(), L".tgmodel") == 0 ? "models" : "skies";
    json document;
    if (graphAsset) {
        document["components"] = json::array({{{"role", graphComponent ? "cloud" : "terrain"}, {"asset", ref}}});
        if (!ExpandSceneComponents(workspace, document)) return false;
    } else document[key] = json::array({{{"id", 1}, {"asset", ref}}});
    if (!workspace.Expand(document)) return false;
    std::unordered_map<int, compositor::TextureId> textures;
    for (const auto& node : document["textures"]) {
        const auto texturePath = FromUtf8(ReadString(node, "path"));
        auto id = refs.textures.Load(device, pipelineCache, texturePath);
        if (!id) id = refs.textures.AddMissing(texturePath, ReadString(node, "name"));
        textures[ReadInt(node, "id", 0)] = id;
    }
    const TextureReader texture = [&](const json& value) {
        const auto found = textures.find(value.is_number_integer() ? value.get<int>() : 0);
        return found == textures.end() ? compositor::kNoTexture : found->second;
    };
    std::unordered_map<int, compositor::MaterialAssetId> materials;
    std::vector<compositor::MaterialAssetId> loadedLayers;
    for (const auto& node : document["materials"]) {
        auto uid = ReadString(node, "uid");
        auto existing = std::find_if(refs.materials.Entries().begin(), refs.materials.Entries().end(),
                                     [&](const auto& a) { return a.assetUid == uid; });
        compositor::MaterialAssetId id;
        if (existing != refs.materials.Entries().end()) {
            id = existing->id;
            // 戻す場合だけ、ID（＝レイヤーやグラフからの参照）を保ったまま中身を読み直す。
            if (auto* asset = reload ? refs.materials.FindMutable(id) : nullptr) {
                // maps 節の無いアセットでは読み手が触らないので、先に既定へ戻しておく。
                const compositor::MaterialAsset defaults;
                asset->baseColor = defaults.baseColor; asset->normal = defaults.normal;
                asset->roughness = defaults.roughness; asset->metallic = defaults.metallic;
                asset->ambientOcclusion = defaults.ambientOcclusion; asset->height = defaults.height;
                asset->flipNormalGreen = defaults.flipNormalGreen;
                asset->opacity = defaults.opacity;
                ReadMaterialBody(node, *asset, texture, {});
                if (asset->layerMaterial) loadedLayers.push_back(id);
                refs.materials.MarkThumbnailDirty(id);
            }
        } else {
            id = refs.materials.Add(ReadString(node, "name"));
            auto* asset = refs.materials.FindMutable(id);
            ReadMaterialBody(node, *asset, texture, {});
            if (asset->layerMaterial) loadedLayers.push_back(id);
            asset->assetUid = uid; asset->assetPath = FromUtf8(ReadString(node, "_assetPath"));
        }
        materials[ReadInt(node, "id", 0)] = id;
    }
    for (const auto id : loadedLayers) {
        auto& layer = *refs.materials.FindMutable(id)->layerMaterial;
        const auto remap = [&](graph::PresetMaterial& m) { const auto found = materials.find(static_cast<int>(m.material)); m.material = found == materials.end() ? 0 : found->second; };
        for (auto& m : layer.materials) remap(m);
        if (layer.materialGraph) for (auto& n : layer.materialGraph->nodes) remap(n.settings);
    }
    if (refs.models) for (const auto& node : document["models"]) {
        const auto uid = ReadString(node, "uid");
        const auto loaded = std::find_if(refs.models->begin(), refs.models->end(), [&](const auto& a) { return a.assetUid == uid; });
        if (loaded != refs.models->end()) {
            if (!reload) continue;
            // ID を保ったまま名前・参照元・素材の割り当てをファイルの内容へ戻す。
            loaded->name = ReadString(node, "name");
            const auto source = FromUtf8(ReadString(node, "path"));
            const int previousVariant = loaded->sourceVariant;
            ReadModelVariant(node, *loaded);
            if (!loaded->geometry || loaded->path != source || loaded->sourceVariant != previousVariant) { loaded->path = source; renderer::LoadModel(source, *loaded); }
            loaded->materials.resize(std::max(loaded->materials.size(), node["materials"].size()), compositor::kNoMaterialAsset);
            ReadModelLodScreenSizes(node, *loaded);
            ReadModelImpostor(node, *loaded, [&](const json& value) { return ImpostorPathFromString(value, {}); });
            size_t slot = 0;
            for (const auto& value : node["materials"]) {
                const auto material = materials.find(value.is_number_integer() ? value.get<int>() : 0);
                loaded->materials[slot++] = material == materials.end() ? compositor::kNoMaterialAsset : material->second;
            }
            ReadModelSlots(node, *loaded);
            continue;
        }
        renderer::ModelAsset asset;
        asset.id = 1;
        for (const auto& a : *refs.models) asset.id = std::max(asset.id, a.id + 1);
        asset.assetUid = uid; asset.assetPath = FromUtf8(ReadString(node, "_assetPath"));
        asset.name = ReadString(node, "name"); asset.path = FromUtf8(ReadString(node, "path"));
        ReadModelVariant(node, asset);
        renderer::LoadModel(asset.path, asset);
        asset.materials.resize(std::max(asset.materials.size(), node["materials"].size()));
        ReadModelLodScreenSizes(node, asset);
        ReadModelImpostor(node, asset, [&](const json& value) { return ImpostorPathFromString(value, {}); });
        size_t i = 0;
        for (const auto& value : node["materials"]) {
            const auto found = materials.find(value.is_number_integer() ? value.get<int>() : 0);
            asset.materials[i++] = found == materials.end() ? compositor::kNoMaterialAsset : found->second;
        }
        ReadModelSlots(node, asset);
        refs.models->push_back(std::move(asset));
    }
    for (const auto& node : document["skies"]) {
        const auto uid = ReadString(node, "uid");
        const auto existing = std::find_if(refs.skies.Entries().begin(), refs.skies.Entries().end(), [&](const auto& a) { return a.assetUid == uid; });
        // 戻す場合は、編集した天球を残さずファイルから作り直したものへ差し替える。
        if (reload || existing == refs.skies.Entries().end()) refs.skies.SetActive(ReadSky(node, refs.skies, workspace.Root()));
        else refs.skies.SetActive(existing->id);
        // 天球を開く＝シーンの天球を差し替える。前の天球は残さない。
        KeepOnlyActiveSky(device, refs.skies);
    }
    if (graphAsset) {
        std::unordered_map<int, compositor::PaintMaskId> paints;
        for (const auto& entry : document["paintMasks"]) {
            LdrImage image;
            if (!LoadLdrImage(FromUtf8(ReadString(entry, "file")), image) || !image.IsValid() || image.width != image.height) return false;
            std::vector<uint8_t> gray(static_cast<size_t>(image.width) * image.height);
            for (size_t i = 0; i < gray.size(); ++i) gray[i] = image.pixels[i * 4];
            const auto id = refs.paintMasks.AddFromPixels(device, image.width, gray);
            if (!id) return false;
            paints[ReadInt(entry, "id", 0)] = id;
        }
        graph::NodeGraph imported;
        const auto material = [&](const json& value) {
            const auto found = materials.find(value.is_number_integer() ? value.get<int>() : 0);
            return found == materials.end() ? compositor::kNoMaterialAsset : found->second;
        };
        const auto paint = [&](const json& value) {
            const auto found = paints.find(value.is_number_integer() ? value.get<int>() : 0);
            return found == paints.end() ? compositor::kNoPaintMask : found->second;
        };
        if (!document["graph"]["nodes"].empty() && !ReadGraph(document["graph"], imported, texture, material, paint, graph::TerrainScale{})) return false;
        // ノード、ピン、リンクのIDはシーン全体で重複させない。
        auto nodes = refs.graph.Nodes();
        auto links = refs.graph.Links();
        std::set<graph::GraphId> removedPins;
        graph::GraphId nextId = 1;
        for (const auto& node : nodes) {
            nextId = std::max(nextId, node.id + 1);
            for (const auto* pins : {&node.inputs, &node.outputs}) for (const auto& pin : *pins) {
                nextId = std::max(nextId, pin.id + 1);
                if (node.component == graphComponent) removedPins.insert(pin.id);
            }
        }
        for (const auto& link : links) nextId = std::max(nextId, link.id + 1);
        std::erase_if(nodes, [&](const auto& node) { return node.component == graphComponent; });
        std::erase_if(links, [&](const auto& link) { return removedPins.contains(link.startPin) || removedPins.contains(link.endPin); });
        std::set<graph::GraphId> used;  // 残す部品の ID
        for (const auto& node : nodes) {
            used.insert(node.id);
            for (const auto* pins : {&node.inputs, &node.outputs}) for (const auto& pin : *pins) used.insert(pin.id);
        }
        for (const auto& link : links) used.insert(link.id);
        std::map<graph::GraphId, graph::GraphId> ids;
        // 残す部品と重ならない限りファイルの ID のまま使う（ログや評価のレポートの ID をファイルと揃える）。
        const auto remap = [&](graph::GraphId id) {
            if (!ids.contains(id)) {
                graph::GraphId assigned = id;
                if (used.contains(assigned)) {
                    while (used.contains(nextId)) ++nextId;
                    assigned = nextId;
                }
                used.insert(assigned);
                ids[id] = assigned;
            }
            return ids.at(id);
        };
        for (auto node : imported.Nodes()) {
            node.id = remap(node.id); node.component = graphComponent;
            for (auto* pins : {&node.inputs, &node.outputs}) for (auto& pin : *pins) { pin.id = remap(pin.id); pin.nodeId = node.id; }
            if (auto* scatter = std::get_if<graph::ModelScatterSettings>(&node.settings); scatter && refs.models) {
                for (auto& choice : scatter->models) {
                    const auto entry = std::find_if(document["models"].begin(), document["models"].end(), [&](const auto& value) { return ReadInt(value, "id", 0) == choice.model; });
                    if (entry != document["models"].end()) {
                        const auto model = std::find_if(refs.models->begin(), refs.models->end(), [&](const auto& value) { return value.assetUid == ReadString(*entry, "uid"); });
                        if (model != refs.models->end()) choice.model = model->id;
                    }
                }
            }
            if (auto* place = std::get_if<graph::ModelPlaceSettings>(&node.settings); place && refs.models) {
                const auto entry = std::find_if(document["models"].begin(), document["models"].end(), [&](const auto& value) { return ReadInt(value, "id", 0) == place->model; });
                if (entry != document["models"].end()) {
                    const auto model = std::find_if(refs.models->begin(), refs.models->end(), [&](const auto& value) { return value.assetUid == ReadString(*entry, "uid"); });
                    if (model != refs.models->end()) place->model = model->id;
                }
            }
            nodes.push_back(std::move(node));
        }
        for (auto link : imported.Links()) { link.id = remap(link.id); link.startPin = remap(link.startPin); link.endPin = remap(link.endPin); links.push_back(link); }
        refs.graph.Replace(std::move(nodes), std::move(links));
        // グループも、差し替える部品のぶんだけ入れ替える。
        std::erase_if(refs.graph.MutableGroups(), [&](const auto& group) { return group.component == graphComponent; });
        for (graph::NodeGroup group : imported.Groups()) {
            group.component = graphComponent;
            refs.graph.AddGroup(std::move(group));
        }
        if (refs.components) {
            if (!refs.components->is_array()) *refs.components = json::array();
            auto& entries = refs.components->get_ref<json::array_t&>();
            const std::string role = graphComponent ? "cloud" : "terrain";
            std::erase_if(entries, [&](const auto& entry) { return ReadString(entry, "role") == role; });
            entries.push_back({{"role", role}, {"asset", ref}});
        }
    }
    return true;
}

void KeepOnlyActiveSky(rhi::Device& device, renderer::SkyLibrary& skies) {
    skies.EnsureDefault();
    const renderer::SkyAssetId active = skies.ActiveId();
    std::vector<renderer::SkyAssetId> others;
    for (const auto& asset : skies.Entries())
        if (asset.id != active) others.push_back(asset.id);
    for (const auto id : others) skies.Remove(device, id);
}

bool SaveMaterial(const std::filesystem::path& path, const compositor::MaterialAsset& asset,
                  const compositor::TextureLibrary& textures) {
    if (asset.layerMaterial) { TG_LOG_ERROR(ui::Tr("レイヤーマテリアルは共有アセット（.tglayer）として保存してください", "Save layered materials as shared assets (.tglayer)")); return false; }
    // SaveProject と同じく、裸のファイル名でも相対パスが作れるよう絶対化する。
    std::error_code absoluteError;
    const fs::path absolutePath = fs::absolute(path, absoluteError);
    const fs::path& savePath = absoluteError ? path : absolutePath;
    const fs::path baseDir = savePath.parent_path();

    // 単体ファイルでは、テクスチャをこのファイルからの相対パスで参照する。
    const TextureWriter writeTexture = [&textures, &baseDir](compositor::TextureId id) {
        const compositor::LibraryTexture* entry = textures.Find(id);
        if (entry == nullptr) {
            return json();
        }
        return json(RelativePathString(entry->path, baseDir));
    };

    json document = WriteMaterialBody(asset, writeTexture, [&](const fs::path& target) { return json(RelativePathString(target, baseDir)); });
    document["format"] = kMaterialFormat;
    document["version"] = kMaterialFormatVersion;
    document["app"] = TG_APP_VERSION;

    if (!WriteJsonFile(savePath, document)) {
        return false;
    }
    TG_LOG_INFO(ui::Tr("マテリアルを書き出しました: %s", "Exported the material: %s"), ToUtf8Portable(savePath).c_str());
    return true;
}

compositor::MaterialAssetId LoadMaterial(const std::filesystem::path& path, rhi::Device& device,
                                         rhi::PipelineCache& pipelineCache,
                                         compositor::TextureLibrary& textures,
                                         compositor::MaterialLibrary& materials) {
    json document;
    if (!ReadJsonFile(path, kMaterialFormat, kMaterialFormatVersion, document)) {
        return compositor::kNoMaterialAsset;
    }

    const fs::path baseDir = path.parent_path();
    // 参照している画像はその場で読み込む。すでに同じ画像があれば読み直さない。
    const TextureReader readTexture = [&](const json& node) {
        if (!node.is_string()) {
            return compositor::kNoTexture;
        }
        const fs::path texturePath = ResolvePath(node.get<std::string>(), baseDir);
        if (texturePath.empty()) {
            return compositor::kNoTexture;
        }
        const compositor::TextureId id = textures.Load(device, pipelineCache, texturePath);
        if (id == compositor::kNoTexture) {
            // プロジェクトと同じく、見つからない画像はリンク切れとして残す。
            TG_LOG_WARN(ui::Tr("テクスチャが見つかりません（リンク切れ）: %s", "Texture not found (broken link): %s"),
                        ToUtf8Portable(texturePath).c_str());
            return textures.AddMissing(texturePath, std::string());
        }
        return id;
    };

    const compositor::MaterialAssetId id = materials.Add(ui::Tr("マテリアル", "Material"));
    compositor::MaterialAsset* asset = materials.FindMutable(id);
    if (asset == nullptr) {
        return compositor::kNoMaterialAsset;
    }
    ReadMaterialBody(document, *asset, readTexture, baseDir);
    asset->thumbnailDirty = true;

    TG_LOG_INFO(ui::Tr("マテリアルを読み込みました: %s", "Loaded the material: %s"), ToUtf8Portable(path).c_str());
    return id;
}

// --- 未保存の判定 -----------------------------------------------------------
//
// 保存するときと同じ書き出し関数を通し、部品ごとに分けてからハッシュを取る。
// 参照は通し番号へ置き換えずに実行中の ID のまま書く（ファイルに書くわけではなく、
// 同じ状態から同じ値が出れば足りる）。ファイルに書く順序や番号とは一致しない。
std::map<fs::path, size_t> FingerprintAssets(const ProjectRefs& refs) {
    std::map<fs::path, size_t> result;
    const GraphWriter graphPath = [](const fs::path& path) { return json(ToUtf8Portable(path)); };
    const auto add = [&](const fs::path& path, const json& body) {
        if (!path.empty()) result[path] = std::hash<std::string>{}(body.dump());
    };
    for (const auto& asset : refs.materials.Entries())
        add(asset.assetPath, WriteMaterialBody(asset, [](compositor::TextureId id) { return json(id); }, graphPath));
    if (refs.models) for (const auto& asset : *refs.models) {
        // LOD の画面サイズとインポスターも保存する中身なので含める（焼いただけで未保存にならなかった）。
        json body = {{"source", ToUtf8Portable(asset.path)}, {"materials", asset.materials}, {"name", asset.name}};
        WriteModelVariant(asset, body);
        WriteModelSlots(asset, body);
        WriteModelLodScreenSizes(asset, body);
        WriteModelImpostor(asset, body, [](const fs::path& path) { return json(ToUtf8Portable(path)); });
        add(asset.assetPath, body);
    }
    for (const auto& asset : refs.skies.Entries()) add(asset.assetPath, WriteSky(asset, {}));
    return result;
}

SceneFingerprint FingerprintScene(const ProjectRefs& refs) {
    const auto hash = [](const json& value) { return std::hash<std::string>{}(value.dump()); };
    const TextureWriter texture = [](compositor::TextureId id) { return json(id); };
    json graph = WriteGraph(refs.graph, texture,
                            [](compositor::MaterialAssetId id) { return json(id); },
                            [](compositor::PaintMaskId id) { return json(id); });

    // 地形と雲は SaveSceneComponents と同じ規則で振り分ける。
    // 分けられないグラフ（旧形式）は丸ごと地形側に入れる。
    json parts[2];
    for (json& part : parts) part = {{"nodes", json::array()}, {"links", json::array()}};
    if (AssignGraphComponents(graph)) {
        std::set<int> pins[2];
        // graph はここで使い切るので、ノードやリンクは複製せずに移す（編集のたびに呼ばれる）。
        for (auto& node : graph["nodes"]) {
            const int component = node.value("component", 0) == 1 ? 1 : 0;
            for (const auto* key : {"inputs", "outputs"})
                for (const auto& pin : node[key]) pins[component].insert(pin.get<int>());
            parts[component]["nodes"].push_back(std::move(node));
        }
        for (auto& link : graph["links"])
            parts[pins[1].contains(link["start"].get<int>()) ? 1 : 0]["links"].push_back(std::move(link));
        // グループは自分の component で分ける（枠を動かしただけでも、その部品が未保存になる）。
        if (graph.contains("groups"))
            for (const auto& group : graph["groups"])
                parts[group.value("component", 0) == 1 ? 1 : 0]["groups"].push_back(group);
    } else {
        parts[0] = std::move(graph);
    }

    json preview = WritePreview(refs.renderer);
    const int paintResolution = refs.paintMasks.Resolution();
    // 太陽と大気はスカイのアセットへ行く。その残りがシーン本体。
    json atmosphere = AtmosphereAssetBody(preview, "")["settings"];
    if (preview.contains("atmosphere") && preview["atmosphere"].is_object())
        for (const auto& item : atmosphere.items()) preview["atmosphere"].erase(item.key());
    // 作業用の照明はプロジェクト側に自動で保存される。地形の形状はグラフの側へ行く。
    preview.erase("lightingMode"); preview.erase("light");
    json geometry = json::object();
    for (const auto* key : {"mesh", "planeSize", "displacementScale", "tessellation", "tessellationFactor",
                            "materialResolution", "meshSubdivisions"}) {
        if (preview.contains(key)) { geometry[key] = preview[key]; preview.erase(key); }
    }

    SceneFingerprint result;
    result.terrain = hash({{"graph", std::move(parts[0])}, {"geometry", geometry}, {"paintResolution", paintResolution}});
    result.cloud = hash({{"graph", std::move(parts[1])}, {"paintResolution", paintResolution}});
    result.atmosphere = hash(atmosphere);
    result.scene = hash({{"preview", preview},
                         {"components", refs.components ? *refs.components : json()},
                         {"atmosphere", refs.atmosphereAsset ? *refs.atmosphereAsset : json()}});

    json shared = json::array();
    for (const auto& asset : refs.materials.Entries()) {
        json body = WriteMaterialBody(asset, texture, [](const fs::path& path) { return json(ToUtf8Portable(path)); });
        body["uid"] = asset.assetUid;
        shared.push_back(std::move(body));
    }
    if (refs.models) for (const auto& asset : *refs.models) {
        shared.push_back({{"name", asset.name}, {"uid", asset.assetUid},
                          {"source", ToUtf8Portable(asset.path)}, {"materials", asset.materials}});
    }
    result.shared = hash(shared);
    return result;
}

}  // namespace tg::io
