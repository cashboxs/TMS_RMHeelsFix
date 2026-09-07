#include "PCH.h"
#include "RacePresets.h"

namespace TMS::RMHeelFix
{
    namespace
    {
        constexpr std::string_view kRacePresetPath = "Data/SKSE/Plugins/TMS_RMHeelFix_RacePresets.ini";

        struct RaceEntry
        {
            VanillaRaceFamily family;
            std::string_view name;
            std::string_view editorID;
        };

        constexpr std::array<RaceEntry, 10> kVanillaRaces{
            RaceEntry{ VanillaRaceFamily::kArgonian, "Argonian", "ArgonianRace" },
            RaceEntry{ VanillaRaceFamily::kBreton, "Breton", "BretonRace" },
            RaceEntry{ VanillaRaceFamily::kDarkElf, "Dark Elf", "DarkElfRace" },
            RaceEntry{ VanillaRaceFamily::kHighElf, "High Elf", "HighElfRace" },
            RaceEntry{ VanillaRaceFamily::kImperial, "Imperial", "ImperialRace" },
            RaceEntry{ VanillaRaceFamily::kKhajiit, "Khajiit", "KhajiitRace" },
            RaceEntry{ VanillaRaceFamily::kNord, "Nord", "NordRace" },
            RaceEntry{ VanillaRaceFamily::kOrc, "Orc", "OrcRace" },
            RaceEntry{ VanillaRaceFamily::kRedguard, "Redguard", "RedguardRace" },
            RaceEntry{ VanillaRaceFamily::kWoodElf, "Wood Elf", "WoodElfRace" }
        };

        std::mutex g_mutex;
        bool g_initialized = false;
        std::map<VanillaRaceFamily, RaceCalibration> g_calibrations;

        std::string Trim(std::string value)
        {
            const auto first = value.find_first_not_of(" \t\r\n");
            if (first == std::string::npos) {
                return {};
            }
            const auto last = value.find_last_not_of(" \t\r\n");
            return value.substr(first, last - first + 1);
        }

        float ParseFloat(const std::string& value, float fallback)
        {
            try {
                std::size_t consumed = 0;
                const float parsed = std::stof(Trim(value), &consumed);
                return consumed > 0 && std::isfinite(parsed) ? parsed : fallback;
            } catch (...) {
                return fallback;
            }
        }

        const RaceEntry* FindEntry(VanillaRaceFamily family)
        {
            const auto it = std::find_if(kVanillaRaces.begin(), kVanillaRaces.end(), [family](const auto& entry) {
                return entry.family == family;
            });
            return it != kVanillaRaces.end() ? std::addressof(*it) : nullptr;
        }

        VanillaRaceFamily FindFamilyBySection(std::string_view section)
        {
            constexpr std::string_view prefix = "Race.";
            if (!section.starts_with(prefix)) {
                return VanillaRaceFamily::kUnsupported;
            }
            const auto name = section.substr(prefix.size());
            const auto it = std::find_if(kVanillaRaces.begin(), kVanillaRaces.end(), [name](const auto& entry) {
                return entry.name == name;
            });
            return it != kVanillaRaces.end() ? it->family : VanillaRaceFamily::kUnsupported;
        }

        void EnsureDefaultsLocked()
        {
            for (const auto& entry : kVanillaRaces) {
                if (!g_calibrations.contains(entry.family)) {
                    g_calibrations.emplace(entry.family, RaceCalibration{ entry.family, 1.0f, 0.0f, false, true });
                }
            }
        }

        void ReadLocked()
        {
            g_calibrations.clear();
            EnsureDefaultsLocked();

            std::ifstream input(kRacePresetPath.data());
            if (!input.is_open()) {
                return;
            }

            VanillaRaceFamily active = VanillaRaceFamily::kUnsupported;
            std::string line;
            while (std::getline(input, line)) {
                const auto trimmed = Trim(line);
                if (trimmed.empty() || trimmed.front() == ';' || trimmed.front() == '#') {
                    continue;
                }
                if (trimmed.front() == '[' && trimmed.back() == ']') {
                    const auto section = std::string_view(trimmed).substr(1, trimmed.size() - 2);
                    active = FindFamilyBySection(section);
                    continue;
                }
                if (active == VanillaRaceFamily::kUnsupported) {
                    continue;
                }

                const auto split = trimmed.find('=');
                if (split == std::string::npos) {
                    continue;
                }
                const auto key = Trim(trimmed.substr(0, split));
                const auto value = Trim(trimmed.substr(split + 1));
                auto& calibration = g_calibrations[active];
                if (key == "Standing") {
                    calibration.standingHeightScale = std::clamp(ParseFloat(value, calibration.standingHeightScale), 0.80f, 1.20f);
                    calibration.configured = true;
                } else if (key == "Sitting") {
                    calibration.sittingSeatOffset = std::clamp(ParseFloat(value, calibration.sittingSeatOffset), -15.0f, 15.0f);
                    calibration.configured = true;
                }
            }
        }

        bool WriteLocked()
        {
            const std::filesystem::path path(kRacePresetPath);
            std::error_code ec;
            std::filesystem::create_directories(path.parent_path(), ec);
            const auto temp = path.string() + ".tmp";
            {
                std::ofstream output(temp, std::ios::trunc | std::ios::binary);
                if (!output.is_open()) {
                    return false;
                }
                for (const auto& entry : kVanillaRaces) {
                    const auto it = g_calibrations.find(entry.family);
                    if (it == g_calibrations.end() || !it->second.configured) {
                        continue;
                    }
                    const auto& calibration = it->second;
                    output << "[Race." << entry.name << "]\n";
                    output << std::format("Standing = {:.3f}\n", std::clamp(calibration.standingHeightScale, 0.80f, 1.20f));
                    output << std::format("Sitting = {:.3f}\n\n", std::clamp(calibration.sittingSeatOffset, -15.0f, 15.0f));
                }
                if (!output.good()) {
                    return false;
                }
            }
            std::filesystem::remove(path, ec);
            ec.clear();
            std::filesystem::rename(temp, path, ec);
            if (ec) {
                std::filesystem::remove(temp, ec);
                return false;
            }
            return true;
        }
    }

    VanillaRaceFamily ResolveVanillaRaceFamily(const RE::TESRace* race)
    {
        if (!race) {
            return VanillaRaceFamily::kUnsupported;
        }
        const char* editorIDRaw = race->GetFormEditorID();
        if (!editorIDRaw || !*editorIDRaw) {
            return VanillaRaceFamily::kUnsupported;
        }
        const std::string_view editorID(editorIDRaw);
        for (const auto& entry : kVanillaRaces) {
            if (editorID == entry.editorID) {
                return entry.family;
            }
            std::string vampireID(entry.editorID);
            vampireID += "Vampire";
            if (editorID == vampireID) {
                return entry.family;
            }
        }
        return VanillaRaceFamily::kUnsupported;
    }

    VanillaRaceFamily ResolveVanillaRaceFamily(const RE::Actor* actor)
    {
        return actor ? ResolveVanillaRaceFamily(actor->GetRace()) : VanillaRaceFamily::kUnsupported;
    }

    const char* VanillaRaceFamilyName(VanillaRaceFamily family) noexcept
    {
        if (const auto* entry = FindEntry(family)) {
            return entry->name.data();
        }
        return "Unsupported";
    }

    std::string CurrentRaceDisplayName(const RE::TESRace* race)
    {
        if (!race) {
            return "Unknown";
        }
        const char* editorIDRaw = race->GetFormEditorID();
        if (!editorIDRaw || !*editorIDRaw) {
            return "Unknown";
        }
        const std::string_view editorID(editorIDRaw);
        for (const auto& entry : kVanillaRaces) {
            if (editorID == entry.editorID) {
                return std::string(entry.name);
            }
            std::string vampireID(entry.editorID);
            vampireID += "Vampire";
            if (editorID == vampireID) {
                return std::string(entry.name) + " Vampire";
            }
        }
        return std::string(editorID);
    }

    void RaceCalibrationStore::Initialize()
    {
        std::scoped_lock lock(g_mutex);
        if (!g_initialized) {
            ReadLocked();
            g_initialized = true;
        }
    }

    RaceCalibration RaceCalibrationStore::Get(VanillaRaceFamily family)
    {
        Initialize();
        std::scoped_lock lock(g_mutex);
        if (family == VanillaRaceFamily::kUnsupported) {
            return RaceCalibration{};
        }
        const auto it = g_calibrations.find(family);
        return it != g_calibrations.end() ? it->second : RaceCalibration{ family, 1.0f, 0.0f, false, true };
    }

    RaceCalibration RaceCalibrationStore::Get(const RE::Actor* actor)
    {
        return Get(ResolveVanillaRaceFamily(actor));
    }

    bool RaceCalibrationStore::Set(VanillaRaceFamily family, float standingHeightScale, float sittingSeatOffset, bool persist)
    {
        if (family == VanillaRaceFamily::kUnsupported ||
            !std::isfinite(standingHeightScale) || !std::isfinite(sittingSeatOffset)) {
            return false;
        }
        Initialize();
        std::scoped_lock lock(g_mutex);
        auto& calibration = g_calibrations[family];
        calibration.family = family;
        calibration.standingHeightScale = std::clamp(standingHeightScale, 0.80f, 1.20f);
        calibration.sittingSeatOffset = std::clamp(sittingSeatOffset, -15.0f, 15.0f);
        calibration.configured = true;
        calibration.supported = true;
        return !persist || WriteLocked();
    }

    bool RaceCalibrationStore::Reset(VanillaRaceFamily family, bool persist)
    {
        return Set(family, 1.0f, 0.0f, persist);
    }
}
