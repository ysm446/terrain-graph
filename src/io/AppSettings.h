#pragma once

#include <filesystem>
#include <string>

namespace tg::io {

// アプリ側の状態を置くフォルダ（`%LOCALAPPDATA%/terrain-graph`）。
// プロジェクトの中身ではないもの（設定、最近使ったファイル）はここへ置く。
// 環境変数が引けないときは作業ディレクトリを返す。
std::filesystem::path AppDataDirectory();

// UI の表示言語。ui::Language と並びを合わせること。保存は "ja" / "en"。
enum class UiLanguage {
    Japanese,
    English,
};

// UI の見た目に関する設定。プロジェクトではなくアプリに紐づく。
struct UiSettings {
    UiLanguage language = UiLanguage::Japanese;
    // Windows の表示スケール（DPI）に合わせて UI を拡大するか。
    //
    // 既定は**合わせない**。クライアント領域を実ピクセルで固定しているので、
    // 追従させると作業面積がモニタ設定によって変わる（design-guide.md の「寸法と DPI」）。
    // 高 DPI で UI が小さすぎるときに、使う人が選べるようにしてある。
    bool followSystemScale = false;
    // 追従しないときの拡大率。
    float manualScale = 1.0f;
    // 文字の基準サイズ（px、拡大率を掛ける前）。UI 全体に効く。
    // 拡大率と違って余白や部品幅は動かないので、**文字だけを詰めたい / 大きくしたい**
    // ときに使う。既定と範囲は `ui/UiStyle.h` の kDefaultFontSize / kMinFontSize / kMaxFontSize と揃える。
    int fontSize = 17;
    // レイヤーパネルの一覧側（上の区画）の高さ（96 DPI 基準）。
    // 境界のドラッグで変わる。**拡大率を掛ける前の値で持つ**ので、
    // 表示スケールを変えても区画の見た目の高さが保たれる。
    float layerListHeight = 260.0f;
    // アセットのフォルダ階層の幅。拡大率を掛ける前の値。
    float assetFolderWidth = 190.0f;
    // グラフのパネルを左右に割ったときの、プロパティ側の幅。拡大率を掛ける前の値。
    float graphPropertyWidth = 420.0f;
    // グラフエディタの左の列の、ビューポート（とチャンネル）の区画の高さ。拡大率を掛ける前の値。
    // 小さくすると畳まれる（グラフだけになる）。
    float graphViewportHeight = 380.0f;
};

// 表示に関する設定（設定ウィンドウの「表示」節）。
// design-guide の「設定ウィンドウ」が settings.json に置くと定めているもの。
struct DisplaySettings {
    bool vsync = true;
    bool hotReload = true;
    // ビューポートの右上に FPS を出すか。
    bool showFps = false;
    // ビューポートの右上に描画の量（ドローコール・頂点・三角形）を出すか。
    bool showStats = false;
    // ハイトの範囲（height 0 / 0.5 / 1 の位置を示す枠）をビューポートに重ねるか。
    bool showHeightGuide = false;
    // 下のパネル（「アセット」が入っている枠と、同じ枠のタブ）を出すか。畳むとビューポートが縦に広がる。
    // 保存名は以前の呼び名（アセットの帯）のまま（既存の設定を引き継ぐため）。
    bool showAssetBand = true;
    // ノードのメモの先頭をノードビューのノードに表示するか（切るとメモの印とツールチップだけ）。
    bool showNodeNotes = true;
    // 前面にあるときの FPS 上限。0 で上限なし。
    int frameRateLimit = 0;
    // **背面にあるときの FPS 上限。** 見えていない絵に GPU を回し続けないため、
    // 既定で低く抑える。0 で上限なし。
    int inactiveFrameRateLimit = 10;
    float clearColor[4] = {0.09f, 0.09f, 0.11f, 1.0f};
};

// 歩行モードの「キャラクター」タブ。色はリニア RGB。
struct CharacterSettings {
    float walkSpeed = 1.4f, runSpeed = 5.0f;
    float bounce = 0.55f;
    // ジャンプ（Space / A）を使うかと、その高さ（m）。
    bool jump = true;
    float jumpHeight = 0.5f;
    float cameraDistance = 6.0f, sensitivity = 1.0f;
    float bodyColor[3] = {0.55f, 0.56f, 0.58f};
    float jointColor[3] = {0.06f, 0.06f, 0.07f};
    float roughness = 0.55f;
};

// 運転モードの車（「キャラクター」タブ）。色はリニア RGB。
struct VehicleSettings {
    float color[3] = {0.115f, 0.145f, 0.085f};
    float metallic = 0.0f, roughness = 0.24f;
    float power = 55.0f;    // エンジンの出力（kW）
    float mass = 1150.0f;   // kg
    float grip = 0.95f;     // タイヤの摩擦係数
    bool stability = true;  // 横滑り防止装置
};

// 遠隔操作（設定ウィンドウの「遠隔操作」節）。起動中のアプリを MCP サーバなどから操作する口。
// 仕様は docs/reference/remote-control.md。
struct RemoteSettings {
    // 名前付きパイプを開くか。既定は開かない（使う人が有効にしたときだけ）。
    bool enabled = false;
    // パイプの名前（\\.\pipe\ の後ろ）。設定ウィンドウには出さず、settings.json で変える。
    std::string pipeName = "terrain-graph";
};

// 設定ファイル（`settings.json`）の読み書き。
//
// 値を変えたら Save() を呼ぶ。書けなくても動作は続ける（次回に持ち越せないだけ）。
class AppSettings {
public:
    void Load();
    bool Save() const;

    UiSettings& Ui() { return m_ui; }
    const UiSettings& Ui() const { return m_ui; }

    DisplaySettings& Display() { return m_display; }
    const DisplaySettings& Display() const { return m_display; }
    CharacterSettings& Character() { return m_character; }
    const CharacterSettings& Character() const { return m_character; }
    VehicleSettings& Vehicle() { return m_vehicle; }
    const VehicleSettings& Vehicle() const { return m_vehicle; }

    RemoteSettings& Remote() { return m_remote; }
    const RemoteSettings& Remote() const { return m_remote; }

private:
    UiSettings m_ui;
    DisplaySettings m_display;
    CharacterSettings m_character;
    VehicleSettings m_vehicle;
    RemoteSettings m_remote;
};

}  // namespace tg::io
