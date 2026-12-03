// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once
#include <algorithm>
#include <cmath>

namespace TMS::RMHeelFix::SittingPelvisBlend
{
    inline constexpr int kDurationMs = 450;
    inline constexpr float kWriteTolerance = 0.01f;
    struct State { bool active{}; float from{}; float target{}; bool midpointLogged{}; };
    struct Frame { float offset{}; bool finished{}; };
    inline State Begin(float from, float target) noexcept
    {
        return {std::isfinite(from) && std::isfinite(target) && std::abs(target - from) > 0.001f,
            from, target, false};
    }
    inline Frame Sample(const State& state, float elapsedMs) noexcept
    {
        if (!state.active) return {state.target, true};
        const float t = std::clamp(elapsedMs / static_cast<float>(kDurationMs), 0.0f, 1.0f);
        if (t >= 1.0f) return {state.target, true};
        const float eased = t * t * (3.0f - 2.0f * t);
        return {state.from + (state.target - state.from) * eased, false};
    }
}
