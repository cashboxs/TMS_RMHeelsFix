// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once

namespace TMS::RMHeelFix::SittingExitHold
{
    struct Leg
    {
        bool locked{};
        bool leader{};
        float lockedEffort{};
        float currentEffort{};
    };

    constexpr float StoredEffort(const Leg& left, const Leg& right) noexcept
    {
        if (left.locked && right.locked) return left.lockedEffort;
        if (left.leader) return left.currentEffort;
        if (right.leader) return right.currentEffort;
        return 0.0f;
    }
}
