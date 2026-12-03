// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#pragma once

namespace TMS::RMHeelFix
{
    enum class VanillaRaceFamily : std::uint8_t
    {
        kUnsupported = 0,
        kArgonian,
        kBreton,
        kDarkElf,
        kHighElf,
        kImperial,
        kKhajiit,
        kNord,
        kOrc,
        kRedguard,
        kWoodElf
    };

    struct RacePresetKey
    {
        VanillaRaceFamily family{ VanillaRaceFamily::kUnsupported };
        std::string customID;

        [[nodiscard]] bool IsSupported() const noexcept
        {
            return family != VanillaRaceFamily::kUnsupported || !customID.empty();
        }
        [[nodiscard]] bool IsCustom() const noexcept { return !customID.empty(); }
        auto operator<=>(const RacePresetKey&) const = default;
    };

    struct RaceCalibration
    {
        RacePresetKey key{};
        float standingHeightScale{ 1.0f };
        float sittingSeatOffset{ 0.0f };
        bool configured{ false };
        bool supported{ false };
    };

    [[nodiscard]] VanillaRaceFamily ResolveVanillaRaceFamily(const RE::TESRace* race);
    [[nodiscard]] VanillaRaceFamily ResolveVanillaRaceFamily(const RE::Actor* actor);
    [[nodiscard]] const char* VanillaRaceFamilyName(VanillaRaceFamily family) noexcept;
    [[nodiscard]] std::string CurrentRaceDisplayName(const RE::TESRace* race);
    [[nodiscard]] RacePresetKey ResolveRacePresetKey(const RE::TESRace* race);
    [[nodiscard]] RacePresetKey ResolveRacePresetKey(const RE::Actor* actor);
    [[nodiscard]] std::string RacePresetKeyLabel(const RacePresetKey& key);

    class RaceCalibrationStore
    {
    public:
        static void Initialize();
        [[nodiscard]] static RaceCalibration Get(const RacePresetKey& key);
        [[nodiscard]] static RaceCalibration Get(const RE::Actor* actor);
        static bool Set(const RacePresetKey& key, float standingHeightScale, float sittingSeatOffset, bool persist = true);
        static bool Reset(const RacePresetKey& key, bool persist = true);
    };
}
