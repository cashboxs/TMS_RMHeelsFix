#include "PCH.h"
#include "IntegratedKneeFix.h"
#include "Config.h"
#include "HeelFixManager.h"
#include "Logger.h"
#include "RacePresets.h"
#include "SKSEMenuFramework.h"

namespace
{
    TMS::RMHeelFix::Config g_config;
    bool g_menuRegistered = false;
    bool g_heightScaleDirty = false;
    bool g_sittingOffsetDirty = false;
    std::string g_status;

    bool SaveCurrentRaceCalibration()
    {
        auto& manager = TMS::RMHeelFix::HeelFixManager::GetSingleton();
        if (!manager.SaveCurrentPlayerRaceCalibration()) {
            spdlog::warn("Failed to save current vanilla race calibration");
            return false;
        }
        return true;
    }

    void __stdcall RenderSettingsMenu()
    {
        auto& manager = TMS::RMHeelFix::HeelFixManager::GetSingleton();
        const auto raceCalibration = manager.GetCurrentPlayerRaceCalibration();
        auto* player = RE::PlayerCharacter::GetSingleton();
        const std::string currentRace = TMS::RMHeelFix::CurrentRaceDisplayName(player ? player->GetRace() : nullptr);
        const char* presetName = raceCalibration.supported ? TMS::RMHeelFix::VanillaRaceFamilyName(raceCalibration.family) : "Safe Default";

        ImGuiMCP::SeparatorText("Race Preset");
        ImGuiMCP::Text("Current Race: %s", currentRace.c_str());
        ImGuiMCP::Text("Applied Preset: %s", presetName);
        if (!raceCalibration.supported) {
            ImGuiMCP::TextWrapped("Third-party races use the safe default Standing 1.000 / Sitting 0.000 and cannot be saved.");
        }
        ImGuiMCP::Spacing();

        ImGuiMCP::BeginDisabled(!raceCalibration.supported);

        float heightScale = manager.GetStandingLeanManualHeightScale();
        ImGuiMCP::SetNextItemWidth(320.0f);
        const bool heightChanged = ImGuiMCP::SliderFloat(
            "Standing##RMHeelFixHeight",
            &heightScale,
            0.80f,
            1.20f,
            "%.3f",
            ImGuiMCP::ImGuiSliderFlags_AlwaysClamp);
        if (heightChanged) {
            manager.SetStandingLeanManualHeightScale(heightScale);
            g_heightScaleDirty = true;
        }
        if (g_heightScaleDirty && ImGuiMCP::IsItemDeactivatedAfterEdit()) {
            if (SaveCurrentRaceCalibration()) {
                g_status = std::format("Saved {} preset: Standing {:.3f}", presetName, heightScale);
            }
            g_heightScaleDirty = false;
        }
        ImGuiMCP::TextDisabled("1.000 = standing reference | higher = hands lower | lower = hands higher");

        ImGuiMCP::Spacing();

        float sittingOffset = manager.GetSittingManualSeatOffset();
        ImGuiMCP::SetNextItemWidth(320.0f);
        const bool sittingChanged = ImGuiMCP::SliderFloat(
            "Sitting (Pelvis Z)##RMHeelFixSeat",
            &sittingOffset,
            -15.0f,
            15.0f,
            "%.2f",
            ImGuiMCP::ImGuiSliderFlags_AlwaysClamp);
        if (sittingChanged) {
            manager.SetSittingManualSeatOffset(sittingOffset);
            g_sittingOffsetDirty = true;
        }
        if (g_sittingOffsetDirty && ImGuiMCP::IsItemDeactivatedAfterEdit()) {
            if (SaveCurrentRaceCalibration()) {
                g_status = std::format("Saved {} preset: Sitting {:.3f}", presetName, sittingOffset);
            }
            g_sittingOffsetDirty = false;
        }
        ImGuiMCP::TextDisabled("0.00 = authored baseline | positive = up | negative = down");

        if (ImGuiMCP::Button("Save Current Race")) {
            if (SaveCurrentRaceCalibration()) {
                const auto current = manager.GetCurrentPlayerRaceCalibration();
                g_status = std::format(
                    "Saved {} preset: Standing {:.3f}, Sitting {:.3f}",
                    presetName,
                    current.standingHeightScale,
                    current.sittingSeatOffset);
            }
        }
        ImGuiMCP::SameLine();
        if (ImGuiMCP::Button("Reset Current Race")) {
            if (manager.ResetCurrentPlayerRaceCalibration()) {
                g_heightScaleDirty = false;
                g_sittingOffsetDirty = false;
                g_status = std::format("Reset {} preset to Standing 1.000 / Sitting 0.000", presetName);
            }
        }

        ImGuiMCP::EndDisabled();

        if (!g_status.empty()) {
            ImGuiMCP::Spacing();
            ImGuiMCP::TextWrapped("%s", g_status.c_str());
        }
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
            TMS::RMHeelFix::HeelFixManager::GetSingleton().OnPostLoadGame();
            TMS::RMHeelFix::IntegratedKneeFix::GetSingleton().OnPostLoadGame();
            break;
        default:
            break;
        }
    }
}

SKSEPluginLoad(const SKSE::LoadInterface* skse)
{
    SKSE::Init(skse);

    g_config = TMS::RMHeelFix::Config::Load();
    if (!TMS::RMHeelFix::InitializeLogger(g_config.debugLog)) {
        return false;
    }

    spdlog::info("RM Heels Fix v1.0 loading | SE/AE release update 2026-09-07");
    spdlog::info("Plugin file: TMS_RMHeelFix.dll | Config: TMS_RMHeelFix.ini | Race presets: TMS_RMHeelFix_RacePresets.ini");
    const auto runtimeVersion = REL::Module::get().version();
    if (runtimeVersion != REL::Version(1, 5, 97, 0) && runtimeVersion != REL::Version(1, 6, 1170, 0)) {
        spdlog::error("Unsupported runtime {}; supported: SE 1.5.97 / AE 1.6.1170", runtimeVersion.string());
        return false;
    }
    const auto runtimeName = REL::Module::IsSE() ? "Skyrim SE" : "Skyrim AE";
    spdlog::info("Runtime: {} {} | Supported: SE 1.5.97 / AE 1.6.1170", runtimeName, runtimeVersion.string());
    if (REL::Module::IsSE()) {
        spdlog::info("SE 1.5.97: RaceMenu 0.4.16 legacy v2 adapter available");
    }
    spdlog::info("Race policy: 10 vanilla families only; vanilla Vampire -> original family; third-party race -> safe default");
    spdlog::info("Adult scene policy: HeelFix=OFF KneeLimb=ON KneeBody=OFF while OStim/SexLab is active");
    spdlog::info(
        "Diagnostics: debug={} poseProbe={} cameraProbe={} sneakProbe={} surfaceProbe={} furnitureAnimEvents={}",
        g_config.debugLog,
        g_config.enablePoseProbe,
        g_config.enableCameraProbe,
        g_config.enableSneakProbe,
        g_config.enableContactSurfaceProbe,
        g_config.logFurnitureAnimationEvents);

    const auto* messaging = SKSE::GetMessagingInterface();
    if (!messaging || !messaging->RegisterListener(OnSKSEMessage)) {
        spdlog::critical("Failed to register SKSE messaging listener");
        return false;
    }

    return true;
}
