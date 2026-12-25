#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <utility>

namespace tg {

// アセットのグラフエディタ（マテリアルグラフ、植生グラフ）のアンドゥの履歴。シーンの履歴（UndoHistory）とは分ける。
// グラフをまるごと積む。editId の意味は UndoHistory と同じ（同じ部品を掴んでいる間は 1 段）。
template <class Graph>
class GraphHistory {
public:
    static constexpr size_t kMaxDepth = 100;

    // 変更を確定する直前に、変更前のグラフを渡して呼ぶ。
    void Push(const Graph& before, uint32_t editId) {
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
    bool Undo(Graph& graph) { return Step(graph, m_undo, m_redo); }
    bool Redo(Graph& graph) { return Step(graph, m_redo, m_undo); }
    void Clear() { *this = {}; }

private:
    bool Step(Graph& graph, std::deque<Graph>& from, std::deque<Graph>& to) {
        if (from.empty()) return false;
        m_lastEditId = 0;
        to.push_back(std::exchange(graph, std::move(from.back())));
        from.pop_back();
        // 3D ビューの形は、アンドゥの対象にしない（material::Graph::previewShape）。
        if constexpr (requires { graph.previewShape; }) graph.previewShape = to.back().previewShape;
        return true;
    }

    std::deque<Graph> m_undo;
    std::deque<Graph> m_redo;
    uint32_t m_lastEditId = 0;
};

}  // namespace tg
