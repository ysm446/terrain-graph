#include "material/Graph.h"

// ノードのレジストリ。ノードを足すときは、ここに定義を 1 つ足し、shaders/material/ に同名の HLSL を置く。
// パラメータ名はそのまま HLSL の変数名になる（宣言は BuildParamLayout が自動生成する）。

namespace tg::material {

namespace {

using L = const char*;

ParamDef Float(const char* name, L label, float value, float minValue, float maxValue, L tooltip = "") {
    ParamDef def;
    def.name = name;
    def.label = label;
    def.type = ParamType::Float;
    def.defaultValue.f[0] = value;
    def.minValue = minValue;
    def.maxValue = maxValue;
    def.tooltip = tooltip;
    return def;
}

ParamDef Int(const char* name, L label, int value, int minValue, int maxValue, L tooltip = "") {
    ParamDef def;
    def.name = name;
    def.label = label;
    def.type = ParamType::Int;
    def.defaultValue.i = value;
    def.minValue = static_cast<float>(minValue);
    def.maxValue = static_cast<float>(maxValue);
    def.tooltip = tooltip;
    return def;
}

ParamDef Float2(const char* name, L label, float x, float y, float minValue, float maxValue, L tooltip = "") {
    ParamDef def;
    def.name = name;
    def.label = label;
    def.type = ParamType::Float2;
    def.defaultValue.f[0] = x;
    def.defaultValue.f[1] = y;
    def.minValue = minValue;
    def.maxValue = maxValue;
    def.tooltip = tooltip;
    return def;
}

ParamDef Bool(const char* name, L label, bool value, L tooltip = "") {
    ParamDef def;
    def.name = name;
    def.label = label;
    def.type = ParamType::Bool;
    def.defaultValue.i = value ? 1 : 0;
    def.tooltip = tooltip;
    return def;
}

ParamDef Enum(const char* name, L label, int value, std::vector<L> items, L tooltip = "") {
    ParamDef def;
    def.name = name;
    def.label = label;
    def.type = ParamType::Enum;
    def.defaultValue.i = value;
    def.maxValue = static_cast<float>(items.size()) - 1.0f;
    def.enumItems = std::move(items);
    def.tooltip = tooltip;
    return def;
}

ParamDef Color(const char* name, L label, float r, float g, float b, L tooltip = "") {
    ParamDef def;
    def.name = name;
    def.label = label;
    def.type = ParamType::Color;
    def.defaultValue.f[0] = r;
    def.defaultValue.f[1] = g;
    def.defaultValue.f[2] = b;
    def.defaultValue.f[3] = 1.0f;
    def.tooltip = tooltip;
    return def;
}

ParamDef Gradient(const char* name, L label) {
    ParamDef def;
    def.name = name;
    def.label = label;
    def.type = ParamType::Gradient;
    def.defaultValue.gradient = {{0.0f, {0.0f, 0.0f, 0.0f, 1.0f}}, {1.0f, {1.0f, 1.0f, 1.0f, 1.0f}}};
    return def;
}

ParamDef File(const char* name, L label, L tooltip = "") {
    ParamDef def;
    def.name = name;
    def.label = label;
    def.type = ParamType::File;
    def.tooltip = tooltip;
    return def;
}

constexpr L kScaleTip = "タイルの数。整数なので、どの値でも繋ぎ目が出ない。";

uint32_t TwoPasses(const Node&, uint32_t) { return 2; }

// Distance: 種まき 1 + Jump Flooding log2(N) + 距離の書き出し 1。
// resolution は長い辺。
uint32_t DistancePasses(const Node&, uint32_t resolution) {
    uint32_t steps = 0;
    for (uint32_t r = resolution; r > 1; r /= 2) ++steps;
    return steps + 2;
}

std::vector<NodeDef> BuildDefs() {
    std::vector<NodeDef> defs;
    const PinDef grayOut = {"Out", "出力", PinType::Gray};
    const PinDef colorOut = {"Out", "出力", PinType::Color};
    const PinDef autoOut = {"Out", "出力", PinType::Auto};
    const PinDef autoIn = {"In", "入力", PinType::Auto};
    const PinDef grayIn = {"In", "入力", PinType::Gray};

    // --- ノイズ -------------------------------------------------------------
    {
        NodeDef def;
        def.type = "noise.perlin";
        def.label = "Perlin Noise";
        def.category = NodeCategory::Noise;
        def.shader = L"material/noise_perlin.hlsl";
        def.outputs = {grayOut};
        def.params = {
            Int("scale", "スケール", 4, 1, 64, kScaleTip),
            Int("octaves", "オクターブ", 5, 1, 10,
                "重ねる細かさの段数。"),
            Float("gain", "ゲイン", 0.5f, 0.0f, 1.0f,
                  "細かい段ほど弱める割合。"),
            Enum("mode", "種類", 0, {"FBM", "Ridged", "Billow"}),
            Int("scaleY", "スケール Y", 0, 0, 64,
                "縦のタイルの数。0 なら「スケール」と同じ。違う値にすると、横か縦に伸びた模様になる。"),
        };
        def.usesSeed = true;
        def.tooltip = "周期付きの勾配ノイズを重ねた FBM。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "noise.worley";
        def.label = "Worley Noise";
        def.category = NodeCategory::Noise;
        def.shader = L"material/noise_worley.hlsl";
        def.outputs = {grayOut};
        def.params = {
            Int("scale", "スケール", 8, 1, 64, kScaleTip),
            Enum("mode", "種類", 0,
                 {"F1", "F2", "F2 - F1", "Cells"},
                 "F1 は最も近い点までの距離、F2 - F1 はセルの境界、Cells はセルごとの乱数。"),
            Float("jitter", "ばらつき", 1.0f, 0.0f, 1.0f,
                  "0 で格子、1 で完全にばらつく。"),
            Int("scaleY", "スケール Y", 0, 0, 64,
                "縦のタイルの数。0 なら「スケール」と同じ。違う値にすると、横か縦に伸びた模様になる。"),
        };
        def.usesSeed = true;
        def.tooltip = "セル状のノイズ（Voronoi）。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "noise.value";
        def.label = "Value Noise";
        def.category = NodeCategory::Noise;
        def.shader = L"material/noise_value.hlsl";
        def.outputs = {grayOut};
        def.params = {
            Int("scale", "スケール", 8, 1, 64, kScaleTip),
            Int("octaves", "オクターブ", 1, 1, 10),
            Float("gain", "ゲイン", 0.5f, 0.0f, 1.0f),
            Int("scaleY", "スケール Y", 0, 0, 64,
                "縦のタイルの数。0 なら「スケール」と同じ。違う値にすると、横か縦に伸びた模様になる。"),
        };
        def.usesSeed = true;
        def.tooltip = "格子の乱数を補間したノイズ。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "noise.white";
        def.label = "White Noise";
        def.category = NodeCategory::Noise;
        def.shader = L"material/noise_white.hlsl";
        def.outputs = {grayOut};
        def.params = {
            Int("scale", "スケール", 256, 1, 4096,
                "乱数のマス目の数。解像度より細かくはならない。"),
        };
        def.usesSeed = true;
        def.tooltip = "マス目ごとに独立した乱数。";
        defs.push_back(def);
    }

    // --- 形状 ---------------------------------------------------------------
    {
        NodeDef def;
        def.type = "shape.shape";
        def.label = "Shape";
        def.category = NodeCategory::Shape;
        def.shader = L"material/shape_shape.hlsl";
        def.outputs = {grayOut};
        def.params = {
            Enum("shape", "形", 0, {"矩形", "円", "多角形"}),
            Float2("size", "サイズ", 0.8f, 0.8f, 0.0f, 1.0f,
                   "タイルに対する大きさ（1 で端まで）。"),
            Int("sides", "辺の数", 6, 3, 32, "多角形の辺の数。"),
            Float("rotation", "回転", 0.0f, 0.0f, 1.0f, "1 で 1 回転。"),
            Float("bevel", "ベベル", 0.0f, 0.0f, 1.0f,
                  "縁から内側へ高さが立ち上がる幅。0 で平らな形。"),
            Float("corner", "角の丸み", 0.0f, 0.0f, 1.0f),
        };
        def.tooltip = "タイルの中央に 1 つの形を描く。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "shape.leaf";
        def.label = "Leaf";
        def.category = NodeCategory::Shape;
        def.shader = L"material/shape_leaf.hlsl";
        def.outputs = {{"Out", "形", PinType::Gray}, {"Height", "高さ", PinType::Gray}, {"Vein", "葉脈", PinType::Gray}};
        def.params = {
            Enum("form", "種類", 0, {"葉身", "扇形", "掌状"},
                 "葉身はケヤキやサクラのような 1 枚の葉、扇形はイチョウ、掌状はモミジ。"),
            Float("span", "長さ", 0.9f, 0.1f, 1.0f, "葉柄を含む縦の長さ（1 でタイルの端まで）。"),
            Float("width", "幅", 0.45f, 0.02f, 1.0f, "葉のいちばん広い所の幅（1 でタイルの端まで）。"),
            Float("widest", "広い所", 0.4f, 0.1f, 0.9f, "葉身で、いちばん広い所の位置（0 = 付け根、1 = 先）。"),
            Float("sharpness", "とがり", 0.5f, 0.0f, 1.0f, "葉身と掌状の先のとがり。葉身は 0 で楕円になる。"),
            Float("bend", "曲がり", 0.0f, -1.0f, 1.0f, "先を左右へ曲げる。"),
            Int("teeth", "ぎざぎざの数", 0, 0, 64, "縁のぎざぎざの数。0 でなめらか。"),
            Float("toothDepth", "ぎざぎざの深さ", 0.15f, 0.0f, 1.0f),
            Int("lobes", "裂片の数", 5, 1, 11, "扇形と掌状を、切れ込みでいくつに分けるか。"),
            Float("lobeDepth", "切れ込み", 0.6f, 0.0f, 1.0f, "扇形と掌状の、切れ込みの深さ。"),
            Float("petiole", "葉柄", 0.15f, 0.0f, 0.6f, "葉柄の長さ。葉の長さに対する割合。"),
            Int("veins", "葉脈の数", 7, 0, 40, "葉身は片側の側脈、扇形は広がる筋、掌状は裂片ごとの側脈の数。"),
            Float("veinDepth", "葉脈の深さ", 0.3f, 0.0f, 1.0f, "「高さ」の出力で、葉脈をくぼませる深さ。"),
        };
        def.tooltip = "葉 1 枚の形。葉柄が下、先が上。「高さ」を Scatter の形状へ繋ぐと、葉脈の付いた葉をばらまける"
                      "（不透明度は、ばらまいた結果を Levels で切って作る）。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "shape.gradient";
        def.label = "Gradient";
        def.category = NodeCategory::Shape;
        def.shader = L"material/shape_gradient.hlsl";
        def.outputs = {grayOut};
        def.params = {
            Enum("mode", "種類", 0,
                 {"線形", "往復", "放射"},
                 "線形は端で繋がらない。繋ぎ目を出したくないときは往復を使う。"),
            Float("rotation", "回転", 0.0f, 0.0f, 1.0f, "1 で 1 回転。"),
        };
        def.tooltip = "線形 / 放射のグラデーション。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "shape.uniform_color";
        def.label = "Uniform Color";
        def.category = NodeCategory::Shape;
        def.shader = L"material/shape_uniform_color.hlsl";
        def.outputs = {colorOut};
        def.params = {Color("color", "色", 0.5f, 0.5f, 0.5f)};
        def.tooltip = "単色。";
        defs.push_back(def);
    }

    // --- パターン -----------------------------------------------------------
    {
        NodeDef def;
        def.type = "pattern.brick";
        def.label = "Brick";
        def.category = NodeCategory::Pattern;
        def.shader = L"material/pattern_brick.hlsl";
        def.outputs = {grayOut, {"Random", "乱数", PinType::Gray}};
        def.params = {
            Int("columns", "列", 4, 1, 64),
            Int("rows", "行", 8, 1, 64),
            Float("offset", "ずらし", 0.5f, 0.0f, 1.0f,
                  "1 行おきに横へずらす量（レンガ 1 個ぶんが 1）。"),
            Float("gap", "目地", 0.06f, 0.0f, 0.5f,
                  "目地の幅（レンガの高さに対する割合）。"),
            Float("bevel", "ベベル", 0.1f, 0.0f, 1.0f,
                  "縁から内側へ高さが立ち上がる幅。"),
            Float("luminanceRandom", "輝度のばらつき", 0.0f, 0.0f, 1.0f,
                  "レンガごとに高さを下げる量。"),
        };
        def.usesSeed = true;
        def.tooltip = "レンガ積み。乱数の出力はレンガごとの一様乱数。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "pattern.checker";
        def.label = "Checker";
        def.category = NodeCategory::Pattern;
        def.shader = L"material/pattern_checker.hlsl";
        def.outputs = {grayOut};
        def.params = {Int("tiles", "タイル", 4, 1, 64, "白黒 1 組の数。")};
        def.tooltip = "市松模様。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "pattern.tile_generator";
        def.label = "Tile Generator";
        def.category = NodeCategory::Pattern;
        def.shader = L"material/pattern_tile_generator.hlsl";
        def.inputs = {{"Pattern", "形状", PinType::Gray}};
        def.outputs = {grayOut, {"Random", "乱数", PinType::Gray}};
        def.params = {
            Int("columns", "列", 6, 1, 64),
            Int("rows", "行", 6, 1, 64),
            Float("offset", "ずらし", 0.0f, 0.0f, 1.0f,
                  "1 行おきに横へずらす量。"),
            Float("scale", "スケール", 0.9f, 0.0f, 2.0f, "マス目に対する形の大きさ。"),
            Float("scaleRandom", "スケールのばらつき", 0.0f, 0.0f, 1.0f),
            Float("positionRandom", "位置のばらつき", 0.0f, 0.0f, 1.0f),
            Float("rotation", "回転", 0.0f, 0.0f, 1.0f, "1 で 1 回転。"),
            Float("rotationRandom", "回転のばらつき", 0.0f, 0.0f, 1.0f),
            Float("luminanceRandom", "輝度のばらつき", 0.0f, 0.0f, 1.0f),
            Float("mask", "間引き", 0.0f, 0.0f, 1.0f, "この割合のタイルを消す。"),
        };
        def.usesSeed = true;
        def.tooltip = "形状の入力を格子に並べ、乱数で位置・回転・大きさ・輝度を揺らす。形状が繋がっていなければ矩形を使う。重なりは明るいほうを残す。乱数の出力は形ごとの一様乱数。";
        defs.push_back(def);
    }

    {
        NodeDef def;
        def.type = "pattern.stripe";
        def.label = "Stripe";
        def.category = NodeCategory::Pattern;
        def.shader = L"material/pattern_stripe.hlsl";
        def.outputs = {grayOut};
        def.params = {
            Enum("direction", "向き", 0, {"横", "縦"},
                 "線が伸びる向き。"),
            Int("count", "本数", 1, 1, 64,
                "線の数（正方形の単位タイルあたり）。1 なら中央に 1 本。"),
            Float("width", "太さ", 0.5f, 0.0f, 1.0f,
                  "線の間隔に対する太さ。1 で隙間が無くなる。"),
            Int("dashes", "破線の数", 0, 0, 64,
                "線の向きに並べる破線の数（単位タイルあたり）。0 なら実線。"),
            Float("dashLength", "破線の長さ", 0.5f, 0.0f, 1.0f,
                  "破線の間隔に対する長さ。"),
            Float("softness", "ぼかし", 0.0f, 0.0f, 0.5f,
                  "縁をなだらかにする幅（線の間隔に対する割合）。0 で硬い縁。"),
        };
        def.tooltip = "帯と破線。本数 1 の横線は、上下の端が 0 で左右に繋がる 1 本の線になる（路面の白線など）。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "pattern.scatter";
        def.label = "Scatter";
        def.category = NodeCategory::Pattern;
        def.shader = L"material/pattern_scatter.hlsl";
        def.inputs = {{"Pattern", "形状", PinType::Gray}, {"Mask", "密度", PinType::Gray}};
        def.outputs = {grayOut, {"Random", "乱数", PinType::Gray}};
        def.params = {
            Int("density", "密度", 8, 1, 64,
                "ばらまく細かさ（単位タイルの一辺を何マスに割るか）。"),
            Int("perCell", "マスあたりの数", 1, 1, 4, "1 マスに置く数。"),
            Float("size", "大きさ", 0.8f, 0.05f, 2.0f, "マス目に対する形の大きさ。"),
            Float("sizeRandom", "大きさのばらつき", 0.3f, 0.0f, 1.0f),
            Float("rotation", "回転", 0.0f, 0.0f, 1.0f, "1 で 1 回転。"),
            Float("rotationRandom", "回転のばらつき", 1.0f, 0.0f, 1.0f),
            Float("luminanceRandom", "輝度のばらつき", 0.0f, 0.0f, 1.0f),
            Float("mask", "間引き", 0.0f, 0.0f, 1.0f, "この割合を消す。"),
            Enum("blend", "重なり", 0, {"Max", "Add"},
                 "重なったところの扱い。Max は明るいほうを残し、Add は足す。"),
            Float("avoidOverlap", "重なりを避ける", 0.0f, 0.0f, 1.0f,
                  "1 で、隣と重なる形を、接するところまで縮める（形を円とみなす）。数は減らないので、密に詰められる。0 で縮めない。"),
        };
        def.usesSeed = true;
        def.tooltip = "形状の入力を、格子に縛られない位置へばらまく。形状が繋がっていなければ丸を使う。"
                       "「密度」の入力を繋ぐと、明るいところほど多く置く。乱数の出力は形ごとの一様乱数。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "pattern.twig";
        def.label = "Twig";
        def.category = NodeCategory::Pattern;
        def.shader = L"material/pattern_twig.hlsl";
        def.inputs = {{"Pattern", "葉", PinType::Gray}};
        def.outputs = {{"Out", "高さ", PinType::Gray}, {"Random", "乱数", PinType::Gray}, {"Stem", "枝", PinType::Gray}};
        def.params = {
            Int("leaves", "葉の数", 9, 1, 40, "主軸に付ける葉の数。側枝には、長さに合わせて減らした数が付く。"),
            Enum("arrangement", "付き方", 0, {"互生", "対生", "束生"},
                 "互生は左右交互（ケヤキ、サクラ）、対生は 2 枚ずつ向かい合わせ（モミジ）、束生は 1 か所から 4 枚ずつ（イチョウの短い枝）。"),
            Float("leafSize", "葉の大きさ", 0.28f, 0.02f, 1.0f, "タイルの一辺に対する、葉 1 枚のタイルの大きさ。"),
            Float("tipSize", "先の葉の大きさ", 0.7f, 0.1f, 1.5f, "付け根の葉に対する割合。"),
            Float("leafAngle", "葉の開き", 0.14f, 0.0f, 0.5f, "枝から葉が開く角度。1 で 1 回転（0.25 で真横）。束生では、広がりの片側。"),
            Float("span", "枝の長さ", 0.72f, 0.05f, 1.0f, "主軸の長さ（1 でタイルの上の端まで）。先に葉が付くぶん、短めにする。"),
            Float("bend", "曲がり", 0.15f, -1.0f, 1.0f, "主軸を左右へ曲げる。"),
            Int("sideTwigs", "側枝の数", 2, 0, 8, "主軸から左右交互に出す枝の数。"),
            Float("sideLength", "側枝の長さ", 0.5f, 0.05f, 1.0f, "主軸の長さに対する割合。先のほうほど短くなる。"),
            Float("sideAngle", "側枝の開き", 0.12f, 0.0f, 0.3f, "1 で 1 回転（0.25 で真横）。"),
            Float("thickness", "枝の太さ", 0.012f, 0.0f, 0.1f, "付け根の太さ。先へ細くなる。"),
            Float("jitter", "ばらつき", 0.5f, 0.0f, 1.0f, "葉と側枝の、位置・角度・大きさのばらつき。"),
            Float("luminanceRandom", "輝度のばらつき", 0.3f, 0.0f, 1.0f, "葉ごとの高さの違い。葉の重なる順が決まる。"),
        };
        def.usesSeed = true;
        def.tooltip = "小枝 1 本に、葉の入力を並べる。枝の付け根が下の端の中央、先が上。葉には Leaf の「高さ」を繋ぐ。"
                      "樹木グラフの「葉のカード」に貼る絵に使う。左右と上にはみ出した葉は切れる。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "pattern.needles";
        def.label = "Needles";
        def.category = NodeCategory::Pattern;
        def.shader = L"material/pattern_needles.hlsl";
        def.outputs = {{"Out", "高さ", PinType::Gray}, {"Random", "乱数", PinType::Gray}, {"Stem", "枝", PinType::Gray},
                       {"Cover", "形", PinType::Gray}};
        def.params = {
            Int("needles", "針葉の数", 640, 1, 2000, "主軸に付ける針葉の数。側枝には、同じ密度で長さに合わせた数が付く。"),
            Float("needleLength", "針葉の長さ", 0.105f, 0.005f, 0.5f, "画像の短い辺に対する長さ。"),
            Float("tipLength", "先の針葉の長さ", 0.75f, 0.1f, 1.5f, "付け根の針葉に対する割合。"),
            Float("needleWidth", "針葉の太さ", 0.011f, 0.001f, 0.05f, "付け根の太さ。先は半分になる。"),
            Float("needleAngle", "針葉の開き", 0.12f, 0.0f, 0.25f, "枝から針葉が開く角度。1 で 1 回転（0.25 で真横）。"),
            Float("flatness", "平たさ", 0.0f, 0.0f, 1.0f, "0 で枝の全周に付く（トウヒ）。1 で左右に寝て、平たく並ぶ（モミ）。"),
            Float("span", "枝の長さ", 0.93f, 0.05f, 1.0f, "主軸の長さ（1 で画像の上の端まで）。"),
            Float("bend", "曲がり", 0.05f, -1.0f, 1.0f, "主軸を左右へ曲げる。"),
            Int("sideTwigs", "側枝の数", 7, 0, 16, "主軸から左右交互に出す枝の数。"),
            Float("sideLength", "側枝の長さ", 0.31f, 0.05f, 1.0f, "主軸の長さに対する割合。先のほうほど短くなる。"),
            Float("sideAngle", "側枝の開き", 0.12f, 0.0f, 0.3f, "1 で 1 回転（0.25 で真横）。"),
            Float("thickness", "枝の太さ", 0.013f, 0.0f, 0.1f, "付け根の太さ。先へ細くなる。"),
            Float("jitter", "ばらつき", 0.7f, 0.0f, 1.0f, "針葉と側枝の、位置・角度・長さのばらつき。"),
            Float("luminanceRandom", "輝度のばらつき", 0.5f, 0.0f, 1.0f, "針葉ごとの高さの違い。重なる順が決まる。"),
            Int("subTwigs", "小枝の数", 0, 0, 8, "側枝 1 本から出す、さらに細い枝の数。スギのように細かく枝分かれした房に使う。0 で出さない。"),
            Float("subLength", "小枝の長さ", 0.42f, 0.05f, 1.0f, "側枝の長さに対する割合。"),
            Float("subAngle", "小枝の開き", 0.105f, 0.0f, 0.3f, "1 で 1 回転（0.25 で真横）。"),
            Int("tufts", "房の数", 0, 0, 64, "針葉を、主軸に並ぶこの数の点へ集め、点ごとに放射状に開く（カラマツの短枝）。側枝にも同じ間隔で付く。"
                "0 で枝に沿って並べる。1 以上では「針葉の開き」と「平たさ」は使わない。"),
            Float("needleStart", "針葉の付き始め", 0.0f, 0.0f, 0.95f, "枝の付け根からこの割合までは、針葉を付けない（マツの小枝）。"),
        };
        def.usesSeed = true;
        def.tooltip = "針葉の付いた小枝 1 本。枝の付け根が下の端の中央、先が上。画像の全体に 1 本を描くので、"
                      "縦長の葉のカードにはグラフの高さを幅の 2 倍などにする。不透明度には「形」を繋ぐ。"
                      "左右と上にはみ出した針葉は切れる。";
        defs.push_back(def);
    }

    // --- 調整 ---------------------------------------------------------------
    {
        NodeDef def;
        def.type = "adjust.levels";
        def.label = "Levels";
        def.category = NodeCategory::Adjust;
        def.shader = L"material/adjust_levels.hlsl";
        def.inputs = {autoIn};
        def.outputs = {autoOut};
        def.params = {
            Float("inLow", "入力 黒", 0.0f, 0.0f, 1.0f),
            Float("inHigh", "入力 白", 1.0f, 0.0f, 1.0f),
            Float("gamma", "ガンマ", 1.0f, 0.1f, 8.0f, "中間調の明るさ。1 で変化なし。"),
            Float("outLow", "出力 黒", 0.0f, 0.0f, 1.0f),
            Float("outHigh", "出力 白", 1.0f, 0.0f, 1.0f),
        };
        def.tooltip = "入力の範囲を切り出し、ガンマを掛けて出力の範囲へ写す。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "adjust.invert";
        def.label = "Invert";
        def.category = NodeCategory::Adjust;
        def.shader = L"material/adjust_invert.hlsl";
        def.inputs = {autoIn};
        def.outputs = {autoOut};
        def.tooltip = "1 - 入力。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "adjust.histogram_scan";
        def.label = "Histogram Scan";
        def.category = NodeCategory::Adjust;
        def.shader = L"material/adjust_histogram_scan.hlsl";
        def.inputs = {grayIn};
        def.outputs = {grayOut};
        def.params = {
            Float("position", "位置", 0.5f, 0.0f, 1.0f,
                  "大きいほど、暗い部分まで白になる。"),
            Float("contrast", "コントラスト", 0.8f, 0.0f, 1.0f),
        };
        def.tooltip = "グレースケールからマスクを切り出す。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "adjust.threshold";
        def.label = "Threshold";
        def.category = NodeCategory::Adjust;
        def.shader = L"material/adjust_threshold.hlsl";
        def.inputs = {grayIn};
        def.outputs = {grayOut};
        def.params = {Float("threshold", "しきい値", 0.5f, 0.0f, 1.0f)};
        def.tooltip = "しきい値以上を 1、未満を 0 にする。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "adjust.clamp";
        def.label = "Clamp";
        def.category = NodeCategory::Adjust;
        def.shader = L"material/adjust_clamp.hlsl";
        def.inputs = {autoIn};
        def.outputs = {autoOut};
        def.params = {
            Float("low", "下限", 0.0f, 0.0f, 1.0f),
            Float("high", "上限", 1.0f, 0.0f, 1.0f),
        };
        def.tooltip = "値を範囲に収める。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "adjust.histogram_range";
        def.label = "Histogram Range";
        def.category = NodeCategory::Adjust;
        def.shader = L"material/adjust_histogram_range.hlsl";
        def.inputs = {grayIn};
        def.outputs = {grayOut};
        def.params = {
            Float("range", "範囲", 0.5f, 0.0f, 1.0f, "出力の値の幅。"),
            Float("position", "位置", 0.5f, 0.0f, 1.0f, "幅を置く位置（0 で暗い側、1 で明るい側）。"),
        };
        def.tooltip = "値の幅を狭めて、明るさの位置をずらす。";
        defs.push_back(def);
    }

    // --- フィルタ -----------------------------------------------------------
    {
        NodeDef def;
        def.type = "filter.blur";
        def.label = "Blur";
        def.category = NodeCategory::Filter;
        def.shader = L"material/filter_blur.hlsl";
        def.inputs = {autoIn};
        def.outputs = {autoOut};
        def.params = {Float("radius", "半径", 0.01f, 0.0f, 0.25f, "ぼかしの半径（UV 単位）。")};
        def.passCount = TwoPasses;
        def.tooltip = "ガウスぼかし（横・縦の 2 パス）。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "filter.directional_blur";
        def.label = "Directional Blur";
        def.category = NodeCategory::Filter;
        def.shader = L"material/filter_directional_blur.hlsl";
        def.inputs = {autoIn};
        def.outputs = {autoOut};
        def.params = {
            Float("radius", "半径", 0.02f, 0.0f, 0.25f, "ぼかしの半径（UV 単位）。"),
            Float("angle", "角度", 0.0f, 0.0f, 1.0f, "1 で 1 回転。"),
        };
        def.tooltip = "1 方向へのぼかし。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "filter.warp";
        def.label = "Warp";
        def.category = NodeCategory::Filter;
        def.shader = L"material/filter_warp.hlsl";
        def.inputs = {autoIn, {"Gradient", "勾配", PinType::Gray}};
        def.outputs = {autoOut};
        def.params = {Float("intensity", "強さ", 0.05f, 0.0f, 1.0f, "ずらす量（UV 単位）。")};
        def.tooltip = "勾配の入力の傾きに沿って、入力をずらす。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "filter.directional_warp";
        def.label = "Directional Warp";
        def.category = NodeCategory::Filter;
        def.shader = L"material/filter_directional_warp.hlsl";
        def.inputs = {autoIn, {"Intensity", "強さ", PinType::Gray}};
        def.outputs = {autoOut};
        def.params = {
            Float("intensity", "強さ", 0.05f, 0.0f, 1.0f, "ずらす量（UV 単位）。"),
            Float("angle", "角度", 0.0f, 0.0f, 1.0f, "1 で 1 回転。"),
        };
        def.tooltip = "強さの入力の値に比例して、決まった方向へ入力をずらす。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "filter.slope_blur";
        def.label = "Slope Blur";
        def.category = NodeCategory::Filter;
        def.shader = L"material/filter_slope_blur.hlsl";
        def.inputs = {autoIn, {"Slope", "傾斜", PinType::Gray}};
        def.outputs = {autoOut};
        def.params = {
            Float("intensity", "強さ", 0.03f, 0.0f, 0.5f, "流す距離（UV 単位）。"),
            Int("samples", "サンプル数", 16, 1, 32),
            Enum("mode", "種類", 0, {"ぼかし", "最小", "最大"},
                 "最小は暗い部分が広がり（削れる）、最大は明るい部分が広がる。"),
        };
        def.tooltip = "傾斜の入力の下り方向へ辿りながらぼかす。縁を崩したり、流れた跡を作るのに使う。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "filter.edge_detect";
        def.label = "Edge Detect";
        def.category = NodeCategory::Filter;
        def.shader = L"material/filter_edge_detect.hlsl";
        def.inputs = {grayIn};
        def.outputs = {grayOut};
        def.params = {
            Float("width", "幅", 0.004f, 0.0005f, 0.05f, "縁を見る幅（UV 単位）。"),
            Float("intensity", "強さ", 1.0f, 0.0f, 10.0f),
        };
        def.tooltip = "値が急に変わる場所を白くする。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "filter.transform";
        def.label = "Transform";
        def.category = NodeCategory::Filter;
        def.shader = L"material/filter_transform.hlsl";
        def.inputs = {autoIn};
        def.outputs = {autoOut};
        def.params = {
            Float2("offset", "オフセット", 0.0f, 0.0f, -1.0f, 1.0f),
            Float("rotation", "回転", 0.0f, 0.0f, 1.0f, "1 で 1 回転。90° 刻み以外は繋ぎ目が出る。"),
            Int("tiling", "タイル", 1, 1, 32, "繰り返す数。"),
        };
        def.tooltip = "オフセット・回転・繰り返し。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "filter.distance";
        def.label = "Distance";
        def.category = NodeCategory::Filter;
        def.shader = L"material/filter_distance.hlsl";
        def.inputs = {{"In", "マスク", PinType::Gray}};
        def.outputs = {grayOut};
        def.params = {
            Float("distance", "距離", 0.1f, 0.001f, 0.5f, "この距離で 0 になる（UV 単位）。"),
            Float("threshold", "しきい値", 0.5f, 0.0f, 1.0f, "これ以上の値を形の内側とみなす。"),
        };
        def.passCount = DistancePasses;
        def.tooltip = "マスクの外側へ、距離に応じて暗くなる勾配を広げる（Jump Flooding）。内側は 1。";
        defs.push_back(def);
    }

    // --- ブレンド -----------------------------------------------------------
    {
        NodeDef def;
        def.type = "blend.blend";
        def.label = "Blend";
        def.category = NodeCategory::Blend;
        def.shader = L"material/blend_blend.hlsl";
        def.inputs = {
            {"Foreground", "前景", PinType::Auto},
            {"Background", "背景", PinType::Auto},
            {"Mask", "マスク", PinType::Gray},
        };
        def.outputs = {autoOut};
        def.params = {
            Enum("mode", "モード", 0,
                 {"Copy", "Add", "Subtract", "Multiply",
                  "Screen", "Overlay", "Max", "Min"}),
            Float("opacity", "不透明度", 1.0f, 0.0f, 1.0f),
        };
        def.tooltip = "前景を背景へ合成する。マスクが繋がっていれば、その値を不透明度に掛ける。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "blend.height_blend";
        def.label = "Height Blend";
        def.category = NodeCategory::Blend;
        def.shader = L"material/blend_height_blend.hlsl";
        def.inputs = {
            {"HeightA", "高さ A", PinType::Gray},
            {"HeightB", "高さ B", PinType::Gray},
        };
        def.outputs = {{"Height", "高さ", PinType::Gray}, {"Mask", "マスク", PinType::Gray}};
        def.params = {
            Float("offset", "オフセット", 0.5f, 0.0f, 1.0f, "大きいほど B が上に出る。"),
            Float("contrast", "コントラスト", 0.9f, 0.0f, 1.0f, "境界の硬さ。"),
        };
        def.tooltip = "2 つの高さを比べ、高いほうを残す。マスクは B が上に出ている場所。";
        defs.push_back(def);
    }

    // --- カラー -------------------------------------------------------------
    {
        NodeDef def;
        def.type = "color.gradient_map";
        def.label = "Gradient Map";
        def.category = NodeCategory::Color;
        def.shader = L"material/color_gradient_map.hlsl";
        def.inputs = {grayIn};
        def.outputs = {colorOut};
        def.params = {Gradient("gradient", "グラデーション")};
        def.tooltip = "グレースケールの値をグラデーションの色に置き換える。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "color.hsl";
        def.label = "HSL";
        def.category = NodeCategory::Color;
        def.shader = L"material/color_hsl.hlsl";
        def.inputs = {{"In", "入力", PinType::Color}};
        def.outputs = {colorOut};
        def.params = {
            Float("hue", "色相", 0.5f, 0.0f, 1.0f, "0.5 で変化なし。"),
            Float("saturation", "彩度", 0.5f, 0.0f, 1.0f, "0.5 で変化なし。"),
            Float("lightness", "明度", 0.5f, 0.0f, 1.0f, "0.5 で変化なし。"),
        };
        def.tooltip = "色相・彩度・明度をずらす。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "color.grayscale";
        def.label = "Grayscale";
        def.category = NodeCategory::Color;
        def.shader = L"material/color_grayscale.hlsl";
        def.inputs = {{"In", "入力", PinType::Color}};
        def.outputs = {grayOut};
        def.params = {Enum("channel", "取り出し方", 0,
                           {"輝度", "R", "G", "B", "A", "平均"})};
        def.tooltip = "カラーをグレースケールにする。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "color.channel_split";
        def.label = "Channel Split";
        def.category = NodeCategory::Color;
        def.shader = L"material/color_channel_split.hlsl";
        def.inputs = {{"In", "入力", PinType::Color}};
        def.outputs = {{"R", "R", PinType::Gray}, {"G", "G", PinType::Gray},
                       {"B", "B", PinType::Gray}, {"A", "A", PinType::Gray}};
        def.tooltip = "カラーを 4 つのグレースケールに分ける。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "color.channel_merge";
        def.label = "Channel Merge";
        def.category = NodeCategory::Color;
        def.shader = L"material/color_channel_merge.hlsl";
        def.inputs = {{"R", "R", PinType::Gray}, {"G", "G", PinType::Gray},
                      {"B", "B", PinType::Gray}, {"A", "A", PinType::Gray}};
        def.outputs = {colorOut};
        def.tooltip = "4 つのグレースケールを 1 つのカラーにまとめる。繋がっていない A は 1。";
        defs.push_back(def);
    }

    // --- 導出 ---------------------------------------------------------------
    {
        NodeDef def;
        def.type = "derive.normal";
        def.label = "Height to Normal";
        def.category = NodeCategory::Derive;
        def.shader = L"material/derive_normal.hlsl";
        def.inputs = {{"In", "高さ", PinType::Gray}};
        def.outputs = {colorOut};
        def.params = {
            Float("intensity", "強さ", 0.05f, 0.0f, 1.0f,
                  "高さ 1 が UV の何倍の高さに当たるか。"),
            Enum("format", "形式", 0, {"DirectX", "OpenGL"},
                 "DirectX は緑が下向き（Unreal）、OpenGL は緑が上向き（Unity / glTF）。"),
        };
        def.tooltip = "高さからタンジェント空間の法線を作る（Sobel）。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "derive.ao";
        def.label = "Height to AO";
        def.category = NodeCategory::Derive;
        def.shader = L"material/derive_ao.hlsl";
        def.inputs = {{"In", "高さ", PinType::Gray}};
        def.outputs = {grayOut};
        def.params = {
            Float("heightScale", "高さ", 0.05f, 0.0f, 1.0f,
                  "高さ 1 が UV の何倍の高さに当たるか。"),
            Float("radius", "半径", 0.05f, 0.001f, 0.25f, "遮蔽を探す距離（UV 単位）。"),
        };
        def.tooltip = "高さから水平線ベースの AO を作る。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "derive.curvature";
        def.label = "Curvature";
        def.category = NodeCategory::Derive;
        def.shader = L"material/derive_curvature.hlsl";
        def.inputs = {{"In", "法線", PinType::Color}};
        def.outputs = {grayOut};
        def.params = {
            Float("intensity", "強さ", 1.0f, 0.0f, 10.0f),
            Float("width", "幅", 0.002f, 0.0005f, 0.02f, "曲がりを見る幅（UV 単位）。"),
            Enum("format", "法線の形式", 0, {"DirectX", "OpenGL"}),
        };
        def.tooltip = "法線から曲率を作る。0.5 が平ら、明るいほど凸、暗いほど凹。";
        defs.push_back(def);
    }

    {
        NodeDef def;
        def.type = "derive.normal_blend";
        def.label = "Normal Blend";
        def.category = NodeCategory::Derive;
        def.shader = L"material/derive_normal_blend.hlsl";
        def.inputs = {{"Base", "ベース", PinType::Color},
                      {"Detail", "ディテール", PinType::Color},
                      {"Mask", "マスク", PinType::Gray}};
        def.outputs = {colorOut};
        def.params = {
            Float("opacity", "強さ", 1.0f, 0.0f, 1.0f,
                  "ディテールを重ねる強さ。0 でベースのまま。"),
        };
        def.tooltip = "2 枚の法線を重ねる（Reoriented Normal Mapping）。ベースの凹凸の上に、ディテールの凹凸を載せる。"
                       "2 枚は同じ形式（DirectX か OpenGL）で揃えること。";
        defs.push_back(def);
    }
    {
        NodeDef def;
        def.type = "derive.normal_intensity";
        def.label = "Normal Intensity";
        def.category = NodeCategory::Derive;
        def.shader = L"material/derive_normal_intensity.hlsl";
        def.inputs = {{"In", "法線", PinType::Color}};
        def.outputs = {colorOut};
        def.params = {
            Float("intensity", "強さ", 1.0f, 0.0f, 4.0f,
                  "凹凸の強さの倍率。1 で変化なし、0 で平ら。"),
        };
        def.tooltip = "法線マップの凹凸の強さを変える。";
        defs.push_back(def);
    }

    // --- 入出力 -------------------------------------------------------------
    {
        NodeDef def;
        def.type = "io.image";
        def.label = "Image";
        def.category = NodeCategory::Io;
        def.shader = L"material/io_image.hlsl";
        def.outputs = {colorOut, {"Alpha", "アルファ", PinType::Gray}};
        def.params = {
            File("file", "ファイル",
                 "画像ファイル（PNG / JPG / TGA / BMP）。グラフを保存したフォルダの中にあれば、相対パスで覚える。"),
            Int("tiling", "タイル", 1, 1, 16, "画像を繰り返す数。"),
            Bool("keepAspect", "縦横比を保つ", false,
                 "入れると、画像の縦横比を保って中央に置く（余白は黒、アルファ 0）。切ると、出力全体に引き伸ばす。"),
        };
        def.tooltip = "画像ファイルを読み込む。路面標示やロゴのような、手続きで作りにくい形のマスクに使う。"
                       "色は表示色（sRGB の値）のまま扱う。";
        defs.push_back(def);
    }
    {
        // 入力ピンの並びは MaterialChannel と揃えること。名前は Megascans のマップ名に合わせる。
        NodeDef def;
        def.type = kMaterialNodeType;
        def.label = "Material Output";
        def.category = NodeCategory::Io;
        def.shader = L"material/io_material.hlsl";
        def.inputs = {
            {"Albedo", "Albedo", PinType::Color},
            {"Normal", "Normal", PinType::Color},
            {"Roughness", "Roughness", PinType::Gray},
            {"Metalness", "Metalness", PinType::Gray},
            {"AO", "AO", PinType::Gray},
            {"Displacement", "Displacement", PinType::Gray},
            {"Opacity", "Opacity", PinType::Gray},
        };
        def.outputs = {colorOut};
        def.hideOutputs = true;
        def.params = {Enum("normalFormat", "法線の形式", 0, {"DirectX", "OpenGL"},
                           "Normal に繋いだ法線マップの向き。DirectX は緑が下向き（Unreal）、OpenGL は緑が上向き（Unity / glTF）。3D ビューはこれに従って読む。")};
        def.tooltip = "マテリアルの出力。マップの名前は Megascans に合わせてある。繋いだものが 3D ビューに出る。繋いでいない入力は既定値（Albedo 0.5、Roughness 0.5、Metalness 0、AO 1、Opacity 1、法線は平ら）。";
        defs.push_back(def);
    }

    return defs;
}

}  // namespace

const std::vector<NodeDef>& AllNodeDefs() {
    static const std::vector<NodeDef> defs = BuildDefs();
    return defs;
}

}  // namespace tg::material
