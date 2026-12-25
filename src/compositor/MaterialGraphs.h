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

    // 編集中のグラフ。ファイルではなくこの中身を焼き、全ノードの結果を残す（ノードのサムネイルに使う）。
    // revision は中身を変えるたびに変える。settled が偽（ドラッグの途中）の間は、テクスチャの中身だけを
    // 差し替え、Sync の「見た目が変わった」は落ち着いてから返す（地形を毎フレーム評価し直さないため）。
    // graph は Sync の間だけ参照する。編集を終えたら空のパスを渡す（次の Sync でファイルの中身に戻る）。
    void SetEditing(const std::filesystem::path& path, const material::Graph* graph, uint64_t revision, bool settled);
    // 編集中のグラフのノードの結果。無ければ null。
    const material::NodeResult* EditingResult(uint64_t node) const { return m_editEvaluator.Result(node); }
    // 焼いたマップを asset へ割り当てる（プレビュー用）。まだ焼いていなければ false。
    bool AssignMaps(const std::filesystem::path& graphPath, MaterialAsset& asset) const;

    // 焼いた不透明度が 0.5 以上の画素の割合（0〜1）。不透明度を繋いでいなければ負。
    float OpacityCoverage(const std::filesystem::path& graphPath) const;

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
        float coverage = -1.0f;  // 不透明度が 0.5 以上の画素の割合。繋いでいなければ負
        bool hasAo = false, hasRoughness = false, hasMetallic = false;
    };

    void Poll(const std::filesystem::path& path, Entry& entry);
    void ReadEditing(Entry& entry);
    // editing なら全ノードを評価し、結果を残す。
    void Bake(rhi::Device& device, rhi::PipelineCache& pipelineCache, TextureLibrary& textures,
              const std::filesystem::path& path, Entry& entry, bool editing);
    void Retire(TextureId& id);
    static bool Assign(const Entry& entry, MaterialAsset& asset);

    std::map<std::filesystem::path, Entry> m_entries;
    material::Evaluator m_evaluator;
    bool m_created = false;
    // 編集中のグラフ専用。変わったノードと下流だけを評価し直すため、結果を持ち続ける。
    material::Evaluator m_editEvaluator;
    bool m_editCreated = false;
    std::filesystem::path m_editing;
    const material::Graph* m_editGraph = nullptr;
    uint64_t m_editRevision = 0;
    uint64_t m_editBakedRevision = 0;
    bool m_editRead = false;      // m_editBakedRevision を読み込んだか
    bool m_editSettled = true;
    bool m_editUnreported = false;  // 焼いたが、まだ「変わった」と返していない
    // 外したテクスチャ。評価済みの地形の近景マテリアルは SRV の番号を持ち続けるので、
    // 作り直しが済むまでしばらく残してから解放する。
    std::vector<std::pair<TextureId, uint32_t>> m_retired;
    std::chrono::steady_clock::time_point m_nextPoll{};
};

}  // namespace tg::compositor
