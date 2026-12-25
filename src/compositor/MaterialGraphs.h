#pragma once

#include "compositor/MaterialLibrary.h"
#include "compositor/TextureLibrary.h"
#include "material/Evaluator.h"

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace tg::compositor {

// マテリアルグラフ（.sgraph）を評価して焼き、使っているマテリアルのマップへ割り当てる。
//
// 焼いた結果は TextureLibrary の生成テクスチャになるので、描画・合成・サムネイルは
// 画像から作った素材と同じ経路で読む。仕様は docs/design/material-graph.md。
class MaterialGraphs {
public:
    void Destroy(rhi::Device& device, TextureLibrary& textures);

    // 使われているグラフのうち、まだ焼いていないものとファイルが変わったものを焼き、マップを割り当てる。
    // どれかのマテリアルの見た目が変わったら true（合成の作り直しは呼び出し側）。
    // 焼くときは GPU 待機を伴うので、**フレームの外で毎フレーム呼ぶ**。
    bool Sync(rhi::Device& device, rhi::PipelineCache& pipelineCache, MaterialLibrary& materials,
              TextureLibrary& textures);

    // シェーダを読み直したときに呼ぶ。次の Sync ですべて焼き直す。
    void Invalidate();

    // グラフを読めない・評価できない理由。問題が無いか、まだ焼いていなければ空。
    std::string Error(const std::filesystem::path& graphPath) const;

private:
    struct Entry {
        material::Graph graph;
        std::filesystem::file_time_type writeTime{};
        bool loaded = false;
        bool needsBake = false;
        std::string error;      // 読み込みのエラー
        std::string bakeError;  // 評価のエラー
        TextureId baseColor = kNoTexture;
        TextureId normal = kNoTexture;
        TextureId orm = kNoTexture;
        TextureId height = kNoTexture;
        // ORM のうち、グラフに繋いであるもの。繋いでいなければマテリアルの値を使う。
        bool hasAo = false, hasRoughness = false, hasMetallic = false;
    };

    void Poll(const std::filesystem::path& path, Entry& entry);
    void Bake(rhi::Device& device, rhi::PipelineCache& pipelineCache, TextureLibrary& textures,
              const std::filesystem::path& path, Entry& entry);
    void Retire(TextureId& id);
    static bool Assign(const Entry& entry, MaterialAsset& asset);

    std::map<std::filesystem::path, Entry> m_entries;
    material::Evaluator m_evaluator;
    bool m_created = false;
    // 外したテクスチャ。評価済みの地形の近景マテリアルは SRV の番号を持ち続けるので、
    // 作り直しが済むまでしばらく残してから解放する。
    std::vector<std::pair<TextureId, uint32_t>> m_retired;
    std::chrono::steady_clock::time_point m_nextPoll{};
};

}  // namespace tg::compositor
