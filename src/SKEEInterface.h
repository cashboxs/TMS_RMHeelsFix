// SPDX-License-Identifier: GPL-3.0-only
// Copyright (c) 2026 cashboxs (original project material only)
// Dynamic RM Heel Fix. GPLv3 Section 7 terms: see ADDITIONAL_TERMS.md.
// Third-party material retains its own terms; see THIRD_PARTY_NOTICES.md.

// RaceMenu/SKEE ABI declarations identify external interfaces; no claim of ownership of third-party material.

#pragma once

#include "SKEERotationCompat.h"

namespace TMS::RMHeelFix::SKEE
{
    using u16 = std::uint16_t;
    using u32 = std::uint32_t;

    class IPluginInterface
    {
    public:
        virtual ~IPluginInterface() = default;
        virtual u32 GetVersion() = 0;
        virtual void Revert() = 0;
    };

    class IInterfaceMap
    {
    public:
        virtual IPluginInterface* QueryInterface(const char* name) = 0;
        virtual bool AddInterface(const char* name, IPluginInterface* pluginInterface) = 0;
        virtual IPluginInterface* RemoveInterface(const char* name) = 0;
    };

    struct InterfaceExchangeMessage
    {
        static constexpr std::uint32_t kMessage_ExchangeInterface = 0x9E3779B9;
        IInterfaceMap* interfaceMap{ nullptr };
    };

    class IAddonAttachmentInterface
    {
    public:
        virtual void OnAttach(
            RE::TESObjectREFR* refr,
            RE::TESObjectARMO* armor,
            RE::TESObjectARMA* addon,
            RE::NiAVObject* object,
            bool isFirstPerson,
            RE::NiNode* skeleton,
            RE::NiNode* root) = 0;
    };

    class ModernNiTransformInterface : public IPluginInterface
    {
    public:
        static constexpr u32 kMinimumPluginVersion = 3;

        struct Position
        {
            float x{ 0.0f };
            float y{ 0.0f };
            float z{ 0.0f };
        };

        struct Rotation
        {
            float heading{ 0.0f };
            float attitude{ 0.0f };
            float bank{ 0.0f };
        };

        class NodeVisitor
        {
        public:
            virtual bool VisitPosition(const char* node, const char* key, Position& position) = 0;
            virtual bool VisitRotation(const char* node, const char* key, Rotation& rotation) = 0;
            virtual bool VisitScale(const char* node, const char* key, float scale) = 0;
            virtual bool VisitScaleMode(const char* node, const char* key, u32 scaleMode) = 0;
        };

        virtual bool HasNodeTransformPosition(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual bool HasNodeTransformRotation(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual bool HasNodeTransformScale(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual bool HasNodeTransformScaleMode(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual void AddNodeTransformPosition(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, Position& position) = 0;
        virtual void AddNodeTransformRotation(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, Rotation& rotation) = 0;
        virtual void AddNodeTransformScale(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, float scale) = 0;
        virtual void AddNodeTransformScaleMode(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, u32 scaleMode) = 0;
        virtual Position GetNodeTransformPosition(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual Rotation GetNodeTransformRotation(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual float GetNodeTransformScale(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual u32 GetNodeTransformScaleMode(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual bool RemoveNodeTransformPosition(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual bool RemoveNodeTransformRotation(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual bool RemoveNodeTransformScale(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual bool RemoveNodeTransformScaleMode(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual bool RemoveNodeTransform(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name) = 0;
        virtual void RemoveAllReferenceTransforms(RE::TESObjectREFR* ref) = 0;
        virtual bool GetOverrideNodeTransform(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node, const char* name, u16 key, RE::NiTransform* result) = 0;
        virtual void UpdateNodeAllTransforms(RE::TESObjectREFR* ref) = 0;
        virtual void VisitNodes(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, NodeVisitor& visitor) = 0;
        virtual void UpdateNodeTransforms(RE::TESObjectREFR* ref, bool firstPerson, bool isFemale, const char* node) = 0;
    };

    class IActorUpdateManager : public IPluginInterface
    {
    public:
        static constexpr u32 kMinimumPluginVersion = 0;

        virtual void AddBodyUpdate(u32 formID) = 0;
        virtual void AddTransformUpdate(u32 formID) = 0;
        virtual void AddOverlayUpdate(u32 formID) = 0;
        virtual void AddNodeOverrideUpdate(u32 formID) = 0;
        virtual void AddWeaponOverrideUpdate(u32 formID) = 0;
        virtual void AddAddonOverrideUpdate(u32 formID) = 0;
        virtual void AddSkinOverrideUpdate(u32 formID) = 0;
        virtual void Flush() = 0;
        virtual void AddInterface(IAddonAttachmentInterface* observer) = 0;
        virtual void RemoveInterface(IAddonAttachmentInterface* observer) = 0;
        using FlushCallback = void (*)(u32* formID, u32 length);
        virtual bool RegisterFlushCallback(const char* key, FlushCallback cb) = 0;
        virtual bool UnregisterFlushCallback(const char* key) = 0;
    };

    namespace LegacyV2 { class Interface; }

    class INiTransformInterface
    {
    public:
        using Position = ModernNiTransformInterface::Position;
        using Rotation = ModernNiTransformInterface::Rotation;

        bool Bind(IPluginInterface* base, u32 version, bool legacyRuntimeSupported);
        [[nodiscard]] bool UsesLegacyV2() const noexcept { return legacy_ != nullptr; }
        [[nodiscard]] bool UsesXYZRotation() const noexcept { return rotationConvention_ == RotationCompat::Convention::XYZ; }

        bool HasNodeTransformPosition(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key);

        bool HasNodeTransformRotation(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key);

        Position GetNodeTransformPosition(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key);

        Rotation GetNodeTransformRotation(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key);

        void AddNodeTransformPosition(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key, Position& position);

        void AddNodeTransformRotation(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key, Rotation& rotation);

        bool RemoveNodeTransformPosition(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key);

        bool RemoveNodeTransformRotation(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key);

        void UpdateNodeAllTransforms(RE::TESObjectREFR* ref);

        void UpdateNodeTransforms(RE::TESObjectREFR* ref, bool fp, bool female, const char* node);

    private:
        bool Ready(RE::TESObjectREFR* ref, const char* node, const char* key) const;

        bool HasComponent(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key, u16 param, u16 count);

        void WriteComponents(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key, u16 param, const float* values, u16 count);

        bool RemoveComponents(RE::TESObjectREFR* ref, bool fp, bool female, const char* node, const char* key, u16 param, u16 count);

        static RE::NiMatrix3 EncodeRotation(const Rotation& rotation);

        static Rotation DecodeRotation(const RE::NiMatrix3& matrix);

        RotationCompat::Convention rotationConvention_{ RotationCompat::Convention::Legacy };
        ModernNiTransformInterface* modern_{ nullptr };
        LegacyV2::Interface* legacy_{ nullptr };
    };
    bool Acquire(INiTransformInterface*& outTransform, IActorUpdateManager*& outActorUpdate);
}
