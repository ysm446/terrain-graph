#pragma once

#include "material/Graph.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>

namespace tg {

// マテリアルグラフエディタのアンドゥの履歴。シーンの履歴（UndoHistory）とは分ける。
// グラフをまるごと積む。editId の意味は UndoHistory と同じ（同じ部品を掴んでいる間は 1 段）。
class MaterialGraphHistory {
public:
    static constexpr size_t kMaxDepth = 100;

    // 変更を確定する直前に、変更前のグラフを渡して呼ぶ。
    void Push(const material::Graph& before, uint32_t editId) {
        m_redo.clear();
        if (editId != 0 && editId == m_lastEditId) return;
        m_lastEditId = editId;
        m_undo.push_back(before);
        if (m_undo.size() > kMaxDepth) m_undo.pop_front();
    }
    void EndEdit() { m_lastEditId = 0; }
    bool CanUndo() const { return !m_undo.empty(); }
    bool CanRedo() const { return !m_redo.empty(); }
    size_t UndoCount() const { return m_undo.size(); }
    // graph を 1 段戻す / 進める。段が無ければ false。
    bool Undo(material::Graph& graph) { return Step(graph, m_undo, m_redo); }
    bool Redo(material::Graph& graph) { return Step(graph, m_redo, m_undo); }
    void Clear() { *this = {}; }

private:
    bool Step(material::Graph& graph, std::deque<material::Graph>& from, std::deque<material::Graph>& to) {
        if (from.empty()) return false;
        m_lastEditId = 0;
        // 3D ビューの形は、アンドゥの対象にしない（material::Graph::previewShape）。
        const int shape = graph.previewShape;
        to.push_back(std::exchange(graph, std::move(from.back())));
        from.pop_back();
        graph.previewShape = shape;
        return true;
    }

    std::deque<material::Graph> m_undo;
    std::deque<material::Graph> m_redo;
    uint32_t m_lastEditId = 0;
};

}  // namespace tg
