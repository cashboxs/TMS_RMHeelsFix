// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

// RaceMenu/SKEE ABI declarations identify external interfaces; no claim of ownership of third-party material.

#include "PCH.h"
#include "SKEEInterface.h"
#include <cstddef>
#include <functional>
#include <Windows.h>

#if !defined(_MSC_VER) || !defined(_M_X64) || !defined(_DLL)
#error The legacy RaceMenu adapter requires MSVC x64 with /MD.
#endif
#if defined(_DEBUG) || _ITERATOR_DEBUG_LEVEL != 0
#error Build Release /MD with _ITERATOR_DEBUG_LEVEL=0 to match RaceMenu 0.4.16.
#endif
static_assert(sizeof(std::string) == 0x20);

namespace TMS::RMHeelFix::SKEE
{
    namespace LegacyV2
    {
        struct FixedString
        {
            std::string text;
            std::size_t hash;
            FixedString(const char* value) : text(value ? value : ""), hash(14695981039346656037ULL)
            {
                for (unsigned char c : text) {
                    hash ^= static_cast<std::size_t>(std::tolower(c));
                    hash *= 1099511628211ULL;
                }
            }
        };
        struct Variant
        {
            u16 key{};
            std::uint8_t type{};
            std::int8_t index{ -1 };
            union Data { std::int32_t i; u32 u; float f; void* p; Data() : p(nullptr) {} } data;
            std::shared_ptr<FixedString> str;
            ~Variant() {}
        };
        static_assert(sizeof(FixedString) == 0x28 && offsetof(FixedString, hash) == 0x20);
        static_assert(sizeof(Variant) == 0x20 && offsetof(Variant, data) == 0x08 && offsetof(Variant, str) == 0x10);
        static_assert(sizeof(RE::NiTransform) == 0x34 && offsetof(RE::NiTransform, translate) == 0x24);

        class Interface : public IPluginInterface
        {
        private:
            virtual void ReservedSave() = 0;
            virtual void ReservedLoad() = 0;
        public:
            virtual bool AddNodeTransform(RE::TESObjectREFR*, bool, bool, FixedString, FixedString, Variant&) = 0;
            virtual bool RemoveNodeTransformComponent(RE::TESObjectREFR*, bool, bool, FixedString, FixedString, u16, u16) = 0;
        private:
            virtual void ReservedRemoveNodeTransform() = 0;
            virtual void ReservedRemoveAllReferenceTransforms() = 0;
        public:
            virtual Variant GetOverrideNodeValue(RE::TESObjectREFR*, bool, bool, FixedString, FixedString, u16, std::int8_t) = 0;
            virtual bool GetOverrideNodeTransform(RE::TESObjectREFR*, bool, bool, FixedString, FixedString, u16, RE::NiTransform*) = 0;
        private:
            virtual void ReservedGetOverrideTransform() = 0;
            virtual void ReservedGetRootModelPath() = 0;
        public:
            virtual void UpdateNodeAllTransforms(RE::TESObjectREFR*) = 0;
        private:
            virtual void ReservedVisitNodes() = 0;
            virtual void ReservedVisitNodeTransforms() = 0;
        public:
            virtual void UpdateNodeTransforms(RE::TESObjectREFR*, bool, bool, FixedString) = 0;
        private:
            virtual void ReservedVisitStrings() = 0;
        };
    }

    bool INiTransformInterface::Bind(IPluginInterface* base, u32 version, bool legacyRuntimeSupported)
    {

        modern_ = nullptr;
        legacy_ = nullptr;
        rotationConvention_ = RotationCompat::Convention::Legacy;
        if (!base) return false;
        if (version == 3) {
            modern_ = static_cast<ModernNiTransformInterface*>(base);

            if (REL::Module::get().version() == REL::Version(1, 7, 104, 0)) {
                rotationConvention_ = RotationCompat::Convention::XYZ;
            }
        }
        else if (version == 2 && legacyRuntimeSupported) legacy_ = static_cast<LegacyV2::Interface*>(base);
        return modern_ || legacy_;
    }

    bool INiTransformInterface::HasNodeTransformPosition(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key)
    {
        if (!Ready(ref, node, key)) return false;
        if (modern_) return modern_->HasNodeTransformPosition(ref, fp, female, node, key);
        return HasComponent(ref, fp, female, node, key, 31, 3);
    }

    bool INiTransformInterface::HasNodeTransformRotation(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key)
    {
        if (!Ready(ref, node, key)) return false;
        if (modern_) return modern_->HasNodeTransformRotation(ref, fp, female, node, key);
        return HasComponent(ref, fp, female, node, key, 32, 9);
    }

    INiTransformInterface::Position INiTransformInterface::GetNodeTransformPosition(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key)
    {
        if (!Ready(ref, node, key)) return {};
        if (modern_) return modern_->GetNodeTransformPosition(ref, fp, female, node, key);
        RE::NiTransform transform{};
        if (!legacy_->GetOverrideNodeTransform(ref, fp, female, node, key, 31, &transform)) return {};
        return { transform.translate.x, transform.translate.y, transform.translate.z };
    }

    INiTransformInterface::Rotation INiTransformInterface::GetNodeTransformRotation(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key)
    {
        if (!Ready(ref, node, key)) return {};
        if (UsesXYZRotation()) {
            RE::NiTransform transform{};
            if (!modern_->GetOverrideNodeTransform(ref, fp, female, node, key, 32, &transform)) return {};
            return RotationCompat::FromStoredMatrix<Rotation>(transform.rotate);
        }
        if (modern_) return modern_->GetNodeTransformRotation(ref, fp, female, node, key);
        RE::NiTransform transform{};
        if (!legacy_->GetOverrideNodeTransform(ref, fp, female, node, key, 32, &transform)) return {};
        return DecodeRotation(transform.rotate);
    }

    void INiTransformInterface::AddNodeTransformPosition(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key, Position& position)
    {
        if (!Ready(ref, node, key)) return;
        if (modern_) { modern_->AddNodeTransformPosition(ref, fp, female, node, key, position); return; }
        const float values[]{ position.x, position.y, position.z };
        WriteComponents(ref, fp, female, node, key, 31, values, 3);
    }

    void INiTransformInterface::AddNodeTransformRotation(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key, Rotation& rotation)
    {
        if (!Ready(ref, node, key)) return;

        if (UsesXYZRotation()) {
            auto native = RotationCompat::ToNativeXYZ<Rotation>(EncodeRotation(rotation));
            modern_->AddNodeTransformRotation(ref, fp, female, node, key, native);
            return;
        }
        if (modern_) { auto copy = rotation; modern_->AddNodeTransformRotation(ref, fp, female, node, key, copy); return; }
        const auto matrix = EncodeRotation(rotation);
        for (u16 row = 0; row < 3; ++row) {
            for (u16 col = 0; col < 3; ++col) {
                LegacyV2::Variant value;
                value.key = 32; value.type = 4;
                value.index = static_cast<std::int8_t>(row * 3 + col);
                value.data.f = matrix.entry[row][col];
                legacy_->AddNodeTransform(ref, fp, female, node, key, value);
            }
        }
    }

    bool INiTransformInterface::RemoveNodeTransformPosition(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key)
    {
        if (!Ready(ref, node, key)) return false;
        if (modern_) return modern_->RemoveNodeTransformPosition(ref, fp, female, node, key);
        return RemoveComponents(ref, fp, female, node, key, 31, 3);
    }

    bool INiTransformInterface::RemoveNodeTransformRotation(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key)
    {
        if (!Ready(ref, node, key)) return false;
        if (modern_) return modern_->RemoveNodeTransformRotation(ref, fp, female, node, key);
        return RemoveComponents(ref, fp, female, node, key, 32, 9);
    }

    void INiTransformInterface::UpdateNodeAllTransforms(RE::TESObjectREFR* ref)
    {
        if (!ref) return;
        if (modern_) modern_->UpdateNodeAllTransforms(ref);
        else if (legacy_) legacy_->UpdateNodeAllTransforms(ref);
    }

    void INiTransformInterface::UpdateNodeTransforms(RE::TESObjectREFR* ref, bool fp, bool female, const char* node)
    {
        if (!Ready(ref, node, "")) return;
        if (modern_) modern_->UpdateNodeTransforms(ref, fp, female, node);
        else legacy_->UpdateNodeTransforms(ref, fp, female, node);
    }

    bool INiTransformInterface::Ready(RE::TESObjectREFR* ref, const char* node, const char* key) const
    {
        return (modern_ || legacy_) && ref && node && key;
    }

    bool INiTransformInterface::HasComponent(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key, u16 param, u16 count)
    {

        for (u16 i = 0; i < count; ++i) {
            const auto value = legacy_->GetOverrideNodeValue(ref, fp, female, node, key, param, static_cast<std::int8_t>(i));
            if (value.type == 4 && value.key == param && value.index == i) return true;
        }
        return false;
    }

    void INiTransformInterface::WriteComponents(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key, u16 param, const float* values, u16 count)
    {
        for (u16 i = 0; i < count; ++i) {
            LegacyV2::Variant value;
            value.key = param; value.type = 4; value.index = static_cast<std::int8_t>(i); value.data.f = values[i];
            legacy_->AddNodeTransform(ref, fp, female, node, key, value);
        }
    }

    bool INiTransformInterface::RemoveComponents(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key, u16 param, u16 count)
    {
        bool removed = false;

        for (u16 i = 0; i < count; ++i) removed |= legacy_->RemoveNodeTransformComponent(ref, fp, female, node, key, param, i);
        return removed;
    }

    RE::NiMatrix3 INiTransformInterface::EncodeRotation(const Rotation& rotation)
    {

        constexpr double rad = 3.14159265358979323846 / 180.0;
        const double h = rotation.heading * rad, a = rotation.attitude * rad, b = rotation.bank * rad;
        const double ch = std::cos(h), sh = std::sin(h), ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b);
        RE::NiMatrix3 result;
        auto& m = result.entry;
        m[0][0] = static_cast<float>(ch * ca);
        m[0][1] = static_cast<float>(sh * sb - ch * sa * cb);
        m[0][2] = static_cast<float>(ch * sa * sb + sh * cb);
        m[1][0] = static_cast<float>(sa);
        m[1][1] = static_cast<float>(ca * cb);
        m[1][2] = static_cast<float>(-ca * sb);
        m[2][0] = static_cast<float>(-sh * ca);
        m[2][1] = static_cast<float>(sh * sa * cb + ch * sb);
        m[2][2] = static_cast<float>(-sh * sa * sb + ch * cb);
        return result;
    }

    INiTransformInterface::Rotation INiTransformInterface::DecodeRotation(const RE::NiMatrix3& matrix)
    {
        const auto& m = matrix.entry;
        constexpr float deg = 180.0f / 3.14159265358979323846f;
        if (m[1][0] > 0.998f) return { std::atan2(m[0][2], m[2][2]) * deg, 90.0f, 0.0f };
        if (m[1][0] < -0.998f) return { std::atan2(m[0][2], m[2][2]) * deg, -90.0f, 0.0f };
        return { std::atan2(-m[2][0], m[0][0]) * deg, std::asin(std::clamp(m[1][0], -1.0f, 1.0f)) * deg, std::atan2(-m[1][2], m[1][1]) * deg };
    }

    namespace
    {

        constexpr std::uint32_t kLegacySKEETimestamp = 0x5F799CB1u;
        constexpr std::uint32_t kLegacySKEEImageSize = 0x001E4000u;
        constexpr std::uintptr_t kLegacyInterfaceMapVtableRVA = 0x00172E00u;
        constexpr std::uintptr_t kLegacyQueryInterfaceRVA = 0x00043680u;
        constexpr std::uintptr_t kLegacyAddInterfaceRVA = 0x000436F0u;
        constexpr std::uintptr_t kLegacyRemoveInterfaceRVA = 0x00043740u;

        IInterfaceMap* RecoverLegacySEInterfaceMapFromModule()
        {
            if (!REL::Module::IsSE() || REL::Module::get().version() != REL::Version(1, 5, 97, 0)) {
                return nullptr;
            }

            static bool reportedModuleState = false;
            static bool reportedRecovery = false;
            static bool reportedMismatch = false;

            const auto module = ::GetModuleHandleW(L"skee64.dll");
            if (!module) {
                if (!reportedModuleState) {
                    spdlog::warn("SE legacy SKEE module recovery: skee64.dll is not loaded");
                    reportedModuleState = true;
                }
                return nullptr;
            }

            const auto base = reinterpret_cast<std::uintptr_t>(module);
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
            if (!dos || dos->e_magic != IMAGE_DOS_SIGNATURE) {
                if (!reportedMismatch) {
                    spdlog::warn("SE legacy SKEE module recovery: invalid DOS header at module base={:#x}", base);
                    reportedMismatch = true;
                }
                return nullptr;
            }

            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(base + static_cast<std::uintptr_t>(dos->e_lfanew));
            if (nt->Signature != IMAGE_NT_SIGNATURE || nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
                if (!reportedMismatch) {
                    spdlog::warn("SE legacy SKEE module recovery: invalid PE64 header at module base={:#x}", base);
                    reportedMismatch = true;
                }
                return nullptr;
            }

            const auto timestamp = nt->FileHeader.TimeDateStamp;
            const auto imageSize = nt->OptionalHeader.SizeOfImage;
            const bool fingerprintOK = timestamp == kLegacySKEETimestamp && imageSize == kLegacySKEEImageSize;
            if (!reportedModuleState) {
                spdlog::info(
                    "SE legacy SKEE module probe: loaded=true base={:#x} timestamp={:#010x} imageSize={:#010x} fingerprint={}",
                    base,
                    timestamp,
                    imageSize,
                    fingerprintOK ? "MATCH-RM-0.4.16" : "MISMATCH");
                reportedModuleState = true;
            }
            if (!fingerprintOK) {
                if (!reportedMismatch) {
                    spdlog::warn(
                        "SE legacy SKEE module recovery refused: expected timestamp={:#010x} imageSize={:#010x}",
                        kLegacySKEETimestamp,
                        kLegacySKEEImageSize);
                    reportedMismatch = true;
                }
                return nullptr;
            }

            const auto expectedVtable = base + kLegacyInterfaceMapVtableRVA;
            const auto* vtable = reinterpret_cast<const std::uintptr_t*>(expectedVtable);
            if (vtable[0] != base + kLegacyQueryInterfaceRVA ||
                vtable[1] != base + kLegacyAddInterfaceRVA ||
                vtable[2] != base + kLegacyRemoveInterfaceRVA) {
                if (!reportedMismatch) {
                    spdlog::warn(
                        "SE legacy SKEE module recovery refused: InterfaceMap vtable signature mismatch at RVA={:#x}",
                        kLegacyInterfaceMapVtableRVA);
                    reportedMismatch = true;
                }
                return nullptr;
            }

            const auto* section = IMAGE_FIRST_SECTION(nt);
            std::uintptr_t candidate = 0;
            std::size_t candidateCount = 0;

            for (std::uint16_t i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
                const auto& sec = section[i];
                if ((sec.Characteristics & IMAGE_SCN_MEM_WRITE) == 0) {
                    continue;
                }

                const auto begin = base + static_cast<std::uintptr_t>(sec.VirtualAddress);
                const auto span = static_cast<std::size_t>(sec.Misc.VirtualSize);
                if (span < sizeof(std::uintptr_t)) {
                    continue;
                }
                const auto end = begin + span - sizeof(std::uintptr_t);

                for (auto address = begin; address <= end; address += alignof(std::uintptr_t)) {
                    const auto value = *reinterpret_cast<const std::uintptr_t*>(address);
                    if (value == expectedVtable) {
                        candidate = address;
                        ++candidateCount;
                    }
                }
            }

            if (candidateCount != 1 || candidate == 0) {
                if (!reportedMismatch) {
                    spdlog::warn(
                        "SE legacy SKEE module recovery refused: expected exactly one InterfaceMap object, found {}",
                        candidateCount);
                    reportedMismatch = true;
                }
                return nullptr;
            }

            auto* map = reinterpret_cast<IInterfaceMap*>(candidate);
            if (!reportedRecovery) {
                spdlog::info(
                    "SE legacy SKEE InterfaceMap recovered from exact RaceMenu 0.4.16 module: object={:#x} vtableRVA={:#x}",
                    candidate,
                    kLegacyInterfaceMapVtableRVA);
                reportedRecovery = true;
            }
            return map;
        }
    }

    bool Acquire(INiTransformInterface*& outTransform, IActorUpdateManager*& outActorUpdate)
    {
        outTransform = nullptr;
        outActorUpdate = nullptr;

        auto* messaging = SKSE::GetMessagingInterface();
        if (!messaging) {
            return false;
        }

        InterfaceExchangeMessage exchange;
        messaging->Dispatch(
            InterfaceExchangeMessage::kMessage_ExchangeInterface,
            &exchange,
            sizeof(exchange),
            nullptr);

        IInterfaceMap* interfaceMap = exchange.interfaceMap;
        const char* exchangeRoute = "broadcast";

        const bool legacyRuntime =
            REL::Module::IsSE() &&
            REL::Module::get().version() == REL::Version(1, 5, 97, 0);

        if (!interfaceMap && legacyRuntime) {
            interfaceMap = RecoverLegacySEInterfaceMapFromModule();
            if (interfaceMap) {
                exchangeRoute = "module-recovery-rm-0.4.16";
            }
        }

        if (!interfaceMap) {
            spdlog::error(
                legacyRuntime ?
                    "RaceMenu interface map unavailable after historical broadcast + exact SE module recovery" :
                    "RaceMenu interface map unavailable after historical broadcast");
            return false;
        }

        auto* base = interfaceMap->QueryInterface("NiTransform");
        if (!base) {
            spdlog::error(
                "RaceMenu NiTransform unavailable after interface acquisition route={}",
                exchangeRoute);
            return false;
        }

        const u32 version = base->GetVersion();
        static INiTransformInterface adapter;
        if (!adapter.Bind(base, version, legacyRuntime)) {
            spdlog::error(
                "Unsupported RaceMenu NiTransform ABI v{}; legacy v2 requires SE 1.5.97, modern v3 is supported. Transform features disabled.",
                version);
            return false;
        }

        if (version == 3) {
            if (auto* updates = interfaceMap->QueryInterface("ActorUpdateManager");
                updates && updates->GetVersion() == 2) {
                outActorUpdate = static_cast<IActorUpdateManager*>(updates);
            }
        }

        outTransform = &adapter;
        spdlog::info(
            "RaceMenu NiTransform v{}: {} ABI adapter; ActorUpdateManager {}; acquisition={}",
            version,
            version == 2 ? "legacy-SE-0.4.16" : "modern",
            outActorUpdate ? "enabled" : "disabled",
            exchangeRoute);
        spdlog::info("SKEE Rotation: {}", adapter.UsesXYZRotation() ?
            "XYZ compatibility channel (AE 1.7.104; RM 0.50 convention)" : "LEGACY convention");
        return true;
    }
}
