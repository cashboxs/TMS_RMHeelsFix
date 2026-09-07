#include "PCH.h"
#include "HeelFixManager.h"

namespace TMS::RMHeelFix
{
    namespace
    {
        constexpr auto kRootNode = "NPC";
        constexpr auto kPelvisNode = "CME Pelvis [Pelv]";
        constexpr auto kSpineNode = "CME Spine [Spn0]";
        constexpr auto kLeftHipCmeNode = "CME L Hip";
        constexpr auto kRightHipCmeNode = "CME R Hip";
        constexpr auto kNpcPelvisNode = "NPC Pelvis [Pelv]";
        constexpr auto kNpcSpineNode = "NPC Spine [Spn0]";
        constexpr auto kNpcSpine1Node = "NPC Spine1 [Spn1]";
        constexpr auto kNpcSpine2Node = "NPC Spine2 [Spn2]";
        constexpr auto kNpcHeadNode = "NPC Head [Head]";
        constexpr auto kLeftHandNode = "NPC L Hand [LHnd]";
        constexpr auto kRightHandNode = "NPC R Hand [RHnd]";
        constexpr auto kLeftThighNode = "NPC L Thigh [LThg]";
        constexpr auto kLeftCalfNode = "NPC L Calf [LClf]";
        constexpr auto kLeftCalfCmeNode = "CME L Calf [LClf]";

        constexpr auto kLeftFootNode = "NPC L Foot [Lft ]";
        constexpr auto kLeftFootEndpointNode = "CME L Knee [LKne]";
        constexpr auto kLegacyLeftFootControlNode = "CME L Foot [Lft ]";
        constexpr auto kRightThighNode = "NPC R Thigh [RThg]";
        constexpr auto kRightCalfNode = "NPC R Calf [RClf]";
        constexpr auto kRightCalfCmeNode = "CME R Calf [RClf]";
        constexpr auto kRightFootNode = "NPC R Foot [Rft ]";
        constexpr auto kRightFootEndpointNode = "CME R Knee [RKne]";
        constexpr auto kLegacyRightFootControlNode = "CME R Foot [Rft ]";

        constexpr auto kRaceMenuInternalKey = "internal";
        constexpr auto kOurKey = "TMS_RMHeelFix.esp";
        constexpr auto kLegacyKey = "TMS_RMHeelFix";
        constexpr float kEpsilon = 0.001f;
        constexpr float kRadToDeg = 57.29577951308232f;
        constexpr float kDegToRad = 0.017453292519943295f;

        constexpr std::uint32_t kNPCVisualMaxAttempts = 4;
        constexpr auto kNPCVisualInitialDelay = std::chrono::milliseconds(35);
        constexpr auto kNPCVisualRetryDelay = std::chrono::milliseconds(85);
        constexpr float kNPCVisualRootTolerance = 0.20f;

        constexpr std::uint32_t kNPCPoseSettleRequiredQuietSamples = 3;
        constexpr auto kNPCPoseSettleMaxDuration = std::chrono::milliseconds(500);
        constexpr float kNPCPoseSettleAngleToleranceDeg = 1.25f;
        constexpr float kNPCPoseSettlePositionTolerance = 0.85f;
        constexpr auto kNPCChainHoldSecondDelay = std::chrono::milliseconds(100);

        float AsinDegrees(float value)
        {
            return std::asin(std::clamp(value, -1.0f, 1.0f)) * kRadToDeg;
        }

        struct Vec3
        {
            float x{ 0.0f };
            float y{ 0.0f };
            float z{ 0.0f };
        };

        Vec3 Sub(const Vec3& a, const Vec3& b)
        {
            return { a.x - b.x, a.y - b.y, a.z - b.z };
        }

        float Dot(const Vec3& a, const Vec3& b)
        {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        }

        float Length(const Vec3& v)
        {
            return std::sqrt(Dot(v, v));
        }

        float Distance(const Vec3& a, const Vec3& b)
        {
            return Length(Sub(a, b));
        }

        float AngleDegrees(const Vec3& a, const Vec3& b)
        {
            const float la = Length(a);
            const float lb = Length(b);
            if (la <= kEpsilon || lb <= kEpsilon) {
                return 0.0f;
            }
            const float cosine = std::clamp(Dot(a, b) / (la * lb), -1.0f, 1.0f);
            return std::acos(cosine) * kRadToDeg;
        }
    }

    HeelFixManager& HeelFixManager::GetSingleton()
    {
        static HeelFixManager singleton;
        return singleton;
    }

    bool HeelFixManager::Initialize(const Config& config)
    {
        config_ = config;
        RaceCalibrationStore::Initialize();

        const bool skeeReady = AcquireRaceMenu();
        if (!skeeReady) {
            spdlog::warn("RaceMenu/SKEE interface is not ready during startup; will retry after load");
        }

        RegisterEventSinks();
        if (skeeReady && actorUpdateManager_ && !attachmentObserverRegistered_) {
            actorUpdateManager_->AddInterface(static_cast<SKEE::IAddonAttachmentInterface*>(this));
            attachmentObserverRegistered_ = true;
            spdlog::info("Registered RaceMenu ArmorAddon attachment observer");
        }
        StartTicker();

        spdlog::info(
            "Native heel fix initialized: player={} npcs={} npcHeelGated=true npcSameCellOnly=true "
            "racePresets=vanilla+vampire-bridge thirdPartyRace=unsupported advancedSitting={} standingLean={} legIK={} stateProbe={}ms",
            config_.enablePlayer,
            config_.enableNPCs,
            config_.enableAdvancedSitting,
            config_.enableStandingLeanSolver,
            config_.enableLegIK,
            config_.stateProbeIntervalMs);
        return true;
    }

    RaceCalibration HeelFixManager::GetCurrentPlayerRaceCalibration() const
    {
        return RaceCalibrationStore::Get(RE::PlayerCharacter::GetSingleton());
    }

    void HeelFixManager::SetStandingLeanManualHeightScale(float value)
    {
        value = std::clamp(value, 0.80f, 1.20f);
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto family = ResolveVanillaRaceFamily(player);
        if (!player || family == VanillaRaceFamily::kUnsupported) {
            return;
        }

        const auto current = RaceCalibrationStore::Get(family);
        const float old = current.standingHeightScale;
        if (std::abs(old - value) < 0.0005f) {
            return;
        }
        RaceCalibrationStore::Set(family, value, current.sittingSeatOffset, false);
        for (auto& [formID, state] : states_) {
            (void)formID;
            if (state.raceFamily == family) {
                state.raceStandingHeightScale = value;
            }
        }

        if (config_.debugLog) {
            spdlog::info(
                "Race Standing calibration changed: race={} {:.3f} -> {:.3f}",
                VanillaRaceFamilyName(family), old, value);
        }

        bool expected = false;
        if (!menuHeightReapplyQueued_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            return;
        }

        auto reapply = [this, family]() {
            for (auto& [formID, state] : states_) {
                if (state.raceFamily != family ||
                    state.phase != FurniturePhase::kSeated ||
                    state.stableMode != StablePoseMode::kStandingLean ||
                    !state.hasBasePose) {
                    continue;
                }
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(formID);
                if (!actor || !ShouldManage(actor)) {
                    continue;
                }
                RefreshRaceCalibration(actor, state);
                RebuildSolver(state, StablePoseMode::kStandingLean, "menu-race-standing");
                ApplySolvedCorrection(actor, state, "menu-race-standing");
                state.keepAliveUntil = Clock::now() + std::chrono::milliseconds(config_.stateKeepAliveMs);
            }
            menuHeightReapplyQueued_.store(false, std::memory_order_release);
            Wake();
        };

        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask(std::move(reapply));
        } else {
            reapply();
        }
    }

    float HeelFixManager::GetStandingLeanManualHeightScale() const
    {
        return GetCurrentPlayerRaceCalibration().standingHeightScale;
    }

    void HeelFixManager::SetSittingManualSeatOffset(float value)
    {
        value = std::clamp(value, -15.0f, 15.0f);
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto family = ResolveVanillaRaceFamily(player);
        if (!player || family == VanillaRaceFamily::kUnsupported) {
            return;
        }

        const auto current = RaceCalibrationStore::Get(family);
        const float old = current.sittingSeatOffset;
        if (std::abs(old - value) < 0.0005f) {
            return;
        }
        RaceCalibrationStore::Set(family, current.standingHeightScale, value, false);
        for (auto& [formID, state] : states_) {
            (void)formID;
            if (state.raceFamily == family) {
                state.raceSittingSeatOffset = value;
            }
        }

        if (config_.debugLog) {
            spdlog::info(
                "Race Sitting calibration changed: race={} {:.3f} -> {:.3f}",
                VanillaRaceFamilyName(family), old, value);
        }

        bool expected = false;
        if (!menuSittingReapplyQueued_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
            return;
        }

        auto reapply = [this, family]() {
            for (auto& [formID, state] : states_) {
                if (state.raceFamily != family ||
                    state.phase != FurniturePhase::kSeated ||
                    state.stableMode != StablePoseMode::kSitting ||
                    !state.hasBasePose) {
                    continue;
                }
                auto* actor = RE::TESForm::LookupByID<RE::Actor>(formID);
                if (!actor || !ShouldManage(actor)) {
                    continue;
                }
                RefreshRaceCalibration(actor, state);
                RebuildSolver(state, StablePoseMode::kSitting, "menu-race-sitting");
                ApplySolvedCorrection(actor, state, "menu-race-sitting");
                state.keepAliveUntil = Clock::now() + std::chrono::milliseconds(config_.stateKeepAliveMs);
            }
            menuSittingReapplyQueued_.store(false, std::memory_order_release);
            Wake();
        };

        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask(std::move(reapply));
        } else {
            reapply();
        }
    }

    float HeelFixManager::GetSittingManualSeatOffset() const
    {
        return GetCurrentPlayerRaceCalibration().sittingSeatOffset;
    }

    bool HeelFixManager::SaveCurrentPlayerRaceCalibration()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto family = ResolveVanillaRaceFamily(player);
        if (!player || family == VanillaRaceFamily::kUnsupported) {
            return false;
        }
        const auto calibration = RaceCalibrationStore::Get(family);
        if (!RaceCalibrationStore::Set(
                family,
                calibration.standingHeightScale,
                calibration.sittingSeatOffset,
                true)) {
            return false;
        }
        spdlog::info(
            "Saved race preset '{}': Standing {:.3f}, Sitting {:.3f}",
            VanillaRaceFamilyName(family), calibration.standingHeightScale, calibration.sittingSeatOffset);
        return true;
    }

    bool HeelFixManager::ResetCurrentPlayerRaceCalibration()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto family = ResolveVanillaRaceFamily(player);
        if (!player || family == VanillaRaceFamily::kUnsupported) {
            return false;
        }
        if (!RaceCalibrationStore::Reset(family, true)) {
            return false;
        }
        for (auto& [formID, state] : states_) {
            (void)formID;
            if (state.raceFamily == family) {
                state.raceStandingHeightScale = 1.0f;
                state.raceSittingSeatOffset = 0.0f;
            }
        }
        spdlog::info("Reset race preset '{}' to Standing 1.000, Sitting 0.000", VanillaRaceFamilyName(family));
        return true;
    }

    void HeelFixManager::SetAdultSceneSuspended(bool suspended)
    {
        adultSceneRequestedSuspended_.store(suspended, std::memory_order_release);

        if (suspended) {
            const bool old = adultSceneSuspended_.exchange(true, std::memory_order_acq_rel);
            if (old) {
                return;
            }

            if (auto* tasks = SKSE::GetTaskInterface()) {
                tasks->AddTask([this]() {
                    if (adultSceneRequestedSuspended_.load(std::memory_order_acquire)) {
                        SuspendHeelLayerForAdultScene();
                    }
                });
            } else {
                SuspendHeelLayerForAdultScene();
            }
            return;
        }

        if (!adultSceneSuspended_.load(std::memory_order_acquire)) {
            return;
        }
        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask([this]() {
                if (!adultSceneRequestedSuspended_.load(std::memory_order_acquire)) {
                    ResumeHeelLayerAfterAdultScene();
                }
            });
        } else if (!adultSceneRequestedSuspended_.load(std::memory_order_acquire)) {
            ResumeHeelLayerAfterAdultScene();
        }
    }

    bool HeelFixManager::IsAdultSceneSuspended() const noexcept
    {
        return adultSceneSuspended_.load(std::memory_order_acquire);
    }

    void HeelFixManager::SuspendHeelLayerForAdultScene()
    {

        for (auto& [formID, state] : states_) {
            if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(formID)) {
                CleanupOurTransforms(actor, true);
                actor->RemoveAnimationGraphEventSink(this);
            }
        }
        states_.clear();
        tickNeeded_.store(false, std::memory_order_release);
        spdlog::info("AdultSceneGate: Heel Fix SUSPENDED; KneeFix limb layer remains independent");
    }

    void HeelFixManager::ResumeHeelLayerAfterAdultScene()
    {
        if (adultSceneRequestedSuspended_.load(std::memory_order_acquire)) {
            return;
        }
        adultSceneSuspended_.store(false, std::memory_order_release);

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (player && ShouldManage(player)) {
            auto& state = GetOrCreateState(player);
            FullRefreshRaceMenu(player, state, "adult-scene-resume");
            ScheduleReconcile(player, false);
        }

        if (config_.enableNPCs) {
            if (auto* lists = RE::ProcessLists::GetSingleton()) {
                lists->ForEachHighActor([&](RE::Actor& actor) {
                    auto* actorPtr = std::addressof(actor);
                    if (actorPtr->IsPlayerRef() || !ShouldManage(actorPtr)) {
                        return RE::BSContainer::ForEachResult::kContinue;
                    }
                    if (const auto heel = ReadHeelHeight(actorPtr); heel && *heel > config_.minHeelHeight) {
                        if (auto* state = GetOrAdmitState(actorPtr, "adult-scene-resume")) {
                            state->heelHeight = *heel;
                            ScheduleReconcile(actorPtr, false);
                        }
                    }
                    return RE::BSContainer::ForEachResult::kContinue;
                });
            }
        }

        Wake();
        spdlog::info("AdultSceneGate: Heel Fix RESUMED on post-END task");
    }

    bool HeelFixManager::AcquireRaceMenu()
    {
        return SKEE::Acquire(niTransform_, actorUpdateManager_);
    }

    void HeelFixManager::RegisterEventSinks()
    {
        if (sinksRegistered_) {
            return;
        }

        auto* holder = RE::ScriptEventSourceHolder::GetSingleton();
        if (!holder) {
            spdlog::error("ScriptEventSourceHolder unavailable");
            return;
        }

        holder->AddEventSink<RE::TESEquipEvent>(this);
        holder->AddEventSink<RE::TESFurnitureEvent>(this);

        if (auto* nodeSource = SKSE::GetNiNodeUpdateEventSource()) {
            nodeSource->AddEventSink(this);
        } else {
            spdlog::warn("SKSE NiNodeUpdate event source unavailable");
        }

        sinksRegistered_ = true;
    }

    void HeelFixManager::StartTicker()
    {
        if (ticker_.joinable()) {
            return;
        }

        ticker_ = std::jthread([this](std::stop_token stop) {
            while (!stop.stop_requested()) {
                std::this_thread::sleep_for(std::chrono::milliseconds(config_.tickIntervalMs));
                if (!tickNeeded_.load(std::memory_order_acquire)) {
                    continue;
                }

                bool expected = false;
                if (!taskQueued_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
                    continue;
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
        });
    }

    void HeelFixManager::Wake()
    {
        tickNeeded_.store(true, std::memory_order_release);
    }

    bool HeelFixManager::ShouldManage(RE::Actor* actor) const
    {
        if (adultSceneSuspended_.load(std::memory_order_acquire)) {
            return false;
        }
        if (!actor) {
            return false;
        }
        if (actor->IsPlayerRef()) {
            return config_.enablePlayer;
        }
        if (!config_.enableNPCs || !actor->Get3D()) {
            return false;
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return false;
        }
        auto* playerCell = player->GetParentCell();
        auto* actorCell = actor->GetParentCell();
        return playerCell && actorCell && playerCell == actorCell;
    }

    bool HeelFixManager::IsFemale(RE::Actor* actor) const
    {
        if (!actor) {
            return false;
        }
        const auto* base = actor->GetActorBase();
        return base && base->IsFemale();
    }

    bool HeelFixManager::IsFootwearForm(RE::FormID formID) const
    {
        auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(formID);
        return armor && armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kFeet);
    }

    bool HeelFixManager::HasOurCorrectionTransforms(RE::Actor* actor) const
    {
        if (!niTransform_ || !actor) {
            return false;
        }

        const auto female = IsFemale(actor);
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kOurKey) ||
            niTransform_->HasNodeTransformPosition(actor, false, female, kPelvisNode, kOurKey) ||
            niTransform_->HasNodeTransformPosition(actor, false, female, kLeftFootEndpointNode, kOurKey) ||
            niTransform_->HasNodeTransformPosition(actor, false, female, kRightFootEndpointNode, kOurKey) ||
            
            niTransform_->HasNodeTransformPosition(actor, false, female, kLegacyLeftFootControlNode, kOurKey) ||
            niTransform_->HasNodeTransformPosition(actor, false, female, kLegacyRightFootControlNode, kOurKey) ||
            
            niTransform_->HasNodeTransformPosition(actor, false, female, kLeftFootNode, kOurKey) ||
            niTransform_->HasNodeTransformPosition(actor, false, female, kRightFootNode, kOurKey)) {
            return true;
        }

        const char* nodes[] = {
            kPelvisNode, kSpineNode, kLeftHipCmeNode, kRightHipCmeNode,
            kLeftCalfNode, kRightCalfNode, kLeftCalfCmeNode, kRightCalfCmeNode,
            kLeftFootEndpointNode, kRightFootEndpointNode
        };
        for (const auto* node : nodes) {
            if (niTransform_->HasNodeTransformRotation(actor, false, female, node, kOurKey)) {
                return true;
            }
        }
        return false;
    }

    const char* HeelFixManager::PhaseName(FurniturePhase phase)
    {
        switch (phase) {
        case FurniturePhase::kEntering:
            return "entering";
        case FurniturePhase::kSeated:
            return "seated";
        case FurniturePhase::kExiting:
            return "exiting";
        default:
            return "none";
        }
    }

    const char* HeelFixManager::StableModeName(StablePoseMode mode)
    {
        switch (mode) {
        case StablePoseMode::kSitting:
            return "sit";
        case StablePoseMode::kStandingWork:
            return "standing-work";
        case StablePoseMode::kStandingLean:
            return "standing-lean";
        case StablePoseMode::kSleeping:
            return "sleep";
        default:
            return "none";
        }
    }

    void HeelFixManager::RefreshAnimationSink(RE::Actor* actor)
    {
        if (!actor) {
            return;
        }

        actor->RemoveAnimationGraphEventSink(this);
        const bool added = actor->AddAnimationGraphEventSink(this);
        if (config_.debugLog && actor->IsPlayerRef()) {
            spdlog::debug("Animation sink refresh {:08X}: added={}", actor->GetFormID(), added);
        }
    }

    void HeelFixManager::RefreshRaceCalibration(RE::Actor* actor, ActorState& state, bool logChange)
    {
        if (!actor) {
            state.raceFamily = VanillaRaceFamily::kUnsupported;
            state.raceStandingHeightScale = 1.0f;
            state.raceSittingSeatOffset = 0.0f;
            return;
        }

        const auto oldFamily = state.raceFamily;
        const auto family = ResolveVanillaRaceFamily(actor);

        const auto calibration = RaceCalibrationStore::Get(family);
        state.raceFamily = family;
        state.raceStandingHeightScale = calibration.supported ? calibration.standingHeightScale : 1.0f;
        state.raceSittingSeatOffset = calibration.supported ? calibration.sittingSeatOffset : 0.0f;

        if (logChange && oldFamily != family) {
            if (actor->IsPlayerRef()) {
                spdlog::info(
                    "Current race: {} | Applied preset: {} | Standing={:.3f} Sitting={:.3f}",
                    CurrentRaceDisplayName(actor->GetRace()),
                    calibration.supported ? VanillaRaceFamilyName(family) : "Safe Default",
                    state.raceStandingHeightScale,
                    state.raceSittingSeatOffset);
            } else if (config_.debugLog) {
                spdlog::debug(
                    "NPC race preset {:08X}: currentRace={} appliedPreset={} Standing={:.3f} Sitting={:.3f}",
                    actor->GetFormID(),
                    CurrentRaceDisplayName(actor->GetRace()),
                    calibration.supported ? VanillaRaceFamilyName(family) : "Safe Default",
                    state.raceStandingHeightScale,
                    state.raceSittingSeatOffset);
            }
        }
    }

    HeelFixManager::ActorState& HeelFixManager::GetOrCreateState(RE::Actor* actor)
    {
        const auto formID = actor->GetFormID();
        auto [it, inserted] = states_.try_emplace(formID);
        auto& state = it->second;
        if (inserted) {
            state.formID = formID;
            state.phaseStarted = Clock::now();
            state.nextStateProbe = Clock::now();
            RefreshAnimationSink(actor);
        }
        RefreshRaceCalibration(actor, state, inserted);
        state.keepAliveUntil = Clock::now() + std::chrono::milliseconds(config_.stateKeepAliveMs);
        return state;
    }

    void HeelFixManager::ScheduleReconcile(RE::Actor* actor, bool allowClear)
    {
        if (!ShouldManage(actor)) {
            return;
        }

        auto* statePtr = GetOrAdmitState(actor, allowClear ? "reconcile-footwear" : "reconcile");
        if (!statePtr) {
            return;
        }
        auto& state = *statePtr;
        state.allowHeelClear = state.allowHeelClear || allowClear;
        const auto desiredCount = allowClear ? config_.recheckCountFootwear : config_.recheckCountOther;
        state.rechecksRemaining = std::max(state.rechecksRemaining, desiredCount);
        state.nextRecheck = Clock::now() + std::chrono::milliseconds(config_.recheckIntervalMs);
        state.keepAliveUntil = Clock::now() + std::chrono::milliseconds(config_.stateKeepAliveMs);
        Wake();
    }

    std::optional<float> HeelFixManager::ReadHeelHeight(RE::Actor* actor) const
    {
        if (!niTransform_ || !actor || !actor->Get3D()) {
            return std::nullopt;
        }

        const auto female = IsFemale(actor);
        if (!niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kRaceMenuInternalKey)) {
            return std::nullopt;
        }

        const auto pos = niTransform_->GetNodeTransformPosition(actor, false, female, kRootNode, kRaceMenuInternalKey);
        if (!std::isfinite(pos.z)) {
            return std::nullopt;
        }
        return pos.z;
    }

    HeelFixManager::ActorState* HeelFixManager::FindState(RE::FormID formID)
    {
        const auto it = states_.find(formID);
        return it != states_.end() ? std::addressof(it->second) : nullptr;
    }

    HeelFixManager::ActorState* HeelFixManager::GetOrAdmitState(RE::Actor* actor, std::string_view reason)
    {
        if (!ShouldManage(actor)) {
            return nullptr;
        }

        if (actor->IsPlayerRef()) {
            return std::addressof(GetOrCreateState(actor));
        }

        if (auto* existing = FindState(actor->GetFormID())) {
            RefreshRaceCalibration(actor, *existing);
            existing->keepAliveUntil = Clock::now() + std::chrono::milliseconds(config_.stateKeepAliveMs);
            return existing;
        }

        const auto heel = ReadHeelHeight(actor);
        if (!heel || *heel <= config_.minHeelHeight) {
            return nullptr;
        }

        auto& state = GetOrCreateState(actor);
        state.heelHeight = *heel;
        if (config_.debugLog) {
            spdlog::debug(
                "NPCAdmission {:08X}: heel={:.3f} reason={}",
                state.formID,
                state.heelHeight,
                reason);
        }
        return std::addressof(state);
    }

    void HeelFixManager::FullRefreshRaceMenu(RE::Actor* actor, ActorState& state, std::string_view reason)
    {
        if (!niTransform_ || !actor || !actor->Get3D()) {
            return;
        }

        niTransform_->UpdateNodeAllTransforms(actor);
        if (config_.debugLog && actor->IsPlayerRef()) {
            const auto heel = ReadHeelHeight(actor);
            if (heel) {
                spdlog::debug("RM full refresh {:08X} [{}]: internal={:.3f}", state.formID, reason, *heel);
            } else {
                spdlog::debug("RM full refresh {:08X} [{}]: internal=missing", state.formID, reason);
            }
            LogVisualRoot(actor, state, std::string(reason) + "-visual");
        }
    }

    void HeelFixManager::ReapplyRootTransforms(RE::Actor* actor, ActorState& state, std::string_view reason)
    {
        if (!niTransform_ || !actor || !actor->Get3D()) {
            return;
        }

        LogVisualRoot(actor, state, std::string(reason) + "-before");
        const auto female = IsFemale(actor);
        niTransform_->UpdateNodeTransforms(actor, false, female, kRootNode);

        niTransform_->UpdateNodeTransforms(actor, false, female, kPelvisNode);
        LogVisualRoot(actor, state, std::string(reason) + "-after");
    }

    void HeelFixManager::LogVisualRoot(RE::Actor* actor, const ActorState& state, std::string_view reason) const
    {
        if (!config_.debugLog || !actor || !actor->IsPlayerRef()) {
            return;
        }

        auto* root = actor->Get3D();
        if (!root) {
            spdlog::debug("VisualRoot {:08X} [{}]: 3D=missing", state.formID, reason);
            return;
        }

        const RE::BSFixedString nodeName(kRootNode);
        auto* node = root->GetObjectByName(nodeName);
        if (!node) {
            spdlog::debug("VisualRoot {:08X} [{}]: NPC node=missing", state.formID, reason);
            return;
        }

        const auto female = IsFemale(actor);
        std::optional<float> internal;
        std::optional<float> ours;

         
         
        if (niTransform_) {
            if (niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kRaceMenuInternalKey)) {
                internal = niTransform_->GetNodeTransformPosition(actor, false, female, kRootNode, kRaceMenuInternalKey).z;
            }
            if (niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kOurKey)) {
                ours = niTransform_->GetNodeTransformPosition(actor, false, female, kRootNode, kOurKey).z;
            }
        } else {
            spdlog::debug("VisualRoot {:08X} [{}]: SKEE transform interface=missing", state.formID, reason);
        }

        if (internal && ours) {
            spdlog::debug("VisualRoot {:08X} [{}]: localZ={:.3f} worldZ={:.3f} internal={:.3f} ours={:.3f}",
                state.formID, reason, node->local.translate.z, node->world.translate.z, *internal, *ours);
        } else if (internal) {
            spdlog::debug("VisualRoot {:08X} [{}]: localZ={:.3f} worldZ={:.3f} internal={:.3f} ours=missing",
                state.formID, reason, node->local.translate.z, node->world.translate.z, *internal);
        } else if (ours) {
            spdlog::debug("VisualRoot {:08X} [{}]: localZ={:.3f} worldZ={:.3f} internal=missing ours={:.3f}",
                state.formID, reason, node->local.translate.z, node->world.translate.z, *ours);
        } else {
            spdlog::debug("VisualRoot {:08X} [{}]: localZ={:.3f} worldZ={:.3f} internal=missing ours=missing",
                state.formID, reason, node->local.translate.z, node->world.translate.z);
        }
    }

    void HeelFixManager::LogCameraProbe(RE::Actor* actor, const ActorState& state, std::string_view reason) const
    {
        if (!config_.debugLog || !config_.enableCameraProbe || !actor || !actor->IsPlayerRef()) {
            return;
        }
        if (REL::Module::IsVR()) {
            spdlog::debug("CameraProbe {:08X} [{}]: skipped on Skyrim VR", state.formID, reason);
            return;
        }

        auto* camera = RE::PlayerCamera::GetSingleton();
        if (!camera) {
            spdlog::debug("CameraProbe {:08X} [{}]: camera=missing", state.formID, reason);
            return;
        }

        auto stateName = [](RE::CameraState id) -> const char* {
            switch (id) {
            case RE::CameraState::kFirstPerson: return "first-person";
            case RE::CameraState::kAutoVanity: return "auto-vanity";
            case RE::CameraState::kVATS: return "vats";
            case RE::CameraState::kFree: return "free";
            case RE::CameraState::kIronSights: return "iron-sights";
            case RE::CameraState::kFurniture: return "furniture";
            case RE::CameraState::kPCTransition: return "pc-transition";
            case RE::CameraState::kTween: return "tween";
            case RE::CameraState::kAnimated: return "animated";
            case RE::CameraState::kThirdPerson: return "third-person";
            case RE::CameraState::kMount: return "mount";
            case RE::CameraState::kBleedout: return "bleedout";
            case RE::CameraState::kDragon: return "dragon";
            default: return "unknown";
            }
        };

        const auto id = camera->currentState ? camera->currentState->id : RE::CameraState::kTotal;
        auto* root = camera->cameraRoot.get();
        if (root) {
            spdlog::debug(
                "CameraProbe {:08X} [{}]: state={}({}) cameraPos=({:.3f},{:.3f},{:.3f}) cameraRootLocalZ={:.3f} cameraRootWorldZ={:.3f}",
                state.formID,
                reason,
                static_cast<std::uint32_t>(id),
                stateName(id),
                camera->pos.x,
                camera->pos.y,
                camera->pos.z,
                root->local.translate.z,
                root->world.translate.z);
        } else {
            spdlog::debug(
                "CameraProbe {:08X} [{}]: state={}({}) cameraPos=({:.3f},{:.3f},{:.3f}) cameraRoot=missing",
                state.formID,
                reason,
                static_cast<std::uint32_t>(id),
                stateName(id),
                camera->pos.x,
                camera->pos.y,
                camera->pos.z);
        }

        auto* thirdPersonBase = camera->cameraStates[RE::CameraState::kThirdPerson].get();
        auto* thirdPerson = thirdPersonBase ? static_cast<RE::ThirdPersonState*>(thirdPersonBase) : nullptr;
        if (!thirdPerson) {
            spdlog::debug("ThirdPersonProbe {:08X} [{}]: state=missing", state.formID, reason);
            return;
        }

        spdlog::debug(
            "ThirdPersonProbe {:08X} [{}]: active={} translation=({:.3f},{:.3f},{:.3f}) "
            "offsetExpected=({:.3f},{:.3f},{:.3f}) offsetActual=({:.3f},{:.3f},{:.3f}) "
            "zoomTarget={:.3f} zoomCurrent={:.3f} pitchZoom={:.3f} "
            "collision=({:.3f},{:.3f},{:.3f}) collisionValid={:.3f} "
            "freeRot=({:.3f},{:.3f}) freeRotEnabled={} applyOffsets={} toggleAnimCam={}",
            state.formID,
            reason,
            id == RE::CameraState::kThirdPerson,
            thirdPerson->translation.x,
            thirdPerson->translation.y,
            thirdPerson->translation.z,
            thirdPerson->posOffsetExpected.x,
            thirdPerson->posOffsetExpected.y,
            thirdPerson->posOffsetExpected.z,
            thirdPerson->posOffsetActual.x,
            thirdPerson->posOffsetActual.y,
            thirdPerson->posOffsetActual.z,
            thirdPerson->targetZoomOffset,
            thirdPerson->currentZoomOffset,
            thirdPerson->pitchZoomOffset,
            thirdPerson->collisionPos.x,
            thirdPerson->collisionPos.y,
            thirdPerson->collisionPos.z,
            thirdPerson->collisionPosValid,
            thirdPerson->freeRotation.x,
            thirdPerson->freeRotation.y,
            thirdPerson->freeRotationEnabled,
            thirdPerson->applyOffsets,
            thirdPerson->toggleAnimCam);

        float headZ = 0.0f;
        float pelvisZ = 0.0f;
        bool headValid = false;
        bool pelvisValid = false;
        if (auto* actor3D = actor->Get3D()) {
            if (auto* head = actor3D->GetObjectByName(RE::BSFixedString(kNpcHeadNode))) {
                headZ = head->world.translate.z;
                headValid = true;
            }
            if (auto* pelvis = actor3D->GetObjectByName(RE::BSFixedString(kNpcPelvisNode))) {
                pelvisZ = pelvis->world.translate.z;
                pelvisValid = true;
            }
        }
        spdlog::debug(
            "CameraAnchorProbe {:08X} [{}]: camMinusTP=({:.3f},{:.3f},{:.3f}) headZ={:.3f} headValid={} camMinusHeadZ={:.3f} tpMinusHeadZ={:.3f} pelvisZ={:.3f} pelvisValid={} camMinusPelvisZ={:.3f} tpMinusPelvisZ={:.3f}",
            state.formID,
            reason,
            camera->pos.x - thirdPerson->translation.x,
            camera->pos.y - thirdPerson->translation.y,
            camera->pos.z - thirdPerson->translation.z,
            headZ,
            headValid,
            headValid ? camera->pos.z - headZ : 0.0f,
            headValid ? thirdPerson->translation.z - headZ : 0.0f,
            pelvisZ,
            pelvisValid,
            pelvisValid ? camera->pos.z - pelvisZ : 0.0f,
            pelvisValid ? thirdPerson->translation.z - pelvisZ : 0.0f);
    }

    void HeelFixManager::ScheduleStandingContactProbe(ActorState& state, std::string_view reason)
    {
        const bool standingMode =
            state.stableMode == StablePoseMode::kStandingLean ||
            state.stableMode == StablePoseMode::kStandingWork;
        const bool hasHandTarget =
            state.hasBasePose &&
            (state.basePose.leftHand.valid || state.basePose.rightHand.valid);
        const bool manualStandingHeightActive =
            config_.enableStandingLeanWaistCompensation;
        const bool heightNormalizeWanted =
            config_.enableStandingHeightCompensation &&
            !manualStandingHeightActive &&
            state.formID == 0x00000014 &&
            state.stableMode == StablePoseMode::kStandingLean &&
            !state.standingHeightNormalizeApplied;
        const bool runtimeSolveWanted = heightNormalizeWanted || (
            config_.enableStandingContactSolver &&
            state.formID == 0x00000014 &&
            state.stableMode == StablePoseMode::kStandingLean &&
            state.contactSolveIteration < config_.standingContactMaxIterations);
        const bool diagnosticWanted = config_.debugLog && config_.enablePoseProbe &&
            (!config_.poseProbePlayerOnly || state.formID == 0x00000014);

        if (!standingMode || !hasHandTarget || (!runtimeSolveWanted && !diagnosticWanted)) {
            return;
        }

        if (!state.contactProbePending) {
            const auto now = Clock::now();
            const auto probeDelay = heightNormalizeWanted ?
                config_.standingHeightNormalizeDelayMs : config_.standingContactProbeDelayMs;
            if (heightNormalizeWanted && state.standingHeightStageStartedAt == TimePoint{}) {
                state.standingHeightStageStartedAt = now;
            }
            auto probeAt = now + std::chrono::milliseconds(probeDelay);
            if (state.contactSettleUntil > probeAt) {
                probeAt = state.contactSettleUntil;
            }
            state.contactProbePending = true;
            state.contactProbeAt = probeAt;
            state.contactProbeReason.assign(reason.begin(), reason.end());
            state.keepAliveUntil = std::max(
                state.keepAliveUntil,
                state.contactProbeAt + std::chrono::milliseconds(450));
            Wake();
        }
    }

    HeelFixManager::SurfaceProbeResult HeelFixManager::ProbeSurfaceBelowHand(
        RE::Actor* actor,
        const PosePoint& hand) const
    {
        SurfaceProbeResult result{};
        if (!config_.enableStandingSurfaceContact || !actor || !hand.valid) {
            return result;
        }

        auto* controller = actor->GetCharController();
        auto* tes = RE::TES::GetSingleton();
        if (!controller || !tes) {
            return result;
        }

        const float havokPerGameUnit = RE::bhkWorld::GetWorldScaleInverse();
        const float startOffset = config_.standingSurfaceRayStartOffset;
        const float rayDistance = startOffset + config_.standingSurfaceProbeDepth;

        std::uint32_t collisionFilterInfo{};
        controller->GetCollisionFilterInfo(collisionFilterInfo);

        RE::bhkPickData pickData{};
        pickData.rayInput.from = RE::hkVector4{
            hand.x * havokPerGameUnit,
            hand.y * havokPerGameUnit,
            (hand.z + startOffset) * havokPerGameUnit,
            0.0f
        };
        pickData.rayInput.to = RE::hkVector4{
            hand.x * havokPerGameUnit,
            hand.y * havokPerGameUnit,
            (hand.z - config_.standingSurfaceProbeDepth) * havokPerGameUnit,
            0.0f
        };
        pickData.rayInput.filterInfo = collisionFilterInfo;
        tes->Pick(pickData);

        if (!pickData.rayOutput.rootCollidable) {
            return result;
        }

        const float fraction = std::clamp(pickData.rayOutput.hitFraction, 0.0f, 1.0f);
        const float surfaceZ = hand.z + startOffset - rayDistance * fraction;
        const float drop = hand.z - surfaceZ;
        const float normalZ = pickData.rayOutput.normal.Dot3(
            RE::hkVector4{ 0.0f, 0.0f, 1.0f, 0.0f });

        if (normalZ < config_.standingSurfaceMinNormalZ ||
            drop < 0.0f ||
            drop > config_.standingSurfaceProbeDepth) {
            return result;
        }

        result.surfaceZ = surfaceZ;
        result.targetZ = surfaceZ + config_.standingSurfaceHandClearance;
        result.drop = drop;
        result.normalZ = normalZ;
        result.valid = true;
        return result;
    }

    void HeelFixManager::ScheduleContactSurfaceProbe(ActorState& state)
    {
        if (!config_.debugLog || !config_.enableContactSurfaceProbe ||
            state.contactSurfaceProbeLogged || state.contactSurfaceProbePending) {
            return;
        }

        const bool supportedMode =
            state.stableMode == StablePoseMode::kSitting ||
            state.stableMode == StablePoseMode::kStandingLean ||
            state.stableMode == StablePoseMode::kStandingWork;
        if (!supportedMode) {
            return;
        }

        state.contactSurfaceProbePending = true;
        state.contactSurfaceProbeAt = Clock::now() +
            std::chrono::milliseconds(config_.contactSurfaceProbeDelayMs);
        state.keepAliveUntil = std::max(
            state.keepAliveUntil,
            state.contactSurfaceProbeAt + std::chrono::milliseconds(300));
        Wake();
    }

    HeelFixManager::ContactSurfaceResult HeelFixManager::ScanContactSurface(
        RE::Actor* actor,
        const PosePoint& anchor,
        const std::vector<PosePoint>& rayAnchors,
        float minDrop,
        float maxDrop,
        float minSurfaceZ,
        std::string_view label) const
    {
        ContactSurfaceResult result{};
        result.anchor = anchor;
        result.rayCount = static_cast<std::uint32_t>(rayAnchors.size());
        if (!config_.debugLog || !config_.enableContactSurfaceProbe || !actor || !anchor.valid || rayAnchors.empty()) {
            return result;
        }

        auto* controller = actor->GetCharController();
        auto* tes = RE::TES::GetSingleton();
        if (!controller || !tes) {
            spdlog::debug(
                "ContactSurfaceScan {:08X} [{}]: unavailable controller={} tes={}",
                actor->GetFormID(), label, controller != nullptr, tes != nullptr);
            return result;
        }

        std::uint32_t collisionFilterInfo{};
        controller->GetCollisionFilterInfo(collisionFilterInfo);
        const float havokPerGameUnit = RE::bhkWorld::GetWorldScaleInverse();
        const float startAbove = config_.contactSurfaceRayStartAbove;
        const float depthBelow = config_.contactSurfaceRayDepthBelow;
        const float rayDistance = startAbove + depthBelow;
        const RE::hkVector4 up{ 0.0f, 0.0f, 1.0f, 0.0f };

        std::vector<ContactSurfaceSample> samples;
        samples.reserve(rayAnchors.size());
        std::vector<std::size_t> acceptedIndices;
        acceptedIndices.reserve(rayAnchors.size());

        for (std::size_t i = 0; i < rayAnchors.size(); ++i) {
            const auto& rayAnchor = rayAnchors[i];
            ContactSurfaceSample sample{};
            sample.anchorZ = rayAnchor.z;
            sample.origin = { rayAnchor.x, rayAnchor.y, rayAnchor.z + startAbove, true };
            sample.end = { rayAnchor.x, rayAnchor.y, rayAnchor.z - depthBelow, true };

            RE::bhkPickData pickData{};
            pickData.rayInput.from = RE::hkVector4{
                sample.origin.x * havokPerGameUnit,
                sample.origin.y * havokPerGameUnit,
                sample.origin.z * havokPerGameUnit,
                0.0f
            };
            pickData.rayInput.to = RE::hkVector4{
                sample.end.x * havokPerGameUnit,
                sample.end.y * havokPerGameUnit,
                sample.end.z * havokPerGameUnit,
                0.0f
            };
            pickData.rayInput.filterInfo = collisionFilterInfo;
            tes->Pick(pickData);

            sample.rawHit = !!pickData.rayOutput.rootCollidable;
            if (!sample.rawHit) {
                sample.rejectReason = "no-hit";
            } else {
                ++result.rawHitCount;
                const float fraction = std::clamp(pickData.rayOutput.hitFraction, 0.0f, 1.0f);
                const float hitZ = sample.origin.z - rayDistance * fraction;
                sample.hit = { rayAnchor.x, rayAnchor.y, hitZ, true };
                sample.drop = rayAnchor.z - hitZ;
                sample.normalZ = pickData.rayOutput.normal.Dot3(up);

                if (sample.normalZ < config_.contactSurfaceMinNormalZ) {
                    sample.rejectReason = "normal";
                } else if (sample.drop < minDrop || sample.drop > maxDrop) {
                    sample.rejectReason = "drop-window";
                } else if (hitZ < minSurfaceZ) {
                    sample.rejectReason = "below-foot-gate";
                } else {
                    sample.accepted = true;
                    sample.rejectReason = "accepted";
                    ++result.acceptedCount;
                }
            }

            samples.push_back(sample);
            if (sample.accepted) {
                acceptedIndices.push_back(i);
            }

            spdlog::debug(
                "ContactSurfaceRay {:08X} [{}] #{}: anchor=({:.3f},{:.3f},{:.3f}) rayZ=({:.3f}->{:.3f}) rawHit={} "
                "hitZ={:.3f} drop={:.3f} normalZ={:.3f} accepted={} reject={}",
                actor->GetFormID(), label, i,
                rayAnchor.x, rayAnchor.y, rayAnchor.z,
                sample.origin.z, sample.end.z,
                sample.rawHit,
                sample.hit.valid ? sample.hit.z : 0.0f,
                sample.drop,
                sample.normalZ,
                sample.accepted,
                sample.rejectReason);
        }

        if (acceptedIndices.empty()) {
            spdlog::debug(
                "ContactSurfaceScan {:08X} [{}]: rays={} rawHits={} accepted=0 cluster=0 valid=false minSurfaceZ={:.3f} dropWindow=({:.3f},{:.3f})",
                actor->GetFormID(), label, result.rayCount, result.rawHitCount,
                minSurfaceZ, minDrop, maxDrop);
            return result;
        }

        std::sort(acceptedIndices.begin(), acceptedIndices.end(), [&](std::size_t a, std::size_t b) {
            return samples[a].hit.z < samples[b].hit.z;
        });

        std::size_t bestBegin = 0;
        std::size_t bestEnd = 0;
        std::size_t bestCount = 0;
        float bestAnchorDistance = std::numeric_limits<float>::max();
        for (std::size_t begin = 0; begin < acceptedIndices.size(); ++begin) {
            float sumZ = 0.0f;
            for (std::size_t end = begin; end < acceptedIndices.size(); ++end) {
                const float minZ = samples[acceptedIndices[begin]].hit.z;
                const float maxZ = samples[acceptedIndices[end]].hit.z;
                if (maxZ - minZ > config_.contactSurfaceClusterTolerance) {
                    break;
                }
                sumZ += samples[acceptedIndices[end]].hit.z;
                const std::size_t count = end - begin + 1;
                const float meanZ = sumZ / static_cast<float>(count);
                const float anchorDistance = std::abs(anchor.z - meanZ);
                if (count > bestCount || (count == bestCount && anchorDistance < bestAnchorDistance)) {
                    bestBegin = begin;
                    bestEnd = end;
                    bestCount = count;
                    bestAnchorDistance = anchorDistance;
                }
            }
        }

        result.clusterCount = static_cast<std::uint32_t>(bestCount);
        if (bestCount == 0) {
            return result;
        }

        float meanX = 0.0f;
        float meanY = 0.0f;
        float meanZ = 0.0f;
        result.minZ = std::numeric_limits<float>::max();
        result.maxZ = -std::numeric_limits<float>::max();
        for (std::size_t pos = bestBegin; pos <= bestEnd; ++pos) {
            const auto& hit = samples[acceptedIndices[pos]].hit;
            meanX += hit.x;
            meanY += hit.y;
            meanZ += hit.z;
            result.minZ = std::min(result.minZ, hit.z);
            result.maxZ = std::max(result.maxZ, hit.z);
        }
        const float clusterCountF = static_cast<float>(bestCount);
        meanX /= clusterCountF;
        meanY /= clusterCountF;
        meanZ /= clusterCountF;
        result.meanZ = meanZ;

        float slopeX = 0.0f;
        float slopeY = 0.0f;
        if (bestCount >= 3) {
            float sxx = 0.0f;
            float syy = 0.0f;
            float sxy = 0.0f;
            float sxz = 0.0f;
            float syz = 0.0f;
            for (std::size_t pos = bestBegin; pos <= bestEnd; ++pos) {
                const auto& hit = samples[acceptedIndices[pos]].hit;
                const float x = hit.x - meanX;
                const float y = hit.y - meanY;
                const float z = hit.z - meanZ;
                sxx += x * x;
                syy += y * y;
                sxy += x * y;
                sxz += x * z;
                syz += y * z;
            }
            const float determinant = sxx * syy - sxy * sxy;
            if (std::abs(determinant) > 1.0e-4f) {
                slopeX = (sxz * syy - syz * sxy) / determinant;
                slopeY = (syz * sxx - sxz * sxy) / determinant;
            }
        }

        result.planeZAtAnchor = meanZ + slopeX * (anchor.x - meanX) + slopeY * (anchor.y - meanY);
        const float normalLength = std::sqrt(slopeX * slopeX + slopeY * slopeY + 1.0f);
        if (normalLength > kEpsilon) {
            result.normalX = -slopeX / normalLength;
            result.normalY = -slopeY / normalLength;
            result.normalZ = 1.0f / normalLength;
        }

        const float purity = clusterCountF / static_cast<float>(std::max<std::uint32_t>(1, result.acceptedCount));
        const float coverage = clusterCountF / static_cast<float>(std::max<std::uint32_t>(1, result.rayCount));
        result.confidence = std::clamp(0.65f * purity + 0.35f * coverage, 0.0f, 1.0f);
        result.valid = bestCount >= 3 && result.normalZ >= config_.contactSurfaceMinNormalZ;

        spdlog::debug(
            "ContactSurfaceScan {:08X} [{}]: rays={} rawHits={} accepted={} cluster={} valid={} "
            "planeZ={:.3f} meanZ={:.3f} spread={:.3f} planeNormal=({:.4f},{:.4f},{:.4f}) confidence={:.3f} "
            "minSurfaceZ={:.3f} dropWindow=({:.3f},{:.3f})",
            actor->GetFormID(), label,
            result.rayCount, result.rawHitCount, result.acceptedCount, result.clusterCount, result.valid,
            result.planeZAtAnchor, result.meanZ, result.maxZ - result.minZ,
            result.normalX, result.normalY, result.normalZ, result.confidence,
            minSurfaceZ, minDrop, maxDrop);
        return result;
    }

    void HeelFixManager::RunContactSurfaceProbe(RE::Actor* actor, ActorState& state)
    {
        state.contactSurfaceProbePending = false;
        if (!config_.debugLog || !config_.enableContactSurfaceProbe || !actor || !actor->IsPlayerRef() ||
            state.contactSurfaceProbeLogged) {
            return;
        }

        const PoseSnapshot pose = CapturePose(actor);
        if (!pose.valid) {
            spdlog::debug(
                "ContactSurfaceResult {:08X}: mode={} valid=false reason=pose-invalid",
                state.formID, StableModeName(state.stableMode));
            state.contactSurfaceProbeLogged = true;
            return;
        }

        auto meanFootZ = [&]() -> std::optional<float> {
            float sum = 0.0f;
            std::uint32_t count = 0;
            if (pose.left.ankle.valid) {
                sum += pose.left.ankle.z;
                ++count;
            }
            if (pose.right.ankle.valid) {
                sum += pose.right.ankle.z;
                ++count;
            }
            if (count == 0) {
                return std::nullopt;
            }
            return sum / static_cast<float>(count);
        };

        const float r = config_.contactSurfaceGridRadius;
        auto addGrid = [&](std::vector<PosePoint>& rays, const PosePoint& center) {
            if (!center.valid) {
                return;
            }
            rays.push_back(center);
            rays.push_back({ center.x + r, center.y, center.z, true });
            rays.push_back({ center.x - r, center.y, center.z, true });
            rays.push_back({ center.x, center.y + r, center.z, true });
            rays.push_back({ center.x, center.y - r, center.z, true });
        };

        const auto footMean = meanFootZ();
        if (state.stableMode == StablePoseMode::kSitting && pose.pelvis.valid) {
            std::vector<PosePoint> rays;
            rays.reserve(13);
            addGrid(rays, pose.pelvis);
            rays.push_back({ pose.pelvis.x + r, pose.pelvis.y + r, pose.pelvis.z, true });
            rays.push_back({ pose.pelvis.x + r, pose.pelvis.y - r, pose.pelvis.z, true });
            rays.push_back({ pose.pelvis.x - r, pose.pelvis.y + r, pose.pelvis.z, true });
            rays.push_back({ pose.pelvis.x - r, pose.pelvis.y - r, pose.pelvis.z, true });
            rays.push_back({ pose.pelvis.x + 2.0f * r, pose.pelvis.y, pose.pelvis.z, true });
            rays.push_back({ pose.pelvis.x - 2.0f * r, pose.pelvis.y, pose.pelvis.z, true });
            rays.push_back({ pose.pelvis.x, pose.pelvis.y + 2.0f * r, pose.pelvis.z, true });
            rays.push_back({ pose.pelvis.x, pose.pelvis.y - 2.0f * r, pose.pelvis.z, true });

            const float minSurfaceZ = pose.pelvis.z - config_.contactSurfaceSeatMaxDrop;
            const auto result = ScanContactSurface(
                actor,
                pose.pelvis,
                rays,
                config_.contactSurfaceSeatMinDrop,
                config_.contactSurfaceSeatMaxDrop,
                minSurfaceZ,
                "seat");

            const float pelvisToSeat = result.valid ? pose.pelvis.z - result.planeZAtAnchor : 0.0f;
            spdlog::debug(
                "SeatSurfaceResult {:08X}: furnitureRef={:08X} furnitureBase={:08X} heel={:.3f} scale={:.4f} "
                "pelvis=({:.3f},{:.3f},{:.3f}) meanFootZ={:.3f} surfaceValid={} seatPlaneZ={:.3f} "
                "pelvisToSeat={:.3f} planeNormal=({:.4f},{:.4f},{:.4f}) samples={}/{} confidence={:.3f} policy=probe-only",
                state.formID, state.furnitureRefID, state.furnitureBaseID,
                state.heelHeight, state.heelParentWorldScale,
                pose.pelvis.x, pose.pelvis.y, pose.pelvis.z,
                footMean.value_or(0.0f),
                result.valid, result.planeZAtAnchor, pelvisToSeat,
                result.normalX, result.normalY, result.normalZ,
                result.clusterCount, result.rayCount, result.confidence);
            state.contactSurfaceProbeLogged = true;
            return;
        }

        if ((state.stableMode == StablePoseMode::kStandingLean || state.stableMode == StablePoseMode::kStandingWork) &&
            (pose.leftHand.valid || pose.rightHand.valid)) {
            PosePoint handCenter{};
            std::uint32_t handCount = 0;
            if (pose.leftHand.valid) {
                handCenter.x += pose.leftHand.x;
                handCenter.y += pose.leftHand.y;
                handCenter.z += pose.leftHand.z;
                ++handCount;
            }
            if (pose.rightHand.valid) {
                handCenter.x += pose.rightHand.x;
                handCenter.y += pose.rightHand.y;
                handCenter.z += pose.rightHand.z;
                ++handCount;
            }
            if (handCount > 0) {
                const float inv = 1.0f / static_cast<float>(handCount);
                handCenter.x *= inv;
                handCenter.y *= inv;
                handCenter.z *= inv;
                handCenter.valid = true;
            }

            std::vector<PosePoint> rays;
            rays.reserve(15);
            addGrid(rays, pose.leftHand);
            addGrid(rays, pose.rightHand);
            addGrid(rays, handCenter);

            const float minSurfaceZ = footMean ?
                *footMean + config_.contactSurfaceStandingMinFootClearance :
                handCenter.z - config_.contactSurfaceStandingMaxDrop;
            const auto result = ScanContactSurface(
                actor,
                handCenter,
                rays,
                config_.contactSurfaceStandingMinDrop,
                config_.contactSurfaceStandingMaxDrop,
                minSurfaceZ,
                state.stableMode == StablePoseMode::kStandingLean ? "standing-lean" : "standing-work");

            auto planeZAt = [&](const PosePoint& point) -> float {
                if (!result.valid || !point.valid || std::abs(result.normalZ) <= kEpsilon) {
                    return 0.0f;
                }
                return result.planeZAtAnchor -
                    (result.normalX * (point.x - result.anchor.x) +
                     result.normalY * (point.y - result.anchor.y)) / result.normalZ;
            };
            const float leftPlaneZ = planeZAt(pose.leftHand);
            const float rightPlaneZ = planeZAt(pose.rightHand);
            const float leftGap = result.valid && pose.leftHand.valid ? pose.leftHand.z - leftPlaneZ : 0.0f;
            const float rightGap = result.valid && pose.rightHand.valid ? pose.rightHand.z - rightPlaneZ : 0.0f;

            spdlog::debug(
                "StandingSurfaceResult {:08X}: mode={} furnitureRef={:08X} furnitureBase={:08X} heel={:.3f} scale={:.4f} "
                "handCenter=({:.3f},{:.3f},{:.3f}) meanFootZ={:.3f} surfaceValid={} planeZCenter={:.3f} "
                "Lgap={:.3f} Rgap={:.3f} planeNormal=({:.4f},{:.4f},{:.4f}) samples={}/{} confidence={:.3f} policy=probe-only",
                state.formID, StableModeName(state.stableMode), state.furnitureRefID, state.furnitureBaseID,
                state.heelHeight, state.heelParentWorldScale,
                handCenter.x, handCenter.y, handCenter.z,
                footMean.value_or(0.0f),
                result.valid, result.planeZAtAnchor,
                leftGap, rightGap,
                result.normalX, result.normalY, result.normalZ,
                result.clusterCount, result.rayCount, result.confidence);
            state.contactSurfaceProbeLogged = true;
            return;
        }

        spdlog::debug(
            "ContactSurfaceResult {:08X}: mode={} valid=false reason=unsupported-mode-or-missing-anchor",
            state.formID, StableModeName(state.stableMode));
        state.contactSurfaceProbeLogged = true;
    }

    void HeelFixManager::RequestNPCTransformRefresh(
        RE::Actor* actor,
        ActorState& state,
        std::string_view reason)
    {
        if (!config_.enableNPCTransformRefresh || !actorUpdateManager_ || !actor || actor->IsPlayerRef()) {
            return;
        }

        if (reason.find("NiNodeUpdate") != std::string_view::npos) {
            return;
        }
        const auto now = Clock::now();
        if (now < state.nextNPCTransformRefreshAllowed) {
            return;
        }

        actorUpdateManager_->AddTransformUpdate(state.formID);
        state.nextNPCTransformRefreshAllowed =
            now + std::chrono::milliseconds(config_.npcTransformRefreshCooldownMs);

        if (config_.debugLog) {
            spdlog::debug(
                "NPCTransformRefresh {:08X} [{}]: queued AddTransformUpdate",
                state.formID,
                reason);
        }
    }

    void HeelFixManager::ScheduleNPCVisualVerify(
        ActorState& state,
        std::string_view reason,
        bool resetAttempts)
    {
        if (state.formID == 0x00000014) {
            return;
        }

        if (resetAttempts) {
            state.npcVisualVerifyAttempts = 0;
        }
        state.npcVisualVerifyPending = true;
        state.npcVisualVerifyAt = Clock::now() + kNPCVisualInitialDelay;
        state.npcVisualVerifyReason.assign(reason.begin(), reason.end());
        state.keepAliveUntil = std::max(
            state.keepAliveUntil,
            state.npcVisualVerifyAt + std::chrono::milliseconds(650));
        Wake();
    }

    void HeelFixManager::LogNPCVisualRoot(
        RE::Actor* actor,
        const ActorState& state,
        std::string_view reason) const
    {
        if (!config_.debugLog || !actor || actor->IsPlayerRef() || !niTransform_) {
            return;
        }

        auto* root3D = actor->Get3D();
        auto* rootNode = root3D ? root3D->GetObjectByName(RE::BSFixedString(kRootNode)) : nullptr;
        if (!rootNode) {
            spdlog::debug(
                "NPCVisualRoot {:08X} [{}]: node=missing",
                state.formID,
                reason);
            return;
        }

        const auto female = IsFemale(actor);
        const bool hasInternal =
            niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kRaceMenuInternalKey);
        const bool hasOurs =
            niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kOurKey);
        const float internal = hasInternal ?
            niTransform_->GetNodeTransformPosition(actor, false, female, kRootNode, kRaceMenuInternalKey).z : 0.0f;
        const float ours = hasOurs ?
            niTransform_->GetNodeTransformPosition(actor, false, female, kRootNode, kOurKey).z : 0.0f;
        const float expected = internal + ours;
        const float actual = rootNode->local.translate.z;

        auto nodeWorldZ = [&](const char* nodeName) -> std::optional<float> {
            auto* object = root3D->GetObjectByName(RE::BSFixedString(nodeName));
            return object ? std::optional<float>{ object->world.translate.z } : std::nullopt;
        };

        spdlog::debug(
            "NPCVisualRoot {:08X} [{}]: localZ={:.3f} worldZ={:.3f} expected={:.3f} delta={:.3f} "
            "internal={}({:.3f}) ours={}({:.3f}) pelvisZ={:.3f} headZ={:.3f} LFootZ={:.3f} RFootZ={:.3f}",
            state.formID,
            reason,
            actual,
            rootNode->world.translate.z,
            expected,
            actual - expected,
            hasInternal,
            internal,
            hasOurs,
            ours,
            nodeWorldZ(kNpcPelvisNode).value_or(0.0f),
            nodeWorldZ(kNpcHeadNode).value_or(0.0f),
            nodeWorldZ(kLeftFootNode).value_or(0.0f),
            nodeWorldZ(kRightFootNode).value_or(0.0f));
    }

    void HeelFixManager::LogNPCChainProbe(
        RE::Actor* actor,
        const ActorState& state,
        std::string_view reason) const
    {
        if (!config_.debugLog || !actor || actor->IsPlayerRef() || !niTransform_ || !actor->Get3D()) {
            return;
        }

        const PoseSnapshot live = CapturePose(actor);
        const auto female = IsFemale(actor);

        const char* leftKneeDriver = kLeftCalfNode;
        const char* rightKneeDriver = kRightCalfNode;

        auto storedRotation = [&](const char* node) -> std::pair<bool, float> {
            const bool has = niTransform_->HasNodeTransformRotation(actor, false, female, node, kOurKey);
            return { has, has ? niTransform_->GetNodeTransformRotation(actor, false, female, node, kOurKey).bank : 0.0f };
        };

        const auto [hasLHip, lHipRot] = storedRotation(kLeftHipCmeNode);
        const auto [hasRHip, rHipRot] = storedRotation(kRightHipCmeNode);
        const auto [hasLKnee, lKneeRot] = storedRotation(leftKneeDriver);
        const auto [hasRKnee, rKneeRot] = storedRotation(rightKneeDriver);

        const auto& base = state.basePose;
        spdlog::debug(
            "NPCChainProbe {:08X} [{}]: mode={} heel={:.3f} driver={} baseValid={} liveValid={} "
            "L(baseThigh={:.3f} liveThigh={:.3f} baseKnee={:.3f} liveKnee={:.3f} targetKnee={:.3f} baseFootZ={:.3f} liveFootZ={:.3f} hipRot={}({:.3f}) kneeRot={}({:.3f})) "
            "R(baseThigh={:.3f} liveThigh={:.3f} baseKnee={:.3f} liveKnee={:.3f} targetKnee={:.3f} baseFootZ={:.3f} liveFootZ={:.3f} hipRot={}({:.3f}) kneeRot={}({:.3f}))",
            state.formID,
            reason,
            StableModeName(state.stableMode),
            state.heelHeight,
            state.stableMode == StablePoseMode::kSitting ? "shared-seated-solver" : "shared-standing-solver",
            base.valid,
            live.valid,
            base.left.thighFromDownDeg,
            live.left.thighFromDownDeg,
            base.left.kneeFlexDeg,
            live.left.kneeFlexDeg,
            state.solved.left.targetKneeFlex,
            base.left.ankle.valid ? base.left.ankle.z : 0.0f,
            live.left.ankle.valid ? live.left.ankle.z : 0.0f,
            hasLHip,
            lHipRot,
            hasLKnee,
            lKneeRot,
            base.right.thighFromDownDeg,
            live.right.thighFromDownDeg,
            base.right.kneeFlexDeg,
            live.right.kneeFlexDeg,
            state.solved.right.targetKneeFlex,
            base.right.ankle.valid ? base.right.ankle.z : 0.0f,
            live.right.ankle.valid ? live.right.ankle.z : 0.0f,
            hasRHip,
            rHipRot,
            hasRKnee,
            rKneeRot);
    }

    float HeelFixManager::ResolveSharedRootCorrection(
        RE::Actor* actor,
        const ActorState& state,
        float legacyCorrection,
        std::string_view reason,
        bool logDecision) const
    {
        if (!actor || !actor->Get3D() || !niTransform_) {
            return legacyCorrection;
        }

        const auto mode = state.stableMode;
        const bool sitting = mode == StablePoseMode::kSitting;
        const bool standing = mode == StablePoseMode::kStandingWork || mode == StablePoseMode::kStandingLean;
        if (!sitting && !standing) {
            return legacyCorrection;
        }

        if (standing) {
            return 0.0f;
        }

        if (actor->IsPlayerRef()) {
            return legacyCorrection;
        }

        const auto female = IsFemale(actor);
        const bool hasInternal = niTransform_->HasNodeTransformPosition(
            actor, false, female, kRootNode, kRaceMenuInternalKey);
        const float internalRoot = hasInternal ?
            niTransform_->GetNodeTransformPosition(
                actor, false, female, kRootNode, kRaceMenuInternalKey).z : state.heelHeight;
        float resolved = -internalRoot;
        if (std::abs(resolved) <= 0.01f) {
            resolved = 0.0f;
        }

        if (logDecision && config_.debugLog) {
            spdlog::debug(
                "NPCSittingRoot {:08X} [{}]: legacyRequest={:.3f} internal={}({:.3f}) resolvedRequest={:.3f}",
                state.formID,
                reason,
                legacyCorrection,
                hasInternal,
                internalRoot,
                resolved);
        }

        return resolved;
    }

    void HeelFixManager::VerifyNPCVisualRoot(RE::Actor* actor, ActorState& state)
    {
        state.npcVisualVerifyPending = false;
        if (!actor || actor->IsPlayerRef() || !niTransform_) {
            return;
        }

        auto* root3D = actor->Get3D();
        auto* rootNode = root3D ? root3D->GetObjectByName(RE::BSFixedString(kRootNode)) : nullptr;
        if (!rootNode) {
            if (++state.npcVisualVerifyAttempts < kNPCVisualMaxAttempts) {
                state.npcVisualVerifyPending = true;
                state.npcVisualVerifyAt = Clock::now() + kNPCVisualRetryDelay;
                Wake();
            }
            return;
        }

        const auto female = IsFemale(actor);
        const bool hasInternal =
            niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kRaceMenuInternalKey);
        const bool hasOurs =
            niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kOurKey);
        const float internal = hasInternal ?
            niTransform_->GetNodeTransformPosition(actor, false, female, kRootNode, kRaceMenuInternalKey).z : 0.0f;
        const float ours = hasOurs ?
            niTransform_->GetNodeTransformPosition(actor, false, female, kRootNode, kOurKey).z : 0.0f;
        const float expected = internal + ours;
        const float actual = rootNode->local.translate.z;
        const float delta = actual - expected;

        LogNPCVisualRoot(actor, state, state.npcVisualVerifyReason.empty() ? "verify" : state.npcVisualVerifyReason);

        if (std::abs(delta) <= kNPCVisualRootTolerance) {
            if (config_.debugLog) {
                spdlog::debug(
                    "NPCVisualConverge {:08X}: converged attempt={} localZ={:.3f} expected={:.3f} delta={:.3f}",
                    state.formID,
                    state.npcVisualVerifyAttempts,
                    actual,
                    expected,
                    delta);
            }
            LogNPCChainProbe(actor, state, "root-converged");
            state.npcVisualVerifyAttempts = 0;
            state.npcVisualVerifyReason.clear();
            return;
        }

        ++state.npcVisualVerifyAttempts;
        if (state.npcVisualVerifyAttempts >= kNPCVisualMaxAttempts) {
            if (config_.debugLog) {
                spdlog::warn(
                    "NPCVisualConverge {:08X}: failed attempts={} localZ={:.3f} expected={:.3f} delta={:.3f}",
                    state.formID,
                    state.npcVisualVerifyAttempts,
                    actual,
                    expected,
                    delta);
            }
            state.npcVisualVerifyReason.clear();
            return;
        }

        niTransform_->UpdateNodeAllTransforms(actor);
        if (actorUpdateManager_) {
            actorUpdateManager_->AddTransformUpdate(state.formID);
        }

        if (config_.debugLog) {
            spdlog::debug(
                "NPCVisualConverge {:08X}: retry={} forced UpdateNodeAllTransforms + AddTransformUpdate",
                state.formID,
                state.npcVisualVerifyAttempts);
        }

        state.npcVisualVerifyPending = true;
        state.npcVisualVerifyAt = Clock::now() + kNPCVisualRetryDelay;
        state.keepAliveUntil = std::max(
            state.keepAliveUntil,
            state.npcVisualVerifyAt + std::chrono::milliseconds(300));
        Wake();
    }

    void HeelFixManager::VerifyNPCStablePose(RE::Actor* actor, ActorState& state)
    {
        state.stablePoseVerifyPending = false;
        if (!actor || actor->IsPlayerRef() || state.phase != FurniturePhase::kEntering ||
            state.heelHeight <= config_.minHeelHeight) {
            return;
        }

        const auto rawSit = ReadRawSitSleepState(actor).value_or(0);
        if (rawSit != 3 || !actor->GetOccupiedFurniture()) {
            return;
        }

        const auto now = Clock::now();
        const PoseSnapshot current = CapturePose(actor);

        auto pointDistance = [](const PosePoint& a, const PosePoint& b) -> float {
            if (!a.valid || !b.valid) {
                return std::numeric_limits<float>::max();
            }
            const float dx = a.x - b.x;
            const float dy = a.y - b.y;
            const float dz = a.z - b.z;
            return std::sqrt(dx * dx + dy * dy + dz * dz);
        };

        float maxAngleDelta = std::numeric_limits<float>::max();
        float maxPositionDelta = std::numeric_limits<float>::max();
        bool quiet = false;
        if (current.valid && state.npcPoseSettleHasLastPose && state.npcPoseSettleLastPose.valid) {
            const auto& last = state.npcPoseSettleLastPose;
            maxAngleDelta = std::max({
                std::abs(current.torsoFromVerticalDeg - last.torsoFromVerticalDeg),
                std::abs(current.left.thighFromDownDeg - last.left.thighFromDownDeg),
                std::abs(current.left.kneeFlexDeg - last.left.kneeFlexDeg),
                std::abs(current.left.calfFromDownDeg - last.left.calfFromDownDeg),
                std::abs(current.right.thighFromDownDeg - last.right.thighFromDownDeg),
                std::abs(current.right.kneeFlexDeg - last.right.kneeFlexDeg),
                std::abs(current.right.calfFromDownDeg - last.right.calfFromDownDeg)
            });
            maxPositionDelta = std::max({
                pointDistance(current.pelvis, last.pelvis),
                pointDistance(current.left.ankle, last.left.ankle),
                pointDistance(current.right.ankle, last.right.ankle)
            });
            quiet = maxAngleDelta <= kNPCPoseSettleAngleToleranceDeg &&
                maxPositionDelta <= kNPCPoseSettlePositionTolerance;
        }

        ++state.npcPoseSettleSamples;
        if (quiet) {
            ++state.npcPoseSettleQuietSamples;
        } else {
            state.npcPoseSettleQuietSamples = 0;
        }

        const auto tentativeMode = current.valid ? ClassifySittingPose(current) : StablePoseMode::kSitting;
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
            now - state.npcPoseSettleStartedAt).count();
        const bool timedOut = now - state.npcPoseSettleStartedAt >= kNPCPoseSettleMaxDuration;

        if (config_.debugLog) {
            spdlog::debug(
                "NPCPoseSettle {:08X}: sample={} quiet={}/{} elapsed={}ms poseValid={} tentative={} "
                "maxAngleDelta={:.3f} maxPosDelta={:.3f} torso={:.3f} "
                "L(thigh={:.3f} knee={:.3f} footZ={:.3f}) R(thigh={:.3f} knee={:.3f} footZ={:.3f})",
                state.formID,
                state.npcPoseSettleSamples,
                state.npcPoseSettleQuietSamples,
                kNPCPoseSettleRequiredQuietSamples,
                elapsedMs,
                current.valid,
                StableModeName(tentativeMode),
                maxAngleDelta == std::numeric_limits<float>::max() ? 0.0f : maxAngleDelta,
                maxPositionDelta == std::numeric_limits<float>::max() ? 0.0f : maxPositionDelta,
                current.torsoFromVerticalDeg,
                current.left.thighFromDownDeg,
                current.left.kneeFlexDeg,
                current.left.ankle.valid ? current.left.ankle.z : 0.0f,
                current.right.thighFromDownDeg,
                current.right.kneeFlexDeg,
                current.right.ankle.valid ? current.right.ankle.z : 0.0f);
        }

        if (current.valid) {
            state.npcPoseSettleLastPose = current;
            state.npcPoseSettleHasLastPose = true;
        }

        const bool settled = current.valid &&
            state.npcPoseSettleQuietSamples >= kNPCPoseSettleRequiredQuietSamples;
        if (!settled && !timedOut) {
            state.stablePoseVerifyPending = true;
            state.stablePoseVerifyAt = now +
                std::chrono::milliseconds(config_.npcStablePoseVerifyDelayMs);
            state.keepAliveUntil = std::max(
                state.keepAliveUntil,
                state.stablePoseVerifyAt + std::chrono::milliseconds(250));
            Wake();
            return;
        }

        PoseSnapshot commitPose = current.valid ? current : state.npcPoseSettleLastPose;
        if (!commitPose.valid) {

            commitPose = CapturePose(actor);
        }

        state.basePose = commitPose;
        state.hasBasePose = commitPose.valid;
        state.stableMode = ClassifySittingPose(commitPose);
        RebuildSolver(state, state.stableMode, timedOut ? "npc-pose-timeout" : "npc-pose-settled");
        state.phase = FurniturePhase::kSeated;

        if (config_.debugLog) {
            spdlog::debug(
                "NPCPoseSettle {:08X}: COMMIT reason={} samples={} quiet={} elapsed={}ms mode={} heel={:.3f} poseValid={}",
                state.formID,
                timedOut ? "timeout" : "quiet",
                state.npcPoseSettleSamples,
                state.npcPoseSettleQuietSamples,
                elapsedMs,
                StableModeName(state.stableMode),
                state.heelHeight,
                state.hasBasePose);
        }
        ApplySolvedCorrection(actor, state, timedOut ? "npc-pose-timeout" : "npc-pose-settled");

        state.npcChainHoldProbePending = false;
        state.npcChainHoldProbeStage = 0;
    }

    void HeelFixManager::ProbeNPCChainHold(RE::Actor* actor, ActorState& state)
    {
        state.npcChainHoldProbePending = false;
        if (!actor || actor->IsPlayerRef() || state.phase != FurniturePhase::kSeated ||
            state.heelHeight <= config_.minHeelHeight) {
            return;
        }

        const auto rawSit = ReadRawSitSleepState(actor).value_or(0);
        if (rawSit != 3) {
            return;
        }

        if (state.npcChainHoldProbeStage == 1) {
            LogNPCChainProbe(actor, state, "hold-60ms");
            state.npcChainHoldProbeStage = 2;
            state.npcChainHoldProbePending = true;
            state.npcChainHoldProbeAt = Clock::now() + kNPCChainHoldSecondDelay;
            state.keepAliveUntil = std::max(
                state.keepAliveUntil,
                state.npcChainHoldProbeAt + std::chrono::milliseconds(150));
            Wake();
            return;
        }

        LogNPCChainProbe(actor, state, "hold-160ms");
        state.npcChainHoldProbeStage = 0;
    }

    void HeelFixManager::LogStandingContactProbe(RE::Actor* actor, ActorState& state)
    {
        state.contactProbePending = false;

        if (!actor || state.phase != FurniturePhase::kSeated ||
            (state.stableMode != StablePoseMode::kStandingLean &&
             state.stableMode != StablePoseMode::kStandingWork) ||
            !state.hasBasePose) {
            state.contactProbeReason.clear();
            state.contactAwaitingPropagation = false;
            return;
        }

        const PoseSnapshot live = CapturePose(actor);

        auto distancePoints = [](const PosePoint& a, const PosePoint& b) -> float {
            if (!a.valid || !b.valid) {
                return 0.0f;
            }
            const float dx = a.x - b.x;
            const float dy = a.y - b.y;
            const float dz = a.z - b.z;
            return std::sqrt(dx * dx + dy * dy + dz * dz);
        };

        auto delta = [](const PosePoint& current, const PosePoint& target) -> PosePoint {
            if (!current.valid || !target.valid) {
                return {};
            }
            return {
                current.x - target.x,
                current.y - target.y,
                current.z - target.z,
                true
            };
        };

        const auto leftDelta = delta(live.leftHand, state.basePose.leftHand);
        const auto rightDelta = delta(live.rightHand, state.basePose.rightHand);
        const float leftDistance = distancePoints(live.leftHand, state.basePose.leftHand);
        const float rightDistance = distancePoints(live.rightHand, state.basePose.rightHand);

        auto leftSurface = ProbeSurfaceBelowHand(actor, live.leftHand);
        auto rightSurface = ProbeSurfaceBelowHand(actor, live.rightHand);
        if (leftSurface.valid && rightSurface.valid &&
            std::abs(leftSurface.surfaceZ - rightSurface.surfaceZ) > config_.standingSurfaceMaxPairHeightDelta) {
            
            if (leftSurface.drop <= rightSurface.drop) {
                rightSurface.valid = false;
            } else {
                leftSurface.valid = false;
            }
        }

        float meanLiveZ = 0.0f;
        std::uint32_t liveCount = 0;
        if (live.leftHand.valid) {
            meanLiveZ += live.leftHand.z;
            ++liveCount;
        }
        if (live.rightHand.valid) {
            meanLiveZ += live.rightHand.z;
            ++liveCount;
        }
        if (liveCount > 0) {
            meanLiveZ /= static_cast<float>(liveCount);
        }

        const bool useSurface = leftSurface.valid || rightSurface.valid;
        float meanDZ = 0.0f;
        float meanDistance = 0.0f;
        std::uint32_t count = 0;
        if (useSurface) {
            if (leftSurface.valid && live.leftHand.valid) {
                meanDZ += live.leftHand.z - leftSurface.targetZ;
                meanDistance += std::abs(live.leftHand.z - leftSurface.targetZ);
                ++count;
            }
            if (rightSurface.valid && live.rightHand.valid) {
                meanDZ += live.rightHand.z - rightSurface.targetZ;
                meanDistance += std::abs(live.rightHand.z - rightSurface.targetZ);
                ++count;
            }
        } else {
            if (leftDelta.valid) {
                meanDZ += leftDelta.z;
                meanDistance += leftDistance;
                ++count;
            }
            if (rightDelta.valid) {
                meanDZ += rightDelta.z;
                meanDistance += rightDistance;
                ++count;
            }
        }
        if (count > 0) {
            meanDZ /= static_cast<float>(count);
            meanDistance /= static_cast<float>(count);
        }

        state.contactLastMeanDZ = meanDZ;
        state.contactLastMeanDistance = meanDistance;

        const bool shouldLog = config_.debugLog && config_.enablePoseProbe &&
            (!config_.poseProbePlayerOnly || actor->IsPlayerRef());
        if (shouldLog) {
            spdlog::debug(
                "StandingContactProbe {:08X} [{}]: mode={} heel={:.3f} root={:.3f} spineSolve={:.3f} iter={} source={} "
                "L target=({:.3f},{:.3f},{:.3f}) live=({:.3f},{:.3f},{:.3f}) delta=({:.3f},{:.3f},{:.3f}) dist={:.3f} valid={} | "
                "R target=({:.3f},{:.3f},{:.3f}) live=({:.3f},{:.3f},{:.3f}) delta=({:.3f},{:.3f},{:.3f}) dist={:.3f} valid={} | "
                "meanDZ={:.3f} meanDist={:.3f}",
                state.formID,
                state.contactProbeReason,
                StableModeName(state.stableMode),
                state.heelHeight,
                state.solved.root,
                state.solved.spine,
                state.contactSolveIteration,
                useSurface ? "surface" : "animation",
                state.basePose.leftHand.x, state.basePose.leftHand.y, state.basePose.leftHand.z,
                live.leftHand.x, live.leftHand.y, live.leftHand.z,
                leftDelta.x, leftDelta.y, leftDelta.z,
                leftDistance,
                leftDelta.valid,
                state.basePose.rightHand.x, state.basePose.rightHand.y, state.basePose.rightHand.z,
                live.rightHand.x, live.rightHand.y, live.rightHand.z,
                rightDelta.x, rightDelta.y, rightDelta.z,
                rightDistance,
                rightDelta.valid,
                meanDZ,
                meanDistance);
            spdlog::debug(
                "StandingSurfaceProbe {:08X}: L hit={} surfaceZ={:.3f} targetZ={:.3f} drop={:.3f} normalZ={:.3f} | "
                "R hit={} surfaceZ={:.3f} targetZ={:.3f} drop={:.3f} normalZ={:.3f}",
                state.formID,
                leftSurface.valid, leftSurface.surfaceZ, leftSurface.targetZ, leftSurface.drop, leftSurface.normalZ,
                rightSurface.valid, rightSurface.surfaceZ, rightSurface.targetZ, rightSurface.drop, rightSurface.normalZ);
        }

        if (config_.enableStandingHeightCompensation &&
            !config_.enableStandingLeanWaistCompensation &&
            state.formID == 0x00000014 &&
            state.stableMode == StablePoseMode::kStandingLean &&
            !state.standingHeightNormalizeApplied && liveCount > 0) {
            const auto now = Clock::now();

            auto meanHandZ = [](const PoseSnapshot& pose, std::uint32_t& outCount) -> float {
                float z = 0.0f;
                outCount = 0;
                if (pose.leftHand.valid) {
                    z += pose.leftHand.z;
                    ++outCount;
                }
                if (pose.rightHand.valid) {
                    z += pose.rightHand.z;
                    ++outCount;
                }
                return outCount > 0 ? z / static_cast<float>(outCount) : 0.0f;
            };
            auto meanFootZ = [](const PoseSnapshot& pose, std::uint32_t& outCount) -> float {
                float z = 0.0f;
                outCount = 0;
                if (pose.left.ankle.valid) {
                    z += pose.left.ankle.z;
                    ++outCount;
                }
                if (pose.right.ankle.valid) {
                    z += pose.right.ankle.z;
                    ++outCount;
                }
                return outCount > 0 ? z / static_cast<float>(outCount) : 0.0f;
            };
            auto scheduleHeightProbe = [&]() {
                state.contactProbePending = true;
                state.contactProbeAt = Clock::now() +
                    std::chrono::milliseconds(config_.standingHeightNormalizeDelayMs);
                state.keepAliveUntil = std::max(
                    state.keepAliveUntil,
                    state.contactProbeAt + std::chrono::milliseconds(450));
                Wake();
            };

            std::uint32_t rawHandCount = 0;
            std::uint32_t rawFootCount = 0;
            const float rawHandMeanZ = meanHandZ(state.basePose, rawHandCount);
            const float rawFootMeanZ = meanFootZ(state.basePose, rawFootCount);
            const float liveHandMeanZ = meanLiveZ;

            if (state.standingHeightStageStartedAt == TimePoint{}) {
                state.standingHeightStageStartedAt = now;
            }

            const float quietDelta = state.standingHeightHasLastMeanHandZ ?
                std::abs(liveHandMeanZ - state.standingHeightLastMeanHandZ) :
                std::numeric_limits<float>::max();
            if (state.standingHeightHasLastMeanHandZ &&
                quietDelta <= config_.standingHeightQuietEpsilon) {
                ++state.standingHeightQuietCount;
            } else {
                state.standingHeightQuietCount = 0;
            }
            state.standingHeightLastMeanHandZ = liveHandMeanZ;
            state.standingHeightHasLastMeanHandZ = true;

            const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                now - state.standingHeightStageStartedAt).count();
            const bool timedOut = elapsedMs >= static_cast<std::int64_t>(config_.standingHeightSettleTimeoutMs);

            if (state.standingHeightStage == 0) {
                float actualRootLocal = 0.0f;
                float expectedRootLocal = 0.0f;
                float rootDelta = 0.0f;
                bool hasRootNode = false;
                bool hasInternal = false;
                bool hasOurs = false;

                if (niTransform_ && actor->Get3D()) {
                    auto* rootNode = actor->Get3D()->GetObjectByName(RE::BSFixedString(kRootNode));
                    hasRootNode = rootNode != nullptr;
                    const auto female = IsFemale(actor);
                    hasInternal = niTransform_->HasNodeTransformPosition(
                        actor, false, female, kRootNode, kRaceMenuInternalKey);
                    hasOurs = niTransform_->HasNodeTransformPosition(
                        actor, false, female, kRootNode, kOurKey);
                    const float internal = hasInternal ?
                        niTransform_->GetNodeTransformPosition(
                            actor, false, female, kRootNode, kRaceMenuInternalKey).z : 0.0f;
                    const float ours = hasOurs ?
                        niTransform_->GetNodeTransformPosition(
                            actor, false, female, kRootNode, kOurKey).z : 0.0f;
                    expectedRootLocal = internal + ours;
                    if (rootNode) {
                        actualRootLocal = rootNode->local.translate.z;
                        rootDelta = actualRootLocal - expectedRootLocal;
                    }
                }

                const bool rootKeySatisfied = hasOurs || std::abs(state.solved.root) <= kEpsilon;
                const bool rootApplied = hasRootNode && hasInternal && rootKeySatisfied &&
                    std::abs(rootDelta) <= config_.standingHeightRootPropagationTolerance;
                const bool quiet = state.standingHeightQuietCount >= config_.standingHeightQuietSamples;

                if (config_.debugLog) {
                    spdlog::debug(
                        "StandingHeightSettle {:08X} [{}]: phase=root elapsed={}ms rootApplied={} rootLocal={:.3f} expectedRootLocal={:.3f} rootDelta={:.3f} rootTol={:.3f} keys=internal:{} ours:{} handMean={:.3f} quietDelta={:.3f} quiet={}/{} timeout={}",
                        state.formID,
                        state.contactProbeReason,
                        elapsedMs,
                        rootApplied,
                        actualRootLocal,
                        expectedRootLocal,
                        rootDelta,
                        config_.standingHeightRootPropagationTolerance,
                        hasInternal,
                        hasOurs,
                        liveHandMeanZ,
                        state.standingHeightHasLastMeanHandZ ? quietDelta : 0.0f,
                        state.standingHeightQuietCount,
                        config_.standingHeightQuietSamples,
                        timedOut);
                }

                if ((!rootApplied || !quiet) && !timedOut) {
                    scheduleHeightProbe();
                    return;
                }

                if (timedOut && !rootApplied) {
                    state.standingHeightNormalizeApplied = true;
                    if (config_.debugLog) {
                        spdlog::debug(
                            "StandingHeightSolve {:08X}: abort live-root timeout rootLocal={:.3f} expectedRootLocal={:.3f} delta={:.3f} keys=internal:{} ours:{}",
                            state.formID,
                            actualRootLocal,
                            expectedRootLocal,
                            rootDelta,
                            hasInternal,
                            hasOurs);
                    }
                    state.contactProbeReason.clear();
                    return;
                }

                if (rawHandCount == 0 || rawFootCount == 0) {
                    state.standingHeightNormalizeApplied = true;
                    if (config_.debugLog) {
                        spdlog::debug(
                            "StandingHeightDiag {:08X}: abort missing raw hand/foot anchors handCount={} footCount={}",
                            state.formID, rawHandCount, rawFootCount);
                    }
                    state.contactProbeReason.clear();
                    return;
                }

                const float effectiveScale = std::abs(state.heelParentWorldScale) > kEpsilon ?
                    std::abs(state.heelParentWorldScale) : 1.0f;
                const float referenceScale = config_.standingHeightReferenceScale;
                const float rawSpan = rawHandMeanZ - rawFootMeanZ;
                const float canonicalSpan = rawSpan * (referenceScale / effectiveScale);
                const float statureDelta = std::abs(effectiveScale - referenceScale) >
                    config_.standingHeightScaleDeadband ? rawSpan - canonicalSpan : 0.0f;
                const float observedLift = liveHandMeanZ - rawHandMeanZ;

                state.standingHeightRawHandMeanZ = rawHandMeanZ;
                state.standingHeightRawFootMeanZ = rawFootMeanZ;
                state.standingHeightRawSpan = rawSpan;
                state.standingHeightCanonicalSpan = canonicalSpan;
                state.standingHeightStatureDelta = statureDelta;
                state.standingHeightObservedLift = observedLift;
                state.solved.standingHeightMeasuredDZ = observedLift;
                state.solved.standingHeightStatureDelta = statureDelta;

                if (statureDelta <= 0.0f) {
                    state.standingHeightRequiredDrop = 0.0f;
                    state.solved.standingHeightRequiredDrop = 0.0f;
                    state.solved.spine = 0.0f;
                    state.solved.standingHeightSpineDelta = 0.0f;
                    state.standingHeightNormalizeApplied = true;
                    if (config_.debugLog) {
                        spdlog::debug(
                            "StandingHeightSkip {:08X}: reason=at-or-below-reference scale={:.4f} reference={:.4f} rawSpan={:.3f} canonicalSpan={:.3f} statureDelta={:.3f} observedDZ={:.3f} policy=tall-only-downward",
                            state.formID,
                            effectiveScale,
                            referenceScale,
                            rawSpan,
                            canonicalSpan,
                            statureDelta,
                            observedLift);
                    }
                    state.contactProbeReason.clear();
                    return;
                }

                const float downwardError = std::clamp(
                    observedLift + statureDelta,
                    0.0f,
                    config_.standingHeightMaxDrop);
                state.standingHeightRequiredDrop = downwardError;
                state.solved.standingHeightRequiredDrop = downwardError;

                if (config_.debugLog) {
                    spdlog::debug(
                        "StandingHeightDiag {:08X} [{}]: rootApplied={} rootLocal={:.3f} expectedRootLocal={:.3f} scale={:.4f} reference={:.4f} rawHandZ={:.3f} rawFootZ={:.3f} rawSpan={:.3f} canonicalSpan={:.3f} statureDelta={:.3f} targetDZ={:.3f} liveHandZ={:.3f} observedDZ={:.3f} downwardError={:.3f} maxDrop={:.3f} policy=tall-only-downward",
                        state.formID,
                        timedOut ? "timeout" : "stable",
                        rootApplied,
                        actualRootLocal,
                        expectedRootLocal,
                        effectiveScale,
                        referenceScale,
                        rawHandMeanZ,
                        rawFootMeanZ,
                        rawSpan,
                        canonicalSpan,
                        statureDelta,
                        -statureDelta,
                        liveHandMeanZ,
                        observedLift,
                        downwardError,
                        config_.standingHeightMaxDrop);
                }

                if (downwardError <= config_.standingHeightNormalizeDeadband) {
                    state.standingHeightNormalizeApplied = true;
                    state.solved.standingHeightSpineDelta = state.solved.spine;
                    if (config_.debugLog) {
                        const float actualDZ = liveHandMeanZ - rawHandMeanZ;
                        const float targetDZ = -statureDelta;
                        spdlog::debug(
                            "StandingHeightVerify {:08X}: no-op targetDZ={:.3f} actualDZ={:.3f} residual={:.3f} finalSpine={:.3f} policy=tall-only-downward",
                            state.formID,
                            targetDZ,
                            actualDZ,
                            actualDZ - targetDZ,
                            state.solved.spine);
                    }
                    state.contactProbeReason.clear();
                    return;
                }

                const float maxHeightSpine = std::min(
                    config_.standingHeightMaxSpineDeltaDeg,
                    config_.standingLeanMaxSpineDeltaDeg);
                const float previousSpine = std::max(0.0f, state.solved.spine);

                constexpr float kMinAdaptiveCalibrationStepDeg = 1.5f;
                constexpr float kCalibrationErrorFraction = 0.5f;
                const float maxConfiguredProbe = std::max(0.0f, config_.standingHeightCalibrationStepDeg);
                const float minAdaptiveProbe = std::min(kMinAdaptiveCalibrationStepDeg, maxConfiguredProbe);
                const float adaptiveProbeMagnitude = maxConfiguredProbe > 0.0f ? std::clamp(
                    downwardError * kCalibrationErrorFraction,
                    minAdaptiveProbe,
                    maxConfiguredProbe) : 0.0f;
                const float availableMagnitude = std::max(0.0f, maxHeightSpine - previousSpine);
                const float calibrationStep = std::clamp(
                    adaptiveProbeMagnitude,
                    0.0f,
                    availableMagnitude);

                if (std::abs(calibrationStep) <= 0.01f) {
                    state.standingHeightNormalizeApplied = true;
                    state.contactProbeReason.clear();
                    return;
                }

                state.standingHeightCalibrationStartMeanZ = liveHandMeanZ;
                state.standingHeightCalibrationStepDeg = calibrationStep;
                state.standingHeightStage = 1;
                state.standingHeightStageStartedAt = now;
                state.standingHeightHasLastMeanHandZ = false;
                state.standingHeightQuietCount = 0;
                state.solved.spine = previousSpine + calibrationStep;

                if (config_.debugLog) {
                    spdlog::debug(
                        "StandingHeightCalibrate {:08X}: begin downwardError={:.3f} adaptiveProbe={:.3f} probeStep={:.3f} spine={:.3f}->{:.3f} baselineHandZ={:.3f} policy=tall-only-downward",
                        state.formID,
                        downwardError,
                        adaptiveProbeMagnitude,
                        calibrationStep,
                        previousSpine,
                        state.solved.spine,
                        liveHandMeanZ);
                }

                scheduleHeightProbe();
                ApplySolvedCorrection(actor, state, "standing-height-calibration");
                return;
            }

            if (state.standingHeightStage == 1) {
                const float worldDrop = state.standingHeightCalibrationStartMeanZ - liveHandMeanZ;
                const float responsePerDeg = std::abs(state.standingHeightCalibrationStepDeg) > kEpsilon ?
                    worldDrop / state.standingHeightCalibrationStepDeg : 0.0f;
                const bool responseObserved = responsePerDeg >= config_.standingHeightMinResponsePerDeg;
                const bool quiet = state.standingHeightQuietCount >= config_.standingHeightQuietSamples;

                if (config_.debugLog) {
                    spdlog::debug(
                        "StandingHeightSettle {:08X} [{}]: phase=calibration elapsed={}ms handMean={:.3f} worldDrop={:.3f} responsePerDeg={:.3f} minResponse={:.3f} quietDelta={:.3f} quiet={}/{} timeout={}",
                        state.formID,
                        state.contactProbeReason,
                        elapsedMs,
                        liveHandMeanZ,
                        worldDrop,
                        responsePerDeg,
                        config_.standingHeightMinResponsePerDeg,
                        state.standingHeightHasLastMeanHandZ ? quietDelta : 0.0f,
                        state.standingHeightQuietCount,
                        config_.standingHeightQuietSamples,
                        timedOut);
                }

                if ((!responseObserved || !quiet) && !timedOut) {
                    scheduleHeightProbe();
                    return;
                }

                state.solved.standingHeightUnitsPerDegree = responsePerDeg;

                if (!responseObserved) {

                    const float restoreSpine =
                        state.solved.spine - state.standingHeightCalibrationStepDeg;
                    state.solved.spine = restoreSpine;
                    state.solved.standingHeightSpineDelta = restoreSpine;
                    state.standingHeightNormalizeApplied = true;
                    if (config_.debugLog) {
                        spdlog::debug(
                            "StandingHeightSolve {:08X}: abort calibration response too small worldDrop={:.3f} probeStep={:.3f} responsePerDeg={:.3f}; restoringSpine={:.3f}",
                            state.formID,
                            worldDrop,
                            state.standingHeightCalibrationStepDeg,
                            responsePerDeg,
                            restoreSpine);
                    }
                    state.contactProbeReason.clear();
                    ApplySolvedCorrection(actor, state, "standing-height-calibration-restore");
                    return;
                }

                const float currentObservedLift = liveHandMeanZ - state.standingHeightRawHandMeanZ;
                const float currentDownwardError = std::max(
                    0.0f,
                    currentObservedLift + state.standingHeightStatureDelta);
                const float extraDeg = currentDownwardError / responsePerDeg;
                const float currentSpine = std::max(0.0f, state.solved.spine);
                const float maxHeightSpine = std::min(
                    config_.standingHeightMaxSpineDeltaDeg,
                    config_.standingLeanMaxSpineDeltaDeg);
                const float finalSpine = std::clamp(
                    currentSpine + extraDeg,
                    0.0f,
                    maxHeightSpine);
                state.solved.standingHeightSpineDelta = finalSpine;

                if (config_.debugLog) {
                    spdlog::debug(
                        "StandingHeightSolve {:08X}: calibrated rawSpan={:.3f} canonicalSpan={:.3f} statureDelta={:.3f} initialObservedDZ={:.3f} initialDownwardError={:.3f} probeDrop={:.3f} unitsPerDeg={:.3f} currentObservedDZ={:.3f} currentDownwardError={:.3f} extraDeg={:.3f} spine={:.3f}->{:.3f} maxSpine={:.3f} actor={} policy=tall-only-downward",
                        state.formID,
                        state.standingHeightRawSpan,
                        state.standingHeightCanonicalSpan,
                        state.standingHeightStatureDelta,
                        state.standingHeightObservedLift,
                        state.standingHeightRequiredDrop,
                        worldDrop,
                        responsePerDeg,
                        currentObservedLift,
                        currentDownwardError,
                        extraDeg,
                        currentSpine,
                        finalSpine,
                        maxHeightSpine,
                        actor->IsPlayerRef() ? "player" : "npc");
                }

                state.standingHeightStage = 2;
                state.standingHeightStageStartedAt = now;
                state.standingHeightHasLastMeanHandZ = false;
                state.standingHeightQuietCount = 0;
                state.solved.spine = finalSpine;
                scheduleHeightProbe();
                if (std::abs(finalSpine - currentSpine) > 0.01f) {
                    ApplySolvedCorrection(actor, state, "standing-height-final");
                }
                return;
            }

            if (state.standingHeightStage == 2) {
                const bool quiet = state.standingHeightQuietCount >= config_.standingHeightQuietSamples;
                if (!quiet && !timedOut) {
                    scheduleHeightProbe();
                    return;
                }

                const float actualDZ = liveHandMeanZ - state.standingHeightRawHandMeanZ;
                const float targetDZ = -state.standingHeightStatureDelta;
                const float residual = actualDZ - targetDZ;
                state.standingHeightNormalizeApplied = true;

                if (config_.debugLog) {
                    spdlog::debug(
                        "StandingHeightVerify {:08X}: targetDZ={:.3f} actualDZ={:.3f} residual={:.3f} finalSpine={:.3f} unitsPerDeg={:.3f} quiet={} timeout={} actor={} policy=tall-only-downward",
                        state.formID,
                        targetDZ,
                        actualDZ,
                        residual,
                        state.solved.spine,
                        state.solved.standingHeightUnitsPerDegree,
                        quiet,
                        timedOut,
                        actor->IsPlayerRef() ? "player" : "npc");
                }

                state.contactProbeReason.clear();
                return;
            }
        }

        if (state.contactAwaitingPropagation && liveCount > 0) {
            const float observedMove = std::abs(meanLiveZ - state.contactPropagationReferenceMeanZ);
            if (observedMove < config_.standingContactMinObservedMove) {
                ++state.contactPropagationWaits;
                if (state.contactPropagationWaits <= config_.standingContactMaxPropagationWaits) {
                    if (shouldLog) {
                        spdlog::debug(
                            "StandingContactSolve {:08X}: WAIT propagation waits={} observedMove={:.3f} min={:.3f} spine={:.3f}",
                            state.formID,
                            state.contactPropagationWaits,
                            observedMove,
                            config_.standingContactMinObservedMove,
                            state.solved.spine);
                    }
                    state.contactProbePending = true;
                    state.contactProbeAt = Clock::now() +
                        std::chrono::milliseconds(config_.standingContactPropagationRetryMs);
                    state.keepAliveUntil = std::max(
                        state.keepAliveUntil,
                        state.contactProbeAt + std::chrono::milliseconds(350));
                    Wake();
                    return;
                }

                if (shouldLog) {
                    spdlog::debug(
                        "StandingContactSolve {:08X}: propagation-timeout waits={} observedMove={:.3f}; restoring best spine={:.3f}",
                        state.formID,
                        state.contactPropagationWaits,
                        observedMove,
                        state.contactBestValid ? state.contactBestSpine : 0.0f);
                }
                state.contactAwaitingPropagation = false;
                state.contactSolveIteration = config_.standingContactMaxIterations;
                if (state.contactBestValid && std::abs(state.solved.spine - state.contactBestSpine) > 0.01f) {
                    state.solved.spine = state.contactBestSpine;
                    ApplySolvedCorrection(actor, state, "contact-propagation-timeout-restore");
                }
                state.contactProbeReason.clear();
                return;
            }

            if (shouldLog) {
                spdlog::debug(
                    "StandingContactSolve {:08X}: propagation-observed move={:.3f} after waits={} spine={:.3f}",
                    state.formID,
                    observedMove,
                    state.contactPropagationWaits,
                    state.solved.spine);
            }
            state.contactAwaitingPropagation = false;
            state.contactPropagationWaits = 0;
        }

        if (count > 0) {
            const float absError = std::abs(meanDZ);
            if (!state.contactBestValid || absError < state.contactBestAbsError) {
                state.contactBestValid = true;
                state.contactBestAbsError = absError;
                state.contactBestSpine = state.solved.spine;
            }
        }

        if (config_.enableStandingContactSolver &&
            state.stableMode == StablePoseMode::kStandingLean &&
            count > 0 &&
            state.contactSolveIteration < config_.standingContactMaxIterations &&
            std::abs(meanDZ) > config_.standingContactDeadband) {

            const float rawStep = meanDZ * config_.standingContactGainDegPerUnit;
            const float step = std::clamp(
                rawStep,
                -config_.standingContactMaxStepDeg,
                config_.standingContactMaxStepDeg);
            const float previousSpine = state.solved.spine;
            const float nextSpine = std::clamp(
                previousSpine + step,
                0.0f,
                config_.standingLeanMaxSpineDeltaDeg);

            if (std::abs(nextSpine - previousSpine) > 0.01f) {
                ++state.contactSolveIteration;
                state.solved.spine = nextSpine;
                state.contactAwaitingPropagation = liveCount > 0;
                state.contactPropagationReferenceMeanZ = meanLiveZ;
                state.contactPropagationWaits = 0;

                if (shouldLog) {
                    spdlog::debug(
                        "StandingContactSolve {:08X}: iter={} source={} meanDZ={:.3f} step={:.3f} spine {:.3f}->{:.3f} deadband={:.3f}",
                        state.formID,
                        state.contactSolveIteration,
                        useSurface ? "surface" : "animation",
                        meanDZ,
                        step,
                        previousSpine,
                        nextSpine,
                        config_.standingContactDeadband);
                }

                state.contactProbeReason.clear();
                ApplySolvedCorrection(actor, state, "standing-contact-feedback");
                return;
            }
        }

        if (shouldLog && config_.enableStandingContactSolver &&
            state.stableMode == StablePoseMode::kStandingLean) {
            const char* status = std::abs(meanDZ) <= config_.standingContactDeadband ?
                "converged" :
                (state.contactSolveIteration >= config_.standingContactMaxIterations ? "max-iterations" : "clamped");
            spdlog::debug(
                "StandingContactSolve {:08X}: {} source={} iter={} meanDZ={:.3f} meanDist={:.3f} spine={:.3f} bestSpine={:.3f} bestAbs={:.3f}",
                state.formID,
                status,
                useSurface ? "surface" : "animation",
                state.contactSolveIteration,
                meanDZ,
                meanDistance,
                state.solved.spine,
                state.contactBestValid ? state.contactBestSpine : state.solved.spine,
                state.contactBestValid ? state.contactBestAbsError : std::abs(meanDZ));
        }

        if (state.contactSolveIteration >= config_.standingContactMaxIterations &&
            state.contactBestValid &&
            std::abs(meanDZ) > state.contactBestAbsError + config_.standingContactDeadband &&
            std::abs(state.solved.spine - state.contactBestSpine) > 0.01f) {
            state.solved.spine = state.contactBestSpine;
            ApplySolvedCorrection(actor, state, "standing-contact-best-restore");
        }

        state.contactProbeReason.clear();
    }

    std::optional<std::uint32_t> HeelFixManager::ReadRawActorState1Word(RE::Actor* actor) const
    {
        if (!actor) {
            return std::nullopt;
        }

        const auto* actorState = actor->AsActorState();
        if (!actorState) {
            return std::nullopt;
        }

        std::uint32_t word = 0;
        static_assert(sizeof(actorState->actorState1) == sizeof(word));
        std::memcpy(&word, std::addressof(actorState->actorState1), sizeof(word));
        return word;
    }

    std::optional<std::uint32_t> HeelFixManager::ReadRawSitSleepState(RE::Actor* actor) const
    {
        if (!actor) {
            return std::nullopt;
        }

        const auto* actorState = actor->AsActorState();
        if (!actorState) {
            return std::nullopt;
        }

        return static_cast<std::uint32_t>(actorState->actorState1.sitSleepState);
    }

    void HeelFixManager::LogParityProbe(RE::Actor* actor, const ActorState& state, std::string_view reason) const
    {
        if (!config_.debugLog || !actor || !actor->IsPlayerRef()) {
            return;
        }

        const bool occupied = static_cast<bool>(actor->GetOccupiedFurniture());
        bool animationDriven = false;
        bool riding = false;
        const bool gotAnimationDriven = actor->GetGraphVariableBool(RE::BSFixedString("bAnimationDriven"), animationDriven);
        const bool gotRiding = actor->GetGraphVariableBool(RE::BSFixedString("bIsRiding"), riding);

        const auto rawStateWord = ReadRawActorState1Word(actor);
        const auto rawSitSleep = ReadRawSitSleepState(actor);
        if (rawSitSleep && rawStateWord) {
            const auto bits14To17 = (*rawStateWord >> 14) & 0xFu;
            spdlog::debug(
                "ParityProbe {:08X} [{}]: phase={} occupied={} actorState1=0x{:08X} rawSitSleep={} bits14_17={} correction={} heel={:.3f} MTStateCount={} bAnimationDriven={}({}) bIsRiding={}({})",
                state.formID,
                reason,
                PhaseName(state.phase),
                occupied,
                *rawStateWord,
                *rawSitSleep,
                bits14To17,
                state.correctionApplied,
                state.heelHeight,
                state.mtStateCount,
                animationDriven,
                gotAnimationDriven,
                riding,
                gotRiding);
        } else {
            spdlog::debug(
                "ParityProbe {:08X} [{}]: phase={} occupied={} rawSitSleep=unavailable correction={} heel={:.3f} MTStateCount={} bAnimationDriven={}({}) bIsRiding={}({})",
                state.formID,
                reason,
                PhaseName(state.phase),
                occupied,
                state.correctionApplied,
                state.heelHeight,
                state.mtStateCount,
                animationDriven,
                gotAnimationDriven,
                riding,
                gotRiding);
        }
        LogVisualRoot(actor, state, std::string("probe-") + std::string(reason));
        LogCameraProbe(actor, state, reason);
    }

    void HeelFixManager::LogSneakProbe(RE::Actor* actor, const ActorState& state, std::string_view reason) const
    {
        if (!config_.debugLog || !config_.enableSneakProbe || !actor || !actor->IsPlayerRef()) {
            return;
        }

        const auto* actorState = actor->AsActorState();
        const bool apiSneaking = actor->IsSneaking();
        const bool rawSneaking = actorState && actorState->IsSneaking();
        const bool swimming = actorState && actorState->IsSwimming();
        const bool mounted = actor->IsOnMount();
        const bool moving = actor->IsMoving();
        const bool running = actor->IsRunning();
        const bool occupied = static_cast<bool>(actor->GetOccupiedFurniture());
        const auto rawSit = ReadRawSitSleepState(actor).value_or(0);
        const auto rawWord = ReadRawActorState1Word(actor).value_or(0);

        const PoseSnapshot pose = CapturePose(actor);
        auto* skeleton = actor->Get3D();
        RE::NiAVObject* rootNode = skeleton ? skeleton->GetObjectByName(RE::BSFixedString(kRootNode)) : nullptr;
        RE::NiAVObject* headNode = skeleton ? skeleton->GetObjectByName(RE::BSFixedString(kNpcHeadNode)) : nullptr;

        const bool rootValid = rootNode != nullptr;
        const bool headValid = headNode != nullptr;
        const float rootLocalZ = rootValid ? rootNode->local.translate.z : 0.0f;
        const float rootWorldZ = rootValid ? rootNode->world.translate.z : 0.0f;
        const float rootParentScale = rootValid && rootNode->parent ? rootNode->parent->world.scale : 1.0f;
        const float headZ = headValid ? headNode->world.translate.z : 0.0f;

        const auto female = IsFemale(actor);
        bool hasInternal = false;
        bool hasOurs = false;
        float internalZ = 0.0f;
        float oursZ = 0.0f;
        if (niTransform_) {
            hasInternal = niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kRaceMenuInternalKey);
            hasOurs = niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kOurKey);
            if (hasInternal) {
                internalZ = niTransform_->GetNodeTransformPosition(actor, false, female, kRootNode, kRaceMenuInternalKey).z;
            }
            if (hasOurs) {
                oursZ = niTransform_->GetNodeTransformPosition(actor, false, female, kRootNode, kOurKey).z;
            }
        }

        spdlog::debug(
            "SneakProbe {:08X} [{}]: apiSneak={} rawStateSneak={} moving={} running={} swimming={} mounted={} occupied={} sitState={} actorState1=0x{:08X} phase={} heel={:.3f} rootValid={} rootLocalZ={:.3f} rootWorldZ={:.3f} rootParentScale={:.4f} internal={}({:.3f}) ours={}({:.3f}) poseValid={}",
            state.formID,
            reason,
            apiSneaking,
            rawSneaking,
            moving,
            running,
            swimming,
            mounted,
            occupied,
            rawSit,
            rawWord,
            PhaseName(state.phase),
            state.heelHeight,
            rootValid,
            rootLocalZ,
            rootWorldZ,
            rootParentScale,
            hasInternal,
            internalZ,
            hasOurs,
            oursZ,
            pose.valid);

        const float meanFootZ = pose.left.ankle.valid && pose.right.ankle.valid ?
            0.5f * (pose.left.ankle.z + pose.right.ankle.z) :
            (pose.left.ankle.valid ? pose.left.ankle.z : (pose.right.ankle.valid ? pose.right.ankle.z : 0.0f));
        spdlog::debug(
            "SneakPose {:08X} [{}]: pelvisZ={:.3f} torsoZ={:.3f} headZ={:.3f} headValid={} meanFootZ={:.3f} torsoFromVertical={:.3f} torsoLength={:.3f} footSeparation={:.3f}",
            state.formID,
            reason,
            pose.pelvis.z,
            pose.torsoEnd.z,
            headZ,
            headValid,
            meanFootZ,
            pose.torsoFromVerticalDeg,
            pose.torsoLength,
            pose.footSeparation);

        auto logLeg = [&](const char* side, const LegPose& leg) {
            if (!leg.valid) {
                spdlog::debug("SneakLeg {:08X} [{}] {}: valid=false", state.formID, reason, side);
                return;
            }
            spdlog::debug(
                "SneakLeg {:08X} [{}] {}: hip=({:.3f},{:.3f},{:.3f}) knee=({:.3f},{:.3f},{:.3f}) foot=({:.3f},{:.3f},{:.3f}) thighFromDown={:.3f} kneeFlex={:.3f} calfFromDown={:.3f} footRelPelvisZ={:.3f} upper={:.3f} lower={:.3f}",
                state.formID,
                reason,
                side,
                leg.hip.x, leg.hip.y, leg.hip.z,
                leg.knee.x, leg.knee.y, leg.knee.z,
                leg.ankle.x, leg.ankle.y, leg.ankle.z,
                leg.thighFromDownDeg,
                leg.kneeFlexDeg,
                leg.calfFromDownDeg,
                leg.footRelativePelvisZ,
                leg.upperLength,
                leg.lowerLength);
        };
        logLeg("L", pose.left);
        logLeg("R", pose.right);

        if (state.sneakStandingReferenceValid && pose.valid) {
            const auto& ref = state.sneakStandingReference;
            const float pelvisDZ = pose.pelvis.valid && ref.pelvis.valid ? pose.pelvis.z - ref.pelvis.z : 0.0f;
            const float torsoDZ = pose.torsoEnd.valid && ref.torsoEnd.valid ? pose.torsoEnd.z - ref.torsoEnd.z : 0.0f;
            const float leftFootDZ = pose.left.ankle.valid && ref.left.ankle.valid ? pose.left.ankle.z - ref.left.ankle.z : 0.0f;
            const float rightFootDZ = pose.right.ankle.valid && ref.right.ankle.valid ? pose.right.ankle.z - ref.right.ankle.z : 0.0f;
            const float leftThighDelta = pose.left.valid && ref.left.valid ? pose.left.thighFromDownDeg - ref.left.thighFromDownDeg : 0.0f;
            const float rightThighDelta = pose.right.valid && ref.right.valid ? pose.right.thighFromDownDeg - ref.right.thighFromDownDeg : 0.0f;
            const float leftKneeDelta = pose.left.valid && ref.left.valid ? pose.left.kneeFlexDeg - ref.left.kneeFlexDeg : 0.0f;
            const float rightKneeDelta = pose.right.valid && ref.right.valid ? pose.right.kneeFlexDeg - ref.right.kneeFlexDeg : 0.0f;
            const float leftFootRelDelta = pose.left.valid && ref.left.valid ? pose.left.footRelativePelvisZ - ref.left.footRelativePelvisZ : 0.0f;
            const float rightFootRelDelta = pose.right.valid && ref.right.valid ? pose.right.footRelativePelvisZ - ref.right.footRelativePelvisZ : 0.0f;
            spdlog::debug(
                "SneakDelta {:08X} [{}] vsStanding: pelvisDZ={:.3f} torsoDZ={:.3f} LFootDZ={:.3f} RFootDZ={:.3f} LThighDelta={:.3f} RThighDelta={:.3f} LKneeDelta={:.3f} RKneeDelta={:.3f} LFootRelPelvisDelta={:.3f} RFootRelPelvisDelta={:.3f}",
                state.formID,
                reason,
                pelvisDZ,
                torsoDZ,
                leftFootDZ,
                rightFootDZ,
                leftThighDelta,
                rightThighDelta,
                leftKneeDelta,
                rightKneeDelta,
                leftFootRelDelta,
                rightFootRelDelta);
        }
    }

    void HeelFixManager::ProbeSneakState(RE::Actor* actor, ActorState& state)
    {
        if (!config_.debugLog || !config_.enableSneakProbe || !actor || !actor->IsPlayerRef()) {
            return;
        }

        const auto now = Clock::now();
        state.nextSneakProbe = now + std::chrono::milliseconds(config_.sneakProbeIntervalMs);

        if (state.phase != FurniturePhase::kNone || actor->GetOccupiedFurniture() || actor->IsOnMount()) {
            return;
        }

        const bool sneaking = actor->IsSneaking();
        const auto* actorState = actor->AsActorState();
        const bool rawSneaking = actorState && actorState->IsSneaking();

        constexpr float kSneakHeelContextEpsilon = 0.05f;
        if (!sneaking && state.sneakStandingReferenceHeelHeight >= 0.0f &&
            std::abs(state.heelHeight - state.sneakStandingReferenceHeelHeight) > kSneakHeelContextEpsilon) {
            state.sneakStandingReference = CapturePose(actor);
            state.sneakStandingReferenceValid = state.sneakStandingReference.valid;
            state.sneakStandingReferenceHeelHeight = state.heelHeight;
            spdlog::debug(
                "SneakHeelContext {:08X}: standing reference refreshed heel={:.3f} valid={}",
                state.formID,
                state.heelHeight,
                state.sneakStandingReferenceValid);
            LogSneakProbe(actor, state, "baseline-standing-heel-context");
        }

        if (!state.sneakProbeInitialized) {
            state.sneakProbeInitialized = true;
            state.sneakLastState = sneaking;
            if (!sneaking) {
                state.sneakStandingReference = CapturePose(actor);
                state.sneakStandingReferenceValid = state.sneakStandingReference.valid;
                state.sneakStandingReferenceHeelHeight = state.heelHeight;
                LogSneakProbe(actor, state, "baseline-standing");
            } else {
                spdlog::debug(
                    "SneakTransition {:08X}: initial apiSneak={} rawStateSneak={} heel={:.3f}",
                    state.formID,
                    sneaking,
                    rawSneaking,
                    state.heelHeight);
                LogSneakProbe(actor, state, "initial-sneaking");
                state.sneakSeriesPending = true;
                state.sneakSeriesStage = 0;
                state.sneakSeriesTargetState = true;
                state.sneakSeriesAt = now + std::chrono::milliseconds(50);
            }
            return;
        }

        if (sneaking != state.sneakLastState) {
            state.sneakLastState = sneaking;
            spdlog::debug(
                "SneakTransition {:08X}: {} apiSneak={} rawStateSneak={} heel={:.3f} referenceValid={}",
                state.formID,
                sneaking ? "ENTER" : "EXIT",
                sneaking,
                rawSneaking,
                state.heelHeight,
                state.sneakStandingReferenceValid);
            LogSneakProbe(actor, state, sneaking ? "enter-edge" : "exit-edge");
            state.sneakSeriesPending = true;
            state.sneakSeriesStage = 0;
            state.sneakSeriesTargetState = sneaking;
            state.sneakSeriesAt = now + std::chrono::milliseconds(50);
            return;
        }

        if (sneaking) {
            const bool moving = actor->IsMoving();
            if (!state.sneakMotionInitialized) {
                state.sneakMotionInitialized = true;
                state.sneakLastMoving = moving;
            } else if (moving != state.sneakLastMoving) {
                state.sneakLastMoving = moving;
                spdlog::debug(
                    "SneakMotion {:08X}: {} heel={:.3f}",
                    state.formID,
                    moving ? "MOVE-START" : "MOVE-STOP",
                    state.heelHeight);
                LogSneakProbe(actor, state, moving ? "sneak-move-start" : "sneak-move-stop");
            }
        } else {
            state.sneakMotionInitialized = false;
        }

        if (!sneaking && !state.sneakSeriesPending) {
            const PoseSnapshot standing = CapturePose(actor);
            if (standing.valid) {
                state.sneakStandingReference = standing;
                state.sneakStandingReferenceValid = true;
                state.sneakStandingReferenceHeelHeight = state.heelHeight;
            }
        }
    }

    void HeelFixManager::RunSneakProbeSeries(RE::Actor* actor, ActorState& state)
    {
        if (!state.sneakSeriesPending || !actor || !actor->IsPlayerRef()) {
            state.sneakSeriesPending = false;
            return;
        }

        const bool targetSneaking = state.sneakSeriesTargetState;
        const char* reason = nullptr;
        switch (state.sneakSeriesStage) {
        case 0:
            reason = targetSneaking ? "enter+50ms" : "exit+50ms";
            break;
        case 1:
            reason = targetSneaking ? "enter+150ms" : "exit+150ms";
            break;
        default:
            reason = targetSneaking ? "enter+300ms" : "exit+300ms";
            break;
        }
        LogSneakProbe(actor, state, reason);

        const auto now = Clock::now();
        if (state.sneakSeriesStage == 0) {
            state.sneakSeriesStage = 1;
            state.sneakSeriesAt = now + std::chrono::milliseconds(100);
            return;
        }
        if (state.sneakSeriesStage == 1) {
            state.sneakSeriesStage = 2;
            state.sneakSeriesAt = now + std::chrono::milliseconds(150);
            return;
        }

        if (targetSneaking) {
            const PoseSnapshot stable = CapturePose(actor);
            if (stable.valid && state.sneakStandingReferenceValid) {
                const auto& ref = state.sneakStandingReference;
                const float leftRelDelta = stable.left.valid && ref.left.valid ?
                    stable.left.footRelativePelvisZ - ref.left.footRelativePelvisZ : 0.0f;
                const float rightRelDelta = stable.right.valid && ref.right.valid ?
                    stable.right.footRelativePelvisZ - ref.right.footRelativePelvisZ : 0.0f;
                const float meanRelDelta = 0.5f * (leftRelDelta + rightRelDelta);
                const float leftKneeDelta = stable.left.valid && ref.left.valid ?
                    stable.left.kneeFlexDeg - ref.left.kneeFlexDeg : 0.0f;
                const float rightKneeDelta = stable.right.valid && ref.right.valid ?
                    stable.right.kneeFlexDeg - ref.right.kneeFlexDeg : 0.0f;
                const float heelWorldZ = state.heelHeight * state.heelParentWorldScale;
                spdlog::debug(
                    "SneakStableSignature {:08X}: heel={:.3f} referenceHeel={:.3f} parentScale={:.4f} heelWorldZ={:.3f} "
                    "LFootRelPelvisDelta={:.3f} RFootRelPelvisDelta={:.3f} meanFootRelPelvisDelta={:.3f} "
                    "LKneeDelta={:.3f} RKneeDelta={:.3f} compareKey=heel-vs-zero",
                    state.formID,
                    state.heelHeight,
                    state.sneakStandingReferenceHeelHeight,
                    state.heelParentWorldScale,
                    heelWorldZ,
                    leftRelDelta,
                    rightRelDelta,
                    meanRelDelta,
                    leftKneeDelta,
                    rightKneeDelta);
            }
        }

        state.sneakSeriesPending = false;
        state.sneakSeriesStage = 0;
        if (!targetSneaking && !actor->IsSneaking()) {
            const PoseSnapshot recovered = CapturePose(actor);
            if (recovered.valid) {
                state.sneakStandingReference = recovered;
                state.sneakStandingReferenceValid = true;
                state.sneakStandingReferenceHeelHeight = state.heelHeight;
            }
        }
    }

    HeelFixManager::PoseSnapshot HeelFixManager::CapturePose(RE::Actor* actor) const
    {
        PoseSnapshot snapshot{};
        if (!actor || !actor->Get3D()) {
            return snapshot;
        }

        auto* root = actor->Get3D();
        auto readPoint = [root](const char* name) -> PosePoint {
            if (!root) {
                return {};
            }
            auto* node = root->GetObjectByName(RE::BSFixedString(name));
            if (!node) {
                return {};
            }
            return { node->world.translate.x, node->world.translate.y, node->world.translate.z, true };
        };

        auto toVec = [](const PosePoint& p) -> Vec3 {
            return { p.x, p.y, p.z };
        };

        snapshot.pelvis = readPoint(kNpcPelvisNode);
        snapshot.leftHand = readPoint(kLeftHandNode);
        snapshot.rightHand = readPoint(kRightHandNode);
        snapshot.torsoEnd = readPoint(kNpcSpine2Node);
        if (!snapshot.torsoEnd.valid) {
            snapshot.torsoEnd = readPoint(kNpcSpine1Node);
        }
        if (!snapshot.torsoEnd.valid) {
            snapshot.torsoEnd = readPoint(kNpcSpineNode);
        }

        auto fillLeg = [&](LegPose& leg, const char* thigh, const char* calf, const char* foot) {
            leg.hip = readPoint(thigh);
            leg.knee = readPoint(calf);
            leg.ankle = readPoint(foot);
            if (!leg.hip.valid || !leg.knee.valid || !leg.ankle.valid) {
                return;
            }

            const Vec3 hip = toVec(leg.hip);
            const Vec3 knee = toVec(leg.knee);
            const Vec3 ankle = toVec(leg.ankle);
            leg.upperLength = Distance(hip, knee);
            leg.lowerLength = Distance(knee, ankle);
            leg.thighFromDownDeg = AngleDegrees(Sub(knee, hip), Vec3{ 0.0f, 0.0f, -1.0f });
            leg.calfFromDownDeg = AngleDegrees(Sub(ankle, knee), Vec3{ 0.0f, 0.0f, -1.0f });

            const float internalKneeAngle = AngleDegrees(Sub(hip, knee), Sub(ankle, knee));
            leg.kneeFlexDeg = std::clamp(180.0f - internalKneeAngle, 0.0f, 180.0f);
            if (snapshot.pelvis.valid) {
                leg.footRelativePelvisZ = leg.ankle.z - snapshot.pelvis.z;
            }
            leg.valid = true;
        };

        fillLeg(snapshot.left, kLeftThighNode, kLeftCalfNode, kLeftFootNode);
        fillLeg(snapshot.right, kRightThighNode, kRightCalfNode, kRightFootNode);

        if (snapshot.pelvis.valid && snapshot.torsoEnd.valid) {
            const Vec3 torso = Sub(toVec(snapshot.torsoEnd), toVec(snapshot.pelvis));
            snapshot.torsoLength = Length(torso);
            snapshot.torsoFromVerticalDeg = AngleDegrees(torso, Vec3{ 0.0f, 0.0f, 1.0f });
        }
        if (snapshot.left.ankle.valid && snapshot.right.ankle.valid) {
            snapshot.footSeparation = Distance(toVec(snapshot.left.ankle), toVec(snapshot.right.ankle));
        }

        snapshot.likelyLying = snapshot.pelvis.valid && snapshot.torsoEnd.valid &&
            snapshot.torsoFromVerticalDeg >= 55.0f;
        snapshot.valid = snapshot.pelvis.valid && (snapshot.left.valid || snapshot.right.valid);
        return snapshot;
    }

    HeelFixManager::StablePoseMode HeelFixManager::ClassifySittingPose(const PoseSnapshot& pose) const
    {
        if (!config_.enableStandingLeanSolver || !pose.valid || pose.likelyLying) {
            return StablePoseMode::kSitting;
        }

        float thighSum = 0.0f;
        float kneeSum = 0.0f;
        std::uint32_t count = 0;
        auto addLeg = [&](const LegPose& leg) {
            if (!leg.valid) {
                return;
            }
            thighSum += leg.thighFromDownDeg;
            kneeSum += leg.kneeFlexDeg;
            ++count;
        };
        addLeg(pose.left);
        addLeg(pose.right);

        if (count == 0) {
            return StablePoseMode::kSitting;
        }

        const float avgThigh = thighSum / static_cast<float>(count);
        const float avgKnee = kneeSum / static_cast<float>(count);
        const bool standingLegs =
            avgThigh <= config_.standingLeanMaxThighFromDownDeg &&
            avgKnee <= config_.standingLeanMaxKneeFlexDeg;
        if (!standingLegs) {
            return StablePoseMode::kSitting;
        }

        const bool leaningTorso =
            pose.torsoLength > kEpsilon &&
            pose.torsoFromVerticalDeg >= config_.standingLeanMinTorsoFromVerticalDeg &&
            pose.torsoFromVerticalDeg <= config_.standingLeanMaxTorsoFromVerticalDeg;
        return leaningTorso ? StablePoseMode::kStandingLean : StablePoseMode::kStandingWork;
    }

    void HeelFixManager::LogPoseProbe(RE::Actor* actor, ActorState& state, std::string_view stage, bool storeAsBase)
    {
        if (!actor) {
            return;
        }

        const PoseSnapshot pose = CapturePose(actor);
        if (storeAsBase) {
            state.basePose = pose;
            state.hasBasePose = pose.valid;
        }

        if (!config_.enablePoseProbe || !config_.debugLog) {
            return;
        }
        if (config_.poseProbePlayerOnly && !actor->IsPlayerRef()) {
            return;
        }

        const auto rawSit = ReadRawSitSleepState(actor).value_or(0);
        const auto classifiedPose = pose.likelyLying ? StablePoseMode::kSleeping : ClassifySittingPose(pose);
        const char* poseType = classifiedPose == StablePoseMode::kSleeping ? "lying-candidate" :
            (classifiedPose == StablePoseMode::kStandingLean ? "standing-lean-candidate" :
            (classifiedPose == StablePoseMode::kStandingWork ? "standing-work-candidate" : "seated-candidate"));
        std::string furnitureName;
        if (state.furnitureRefID != 0) {
            if (auto* furniture = RE::TESForm::LookupByID<RE::TESObjectREFR>(state.furnitureRefID)) {
                if (const char* name = furniture->GetName()) {
                    furnitureName = name;
                }
            }
        }

        spdlog::debug(
            "PoseProbe {} {:08X}: furnitureRef={:08X} furnitureBase={:08X} name='{}' sitState={} heel={:.3f} pose={} torsoFromVertical={:.3f} torsoLength={:.3f} footSeparation={:.3f} valid={}",
            stage,
            state.formID,
            state.furnitureRefID,
            state.furnitureBaseID,
            furnitureName,
            rawSit,
            state.heelHeight,
            poseType,
            pose.torsoFromVerticalDeg,
            pose.torsoLength,
            pose.footSeparation,
            pose.valid);

        spdlog::debug(
            "PoseProbe {} Hands: L=({:.3f},{:.3f},{:.3f}) valid={} | R=({:.3f},{:.3f},{:.3f}) valid={}",
            stage,
            pose.leftHand.x, pose.leftHand.y, pose.leftHand.z, pose.leftHand.valid,
            pose.rightHand.x, pose.rightHand.y, pose.rightHand.z, pose.rightHand.valid);

        auto logLeg = [&](const char* side, const LegPose& leg) {
            if (!leg.valid) {
                spdlog::debug("PoseProbe {} {}: missing required thigh/calf/foot nodes", stage, side);
                return;
            }
            spdlog::debug(
                "PoseProbe {} {}: hip=({:.3f},{:.3f},{:.3f}) knee=({:.3f},{:.3f},{:.3f}) foot=({:.3f},{:.3f},{:.3f}) upper={:.3f} lower={:.3f} thighFromDown={:.3f} kneeFlex={:.3f} calfFromDown={:.3f} footRelPelvisZ={:.3f}",
                stage,
                side,
                leg.hip.x, leg.hip.y, leg.hip.z,
                leg.knee.x, leg.knee.y, leg.knee.z,
                leg.ankle.x, leg.ankle.y, leg.ankle.z,
                leg.upperLength,
                leg.lowerLength,
                leg.thighFromDownDeg,
                leg.kneeFlexDeg,
                leg.calfFromDownDeg,
                leg.footRelativePelvisZ);
        };

        logLeg("L", pose.left);
        logLeg("R", pose.right);
    }

    HeelFixManager::SolverResult HeelFixManager::SolvePose(
        const ActorState& state,
        const PoseSnapshot& pose,
        StablePoseMode mode) const
    {
        SolverResult result{};
        result.mode = mode;
        result.root = -std::max(0.0f, state.heelHeight);

        if (state.heelHeight <= config_.minHeelHeight) {
            result.valid = true;
            return result;
        }

        if (mode == StablePoseMode::kSleeping || pose.likelyLying) {
            result.valid = true;
            return result;
        }

        if (mode == StablePoseMode::kStandingWork) {
            result.root = 0.0f;
            result.pelvis = 0.0f;
            result.spine = 0.0f;
            result.valid = true;
            return result;
        }

        if (mode == StablePoseMode::kStandingLean) {
            result.root = 0.0f;
            result.pelvis = 0.0f;
            result.spine = 0.0f;

            if (config_.enableStandingLeanWaistCompensation &&
                pose.torsoLength > kEpsilon) {
                const float currentAngle = std::clamp(pose.torsoFromVerticalDeg, 0.0f, 89.5f);
                const float currentVertical = pose.torsoLength * std::cos(currentAngle * kDegToRad);
                const float manualHeightScale = std::clamp(
                    state.raceStandingHeightScale,
                    0.80f,
                    1.20f);
                const float imperialReferenceVertical = std::clamp(
                    currentVertical / manualHeightScale,
                    -pose.torsoLength,
                    pose.torsoLength);
                const float targetAngle = std::acos(std::clamp(
                    imperialReferenceVertical / pose.torsoLength, -1.0f, 1.0f)) * kRadToDeg;
                result.spine = std::clamp(
                    targetAngle - currentAngle,
                    -config_.standingLeanMaxSpineDeltaDeg,
                    config_.standingLeanMaxSpineDeltaDeg);

                if (config_.debugLog) {
                    spdlog::debug(
                        "StandingHeightPlan {:08X}: source=live-torso manualHeightScale={:.3f} referenceScale=1.000 "
                        "heelExcluded=true torsoLength={:.3f} torsoAngle={:.3f} currentVertical={:.3f} "
                        "imperialVertical={:.3f} targetAngle={:.3f} signedSpineSolve={:.3f} maxAbsSpine={:.3f} "
                        "policy=shared-actor-height-imperial-zero",
                        state.formID,
                        manualHeightScale,
                        pose.torsoLength,
                        currentAngle,
                        currentVertical,
                        imperialReferenceVertical,
                        targetAngle,
                        result.spine,
                        config_.standingLeanMaxSpineDeltaDeg);
                }
            }

            if (config_.enableStandingLeanFootLift) {
                const float requestedLift = std::clamp(
                    state.heelHeight * config_.standingLeanFootLiftRatio,
                    0.0f,
                    config_.standingLeanMaxFootLift);
                if (pose.left.ankle.valid) {
                    result.leftFootLiftWorldZ = requestedLift;
                }
                if (pose.right.ankle.valid) {
                    result.rightFootLiftWorldZ = requestedLift;
                }
            }

            result.valid = true;
            return result;
        }

        if (mode == StablePoseMode::kSitting) {
            result.sittingPelvisOffsetWorldZ = std::clamp(
                state.raceSittingSeatOffset,
                -15.0f, 15.0f);

            if (config_.debugLog) {
                spdlog::debug(
                    "SittingSeatPlan {:08X}: pelvisOffsetWorldZ={:.3f} rawPelvisZ={:.3f} "
                    "rootHeelCancel={:.3f} manualAffectsLegIK=false policy=shared-actor-pelvis-z-only",
                    state.formID,
                    result.sittingPelvisOffsetWorldZ,
                    pose.pelvis.valid ? pose.pelvis.z : 0.0f,
                    result.root);
            }
        }

        auto solveLeg = [&](const LegPose& leg) -> LegSolverResult {
            LegSolverResult out{};
            if (!config_.enableLegIK || !leg.valid ||
                leg.upperLength <= kEpsilon || leg.lowerLength <= kEpsilon) {
                return out;
            }

            const Vec3 hip{ leg.hip.x, leg.hip.y, leg.hip.z };
            const Vec3 knee{ leg.knee.x, leg.knee.y, leg.knee.z };
            const Vec3 foot{ leg.ankle.x, leg.ankle.y, leg.ankle.z };
            const Vec3 upper = Sub(knee, hip);
            const Vec3 lower = Sub(foot, knee);
            const Vec3 rawEnd = Sub(foot, hip);

            const float l1 = leg.upperLength;
            const float l2 = leg.lowerLength;
            out.rawDistance = Length(rawEnd);
            out.rawKneeFlex = AngleDegrees(upper, lower);

            Vec3 targetEnd = rawEnd;

            targetEnd.x += state.heelWorldDeltaX * config_.solverTargetHeightRatio;
            targetEnd.y += state.heelWorldDeltaY * config_.solverTargetHeightRatio;
            targetEnd.z += state.heelWorldDeltaZ * config_.solverTargetHeightRatio;

            out.rawVerticalSpan = 0.0f;
            out.canonicalVerticalSpan = 0.0f;
            out.statureFootDelta = 0.0f;
            if (config_.enableSittingHeightCompensation && pose.pelvis.valid && leg.ankle.valid) {
                const float effectiveScale = std::abs(state.heelParentWorldScale);
                const float referenceScale = config_.sittingHeightReferenceScale;
                if (effectiveScale > kEpsilon && referenceScale > kEpsilon) {
                    out.rawVerticalSpan = std::max(0.0f, pose.pelvis.z - leg.ankle.z);
                    out.canonicalVerticalSpan = out.rawVerticalSpan * (referenceScale / effectiveScale);
                    if (std::abs(effectiveScale - referenceScale) > config_.sittingHeightScaleDeadband) {
                        out.statureFootDelta = std::clamp(
                            out.rawVerticalSpan - out.canonicalVerticalSpan,
                            -config_.sittingHeightMaxFootDelta,
                            config_.sittingHeightMaxFootDelta);
                        targetEnd.z += out.statureFootDelta;
                    }
                }
            }
            out.totalTargetLiftZ =
                state.heelWorldDeltaZ * config_.solverTargetHeightRatio + out.statureFootDelta;

            const float unclampedDistance = Length(targetEnd);
            const float minDistance = std::abs(l1 - l2) + 0.001f;
            const float maxDistance = std::max(minDistance, l1 + l2 - 0.001f);
            out.targetDistance = std::clamp(unclampedDistance, minDistance, maxDistance);
            out.clamped = std::abs(out.targetDistance - unclampedDistance) > 0.001f;

            const float kneeCos = std::clamp(
                (out.targetDistance * out.targetDistance - l1 * l1 - l2 * l2) /
                    (2.0f * l1 * l2),
                -1.0f,
                1.0f);
            out.targetKneeFlex = std::acos(kneeCos) * kRadToDeg;

            const float requestedKneeDelta = out.targetKneeFlex - out.rawKneeFlex;
            out.kneeDelta = std::clamp(
                requestedKneeDelta,
                0.0f,
                config_.solverMaxKneeDeltaDeg);

            const float rawEndLength = Length(rawEnd);
            const float targetEndLength = Length(targetEnd);
            if (rawEndLength <= kEpsilon || targetEndLength <= kEpsilon) {
                return out;
            }

            const Vec3 rawEndHat{ rawEnd.x / rawEndLength, rawEnd.y / rawEndLength, rawEnd.z / rawEndLength };
            const float upperAlongEnd = Dot(upper, rawEndHat);
            Vec3 pole{
                upper.x - rawEndHat.x * upperAlongEnd,
                upper.y - rawEndHat.y * upperAlongEnd,
                upper.z - rawEndHat.z * upperAlongEnd
            };
            float poleLength = Length(pole);
            if (poleLength <= 0.01f) {
                
                const float lowerAlongEnd = Dot(lower, rawEndHat);
                pole = {
                    lower.x - rawEndHat.x * lowerAlongEnd,
                    lower.y - rawEndHat.y * lowerAlongEnd,
                    lower.z - rawEndHat.z * lowerAlongEnd
                };
                poleLength = Length(pole);
            }
            if (poleLength <= 0.01f) {
                
                return out;
            }
            pole = { pole.x / poleLength, pole.y / poleLength, pole.z / poleLength };

            const Vec3 targetHat{
                targetEnd.x / targetEndLength,
                targetEnd.y / targetEndLength,
                targetEnd.z / targetEndLength
            };
            const float poleAlongTarget = Dot(pole, targetHat);
            Vec3 targetPole{
                pole.x - targetHat.x * poleAlongTarget,
                pole.y - targetHat.y * poleAlongTarget,
                pole.z - targetHat.z * poleAlongTarget
            };
            const float targetPoleLength = Length(targetPole);
            if (targetPoleLength <= 0.01f) {
                return out;
            }
            targetPole = {
                targetPole.x / targetPoleLength,
                targetPole.y / targetPoleLength,
                targetPole.z / targetPoleLength
            };

            const float alphaCos = std::clamp(
                (l1 * l1 + out.targetDistance * out.targetDistance - l2 * l2) /
                    (2.0f * l1 * out.targetDistance),
                -1.0f,
                1.0f);
            const float alpha = std::acos(alphaCos);
            const Vec3 targetUpper{
                l1 * (std::cos(alpha) * targetHat.x + std::sin(alpha) * targetPole.x),
                l1 * (std::cos(alpha) * targetHat.y + std::sin(alpha) * targetPole.y),
                l1 * (std::cos(alpha) * targetHat.z + std::sin(alpha) * targetPole.z)
            };

            const Vec3 down{ 0.0f, 0.0f, -1.0f };
            const float rawThighFromDown = AngleDegrees(upper, down);
            const float targetThighFromDown = AngleDegrees(targetUpper, down);
            out.hipDelta = std::clamp(
                targetThighFromDown - rawThighFromDown,
                -config_.solverMaxHipDeltaDeg,
                config_.solverMaxHipDeltaDeg);

            if (std::abs(out.kneeDelta) <= kEpsilon && std::abs(out.hipDelta) <= kEpsilon) {
                return out;
            }

            out.valid = true;
            return out;
        };

        result.left = solveLeg(pose.left);
        result.right = solveLeg(pose.right);
        result.valid = result.left.valid || result.right.valid;

        if (!result.valid) {
            result.valid = true;
        }
        return result;
    }

    void HeelFixManager::RebuildSolver(ActorState& state, StablePoseMode mode, std::string_view reason)
    {
        const PoseSnapshot& sourcePose = state.hasBasePose ? state.basePose : PoseSnapshot{};
        state.stableMode = mode;

        state.heelWorldDeltaX = 0.0f;
        state.heelWorldDeltaY = 0.0f;
        state.heelWorldDeltaZ = state.heelHeight;
        state.heelParentWorldScale = 1.0f;
        if (auto* actor = RE::TESForm::LookupByID<RE::Actor>(state.formID); actor && actor->Get3D()) {
            auto* npcRoot = actor->Get3D()->GetObjectByName(RE::BSFixedString(kRootNode));
            auto* parent = npcRoot ? npcRoot->parent : nullptr;
            if (parent && std::abs(parent->world.scale) > kEpsilon) {
                state.heelParentWorldScale = parent->world.scale;
                RE::NiPoint3 localDelta{ 0.0f, 0.0f, state.heelHeight };
                RE::NiPoint3 worldDelta = parent->world.rotate * localDelta;
                worldDelta.x *= parent->world.scale;
                worldDelta.y *= parent->world.scale;
                worldDelta.z *= parent->world.scale;
                state.heelWorldDeltaX = worldDelta.x;
                state.heelWorldDeltaY = worldDelta.y;
                state.heelWorldDeltaZ = worldDelta.z;
            }
        }

        state.solved = SolvePose(state, sourcePose, mode);
        state.solvedHeelHeight = state.heelHeight;
        state.contactProbePending = false;
        state.contactProbeReason.clear();
        state.contactSolveIteration = 0;
        state.contactLastMeanDZ = 0.0f;
        state.contactLastMeanDistance = 0.0f;
        state.contactAwaitingPropagation = false;
        state.contactPropagationReferenceMeanZ = 0.0f;
        state.contactPropagationWaits = 0;
        state.contactBestAbsError = std::numeric_limits<float>::max();
        state.contactBestSpine = state.solved.spine;
        state.contactBestValid = false;
        state.standingHeightNormalizeApplied = false;
        state.standingHeightStage = 0;
        state.standingHeightStageStartedAt = TimePoint{};
        state.standingHeightHasLastMeanHandZ = false;
        state.standingHeightLastMeanHandZ = 0.0f;
        state.standingHeightQuietCount = 0;
        state.standingHeightRawHandMeanZ = 0.0f;
        state.standingHeightRawFootMeanZ = 0.0f;
        state.standingHeightRawSpan = 0.0f;
        state.standingHeightCanonicalSpan = 0.0f;
        state.standingHeightStatureDelta = 0.0f;
        state.standingHeightObservedLift = 0.0f;
        state.standingHeightRequiredDrop = 0.0f;
        state.standingHeightCalibrationStartMeanZ = 0.0f;
        state.standingHeightCalibrationStepDeg = 0.0f;
        state.solved.standingHeightMeasuredDZ = 0.0f;
        state.solved.standingHeightStatureDelta = 0.0f;
        state.solved.standingHeightRequiredDrop = 0.0f;
        state.solved.standingHeightUnitsPerDegree = 0.0f;
        state.solved.standingHeightSpineDelta = 0.0f;
        const bool hotSwap = reason.find("hot-swap") != std::string_view::npos;
        state.contactSettleUntil = hotSwap ?
            Clock::now() + std::chrono::milliseconds(config_.standingContactHotSwapSettleMs) :
            Clock::now();

        if (config_.debugLog && state.formID == 0x00000014) {
            float avgThigh = 0.0f;
            float avgKnee = 0.0f;
            std::uint32_t legCount = 0;
            if (state.hasBasePose) {
                auto addLeg = [&](const LegPose& leg) {
                    if (!leg.valid) return;
                    avgThigh += leg.thighFromDownDeg;
                    avgKnee += leg.kneeFlexDeg;
                    ++legCount;
                };
                addLeg(state.basePose.left);
                addLeg(state.basePose.right);
            }
            if (legCount > 0) {
                avgThigh /= static_cast<float>(legCount);
                avgKnee /= static_cast<float>(legCount);
            }

            spdlog::debug(
                "DynamicSolve {:08X} [{}]: mode={} heel={:.3f} heelWorld=({:.3f},{:.3f},{:.3f}) parentScale={:.4f} root={:.3f} pelvisRot={:.3f} seatPelvisZ={:.3f} spine={:.3f} footLiftL={:.3f} footLiftR={:.3f} "
                "basePoseValid={} lying={} torso={:.3f} avgThigh={:.3f} avgKnee={:.3f} legIK={} "
                "L(valid={} rawD={:.3f} targetD={:.3f} rawKnee={:.3f} targetKnee={:.3f} hipDelta={:.3f} kneeDelta={:.3f} rawVSpan={:.3f} canonicalVSpan={:.3f} statureFootDelta={:.3f} totalLiftZ={:.3f} clamp={}) "
                "R(valid={} rawD={:.3f} targetD={:.3f} rawKnee={:.3f} targetKnee={:.3f} hipDelta={:.3f} kneeDelta={:.3f} rawVSpan={:.3f} canonicalVSpan={:.3f} statureFootDelta={:.3f} totalLiftZ={:.3f} clamp={})",
                state.formID,
                reason,
                StableModeName(mode),
                state.heelHeight,
                state.heelWorldDeltaX,
                state.heelWorldDeltaY,
                state.heelWorldDeltaZ,
                state.heelParentWorldScale,
                state.solved.root,
                state.solved.pelvis,
                state.solved.sittingPelvisOffsetWorldZ,
                state.solved.spine,
                state.solved.leftFootLiftWorldZ,
                state.solved.rightFootLiftWorldZ,
                state.hasBasePose,
                state.hasBasePose ? state.basePose.likelyLying : false,
                state.hasBasePose ? state.basePose.torsoFromVerticalDeg : 0.0f,
                avgThigh,
                avgKnee,
                config_.enableLegIK,
                state.solved.left.valid,
                state.solved.left.rawDistance,
                state.solved.left.targetDistance,
                state.solved.left.rawKneeFlex,
                state.solved.left.targetKneeFlex,
                state.solved.left.hipDelta,
                state.solved.left.kneeDelta,
                state.solved.left.rawVerticalSpan,
                state.solved.left.canonicalVerticalSpan,
                state.solved.left.statureFootDelta,
                state.solved.left.totalTargetLiftZ,
                state.solved.left.clamped,
                state.solved.right.valid,
                state.solved.right.rawDistance,
                state.solved.right.targetDistance,
                state.solved.right.rawKneeFlex,
                state.solved.right.targetKneeFlex,
                state.solved.right.hipDelta,
                state.solved.right.kneeDelta,
                state.solved.right.rawVerticalSpan,
                state.solved.right.canonicalVerticalSpan,
                state.solved.right.statureFootDelta,
                state.solved.right.totalTargetLiftZ,
                state.solved.right.clamped);
        }

        if (config_.debugLog && mode == StablePoseMode::kSitting && state.formID == 0x00000014) {
            spdlog::debug(
                "SittingHeightDiag {:08X} [{}]: enabled={} scale={:.4f} reference={:.4f} "
                "L(rawSpan={:.3f} canonical={:.3f} statureDelta={:.3f} totalLiftZ={:.3f}) "
                "R(rawSpan={:.3f} canonical={:.3f} statureDelta={:.3f} totalLiftZ={:.3f})",
                state.formID,
                reason,
                config_.enableSittingHeightCompensation,
                state.heelParentWorldScale,
                config_.sittingHeightReferenceScale,
                state.solved.left.rawVerticalSpan,
                state.solved.left.canonicalVerticalSpan,
                state.solved.left.statureFootDelta,
                state.solved.left.totalTargetLiftZ,
                state.solved.right.rawVerticalSpan,
                state.solved.right.canonicalVerticalSpan,
                state.solved.right.statureFootDelta,
                state.solved.right.totalTargetLiftZ);
        }

        if (config_.debugLog && mode == StablePoseMode::kStandingLean) {
            if (config_.enableStandingLeanWaistCompensation) {
                spdlog::debug(
                    "StandingHeightPolicy {:08X} [{}]: enabled=true manualHeightScale={:.3f} "
                    "referenceScale=1.000 imperialHeightDeltaDeg=0 heelExcluded=true maxAbsSpine={:.3f} sign={:.3f} "
                    "legacyHeightNormalize={} blockedWhileHeightActive=true scope={}",
                    state.formID,
                    reason,
                    state.raceStandingHeightScale,
                    config_.standingLeanMaxSpineDeltaDeg,
                    config_.standingLeanSpineSign,
                    config_.enableStandingHeightCompensation,
                    VanillaRaceFamilyName(state.raceFamily));
            } else if (config_.enableStandingHeightCompensation) {
                spdlog::debug(
                    "StandingHeightPlan {:08X} [{}]: source=legacy-canonical-scale+self-calibration interval={}ms timeout={}ms quietSamples={} referenceScale={:.3f} maxAbsSpine={:.3f} scaleDiag={:.4f}",
                    state.formID,
                    reason,
                    config_.standingHeightNormalizeDelayMs,
                    config_.standingHeightSettleTimeoutMs,
                    config_.standingHeightQuietSamples,
                    config_.standingHeightReferenceScale,
                    config_.standingHeightMaxSpineDeltaDeg,
                    state.heelParentWorldScale);
            }
        }
    }

    void HeelFixManager::ApplySolvedCorrection(RE::Actor* actor, ActorState& state, std::string_view reason)
    {
        if (!actor || state.heelHeight <= config_.minHeelHeight) {
            RemoveCorrection(actor, state, reason);
            return;
        }

        const bool staleHeelSolution = state.solved.valid &&
            std::abs(state.solvedHeelHeight - state.heelHeight) > kEpsilon;

        if (!state.solved.valid || staleHeelSolution) {
            const auto rawSit = ReadRawSitSleepState(actor).value_or(0);
            if (!state.hasBasePose && (rawSit == 3 || rawSit == 7)) {
                state.basePose = CapturePose(actor);
                state.hasBasePose = state.basePose.valid;
            }

            StablePoseMode mode = StablePoseMode::kNone;
            if (rawSit == 3) {
                mode = ClassifySittingPose(state.basePose);
            } else if (rawSit == 7) {
                mode = StablePoseMode::kSleeping;
            } else if (state.stableMode != StablePoseMode::kNone) {
                mode = state.stableMode;
            }

            if (staleHeelSolution && config_.debugLog && actor->IsPlayerRef()) {
                spdlog::debug(
                    "HeelHotSwap {:08X} [{}]: stale solution heel={:.3f}, live heel={:.3f}; rebuilding mode={}",
                    state.formID,
                    reason,
                    state.solvedHeelHeight,
                    state.heelHeight,
                    StableModeName(mode));
            }
            RebuildSolver(state, mode, staleHeelSolution ? "heel-hot-swap" : reason);
        }
        ApplyCorrection(actor, state, state.solved.root, reason);
    }

    void HeelFixManager::LogFurnitureTarget(
        RE::Actor* actor,
        ActorState& state,
        RE::TESObjectREFR* furniture,
        std::string_view eventName) const
    {
        if (!actor) {
            return;
        }

        state.furnitureRefID = furniture ? furniture->GetFormID() : 0;
        state.furnitureBaseID = 0;
        const char* name = "";
        if (furniture) {
            name = furniture->GetName();
            if (auto* base = furniture->GetObjectReference()) {
                state.furnitureBaseID = base->GetFormID();
            }
        }

        if (config_.debugLog && actor->IsPlayerRef()) {
            spdlog::debug(
                "FurnitureTarget {} {:08X}: ref={:08X} base={:08X} name='{}'",
                eventName,
                state.formID,
                state.furnitureRefID,
                state.furnitureBaseID,
                name ? name : "");
        } else if (config_.debugLog && state.heelHeight > config_.minHeelHeight) {
            spdlog::debug(
                "NPCFurnitureTarget {} {:08X}: ref={:08X} base={:08X} name='{}' heel={:.3f}",
                eventName,
                state.formID,
                state.furnitureRefID,
                state.furnitureBaseID,
                name ? name : "",
                state.heelHeight);
        }
    }

    void HeelFixManager::CleanupOurTransforms(RE::Actor* actor, bool updateVisuals)
    {
         
         
        if (!niTransform_ || !actor) {
            return;
        }

        const auto female = IsFemale(actor);
        bool removed = false;
        auto removeRotation = [&](const char* node) {
            if (niTransform_->HasNodeTransformRotation(actor, false, female, node, kOurKey)) {
                removed |= niTransform_->RemoveNodeTransformRotation(actor, false, female, node, kOurKey);
            }
        };

        if (niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kLegacyKey)) {
            removed |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kRootNode, kLegacyKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kOurKey)) {
            removed |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kRootNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kPelvisNode, kOurKey)) {
            removed |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kPelvisNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kLeftFootEndpointNode, kOurKey)) {
            removed |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kLeftFootEndpointNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kRightFootEndpointNode, kOurKey)) {
            removed |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kRightFootEndpointNode, kOurKey);
        }
        
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kLegacyLeftFootControlNode, kOurKey)) {
            removed |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kLegacyLeftFootControlNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kLegacyRightFootControlNode, kOurKey)) {
            removed |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kLegacyRightFootControlNode, kOurKey);
        }
        
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kLeftFootNode, kOurKey)) {
            removed |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kLeftFootNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kRightFootNode, kOurKey)) {
            removed |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kRightFootNode, kOurKey);
        }
        
        removeRotation(kPelvisNode);
        removeRotation(kSpineNode);
        removeRotation(kLeftHipCmeNode);
        removeRotation(kRightHipCmeNode);
        removeRotation(kLeftCalfNode);
        removeRotation(kRightCalfNode);
        removeRotation(kLeftCalfCmeNode);
        removeRotation(kRightCalfCmeNode);

        removeRotation(kLeftFootEndpointNode);
        removeRotation(kRightFootEndpointNode);

        if (removed && updateVisuals && actor->Get3D()) {
            niTransform_->UpdateNodeTransforms(actor, false, female, kRootNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kPelvisNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kSpineNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kLeftHipCmeNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kRightHipCmeNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kLeftCalfNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kRightCalfNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kLeftCalfCmeNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kRightCalfCmeNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kLeftFootEndpointNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kRightFootEndpointNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kLegacyLeftFootControlNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kLegacyRightFootControlNode);
            
            niTransform_->UpdateNodeTransforms(actor, false, female, kLeftFootNode);
            niTransform_->UpdateNodeTransforms(actor, false, female, kRightFootNode);
        }
    }

    void HeelFixManager::ApplyCorrection(RE::Actor* actor, ActorState& state, float correction, std::string_view reason)
    {
        if (!niTransform_ || !actor || !actor->Get3D()) {
            return;
        }

        const auto female = IsFemale(actor);

        correction = ResolveSharedRootCorrection(actor, state, correction, reason, true);

        const bool sittingIK = config_.enableAdvancedSitting && config_.enableLegIK &&
            state.solved.valid && state.stableMode == StablePoseMode::kSitting;
        const bool standingPose = config_.enableAdvancedSitting && config_.enableStandingLeanSolver &&
            state.solved.valid &&
            (state.stableMode == StablePoseMode::kStandingLean || state.stableMode == StablePoseMode::kStandingWork);
        const bool standingLean = standingPose && state.stableMode == StablePoseMode::kStandingLean;

        const float pelvisAngle = 0.0f;
        const float spineAngle = standingLean ?
            state.solved.spine * config_.standingLeanSpineSign : 0.0f;
        const float leftHipAngle = sittingIK && state.solved.left.valid ?
            state.solved.left.hipDelta * config_.leftHipSign : 0.0f;
        const float rightHipAngle = sittingIK && state.solved.right.valid ?
            state.solved.right.hipDelta * config_.rightHipSign : 0.0f;
        const float leftKneeAngle = sittingIK && state.solved.left.valid ?
            state.solved.left.kneeDelta * config_.leftKneeSign : 0.0f;
        const float rightKneeAngle = sittingIK && state.solved.right.valid ?
            state.solved.right.kneeDelta * config_.rightKneeSign : 0.0f;

        auto worldZLiftToParentLocal = [&](const char* nodeName, float worldZ) -> std::optional<SKEE::INiTransformInterface::Position> {
            if (std::abs(worldZ) <= kEpsilon) {
                return std::nullopt;
            }
            auto* object = actor->Get3D()->GetObjectByName(RE::BSFixedString(nodeName));
            auto* parent = object ? object->parent : nullptr;
            if (!object || !parent || std::abs(parent->world.scale) <= kEpsilon) {
                return std::nullopt;
            }

            RE::NiPoint3 worldDelta{ 0.0f, 0.0f, worldZ };
            RE::NiPoint3 localDelta = parent->world.rotate.Transpose() * worldDelta;
            localDelta.x /= parent->world.scale;
            localDelta.y /= parent->world.scale;
            localDelta.z /= parent->world.scale;
            return SKEE::INiTransformInterface::Position{ localDelta.x, localDelta.y, localDelta.z };
        };

        const float requestedSittingPelvisWorldZ =
            state.stableMode == StablePoseMode::kSitting ?
            state.solved.sittingPelvisOffsetWorldZ : 0.0f;
        const auto sittingPelvisLocal = worldZLiftToParentLocal(kPelvisNode, requestedSittingPelvisWorldZ);

        const float requestedLeftFootLift = standingLean ? state.solved.leftFootLiftWorldZ : 0.0f;
        const float requestedRightFootLift = standingLean ? state.solved.rightFootLiftWorldZ : 0.0f;
        auto nodeWorldZ = [&](const char* nodeName) -> std::optional<float> {
            auto* object = actor->Get3D()->GetObjectByName(RE::BSFixedString(nodeName));
            return object ? std::optional<float>{ object->world.translate.z } : std::nullopt;
        };
        const auto leftFootWorldBefore = nodeWorldZ(kLeftFootNode);
        const auto rightFootWorldBefore = nodeWorldZ(kRightFootNode);
        const auto pelvisWorldBefore = nodeWorldZ(kNpcPelvisNode);
        const auto headWorldBefore = nodeWorldZ(kNpcHeadNode);

        const auto leftFootLocal = worldZLiftToParentLocal(kLeftFootEndpointNode, requestedLeftFootLift);
        const auto rightFootLocal = worldZLiftToParentLocal(kRightFootEndpointNode, requestedRightFootLift);

        const bool wantsRoot = std::abs(correction) > kEpsilon;
        const bool wantsAnyPosition = sittingPelvisLocal.has_value() || leftFootLocal.has_value() || rightFootLocal.has_value();
        const bool wantsAnyRotation =
            std::abs(pelvisAngle) > kEpsilon ||
            std::abs(spineAngle) > kEpsilon ||
            std::abs(leftHipAngle) > kEpsilon ||
            std::abs(rightHipAngle) > kEpsilon ||
            std::abs(leftKneeAngle) > kEpsilon ||
            std::abs(rightKneeAngle) > kEpsilon;
        if (!wantsRoot && !wantsAnyPosition && !wantsAnyRotation) {

            RemoveCorrection(actor, state, reason);
            if (state.solved.valid &&
                (state.stableMode == StablePoseMode::kSitting ||
                 state.stableMode == StablePoseMode::kStandingWork ||
                 state.stableMode == StablePoseMode::kStandingLean)) {
                state.transformPresent = false;
                state.correctionApplied = true;
                if (actor->IsPlayerRef() && state.stableMode == StablePoseMode::kStandingLean) {
                    ScheduleStandingContactProbe(state, reason);
                }
                if (actor->IsPlayerRef()) {
                    ScheduleContactSurfaceProbe(state);
                }
                if (config_.debugLog) {
                    if (actor->IsPlayerRef()) {
                        spdlog::debug(
                            "StandingNoRootApply {:08X} [{}]: mode={} rootRequest=0.000 spine=0.000 "
                            "correctionApplied=true policy=racemenu-root+manual-height-zero",
                            state.formID, reason, StableModeName(state.stableMode));
                    } else {
                        spdlog::debug(
                            "NPCFixProbe {:08X} [{}]: mode={} rootRequest=0.000 transformPresent=false "
                            "correctionApplied=true policy=shared-no-transform",
                            state.formID, reason, StableModeName(state.stableMode));
                    }
                }
            }
            return;
        }

        if (wantsRoot) {
            SKEE::INiTransformInterface::Position pos{ 0.0f, 0.0f, correction };
            niTransform_->AddNodeTransformPosition(actor, false, female, kRootNode, kOurKey, pos);
        } else if (niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kOurKey)) {
            niTransform_->RemoveNodeTransformPosition(actor, false, female, kRootNode, kOurKey);
        }

        auto setPosition = [&](const char* node, const std::optional<SKEE::INiTransformInterface::Position>& value) {
            if (value) {

                auto position = *value;
                niTransform_->AddNodeTransformPosition(actor, false, female, node, kOurKey, position);
            } else if (niTransform_->HasNodeTransformPosition(actor, false, female, node, kOurKey)) {
                niTransform_->RemoveNodeTransformPosition(actor, false, female, node, kOurKey);
            }
        };

        setPosition(kPelvisNode, sittingPelvisLocal);
        setPosition(kLeftFootEndpointNode, leftFootLocal);
        setPosition(kRightFootEndpointNode, rightFootLocal);

        if (niTransform_->HasNodeTransformPosition(actor, false, female, kLegacyLeftFootControlNode, kOurKey)) {
            niTransform_->RemoveNodeTransformPosition(actor, false, female, kLegacyLeftFootControlNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kLegacyRightFootControlNode, kOurKey)) {
            niTransform_->RemoveNodeTransformPosition(actor, false, female, kLegacyRightFootControlNode, kOurKey);
        }

        if (niTransform_->HasNodeTransformPosition(actor, false, female, kLeftFootNode, kOurKey)) {
            niTransform_->RemoveNodeTransformPosition(actor, false, female, kLeftFootNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kRightFootNode, kOurKey)) {
            niTransform_->RemoveNodeTransformPosition(actor, false, female, kRightFootNode, kOurKey);
        }

        auto setRotation = [&](const char* node, float angle) {
            if (std::abs(angle) > kEpsilon) {
                SKEE::INiTransformInterface::Rotation rot{ 0.0f, 0.0f, angle };
                niTransform_->AddNodeTransformRotation(actor, false, female, node, kOurKey, rot);
            } else if (niTransform_->HasNodeTransformRotation(actor, false, female, node, kOurKey)) {
                niTransform_->RemoveNodeTransformRotation(actor, false, female, node, kOurKey);
            }
        };

        const char* leftKneeDriver = kLeftCalfNode;
        const char* rightKneeDriver = kRightCalfNode;

        setRotation(kPelvisNode, pelvisAngle);
        setRotation(kSpineNode, spineAngle);
        setRotation(kLeftHipCmeNode, leftHipAngle);
        setRotation(kRightHipCmeNode, rightHipAngle);
        setRotation(leftKneeDriver, leftKneeAngle);
        setRotation(rightKneeDriver, rightKneeAngle);

        setRotation(kLeftCalfCmeNode, 0.0f);
        setRotation(kRightCalfCmeNode, 0.0f);
        setRotation(kLeftFootEndpointNode, 0.0f);
        setRotation(kRightFootEndpointNode, 0.0f);

        niTransform_->UpdateNodeTransforms(actor, false, female, kRootNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kPelvisNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kSpineNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kLeftHipCmeNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kRightHipCmeNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kLeftCalfNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kRightCalfNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kLeftCalfCmeNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kRightCalfCmeNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kLeftFootEndpointNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kRightFootEndpointNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kLegacyLeftFootControlNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kLegacyRightFootControlNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kLeftFootNode);
        niTransform_->UpdateNodeTransforms(actor, false, female, kRightFootNode);
        if (state.stableMode == StablePoseMode::kSitting && sittingPelvisLocal) {

            niTransform_->UpdateNodeAllTransforms(actor);
        }
        RequestNPCTransformRefresh(actor, state, reason);

        state.transformPresent = HasOurCorrectionTransforms(actor);
        state.correctionApplied = state.transformPresent;
        if (actor->IsPlayerRef()) {
            ScheduleContactSurfaceProbe(state);
        }
        const auto leftFootWorldAfter = nodeWorldZ(kLeftFootNode);
        const auto rightFootWorldAfter = nodeWorldZ(kRightFootNode);
        const auto pelvisWorldAfter = nodeWorldZ(kNpcPelvisNode);
        const auto headWorldAfter = nodeWorldZ(kNpcHeadNode);

        if (!actor->IsPlayerRef()) {
            LogNPCVisualRoot(actor, state, std::string("apply-") + std::string(reason));
            ScheduleNPCVisualVerify(state, reason, true);
        }

        if (config_.debugLog && !actor->IsPlayerRef()) {
            const bool hasRoot = niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kOurKey);
            const float storedRoot = hasRoot ?
                niTransform_->GetNodeTransformPosition(actor, false, female, kRootNode, kOurKey).z : 0.0f;
            spdlog::debug(
                "NPCFixProbe {:08X} [{}]: mode={} heel={:.3f} heelWorld=({:.3f},{:.3f},{:.3f}) parentScaleDiag={:.4f} rootRequest={:.3f} storedRoot={:.3f} hasRoot={} transformPresent={} correctionApplied={} policy=shared-player-npc-identical-bone-driver "
                "Lplan(valid={} hipDelta={:.3f} kneeDelta={:.3f} targetKnee={:.3f} totalLiftZ={:.3f}) "
                "Rplan(valid={} hipDelta={:.3f} kneeDelta={:.3f} targetKnee={:.3f} totalLiftZ={:.3f})",
                state.formID,
                reason,
                StableModeName(state.stableMode),
                state.heelHeight,
                state.heelWorldDeltaX,
                state.heelWorldDeltaY,
                state.heelWorldDeltaZ,
                state.heelParentWorldScale,
                correction,
                storedRoot,
                hasRoot,
                state.transformPresent,
                state.correctionApplied,
                state.solved.left.valid,
                state.solved.left.hipDelta,
                state.solved.left.kneeDelta,
                state.solved.left.targetKneeFlex,
                state.solved.left.totalTargetLiftZ,
                state.solved.right.valid,
                state.solved.right.hipDelta,
                state.solved.right.kneeDelta,
                state.solved.right.targetKneeFlex,
                state.solved.right.totalTargetLiftZ);
        }

        if (!actor->IsPlayerRef()) {
            LogNPCChainProbe(actor, state, std::string("apply-") + std::string(reason));
        }

        if (config_.debugLog && actor->IsPlayerRef()) {
            const bool hasRoot = niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kOurKey);
            const float stored = hasRoot ?
                niTransform_->GetNodeTransformPosition(actor, false, female, kRootNode, kOurKey).z : 0.0f;
            spdlog::debug(
                "Dynamic APPLY {:08X} [{}]: mode={} root={:.3f} stored={:.3f} pelvisRot={:.3f} "
                "pelvisZWorld={:.3f} pelvisLocal=({:.3f},{:.3f},{:.3f}) spine={:.3f} "
                "LHip={:.3f} LKnee={:.3f} RHip={:.3f} RKnee={:.3f} "
                "LFootWorldZ={:.3f} LEndpointLocal=({:.3f},{:.3f},{:.3f}) LKneeCME={} "
                "RFootWorldZ={:.3f} REndpointLocal=({:.3f},{:.3f},{:.3f}) RKneeCME={} ",
                state.formID,
                reason,
                StableModeName(state.stableMode),
                correction,
                stored,
                pelvisAngle,
                requestedSittingPelvisWorldZ,
                sittingPelvisLocal ? sittingPelvisLocal->x : 0.0f,
                sittingPelvisLocal ? sittingPelvisLocal->y : 0.0f,
                sittingPelvisLocal ? sittingPelvisLocal->z : 0.0f,
                spineAngle,
                leftHipAngle,
                leftKneeAngle,
                rightHipAngle,
                rightKneeAngle,
                requestedLeftFootLift,
                leftFootLocal ? leftFootLocal->x : 0.0f,
                leftFootLocal ? leftFootLocal->y : 0.0f,
                leftFootLocal ? leftFootLocal->z : 0.0f,
                actor->Get3D()->GetObjectByName(RE::BSFixedString(kLeftFootEndpointNode)) != nullptr,
                requestedRightFootLift,
                rightFootLocal ? rightFootLocal->x : 0.0f,
                rightFootLocal ? rightFootLocal->y : 0.0f,
                rightFootLocal ? rightFootLocal->z : 0.0f,
                actor->Get3D()->GetObjectByName(RE::BSFixedString(kRightFootEndpointNode)) != nullptr);
            if (state.stableMode == StablePoseMode::kSitting) {
                const float pelvisBefore = pelvisWorldBefore.value_or(0.0f);
                const float pelvisAfter = pelvisWorldAfter.value_or(0.0f);
                const float headBefore = headWorldBefore.value_or(0.0f);
                const float headAfter = headWorldAfter.value_or(0.0f);
                spdlog::debug(
                    "SittingPelvisProbe {:08X}: requestedWorldZ={:.3f} NPCPelvis before={:.3f} after={:.3f} delta={:.3f} "
                    "NPCHead before={:.3f} after={:.3f} delta={:.3f} manualAffectsLegIK=false",
                    state.formID,
                    requestedSittingPelvisWorldZ,
                    pelvisBefore, pelvisAfter, pelvisAfter - pelvisBefore,
                    headBefore, headAfter, headAfter - headBefore);
            }
            if (standingPose) {
                const float pelvisBefore = pelvisWorldBefore.value_or(0.0f);
                const float pelvisAfter = pelvisWorldAfter.value_or(0.0f);
                const float headBefore = headWorldBefore.value_or(0.0f);
                const float headAfter = headWorldAfter.value_or(0.0f);
                spdlog::debug(
                    "StandingBodyProbe {:08X}: mode={} rootRequest={:.3f} NPCPelvis before={:.3f} after={:.3f} delta={:.3f} | NPCHead before={:.3f} after={:.3f} delta={:.3f}",
                    state.formID,
                    StableModeName(state.stableMode),
                    correction,
                    pelvisBefore, pelvisAfter, pelvisAfter - pelvisBefore,
                    headBefore, headAfter, headAfter - headBefore);

                const float lBefore = leftFootWorldBefore.value_or(0.0f);
                const float lAfter = leftFootWorldAfter.value_or(0.0f);
                const float rBefore = rightFootWorldBefore.value_or(0.0f);
                const float rAfter = rightFootWorldAfter.value_or(0.0f);
                spdlog::debug(
                    "FootEndpointProbe {:08X}: L before={:.3f} after={:.3f} delta={:.3f} driver='{}' | "
                    "R before={:.3f} after={:.3f} delta={:.3f} driver='{}'",
                    state.formID,
                    lBefore, lAfter, lAfter - lBefore, kLeftFootEndpointNode,
                    rBefore, rAfter, rAfter - rBefore, kRightFootEndpointNode);
            }
            LogVisualRoot(actor, state, std::string("apply-") + std::string(reason));
            LogCameraProbe(actor, state, std::string("apply-") + std::string(reason));
        }

        if (standingPose) {
            ScheduleStandingContactProbe(state, reason);
        }
    }

    void HeelFixManager::RemoveCorrection(RE::Actor* actor, ActorState& state, std::string_view reason)
    {
        if (!niTransform_ || !actor) {
            return;
        }

        const auto female = IsFemale(actor);
        bool rootRemoved = false;
        bool pelvisRemoved = false;
        bool spineRemoved = false;
        bool leftHipRemoved = false;
        bool rightHipRemoved = false;
        bool leftKneeRemoved = false;
        bool rightKneeRemoved = false;
        bool leftFootRemoved = false;
        bool rightFootRemoved = false;
        bool legacyLeftCmeFootRemoved = false;
        bool legacyRightCmeFootRemoved = false;
        bool legacyLeftFootRemoved = false;
        bool legacyRightFootRemoved = false;

        if (state.transformPresent || niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kOurKey)) {
            rootRemoved |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kRootNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kLegacyKey)) {
            rootRemoved |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kRootNode, kLegacyKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kPelvisNode, kOurKey)) {
            pelvisRemoved |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kPelvisNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kLeftFootEndpointNode, kOurKey)) {
            leftFootRemoved |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kLeftFootEndpointNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kRightFootEndpointNode, kOurKey)) {
            rightFootRemoved |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kRightFootEndpointNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kLegacyLeftFootControlNode, kOurKey)) {
            legacyLeftCmeFootRemoved |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kLegacyLeftFootControlNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kLegacyRightFootControlNode, kOurKey)) {
            legacyRightCmeFootRemoved |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kLegacyRightFootControlNode, kOurKey);
        }
        
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kLeftFootNode, kOurKey)) {
            legacyLeftFootRemoved |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kLeftFootNode, kOurKey);
        }
        if (niTransform_->HasNodeTransformPosition(actor, false, female, kRightFootNode, kOurKey)) {
            legacyRightFootRemoved |= niTransform_->RemoveNodeTransformPosition(actor, false, female, kRightFootNode, kOurKey);
        }
        auto removeRotation = [&](const char* node, bool& removed) {
            if (niTransform_->HasNodeTransformRotation(actor, false, female, node, kOurKey)) {
                removed |= niTransform_->RemoveNodeTransformRotation(actor, false, female, node, kOurKey);
            }
        };
        removeRotation(kPelvisNode, pelvisRemoved);
        removeRotation(kSpineNode, spineRemoved);
        removeRotation(kLeftHipCmeNode, leftHipRemoved);
        removeRotation(kRightHipCmeNode, rightHipRemoved);
        removeRotation(kLeftCalfNode, leftKneeRemoved);
        removeRotation(kRightCalfNode, rightKneeRemoved);
        removeRotation(kLeftCalfCmeNode, leftKneeRemoved);
        removeRotation(kRightCalfCmeNode, rightKneeRemoved);
        removeRotation(kLeftFootEndpointNode, leftKneeRemoved);
        removeRotation(kRightFootEndpointNode, rightKneeRemoved);

        if (actor->Get3D()) {
            if (rootRemoved) niTransform_->UpdateNodeTransforms(actor, false, female, kRootNode);
            if (pelvisRemoved) niTransform_->UpdateNodeTransforms(actor, false, female, kPelvisNode);
            if (spineRemoved) niTransform_->UpdateNodeTransforms(actor, false, female, kSpineNode);
            if (leftHipRemoved) niTransform_->UpdateNodeTransforms(actor, false, female, kLeftHipCmeNode);
            if (rightHipRemoved) niTransform_->UpdateNodeTransforms(actor, false, female, kRightHipCmeNode);
            if (leftKneeRemoved) {
                niTransform_->UpdateNodeTransforms(actor, false, female, kLeftCalfNode);
                niTransform_->UpdateNodeTransforms(actor, false, female, kLeftCalfCmeNode);
                niTransform_->UpdateNodeTransforms(actor, false, female, kLeftFootEndpointNode);
            }
            if (rightKneeRemoved) {
                niTransform_->UpdateNodeTransforms(actor, false, female, kRightCalfNode);
                niTransform_->UpdateNodeTransforms(actor, false, female, kRightCalfCmeNode);
                niTransform_->UpdateNodeTransforms(actor, false, female, kRightFootEndpointNode);
            }
            if (leftFootRemoved) niTransform_->UpdateNodeTransforms(actor, false, female, kLeftFootEndpointNode);
            if (rightFootRemoved) niTransform_->UpdateNodeTransforms(actor, false, female, kRightFootEndpointNode);
            if (legacyLeftCmeFootRemoved) niTransform_->UpdateNodeTransforms(actor, false, female, kLegacyLeftFootControlNode);
            if (legacyRightCmeFootRemoved) niTransform_->UpdateNodeTransforms(actor, false, female, kLegacyRightFootControlNode);
            if (legacyLeftFootRemoved) niTransform_->UpdateNodeTransforms(actor, false, female, kLeftFootNode);
            if (legacyRightFootRemoved) niTransform_->UpdateNodeTransforms(actor, false, female, kRightFootNode);
        }
        if (rootRemoved || pelvisRemoved || spineRemoved || leftHipRemoved || rightHipRemoved || leftKneeRemoved || rightKneeRemoved ||
            leftFootRemoved || rightFootRemoved || legacyLeftCmeFootRemoved || legacyRightCmeFootRemoved ||
            legacyLeftFootRemoved || legacyRightFootRemoved) {
            RequestNPCTransformRefresh(actor, state, reason);
        }
        state.transformPresent = false;
        state.correctionApplied = false;

        if (!actor->IsPlayerRef() &&
            (rootRemoved || pelvisRemoved || spineRemoved || leftHipRemoved || rightHipRemoved || leftKneeRemoved || rightKneeRemoved ||
             leftFootRemoved || rightFootRemoved || legacyLeftCmeFootRemoved || legacyRightCmeFootRemoved ||
             legacyLeftFootRemoved || legacyRightFootRemoved)) {
            LogNPCVisualRoot(actor, state, std::string("remove-") + std::string(reason));
            ScheduleNPCVisualVerify(state, std::string("remove-") + std::string(reason), true);
        }

        if ((rootRemoved || pelvisRemoved || spineRemoved || leftHipRemoved || rightHipRemoved || leftKneeRemoved || rightKneeRemoved ||
             leftFootRemoved || rightFootRemoved || legacyLeftCmeFootRemoved || legacyRightCmeFootRemoved ||
             legacyLeftFootRemoved || legacyRightFootRemoved) &&
            config_.debugLog && actor->IsPlayerRef()) {
            spdlog::debug(
                "Dynamic REMOVE {:08X} [{}]: root={} pelvis={} spine={} LHip={} LKnee={} RHip={} RKnee={} "
                "LKneeCME={} RKneeCME={} legacyLCMEFoot={} legacyRCMEFoot={} legacyLFoot={} legacyRFoot={}",
                state.formID,
                reason,
                rootRemoved,
                pelvisRemoved,
                spineRemoved,
                leftHipRemoved,
                leftKneeRemoved,
                rightHipRemoved,
                rightKneeRemoved,
                leftFootRemoved,
                rightFootRemoved,
                legacyLeftCmeFootRemoved,
                legacyRightCmeFootRemoved,
                legacyLeftFootRemoved,
                legacyRightFootRemoved);
            LogVisualRoot(actor, state, std::string("remove-") + std::string(reason));
            LogCameraProbe(actor, state, std::string("remove-") + std::string(reason));
        }
    }

    void HeelFixManager::SetCorrectionDirect(RE::Actor* actor, ActorState& state, bool shouldApply, std::string_view reason)
    {
        if (shouldApply && state.heelHeight > config_.minHeelHeight) {
            const bool intentionalZeroTransform = state.correctionApplied && !state.transformPresent &&
                state.solved.valid &&
                std::abs(state.solved.root) <= kEpsilon &&
                std::abs(state.solved.sittingPelvisOffsetWorldZ) <= kEpsilon &&
                std::abs(state.solved.spine) <= kEpsilon &&
                std::abs(state.solved.leftFootLiftWorldZ) <= kEpsilon &&
                std::abs(state.solved.rightFootLiftWorldZ) <= kEpsilon;
            if (!state.correctionApplied || (!state.transformPresent && !intentionalZeroTransform)) {
                ApplySolvedCorrection(actor, state, reason);
            }
        } else if (state.correctionApplied || state.transformPresent) {
            RemoveCorrection(actor, state, reason);
        }
    }

    void HeelFixManager::EvaluateFurnitureParity(RE::Actor* actor, ActorState& state, std::string_view reason, bool forceLog)
    {
        if (!actor) {
            return;
        }

        const auto now = Clock::now();
        const bool occupied = static_cast<bool>(actor->GetOccupiedFurniture());
        const auto rawSit = ReadRawSitSleepState(actor);

        const bool logParity =
            forceLog ||
            (config_.debugLog && actor->IsPlayerRef() && reason != "timer-probe");
        if (logParity) {
            LogParityProbe(actor, state, reason);
        }

        if (!rawSit) {
            state.nextStateProbe = now + std::chrono::milliseconds(config_.stateProbeIntervalMs);
            state.keepAliveUntil = now + std::chrono::milliseconds(config_.stateKeepAliveMs);
            return;
        }

        const auto sit = *rawSit;
        switch (state.phase) {
        case FurniturePhase::kEntering:
            if ((sit == 3 || sit == 7) && occupied) {

                if (!actor->IsPlayerRef() && sit == 3 && state.heelHeight > config_.minHeelHeight) {
                    if (!state.stablePoseVerifyPending) {
                        state.stablePoseVerifyPending = true;
                        state.stablePoseVerifyAt = now +
                            std::chrono::milliseconds(config_.npcStablePoseVerifyDelayMs);
                        state.npcPoseSettleStartedAt = now;
                        state.npcPoseSettleLastPose = CapturePose(actor);
                        state.npcPoseSettleHasLastPose = state.npcPoseSettleLastPose.valid;
                        state.npcPoseSettleQuietSamples = 0;
                        state.npcPoseSettleSamples = state.npcPoseSettleHasLastPose ? 1u : 0u;
                        state.keepAliveUntil = std::max(
                            state.keepAliveUntil,
                            state.stablePoseVerifyAt + kNPCPoseSettleMaxDuration + std::chrono::milliseconds(250));
                        if (config_.debugLog) {
                            const auto initialMode = state.npcPoseSettleLastPose.valid ?
                                ClassifySittingPose(state.npcPoseSettleLastPose) : StablePoseMode::kSitting;
                            spdlog::debug(
                                "NPCPoseSettle {:08X}: START heel={:.3f} initialValid={} tentative={} sampleInterval={}ms",
                                state.formID,
                                state.heelHeight,
                                state.npcPoseSettleLastPose.valid,
                                StableModeName(initialMode),
                                config_.npcStablePoseVerifyDelayMs);
                        }
                        Wake();
                    }
                    SetCorrectionDirect(actor, state, false, "npc-pose-settling");
                } else {
                    LogPoseProbe(actor, state, "RAW", true);
                    state.stableMode = sit == 7 ? StablePoseMode::kSleeping : ClassifySittingPose(state.basePose);
                    RebuildSolver(state, state.stableMode, sit == 7 ? "sleepstate-7" : "sitstate-3");
                    state.phase = FurniturePhase::kSeated;
                    spdlog::debug(
                        "Native phase {:08X}: entering -> seated by sitState={} mode={}",
                        state.formID,
                        sit,
                        StableModeName(state.stableMode));
                    SetCorrectionDirect(actor, state, true, sit == 7 ? "sleepstate-7" : "sitstate-3");
                }
            } else {
                SetCorrectionDirect(actor, state, false, "furniture-entering");
            }
            break;

        case FurniturePhase::kSeated:

            if (sit == 3) {
                if (!state.hasBasePose) {
                    state.basePose = CapturePose(actor);
                    state.hasBasePose = state.basePose.valid;
                }
                const StablePoseMode desiredMode = ClassifySittingPose(state.basePose);
                if (state.stableMode != desiredMode || !state.solved.valid) {
                    RebuildSolver(state, desiredMode, "seated-resolve");
                }
                SetCorrectionDirect(actor, state, true, "sitstate-seated");
            } else if (sit == 7) {
                if (state.stableMode != StablePoseMode::kSleeping || !state.solved.valid) {
                    state.basePose = CapturePose(actor);
                    state.hasBasePose = state.basePose.valid;
                    RebuildSolver(state, StablePoseMode::kSleeping, "sleeping-resolve");
                }
                SetCorrectionDirect(actor, state, true, "sleepstate-sleeping");
            }
            break;

        case FurniturePhase::kExiting:
            if (sit == 0 && !occupied) {
                bool animationDriven = false;
                const bool gotAnimationDriven = actor->GetGraphVariableBool(RE::BSFixedString("bAnimationDriven"), animationDriven);
                if (!gotAnimationDriven || !animationDriven) {
                    state.phase = FurniturePhase::kNone;
                    state.stableMode = StablePoseMode::kNone;
                    state.solved = {};
                    state.solvedHeelHeight = 0.0f;
                    state.hasBasePose = false;
                    state.contactProbePending = false;
                    state.contactProbeReason.clear();
                    state.contactSolveIteration = 0;
                    state.contactLastMeanDZ = 0.0f;
                    state.contactLastMeanDistance = 0.0f;
                    state.contactAwaitingPropagation = false;
                    state.contactPropagationReferenceMeanZ = 0.0f;
                    state.contactPropagationWaits = 0;
                    state.contactSettleUntil = {};
                    state.contactBestAbsError = std::numeric_limits<float>::max();
                    state.contactBestSpine = 0.0f;
                    state.contactBestValid = false;
                    state.stablePoseVerifyPending = false;
                    state.npcPoseSettleLastPose = {};
                    state.npcPoseSettleHasLastPose = false;
                    state.npcPoseSettleQuietSamples = 0;
                    state.npcPoseSettleSamples = 0;
                    state.npcChainHoldProbePending = false;
                    state.npcChainHoldProbeStage = 0;
                    state.npcVisualVerifyPending = false;
                    state.npcVisualVerifyAttempts = 0;
                    state.npcVisualVerifyReason.clear();
                    spdlog::debug("Native phase {:08X}: exiting -> none by sitState=0", state.formID);
                    SetCorrectionDirect(actor, state, false, "sitstate-0");
                }

            }
            break;

        case FurniturePhase::kNone:
        default:
            state.stableMode = StablePoseMode::kNone;
            state.solved = {};
            state.solvedHeelHeight = 0.0f;
            state.contactProbePending = false;
            state.contactProbeReason.clear();
            state.contactSolveIteration = 0;
            state.contactLastMeanDZ = 0.0f;
            state.contactLastMeanDistance = 0.0f;
            state.contactAwaitingPropagation = false;
            state.contactPropagationReferenceMeanZ = 0.0f;
            state.contactPropagationWaits = 0;
            state.contactSettleUntil = {};
            state.contactBestAbsError = std::numeric_limits<float>::max();
            state.contactBestSpine = 0.0f;
            state.contactBestValid = false;
            state.contactSurfaceProbePending = false;
            state.contactSurfaceProbeAt = {};
            state.contactSurfaceProbeLogged = false;
            state.stablePoseVerifyPending = false;
            state.npcPoseSettleLastPose = {};
            state.npcPoseSettleHasLastPose = false;
            state.npcPoseSettleQuietSamples = 0;
            state.npcPoseSettleSamples = 0;
            state.npcChainHoldProbePending = false;
            state.npcChainHoldProbeStage = 0;
            state.npcVisualVerifyPending = false;
            state.npcVisualVerifyAttempts = 0;
            state.npcVisualVerifyReason.clear();
            SetCorrectionDirect(actor, state, false, "standing");
            break;
        }

        state.nextStateProbe = now + std::chrono::milliseconds(config_.stateProbeIntervalMs);
        state.keepAliveUntil = now + std::chrono::milliseconds(config_.stateKeepAliveMs);
    }

    void HeelFixManager::ReconcileHeel(RE::Actor* actor, ActorState& state)
    {
        if (state.rootRecoveryPending) {
            ReapplyRootTransforms(actor, state, "equip-settle-recovery");
            state.rootRecoveryPending = false;
        }

        const auto value = ReadHeelHeight(actor);
        const auto rawSit = ReadRawSitSleepState(actor).value_or(0);
        const bool stableFurnitureState = rawSit == 3 || rawSit == 7;
        const bool hasHeel = value.has_value() && *value > config_.minHeelHeight;

        if (hasHeel) {
            const float old = state.heelHeight;
            state.heelHeight = *value;
            const bool heelChanged = std::abs(old - state.heelHeight) > kEpsilon;
            if (heelChanged) {
                spdlog::debug("Heel {:08X}: {:.3f} -> {:.3f}", state.formID, old, state.heelHeight);
            }

            const auto female = IsFemale(actor);
            state.transformPresent = HasOurCorrectionTransforms(actor);
            state.correctionApplied = state.transformPresent;

            if (stableFurnitureState) {
                if (!state.hasBasePose) {
                    state.basePose = CapturePose(actor);
                    state.hasBasePose = state.basePose.valid;
                }
                const StablePoseMode mode = rawSit == 7 ? StablePoseMode::kSleeping : ClassifySittingPose(state.basePose);
                const bool solvedHeelMismatch = state.solved.valid &&
                    std::abs(state.solvedHeelHeight - state.heelHeight) > kEpsilon;
                if (heelChanged || solvedHeelMismatch || state.stableMode != mode || !state.solved.valid) {
                    RebuildSolver(state, mode, heelChanged || solvedHeelMismatch ? "heel-reconcile-hot-swap" : "heel-reconcile-solve");
                }

                const bool deferContactReconcile =
                    !heelChanged && !solvedHeelMismatch &&
                    (state.contactProbePending || state.contactAwaitingPropagation);
                bool correctionMatches = deferContactReconcile;
                if (state.solved.valid && !deferContactReconcile) {
                    auto rootPositionMatches = [&](float expected) {
                        const bool has = niTransform_->HasNodeTransformPosition(actor, false, female, kRootNode, kOurKey);
                        if (std::abs(expected) <= kEpsilon) {
                            return !has;
                        }
                        return has &&
                            std::abs(niTransform_->GetNodeTransformPosition(actor, false, female, kRootNode, kOurKey).z - expected) <= 0.01f;
                    };
                    auto footPositionMatches = [&](const char* nodeName, float requestedWorldZ) {
                        auto* object = actor->Get3D() ? actor->Get3D()->GetObjectByName(RE::BSFixedString(nodeName)) : nullptr;
                        auto* parent = object ? object->parent : nullptr;
                        const bool shouldHave = std::abs(requestedWorldZ) > kEpsilon && parent && std::abs(parent->world.scale) > kEpsilon;
                        const bool has = niTransform_->HasNodeTransformPosition(actor, false, female, nodeName, kOurKey);
                        if (!shouldHave) {
                            return !has;
                        }
                        RE::NiPoint3 worldDelta{ 0.0f, 0.0f, requestedWorldZ };
                        RE::NiPoint3 localDelta = parent->world.rotate.Transpose() * worldDelta;
                        localDelta.x /= parent->world.scale;
                        localDelta.y /= parent->world.scale;
                        localDelta.z /= parent->world.scale;
                        if (!has) {
                            return false;
                        }
                        const auto stored = niTransform_->GetNodeTransformPosition(actor, false, female, nodeName, kOurKey);
                        return std::abs(stored.x - localDelta.x) <= 0.02f &&
                            std::abs(stored.y - localDelta.y) <= 0.02f &&
                            std::abs(stored.z - localDelta.z) <= 0.02f;
                    };
                    auto rotationMatches = [&](const char* node, float expected) {
                        const bool has = niTransform_->HasNodeTransformRotation(actor, false, female, node, kOurKey);
                        if (std::abs(expected) <= kEpsilon) {
                            return !has;
                        }
                        return has &&
                            std::abs(niTransform_->GetNodeTransformRotation(actor, false, female, node, kOurKey).bank - expected) <= 0.05f;
                    };

                    const bool sittingIK = config_.enableAdvancedSitting && config_.enableLegIK && mode == StablePoseMode::kSitting;
                    const char* leftKneeDriver = kLeftCalfNode;
                    const char* rightKneeDriver = kRightCalfNode;
                    const char* leftAlternateKneeDriver = kLeftCalfCmeNode;
                    const char* rightAlternateKneeDriver = kRightCalfCmeNode;
                    const char* leftLegacyKneeDriver = kLeftFootEndpointNode;
                    const char* rightLegacyKneeDriver = kRightFootEndpointNode;
                    const bool standingLean = config_.enableStandingLeanSolver && mode == StablePoseMode::kStandingLean;
                    const float spine = standingLean ? state.solved.spine * config_.standingLeanSpineSign : 0.0f;
                    const float lHip = sittingIK && state.solved.left.valid ? state.solved.left.hipDelta * config_.leftHipSign : 0.0f;
                    const float rHip = sittingIK && state.solved.right.valid ? state.solved.right.hipDelta * config_.rightHipSign : 0.0f;
                    const float lKnee = sittingIK && state.solved.left.valid ?
                        state.solved.left.kneeDelta * config_.leftKneeSign : 0.0f;
                    const float rKnee = sittingIK && state.solved.right.valid ?
                        state.solved.right.kneeDelta * config_.rightKneeSign : 0.0f;

                    const float lFootWorldZ = standingLean && config_.enableStandingLeanFootLift ? state.solved.leftFootLiftWorldZ : 0.0f;
                    const float rFootWorldZ = standingLean && config_.enableStandingLeanFootLift ? state.solved.rightFootLiftWorldZ : 0.0f;

                    const float expectedRootCorrection = ResolveSharedRootCorrection(
                        actor, state, state.solved.root, "heel-reconcile-expected", false);

                    const float sittingPelvisWorldZ = mode == StablePoseMode::kSitting ?
                        state.solved.sittingPelvisOffsetWorldZ : 0.0f;

                    correctionMatches =
                        rootPositionMatches(expectedRootCorrection) &&
                        footPositionMatches(kPelvisNode, sittingPelvisWorldZ) &&
                        footPositionMatches(kLeftFootEndpointNode, lFootWorldZ) &&
                        footPositionMatches(kRightFootEndpointNode, rFootWorldZ) &&
                        rotationMatches(kPelvisNode, 0.0f) &&
                        rotationMatches(kSpineNode, spine) &&
                        rotationMatches(kLeftHipCmeNode, lHip) &&
                        rotationMatches(kRightHipCmeNode, rHip) &&
                        rotationMatches(leftKneeDriver, lKnee) &&
                        rotationMatches(rightKneeDriver, rKnee) &&
                        rotationMatches(leftAlternateKneeDriver, 0.0f) &&
                        rotationMatches(rightAlternateKneeDriver, 0.0f) &&
                        rotationMatches(leftLegacyKneeDriver, 0.0f) &&
                        rotationMatches(rightLegacyKneeDriver, 0.0f) &&
                        !niTransform_->HasNodeTransformPosition(actor, false, female, kLegacyLeftFootControlNode, kOurKey) &&
                        !niTransform_->HasNodeTransformPosition(actor, false, female, kLegacyRightFootControlNode, kOurKey) &&
                        !niTransform_->HasNodeTransformPosition(actor, false, female, kLeftFootNode, kOurKey) &&
                        !niTransform_->HasNodeTransformPosition(actor, false, female, kRightFootNode, kOurKey);

                }

                if (correctionMatches && !state.transformPresent) {
                    state.correctionApplied = true;
                }

                if (!correctionMatches) {
                    ApplySolvedCorrection(actor, state, "heel-reconcile-change");
                }
            } else if (state.phase == FurniturePhase::kNone && state.transformPresent) {
                RemoveCorrection(actor, state, "heel-reconcile-standing");
            }
            
        } else if (state.allowHeelClear && state.rechecksRemaining <= 1) {
            const bool hadHeel = state.heelHeight > kEpsilon;
            if (hadHeel) {
                spdlog::debug("Heel {:08X}: {:.3f} -> 0 after footwear settle", state.formID, state.heelHeight);
            }
            state.heelHeight = 0.0f;
            state.allowHeelClear = false;
            RemoveCorrection(actor, state, "heel-cleared");
            if (!actor->IsPlayerRef()) {
                state.keepAliveUntil = Clock::now();
            }
            state.solved = {};
            state.solvedHeelHeight = 0.0f;
        }

        if (state.rechecksRemaining > 0) {
            --state.rechecksRemaining;
        }
        if (state.rechecksRemaining > 0) {
            state.nextRecheck = Clock::now() + std::chrono::milliseconds(config_.recheckIntervalMs);
        } else {
            state.allowHeelClear = false;
        }
    }

    void HeelFixManager::TickMainThread()
    {
        const auto now = Clock::now();
        bool needMore = false;

        for (auto it = states_.begin(); it != states_.end();) {
            auto& state = it->second;
            auto* actor = RE::TESForm::LookupByID<RE::Actor>(state.formID);
            if (!actor) {
                it = states_.erase(it);
                continue;
            }
            if (!ShouldManage(actor)) {
                if (!actor->IsPlayerRef()) {

                    RemoveCorrection(actor, state, "npc-left-player-cell");
                    actor->RemoveAnimationGraphEventSink(this);
                    if (config_.debugLog) {
                        spdlog::debug(
                            "NPCScopeCleanup {:08X}: removed transforms/state reason=left-current-cell-or-3d-unloaded",
                            state.formID);
                    }
                }
                it = states_.erase(it);
                continue;
            }

            if (state.rechecksRemaining > 0 && now >= state.nextRecheck) {
                ReconcileHeel(actor, state);
            }

            if ((state.phase == FurniturePhase::kEntering || state.phase == FurniturePhase::kExiting) &&
                now >= state.nextStateProbe) {
                EvaluateFurnitureParity(actor, state, "timer-probe", false);
            }

            if (state.stablePoseVerifyPending && now >= state.stablePoseVerifyAt) {
                VerifyNPCStablePose(actor, state);
            }

            if (state.npcVisualVerifyPending && now >= state.npcVisualVerifyAt) {
                VerifyNPCVisualRoot(actor, state);
            }

            if (state.npcChainHoldProbePending && now >= state.npcChainHoldProbeAt) {
                ProbeNPCChainHold(actor, state);
            }

            if (config_.debugLog && config_.enableSneakProbe && actor->IsPlayerRef() &&
                now >= state.nextSneakProbe) {
                ProbeSneakState(actor, state);
            }

            if (state.sneakSeriesPending && now >= state.sneakSeriesAt) {
                RunSneakProbeSeries(actor, state);
            }

            if (state.contactProbePending && now >= state.contactProbeAt) {
                LogStandingContactProbe(actor, state);
            }

            if (state.contactSurfaceProbePending && now >= state.contactSurfaceProbeAt) {
                RunContactSurfaceProbe(actor, state);
            }

            const bool keepSneakWatchAlive =
                config_.debugLog && config_.enableSneakProbe && actor->IsPlayerRef();

            if (!actor->IsPlayerRef() ||
                state.rechecksRemaining > 0 ||
                state.phase == FurniturePhase::kEntering ||
                state.phase == FurniturePhase::kExiting ||
                state.stablePoseVerifyPending ||
                state.npcVisualVerifyPending ||
                state.npcChainHoldProbePending ||
                state.sneakSeriesPending ||
                state.contactProbePending ||
                state.contactSurfaceProbePending ||
                keepSneakWatchAlive ||
                now < state.keepAliveUntil) {
                needMore = true;
            }

            const bool prune = now >= state.keepAliveUntil &&
                state.phase == FurniturePhase::kNone &&
                state.rechecksRemaining == 0 &&
                !state.correctionApplied &&
                state.heelHeight <= config_.minHeelHeight &&
                !keepSneakWatchAlive;

            if (prune) {
                it = states_.erase(it);
            } else {
                ++it;
            }
        }

        tickNeeded_.store(needMore, std::memory_order_release);
    }

    void HeelFixManager::OnPostLoadGame()
    {
        if (!niTransform_ && AcquireRaceMenu()) {
            spdlog::info("RaceMenu/SKEE interface acquired during post-load retry");
            if (actorUpdateManager_ && !attachmentObserverRegistered_) {
                actorUpdateManager_->AddInterface(static_cast<SKEE::IAddonAttachmentInterface*>(this));
                attachmentObserverRegistered_ = true;
                spdlog::info("Registered RaceMenu ArmorAddon attachment observer");
            }
        }
        if (adultSceneSuspended_.load(std::memory_order_acquire)) {
            states_.clear();
            return;
        }

        states_.clear();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!niTransform_ || !player || !ShouldManage(player)) {
            return;
        }

        if (niTransform_->UsesLegacyV2()) {
             
            spdlog::info("PostLoad: legacy v2 preserves transforms until normal refresh");
        } else {
            CleanupOurTransforms(player, true);
        }
        auto& state = GetOrCreateState(player);
        RefreshAnimationSink(player);
        FullRefreshRaceMenu(player, state, "postload-bootstrap");

        if (const auto heel = ReadHeelHeight(player); heel && *heel > config_.minHeelHeight) {
            state.heelHeight = *heel;
        }

        const bool occupied = static_cast<bool>(player->GetOccupiedFurniture());
        const auto sit = ReadRawSitSleepState(player).value_or(0);
        if (occupied && (sit == 3 || sit == 7)) {
            state.phase = FurniturePhase::kSeated;
            state.stableMode = StablePoseMode::kNone;
        } else if (occupied) {
            state.phase = FurniturePhase::kEntering;
            state.stableMode = StablePoseMode::kNone;
        } else {
            state.phase = FurniturePhase::kNone;
            state.stableMode = StablePoseMode::kNone;
        }
        state.nextStateProbe = Clock::now();
        state.keepAliveUntil = Clock::now() + std::chrono::milliseconds(config_.stateKeepAliveMs);

        ScheduleReconcile(player, true);
        if (state.phase == FurniturePhase::kSeated) {
            LogPoseProbe(player, state, "POSTLOAD_RAW", true);
            state.stableMode = sit == 7 ? StablePoseMode::kSleeping : ClassifySittingPose(state.basePose);
            RebuildSolver(state, state.stableMode, "postload");
        }
        EvaluateFurnitureParity(player, state, "postload", true);
        Wake();
    }

    void HeelFixManager::HandleAttachmentSettled(RE::FormID actorID, RE::FormID armorID)
    {
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(actorID);
        if (!ShouldManage(actor)) {
            return;
        }

        auto* statePtr = GetOrAdmitState(actor, "armor-attach");
        if (!statePtr) {
            return;
        }
        auto& state = *statePtr;
        RefreshAnimationSink(actor);
        ReapplyRootTransforms(actor, state, "attach");

        auto heel = ReadHeelHeight(actor);
        const bool footwear = IsFootwearForm(armorID);
        if ((!heel || *heel <= config_.minHeelHeight) && !footwear && state.heelHeight > config_.minHeelHeight) {
            FullRefreshRaceMenu(actor, state, "accessory-missing-internal");
            heel = ReadHeelHeight(actor);
        }

        bool heelChanged = false;
        float oldHeel = state.heelHeight;
        if (heel && *heel > config_.minHeelHeight) {
            state.heelHeight = *heel;
            heelChanged = std::abs(oldHeel - state.heelHeight) > kEpsilon;
            if (heelChanged) {
                spdlog::debug("Heel {:08X}: {:.3f} -> {:.3f} after ArmorAddon attach", state.formID, oldHeel, state.heelHeight);
            }
        }

        const auto rawSit = ReadRawSitSleepState(actor).value_or(0);
        const bool stableFurnitureState = rawSit == 3 || rawSit == 7;

        if (state.correctionApplied && state.heelHeight > config_.minHeelHeight) {
            if (heelChanged && stableFurnitureState) {
                if (!state.hasBasePose) {
                    state.basePose = CapturePose(actor);
                    state.hasBasePose = state.basePose.valid;
                }
                const StablePoseMode mode = rawSit == 7 ?
                    StablePoseMode::kSleeping : ClassifySittingPose(state.basePose);
                RebuildSolver(state, mode, "post-attach-hot-swap");
                spdlog::debug(
                    "HeelHotSwap {:08X} [post-attach]: old={:.3f} new={:.3f} mode={} root={:.3f}",
                    state.formID,
                    oldHeel,
                    state.heelHeight,
                    StableModeName(mode),
                    state.solved.root);
                ApplySolvedCorrection(actor, state, "post-attach-hot-swap");
            } else if (heelChanged && !stableFurnitureState) {

                ApplyCorrection(actor, state, state.solved.root, "post-attach-maintain-exit");
            } else {
                ApplySolvedCorrection(actor, state, "post-attach-maintain");
            }
        }

        ScheduleReconcile(actor, footwear);
        Wake();
    }

    void HeelFixManager::OnAttach(
        RE::TESObjectREFR* refr,
        RE::TESObjectARMO* armor,
        RE::TESObjectARMA*,
        RE::NiAVObject*,
        bool isFirstPerson,
        RE::NiNode*,
        RE::NiNode*)
    {
        if (!refr || isFirstPerson) {
            return;
        }

        auto* actor = refr->As<RE::Actor>();
        if (!ShouldManage(actor)) {
            return;
        }

        const auto actorID = actor->GetFormID();
        const auto armorID = armor ? armor->GetFormID() : RE::FormID{ 0 };
        if (config_.debugLog && actor->IsPlayerRef()) {
            spdlog::debug("ArmorAddon OnAttach {:08X}: armor={:08X}; queueing root parity recovery", actorID, armorID);
        }

        if (auto* tasks = SKSE::GetTaskInterface()) {
            tasks->AddTask([actorID, armorID]() {
                HeelFixManager::GetSingleton().HandleAttachmentSettled(actorID, armorID);
            });
        }
    }

    RE::BSEventNotifyControl HeelFixManager::ProcessEvent(
        const RE::TESEquipEvent* event,
        RE::BSTEventSource<RE::TESEquipEvent>*)
    {
        if (!event || !event->actor) {
            return RE::BSEventNotifyControl::kContinue;
        }

        auto* actor = event->actor->As<RE::Actor>();
        if (!ShouldManage(actor)) {
            return RE::BSEventNotifyControl::kContinue;
        }

        const bool footwear = IsFootwearForm(event->baseObject);
        auto* statePtr = GetOrAdmitState(actor, "equip-event");
        if (!statePtr) {
            return RE::BSEventNotifyControl::kContinue;
        }
        auto& state = *statePtr;
        state.rootRecoveryPending = true;
        ScheduleReconcile(actor, footwear);
        if (config_.debugLog || actor->IsPlayerRef()) {
            spdlog::debug("EquipEvent {:08X}: form={:08X}, equipped={}, footwear={}",
                actor->GetFormID(), event->baseObject, event->equipped, footwear);
        }
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl HeelFixManager::ProcessEvent(
        const RE::TESFurnitureEvent* event,
        RE::BSTEventSource<RE::TESFurnitureEvent>*)
    {
        if (!event || !event->actor) {
            return RE::BSEventNotifyControl::kContinue;
        }

        auto* actor = event->actor->As<RE::Actor>();
        if (!ShouldManage(actor)) {
            return RE::BSEventNotifyControl::kContinue;
        }

        auto* statePtr = GetOrAdmitState(actor, "furniture-event");
        if (!statePtr) {
            return RE::BSEventNotifyControl::kContinue;
        }
        auto& state = *statePtr;
        RefreshAnimationSink(actor);
        const auto type = event->type.get();
        const auto now = Clock::now();

        if (type == RE::TESFurnitureEvent::FurnitureEventType::kEnter) {
            LogFurnitureTarget(actor, state, event->targetFurniture.get(), "ENTER");
            state.hasBasePose = false;
            state.basePose = {};
            state.solved = {};
            state.solvedHeelHeight = 0.0f;
            state.stableMode = StablePoseMode::kNone;
            state.contactProbePending = false;
            state.contactProbeReason.clear();
            state.contactSolveIteration = 0;
            state.contactLastMeanDZ = 0.0f;
            state.contactLastMeanDistance = 0.0f;
            state.contactAwaitingPropagation = false;
            state.contactPropagationReferenceMeanZ = 0.0f;
            state.contactPropagationWaits = 0;
            state.contactSettleUntil = {};
            state.contactBestAbsError = std::numeric_limits<float>::max();
            state.contactBestSpine = 0.0f;
            state.contactBestValid = false;
            state.contactSurfaceProbePending = false;
            state.contactSurfaceProbeAt = {};
            state.contactSurfaceProbeLogged = false;
            state.stablePoseVerifyPending = false;
            state.npcPoseSettleStartedAt = {};
            state.npcPoseSettleLastPose = {};
            state.npcPoseSettleHasLastPose = false;
            state.npcPoseSettleQuietSamples = 0;
            state.npcPoseSettleSamples = 0;
            state.npcChainHoldProbePending = false;
            state.npcChainHoldProbeStage = 0;
            state.phase = FurniturePhase::kEntering;
            state.phaseStarted = now;
            state.nextStateProbe = now;
            state.mtStateCount = 0;
            state.keepAliveUntil = now + std::chrono::milliseconds(config_.stateKeepAliveMs);

            SetCorrectionDirect(actor, state, false, "furniture-enter-no-fix");
            LogParityProbe(actor, state, "Furniture ENTER");
            spdlog::debug("Furniture ENTER {:08X}; phase=entering cachedHeel={:.3f}", state.formID, state.heelHeight);
            Wake();
        } else if (type == RE::TESFurnitureEvent::FurnitureEventType::kExit) {
            
            LogFurnitureTarget(actor, state, event->targetFurniture.get(), "EXIT");
            state.phase = FurniturePhase::kExiting;
            state.contactProbePending = false;
            state.contactProbeReason.clear();
            state.contactSolveIteration = 0;
            state.contactAwaitingPropagation = false;
            state.contactPropagationWaits = 0;
            state.contactBestValid = false;
            state.contactSurfaceProbePending = false;
            state.contactSurfaceProbeAt = {};
            state.contactSurfaceProbeLogged = false;
            state.stablePoseVerifyPending = false;
            state.npcPoseSettleLastPose = {};
            state.npcPoseSettleHasLastPose = false;
            state.npcPoseSettleQuietSamples = 0;
            state.npcPoseSettleSamples = 0;
            state.npcChainHoldProbePending = false;
            state.npcChainHoldProbeStage = 0;
            state.phaseStarted = now;
            state.nextStateProbe = now;
            state.mtStateCount = 0;
            state.keepAliveUntil = now + std::chrono::milliseconds(config_.stateKeepAliveMs);

            LogParityProbe(actor, state, "Furniture EXIT");
            spdlog::debug("Furniture EXIT {:08X}; phase=exiting keeping furniture correction", state.formID);
            Wake();
        }

        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl HeelFixManager::ProcessEvent(
        const SKSE::NiNodeUpdateEvent* event,
        RE::BSTEventSource<SKSE::NiNodeUpdateEvent>*)
    {
        if (!event || !event->reference) {
            return RE::BSEventNotifyControl::kContinue;
        }

        auto* actor = event->reference->As<RE::Actor>();
        if (!ShouldManage(actor)) {
            return RE::BSEventNotifyControl::kContinue;
        }

        auto* statePtr = GetOrAdmitState(actor, "ninode-update");
        if (!statePtr) {
            return RE::BSEventNotifyControl::kContinue;
        }
        auto& state = *statePtr;
        RefreshAnimationSink(actor);
        if (state.correctionApplied && state.heelHeight > config_.minHeelHeight) {
            ApplySolvedCorrection(actor, state, "NiNodeUpdate-maintain");
        } else if (state.phase == FurniturePhase::kNone) {
            ReapplyRootTransforms(actor, state, "NiNodeUpdate");
        }
        ScheduleReconcile(actor, false);
        return RE::BSEventNotifyControl::kContinue;
    }

    RE::BSEventNotifyControl HeelFixManager::ProcessEvent(
        const RE::BSAnimationGraphEvent* event,
        RE::BSTEventSource<RE::BSAnimationGraphEvent>*)
    {
        if (!event || !event->holder || !event->tag.c_str()) {
            return RE::BSEventNotifyControl::kContinue;
        }

        auto* actor = const_cast<RE::TESObjectREFR*>(event->holder)->As<RE::Actor>();
        if (!ShouldManage(actor)) {
            return RE::BSEventNotifyControl::kContinue;
        }

        auto* statePtr = GetOrAdmitState(actor, "animation-event");
        if (!statePtr) {
            return RE::BSEventNotifyControl::kContinue;
        }
        auto& state = *statePtr;
        const std::string_view tag(event->tag.c_str());

        const bool animatedCameraEvent =
            tag == "StartAnimatedCamera" ||
            tag == "StartAnimatedCameraDelta" ||
            tag == "EndAnimatedCameraDelta" ||
            tag == "EndAnimatedCamera" ||
            tag.find("AnimatedCamera") != std::string_view::npos ||
            tag.find("CameraDelta") != std::string_view::npos;
        if (animatedCameraEvent && config_.debugLog && actor->IsPlayerRef()) {
            spdlog::debug(
                "AnimatedCameraEvent {:08X}: tag='{}' phase={} mode={} heel={:.3f} correction={}",
                state.formID,
                tag,
                PhaseName(state.phase),
                StableModeName(state.stableMode),
                state.heelHeight,
                state.correctionApplied);
            LogCameraProbe(actor, state, std::string("animcam-") + std::string(tag));
        }

        const bool cameraEdgeEvent =
            tag == "PickNewIdle" ||
            tag == "IdleStop" ||
            tag == "IdleFurnitureExit" ||
            tag == "idleChairGetUp" ||
            tag.find("Furniture") != std::string_view::npos ||
            tag.find("Chair") != std::string_view::npos;
        if (cameraEdgeEvent && config_.debugLog && config_.enableCameraProbe && actor->IsPlayerRef()) {
            spdlog::debug(
                "FurnitureCameraEdge {:08X}: tag='{}' phase={} mode={} heel={:.3f} correction={}",
                state.formID,
                tag,
                PhaseName(state.phase),
                StableModeName(state.stableMode),
                state.heelHeight,
                state.correctionApplied);
            LogCameraProbe(actor, state, std::string("camera-edge-") + std::string(tag));
        }

        const bool sneakGraphEvent =
            tag.find("Sneak") != std::string_view::npos ||
            tag.find("sneak") != std::string_view::npos ||
            tag.find("Crouch") != std::string_view::npos ||
            tag.find("crouch") != std::string_view::npos;
        if (sneakGraphEvent && config_.debugLog && config_.enableSneakProbe && actor->IsPlayerRef()) {
            const auto* actorState = actor->AsActorState();
            const bool rawSneaking = actorState && actorState->IsSneaking();
            spdlog::debug(
                "SneakAnimEvent {:08X}: tag='{}' apiSneak={} rawStateSneak={} phase={} heel={:.3f}",
                state.formID,
                tag,
                actor->IsSneaking(),
                rawSneaking,
                PhaseName(state.phase),
                state.heelHeight);
            state.nextSneakProbe = Clock::now();
            state.keepAliveUntil = Clock::now() + std::chrono::milliseconds(config_.stateKeepAliveMs);
            Wake();
        }

        if (config_.debugLog && config_.logFurnitureAnimationEvents && actor->IsPlayerRef() &&
            state.phase != FurniturePhase::kNone) {
            spdlog::debug("FurnitureAnimEvent {:08X}: tag='{}' phase={}", state.formID, tag, PhaseName(state.phase));
        }

        if (state.phase == FurniturePhase::kEntering || state.phase == FurniturePhase::kExiting) {
            state.nextStateProbe = Clock::now();
            EvaluateFurnitureParity(actor, state, tag, false);
            Wake();
        } else if (tag == "SoundPlay.FSTSwimSwim") {
            LogParityProbe(actor, state, "SoundPlay.FSTSwimSwim");
        }

        return RE::BSEventNotifyControl::kContinue;
    }
}
