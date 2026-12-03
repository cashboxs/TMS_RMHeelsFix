// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once

#include <limits>

#include "Config.h"
#include "StandingSurfaceSolvePolicy.h"
#include "SittingSeatSolvePolicy.h"
#include "SittingPelvisBlendPolicy.h"
#include "SittingEquipmentPolicy.h"
#include "RacePresets.h"
#include "SKEEInterface.h"

namespace TMS::RMHeelFix
{
    class HeelFixManager final :
        public RE::BSTEventSink<RE::TESEquipEvent>,
        public RE::BSTEventSink<RE::TESFurnitureEvent>,
        public RE::BSTEventSink<SKSE::NiNodeUpdateEvent>,
        public RE::BSTEventSink<RE::BSAnimationGraphEvent>,
        public SKEE::IAddonAttachmentInterface
    {
    public:
        enum class PlayerPoseOwner : std::uint8_t
        {
            kNone = 0,
            kSeated,
            kStanding
        };

        static HeelFixManager& GetSingleton();

        bool Initialize(const Config& config);
        void SetRuntimeEnabled(bool enabled);
        void SetDebugLogging(bool enabled) noexcept { config_.debugLog = enabled; }
        [[nodiscard]] bool IsRuntimeEnabled() const noexcept { return runtimeEnabled_.load(std::memory_order_acquire); }
        [[nodiscard]] bool HasActiveHeel(RE::Actor* actor) const;
        [[nodiscard]] std::optional<float> GetActiveHeelHeight(RE::Actor* actor) const;
        void OnPostLoadGame();
        bool ResetCurrentPlayerRaceCalibration();

        void SetRaceStandingHeightScale(const RacePresetKey& key, float value);
        void SetRaceSittingSeatOffset(const RacePresetKey& key, float value);
        bool SaveRaceCalibration(const RacePresetKey& key);
        void SetAdultSceneSuspended(bool suspended);
        [[nodiscard]] bool IsAdultSceneSuspended() const noexcept;

        [[nodiscard]] PlayerPoseOwner GetPlayerPoseOwner() const noexcept;
        [[nodiscard]] bool ShouldCancelPlayerHeelRootForCurrentPose() const noexcept;
        [[nodiscard]] bool IsPlayerSittingSeatReady() const noexcept;
        [[nodiscard]] std::optional<float> PlayerSittingEquipmentEffort() const noexcept;

        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESEquipEvent* event,
            RE::BSTEventSource<RE::TESEquipEvent>* source) override;

        RE::BSEventNotifyControl ProcessEvent(
            const RE::TESFurnitureEvent* event,
            RE::BSTEventSource<RE::TESFurnitureEvent>* source) override;

        RE::BSEventNotifyControl ProcessEvent(
            const SKSE::NiNodeUpdateEvent* event,
            RE::BSTEventSource<SKSE::NiNodeUpdateEvent>* source) override;

        RE::BSEventNotifyControl ProcessEvent(
            const RE::BSAnimationGraphEvent* event,
            RE::BSTEventSource<RE::BSAnimationGraphEvent>* source) override;

        void OnAttach(
            RE::TESObjectREFR* refr,
            RE::TESObjectARMO* armor,
            RE::TESObjectARMA* addon,
            RE::NiAVObject* object,
            bool isFirstPerson,
            RE::NiNode* skeleton,
            RE::NiNode* root) override;

    private:
        using Clock = std::chrono::steady_clock;
        using TimePoint = Clock::time_point;

        enum class FurniturePhase : std::uint8_t
        {
            kNone,
            kEntering,
            kSeated,
            kExiting
        };

        enum class StablePoseMode : std::uint8_t
        {
            kNone,
            kSitting,
            kStandingWork,
            kStandingLean,
            kSleeping
        };

        struct PosePoint
        {
            float x{ 0.0f };
            float y{ 0.0f };
            float z{ 0.0f };
            bool valid{ false };
        };

        struct ContactSurfaceSample
        {
            PosePoint origin{};
            PosePoint end{};
            PosePoint hit{};
            float anchorZ{ 0.0f };
            float drop{ 0.0f };
            float normalZ{ 0.0f };
            bool rawHit{ false };
            bool accepted{ false };
            const char* rejectReason{ "none" };
        };

        struct ContactSurfaceResult
        {
            PosePoint anchor{};
            float planeZAtAnchor{ 0.0f };
            float meanZ{ 0.0f };
            float minZ{ 0.0f };
            float maxZ{ 0.0f };
            float normalX{ 0.0f };
            float normalY{ 0.0f };
            float normalZ{ 1.0f };
            float confidence{ 0.0f };
            std::uint32_t rayCount{ 0 };
            std::uint32_t rawHitCount{ 0 };
            std::uint32_t acceptedCount{ 0 };
            std::uint32_t clusterCount{ 0 };
            bool valid{ false };
            std::vector<PosePoint> supportPoints{};
        };

        struct LegPose
        {
            PosePoint hip{};
            PosePoint knee{};
            PosePoint ankle{};
            float upperLength{ 0.0f };
            float lowerLength{ 0.0f };
            float thighFromDownDeg{ 0.0f };
            float kneeFlexDeg{ 0.0f };
            float calfFromDownDeg{ 0.0f };
            float footRelativePelvisZ{ 0.0f };
            bool valid{ false };
        };

        struct PoseSnapshot
        {
            PosePoint pelvis{};
            PosePoint torsoEnd{};
            PosePoint leftHand{};
            PosePoint rightHand{};
            LegPose left{};
            LegPose right{};
            float torsoFromVerticalDeg{ 0.0f };
            float torsoLength{ 0.0f };
            float footSeparation{ 0.0f };
            bool likelyLying{ false };
            bool valid{ false };
        };

        struct LegSolverResult
        {
            float rawDistance{ 0.0f };
            float targetDistance{ 0.0f };
            float rawKneeFlex{ 0.0f };
            float targetKneeFlex{ 0.0f };
            float hipDelta{ 0.0f };
            float kneeDelta{ 0.0f };

            float rawVerticalSpan{ 0.0f };
            float canonicalVerticalSpan{ 0.0f };
            float statureFootDelta{ 0.0f };
            float totalTargetLiftZ{ 0.0f };
            bool clamped{ false };
            bool valid{ false };
        };

        struct SolverResult
        {
            float root{ 0.0f };

            float pelvis{ 0.0f };

            float sittingPelvisOffsetWorldZ{ 0.0f };
            float spine{ 0.0f };

            float leftFootLiftWorldZ{ 0.0f };
            float rightFootLiftWorldZ{ 0.0f };

            LegSolverResult left{};
            LegSolverResult right{};
            StablePoseMode mode{ StablePoseMode::kNone };
            bool valid{ false };
        };

        struct ActorState
        {
            RE::FormID formID{ 0 };
            RE::FormID furnitureRefID{ 0 };
            RE::FormID furnitureBaseID{ 0 };
            RacePresetKey raceKey{};
            float raceStandingHeightScale{ 1.0f };
            float raceSittingSeatOffset{ 0.0f };
            float heelHeight{ 0.0f };

            float heelWorldDeltaX{ 0.0f };
            float heelWorldDeltaY{ 0.0f };
            float heelWorldDeltaZ{ 0.0f };
            float heelParentWorldScale{ 1.0f };
            bool correctionApplied{ false };
            bool transformPresent{ false };

            FurniturePhase phase{ FurniturePhase::kNone };
            TimePoint phaseStarted{};
            TimePoint nextStateProbe{};
            std::uint32_t mtStateCount{ 0 };

            bool allowHeelClear{ false };
            bool rootRecoveryPending{ false };

            bool pendingEquipmentVisualCheck{ false };
            std::uint32_t rechecksRemaining{ 0 };
            TimePoint nextRecheck{};
            TimePoint keepAliveUntil{};

            PoseSnapshot basePose{};
            bool hasBasePose{ false };
            StablePoseMode stableMode{ StablePoseMode::kNone };
            SolverResult solved{};
            SittingEquipment::Signature sittingFootwear{};
            SittingEquipment::Signature sittingEquipCandidate{};
            bool sittingEquipPending{};
            bool sittingEquipCandidateValid{};
            bool sittingEquipReleasing{};
            bool sittingEquipDirty{};
            bool sittingSeatAfterEquipment{};
            float sittingEquipEffort{};
            float sittingEquipReleaseFrom{};
            float sittingEquipPelvisFrom{};
            TimePoint sittingEquipQuietSince{};
            TimePoint sittingEquipReleaseAt{};
            TimePoint sittingEquipRootRetryAt{};
            unsigned sittingEquipRootChecks{};
            std::optional<SKEE::INiTransformInterface::Position> sittingPelvisSubmitted{};
            SittingSeatSolve::State sittingSeatSolve{};
            bool sittingSeatPending{};
            bool sittingSeatReleaseAfterSettle{};
            TimePoint sittingSeatNext{};
            RE::FormID sittingSeatRef{};
            float sittingSeatZ{};
            SittingPelvisBlend::State sittingPelvisBlend{};
            TimePoint sittingPelvisBlendStartedAt{};

            bool carriageProbeSession{ false };
            bool carriageRootIsolationSession{ false };
            bool carriageAfterExit{ false };
            TimePoint carriageEnteredAt{};
            TimePoint carriageNextSample{};
            TimePoint carriageExitStateAt{};
            std::uint32_t carriageSampleCount{ 0 };
            std::uint8_t carriageAfterExitCount{ 0 };
            std::uint32_t carriagePreviousSit{ 0xFFFFFFFFu };
            FurniturePhase carriagePreviousPhase{ FurniturePhase::kNone };

            bool standingSpineBlendStarted{ false };
            bool standingSpineBlendActive{ false };
            TimePoint standingSpineBlendStartedAt{};
            float standingSpineBlendFrom{ 0.0f };
            float standingSpineBlendTarget{ 0.0f };
            float standingSpineBlendCurrent{ 0.0f };

            float solvedHeelHeight{ 0.0f };

            TimePoint contactSettleUntil{};

            bool contactSurfaceProbePending{ false };
            TimePoint contactSurfaceProbeAt{};
            unsigned contactSurfaceProbeStage{ 0 };
            bool contactSurfaceProbeLogged{ false };
            StandingSurfaceSolve::State standingSurfaceSolve{};
            ContactSurfaceResult standingSurfaceReference{};

            bool stablePoseVerifyPending{ false };
            TimePoint stablePoseVerifyAt{};
            TimePoint npcPoseSettleStartedAt{};
            PoseSnapshot npcPoseSettleLastPose{};
            bool npcPoseSettleHasLastPose{ false };
            std::uint32_t npcPoseSettleQuietSamples{ 0 };
            std::uint32_t npcPoseSettleSamples{ 0 };
            TimePoint nextNPCTransformRefreshAllowed{};

            bool npcChainHoldProbePending{ false };
            TimePoint npcChainHoldProbeAt{};
            std::uint32_t npcChainHoldProbeStage{ 0 };

            bool sneakProbeInitialized{ false };
            bool sneakLastState{ false };
            bool sneakMotionInitialized{ false };
            bool sneakLastMoving{ false };
            TimePoint nextSneakProbe{};
            bool sneakSeriesPending{ false };
            TimePoint sneakSeriesAt{};
            std::uint8_t sneakSeriesStage{ 0 };
            bool sneakSeriesTargetState{ false };
            PoseSnapshot sneakStandingReference{};
            bool sneakStandingReferenceValid{ false };
            float sneakStandingReferenceHeelHeight{ -1.0f };

            bool npcVisualVerifyPending{ false };
            TimePoint npcVisualVerifyAt{};
            std::uint32_t npcVisualVerifyAttempts{ 0 };
            std::string npcVisualVerifyReason{};
        };

        HeelFixManager() = default;
        ~HeelFixManager() override = default;
        HeelFixManager(const HeelFixManager&) = delete;
        HeelFixManager& operator=(const HeelFixManager&) = delete;

        bool AcquireRaceMenu();
        void SuspendHeelLayerForAdultScene();
        void ResumeHeelLayerAfterAdultScene();
        void RegisterEventSinks();
        void StartTicker();
        void Wake();
        void TickMainThread();
        bool UsesPlayerSittingEquipment(RE::Actor* actor, const ActorState& state) const;
        SittingEquipment::Signature ReadSittingFootwear(RE::Actor* actor) const;
        void QueuePlayerSittingEquipment(RE::Actor* actor, ActorState& state);
        void AdvancePlayerSittingEquipment(RE::Actor* actor, ActorState& state, TimePoint now);
        void RepairPlayerSittingEquipmentNodes(RE::Actor* actor, ActorState& state);
        bool PlayerSittingEquipmentRootReady(RE::Actor* actor, const ActorState& state) const;
        void AdvancePlayerSittingSeat(RE::Actor* actor, ActorState& state, TimePoint now);
        bool WritePlayerSittingPelvis(RE::Actor* actor, ActorState& state, float worldZ);
        void AdvancePlayerSittingPelvisBlend(RE::Actor* actor, ActorState& state, TimePoint now);

        ActorState& GetOrCreateState(RE::Actor* actor);
        void RefreshRaceCalibration(RE::Actor* actor, ActorState& state, bool logChange = false);
        ActorState* FindState(RE::FormID formID);
        ActorState* GetOrAdmitState(RE::Actor* actor, std::string_view reason);
        void RefreshAnimationSink(RE::Actor* actor);
        void ScheduleReconcile(RE::Actor* actor, bool allowClear);
        void ReconcileHeel(RE::Actor* actor, ActorState& state);
        std::optional<float> ReadHeelHeight(RE::Actor* actor) const;
        void FullRefreshRaceMenu(RE::Actor* actor, ActorState& state, std::string_view reason);
        void ReapplyRootTransforms(RE::Actor* actor, ActorState& state, std::string_view reason);
        void LogVisualRoot(RE::Actor* actor, const ActorState& state, std::string_view reason) const;
        void LogCameraProbe(RE::Actor* actor, const ActorState& state, std::string_view reason) const;
        void ScheduleContactSurfaceProbe(ActorState& state);
        void RunContactSurfaceProbe(RE::Actor* actor, ActorState& state);
        ContactSurfaceResult ScanContactSurface(
            RE::Actor* actor,
            const PosePoint& anchor,
            const std::vector<PosePoint>& rayAnchors,
            float minDrop,
            float maxDrop,
            float minSurfaceZ,
            std::string_view label) const;
        void RequestNPCTransformRefresh(RE::Actor* actor, ActorState& state, std::string_view reason);
        void ScheduleNPCVisualVerify(ActorState& state, std::string_view reason, bool resetAttempts = true);
        void VerifyNPCVisualRoot(RE::Actor* actor, ActorState& state);
        void LogNPCVisualRoot(RE::Actor* actor, const ActorState& state, std::string_view reason) const;
        void LogNPCChainProbe(RE::Actor* actor, const ActorState& state, std::string_view reason) const;
        float ResolveSharedRootCorrection(RE::Actor* actor, const ActorState& state, float legacyCorrection,
            std::string_view reason, bool logDecision) const;
        void VerifyNPCStablePose(RE::Actor* actor, ActorState& state);
        void ProbeNPCChainHold(RE::Actor* actor, ActorState& state);
        std::optional<std::uint32_t> ReadRawActorState1Word(RE::Actor* actor) const;
        std::optional<std::uint32_t> ReadRawSitSleepState(RE::Actor* actor) const;
        void LogParityProbe(RE::Actor* actor, const ActorState& state, std::string_view reason) const;
        void ProbeSneakState(RE::Actor* actor, ActorState& state);
        void RunSneakProbeSeries(RE::Actor* actor, ActorState& state);
        void LogSneakProbe(RE::Actor* actor, const ActorState& state, std::string_view reason) const;
        PoseSnapshot CapturePose(RE::Actor* actor) const;
        StablePoseMode ClassifySittingPose(const PoseSnapshot& pose) const;
        void LogPoseProbe(RE::Actor* actor, ActorState& state, std::string_view stage, bool storeAsBase);
        SolverResult SolvePose(const ActorState& state, const PoseSnapshot& pose, StablePoseMode mode) const;
        void RebuildSolver(ActorState& state, StablePoseMode mode, std::string_view reason);
        void ApplySolvedCorrection(RE::Actor* actor, ActorState& state, std::string_view reason);
        void AdvanceStandingSpineBlend(RE::Actor* actor, ActorState& state, TimePoint now);
        void LogStandingSpineBlendAnchors(RE::Actor* actor, const ActorState& state, std::string_view stage) const;
        void LogFurnitureTarget(RE::Actor* actor, ActorState& state, RE::TESObjectREFR* furniture, std::string_view eventName) const;
        void LogCarriageProbe(RE::Actor* actor, const ActorState& state, std::string_view stage) const;
        void AdvanceCarriageProbe(RE::Actor* actor, ActorState& state, TimePoint now);
        void CleanupOurTransforms(RE::Actor* actor, bool updateVisuals);
        void HandleAttachmentSettled(RE::FormID actorID, RE::FormID armorID);

        void EvaluateFurnitureParity(RE::Actor* actor, ActorState& state, std::string_view reason, bool forceLog = false);
        void FinalizeFurnitureExit(RE::Actor* actor, ActorState& state, std::string_view reason);
        void SetCorrectionDirect(RE::Actor* actor, ActorState& state, bool shouldApply, std::string_view reason);
        void ApplyCorrection(RE::Actor* actor, ActorState& state, float correction, std::string_view reason);
        void RemoveCorrection(RE::Actor* actor, ActorState& state, std::string_view reason);

        bool ShouldManage(RE::Actor* actor) const;
        bool IsFemale(RE::Actor* actor) const;
        bool IsFootwearForm(RE::FormID formID) const;
        bool HasOurCorrectionTransforms(RE::Actor* actor) const;
        bool IsRootVisualOffsetOutOfSync(RE::Actor* actor, float* delta = nullptr) const;
        static const char* PhaseName(FurniturePhase phase);
        static const char* StableModeName(StablePoseMode mode);

        Config config_{};
        std::atomic_bool carriageRootIsolationRequested_{ false };
        std::atomic_bool runtimeEnabled_{ true };
        std::atomic_bool menuHeightReapplyQueued_{ false };
        std::atomic_bool menuSittingReapplyQueued_{ false };
        SKEE::INiTransformInterface* niTransform_{ nullptr };
        SKEE::IActorUpdateManager* actorUpdateManager_{ nullptr };
        std::unordered_map<RE::FormID, ActorState> states_;

        std::jthread ticker_{};
        std::atomic_bool tickNeeded_{ false };
        std::atomic_bool adultSceneSuspended_{ false };
        std::atomic_bool adultSceneRequestedSuspended_{ false };
        std::atomic_bool taskQueued_{ false };
        bool sinksRegistered_{ false };
        bool attachmentObserverRegistered_{ false };
        bool raceMenuRetryPending_{ false };
        TimePoint nextRaceMenuRetry_{};
        TimePoint raceMenuRetryDeadline_{};
        std::uint32_t raceMenuRetryAttempts_{ 0 };
    };
}
