#include "building/Graph.h"

#include "building/ParamHelpers.h"
#include "building/Surface.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <unordered_set>

namespace tg::building {
namespace {

std::vector<NodeDef> BuildNodeDefs() {
    std::vector<NodeDef> defs;

    defs.push_back(NodeDef{
        "lot.rect", "敷地（矩形）", "敷地",
        {},
        {{"shapes", "敷地"}},
        {FloatParam("width", "幅", 20.0f, 1.0f, 300.0f, "正面から見た幅（m）"),
         FloatParam("depth", "奥行き", 15.0f, 1.0f, 300.0f, "正面から奥への長さ（m）")},
        false,
        "原点を中心にした、地面の上の矩形。正面は +Z。"});

    defs.push_back(NodeDef{
        "lot.polygon", "敷地（多角形）", "敷地",
        {},
        {{"shapes", "敷地"}},
        {TextParam("points", "頂点", "-10,7.5 10,7.5 6,-7.5 -10,-7.5",
                   "頂点の並び。「x,z」を空白で区切る（m）。+Z が正面。向きは時計回りでも反時計回りでもよい")},
        false,
        "頂点を結んだ多角形の敷地。台形や L 字など。押し出して「面に分ける」と、辺ごとに 1 枚の壁になる。"});

    defs.push_back(NodeDef{
        "lot.oval", "敷地（楕円・長円）", "敷地",
        {},
        {{"shapes", "敷地"}},
        {FloatParam("width", "幅", 60.0f, 1.0f, 600.0f, "正面から見た幅（m）"),
         FloatParam("depth", "奥行き", 40.0f, 1.0f, 600.0f, "正面から奥への長さ（m）"),
         FloatParam("squareness", "角ばり", 2.0f, 2.0f, 12.0f, "2 で楕円。大きいほど、角の丸い長方形に近づく"),
         IntParam("segments", "分割数", 64, 8, 256, "周を何本の辺で表すか。辺の長さはほぼ揃う")},
        false,
        "原点を中心にした楕円か、角の丸い長方形。多角形の敷地と同じように使える。"});

    defs.push_back(NodeDef{
        "lot.curve", "敷地（曲線）", "敷地",
        {},
        {{"shapes", "敷地"}},
        {TextParam("points", "通る点", "-20,12 20,12 26,-4 6,-14 -22,-10",
                   "曲線が通る点の並び。「x,z」を空白で区切る（m）。+Z が正面"),
         IntParam("segments", "分割数", 8, 1, 32, "点と点の間を何本の辺で表すか")},
        false,
        "点をなめらかに通る、閉じた曲線の敷地。多角形の敷地と同じように使える。"});

    AppendSurfaceNodeDefs(defs);

    defs.push_back(NodeDef{
        "shape.extrude", "押し出し", "形状",
        {{"shapes", "面"}},
        {{"shapes", "立体"}},
        {FloatParam("height", "高さ", 30.0f, 0.1f, 600.0f, "面の向きへ押し出す長さ（m）"),
         FloatParam("variation", "ばらつき", 0.0f, 0.0f, 300.0f, "シードごとに高さを ± この値の範囲で変える（m）")},
        true,
        "面を、面の向きへ押し出して立体にする。"});

    defs.push_back(NodeDef{
        "shape.sweep", "断面を沿わせる", "形状",
        {{"shapes", "輪郭の面"}},
        {{"shapes", "すべて"}, {"up", "上向き"}, {"side", "横向き"}, {"down", "下向き"}},
        {TextParam("profile", "断面", "0,0 2,0 2,3 0,3",
                   "断面の点の並び。「外への距離,高さ」を空白で区切る（m）。輪郭の線が 0,0。内側はマイナス"),
         EnumParam("closed", "断面の形", 0, {"閉じた形", "線"}, "閉じた形: 中身の詰まった立体。線: 厚みの無い面で、点の並ぶ向きの右側が表"),
         FloatParam("start", "始まり", 0.0f, 0.0f, 1.0f, "沿わせる範囲の始まり（一周が 1）。正面の側から、上から見て反時計回り"),
         FloatParam("end", "終わり", 1.0f, 0.0f, 1.0f, "沿わせる範囲の終わり（一周が 1）")},
        false,
        "断面を、面の輪郭に沿って一周させて立体にする。客席、庇、屋根の輪、塀など。面の番号は断面の辺の番号なので、「並びで選ぶ」で辺を選べる。"});

    defs.push_back(NodeDef{
        "shape.along", "輪郭に並べる", "形状",
        {{"shapes", "輪郭の面"}},
        {{"shapes", "面"}},
        {FloatParam("spacing", "間隔", 4.0f, 0.1f, 200.0f, "輪郭に沿った間隔の目安（m）。一周がきっちり割れるように少し変える"),
         FloatParam("offset", "外へずらす", 0.0f, -300.0f, 300.0f, "輪郭から外へ離す距離（m）。マイナスで内側"),
         FloatParam("lift", "高さ", 0.0f, -100.0f, 300.0f, "輪郭の面から持ち上げる距離（m）"),
         EnumParam("direction", "向き", 0, {"外を向いて立つ", "内へ伸びる", "外へ伸びる"},
                   "立つ: 柱や縦格子。伸びる: 上を向いた細長い面で、梁や屋根の骨組み"),
         FloatParam("width", "幅", 0.5f, 0.01f, 100.0f, "輪郭に沿った幅（m）"),
         FloatParam("length", "長さ", 3.0f, 0.01f, 300.0f, "立つ向きなら高さ、伸びる向きなら伸びる長さ（m）"),
         FloatParam("tilt", "傾き", 0.0f, -80.0f, 80.0f, "伸びた先を持ち上げる角度（度）。立つ向きでは、上端を外へ倒す"),
         FloatParam("start", "始まり", 0.0f, 0.0f, 1.0f, "並べる範囲の始まり（一周が 1）"),
         FloatParam("end", "終わり", 1.0f, 0.0f, 1.0f, "並べる範囲の終わり（一周が 1）")},
        false,
        "面の輪郭に沿って、同じ大きさの面を等間隔に並べる。続けて「箱を置く」や「部品を置く」を繋ぐと、柱・縦格子・梁になる。"});

    defs.push_back(NodeDef{
        "shape.faces", "面に分ける", "形状",
        {{"shapes", "立体"}},
        {{"sides", "側面"}, {"top", "上面"}},
        {},
        false,
        "立体を側面と上面に分ける。側面には front / back / left / right のタグが付く。"
        "多角形の柱は辺ごとに 1 枚の壁になり、タグは壁の向きにいちばん近いものが付く。"});

    defs.push_back(NodeDef{
        "shape.split", "分割", "形状",
        {{"shapes", "形状"}},
        {{"all", "すべて"}, {"first", "先頭"}, {"middle", "中間"}, {"last", "末尾"}},
        {EnumParam("axis", "向き", 1, {"X（横）", "Y（縦）", "Z（立体の高さ）"}),
         EnumParam("mode", "方法", 0, {"繰り返す", "先頭を切り出す", "末尾を切り出す"},
                   "繰り返す: 大きさに近い等分。切り出す: 端から大きさぶんを 1 つ取り、残りを「中間」へ出す"),
         FloatParam("size", "大きさ", 3.4f, 0.1f, 100.0f, "1 区画の大きさ（m）")},
        false,
        "形状を 1 方向に割る。階（縦）やスパン（横）を作る。"});

    defs.push_back(NodeDef{
        "shape.inset", "内側を切り出す", "形状",
        {{"shapes", "面"}},
        {{"inner", "内側"}, {"frame", "枠"}},
        {FloatParam("side", "左右", 0.5f, 0.0f, 50.0f, "左右の余白（m）"),
         FloatParam("top", "上", 0.6f, 0.0f, 50.0f, "上の余白（m）"),
         FloatParam("bottom", "下", 0.9f, 0.0f, 50.0f, "下の余白（m）")},
        false,
        "面を、余白を残した内側と、まわりの枠に分ける。窓や屋上の立ち上がりを作る。"
        "多角形の面では「左右」の値を全周に使う。"});

    defs.push_back(NodeDef{
        "shape.push", "面を動かす", "形状",
        {{"shapes", "面"}},
        {{"face", "面"}, {"sides", "側面"}},
        {FloatParam("depth", "距離", -0.2f, -50.0f, 50.0f, "面の向きへ動かす距離（m）。負でへこませる")},
        false,
        "面を前後へ動かし、できた段差を側面で埋める。"});

    defs.push_back(NodeDef{
        "shape.select", "タグで選ぶ", "形状",
        {{"shapes", "形状"}},
        {{"match", "一致"}, {"rest", "それ以外"}},
        {TextParam("tag", "タグ", "front", "このタグを持つ形状を「一致」へ出す")},
        false,
        "タグで形状を振り分ける。"});

    defs.push_back(NodeDef{
        "shape.tag", "タグを付ける", "形状",
        {{"shapes", "形状"}},
        {{"shapes", "形状"}},
        {TextParam("tag", "タグ", "wall", "形状に付けるタグ")},
        false,
        "形状のタグを書き換える。あとで「タグで選ぶ」で振り分けられる。"});

    defs.push_back(NodeDef{
        "shape.merge", "合わせる", "形状",
        {{"shapes", "形状"}},
        {{"shapes", "形状"}},
        {},
        false,
        "届いた形状を 1 つの出力に合わせる。形は変えない。たくさんのリンクを 1 本にまとめて、グラフを読みやすくする。"});

    defs.push_back(NodeDef{
        "shape.pattern", "並びで選ぶ", "形状",
        {{"shapes", "形状"}},
        {{"match", "一致"}, {"rest", "それ以外"}},
        {IntParam("period", "周期", 2, 1, 64, "何個ごとに繰り返すか"),
         IntParam("index", "何番目", 0, 0, 63, "周期の中で選ぶ番号（0 から）"),
         EnumParam("from", "数え方", 0, {"先頭から", "末尾から"}, "末尾から: 最後の区画を 0 番として数える")},
        false,
        "直前の「分割」での番号で振り分ける。1 つおきの窓、住戸ごとの扉、最上階だけ、などに使う。"});

    defs.push_back(NodeDef{
        "shape.random", "割合で選ぶ", "形状",
        {{"shapes", "形状"}},
        {{"match", "一致"}, {"rest", "それ以外"}},
        {FloatParam("ratio", "割合", 0.5f, 0.0f, 1.0f, "「一致」へ出す形状の割合")},
        true,
        "シードから決めた乱数で形状を振り分ける。室外機のある・なし、閉じたカーテンなどに使う。"});

    defs.push_back(NodeDef{
        "shape.box", "箱を置く", "形状",
        {{"shapes", "面"}},
        {{"shapes", "箱"}},
        {FloatParam("width", "幅", 4.0f, 0.0f, 300.0f, "面の横（X）の大きさ（m）。0 で面いっぱい"),
         FloatParam("height", "縦", 3.0f, 0.0f, 300.0f, "面の縦（Y）の大きさ（m）。0 で面いっぱい"),
         FloatParam("depth", "出幅", 2.8f, 0.01f, 300.0f, "面の向きへの厚み（m）。屋上では高さになる"),
         EnumParam("alignX", "横の寄せ", 1, {"左", "中央", "右"}),
         EnumParam("alignY", "縦の寄せ", 1, {"下（手前）", "中央", "上（奥）"}),
         FloatParam("offsetX", "横のずれ", 0.0f, -300.0f, 300.0f, "寄せた位置からのずれ（m）"),
         FloatParam("offsetY", "縦のずれ", 0.0f, -300.0f, 300.0f, "寄せた位置からのずれ（m）"),
         EnumParam("shape", "形", 0, {"箱", "円柱", "ドーム", "球"},
                   "円柱: 幅と縦を直径にした円柱。水槽、冷却塔、煙突 / ドーム: 出幅を高さにした半球。タンクの屋根 / 球: 球形のタンク"),
         FloatParam("taper", "先細り", 0.0f, 0.0f, 1.0f,
                    "先（面から遠い側）を細くする割合。0 でまっすぐ、1 で尖る。煙突、サイロの円錐の屋根、ホッパー。箱と円柱で使う"),
         EnumParam("axis", "軸", 0, {"面の向き", "横（X）", "縦（Y）"},
                   "円柱の軸と先細りの向き。横・縦にすると、面の上に寝かせた形になる。横置きのタンク、配管")},
        false,
        "面の上に箱（立体）を置く。屋上の塔屋や高架水槽、壁の庇・階段室・室外機などに使う。"});

    defs.push_back(NodeDef{
        "shape.scatter", "ばらまいて置く", "形状",
        {{"shapes", "面"}, {"avoid", "避ける形状"}},
        {{"shapes", "箱"}},
        {IntParam("count", "個数", 6, 0, 500, "面 1 つに置く数。場所が足りなければ、置けるぶんだけ置く"),
         FloatParam("width", "幅", 1.0f, 0.05f, 100.0f, "面の横（X）の大きさ（m）"),
         FloatParam("length", "奥行き", 0.8f, 0.05f, 100.0f, "面の縦（Y）の大きさ（m）"),
         FloatParam("height", "高さ", 0.9f, 0.05f, 100.0f, "面の向きへの大きさ（m）"),
         FloatParam("variation", "大きさのばらつき", 0.2f, 0.0f, 0.95f, "1 つごとに大きさを ± この割合で変える"),
         FloatParam("margin", "縁からの距離", 0.6f, 0.0f, 100.0f, "面の端に置かない幅（m）"),
         FloatParam("gap", "間隔", 0.4f, 0.0f, 100.0f, "箱どうし、避ける形状との間に空ける距離（m）"),
         EnumParam("direction", "向き", 0, {"揃える", "縦横を混ぜる"}, "縦横を混ぜる: 半分ほどを 90 度回して置く"),
         EnumParam("shape", "形", 0, {"箱", "円柱", "ドーム", "球"}),
         FloatParam("taper", "先細り", 0.0f, 0.0f, 1.0f, "先を細くする割合。0 でまっすぐ、1 で尖る。箱と円柱で使う")},
        true,
        "面の上に、重ならないよう複数の箱をシードで決めた場所へ置く。屋上の室外機、換気塔、機械類に使う。"
        "「避ける形状」に塔屋などを繋ぐと、その上には置かない。"});

    defs.push_back(NodeDef{
        "part.balcony", "バルコニー", "部品",
        {{"shapes", "壁の面"}},
        {{"wall", "壁"}, {"slab", "床"}, {"rail", "手すり"}, {"divider", "隔て板"}},
        {FloatParam("depth", "出幅", 1.4f, 0.2f, 10.0f, "壁からの張り出し（m）"),
         FloatParam("slab", "床の厚み", 0.18f, 0.02f, 2.0f, "床スラブの厚み（m）"),
         FloatParam("railHeight", "手すりの高さ", 1.1f, 0.0f, 3.0f, "床の上面からの高さ（m）。0 で手すりなし"),
         EnumParam("railType", "手すりの種類", 0, {"パネル", "縦格子"}),
         FloatParam("pitch", "格子の間隔", 0.3f, 0.08f, 2.0f, "縦格子の桟の間隔（m）"),
         FloatParam("divider", "隔て板の間隔", 0.0f, 0.0f, 100.0f, "住戸の幅（m）。この間隔に近い等分で隔て板を立てる。0 で立てない"),
         FloatParam("inset", "左右の空き", 0.0f, 0.0f, 50.0f, "壁の端からバルコニーの端までの距離（m）"),
         EnumParam("corner", "角", 0, {"延ばさない", "右へ延ばす"},
                   "右へ延ばす: 右端を出幅ぶん延ばして建物の角を回り込む。四周の面に付けると、隣どうしが繋がって一周する")},
        false,
        "壁の面（ふつうは 1 階ぶん）の下端に、床・手すり・隔て板を付ける。出幅を変えれば開放廊下にもなる。"
        "「壁」には入力の面がそのまま出るので、続けて窓や扉に割る。"});

    defs.push_back(NodeDef{
        "part.railing", "手すり・柵", "部品",
        {{"shapes", "面"}},
        {{"rail", "手すり"}},
        {FloatParam("height", "高さ", 1.1f, 0.05f, 10.0f, "面からの高さ（m）"),
         EnumParam("type", "種類", 1, {"パネル", "縦格子"}),
         FloatParam("pitch", "格子の間隔", 0.3f, 0.08f, 2.0f, "縦格子の桟の間隔（m）"),
         EnumParam("edges", "辺", 0, {"全周", "手前と左右", "手前のみ"}, "手前は面の Y = 0 の辺（敷地では正面側）"),
         FloatParam("inset", "端からの距離", 0.0f, 0.0f, 50.0f, "面の端から内側へ寄せる距離（m）")},
        false,
        "面の縁に沿って手すりや柵を立てる。屋上の柵、踊り場の手すりに使う。"});

    defs.push_back(NodeDef{
        "part.stairs", "階段", "部品",
        {{"shapes", "立体"}},
        {{"steps", "段"}, {"landing", "踊り場"}},
        {EnumParam("type", "種類", 1, {"直進", "折り返し"}, "折り返し: 1 階ぶんを 2 つに分けて往復する"),
         EnumParam("up", "上の向き", 0, {"Z（敷地から押し出した立体）", "Y（壁に置いた箱）"},
                   "立体のどの軸を上とみなすか。段は X の向きへ進む"),
         FloatParam("rise", "蹴上げ", 0.2f, 0.05f, 1.0f, "1 段の高さ（m）。これに近い等分にする"),
         FloatParam("floorHeight", "階高", 3.0f, 1.0f, 20.0f, "折り返しの 1 往復で上る高さ（m）"),
         FloatParam("thickness", "踏板の厚み", 0.06f, 0.01f, 1.0f, "踏板と踊り場の厚み（m）"),
         EnumParam("solid", "段の下", 0, {"空ける", "埋める"}, "埋める: 段の下をふさいで、かたまりの階段にする")},
        false,
        "立体の中に階段を作る。アパートの外階段、マンションの避難階段に使う。"});

    defs.push_back(NodeDef{
        "part.asset", "部品を置く", "部品",
        {{"shapes", "面"}},
        {{"parts", "部品"}},
        {TextParam("asset", "アセット", "", "置く建物か樹木のアセットの ID。形状は複製せず、同じ部品のメッシュを共有して描く"),
         EnumParam("up", "上の向き", 0, {"面の向き（屋上に置く）", "面の縦（壁に付ける）"},
                   "屋上に置く: 部品の上が面の向き、正面が手前。壁に付ける: 部品の正面が壁の外、原点が壁の面"),
         EnumParam("alignX", "横の寄せ", 1, {"左", "中央", "右"}),
         EnumParam("alignY", "縦の寄せ", 1, {"下（手前）", "中央", "上（奥）"}),
         FloatParam("offsetX", "横のずれ", 0.0f, -300.0f, 300.0f, "寄せた位置からのずれ（m）"),
         FloatParam("offsetY", "縦のずれ", 0.0f, -300.0f, 300.0f, "寄せた位置からのずれ（m）"),
         FloatParam("rotation", "回転", 0.0f, -180.0f, 180.0f, "部品の上の軸まわりの回転（度）"),
         FloatParam("scale", "倍率", 1.0f, 0.05f, 20.0f, "部品の大きさに掛ける値"),
         IntParam("countX", "横の数", 1, 1, 200), FloatParam("pitchX", "横の間隔", 1.0f, 0.05f, 100.0f, "並べる間隔（m）"),
         IntParam("countY", "縦の数", 1, 1, 200), FloatParam("pitchY", "縦の間隔", 1.0f, 0.05f, 100.0f, "並べる間隔（m）"),
         IntParam("variant", "変種", 0, 0, 16, "樹木の形の番号。0 で、場所ごとに違う形にする（隣り合う木は同じ形にならない）"),
         FloatParam("rotationVariation", "回転のばらつき", 0.0f, 0.0f, 180.0f, "1 つずつ向きを変える幅（±度）。180 で、すべての向き"),
         FloatParam("scaleVariation", "倍率のばらつき", 0.0f, 0.0f, 0.5f, "1 つずつ大きさを変える幅（±の割合）")},
        true,
        "別の建物アセットを部品として面の上に置く。室外機や水槽など、何度も使う設備に使う。"
        "並べると、寄せとずれで決めた場所を中心に格子状に置く。"});

    defs.push_back(NodeDef{
        "roof.pitched", "勾配屋根", "屋根",
        {{"shapes", "上面"}},
        {{"roof", "屋根"}, {"gable", "妻壁"}},
        {EnumParam("type", "種類", 0, {"切妻", "寄棟", "片流れ"}),
         FloatParam("height", "高さ", 2.0f, 0.05f, 50.0f, "軒から棟までの高さ（m）"),
         FloatParam("overhang", "軒の出", 0.4f, 0.0f, 5.0f, "壁から外へ張り出す長さ（m）"),
         EnumParam("direction", "棟の向き", 0, {"X（横）", "Y（奥行き）"}, "切妻と片流れで、棟が延びる向き")},
        false,
        "上面に勾配屋根を載せる。屋根の面は三角形や台形になるので、その先では割れない。"});

    defs.push_back(NodeDef{
        "mat.set", "マテリアル", "仕上げ",
        {{"shapes", "形状"}},
        {{"shapes", "形状"}},
        {TextParam("material", "マテリアル", "wall", "プロジェクトのマテリアルの ID"),
         TextParam("alt", "もう 1 つ", "", "一部の形状に使う別のマテリアルの ID（空なら使わない）"),
         FloatParam("ratio", "割合", 0.0f, 0.0f, 1.0f, "「もう 1 つ」を使う形状の割合")},
        true,
        "形状にマテリアルを割り当てる。割合を入れると、形状ごとに 2 つのマテリアルを振り分ける（明かりの点いた窓など）。"});

    defs.push_back(NodeDef{
        "uv.project", "UV 投影", "UV",
        {{"shapes", "形状"}},
        {{"shapes", "形状"}},
        {EnumParam("mode", "方法", 0, {"連続（メートル）", "面ごと（メートル）", "面に合わせる（0〜1）"},
                   "連続: 割った面どうしで模様が続く。面ごと: 面の左上を原点にする。面に合わせる: 1 枚の絵を面いっぱいに貼る"),
         FloatParam("scaleU", "U の倍率", 1.0f, 0.01f, 100.0f, "UV に掛ける値。大きいほど模様が細かくなる"),
         FloatParam("scaleV", "V の倍率", 1.0f, 0.01f, 100.0f, "UV に掛ける値。大きいほど模様が細かくなる"),
         FloatParam("offsetU", "U のずれ", 0.0f, -100.0f, 100.0f),
         FloatParam("offsetV", "V のずれ", 0.0f, -100.0f, 100.0f),
         EnumParam("rotate", "回転", 0, {"0°", "90°"})},
        false,
        "テクスチャを貼るための UV の付け方を決める。繰り返しの模様は「連続」、窓や扉の絵は「面に合わせる」を使う。"});

    defs.push_back(NodeDef{
        "uv.atlas", "UV 展開（ベイク用）", "UV",
        {{"shapes", "形状"}},
        {{"shapes", "形状"}},
        {FloatParam("density", "テクセル密度", 16.0f, 0.5f, 512.0f, "1 m あたりのピクセル数。入りきらないときは自動で下げる"),
         EnumParam("fit", "大きさ", 0, {"密度を保つ", "いっぱいに広げる"},
                   "密度を保つ: 建物どうしで細かさが揃う。いっぱいに広げる: 入るかぎり密度を上げて、テクスチャを使い切る"),
         EnumParam("resolution", "解像度", 1, {"512", "1024", "2048", "4096"}, "ベイク先のテクスチャの 1 辺"),
         IntParam("padding", "余白", 2, 0, 32, "面と面の間のピクセル数（にじみ止め）"),
         EnumParam("share", "重ね方", 0, {"重ねない", "同じ大きさの面を重ねる"},
                   "重ねる: マテリアルと大きさが同じ面に同じ場所を使い、解像度を節約する。面ごとに違う結果（影、汚れ）を焼くときは重ねない")},
        false,
        "面を 1 枚のテクスチャに重ならないよう並べ、ベイク用の UV（2 つ目の UV）を作る。"
        "立体は 6 面に開く。これより後ろで形を変えると割り付けが外れるので、出力の直前に置く。"});

    defs.push_back(NodeDef{
        kOutputNodeType, "建物の出力", "出力",
        {{"shapes", "形状"}},
        {},
        {},
        false,
        "ここへ届いた形状が建物のメッシュになる。"});

    return defs;
}

int FindByName(const std::vector<PinDef>& pins, std::string_view name) {
    for (size_t i = 0; i < pins.size(); ++i) {
        if (name == pins[i].name) return static_cast<int>(i);
    }
    return -1;
}

void MixBytes(uint64_t& hash, const void* data, size_t size) {
    const auto* bytes = static_cast<const unsigned char*>(data);
    for (size_t i = 0; i < size; ++i) hash = (hash ^ bytes[i]) * 1099511628211ull;
}

template <typename T>
void Mix(uint64_t& hash, const T& value) {
    MixBytes(hash, &value, sizeof(value));
}

void RemoveEmptyGroups(Graph& graph) {
    std::erase_if(graph.groups, [&graph](const NodeGroup& group) {
        return std::none_of(graph.nodes.begin(), graph.nodes.end(), [&group](const Node& node) { return node.group == group.id; });
    });
}

void MixString(uint64_t& hash, std::string_view text) {
    MixBytes(hash, text.data(), text.size());
    const char end = 0;
    MixBytes(hash, &end, 1);
}

}  // namespace

int NodeDef::FindInput(std::string_view name) const {
    return FindByName(inputs, name);
}

int NodeDef::FindOutput(std::string_view name) const {
    return FindByName(outputs, name);
}

int NodeDef::FindParam(std::string_view name) const {
    for (size_t i = 0; i < params.size(); ++i) {
        if (name == params[i].name) return static_cast<int>(i);
    }
    return -1;
}

std::vector<Point2> ParsePoints(std::string_view text) {
    std::vector<Point2> points;
    const std::string buffer(text);
    const char* cursor = buffer.c_str();
    while (*cursor != '\0') {
        // 区切り（空白、セミコロン）を飛ばす。
        while (*cursor == ' ' || *cursor == '\t' || *cursor == '\n' || *cursor == '\r' || *cursor == ';') ++cursor;
        if (*cursor == '\0') break;
        char* end = nullptr;
        const float x = std::strtof(cursor, &end);
        if (end != cursor && *end == ',') {
            const char* second = end + 1;
            const float z = std::strtof(second, &end);
            if (end != second) {
                points.push_back(Point2{x, z});
                cursor = end;
                continue;
            }
        }
        // 読めない項目は、次の区切りまで飛ばす。
        while (*cursor != '\0' && *cursor != ' ' && *cursor != '\t' && *cursor != '\n' && *cursor != '\r' && *cursor != ';') ++cursor;
    }
    return points;
}

std::string FormatPoints(const std::vector<Point2>& points) {
    std::string text;
    for (const Point2& point : points) {
        char item[64] = {};
        std::snprintf(item, sizeof(item), "%s%g,%g", text.empty() ? "" : " ", point.x, point.z);
        text += item;
    }
    return text;
}

const std::vector<NodeDef>& AllNodeDefs() {
    static const std::vector<NodeDef> defs = BuildNodeDefs();
    return defs;
}

const NodeDef* FindNodeDef(std::string_view type) {
    for (const NodeDef& def : AllNodeDefs()) {
        if (type == def.type) return &def;
    }
    return nullptr;
}

Node* Graph::FindNode(uint64_t id) {
    for (Node& node : nodes) {
        if (node.id == id) return &node;
    }
    return nullptr;
}

const Node* Graph::FindNode(uint64_t id) const {
    for (const Node& node : nodes) {
        if (node.id == id) return &node;
    }
    return nullptr;
}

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

void Graph::RemoveNode(uint64_t id) {
    std::erase_if(links, [id](const Link& link) { return link.fromNode == id || link.toNode == id; });
    std::erase_if(nodes, [id](const Node& node) { return node.id == id; });
    RemoveEmptyGroups(*this);
}

NodeGroup* Graph::FindGroup(uint64_t id) {
    for (NodeGroup& group : groups) {
        if (group.id == id) return &group;
    }
    return nullptr;
}

const NodeGroup* Graph::FindGroup(uint64_t id) const {
    for (const NodeGroup& group : groups) {
        if (group.id == id) return &group;
    }
    return nullptr;
}

uint64_t Graph::AddGroup(std::string_view groupName, const std::vector<uint64_t>& members) {
    const bool any = std::any_of(members.begin(), members.end(), [this](uint64_t id) { return FindNode(id) != nullptr; });
    if (!any) return 0;
    const uint64_t id = nextId++;
    groups.push_back(NodeGroup{id, std::string(groupName), false});
    for (const uint64_t member : members) {
        if (Node* node = FindNode(member)) node->group = id;
    }
    RemoveEmptyGroups(*this);
    return id;
}

void Graph::SetNodeGroup(uint64_t node, uint64_t group) {
    Node* target = FindNode(node);
    if (target == nullptr || (group != 0 && FindGroup(group) == nullptr)) return;
    target->group = group;
    RemoveEmptyGroups(*this);
}

void Graph::RemoveGroup(uint64_t id) {
    for (Node& node : nodes) {
        if (node.group == id) node.group = 0;
    }
    std::erase_if(groups, [id](const NodeGroup& group) { return group.id == id; });
}

bool Graph::CanLink(uint64_t fromNode, int fromPin, uint64_t toNode, int toPin) const {
    if (fromNode == toNode) return false;
    const Node* from = FindNode(fromNode);
    const Node* to = FindNode(toNode);
    if (from == nullptr || to == nullptr) return false;
    if (fromPin < 0 || fromPin >= static_cast<int>(from->def->outputs.size())) return false;
    if (toPin < 0 || toPin >= static_cast<int>(to->def->inputs.size())) return false;
    for (const Link& link : links) {
        if (link.fromNode == fromNode && link.fromPin == fromPin && link.toNode == toNode && link.toPin == toPin) {
            return false;
        }
    }
    // 循環の検出: to から下流へ辿って from に着くなら張れない。
    std::vector<uint64_t> stack{toNode};
    std::unordered_set<uint64_t> visited;
    while (!stack.empty()) {
        const uint64_t current = stack.back();
        stack.pop_back();
        if (current == fromNode) return false;
        if (!visited.insert(current).second) continue;
        for (const Link& link : links) {
            if (link.fromNode == current) stack.push_back(link.toNode);
        }
    }
    return true;
}

uint64_t Graph::AddLink(uint64_t fromNode, int fromPin, uint64_t toNode, int toPin) {
    if (!CanLink(fromNode, fromPin, toNode, toPin)) return 0;
    Link link;
    link.id = nextId++;
    link.fromNode = fromNode;
    link.fromPin = fromPin;
    link.toNode = toNode;
    link.toPin = toPin;
    links.push_back(link);
    return link.id;
}

void Graph::RemoveLink(uint64_t id) {
    std::erase_if(links, [id](const Link& link) { return link.id == id; });
}

std::vector<uint64_t> Graph::EvaluationOrder() const {
    std::unordered_map<uint64_t, int> pending;  // まだ評価していない上流の数
    for (const Node& node : nodes) pending[node.id] = 0;
    for (const Link& link : links) {
        if (pending.contains(link.fromNode) && pending.contains(link.toNode)) ++pending[link.toNode];
    }
    std::vector<uint64_t> order;
    order.reserve(nodes.size());
    // ノードの並び順を保ったまま、上流が済んだものから取り出す（結果を決定的にする）。
    std::vector<bool> done(nodes.size(), false);
    bool progressed = true;
    while (progressed) {
        progressed = false;
        for (size_t i = 0; i < nodes.size(); ++i) {
            if (done[i] || pending[nodes[i].id] != 0) continue;
            done[i] = true;
            progressed = true;
            order.push_back(nodes[i].id);
            for (const Link& link : links) {
                if (link.fromNode == nodes[i].id && pending.contains(link.toNode)) --pending[link.toNode];
            }
        }
    }
    return order;
}

const Node* Graph::FindOutputNode() const {
    for (const Node& node : nodes) {
        if (std::strcmp(node.def->type, kOutputNodeType) == 0) return &node;
    }
    return nullptr;
}

ParamValue* Graph::Param(Node& node, std::string_view name) {
    const int index = node.def->FindParam(name);
    return (index >= 0) ? &node.params[static_cast<size_t>(index)] : nullptr;
}

uint64_t Hash(const Graph& graph) {
    uint64_t hash = 1469598103934665603ull;
    Mix(hash, graph.seed);
    for (const Node& node : graph.nodes) {
        Mix(hash, node.id);
        MixString(hash, node.def->type);
        Mix(hash, node.seedOffset);
        for (const ParamValue& param : node.params) {
            Mix(hash, param.f);
            Mix(hash, param.i);
            MixString(hash, param.text);
        }
    }
    for (const Link& link : graph.links) {
        Mix(hash, link.fromNode);
        Mix(hash, link.fromPin);
        Mix(hash, link.toNode);
        Mix(hash, link.toPin);
    }
    return hash;
}

std::vector<std::string> ReferencedParts(const Graph& graph) {
    std::vector<std::string> ids;
    for (const Node& node : graph.nodes) {
        if (std::strcmp(node.def->type, "part.asset") != 0) continue;
        for (const char* name : {"asset", "endLeft", "endRight"}) {
            const int index = node.def->FindParam(name);
            if (index < 0) continue;
            const std::string& id = node.params[static_cast<size_t>(index)].text;
            if (!id.empty() && std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
        }
    }
    return ids;
}

Graph WithOutputFrom(const Graph& graph, uint64_t node, int pin) {
    Graph result = graph;
    const Node* source = result.FindNode(node);
    if (source == nullptr || pin < 0 || pin >= static_cast<int>(source->def->outputs.size())) return result;
    uint64_t output = 0;
    if (const Node* existing = result.FindOutputNode()) {
        output = existing->id;
    } else {
        output = result.AddNode(kOutputNodeType, 0.0f, 0.0f)->id;
    }
    std::erase_if(result.links, [output](const Link& link) { return link.toNode == output; });
    result.AddLink(node, pin, output, 0);
    return result;
}

Graph MakeDefaultGraph() {
    Graph graph;
    // ノードの幅（約 200）と高さ（ピン 4 行で約 130）に、リンクが通る隙間を足した間隔。
    const float dx = 320.0f;
    const float dy = 180.0f;
    auto add = [&](const char* type, float column, float row) { return graph.AddNode(type, column * dx, row * dy)->id; };
    auto setFloat = [&](uint64_t node, const char* name, float value) { Graph::Param(*graph.FindNode(node), name)->f = value; };
    auto setInt = [&](uint64_t node, const char* name, int value) { Graph::Param(*graph.FindNode(node), name)->i = value; };
    auto setText = [&](uint64_t node, const char* name, const char* value) {
        Graph::Param(*graph.FindNode(node), name)->text = value;
    };
    auto link = [&](uint64_t from, const char* output, uint64_t to) {
        graph.AddLink(from, graph.FindNode(from)->def->FindOutput(output), to, 0);
    };

    const uint64_t lot = add("lot.rect", 0, 1);
    const uint64_t extrude = add("shape.extrude", 1, 1);
    setFloat(extrude, "height", 28.0f);
    const uint64_t faces = add("shape.faces", 2, 1);

    // 壁: 1 階を切り出し、残りを階とスパンに割って窓をへこませる。
    const uint64_t ground = add("shape.split", 3, 0);
    setInt(ground, "mode", 1);
    setFloat(ground, "size", 4.5f);
    const uint64_t floors = add("shape.split", 4, 1);
    const uint64_t bays = add("shape.split", 5, 1);
    setInt(bays, "axis", 0);
    setFloat(bays, "size", 3.0f);
    const uint64_t window = add("shape.inset", 6, 1);
    const uint64_t recess = add("shape.push", 7, 1);

    // 1 階: 広い間口のガラス。
    const uint64_t groundBays = add("shape.split", 4, 0);
    setInt(groundBays, "axis", 0);
    setFloat(groundBays, "size", 5.0f);
    const uint64_t groundWindow = add("shape.inset", 5, 0);
    setFloat(groundWindow, "side", 0.4f);
    setFloat(groundWindow, "top", 0.9f);
    setFloat(groundWindow, "bottom", 0.0f);
    const uint64_t groundRecess = add("shape.push", 6, 0);
    setFloat(groundRecess, "depth", -0.4f);

    // 屋上: 立ち上がりを残して床を下げる。
    const uint64_t roofInset = add("shape.inset", 3, 2.4f);
    setFloat(roofInset, "side", 0.35f);
    setFloat(roofInset, "top", 0.35f);
    setFloat(roofInset, "bottom", 0.35f);
    const uint64_t roofPush = add("shape.push", 4, 2.4f);
    setFloat(roofPush, "depth", -0.6f);

    const uint64_t wall = add("mat.set", 8, 0.4f);
    setText(wall, "material", "wall");
    const uint64_t glass = add("mat.set", 8, 1.4f);
    setText(glass, "material", "window");
    setText(glass, "alt", "window_lit");
    setFloat(glass, "ratio", 0.35f);
    const uint64_t roof = add("mat.set", 8, 2.4f);
    setText(roof, "material", "roof");
    const uint64_t output = add(kOutputNodeType, 9, 1.4f);

    link(lot, "shapes", extrude);
    link(extrude, "shapes", faces);
    link(faces, "sides", ground);
    link(ground, "first", groundBays);
    link(ground, "middle", floors);
    link(floors, "all", bays);
    link(bays, "all", window);
    link(window, "inner", recess);
    link(window, "frame", wall);
    link(recess, "face", glass);
    link(recess, "sides", wall);
    link(groundBays, "all", groundWindow);
    link(groundWindow, "inner", groundRecess);
    link(groundWindow, "frame", wall);
    link(groundRecess, "face", glass);
    link(groundRecess, "sides", wall);
    link(faces, "top", roofInset);
    link(roofInset, "inner", roofPush);
    link(roofInset, "frame", wall);
    link(roofPush, "face", roof);
    link(roofPush, "sides", wall);
    link(wall, "shapes", output);
    link(glass, "shapes", output);
    link(roof, "shapes", output);
    return graph;
}

Graph MakeApartmentGraph() {
    Graph graph;
    graph.name = "マンション";
    const float dx = 320.0f;
    const float dy = 180.0f;
    auto add = [&](const char* type, float column, float row) { return graph.AddNode(type, column * dx, row * dy)->id; };
    auto setFloat = [&](uint64_t node, const char* name, float value) { Graph::Param(*graph.FindNode(node), name)->f = value; };
    auto setInt = [&](uint64_t node, const char* name, int value) { Graph::Param(*graph.FindNode(node), name)->i = value; };
    auto setText = [&](uint64_t node, const char* name, const char* value) {
        Graph::Param(*graph.FindNode(node), name)->text = value;
    };
    auto link = [&](uint64_t from, const char* output, uint64_t to) {
        graph.AddLink(from, graph.FindNode(from)->def->FindOutput(output), to, 0);
    };
    const float floorHeight = 3.0f;
    const float unitWidth = 6.0f;

    // 板状の住棟: 正面（南）にバルコニー、裏（北）に開放廊下、左の妻側に外階段。
    const uint64_t lot = add("lot.rect", 0, 2);
    setFloat(lot, "width", 30.0f);
    setFloat(lot, "depth", 11.0f);
    const uint64_t extrude = add("shape.extrude", 1, 2);
    setFloat(extrude, "height", 30.0f);
    const uint64_t faces = add("shape.faces", 2, 2);
    const uint64_t selectFront = add("shape.select", 3, 1);
    setText(selectFront, "tag", "front");
    const uint64_t selectBack = add("shape.select", 4, 3);
    setText(selectBack, "tag", "back");
    const uint64_t selectLeft = add("shape.select", 5, 5);
    setText(selectLeft, "tag", "left");

    // 正面: 階に割ってバルコニーを付け、住戸ごとに掃き出し窓を開ける。
    const uint64_t frontFloors = add("shape.split", 4, 0);
    setFloat(frontFloors, "size", floorHeight);
    const uint64_t balcony = add("part.balcony", 5, 0);
    setFloat(balcony, "divider", unitWidth);
    const uint64_t frontUnits = add("shape.split", 6, 0);
    setInt(frontUnits, "axis", 0);
    setFloat(frontUnits, "size", unitWidth);
    const uint64_t frontWindow = add("shape.inset", 7, 0);
    setFloat(frontWindow, "side", 0.7f);
    setFloat(frontWindow, "top", 0.45f);
    setFloat(frontWindow, "bottom", 0.18f);
    const uint64_t frontRecess = add("shape.push", 8, 0);
    setFloat(frontRecess, "depth", -0.15f);

    // 裏: 開放廊下（出幅を変えたバルコニー）。住戸ごとに、玄関扉と小窓。
    const uint64_t backFloors = add("shape.split", 5, 3);
    setFloat(backFloors, "size", floorHeight);
    const uint64_t corridor = add("part.balcony", 6, 3);
    setFloat(corridor, "depth", 1.3f);
    setInt(corridor, "railType", 1);
    setFloat(corridor, "pitch", 0.4f);
    const uint64_t backUnits = add("shape.split", 7, 3);
    setInt(backUnits, "axis", 0);
    setFloat(backUnits, "size", unitWidth);
    const uint64_t doorBay = add("shape.split", 8, 3);
    setInt(doorBay, "axis", 0);
    setInt(doorBay, "mode", 1);
    setFloat(doorBay, "size", 1.6f);
    const uint64_t doorInset = add("shape.inset", 9, 2.4f);
    setFloat(doorInset, "side", 0.35f);
    setFloat(doorInset, "top", 0.8f);
    setFloat(doorInset, "bottom", 0.18f);
    const uint64_t doorRecess = add("shape.push", 10, 2.4f);
    setFloat(doorRecess, "depth", -0.1f);
    const uint64_t doorUv = add("uv.project", 11, 2.4f);
    setInt(doorUv, "mode", 2);
    const uint64_t backWindow = add("shape.inset", 9, 3.6f);
    setFloat(backWindow, "side", 1.3f);
    setFloat(backWindow, "top", 0.7f);
    setFloat(backWindow, "bottom", 1.2f);
    const uint64_t backRecess = add("shape.push", 10, 3.6f);
    setFloat(backRecess, "depth", -0.12f);

    // 妻側: 壁に箱を置いて、その中に折り返しの外階段を作る。
    const uint64_t stairBox = add("shape.box", 6, 5);
    setFloat(stairBox, "width", 5.6f);
    setFloat(stairBox, "height", 0.0f);
    setFloat(stairBox, "depth", 2.4f);
    const uint64_t stairs = add("part.stairs", 7, 5);
    setInt(stairs, "up", 1);
    setFloat(stairs, "floorHeight", floorHeight);

    // 屋上: 立ち上がりを残して床を下げ、塔屋と高架水槽を置く。
    const uint64_t roofInset = add("shape.inset", 3, 6.6f);
    setFloat(roofInset, "side", 0.3f);
    setFloat(roofInset, "top", 0.3f);
    setFloat(roofInset, "bottom", 0.3f);
    const uint64_t roofPush = add("shape.push", 4, 6.6f);
    setFloat(roofPush, "depth", -0.5f);
    const uint64_t penthouse = add("shape.box", 5, 6.6f);
    setFloat(penthouse, "width", 5.0f);
    setFloat(penthouse, "height", 4.0f);
    setFloat(penthouse, "depth", 3.2f);
    setInt(penthouse, "alignX", 0);
    setInt(penthouse, "alignY", 2);
    setFloat(penthouse, "offsetX", 1.5f);
    setFloat(penthouse, "offsetY", -1.0f);
    const uint64_t tank = add("shape.box", 5, 7.8f);
    setFloat(tank, "width", 2.6f);
    setFloat(tank, "height", 2.6f);
    setFloat(tank, "depth", 2.4f);
    setInt(tank, "alignX", 2);
    setFloat(tank, "offsetX", -4.0f);
    setInt(tank, "shape", 1);
    // 室外機などの小さな設備。塔屋と水槽の上には置かない。
    const uint64_t equipment = add("shape.scatter", 6, 7.2f);
    setInt(equipment, "count", 14);
    setInt(equipment, "direction", 1);

    const uint64_t wall = add("mat.set", 12, 0.4f);
    setText(wall, "material", "wall");
    const uint64_t glass = add("mat.set", 12, 1.6f);
    setText(glass, "material", "window");
    setText(glass, "alt", "window_lit");
    setFloat(glass, "ratio", 0.4f);
    const uint64_t door = add("mat.set", 12, 2.8f);
    setText(door, "material", "door");
    const uint64_t concrete = add("mat.set", 12, 4.0f);
    setText(concrete, "material", "concrete");
    const uint64_t roof = add("mat.set", 12, 6.6f);
    setText(roof, "material", "roof");
    // ベイク用の UV は、形が決まった最後に 1 回だけ作る。
    const uint64_t atlas = add("uv.atlas", 13, 2.8f);
    setFloat(atlas, "density", 8.0f);
    setInt(atlas, "fit", 1);
    setInt(atlas, "resolution", 2);
    const uint64_t output = add(kOutputNodeType, 14, 2.8f);

    link(lot, "shapes", extrude);
    link(extrude, "shapes", faces);
    link(faces, "sides", selectFront);
    link(selectFront, "rest", selectBack);
    link(selectBack, "rest", selectLeft);

    link(selectFront, "match", frontFloors);
    link(frontFloors, "all", balcony);
    link(balcony, "wall", frontUnits);
    link(frontUnits, "all", frontWindow);
    link(frontWindow, "inner", frontRecess);
    link(frontWindow, "frame", wall);
    link(frontRecess, "face", glass);
    link(frontRecess, "sides", wall);
    link(balcony, "slab", concrete);
    link(balcony, "rail", concrete);
    link(balcony, "divider", concrete);

    link(selectBack, "match", backFloors);
    link(backFloors, "all", corridor);
    link(corridor, "wall", backUnits);
    link(backUnits, "all", doorBay);
    link(doorBay, "first", doorInset);
    link(doorBay, "middle", backWindow);
    link(doorInset, "inner", doorRecess);
    link(doorInset, "frame", wall);
    link(doorRecess, "face", doorUv);
    link(doorRecess, "sides", wall);
    link(doorUv, "shapes", door);
    link(backWindow, "inner", backRecess);
    link(backWindow, "frame", wall);
    link(backRecess, "face", glass);
    link(backRecess, "sides", wall);
    link(corridor, "slab", concrete);
    link(corridor, "rail", concrete);

    link(selectLeft, "match", wall);
    link(selectLeft, "rest", wall);
    link(selectLeft, "match", stairBox);
    link(stairBox, "shapes", stairs);
    link(stairs, "steps", concrete);
    link(stairs, "landing", concrete);

    link(faces, "top", roofInset);
    link(roofInset, "inner", roofPush);
    link(roofInset, "frame", wall);
    link(roofPush, "face", roof);
    link(roofPush, "sides", wall);
    link(roofPush, "face", penthouse);
    link(roofPush, "face", tank);
    link(penthouse, "shapes", wall);
    link(tank, "shapes", concrete);
    link(roofPush, "face", equipment);
    graph.AddLink(penthouse, 0, equipment, 1);
    graph.AddLink(tank, 0, equipment, 1);
    link(equipment, "shapes", concrete);

    link(wall, "shapes", atlas);
    link(glass, "shapes", atlas);
    link(door, "shapes", atlas);
    link(concrete, "shapes", atlas);
    link(roof, "shapes", atlas);
    link(atlas, "shapes", output);
    return graph;
}

Graph MakeTowerApartmentGraph() {
    Graph graph;
    graph.name = "タワーマンション";
    const float dx = 320.0f;
    const float dy = 180.0f;
    auto add = [&](const char* type, float column, float row) { return graph.AddNode(type, column * dx, row * dy)->id; };
    auto setFloat = [&](uint64_t node, const char* name, float value) { Graph::Param(*graph.FindNode(node), name)->f = value; };
    auto setInt = [&](uint64_t node, const char* name, int value) { Graph::Param(*graph.FindNode(node), name)->i = value; };
    auto setText = [&](uint64_t node, const char* name, const char* value) {
        Graph::Param(*graph.FindNode(node), name)->text = value;
    };
    auto link = [&](uint64_t from, const char* output, uint64_t to) {
        graph.AddLink(from, graph.FindNode(from)->def->FindOutput(output), to, 0);
    };
    auto material = [&](const char* id, float row) {
        const uint64_t node = add("mat.set", 13, row);
        setText(node, "material", id);
        return node;
    };
    const float floorHeight = 3.2f;
    const float unitWidth = 6.0f;

    const uint64_t wall = material("wall", 0.0f);
    const uint64_t glass = material("window", 1.2f);
    setText(glass, "alt", "window_lit");
    setFloat(glass, "ratio", 0.45f);
    const uint64_t railGlass = material("glass_rail", 2.4f);
    const uint64_t concrete = material("concrete", 3.6f);
    const uint64_t roof = material("roof", 4.8f);
    const uint64_t beacon = material("beacon", 6.0f);
    const uint64_t output = add(kOutputNodeType, 14, 3.0f);
    for (const uint64_t node : {wall, glass, railGlass, concrete, roof, beacon}) link(node, "shapes", output);

    // 低層部（基壇）: 敷地いっぱいの 2 層。広い間口のガラスと、正面の庇。
    const uint64_t lot = add("lot.rect", 0, 2);
    setFloat(lot, "width", 34.0f);
    setFloat(lot, "depth", 34.0f);
    const uint64_t podium = add("shape.extrude", 1, 2);
    setFloat(podium, "height", 9.0f);
    const uint64_t podiumFaces = add("shape.faces", 2, 2);
    const uint64_t podiumFloors = add("shape.split", 3, 0);
    setFloat(podiumFloors, "size", 4.5f);
    const uint64_t podiumBays = add("shape.split", 4, 0);
    setInt(podiumBays, "axis", 0);
    setFloat(podiumBays, "size", 5.0f);
    const uint64_t podiumWindow = add("shape.inset", 5, 0);
    setFloat(podiumWindow, "side", 0.3f);
    setFloat(podiumWindow, "top", 0.9f);
    setFloat(podiumWindow, "bottom", 0.0f);
    const uint64_t podiumRecess = add("shape.push", 6, 0);
    setFloat(podiumRecess, "depth", -0.3f);
    const uint64_t entranceSide = add("shape.select", 3, 1);
    setText(entranceSide, "tag", "front");
    const uint64_t canopy = add("shape.box", 4, 1);
    setFloat(canopy, "width", 10.0f);
    setFloat(canopy, "height", 0.3f);
    setFloat(canopy, "depth", 3.0f);
    setInt(canopy, "alignY", 0);
    setFloat(canopy, "offsetY", 3.7f);
    link(lot, "shapes", podium);
    link(podium, "shapes", podiumFaces);
    link(podiumFaces, "sides", podiumFloors);
    link(podiumFloors, "all", podiumBays);
    link(podiumBays, "all", podiumWindow);
    link(podiumWindow, "inner", podiumRecess);
    link(podiumWindow, "frame", concrete);
    link(podiumRecess, "face", glass);
    link(podiumRecess, "sides", concrete);
    link(podiumFaces, "sides", entranceSide);
    link(entranceSide, "match", canopy);
    link(canopy, "shapes", concrete);

    // 高層部: 基壇の上面を内側へ寄せて、そこから押し出す。寄せた残りは基壇の屋上になる。
    const uint64_t setback = add("shape.inset", 3, 3);
    setFloat(setback, "side", 2.5f);
    setFloat(setback, "top", 2.5f);
    setFloat(setback, "bottom", 2.5f);
    const uint64_t tower = add("shape.extrude", 4, 3);
    setFloat(tower, "height", floorHeight * 36.0f);
    const uint64_t towerFaces = add("shape.faces", 5, 3);
    const uint64_t towerFloors = add("shape.split", 6, 2);
    setFloat(towerFloors, "size", floorHeight);
    // 12 階ごとに、バルコニーの無い設備階の帯を入れる。
    const uint64_t serviceFloors = add("shape.pattern", 7, 2);
    setInt(serviceFloors, "period", 12);
    setInt(serviceFloors, "index", 11);
    // 住戸の階: 四周にバルコニーを回す。角は右へ延ばして、隣の面のバルコニーと繋ぐ。
    const uint64_t balcony = add("part.balcony", 8, 2);
    setFloat(balcony, "depth", 1.5f);
    setFloat(balcony, "divider", unitWidth);
    setInt(balcony, "corner", 1);
    const uint64_t towerBays = add("shape.split", 9, 2);
    setInt(towerBays, "axis", 0);
    setFloat(towerBays, "size", unitWidth);
    const uint64_t towerWindow = add("shape.inset", 10, 2);
    setFloat(towerWindow, "side", 0.4f);
    setFloat(towerWindow, "top", 0.4f);
    setFloat(towerWindow, "bottom", 0.18f);
    const uint64_t towerRecess = add("shape.push", 11, 2);
    setFloat(towerRecess, "depth", -0.1f);
    link(podiumFaces, "top", setback);
    link(setback, "frame", roof);
    link(setback, "inner", tower);
    link(tower, "shapes", towerFaces);
    link(towerFaces, "sides", towerFloors);
    link(towerFloors, "all", serviceFloors);
    link(serviceFloors, "match", concrete);
    link(serviceFloors, "rest", balcony);
    link(balcony, "wall", towerBays);
    link(balcony, "slab", concrete);
    link(balcony, "rail", railGlass);
    link(balcony, "divider", concrete);
    link(towerBays, "all", towerWindow);
    link(towerWindow, "inner", towerRecess);
    link(towerWindow, "frame", wall);
    link(towerRecess, "face", glass);
    link(towerRecess, "sides", wall);

    // 頂部: 縁を押し出して目隠しの壁にし、内側にヘリポート・設備・航空障害灯を置く。
    const uint64_t crown = add("shape.inset", 6, 5);
    setFloat(crown, "side", 0.6f);
    setFloat(crown, "top", 0.6f);
    setFloat(crown, "bottom", 0.6f);
    const uint64_t screen = add("shape.extrude", 7, 4.4f);
    setFloat(screen, "height", 2.4f);
    const uint64_t helipad = add("shape.box", 7, 5.4f);
    setFloat(helipad, "width", 15.0f);
    setFloat(helipad, "height", 15.0f);
    setFloat(helipad, "depth", 0.5f);
    setInt(helipad, "shape", 1);
    // H の字: 縦の棒 2 本と横の棒 1 本を、ヘリポートよりわずかに高く置く。
    auto mark = [&](float row, float width, float length, float offsetX) {
        const uint64_t node = add("shape.box", 8, row);
        setFloat(node, "width", width);
        setFloat(node, "height", length);
        setFloat(node, "depth", 0.56f);
        setFloat(node, "offsetX", offsetX);
        link(crown, "inner", node);
        link(node, "shapes", wall);
    };
    mark(5.0f, 0.9f, 6.0f, -2.2f);
    mark(5.9f, 0.9f, 6.0f, 2.2f);
    mark(6.8f, 3.5f, 0.9f, 0.0f);
    const uint64_t equipment = add("shape.scatter", 8, 7.8f);
    setInt(equipment, "count", 16);
    setFloat(equipment, "width", 1.6f);
    setFloat(equipment, "length", 1.2f);
    setFloat(equipment, "height", 1.4f);
    setInt(equipment, "direction", 1);
    // 航空障害灯: 対角の 2 隅に柱を立て、その上面に光る箱を載せる。
    auto pole = [&](float row, int align, float offset) {
        const uint64_t node = add("shape.box", 7, row);
        setFloat(node, "width", 0.4f);
        setFloat(node, "height", 0.4f);
        setFloat(node, "depth", 3.6f);
        setInt(node, "alignX", align);
        setInt(node, "alignY", align);
        setFloat(node, "offsetX", offset);
        setFloat(node, "offsetY", offset);
        link(crown, "inner", node);
        link(node, "shapes", concrete);
        return node;
    };
    const uint64_t poleA = pole(8.8f, 0, 0.3f);
    const uint64_t poleB = pole(9.8f, 2, -0.3f);
    const uint64_t poleFaces = add("shape.faces", 8, 9.3f);
    const uint64_t lamp = add("shape.box", 9, 9.3f);
    setFloat(lamp, "width", 0.0f);
    setFloat(lamp, "height", 0.0f);
    setFloat(lamp, "depth", 0.5f);
    link(towerFaces, "top", crown);
    link(crown, "frame", screen);
    link(screen, "shapes", wall);
    link(crown, "inner", roof);
    link(crown, "inner", helipad);
    link(helipad, "shapes", concrete);
    link(crown, "inner", equipment);
    graph.AddLink(helipad, 0, equipment, 1);
    graph.AddLink(poleA, 0, equipment, 1);
    graph.AddLink(poleB, 0, equipment, 1);
    link(equipment, "shapes", concrete);
    link(poleA, "shapes", poleFaces);
    link(poleB, "shapes", poleFaces);
    link(poleFaces, "top", lamp);
    link(lamp, "shapes", beacon);
    return graph;
}

Graph MakeFactoryGraph() {
    Graph graph;
    graph.name = "工場";
    const float dx = 320.0f;
    const float dy = 180.0f;
    auto add = [&](const char* type, float column, float row) { return graph.AddNode(type, column * dx, row * dy)->id; };
    auto setFloat = [&](uint64_t node, const char* name, float value) { Graph::Param(*graph.FindNode(node), name)->f = value; };
    auto setInt = [&](uint64_t node, const char* name, int value) { Graph::Param(*graph.FindNode(node), name)->i = value; };
    auto setText = [&](uint64_t node, const char* name, const char* value) {
        Graph::Param(*graph.FindNode(node), name)->text = value;
    };
    auto link = [&](uint64_t from, const char* output, uint64_t to) {
        graph.AddLink(from, graph.FindNode(from)->def->FindOutput(output), to, 0);
    };
    auto material = [&](const char* id, float row) {
        const uint64_t node = add("mat.set", 13, row);
        setText(node, "material", id);
        return node;
    };
    auto inset = [&](float column, float row, float side, float top, float bottom) {
        const uint64_t node = add("shape.inset", column, row);
        setFloat(node, "side", side);
        setFloat(node, "top", top);
        setFloat(node, "bottom", bottom);
        return node;
    };
    // 分割。mode 0: 繰り返す / 1: 先頭を切り出す / 2: 末尾を切り出す。
    auto split = [&](float column, float row, int axis, int mode, float size) {
        const uint64_t node = add("shape.split", column, row);
        setInt(node, "axis", axis);
        setInt(node, "mode", mode);
        setFloat(node, "size", size);
        return node;
    };
    // 箱を置く。shape 0: 箱 / 1: 円柱 / 2: ドーム / 3: 球。
    auto box = [&](float column, float row, float width, float height, float depth, int shape) {
        const uint64_t node = add("shape.box", column, row);
        setFloat(node, "width", width);
        setFloat(node, "height", height);
        setFloat(node, "depth", depth);
        setInt(node, "shape", shape);
        return node;
    };

    const uint64_t siding = material("siding", 0);
    const uint64_t shutter = material("shutter", 1);
    const uint64_t glass = material("window", 2);
    setText(glass, "alt", "window_lit");
    setFloat(glass, "ratio", 0.3f);
    const uint64_t roof = material("roof", 3);
    const uint64_t pipe = material("pipe", 4);
    const uint64_t wall = material("wall", 6);
    const uint64_t tank = material("tank", 8);
    const uint64_t chimneyMat = material("chimney", 10);
    const uint64_t concrete = material("concrete", 12);
    const uint64_t output = add(kOutputNodeType, 14, 6);
    for (const uint64_t node : {siding, shutter, glass, roof, pipe, wall, tank, chimneyMat, concrete}) link(node, "shapes", output);

    // 敷地: 舗装を少し持ち上げ、左を建屋、右をヤード（事務所とプラント）に分ける。
    const uint64_t lot = add("lot.rect", 0, 6);
    setFloat(lot, "width", 84.0f);
    setFloat(lot, "depth", 56.0f);
    const uint64_t pave = add("shape.push", 1, 6);
    setFloat(pave, "depth", 0.15f);
    const uint64_t regions = split(2, 6, 0, 1, 54.0f);
    link(lot, "shapes", pave);
    link(pave, "face", concrete);
    link(pave, "sides", concrete);
    link(pave, "face", regions);

    // --- 建屋: のこぎり屋根の大きな箱。正面は搬入口のシャッター、右の壁に配管。
    const uint64_t hallPlot = inset(3, 2, 3.0f, 3.0f, 9.0f);  // 正面はトラックの寄り付き
    const uint64_t hall = add("shape.extrude", 4, 2);
    setFloat(hall, "height", 11.0f);
    const uint64_t hallFaces = add("shape.faces", 5, 2);
    link(regions, "first", hallPlot);
    link(hallPlot, "inner", hall);
    link(hall, "shapes", hallFaces);

    const uint64_t selectFront = add("shape.select", 6, 0);
    setText(selectFront, "tag", "front");
    const uint64_t selectRight = add("shape.select", 7, 2);
    setText(selectRight, "tag", "right");
    link(hallFaces, "sides", selectFront);
    link(selectFront, "rest", selectRight);

    // 正面の 1 階: 8 m ごとの搬入口。
    const uint64_t frontLow = split(7, 0, 1, 1, 5.2f);
    const uint64_t bays = split(8, 0, 0, 0, 8.0f);
    const uint64_t doorway = inset(9, 0, 1.2f, 0.4f, 0.0f);
    const uint64_t doorRecess = add("shape.push", 10, 0);
    setFloat(doorRecess, "depth", -0.3f);
    link(selectFront, "match", frontLow);
    link(frontLow, "first", bays);
    link(bays, "all", doorway);
    link(doorway, "inner", doorRecess);
    link(doorway, "frame", siding);
    link(doorRecess, "face", shutter);
    link(doorRecess, "sides", siding);

    // 右の壁の 1 階: 上のほうに配管を 3 本、壁に沿って通す（横向きの円柱）。
    const uint64_t rightLow = split(8, 2, 1, 1, 5.2f);
    const uint64_t pipeZone = split(9, 2, 1, 2, 1.5f);
    const uint64_t pipeRows = split(10, 2, 1, 0, 0.5f);
    const uint64_t pipes = box(11, 2, 0.0f, 0.32f, 0.32f, 1);
    setInt(pipes, "axis", 1);
    link(selectRight, "match", rightLow);
    link(rightLow, "first", pipeZone);
    link(pipeZone, "middle", siding);
    link(pipeZone, "last", pipeRows);
    link(pipeRows, "all", siding);
    link(pipeRows, "all", pipes);
    link(pipes, "shapes", pipe);

    // 壁の上のほう: 高窓の帯。
    const uint64_t band = split(9, 1, 1, 2, 3.2f);
    const uint64_t bandBays = split(10, 1, 0, 0, 4.0f);
    const uint64_t bandWindow = inset(11, 1, 0.4f, 0.7f, 0.5f);
    link(frontLow, "middle", band);
    link(rightLow, "middle", band);
    link(selectRight, "rest", band);
    link(band, "middle", siding);
    link(band, "last", bandBays);
    link(bandBays, "all", bandWindow);
    link(bandWindow, "inner", glass);
    link(bandWindow, "frame", siding);

    // のこぎり屋根: 上面を 8 m の帯に割り、帯ごとに片流れの屋根を載せる。立ち上がった壁が採光窓になる。
    const uint64_t sawStrips = split(6, 3.4f, 0, 0, 8.0f);
    const uint64_t sawRoof = add("roof.pitched", 7, 3.4f);
    setInt(sawRoof, "type", 2);
    setFloat(sawRoof, "height", 2.8f);
    setFloat(sawRoof, "overhang", 0.0f);
    setInt(sawRoof, "direction", 1);
    const uint64_t sawWindow = inset(8, 3.4f, 0.5f, 0.5f, 0.6f);
    link(hallFaces, "top", sawStrips);
    link(sawStrips, "all", sawRoof);
    link(sawRoof, "roof", roof);
    link(sawRoof, "gable", sawWindow);  // 三角形の壁は割れないので、そのまま枠へ出る
    link(sawWindow, "inner", glass);
    link(sawWindow, "frame", siding);

    // --- ヤード: 手前に事務所、奥にプラント。
    const uint64_t yardPlot = inset(3, 8, 3.0f, 3.0f, 3.0f);
    const uint64_t yard = split(4, 8, 1, 1, 14.0f);
    link(regions, "middle", yardPlot);
    link(yardPlot, "inner", yard);

    // 事務所: 2 階建て。
    const uint64_t office = add("shape.extrude", 5, 5);
    setFloat(office, "height", 7.2f);
    const uint64_t officeFaces = add("shape.faces", 6, 5);
    const uint64_t officeFloors = split(7, 5, 1, 0, 3.6f);
    const uint64_t officeBays = split(8, 5, 0, 0, 3.0f);
    const uint64_t officeWindow = inset(9, 5, 0.5f, 0.8f, 1.0f);
    const uint64_t officeRecess = add("shape.push", 10, 5);
    setFloat(officeRecess, "depth", -0.15f);
    const uint64_t officeParapet = inset(7, 6, 0.3f, 0.3f, 0.3f);
    const uint64_t officeRoof = add("shape.push", 8, 6);
    setFloat(officeRoof, "depth", -0.4f);
    link(yard, "first", office);
    link(office, "shapes", officeFaces);
    link(officeFaces, "sides", officeFloors);
    link(officeFloors, "all", officeBays);
    link(officeBays, "all", officeWindow);
    link(officeWindow, "inner", officeRecess);
    link(officeWindow, "frame", wall);
    link(officeRecess, "face", glass);
    link(officeRecess, "sides", wall);
    link(officeFaces, "top", officeParapet);
    link(officeParapet, "frame", wall);
    link(officeParapet, "inner", officeRoof);
    link(officeRoof, "face", roof);
    link(officeRoof, "sides", wall);

    // プラント: 手前にサイロを 4 本並べ（円柱 + 円錐の屋根）、奥に煙突・球形タンク・横置きタンクを置く。
    const uint64_t plant = split(5, 9, 1, 1, 7.0f);
    const uint64_t siloCells = split(6, 8, 0, 0, 6.0f);
    const uint64_t silo = box(7, 8, 5.0f, 5.0f, 15.0f, 1);
    const uint64_t siloFaces = add("shape.faces", 8, 8);
    const uint64_t siloCone = box(9, 8, 0.0f, 0.0f, 2.2f, 1);
    setFloat(siloCone, "taper", 0.85f);
    link(yard, "middle", plant);
    link(plant, "first", siloCells);
    link(siloCells, "all", silo);
    link(silo, "shapes", tank);
    link(silo, "shapes", siloFaces);
    link(siloFaces, "top", siloCone);
    link(siloCone, "shapes", tank);

    // 煙突: 先細りの円柱。右奥。
    const uint64_t chimney = box(7, 10, 3.6f, 3.6f, 46.0f, 1);
    setFloat(chimney, "taper", 0.45f);
    setInt(chimney, "alignX", 2);
    setInt(chimney, "alignY", 2);
    setFloat(chimney, "offsetX", -1.5f);
    setFloat(chimney, "offsetY", -1.5f);
    // 球形のタンク。左奥。
    const uint64_t sphere = box(7, 11, 9.0f, 9.0f, 9.0f, 3);
    setInt(sphere, "alignX", 0);
    setInt(sphere, "alignY", 2);
    setFloat(sphere, "offsetX", 1.0f);
    setFloat(sphere, "offsetY", -2.0f);
    // 横置きのタンク 2 本。
    const uint64_t tankA = box(7, 12, 11.0f, 3.2f, 3.2f, 1);
    setInt(tankA, "axis", 1);
    setInt(tankA, "alignX", 0);
    setInt(tankA, "alignY", 0);
    setFloat(tankA, "offsetX", 1.0f);
    setFloat(tankA, "offsetY", 3.0f);
    const uint64_t tankB = box(7, 13, 11.0f, 3.2f, 3.2f, 1);
    setInt(tankB, "axis", 1);
    setInt(tankB, "alignX", 0);
    setInt(tankB, "alignY", 0);
    setFloat(tankB, "offsetX", 1.0f);
    setFloat(tankB, "offsetY", 8.0f);
    // ドーム屋根の低いタンク。
    const uint64_t drum = box(7, 14, 7.0f, 7.0f, 5.0f, 1);
    setInt(drum, "alignX", 2);
    setInt(drum, "alignY", 0);
    setFloat(drum, "offsetX", -1.0f);
    setFloat(drum, "offsetY", 3.0f);
    const uint64_t drumFaces = add("shape.faces", 8, 14);
    const uint64_t drumDome = box(9, 14, 0.0f, 0.0f, 1.6f, 2);
    // 小さな機械類。タンクや煙突の上には置かない。
    const uint64_t machines = add("shape.scatter", 9, 12);
    setInt(machines, "count", 10);
    setFloat(machines, "width", 1.8f);
    setFloat(machines, "length", 1.3f);
    setFloat(machines, "height", 1.5f);
    setFloat(machines, "margin", 0.5f);
    setInt(machines, "direction", 1);
    for (const uint64_t node : {chimney, sphere, tankA, tankB, drum}) {
        link(plant, "middle", node);
        graph.AddLink(node, 0, machines, 1);
    }
    link(plant, "middle", machines);
    link(chimney, "shapes", chimneyMat);
    link(sphere, "shapes", tank);
    link(tankA, "shapes", tank);
    link(tankB, "shapes", tank);
    link(drum, "shapes", tank);
    link(drum, "shapes", drumFaces);
    link(drumFaces, "top", drumDome);
    link(drumDome, "shapes", tank);
    link(machines, "shapes", shutter);
    return graph;
}

}  // namespace tg::building
