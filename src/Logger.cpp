// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#include "PCH.h"
#include "Logger.h"

namespace TMS::RMHeelFix
{
    void SetLoggerState(bool logEnabled, bool debugLog)
    {
        const auto level = logEnabled ?
            (debugLog ? spdlog::level::debug : spdlog::level::info) :
            spdlog::level::off;
        spdlog::set_level(level);
        spdlog::flush_on(level);
    }
}
