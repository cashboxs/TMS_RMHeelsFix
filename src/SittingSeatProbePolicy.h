// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once
#include "StandingSurfaceProbePolicy.h"
#include <array>
#include <cstddef>

namespace TMS::RMHeelFix::SittingSeatProbe
{
    constexpr float kAbove = 8.0f;
    constexpr float kBelow = 32.0f;
    constexpr float kMinNormal = 0.85f;
    constexpr float kClusterSpread = 1.5f;
    constexpr unsigned kMaxCasts = 6;

    template <class Cast>
    StandingSurfaceProbe::Result Find(float pelvisZ, Cast&& cast)
    {
        StandingSurfaceProbe::Result result{};
        if (!std::isfinite(pelvisZ)) {
            result.reason = "invalid-anchor";
            return result;
        }
        float from = pelvisZ + kAbove;
        const float bottom = pelvisZ - kBelow;
        for (unsigned i = 0; i < kMaxCasts && from > bottom; ++i) {
            ++result.casts;
            const auto hit = cast(from, bottom);
            if (!hit.valid) {
                result.reason = hit.malformed ? "invalid-hit" : "no-hit";
                return result;
            }
            if (!std::isfinite(hit.z) || !std::isfinite(hit.normalZ) ||
                hit.z < bottom - 0.01f || hit.z > from + 0.01f) {
                result.reason = "invalid-hit";
                return result;
            }
            if (hit.ignored || hit.normalZ < kMinNormal) {
                ++result.skipped;
                from = std::min(from - 0.5f, hit.z - 0.5f);
                continue;
            }
            result.hit = hit;
            result.reason = "candidate";
            return result;
        }
        result.reason = "retry-limit-or-end";
        return result;
    }

    struct Summary
    {
        unsigned count{};
        std::uint32_t refID{};
        float z{};
        float spread{};
        bool matched{};
        bool valid{};
    };

    template <std::size_t N>
    Summary Summarize(const std::array<StandingSurfaceProbe::Hit, N>& hits, std::uint32_t occupied)
    {
        Summary best{};
        for (const auto& seed : hits) {
            if (!seed.valid || seed.ignored || !seed.refID || !std::isfinite(seed.z) ||
                !std::isfinite(seed.normalZ) || seed.normalZ < kMinNormal) {
                continue;
            }
            Summary candidate{};
            candidate.refID = seed.refID;
            candidate.matched = occupied != 0 && seed.refID == occupied;
            float hi = seed.z;
            float sum = 0.0f;
            for (const auto& hit : hits) {
                if (hit.valid && !hit.ignored && hit.refID == seed.refID &&
                    std::isfinite(hit.z) && std::isfinite(hit.normalZ) && hit.normalZ >= kMinNormal &&
                    hit.z >= seed.z && hit.z - seed.z <= kClusterSpread) {
                    ++candidate.count;
                    sum += hit.z - seed.z;
                    hi = std::max(hi, hit.z);
                }
            }
            if (!candidate.count) {
                continue;
            }
            candidate.z = seed.z + sum / static_cast<float>(candidate.count);
            candidate.spread = hi - seed.z;
            candidate.valid = candidate.count >= 3;

            const bool better = !best.count ||
                (candidate.valid != best.valid ? candidate.valid :
                candidate.matched != best.matched ? candidate.matched :
                candidate.count != best.count ? candidate.count > best.count :
                candidate.spread < best.spread);
            if (better) {
                best = candidate;
            }
        }
        return best;
    }
}
