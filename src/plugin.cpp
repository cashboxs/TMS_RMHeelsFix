// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#include "PCH.h"
#include "RuntimeSupport.h"
#include "IntegratedKneeFix.h"
#include "Config.h"
#include "HeelFixManager.h"
#include "Logger.h"
#include "RacePresets.h"
#include "SKSEMenuFramework.h"
#include "SEPostAnimationProbe.h"
#include <RE/C/CrosshairPickData.h>

namespace
{
    TMS::RMHeelFix::Config g_config;
    bool g_menuRegistered = false;
    bool g_sittingOffsetDirty = false;
    std::string g_error;

    struct SelectedRaceEditor
    {
        TMS::RMHeelFix::RacePresetKey key{};
        RE::FormID actorFormID{ 0 };
        RE::FormID raceFormID{ 0 };
        std::string actorName;
        std::string raceName;
    };
    std::optional<SelectedRaceEditor> g_selectedRaceEditor;

    [[nodiscard]] TMS::RMHeelFix::RacePresetKey ActiveEditRaceKey()
    {
        if (g_selectedRaceEditor) {
            return g_selectedRaceEditor->key;
        }
        return TMS::RMHeelFix::ResolveRacePresetKey(RE::PlayerCharacter::GetSingleton());
    }

    bool CaptureCrosshairNPCRace()
    {
        auto* pick = RE::CrosshairPickData::GetSingleton();
        if (!pick) {
            g_error = "Crosshair unavailable.";
            spdlog::warn("RaceEditor CAPTURE_FAIL: crosshair singleton unavailable");
            return false;
        }

        auto target = pick->targetActor.get();
        if (!target) {
            target = pick->target.get();
        }
        auto* actor = target ? target->As<RE::Actor>() : nullptr;
        if (!actor || actor == RE::PlayerCharacter::GetSingleton()) {
            g_error = "No NPC under crosshair.";
            spdlog::warn("RaceEditor CAPTURE_FAIL: no NPC under crosshair (actorHandle={:08X} targetHandle={:08X})",
                pick->targetActor.native_handle(), pick->target.native_handle());
            return false;
        }

        const auto key = TMS::RMHeelFix::ResolveRacePresetKey(actor);
        const auto* race = actor->GetRace();
        if (!race || !key.IsSupported()) {
            g_error = "Unsupported NPC race.";
            spdlog::warn("RaceEditor CAPTURE_FAIL: no stable race identity NPC={:08X} race={:08X}",
                actor->GetFormID(), race ? race->GetFormID() : 0);
            return false;
        }

        const char* rawName = actor->GetDisplayFullName();
        SelectedRaceEditor editor;
        editor.key = key;
        editor.actorFormID = actor->GetFormID();
        editor.raceFormID = race->GetFormID();
        editor.actorName = (rawName && *rawName) ? rawName : "Unnamed NPC";
        editor.raceName = TMS::RMHeelFix::CurrentRaceDisplayName(race);
        g_selectedRaceEditor = std::move(editor);
        g_sittingOffsetDirty = false;
        g_error.clear();
        spdlog::info("RaceEditor CAPTURE: NPC={:08X} '{}' race={:08X} '{}' presetKey={} Standing={:.3f} Sitting={:.3f}",
            g_selectedRaceEditor->actorFormID, g_selectedRaceEditor->actorName,
            g_selectedRaceEditor->raceFormID, g_selectedRaceEditor->raceName,
            TMS::RMHeelFix::RacePresetKeyLabel(key),
            TMS::RMHeelFix::RaceCalibrationStore::Get(key).standingHeightScale,
            TMS::RMHeelFix::RaceCalibrationStore::Get(key).sittingSeatOffset);
        return true;
    }

    bool SaveSelectedRaceAndReturnToPlayer()
    {
        if (!g_selectedRaceEditor) {
            return false;
        }

        const auto editor = *g_selectedRaceEditor;
        auto& manager = TMS::RMHeelFix::HeelFixManager::GetSingleton();
        if (!manager.SaveRaceCalibration(editor.key)) {
            g_error = "Failed to save NPC preset.";
            spdlog::warn("RaceEditor SAVE_FAIL: NPC={:08X} race={:08X} presetKey={}",
                editor.actorFormID, editor.raceFormID,
                TMS::RMHeelFix::RacePresetKeyLabel(editor.key));
            return false;
        }
        const auto saved = TMS::RMHeelFix::RaceCalibrationStore::Get(editor.key);
        spdlog::info("RaceEditor SAVE_AND_RETURN: NPC={:08X} presetKey={} Standing={:.3f} Sitting={:.3f}",
            editor.actorFormID, TMS::RMHeelFix::RacePresetKeyLabel(editor.key),
            saved.standingHeightScale, saved.sittingSeatOffset);
        g_selectedRaceEditor.reset();
        g_sittingOffsetDirty = false;
        g_error.clear();
        return true;
    }

    void ApplyMasterEnabled(bool enabled)
    {
        auto& manager = TMS::RMHeelFix::HeelFixManager::GetSingleton();
        auto& kneeFix = TMS::RMHeelFix::IntegratedKneeFix::GetSingleton();
        auto& postAnim = TMS::RMHeelFix::SEPostAnimationProbe::GetSingleton();

        g_config.enabled = enabled;
        if (!enabled) {

            postAnim.SetRuntimeEnabled(false);
            kneeFix.SetRuntimeEnabled(false);
            manager.SetRuntimeEnabled(false);

            postAnim.ResetAutoCalibration("master-disabled");
        } else {

            manager.SetRuntimeEnabled(true);
            kneeFix.SetRuntimeEnabled(true);
            postAnim.SetRuntimeEnabled(true);
        }

        if (!TMS::RMHeelFix::Config::SaveMasterEnabled(enabled)) {
            spdlog::warn("MasterGate: failed to persist bEnabled to TMS_RMHeelFix.ini");
        }
        spdlog::info("MasterGate: mod {} from SKSE Menu Framework", enabled ? "ENABLED" : "DISABLED");
    }

    void ApplyLoggingEnabled(bool enabled)
    {
        g_config.logEnabled = enabled;
        if (!TMS::RMHeelFix::Config::SaveLogEnabled(enabled)) {
            spdlog::warn("Logging: failed to persist bEnableLog to TMS_RMHeelFix.ini");
        }

        if (enabled) {
            TMS::RMHeelFix::SetLoggerState(true, g_config.debugLog);
            spdlog::info("Logging enabled from SKSE Menu Framework at {} level", g_config.debugLog ? "Debug" : "Info");
        } else {
            spdlog::info("Logging disabled from SKSE Menu Framework");
            TMS::RMHeelFix::SetLoggerState(false, g_config.debugLog);
        }
    }

    void ApplyDebugLogging(bool enabled)
    {
        g_config.debugLog = enabled;
        TMS::RMHeelFix::HeelFixManager::GetSingleton().SetDebugLogging(enabled);

        if (!TMS::RMHeelFix::Config::SaveDebugLog(enabled)) {
            spdlog::warn("LogLevel: failed to persist bDebugLog to TMS_RMHeelFix.ini");
        }

        TMS::RMHeelFix::SetLoggerState(g_config.logEnabled, enabled);
        spdlog::info("LogLevel changed from SKSE Menu Framework: {}", enabled ? "Debug" : "Info");
    }

    void __stdcall RenderSettingsMenu()
    {
        auto& manager = TMS::RMHeelFix::HeelFixManager::GetSingleton();
        bool masterEnabled = manager.IsRuntimeEnabled();
        if (ImGuiMCP::Checkbox("Enable Dynamic RM Heel Fix##RMHeelFixMaster", &masterEnabled)) {
            ApplyMasterEnabled(masterEnabled);
        }

        ImGuiMCP::Spacing();
        ImGuiMCP::SeparatorText("NPC Race Preset");

        if (g_selectedRaceEditor) {
            if (ImGuiMCP::Button("Save & Return##RMHeelFixReturnPlayer")) {
                SaveSelectedRaceAndReturnToPlayer();
            }
        } else if (ImGuiMCP::Button("Capture Crosshair NPC##RMHeelFixCaptureNPC")) {

            if (g_sittingOffsetDirty && !manager.SaveRaceCalibration(ActiveEditRaceKey())) {
                g_error = "Failed to save NPC preset.";
            } else {
                g_sittingOffsetDirty = false;
                CaptureCrosshairNPCRace();
            }
        }

        const bool npcEditMode = g_selectedRaceEditor.has_value();
        const auto key = ActiveEditRaceKey();
        const auto calibration = TMS::RMHeelFix::RaceCalibrationStore::Get(key);
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const auto raceName = npcEditMode ? g_selectedRaceEditor->raceName :
            TMS::RMHeelFix::CurrentRaceDisplayName(player ? player->GetRace() : nullptr);
        ImGuiMCP::Text("Race: %s", raceName.c_str());
        if (npcEditMode) {
            ImGuiMCP::Text("NPC: %s", g_selectedRaceEditor->actorName.c_str());
        }
        ImGuiMCP::BeginDisabled(!masterEnabled || !calibration.supported);
        if (npcEditMode) {
            float height = calibration.standingHeightScale;
            ImGuiMCP::SetNextItemWidth(320.0f);
            if (ImGuiMCP::SliderFloat("NPC Standing##RMHeelFixHeight", &height, 0.80f, 1.20f,
                    "%.3f", ImGuiMCP::ImGuiSliderFlags_AlwaysClamp)) {
                manager.SetRaceStandingHeightScale(key, height);
            }
        }
        float offset = calibration.sittingSeatOffset;
        ImGuiMCP::SetNextItemWidth(320.0f);
        if (ImGuiMCP::SliderFloat("NPC Sitting##RMHeelFixSeat", &offset, -15.0f, 15.0f,
                "%.2f", ImGuiMCP::ImGuiSliderFlags_AlwaysClamp)) {
            manager.SetRaceSittingSeatOffset(key, offset);
            g_sittingOffsetDirty = true;
        }
        if (g_sittingOffsetDirty && ImGuiMCP::IsItemDeactivatedAfterEdit()) {
            if (!npcEditMode) {
                if (manager.SaveRaceCalibration(key)) g_error.clear();
                else g_error = "Failed to save NPC preset.";
            }
            g_sittingOffsetDirty = false;
        }
        if (!npcEditMode) {
            if (ImGuiMCP::Button("Save Sitting Preset")) {
                if (manager.SaveRaceCalibration(key)) g_error.clear();
                else g_error = "Failed to save NPC preset.";
            }
            ImGuiMCP::SameLine();
            if (ImGuiMCP::Button("Reset Sitting Preset")) {
                if (manager.ResetCurrentPlayerRaceCalibration()) g_error.clear();
                else g_error = "Failed to reset NPC preset.";
                g_sittingOffsetDirty = false;
            }
        } else if (ImGuiMCP::Button("Reset Selected Race (Unsaved)##RMHeelFixNPCReset")) {
            manager.SetRaceStandingHeightScale(key, 1.0f);
            manager.SetRaceSittingSeatOffset(key, 0.0f);
            g_sittingOffsetDirty = false;
        }
        ImGuiMCP::EndDisabled();
        if (!g_error.empty()) ImGuiMCP::TextWrapped("%s", g_error.c_str());

        ImGuiMCP::Spacing();
        ImGuiMCP::SeparatorText("Logging");
        bool loggingEnabled = g_config.logEnabled;
        if (ImGuiMCP::Checkbox("Enable Logging##RMHeelFixLogging", &loggingEnabled)) {
            ApplyLoggingEnabled(loggingEnabled);
        }
        ImGuiMCP::BeginDisabled(!g_config.logEnabled);
        int logLevel = g_config.debugLog ? 1 : 0;
        const char* logLevels[] = { "Info", "Debug" };
        ImGuiMCP::SetNextItemWidth(220.0f);
        if (ImGuiMCP::Combo("Log Level##RMHeelFixLogLevel", &logLevel, logLevels, 2)) {
            ApplyDebugLogging(logLevel == 1);
        }
        ImGuiMCP::EndDisabled();
    }

    void RegisterSettingsMenu()
    {
        if (g_menuRegistered) {
            return;
        }
        if (!SKSEMenuFramework::IsInstalled() || !GetMenuFrameworkModule()) {
            spdlog::info("SKSE Menu Framework unavailable; in-game calibration menu disabled");
            return;
        }

        SKSEMenuFramework::SetSection("RM Heels Fix");
        SKSEMenuFramework::AddSectionItem("Settings", RenderSettingsMenu);
        g_menuRegistered = true;
        spdlog::info(
            "RM Heels Fix settings registered in SKSE Menu Framework (framework version {:.2f})",
            SKSEMenuFramework::GetMenuFrameworkVersion());
    }

    void OnSKSEMessage(SKSE::MessagingInterface::Message* message)
    {
        if (!message) {
            return;
        }

        switch (message->type) {
        case SKSE::MessagingInterface::kDataLoaded:
            if (!TMS::RMHeelFix::HeelFixManager::GetSingleton().Initialize(g_config)) {
                spdlog::critical("RM Heels Fix initialization failed");
            }
            TMS::RMHeelFix::IntegratedKneeFix::GetSingleton().Initialize(g_config);
            RegisterSettingsMenu();
            break;
        case SKSE::MessagingInterface::kPostLoadGame:
            g_selectedRaceEditor.reset();
            g_error.clear();
            g_sittingOffsetDirty = false;
            TMS::RMHeelFix::SEPostAnimationProbe::GetSingleton().OnPostLoadGame();
            TMS::RMHeelFix::HeelFixManager::GetSingleton().OnPostLoadGame();
            TMS::RMHeelFix::IntegratedKneeFix::GetSingleton().OnPostLoadGame();
            break;
        case SKSE::MessagingInterface::kNewGame:
            g_selectedRaceEditor.reset();
            g_error.clear();
            g_sittingOffsetDirty = false;
            TMS::RMHeelFix::SEPostAnimationProbe::GetSingleton().OnPostLoadGame();
            break;
        default:
            break;
        }
    }
}


namespace RuntimeSupport = TMS::RMHeelFix::RuntimeSupport;
SKSE_PLUGIN_VERSION = []() constexpr {
    SKSE::PluginVersionData data{};
    data.PluginVersion({4, 0, 1, 0});
    data.PluginName("TMS_RMHeelFix");
    data.AuthorName("cashboxs");
    data.UsesUpdatedStructs();
    data.CompatibleVersions({RuntimeSupport::kSE, RuntimeSupport::kAE, RuntimeSupport::kModern});

    data.MinimumRequiredXSEVersion(RuntimeSupport::kMinSESKSE);
    return data;
}();

SKSE_PLUGIN_QUERY(SKSE::QueryInterface* skse, SKSE::PluginInfo* info)
{
    if (!skse || !info || skse->IsEditor() ||
        !RuntimeSupport::Accepts(skse->RuntimeVersion(), skse->SKSEVersion())) {
        return false;
    }
    info->infoVersion = SKSE::PluginInfo::kVersion;
    info->name = "TMS_RMHeelFix";
    info->version = SKSEPlugin_Version.pluginVersion;
    return true;
}

SKSE_PLUGIN_LOAD(const SKSE::LoadInterface* skse)
{
    if (!skse || skse->IsEditor() ||
        !RuntimeSupport::Accepts(skse->RuntimeVersion(), skse->SKSEVersion())) {
        return false;
    }
    g_config = TMS::RMHeelFix::Config::Load();
    const auto logLevel = g_config.logEnabled ?
        (g_config.debugLog ? spdlog::level::debug : spdlog::level::info) :
        spdlog::level::off;
    SKSE::Init(skse, { .logLevel = logLevel });

    spdlog::info("Dynamic RM Heel Fix 4.0 (build 4.0.1) | public release | player dynamic contact | NPC RaceMenu presets");
    spdlog::info("Plugin file: TMS_RMHeelFix.dll | Config: TMS_RMHeelFix.ini | Race presets: TMS_RMHeelFix_RacePresets.ini");
    const auto runtimeVersion = REL::Module::get().version();
    if (!RuntimeSupport::IsSupported(runtimeVersion) || runtimeVersion != skse->RuntimeVersion()) {
        spdlog::error("Unsupported or mismatched runtime {}; supported: {}", runtimeVersion.string(), RuntimeSupport::kSupported);
        return false;
    }
    const auto runtimeName = runtimeVersion == RuntimeSupport::kSE ? "Skyrim SE" : "Skyrim AE";
    spdlog::info("Runtime: {} {} | Supported: {} | NG 12.1.0 | SKSE {}",
        runtimeName, runtimeVersion.string(), RuntimeSupport::kSupported,
        REL::Version::unpack(skse->SKSEVersion()).string());
    if (runtimeVersion == RuntimeSupport::kSE) {
        spdlog::info("SE 1.5.97: RaceMenu 0.4.16 legacy v2 adapter available");
    }
    spdlog::debug("Race policy: 10 vanilla families + vanilla Vampire bridge; custom races use owner plugin + origin-local FormID; unknown ownership -> safe default");
    spdlog::info("Runtime policy: master={} barefoot/non-heel HeelFix=zero; IntegratedKneeFix=ON for tracked actors; adult scene HeelFix=OFF",
        g_config.enabled);
    spdlog::debug(
        "Diagnostics: debug={} verboseDebug={} poseProbe={} cameraProbe={} sneakProbe={} surfaceProbe={} furnitureAnimEvents={}",
        g_config.debugLog,
        g_config.verboseDebugLog,
        g_config.enablePoseProbe,
        g_config.enableCameraProbe,
        g_config.enableSneakProbe,
        g_config.enableContactSurfaceProbe,
        g_config.logFurnitureAnimationEvents);

    spdlog::info("Player contact: automatic shoe calibration, seated ground/seat solve, standing furniture alignment, local equipment recovery");
    spdlog::info("NPC contact: RaceMenu race presets");
    if (!TMS::RMHeelFix::SEPostAnimationProbe::GetSingleton().Install()) {
        spdlog::error("SE/AE PostAnimProbe hook installation failed");
        return false;
    }
    TMS::RMHeelFix::SEPostAnimationProbe::GetSingleton().SetRuntimeEnabled(g_config.enabled);

    const auto* messaging = SKSE::GetMessagingInterface();
    if (!messaging || !messaging->RegisterListener("SKSE", OnSKSEMessage)) {
        spdlog::critical("Failed to register SKSE messaging listener");
        return false;
    }

    return true;
}
