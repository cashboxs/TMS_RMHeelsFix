// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#include "PCH.h"
#include "Config.h"

namespace TMS::RMHeelFix
{
    namespace
    {
        std::string Trim(std::string value)
        {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) {
                return {};
            }
            const auto last = value.find_last_not_of(" \t\r\n");
            return value.substr(first, last - first + 1);
        }

        bool ParseBool(std::string value, bool fallback)
        {
            value = Trim(std::move(value));
            std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
                return static_cast<char>(std::tolower(c));
            });
            if (value == "1" || value == "true" || value == "yes" || value == "on") {
                return true;
            }
            if (value == "0" || value == "false" || value == "no" || value == "off") {
                return false;
            }
            return fallback;
        }

        bool SaveBoolSetting(std::string_view key, bool enabled)
        {
            constexpr auto kPath = "Data/SKSE/Plugins/TMS_RMHeelFix.ini";
            std::vector<std::string> lines;
            {
                std::ifstream in(kPath);
                std::string line;
                while (std::getline(in, line)) {
                    lines.push_back(line);
                }
            }

            bool replaced = false;
            for (auto& line : lines) {
                const auto trimmed = Trim(line);
                if (trimmed.empty() || trimmed.front() == ';' || trimmed.front() == '#' || trimmed.front() == '[') {
                    continue;
                }
                const auto split = trimmed.find('=');
                if (split == std::string::npos) {
                    continue;
                }
                if (Trim(trimmed.substr(0, split)) == key) {
                    line = std::string(key) + "=" + (enabled ? "true" : "false");
                    replaced = true;
                }
            }

            if (!replaced) {
                if (!lines.empty() && !lines.back().empty()) {
                    lines.emplace_back();
                }
                lines.emplace_back(std::string(key) + "=" + (enabled ? "true" : "false"));
            }

            const std::filesystem::path path(kPath);
            std::error_code ec;
            std::filesystem::create_directories(path.parent_path(), ec);
            const auto tempPath = std::filesystem::path(path.string() + ".tmp");
            {
                std::ofstream out(tempPath, std::ios::trunc | std::ios::binary);
                if (!out.is_open()) {
                    return false;
                }
                for (const auto& line : lines) {
                    out << line << '\n';
                }
                out.flush();
                if (!out.good()) {
                    return false;
                }
                out.close();
                if (!out.good()) {
                    return false;
                }
            }

            if (!::MoveFileExW(tempPath.c_str(), path.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                std::filesystem::remove(tempPath, ec);
                return false;
            }
            return true;
        }

    }

    Config Config::Load()
    {
        Config cfg;
        std::ifstream file("Data/SKSE/Plugins/TMS_RMHeelFix.ini");
        if (!file.is_open()) {
            return cfg;
        }

        std::string line;
        while (std::getline(file, line)) {
            line = Trim(std::move(line));
            if (line.empty() || line.front() == ';' || line.front() == '#' || line.front() == '[') {
                continue;
            }

            const auto split = line.find('=');
            if (split == std::string::npos) {
                continue;
            }

            const auto key = Trim(line.substr(0, split));
            const auto value = Trim(line.substr(split + 1));

            if (key == "bEnabled") {
                cfg.enabled = ParseBool(value, cfg.enabled);
            } else if (key == "bEnableNPCs") {
                cfg.enableNPCs = ParseBool(value, cfg.enableNPCs);
            } else if (key == "bEnableLog") {
                cfg.logEnabled = ParseBool(value, cfg.logEnabled);
            } else if (key == "bDebugLog") {
                cfg.debugLog = ParseBool(value, cfg.debugLog);
            } else if (key == "bVerboseDebugLog") {
                cfg.verboseDebugLog = ParseBool(value, cfg.verboseDebugLog);
            } else if (key == "bEnableContactSurfaceProbe") {
                cfg.enableContactSurfaceProbe = ParseBool(value, cfg.enableContactSurfaceProbe);
            }
        }

        cfg.enableKneeFixNPCs = cfg.enableNPCs;

        cfg.kneeFixAmount = std::clamp(cfg.kneeFixAmount, 0.0f, 3.0f);
        cfg.kneeFixBodyAmount = std::clamp(cfg.kneeFixBodyAmount, 0.0f, 3.0f);
        cfg.kneeFixUpdateIntervalMs = std::clamp<std::uint32_t>(cfg.kneeFixUpdateIntervalMs, 8, 100);
        cfg.kneeFixActorScanIntervalMs = std::clamp<std::uint32_t>(cfg.kneeFixActorScanIntervalMs, 50, 2000);
        cfg.minHeelHeight = std::max(0.0f, cfg.minHeelHeight);
        cfg.sneakProbeIntervalMs = std::clamp<std::uint32_t>(cfg.sneakProbeIntervalMs, 25, 250);
        cfg.stateProbeIntervalMs = std::clamp<std::uint32_t>(cfg.stateProbeIntervalMs, 8, 250);
        cfg.solverMaxHipDeltaDeg = std::clamp(cfg.solverMaxHipDeltaDeg, 0.0f, 60.0f);
        cfg.solverMaxKneeDeltaDeg = std::clamp(cfg.solverMaxKneeDeltaDeg, 0.0f, 90.0f);
        cfg.solverTargetHeightRatio = std::clamp(cfg.solverTargetHeightRatio, 0.0f, 1.5f);
        cfg.sittingHeightReferenceScale = std::clamp(cfg.sittingHeightReferenceScale, 0.50f, 1.50f);
        cfg.sittingHeightScaleDeadband = std::clamp(cfg.sittingHeightScaleDeadband, 0.0f, 0.10f);
        cfg.sittingHeightMaxFootDelta = std::clamp(cfg.sittingHeightMaxFootDelta, 0.0f, 12.0f);
        cfg.leftHipSign = std::clamp(cfg.leftHipSign, -1.0f, 1.0f);
        cfg.rightHipSign = std::clamp(cfg.rightHipSign, -1.0f, 1.0f);
        cfg.leftKneeSign = std::clamp(cfg.leftKneeSign, -1.0f, 1.0f);
        cfg.rightKneeSign = std::clamp(cfg.rightKneeSign, -1.0f, 1.0f);
        cfg.standingLeanMaxThighFromDownDeg = std::clamp(cfg.standingLeanMaxThighFromDownDeg, 0.0f, 90.0f);
        cfg.standingLeanMaxKneeFlexDeg = std::clamp(cfg.standingLeanMaxKneeFlexDeg, 0.0f, 120.0f);
        cfg.standingLeanMinTorsoFromVerticalDeg = std::clamp(cfg.standingLeanMinTorsoFromVerticalDeg, 0.0f, 90.0f);
        cfg.standingLeanMaxTorsoFromVerticalDeg = std::clamp(cfg.standingLeanMaxTorsoFromVerticalDeg, cfg.standingLeanMinTorsoFromVerticalDeg, 120.0f);
        cfg.standingLeanMaxSpineDeltaDeg = std::clamp(cfg.standingLeanMaxSpineDeltaDeg, 0.0f, 60.0f);
        cfg.standingLeanSpineSign = std::clamp(cfg.standingLeanSpineSign, -1.0f, 1.0f);
        cfg.standingSurfaceMaxPairHeightDelta = std::clamp(cfg.standingSurfaceMaxPairHeightDelta, 0.5f, 20.0f);
        cfg.standingContactHotSwapSettleMs = std::clamp<std::uint32_t>(cfg.standingContactHotSwapSettleMs, 0, 1000);
        cfg.contactSurfaceRayStartAbove = std::clamp(cfg.contactSurfaceRayStartAbove, 2.0f, 40.0f);
        cfg.contactSurfaceRayDepthBelow = std::clamp(cfg.contactSurfaceRayDepthBelow, 10.0f, 80.0f);
        cfg.contactSurfaceGridRadius = std::clamp(cfg.contactSurfaceGridRadius, 1.0f, 15.0f);
        cfg.contactSurfaceMinNormalZ = std::clamp(cfg.contactSurfaceMinNormalZ, 0.0f, 1.0f);
        cfg.contactSurfaceClusterTolerance = std::clamp(cfg.contactSurfaceClusterTolerance, 0.25f, 8.0f);
        cfg.contactSurfaceStandingMinFootClearance = std::clamp(cfg.contactSurfaceStandingMinFootClearance, 0.0f, 60.0f);
        cfg.contactSurfaceStandingMinDrop = std::clamp(cfg.contactSurfaceStandingMinDrop, -30.0f, 20.0f);
        cfg.contactSurfaceStandingMaxDrop = std::clamp(cfg.contactSurfaceStandingMaxDrop, 5.0f, 60.0f);
        if (cfg.contactSurfaceStandingMaxDrop < cfg.contactSurfaceStandingMinDrop) {
            std::swap(cfg.contactSurfaceStandingMaxDrop, cfg.contactSurfaceStandingMinDrop);
        }
        cfg.npcTransformRefreshCooldownMs = std::clamp<std::uint32_t>(cfg.npcTransformRefreshCooldownMs, 50, 1000);
        cfg.npcStablePoseVerifyDelayMs = std::clamp<std::uint32_t>(cfg.npcStablePoseVerifyDelayMs, 25, 250);
        cfg.standingLeanFootLiftRatio = std::clamp(cfg.standingLeanFootLiftRatio, 0.0f, 1.5f);
        cfg.standingLeanMaxFootLift = std::clamp(cfg.standingLeanMaxFootLift, 0.0f, 30.0f);
        cfg.recheckCountFootwear = std::max<std::uint32_t>(1, cfg.recheckCountFootwear);
        cfg.recheckCountOther = std::max<std::uint32_t>(1, cfg.recheckCountOther);
        cfg.recheckIntervalMs = std::max<std::uint32_t>(10, cfg.recheckIntervalMs);
        cfg.tickIntervalMs = std::clamp<std::uint32_t>(cfg.tickIntervalMs, 8, 100);
        cfg.stateKeepAliveMs = std::max<std::uint32_t>(1000, cfg.stateKeepAliveMs);
        return cfg;
    }

    bool Config::SaveMasterEnabled(bool enabled)
    {
        return SaveBoolSetting("bEnabled", enabled);
    }

    bool Config::SaveLogEnabled(bool enabled)
    {
        return SaveBoolSetting("bEnableLog", enabled);
    }

    bool Config::SaveDebugLog(bool enabled)
    {
        return SaveBoolSetting("bDebugLog", enabled);
    }

}
