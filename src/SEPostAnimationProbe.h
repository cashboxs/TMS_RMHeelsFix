// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once

#include "SKEEInterface.h"
#include "SittingGroundProbePolicy.h"

namespace TMS::RMHeelFix
{
    class SEPostAnimationProbe final
    {
    public:
        enum class Mode : std::uint8_t
        {
            kDisabled = 0,
            kAutoHeelClearance = 4
        };

        struct AutoTelemetry
        {
            bool leftCalibrated{ false };
            bool rightCalibrated{ false };
        };

        static SEPostAnimationProbe& GetSingleton();

        bool Install();
        void SetRuntimeEnabled(bool enabled);
        [[nodiscard]] bool IsRuntimeEnabled() const noexcept { return runtimeEnabled_.load(std::memory_order_acquire); }
        void Disable();

        [[nodiscard]] bool IsAvailable() const;
        [[nodiscard]] bool IsInstalled() const noexcept { return installed_.load(std::memory_order_acquire); }
        [[nodiscard]] Mode GetMode() const noexcept { return mode_.load(std::memory_order_acquire); }

        [[nodiscard]] bool ShouldSuppressProductionLegs(RE::Actor* actor) const noexcept;

        void ResetAutoCalibration(std::string_view reason = "explicit-reset");
        void OnPostLoadGame();

        struct SeatSample
        {
            bool confirmed{};
            std::uint32_t refID{};
            float seatZ{};
            float gap{};
            float scale{};
        };
        static SeatSample SampleSittingSeat(RE::PlayerCharacter* player, const char* phase);
        void RestartSittingLegSolve();
        [[nodiscard]] float StoredSittingEffort();
        void FinishSittingEquipmentTransition();
        void ForgetSittingVisualRootFallback();
        void OnFurnitureExit(RE::Actor* actor, std::string_view reason);
        [[nodiscard]] bool IsAutomaticFootwearActive() const noexcept { return autoFootwearActive_.load(std::memory_order_acquire); }
        [[nodiscard]] std::uint32_t GetAutomaticFootwearFormID() const noexcept { return autoFootwearFormID_.load(std::memory_order_acquire); }
        [[nodiscard]] AutoTelemetry GetAutoTelemetry() const;

    private:
        SEPostAnimationProbe() = default;

        enum class ContactChoice : std::uint8_t
        {
            kNone = 0,
            kHeel = 1,
            kToe = 2
        };

        enum class FurnitureSessionLockReason : std::uint8_t
        {
            kNone = 0,
            kAir,
            kUncertain,
            kSpecialPose,
            kAuthoredClearance,
            kSolved,
            kProbeFail,
            kReleased,
            kMaxEffort
        };

        struct AutoLegState
        {

            float heelVerticalDrop{ 0.0f };
            float toeVerticalDrop{ 0.0f };

            RE::NiPoint3 heelTipLocal{};
            RE::NiPoint3 toeTipLocal{};
            float currentDeltaDeg{ 0.0f };
            float thighAssistDeltaDeg{ 0.0f };
            float contactEffortDeg{ 0.0f };
            bool thighAssistActive{ false };
            bool thighContactOwned{ false };
            bool thighContactDirectionValid{ false };
            float thighContactRaiseSign{ 0.0f };
            std::uint8_t thighContactProbePhase{ 0 };
            float thighContactProbeBaselineLowest{ 0.0f };
            bool thighContactProbeFailed{ false };
            float thighContactLastLowest{ 0.0f };

            SittingGroundProbe::SupportReference seatedHeelSupport{};
            SittingGroundProbe::SupportReference seatedToeSupport{};
            std::uint8_t seatedFinalRetries{ 0 };
            unsigned seatedSupportReuses{};
            unsigned seatedSupportCasts{};
            bool furnitureSessionLeader{ false };
            bool furnitureSessionLocked{ false };
            float furnitureSessionEffortDeg{ 0.0f };
            FurnitureSessionLockReason furnitureSessionLockReason{ FurnitureSessionLockReason::kNone };

            bool secondaryEndpointAssistActive{ false };
            bool supportAnchorReleaseActive{ false };

            float lastHeelClearance{ 0.0f };
            float lastToeClearance{ 0.0f };
            float lastHeelGroundZ{ 0.0f };
            float lastToeGroundZ{ 0.0f };

            bool calibrated{ false };
            bool heelGroundValid{ false };
            bool toeGroundValid{ false };
            bool hasHeelGroundReference{ false };
            bool hasToeGroundReference{ false };

            ContactChoice activeContact{ ContactChoice::kNone };
            ContactChoice pendingContact{ ContactChoice::kNone };
            float pendingContactSeconds{ 0.0f };
            bool nearContactHold{ false };
            bool dualPenetrationGuardActive{ false };
        };

        static void Thunk(RE::PlayerCharacter* player, float delta);
        void AfterPlayerAnimation(RE::PlayerCharacter* player, float delta);
        void TryAutoCalibrateStanding(RE::PlayerCharacter* player, float delta);
        void ResetStandingCalibrationCandidate() noexcept;
        void ResetActiveCalibration();
        void ClearSessionCalibration(std::string_view reason);
        bool TryApplySessionCalibration(RE::PlayerCharacter* player, float heelHeight, std::string_view reason);
        void StoreSessionCalibration(
            std::uint32_t footwearFormID,
            std::uint32_t raceFormID,
            float skeletonScale,
            float heelHeight,
            const std::array<float, 4>& drops,
            bool fallbackMode);
        void ReplaySittingExit(RE::PlayerCharacter* player);
        void ReplaySittingEffort(RE::PlayerCharacter* player, float effort);
        void RunDirectThighPrimaryProbe(RE::PlayerCharacter* player, float delta);
        void RefreshAutomaticFootwearActivation(RE::PlayerCharacter* player, float delta);
        bool ApplyVisualRootFallback(RE::PlayerCharacter* player);
        bool RestoreVisualRootFallback(RE::PlayerCharacter* player, std::string_view reason);
        [[nodiscard]] std::uint32_t ReadRawSitSleepState(RE::Actor* actor) const noexcept;
        void ResetSeatedGate(std::string_view reason, bool logTransition);

        static inline REL::Relocation<decltype(Thunk)> original_;

        std::atomic_bool installed_{ false };
        std::atomic_bool runtimeEnabled_{ true };
        std::atomic<Mode> mode_{ Mode::kDisabled };

        std::atomic<float> autoMaxDegrees_{ 30.0f };
        std::atomic<float> autoResponseSpeed_{ 20.0f };
        std::atomic<float> heelBackRatio_{ 0.35f };

        std::atomic_bool directThighPrimaryEnabled_{ true };
        std::atomic_uint64_t directThighPrimaryAppliedCount_{ 0 };

        std::atomic_bool autoFootwearActive_{ false };
        std::atomic_uint32_t autoFootwearFormID_{ 0 };
        float autoFootwearCheckAccumulator_{ 0.0f };
        bool autoFootwearInitialized_{ false };

        float standingVisualRootZ_{ 0.0f };
        bool standingVisualRootCaptured_{ false };
        bool visualRootFallbackActive_{ false };

        struct SessionCalibrationEntry
        {
            std::uint32_t footwearFormID{ 0 };
            std::uint32_t raceFormID{ 0 };
            float skeletonScale{ 0.0f };
            float heelHeight{ 0.0f };
            std::array<float, 4> drops{};
            bool fallbackMode{ false };
        };

        std::atomic_bool autoCalibrationSignatureValid_{ false };
        std::atomic_uint32_t autoCalibrationRaceFormID_{ 0 };
        std::atomic<float> autoCalibrationSkeletonScale_{ 0.0f };
        std::atomic<float> autoCalibrationHeelHeight_{ 0.0f };

        mutable std::mutex sessionCalibrationMutex_;
        std::vector<SessionCalibrationEntry> sessionCalibrationCache_{};
        bool calibrationPendingFurnitureSkipLogged_{ false };

        std::atomic_uint64_t callbackCount_{ 0 };
        std::atomic_uint64_t standingCalibrationTicks_{ 0 };

        bool standingCalibrationCandidateActive_{ false };
        float standingCalibrationCandidateSeconds_{ 0.0f };
        std::uint32_t standingCalibrationCandidateSamples_{ 0 };
        std::array<float, 4> standingCalibrationCandidateSumDrops_{};
        std::array<float, 4> standingCalibrationCandidateMinDrops_{};
        std::array<float, 4> standingCalibrationCandidateMaxDrops_{};
        std::array<float, 4> standingCalibrationCandidateLastGroundZ_{};
        float standingCalibrationCandidateMaxGroundSpread_{ 0.0f };
        float standingCalibrationCandidateMinSupportNormalZ_{ 1.0f };
        float standingCalibrationCandidateMaxSlopeDegrees_{ 0.0f };
        bool standingCalibrationCandidateFallbackMode_{ false };

        std::atomic<float> seatedStableSeconds_{ 0.0f };
        std::atomic_bool exitHoldLogged_{ false };
        std::atomic_bool seatedGateOpen_{ false };

        mutable std::mutex autoMutex_;
        AutoLegState leftAuto_{};
        AutoLegState rightAuto_{};

    };
}
