// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace TMS::RMHeelFix::StandingSurfaceProbe
{
    struct Hit
    {
        bool valid{ false };
        bool malformed{ false };
        bool ignored{ false };
        float z{};
        float normalZ{};
        std::uint32_t refID{};
        std::uint32_t baseID{};
        int layer{ -1 };
    };

    struct Result
    {
        Hit hit{};
        unsigned casts{};
        unsigned skipped{};
        unsigned overhangs{};
        const char* reason{ "no-hit" };
    };

    template <class Cast>
    Result Find(float anchor, float top, float bottom, float maxRise, Cast&& cast)
    {
        constexpr float step = 0.5f;
        Result out{};
        if (!std::isfinite(anchor) || !std::isfinite(top) || !std::isfinite(bottom) ||
            !std::isfinite(maxRise) || maxRise < 0.0f || top <= bottom) {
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
}
