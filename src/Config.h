#pragma once

namespace TMS::RMHeelFix
{
    struct Config
    {
        bool enablePlayer{ true };
        bool enableNPCs{ true };
        bool debugLog{ false };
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

        float standingLeanWaistDropRatio{ 0.50f };
        
        float standingLeanHeightRatio{ 0.0f };
        float standingLeanMaxSpineDeltaDeg{ 30.0f };
        float standingLeanSpineSign{ -1.0f };

        bool enableStandingHeightCompensation{ false };
        std::uint32_t standingHeightNormalizeDelayMs{ 50 };  
        float standingHeightNormalizeDeadband{ 0.75f };
        float standingHeightNormalizeGainDegPerUnit{ 1.25f }; 
        float standingHeightNormalizeMaxStepDeg{ 6.0f };      
        std::uint32_t standingHeightSettleTimeoutMs{ 350 };
        std::uint32_t standingHeightQuietSamples{ 2 };
        float standingHeightQuietEpsilon{ 0.15f };
        float standingHeightRootPropagationTolerance{ 0.20f }; 
        float standingHeightCalibrationStepDeg{ 4.0f };
        float standingHeightMinResponsePerDeg{ 0.10f };

        float standingHeightReferenceScale{ 1.0f };
        float standingHeightScaleDeadband{ 0.005f };
        float standingHeightMaxDrop{ 16.0f }; 
        float standingHeightMaxSpineDeltaDeg{ 18.0f };

        bool enableStandingContactSolver{ false };
        float standingContactDeadband{ 0.25f };
        float standingContactGainDegPerUnit{ 1.25f };
        float standingContactMaxStepDeg{ 4.0f };
        std::uint32_t standingContactMaxIterations{ 4 };
        std::uint32_t standingContactProbeDelayMs{ 80 };
        bool enableStandingSurfaceContact{ false };
        float standingSurfaceProbeDepth{ 14.0f };
        float standingSurfaceRayStartOffset{ 0.75f };
        float standingSurfaceHandClearance{ 1.50f };
        float standingSurfaceMinNormalZ{ 0.45f };
        float standingSurfaceMaxPairHeightDelta{ 5.0f };
        float standingContactMinObservedMove{ 0.12f };
        std::uint32_t standingContactPropagationRetryMs{ 60 };
        std::uint32_t standingContactMaxPropagationWaits{ 6 };
        std::uint32_t standingContactHotSwapSettleMs{ 220 };

        bool enableContactSurfaceProbe{ false };
        std::uint32_t contactSurfaceProbeDelayMs{ 180 };
        float contactSurfaceRayStartAbove{ 18.0f };
        float contactSurfaceRayDepthBelow{ 40.0f };
        float contactSurfaceGridRadius{ 5.0f };
        float contactSurfaceMinNormalZ{ 0.55f };
        float contactSurfaceClusterTolerance{ 2.25f };
        float contactSurfaceStandingMinFootClearance{ 20.0f };
        float contactSurfaceStandingMinDrop{ -12.0f };
        float contactSurfaceStandingMaxDrop{ 30.0f };
        float contactSurfaceSeatMinDrop{ 7.0f };
        float contactSurfaceSeatMaxDrop{ 38.0f };

        bool enableNPCTransformRefresh{ true };

        std::uint32_t npcTransformRefreshCooldownMs{ 150 };
        
        std::uint32_t npcStablePoseVerifyDelayMs{ 50 };

        bool enableStandingLeanRootReapply{ false };
        float standingLeanRootReapplyRatio{ 1.0f };
        float standingLeanMaxRootReapply{ 12.0f };
        bool enableStandingLeanFootLift{ false };
        float standingLeanFootLiftRatio{ 1.0f };
        float standingLeanMaxFootLift{ 12.0f };

        std::uint32_t recheckCountFootwear{ 8 };
        std::uint32_t recheckCountOther{ 4 };
        std::uint32_t recheckIntervalMs{ 50 };
        std::uint32_t tickIntervalMs{ 16 };
        std::uint32_t stateKeepAliveMs{ 2500 };

        static Config Load();
    };
}
