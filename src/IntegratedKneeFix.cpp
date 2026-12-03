// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#include "PCH.h"
#include "IntegratedKneeFix.h"
#include "HeelFixManager.h"
#include <initializer_list>

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>

namespace TMS::RMHeelFix
{
    namespace
    {
        constexpr auto kAnimKneeL = "NPC L Calf [LClf]";
        constexpr auto kAnimKneeR = "NPC R Calf [RClf]";
        constexpr auto kAnimThighL = "NPC L Thigh [LThg]";
        constexpr auto kAnimThighR = "NPC R Thigh [RThg]";
        constexpr auto kCorrKneeL = "CME L Thigh [LThg]";
        constexpr auto kCorrKneeR = "CME R Thigh [RThg]";
        constexpr auto kBodyComp = "CME Body [Body]";
        constexpr auto kKneeKey = "TMS_RMHeelFix.KneeFix";
        constexpr float kRadToDeg = 57.29577951308232f;
        constexpr float kHalfPi = 1.5707963267948966f;
        constexpr float kWriteEpsilon = 0.0025f;

        bool Near(float a, float b)
        {
            return std::abs(a - b) <= kWriteEpsilon;
        }
    }

    IntegratedKneeFix& IntegratedKneeFix::GetSingleton()
    {
        static IntegratedKneeFix singleton;
        return singleton;
    }

    bool IntegratedKneeFix::Initialize(const Config& config)
    {
        config_ = config;
        runtimeEnabled_.store(config.enabled, std::memory_order_release);

        RegisterAdultSceneEvents();

        if (!config_.enableIntegratedKneeFix) {
            spdlog::info("Integrated Knee Fix disabled by config");
            return true;
        }

        if (!SKEE::Acquire(niTransform_, actorUpdateManager_) || !niTransform_) {
            spdlog::warn("Integrated Knee Fix waiting: RaceMenu NiTransform interface unavailable during startup");
        }

        nextActorScan_ = Clock::now();
        nextSKEERetry_ = Clock::now() + std::chrono::milliseconds(750);
        skeeRetryDeadline_ = Clock::now() + std::chrono::seconds(10);
        skeeRetryAttempts_ = 0;
        StartTicker();

        spdlog::info(
            "Integrated Knee Fix initialized: master={} limb=true body=true amount={:.3f} bodyAmount={:.3f} npcs={} policy=always-on-while-master-enabled adultBody=off ostim={} sexlab={}",
            runtimeEnabled_.load(std::memory_order_acquire),
            config_.kneeFixAmount,
            config_.kneeFixBodyAmount,
            config_.enableKneeFixNPCs,
            ostimInstalled_,
            sexLabInstalled_);
        return true;
    }

    void IntegratedKneeFix::SetRuntimeEnabled(bool enabled)
    {
        const bool old = runtimeEnabled_.exchange(enabled, std::memory_order_acq_rel);
        if (old == enabled) {
            return;
        }

        if (!enabled) {
            const std::size_t trackedBefore = states_.size();
            CleanupAllTracked();
            taskQueued_.store(false, std::memory_order_release);

            if (!niTransform_) {
                SKEE::Acquire(niTransform_, actorUpdateManager_);
            }
            std::uint32_t liveSwept = 0;
            std::uint32_t keysRemoved = 0;
            auto scrub = [&](RE::Actor* actor) {
                if (!actor || !niTransform_) {
                    return;
                }
                const auto* base = actor->GetActorBase();
                const bool female = base && base->IsFemale();
                bool changed = false;
                for (const char* node : { kCorrKneeL, kCorrKneeR, kBodyComp }) {
                    if (niTransform_->HasNodeTransformPosition(actor, false, female, node, kKneeKey)) {
                        if (niTransform_->RemoveNodeTransformPosition(actor, false, female, node, kKneeKey)) {
                            ++keysRemoved;
                            changed = true;
                            if (actor->Get3D()) {
                                niTransform_->UpdateNodeTransforms(actor, false, female, node);
                            }
                        }
                    }
                }
                if (changed && actorUpdateManager_ && !actor->IsPlayerRef()) {
                    actorUpdateManager_->AddTransformUpdate(actor->GetFormID());
                }
                ++liveSwept;
            };
            scrub(RE::PlayerCharacter::GetSingleton());
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                lists->ForEachHighActor([&](RE::Actor* actorPtrNG) {
                    if (!actorPtrNG) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    auto& actor = *actorPtrNG;
                    if (!actor.IsPlayerRef()) {
                        scrub(std::addressof(actor));
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
            spdlog::info("MasterGate: KneeFix cleanup tracked={} liveSwept={} keysRemoved={} skeeAvailable={}",
                trackedBefore, liveSwept, keysRemoved, niTransform_ != nullptr);
            return;
        }

        nextActorScan_ = Clock::now();
        if (config_.enableIntegratedKneeFix) {
            StartTicker();
        }
        spdlog::info("MasterGate: Integrated Knee Fix ENABLED; tracked actors remain eligible regardless of heel/furniture state");
    }

    void IntegratedKneeFix::OnPostLoadGame()
    {
        if (!runtimeEnabled_.load(std::memory_order_acquire)) {
            CleanupAllTracked();
            return;
        }
        if (!niTransform_) {
            if (SKEE::Acquire(niTransform_, actorUpdateManager_)) {
                spdlog::info("Integrated Knee Fix acquired RaceMenu NiTransform interface during post-load retry");
            } else {
                nextSKEERetry_ = Clock::now() + std::chrono::milliseconds(750);
                skeeRetryDeadline_ = Clock::now() + std::chrono::seconds(10);
                skeeRetryAttempts_ = 0;
            }
        }

        CleanupAllTracked();
        {
            std::scoped_lock lock(sceneMutex_);
            ostimThreads_.clear();
            ostimThreadFallbackActive_ = false;
            ostimLegacyActive_ = false;
            sexLabClassicActiveCount_ = 0;
            sexLabHookActiveCount_ = 0;
            sexLabClassicSeen_ = false;
            sexLabHookSeen_ = false;
        }
        bodyBlocked_.store(false, std::memory_order_release);
        adultSceneActive_.store(false, std::memory_order_release);
        bodyBlockDirty_.store(true, std::memory_order_release);
        HeelFixManager::GetSingleton().SetAdultSceneSuspended(false);
        nextActorScan_ = Clock::now();
    }

    void IntegratedKneeFix::RegisterAdultSceneEvents()
    {
        auto* data = RE::TESDataHandler::GetSingleton();
        sexLabInstalled_ = data && data->LookupModByName("SexLab.esm") != nullptr;
        ostimInstalled_ = GetModuleHandleA("OStim.dll") != nullptr ||
            (data && data->LookupModByName("OStim.esp") != nullptr);

        if (auto* source = SKSE::GetModCallbackEventSource()) {
            source->AddEventSink(this);
            adultEventSinkRegistered_ = true;
            spdlog::info(
                "AdultSceneGate: ModEvent listener registered (OStim={} SexLab={})",
                ostimInstalled_,
                sexLabInstalled_);
        }
    }

    RE::BSEventNotifyControl IntegratedKneeFix::ProcessEvent(
        const SKSE::ModCallbackEvent* event,
        RE::BSTEventSource<SKSE::ModCallbackEvent>*)
    {
        if (!event || !runtimeEnabled_.load(std::memory_order_acquire)) {
            return RE::BSEventNotifyControl::kContinue;
        }

        const std::string_view name = event->eventName.c_str();
        bool changed = false;
        {
            std::scoped_lock lock(sceneMutex_);

            if (name == "ostim_thread_start") {
                const auto threadID = event->numArg > 0.0f ? static_cast<std::uint32_t>(event->numArg) : 0u;
                if (threadID != 0) {
                    changed = ostimThreads_.insert(threadID).second || changed;
                } else {
                    changed = !ostimThreadFallbackActive_ || changed;
                    ostimThreadFallbackActive_ = true;
                }
            } else if (name == "ostim_thread_end") {
                const auto threadID = event->numArg > 0.0f ? static_cast<std::uint32_t>(event->numArg) : 0u;
                if (threadID != 0) {
                    changed = ostimThreads_.erase(threadID) > 0 || changed;
                } else {
                    changed = ostimThreadFallbackActive_ || changed;
                    ostimThreadFallbackActive_ = false;
                }
            } else if (name == "ostim_start") {
                changed = !ostimLegacyActive_ || changed;
                ostimLegacyActive_ = true;
            } else if (name == "ostim_end") {
                changed = ostimLegacyActive_ || changed;
                ostimLegacyActive_ = false;
            } else if (sexLabInstalled_) {
                if (name == "AnimationStart") {
                    if (!sexLabClassicSeen_) {
                        sexLabClassicSeen_ = true;
                        spdlog::info("AdultSceneGate: SexLab classic event stream detected");
                    }
                    ++sexLabClassicActiveCount_;
                    changed = true;
                } else if (name == "AnimationEnd") {
                    if (sexLabClassicActiveCount_ > 0) {
                        --sexLabClassicActiveCount_;
                        changed = true;
                    }
                } else if (name == "HookAnimationStart") {
                    if (!sexLabHookSeen_) {
                        sexLabHookSeen_ = true;
                        spdlog::info("AdultSceneGate: SexLab hook event stream detected");
                    }
                    ++sexLabHookActiveCount_;
                    changed = true;
                } else if (name == "HookAnimationEnd") {
                    if (sexLabHookActiveCount_ > 0) {
                        --sexLabHookActiveCount_;
                        changed = true;
                    }
                }
            }
        }

        if (changed) {
            RefreshAdultSceneGate();
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    void IntegratedKneeFix::RefreshAdultSceneGate()
    {
        std::size_t oCount = 0;
        std::size_t slClassicCount = 0;
        std::size_t slHookCount = 0;
        bool threadFallbackOStim = false;
        bool legacyOStim = false;
        {
            std::scoped_lock lock(sceneMutex_);
            oCount = ostimThreads_.size();
            slClassicCount = sexLabClassicActiveCount_;
            slHookCount = sexLabHookActiveCount_;
            threadFallbackOStim = ostimThreadFallbackActive_;
            legacyOStim = ostimLegacyActive_;
        }

        const bool ostimActive = oCount > 0 || threadFallbackOStim || legacyOStim;
        const bool sexLabActive = slClassicCount > 0 || slHookCount > 0;
        const bool blocked = ostimActive || sexLabActive;
        const bool old = adultSceneActive_.exchange(blocked, std::memory_order_acq_rel);
        bodyBlocked_.store(blocked, std::memory_order_release);
        if (old != blocked) {
            bodyBlockDirty_.store(true, std::memory_order_release);
            HeelFixManager::GetSingleton().SetAdultSceneSuspended(blocked);
        }
        if (old != blocked) {
            spdlog::info(
                "AdultSceneGate {}: HeelFix={} KneeLimb=ON KneeBody={} "
                "OStimActive={} OStimThreads={} OStimThreadFallback={} "
                "OStimLegacy={} SexLabClassic={} SexLabHook={}",
                blocked ? "ENTER" : "EXIT",
                blocked ? "OFF" : "ON",
                blocked ? "OFF" : "ON",
                ostimActive,
                oCount,
                threadFallbackOStim,
                legacyOStim,
                slClassicCount,
                slHookCount);
        }
    }

    void IntegratedKneeFix::StartTicker()
    {
        if (ticker_.joinable()) {
            return;
        }
        ticker_ = std::jthread([this](std::stop_token stop) {
            while (!stop.stop_requested()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(config_.kneeFixUpdateIntervalMs));
                QueueTick();
            }
        });
    }

    void IntegratedKneeFix::QueueTick()
    {
        if (!runtimeEnabled_.load(std::memory_order_acquire)) {
            return;
        }
        bool expected = false;
        if (!taskQueued_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            return;
        }
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask([this]() {
                TickMainThread();
                taskQueued_.store(false, std::memory_order_release);
            });
        } else {
            taskQueued_.store(false, std::memory_order_release);
        }
    }

    bool IntegratedKneeFix::ShouldTrack(RE::Actor* actor) const
    {
        if (!actor || !actor->Get3D() || actor->IsDead(false)) {
            return false;
        }
        if (actor->IsPlayerRef()) {
            return config_.enablePlayer;
        }
        if (!config_.enableKneeFixNPCs) {
            return false;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        return player && actor->GetParentCell() && actor->GetParentCell() == player->GetParentCell();
    }

    void IntegratedKneeFix::RefreshActorSet()
    {
        ++scanGeneration_;
        auto mark = [this](RE::Actor* actor) {
            if (!ShouldTrack(actor)) {
                return;
            }
            auto& state = states_[actor->GetFormID()];
            state.formID = actor->GetFormID();
            state.seenGeneration = scanGeneration_;
        };

        mark(RE::PlayerCharacter::GetSingleton());
        if (auto* lists = RE::ProcessLists::GetSingleton()) {
            lists->ForEachHighActor([&](RE::Actor* actorPtrNG) {
                if (!actorPtrNG) {
                    return RE::BSContainer::ForEachResult::kContinue;
                }
                auto& actor = *actorPtrNG;
                mark(std::addressof(actor));
                return RE::BSContainer::ForEachResult::kContinue;
            });
        }

        for (auto it = states_.begin(); it != states_.end();) {
            if (it->second.seenGeneration == scanGeneration_) {
                ++it;
                continue;
            }
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(it->first);
            if (actor) {
                RemoveActor(actor, it->second, true, true);
            }
            it = states_.erase(it);
        }
    }

    bool IntegratedKneeFix::ReadLocalEulerDegrees(RE::Actor* actor, const char* nodeName, RE::NiPoint3& outDegrees)
    {
        auto* root = actor ? actor->Get3D() : nullptr;
        auto* object = root ? root->GetObjectByName(RE::BSFixedString(nodeName)) : nullptr;
        if (!object) {
            return false;
        }

        const auto& m = object->local.rotate.entry;
        float heading = 0.0f;
        float attitude = 0.0f;
        float bank = 0.0f;

        if (m[1][0] > 0.998f) {
            heading = std::atan2(m[0][2], m[2][2]);
            attitude = kHalfPi;
            bank = 0.0f;
        } else if (m[1][0] < -0.998f) {
            heading = std::atan2(m[0][2], m[2][2]);
            attitude = -kHalfPi;
            bank = 0.0f;
        } else {
            heading = std::atan2(-m[2][0], m[0][0]);
            bank = std::atan2(-m[1][2], m[1][1]);
            attitude = std::asin(std::clamp(m[1][0], -1.0f, 1.0f));
        }

        outDegrees = { heading * kRadToDeg, attitude * kRadToDeg, bank * kRadToDeg };
        return std::isfinite(outDegrees.x) && std::isfinite(outDegrees.y) && std::isfinite(outDegrees.z);
    }

    bool IntegratedKneeFix::ApplyActor(RE::Actor* actor, KneeState& state, bool bodyBlocked)
    {
        if (!actor || !niTransform_) {
            return false;
        }

        auto* root = actor->Get3D();
        if (!root || !root->GetObjectByName(RE::BSFixedString(kBodyComp)) ||
            !root->GetObjectByName(RE::BSFixedString(kCorrKneeL)) ||
            !root->GetObjectByName(RE::BSFixedString(kCorrKneeR))) {
            RemoveActor(actor, state, true, true);
            return false;
        }

        RE::NiPoint3 lKnee{}, rKnee{}, lThigh{}, rThigh{};
        if (!ReadLocalEulerDegrees(actor, kAnimKneeL, lKnee) ||
            !ReadLocalEulerDegrees(actor, kAnimKneeR, rKnee) ||
            !ReadLocalEulerDegrees(actor, kAnimThighL, lThigh) ||
            !ReadLocalEulerDegrees(actor, kAnimThighR, rThigh)) {
            RemoveActor(actor, state, true, true);
            return false;
        }

        const float amount = config_.kneeFixAmount;
        const float lx = -(lThigh.y * lThigh.y * 0.0002f) * amount;
        const float ly = (lKnee.z * lKnee.z * -0.0002f) * amount;
        const float rx = (rThigh.y * rThigh.y * 0.0002f) * amount;
        const float ry = (rKnee.z * rKnee.z * -0.0002f) * amount;
        const float bodyZ = (ly + ry) * -0.5f * config_.kneeFixBodyAmount;

        const bool female = [&]() {
            const auto* base = actor->GetActorBase();
            return base && base->IsFemale();
        }();

        bool wrote = false;
        if (!state.limbApplied || !Near(state.lx, lx) || !Near(state.ly, ly) || !Near(state.rx, rx) || !Near(state.ry, ry)) {
            SKEE::INiTransformInterface::Position lp{ lx, ly, 0.0f };
            SKEE::INiTransformInterface::Position rp{ rx, ry, 0.0f };
            niTransform_->AddNodeTransformPosition(actor, false, female, kCorrKneeL, kKneeKey, lp);
            niTransform_->AddNodeTransformPosition(actor, false, female, kCorrKneeR, kKneeKey, rp);
            niTransform_->UpdateNodeTransforms(actor, false, female, kCorrKneeL);
            niTransform_->UpdateNodeTransforms(actor, false, female, kCorrKneeR);
            state.lx = lx;
            state.ly = ly;
            state.rx = rx;
            state.ry = ry;
            state.limbApplied = true;
            wrote = true;
        }

        if (bodyBlocked) {
            if (state.bodyApplied) {
                niTransform_->RemoveNodeTransformPosition(actor, false, female, kBodyComp, kKneeKey);
                niTransform_->UpdateNodeTransforms(actor, false, female, kBodyComp);
                state.bodyApplied = false;
                state.bodyZ = 0.0f;
                wrote = true;
            }
        } else if (!state.bodyApplied || !Near(state.bodyZ, bodyZ)) {
            SKEE::INiTransformInterface::Position bp{ 0.0f, 0.0f, bodyZ };
            niTransform_->AddNodeTransformPosition(actor, false, female, kBodyComp, kKneeKey, bp);
            niTransform_->UpdateNodeTransforms(actor, false, female, kBodyComp);
            state.bodyZ = bodyZ;
            state.bodyApplied = true;
            wrote = true;
        }

        if (wrote && actorUpdateManager_ && !actor->IsPlayerRef()) {
            actorUpdateManager_->AddTransformUpdate(actor->GetFormID());
        }
        return true;
    }

    void IntegratedKneeFix::RemoveActor(RE::Actor* actor, KneeState& state, bool removeLimb, bool removeBody)
    {
        if (!actor || !niTransform_) {
            state.limbApplied = false;
            state.bodyApplied = false;
            return;
        }
        const auto* base = actor->GetActorBase();
        const bool female = base && base->IsFemale();
        bool changed = false;
        if (removeLimb && state.limbApplied) {
            changed |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kCorrKneeL, kKneeKey);
            changed |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kCorrKneeR, kKneeKey);
            niTransform_->UpdateNodeTransforms(actor, false, female, kCorrKneeL);
            niTransform_->UpdateNodeTransforms(actor, false, female, kCorrKneeR);
            state.limbApplied = false;
        }
        if (removeBody && state.bodyApplied) {
            changed |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kBodyComp, kKneeKey);
            niTransform_->UpdateNodeTransforms(actor, false, female, kBodyComp);
            state.bodyApplied = false;
        }
        if (changed && actorUpdateManager_ && !actor->IsPlayerRef()) {
            actorUpdateManager_->AddTransformUpdate(actor->GetFormID());
        }
    }

    void IntegratedKneeFix::RemoveAllBodyCompensation()
    {
        for (auto& [formID, state] : states_) {
            if (!state.bodyApplied) {
                continue;
            }
            if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(formID)) {
                RemoveActor(actor, state, false, true);
            }
        }
    }

    void IntegratedKneeFix::CleanupAllTracked()
    {
        for (auto& [formID, state] : states_) {
            if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(formID)) {
                RemoveActor(actor, state, true, true);
            }
        }
        states_.clear();
    }

    void IntegratedKneeFix::TickMainThread()
    {
        if (!runtimeEnabled_.load(std::memory_order_acquire) || !config_.enableIntegratedKneeFix) {
            return;
        }
        const auto now = Clock::now();
        if (!niTransform_) {
            if (now < nextSKEERetry_) {
                return;
            }
            ++skeeRetryAttempts_;
            if (SKEE::Acquire(niTransform_, actorUpdateManager_) && niTransform_) {
                spdlog::info(
                    "Integrated Knee Fix acquired RaceMenu NiTransform during late retry attempt {}",
                    skeeRetryAttempts_);
                nextActorScan_ = now;
            } else {
                if (now >= skeeRetryDeadline_) {
                    spdlog::warn(
                        "Integrated Knee Fix: RaceMenu NiTransform still unavailable after {} late retries; stopping retries for this load",
                        skeeRetryAttempts_);
                    nextSKEERetry_ = TimePoint::max();
                } else {
                    nextSKEERetry_ = now + std::chrono::milliseconds(1000);
                }
                return;
            }
        }
        if (now >= nextActorScan_) {
            RefreshActorSet();
            nextActorScan_ = now + std::chrono::milliseconds(config_.kneeFixActorScanIntervalMs);
        }

        const bool blocked = bodyBlocked_.load(std::memory_order_acquire);
        if (bodyBlockDirty_.exchange(false, std::memory_order_acq_rel) && blocked) {
            RemoveAllBodyCompensation();
        }

        for (auto& [formID, state] : states_) {
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(formID);
            if (!ShouldTrack(actor)) {
                continue;
            }

            ApplyActor(actor, state, blocked);
        }
    }
}
