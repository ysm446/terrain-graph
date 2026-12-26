// アプリ本体のコア。初期化と終了、フレームループ、ドックレイアウト、
// ステータスバー、設定ウィンドウ、情報ウィンドウ。
// パネルの描画と入出力は Application*.cpp に分かれている。

#include "app/Application.h"

#include "app/ApplicationUiHelpers.h"
#include "core/FileDialog.h"
#include "core/Log.h"
#include "io/ProjectIo.h"
#include "ui/UiStyle.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <DirectXMath.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace tg {
namespace {

// クライアント領域（描画される中身）のサイズ。ウィンドウ枠は含まない。
// DPI では拡大しない。スクリーンショットや録画の解像度を固定するため。
constexpr uint32_t kInitialWidth = 1920;
constexpr uint32_t kInitialHeight = 1080;

// ホットリロードの走査間隔（フレーム数）。毎フレーム走査するほどの頻度は要らない。
constexpr uint32_t kHotReloadIntervalFrames = 30;

#if defined(TG_DEBUG)
constexpr bool kEnableDebugLayer = true;
#else
constexpr bool kEnableDebugLayer = false;
#endif

// 環境変数で差し替えられるフォルダ。変数が無い（か空）なら fallback。
std::filesystem::path DirectoryFromEnvironment(const wchar_t* variable, const char* fallback) {
    const DWORD needed = ::GetEnvironmentVariableW(variable, nullptr, 0);
    if (needed > 0) {
        std::wstring value;
        value.resize(needed);
        const DWORD written = ::GetEnvironmentVariableW(variable, value.data(), needed);
        if (written > 0) {
            value.resize(written);
            return std::filesystem::path(value);
        }
    }
    return std::filesystem::path(fallback);
}

// シェーダの探索先。環境変数 TG_SHADER_DIR で差し替えられるようにしておく。
std::filesystem::path ResolveShaderRoot() {
    return DirectoryFromEnvironment(L"TG_SHADER_DIR", TG_SHADER_DIR);
}

// スクリーンショットの置き場所。環境変数 TG_DATA_DIR で差し替えられる。
// data/ は .gitignore で外してあるので、撮ったものがリポジトリに混ざらない。
std::filesystem::path ResolveScreenshotDirectory() {
    return DirectoryFromEnvironment(L"TG_DATA_DIR", TG_DATA_DIR) / L"screenshots";
}

// 撮った時刻をそのままファイル名にする。連番だと前回の続きが分からない。
// ビューポートだけの撮影は `_viewport`、UI を 100% で描いた撮影（Shift + F12）は `_100` を付けて、
// F12 の画面全体と見分ける。
std::string ScreenshotFileName(const char* suffix = "") {
    const std::time_t now = std::time(nullptr);
    std::tm local = {};
    ::localtime_s(&local, &now);
    char buffer[64] = {};
    std::strftime(buffer, sizeof(buffer), "terrain_graph_%Y%m%d_%H%M%S", &local);
    return std::string(buffer) + suffix + ".png";
}

// スクリーンショットの保存先を用意する。作れなければログと通知を出して偽を返す（F12 と F9 で共通）。
bool PrepareScreenshotDirectory(const std::filesystem::path& directory, ui::ToastQueue& toasts) {
    std::error_code error;
    std::filesystem::create_directories(directory, error);
    if (!error) return true;
    TG_LOG_ERROR(ui::Tr("スクリーンショットの保存先を作れませんでした: %s", "Could not create the screenshot folder: %s"),
                 ToUtf8Display(directory).c_str());
    toasts.Push(ui::Tr("スクリーンショットを保存できませんでした", "Could not save the screenshot"),
                ui::Tr("保存先を作れません", "Could not create the folder"));
    return false;
}

// Shift + F12 の撮影で、縮めてから撮るまでに描くフレーム数。配置の計算し直し・
// ビューポートの作り直し・雲の蓄積が追いつくのを待つ。
constexpr uint32_t kUnscaledScreenshotSettleFrames = 30;

}  // namespace

bool Application::Initialize(const StartupOptions& options) {
    m_options = options;
    m_renderer.CloudLightingCache() = !options.referenceCloudLighting;
    m_renderer.FullResolutionClouds() = options.fullResolutionClouds;
    m_renderer.TemporalClouds() = !options.disableTemporalClouds;

    // ファイル選択ダイアログ（IFileDialog）が COM を使う。
    m_comInitialized =
        SUCCEEDED(::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE));
    if (!m_comInitialized) {
        TG_LOG_WARN(ui::Tr("COM を初期化できませんでした。ファイル選択ダイアログは使えません", "Could not initialize COM. File dialogs are unavailable"));
    }

    // ウィンドウ生成より前に済ませる必要がある。
    ImGuiLayer::EnableDpiAwareness();

    // クライアント領域を実ピクセルで 1920x1080 にする。DPI では拡大しない。
    // UI の大きさは ImGui 側の DPI スケールで合わせる。
    // モニタからはみ出す場合は Window::Create 側で作業領域に収める。
    if (!m_window.Create(L"Terrain Graph", kInitialWidth, kInitialHeight)) {
        return false;
    }

    if (!m_device.Initialize(m_window.Handle(), m_window.Width(), m_window.Height(),
                             kEnableDebugLayer, options.gpuValidation)) {
        return false;
    }

    // コンパイル済みシェーダは %LOCALAPPDATA% に置き、次回以降の起動で再利用する。
    if (!m_shaderCompiler.Create(ResolveShaderRoot(), io::AppDataDirectory() / L"shader-cache")) {
        return false;
    }
    if (!m_pipelineCache.Create(m_device.GetDevice(), &m_shaderCompiler)) {
        return false;
    }
    if (!m_renderer.Initialize(m_device, m_pipelineCache)) {
        return false;
    }
    m_renderer.SetMeshFootprints(&m_meshFootprints);
    if (!m_renderer.Resize(m_device, m_requestedViewportWidth, m_requestedViewportHeight)) {
        return false;
    }

    if (!m_imgui.Initialize(m_window, m_device)) {
        return false;
    }

    m_window.SetMessageHook([this](HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam) {
        return m_imgui.HandleMessage(hwnd, msg, wparam, lparam);
    });
    m_window.SetResizeCallback([this](uint32_t width, uint32_t height) {
        m_device.Resize(width, height);
    });
    // エクスプローラからのドロップ。拡張子で行き先を振り分ける。
    m_window.SetDropCallback([this](const std::vector<std::filesystem::path>& paths) {
        HandleDroppedFiles(paths);
    });

    if (!m_workspace.Open(options.projectRoot.empty() ? ResolveScreenshotDirectory().parent_path() : options.projectRoot)) return false;
    io::MigrateSceneThumbnails(m_workspace);
    m_assetDirectory = m_workspace.Root();
    m_pendingAssetDeleteInspect = options.inspectAssetDelete;
    if (!options.inspectAssetRelations.empty()) OpenReferenceViewer(options.inspectAssetRelations);
    m_pendingAssetReveal = options.revealAsset;
    m_pendingTexturePaths = options.texturePaths;

    // 天球は必ず 1 つある状態にする。--hdri が来ていれば、その既定の天球へ入れる。
    m_skyLibrary.EnsureDefault();
    {
        io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
            m_skyLibrary, m_renderer, m_graph, &m_models, &m_sceneComponents, -1, &m_sceneAtmosphere};
        if (!io::LoadWorkEnvironment(m_workspace, m_device, m_pipelineCache, refs))
            TG_LOG_WARN(ui::Tr("作業用IBLを読み込めませんでした", "Could not load the work IBL"));
    }
    if (!options.hdriPath.empty()) {
        m_renderer.AtmosphericMode() = false;
        if (renderer::SkyAsset* sky = m_skyLibrary.ActiveMutable(); sky != nullptr) {
            sky->name = ToUtf8Display(options.hdriPath.stem());
            sky->sky.source = renderer::SkySource::Hdri;
            sky->sky.hdriPath = options.hdriPath;
        }
    }
    // 読み込みは GPU 待機を伴うので、ここでは要求だけ積む。
    if (!m_options.importModel.empty()) HandleDroppedFiles({m_options.importModel});

    // 通常起動は新規シーン。明示されたシーンだけ最初のフレームの前に読み込む。
    m_editComponent = 0;
    if (!options.projectPath.empty()) {
        m_pendingProjectOpen = options.projectPath;
    }
    UpdateWindowTitle();

    m_settings.Load();
    ApplyUiLanguage();
    // 開発用の書き出し（スクリーンショット・カタログ・レポート）は、設定によらず日本語にする。
    // 設定の行のラベルがカタログに載るので、出力が使う人の設定で変わらないように。
    if (Headless()) ui::SetLanguage(ui::Language::Japanese);
    // 開発用の上書き。設定には書かないので、次の起動では設定の言語に戻る。
    if (m_options.editorHideInstances) m_renderer.EditorShowInstances() = false;
    if (m_options.editorLighting >= 0)
        m_renderer.EditorLightingMode() = static_cast<renderer::PreviewRenderer::EditorLighting>(m_options.editorLighting);
    if (m_options.language == "en") ui::SetLanguage(ui::Language::English);
    if (m_options.language == "ja") ui::SetLanguage(ui::Language::Japanese);
    if (m_options.showSettings) m_showSettings = true;
    m_recentProjects.Load();
    if (!Headless()) m_recentProjects.AddRoot(m_workspace.Root());
    // 表示設定は写し取らない。使うところで m_settings.Display() を直接読む。
    // 設定に拡大率が残っていれば、ウィンドウの大きさもそれに合わせる。
    ApplyUiScale();

    // ログをステータスバーへ流す。以降の警告やエラーは画面上でも見える。
    SetLogSink([this](LogLevel level, const char* text) { PushStatus(level, text); });
    // 評価のレポートでは、読み込みで読まなかった / 直した設定も拾う。
    if (!m_options.reportPath.empty()) io::SetGraphReadIssueSink(&m_reportReadIssues);

    // アンドゥの起点。ここを取り忘れると、最初の 1 回が空の文書へ戻ってしまう。
    m_committed = CaptureDocument();
    // 起動直後の空のシーンは保存済みとみなす。
    MarkSceneSaved(~0u);

    TG_LOG_INFO(ui::Tr("terrain-graph %s を起動しました", "Started terrain-graph %s"), TG_APP_VERSION);
    return true;
}

void Application::Shutdown() {
    // 待ち受けのスレッドを先に止める（返事を待っている要求は、接続ごと捨てる）。
    m_remote.Stop();
    // シンクは this を掴んでいる。破棄より先に必ず外す。
    SetLogSink({});
    io::SetGraphReadIssueSink(nullptr);

    m_device.WaitForGpu();
    // ImGui のコンテキストより先に破棄する（エディタが ImGui に依存している）。
    m_assetThumbnails.Destroy(m_device);
    DestroyChannelPreview();
    DestroyGraphEditor();
    DestroyMaterialGraphEditor();
    DestroyVegetationGraphEditor();
    DestroyBuildingGraphEditor();
    DestroyReferenceViewer();
    for (auto& slot : m_cloudMasks) if (slot.evaluator.Resolution() != 0) slot.evaluator.Destroy(m_device);
    if (m_editorPreview) { m_editorPreview->evaluator.Destroy(m_device); m_editorPreview.reset(); }
    m_paintMasks.Destroy(m_device);
    for (auto& [id, preview] : m_modelPreviews) preview->Destroy(m_device);
    m_modelPreviews.clear();
    m_impostors.Destroy(m_device);
    for (auto& [id,slot] : m_modelPoints) slot->evaluator.Destroy(m_device);
    for (auto& [id, slot] : m_roadBaseSlots)
        if (slot->evaluator.Resolution() != 0) slot->evaluator.Destroy(m_device);
    m_roadBaseSlots.clear();
    for (auto& [id, slot] : m_snowPlumeMasks)
        if (slot->mask.evaluator.Resolution() != 0) slot->mask.evaluator.Destroy(m_device);
    m_snowPlumeMasks.clear();
    m_modelPoints.clear();
    for (auto& [id,slot] : m_modelPlaceSlots) m_device.DeferRelease(slot.points);
    m_modelPlaceSlots.clear();
    for (auto& [id,mesh] : m_instanceMeshes) mesh->Destroy(m_device);
    m_generatedMeshes.Destroy(m_device);
    m_character.Destroy(m_device);
    m_car.Destroy(m_device);
    m_carGlass.Destroy(m_device);
    m_instanceMeshes.clear();
    m_materialSphere.Destroy(m_device);
    m_skySphere.Destroy(m_device);
    m_materialGraphs.Destroy(m_device, m_textureLibrary);
    m_materialLibrary.Destroy(m_device);
    m_skyLibrary.Destroy(m_device);
    m_textureLibrary.Destroy(m_device);
    if (m_pathRouteEvaluator.Resolution() != 0) {
        m_pathRouteEvaluator.Destroy(m_device);
    }
    m_renderer.Shutdown(m_device);
    m_imgui.Shutdown();
    m_pipelineCache.Destroy();
    m_shaderCompiler.Destroy();
    m_device.Shutdown();
    m_window.Destroy();
    // 初期化に失敗していたのに解除すると、他所の COM 初期化を巻き戻してしまう。
    if (m_comInitialized) {
        ::CoUninitialize();
    }
}

// F12 の撮影。バックバッファをそのまま読み戻すので、
// 手前に別のウィンドウが重なっていても、画面外へはみ出していても欠けない。
void Application::RequestScreenshot(bool unscaled) {
    const std::filesystem::path directory = ResolveScreenshotDirectory();
    if (!PrepareScreenshotDirectory(directory, m_toasts)) return;

    const std::filesystem::path path = directory / FromUtf8(ScreenshotFileName(unscaled ? "_100" : ""));
    m_device.RequestBackBufferCapture(
        path, [this](bool success, const std::filesystem::path& saved, uint32_t width,
                     uint32_t height) {
            if (!success) {
                m_toasts.Push(ui::Tr("スクリーンショットを保存できませんでした", "Could not save the screenshot"),
                              ToUtf8Display(saved.filename()));
                return;
            }
            char detail[160] = {};
            std::snprintf(detail, sizeof(detail), "%u x %u  %s", width, height,
                          ToUtf8Display(saved.filename()).c_str());
            m_toasts.Push(ui::Tr("スクリーンショットを保存しました", "Screenshot saved"), detail, saved);
            TG_LOG_INFO(ui::Tr("スクリーンショットを保存しました: %s", "Saved screenshot: %s"), ToUtf8Display(saved).c_str());
        });
}

// Shift + F12 の撮影。UI を 100% で描いたときの大きさで撮る。
//
// 150% の画面で撮った絵を縮めると文字がぼやけるので、**撮る間だけ実際に 100% で描く。**
// 設定で拡大率を変えたときと同じく、UI の拡大率とウィンドウの大きさを一緒に縮める
// （作業面積が同じなので、パネルの並びは画面と同じになる）。ドックの幅はピクセルで残るので、
// 配置も同じ比率で縮める。撮り終えたら、拡大率・配置・ウィンドウの位置と大きさを元へ戻す。
// 拡大率とウィンドウの大きさを変えるので、フレームの外で呼ぶ。
void Application::ProcessUnscaledScreenshot() {
    UnscaledScreenshot& shot = m_unscaledScreenshot;
    switch (shot.stage) {
        case UnscaledScreenshotStage::None:
            return;
        case UnscaledScreenshotStage::Requested: {
            shot.scale = m_imgui.UiScale();
            shot.frames = 0;
            shot.stage = UnscaledScreenshotStage::Settling;
            if (std::abs(shot.scale - 1.0f) < 0.001f) {
                // もう 100% で描いている。縮めずにそのまま撮る。
                shot.frames = kUnscaledScreenshotSettleFrames;
                return;
            }
            shot.placement = m_window.Placement();
            const auto unscaled = [&shot](uint32_t size) {
                return std::max(1u, static_cast<uint32_t>(
                                        std::lround(static_cast<float>(size) / shot.scale)));
            };
            const uint32_t width = unscaled(m_device.Width());
            const uint32_t height = unscaled(m_device.Height());
            m_imgui.ScaleLayout(1.0f / shot.scale);
            m_imgui.SetUiScale(1.0f, false);
            m_window.ResizeClient(width, height);
            return;
        }
        case UnscaledScreenshotStage::Settling:
            // 縮めた直後は、配置の計算・ビューポートの作り直し・雲の蓄積が追いついていない。
            if (shot.frames++ >= kUnscaledScreenshotSettleFrames) {
                m_screenshotPending = true;
                shot.stage = UnscaledScreenshotStage::Restoring;
            }
            return;
        case UnscaledScreenshotStage::Restoring:
            // 撮影は前のフレームの終わりで済んでいる。
            if (std::abs(shot.scale - 1.0f) >= 0.001f) {
                m_imgui.SetUiScale(shot.scale, false);
                m_imgui.RestoreLayout();
                m_window.RestorePlacement(shot.placement);
            }
            shot.stage = UnscaledScreenshotStage::None;
            return;
    }
}

// F9 の撮影。UI を除いたビューポートの描画結果（トーンマップ後）だけを書き出す。
// 読み戻しは同期なので、フレームを送り終えてから GPU を待って呼ぶ。
void Application::SaveViewportScreenshot() {
    const std::filesystem::path directory = ResolveScreenshotDirectory();
    if (!PrepareScreenshotDirectory(directory, m_toasts)) return;

    const std::filesystem::path path = directory / FromUtf8(ScreenshotFileName("_viewport"));
    m_device.WaitForGpu();
    if (!m_renderer.SaveOutputToPng(m_device, path)) {
        m_toasts.Push(ui::Tr("スクリーンショットを保存できませんでした", "Could not save the screenshot"),
                      ToUtf8Display(path.filename()));
        return;
    }
    char detail[160] = {};
    std::snprintf(detail, sizeof(detail), "%u x %u  %s", m_renderer.Width(), m_renderer.Height(),
                  ToUtf8Display(path.filename()).c_str());
    m_toasts.Push(ui::Tr("ビューポートを保存しました", "Viewport saved"), detail, path);
    TG_LOG_INFO(ui::Tr("ビューポートのスクリーンショットを保存しました: %s", "Saved viewport screenshot: %s"), ToUtf8Display(path).c_str());
}

void Application::PollShaderHotReload() {
    if (!m_settings.Display().hotReload) {
        return;
    }
    if ((m_frameCounter % kHotReloadIntervalFrames) != 0) {
        return;
    }
    if (!m_shaderCompiler.PollChanges()) {
        return;
    }

    TG_LOG_INFO(ui::Tr("シェーダの更新を検出しました。PSO を作り直します", "Shader change detected. Rebuilding PSOs"));
    // PSO は GPU が参照中の可能性があるため、破棄前に必ず待つ。
    m_device.WaitForGpu();
    m_pipelineCache.InvalidateAll();
    m_materialGraphs.Invalidate();
    m_renderer.InvalidateCloudLighting();
}

int Application::Run() {
    uint32_t benchmarkStartFrame = 0;
    std::chrono::steady_clock::time_point benchmarkStart;
    uint32_t capturedScreenshots = 0;
    uint64_t nextScreenshotFrame = m_options.screenshotFrame;
    while (true) {
        if (!m_window.PumpMessages()) {
            // 未保存の変更があれば、閉じる前に保存の機会を設ける。確認は
            // シーン切り替えと同じダイアログで、答えが出たら改めて閉じる。
            // 一時プレビュー中は保存先が定まらないので、従来どおりそのまま閉じる。
            if (m_allowClose || Headless() || m_componentPreview >= 0) break;
            RefreshSceneDirty();
            if (m_sceneDirty == 0) break;
            m_window.CancelClose();
            m_deferredExit = true;
            m_sceneSwitchDialog = true;
        }
        if (m_window.IsMinimized()) {
            // 最小化している間はフレームを描かないので、遠隔操作の要求は進められない。待たせずに断る。
            FailRemoteJobs(ui::Tr("ウィンドウが最小化されているため処理できません。元の大きさに戻してください",
                                  "The window is minimized, so the request cannot run. Restore the window"));
            ::WaitMessage();
            continue;
        }

        // --- フレームレートの上限 ------------------------------------------
        // **描くのを間引くだけで、長くはブロックしない。** フレームの間ずっと
        // 眠るとメッセージを汲めず、OS からは無反応なウィンドウに見える
        // （クリックしても固まったように感じる）。
        //
        // 背面（非アクティブ）のときは別の低い上限を使う。見えていない絵に
        // GPU を回し続ける理由がない。完全に止めないのは、シェーダの
        // ホットリロードや進行中の処理を生かしておくため。
        //
        // 開発用のオプションが動いている間は落とさない。起動直後はウィンドウが
        // 背面のことがあり、待つと書き出しやスクリーンショットが遅くなる。
        if (!Headless()) {
            const bool foreground = m_window.IsForeground();
            if (foreground != m_wasForeground) {
                // 前面へ戻った直後に、積み上げた締め切りで 1 フレーム待たされないように。
                m_wasForeground = foreground;
                m_frameLimiter.Reset();
            }
            const io::DisplaySettings& display = m_settings.Display();
            if (!m_frameLimiter.ShouldRender(foreground ? display.frameRateLimit
                                                        : display.inactiveFrameRateLimit)) {
                continue;
            }
        }

        PollShaderHotReload();



        // UI の拡大率はスタイル・フォントとウィンドウの大きさに効く。フレームの外で。
        ApplyUiScale();
        ProcessUnscaledScreenshot();

        // プロジェクトとマテリアルの読み書きも GPU 待機を伴うため、フレームの外で。
        // 他の保留処理より先に行う（読み込みが中身を丸ごと入れ替えるため）。
        if (m_frameCounter == 2 && !m_options.openGraph.empty()) m_pendingAssetOpen = m_options.openGraph;
        if (!m_pendingProjectOpen.empty() || !m_pendingRoot.empty() || m_pendingHistoryStep != 0)
            m_assetSelections.request = {};
        ProcessPendingFileWork();
        ProcessAssetSelections();
        ProcessSelectedAssetSave();
        ProcessModelWork();
        // 経路探索用の地形（Path ノードの Base）の焼き直しも GPU 待機を伴うため、フレームの外で。
        // シーンに置いていない地形を単独で開いている間は、シーン側の処理（経路・配置・道路・水・雪煙）を
        // 止める。m_graph の地形は開いたアセットのもので、シーンは開く前のまま描き続ける。
        if (!DetachedTerrain()) ProcessPendingPathRoutes();
        // 遠隔操作。読み込みや保存の要求の後に回す（それらの終わりを待つ要求があるため）。
        UpdateRemoteServer();
        ProcessRemoteJobs(RemotePhase::BeforeFrame);

        // 開発用: 数フレーム描いてから合成結果を書き出して終了する。
        if (!m_options.exportDirectory.empty() && m_frameCounter >= m_options.screenshotFrame) {
            m_exportSettings.directory = m_options.exportDirectory;
            SyncGraphStack();
            // プレビューと同じくグラフのコンパイル結果を書き出す。
            const io::ExportRefs refs{m_graphStack, m_textureLibrary, m_materialLibrary,
                                      m_paintMasks};
            io::ExportMaterialTextures(m_device, m_pipelineCache, refs, m_exportSettings);
            break;
        }

        // 開発用: 数フレーム描いてからプロジェクトを保存して終了する。
        // 対話せずに保存と読み込みを確かめるために使う。
        if (!m_options.saveProjectPath.empty() && m_frameCounter >= m_options.screenshotFrame &&
            (m_options.saveProjectPath.extension() != L".tgscene" || m_frameCounter > 0)) {
            const io::ProjectRefs refs{m_textureLibrary, m_materialLibrary, m_paintMasks,
                                       m_skyLibrary,     m_renderer,       m_graph, &m_models, &m_sceneComponents, m_componentPreview, &m_sceneAtmosphere};
            if (!io::SaveProject(m_options.saveProjectPath, m_device, refs,
                m_options.saveProjectPath.extension() == L".tgscene" ? &m_workspace : nullptr)) return 1;
            SaveSceneThumbnail(m_options.saveProjectPath);
            break;
        }

        // 開発用: 指定したモデルのインポスターを焼き直し、.tgmodel を保存して終了する。
        // 素材とテクスチャの読み込みを待つため、数フレーム描いてから焼く。
        if (!m_options.bakeImpostors.empty() && m_frameCounter >= m_options.screenshotFrame) {
            if (!BakeRequestedImpostors()) return 1;
            break;
        }

        // 選択中の天球をレンダラへ渡す。**毎フレーム渡してよい。**
        // 中身が変わっていれば、必要な作り直しだけが予約される。
        m_skyLibrary.EnsureDefault();
        if (const renderer::SkyAsset* sky = m_skyLibrary.Active(); sky != nullptr) {
            m_renderer.SetActiveSky(sky->sky);
        }

        // 環境マップやマテリアル解像度の作り直しは GPU 待機を伴うため、
        // フレームの外で処理する。
        // 雲のコンパイルはグラフの版が変わったときだけ（GraphCycleNodes と同じ）。結果は読むだけ。
        const graph::CompiledCloud& compiledCloud = CompiledCloudNow();
        if (!PrepareCloudMask(m_cloudMasks[0], compiledCloud.maskNode, compiledCloud.layer ? compiledCloud.maskPin : 0)) return 1;
        if (!PrepareCloudMask(m_cloudMasks[1], compiledCloud.typeMaskNode, compiledCloud.weather ? compiledCloud.typeMaskPin : 0)) return 1;
        if (!DetachedTerrain()) {
            PrepareSnowPlumes();
            PrepareWater();
        }
        renderer::AtmosphereSettings cloudSettings = m_renderer.AtmosphericSettings();
        if (compiledCloud.hasOutput) {
            const auto& cloud = compiledCloud.cloud;
            cloudSettings.clouds = compiledCloud.connected && cloud.enabled ? 1u : 0u;
            cloudSettings.localCloud = !compiledCloud.primitives.empty() ? 3 : compiledCloud.weather ? 4 : compiledCloud.layer ? 2 : 1;
            cloudSettings.weatherType = compiledCloud.cloudType;
            cloudSettings.weatherAnvil = compiledCloud.anvil;
            cloudSettings.weatherWisp = compiledCloud.wisp;
            m_renderer.SetWeatherLoop(compiledCloud.weatherLoopPosition, compiledCloud.weatherLoopDuration);
            cloudSettings.weatherStreets = compiledCloud.streets;
            cloudSettings.weatherVariation = compiledCloud.variation;
            cloudSettings.weatherDetailScale = compiledCloud.detailScale;
            cloudSettings.weatherLod = compiledCloud.distanceLod ? 1u : 0u;
            cloudSettings.weatherBottom = compiledCloud.weatherBottom;
            cloudSettings.weatherThickness = compiledCloud.weatherThickness;
            cloudSettings.weatherFar = compiledCloud.farDistance;
            cloudSettings.primitiveCount = static_cast<uint32_t>(compiledCloud.primitives.size());
            cloudSettings.primitiveSmoothness = compiledCloud.smoothness;
            cloudSettings.primitiveDisplacement = cloud.shapeStrength;
            cloudSettings.primitiveDetail = cloud.detailStrength;
            cloudSettings.proceduralBottomHeight = compiledCloud.bottomHeight;
            cloudSettings.proceduralBottomFeather = compiledCloud.bottomFeather;
            std::vector<renderer::AtmosphereSettings::Primitive> primitives(compiledCloud.primitives.size());
            for (size_t i=0;i<compiledCloud.primitives.size();++i) {
                const auto& primitive=compiledCloud.primitives[i];
                auto& target=primitives[i];
                target.center[0]=primitive.centerX; target.center[1]=primitive.centerY; target.center[2]=primitive.centerZ;
                target.radius[0]=primitive.radiusX; target.radius[1]=primitive.radiusY; target.radius[2]=primitive.radiusZ;
            }
            cloudSettings.distributionMask = m_cloudMasks[0].Srv();
            cloudSettings.typeMask = m_cloudMasks[1].Srv();
            cloudSettings.animateClouds = cloud.animate ? 1u : 0u;
            cloudSettings.loopCenterX=compiledCloud.animation.centerX;
            cloudSettings.loopCenterZ=compiledCloud.animation.centerZ;
            cloudSettings.loopWidth=compiledCloud.animation.width;
            cloudSettings.loopDepth=compiledCloud.animation.depth;
            cloudSettings.cloudMotionMode = static_cast<uint32_t>(cloud.motionMode);
            m_renderer.SetCloudPrimitives(primitives);
            cloudSettings.cloudSource = static_cast<uint32_t>(compiledCloud.sourceId);
            cloudSettings.noiseSpeedRatio = cloud.noiseSpeedRatio;
            cloudSettings.windSpeed = cloud.windSpeed;
            cloudSettings.windDirection = cloud.windDirection * 3.14159265f / 180.0f;
            cloudSettings.fieldCenterX = cloud.centerX;
            cloudSettings.fieldCenterZ = cloud.centerZ;
            cloudSettings.cloudBottom = cloud.centerY - cloud.thickness * 0.5f;
            cloudSettings.cloudThickness = cloud.thickness;
            cloudSettings.cloudCellCount = static_cast<uint32_t>(std::clamp(cloud.cellCount, 1, 32));
            cloudSettings.radiusX = cloud.width * 0.5f;
            cloudSettings.radiusZ = cloud.depth * 0.5f;
            cloudSettings.fieldRadius = std::max(cloudSettings.radiusX, cloudSettings.radiusZ);
            cloudSettings.cloudScale = cloud.noiseScale;
            cloudSettings.cloudNoiseType = static_cast<uint32_t>(std::clamp(cloud.noiseType, 0, compiledCloud.primitives.empty() ? 1 : 2));
            cloudSettings.extinction = cloud.extinction;
            cloudSettings.shapeStrength = cloud.shapeStrength;
            if (compiledCloud.layer) cloudSettings.opticalDepthIndex = UINT32_MAX;
            cloudSettings.detailStrength = cloud.detailStrength;
            cloudSettings.edgeSoftness = cloud.edgeSoftness;
            cloudSettings.indirectLight = cloud.indirectLight;
            cloudSettings.ambientLight = cloud.ambientLight;
            cloudSettings.scatterSpread = cloud.scatterSpread;
            cloudSettings.flatCloudBottom = cloud.flatBottom ? cloud.bottomFlatness : 0.0f;
            cloudSettings.seed = static_cast<uint32_t>(cloud.seed);
            cloudSettings.coverage = compiledCloud.layer ? cloud.coverage : 1.0f;
        }
        m_renderer.ProcessPendingWork(m_device, m_pipelineCache,
                                      compiledCloud.hasOutput ? &cloudSettings : nullptr);
        // ペイントマスクの解像度変更も作り直しを伴うため、フレームの外で処理する。
        m_paintMasks.ProcessPendingWork(m_device, m_pipelineCache);

        // テクスチャ読み込みも GPU 待機を伴うため、フレームの外で処理する。
        if (!m_pendingTexturePaths.empty()) {
            std::vector<std::filesystem::path> paths;
            paths.swap(m_pendingTexturePaths);
            bool loaded = false;
            for (const std::filesystem::path& path : paths) {
                const compositor::TextureId id =
                    m_textureLibrary.Load(m_device, m_pipelineCache, m_workspace.Import(path, m_assetDirectory));
                if (id == compositor::kNoTexture) {
                    continue;
                }
                loaded = true;
                // 読み込んだものを選択して一覧に見せる。
                m_selectedTexture =
                    static_cast<int>(m_textureLibrary.Entries().size()) - 1;
            }
            if (loaded) {
                m_assetRefresh = true;
                // 読み込んだ画像を参照しているサムネイルを作り直す。
                for (const compositor::MaterialAsset& asset : m_materialLibrary.Entries()) {
                    m_materialLibrary.MarkThumbnailDirty(asset.id);
                }
                m_graphStack.MarkDirty();
            }
        }

        // リンク切れの繋ぎ直しも読み込みなので、同じくフレームの外で行う。
        ProcessPendingTextureRelinks();

        SyncMaterialGraphs();

        // 合成材質の組み直しはここで。サムネイルは GPU 待機を避けてフレームの中で作る
        // （スライダーを離した拍子に画が止まらないようにするため）。
        m_materialLibrary.ProcessPendingWork(m_device, m_pipelineCache, m_textureLibrary, false);
        // 天球のサムネイルは HDR ファイルの読み込みを伴うので、1 フレームに 1 枚だけ作る。
        m_skyLibrary.ProcessPendingWork(m_device, m_pipelineCache);

        // ビューポートの作り直しは GPU 待機を伴うため、フレームの外で行う。
        if (m_requestedViewportWidth != m_renderer.Width() ||
            m_requestedViewportHeight != m_renderer.Height()) {
            m_renderer.Resize(m_device, m_requestedViewportWidth, m_requestedViewportHeight);
        }
        // グラフエディタのビューポートの描画先と評価器も、フレームの外で用意する。
        PrepareEditorView();
        // 歩行モードの出入りと、地形の高さの読み直し（読み戻しは GPU 待機を伴う）。
        PrepareWalkMode();

        m_imgui.BeginFrame();
        ApplyCelestialSettings();
        DrawUi();
        SyncGraphStack();
        if (!DetachedTerrain()) {
            SyncOutputDisplay();
            PrepareModelScatters();
            PrepareRoadBaseTerrain();
            PrepareRoadMeshes();
        }

        ID3D12GraphicsCommandList* commandList =
            m_device.BeginFrame(m_settings.Display().clearColor);
        if (commandList == nullptr) {
            // フレームを開始できなかった場合は ImGui の状態を捨てて次へ進む。
            ImGui::EndFrame();
            if (m_device.DeviceRemovedReported()) {
                // GPU のデバイスが失われると描画は戻らない。黙って固まって見えないよう、一度だけ知らせる
                // （自動の撮影・書き出しでは止めないよう出さない）。以降は CPU を回し続けないよう休む。
                if (!m_deviceLostNotified && !Headless()) {
                    m_deviceLostNotified = true;
                    std::wstring text =
                        ui::Tr(L"GPU のデバイスが失われたため、描画を止めました（GPU ドライバの内部エラーなど）。\n"
                               L"アプリを終了して、起動し直してください。保存していない変更は保存できません。",
                               L"The GPU device was lost, so rendering has stopped (e.g. an internal GPU driver error).\n"
                               L"Quit the app and start it again. Unsaved changes cannot be saved.");
                    if (!m_device.DeviceRemovedReportPath().empty())
                        text += ui::Tr(L"\n\n記録: ", L"\n\nReport: ") + m_device.DeviceRemovedReportPath();
                    MessageBoxW(m_window.Handle(), text.c_str(), L"terrain-graph", MB_OK | MB_ICONERROR);
                }
                // 自動の撮影・書き出しは、撮れないまま待ち続けないよう失敗で終える。
                if (Headless()) return 1;
                Sleep(50);
            }
            continue;
        }
        CollectModelScatterStats();

        // ブラシは前フレームの UV バッファを読むため、合成の評価より前に流す。
        //
        // **合成の評価が走っている間は流さない。** 評価はコンピュートキューで
        // ペイントマスクを SRV として読んでいる。その最中にこちら（グラフィックス）で
        // UAV へ遷移して書き込むと、別キューどうしで同じテクスチャを触ることになり、
        // 読み取り結果が壊れる。積んだ操作は捨てず、評価が終わったフレームでまとめて流す
        // （IsEvaluating はフェンスを見るので、終わった直後のフレームには通る）。
        const compositor::PaintContext paintContext =
            m_renderer.PrepareUvBufferForRead(commandList);
        if (!m_renderer.Evaluator().IsEvaluating() &&
            !(m_editorPreview && m_editorPreview->evaluator.IsEvaluating()) &&
            m_paintMasks.Process(m_device, m_pipelineCache, commandList, paintContext)) {
            // マスクの中身が変わったので合成をやり直す。
            m_graphStack.MarkDirty();
        }

        // ハイトの範囲は深度テストのためレンダラが描く。設定の写しは持たない方針
        // だが、レンダラは AppSettings を知らないので、描く直前に毎フレーム渡す。
        m_renderer.ShowHeightGuide() = m_settings.Display().showHeightGuide;

        // グラフをレイヤー列へコンパイルした結果で評価する（コンパイルは DrawUi 直後の SyncGraphStack。
        // そこからここまでにグラフの版やプレビューの対象は変わらないので、ここでは呼び直さない）。
        for (auto& slot : m_cloudMasks) {
            if (slot.pin) slot.evaluator.Update(m_device, m_pipelineCache, commandList, slot.stack,
                                                m_textureLibrary, m_materialLibrary, m_paintMasks);
        }
        // 点の評価器は、それぞれ Scatter より上流のレイヤーを丸ごと評価し直す（初回は
        // このフレームのリストで同期評価する）。本体の評価と同じフレームに何本も重ねると
        // 1 回の投入が長くなりすぎて GPU がハングするので、本体の評価が済んでから、
        // 1 フレームに 1 本ずつ始める。
        // 評価の途中（非同期で走行中、または後処理の続きが残っている）の評価器があれば、
        // それだけを進める。
        const compositor::MaterialEvaluator& mainEvaluator = m_renderer.Evaluator();
        bool pointEvaluationBlocked = mainEvaluator.IsEvaluating() ||
                                      mainEvaluator.EvaluatedRevision() != m_graphStack.Revision();
        const ModelPointSlot* activePointSlot = nullptr;
        for (const auto& [id, slot] : m_modelPoints) {
            if (slot->evaluator.IsEvaluating()) {
                activePointSlot = slot.get();
                break;
            }
        }
        // Road Path の Base の地形の評価器も同じ列に並ぶ（走っている間はほかを始めない）。
        const RoadBaseSlot* activeRoadBaseSlot = nullptr;
        for (const auto& [id, slot] : m_roadBaseSlots) {
            if (slot->evaluator.Resolution() != 0 && slot->evaluator.IsEvaluating()) {
                activeRoadBaseSlot = slot.get();
                break;
            }
        }
        // グラフエディタのプレビュー（途中のノードまで）。**本体より先に通す**（見ているノードの結果を
        // 早く出すため）。本体が走っている間は始めず、こちらが始まる・走っている間は本体の新しい評価を待たせる。
        bool editorPreviewBusy = false;
        if (EditorPreviewActive()) {
            EditorPreviewSlot& preview = *m_editorPreview;
            const bool willRecord = preview.evaluator.WillRecordEvaluation(preview.stack);
            const bool blocked = willRecord && (mainEvaluator.IsEvaluating() || activePointSlot != nullptr ||
                                                activeRoadBaseSlot != nullptr);
            if (!blocked) {
                preview.evaluator.Update(m_device, m_pipelineCache, commandList, preview.stack, m_textureLibrary,
                                         m_materialLibrary, m_paintMasks);
                if (willRecord) pointEvaluationBlocked = true;
            }
            editorPreviewBusy = willRecord || preview.evaluator.IsEvaluating() ||
                                preview.evaluator.HasPendingPostprocess() || !preview.Current();
        }
        m_renderer.SetEvaluationHold(editorPreviewBusy);
        for (auto& [id, slot] : m_modelPoints) {
            if (slot->evaluator.WillRecordEvaluation(slot->stack)) {
                if (pointEvaluationBlocked || activeRoadBaseSlot != nullptr ||
                    (activePointSlot != nullptr && activePointSlot != slot.get())) {
                    continue;
                }
                pointEvaluationBlocked = true;
            }
            slot->evaluator.Update(m_device,m_pipelineCache,commandList,slot->stack,m_textureLibrary,m_materialLibrary,m_paintMasks);
        }
        // Road Path の Base の地形も同じ流儀（本体の後、1 フレームに 1 本）。中心線は評価器の
        // CPU 側のハイトを読むので、終わるまでは前の形のまま。
        for (auto& [id, slot] : m_roadBaseSlots) {
            if (slot->evaluator.Resolution() == 0) continue;
            if (slot->evaluator.WillRecordEvaluation(slot->stack)) {
                if (pointEvaluationBlocked || activePointSlot != nullptr ||
                    (activeRoadBaseSlot != nullptr && activeRoadBaseSlot != slot.get())) {
                    continue;
                }
                pointEvaluationBlocked = true;
            }
            slot->evaluator.Update(m_device, m_pipelineCache, commandList, slot->stack, m_textureLibrary,
                                   m_materialLibrary, m_paintMasks);
        }
        m_renderer.SetCloudDistributionMask(m_cloudMasks[0].Srv(), m_cloudMasks[0].Revision());
        m_renderer.SetCloudTypeMask(m_cloudMasks[1].Srv(), m_cloudMasks[1].Revision());
        for (auto& [id, slot] : m_snowPlumeMasks) {
            if (slot->mask.pin) slot->mask.evaluator.Update(m_device, m_pipelineCache, commandList, slot->mask.stack,
                                                            m_textureLibrary, m_materialLibrary, m_paintMasks);
        }
        SubmitSnowPlumes();
        m_renderer.Render(m_device, m_pipelineCache, commandList, m_graphStack,
                          m_textureLibrary, m_materialLibrary, m_paintMasks);

        // 「チャンネル」パネルの絵。合成結果が描画から読める状態になった後に焼く。
        PrepareChannelPreview(commandList);
        RenderModelPreviews(commandList);
        m_assetThumbnails.Render(m_device, m_pipelineCache, commandList, m_renderer);
        // 一覧のマテリアルサムネイル。ImGui の描画より前に積む。
        m_materialLibrary.RenderPendingThumbnails(m_device, m_pipelineCache, commandList,
                                                  m_textureLibrary);

        // マテリアルプレビューの球。**窓を開いている間だけ描く。**
        // ImGui はこのフレームで描いた中身をそのまま読む（submit 済みの
        // 描画命令が指すのは SRV なので、ここで書き換えてよい）。
        if (m_materialSphereVisible && !m_materialLibrary.Entries().empty()) {
            const auto& materials = m_materialLibrary.Entries();
            const int index =
                std::clamp(m_selectedMaterial, 0, static_cast<int>(materials.size()) - 1);
            const compositor::MaterialAsset* previewAsset = &materials[static_cast<size_t>(index)];
            if (m_materialEditPending && m_materialEditDraft.id == previewAsset->id) {
                m_materialEditDraft.layerGpu = m_materialLibrary.CompileLayerMaterial(m_materialEditDraft, m_textureLibrary, m_materialEditDraft.layerError);
                previewAsset = &m_materialEditDraft;
            }
            m_materialSphere.Render(m_device, m_pipelineCache, commandList,
                                    *previewAsset, m_textureLibrary,
                                    m_renderer.GetEnvironment(), m_renderer.EnvironmentIntensity(),
                                    m_renderer.EffectiveLight(), m_renderer.Exposure().Exposure(),
                                    m_renderer.Tonemap());
        }

        RenderMaterialGraphPreview(commandList);
        RenderVegetationGraphPreview(commandList);
        RenderBuildingGraphPreview(commandList);

        // 天球プレビューの球。**適用中の環境キューブをそのまま引く。**
        if (m_skyPreviewVisible) {
            m_skySphere.Render(m_device, m_pipelineCache, commandList,
                               m_renderer.LegacyEnvironment(), m_renderer.ActiveSky().iblIntensity,
                               m_renderer.Exposure().Exposure(), m_renderer.Tonemap());
        }

        // グラフエディタのビューポート。シーン全域の影を描き直すので、影を読むほかの描画の後に置く。
        // プレビューの評価がまだ無い間（と、出力を見ているとき）は本体の結果を貼る。
        if (m_showGraphEditor && m_editorViewVisible && m_renderer.HasEditorOutput()) {
            const bool ownResult = EditorPreviewActive() && m_editorPreview->evaluator.Textures().IsValid();
            // 単独で開いた地形は、結果が出るまで何も描かない（シーンの地形を代わりに出さない）。
            // 実寸もそのグラフのものを渡す。
            const bool detached = DetachedTerrain();
            if (ownResult || !detached) {
                // 配置モデルと道路メッシュは、出力ノードの結果（本体の評価）を出しているときだけ重ねる。
                // 途中のノードまでの地形や単独で開いた地形には、シーンの最終の地形で求めた配置が合わない。
                m_renderer.RenderEditorView(m_device, m_pipelineCache, commandList,
                                            ownResult ? m_editorPreview->evaluator : m_renderer.Evaluator(),
                                            ownResult && m_editorMaskPreview,
                                            ownResult && detached ? m_editorPreview->planeSize : 0.0f,
                                            ownResult && detached ? m_editorPreview->heightMeters : 0.0f,
                                            !ownResult);
            }
        }

        // レンダラがターゲットを差し替えているので、ImGui を描く前に戻す。
        m_device.BindBackBuffer(commandList);
        // フレームの途中で GPU のデバイスが失われていたら ImGui を描かない（フォントのテクスチャの更新が
        // 作れなかったバッファに触って落ちる）。理由と DRED は CheckDeviceRemoved が記録する。
        const bool deviceRemoved = m_device.CheckDeviceRemoved();
        if (deviceRemoved) ImGui::EndFrame();
        else m_imgui.EndFrame(commandList);

        // UI 込みの書き出しは、バックバッファが描き終わったこのフレームで写す。
        // **合成の評価は非同期なので、走っている最中は撮らない**（前回の絵が写る）。
        const bool evaluationIdle = !m_renderer.Evaluator().IsEvaluating() && EditorPreviewSettled() && WalkModeSettled() &&
            m_cloudMasks[0].Idle() && m_cloudMasks[1].Idle() &&
            std::all_of(m_snowPlumeMasks.begin(), m_snowPlumeMasks.end(),
                        [](const auto& entry) { return entry.second->mask.Idle(); });
        const bool captureUi = !m_options.uiScreenshotPath.empty() &&
                               (m_frameCounter + 1) >= m_options.screenshotFrame && evaluationIdle &&
                               !m_assetThumbnails.HasPendingWork();
        if (captureUi) {
            m_device.RequestBackBufferCapture(m_options.uiScreenshotPath);
        } else if (m_screenshotPending) {
            m_screenshotPending = false;
            RequestScreenshot(m_unscaledScreenshot.stage == UnscaledScreenshotStage::Restoring);
        }

        // メインウィンドウの外へ出したパネル（グラフエディタなど）は、メインのコマンドリストを
        // 投入した後に描く。ImGui を描かなかったフレーム（デバイス消失）では描かない。
        m_device.EndFrame(m_options.benchmarkFrames == 0 && m_settings.Display().vsync, [&] {
            if (!deviceRemoved) m_imgui.RenderPlatformWindows();
        });

        // デバッグレイヤーが溜めた検証エラーをログ（とステータスバー）へ流す。
        // 汲まないとデバッガを繋がない限り誰の目にも触れない。
        m_device.DrainDebugMessages();
        if (m_viewportScreenshotPending) {
            m_viewportScreenshotPending = false;
            SaveViewportScreenshot();
        }
        if (m_remote.Running()) {
            // 評価が落ち着いたフレームが続いた数（get_evaluation と screenshot が待つ）。
            m_remoteEvaluationIdle = evaluationIdle;
            m_remoteSettledFrames = EvaluationSettled(evaluationIdle) ? m_remoteSettledFrames + 1 : 0;
            ProcessRemoteJobs(RemotePhase::AfterFrame);
        }
        ++m_frameCounter;
        if (m_options.benchmarkFrames && evaluationIdle && m_frameCounter >= 120) {
            if (!benchmarkStartFrame) {
                m_device.WaitForGpu();
                benchmarkStartFrame = m_frameCounter;
                benchmarkStart = std::chrono::steady_clock::now();
            } else if (m_frameCounter-benchmarkStartFrame >= m_options.benchmarkFrames) {
                m_device.WaitForGpu();
                const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now()-benchmarkStart).count();
                TG_LOG_INFO(ui::Tr("描画計測: %u frames, %.3f ms/frame, %.1f FPS, cloudReference=%d", "Render benchmark: %u frames, %.3f ms/frame, %.1f FPS, cloudReference=%d"),
                    m_options.benchmarkFrames, seconds*1000/m_options.benchmarkFrames,
                    m_options.benchmarkFrames/seconds, m_options.referenceCloudLighting ? 1 : 0);
                break;
            }
        }

        // 開発用のスクリーンショット。書き出したら終了する。
        if (captureUi) {
            break;
        }
        if (!m_options.screenshotPath.empty() && m_frameCounter >= nextScreenshotFrame &&
            evaluationIdle) {
            m_device.WaitForGpu();
            auto path = m_options.screenshotPath;
            if (m_options.screenshotCount > 1) {
                path = path.parent_path() / (path.stem().wstring() + L"_" +
                    std::to_wstring(capturedScreenshots) + path.extension().wstring());
            }
            m_renderer.SaveOutputToPng(m_device, path);
            if (++capturedScreenshots >= m_options.screenshotCount) break;
            nextScreenshotFrame = static_cast<uint64_t>(m_frameCounter) + m_options.screenshotInterval;
        }

        // ノードカタログ。設定の行を集め終えたら書いて終了する。
        if (!m_options.catalogPath.empty() && m_propertyProbeDone) {
            return io::ProjectWorkspace::WriteJson(std::filesystem::absolute(m_options.catalogPath),
                                                   BuildNodeCatalog()) ? 0 : 1;
        }

        // 評価のレポート。落ち着いた状態が続いてから（評価器の起動が 1 フレームずつずれるため）、
        // または時間切れで書いて終了する。終了コードは 0: 問題なし、2: 問題あり、1: 書けなかった。
        if (!m_options.reportPath.empty()) {
            constexpr uint32_t kSettledFrames = 10;
            constexpr double kTimeoutSeconds = 600.0;
            m_reportSettledFrames = EvaluationSettled(evaluationIdle) ? m_reportSettledFrames + 1 : 0;
            const bool timedOut = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_reportStart).count() > kTimeoutSeconds;
            if (m_reportSettledFrames >= kSettledFrames && !m_propertyProbeDone) {
                // 次のフレームの UI で、設定の値が範囲の外にないかを見てから書く。
                m_propertyProbeRequested = true;
            } else if (m_reportSettledFrames >= kSettledFrames || timedOut) {
                m_device.WaitForGpu();
                bool reportOk = false;
                if (!WriteEvaluationReport(timedOut, reportOk)) return 1;
                return reportOk ? 0 : 2;
            }
        }

    }
    return 0;
}

const graph::CompiledCloud& Application::CompiledCloudNow() {
    if (m_compiledCloudRevision != m_graph.Revision()) {
        m_compiledCloudRevision = m_graph.Revision();
        m_compiledCloud = m_graph.CompileCloud();
    }
    return m_compiledCloud;
}

bool Application::PrepareCloudMask(CloudMaskSlot& slot, graph::GraphId maskNode, graph::GraphId maskPin) {
    if (maskPin && (slot.graphRevision != m_graph.TerrainRevision() ||
                    slot.pin != maskPin || slot.paintRevision != m_paintMasks.Revision())) {
        auto mask = m_graph.CompileLayersTo(maskNode, maskPin);
        // 分布専用の低解像度評価。地形プレビューの選択と独立したキャッシュ。
        // 表示用の灰色レンジではなく、分布用の正確な 0/1 を出力する。
        if (mask.layers.size() >= 2) {
            mask.layers[mask.layers.size()-2].baseColor = {0,0,0};
            mask.layers.back().baseColor = {1,1,1};
        }
        slot.sources = std::move(mask.maskOpSources);
        slot.stack.Layers() = std::move(mask.layers);
        slot.stack.MaskOps() = std::move(mask.maskOps);
        slot.stack.MarkDirty();
        slot.graphRevision = m_graph.TerrainRevision();
        slot.paintRevision = m_paintMasks.Revision();
    }
    slot.pin = maskPin;
    if (maskPin && slot.evaluator.Resolution() == 0) {
        if (!slot.evaluator.Create(m_device, 512, false)) return false;
        slot.evaluator.SetMeshFootprints(&m_meshFootprints);
    }
    return true;
}

// 波は合成に焼かないので、Liquid の設定をそのままレンダラへ渡す。水面の範囲は合成結果が持つ。
// Liquid が複数あっても模様は 1 つ（地形グラフの最初の有効な Liquid）。
void Application::PrepareWater() {
    renderer::PreviewRenderer::WaterSettings water;
    // 波の大きさ・速さ・向きと波打ち際はシーンに 1 組。最初の有効な Liquid、無ければ「水を描く」が入の
    // 最初の Lake から取る。**波の強さは場所ごと**（水の場が持つ）なので、ここでは有無（0 / 1）だけ渡す。
    const graph::Node* source = nullptr;
    for (const graph::Node& node : m_graph.Nodes()) {
        if (node.component != 0 || graph::IsBypassed(node)) continue;
        const auto* settings = std::get_if<graph::LayerNodeSettings>(&node.settings);
        if (settings == nullptr) continue;
        if (node.kind == graph::NodeKind::Liquid) {
            source = &node;
            break;
        }
        if (node.kind == graph::NodeKind::Lake && settings->layer.liquid.paintWater && source == nullptr) {
            source = &node;
        }
    }
    if (source != nullptr) {
        const auto& liquid = std::get_if<graph::LayerNodeSettings>(&source->settings)->layer.liquid;
        water.waveStrength = 1.0f;
        water.waveScaleMeters = std::max(liquid.waveScaleMeters, 0.1f);
        water.waveSpeed = std::max(liquid.waveSpeed, 0.0f);
        water.waveDirectionRadians = liquid.waveDirectionDegrees * DirectX::XM_PI / 180.0f;
        // 湖の波は決まった向きへ進めない（Lake には「向き」の設定も無い。揃えて流すと流れに見える）。
        water.waveDirectional = (source->kind == graph::NodeKind::Lake)
            ? 0.0f : std::clamp(liquid.waveDirectional, 0.0f, 1.0f);
        water.waveFacetSizeMeters = std::max(liquid.waveFacetSizeMeters, 0.0f);
        water.shoreFoam = std::clamp(liquid.shoreFoam, 0.0f, 1.0f);
        water.shoreRunupMeters = std::max(liquid.shoreRunupMeters, 0.0f);
        water.shoreSpacingMeters = std::max(liquid.shoreSpacingMeters, 1.0f);
        water.shoreWidthMeters = std::max(liquid.shoreWidthMeters, 0.0f);
    }
    // 川の流れ。Liquid と同じく、地形グラフの最初の有効な River の設定を使う。
    for (const graph::Node& node : m_graph.Nodes()) {
        if (node.kind != graph::NodeKind::River || node.component != 0 || graph::IsBypassed(node)) continue;
        const auto* settings = std::get_if<graph::LayerNodeSettings>(&node.settings);
        if (settings == nullptr) continue;
        const auto& river = settings->layer.river;
        water.riverWaveStrength = std::clamp(river.flowWaveStrength, 0.0f, 1.0f);
        water.riverWaveScaleMeters = std::max(river.flowWaveScaleMeters, 0.1f);
        water.riverSpeed = std::max(river.flowSpeed, 0.0f);
        water.riverFoam = std::clamp(river.flowFoam, 0.0f, 1.0f);
        break;
    }
    m_renderer.SetWater(water);
}

void Application::PrepareSnowPlumes() {
    // グラフの版が変わったときだけコンパイルし直す。m_snowPlumes は以降読むだけ。
    if (m_snowPlumesRevision != m_graph.Revision()) {
        m_snowPlumesRevision = m_graph.Revision();
        m_snowPlumes = m_graph.CompileSnowPlumes();
    }
    for (const auto& plume : m_snowPlumes) {
        auto& slot = m_snowPlumeMasks[plume.node];
        if (!slot) slot = std::make_unique<SnowPlumeSlot>();
        // 地形の編集や読み込みで上流が変わったら、マスクをコンパイルし直す（Model Scatter と同じ判定）。
        if (slot->documentRevision != m_graphStack.Revision()) {
            slot->mask.graphRevision = 0;
            slot->documentRevision = m_graphStack.Revision();
        }
        if (!PrepareCloudMask(slot->mask, plume.maskNode, plume.maskPin)) {
            TG_LOG_ERROR(ui::Tr("Snow Plume のマスク評価器を作れませんでした", "Could not create the Snow Plume mask evaluator"));
            slot->mask.pin = 0;
            continue;
        }
        // Wind Field は地形の実寸（m）で風を解くので、上流の実寸を渡す。
        if (plume.maskPin) {
            const auto* scale = m_graph.FindChainScale(plume.maskNode);
            slot->mask.stack.SetTerrainScale(scale ? scale->sizeMeters : m_renderer.PlaneSize(),
                                             scale ? scale->heightMeters : m_renderer.DisplacementScale());
        }
    }
    for (auto it = m_snowPlumeMasks.begin(); it != m_snowPlumeMasks.end();) {
        const bool used = std::any_of(m_snowPlumes.begin(), m_snowPlumes.end(),
                                      [&](const auto& plume) { return plume.node == it->first; });
        if (used) { ++it; continue; }
        if (it->second->mask.evaluator.Resolution() != 0) {
            m_device.WaitForGpu();
            it->second->mask.evaluator.Destroy(m_device);
        }
        it = m_snowPlumeMasks.erase(it);
    }
}

void Application::SubmitSnowPlumes() {
    std::vector<renderer::SnowPlumeDraw> draws;
    for (const auto& plume : m_snowPlumes) {
        if (OutputHidden(plume.node)) continue;  // 表示フラグで隠している（マスクは評価し続ける）
        const auto found = m_snowPlumeMasks.find(plume.node);
        if (found == m_snowPlumeMasks.end() || !found->second->mask.pin) continue;
        // 評価し直している間も、前回の結果で描き続ける（編集中に雪煙が点滅しないように）。
        const auto& evaluator = found->second->mask.evaluator;
        if (evaluator.EvaluatedRevision() == 0 || !evaluator.Textures().IsValid()) continue;
        const auto& s = plume.settings;
        renderer::SnowPlumeDraw draw;
        draw.maskIndex = evaluator.Textures().baseColor.SrvIndex();
        draw.windDirectionDegrees = plume.windDirection;
        draw.windSpeed = plume.windSpeed;
        draw.seedsPerSide = s.seedsPerSide; draw.sheets = s.sheets; draw.seed = s.seed;
        draw.threshold = s.threshold; draw.coverage = s.coverage;
        draw.lengthMeters = s.lengthMeters; draw.widthStart = s.widthStart; draw.widthEnd = s.widthEnd;
        draw.lift = s.lift; draw.sink = s.sink; draw.opacity = s.opacity; draw.puffSize = s.puffSize;
        draw.upwind = s.upwind; draw.slopeFollow = s.slopeFollow;
        draw.turbulence = s.turbulence; draw.gust = s.gust; draw.loopSeconds = s.loopSeconds;
        draw.anisotropy = s.anisotropy;
        draws.push_back(draw);
    }
    m_renderer.SetSnowPlumes(std::move(draws));
}

// 開発用オプションで動いているか。対話せずに書き出して終わる経路。
bool Application::Headless() const {
    if (m_options.benchmarkFrames) return true;
    return !m_options.screenshotPath.empty() || !m_options.uiScreenshotPath.empty() ||
           !m_options.exportDirectory.empty() || !m_options.saveProjectPath.empty() ||
           !m_options.reportPath.empty() || !m_options.catalogPath.empty();
}

void Application::DrawUi() {
    // アセットの未保存判定（RememberAssetStates）は編集の確定時に RefreshSceneDirty が
    // 更新する。毎フレーム全アセットを JSON へ書き出してハッシュを取り直さない。
    m_assetSelections.root = m_workspace.Root();
    m_assetSelections.owner = static_cast<uint64_t>(m_selectedGraphNode) ^
        (static_cast<uint64_t>(m_selectedMaterial + 1) << 32) ^ (static_cast<uint64_t>(m_selectedModel) << 16);
    m_assetSelections.thumbnail = [this](const std::filesystem::path& path) {
        return static_cast<uint64_t>(AssetThumbnailHandle(path));
    };
    AssetSelectionFrame selectionFrame(m_assetSelections);
    m_assetThumbnails.BeginRequests();
    // ショートカットはメニューを開いていなくても効かせたいので、先に見る。
    HandleShortcuts();

    // メニューバーを先に作ることで、メインビューポートの作業領域が
    // メニューバー分を差し引いた状態になる。既定のパネル配置がこれに依存する。
    if (ImGui::BeginMainMenuBar()) {
        DrawFileMenu();
        if (ImGui::BeginMenu(ui::Tr("編集", "Edit"))) {
            if (ImGui::MenuItem(ui::Tr("元に戻す", "Undo"), "Ctrl+Z", false, m_undoHistory.CanUndo())) {
                m_pendingHistoryStep = -1;
            }
            if (ImGui::MenuItem(ui::Tr("やり直す", "Redo"), "Ctrl+Y", false, m_undoHistory.CanRedo())) {
                m_pendingHistoryStep = 1;
            }
            ImGui::Separator();
            ImGui::TextDisabled("%s", ui::Tr("対象はグラフとマテリアル", "Applies to graphs and materials"));
            ImGui::EndMenu();
        }
        // ビューポートの表示に関わる切り替え（FPS / 統計 / ハイトの範囲）は
        // メニューではなくビューポート左上の「表示」ボタンに置く。
        if (ImGui::BeginMenu(ui::Tr("ウィンドウ", "Window"))) {
            if (ImGui::MenuItem(ui::Tr("レイアウトをリセット", "Reset Layout"))) {
                m_rebuildLayout = true;
            }
            ImGui::Separator();
            // 下のパネル（「アセット」が入っている枠）。畳むと枠のドックノードが空になり、
            // ビューポートが縦に広がる。設定に覚えさせる（区画の大きさと同じ扱い）。
            if (ImGui::MenuItem(ui::Tr("下のパネル", "Bottom Panel"), "Ctrl+B", &m_settings.Display().showAssetBand)) {
                m_settings.Save();
            }
            ImGui::SetItemTooltip("%s", ui::Tr("アセットが入っている枠を、同じ枠のタブ（グラフなど）ごと畳む",
                                         "Collapse the frame holding Assets, together with the other tabs in it (such as Graph)"));
            ImGui::Separator();
            // 開いていれば前へ出す（後ろへ回ったウィンドウを呼び戻す）。閉じるのはウィンドウの ×。
            if (ImGui::MenuItem(ui::Tr("グラフエディタ", "Graph Editor"), "Ctrl+G")) ShowGraphEditor();
            ImGui::MenuItem(ui::Tr("マテリアルプレビュー", "Material Preview"), nullptr, &m_showMaterialSphere);
            if (ImGui::MenuItem(ui::Tr("マテリアルグラフエディタ", "Material Graph Editor")))
                m_materialGraphEditor.show = m_materialGraphEditor.focus = true;
            if (ImGui::MenuItem(ui::Tr("植生グラフエディタ", "Vegetation Graph Editor")))
                m_vegetationGraphEditor.show = m_vegetationGraphEditor.focus = true;
            if (ImGui::MenuItem(ui::Tr("建物グラフエディタ", "Building Graph Editor")))
                m_buildingGraphEditor.show = m_buildingGraphEditor.focus = true;
            ImGui::MenuItem(ui::Tr("モデルプレビュー", "Model Preview"), nullptr, &m_showModelPreview);
            ImGui::MenuItem(ui::Tr("テクスチャプレビュー", "Texture Preview"), nullptr, &m_showTexturePreview);
            ImGui::MenuItem(ui::Tr("境界マテリアル", "Boundary Material"), nullptr, &m_showBoundaryPreview);
            ImGui::MenuItem(ui::Tr("作業用IBL", "Work IBL"), nullptr, &m_showSkyPreview);
            if (ImGui::MenuItem(ui::Tr("参照ビューア", "Reference Viewer"), nullptr, &m_showReferenceViewer) && m_showReferenceViewer)
                m_referenceIndexDirty = true;
            ImGui::MenuItem(ui::Tr("情報", "Info"), nullptr, &m_showInfo);
            ImGui::MenuItem(ui::Tr("設定", "Settings"), nullptr, &m_showSettings);
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }

    // パネルはすべてドックへ収める。絶対座標で置くと、ウィンドウの大きさが
    // 変わったときや、別の大きさで保存された ini を読んだときに画面外へはみ出す。
    // ドックスペースの ID には版を付ける。**パネルを増減したら版を上げること。**
    // ID が変われば ini に配置が無い状態になり、既定レイアウトが組み直される。
    // 上げないと、新しいパネルがどこにも入らず浮いたままになる。
    const ImGuiID dockspaceId = ImGui::GetID("TerrainGraphDockSpace_v22");

    // ステータスバーもメニューバーと同じく、先に作って作業領域を狭めておく。
    DrawStatusBar();

    // ini にドックの配置が無ければ既定レイアウトを組む。
    // DockSpaceOverViewport がノードを作る前に判定すること。
    if (!m_layoutChecked) {
        m_layoutChecked = true;
        m_rebuildLayout = (ImGui::DockBuilderGetNode(dockspaceId) == nullptr);
    }
    if (m_rebuildLayout) {
        m_rebuildLayout = false;
        BuildDefaultLayout(dockspaceId);
    }

    ImGui::DockSpaceOverViewport(dockspaceId, ImGui::GetMainViewport());

    DrawViewportPanel();
    // 下のパネルを畳んでいる間は、「アセット」と同じ枠にタブで入っているパネルも出さない
    // （HiddenWithAssetBand）。枠のタブが 1 つでも残ると、帯の高さがビューポートへ戻らない。
    // ビューポートの後に描く（同じ枠のタブで、前面はビューポートのまま）。
    // タブが重なる枠では、**最初に submit したパネルが前面のタブになり、
    // タブは submit した順に並ぶ**（ini に配置が無いとき）。
    if (!HiddenWithAssetBand("###SceneHierarchy")) DrawSceneHierarchy();
    // グラフエディタは別ウィンドウ。開発用の撮影では、グラフを見る指定があるときだけ最初から開く。
    if (m_frameCounter <= 1 && Headless() &&
        (m_options.selectNode != 0 || m_options.focusWindow == "Graph" || m_options.focusWindow == "GraphEditor" ||
         m_options.channelPreview >= 0)) {
        m_showGraphEditor = true;
    }
    m_editorViewVisible = false;
    if (m_showGraphEditor && !HiddenWithAssetBand("###GraphEditor")) DrawGraphPanel();
    // グラフエディタを閉じたら、プレビューは出力へ戻す（メインのビューポートが途中のノードを出さないように）。
    if (!m_showGraphEditor && m_previewGraphNode != 0) {
        m_previewGraphNode = 0;
        m_previewGraphPin = 0;
    }
    // 単独で開いた地形は、グラフエディタを閉じたら終える（シーンのグラフへ戻す）。未保存の編集が
    // あるうちは閉じさせず、保存か破棄を選んでもらう。
    if (!m_showGraphEditor && DetachedTerrain() && !Headless() && m_pendingPreviewFinish == 0) {
        RefreshSceneDirty();
        if (IsAssetDirty(m_componentPreviewPath)) {
            ShowGraphEditor();
            TG_LOG_WARN(ui::Tr("未保存の編集があります。「保存」か「破棄して閉じる」を選んでください",
                               "There are unsaved edits. Choose Save or Discard & Close"));
        } else {
            m_pendingPreviewFinish = 2;
        }
    }
    // 下のパネルは畳める。出さなければドックノードが空になり、中央（ビューポート）が
    // その高さをもらう。ウィンドウはドック先を覚えているので、戻せば同じ所へ入る。
    if (m_settings.Display().showAssetBand) {
        DrawAssetBrowser();
    }
    if (!HiddenWithAssetBand("###PreviewSettings")) DrawMaterialPanel();
    if (!HiddenWithAssetBand("###Lighting")) DrawLightingPanel();
    if (!HiddenWithAssetBand("###Character")) DrawCharacterPanel();

    DrawMaterialSphereWindow();
    DrawMaterialGraphEditor();
    DrawVegetationGraphEditor();
    DrawBuildingGraphEditor();
    DrawModelPreviewWindow();
    DrawTexturePreviewWindow();
    DrawBoundaryPreviewWindow();
    DrawSkyPreviewWindow();
    DrawSceneSwitchDialog();
    DrawAssetDeleteDialog();
    if (!HiddenWithAssetBand("###ReferenceViewer")) DrawReferenceViewer();
    DrawAssetRevertDialog();
    DrawSceneDuplicateDialog();
    // 削除確認の「代わり」は確認モーダルの中で重ねる。天球の差し替えはここで出す。
    if (m_assetPickerPurpose == AssetPickerPurpose::SceneSky) DrawAssetPicker();
    DrawInfoWindow();
    DrawSettingsWindow();
    DrawExportWindow();

    // 開発用。最初の数フレームでウィンドウが出そろってから前面にする。
    if (!m_options.focusWindow.empty() && m_frameCounter == 10) {
        // 「Graph」は、グラフのパネルが右カラムにあった頃の名前。グラフエディタを指す。
        const std::string focusName = m_options.focusWindow == "Graph" ? "GraphEditor" : m_options.focusWindow;
        ImGui::SetWindowFocus(("###" + focusName).c_str());
        // マテリアルプレビューは既定で閉じているので、指定されたら開く（開いた窓は前面に出る）。
        if (focusName == "MaterialPreview") m_showMaterialSphere = true;
    }

    // 入力・ドラッグ中は作業用コピーだけを更新。フォーカスが外れたら一度反映する。
    if (!ImGui::IsAnyItemActive()) CommitMaterialEdit();

    // 遠隔操作の編集。パネルの描画の後、アンドゥの段を畳む前に行い、1 つの要求を 1 段にする。
    // 使う人がウィジェットを掴んでいる間は次のフレームへ回す（その段に混ざらないように）。
    if (!ImGui::IsAnyItemActive()) ProcessRemoteJobs(RemotePhase::InFrame);

    // --- アンドゥの段を畳む -------------------------------------------------
    // パネルは変更を見つけると m_documentDirty を立てるだけにしておき、
    // ここで 1 フレームぶんをまとめて 1 段にする。
    //
    // 変更後に気づく作りなので、積むのは「1 つ前に確定した状態」。
    // 掴んでいるウィジェットの ID を渡すことで、スライダーのドラッグが
    // 1 段に収まる（毎フレーム変更が来ても ID は変わらない）。
    const auto activeWidget = static_cast<uint32_t>(ImGui::GetActiveID());
    bool sceneDirtyRefreshed = false;
    if (m_documentDirty) {
        m_documentDirty = false;
        // 直前の編集の続き（ドラッグを離した時点の経路の計算し直しなど）は、
        // 直前の段の ID を渡して同じ段に畳む。
        const uint32_t editId = m_documentJoinsEdit ? m_undoHistory.LastEditId() : activeWidget;
        m_documentJoinsEdit = false;
        // 直後に写し直すので、控えは複製せずに履歴へ移す。
        m_undoHistory.Push(std::move(m_committed), editId);
        m_committed = CaptureDocument();
        // 古い段が押し出されると、そこでしか参照されていなかったマスクが浮く。
        m_pendingPaintSweep = true;
        // 未保存の判定はグラフの書き出しを通すので、スライダーのドラッグ中（毎フレーム変更が来る）は
        // 見ない。離した時点は下の「掴んでいたものが離れた」で映す。
        if (activeWidget == 0) {
            RefreshSceneDirty();
            sceneDirtyRefreshed = true;
        }
    }
    // 掴んでいたものが離れたら、次の編集は別の段にする。
    if (activeWidget == 0) {
        m_undoHistory.EndEdit();
        // ノードの移動のように段を積まない編集も、離した時点で未保存の判定へ映す。
        if (m_lastActiveWidget != 0 && !sceneDirtyRefreshed) RefreshSceneDirty();
    }
    m_lastActiveWidget = activeWidget;

    // **撮影するフレームには通知を描かない。** 直前の通知が写り込んでしまう。
    // 他のウィンドウより後に描くことで最前面に出す。
    if (!m_screenshotPending) {
        m_toasts.Draw();
    }
    // --dump-catalog / --evaluate-report の設定の行の調べもの。
    const bool catalogReady = !m_options.catalogPath.empty() && m_frameCounter >= 3;
    if ((catalogReady || m_propertyProbeRequested) && !m_propertyProbeDone) RunPropertyProbes();
}

// 既定のドックレイアウト。
//
//   +--------------------------------+------------------+
//   | ビューポート                    | グラフ            |
//   |                                | プレビュー設定     |
//   |                                | ライティング         |
//   +---------------+----------------+                  |
//   | テクスチャ     | マテリアル / 天球 |                  |
//   +---------------+----------------+------------------+
//
// 比率で組むので、ウィンドウの大きさが変わってもパネルははみ出さない。
// 下のパネル（ウィンドウ > 下のパネル、Ctrl+B）を畳んでいる間、この名前のウィンドウも隠すか。
// 「アセット」と同じドックノードにタブで入っているものが対象（利用者がグラフなどを帯へ移した配置）。
// まだ一度も出していないウィンドウは、ini に残っているドック先で判定する。
bool Application::HiddenWithAssetBand(const char* windowName) {
    if (m_settings.Display().showAssetBand) return false;
    const auto dockOf = [](const char* name) -> ImGuiID {
        if (const ImGuiWindow* window = ImGui::FindWindowByName(name)) return window->DockId;
        if (const ImGuiWindowSettings* saved = ImGui::FindWindowSettingsByID(ImHashStr(name))) {
            return saved->DockId;
        }
        return 0;
    };
    const ImGuiID band = dockOf("###Assets");
    return band != 0 && dockOf(windowName) == band;
}

void Application::BuildDefaultLayout(ImGuiID dockspaceId) {
    ImGui::DockBuilderRemoveNode(dockspaceId);
    ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
    // 分割する前に大きさを入れておかないと、分割比が当てにならない。
    ImGui::DockBuilderSetNodeSize(dockspaceId, ImGui::GetMainViewport()->WorkSize);

    ImGuiID center = dockspaceId;
    ImGuiID right = 0;
    ImGuiID bottom = 0;
    // **カラムは右の 1 本だけにする。** 左右に分けると 1 本あたりが狭くなる。
    // 幅は「ラベル：値」の行が窮屈にならない範囲で**できるだけ細く**取る。
    // パネルは中を上下に割って使うので、横幅を広く取る理由がない。
    // 余った幅はビューポートへ回す（素材の見え方を確かめるのが主目的）。
    ImGui::DockBuilderSplitNode(center, ImGuiDir_Right, 0.26f, &right, &center);
    // アセットの帯。**右カラムを切り出した後の center を割る**ので、
    // 帯はビューポートの真下だけに伸び、右カラムの下へは回り込まない。
    ImGui::DockBuilderSplitNode(center, ImGuiDir_Down, 0.28f, &bottom, &center);

    ImGui::DockBuilderDockWindow("###Viewport", center);
    // 合成結果のチャンネルを 1 枚の絵で見るパネル。ビューポートと同じ枠のタブ（前面はビューポート）。
    // アセット帯の左にフォルダ階層、右にその内容を表示する。
    ImGui::DockBuilderDockWindow("###Assets", bottom);
    // 右カラムへタブで重ねる。縦に積むと 1 枚あたりが短くなり、
    // どれもスクロールしないと全体が見えなくなる。
    // **グラフはここに置かない。** メインウィンドウはシーン全体を見る場所で、グラフの編集は
    // 別ウィンドウのグラフエディタ（DrawGraphPanel）で行う。
    ImGuiID hierarchy = 0;
    ImGui::DockBuilderSplitNode(right, ImGuiDir_Up, 0.22f, &hierarchy, &right);
    ImGui::DockBuilderDockWindow("###SceneHierarchy", hierarchy);
    ImGui::DockBuilderDockWindow("###PreviewSettings", right);
    ImGui::DockBuilderDockWindow("###Lighting", right);
    ImGui::DockBuilderDockWindow("###Character", right);

    ImGui::DockBuilderFinish(dockspaceId);

}

void Application::PushStatus(LogLevel level, const char* text) {
    if (text == nullptr) {
        return;
    }
    if (!m_options.reportPath.empty() && level != LogLevel::Info) m_reportLog.emplace_back(level, text);
    // 遠隔操作の口を開いている間は、操作の結果に添えるためにログを控える（古いものから捨てる）。
    if (m_remote.Running()) {
        constexpr size_t kRemoteLogLimit = 500;
        m_remoteLog.push_back({++m_remoteLogSequence, level, text});
        if (m_remoteLog.size() > kRemoteLogLimit) m_remoteLog.pop_front();
    }
    m_status.text = text;
    m_status.level = level;
    m_status.time = std::chrono::steady_clock::now();
    m_status.valid = true;
}

// 画面下端のステータスバー。操作モード・評価中の状態と直近の通知を表示する。
//
// メニューバーと同じ仕組み（BeginViewportSideBar）で作業領域を狭めるので、
// **ドックスペースより前に呼ぶこと。** 後だとドックがバーの下へはみ出す。
void Application::DrawStatusBar() {
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoScrollbar |
                                        ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_MenuBar;

    if (ImGui::BeginViewportSideBar("##statusBar", viewport, ImGuiDir_Down,
                                    ImGui::GetFrameHeight(), kFlags)) {
        if (ImGui::BeginMenuBar()) {
            // --- 左: いまのモードと直近の通知 -------------------------------
            // 遠隔操作（MCP）の口を開いている間は、外から編集されうることを常に見せる。
            // 待ち受け中は控えめに、繋がっている間と依頼を処理している間はモードと同じ色で。
            // 依頼を処理している間はその内容を出し、終わった後も少し残す（多くは 1 フレームで終わる）。
            if (m_remote.Running()) {
                const bool busy = !m_remoteJobs.empty();
                const bool connected = m_remote.Connected();
                const RemoteActivity* recent = nullptr;
                if (!busy && !m_remoteActivity.empty() &&
                    std::chrono::duration<float>(std::chrono::steady_clock::now() - m_remoteActivity.back().finished).count() <
                        kRemoteActivityHoldSeconds)
                    recent = &m_remoteActivity.back();
                std::string text;
                if (busy) text = "MCP: " + m_remoteJobs.front().label + "…";
                else if (recent != nullptr)
                    text = "MCP: " + recent->label + (recent->error.empty() ? "" : ui::Tr("（失敗）", " (failed)"));
                else text = connected ? ui::Tr("MCP 接続中", "MCP connected") : "MCP";
                ImU32 color = ImGui::GetColorU32((busy || connected) ? ImGuiCol_CheckMark : ImGuiCol_TextDisabled);
                if (recent != nullptr && !recent->error.empty()) color = ui::WarnColor();
                ImGui::PushStyleColor(ImGuiCol_Text, color);
                ImGui::TextUnformatted(text.c_str());
                ImGui::PopStyleColor();
                if (ImGui::IsItemHovered() && ImGui::BeginTooltip()) {
                    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 40.0f);
                    ImGui::Text(ui::Tr("遠隔操作の口を開いています（\\\\.\\pipe\\%ls）。%s\n設定 > 遠隔操作 で閉じられる",
                                       "The remote control pipe is open (\\\\.\\pipe\\%ls). %s\nClose it in Settings > Remote Control"),
                                m_remotePipe.c_str(),
                                connected ? ui::Tr("MCP サーバが繋いでいる", "An MCP server is connected")
                                          : ui::Tr("MCP サーバの接続を待っている", "Waiting for an MCP server"));
                    // 直近の依頼（新しいものが上）。失敗は理由を添えて警告の色で。
                    if (!m_remoteActivity.empty()) {
                        ImGui::Separator();
                        for (auto it = m_remoteActivity.rbegin(); it != m_remoteActivity.rend(); ++it) {
                            std::tm local = {};
                            ::localtime_s(&local, &it->time);
                            char clock[16] = {};
                            std::strftime(clock, sizeof(clock), "%H:%M:%S", &local);
                            if (it->error.empty()) {
                                ImGui::Text("%s  %s", clock, it->label.c_str());
                            } else {
                                ImGui::PushStyleColor(ImGuiCol_Text, ui::WarnColor());
                                ImGui::Text(ui::Tr("%s  %s（失敗: %s）", "%s  %s (failed: %s)"), clock, it->label.c_str(),
                                            it->error.c_str());
                                ImGui::PopStyleColor();
                            }
                        }
                    }
                    ImGui::PopTextWrapPos();
                    ImGui::EndTooltip();
                }
                ImGui::TextDisabled("|");
            }
            // モードでビューポートの操作が変わるので、常に見える場所へ出す。
            if (const compositor::MaterialLayer* paintLayer = CurrentPaintLayer();
                paintLayer != nullptr) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetColorU32(ImGuiCol_CheckMark));
                ImGui::Text(ui::Tr("ペイント中: %s", "Painting: %s"), paintLayer->name.c_str());
                ImGui::PopStyleColor();
                ImGui::TextDisabled("|");
            }
            // パスを編集している間は左クリックが点を置く。ペイントと同じく常に見せる。
            if (const graph::Node* pathNode = CurrentPathNode(); pathNode != nullptr) {
                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetColorU32(ImGuiCol_CheckMark));
                ImGui::TextUnformatted(ui::Tr("パス編集中", "Editing path"));
                ImGui::PopStyleColor();
                ImGui::TextDisabled("|");
            }
            // シーンの読み込みは次のフレームの頭で同期的に行う。その間は画面が止まるので、
            // 直前のフレームで理由を見せておく。
            if (m_sceneLoadAnnounced) {
                ImGui::TextDisabled("%s", ui::Tr("シーンを読み込み中…", "Loading scene…"));
                ImGui::TextDisabled("|");
            } else if (m_sceneLoadSeconds >= 0.0f) {
                // 読み込み後の通知は後続のログで流れるので、時間はここに残す。
                ImGui::TextDisabled(ui::Tr("読み込み %.2f 秒", "Loaded in %.2f s"), m_sceneLoadSeconds);
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("%s", ui::Tr("直近のシーン読み込みに掛かった時間", "Time taken by the last scene load"));
                }
                ImGui::TextDisabled("|");
            }
            // 合成の評価はコンピュートキューで走る。見えている絵が古い間はここで分かる。
            if (m_renderer.Evaluator().IsEvaluating()) {
                ImGui::TextDisabled("%s", ui::Tr("合成を評価中…", "Evaluating…"));
                ImGui::TextDisabled("|");
            }

            if (m_status.valid) {
                const auto age = std::chrono::duration<float>(
                                     std::chrono::steady_clock::now() - m_status.time)
                                     .count();
                // 情報は流れて消える。警告とエラーは次の通知まで残す。
                const bool keep = (m_status.level != LogLevel::Info) || (age < kStatusHoldSeconds);
                if (keep) {
                    ImU32 color = ImGui::GetColorU32(ImGuiCol_TextDisabled);
                    if (m_status.level == LogLevel::Warn) {
                        color = ui::WarnColor();
                    } else if (m_status.level == LogLevel::Error) {
                        color = ui::ErrorColor();
                    }
                    ImGui::PushStyleColor(ImGuiCol_Text, color);
                    ImGui::TextUnformatted(m_status.text.c_str());
                    ImGui::PopStyleColor();
                    if (ImGui::IsItemHovered()) {
                        // 長い通知（パスなど）は切れるので、全文はここで読む。
                        ImGui::SetTooltip("%s", m_status.text.c_str());
                    }
                }
            }

            ImGui::EndMenuBar();
        }
    }
    ImGui::End();
}

float Application::DesiredUiScale() const {
    const io::UiSettings& ui = m_settings.Ui();
    return ui.followSystemScale ? m_imgui.MonitorScale() : ui.manualScale;
}

namespace {

// 拡大率を掛けた大きさ。動画やテクスチャの都合で偶数に丸める。
uint32_t ScaledClientSize(uint32_t base, float scale) {
    const auto scaled = static_cast<uint32_t>(std::lround(static_cast<float>(base) * scale));
    return (scaled + 1u) & ~1u;
}

}  // namespace

uint32_t Application::DefaultClientWidth() const {
    return ScaledClientSize(kInitialWidth, m_imgui.UiScale());
}

uint32_t Application::DefaultClientHeight() const {
    return ScaledClientSize(kInitialHeight, m_imgui.UiScale());
}

// UI を拡大したぶんウィンドウも大きくする。こうすると**作業面積（論理サイズ）が
// 1920x1080 のまま**で、文字と部品だけが大きくなる。
// 拡大率だけ上げるとパネルが窮屈になるので、既定では大きさを揃える。
void Application::ApplyUiScale() {
    // 文字サイズは拡大率と別に効く。ウィンドウの大きさは変えない
    // （作業面積は拡大率で決まるもので、文字の大小で動かすものではない）。
    m_imgui.SetFontSize(static_cast<float>(m_settings.Ui().fontSize));

    // Shift + F12 の撮影が拡大率を一時的に 100% にしている間は、設定の値へ戻さない。
    if (m_unscaledScreenshot.stage != UnscaledScreenshotStage::None) {
        return;
    }
    const float desired = DesiredUiScale();
    if (std::abs(desired - m_imgui.UiScale()) < 0.001f) {
        return;
    }

    m_imgui.SetUiScale(desired);
    m_window.ResizeClient(DefaultClientWidth(), DefaultClientHeight());
}

// 文字列はその都度 ui::Tr で選ぶので、切り替えは次のフレームから全体に効く。
// ウィンドウの ID は `###` 以降で固定しているので、ドッキングの配置は崩れない。
void Application::ApplyUiLanguage() {
    ui::SetLanguage(m_settings.Ui().language == io::UiLanguage::English ? ui::Language::English
                                                                       : ui::Language::Japanese);
    UpdateWindowTitle();
}

// アプリの設定。プロジェクトには保存しない（`%LOCALAPPDATA%` の settings.json）。
//
// ドックへは収めない。常設パネルは「何を作るか」に関わるものだけにして、
// たまにしか触らない設定で作業面積を食わない。
void Application::DrawSettingsWindow() {
    if (!m_showSettings) {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(ui::Scaled(460.0f), ui::Scaled(620.0f)),
                             ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(ui::Tr("設定###Settings", "Settings###Settings"), &m_showSettings)) {
        ImGui::End();
        return;
    }

    io::UiSettings& ui = m_settings.Ui();
    bool changed = false;

    ui::SectionHeader("UI",
                      ui::Tr("拡大するとウィンドウも同じ倍率で大きくなる（作業面積は変わらない）" "\n"
                      "パネルの幅は ini にピクセルで残る。ずれたら ウィンドウ > レイアウトをリセット",
                      "Scaling up also enlarges the window by the same factor "
                      "(the working area stays the same)" "\n"
                      "Panel widths are kept in pixels in the ini. "
                      "If they drift, use Window > Reset Layout"));
    if (ui::BeginPropertyTable("settingsUiRows")) {
        // 言語の名前はどちらの言語でも訳さない（読めない言語に切り替えても戻せるように）。
        static const char* const kLanguageLabels[] = {"日本語", "English"};
        int language = static_cast<int>(ui.language);
        if (ui::PropertyCombo(ui::Tr("言語", "Language"), &language, kLanguageLabels,
                              IM_ARRAYSIZE(kLanguageLabels), 0,
                              ui::Tr("UI の表示言語。英語のほうが自然な語（ノード名など）はどちらでも英語",
                                     "Display language of the UI. Terms that read better in English "
                                     "(node names etc.) stay in English"))) {
            ui.language = static_cast<io::UiLanguage>(language);
            ApplyUiLanguage();
            changed = true;
        }

        ui::PropertyValue(ui::Tr("表示スケール", "Display Scale"), "%.0f%%  (Windows)",
                          m_imgui.MonitorScale() * 100.0f);

        const io::UiSettings defaults;
        changed |= ui::PropertyBool(ui::Tr("スケール追従", "Follow Scale"), &ui.followSystemScale,
                                    defaults.followSystemScale,
                                    ui::Tr("Windows の表示スケール（DPI）に UI の大きさを合わせる。"
                                           "切ると常に 100% で描く",
                                           "Match the UI size to the Windows display scale (DPI). "
                                           "When off, the UI is always drawn at 100%"));

        if (!ui.followSystemScale) {
            static const char* const kScaleLabels[] = {"100%", "125%", "150%", "200%"};
            constexpr float kScaleValues[] = {1.0f, 1.25f, 1.5f, 2.0f};
            int selected = 0;
            for (int i = 0; i < IM_ARRAYSIZE(kScaleValues); ++i) {
                if (std::abs(kScaleValues[i] - ui.manualScale) < 0.01f) {
                    selected = i;
                }
            }
            if (ui::PropertyCombo(ui::Tr("拡大率", "Scale"), &selected, kScaleLabels,
                                  IM_ARRAYSIZE(kScaleLabels), 0,
                                  ui::Tr("UI の大きさ。ウィンドウの大きさは変わらない",
                                         "Size of the UI. The working area stays the same"))) {
                ui.manualScale = kScaleValues[selected];
                changed = true;
            }
        }

        // 文字だけの大きさ。拡大率と違って余白や部品幅は変わらないので、
        // 「情報量は増やしたいが文字は読みたい」という詰め方の調整に使える。
        // ラベルは短く保つ。ラベル列に収まらないと途中で切れる。
        changed |= ui::PropertyInt(ui::Tr("文字サイズ", "Font Size"), &ui.fontSize,
                                   static_cast<int>(ui::kMinFontSize),
                                   static_cast<int>(ui::kMaxFontSize), defaults.fontSize,
                                   ui::Tr("UI 全体の文字の大きさ（px）。拡大率とは別に掛かる。"
                                          "部品の高さは文字から決まるので、行の高さも一緒に変わる",
                                          "Text size of the whole UI (px), applied on top of the scale. "
                                          "Row heights follow the text size"));
        ui::EndPropertyTable();
    }

    ui::SectionHeader(ui::Tr("ウィンドウ", "Window"));
    if (ui::BeginPropertyTable("settingsWindowRows")) {
        ui::PropertyValue(ui::Tr("描画サイズ", "Render Size"), "%u x %u", m_device.Width(),
                          m_device.Height());
        ui::PropertyLabelEmpty("windowReset");
        // 録画やスクリーンショットの解像度を揃えるために、既定へ戻す手段を残す。
        if (ui::Button(ui::Tr("既定の大きさに戻す", "Reset Size"), ui::kWideButtonWidth)) {
            m_window.ResizeClient(DefaultClientWidth(), DefaultClientHeight());
        }
        ui::PropertyEnd();
        ui::EndPropertyTable();
    }
    // 引数の並びはどちらの言語でも同じにする（書式だけを差し替えるため）。
    ui::HintText(ui::Tr("既定は %u x %u（%u x %u の %.0f%%）", "Default is %u x %u (%u x %u at %.0f%%)"),
                 DefaultClientWidth(), DefaultClientHeight(), kInitialWidth, kInitialHeight,
                 m_imgui.UiScale() * 100.0f);

    ui::SectionHeader(ui::Tr("表示", "Display"));
    if (ui::BeginPropertyTable("settingsDisplayRows")) {
        // **設定を直接編集する。** 写しを経由すると、書き戻しを 1 つ忘れただけで
        // 「画面では変わったのに次回の起動で戻る」という壊れ方をする。
        io::DisplaySettings& display = m_settings.Display();
        const io::DisplaySettings defaults;
        bool displayChanged = false;
        displayChanged |= ui::PropertyBool(ui::Tr("垂直同期", "VSync"), &display.vsync, defaults.vsync);

        // FPS の上限。**値が少数の離散値なので、スライダーではなく選択にする。**
        // 「60 に合わせたつもりが 59」のような外れ方をしない。
        static const ui::LocalizedText kLimitLabels[] = {
            {"制限なし", "Unlimited"}, {"144", "144"}, {"120", "120"}, {"60", "60"}, {"30", "30"}};
        constexpr int kLimitValues[] = {0, 144, 120, 60, 30};
        const auto findLimit = [&kLimitValues](int fps) {
            for (int i = 0; i < IM_ARRAYSIZE(kLimitValues); ++i) {
                if (kLimitValues[i] == fps) {
                    return i;
                }
            }
            return 0;
        };

        int limit = findLimit(display.frameRateLimit);
        if (ui::PropertyCombo(ui::Tr("FPS 上限", "FPS Limit"), &limit, ui::Tr(kLimitLabels).data(),
                              IM_ARRAYSIZE(kLimitLabels), 0,
                              ui::Tr("前面にあるときの上限。垂直同期が入っていれば、"
                                     "モニタのリフレッシュレートとの低いほうが効く",
                                     "Limit while in the foreground. With VSync on, "
                                     "the lower of this and the monitor refresh rate applies"))) {
            display.frameRateLimit = kLimitValues[limit];
            displayChanged = true;
        }

        static const ui::LocalizedText kInactiveLabels[] = {
            {"制限なし", "Unlimited"}, {"30", "30"}, {"10", "10"}, {"5", "5"}};
        constexpr int kInactiveValues[] = {0, 30, 10, 5};
        int inactive = 0;
        for (int i = 0; i < IM_ARRAYSIZE(kInactiveValues); ++i) {
            if (kInactiveValues[i] == display.inactiveFrameRateLimit) {
                inactive = i;
            }
        }
        if (ui::PropertyCombo(ui::Tr("背面のとき", "In Background"), &inactive,
                              ui::Tr(kInactiveLabels).data(), IM_ARRAYSIZE(kInactiveLabels), 2,
                              ui::Tr("他のウィンドウの後ろにあるときの上限。"
                                     "見えていない絵に GPU を回し続けないための設定。"
                                     "完全には止めないので、シェーダのホットリロードは効いたまま",
                                     "Limit while behind other windows, so the GPU does not keep "
                                     "drawing what nobody sees. Rendering never stops completely, "
                                     "so shader hot reload keeps working"))) {
            display.inactiveFrameRateLimit = kInactiveValues[inactive];
            displayChanged = true;
        }
        displayChanged |= ui::PropertyBool(ui::Tr("ホットリロード", "Hot Reload"), &display.hotReload,
                                           defaults.hotReload,
                                           ui::Tr("shaders/ の更新を検出して PSO を作り直す",
                                                  "Rebuild PSOs when files in shaders/ change"));
        // 背景色はバックバッファ（非 sRGB）へそのまま書く表示色なので、
        // リニア変換は挟まない。
        displayChanged |= ui::PropertyColor(ui::Tr("背景色", "Background"), display.clearColor,
                                            kDefaultClearColor);
        if (displayChanged) {
            // design-guide の「設定ウィンドウ」に従い、変えたらその場で書く。
            // 直接編集しているので、ここで写し戻す必要はない。
            changed = true;
        }
        ui::EndPropertyTable();
    }

    ui::SectionHeader(ui::Tr("遠隔操作", "Remote Control"),
                      ui::Tr("起動中のアプリを LLM（MCP サーバ terrain_graph_mcp.exe）から操作する口。"
                             "名前付きパイプでこの PC の中からだけ受ける" "\n"
                             "ノードの作成・設定・接続、パスの編集、評価の結果とスクリーンショットを頼める。"
                             "編集はアンドゥに積まれ、未保存になる",
                             "Lets an LLM (the MCP server terrain_graph_mcp.exe) operate the running app "
                             "through a named pipe, from this PC only" "\n"
                             "It can create, set and connect nodes, edit paths, and read evaluation results "
                             "and screenshots. Edits go on the undo history and stay unsaved"));
    if (ui::BeginPropertyTable("settingsRemoteRows")) {
        const io::RemoteSettings defaults;
        changed |= ui::PropertyBool(ui::Tr("有効", "Enabled"), &m_settings.Remote().enabled, defaults.enabled,
                                    ui::Tr("パイプを開いて要求を受け付ける", "Open the pipe and accept requests"));
        if (m_remote.Running()) {
            // 起動引数（--remote-control）で開いたときは、設定が切れていても開いている。
            ui::PropertyValue(ui::Tr("状態", "State"), "%s%s",
                              m_remote.Connected() ? ui::Tr("接続中", "Connected") : ui::Tr("待ち受け中", "Listening"),
                              m_options.remoteControl ? ui::Tr("（起動引数）", " (command line)") : "");
            ui::PropertyValue(ui::Tr("パイプ", "Pipe"), "\\\\.\\pipe\\%ls", m_remotePipe.c_str());
        } else if (!m_remoteError.empty()) {
            ui::PropertyValue(ui::Tr("状態", "State"), "%s", m_remoteError.c_str());
        }
        ui::EndPropertyTable();
    }

    if (changed) {
        // 次のフレームの頭で拡大率を反映し、設定を書き出す。
        m_settings.Save();
    }

    ImGui::End();
}

// 実行状況の情報。常設ドックの面積を使わず、必要なときだけメニューから開く。
void Application::DrawInfoWindow() {
    if (!m_showInfo) {
        return;
    }

    ImGui::SetNextWindowSize(ImVec2(ui::Scaled(460.0f), ui::Scaled(360.0f)),
                             ImGuiCond_FirstUseEver);
    if (!ImGui::Begin(ui::Tr("情報###Info", "Info###Info"), &m_showInfo)) {
        ImGui::End();
        return;
    }

    const ImGuiIO& io = ImGui::GetIO();

    if (ui::BeginPropertyTable("infoRows")) {
        ui::PropertyValue(ui::Tr("バージョン", "Version"), "%s", TG_APP_VERSION);
        const std::string project = m_projectPath.empty()
                                        ? std::string(ui::Tr("未保存のプロジェクト", "Unsaved project"))
                                        : ToUtf8Display(m_projectPath.filename());
        ui::PropertyValue(ui::Tr("プロジェクト", "Project"), "%s", project.c_str());
        ui::PropertyValue(ui::Tr("ノード", "Nodes"), ui::Tr("%zu 個", "%zu"), m_graph.Nodes().size());
        ui::PropertyValue(ui::Tr("マテリアル", "Materials"), ui::Tr("%zu 個", "%zu"), m_materialLibrary.Entries().size());
        ui::PropertyValue(ui::Tr("テクスチャ", "Textures"), ui::Tr("%zu 枚", "%zu"), m_textureLibrary.Entries().size());
        ui::PropertyValue(ui::Tr("フレーム", "Frame"), "%.1f FPS (%.3f ms)", io.Framerate,
                          1000.0f / io.Framerate);
        ui::PropertyValue(ui::Tr("バックバッファ", "Back Buffer"), "%u x %u", m_device.Width(), m_device.Height());
        ui::PropertyValue(ui::Tr("ビューポート", "Viewport"), "%u x %u", m_renderer.Width(), m_renderer.Height());
        ui::PropertyValue(ui::Tr("合成", "Composite"),
                          ui::Tr("%u^2 / %u レイヤー / %u タイル", "%u^2 / %u layers / %u tiles"),
                          m_renderer.MaterialResolution(),
                          m_renderer.Evaluator().EvaluatedLayerCount(),
                          m_renderer.Evaluator().EvaluatedTileCount());
        ui::PropertyValue(ui::Tr("ペイント", "Paint"),
                          ui::Tr("%zu 枚 / %u^2 / 履歴 %zu 段", "%zu masks / %u^2 / %zu history steps"),
                          m_paintMasks.Count(), m_paintMasks.Resolution(), m_paintMasks.UndoCount());
        ui::PropertyValue(ui::Tr("アンドゥ", "Undo"),
                          ui::Tr("%zu 段 / やり直し %zu 段", "%zu steps / %zu redo steps"),
                          m_undoHistory.UndoCount(), m_undoHistory.RedoCount());
        // VRAM は 2 行に分ける。1 行目はプロセス全体（枠に対してどれだけ使っているか）、
        // 2 行目はこのアプリが D3D12MA を通して確保した分。差はスワップチェーンや
        // ディスクリプタヒープ、ドライバの内部確保にあたる。
        const rhi::Device::VideoMemory vram = m_device.QueryVideoMemory();
        constexpr double kMegaBytes = 1024.0 * 1024.0;
        ui::PropertyValue("VRAM", "%.0f / %.0f MB", static_cast<double>(vram.usage) / kMegaBytes,
                          static_cast<double>(vram.budget) / kMegaBytes);
        ui::PropertyValue(ui::Tr("VRAM 確保", "VRAM Allocated"),
                          ui::Tr("%.0f MB (ブロック %.0f MB)", "%.0f MB (blocks %.0f MB)"),
                          static_cast<double>(vram.allocated) / kMegaBytes,
                          static_cast<double>(vram.reserved) / kMegaBytes);
        ui::PropertyValue("PSO", ui::Tr("%zu 件", "%zu"), m_pipelineCache.PipelineCount());
        ui::PropertyValue(ui::Tr("解放待ち", "Pending Release"), ui::Tr("%zu 件", "%zu"), m_device.PendingDeletionCount());
        ui::PropertyValue(ui::Tr("アップロード", "Upload"), "%llu / %llu KB",
                          static_cast<unsigned long long>(m_device.Upload().PeakBytes() / 1024),
                          static_cast<unsigned long long>(m_device.Upload().BytesPerFrame() / 1024));
        ui::EndPropertyTable();
    }

    ImGui::End();
}

}  // namespace tg
