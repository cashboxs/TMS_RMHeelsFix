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

            if (key == "bEnableNPCs") {
                cfg.enableNPCs = ParseBool(value, cfg.enableNPCs);
            } else if (key == "bDebugLog") {
                cfg.debugLog = ParseBool(value, cfg.debugLog);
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
        cfg.standingLeanWaistDropRatio = std::clamp(cfg.standingLeanWaistDropRatio, 0.0f, 1.5f);
        cfg.standingLeanHeightRatio = std::clamp(cfg.standingLeanHeightRatio, 0.0f, 1.5f);
        cfg.standingLeanMaxSpineDeltaDeg = std::clamp(cfg.standingLeanMaxSpineDeltaDeg, 0.0f, 60.0f);
        cfg.standingLeanSpineSign = std::clamp(cfg.standingLeanSpineSign, -1.0f, 1.0f);
        cfg.standingHeightNormalizeDelayMs = std::clamp<std::uint32_t>(cfg.standingHeightNormalizeDelayMs, 16, 200);
        cfg.standingHeightNormalizeDeadband = std::clamp(cfg.standingHeightNormalizeDeadband, 0.0f, 5.0f);
        cfg.standingHeightSettleTimeoutMs = std::clamp<std::uint32_t>(cfg.standingHeightSettleTimeoutMs, 100, 1000);
        cfg.standingHeightQuietSamples = std::clamp<std::uint32_t>(cfg.standingHeightQuietSamples, 1, 6);
        cfg.standingHeightQuietEpsilon = std::clamp(cfg.standingHeightQuietEpsilon, 0.01f, 2.0f);
        cfg.standingHeightRootPropagationTolerance = std::clamp(cfg.standingHeightRootPropagationTolerance, 0.10f, 5.0f);
        cfg.standingHeightCalibrationStepDeg = std::clamp(cfg.standingHeightCalibrationStepDeg, 0.5f, 8.0f);
        cfg.standingHeightMinResponsePerDeg = std::clamp(cfg.standingHeightMinResponsePerDeg, 0.01f, 2.0f);
        cfg.standingHeightReferenceScale = std::clamp(cfg.standingHeightReferenceScale, 0.50f, 1.50f);
        cfg.standingHeightScaleDeadband = std::clamp(cfg.standingHeightScaleDeadband, 0.0f, 0.10f);
        cfg.standingHeightMaxDrop = std::clamp(cfg.standingHeightMaxDrop, 0.0f, 30.0f);
        cfg.standingHeightMaxSpineDeltaDeg = std::clamp(cfg.standingHeightMaxSpineDeltaDeg, 0.0f, 30.0f);
        cfg.standingContactDeadband = std::clamp(cfg.standingContactDeadband, 0.0f, 10.0f);
        cfg.standingContactGainDegPerUnit = std::clamp(cfg.standingContactGainDegPerUnit, 0.0f, 10.0f);
        cfg.standingContactMaxStepDeg = std::clamp(cfg.standingContactMaxStepDeg, 0.0f, 15.0f);
        cfg.standingContactMaxIterations = std::clamp<std::uint32_t>(cfg.standingContactMaxIterations, 1, 12);
        cfg.standingContactProbeDelayMs = std::clamp<std::uint32_t>(cfg.standingContactProbeDelayMs, 16, 500);
        cfg.standingSurfaceProbeDepth = std::clamp(cfg.standingSurfaceProbeDepth, 2.0f, 40.0f);
        cfg.standingSurfaceRayStartOffset = std::clamp(cfg.standingSurfaceRayStartOffset, 0.0f, 4.0f);
        cfg.standingSurfaceHandClearance = std::clamp(cfg.standingSurfaceHandClearance, 0.0f, 5.0f);
        cfg.standingSurfaceMinNormalZ = std::clamp(cfg.standingSurfaceMinNormalZ, 0.0f, 1.0f);
        cfg.standingSurfaceMaxPairHeightDelta = std::clamp(cfg.standingSurfaceMaxPairHeightDelta, 0.5f, 20.0f);
        cfg.standingContactMinObservedMove = std::clamp(cfg.standingContactMinObservedMove, 0.01f, 5.0f);
        cfg.standingContactPropagationRetryMs = std::clamp<std::uint32_t>(cfg.standingContactPropagationRetryMs, 16, 500);
        cfg.standingContactMaxPropagationWaits = std::clamp<std::uint32_t>(cfg.standingContactMaxPropagationWaits, 1, 20);
        cfg.standingContactHotSwapSettleMs = std::clamp<std::uint32_t>(cfg.standingContactHotSwapSettleMs, 0, 1000);
        cfg.contactSurfaceProbeDelayMs = std::clamp<std::uint32_t>(cfg.contactSurfaceProbeDelayMs, 50, 1000);
        cfg.contactSurfaceRayStartAbove = std::clamp(cfg.contactSurfaceRayStartAbove, 2.0f, 40.0f);
        cfg.contactSurfaceRayDepthBelow = std::clamp(cfg.contactSurfaceRayDepthBelow, 10.0f, 80.0f);
        cfg.contactSurfaceGridRadius = std::clamp(cfg.contactSurfaceGridRadius, 1.0f, 15.0f);
        cfg.contactSurfaceMinNormalZ = std::clamp(cfg.contactSurfaceMinNormalZ, 0.0f, 1.0f);
        cfg.contactSurfaceClusterTolerance = std::clamp(cfg.contactSurfaceClusterTolerance, 0.25f, 8.0f);
        cfg.contactSurfaceStandingMinFootClearance = std::clamp(cfg.contactSurfaceStandingMinFootClearance, 0.0f, 60.0f);
        cfg.contactSurfaceStandingMinDrop = std::clamp(cfg.contactSurfaceStandingMinDrop, -30.0f, 20.0f);
        cfg.contactSurfaceStandingMaxDrop = std::clamp(cfg.contactSurfaceStandingMaxDrop, 5.0f, 60.0f);
        cfg.contactSurfaceSeatMinDrop = std::clamp(cfg.contactSurfaceSeatMinDrop, 0.0f, 30.0f);
        cfg.contactSurfaceSeatMaxDrop = std::clamp(cfg.contactSurfaceSeatMaxDrop, 10.0f, 60.0f);
        if (cfg.contactSurfaceStandingMaxDrop < cfg.contactSurfaceStandingMinDrop) {
            std::swap(cfg.contactSurfaceStandingMaxDrop, cfg.contactSurfaceStandingMinDrop);
        }
        if (cfg.contactSurfaceSeatMaxDrop < cfg.contactSurfaceSeatMinDrop) {
            std::swap(cfg.contactSurfaceSeatMaxDrop, cfg.contactSurfaceSeatMinDrop);
        }
        cfg.npcTransformRefreshCooldownMs = std::clamp<std::uint32_t>(cfg.npcTransformRefreshCooldownMs, 50, 1000);
        cfg.npcStablePoseVerifyDelayMs = std::clamp<std::uint32_t>(cfg.npcStablePoseVerifyDelayMs, 25, 250);
        cfg.standingLeanRootReapplyRatio = std::clamp(cfg.standingLeanRootReapplyRatio, 0.0f, 2.0f);
        cfg.standingLeanMaxRootReapply = std::clamp(cfg.standingLeanMaxRootReapply, 0.0f, 30.0f);
        cfg.standingLeanFootLiftRatio = std::clamp(cfg.standingLeanFootLiftRatio, 0.0f, 1.5f);
        cfg.standingLeanMaxFootLift = std::clamp(cfg.standingLeanMaxFootLift, 0.0f, 30.0f);
        cfg.recheckCountFootwear = std::max<std::uint32_t>(1, cfg.recheckCountFootwear);
        cfg.recheckCountOther = std::max<std::uint32_t>(1, cfg.recheckCountOther);
        cfg.recheckIntervalMs = std::max<std::uint32_t>(10, cfg.recheckIntervalMs);
        cfg.tickIntervalMs = std::clamp<std::uint32_t>(cfg.tickIntervalMs, 8, 100);
        cfg.stateKeepAliveMs = std::max<std::uint32_t>(1000, cfg.stateKeepAliveMs);
        return cfg;
    }

}
