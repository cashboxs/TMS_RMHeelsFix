// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once
#include <cmath>
#include <cstdint>
#include "SittingPelvisBlendPolicy.h"

namespace TMS::RMHeelFix::SittingEquipment
{
    inline constexpr float kSettleMs = 350.0f;
    inline constexpr float kMissingHeelSettleMs = 1000.0f;
    inline constexpr float kHeelTolerance = 0.01f;
    struct Signature { std::uint32_t footwear{}; float heel{}; bool readable{}; };
    inline bool Same(const Signature& a, const Signature& b) noexcept
    {
        return a.footwear == b.footwear && a.readable == b.readable &&
            std::abs(a.heel - b.heel) <= kHeelTolerance;
    }
    enum class Decision { Wait, Keep, Change };
    inline Decision Decide(const Signature& committed, const Signature& observed,
        float quietMs, bool alreadyDirty) noexcept
    {
        if (!std::isfinite(observed.heel) || !std::isfinite(quietMs) || quietMs < kSettleMs)
            return Decision::Wait;

        if (!observed.readable) {
            if (quietMs < kMissingHeelSettleMs) return Decision::Wait;
            if (observed.footwear && observed.footwear == committed.footwear && committed.heel > kHeelTolerance)
                return alreadyDirty ? Decision::Change : Decision::Keep;
        }

        return alreadyDirty || observed.footwear != committed.footwear ||
            std::abs(observed.heel - committed.heel) > kHeelTolerance ? Decision::Change : Decision::Keep;
    }
    inline bool RootReady(float heel, float internal, bool hasRootKey, float stored, float localZ, float visualTolerance) noexcept
    {
        return std::isfinite(heel) && std::isfinite(internal) && std::isfinite(stored) &&
            std::isfinite(localZ) && heel > kHeelTolerance && hasRootKey &&
            std::abs(internal - heel) <= kHeelTolerance && std::abs(stored + heel) <= kHeelTolerance &&
            std::abs(localZ - (internal + stored)) <= visualTolerance;
    }
    inline float Released(float from, float elapsedMs) noexcept
    {
        return SittingPelvisBlend::Sample(SittingPelvisBlend::Begin(from, 0.0f), elapsedMs).offset;
    }
}
