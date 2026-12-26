#include "app/Application.h"

#include "core/Log.h"
#include "io/SceneComponents.h"

#include <Windows.h>
#include <shellapi.h>

#include <cstdlib>
#include <algorithm>
#include <string>

// --- DirectX 12 Agility SDK ------------------------------------------------
// 実行ファイルからエクスポートすることで、D3D12/ 配下の新しいランタイムが使われる。
extern "C" {
__declspec(dllexport) extern const UINT D3D12SDKVersion = 619;
__declspec(dllexport) extern const char* D3D12SDKPath = ".\\D3D12\\";
}

namespace {

// 使い方:
//   terrain_graph.exe [--project <path>] [--save-project <path>]
//                       [--hdri <path>] [--texture <path>]...
//                       [--export <dir>]
//                       [--screenshot <path>] [--screenshot-ui <path>]
//                       [--screenshot-frame <n>] [--gpu-validation]
//                       [--bake-impostors <model.tgmodel | all>]...
//                       [--remote-control] [--remote-pipe <name>]
tg::StartupOptions ParseCommandLine() {
    tg::StartupOptions options;

    int argc = 0;
    LPWSTR* argv = ::CommandLineToArgvW(::GetCommandLineW(), &argc);
    if (argv == nullptr) {
        return options;
    }

    for (int i = 1; i < argc; ++i) {
        const std::wstring argument = argv[i];
        if (argument == L"--migrate-scene" && i + 1 < argc) {
            options.migrateComponents = true; options.projectPath = argv[++i];
        } else if (argument == L"--open-graph" && i + 1 < argc) {
            options.openGraph = argv[++i];
        } else if (argument == L"--root" && i + 1 < argc) {
            options.projectRoot = argv[++i];
        } else if (argument == L"--inspect-asset-delete" && i + 1 < argc) {
            options.inspectAssetDelete = argv[++i];
        } else if (argument == L"--inspect-asset-relations" && i + 1 < argc) {
            options.inspectAssetRelations = argv[++i];
        } else if (argument == L"--project" && (i + 1) < argc) {
            options.projectPath = argv[i + 1];
            ++i;
        } else if (argument == L"--preview-model" && i + 1 < argc) {
            options.previewModel = ::_wtoi(argv[++i]);
        } else if (argument == L"--preview-model-lod" && i + 1 < argc) {
            options.previewModelLod = ::_wtoi(argv[++i]);
        } else if (argument == L"--import-model" && i + 1 < argc) {
            options.importModel = argv[++i];
        } else if (argument == L"--bake-impostors" && i + 1 < argc) {
            options.bakeImpostors.emplace_back(argv[++i]);
        } else if (argument == L"--save-project" && (i + 1) < argc) {
            options.saveProjectPath = argv[i + 1];
            ++i;
        } else if (argument == L"--hdri" && (i + 1) < argc) {
            options.hdriPath = argv[i + 1];
            ++i;
        } else if (argument == L"--texture" && (i + 1) < argc) {
            options.texturePaths.emplace_back(argv[i + 1]);
            ++i;
        } else if (argument == L"--screenshot" && (i + 1) < argc) {
            options.screenshotPath = argv[i + 1];
            ++i;
        } else if (argument == L"--export" && (i + 1) < argc) {
            options.exportDirectory = argv[i + 1];
            ++i;
        } else if (argument == L"--evaluate-report" && (i + 1) < argc) {
            options.reportPath = argv[++i];
        } else if (argument == L"--dump-catalog" && (i + 1) < argc) {
            options.catalogPath = argv[++i];
        } else if (argument == L"--report-thumbnail" && (i + 1) < argc) {
            options.reportThumbnailPath = argv[++i];
        } else if (argument == L"--screenshot-ui" && (i + 1) < argc) {
            options.uiScreenshotPath = argv[i + 1];
            ++i;
        } else if (argument == L"--screenshot-count" && (i + 1) < argc) {
            options.screenshotCount = static_cast<uint32_t>(std::clamp(::_wtoi(argv[++i]), 1, 256));
        } else if (argument == L"--screenshot-interval" && (i + 1) < argc) {
            options.screenshotInterval = static_cast<uint32_t>(std::clamp(::_wtoi(argv[++i]), 1, 1000));
        } else if (argument == L"--benchmark-frames" && (i + 1) < argc) {
            options.benchmarkFrames = static_cast<uint32_t>(std::clamp(::_wtoi(argv[++i]), 1, 10000));
        } else if (argument == L"--cloud-reference") {
            options.referenceCloudLighting = true;
        } else if (argument == L"--cloud-full-resolution") {
            options.fullResolutionClouds = true;
        } else if (argument == L"--cloud-no-temporal") {
            options.disableTemporalClouds = true;
        } else if (argument == L"--gpu-validation") {
            options.gpuValidation = true;
        } else if (argument == L"--reveal-asset" && i + 1 < argc) {
            options.revealAsset = argv[++i];
        } else if (argument == L"--show-unsaved") {
            options.showUnsaved = true;
        } else if (argument == L"--walk") {
            options.walk = true;
        } else if (argument == L"--drive") {
            options.walk = options.drive = true;
        } else if (argument == L"--drive-seat") {
            options.walk = options.drive = options.driveFromSeat = true;
        } else if (argument == L"--drive-path" && (i + 1) < argc) {
            options.walk = options.drive = true;
            options.drivePath = argv[++i];
        } else if ((argument == L"--board" || argument == L"--board-left") && (i + 1) < argc) {
            options.walk = options.drive = true;
            options.boardLeft = argument == L"--board-left";
            options.boardTime = static_cast<float>(::_wtof(argv[++i]));
        } else if (argument == L"--walk-gait" && (i + 1) < argc) {
            const std::wstring gait = argv[++i];
            options.walkAutoWalk = gait == L"walk";
            options.walkAutoFast = gait == L"fast";
        } else if (argument == L"--walk-at" && (i + 2) < argc) {
            options.walkAtSet = true;
            options.walkAtX = static_cast<float>(::_wtof(argv[++i]));
            options.walkAtZ = static_cast<float>(::_wtof(argv[++i]));
        } else if (argument == L"--walk-heading" && (i + 1) < argc) {
            options.walkHeadingDegrees = static_cast<float>(::_wtof(argv[++i]));
        } else if (argument == L"--walk-jump" && (i + 1) < argc) {
            options.walkJumpFrames = static_cast<uint32_t>(std::max(0, ::_wtoi(argv[++i])));
        } else if (argument == L"--walk-freeze") {
            options.walkFreeze = true;
        } else if (argument == L"--walk-orbit" && (i + 1) < argc) {
            options.walk = true;
            options.walkOrbitDegrees = static_cast<float>(::_wtof(argv[++i]));
        } else if (argument == L"--walk-forward" && (i + 1) < argc) {
            options.walk = true;
            options.walkForwardFrames = static_cast<uint32_t>(std::max(0, ::_wtoi(argv[++i])));
        } else if (argument == L"--focus-window" && (i + 1) < argc) {
            const std::wstring window = argv[++i];
            // 固定 ID は ASCII なので、そのまま 1 文字ずつ移す。
            for (const wchar_t c : window) options.focusWindow += static_cast<char>(c);
        } else if (argument == L"--show-settings") {
            options.showSettings = true;
        } else if (argument == L"--editor-lighting" && (i + 1) < argc) {
            const std::wstring lighting = argv[++i];
            options.editorLighting = lighting == L"flat" ? 1 : lighting == L"scene" ? 2 : 0;
        } else if (argument == L"--editor-hide-instances") {
            options.editorHideInstances = true;
        } else if (argument == L"--language" && (i + 1) < argc) {
            const std::wstring language = argv[++i];
            if (language == L"ja" || language == L"en") options.language = (language == L"en") ? "en" : "ja";
        } else if (argument == L"--resolve-graph-overlaps" && (i + 1) < argc) {
            options.resolveGraphOverlapsFrame = ::_wtoi(argv[++i]);
        } else if (argument == L"--select-node" && (i + 1) < argc) {
            options.selectNode = ::_wtoi(argv[++i]);
        } else if (argument == L"--channel-preview" && (i + 1) < argc) {
            options.channelPreview = ::_wtoi(argv[++i]);
        } else if (argument == L"--remote-control") {
            options.remoteControl = true;
        } else if (argument == L"--remote-pipe" && (i + 1) < argc) {
            // パイプ名は ASCII の英数字と -_. だけ受ける（RemoteSettings と同じ）。
            const std::wstring name = argv[++i];
            std::string ascii;
            bool valid = !name.empty() && name.size() <= 200;
            for (const wchar_t c : name) {
                valid = valid && ((c >= L'a' && c <= L'z') || (c >= L'A' && c <= L'Z') || (c >= L'0' && c <= L'9') ||
                                  c == L'-' || c == L'_' || c == L'.');
                ascii += static_cast<char>(c);
            }
            if (valid) {
                options.remoteControl = true;
                options.remotePipe = ascii;
            } else {
                TG_LOG_WARN(tg::ui::Tr("パイプの名前に使えない文字があります: %ls", "The pipe name has invalid characters: %ls"), name.c_str());
            }
        } else if (argument == L"--screenshot-frame" && (i + 1) < argc) {
            options.screenshotFrame = static_cast<uint32_t>(::_wtoi(argv[i + 1]));
            ++i;
        } else {
            TG_LOG_WARN(tg::ui::Tr("不明な引数です: %ls", "Unknown argument: %ls"), argument.c_str());
        }
    }

    ::LocalFree(argv);
    return options;
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const tg::StartupOptions options = ParseCommandLine();

    if (options.migrateComponents) {
        tg::io::ProjectWorkspace workspace;
        if (options.projectRoot.empty() || !workspace.Open(options.projectRoot)) return 1;
        return tg::io::MigrateSceneComponents(workspace, options.projectPath).empty() ? 1 : 0;
    }
    tg::Application app;
    if (!app.Initialize(options)) {
        app.Shutdown();
        return 1;
    }

    const int result = app.Run();
    app.Shutdown();
    return result;
}
