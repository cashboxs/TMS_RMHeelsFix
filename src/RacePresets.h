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

    struct RaceCalibration
    {
        VanillaRaceFamily family{ VanillaRaceFamily::kUnsupported };
        float standingHeightScale{ 1.0f };
        float sittingSeatOffset{ 0.0f };
        bool configured{ false };
        bool supported{ false };
    };

    [[nodiscard]] VanillaRaceFamily ResolveVanillaRaceFamily(const RE::TESRace* race);
    [[nodiscard]] VanillaRaceFamily ResolveVanillaRaceFamily(const RE::Actor* actor);
    [[nodiscard]] const char* VanillaRaceFamilyName(VanillaRaceFamily family) noexcept;
    [[nodiscard]] std::string CurrentRaceDisplayName(const RE::TESRace* race);

    class RaceCalibrationStore
    {
    public:
        static void Initialize();
        [[nodiscard]] static RaceCalibration Get(VanillaRaceFamily family);
        [[nodiscard]] static RaceCalibration Get(const RE::Actor* actor);
        static bool Set(VanillaRaceFamily family, float standingHeightScale, float sittingSeatOffset, bool persist = true);
        static bool Reset(VanillaRaceFamily family, bool persist = true);
    };
}
