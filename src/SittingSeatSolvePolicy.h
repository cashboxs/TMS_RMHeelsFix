// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once
#include <algorithm>
#include <cmath>

namespace TMS::RMHeelFix::SittingSeatSolve
{
    inline constexpr float kReferenceGap = 9.0f;
    inline constexpr float kReferenceScale = 0.95f;
    inline constexpr float kTolerance = 1.0f;
    inline constexpr float kMaxStep = 4.0f;
    inline constexpr float kMaxOffset = 15.0f;
    inline constexpr unsigned kMaxMoves = 3;

    inline float HipCenterGap(float leftHipZ, float rightHipZ, float seatZ) noexcept
    {
        return ((leftHipZ - seatZ) + (rightHipZ - seatZ)) * 0.5f;
    }
    struct State { unsigned moves{}; float previousOffset{}; float previousGap{}; };
    struct Decision { float offset{}; bool finished{}; const char* reason{}; };
    inline Decision Next(State& state, float offset, float gap, float scale, bool confirmed)
    {
        if (!confirmed || !std::isfinite(offset) || !std::isfinite(gap) ||
            !std::isfinite(scale) || scale <= 0.0f || scale > 3.0f) {
            return {0.0f, true, "invalid-seat"};
        }
        const float target = kReferenceGap * scale / kReferenceScale;
        const float error = target - gap;
        if (std::abs(error) <= kTolerance) return {offset, true, "converged"};
        float response = 1.0f;
        if (state.moves) {
            const float d = offset - state.previousOffset;
            if (std::abs(d) < 0.05f) return {0.0f, true, "no-response"};
            response = (gap - state.previousGap) / d;
            if (!std::isfinite(response) || response < 0.25f || response > 2.0f)
                return {0.0f, true, "no-response"};
        }
        if (state.moves >= kMaxMoves) return {0.0f, true, "iteration-limit"};
        const float next = std::clamp(offset + std::clamp(error / response, -kMaxStep, kMaxStep), -kMaxOffset, kMaxOffset);
        if (std::abs(next - offset) < 0.05f) return {0.0f, true, "offset-limit"};
        state.previousOffset = offset;
        state.previousGap = gap;
        ++state.moves;
        return {next, false, "adjust"};
    }
}
