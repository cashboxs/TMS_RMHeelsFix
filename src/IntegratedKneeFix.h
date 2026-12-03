// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once

#include "Config.h"
#include "SKEEInterface.h"

#include <unordered_set>

namespace TMS::RMHeelFix
{
    class IntegratedKneeFix final : public RE::BSTEventSink<SKSE::ModCallbackEvent>
    {
    public:
        static IntegratedKneeFix& GetSingleton();

        bool Initialize(const Config& config);
        void SetRuntimeEnabled(bool enabled);
        [[nodiscard]] bool IsRuntimeEnabled() const noexcept { return runtimeEnabled_.load(std::memory_order_acquire); }
        void OnPostLoadGame();

        RE::BSEventNotifyControl ProcessEvent(
            const SKSE::ModCallbackEvent* event,
            RE::BSTEventSource<SKSE::ModCallbackEvent>* source) override;

    private:
        using Clock = std::chrono::steady_clock;
        using TimePoint = Clock::time_point;

        struct KneeState
        {
            RE::FormID formID{ 0 };
            std::uint64_t seenGeneration{ 0 };
            float lx{ 0.0f };
            float ly{ 0.0f };
            float rx{ 0.0f };
            float ry{ 0.0f };
            float bodyZ{ 0.0f };
            bool limbApplied{ false };
            bool bodyApplied{ false };
        };

        IntegratedKneeFix() = default;
        ~IntegratedKneeFix() override = default;
        IntegratedKneeFix(const IntegratedKneeFix&) = delete;
        IntegratedKneeFix& operator=(const IntegratedKneeFix&) = delete;

        void RefreshAdultSceneGate();
        void RegisterAdultSceneEvents();

        void StartTicker();
        void QueueTick();
        void TickMainThread();
        void RefreshActorSet();
        bool ShouldTrack(RE::Actor* actor) const;
        bool ApplyActor(RE::Actor* actor, KneeState& state, bool bodyBlocked);
        void RemoveActor(RE::Actor* actor, KneeState& state, bool removeLimb, bool removeBody);
        void RemoveAllBodyCompensation();
        void CleanupAllTracked();

        static bool ReadLocalEulerDegrees(RE::Actor* actor, const char* nodeName, RE::NiPoint3& outDegrees);

        Config config_{};
        std::atomic_bool runtimeEnabled_{ true };
        SKEE::INiTransformInterface* niTransform_{ nullptr };
        SKEE::IActorUpdateManager* actorUpdateManager_{ nullptr };
        std::unordered_map<RE::FormID, KneeState> states_;
        std::unordered_set<std::uint32_t> ostimThreads_;
        bool ostimThreadFallbackActive_{ false };
        bool ostimLegacyActive_{ false };
        std::uint32_t sexLabClassicActiveCount_{ 0 };
        std::uint32_t sexLabHookActiveCount_{ 0 };
        bool sexLabClassicSeen_{ false };
        bool sexLabHookSeen_{ false };
        std::mutex sceneMutex_;

        std::jthread ticker_{};
        std::atomic_bool taskQueued_{ false };
        std::atomic_bool bodyBlocked_{ false };
        std::atomic_bool adultSceneActive_{ false };
        std::atomic_bool bodyBlockDirty_{ false };
        bool sexLabInstalled_{ false };
        bool ostimInstalled_{ false };
        bool adultEventSinkRegistered_{ false };
        std::uint64_t scanGeneration_{ 0 };
        TimePoint nextActorScan_{};
        TimePoint nextSKEERetry_{};
        TimePoint skeeRetryDeadline_{};
        std::uint32_t skeeRetryAttempts_{ 0 };
    };
}
