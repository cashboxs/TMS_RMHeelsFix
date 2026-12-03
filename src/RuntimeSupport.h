// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once

#include <cstdint>
#include <REL/Version.h>

namespace TMS::RMHeelFix::RuntimeSupport
{
    inline constexpr REL::Version kSE{1, 5, 97, 0};
    inline constexpr REL::Version kAE{1, 6, 1170, 0};
    inline constexpr REL::Version kModern{1, 7, 104, 0};
    inline constexpr REL::Version kMinSESKSE{2, 0, 20, 0};
    inline constexpr REL::Version kMinAESKSE{2, 2, 6, 0};
    inline constexpr REL::Version kMinModernSKSE{2, 3, 1, 0};
    inline constexpr auto kSupported = "SE 1.5.97 / AE 1.6.1170 / AE 1.7.104";

    [[nodiscard]] constexpr bool IsSupported(REL::Version runtime) noexcept
    {
        return runtime == kSE || runtime == kAE || runtime == kModern;
    }

    [[nodiscard]] constexpr bool Accepts(REL::Version runtime, std::uint32_t skseVersion) noexcept
    {
        if (runtime == kSE) return skseVersion >= kMinSESKSE.pack();
        if (runtime == kAE) return skseVersion >= kMinAESKSE.pack();
        if (runtime == kModern) return skseVersion >= kMinModernSKSE.pack();
        return false;
    }

    static_assert(IsSupported(kSE) && IsSupported(kAE) && IsSupported(kModern));
    static_assert(!IsSupported({1, 6, 1179, 0}) && !IsSupported({1, 4, 15, 0}));
    static_assert(Accepts(kSE, kMinSESKSE.pack()));
    static_assert(Accepts(kAE, kMinAESKSE.pack()));
    static_assert(Accepts(kModern, kMinModernSKSE.pack()));
    static_assert(!Accepts(kSE, REL::Version{2, 0, 19, 0}.pack()));
    static_assert(!Accepts(kAE, REL::Version{2, 2, 5, 0}.pack()));
    static_assert(!Accepts(kModern, REL::Version{2, 3, 0, 0}.pack()));
    static_assert(!Accepts({1, 7, 105, 0}, kMinModernSKSE.pack()));
}
