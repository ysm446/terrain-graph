#include "building/GraphLayout.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace tg::building {
namespace {

constexpr float kColumnGap = 80.0f;       // 列の間（リンクが通る所）
constexpr float kRowGap = 28.0f;          // 同じ列のノードの間
constexpr float kGroupColumnGap = 120.0f;  // 枠を箱として並べるときの間
constexpr float kGroupRowGap = 72.0f;  // 引いて見たときに重ねる名前のぶん広い
constexpr float kPullGap = 24.0f;         // 畳んで詰めるときに、ほかのものとの間に残す隙間
constexpr int kSweeps = 16;

LayoutSize SizeOf(const LayoutSizes& sizes, uint64_t id) {
    const auto found = sizes.find(id);
    return found != sizes.end() ? found->second : LayoutSize{220.0f, 110.0f};
}

// 目標の位置 desired（並び順は変えない）に近く、重ならない位置を求める。
// 詰まった所はひとかたまりにして、その平均の位置へ置く（ずれの 2 乗和が最小になる）。
std::vector<float> PlaceColumn(const std::vector<float>& desired, const std::vector<float>& heights, float gap) {
    struct Block {
        float sum = 0.0f;  // 先頭の位置に直した目標の合計
        int count = 0;
        float Mean() const { return sum / static_cast<float>(count); }
    };
    std::vector<float> offsets(desired.size(), 0.0f);
    for (size_t i = 1; i < desired.size(); ++i) offsets[i] = offsets[i - 1] + heights[i - 1] + gap;
    std::vector<Block> blocks;
    for (size_t i = 0; i < desired.size(); ++i) {
        blocks.push_back(Block{desired[i] - offsets[i], 1});
        while (blocks.size() > 1 && blocks[blocks.size() - 2].Mean() > blocks.back().Mean()) {
            blocks[blocks.size() - 2].sum += blocks.back().sum;
            blocks[blocks.size() - 2].count += blocks.back().count;
            blocks.pop_back();
        }
    }
    std::vector<float> result;
    for (const Block& block : blocks) {
        for (int k = 0; k < block.count; ++k) result.push_back(block.Mean() + offsets[result.size()]);
    }
    return result;
}

using Edges = std::vector<std::pair<int, int>>;

// 箱を、接続の向きに左から右の列へ並べる。戻り値は左上の位置（最小が 0）。
std::vector<LayoutBox> LayoutBoxes(const std::vector<LayoutSize>& sizes, const Edges& edges, float columnGap, float rowGap) {
    const int count = static_cast<int>(sizes.size());
    std::vector<std::vector<int>> next(sizes.size()), previous(sizes.size());
    for (const auto& [from, to] : edges) next[static_cast<size_t>(from)].push_back(to);

    // 深さ優先で辿り、輪を作る接続（枠どうしでは起きる）を外しながら、下流から先に並んだ順を作る。
    std::vector<int> state(sizes.size(), 0);  // 0: まだ / 1: 辿っている途中 / 2: 済み
    std::vector<int> finished;
    for (int root = 0; root < count; ++root) {
        if (state[static_cast<size_t>(root)] != 0) continue;
        std::vector<std::pair<int, size_t>> stack{{root, 0}};
        state[static_cast<size_t>(root)] = 1;
        while (!stack.empty()) {
            const int node = stack.back().first;
            auto& targets = next[static_cast<size_t>(node)];
            if (stack.back().second >= targets.size()) {
                state[static_cast<size_t>(node)] = 2;
                finished.push_back(node);
                stack.pop_back();
                continue;
            }
            const int target = targets[stack.back().second];
            if (state[static_cast<size_t>(target)] == 1) {
                targets.erase(targets.begin() + static_cast<std::ptrdiff_t>(stack.back().second));
                continue;
            }
            ++stack.back().second;
            if (state[static_cast<size_t>(target)] == 0) {
                state[static_cast<size_t>(target)] = 1;
                stack.push_back({target, 0});
            }
        }
    }
    for (int i = 0; i < count; ++i) {
        for (const int target : next[static_cast<size_t>(i)]) previous[static_cast<size_t>(target)].push_back(i);
    }

    // 列は、上流からの一番長い道のり。入力の無いものは、使う側のすぐ左へ寄せる。
    std::vector<int> column(sizes.size(), 0);
    for (auto it = finished.rbegin(); it != finished.rend(); ++it) {
        for (const int target : next[static_cast<size_t>(*it)]) {
            column[static_cast<size_t>(target)] = std::max(column[static_cast<size_t>(target)], column[static_cast<size_t>(*it)] + 1);
        }
    }
    for (int i = 0; i < count; ++i) {
        const auto& targets = next[static_cast<size_t>(i)];
        if (!previous[static_cast<size_t>(i)].empty() || targets.empty()) continue;
        int nearest = std::numeric_limits<int>::max();
        for (const int target : targets) nearest = std::min(nearest, column[static_cast<size_t>(target)]);
        column[static_cast<size_t>(i)] = nearest - 1;
    }

    const int columnCount = count == 0 ? 0 : *std::max_element(column.begin(), column.end()) + 1;
    std::vector<std::vector<int>> columns(static_cast<size_t>(columnCount));
    for (int i = 0; i < count; ++i) columns[static_cast<size_t>(column[static_cast<size_t>(i)])].push_back(i);

    std::vector<LayoutBox> boxes(sizes.size());
    float x = 0.0f;
    for (const auto& members : columns) {
        float width = 0.0f, y = 0.0f;
        for (const int i : members) {
            const LayoutSize& size = sizes[static_cast<size_t>(i)];
            boxes[static_cast<size_t>(i)] = LayoutBox{x, y, size.w, size.h};
            y += size.h + rowGap;
            width = std::max(width, size.w);
        }
        x += width + columnGap;
    }

    // 繋がった相手の高さの平均へ寄せる。上流側と下流側を交互に見て、並び順も合わせて決める。
    for (int sweep = 0; sweep < kSweeps; ++sweep) {
        const bool forward = sweep % 2 == 1;  // 最後は上流に合わせる
        for (int step = 0; step < columnCount; ++step) {
            auto& members = columns[static_cast<size_t>(forward ? step : columnCount - 1 - step)];
            std::vector<std::pair<float, int>> wanted;  // 中心の目標
            for (const int i : members) {
                const auto& around = forward ? previous[static_cast<size_t>(i)] : next[static_cast<size_t>(i)];
                const LayoutBox& box = boxes[static_cast<size_t>(i)];
                float center = box.y + box.h * 0.5f;
                if (!around.empty()) {
                    center = 0.0f;
                    for (const int other : around) center += boxes[static_cast<size_t>(other)].y + boxes[static_cast<size_t>(other)].h * 0.5f;
                    center /= static_cast<float>(around.size());
                }
                wanted.push_back({center, i});
            }
            std::stable_sort(wanted.begin(), wanted.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            std::vector<float> desired, heights;
            for (size_t k = 0; k < wanted.size(); ++k) {
                members[k] = wanted[k].second;
                const float height = boxes[static_cast<size_t>(members[k])].h;
                desired.push_back(wanted[k].first - height * 0.5f);
                heights.push_back(height);
            }
            const std::vector<float> placed = PlaceColumn(desired, heights, rowGap);
            for (size_t k = 0; k < members.size(); ++k) boxes[static_cast<size_t>(members[k])].y = placed[k];
        }
    }

    float top = std::numeric_limits<float>::max();
    for (const LayoutBox& box : boxes) top = std::min(top, box.y);
    for (LayoutBox& box : boxes) {
        box.x = std::round(box.x);
        box.y = std::round(box.y - top);
    }
    return boxes;
}

// 枠か、枠の外のノード。
struct Item {
    uint64_t id = 0;
    bool isGroup = false;
    LayoutBox box;
};

std::vector<Item> TopLevelItems(const Graph& graph, const LayoutSizes& sizes) {
    std::vector<Item> items;
    for (const NodeGroup& group : graph.groups) items.push_back(Item{group.id, true, GroupBox(graph, group.id, sizes)});
    for (const Node& node : graph.nodes) {
        if (node.group != 0) continue;
        const LayoutSize size = SizeOf(sizes, node.id);
        items.push_back(Item{node.id, false, LayoutBox{node.pos[0], node.pos[1], size.w, size.h}});
    }
    return items;
}

void MoveItem(Graph& graph, const Item& item, float dx, float dy) {
    if (dx == 0.0f && dy == 0.0f) return;
    if (item.isGroup) {
        MoveGroup(graph, item.id, dx, dy);
    } else if (Node* node = graph.FindNode(item.id)) {
        node->pos[0] += dx;
        node->pos[1] += dy;
    }
}

// 1 つの枠の中（group が 0 なら、使わない）のノードを並べる。左上の位置は保つ。
void LayoutGroupMembers(Graph& graph, const LayoutSizes& sizes, uint64_t group) {
    std::vector<Node*> members;
    std::unordered_map<uint64_t, int> indices;
    std::vector<LayoutSize> memberSizes;
    float left = std::numeric_limits<float>::max(), top = left;
    for (Node& node : graph.nodes) {
        if (node.group != group) continue;
        indices[node.id] = static_cast<int>(members.size());
        members.push_back(&node);
        memberSizes.push_back(SizeOf(sizes, node.id));
        left = std::min(left, node.pos[0]);
        top = std::min(top, node.pos[1]);
    }
    if (members.empty()) return;
    Edges edges;
    for (const Link& link : graph.links) {
        const auto from = indices.find(link.fromNode), to = indices.find(link.toNode);
        if (from != indices.end() && to != indices.end()) edges.push_back({from->second, to->second});
    }
    const std::vector<LayoutBox> boxes = LayoutBoxes(memberSizes, edges, kColumnGap, kRowGap);
    for (size_t i = 0; i < members.size(); ++i) {
        members[i]->pos[0] = left + boxes[i].x;
        members[i]->pos[1] = top + boxes[i].y;
    }
}

}  // namespace

LayoutBox GroupBox(const Graph& graph, uint64_t group, const LayoutSizes& sizes) {
    float left = std::numeric_limits<float>::max(), top = left;
    float right = -left, bottom = -left;
    for (const Node& node : graph.nodes) {
        if (node.group != group) continue;
        const LayoutSize size = SizeOf(sizes, node.id);
        left = std::min(left, node.pos[0]);
        top = std::min(top, node.pos[1]);
        right = std::max(right, node.pos[0] + size.w);
        bottom = std::max(bottom, node.pos[1] + size.h);
    }
    const NodeGroup* found = graph.FindGroup(group);
    if (found == nullptr || left > right) return {};
    LayoutBox box{left - kGroupMargin, top - kGroupMarginTop, right - left + kGroupMargin * 2.0f,
                  bottom - top + kGroupMarginTop + kGroupMargin};
    if (found->collapsed) {
        const LayoutSize size = SizeOf(sizes, group);
        box.w = size.w;
        box.h = size.h;
    }
    return box;
}

void MoveGroup(Graph& graph, uint64_t group, float dx, float dy) {
    for (Node& node : graph.nodes) {
        if (node.group != group || group == 0) continue;
        node.pos[0] += dx;
        node.pos[1] += dy;
    }
}

size_t LayoutGraph(Graph& graph, const LayoutSizes& sizes, uint64_t group) {
    std::vector<std::pair<float, float>> before;
    for (const Node& node : graph.nodes) before.push_back({node.pos[0], node.pos[1]});

    if (group != 0) {
        LayoutGroupMembers(graph, sizes, group);
    } else {
        for (const NodeGroup& each : graph.groups) LayoutGroupMembers(graph, sizes, each.id);

        const std::vector<Item> items = TopLevelItems(graph, sizes);
        std::unordered_map<uint64_t, int> indices;
        std::vector<LayoutSize> itemSizes;
        float left = std::numeric_limits<float>::max(), top = left;
        for (const Item& item : items) {
            indices[item.id] = static_cast<int>(itemSizes.size());
            itemSizes.push_back(LayoutSize{item.box.w, item.box.h});
            left = std::min(left, item.box.x);
            top = std::min(top, item.box.y);
        }
        const auto itemOf = [&](uint64_t id) {
            const Node* node = graph.FindNode(id);
            if (node == nullptr) return -1;
            return indices.at(node->group != 0 ? node->group : node->id);
        };
        Edges edges;
        for (const Link& link : graph.links) {
            const std::pair<int, int> edge{itemOf(link.fromNode), itemOf(link.toNode)};
            if (edge.first < 0 || edge.second < 0 || edge.first == edge.second) continue;
            if (std::find(edges.begin(), edges.end(), edge) == edges.end()) edges.push_back(edge);
        }
        const bool grouped = !graph.groups.empty();
        const std::vector<LayoutBox> boxes = LayoutBoxes(itemSizes, edges, grouped ? kGroupColumnGap : kColumnGap,
                                                         grouped ? kGroupRowGap : kRowGap);
        for (size_t i = 0; i < items.size(); ++i) {
            MoveItem(graph, items[i], left + boxes[i].x - items[i].box.x, top + boxes[i].y - items[i].box.y);
        }
    }

    size_t moved = 0;
    for (size_t i = 0; i < graph.nodes.size(); ++i) {
        if (before[i].first != graph.nodes[i].pos[0] || before[i].second != graph.nodes[i].pos[1]) ++moved;
    }
    return moved;
}

bool IsUnplaced(const Graph& graph) {
    if (graph.nodes.size() < 2) return false;
    return std::all_of(graph.nodes.begin(), graph.nodes.end(), [&](const Node& node) {
        return node.pos[0] == graph.nodes[0].pos[0] && node.pos[1] == graph.nodes[0].pos[1];
    });
}

void SetGroupCollapsed(Graph& graph, uint64_t group, bool collapsed, const LayoutSizes& sizes) {
    NodeGroup* target = graph.FindGroup(group);
    if (target == nullptr || target->collapsed == collapsed) return;
    const LayoutBox before = GroupBox(graph, group, sizes);
    target->collapsed = collapsed;
    const LayoutBox after = GroupBox(graph, group, sizes);
    float dx = std::round(after.w - before.w), dy = std::round(after.h - before.h);

    // 右の縁より右にあるものは横へ、下の縁より下にあるものは縦へ、まとめてずらす。
    std::vector<Item> right, below, fixed;
    for (const Item& item : TopLevelItems(graph, sizes)) {
        if (item.id == group) continue;
        if (item.box.x >= before.x + before.w) right.push_back(item);
        else if (item.box.y >= before.y + before.h) below.push_back(item);
        else fixed.push_back(item);
    }
    fixed.push_back(Item{group, true, after});

    // 詰めるときは、動かないものに当たる手前で止める。
    if (dx < 0.0f) {
        for (const Item& item : right) {
            const auto limit = [&](const Item& other) {
                if (other.box.y < item.box.y + item.box.h && item.box.y < other.box.y + other.box.h) {
                    dx = std::max(dx, std::min(0.0f, other.box.x + other.box.w + kPullGap - item.box.x));
                }
            };
            for (const Item& other : fixed) limit(other);
            for (const Item& other : below) limit(other);
        }
    }
    for (Item& item : right) item.box.x += dx;
    if (dy < 0.0f) {
        for (const Item& item : below) {
            const auto limit = [&](const Item& other) {
                if (other.box.y < item.box.y && other.box.x < item.box.x + item.box.w && item.box.x < other.box.x + other.box.w) {
                    dy = std::max(dy, std::min(0.0f, other.box.y + other.box.h + kPullGap - item.box.y));
                }
            };
            for (const Item& other : fixed) limit(other);
            for (const Item& other : right) limit(other);
        }
    }
    for (const Item& item : right) MoveItem(graph, item, dx, 0.0f);
    for (const Item& item : below) MoveItem(graph, item, 0.0f, dy);
}

}  // namespace tg::building
