#include "io/AppSettings.h"
#include "io/ProjectWorkspace.h"

#include "vehicle/Vehicle.h"

#include "core/Log.h"
#include "ui/Localization.h"

#include <nlohmann/json.hpp>

#include <Windows.h>

#include <algorithm>
#include <fstream>
#include <string>
#include <system_error>

namespace tg::io {
namespace {

namespace fs = std::filesystem;
using nlohmann::json;

constexpr const char* kFormat = "terrain-graph.settings";
constexpr int kVersion = 1;

fs::path SettingsPath() {
    return AppDataDirectory() / L"settings.json";
}

}  // namespace

fs::path AppDataDirectory() {
    const DWORD needed = ::GetEnvironmentVariableW(L"LOCALAPPDATA", nullptr, 0);
    if (needed > 0) {
        std::wstring value;
        value.resize(needed);
        const DWORD written = ::GetEnvironmentVariableW(L"LOCALAPPDATA", value.data(), needed);
        if (written > 0) {
            value.resize(written);
            return fs::path(value) / L"terrain-graph";
        }
    }
    return fs::path(L".");
}

void AppSettings::Load() {
    m_ui = UiSettings{};
    m_display = DisplaySettings{};
    m_character = CharacterSettings{};
    m_vehicle = VehicleSettings{};
    m_remote = RemoteSettings{};

    std::ifstream stream(SettingsPath(), std::ios::binary);
    if (!stream.is_open()) {
        return;  // まだ設定が無いだけ。既定値で始める。
    }

    // 例外は使わない方針なので、パース失敗は discarded で受ける。
    const json document = json::parse(stream, nullptr, false);
    if (document.is_discarded() || !document.is_object()) {
        TG_LOG_WARN(ui::Tr("設定を読めませんでした。既定値で始めます", "Could not read the settings. Starting with defaults"));
        return;
    }
    const auto format = document.find("format");
    if (format == document.end() || !format->is_string() ||
        format->get<std::string>() != kFormat) {
        return;
    }

    if (const auto ui = document.find("ui"); ui != document.end() && ui->is_object()) {
        if (const auto language = ui->find("language");
            language != ui->end() && language->is_string()) {
            // 知らない値は既定（日本語）のまま。
            if (language->get<std::string>() == "en") m_ui.language = UiLanguage::English;
        }
        if (const auto follow = ui->find("followSystemScale");
            follow != ui->end() && follow->is_boolean()) {
            m_ui.followSystemScale = follow->get<bool>();
        }
        if (const auto scale = ui->find("manualScale");
            scale != ui->end() && scale->is_number()) {
            // 壊れた値でも操作不能にならないよう、範囲へ丸める。
            m_ui.manualScale = std::clamp(scale->get<float>(), 0.5f, 4.0f);
        }
        if (const auto fontSize = ui->find("fontSize");
            fontSize != ui->end() && fontSize->is_number_integer()) {
            // ImGuiLayer 側でも切るが、UI のスライダーに載る値にしておく。
            m_ui.fontSize = std::clamp(fontSize->get<int>(), 11, 28);
        }
        if (const auto folderWidth = ui->find("assetFolderWidth");
            folderWidth != ui->end() && folderWidth->is_number()) {
            m_ui.assetFolderWidth = std::clamp(folderWidth->get<float>(), 60.0f, 4000.0f);
        }
        if (const auto propertyWidth = ui->find("graphPropertyWidth");
            propertyWidth != ui->end() && propertyWidth->is_number()) {
            m_ui.graphPropertyWidth = std::clamp(propertyWidth->get<float>(), 60.0f, 4000.0f);
        }
        if (const auto viewportHeight = ui->find("graphViewportHeight");
            viewportHeight != ui->end() && viewportHeight->is_number()) {
            m_ui.graphViewportHeight = std::clamp(viewportHeight->get<float>(), 0.0f, 4000.0f);
        }
        if (const auto listHeight = ui->find("layerListHeight");
            listHeight != ui->end() && listHeight->is_number()) {
            m_ui.layerListHeight = std::clamp(listHeight->get<float>(), 100.0f, 800.0f);
        }
    }

    if (const auto display = document.find("display");
        display != document.end() && display->is_object()) {
        if (const auto vsync = display->find("vsync");
            vsync != display->end() && vsync->is_boolean()) {
            m_display.vsync = vsync->get<bool>();
        }
        if (const auto hotReload = display->find("hotReload");
            hotReload != display->end() && hotReload->is_boolean()) {
            m_display.hotReload = hotReload->get<bool>();
        }
        if (const auto showFps = display->find("showFps");
            showFps != display->end() && showFps->is_boolean()) {
            m_display.showFps = showFps->get<bool>();
        }
        if (const auto showStats = display->find("showStats");
            showStats != display->end() && showStats->is_boolean()) {
            m_display.showStats = showStats->get<bool>();
        }
        if (const auto showHeightGuide = display->find("showHeightGuide");
            showHeightGuide != display->end() && showHeightGuide->is_boolean()) {
            m_display.showHeightGuide = showHeightGuide->get<bool>();
        }
        if (const auto showAssetBand = display->find("showAssetBand");
            showAssetBand != display->end() && showAssetBand->is_boolean()) {
            m_display.showAssetBand = showAssetBand->get<bool>();
        }
        if (const auto showNodeNotes = display->find("showNodeNotes");
            showNodeNotes != display->end() && showNodeNotes->is_boolean()) {
            m_display.showNodeNotes = showNodeNotes->get<bool>();
        }
        // 壊れた値でも操作不能にならないよう、範囲へ丸める（0 は上限なし）。
        if (const auto limit = display->find("frameRateLimit");
            limit != display->end() && limit->is_number_integer()) {
            m_display.frameRateLimit = std::clamp(limit->get<int>(), 0, 480);
        }
        if (const auto limit = display->find("inactiveFrameRateLimit");
            limit != display->end() && limit->is_number_integer()) {
            m_display.inactiveFrameRateLimit = std::clamp(limit->get<int>(), 0, 480);
        }
        if (const auto color = display->find("clearColor");
            color != display->end() && color->is_array() && color->size() >= 3) {
            for (size_t i = 0; i < 3; ++i) {
                if ((*color)[i].is_number()) {
                    m_display.clearColor[i] =
                        std::clamp((*color)[i].get<float>(), 0.0f, 1.0f);
                }
            }
        }
    }

    if (const auto character = document.find("character"); character != document.end() && character->is_object()) {
        const auto read = [&](const char* key, float& value, float low, float high) {
            const auto it = character->find(key);
            if (it != character->end() && it->is_number()) value = std::clamp(it->get<float>(), low, high);
        };
        const auto readColor = [&](const char* key, float* color) {
            const auto it = character->find(key);
            if (it == character->end() || !it->is_array() || it->size() != 3) return;
            for (size_t i = 0; i < 3; ++i) {
                if ((*it)[i].is_number()) color[i] = std::clamp((*it)[i].get<float>(), 0.0f, 1.0f);
            }
        };
        read("walkSpeed", m_character.walkSpeed, 0.6f, 1.8f);
        read("runSpeed", m_character.runSpeed, 3.6f, 6.0f);
        read("bounce", m_character.bounce, 0.0f, 1.0f);
        if (const auto it = character->find("jump"); it != character->end() && it->is_boolean()) {
            m_character.jump = it->get<bool>();
        }
        read("jumpHeight", m_character.jumpHeight, 0.2f, 5.0f);
        read("cameraDistance", m_character.cameraDistance, 1.2f, 60.0f);
        read("sensitivity", m_character.sensitivity, 0.1f, 3.0f);
        readColor("bodyColor", m_character.bodyColor);
        readColor("jointColor", m_character.jointColor);
        read("roughness", m_character.roughness, 0.0f, 1.0f);
    }

    if (const auto car = document.find("vehicle"); car != document.end() && car->is_object()) {
        const auto read = [&](const char* key, float& value, float low, float high) {
            const auto it = car->find(key);
            if (it != car->end() && it->is_number()) value = std::clamp(it->get<float>(), low, high);
        };
        if (const auto it = car->find("color"); it != car->end() && it->is_array() && it->size() == 3) {
            for (size_t i = 0; i < 3; ++i) {
                if ((*it)[i].is_number()) m_vehicle.color[i] = std::clamp((*it)[i].get<float>(), 0.0f, 1.0f);
            }
        }
        read("metallic", m_vehicle.metallic, 0.0f, 1.0f);
        read("roughness", m_vehicle.roughness, 0.0f, 1.0f);
        read("power", m_vehicle.power, vehicle::kMinPower, vehicle::kMaxPower);
        read("mass", m_vehicle.mass, vehicle::kMinMass, vehicle::kMaxMass);
        read("grip", m_vehicle.grip, vehicle::kMinGrip, vehicle::kMaxGrip);
        if (const auto it = car->find("stability"); it != car->end() && it->is_boolean()) m_vehicle.stability = it->get<bool>();
    }

    if (const auto remote = document.find("remote");
        remote != document.end() && remote->is_object()) {
        if (const auto enabled = remote->find("enabled");
            enabled != remote->end() && enabled->is_boolean()) {
            m_remote.enabled = enabled->get<bool>();
        }
        // パイプ名に使える文字だけ（壊れた値なら既定のまま）。
        if (const auto name = remote->find("pipeName"); name != remote->end() && name->is_string()) {
            const std::string value = name->get<std::string>();
            const bool valid = !value.empty() && value.size() <= 200 &&
                std::all_of(value.begin(), value.end(), [](char c) {
                    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                           c == '-' || c == '_' || c == '.';
                });
            if (valid) m_remote.pipeName = value;
        }
    }
}

bool AppSettings::Save() const {
    const fs::path path = SettingsPath();
    std::error_code error;
    if (const fs::path parent = path.parent_path(); !parent.empty()) {
        fs::create_directories(parent, error);
    }

    json ui;
    ui["language"] = (m_ui.language == UiLanguage::English) ? "en" : "ja";
    ui["followSystemScale"] = m_ui.followSystemScale;
    ui["manualScale"] = m_ui.manualScale;
    ui["fontSize"] = m_ui.fontSize;
    ui["layerListHeight"] = m_ui.layerListHeight;
    ui["assetFolderWidth"] = m_ui.assetFolderWidth;
    ui["graphPropertyWidth"] = m_ui.graphPropertyWidth;
    ui["graphViewportHeight"] = m_ui.graphViewportHeight;

    json display;
    display["vsync"] = m_display.vsync;
    display["hotReload"] = m_display.hotReload;
    display["showFps"] = m_display.showFps;
    display["showStats"] = m_display.showStats;
    display["showHeightGuide"] = m_display.showHeightGuide;
    display["showAssetBand"] = m_display.showAssetBand;
    display["showNodeNotes"] = m_display.showNodeNotes;
    display["frameRateLimit"] = m_display.frameRateLimit;
    display["inactiveFrameRateLimit"] = m_display.inactiveFrameRateLimit;
    display["clearColor"] = {m_display.clearColor[0], m_display.clearColor[1],
                             m_display.clearColor[2]};

    json remote;
    remote["enabled"] = m_remote.enabled;
    remote["pipeName"] = m_remote.pipeName;

    json document;
    document["format"] = kFormat;
    document["version"] = kVersion;
    document["ui"] = std::move(ui);
    document["display"] = std::move(display);
    document["character"] = {{"walkSpeed", m_character.walkSpeed}, {"runSpeed", m_character.runSpeed},
                             {"bounce", m_character.bounce},
                             {"jump", m_character.jump}, {"jumpHeight", m_character.jumpHeight}, {"cameraDistance", m_character.cameraDistance},
                             {"sensitivity", m_character.sensitivity}, {"bodyColor", m_character.bodyColor},
                             {"jointColor", m_character.jointColor}, {"roughness", m_character.roughness}};
    document["vehicle"] = {{"color", m_vehicle.color}, {"metallic", m_vehicle.metallic}, {"roughness", m_vehicle.roughness},
                           {"power", m_vehicle.power}, {"mass", m_vehicle.mass}, {"grip", m_vehicle.grip},
                           {"stability", m_vehicle.stability}};
    document["remote"] = std::move(remote);

    // 一時ファイルへ書いてから置き換える（書きかけの settings.json を残さない）。
    // 壊れた文字列が混ざっていても例外を出さない（不正な UTF-8 は置換文字にする）のは WriteJson 側。
    if (!ProjectWorkspace::WriteJson(path, document)) {
        TG_LOG_WARN(ui::Tr("設定を保存できませんでした", "Could not save the settings"));
        return false;
    }
    return true;
}

}  // namespace tg::io
