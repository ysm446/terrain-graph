#pragma once

#include "character/Mannequin.h"
#include "vehicle/CarShape.h"

#include <DirectXMath.h>

#include <functional>
#include <vector>

// 人形が車に乗り降りする動きと、運転中の姿勢。UI にも D3D12 にも依存しない。設計は docs/design/drive-mode.md の「乗り降り」。
// city-graph の同名のファイルを写し、斜面と凹凸の上で足を置けるようにしたもの。
//
// 録画したアニメーションは持たない。骨盤・上体・足・手の置き場所を時刻の表で決め、肘と膝は IK で求める。
// 手はドアの取っ手とハンドルを追うので、形とずれない。降りるときは、同じ動きを逆にたどる。
//
// 座標はすべて車の座標（原点が前後の車軸の真ん中の地面、+Z が前、右が -X）。姿勢は、人形の座標系が車の座標と同じとして返す。
// 運転席は右。左（助手席の側）から乗るときは、左右を裏返した動きの後に、運転席へ移る。
namespace tg::vehicle {

// 乗るときに立つ所の地面（車の座標）。高さは、車の座標の Y。
// 左のドアから乗るときも、右のドアの動きを裏返して使うので、足の左右は裏返す前のもの。
struct BoardingGround {
    float height = 0.0f;                         // 立つ所の真ん中
    float feet[2]{};                             // 立っている左足と右足
    float step = 0.0f;                           // 乗り込む前に、右足を寄せる所
    DirectX::XMFLOAT3 up{0.0f, 1.0f, 0.0f};      // 真上（車が斜面で傾いているとき）
};

struct BoardingFrame {
    character::Pose pose;
    float door = 0.0f;  // 乗る側のドアの角度（ラジアン）
};

// ドアの横の立つ所（車の座標の x, z）と、そこでの向き（+Z から +X へ回る角度）。
DirectX::XMFLOAT2 StandPoint(const CarShape& shape, bool left);
float StandHeading(bool left);
// ドアの行列（車の座標の、閉じた形 → 開いた形）。
DirectX::XMMATRIX DoorTransform(const CarShape& shape, bool left, float angle);
// ハンドルの行列（ハンドルの形 → 車の座標）。wheelAngle は回った量（ラジアン。右が正）。
DirectX::XMMATRIX SteeringTransform(const CarShape& shape, float wheelAngle);

// 乗り降りできるドア。body は車の座標 → ワールド、ground はワールドの (x, z) の地面の高さ、halfExtent は地形の半分の辺（m）。
// 立つ所の地面が高すぎず低すぎず、開いたドアが地面に当たらない側を選ぶ。left は、はじめに試す側を入れて渡し、
// 選んだ側が返る。どちらも使えなければ偽。
bool ChooseDoor(const CarShape& shape, const DirectX::XMFLOAT4X4& body, const std::function<float(float x, float z)>& ground,
                float halfExtent, bool& left, BoardingGround& out);

// 乗る動きの長さ（秒）と、時刻 t の姿勢。0 で外に立ち、終わりで運転席に座ってハンドルを握る。
float BoardingSeconds(bool left);
BoardingFrame Board(const CarShape& shape, float t, bool left, const BoardingGround& ground);
// 運転中の姿勢。wheelAngle はハンドルの回った量（ラジアン。右が正）。
character::Pose DrivingPose(const CarShape& shape, float wheelAngle);

// 車の座標の from から to まで、車をよけて歩く道筋（from は含まない）。
std::vector<DirectX::XMFLOAT2> RouteAround(const CarShape& shape, const DirectX::XMFLOAT2& from, const DirectX::XMFLOAT2& to);
// 車の外形までの水平の距離（中なら 0）。
float DistanceToCar(const CarShape& shape, const DirectX::XMFLOAT2& point);
// 半径 radius の円が車の外形に重なっていれば、一番近い外へ出した位置。
DirectX::XMFLOAT2 PushFromCar(const CarShape& shape, const DirectX::XMFLOAT2& point, float radius);

// 姿勢を別の座標系へ移す。行列は回転と平行移動だけ。
character::Pose Transformed(const character::Pose& pose, DirectX::FXMMATRIX matrix);
// 2 つの姿勢（同じ座標系）の間。
character::Pose Blend(const character::Pose& a, const character::Pose& b, float t);

}  // namespace tg::vehicle
