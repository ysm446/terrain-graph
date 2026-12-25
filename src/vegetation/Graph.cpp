#include "vegetation/Graph.h"

#include <algorithm>

namespace tg::vegetation {

int ParamCount(ParamType type) {
    switch (type) {
        case ParamType::Range:
        case ParamType::IntRange: return 2;
        case ParamType::LodFloat:
        case ParamType::LodInt: return kMaxLods;
        default: return 1;
    }
}

int NodeDef::FindParam(std::string_view name) const {
    for (size_t i = 0; i < params.size(); ++i)
        if (name == params[i].name) return static_cast<int>(i);
    return -1;
}

ui::LocalizedText CategoryLabel(NodeCategory category) {
    switch (category) {
        case NodeCategory::Stem: return {"幹と枝", "Trunk and Branches"};
        case NodeCategory::Leaf: return {"葉", "Leaves"};
        case NodeCategory::Mesh: return {"メッシュ", "Mesh"};
        default: return {"出力", "Output"};
    }
}

const std::vector<NodeDef>& AllNodeDefs() {
    using enum ParamType;
    using enum NodeCategory;
    // 樹冠の下と上で値が変わるものは、下（または付け根）の値と、上（または先）の値・倍率に分けて持つ。
    static const std::vector<NodeDef> defs = {
        {"stem.trunk", Stem, {"幹", "Trunk"},
         {"根元から伸びる軸。本数を増やすと株立ちになる。軸だけなので、見える形にするには筒を繋ぐ",
          "Axis growing from the ground. Raise the count for a multi-stemmed plant. It is only an axis; connect a Tube to give it a surface"},
         {}, {{"Out", PinType::Stems}},
         {{"height", {"高さ (m)", "Height (m)"}, Range, {16.0f, 24.0f}, 0.05f, 60.0f, {"株ごとに、この間から決まる", "Picked from this range for each plant"}},
          {"radius", {"太さ", "Thickness"}, Range, {0.012f, 0.014f}, 0.0005f, 0.1f, {"根元の半径。高さに対する割合", "Radius at the ground, as a share of the height"}},
          {"taper", {"先細り", "Taper"}, Float, {0.95f}, 0.0f, 1.0f, {"1 で先の太さが 0 に近づく", "At 1 the thickness approaches 0 at the tip"}},
          {"radiusMin", {"先の半径 (m)", "Tip Radius (m)"}, Float, {0.01f}, 0.0005f, 0.5f},
          {"lean", {"傾き (°)", "Lean (°)"}, Range, {0.0f, 2.0f}, 0.0f, 80.0f},
          {"droop", {"しなり (°)", "Droop (°)"}, Range, {0.0f, 0.0f}, 0.0f, 150.0f, {"付け根から先までに傾きが増える角度。90 を超えると先が垂れる", "How much further it leans from base to tip. Past 90 the tip hangs down"}},
          {"wander", {"うねり", "Wander"}, Float, {0.03f}, 0.0f, 4.0f, {"伸びる途中で向きが変わる強さ", "How much the direction drifts along the way"}},
          {"step", {"節の間隔 (m)", "Segment Length (m)"}, Float, {0.3f}, 0.02f, 5.0f, {"短いほど滑らかで、三角形が増える", "Shorter is smoother and uses more triangles"}},
          {"sink", {"埋める深さ (m)", "Sink (m)"}, Float, {0.1f}, 0.0f, 2.0f, {"斜面で根元が浮かないように、地面の下から始める", "Starts below the ground so the base does not float on slopes"}},
          {"baseLean", {"根元の傾き (°)", "Base Lean (°)"}, Range, {0.0f, 0.0f}, 0.0f, 90.0f,
           {"根元での、真上からの角度。上の「傾き」より大きくすると、雪で寝たあと立ち上がった幹になる。「傾き」以下では使わない",
            "Angle from vertical at the ground. Larger than Lean gives a trunk bent by snow that rises again. Ignored when not above Lean"}, {"根曲がり", "Bent Base"}},
          {"baseBend", {"立ち上がる位置", "Rise Until"}, Range, {0.2f, 0.35f}, 0.01f, 1.0f, {"立ち上がり終わる所。長さに対する割合", "Where the trunk finishes rising, as a share of the length"}},
          {"stems", {"本数", "Count"}, IntRange, {1.0f, 1.0f}, 1.0f, 128.0f, {}, {"株立ち", "Multiple Stems"}},
          {"spread", {"広がり (m)", "Spread (m)"}, Float, {0.25f}, 0.0f, 5.0f, {"根元の散らばる範囲。本数が 2 本以上のときに使う", "How far the bases scatter. Used with two or more stems"}},
          {"stemFan", {"周りへの開き", "Fan Out"}, Float, {0.0f}, 0.0f, 1.0f, {"0 で全部の幹が同じ側へ、1 で株の周りへ均等に開く", "At 0 all stems lean the same way; at 1 they spread evenly around the plant"}},
          {"stemYaw", {"向きのばらつき (°)", "Direction Jitter (°)"}, Float, {180.0f}, 0.0f, 180.0f, {"幹ごとの、傾く向きの乱れ。「周りへの開き」で決めた向きに足す", "Random turn of each stem, added to the direction set by Fan Out"}},
          {"stemScale", {"2 本目からの長さ", "Later Stems"}, Float, {0.88f}, 0.1f, 1.0f, {"1 本増えるごとに掛かる、長さと太さの倍率", "Length and thickness multiplier applied for each further stem"}}}},
        {"stem.patch", Stem, {"茂み", "Patch"},
         {"広がりの中に点を敷き詰め、ドーム形の面まで届く軸を 1 本ずつ立てる。葉を繋ぐと、上から地面の見えない茂みになる",
          "Fills an area with points and raises one axis from each to a domed surface. Connect leaves to get a patch that hides the ground from above"},
         {}, {{"Out", PinType::Stems}},
         {{"radius", {"半径 (m)", "Radius (m)"}, Range, {1.5f, 2.0f}, 0.05f, 20.0f, {"株ごとに、この間から決まる", "Picked from this range for each plant"}, {"広がり", "Area"}},
          {"lobes", {"輪郭の乱れ", "Outline Variation"}, Float, {0.13f}, 0.0f, 0.5f, {"0 で円。大きいほど、輪郭が出入りする", "0 is a circle. Larger makes the outline wavier"}},
          {"spacing", {"間隔 (m)", "Spacing (m)"}, Float, {0.13f}, 0.02f, 5.0f, {"隣の軸との間隔", "Distance between neighboring axes"}},
          {"jitter", {"位置のばらつき", "Position Jitter"}, Float, {0.35f}, 0.0f, 1.0f, {"間隔に対する割合", "Share of the spacing"}},
          {"height", {"高さ (m)", "Height (m)"}, Range, {0.5f, 0.8f}, 0.02f, 20.0f, {"真ん中の、軸の先の高さ。葉はここから上へ出る", "Height of the axis tips at the center. Leaves rise above it"}, {"面の形", "Surface"}},
          {"edge", {"縁の高さ", "Edge Height"}, Float, {0.1f}, 0.0f, 1.0f, {"真ん中の高さに対する割合", "Share of the center height"}},
          {"round", {"丸み", "Roundness"}, Float, {0.55f}, 0.05f, 4.0f, {"小さいほど、縁の近くまで平らになる", "Smaller stays flat until close to the edge"}},
          {"bumps", {"こぶ", "Bumps"}, Float, {0.3f}, 0.0f, 1.0f, {"面のうねり。高さに対する割合", "Undulation of the surface, as a share of the height"}},
          {"bumpSize", {"こぶの大きさ (m)", "Bump Size (m)"}, Float, {1.2f}, 0.1f, 20.0f},
          {"heightJitter", {"高さのばらつき", "Height Jitter"}, Float, {0.0f}, 0.0f, 1.0f, {"軸ごとの乱れ。高さに対する割合", "Random change for each axis, as a share of the height"}},
          {"length", {"軸の長さ (m)", "Axis Length (m)"}, Float, {0.12f}, 0.0f, 20.0f, {"面から下へ測る。0 で地面から伸ばす", "Measured down from the surface. 0 grows the axes from the ground"}, {"軸", "Axes"}},
          {"lean", {"傾き 真ん中 (°)", "Lean, Center (°)"}, Float, {11.0f}, 0.0f, 80.0f, {"外側への傾き", "Outward lean"}},
          {"leanEdge", {"傾き 縁 (°)", "Lean, Edge (°)"}, Float, {48.0f}, 0.0f, 80.0f, {"外側への傾き", "Outward lean"}},
          {"leanJitter", {"傾きのばらつき (°)", "Lean Jitter (°)"}, Float, {18.0f}, 0.0f, 60.0f, {"軸ごとに、好きな向きへこの角度まで傾ける", "Tilts each axis up to this angle in a random direction"}},
          {"droop", {"しなり (°)", "Droop (°)"}, Range, {0.0f, 0.0f}, 0.0f, 150.0f, {"軸ごとに、付け根から先までに傾きが増える角度", "How much further each axis leans from its base to its tip"}},
          {"step", {"節の間隔 (m)", "Segment Length (m)"}, Float, {0.2f}, 0.02f, 5.0f, {"短いほど滑らかで、三角形が増える", "Shorter is smoother and uses more triangles"}},
          {"thickness", {"太さ (m)", "Thickness (m)"}, Float, {0.004f}, 0.0005f, 0.5f, {"付け根の半径", "Radius at the base"}},
          {"taper", {"先細り", "Taper"}, Float, {0.5f}, 0.0f, 1.0f}}},
        {"stem.fork", Stem, {"分かれ", "Fork"},
         {"軸を途中で切り、その先を数本の軸に分ける。幹に繋ぐと、頂が分かれた木になる。続けて繋ぐと、さらに分かれる",
          "Cuts the axes partway and splits the rest into several. On a trunk it gives a tree with several tops. Chain them to split again"},
         {{"In", PinType::Stems}}, {{"Out", PinType::Stems}},
         {{"chance", {"分かれる割合", "Chance"}, Float, {1.0f}, 0.0f, 1.0f, {"残りの軸はそのまま通す", "The other axes pass through unchanged"}},
          {"at", {"分かれる位置", "Position"}, Range, {0.62f, 0.74f}, 0.05f, 0.95f, {"軸の長さに対する割合", "Share of the axis length"}},
          {"count", {"本数", "Count"}, IntRange, {2.0f, 3.0f}, 2.0f, 8.0f},
          {"length", {"長さ", "Length"}, Range, {0.95f, 1.2f}, 0.1f, 4.0f, {"切った残りの長さに対する割合", "Share of the length that was cut off"}, {"長さ", "Length"}},
          {"angle", {"開き (°)", "Spread (°)"}, Range, {18.0f, 32.0f}, 0.0f, 90.0f, {"分かれた所での、真上からの角度", "Angle from vertical at the split"}, {"向き", "Direction"}},
          {"rise", {"起き上がり", "Straighten"}, Float, {1.0f}, 0.0f, 1.0f, {"1 で、途中から真上へ伸びる。0 で開いたまま伸びる", "At 1 it turns straight up partway. At 0 it keeps the angle"}},
          {"wander", {"うねり", "Wander"}, Float, {0.08f}, 0.0f, 4.0f},
          {"step", {"節の間隔 (m)", "Segment Length (m)"}, Float, {0.2f}, 0.02f, 5.0f, {"短いほど滑らかで、三角形が増える", "Shorter is smoother and uses more triangles"}},
          {"radius", {"太さ", "Thickness"}, Range, {0.65f, 0.8f}, 0.05f, 1.0f, {"分かれた所の太さに対する割合", "Share of the thickness at the split"}, {"太さ", "Thickness"}},
          {"taper", {"先細り", "Taper"}, Float, {0.9f}, 0.0f, 1.0f},
          {"radiusMin", {"先の半径 (m)", "Tip Radius (m)"}, Float, {0.01f}, 0.0005f, 0.5f},
          {"branchScale", {"枝の長さ", "Branch Length"}, Float, {0.75f}, 0.05f, 2.0f, {"分かれた軸に付く枝の長さの倍率。樹冠を分け合うぶん短くする", "Length multiplier for branches on the split axes. Shorten them, since they share the crown"}, {"枝", "Branches"}}}},
        {"stem.branch", Stem, {"枝", "Branches"},
         {"入力の軸に沿って枝を出す。枝をもう一度枝に繋ぐと小枝になる", "Grows branches along the input axes. Connect branches to another Branches node to get twigs"},
         {{"In", PinType::Stems}}, {{"Out", PinType::Stems}},
         {{"arrangement", {"並び方", "Arrangement"}, Enum, {0.0f}, 0.0f, 2.0f,
           {"輪生: 段ごとに数本を一周に出す / 互生: 左右に 1 本ずつ出す / らせん: 1 本ずつ、向きを約 137° 回しながら出す",
            "Whorled: several around the stem at each level / Alternate: one at a time, left and right / Spiral: one at a time, turning about 137° each"},
           {"付く位置", "Placement"}, {"whorl", "alternate", "spiral"}, {{"輪生", "Whorled"}, {"互生", "Alternate"}, {"らせん", "Spiral"}}},
          {"count", {"1 段の本数", "Per Whorl"}, IntRange, {4.0f, 6.0f}, 1.0f, 32.0f, {"輪生のときだけ使う", "Used only when whorled"}},
          {"start", {"付き始め", "Start"}, Range, {0.08f, 0.18f}, 0.0f, 1.0f, {"親の長さに対する割合（0 が付け根、1 が先）", "Share of the parent's length (0 at its base, 1 at its tip)"}},
          {"end", {"付き終わり", "End"}, Float, {0.97f}, 0.0f, 1.0f},
          {"spacing", {"間隔 (m)", "Spacing (m)"}, Range, {0.40f, 0.65f}, 0.02f, 10.0f},
          {"spacingTip", {"先の間隔", "Spacing at Tip"}, Float, {0.6f}, 0.05f, 4.0f, {"付き終わりでの間隔の倍率", "Spacing multiplier at the end"}},
          {"lengthUnit", {"長さの単位", "Length Unit"}, Enum, {0.0f}, 0.0f, 1.0f, {}, {"長さ", "Length"}, {"parent", "meter"}, {{"親の長さの割合", "Share of Parent"}, {"m", "m"}}},
          {"length", {"長さ", "Length"}, Range, {0.12f, 0.15f}, 0.0f, 20.0f},
          {"lengthJitter", {"ばらつき", "Jitter"}, Float, {0.13f}, 0.0f, 1.0f},
          {"lengthBase", {"付き始めの倍率", "Scale at Start"}, Float, {0.85f}, 0.0f, 4.0f, {"樹冠の一番下の枝を短く（長く）する", "Makes the lowest branches shorter or longer"}},
          {"lengthBaseRange", {"付き始めの範囲", "Start Range"}, Float, {0.2f}, 0.0f, 1.0f, {"付き始めの倍率から 1 へ戻るまでの範囲", "How far the start scale takes to return to 1"}},
          {"lengthTip", {"先の倍率", "Scale at Tip"}, Float, {0.0f}, 0.0f, 4.0f, {"0 で円錐形、1 で円柱形の樹冠になる", "0 gives a conical crown, 1 a cylindrical one"}},
          {"lengthCurve", {"先への縮み方", "Falloff"}, Float, {1.0f}, 0.2f, 6.0f, {"先の倍率へ近づく曲線。1 でまっすぐ、大きいほど先の近くで急に縮み、頭の丸い樹冠になる", "Curve toward the tip scale. 1 is linear; larger shrinks late and rounds the top of the crown"}},
          {"lengthMin", {"足す長さ (m)", "Added Length (m)"}, Float, {0.15f}, 0.0f, 5.0f, {"倍率が 0 でも残る長さ", "Length that remains even when the scale is 0"}},
          {"shortParent", {"短い親で縮める (m)", "Shrink on Short Parent (m)"}, Float, {0.0f}, 0.0f, 20.0f, {"親がこれより短いと、その割合で短くする。0 で使わない", "Shortens in proportion when the parent is shorter than this. 0 turns it off"}},
          {"broken", {"折れた枝", "Broken"}, Float, {0.0f}, 0.0f, 1.0f, {"この割合の枝を短く折り、その先の小枝と葉を付けない", "Snaps this share of the branches short and grows no twigs or leaves on them"}},
          {"yaw", {"左右の開き (°)", "Side Angle (°)"}, Range, {45.0f, 70.0f}, 0.0f, 180.0f, {"互生のときだけ使う", "Used only when alternate"}, {"向き", "Direction"}},
          {"yawJitter", {"向きのばらつき (°)", "Direction Jitter (°)"}, Float, {17.0f}, 0.0f, 180.0f, {"輪生とらせんで使う", "Used when whorled or spiral"}},
          {"pitchFrom", {"上下の基準", "Pitch From"}, Enum, {0.0f}, 0.0f, 1.0f, {}, {}, {"horizon", "parent"}, {{"水平", "Horizon"}, {"親の向き", "Parent"}}},
          {"pitch", {"上下 下の枝 (°)", "Pitch, Lower (°)"}, Float, {-22.0f}, -90.0f, 90.0f, {"樹冠の一番下での角度。プラスで上向き", "Angle at the bottom of the crown. Positive points up"}},
          {"pitchTip", {"上下 上の枝 (°)", "Pitch, Upper (°)"}, Float, {20.0f}, -90.0f, 90.0f, {"樹冠の一番上での角度", "Angle at the top of the crown"}},
          {"pitchJitter", {"上下のばらつき (°)", "Pitch Jitter (°)"}, Float, {5.0f}, 0.0f, 90.0f},
          {"curl", {"先の反り (°)", "Tip Curl (°)"}, Range, {25.0f, 45.0f}, -180.0f, 180.0f, {"付け根から先までに曲がる角度。プラスで上へ反る", "Bend from base to tip. Positive curls up"}},
          {"curlTip", {"反り 上の枝", "Curl, Upper"}, Float, {0.5f}, 0.0f, 4.0f, {"樹冠の一番上での反りの倍率", "Curl multiplier at the top of the crown"}},
          {"wander", {"うねり", "Wander"}, Float, {0.3f}, 0.0f, 10.0f},
          {"step", {"節の間隔 (m)", "Segment Length (m)"}, Float, {0.3f}, 0.02f, 5.0f, {"短いほど滑らかで、三角形が増える", "Shorter is smoother and uses more triangles"}},
          {"ground", {"最低の高さ (m)", "Ground Clearance (m)"}, Float, {0.3f}, 0.0f, 10.0f, {"枝は地面からこの高さより下へ行かない", "Branches never go below this height"}},
          {"radius", {"太さ", "Thickness"}, Float, {0.32f}, 0.01f, 1.0f, {"付け根の太さ。親のその場所の太さに対する割合", "Thickness at the base, as a share of the parent's thickness there"}, {"太さ", "Thickness"}},
          {"radiusTip", {"太さ 上の枝", "Thickness, Upper"}, Float, {0.6f}, 0.0f, 4.0f, {"樹冠の一番上での太さの倍率", "Thickness multiplier at the top of the crown"}},
          {"radiusMin", {"下限の半径 (m)", "Minimum Radius (m)"}, Float, {0.012f}, 0.0005f, 0.5f},
          {"taper", {"先細り", "Taper"}, Float, {0.8f}, 0.0f, 1.0f}}},
        {"mesh.tube", Mesh, {"筒", "Tube"}, {"軸に樹皮の筒を付ける", "Wraps the axes in bark"},
         {{"In", PinType::Stems}}, {{"Out", PinType::Mesh}},
         {{"sides", {"角数", "Sides"}, LodInt, {10.0f, 7.0f, 5.0f}, 0.0f, 32.0f, {"左から LOD0・1・2。2 以下の段では作らない", "LOD0, 1, 2 from the left. Levels with 2 or less are skipped"}},
          {"stride", {"節の間引き", "Segment Skip"}, LodInt, {1.0f, 2.0f, 4.0f}, 1.0f, 64.0f, {"左から LOD0・1・2。2 なら節を 1 つおきに使う", "LOD0, 1, 2 from the left. 2 uses every other segment"}},
          {"barkTile", {"樹皮の繰り返し (m)", "Bark Tile (m)"}, Float, {1.2f}, 0.01f, 20.0f, {"樹皮のテクスチャ 1 枚の長さ", "Length covered by one bark texture"}}}},
        {"leaf.cards", Leaf, {"葉カード", "Leaf Cards"},
         {"軸に沿って、小枝の絵を貼った板を並べる。重ねた板のひと組を「房」と呼ぶ", "Places cards with a twig image along the axes. A set of crossed cards is a cluster"},
         {{"In", PinType::Stems}}, {{"Out", PinType::Cards}},
         {{"length", {"長さ (m)", "Length (m)"}, Float, {0.40f}, 0.01f, 5.0f, {}, {"大きさ", "Size"}},
          {"width", {"幅 (m)", "Width (m)"}, Float, {0.20f}, 0.01f, 5.0f},
          {"size", {"ばらつき", "Variation"}, Range, {0.85f, 1.1f}, 0.05f, 4.0f, {"房ごとの大きさの倍率", "Size multiplier for each cluster"}},
          {"sizeTip", {"樹冠の上の大きさ", "Size at Crown Top"}, Float, {0.55f}, 0.05f, 4.0f, {"樹冠の一番上での大きさの倍率", "Size multiplier at the top of the crown"}},
          {"sizeTipStart", {"変え始める高さ", "Change From"}, Float, {0.375f}, 0.0f, 0.99f, {"樹冠のこの高さから、上の大きさへ変わっていく（0 が下、1 が上）", "Height in the crown where the size starts to change (0 bottom, 1 top)"}},
          {"start", {"付き始め", "Start"}, Float, {0.2f}, 0.0f, 1.0f, {"軸の長さに対する割合", "Share of the axis length"}, {"付く位置", "Placement"}},
          {"spacing", {"間隔 (m)", "Spacing (m)"}, Float, {0.152f}, 0.01f, 5.0f},
          {"tipCards", {"枝先の房", "Tip Clusters"}, Int, {2.0f}, 0.0f, 16.0f, {"軸の先に付ける房の数", "Clusters added at the tip of the axis"}},
          {"tipSpread", {"枝先の開き", "Tip Spread"}, Float, {0.4f}, 0.0f, 2.0f},
          {"forward", {"先への傾き", "Forward"}, Float, {0.55f}, -2.0f, 2.0f, {"大きいほど、房が軸の先を向く", "Larger points the cluster toward the tip"}, {"向き", "Direction"}},
          {"side", {"横への開き", "Sideways"}, Range, {0.5f, 0.9f}, 0.0f, 2.0f},
          {"sideTurn", {"横の向きのばらつき (°)", "Side Turn (°)"}, Float, {0.0f}, 0.0f, 180.0f, {"横へ開く向きを、軸のまわりにこの角度まで回す。180 で全周へ散らばる。立った軸に使う", "Turns the sideways direction around the axis by up to this angle. 180 scatters all around. For upright axes"}},
          {"lift", {"上への傾き", "Upward"}, Range, {-0.35f, 0.0f}, -2.0f, 2.0f, {"マイナスで垂れる", "Negative droops"}},
          {"cross", {"重ねる角度 (°)", "Cross Angle (°)"}, Range, {55.0f, 80.0f}, 0.0f, 90.0f, {"2 枚目からの板を、1 枚目から回す角度", "Rotation of the second and later cards from the first"}},
          {"tilt", {"1 枚目の傾き (°)", "First Card Tilt (°)"}, Float, {0.0f}, 0.0f, 90.0f, {"0 で 1 枚目がほぼ水平になる。大きいほど板が立ち、葉が立って見える", "At 0 the first card is nearly level. Larger stands the cards up"}},
          {"lodCards", {"房の枚数", "Cards"}, LodInt, {2.0f, 2.0f, 1.0f}, 0.0f, 6.0f, {"左から LOD0・1・2。0 の段では作らない", "LOD0, 1, 2 from the left. Levels with 0 are skipped"}, {"LOD", "LOD"}},
          {"lodSpacing", {"間隔の倍率", "Spacing Scale"}, LodFloat, {1.0f, 2.4f, 3.0f}, 0.1f, 32.0f, {"左から LOD0・1・2", "LOD0, 1, 2 from the left"}},
          {"lodScale", {"大きさの倍率", "Size Scale"}, LodFloat, {1.0f, 1.5f, 2.2f}, 0.1f, 16.0f, {"左から LOD0・1・2。枚数を減らした分だけ大きくする", "LOD0, 1, 2 from the left. Enlarge to make up for fewer cards"}},
          {"lodKeep", {"使う軸の割合", "Axes Used"}, LodFloat, {1.0f, 1.0f, 1.0f}, 0.0f, 1.0f, {"左から LOD0・1・2。残りの軸には葉を付けない。短い軸が多い茂みで、段ごとに減らすのに使う", "LOD0, 1, 2 from the left. The other axes get no leaves. Thins out patches made of many short axes"}}}},
        {"leaf.blades", Leaf, {"帯の葉", "Blades"},
         {"軸 1 本に、軸に沿って曲がる帯を 1 枚付ける。絵は縦に 1 枚ぶん貼る（下が付け根）。ススキのような細長い葉に使う",
          "Adds one ribbon that bends along each axis, with the image stretched over it (bottom at the base). For long grass leaves"},
         {{"In", PinType::Stems}}, {{"Out", PinType::Cards}},
         {{"width", {"幅 (m)", "Width (m)"}, Float, {0.2f}, 0.005f, 5.0f, {}, {"大きさ", "Size"}},
          {"twist", {"ねじれ (°)", "Twist (°)"}, Range, {-40.0f, 40.0f}, -180.0f, 180.0f, {"付け根から先までにねじれる角度", "Twist from base to tip"}, {"向き", "Direction"}},
          {"up", {"法線を上へ", "Normals Up"}, Float, {0.7f}, 0.0f, 1.0f, {"1 で真上。細い葉の表と裏で、明暗が割れるのを防ぐ", "1 points straight up. Keeps thin leaves from splitting into light and dark sides"}},
          {"lodSegments", {"節の数", "Segments"}, LodInt, {8.0f, 5.0f, 3.0f}, 0.0f, 32.0f, {"左から LOD0・1・2。0 の段では作らない", "LOD0, 1, 2 from the left. Levels with 0 are skipped"}, {"LOD", "LOD"}},
          {"lodKeep", {"使う軸の割合", "Axes Used"}, LodFloat, {1.0f, 0.6f, 0.35f}, 0.0f, 1.0f, {"左から LOD0・1・2。残りの軸には葉を付けない", "LOD0, 1, 2 from the left. The other axes get no leaves"}},
          {"lodScale", {"幅の倍率", "Width Scale"}, LodFloat, {1.0f, 1.1f, 1.44f}, 0.1f, 16.0f, {"左から LOD0・1・2。枚数を減らした分だけ広げる", "LOD0, 1, 2 from the left. Widen to make up for fewer blades"}}}},
        {"leaf.crown_normals", Leaf, {"樹冠の法線", "Crown Normals"},
         {"葉の法線を樹冠の外形の向きへ寄せ、板の向きによる明暗のばらつきを消す", "Bends leaf normals toward the crown's outline so the shading does not depend on each card's angle"},
         {{"In", PinType::Cards}}, {{"Out", PinType::Cards}},
         {{"radius", {"房の膨らみ", "Cluster Radius"}, Float, {1.8f}, 0.1f, 8.0f, {"外形を作るときの、房を包む球の大きさ", "Size of the sphere around each cluster when building the outline"}},
          {"smooth", {"ならし (m)", "Smoothing (m)"}, Float, {0.15f}, 0.0f, 3.0f, {"大きいほど、枝ごとの凹凸が消えてなだらかになる", "Larger removes the bumps of single branches"}},
          {"weight", {"寄せる割合", "Weight"}, Float, {0.75f}, 0.0f, 1.0f, {"0 で板の向きのまま", "0 keeps the cards' own normals"}},
          {"upBias", {"上へ足す量", "Up Bias"}, Float, {0.3f}, 0.0f, 2.0f, {"大きいほど、下側の葉が明るくなる", "Larger brightens the leaves underneath"}},
          {"fill", {"下を埋める", "Fill Below"}, Enum, {0.0f}, 0.0f, 1.0f,
           {"房から地面までを、中の詰まった塊とみなす。茂みのように、葉が表面にしか無いものに使う",
            "Treats everything between the clusters and the ground as solid. For patches, whose leaves are only on the surface"}, {}, {"none", "ground"}, {{"しない", "No"}, {"地面まで", "To Ground"}}},
          {"cell", {"格子 (m)", "Cell (m)"}, Float, {0.14f}, 0.02f, 2.0f, {"外形を測る細かさ。小さいほど遅い", "Resolution of the outline. Smaller is slower"}}}},
        {"mesh.core", Mesh, {"芯", "Core"}, {"樹冠の内側に暗い塊を作り、葉のすき間から向こうが透けるのを抑える", "Builds a dark mass inside the crown so you do not see through the gaps between leaves"},
         {{"In", PinType::Cards}}, {{"Out", PinType::Mesh}},
         {{"radius", {"房の膨らみ", "Cluster Radius"}, Float, {1.6f}, 0.1f, 8.0f, {"外形を作るときの、房を包む球の大きさ", "Size of the sphere around each cluster when building the outline"}},
          {"smooth", {"ならし (m)", "Smoothing (m)"}, Float, {0.1f}, 0.0f, 3.0f},
          {"inset", {"縮める量 (m)", "Inset (m)"}, LodFloat, {0.35f, 0.3f, 0.25f}, 0.0f, 5.0f, {"左から LOD0・1・2。外形からこれだけ内側に作る。小さいと葉の外へ見えてくる", "LOD0, 1, 2 from the left. Distance inside the outline. Too small and it shows through the leaves"}},
          {"fill", {"下を埋める", "Fill Below"}, Enum, {0.0f}, 0.0f, 1.0f,
           {"房から地面までを、中の詰まった塊とみなす。茂みのように、葉が表面にしか無いものに使う",
            "Treats everything between the clusters and the ground as solid. For patches, whose leaves are only on the surface"}, {}, {"none", "ground"}, {{"しない", "No"}, {"地面まで", "To Ground"}}},
          {"cell", {"格子 (m)", "Cell (m)"}, Float, {0.12f}, 0.02f, 2.0f, {"外形を測る細かさ。小さいほど遅い", "Resolution of the outline. Smaller is slower"}},
          {"triangles", {"三角形の上限", "Triangle Limit"}, LodInt, {2400.0f, 1100.0f, 500.0f}, 0.0f, 20000.0f, {"左から LOD0・1・2", "LOD0, 1, 2 from the left"}}}},
        {kOutputNodeType, Output, {"モデルの出力", "Model Output"}, {"ここへ届いたものがモデルになる", "Everything connected here becomes the model"},
         {{"Mesh", PinType::Mesh}, {"Leaves", PinType::Cards}}, {},
         {{"lods", {"LOD の段数", "LOD Count"}, Int, {3.0f}, 1.0f, float(kMaxLods)}}},
    };
    return defs;
}

const NodeDef* FindNodeDef(std::string_view type) {
    for (const NodeDef& def : AllNodeDefs())
        if (type == def.type) return &def;
    return nullptr;
}

Node& Node::Set(std::string_view param, float a, float b, float c) {
    if (const int i = def->FindParam(param); i >= 0) params[static_cast<size_t>(i)] = {a, b, c};
    return *this;
}

const Node* Graph::FindNode(uint64_t id) const {
    const auto it = std::find_if(nodes.begin(), nodes.end(), [&](const Node& node) { return node.id == id; });
    return it == nodes.end() ? nullptr : &*it;
}
Node* Graph::FindNode(uint64_t id) { return const_cast<Node*>(std::as_const(*this).FindNode(id)); }

Node* Graph::AddNode(std::string_view type, float x, float y) {
    const NodeDef* def = FindNodeDef(type);
    if (def == nullptr) return nullptr;
    Node node;
    node.id = nextId++;
    node.def = def;
    node.pos[0] = x;
    node.pos[1] = y;
    for (const ParamDef& param : def->params) node.params.push_back(param.defaultValue);
    nodes.push_back(std::move(node));
    return &nodes.back();
}

bool Graph::DependsOn(uint64_t node, uint64_t upstream) const {
    std::vector<uint64_t> pending{node}, visited;
    while (!pending.empty()) {
        const uint64_t current = pending.back();
        pending.pop_back();
        if (current == upstream) return true;
        if (std::find(visited.begin(), visited.end(), current) != visited.end()) continue;
        visited.push_back(current);
        for (const Link& link : links)
            if (link.toNode == current) pending.push_back(link.fromNode);
    }
    return false;
}

void Graph::RemoveNode(uint64_t id) {
    std::erase_if(nodes, [&](const Node& node) { return node.id == id; });
    std::erase_if(links, [&](const Link& link) { return link.fromNode == id || link.toNode == id; });
}
void Graph::RemoveLink(uint64_t id) {
    std::erase_if(links, [&](const Link& link) { return link.id == id; });
}

bool Graph::CanLink(uint64_t fromNode, int fromPin, uint64_t toNode, int toPin) const {
    const Node* from = FindNode(fromNode);
    const Node* to = FindNode(toNode);
    if (from == nullptr || to == nullptr || fromPin < 0 || toPin < 0 ||
        fromPin >= static_cast<int>(from->def->outputs.size()) || toPin >= static_cast<int>(to->def->inputs.size()) ||
        from->def->outputs[static_cast<size_t>(fromPin)].type != to->def->inputs[static_cast<size_t>(toPin)].type ||
        DependsOn(fromNode, toNode))
        return false;
    return std::none_of(links.begin(), links.end(), [&](const Link& link) {
        return link.fromNode == fromNode && link.fromPin == fromPin && link.toNode == toNode && link.toPin == toPin;
    });
}

uint64_t Graph::AddLink(uint64_t fromNode, int fromPin, uint64_t toNode, int toPin) {
    if (!CanLink(fromNode, fromPin, toNode, toPin)) return 0;
    links.push_back({nextId++, fromNode, fromPin, toNode, toPin});
    return links.back().id;
}

Graph MakeDefaultGraph() {
    // ドイツトウヒ。寸法の根拠は docs/design/vegetation-assets.md と tools/blender/make_fichte.py。
    Graph graph;
    graph.name = "Fichte";
    const auto add = [&](const char* type, float column, float row) {
        return graph.AddNode(type, column * 260.0f, row * 130.0f)->id;
    };
    const uint64_t trunk = add("stem.trunk", 0, 0);
    const uint64_t branch = add("stem.branch", 1, 2);
    const uint64_t twig = add("stem.branch", 2, 4);
    const uint64_t trunkTube = add("mesh.tube", 3, 0);
    const uint64_t branchTube = add("mesh.tube", 3, 2);
    const uint64_t twigTube = add("mesh.tube", 3, 4);
    const uint64_t apexCards = add("leaf.cards", 3, 1);
    const uint64_t branchCards = add("leaf.cards", 3, 3);
    const uint64_t twigCards = add("leaf.cards", 3, 5);
    const uint64_t normals = add("leaf.crown_normals", 4, 5);
    const uint64_t core = add("mesh.core", 4, 6);
    const uint64_t output = add(kOutputNodeType, 5, 3);
    graph.FindNode(branch)->name = ui::Tr("大枝", "Main Branches");
    graph.FindNode(twig)->name = ui::Tr("小枝", "Twigs");
    graph.FindNode(trunkTube)->name = ui::Tr("幹の樹皮", "Trunk Bark");
    graph.FindNode(branchTube)->name = ui::Tr("大枝の樹皮", "Branch Bark");
    graph.FindNode(twigTube)->name = ui::Tr("小枝の樹皮", "Twig Bark");
    graph.FindNode(apexCards)->name = ui::Tr("梢の葉", "Apex Leaves");
    graph.FindNode(branchCards)->name = ui::Tr("大枝の葉", "Branch Leaves");
    graph.FindNode(twigCards)->name = ui::Tr("小枝の葉", "Twig Leaves");

    graph.FindNode(twig)->Set("arrangement", 1).Set("start", 0.15f, 0.2f).Set("end", 0.95f).Set("spacing", 0.18f, 0.30f)
        .Set("spacingTip", 1).Set("lengthUnit", 1).Set("length", 0.35f, 0.8f).Set("lengthJitter", 0).Set("lengthBase", 1)
        .Set("lengthTip", 0.5f).Set("lengthMin", 0).Set("shortParent", 1.5f).Set("pitchFrom", 1).Set("pitch", -25)
        .Set("pitchTip", -10).Set("pitchJitter", 10).Set("curl", -12, -12).Set("curlTip", 1).Set("step", 0.2f)
        .Set("radius", 0.5f).Set("radiusTip", 1).Set("radiusMin", 0.003f).Set("taper", 0.7f);
    graph.FindNode(branchTube)->Set("sides", 5, 3, 0).Set("barkTile", 0.5f);
    graph.FindNode(twigTube)->Set("sides", 3, 0, 0).Set("barkTile", 0.5f);
    // 先端の芽。輪生枝の届かない、幹の先だけに付ける。
    graph.FindNode(apexCards)->Set("start", 0.94f).Set("spacing", 0.1f).Set("lodSpacing", 1, 1.5f, 2).Set("forward", 0.9f).Set("tipCards", 3).Set("tipSpread", 0.2f).Set("size", 0.9f, 1.1f)
        .Set("lodCards", 1, 1, 1);
    graph.FindNode(branchCards)->Set("lodSpacing", 1, 2.4f, 2);
    // LOD2 は小枝の先の房だけを残す（間隔を小枝より長くする）。
    graph.FindNode(twigCards)->Set("start", 0.1f).Set("tipCards", 1).Set("lodCards", 2, 2, 1).Set("lodSpacing", 1, 2.4f, 20).Set("lodScale", 1, 1.5f, 1.8f);

    graph.AddLink(trunk, 0, branch, 0);
    graph.AddLink(branch, 0, twig, 0);
    graph.AddLink(trunk, 0, trunkTube, 0);
    graph.AddLink(branch, 0, branchTube, 0);
    graph.AddLink(twig, 0, twigTube, 0);
    graph.AddLink(trunk, 0, apexCards, 0);
    graph.AddLink(branch, 0, branchCards, 0);
    graph.AddLink(twig, 0, twigCards, 0);
    for (const uint64_t cards : {apexCards, branchCards, twigCards}) {
        graph.AddLink(cards, 0, normals, 0);
        graph.AddLink(cards, 0, core, 0);
    }
    for (const uint64_t tube : {trunkTube, branchTube, twigTube, core}) graph.AddLink(tube, 0, output, 0);
    graph.AddLink(normals, 0, output, 1);
    return graph;
}

}  // namespace tg::vegetation
