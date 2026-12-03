// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once
#include <algorithm>
#include <cmath>
#include <limits>

namespace TMS::RMHeelFix::StandingSurfaceSolve
{
    inline constexpr float kTargetHandGap = 3.5f;
    inline constexpr float kTolerance = 1.0f;

    struct State
    {
        bool started{};
        float bestAngle{};
        float bestError{ std::numeric_limits<float>::max() };
        float previousAngle{};
        float previousError{};
        unsigned moves{};
    };
    struct Decision { float angle{}; bool finished{}; const char* reason{}; };

    inline Decision Next(State& state, float angle, float error, float maxAngle)
    {
        constexpr float maxStep = 6.0f;
        constexpr unsigned maxMoves = 4;
        if (!std::isfinite(angle) || !std::isfinite(error) || !std::isfinite(maxAngle) || maxAngle <= 0.0f) {
            return { 0.0f, true, "invalid-input" };
        }
        if (!state.started) {
            state.started = true;
            state.bestAngle = angle;
        }
        const float absError = std::abs(error);
        if (absError < state.bestError) {
            state.bestError = absError;
            state.bestAngle = angle;
        }
        if (absError <= kTolerance) {
            return { angle, true, "converged" };
        }
        float response = 0.8f;
        if (state.moves > 0) {
            const float dAngle = angle - state.previousAngle;
            const float dError = state.previousError - error;
            if (std::abs(dAngle) < 0.05f || dError / dAngle < 0.10f || !std::isfinite(dError / dAngle)) {
                return { 0.0f, true, "no-valid-response" };
            }
            response = std::clamp(dError / dAngle, 0.10f, 5.0f);
        }
        if (state.moves >= maxMoves) {
            return { state.bestAngle, true, "iteration-limit" };
        }
        const float next = std::clamp(angle + std::clamp(error / response, -maxStep, maxStep), -maxAngle, maxAngle);
        if (std::abs(next - angle) < 0.05f) {
            return { state.bestAngle, true, "angle-limit" };
        }
        state.previousAngle = angle;
        state.previousError = error;
        ++state.moves;
        return { next, false, "adjust" };
    }
}
