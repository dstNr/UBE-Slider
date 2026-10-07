#pragma once
// RaceMenu's (skee) plugin interfaces, declared from their published layout (engine notes §11.2, §11.3).

namespace UBEComp::Skee {
    class IPluginInterface {
    public:
        virtual ~IPluginInterface() = default;
        virtual std::uint32_t GetVersion() = 0;
        virtual void Revert() = 0;
    };

    class IInterfaceMap {
    public:
        virtual IPluginInterface* QueryInterface(const char* name) = 0;
        virtual bool AddInterface(const char* name, IPluginInterface* pluginInterface) = 0;
        virtual IPluginInterface* RemoveInterface(const char* name) = 0;
    };

    struct InterfaceExchangeMessage {
        static constexpr std::uint32_t kExchangeInterface = 0x9E3779B9;
        IInterfaceMap* interfaceMap = nullptr;
    };

    class IBodyMorphInterface : public IPluginInterface {
    public:
        // The visitors deliberately have no virtual destructor: skee's have none, and one would take the first
        // vtable slot and shift Visit away from where skee calls it.
        class MorphKeyVisitor {
        public:
            virtual void Visit(const char* key, float value) = 0;
        };
        class StringVisitor {
        public:
            virtual void Visit(const char* text) = 0;
        };
        class ActorVisitor {
        public:
            virtual void Visit(RE::TESObjectREFR* ref) = 0;
        };
        // skee does not lock while visiting: copy values out, never call SetMorph/Clear* from inside Visit (engine notes §11.3).
        class MorphValueVisitor {
        public:
            virtual void Visit(RE::TESObjectREFR* ref, const char* name, const char* key, float value) = 0;
        };
        class MorphVisitor {
        public:
            virtual void Visit(RE::TESObjectREFR* ref, const char* name) = 0;
        };

        virtual void SetMorph(RE::TESObjectREFR* ref, const char* name, const char* key, float value) = 0;
        virtual float GetMorph(RE::TESObjectREFR* ref, const char* name, const char* key) = 0;
        virtual void ClearMorph(RE::TESObjectREFR* ref, const char* name, const char* key) = 0;
        virtual float GetBodyMorphs(RE::TESObjectREFR* ref, const char* name) = 0;
        virtual void ClearBodyMorphNames(RE::TESObjectREFR* ref, const char* name) = 0;
        virtual void VisitMorphs(RE::TESObjectREFR* ref, MorphVisitor& visitor) = 0;
        virtual void VisitKeys(RE::TESObjectREFR* ref, const char* name, MorphKeyVisitor& visitor) = 0;
        virtual void VisitMorphValues(RE::TESObjectREFR* ref, MorphValueVisitor& visitor) = 0;
        virtual void ClearMorphs(RE::TESObjectREFR* ref) = 0;
        virtual void ApplyVertexDiff(RE::TESObjectREFR* ref, RE::NiAVObject* root, bool erase) = 0;
        virtual void ApplyBodyMorphs(RE::TESObjectREFR* ref, bool deferUpdate) = 0;
        virtual void UpdateModelWeight(RE::TESObjectREFR* ref, bool immediate) = 0;
        virtual void SetCacheLimit(std::size_t limit) = 0;
        virtual bool HasMorphs(RE::TESObjectREFR* ref) = 0;
        virtual std::uint32_t EvaluateBodyMorphs(RE::TESObjectREFR* ref) = 0;
        virtual bool HasBodyMorph(RE::TESObjectREFR* ref, const char* name, const char* key) = 0;
        virtual bool HasBodyMorphName(RE::TESObjectREFR* ref, const char* name) = 0;
        virtual bool HasBodyMorphKey(RE::TESObjectREFR* ref, const char* key) = 0;
        virtual void ClearBodyMorphKeys(RE::TESObjectREFR* ref, const char* key) = 0;
        virtual void VisitStrings(StringVisitor& visitor) = 0;
        virtual void VisitActors(ActorVisitor& visitor) = 0;
        virtual std::size_t ClearMorphCache() = 0;
    };

    // kPostPostLoad: asks skee for its interface map and keeps the body morph interface.
    void Exchange();
    // nullptr if skee is missing or too old (engine notes §11.2: minimum version).
    IBodyMorphInterface* BodyMorphs();
}
