// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

#include "PCH.h"
#include "RacePresets.h"
#include <RE/T/TESFile.h>
#include <Windows.h>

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
        std::map<RacePresetKey, RaceCalibration> g_calibrations;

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

        bool IsOfficialRaceOwner(const RE::TESRace* race)
        {
            const auto* source = race ? race->GetFile(0) : nullptr;
            if (!source) {
                return false;
            }
            auto filename = source->GetFilename();

            constexpr std::array<std::string_view, 2> official{ "skyrim.esm", "dawnguard.esm" };
            for (const auto known : official) {
                if (filename.size() != known.size()) {
                    continue;
                }
                bool same = true;
                for (std::size_t i = 0; i < filename.size(); ++i) {
                    const auto c = static_cast<unsigned char>(filename[i]);
                    const auto asciiLower = c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : static_cast<char>(c);
                    if (asciiLower != known[i]) {
                        same = false;
                        break;
                    }
                }
                if (same) {
                    return true;
                }
            }
            return false;
        }

        const RaceEntry* FindEntry(VanillaRaceFamily family)
        {
            const auto it = std::find_if(kVanillaRaces.begin(), kVanillaRaces.end(), [family](const auto& entry) {
                return entry.family == family;
            });
            return it != kVanillaRaces.end() ? std::addressof(*it) : nullptr;
        }

        bool ValidCustomID(std::string_view name)
        {
            if (!name.starts_with("Custom.") || name.size() > 520) {
                return false;
            }
            const auto dot = name.rfind('.');
            if (dot == std::string_view::npos || dot <= 7 || name.size() - dot - 1 != 6) {
                return false;
            }
            for (const char c : name.substr(dot + 1)) {
                if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) {
                    return false;
                }
            }
            for (const unsigned char c : name.substr(7, dot - 7)) {
                if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_' || c == '%')) {
                    return false;
                }
            }
            return true;
        }

        RacePresetKey FindKeyBySection(std::string_view section)
        {
            constexpr std::string_view prefix = "Race.";
            if (!section.starts_with(prefix)) {
                return {};
            }
            const auto name = section.substr(prefix.size());
            const auto it = std::find_if(kVanillaRaces.begin(), kVanillaRaces.end(), [name](const auto& entry) {
                return entry.name == name;
            });
            if (it != kVanillaRaces.end()) {
                return { it->family, {} };
            }
            return ValidCustomID(name) ? RacePresetKey{ VanillaRaceFamily::kUnsupported, std::string(name) } : RacePresetKey{};
        }

        std::string EncodeFileName(std::string_view filename)
        {
            std::string encoded;
            encoded.reserve(filename.size());
            constexpr char kHex[] = "0123456789ABCDEF";
            for (unsigned char c : filename) {
                if (c >= 'A' && c <= 'Z') {
                    c = static_cast<unsigned char>(c + ('a' - 'A'));
                }
                if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-') {
                    encoded += static_cast<char>(c);
                } else {
                    encoded += '%';
                    encoded += kHex[c >> 4];
                    encoded += kHex[c & 0x0F];
                }
            }
            return encoded;
        }

        void EnsureDefaultsLocked()
        {
            for (const auto& entry : kVanillaRaces) {
                if (!g_calibrations.contains(RacePresetKey{ entry.family, {} })) {
                    g_calibrations.emplace(RacePresetKey{ entry.family, {} }, RaceCalibration{ RacePresetKey{ entry.family, {} }, 1.0f, 0.0f, false, true });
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

            RacePresetKey active{};
            std::string line;
            while (std::getline(input, line)) {
                const auto trimmed = Trim(line);
                if (trimmed.empty() || trimmed.front() == ';' || trimmed.front() == '#') {
                    continue;
                }
                if (trimmed.front() == '[' && trimmed.back() == ']') {
                    const auto section = std::string_view(trimmed).substr(1, trimmed.size() - 2);
                    active = FindKeyBySection(section);
                    continue;
                }
                if (!active.IsSupported()) {
                    continue;
                }

                const auto split = trimmed.find('=');
                if (split == std::string::npos) {
                    continue;
                }
                const auto key = Trim(trimmed.substr(0, split));
                const auto value = Trim(trimmed.substr(split + 1));
                auto& calibration = g_calibrations[active];
                calibration.key = active;
                calibration.supported = true;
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
                    const auto it = g_calibrations.find(RacePresetKey{ entry.family, {} });
                    if (it == g_calibrations.end() || !it->second.configured) {
                        continue;
                    }
                    const auto& calibration = it->second;
                    output << "[Race." << entry.name << "]\n";
                    output << std::format("Standing = {:.3f}\n", std::clamp(calibration.standingHeightScale, 0.80f, 1.20f));
                    output << std::format("Sitting = {:.3f}\n\n", std::clamp(calibration.sittingSeatOffset, -15.0f, 15.0f));
                }
                for (const auto& [key, calibration] : g_calibrations) {
                    if (!key.IsCustom() || !calibration.configured) {
                        continue;
                    }
                    output << "[Race." << key.customID << "]\n";
                    output << std::format("Standing = {:.3f}\n", std::clamp(calibration.standingHeightScale, 0.80f, 1.20f));
                    output << std::format("Sitting = {:.3f}\n\n", std::clamp(calibration.sittingSeatOffset, -15.0f, 15.0f));
                }
                output.flush();
                if (!output.good()) {
                    return false;
                }
                output.close();
                if (!output.good()) {
                    return false;
                }
            }

            const std::filesystem::path tempPath(temp);
            if (!::MoveFileExW(tempPath.c_str(), path.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                std::filesystem::remove(tempPath, ec);
                return false;
            }
            return true;
        }
    }

    VanillaRaceFamily ResolveVanillaRaceFamily(const RE::TESRace* race)
    {
        if (!race || !IsOfficialRaceOwner(race)) {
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
        if (ResolveVanillaRaceFamily(race) != VanillaRaceFamily::kUnsupported) {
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
        }
        return std::string(editorID);
    }

    RacePresetKey ResolveRacePresetKey(const RE::TESRace* race)
    {
        if (!race) {
            return {};
        }
        if (const auto family = ResolveVanillaRaceFamily(race); family != VanillaRaceFamily::kUnsupported) {
            return { family, {} };
        }
        const auto formID = race->GetFormID();
        if ((formID & 0xFF000000u) == 0xFF000000u) {
            return {};
        }
        const auto* owner = race->GetFile(0);
        if (!owner) {
            return {};
        }
        const auto filename = owner->GetFilename();
        if (filename.empty()) {
            return {};
        }
        const auto encoded = EncodeFileName(filename);
        if (encoded.empty() || encoded.size() > 500) {
            return {};
        }

        const auto localID = owner->IsLight() ? (formID & 0x00000FFFu) : (formID & 0x00FFFFFFu);
        return { VanillaRaceFamily::kUnsupported, std::format("Custom.{}.{:06X}", encoded, localID) };
    }

    RacePresetKey ResolveRacePresetKey(const RE::Actor* actor)
    {
        return actor ? ResolveRacePresetKey(actor->GetRace()) : RacePresetKey{};
    }

    std::string RacePresetKeyLabel(const RacePresetKey& key)
    {
        return key.IsCustom() ? key.customID : VanillaRaceFamilyName(key.family);
    }

    void RaceCalibrationStore::Initialize()
    {
        std::scoped_lock lock(g_mutex);
        if (!g_initialized) {
            ReadLocked();
            g_initialized = true;
        }
    }

    RaceCalibration RaceCalibrationStore::Get(const RacePresetKey& key)
    {
        Initialize();
        if (!key.IsSupported()) {
            return {};
        }
        std::scoped_lock lock(g_mutex);
        const auto it = g_calibrations.find(key);
        return it != g_calibrations.end() ? it->second : RaceCalibration{ key, 1.0f, 0.0f, false, true };
    }

    RaceCalibration RaceCalibrationStore::Get(const RE::Actor* actor)
    {
        return Get(ResolveRacePresetKey(actor));
    }

    bool RaceCalibrationStore::Set(const RacePresetKey& key, float standingHeightScale, float sittingSeatOffset, bool persist)
    {
        if (!key.IsSupported() || !std::isfinite(standingHeightScale) || !std::isfinite(sittingSeatOffset)) {
            return false;
        }
        Initialize();
        std::scoped_lock lock(g_mutex);
        const auto prior = g_calibrations.find(key);
        const bool existed = prior != g_calibrations.end();
        const RaceCalibration old = existed ? prior->second : RaceCalibration{};
        auto& calibration = g_calibrations[key];
        calibration.key = key;
        calibration.standingHeightScale = std::clamp(standingHeightScale, 0.80f, 1.20f);
        calibration.sittingSeatOffset = std::clamp(sittingSeatOffset, -15.0f, 15.0f);
        calibration.configured = true;
        calibration.supported = true;
        if (!persist || WriteLocked()) {
            return true;
        }

        if (existed) {
            calibration = old;
        } else {
            g_calibrations.erase(key);
        }
        return false;
    }

    bool RaceCalibrationStore::Reset(const RacePresetKey& key, bool persist)
    {
        return Set(key, 1.0f, 0.0f, persist);
    }
}
