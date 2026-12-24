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

    // Overlays (tattoos, body, hand, foot and face paint): meshes named by GetOverlayFormat over the skin. Both classes
    // follow IPluginInterface.h as shipped with RaceMenu 0.4.20 (ModderResource); slots 0-2 are IPluginInterface.
    class IOverlayInterface : public IPluginInterface {
    public:
        enum class OverlayType { Normal, Spell };
        enum class OverlayLocation { Body, Hand, Feet, Face };
        using OverlayInstallCallback = void (*)(RE::TESObjectREFR* ref, RE::NiAVObject* node);

        virtual bool HasOverlays(RE::TESObjectREFR* ref) = 0;  // slot 3
        virtual void AddOverlays(RE::TESObjectREFR* ref, bool defer) = 0;
        virtual void RemoveOverlays(RE::TESObjectREFR* ref, bool defer) = 0;
        virtual void RevertOverlays(RE::TESObjectREFR* ref, bool resetDiffuse, bool defer) = 0;
        virtual void RevertOverlay(RE::TESObjectREFR* ref, const char* node, std::uint32_t armorMask, std::uint32_t addonMask,
                                   bool resetDiffuse, bool defer) = 0;
        virtual void EraseOverlays(RE::TESObjectREFR* ref, bool defer) = 0;
        virtual void RevertHeadOverlays(RE::TESObjectREFR* ref, bool resetDiffuse, bool defer) = 0;
        virtual void RevertHeadOverlay(RE::TESObjectREFR* ref, const char* node, std::uint32_t partType, std::uint32_t shaderType,
                                       bool resetDiffuse, bool defer) = 0;
        virtual std::uint32_t GetOverlayCount(OverlayType type, OverlayLocation location) = 0;        // slot 11
        virtual const char* GetOverlayFormat(OverlayType type, OverlayLocation location) = 0;         // slot 12
        virtual bool RegisterInstallCallback(const char* key, OverlayInstallCallback callback) = 0;
        virtual bool UnregisterInstallCallback(const char* key) = 0;
    };

    // Shader values of a mesh of an actor. "Override": the value RaceMenu stores and saves. "Property": what the mesh
    // shows now; setting it does not touch the stored value. Declared up to the last slot used.
    class IOverrideInterface : public IPluginInterface {
    public:
        static constexpr std::uint16_t kShaderTexture = 9;  // key; the index is the texture slot

        // No virtual destructors, see IBodyMorphInterface.
        class GetVariant {
        public:
            virtual void Int(std::int32_t value) = 0;
            virtual void Float(float value) = 0;
            virtual void String(const char* value) = 0;
            virtual void Bool(bool value) = 0;
            virtual void TextureSet(const RE::BGSTextureSet* value) = 0;
        };
        class SetVariant {
        public:
            enum class Type { None, Int, Float, String, Bool, TextureSet };
            virtual Type GetType() { return Type::None; }
            virtual std::int32_t Int() { return 0; }
            virtual float Float() { return 0.0f; }
            virtual const char* String() { return nullptr; }
            virtual bool Bool() { return false; }
            virtual RE::BGSTextureSet* TextureSet() { return nullptr; }
        };

        using Ref = RE::TESObjectREFR;
        using Armor = RE::TESObjectARMO;
        using Addon = RE::TESObjectARMA;
        virtual bool HasArmorAddonNode(Ref* ref, bool firstPerson, Armor* armor, Addon* addon, const char* node, bool debug) = 0;  // slot 3
        virtual bool HasArmorOverride(Ref* ref, bool female, Armor* armor, Addon* addon, const char* node, std::uint16_t key, std::uint8_t index) = 0;
        virtual void AddArmorOverride(Ref* ref, bool female, Armor* armor, Addon* addon, const char* node, std::uint16_t key, std::uint8_t index, SetVariant& value) = 0;
        virtual bool GetArmorOverride(Ref* ref, bool female, Armor* armor, Addon* addon, const char* node, std::uint16_t key, std::uint8_t index, GetVariant& value) = 0;
        virtual void RemoveArmorOverride(Ref* ref, bool female, Armor* armor, Addon* addon, const char* node, std::uint16_t key, std::uint8_t index) = 0;
        virtual void SetArmorProperties(Ref* ref, bool immediate) = 0;
        virtual void SetArmorProperty(Ref* ref, bool firstPerson, Armor* armor, Addon* addon, const char* node, std::uint16_t key, std::uint8_t index, SetVariant& value, bool immediate) = 0;
        virtual bool GetArmorProperty(Ref* ref, bool firstPerson, Armor* armor, Addon* addon, const char* node, std::uint16_t key, std::uint8_t index, GetVariant& value) = 0;
        virtual void ApplyArmorOverrides(Ref* ref, Armor* armor, Addon* addon, RE::NiAVObject* object, bool immediate) = 0;
        virtual void RemoveAllArmorOverrides() = 0;
        virtual void RemoveAllArmorOverridesByReference(Ref* ref) = 0;
        virtual void RemoveAllArmorOverridesByArmor(Ref* ref, bool female, Armor* armor) = 0;
        virtual void RemoveAllArmorOverridesByAddon(Ref* ref, bool female, Armor* armor, Addon* addon) = 0;
        virtual void RemoveAllArmorOverridesByNode(Ref* ref, bool female, Armor* armor, Addon* addon, const char* node) = 0;
        virtual bool HasNodeOverride(Ref* ref, bool female, const char* node, std::uint16_t key, std::uint8_t index) = 0;  // slot 17
        virtual void AddNodeOverride(Ref* ref, bool female, const char* node, std::uint16_t key, std::uint8_t index, SetVariant& value) = 0;
        virtual bool GetNodeOverride(Ref* ref, bool female, const char* node, std::uint16_t key, std::uint8_t index, GetVariant& value) = 0;  // slot 19
        virtual void RemoveNodeOverride(Ref* ref, bool female, const char* node, std::uint16_t key, std::uint8_t index) = 0;
        virtual void SetNodeProperties(Ref* ref, bool immediate) = 0;
        virtual void SetNodeProperty(Ref* ref, bool firstPerson, const char* node, std::uint16_t key, std::uint8_t index, SetVariant& value, bool immediate) = 0;  // slot 22
        virtual bool GetNodeProperty(Ref* ref, bool firstPerson, const char* node, std::uint16_t key, std::uint8_t index, GetVariant& value) = 0;  // slot 23
    };

    // Told after skee's own parts (morphs, overlays, overrides) are done with a newly attached armor or skin mesh.
    class IAddonAttachmentInterface {
    public:  // no virtual destructor, see IBodyMorphInterface
        virtual void OnAttach(RE::TESObjectREFR* ref, RE::TESObjectARMO* armor, RE::TESObjectARMA* addon, RE::NiAVObject* object,
                              bool firstPerson, RE::NiNode* skeleton, RE::NiNode* root) = 0;
    };

    // Declared up to the last slot used.
    class IActorUpdateManager : public IPluginInterface {
    public:
        virtual void AddBodyUpdate(std::uint32_t formId) = 0;  // slot 3
        virtual void AddTransformUpdate(std::uint32_t formId) = 0;
        virtual void AddOverlayUpdate(std::uint32_t formId) = 0;
        virtual void AddNodeOverrideUpdate(std::uint32_t formId) = 0;
        virtual void AddWeaponOverrideUpdate(std::uint32_t formId) = 0;
        virtual void AddAddonOverrideUpdate(std::uint32_t formId) = 0;
        virtual void AddSkinOverrideUpdate(std::uint32_t formId) = 0;
        virtual void Flush() = 0;
        virtual void AddInterface(IAddonAttachmentInterface* observer) = 0;  // slot 11
    };

    // kPostPostLoad: asks skee for its interface map and keeps the interfaces below.
    void Exchange();
    // nullptr if skee is missing or too old (engine notes §11.2: minimum version).
    IBodyMorphInterface* BodyMorphs();
    // nullptr as above; all exist since version 2 of their interface in this form.
    IOverlayInterface* Overlays();
    IOverrideInterface* Overrides();
    IActorUpdateManager* ActorUpdates();
}
