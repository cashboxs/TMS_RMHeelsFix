// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once
#include "StandingSurfaceProbePolicy.h"
#include <array>

namespace TMS::RMHeelFix::SittingGroundProbe
{
    struct PenetrationContext
    {
        bool heelValid{ false };
        float heelZ{};
        float actorRefZ{};
        float soleZ{};
    };

    struct SupportReference
    {
        StandingSurfaceProbe::Hit hit{};
        float x{};
        float y{};
    };

    inline constexpr float kReuseRadius = 0.75f;
    inline constexpr float kConfirmRadius = 2.5f;
    inline constexpr float kConfirmHeightDelta = 0.35f;

    inline bool ReferenceUsable(const SupportReference& ref)
    {
        return ref.hit.valid && !ref.hit.ignored && !ref.hit.malformed &&
            ref.hit.refID != 0 && ref.hit.baseID != 0 && ref.hit.layer == 1 &&
            std::isfinite(ref.hit.z) && std::isfinite(ref.hit.normalZ) && ref.hit.normalZ >= 0.995f &&
            std::isfinite(ref.x) && std::isfinite(ref.y);
    }

    inline bool WithinRadius(const SupportReference& ref, float x, float y, float radius)
    {
        if (!ReferenceUsable(ref) || !std::isfinite(x) || !std::isfinite(y)) {
            return false;
        }
        const float dx = x - ref.x;
        const float dy = y - ref.y;
        return dx * dx + dy * dy <= radius * radius;
    }

    inline bool MatchesConfirmedTop(const SupportReference& ref, const StandingSurfaceProbe::Hit& hit)
    {
        return ReferenceUsable(ref) && hit.valid && !hit.ignored && !hit.malformed &&
            hit.refID == ref.hit.refID && hit.baseID == ref.hit.baseID && hit.layer == ref.hit.layer &&
            std::isfinite(hit.z) && std::isfinite(hit.normalZ) && hit.normalZ >= 0.995f &&
            std::abs(hit.z - ref.hit.z) <= kConfirmHeightDelta;
    }

    enum class FinalDecision { kAccept, kRetry, kReject };
    inline constexpr unsigned kMaxFinalRetries = 2;
    inline FinalDecision VerifyFinal(bool fourValid, bool leaderClear, bool limit,
        unsigned retries, bool hasLeader)
    {
        if (!fourValid || !hasLeader) return FinalDecision::kReject;
        if (leaderClear || limit) return FinalDecision::kAccept;
        return retries < kMaxFinalRetries ? FinalDecision::kRetry : FinalDecision::kReject;
    }

    inline bool IsPenetratedSupport(const StandingSurfaceProbe::Hit& top,
        const StandingSurfaceProbe::Hit& underside, float anchor, const PenetrationContext& context)
    {
        constexpr float maxThickness = 4.0f;
        constexpr float maxHeelDelta = 3.0f;
        constexpr float maxRefDelta = 6.0f;
        const float thickness = top.z - underside.z;
        return context.heelValid && std::isfinite(context.heelZ) &&
            std::isfinite(context.actorRefZ) && std::isfinite(context.soleZ) &&
            top.refID != 0 && top.baseID != 0 && top.refID == underside.refID &&
            top.baseID == underside.baseID && top.layer == underside.layer &&
            top.normalZ >= 0.95f && underside.normalZ <= -0.85f &&
            thickness > 0.5f && thickness <= maxThickness &&
            anchor <= underside.z + 0.01f && context.soleZ < anchor &&
            std::abs(top.z - context.heelZ) <= maxHeelDelta &&
            std::abs(top.z - context.actorRefZ) <= maxRefDelta;
    }

    template <class Cast>
    StandingSurfaceProbe::Result FindSupport(float anchor, float above, float below, float minNormal,
        Cast&& cast, PenetrationContext context = {}, const SupportReference* confirmed = nullptr)
    {
        constexpr float step = 0.5f;
        constexpr float maxRise = 12.0f;
        const float top = anchor + above;
        const float bottom = anchor - below;
        StandingSurfaceProbe::Result out{};
        if (!std::isfinite(anchor) || !std::isfinite(top) || !std::isfinite(bottom) ||
            !std::isfinite(minNormal) || top <= bottom) {
            out.reason = "invalid-segment";
            return out;
        }
        auto query = [&](float from, float to) {
            ++out.casts;
            auto hit = cast(from, to);
            if (hit.valid && (!std::isfinite(hit.z) || !std::isfinite(hit.normalZ) ||
                hit.z < std::min(from, to) - 0.01f || hit.z > std::max(from, to) + 0.01f)) {
                hit.valid = false;
                hit.malformed = true;
            }
            if (hit.valid && from > to && hit.normalZ < minNormal) {
                hit.ignored = true;
            }
            return hit;
        };
        float from = top;
        for (unsigned n = 0; n < 6 && from > bottom; ++n) {
            const auto hit = query(from, bottom);
            if (!hit.valid) {
                out.reason = hit.malformed ? "invalid-hit" : "no-hit";
                return out;
            }
            if (hit.ignored) {
                ++out.skipped;
                from = std::min(from - step, hit.z - step);
                continue;
            }
            if (hit.z > anchor + maxRise) {
                ++out.overhangs;
                from = std::min(from - step, std::min(hit.z - step, anchor + maxRise));
                continue;
            }

            if (confirmed && MatchesConfirmedTop(*confirmed, hit)) {
                out.hit = hit;
                out.reason = "confirmed-support";
                return out;
            }
            if (hit.z > anchor + 1.0f) {
                const float upEnd = hit.z + step;
                float upFrom = anchor;
                bool resolved = false;
                bool overhead = false;
                for (unsigned u = 0; u < 4 && upFrom < upEnd; ++u) {
                    const auto up = query(upFrom, upEnd);
                    if (up.malformed) {
                        out.reason = "invalid-reverse-hit";
                        return out;
                    }
                    if (!up.valid) {
                        resolved = true;
                        break;
                    }
                    if (up.ignored) {
                        ++out.skipped;
                        upFrom = std::max(upFrom + step, up.z + step);
                        continue;
                    }
                    overhead = up.z < hit.z - step;
                    if (overhead && IsPenetratedSupport(hit, up, anchor, context)) {
                        out.hit = hit;
                        out.reason = "penetrated-support";
                        return out;
                    }
                    resolved = true;
                    break;
                }
                if (!resolved) {
                    out.reason = "reverse-unresolved";
                    return out;
                }
                if (overhead) {
                    ++out.overhangs;
                    from = std::min(from - step, anchor - step);
                    continue;
                }
            }
            out.hit = hit;
            out.reason = "candidate";
            return out;
        }
        out.reason = "retry-limit-or-end";
        return out;
    }

    inline bool CalibrationSurfaceOK(const std::array<float, 4>& z,
        const std::array<float, 4>& drops, const std::array<float, 4>& normals)
    {
        for (std::size_t i = 0; i < z.size(); ++i) {
            if (!std::isfinite(z[i]) || !std::isfinite(drops[i]) || !std::isfinite(normals[i]) ||
                drops[i] < -0.5f || drops[i] > 40.0f || normals[i] < 0.9961947f) {
                return false;
            }
        }
        const auto [lo, hi] = std::minmax_element(z.begin(), z.end());
        return *hi - *lo <= 1.0f;
    }

    inline bool SameCalibrationSurface(const std::array<float, 4>& before, const std::array<float, 4>& after)
    {
        for (std::size_t i = 0; i < before.size(); ++i) {
            if (!std::isfinite(before[i]) || !std::isfinite(after[i]) || std::abs(before[i] - after[i]) > 0.5f) {
                return false;
            }
        }
        return true;
    }
}
