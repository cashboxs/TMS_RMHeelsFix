// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once

namespace TMS::RMHeelFix
{
    struct Config
    {
        bool enabled{ true };
        bool enablePlayer{ true };
        bool enableNPCs{ true };
        bool logEnabled{ true };
        bool debugLog{ false };

        bool verboseDebugLog{ false };
        bool logFurnitureAnimationEvents{ false };
        bool enableAdvancedSitting{ true };
        bool enablePoseProbe{ false };
        bool poseProbePlayerOnly{ true };

        bool enableIntegratedKneeFix{ true };
        bool enableKneeFixNPCs{ true };
        float kneeFixAmount{ 1.0f };
        float kneeFixBodyAmount{ 1.0f };
        std::uint32_t kneeFixUpdateIntervalMs{ 16 };
        std::uint32_t kneeFixActorScanIntervalMs{ 250 };

        bool enableSneakProbe{ false };
        std::uint32_t sneakProbeIntervalMs{ 50 };

        float minHeelHeight{ 0.50f };

        std::uint32_t stateProbeIntervalMs{ 16 };

        bool enableLegIK{ true };
        float solverMaxHipDeltaDeg{ 28.0f };
        float solverMaxKneeDeltaDeg{ 55.0f };
        float solverTargetHeightRatio{ 1.0f };

        bool enableSittingHeightCompensation{ true };
        float sittingHeightReferenceScale{ 1.0f };
        float sittingHeightScaleDeadband{ 0.005f };
        float sittingHeightMaxFootDelta{ 6.0f };

        float leftHipSign{ 1.0f };
        float rightHipSign{ 1.0f };
        float leftKneeSign{ -1.0f };
        float rightKneeSign{ -1.0f };

        bool enableStandingLeanSolver{ true };
        bool enableCameraProbe{ false };
        float standingLeanMaxThighFromDownDeg{ 25.0f };
        float standingLeanMaxKneeFlexDeg{ 35.0f };
        float standingLeanMinTorsoFromVerticalDeg{ 18.0f };
        float standingLeanMaxTorsoFromVerticalDeg{ 70.0f };

        bool enableStandingLeanWaistCompensation{ true };
        float standingLeanMaxSpineDeltaDeg{ 30.0f };
        float standingLeanSpineSign{ -1.0f };

        float standingSurfaceMaxPairHeightDelta{ 5.0f };
        std::uint32_t standingContactHotSwapSettleMs{ 220 };

        bool carriageRootIsolationTest{ false };
        bool enableContactSurfaceProbe{ false };
        float contactSurfaceRayStartAbove{ 18.0f };
        float contactSurfaceRayDepthBelow{ 40.0f };
        float contactSurfaceGridRadius{ 5.0f };
        float contactSurfaceMinNormalZ{ 0.55f };
        float contactSurfaceClusterTolerance{ 2.25f };
        float contactSurfaceStandingMinFootClearance{ 20.0f };
        float contactSurfaceStandingMinDrop{ -12.0f };
        float contactSurfaceStandingMaxDrop{ 30.0f };

        bool enableNPCTransformRefresh{ true };

        std::uint32_t npcTransformRefreshCooldownMs{ 150 };

        std::uint32_t npcStablePoseVerifyDelayMs{ 50 };

        bool enableStandingLeanFootLift{ false };
        float standingLeanFootLiftRatio{ 1.0f };
        float standingLeanMaxFootLift{ 12.0f };

        std::uint32_t recheckCountFootwear{ 8 };
        std::uint32_t recheckCountOther{ 4 };
        std::uint32_t recheckIntervalMs{ 50 };
        std::uint32_t tickIntervalMs{ 16 };
        std::uint32_t stateKeepAliveMs{ 2500 };

        static Config Load();
        static bool SaveMasterEnabled(bool enabled);
        static bool SaveLogEnabled(bool enabled);
        static bool SaveDebugLog(bool enabled);
    };
}
