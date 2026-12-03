// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#include "PCH.h"
#include "RuntimeSupport.h"
#include "SEPostAnimationProbe.h"
#include "HeelFixManager.h"
#include "SittingGroundProbePolicy.h"
#include "SittingSeatProbePolicy.h"
#include "SittingSeatSolvePolicy.h"
#include "SittingExitHoldPolicy.h"

namespace TMS::RMHeelFix
{
    namespace
    {
        constexpr std::size_t kUpdateAnimationVFuncIndex = 0x7D;

        constexpr auto kRootNode = "NPC";
        constexpr auto kLeftThighNode = "NPC L Thigh [LThg]";
        constexpr auto kRightThighNode = "NPC R Thigh [RThg]";
        constexpr auto kLeftCalfNode = "NPC L Calf [LClf]";
        constexpr auto kRightCalfNode = "NPC R Calf [RClf]";
        constexpr auto kLeftFootNode = "NPC L Foot [Lft ]";
        constexpr auto kRightFootNode = "NPC R Foot [Rft ]";
        constexpr auto kLeftToeNode = "NPC L Toe0 [LToe]";
        constexpr auto kRightToeNode = "NPC R Toe0 [RToe]";

        constexpr float kPi = 3.14159265358979323846f;
        constexpr float kRadToDeg = 180.0f / kPi;
        constexpr float kDegToRad = kPi / 180.0f;
        constexpr float kEpsilon = 0.0001f;
        constexpr float kGroundRayStartAbove = 18.0f;
        constexpr float kGroundRayDepthBelow = 90.0f;
        constexpr float kGroundMinNormalZ = 0.45f;

        constexpr float kSeatedSettleSeconds = 0.25f;
        constexpr float kStandingCalibrationSettleSeconds = 0.35f;

        constexpr float kStandingCalibrationMinSupportNormalZ = 0.9961947f;
        constexpr float kStandingCalibrationMaxSlopeDegrees = 5.0f;
        constexpr float kStandingCalibrationDropStabilityTolerance = 0.50f;
        constexpr float kStandingCalibrationFallbackQualityPenalty = 0.25f;
        constexpr std::uint32_t kStandingCalibrationMinSamples = 6;

        constexpr float kFloorContactClearance = 0.0f;
        constexpr float kMinContactDirectionProbeDegrees = 0.50f;
        constexpr float kMinContactDirectionMinGain = 0.010f;
        constexpr float kVerticalKneeLiftThighGain = 1.00f;
        constexpr float kVerticalKneeLiftCalfCounterGain = -1.00f;
        constexpr float kAutoFootwearCheckSeconds = 0.50f;
        constexpr float kVisualRootFallbackMin = 0.50f;
        constexpr float kVisualRootFallbackTolerance = 1.25f;

        constexpr std::uint64_t kFrameLogWarmupCount = 4;
        constexpr std::uint64_t kDirectThighPrimaryLogInterval = 300;

        struct GroundHit
        {
            bool valid{ false };
            bool actorRefFallback{ false };
            float z{ 0.0f };
            float normalZ{ 0.0f };
            std::uint32_t refID{};
            std::uint32_t baseID{};
            int layer{ -1 };
            unsigned casts{};
            const char* reason{ "no-hit" };
        };

        struct SupportSurfaceSample
        {
            bool valid{ false };
            bool hasSupport{ false };
            bool onGround{ false };
            bool onStairs{ false };
            float normalZ{ -1.0f };
            float slopeDegrees{ 90.0f };
        };

        SupportSurfaceSample ReadSupportSurface(RE::PlayerCharacter* player)
        {
            SupportSurfaceSample out{};
            if (!player) {
                return out;
            }

            auto* controller = player->GetCharController();
            if (!controller) {
                return out;
            }

            out.hasSupport = controller->flags.any(RE::CHARACTER_FLAGS::kSupport);
            out.onStairs = controller->flags.any(RE::CHARACTER_FLAGS::kOnStairs);
            out.onGround = controller->context.currentState == RE::hkpCharacterStateType::kOnGround;

            const auto& normal = controller->supportNorm;
            const float lengthSq = normal.Dot3(normal);
            if (!std::isfinite(lengthSq) || lengthSq <= kEpsilon) {
                return out;
            }

            const float invLength = 1.0f / std::sqrt(lengthSq);
            const float rawNormalZ = normal.Dot3(RE::hkVector4{ 0.0f, 0.0f, 1.0f, 0.0f }) * invLength;
            if (!std::isfinite(rawNormalZ)) {
                return out;
            }

            out.normalZ = std::clamp(rawNormalZ, -1.0f, 1.0f);
            out.slopeDegrees = std::acos(out.normalZ) * kRadToDeg;
            out.valid = std::isfinite(out.slopeDegrees);
            return out;
        }

        RE::NiAVObject* FindNode(RE::PlayerCharacter* player, const char* nodeName)
        {
            auto* root = player ? player->Get3D() : nullptr;
            return root && nodeName ? root->GetObjectByName(RE::BSFixedString(nodeName)) : nullptr;
        }

        RE::NiPoint3 Add(const RE::NiPoint3& a, const RE::NiPoint3& b)
        {
            return { a.x + b.x, a.y + b.y, a.z + b.z };
        }

        RE::NiPoint3 Sub(const RE::NiPoint3& a, const RE::NiPoint3& b)
        {
            return { a.x - b.x, a.y - b.y, a.z - b.z };
        }

        RE::NiPoint3 Scale(const RE::NiPoint3& v, float s)
        {
            return { v.x * s, v.y * s, v.z * s };
        }

        float Dot(const RE::NiPoint3& a, const RE::NiPoint3& b)
        {
            return a.x * b.x + a.y * b.y + a.z * b.z;
        }

        float Length(const RE::NiPoint3& v)
        {
            return std::sqrt(Dot(v, v));
        }

        float LengthXY(const RE::NiPoint3& v)
        {
            return std::sqrt(v.x * v.x + v.y * v.y);
        }

        float ShankTiltFromWorldVertical(RE::NiAVObject* calf, RE::NiAVObject* foot)
        {
            if (!calf || !foot) {
                return 999.0f;
            }
            const auto shank = Sub(foot->world.translate, calf->world.translate);
            const float length = Length(shank);
            if (!std::isfinite(length) || length <= kEpsilon) {
                return 999.0f;
            }
            const float verticalCos = std::clamp(std::abs(shank.z) / length, 0.0f, 1.0f);
            return std::acos(verticalCos) * kRadToDeg;
        }

        RE::NiPoint3 NormalizeXY(const RE::NiPoint3& v)
        {
            const float len = LengthXY(v);
            if (len <= kEpsilon) {
                return { 0.0f, 1.0f, 0.0f };
            }
            return { v.x / len, v.y / len, 0.0f };
        }

        RE::NiMatrix3 MakeLocalXRotation(float degrees)
        {
            const float radians = degrees * kDegToRad;
            const float c = std::cos(radians);
            const float s = std::sin(radians);

            RE::NiMatrix3 out{};
            auto& m = out.entry;
            m[0][0] = 1.0f; m[0][1] = 0.0f; m[0][2] = 0.0f;
            m[1][0] = 0.0f; m[1][1] = c;    m[1][2] = -s;
            m[2][0] = 0.0f; m[2][1] = s;    m[2][2] = c;
            return out;
        }

        RE::NiMatrix3 Multiply(const RE::NiMatrix3& a, const RE::NiMatrix3& b)
        {
            RE::NiMatrix3 out{};
            for (std::size_t r = 0; r < 3; ++r) {
                for (std::size_t c = 0; c < 3; ++c) {
                    out.entry[r][c] =
                        a.entry[r][0] * b.entry[0][c] +
                        a.entry[r][1] * b.entry[1][c] +
                        a.entry[r][2] * b.entry[2][c];
                }
            }
            return out;
        }

        bool ApplyDirectLocalThighDelta(RE::PlayerCharacter* player, float leftDegrees, float rightDegrees)
        {
            auto* left = FindNode(player, kLeftThighNode);
            auto* right = FindNode(player, kRightThighNode);
            if (!left || !right) {
                return false;
            }

            left->local.rotate = Multiply(left->local.rotate, MakeLocalXRotation(leftDegrees));
            right->local.rotate = Multiply(right->local.rotate, MakeLocalXRotation(rightDegrees));
            return true;
        }

        bool ApplyDirectLocalCalfDelta(RE::PlayerCharacter* player, float leftDegrees, float rightDegrees)
        {
            auto* left = FindNode(player, kLeftCalfNode);
            auto* right = FindNode(player, kRightCalfNode);
            if (!left || !right) {
                return false;
            }

            left->local.rotate = Multiply(left->local.rotate, MakeLocalXRotation(leftDegrees));
            right->local.rotate = Multiply(right->local.rotate, MakeLocalXRotation(rightDegrees));
            return true;
        }

        bool ForceRootWorldPropagation(RE::PlayerCharacter* player)
        {
            auto* root = player ? player->Get3D() : nullptr;
            if (!root) {
                return false;
            }
            RE::NiUpdateData updateData{};
            root->UpdateWorldData(std::addressof(updateData));
            return true;
        }

        StandingSurfaceProbe::Hit CastVerticalContact(RE::TES* tes, float unit,
            const RE::NiPoint3& point, float from, float to)
        {
            StandingSurfaceProbe::Hit hit{};
            RE::bhkPickData pick{};
            pick.rayInput.from = RE::hkVector4{ point.x * unit, point.y * unit, from * unit, 0.0f };
            pick.rayInput.to = RE::hkVector4{ point.x * unit, point.y * unit, to * unit, 0.0f };
            pick.rayInput.filterInfo.filter = static_cast<std::uint32_t>(RE::COL_LAYER::kLOS);
            tes->Pick(pick);
            const auto* collidable = pick.rayOutput.rootCollidable;
            if (!collidable) {
                return hit;
            }
            const float fraction = pick.rayOutput.hitFraction;
            if (!std::isfinite(fraction) || fraction < 0.0f || fraction > 1.0f) {
                hit.malformed = true;
                return hit;
            }
            hit.z = from + (to - from) * fraction;
            hit.normalZ = pick.rayOutput.normal.Dot3(RE::hkVector4{ 0.0f, 0.0f, 1.0f, 0.0f });
            const auto layer = collidable->GetCollisionLayer();
            hit.layer = static_cast<int>(layer);
            using L = RE::COL_LAYER;
            switch (layer) {
            case L::kBiped: case L::kCharController: case L::kDeadBip: case L::kBipedNoCC:
            case L::kWeapon: case L::kDebrisSmall: case L::kDebrisLarge:
            case L::kTransparentSmallAnim: case L::kTrigger:
                hit.ignored = true;
                break;
            default:
                break;
            }

            if (from > to && layer == L::kClutter && hit.normalZ < 0.95f) {
                hit.ignored = true;
            }
            if (auto* ref = RE::TESHavokUtilities::FindCollidableRef(*collidable)) {
                hit.refID = ref->GetFormID();
                if (auto* base = ref->GetObjectReference()) {
                    hit.baseID = base->GetFormID();
                }
                hit.ignored = hit.ignored || ref->Is(RE::FormType::ActorCharacter);
            }
            hit.valid = true;
            return hit;
        }

        GroundHit RaycastGroundAt(RE::PlayerCharacter* player, const RE::NiPoint3& point,
            const char* phase = nullptr, const char* endpoint = nullptr, float estimatedSoleZ = 0.0f,
            const GroundHit* currentHeelSupport = nullptr,
            const SittingGroundProbe::SupportReference* confirmed = nullptr)
        {
            GroundHit out{};
            auto* tes = RE::TES::GetSingleton();
            const float unit = RE::bhkWorld::GetWorldScale();
            if (!player || !tes || !std::isfinite(unit) || unit <= 0.0f ||
                !std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z)) {
                out.reason = "invalid-context";
                return out;
            }
            struct RayStep
            {
                float from{};
                float to{};
                StandingSurfaceProbe::Hit hit{};
            };

            std::optional<std::array<RayStep, 30>> trace;
            unsigned traceCount = 0;
            if (phase && endpoint && spdlog::get_level() <= spdlog::level::debug) {
                trace.emplace();
            }
            auto cast = [&](float from, float to) {
                const auto hit = CastVerticalContact(tes, unit, point, from, to);
                if (trace && traceCount < trace->size()) {
                    (*trace)[traceCount++] = { from, to, hit };
                }
                return hit;
            };
            const SittingGroundProbe::PenetrationContext context{
                currentHeelSupport && currentHeelSupport->valid,
                currentHeelSupport ? currentHeelSupport->z : 0.0f,
                player->GetPosition().z, estimatedSoleZ
            };
            const auto result = SittingGroundProbe::FindSupport(point.z,
                kGroundRayStartAbove, kGroundRayDepthBelow, kGroundMinNormalZ, cast, context, confirmed);
            out.reason = result.reason;
            out.casts = result.casts;
            if (result.hit.valid) {
                out.valid = true;
                out.z = result.hit.z;
                out.normalZ = result.hit.normalZ;
                out.refID = result.hit.refID;
                out.baseID = result.hit.baseID;
                out.layer = result.hit.layer;
            }
            const bool recoveredSupport = std::string_view{ result.reason } == "penetrated-support";
            if (trace && recoveredSupport) {
                spdlog::debug("P4.2.2 GroundRecovery [{}] {}: topZ={:.3f} heelZ={:.3f} anchorZ={:.3f} soleZ={:.3f} refZ={:.3f} ref={:08X} base={:08X} casts={} reason={}",
                    phase, endpoint, out.z, context.heelZ, point.z, estimatedSoleZ, context.actorRefZ,
                    out.refID, out.baseID, out.casts, result.reason);
            }
            if (trace && (!out.valid || recoveredSupport)) {
                spdlog::debug("P4.1 GroundTrace [{}] {}: anchor=({:.3f},{:.3f},{:.3f}) soleZ={:.3f} refZ={:.3f} top={:.3f} bottom={:.3f} unit={:.8f} casts={} skipped={} overhangs={} reason={}",
                    phase, endpoint, point.x, point.y, point.z, estimatedSoleZ, player->GetPosition().z,
                    point.z + kGroundRayStartAbove, point.z - kGroundRayDepthBelow,
                    unit, result.casts, result.skipped, result.overhangs, result.reason);
                for (unsigned i = 0; i < traceCount; ++i) {
                    const auto& step = (*trace)[i];
                    const auto& hit = step.hit;
                    spdlog::debug("P4.1 GroundTraceStep [{}] {}: step={} dir={} from={:.3f} to={:.3f} rawHit={} malformed={} hitZ={:.3f} normalZ={:.4f} layer={} ref={:08X} base={:08X} ignored={} normalRejected={}",
                        phase, endpoint, i + 1, step.from > step.to ? "down" : "up", step.from, step.to,
                        hit.valid, hit.malformed, hit.z, hit.normalZ, hit.layer, hit.refID, hit.baseID,
                        hit.ignored, hit.valid && step.from > step.to && std::isfinite(hit.normalZ) && hit.normalZ < kGroundMinNormalZ);
                }
            }
            return out;
        }

        void LogGroundPoint(const char* phase, const char* label, const GroundHit& hit, float referenceZ)
        {
            spdlog::debug("P4 GroundPoint [{}] {}: valid={} z={:.3f} refZ={:.3f} delta={:.3f} normalZ={:.4f} layer={} ref={:08X} base={:08X} casts={} reason={}",
                phase, label, hit.valid, hit.z, referenceZ, hit.valid ? hit.z - referenceZ : 0.0f,
                hit.normalZ, hit.layer, hit.refID, hit.baseID, hit.casts, hit.reason);
        }

        SEPostAnimationProbe::SeatSample ProbeSittingSeat(RE::PlayerCharacter* player, const char* phase)
        {
            if (!player) {
                return {};
            }
            auto* tes = RE::TES::GetSingleton();
            const float unit = RE::bhkWorld::GetWorldScale();
            auto* pelvis = FindNode(player, "NPC Pelvis [Pelv]");
            auto* leftHip = FindNode(player, kLeftThighNode);
            auto* rightHip = FindNode(player, kRightThighNode);
            auto* leftKnee = FindNode(player, kLeftCalfNode);
            auto* rightKnee = FindNode(player, kRightCalfNode);
            const auto furniture = player->GetOccupiedFurniture().get();
            const auto finitePoint = [](const RE::NiPoint3& p) {
                return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
            };
            if (!tes || !std::isfinite(unit) || unit <= 0.0f || !furniture ||
                !pelvis || !leftHip || !rightHip || !leftKnee || !rightKnee ||
                !finitePoint(pelvis->world.translate) || !finitePoint(leftHip->world.translate) ||
                !finitePoint(rightHip->world.translate) || !finitePoint(leftKnee->world.translate) ||
                !finitePoint(rightKnee->world.translate)) {
                spdlog::debug("P4.1 SeatSummary [{}]: valid=false reason=missing-context-or-bones policy=probe-only", phase);
                return {};
            }
            const auto refID = furniture->GetFormID();
            const auto* base = furniture->GetObjectReference();
            const auto baseID = base ? base->GetFormID() : 0u;
            const auto p = pelvis->world.translate;
            const auto l = leftHip->world.translate;
            const auto r = rightHip->world.translate;
            const auto mid = Scale(Add(l, r), 0.5f);
            auto forward = Sub(Scale(Add(leftKnee->world.translate, rightKnee->world.translate), 0.5f), mid);
            forward.z = 0.0f;
            const float forwardLength = LengthXY(forward);
            const float hipWidth = LengthXY(Sub(l, r));
            const bool rearValid = std::isfinite(forwardLength) && forwardLength > 1.0f &&
                std::isfinite(hipWidth) && hipWidth > 1.0f;
            const float rearDistance = rearValid ? std::clamp(hipWidth * 0.35f, 2.0f, 6.0f) : 0.0f;
            const auto rear = rearValid ? Scale(forward, -rearDistance / forwardLength) : RE::NiPoint3{};
            const std::array<RE::NiPoint3, 7> anchors{ p, l, r, mid, Add(l, rear), Add(r, rear), Add(mid, rear) };
            constexpr std::array<const char*, 7> labels{ "pelvis", "left-hip", "right-hip", "hip-center", "left-rear", "right-rear", "rear-center" };
            std::array<StandingSurfaceProbe::Hit, 7> hits{};
            std::array<RE::NiPoint3, 7> sampled{};
            unsigned used = 0;
            unsigned casts = 0;
            unsigned accepted = 0;
            unsigned matched = 0;
            spdlog::debug("P4.1 SeatBegin [{}]: actor={:08X} occupiedRef={:08X} occupiedBase={:08X} pelvis=({:.3f},{:.3f},{:.3f}) leftHipZ={:.3f} rightHipZ={:.3f} refZ={:.3f} rearDistance={:.3f} rayTop={:.3f} rayBottom={:.3f} policy=probe-only",
                phase, player->GetFormID(), refID, baseID, p.x, p.y, p.z, l.z, r.z, player->GetPosition().z,
                rearDistance, p.z + SittingSeatProbe::kAbove, p.z - SittingSeatProbe::kBelow);
            for (std::size_t i = 0; i < anchors.size(); ++i) {
                if (i >= 4 && !rearValid) {
                    continue;
                }
                const auto& point = anchors[i];
                bool duplicate = false;
                for (unsigned j = 0; j < used; ++j) {
                    if (LengthXY(Sub(point, sampled[j])) < 0.5f) {
                        duplicate = true;
                        break;
                    }
                }
                if (duplicate) {
                    continue;
                }
                sampled[used++] = point;
                const auto result = SittingSeatProbe::Find(p.z, [&](float from, float to) {
                    return CastVerticalContact(tes, unit, point, from, to);
                });
                hits[i] = result.hit;
                casts += result.casts;
                const auto& hit = result.hit;
                const bool same = hit.valid && hit.refID == refID;
                accepted += hit.valid ? 1u : 0u;
                matched += same ? 1u : 0u;
                if (spdlog::get_level() <= spdlog::level::debug) spdlog::debug("P4.1 SeatRay [{}] {}: xy=({:.3f},{:.3f}) anchorZ={:.3f} valid={} hitZ={:.3f} pelvisGap={:.3f} anchorGap={:.3f} normalZ={:.4f} ref={:08X} base={:08X} layer={} occupiedMatch={} casts={} skipped={} reason={}",
                    phase, labels[i], point.x, point.y, point.z, hit.valid, hit.z,
                    hit.valid ? p.z - hit.z : 0.0f, hit.valid ? point.z - hit.z : 0.0f,
                    hit.normalZ, hit.refID, hit.baseID, hit.layer, same, result.casts, result.skipped, result.reason);
            }
            const auto summary = SittingSeatProbe::Summarize(hits, refID);

            const float hipCenterGap = SittingSeatSolve::HipCenterGap(l.z, r.z, summary.z);
            spdlog::debug("P4.1 SeatSummary [{}]: rays={} casts={} accepted={} occupiedHits={} cluster={} clusterRef={:08X} occupiedMatch={} valid={} seatZ={:.3f} spread={:.3f} pelvisZ={:.3f} pelvisGap={:.3f} leftHipGap={:.3f} rightHipGap={:.3f} hipCenterGap={:.3f} classification={} policy=probe-only",
                phase, used, casts, accepted, matched, summary.count, summary.refID, summary.matched, summary.valid,
                summary.z, summary.spread, p.z, summary.valid ? p.z - summary.z : 0.0f,
                summary.valid ? l.z - summary.z : 0.0f, summary.valid ? r.z - summary.z : 0.0f,
                summary.valid ? hipCenterGap : 0.0f,
                !summary.valid ? "insufficient" : summary.matched ? "occupied-surface-candidate" : "unverified-surface-candidate");
            return { summary.valid && summary.matched, summary.refID, summary.z,
                hipCenterGap, pelvis->world.scale };
        }

        bool BuildWorldVerticalShoeAnchors(
            RE::NiAVObject* foot,
            RE::NiAVObject* toe,
            float backRatio,
            RE::NiPoint3& outHeelAnchor,
            RE::NiPoint3& outToeAnchor)
        {
            if (!foot || !toe) {
                return false;
            }

            const auto footToToe = Sub(toe->world.translate, foot->world.translate);
            const float footToToeLength = Length(footToToe);
            if (!std::isfinite(footToToeLength) || footToToeLength <= 0.25f) {
                return false;
            }

            const auto forwardXY = NormalizeXY(footToToe);
            const float backDistance = footToToeLength * std::clamp(backRatio, 0.0f, 0.80f);
            outHeelAnchor = {
                foot->world.translate.x - forwardXY.x * backDistance,
                foot->world.translate.y - forwardXY.y * backDistance,
                foot->world.translate.z
            };
            outToeAnchor = toe->world.translate;

            return std::isfinite(outHeelAnchor.x) && std::isfinite(outHeelAnchor.y) && std::isfinite(outHeelAnchor.z) &&
                   std::isfinite(outToeAnchor.x) && std::isfinite(outToeAnchor.y) && std::isfinite(outToeAnchor.z);
        }

        bool BuildStandingShoeContactBaseline(
            RE::PlayerCharacter* player,
            const char* footName,
            const char* toeName,
            float backRatio,
            float& outHeelVerticalDrop,
            float& outToeVerticalDrop,
            GroundHit& outHeelGround,
            GroundHit& outToeGround)
        {
            auto* foot = FindNode(player, footName);
            auto* toe = FindNode(player, toeName);
            RE::NiPoint3 heelAnchor{};
            RE::NiPoint3 toeAnchor{};
            if (!BuildWorldVerticalShoeAnchors(foot, toe, backRatio, heelAnchor, toeAnchor)) {
                return false;
            }

            outHeelGround = RaycastGroundAt(player, heelAnchor);
            outToeGround = RaycastGroundAt(player, toeAnchor);
            if (!outHeelGround.valid || !outToeGround.valid) {
                return false;
            }

            outHeelVerticalDrop = heelAnchor.z - outHeelGround.z;
            outToeVerticalDrop = toeAnchor.z - outToeGround.z;
            return std::isfinite(outHeelVerticalDrop) && std::isfinite(outToeVerticalDrop);
        }

        float ReadContactScaleSignature(RE::PlayerCharacter* player)
        {
            if (!player) {
                return 0.0f;
            }
            float sum = 0.0f;
            std::uint32_t count = 0;
            if (auto* left = FindNode(player, kLeftFootNode); left && std::isfinite(left->world.scale) && left->world.scale > kEpsilon) {
                sum += left->world.scale;
                ++count;
            }
            if (auto* right = FindNode(player, kRightFootNode); right && std::isfinite(right->world.scale) && right->world.scale > kEpsilon) {
                sum += right->world.scale;
                ++count;
            }
            if (count > 0) {
                return sum / static_cast<float>(count);
            }
            if (auto* root = FindNode(player, kRootNode); root && std::isfinite(root->world.scale) && root->world.scale > kEpsilon) {
                return root->world.scale;
            }
            return 0.0f;
        }

        const char* ModeName(SEPostAnimationProbe::Mode mode)
        {
            switch (mode) {
            case SEPostAnimationProbe::Mode::kAutoHeelClearance:
                return "AUTO_SHOE_CONTACT_WORLD_VERTICAL";
            default:
                return "DISABLED";
            }
        }
    }

    SEPostAnimationProbe& SEPostAnimationProbe::GetSingleton()
    {
        static SEPostAnimationProbe singleton;
        return singleton;
    }

    bool SEPostAnimationProbe::IsAvailable() const
    {
        const auto version = REL::Module::get().version();
        return RuntimeSupport::IsSupported(version);
    }

    std::uint32_t SEPostAnimationProbe::ReadRawSitSleepState(RE::Actor* actor) const noexcept
    {
        if (!actor) {
            return 0;
        }
        const auto* actorState = actor->AsActorState();
        if (!actorState) {
            return 0;
        }
        return static_cast<std::uint32_t>(actorState->actorState1.sitSleepState);
    }

    bool SEPostAnimationProbe::ShouldSuppressProductionLegs(RE::Actor* actor) const noexcept
    {
        if (!runtimeEnabled_.load(std::memory_order_acquire) || !actor || !actor->IsPlayerRef() || !IsInstalled()) {
            return false;
        }

        const auto mode = mode_.load(std::memory_order_acquire);
        if (mode == Mode::kDisabled) {
            return false;
        }

        const auto rawSit = ReadRawSitSleepState(actor);
        if (rawSit != 2u && rawSit != 3u && rawSit != 4u) {
            return false;
        }

        if (mode == Mode::kAutoHeelClearance) {
            return HeelFixManager::GetSingleton().GetPlayerPoseOwner() ==
                   HeelFixManager::PlayerPoseOwner::kSeated;
        }

        return true;
    }

    void SEPostAnimationProbe::ResetSeatedGate(std::string_view reason, bool logTransition)
    {
        const bool wasOpen = seatedGateOpen_.exchange(false, std::memory_order_acq_rel);
        exitHoldLogged_.store(false, std::memory_order_release);
        seatedStableSeconds_.store(0.0f, std::memory_order_release);
        {
            std::scoped_lock lock(autoMutex_);
            leftAuto_.currentDeltaDeg = 0.0f;
            rightAuto_.currentDeltaDeg = 0.0f;
            leftAuto_.thighAssistDeltaDeg = 0.0f;
            rightAuto_.thighAssistDeltaDeg = 0.0f;
            leftAuto_.contactEffortDeg = 0.0f;
            rightAuto_.contactEffortDeg = 0.0f;
            leftAuto_.thighAssistActive = false;
            rightAuto_.thighAssistActive = false;
            leftAuto_.thighContactOwned = false;
            rightAuto_.thighContactOwned = false;
            leftAuto_.thighContactDirectionValid = false;
            rightAuto_.thighContactDirectionValid = false;
            leftAuto_.thighContactRaiseSign = 0.0f;
            rightAuto_.thighContactRaiseSign = 0.0f;
            leftAuto_.thighContactProbePhase = 0;
            rightAuto_.thighContactProbePhase = 0;
            leftAuto_.thighContactProbeBaselineLowest = 0.0f;
            rightAuto_.thighContactProbeBaselineLowest = 0.0f;
            leftAuto_.thighContactProbeFailed = false;
            rightAuto_.thighContactProbeFailed = false;
            leftAuto_.thighContactLastLowest = 0.0f;
            rightAuto_.thighContactLastLowest = 0.0f;
            leftAuto_.furnitureSessionLeader = false;
            rightAuto_.furnitureSessionLeader = false;
            leftAuto_.seatedHeelSupport = {};
            leftAuto_.seatedToeSupport = {};
            rightAuto_.seatedHeelSupport = {};
            rightAuto_.seatedToeSupport = {};
            leftAuto_.seatedFinalRetries = 0;
            rightAuto_.seatedFinalRetries = 0;
            leftAuto_.seatedSupportReuses = rightAuto_.seatedSupportReuses = 0;
            leftAuto_.seatedSupportCasts = rightAuto_.seatedSupportCasts = 0;
            leftAuto_.furnitureSessionLocked = false;
            rightAuto_.furnitureSessionLocked = false;
            leftAuto_.furnitureSessionEffortDeg = 0.0f;
            rightAuto_.furnitureSessionEffortDeg = 0.0f;
            leftAuto_.furnitureSessionLockReason = FurnitureSessionLockReason::kNone;
            rightAuto_.furnitureSessionLockReason = FurnitureSessionLockReason::kNone;
            leftAuto_.secondaryEndpointAssistActive = false;
            leftAuto_.supportAnchorReleaseActive = false;
            rightAuto_.secondaryEndpointAssistActive = false;
            rightAuto_.supportAnchorReleaseActive = false;
            leftAuto_.heelGroundValid = false;
            leftAuto_.toeGroundValid = false;
            rightAuto_.heelGroundValid = false;
            rightAuto_.toeGroundValid = false;
            leftAuto_.hasHeelGroundReference = false;
            leftAuto_.hasToeGroundReference = false;
            rightAuto_.hasHeelGroundReference = false;
            rightAuto_.hasToeGroundReference = false;
            leftAuto_.activeContact = ContactChoice::kNone;
            rightAuto_.activeContact = ContactChoice::kNone;
            leftAuto_.pendingContact = ContactChoice::kNone;
            rightAuto_.pendingContact = ContactChoice::kNone;
            leftAuto_.pendingContactSeconds = 0.0f;
            rightAuto_.pendingContactSeconds = 0.0f;
            leftAuto_.nearContactHold = false;
            rightAuto_.nearContactHold = false;
            leftAuto_.dualPenetrationGuardActive = false;
            rightAuto_.dualPenetrationGuardActive = false;
        }
        if (logTransition && wasOpen) {
            spdlog::debug("SE/AE PostAnimSeatGate CLOSE: reason={} verticalKneeLiftReset=true sessionLockReset=true", reason);
        }
    }

    SEPostAnimationProbe::AutoTelemetry SEPostAnimationProbe::GetAutoTelemetry() const
    {
        std::scoped_lock lock(autoMutex_);
        AutoTelemetry out{};
        out.leftCalibrated = leftAuto_.calibrated;
        out.rightCalibrated = rightAuto_.calibrated;
        return out;
    }

    void SEPostAnimationProbe::ResetStandingCalibrationCandidate() noexcept
    {
        standingCalibrationCandidateActive_ = false;
        standingCalibrationCandidateSeconds_ = 0.0f;
        standingCalibrationCandidateSamples_ = 0;
        standingCalibrationCandidateSumDrops_.fill(0.0f);
        standingCalibrationCandidateMinDrops_.fill(0.0f);
        standingCalibrationCandidateMaxDrops_.fill(0.0f);
        standingCalibrationCandidateLastGroundZ_.fill(0.0f);
        standingCalibrationCandidateMaxGroundSpread_ = 0.0f;
        standingCalibrationCandidateMinSupportNormalZ_ = 1.0f;
        standingCalibrationCandidateMaxSlopeDegrees_ = 0.0f;
        standingCalibrationCandidateFallbackMode_ = false;

    }

    void SEPostAnimationProbe::ResetActiveCalibration()
    {
        {
            std::scoped_lock lock(autoMutex_);
            leftAuto_ = {};
            rightAuto_ = {};
        }
        standingCalibrationTicks_.store(0, std::memory_order_release);
        ResetStandingCalibrationCandidate();
        autoCalibrationSignatureValid_.store(false, std::memory_order_release);
        autoCalibrationRaceFormID_.store(0, std::memory_order_release);
        autoCalibrationSkeletonScale_.store(0.0f, std::memory_order_release);
        autoCalibrationHeelHeight_.store(0.0f, std::memory_order_release);
        calibrationPendingFurnitureSkipLogged_ = false;
        ResetSeatedGate("calibration-reset", false);
        spdlog::debug("SE/AE AutoShoeContact active calibration reset; session cache preserved");
    }

    void SEPostAnimationProbe::ClearSessionCalibration(std::string_view reason)
    {
        std::size_t cleared = 0;
        {
            std::scoped_lock lock(sessionCalibrationMutex_);
            cleared = sessionCalibrationCache_.size();
            sessionCalibrationCache_.clear();
        }
        ResetActiveCalibration();
        spdlog::info(
            "SE/AE AutoShoeContact SESSION_CACHE_CLEAR: reason={} entriesCleared={}",
            reason, cleared);
    }

    void SEPostAnimationProbe::ResetAutoCalibration(std::string_view reason)
    {
        ClearSessionCalibration(reason);
    }

    bool SEPostAnimationProbe::TryApplySessionCalibration(
        RE::PlayerCharacter* player,
        float heelHeight,
        std::string_view reason)
    {
        if (!player || !std::isfinite(heelHeight) || heelHeight <= kEpsilon) {
            return false;
        }

        const auto* footwear = player->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kFeet, false);
        if (!footwear) return false;
        const auto footwearFormID = static_cast<std::uint32_t>(footwear->GetFormID());
        const auto* race = player->GetRace();
        const std::uint32_t raceFormID = race ? static_cast<std::uint32_t>(race->GetFormID()) : 0u;
        const float scaleSignature = ReadContactScaleSignature(player);
        if (!std::isfinite(scaleSignature) || scaleSignature <= kEpsilon) {
            return false;
        }

        std::optional<SessionCalibrationEntry> hit;
        std::size_t cacheSize = 0;
        {
            std::scoped_lock lock(sessionCalibrationMutex_);
            cacheSize = sessionCalibrationCache_.size();
            for (const auto& entry : sessionCalibrationCache_) {
                if (entry.footwearFormID == footwearFormID && entry.raceFormID == raceFormID &&
                    std::abs(entry.skeletonScale - scaleSignature) <= 0.001f &&
                    std::abs(entry.heelHeight - heelHeight) <= 0.01f) {
                    hit = entry;
                    break;
                }
            }
        }

        if (!hit) {
            return false;
        }

        {
            std::scoped_lock lock(autoMutex_);
            leftAuto_ = {};
            rightAuto_ = {};
            leftAuto_.heelVerticalDrop = hit->drops[0];
            leftAuto_.toeVerticalDrop = hit->drops[1];
            leftAuto_.calibrated = true;
            rightAuto_.heelVerticalDrop = hit->drops[2];
            rightAuto_.toeVerticalDrop = hit->drops[3];
            rightAuto_.calibrated = true;
        }

        ResetStandingCalibrationCandidate();
        autoCalibrationRaceFormID_.store(raceFormID, std::memory_order_release);
        autoCalibrationSkeletonScale_.store(scaleSignature, std::memory_order_release);
        autoCalibrationHeelHeight_.store(heelHeight, std::memory_order_release);
        autoCalibrationSignatureValid_.store(true, std::memory_order_release);
        calibrationPendingFurnitureSkipLogged_ = false;

        spdlog::info(
            "SE/AE AutoShoeContact CALIBRATION_CACHE_HIT: actor={:08X} reason={} entries={} footwear={:08X} race={:08X} scale={:.4f} heelHeight={:.3f} "
            "L(Hdrop={:.3f} Tdrop={:.3f}) R(Hdrop={:.3f} Tdrop={:.3f}) sourceGroundMode={}",
            static_cast<std::uint32_t>(player->GetFormID()),
            reason, cacheSize, footwearFormID, raceFormID, scaleSignature, heelHeight,
            hit->drops[0], hit->drops[1], hit->drops[2], hit->drops[3],
            hit->fallbackMode ? "ACTOR_REF_FALLBACK" : "REAL_GROUND");
        return true;
    }

    void SEPostAnimationProbe::StoreSessionCalibration(
        std::uint32_t footwearFormID,
        std::uint32_t raceFormID,
        float skeletonScale,
        float heelHeight,
        const std::array<float, 4>& drops,
        bool fallbackMode)
    {
        if (!footwearFormID || !std::isfinite(skeletonScale) || !std::isfinite(heelHeight)) {
            return;
        }

        std::scoped_lock lock(sessionCalibrationMutex_);
        for (auto& entry : sessionCalibrationCache_) {
            if (entry.footwearFormID == footwearFormID && entry.raceFormID == raceFormID &&
                std::abs(entry.skeletonScale - skeletonScale) <= 0.001f &&
                std::abs(entry.heelHeight - heelHeight) <= 0.01f) {
                entry.drops = drops;
                entry.fallbackMode = fallbackMode;
                return;
            }
        }

        SessionCalibrationEntry entry{};
        entry.footwearFormID = footwearFormID;
        entry.raceFormID = raceFormID;
        entry.skeletonScale = skeletonScale;
        entry.heelHeight = heelHeight;
        entry.drops = drops;
        entry.fallbackMode = fallbackMode;
        sessionCalibrationCache_.push_back(entry);
    }

    bool SEPostAnimationProbe::Install()
    {
        if (!IsAvailable()) {
            return false;
        }
        if (installed_.exchange(true, std::memory_order_acq_rel)) {
            return true;
        }

        REL::Relocation<std::uintptr_t> playerVTable{ RE::VTABLE_PlayerCharacter[0] };
        original_ = playerVTable.write_vfunc(kUpdateAnimationVFuncIndex, Thunk);

        spdlog::info(
            "SE/AE PostAnimationContact HOOK INSTALLED: target=PlayerCharacter primary vtable index=0x{:X} initialMode=disabled (automatic activation after footwear detection)",
            kUpdateAnimationVFuncIndex);
        return true;
    }

    void SEPostAnimationProbe::SetRuntimeEnabled(bool enabled)
    {
        const bool old = runtimeEnabled_.exchange(enabled, std::memory_order_acq_rel);
        if (old == enabled) {
            return;
        }
        if (!enabled) {
            Disable();
            autoFootwearActive_.store(false, std::memory_order_release);
            autoFootwearFormID_.store(0, std::memory_order_release);
            autoFootwearInitialized_ = false;
            spdlog::info("MasterGate: PostAnimation layer DISABLED; hook remains passive");
            return;
        }
        autoFootwearInitialized_ = false;
        autoFootwearCheckAccumulator_ = kAutoFootwearCheckSeconds;
        spdlog::info("MasterGate: PostAnimation layer ENABLED; waiting for active heel");
    }

    void SEPostAnimationProbe::Disable()
    {
        const auto oldMode = mode_.exchange(Mode::kDisabled, std::memory_order_acq_rel);
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto formID = player ? static_cast<std::uint32_t>(player->GetFormID()) : 0u;

        if (player) {
            RestoreVisualRootFallback(player, "probe-disabled");
        }
        ResetSeatedGate("probe-disabled", false);

        spdlog::info(
            "PlayerContact DISABLE: actor={:08X} oldMode={} callbacks={}",
            formID, ModeName(oldMode), callbackCount_.load());
    }

    void SEPostAnimationProbe::Thunk(RE::PlayerCharacter* player, float delta)
    {
        original_(player, delta);
        GetSingleton().AfterPlayerAnimation(player, delta);
    }

    void SEPostAnimationProbe::OnPostLoadGame()
    {
        autoFootwearInitialized_ = false;
        autoFootwearCheckAccumulator_ = kAutoFootwearCheckSeconds;
        autoFootwearActive_.store(false, std::memory_order_release);
        autoFootwearFormID_.store(0, std::memory_order_release);
        if (auto* player = RE::PlayerCharacter::GetSingleton()) {
            RestoreVisualRootFallback(player, "post-load-reset");
        }
        standingVisualRootZ_ = 0.0f;
        standingVisualRootCaptured_ = false;
        visualRootFallbackActive_ = false;
        mode_.store(Mode::kDisabled, std::memory_order_release);
        ClearSessionCalibration("game-load-or-new-game");
        spdlog::info("SE/AE AutoShoeContact AUTO reset: session cache cleared; waiting for active heel footwear (master={})", runtimeEnabled_.load(std::memory_order_acquire));
    }

    SEPostAnimationProbe::SeatSample SEPostAnimationProbe::SampleSittingSeat(RE::PlayerCharacter* player, const char* phase)
    {
        return ProbeSittingSeat(player, phase);
    }

    void SEPostAnimationProbe::RestartSittingLegSolve()
    {
        ResetSeatedGate("pelvis-solver-rebuild", true);
    }

    void SEPostAnimationProbe::OnFurnitureExit(RE::Actor* actor, std::string_view reason)
    {
        if (!actor || !actor->IsPlayerRef()) {
            return;
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || static_cast<RE::Actor*>(player) != actor) {
            return;
        }
        RestoreVisualRootFallback(player, reason);
        ResetSeatedGate(reason, true);
        calibrationPendingFurnitureSkipLogged_ = false;
    }

    void SEPostAnimationProbe::RefreshAutomaticFootwearActivation(RE::PlayerCharacter* player, float delta)
    {
        if (!player || !player->Is3DLoaded() || !player->Get3D()) {
            return;
        }

        autoFootwearCheckAccumulator_ += std::clamp(delta, 0.0f, 0.050f);
        if (autoFootwearInitialized_ && autoFootwearCheckAccumulator_ + 0.0001f < kAutoFootwearCheckSeconds) {
            return;
        }
        autoFootwearCheckAccumulator_ = 0.0f;

        auto* footwear = player->GetWornArmor(RE::BGSBipedObjectForm::BipedObjectSlot::kFeet, false);
        const std::uint32_t newFormID = footwear ? static_cast<std::uint32_t>(footwear->GetFormID()) : 0u;
        const std::uint32_t oldFormID = autoFootwearFormID_.load(std::memory_order_acquire);
        const bool oldActive = autoFootwearActive_.load(std::memory_order_acquire);
        const bool heelActive = HeelFixManager::GetSingleton().HasActiveHeel(player);
        const bool active = newFormID != 0 && heelActive;
        const bool changed = !autoFootwearInitialized_ || newFormID != oldFormID || active != oldActive;
        autoFootwearInitialized_ = true;

        if (changed) {
            RestoreVisualRootFallback(player, "footwear-change");
            standingVisualRootZ_ = 0.0f;
            standingVisualRootCaptured_ = false;
            visualRootFallbackActive_ = false;
        }

        const auto rawSit = ReadRawSitSleepState(player);
        const bool occupied = static_cast<bool>(player->GetOccupiedFurniture());
        if (!changed && newFormID != 0 && rawSit == 0u && !occupied) {
            if (auto* rootNode = FindNode(player, kRootNode)) {
                const float z = rootNode->local.translate.z;
                if (std::isfinite(z)) {
                    standingVisualRootZ_ = z;
                    standingVisualRootCaptured_ = true;
                }
            }
        }

        if (!changed) {
            if (!active) {
                return;
            }

            if (mode_.load(std::memory_order_acquire) == Mode::kDisabled) {
                mode_.store(Mode::kAutoHeelClearance, std::memory_order_release);
            }

            const auto* race = player->GetRace();
            const std::uint32_t raceFormID = race ? static_cast<std::uint32_t>(race->GetFormID()) : 0u;
            const float scaleSignature = ReadContactScaleSignature(player);
            const float heelHeight = HeelFixManager::GetSingleton().GetActiveHeelHeight(player).value_or(0.0f);

            bool signatureChanged = false;
            if (autoCalibrationSignatureValid_.load(std::memory_order_acquire)) {
                const std::uint32_t oldRace = autoCalibrationRaceFormID_.load(std::memory_order_acquire);
                const float oldScale = autoCalibrationSkeletonScale_.load(std::memory_order_acquire);
                const float oldHeelHeight = autoCalibrationHeelHeight_.load(std::memory_order_acquire);
                const bool raceChanged = raceFormID != oldRace;
                const bool scaleChanged = std::isfinite(scaleSignature) && std::isfinite(oldScale) &&
                                          std::abs(scaleSignature - oldScale) > 0.001f;
                const bool heelHeightChanged = std::isfinite(heelHeight) && std::isfinite(oldHeelHeight) &&
                                               std::abs(heelHeight - oldHeelHeight) > 0.01f;
                signatureChanged = raceChanged || scaleChanged || heelHeightChanged;
                if (signatureChanged) {
                    spdlog::info(
                        "SE/AE AutoShoeContact CALIBRATION_SIGNATURE_SWITCH: actor={:08X} reason={}{}{} "
                        "race={:08X}->{:08X} scale={:.4f}->{:.4f} heelHeight={:.3f}->{:.3f}",
                        static_cast<std::uint32_t>(player->GetFormID()),
                        raceChanged ? "RACE " : "",
                        scaleChanged ? "SCALE " : "",
                        heelHeightChanged ? "HEEL_HEIGHT" : "",
                        oldRace, raceFormID, oldScale, scaleSignature, oldHeelHeight, heelHeight);
                    ResetActiveCalibration();
                }
            }

            if (!autoCalibrationSignatureValid_.load(std::memory_order_acquire)) {
                TryApplySessionCalibration(player, heelHeight, signatureChanged ? "signature-switch" : "pending-check");
            }
            return;
        }

        autoFootwearFormID_.store(newFormID, std::memory_order_release);
        autoFootwearActive_.store(active, std::memory_order_release);

        ResetActiveCalibration();
        callbackCount_.store(0, std::memory_order_release);

        if (active) {
            mode_.store(Mode::kAutoHeelClearance, std::memory_order_release);
            const float heelHeight = HeelFixManager::GetSingleton().GetActiveHeelHeight(player).value_or(0.0f);
            const bool cacheHit = TryApplySessionCalibration(player, heelHeight, "footwear-change");
            spdlog::info(
                "SE/AE AutoShoeContact AUTO_ACTIVATE: actor={:08X} footwear={:08X} slot=Feet mode=AUTO_SHOE_CONTACT_WORLD_VERTICAL "
                "sessionCalibration={} heelHeight={:.3f} rootPolicy=HYBRID_SEATED_ONLY rootLocalZ={:.3f}",
                static_cast<std::uint32_t>(player->GetFormID()), newFormID,
                cacheHit ? "CACHE_HIT" : "PENDING", heelHeight,
                standingVisualRootCaptured_ ? standingVisualRootZ_ : 0.0f);
            if (!cacheHit) {
                spdlog::info(
                    "SE/AE AutoShoeContact CALIBRATION_PENDING: actor={:08X} heelHeight={:.3f} reason=no-current-load-cache; waiting for controller-verified level ground and stable Heel/Toe samples",
                    static_cast<std::uint32_t>(player->GetFormID()), heelHeight);
            }
        } else {
            RestoreVisualRootFallback(player, "auto-deactivate");
            mode_.store(Mode::kDisabled, std::memory_order_release);
            standingVisualRootZ_ = 0.0f;
            standingVisualRootCaptured_ = false;
            spdlog::info(
                "SE/AE AutoShoeContact AUTO_DEACTIVATE: actor={:08X} oldFootwear={:08X} reason={} sessionCache=preserved",
                static_cast<std::uint32_t>(player->GetFormID()), oldFormID,
                newFormID == 0 ? "no-Feet-slot-armor" : "no-active-heel-transform");
        }
    }

    bool SEPostAnimationProbe::ApplyVisualRootFallback(RE::PlayerCharacter* player)
    {
        if (!player || !standingVisualRootCaptured_ || std::abs(standingVisualRootZ_) < kVisualRootFallbackMin) {
            return false;
        }

        auto* rootNode = FindNode(player, kRootNode);
        if (!rootNode) {
            return false;
        }

        const float current = rootNode->local.translate.z;
        if (!std::isfinite(current)) {
            return false;
        }

        if (std::abs(current - standingVisualRootZ_) > kVisualRootFallbackTolerance) {
            return false;
        }

        rootNode->local.translate.z = current - standingVisualRootZ_;
        visualRootFallbackActive_ = true;
        ForceRootWorldPropagation(player);
        return true;
    }

    bool SEPostAnimationProbe::RestoreVisualRootFallback(RE::PlayerCharacter* player, std::string_view reason)
    {
        if (!player || !visualRootFallbackActive_ || !standingVisualRootCaptured_ ||
            std::abs(standingVisualRootZ_) < kVisualRootFallbackMin) {
            return false;
        }

        auto* rootNode = FindNode(player, kRootNode);
        if (!rootNode) {
            return false;
        }

        const float before = rootNode->local.translate.z;
        if (!std::isfinite(before)) {
            return false;
        }

        float after = before;
        bool changed = false;
        if (std::abs(before - standingVisualRootZ_) > kVisualRootFallbackTolerance) {
            after = before + standingVisualRootZ_;
            rootNode->local.translate.z = after;
            ForceRootWorldPropagation(player);
            changed = true;
        }

        visualRootFallbackActive_ = false;
        spdlog::debug(
            "SE/AE AutoShoeContact VISUAL_ROOT_RESTORE: actor={:08X} reason={} changed={} deltaZ={:.3f} before={:.3f} after={:.3f}",
            static_cast<std::uint32_t>(player->GetFormID()), reason, changed, standingVisualRootZ_, before,
            changed ? after : before);
        return changed;
    }

    void SEPostAnimationProbe::TryAutoCalibrateStanding(RE::PlayerCharacter* player, float delta)
    {
        if (!player) {
            ResetStandingCalibrationCandidate();
            standingCalibrationTicks_.store(0, std::memory_order_release);
            return;
        }

        const AutoTelemetry telemetry = GetAutoTelemetry();
        const bool hasLockedBaseline =
            autoCalibrationSignatureValid_.load(std::memory_order_acquire) &&
            telemetry.leftCalibrated && telemetry.rightCalibrated;

        if (hasLockedBaseline) {
            ResetStandingCalibrationCandidate();
            return;
        }

        const auto rawSit = ReadRawSitSleepState(player);
        const bool occupied = static_cast<bool>(player->GetOccupiedFurniture());
        bool graphRiding = false;
        bool animationDriven = false;
        const bool hasGraphRiding = player->GetGraphVariableBool(RE::BSFixedString("bIsRiding"), graphRiding);
        const bool hasAnimationDriven = player->GetGraphVariableBool(RE::BSFixedString("bAnimationDriven"), animationDriven);
        const bool freeStanding =
            rawSit == 0u &&
            !occupied &&
            !player->IsOnMount() &&
            !(hasGraphRiding && graphRiding) &&
            !player->IsMoving() &&
            !player->IsSneaking() &&
            !(hasAnimationDriven && animationDriven);

        const float dt = std::clamp(delta, 0.0f, 0.050f);
        if (!freeStanding) {
            ResetStandingCalibrationCandidate();
            return;
        }

        const auto tick = standingCalibrationTicks_.fetch_add(1, std::memory_order_relaxed) + 1;

        const auto supportSurface = ReadSupportSurface(player);

        const bool levelSupport =
            supportSurface.valid &&
            supportSurface.hasSupport &&
            supportSurface.onGround &&
            supportSurface.normalZ >= kStandingCalibrationMinSupportNormalZ;

        if (!levelSupport) {
            ResetStandingCalibrationCandidate();
            if ((tick % 120) == 0) {
                spdlog::debug(
                    "SE/AE AutoShoeContact calibration waiting: support surface not level valid={} support={} onGround={} stairsDiag={} normalZ={:.6f} slopeDeg={:.2f} limitDeg={:.2f}",
                    supportSurface.valid, supportSurface.hasSupport, supportSurface.onGround, supportSurface.onStairs,
                    supportSurface.normalZ, supportSurface.slopeDegrees, kStandingCalibrationMaxSlopeDegrees);
            }
            return;
        }

        const float backRatio = heelBackRatio_.load(std::memory_order_acquire);

        float leftHeelDrop = 0.0f;
        float leftToeDrop = 0.0f;
        float rightHeelDrop = 0.0f;
        float rightToeDrop = 0.0f;
        GroundHit leftHeelGround{};
        GroundHit leftToeGround{};
        GroundHit rightHeelGround{};
        GroundHit rightToeGround{};

        const bool leftOK = BuildStandingShoeContactBaseline(
            player, kLeftFootNode, kLeftToeNode, backRatio,
            leftHeelDrop, leftToeDrop, leftHeelGround, leftToeGround);
        const bool rightOK = BuildStandingShoeContactBaseline(
            player, kRightFootNode, kRightToeNode, backRatio,
            rightHeelDrop, rightToeDrop, rightHeelGround, rightToeGround);

        if (!leftOK || !rightOK) {
            ResetStandingCalibrationCandidate();
            if (tick == 1 || (tick % 120) == 0) {
                spdlog::debug("P4 GroundCalibration WAIT: reason=missing-real-support L={} R={}", leftOK, rightOK);
                const float refZ = player->GetPosition().z;
                LogGroundPoint("calibration-wait", "LH", leftHeelGround, refZ);
                LogGroundPoint("calibration-wait", "LT", leftToeGround, refZ);
                LogGroundPoint("calibration-wait", "RH", rightHeelGround, refZ);
                LogGroundPoint("calibration-wait", "RT", rightToeGround, refZ);
            }
            return;
        }

        const std::array<float, 4> groundZ{
            leftHeelGround.z, leftToeGround.z, rightHeelGround.z, rightToeGround.z
        };
        const std::array<float, 4> drops{
            leftHeelDrop, leftToeDrop, rightHeelDrop, rightToeDrop
        };
        if (!std::all_of(groundZ.begin(), groundZ.end(), [](float v) { return std::isfinite(v); }) ||
            !std::all_of(drops.begin(), drops.end(), [](float v) { return std::isfinite(v); })) {
            ResetStandingCalibrationCandidate();
            return;
        }

        const bool fallbackMode = false;
        const auto [groundMinIt, groundMaxIt] = std::minmax_element(groundZ.begin(), groundZ.end());
        const float groundSpread = *groundMaxIt - *groundMinIt;
        const std::array<float, 4> normals{ leftHeelGround.normalZ, leftToeGround.normalZ,
            rightHeelGround.normalZ, rightToeGround.normalZ };
        if (!SittingGroundProbe::CalibrationSurfaceOK(groundZ, drops, normals)) {
            ResetStandingCalibrationCandidate();
            if (tick == 1 || (tick % 120) == 0) {
                spdlog::debug("P4 GroundCalibration WAIT: reason=uneven-or-implausible-support spread={:.3f}", groundSpread);
            }
            return;
        }
        const float instantSymmetry = std::max(
            std::abs(drops[0] - drops[2]),
            std::abs(drops[1] - drops[3]));

        if (!std::isfinite(groundSpread) || !std::isfinite(instantSymmetry)) {
            ResetStandingCalibrationCandidate();
            return;
        }

        auto beginCandidate = [&]() {
            standingCalibrationCandidateActive_ = true;
            standingCalibrationCandidateSeconds_ = dt;
            standingCalibrationCandidateSamples_ = 1;
            standingCalibrationCandidateSumDrops_ = drops;
            standingCalibrationCandidateMinDrops_ = drops;
            standingCalibrationCandidateMaxDrops_ = drops;
            standingCalibrationCandidateLastGroundZ_ = groundZ;
            standingCalibrationCandidateMaxGroundSpread_ = groundSpread;
            standingCalibrationCandidateMinSupportNormalZ_ = supportSurface.normalZ;
            standingCalibrationCandidateMaxSlopeDegrees_ = supportSurface.slopeDegrees;
            standingCalibrationCandidateFallbackMode_ = fallbackMode;

        };

        if (!standingCalibrationCandidateActive_) {
            beginCandidate();
            return;
        }

        if (standingCalibrationCandidateFallbackMode_ != fallbackMode ||
            !SittingGroundProbe::SameCalibrationSurface(standingCalibrationCandidateLastGroundZ_, groundZ)) {
            ResetStandingCalibrationCandidate();
            beginCandidate();
            return;
        }

        bool stableDrops = true;
        for (std::size_t i = 0; i < drops.size(); ++i) {
            standingCalibrationCandidateMinDrops_[i] = std::min(standingCalibrationCandidateMinDrops_[i], drops[i]);
            standingCalibrationCandidateMaxDrops_[i] = std::max(standingCalibrationCandidateMaxDrops_[i], drops[i]);
            if ((standingCalibrationCandidateMaxDrops_[i] - standingCalibrationCandidateMinDrops_[i]) >
                kStandingCalibrationDropStabilityTolerance) {
                stableDrops = false;
            }
        }

        if (!stableDrops) {
            ResetStandingCalibrationCandidate();
            beginCandidate();
            return;
        }

        for (std::size_t i = 0; i < drops.size(); ++i) {
            standingCalibrationCandidateSumDrops_[i] += drops[i];
            standingCalibrationCandidateLastGroundZ_[i] = groundZ[i];
        }
        standingCalibrationCandidateMaxGroundSpread_ = std::max(
            standingCalibrationCandidateMaxGroundSpread_, groundSpread);
        standingCalibrationCandidateMinSupportNormalZ_ = std::min(
            standingCalibrationCandidateMinSupportNormalZ_, supportSurface.normalZ);
        standingCalibrationCandidateMaxSlopeDegrees_ = std::max(
            standingCalibrationCandidateMaxSlopeDegrees_, supportSurface.slopeDegrees);
        ++standingCalibrationCandidateSamples_;
        standingCalibrationCandidateSeconds_ = std::min(
            kStandingCalibrationSettleSeconds,
            standingCalibrationCandidateSeconds_ + dt);

        if (standingCalibrationCandidateSeconds_ + 0.0001f < kStandingCalibrationSettleSeconds ||
            standingCalibrationCandidateSamples_ < kStandingCalibrationMinSamples) {
            return;
        }

        std::array<float, 4> candidateDrops{};
        const float sampleDivisor = 1.0f / static_cast<float>(standingCalibrationCandidateSamples_);
        for (std::size_t i = 0; i < candidateDrops.size(); ++i) {
            candidateDrops[i] = standingCalibrationCandidateSumDrops_[i] * sampleDivisor;
        }

        float candidateDropRange = 0.0f;
        for (std::size_t i = 0; i < candidateDrops.size(); ++i) {
            candidateDropRange = std::max(
                candidateDropRange,
                standingCalibrationCandidateMaxDrops_[i] - standingCalibrationCandidateMinDrops_[i]);
        }
        const float candidateSymmetry = std::max(
            std::abs(candidateDrops[0] - candidateDrops[2]),
            std::abs(candidateDrops[1] - candidateDrops[3]));
        const bool candidateFallbackMode = standingCalibrationCandidateFallbackMode_;
        const float candidateGroundTerm = candidateFallbackMode ?
            kStandingCalibrationFallbackQualityPenalty : standingCalibrationCandidateMaxGroundSpread_;
        const float candidateQuality = candidateSymmetry + candidateDropRange + candidateGroundTerm;

        const auto sampleCount = standingCalibrationCandidateSamples_;
        const auto finalGroundZ = standingCalibrationCandidateLastGroundZ_;
        const float finalGroundSpread = standingCalibrationCandidateMaxGroundSpread_;
        const float finalMinSupportNormalZ = standingCalibrationCandidateMinSupportNormalZ_;
        const float finalMaxSlopeDegrees = standingCalibrationCandidateMaxSlopeDegrees_;
        ResetStandingCalibrationCandidate();

        {
            std::scoped_lock lock(autoMutex_);
            leftAuto_ = {};
            rightAuto_ = {};

            leftAuto_.heelVerticalDrop = candidateDrops[0];
            leftAuto_.toeVerticalDrop = candidateDrops[1];
            leftAuto_.calibrated = true;
            leftAuto_.lastHeelGroundZ = finalGroundZ[0];
            leftAuto_.lastToeGroundZ = finalGroundZ[1];
            leftAuto_.heelGroundValid = true;
            leftAuto_.toeGroundValid = true;
            leftAuto_.hasHeelGroundReference = true;
            leftAuto_.hasToeGroundReference = true;

            rightAuto_.heelVerticalDrop = candidateDrops[2];
            rightAuto_.toeVerticalDrop = candidateDrops[3];
            rightAuto_.calibrated = true;
            rightAuto_.lastHeelGroundZ = finalGroundZ[2];
            rightAuto_.lastToeGroundZ = finalGroundZ[3];
            rightAuto_.heelGroundValid = true;
            rightAuto_.toeGroundValid = true;
            rightAuto_.hasHeelGroundReference = true;
            rightAuto_.hasToeGroundReference = true;
        }

        const auto formID = static_cast<std::uint32_t>(player->GetFormID());
        const auto* race = player->GetRace();
        const std::uint32_t raceFormID = race ? static_cast<std::uint32_t>(race->GetFormID()) : 0u;
        const float scaleSignature = ReadContactScaleSignature(player);
        const float heelHeight = HeelFixManager::GetSingleton().GetActiveHeelHeight(player).value_or(0.0f);
        autoCalibrationRaceFormID_.store(raceFormID, std::memory_order_release);
        autoCalibrationSkeletonScale_.store(scaleSignature, std::memory_order_release);
        autoCalibrationHeelHeight_.store(heelHeight, std::memory_order_release);
        autoCalibrationSignatureValid_.store(true, std::memory_order_release);
        calibrationPendingFurnitureSkipLogged_ = false;

        StoreSessionCalibration(
            autoFootwearFormID_.load(std::memory_order_acquire),
            raceFormID,
            scaleSignature,
            heelHeight,
            candidateDrops,
            candidateFallbackMode);

        std::size_t cacheSize = 0;
        {
            std::scoped_lock lock(sessionCalibrationMutex_);
            cacheSize = sessionCalibrationCache_.size();
        }

        spdlog::info(
            "SE/AE AutoShoeContact CALIBRATE_LOCK: actor={:08X} model=SUPPORT_NORMAL_LEVEL+FOUR_POINT_STABLE_STAIRFLAG_DIAG_ONLY cache=session groundMode={} stableMs={} samples={} "
            "supportNormalZ={:.6f} maxSlopeDeg={:.2f} groundSpread={:.3f} dropRange={:.3f} symmetryDiag={:.3f} quality={:.3f} cacheEntries={} backRatio={:.3f} "
            "race={:08X} scale={:.4f} heelHeight={:.3f} "
            "L(Hdrop={:.3f} Tdrop={:.3f} Hgnd={:.3f} Tgnd={:.3f}) "
            "R(Hdrop={:.3f} Tdrop={:.3f} Hgnd={:.3f} Tgnd={:.3f})",
            formID,
            candidateFallbackMode ? "ACTOR_REF_FALLBACK" : "REAL_GROUND",
            static_cast<unsigned>(kStandingCalibrationSettleSeconds * 1000.0f),
            sampleCount,
            finalMinSupportNormalZ,
            finalMaxSlopeDegrees,
            finalGroundSpread,
            candidateDropRange,
            candidateSymmetry,
            candidateQuality,
            cacheSize,
            backRatio, raceFormID, scaleSignature, heelHeight,
            candidateDrops[0], candidateDrops[1], finalGroundZ[0], finalGroundZ[1],
            candidateDrops[2], candidateDrops[3], finalGroundZ[2], finalGroundZ[3]);
        const float refZ = player->GetPosition().z;
        LogGroundPoint("calibration-lock", "LH", leftHeelGround, refZ);
        LogGroundPoint("calibration-lock", "LT", leftToeGround, refZ);
        LogGroundPoint("calibration-lock", "RH", rightHeelGround, refZ);
        LogGroundPoint("calibration-lock", "RT", rightToeGround, refZ);
    }

    void SEPostAnimationProbe::RunDirectThighPrimaryProbe(RE::PlayerCharacter* player, float delta)
    {
        if (!player) {
            return;
        }

        auto* leftFoot = FindNode(player, kLeftFootNode);
        auto* rightFoot = FindNode(player, kRightFootNode);
        auto* leftToe = FindNode(player, kLeftToeNode);
        auto* rightToe = FindNode(player, kRightToeNode);
        if (!leftFoot || !rightFoot || !leftToe || !rightToe) {
            return;
        }

        const bool contactSolverEnabled = directThighPrimaryEnabled_.load(std::memory_order_acquire);
        if (!contactSolverEnabled) {
            return;
        }

        auto* leftThigh = FindNode(player, kLeftThighNode);
        auto* rightThigh = FindNode(player, kRightThighNode);
        auto* leftCalf = FindNode(player, kLeftCalfNode);
        auto* rightCalf = FindNode(player, kRightCalfNode);
        if (!leftThigh || !rightThigh || !leftCalf || !rightCalf || !leftFoot || !rightFoot) {
            return;
        }

        struct KneeLiftPair
        {
            float thigh{ kVerticalKneeLiftThighGain };
            float calf{ kVerticalKneeLiftCalfCounterGain };
        };

        const KneeLiftPair leftPair{};
        const KneeLiftPair rightPair{};

        AutoLegState leftState{};
        AutoLegState rightState{};
        {
            std::scoped_lock lock(autoMutex_);
            leftState = leftAuto_;
            rightState = rightAuto_;
        }

        leftState.secondaryEndpointAssistActive = false;
        rightState.secondaryEndpointAssistActive = false;
        leftState.supportAnchorReleaseActive = false;
        rightState.supportAnchorReleaseActive = false;
        leftState.dualPenetrationGuardActive = false;
        rightState.dualPenetrationGuardActive = false;

        const bool pairAlreadyLocked = leftState.furnitureSessionLocked && rightState.furnitureSessionLocked;

        auto clearContactState = [](AutoLegState& state) {
            state.currentDeltaDeg = 0.0f;
            state.thighAssistDeltaDeg = 0.0f;
            state.contactEffortDeg = 0.0f;
            state.thighAssistActive = false;
            state.thighContactOwned = false;
            state.thighContactDirectionValid = false;
            state.thighContactRaiseSign = 0.0f;
            state.thighContactProbePhase = 0;
            state.thighContactProbeBaselineLowest = 0.0f;
            state.thighContactProbeFailed = false;
            state.thighContactLastLowest = 0.0f;
            state.nearContactHold = false;
        };

        struct ContactMeasure
        {
            bool valid{ false };
            bool heelValid{ false };
            bool toeValid{ false };
            float heel{ 999.0f };
            float toe{ 999.0f };
            float lowest{ 999.0f };
            ContactChoice lowestEndpoint{ ContactChoice::kNone };
            float heelGroundZ{ 0.0f };
            float toeGroundZ{ 0.0f };
            GroundHit heelGround{};
            GroundHit toeGround{};
        };

        const float liveBackRatioMeasure = heelBackRatio_.load(std::memory_order_acquire);
        auto measureCurrent = [&](AutoLegState& state, RE::NiAVObject* foot, RE::NiAVObject* toe,
            const char* phase = nullptr, bool left = true) -> ContactMeasure {
            ContactMeasure out{};
            if (!state.calibrated || !foot || !toe) {
                return out;
            }

            RE::NiPoint3 heelAnchor{};
            RE::NiPoint3 toeAnchor{};
            if (!BuildWorldVerticalShoeAnchors(foot, toe, liveBackRatioMeasure, heelAnchor, toeAnchor)) {
                return out;
            }
            const float heelSurfaceZ = heelAnchor.z - state.heelVerticalDrop;
            const float toeSurfaceZ = toeAnchor.z - state.toeVerticalDrop;
            const bool initial = phase && std::string_view{ phase } == "seat-initial";
            const bool forceReal = phase != nullptr;
            auto resolve = [&](SittingGroundProbe::SupportReference& ref, const RE::NiPoint3& anchor,
                               float soleZ, const char* label, const GroundHit* heel, bool requireReal) {
                if (initial) {
                    ref = {};
                }
                if (!requireReal && SittingGroundProbe::WithinRadius(ref, anchor.x, anchor.y,
                        SittingGroundProbe::kReuseRadius)) {
                    GroundHit cached{};
                    cached.valid = true;
                    cached.z = ref.hit.z;
                    cached.normalZ = ref.hit.normalZ;
                    cached.refID = ref.hit.refID;
                    cached.baseID = ref.hit.baseID;
                    cached.layer = ref.hit.layer;
                    cached.reason = "session-support";
                    ++state.seatedSupportReuses;
                    return cached;
                }
                const bool supportNearby = SittingGroundProbe::WithinRadius(ref, anchor.x, anchor.y,
                    SittingGroundProbe::kConfirmRadius);
                const auto old = ref;
                const auto ground = RaycastGroundAt(player, anchor, phase, label, soleZ, heel,
                    supportNearby ? &ref : nullptr);
                state.seatedSupportCasts += ground.casts;
                if (ground.valid) {
                    ref = { { true, false, false, ground.z, ground.normalZ,
                        ground.refID, ground.baseID, ground.layer }, anchor.x, anchor.y };
                } else {
                    ref = {};
                }
                if (forceReal || !ground.valid || !SittingGroundProbe::MatchesConfirmedTop(old, ref.hit)) {
                    spdlog::debug("P4.2.3 SupportSample [{}] {}: valid={} xy=({:.3f},{:.3f}) z={:.3f} ref={:08X} previousRef={:08X} previousZ={:.3f} casts={} reason={}",
                        phase ? phase : "refresh", label, ground.valid, anchor.x, anchor.y, ground.z,
                        ground.refID, old.hit.refID, old.hit.z, ground.casts, ground.reason);
                }
                return ground;
            };
            if (initial) {
                state.seatedSupportReuses = state.seatedSupportCasts = 0;
            }

            const bool toeNeedsRay = forceReal || !SittingGroundProbe::WithinRadius(
                state.seatedToeSupport, toeAnchor.x, toeAnchor.y, SittingGroundProbe::kReuseRadius);
            auto heelGround = resolve(state.seatedHeelSupport, heelAnchor, heelSurfaceZ,
                left ? "LH" : "RH", nullptr, toeNeedsRay);
            auto toeGround = resolve(state.seatedToeSupport, toeAnchor, toeSurfaceZ,
                left ? "LT" : "RT", &heelGround, toeNeedsRay);
            out.heelGround = heelGround;
            out.toeGround = toeGround;
            out.heelValid = heelGround.valid;
            out.toeValid = toeGround.valid;
            out.heelGroundZ = heelGround.z;
            out.toeGroundZ = toeGround.z;
            if (out.heelValid) {
                out.heel = heelSurfaceZ - heelGround.z;
            }
            if (out.toeValid) {
                out.toe = toeSurfaceZ - toeGround.z;
            }
            out.valid = out.heelValid || out.toeValid;
            if (!out.valid) {
                return out;
            }

            if (out.heelValid && (!out.toeValid || out.heel <= out.toe)) {
                out.lowest = out.heel;
                out.lowestEndpoint = ContactChoice::kHeel;
            } else {
                out.lowest = out.toe;
                out.lowestEndpoint = ContactChoice::kToe;
            }
            return out;
        };

        auto updateMeasuredState = [&](AutoLegState& state, const ContactMeasure& m) {
            state.heelGroundValid = m.heelValid;
            state.toeGroundValid = m.toeValid;
            if (m.heelValid) {
                state.lastHeelClearance = m.heel;
                state.lastHeelGroundZ = m.heelGroundZ;
                state.hasHeelGroundReference = true;
            }
            if (m.toeValid) {
                state.lastToeClearance = m.toe;
                state.lastToeGroundZ = m.toeGroundZ;
                state.hasToeGroundReference = true;
            }
            state.activeContact = m.valid ? m.lowestEndpoint : ContactChoice::kNone;
            if (m.valid) {
                state.thighContactLastLowest = m.lowest;
            }
        };

        auto bothEndpointsClear = [](const ContactMeasure& m) {
            return m.heelValid && m.toeValid &&
                   m.heel >= kFloorContactClearance && m.toe >= kFloorContactClearance;
        };

        enum class ContactAction : std::uint8_t
        {
            kPass = 0,
            kProbeNeg,
            kAcquire,
            kLift,
            kHold,
            kProbeFail,
            kFollow,
            kSessionLocked
        };

        auto actionName = [](ContactAction action) -> const char* {
            switch (action) {
            case ContactAction::kProbeNeg:
                return "PROBE_NEG";
            case ContactAction::kAcquire:
                return "ACQUIRE";
            case ContactAction::kLift:
                return "LIFT";
            case ContactAction::kHold:
                return "HOLD";
            case ContactAction::kProbeFail:
                return "PROBE_FAIL";
            case ContactAction::kFollow:
                return "FOLLOW";
            case ContactAction::kSessionLocked:
                return "SESSION_LOCK";
            default:
                return "PASS";
            }
        };

        auto sessionReasonName = [](FurnitureSessionLockReason reason) -> const char* {
            switch (reason) {
            case FurnitureSessionLockReason::kAir:
                return "AIR";
            case FurnitureSessionLockReason::kUncertain:
                return "UNCERTAIN";
            case FurnitureSessionLockReason::kSpecialPose:
                return "SPECIAL_POSE";
            case FurnitureSessionLockReason::kAuthoredClearance:
                return "ALREADY_CLEAR";
            case FurnitureSessionLockReason::kSolved:
                return "SOLVED";
            case FurnitureSessionLockReason::kProbeFail:
                return "PROBE_FAIL";
            case FurnitureSessionLockReason::kReleased:
                return "RELEASED_ZERO";
            case FurnitureSessionLockReason::kMaxEffort:
                return "MAX_EFFORT";
            default:
                return "NONE";
            }
        };

        auto syncPairEffort = [&](float effort) {
            const bool leftLeader = leftState.furnitureSessionLeader;
            const bool rightLeader = rightState.furnitureSessionLeader;
            for (auto* state : { &leftState, &rightState }) {
                state->contactEffortDeg = effort;
                state->thighAssistDeltaDeg = effort * kVerticalKneeLiftThighGain;
                state->currentDeltaDeg = effort * kVerticalKneeLiftCalfCounterGain;
                state->thighAssistActive = false;
            }
            leftState.thighContactOwned = leftLeader && std::abs(effort) > kEpsilon;
            rightState.thighContactOwned = rightLeader && std::abs(effort) > kEpsilon;
        };

        auto lockPair = [&](float effort, FurnitureSessionLockReason reason) {
            syncPairEffort(effort);
            for (auto* state : { &leftState, &rightState }) {
                state->furnitureSessionLocked = true;
                state->furnitureSessionEffortDeg = effort;
                state->furnitureSessionLockReason = reason;
                state->thighAssistActive = false;
                state->nearContactHold = reason == FurnitureSessionLockReason::kSolved;
            }
        };

        const float sharedStoredEffort = SittingExitHold::StoredEffort(
            {leftState.furnitureSessionLocked, leftState.furnitureSessionLeader,
                leftState.furnitureSessionEffortDeg, leftState.contactEffortDeg},
            {rightState.furnitureSessionLocked, rightState.furnitureSessionLeader,
                rightState.furnitureSessionEffortDeg, rightState.contactEffortDeg});

        if (std::abs(sharedStoredEffort) > kEpsilon) {
            if (!ApplyDirectLocalThighDelta(
                    player, sharedStoredEffort * leftPair.thigh, sharedStoredEffort * rightPair.thigh) ||
                !ApplyDirectLocalCalfDelta(
                    player, sharedStoredEffort * leftPair.calf, sharedStoredEffort * rightPair.calf) ||
                !ForceRootWorldPropagation(player)) {
                return;
            }
        }

        float appliedEffort = sharedStoredEffort;
        ContactMeasure leftMeasure{};
        ContactMeasure rightMeasure{};
        ContactAction leftAction = pairAlreadyLocked ? ContactAction::kSessionLocked : ContactAction::kPass;
        ContactAction rightAction = pairAlreadyLocked ? ContactAction::kSessionLocked : ContactAction::kPass;

        if (!pairAlreadyLocked) {
            const bool leaderChosen = leftState.furnitureSessionLeader || rightState.furnitureSessionLeader;
            if (!leaderChosen) {

                leftMeasure = measureCurrent(leftState, leftFoot, leftToe, "seat-initial", true);
                rightMeasure = measureCurrent(rightState, rightFoot, rightToe, "seat-initial", false);
                updateMeasuredState(leftState, leftMeasure);
                updateMeasuredState(rightState, rightMeasure);
                const float refZ = player->GetPosition().z;
                LogGroundPoint("seat-initial", "LH", leftMeasure.heelGround, refZ);
                LogGroundPoint("seat-initial", "LT", leftMeasure.toeGround, refZ);
                LogGroundPoint("seat-initial", "RH", rightMeasure.heelGround, refZ);
                LogGroundPoint("seat-initial", "RT", rightMeasure.toeGround, refZ);

                if (!leftMeasure.heelValid || !leftMeasure.toeValid ||
                    !rightMeasure.heelValid || !rightMeasure.toeValid) {
                    clearContactState(leftState);
                    clearContactState(rightState);
                    lockPair(0.0f, FurnitureSessionLockReason::kProbeFail);
                } else {
                    const bool chooseLeft = leftMeasure.lowest <= rightMeasure.lowest;
                    leftState.furnitureSessionLeader = chooseLeft;
                    rightState.furnitureSessionLeader = !chooseLeft;
                    auto& leaderState = chooseLeft ? leftState : rightState;
                    auto& followerState = chooseLeft ? rightState : leftState;
                    const auto& leaderMeasure = chooseLeft ? leftMeasure : rightMeasure;

                    clearContactState(followerState);
                    followerState.furnitureSessionLeader = false;
                    leaderState.furnitureSessionLeader = true;

                    spdlog::debug(
                        "SE/AE FurnitureSessionLock PAIR_SELECT: actor={:08X} policy=GLOBAL_LOWEST_SYNC leader={} "
                        "L(H={:.3f} T={:.3f} low={:.3f}) R(H={:.3f} T={:.3f} low={:.3f})",
                        static_cast<std::uint32_t>(player->GetFormID()), chooseLeft ? "L" : "R",
                        leftMeasure.heel, leftMeasure.toe, leftMeasure.lowest,
                        rightMeasure.heel, rightMeasure.toe, rightMeasure.lowest);

                    if (bothEndpointsClear(leaderMeasure)) {
                        clearContactState(leaderState);
                        leaderState.furnitureSessionLeader = true;
                        lockPair(0.0f, FurnitureSessionLockReason::kAuthoredClearance);
                    }
                }
            }
        }

        const bool pairLockedBeforeSolve = leftState.furnitureSessionLocked && rightState.furnitureSessionLocked;
        float sharedCurrentEffort = pairLockedBeforeSolve ? leftState.furnitureSessionEffortDeg :
            (leftState.furnitureSessionLeader ? leftState.contactEffortDeg :
             rightState.furnitureSessionLeader ? rightState.contactEffortDeg : 0.0f);
        float sharedRequestedEffort = sharedCurrentEffort;

        AutoLegState* leaderState = nullptr;
        ContactMeasure* leaderMeasure = nullptr;
        ContactAction* leaderAction = nullptr;
        ContactAction* followerAction = nullptr;
        RE::NiAVObject* leaderFoot = nullptr;
        RE::NiAVObject* leaderToe = nullptr;

        if (!pairLockedBeforeSolve) {
            if (leftState.furnitureSessionLeader) {
                leaderState = &leftState;
                leaderMeasure = &leftMeasure;
                leaderAction = &leftAction;
                followerAction = &rightAction;
                leaderFoot = leftFoot;
                leaderToe = leftToe;
            } else if (rightState.furnitureSessionLeader) {
                leaderState = &rightState;
                leaderMeasure = &rightMeasure;
                leaderAction = &rightAction;
                followerAction = &leftAction;
                leaderFoot = rightFoot;
                leaderToe = rightToe;
            }
        }

        const float maxAbsEffort = autoMaxDegrees_.load(std::memory_order_acquire);
        const float response = autoResponseSpeed_.load(std::memory_order_acquire);
        const float dt = std::clamp(delta, 0.0f, 0.050f);
        const float step = response * dt;

        if (leaderState && leaderMeasure && leaderAction && followerAction) {

            if (!leaderMeasure->valid) {
                *leaderMeasure = measureCurrent(*leaderState, leaderFoot, leaderToe, nullptr, leaderState == &leftState);
                updateMeasuredState(*leaderState, *leaderMeasure);
            }
            *followerAction = ContactAction::kFollow;

            if (!leaderMeasure->heelValid || !leaderMeasure->toeValid) {
                clearContactState(*leaderState);
                leaderState->furnitureSessionLeader = true;
                sharedRequestedEffort = 0.0f;
                *leaderAction = ContactAction::kProbeFail;
            } else if (bothEndpointsClear(*leaderMeasure)) {
                sharedRequestedEffort = leaderState->contactEffortDeg;
                leaderState->nearContactHold = true;
                *leaderAction = ContactAction::kHold;
            } else if (leaderState->thighContactProbeFailed) {
                sharedRequestedEffort = 0.0f;
                *leaderAction = ContactAction::kProbeFail;
            } else if (!leaderState->thighContactOwned && leaderState->thighContactProbePhase == 0) {

                leaderState->thighContactOwned = true;
                leaderState->thighContactDirectionValid = false;
                leaderState->thighContactRaiseSign = 0.0f;
                leaderState->thighContactProbeBaselineLowest = leaderMeasure->lowest;
                leaderState->thighContactProbePhase = 1;
                sharedRequestedEffort = -kMinContactDirectionProbeDegrees;
                leaderState->contactEffortDeg = sharedRequestedEffort;
                leaderState->thighAssistActive = true;
                *leaderAction = ContactAction::kProbeNeg;
            } else if (leaderState->thighContactProbePhase == 1) {
                const float gain = leaderMeasure->lowest - leaderState->thighContactProbeBaselineLowest;
                if (std::isfinite(gain) && gain >= kMinContactDirectionMinGain) {
                    leaderState->thighContactRaiseSign = -1.0f;
                    leaderState->thighContactDirectionValid = true;
                    leaderState->thighContactProbePhase = 0;
                    *leaderAction = ContactAction::kAcquire;
                } else {

                    clearContactState(*leaderState);
                    leaderState->furnitureSessionLeader = true;
                    leaderState->thighContactProbeFailed = true;
                    sharedRequestedEffort = 0.0f;
                    *leaderAction = ContactAction::kProbeFail;
                }
            }

            if (leaderState->thighContactDirectionValid &&
                leaderState->thighContactProbePhase == 0 &&
                !bothEndpointsClear(*leaderMeasure) &&
                *leaderAction != ContactAction::kProbeFail) {
                float alongRaise = leaderState->contactEffortDeg * leaderState->thighContactRaiseSign;
                if (!std::isfinite(alongRaise)) {
                    alongRaise = 0.0f;
                }
                alongRaise = std::clamp(alongRaise, 0.0f, maxAbsEffort);
                alongRaise = std::min(maxAbsEffort, alongRaise + step);
                sharedRequestedEffort = leaderState->thighContactRaiseSign * alongRaise;
                leaderState->thighAssistActive = true;
                if (*leaderAction != ContactAction::kAcquire) {
                    *leaderAction = ContactAction::kLift;
                }
            }

            const float sharedIncrement = sharedRequestedEffort - sharedCurrentEffort;
            if (std::abs(sharedIncrement) > kEpsilon) {
                if (!ApplyDirectLocalThighDelta(
                        player, sharedIncrement * leftPair.thigh, sharedIncrement * rightPair.thigh) ||
                    !ApplyDirectLocalCalfDelta(
                        player, sharedIncrement * leftPair.calf, sharedIncrement * rightPair.calf) ||
                    !ForceRootWorldPropagation(player)) {
                    return;
                }

                appliedEffort = sharedRequestedEffort;
                *leaderMeasure = measureCurrent(*leaderState, leaderFoot, leaderToe, nullptr, leaderState == &leftState);
                updateMeasuredState(*leaderState, *leaderMeasure);
                if (!leaderMeasure->heelValid || !leaderMeasure->toeValid) {

                    if (!ApplyDirectLocalThighDelta(player, -sharedRequestedEffort * leftPair.thigh,
                            -sharedRequestedEffort * rightPair.thigh) ||
                        !ApplyDirectLocalCalfDelta(player, -sharedRequestedEffort * leftPair.calf,
                            -sharedRequestedEffort * rightPair.calf) || !ForceRootWorldPropagation(player)) {
                        return;
                    }
                    appliedEffort = 0.0f;
                    sharedRequestedEffort = 0.0f;
                    *leaderAction = ContactAction::kProbeFail;
                }
            }

            syncPairEffort(sharedRequestedEffort);
            leaderState = leftState.furnitureSessionLeader ? &leftState : &rightState;
            leaderMeasure = leftState.furnitureSessionLeader ? &leftMeasure : &rightMeasure;
            leaderAction = leftState.furnitureSessionLeader ? &leftAction : &rightAction;
            followerAction = leftState.furnitureSessionLeader ? &rightAction : &leftAction;

            if (*leaderAction == ContactAction::kProbeFail) {
                lockPair(0.0f, FurnitureSessionLockReason::kProbeFail);
            } else if (leaderMeasure && bothEndpointsClear(*leaderMeasure)) {
                leaderState->nearContactHold = true;
                *leaderAction = ContactAction::kHold;
                lockPair(sharedRequestedEffort, FurnitureSessionLockReason::kSolved);
            } else if (std::abs(sharedRequestedEffort) + kEpsilon >= maxAbsEffort &&
                       leaderState->thighContactDirectionValid) {
                lockPair(sharedRequestedEffort, FurnitureSessionLockReason::kMaxEffort);
            }
        }

        ContactMeasure finalL{};
        ContactMeasure finalR{};
        bool finalMeasured = false;
        auto measureFinal = [&]() {
            finalL = measureCurrent(leftState, leftFoot, leftToe, "seat-commit", true);
            finalR = measureCurrent(rightState, rightFoot, rightToe, "seat-commit", false);
            finalMeasured = true;
            updateMeasuredState(leftState, finalL);
            updateMeasuredState(rightState, finalR);
        };
        if (!pairAlreadyLocked && leftState.furnitureSessionLocked && rightState.furnitureSessionLocked) {
            const auto proposedReason = leftState.furnitureSessionLockReason;
            if (proposedReason != FurnitureSessionLockReason::kProbeFail) {
                measureFinal();
                const bool fourValid = finalL.heelValid && finalL.toeValid && finalR.heelValid && finalR.toeValid;
                const auto& measuredLeader = leftState.furnitureSessionLeader ? finalL : finalR;
                const bool leaderClear = bothEndpointsClear(measuredLeader);
                const bool limit = proposedReason == FurnitureSessionLockReason::kMaxEffort;
                spdlog::debug("P4.2.3 SupportVerify: fourValid={} leaderClear={} limit={} effort={:.3f} retries={}",
                    fourValid, leaderClear, limit, appliedEffort, leftState.seatedFinalRetries);
                const auto decision = SittingGroundProbe::VerifyFinal(fourValid, leaderClear, limit,
                    leftState.seatedFinalRetries, leftState.furnitureSessionLeader || rightState.furnitureSessionLeader);
                if (decision == SittingGroundProbe::FinalDecision::kRetry) {

                    ++leftState.seatedFinalRetries;
                    rightState.seatedFinalRetries = leftState.seatedFinalRetries;
                    for (auto* state : { &leftState, &rightState }) {
                        state->furnitureSessionLocked = false;
                        state->furnitureSessionLockReason = FurnitureSessionLockReason::kNone;
                        state->furnitureSessionEffortDeg = 0.0f;
                        state->nearContactHold = false;
                    }
                    leftMeasure = finalL;
                    rightMeasure = finalR;
                    spdlog::debug("P4.2.3 SupportVerify RETRY: current-angle={:.3f} count={}",
                        appliedEffort, leftState.seatedFinalRetries);
                } else if (decision == SittingGroundProbe::FinalDecision::kReject) {
                    lockPair(0.0f, FurnitureSessionLockReason::kProbeFail);
                }
            }
            if (leftState.furnitureSessionLocked &&
                leftState.furnitureSessionLockReason == FurnitureSessionLockReason::kProbeFail) {

                if (std::abs(appliedEffort) > kEpsilon) {
                    if (!ApplyDirectLocalThighDelta(player, -appliedEffort * leftPair.thigh,
                            -appliedEffort * rightPair.thigh) ||
                        !ApplyDirectLocalCalfDelta(player, -appliedEffort * leftPair.calf,
                            -appliedEffort * rightPair.calf) || !ForceRootWorldPropagation(player)) {
                        return;
                    }
                    appliedEffort = 0.0f;
                }
                spdlog::debug("P4.2.3 SupportVerify REJECT: restored=0.000");
                measureFinal();
            }
        }

        const bool pairNowLocked = leftState.furnitureSessionLocked && rightState.furnitureSessionLocked;
        const bool leaderIsLeft = leftState.furnitureSessionLeader;
        const char* leaderName = leaderIsLeft ? "L" : (rightState.furnitureSessionLeader ? "R" : "NONE");

        if (!pairAlreadyLocked && pairNowLocked) {
            const float lockedEffort = leftState.furnitureSessionEffortDeg;
            const auto reason = leftState.furnitureSessionLockReason;
            spdlog::debug(
                "SE/AE FurnitureSessionLock PAIR_COMMIT: actor={:08X} policy=GLOBAL_LOWEST_SYNC leader={} reason={} sharedEffort={:.3f}",
                static_cast<std::uint32_t>(player->GetFormID()), leaderName,
                sessionReasonName(reason), lockedEffort);

            const bool logSeatCommit = spdlog::get_level() <= spdlog::level::debug;
            const auto finalSeat = logSeatCommit ? ProbeSittingSeat(player, "seat-commit") : SeatSample{};
            if (!finalMeasured) {
                measureFinal();
            }
            spdlog::debug("P4.2.3 SupportStats: reuses={} casts={} finalRetries={}",
                leftState.seatedSupportReuses + rightState.seatedSupportReuses,
                leftState.seatedSupportCasts + rightState.seatedSupportCasts, leftState.seatedFinalRetries);
            const float refZ = player->GetPosition().z;
            LogGroundPoint("seat-commit", "LH", finalL.heelGround, refZ);
            LogGroundPoint("seat-commit", "LT", finalL.toeGround, refZ);
            LogGroundPoint("seat-commit", "RH", finalR.heelGround, refZ);
            LogGroundPoint("seat-commit", "RT", finalR.toeGround, refZ);
            spdlog::debug("P4 GroundCommit: reason={} effort={:.3f} L(H={:.3f} T={:.3f} valid={}/{}) R(H={:.3f} T={:.3f} valid={}/{}) policy=real-ground-only",
                sessionReasonName(reason), lockedEffort, finalL.heel, finalL.toe, finalL.heelValid, finalL.toeValid,
                finalR.heel, finalR.toe, finalR.heelValid, finalR.toeValid);
            if (logSeatCommit) {
                const bool seatValid = finalSeat.confirmed && std::isfinite(finalSeat.gap) &&
                    std::isfinite(finalSeat.scale) && finalSeat.scale > 0.0f && finalSeat.scale <= 3.0f;
                const float targetGap = seatValid ? SittingSeatSolve::kReferenceGap * finalSeat.scale /
                    SittingSeatSolve::kReferenceScale : 0.0f;
                const float error = seatValid ? finalSeat.gap - targetGap : 0.0f;
                spdlog::debug("P4.2.1 JointCommit: seatValid={} seatRef={:08X} hipCenterGap={:.3f} targetGap={:.3f} seatError={:.3f} seatWithinTolerance={} groundReason={} L(H={:.3f} T={:.3f} valid={}/{}) R(H={:.3f} T={:.3f} valid={}/{}) policy=diagnostic-only",
                    seatValid, finalSeat.refID, seatValid ? finalSeat.gap : 0.0f, targetGap, error,
                    seatValid && std::abs(error) <= SittingSeatSolve::kTolerance, sessionReasonName(reason),
                    finalL.heel, finalL.toe, finalL.heelValid, finalL.toeValid,
                    finalR.heel, finalR.toe, finalR.heelValid, finalR.toeValid);
            }
        }

        if (leftState.furnitureSessionLeader) {
            rightState.thighContactRaiseSign = leftState.thighContactRaiseSign;
            rightState.thighContactDirectionValid = leftState.thighContactDirectionValid;
        } else if (rightState.furnitureSessionLeader) {
            leftState.thighContactRaiseSign = rightState.thighContactRaiseSign;
            leftState.thighContactDirectionValid = rightState.thighContactDirectionValid;
        }

        {
            std::scoped_lock lock(autoMutex_);
            leftAuto_ = leftState;
            rightAuto_ = rightState;
        }

        if (leftAction == ContactAction::kProbeNeg || rightAction == ContactAction::kProbeNeg ||
            leftAction == ContactAction::kAcquire || rightAction == ContactAction::kAcquire ||
            leftAction == ContactAction::kProbeFail || rightAction == ContactAction::kProbeFail) {
            const AutoLegState& diagLeader = leftState.furnitureSessionLeader ? leftState : rightState;
            const ContactMeasure& diagMeasure = leftState.furnitureSessionLeader ? leftMeasure : rightMeasure;
            spdlog::debug(
                "SE/AE VerticalKneeLift DIRECTION: actor={:08X} leader={} floor={:.2f} probeEffort={:.2f}deg "
                "action={} phase={} base={:.3f} H={:.3f} T={:.3f} low={:.3f} sign={:.0f} sharedEffort={:.3f} pair(T/C)={:.3f}/{:.3f}",
                static_cast<std::uint32_t>(player->GetFormID()), leaderName,
                kFloorContactClearance, kMinContactDirectionProbeDegrees,
                actionName(leftState.furnitureSessionLeader ? leftAction : rightAction),
                static_cast<unsigned>(diagLeader.thighContactProbePhase),
                diagLeader.thighContactProbeBaselineLowest,
                diagMeasure.heel, diagMeasure.toe, diagMeasure.lowest,
                diagLeader.thighContactRaiseSign,
                leftState.furnitureSessionLocked ? leftState.furnitureSessionEffortDeg : leftState.contactEffortDeg,
                kVerticalKneeLiftThighGain, kVerticalKneeLiftCalfCounterGain);
        }

        const auto applied = directThighPrimaryAppliedCount_.fetch_add(1, std::memory_order_relaxed) + 1;
        if (spdlog::get_level() <= spdlog::level::debug &&
            (applied <= kFrameLogWarmupCount || (!pairAlreadyLocked && (applied % kDirectThighPrimaryLogInterval) == 0))) {
            auto displayMeasure = [](const AutoLegState& state, const ContactMeasure& measure,
                                     float& low, float& heel, float& toe) {
                if (measure.valid) {
                    low = measure.lowest;
                    heel = measure.heel;
                    toe = measure.toe;
                    return;
                }
                const bool hasCommittedMeasure =
                    state.furnitureSessionLockReason == FurnitureSessionLockReason::kAuthoredClearance ||
                    state.furnitureSessionLockReason == FurnitureSessionLockReason::kSolved ||
                    state.furnitureSessionLockReason == FurnitureSessionLockReason::kMaxEffort;
                if (state.furnitureSessionLocked && state.furnitureSessionLeader && hasCommittedMeasure) {
                    low = state.thighContactLastLowest;
                    heel = state.lastHeelClearance;
                    toe = state.lastToeClearance;
                    return;
                }
                low = heel = toe = 999.0f;
            };

            float leftDisplayLow = 999.0f, leftDisplayHeel = 999.0f, leftDisplayToe = 999.0f;
            float rightDisplayLow = 999.0f, rightDisplayHeel = 999.0f, rightDisplayToe = 999.0f;
            displayMeasure(leftState, leftMeasure, leftDisplayLow, leftDisplayHeel, leftDisplayToe);
            displayMeasure(rightState, rightMeasure, rightDisplayLow, rightDisplayHeel, rightDisplayToe);
            const float leftShankTilt = ShankTiltFromWorldVertical(leftCalf, leftFoot);
            const float rightShankTilt = ShankTiltFromWorldVertical(rightCalf, rightFoot);
            const float sharedEffort = leftState.furnitureSessionLocked ?
                leftState.furnitureSessionEffortDeg : leftState.contactEffortDeg;
            spdlog::debug(
                "SE/AE VerticalKneeLift FRAME: actor={:08X} applied={} dt={:.6f} leader={} sharedEffort={:.3f} floor={:.2f} maxEffort={:.1f} response={:.1f} "
                "L(role={} action={} H={:.3f} T={:.3f} low={:.3f} thigh={:.3f} calf={:.3f} shankTilt={:.2f}) "
                "R(role={} action={} H={:.3f} T={:.3f} low={:.3f} thigh={:.3f} calf={:.3f} shankTilt={:.2f})",
                static_cast<std::uint32_t>(player->GetFormID()), applied, delta, leaderName,
                sharedEffort, kFloorContactClearance, maxAbsEffort, response,
                leftState.furnitureSessionLeader ? "LEADER" : "FOLLOWER", actionName(leftAction),
                leftDisplayHeel, leftDisplayToe, leftDisplayLow,
                leftState.thighAssistDeltaDeg, leftState.currentDeltaDeg, leftShankTilt,
                rightState.furnitureSessionLeader ? "LEADER" : "FOLLOWER", actionName(rightAction),
                rightDisplayHeel, rightDisplayToe, rightDisplayLow,
                rightState.thighAssistDeltaDeg, rightState.currentDeltaDeg, rightShankTilt);
        }

    }

    float SEPostAnimationProbe::StoredSittingEffort()
    {
        std::scoped_lock lock(autoMutex_);
        return SittingExitHold::StoredEffort(
            {leftAuto_.furnitureSessionLocked, leftAuto_.furnitureSessionLeader,
                leftAuto_.furnitureSessionEffortDeg, leftAuto_.contactEffortDeg},
            {rightAuto_.furnitureSessionLocked, rightAuto_.furnitureSessionLeader,
                rightAuto_.furnitureSessionEffortDeg, rightAuto_.contactEffortDeg});
    }

    void SEPostAnimationProbe::ForgetSittingVisualRootFallback()
    {

        visualRootFallbackActive_ = false;
        standingVisualRootCaptured_ = false;
        standingVisualRootZ_ = 0.0f;
    }

    void SEPostAnimationProbe::FinishSittingEquipmentTransition()
    {
        ResetActiveCalibration();
        autoFootwearInitialized_ = false;
        autoFootwearCheckAccumulator_ = 0.0f;
    }

    void SEPostAnimationProbe::ReplaySittingExit(RE::PlayerCharacter* player)
    {
        if (!directThighPrimaryEnabled_.load(std::memory_order_acquire)) return;
        const float effort = StoredSittingEffort();
        if (!exitHoldLogged_.exchange(true, std::memory_order_acq_rel)) {
            spdlog::debug("SittingExitHold: actor={:08X} effort={:.3f} policy=REPLAY_ONLY_NO_RAYS",
                static_cast<std::uint32_t>(player->GetFormID()), effort);
        }
        ReplaySittingEffort(player, effort);
    }

    void SEPostAnimationProbe::ReplaySittingEffort(RE::PlayerCharacter* player, float effort)
    {
        if (!directThighPrimaryEnabled_.load(std::memory_order_acquire)) return;
        if (std::abs(effort) <= kEpsilon) return;

        if (!FindNode(player, kLeftThighNode) || !FindNode(player, kRightThighNode) ||
            !FindNode(player, kLeftCalfNode) || !FindNode(player, kRightCalfNode)) return;
        if (ApplyDirectLocalThighDelta(player, effort * kVerticalKneeLiftThighGain,
                effort * kVerticalKneeLiftThighGain) &&
            ApplyDirectLocalCalfDelta(player, effort * kVerticalKneeLiftCalfCounterGain,
                effort * kVerticalKneeLiftCalfCounterGain)) {
            ForceRootWorldPropagation(player);
        }
    }

    void SEPostAnimationProbe::AfterPlayerAnimation(RE::PlayerCharacter* player, float delta)
    {
        if (!runtimeEnabled_.load(std::memory_order_acquire) || !player || !player->Is3DLoaded() || !player->Get3D()) {
            return;
        }

        if (const auto effort = HeelFixManager::GetSingleton().PlayerSittingEquipmentEffort();
            effort && player->GetOccupiedFurniture() &&
            (ReadRawSitSleepState(player) == 3u || ReadRawSitSleepState(player) == 4u)) {
            if (ReadRawSitSleepState(player) == 4u && !exitHoldLogged_.exchange(true, std::memory_order_acq_rel)) {
                spdlog::debug("SittingExitHold: actor={:08X} effort={:.3f} policy=REPLAY_ONLY_NO_RAYS equipment=pending",
                    static_cast<std::uint32_t>(player->GetFormID()), *effort);
            }
            ReplaySittingEffort(player, *effort);
            return;
        }

        if (mode_.load(std::memory_order_acquire) == Mode::kAutoHeelClearance &&
            !HeelFixManager::GetSingleton().HasActiveHeel(player)) {
            RestoreVisualRootFallback(player, "active-heel-lost");
            mode_.store(Mode::kDisabled, std::memory_order_release);
            autoFootwearActive_.store(false, std::memory_order_release);
            autoFootwearFormID_.store(0, std::memory_order_release);
            autoFootwearInitialized_ = false;
            ResetSeatedGate("active-heel-lost", true);
            return;
        }

        RefreshAutomaticFootwearActivation(player, delta);
        const auto mode = mode_.load(std::memory_order_acquire);
        if (mode == Mode::kDisabled) {
            return;
        }

        callbackCount_.fetch_add(1, std::memory_order_relaxed);

        const auto rawSit = ReadRawSitSleepState(player);
        const bool occupied = static_cast<bool>(player->GetOccupiedFurniture());
        const auto poseOwner = mode == Mode::kAutoHeelClearance ?
            HeelFixManager::GetSingleton().GetPlayerPoseOwner() : HeelFixManager::PlayerPoseOwner::kNone;

        if (rawSit == 0u || !occupied) {
            calibrationPendingFurnitureSkipLogged_ = false;
        }

        if (mode == Mode::kAutoHeelClearance && rawSit == 3u && occupied) {
            const auto telemetry = GetAutoTelemetry();
            const bool baselineReady =
                autoCalibrationSignatureValid_.load(std::memory_order_acquire) &&
                telemetry.leftCalibrated && telemetry.rightCalibrated;
            if (!baselineReady) {
                ResetSeatedGate("calibration-pending-furniture-skip", false);
                if (!calibrationPendingFurnitureSkipLogged_) {
                    calibrationPendingFurnitureSkipLogged_ = true;
                    spdlog::info(
                        "SE/AE AutoShoeContact FURNITURE_SKIP: actor={:08X} reason=CALIBRATION_PENDING policy=SAFE_SKIP_CURRENT_FURNITURE_SESSION",
                        static_cast<std::uint32_t>(player->GetFormID()));
                }
                return;
            }
        }

        if (mode == Mode::kAutoHeelClearance && rawSit == 3u && occupied) {
            if (poseOwner == HeelFixManager::PlayerPoseOwner::kStanding) {
                if (visualRootFallbackActive_) {
                    RestoreVisualRootFallback(player, "owner-switch-to-standing");
                }
                ResetSeatedGate("primary-owner-standing", true);
                return;
            }
            if (poseOwner == HeelFixManager::PlayerPoseOwner::kNone) {

                ResetSeatedGate("primary-owner-pending", false);
                return;
            }
        }

        const bool holdSeatedExit =
            mode == Mode::kAutoHeelClearance &&
            rawSit == 4u && occupied &&
            poseOwner == HeelFixManager::PlayerPoseOwner::kSeated;

        if ((rawSit != 3u && !holdSeatedExit) || !occupied) {
            const char* reason = rawSit == 4u ? "exit-event-complete-or-owner-released" :
                                 rawSit == 2u ? "enter-state-2" :
                                 rawSit == 0u ? "standing-state-0" :
                                 !occupied ? "no-occupied-furniture" : "non-seated-state";

            if (mode == Mode::kAutoHeelClearance) {
                RestoreVisualRootFallback(player, reason);
            }
            ResetSeatedGate(reason, true);

            if (mode == Mode::kAutoHeelClearance) {

                TryAutoCalibrateStanding(player, delta);
            }

            return;
        }

        if (holdSeatedExit && !seatedGateOpen_.load(std::memory_order_acquire)) {
            return;
        }

        if (!seatedGateOpen_.load(std::memory_order_acquire)) {
            const float dt = std::clamp(delta, 0.0f, 0.050f);
            const float previous = seatedStableSeconds_.load(std::memory_order_acquire);
            const float stable = std::min(kSeatedSettleSeconds, previous + dt);
            seatedStableSeconds_.store(stable, std::memory_order_release);
            if (stable + 0.0001f < kSeatedSettleSeconds) {
                return;
            }

            seatedGateOpen_.store(true, std::memory_order_release);
            const auto formID = static_cast<std::uint32_t>(player->GetFormID());
            spdlog::debug(
                "SE/AE PostAnimSeatGate OPEN: actor={:08X} rawSit={} occupied={} stableMs={} mode={} production=GLOBAL_LOWEST_PAIR_LIFT correctionStart=0 support=REAL_FOUR_POINT pairPolicy=LOWEST_LEADER+SYNC_FOLLOWER stop=BOTH_LEADER_ENDPOINTS_CLEAR sessionLock=FIRST_STAGE_ONLY",
                formID, rawSit, occupied, static_cast<unsigned>(kSeatedSettleSeconds * 1000.0f), ModeName(mode));
        }

        if (mode == Mode::kAutoHeelClearance) {

            const bool cancelRoot = HeelFixManager::GetSingleton().ShouldCancelPlayerHeelRootForCurrentPose();
            if (cancelRoot) {
                const bool applied = ApplyVisualRootFallback(player);
                if (applied) {
                    spdlog::debug(
                        "SE/AE AutoShoeContact ROOT_GATE: actor={:08X} pose=SIT action=CANCEL_STANDING_ROOT rootZ={:.3f}",
                        static_cast<std::uint32_t>(player->GetFormID()), standingVisualRootZ_);
                }
            } else if (visualRootFallbackActive_) {

                RestoreVisualRootFallback(player, "pose-class-changed-to-standing");
            }

            if (holdSeatedExit) {
                ReplaySittingExit(player);
                return;
            }
            exitHoldLogged_.store(false, std::memory_order_release);
            if (!HeelFixManager::GetSingleton().IsPlayerSittingSeatReady()) {
                return;
            }
            RunDirectThighPrimaryProbe(player, delta);
            return;
        }

    }
}
