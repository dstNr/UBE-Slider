#include "ArmorSelect.h"

#include "Hook.h"
#include "Logic.h"
#include "Records.h"
#include "State.h"

#include <array>
#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>

namespace UBEComp::ArmorSelect {

    namespace {
        // Engine notes §1: void(TESObjectARMO*, TESRace*, BipedAnim**, bool isFemale), AE ID 17792.
        using AddArmorFn = void (*)(RE::TESObjectARMO*, RE::TESRace*, RE::BipedAnim**, bool);
        // DAV src/main/Hooks.cpp: Hooks::InitWornArmor(TESObjectARMO*, Actor*, BSTSmartPointer<BipedAnim>*).
        // BSTSmartPointer<BipedAnim> is a single BipedAnim* (same layout as BipedAnim*).
        using DavInitWornFn = void (*)(RE::TESObjectARMO*, RE::Actor*, RE::BipedAnim**);

        bool g_installed = false;
        ConvertCallback g_convert;
        DavInitWornFn g_dav = nullptr;

        std::shared_mutex g_existsLock;
        std::unordered_map<std::string, bool> g_exists;  // normalized path -> found

        std::mutex g_modelLock;
        std::unordered_map<std::string, RE::TESModelTextureSwap*> g_models;  // new path -> own model, never freed

        std::mutex g_logLock;
        std::unordered_set<std::string> g_logged;

        bool Exists(const std::string& normalized) {
            {
                std::shared_lock lock(g_existsLock);
                if (const auto it = g_exists.find(normalized); it != g_exists.end()) return it->second;
            }
            RE::BSResourceNiBinaryStream stream(std::string("meshes\\") + normalized);
            const bool found = stream.good();
            std::unique_lock lock(g_existsLock);
            g_exists[normalized] = found;
            return found;
        }

        // Own copy of an ARMA model with another path (engine notes §2, variant b). Byte copy keeps the
        // engine vtable and the alternate-texture pointers; only the path string is new.
        // ponytail: never freed, one per redirected path (a few hundred at most per session).
        RE::TESModel* ModelFor(const RE::TESModelTextureSwap* source, const std::string& path) {
            std::lock_guard lock(g_modelLock);
            auto& slot = g_models[path];
            if (!slot) {
                slot = static_cast<RE::TESModelTextureSwap*>(RE::malloc(sizeof(RE::TESModelTextureSwap)));
                std::memcpy(static_cast<void*>(slot), source, sizeof(RE::TESModelTextureSwap));
                std::construct_at(&slot->model, path.c_str());  // copied handle was not ours; no release
            }
            return slot;
        }

        void LogUnconverted(const std::string& normalized, RE::TESObjectARMO* armor) {
            {
                std::lock_guard lock(g_logLock);
                if (!g_logged.insert(normalized).second) return;
                if (auto dir = SKSE::log::log_directory()) {
                    std::ofstream out(*dir / "UBEComp_Unconverted.txt", std::ios::app);
                    const auto* file = armor->GetFile(0);
                    out << (file ? file->GetFilename() : "?"sv) << '\t' << std::format("{:08X}", armor->GetFormID()) << '\t'
                        << armor->GetName() << '\t' << normalized << '\n';
                }
            }
            if (g_convert) g_convert(normalized, armor);
        }

        // Which ARMA model does `part` point at? nullptr if it is none of the addon's four models.
        const RE::TESModelTextureSwap* AddonModel(const RE::TESObjectARMA* addon, const RE::TESModel* part) {
            for (const auto& m : addon->bipedModels)
                if (part == &m) return &m;
            for (const auto& m : addon->bipedModel1stPersons)
                if (part == &m) return &m;
            return nullptr;
        }

        // Stages 2-4 for the slots the original call just filled with `armor`.
        void Redirect(RE::TESObjectARMO* armor, RE::BipedAnim* biped) {
            for (auto& obj : biped->objects) {
                if (obj.item != armor || !obj.addon || !obj.part || Records::IsUbeAddon(obj.addon)) continue;
                const auto* source = AddonModel(obj.addon, obj.part);
                if (!source) continue;
                const auto normalized = Logic::NormalizeMeshPath(source->GetModel());
                switch (Logic::PickRedirect(normalized, Exists)) {
                    case Logic::Redirect::HandMade: obj.part = ModelFor(source, "!UBE\\" + normalized); break;
                    case Logic::Redirect::Generated: obj.part = ModelFor(source, "!UBEGen\\" + normalized); break;
                    case Logic::Redirect::None:
                        if (!normalized.empty() && !normalized.starts_with("!ube")) LogUnconverted(normalized, armor);
                        break;
                }
            }
        }

        // The actor that owns the biped; held so the reference stays alive for the whole thunk.
        RE::NiPointer<RE::TESObjectREFR> Owner(RE::BipedAnim** biped) {
            return biped && *biped ? (*biped)->actorRef.get() : RE::NiPointer<RE::TESObjectREFR>();
        }

        // UBE race for this call, or nullptr when the call must stay untouched (rule 1).
        RE::TESRace* UbeRaceFor(RE::TESObjectARMO* armor, RE::TESObjectREFR* owner, RE::TESRace* race) {
            if (!armor || !owner || !State::IsUBE() || owner != RE::PlayerCharacter::GetSingleton()) return nullptr;
            return Records::UbeFor(race);
        }

        // Rules 6 and 8 around the single original call `call`.
        template <class F>
        void RunForUbe(RE::TESObjectARMO* armor, RE::BipedAnim** biped, F&& call) {
            auto& slots = armor->bipedModelData.bipedObjectSlots;
            const auto saved = slots;
            if (State::GetSettings().slot53Rule) {
                slots = static_cast<RE::BIPED_MODEL::BipedObjectSlot>(Logic::EffectiveSlots(saved.underlying(), true));
            }
            call();
            slots = saved;

            try {
                Redirect(armor, *biped);
            } catch (const std::exception& ex) {
                logger::error("ArmorSelect: {}", ex.what());
            } catch (...) {
                logger::error("ArmorSelect: unknown exception in redirect");
            }
        }

        template <int Site>
        struct AddArmor {
            static void thunk(RE::TESObjectARMO* armor, RE::TESRace* race, RE::BipedAnim** biped, bool female) {
                RE::NiPointer<RE::TESObjectREFR> owner;
                RE::TESRace* ube = nullptr;
                try {
                    owner = Owner(biped);
                    ube = UbeRaceFor(armor, owner.get(), race);
                } catch (...) {
                    ube = nullptr;
                }
                if (!ube) return original(armor, race, biped, female);
                RunForUbe(armor, biped, [&] { original(armor, ube, biped, female); });
            }
            static inline AddArmorFn original = nullptr;
        };

        // Call site 1 when DAV replaced it (Step 4): every call goes to DAV, which needs the actor.
        // For the UBE player the actor's race is swapped around DAV's call (DAV reads Actor::GetRace),
        // as RaceSwapper's CallAttachToBipedDAV does.
        struct AddArmorDAV {
            static void thunk(RE::TESObjectARMO* armor, RE::TESRace* race, RE::BipedAnim** biped, bool female) {
                RE::NiPointer<RE::TESObjectREFR> owner;
                RE::Actor* actor = nullptr;
                RE::TESRace* ube = nullptr;
                try {
                    owner = Owner(biped);
                    actor = owner ? owner->As<RE::Actor>() : nullptr;
                    ube = UbeRaceFor(armor, actor, race);
                } catch (...) {
                    actor = nullptr;
                    ube = nullptr;
                }
                if (!actor) return original(armor, race, biped, female);  // DAV needs an actor; engine path
                if (!ube) return g_dav(armor, actor, biped);
                RunForUbe(armor, biped, [&] {
                    auto& actorRace = actor->GetActorRuntimeData().race;
                    const auto savedRace = actorRace;
                    actorRace = ube;
                    g_dav(armor, actor, biped);
                    actorRace = savedRace;
                });
            }
            static inline AddArmorFn original = nullptr;
        };

        template <class Hooked>
        bool Write(std::uintptr_t site, std::string_view name) {
            const auto o = Hook::WriteCallChecked(site, reinterpret_cast<std::uintptr_t>(&Hooked::thunk), name);
            Hooked::original = reinterpret_cast<AddArmorFn>(o);
            return o != 0;
        }

        std::string HexDump(const std::uint8_t* bytes, std::size_t n) {
            std::string s;
            for (std::size_t i = 0; i < n; ++i) s += std::format("{:02X} ", bytes[i]);
            return s;
        }

        // Step 4 (engine notes §1, "DAV coexistence"). DAV's Patches.cpp WriteInitWornPatch NOPs 0x17
        // bytes at InitWornForm+0x2F0 and writes `mov rdx,r13; mov rcx,rbp; mov rax,imm64; call rax`
        // (Xbyak, 0x12 bytes). We read DAV's function from the imm64, restore the engine sequence and
        // hook its call at +0x302 like site 1. Bytes are written only after the full pattern matched.
        bool InstallForDAV() {
            constexpr std::size_t kLen = 0x17;
            const auto base = RELOCATION_ID(24232, 24736).address() + 0x2F0;
            const auto* code = reinterpret_cast<const std::uint8_t*>(base);
            logger::info("ArmorSelect: site 1 not a call, checking for DAV's patch: {}", HexDump(code, kLen));

            // Xbyak emits 89 /r for reg-reg mov; 8B /r is the equivalent other encoding.
            constexpr std::array<std::uint8_t, 6> movsA{ 0x4C, 0x89, 0xEA, 0x48, 0x89, 0xE9 };  // mov rdx,r13; mov rcx,rbp
            constexpr std::array<std::uint8_t, 6> movsB{ 0x49, 0x8B, 0xD5, 0x48, 0x8B, 0xCD };
            constexpr std::array<std::uint8_t, 7> tail{ 0xFF, 0xD0, 0x90, 0x90, 0x90, 0x90, 0x90 };  // call rax; nop x5
            const bool match = (std::memcmp(code, movsA.data(), 6) == 0 || std::memcmp(code, movsB.data(), 6) == 0) &&
                               code[6] == 0x48 && code[7] == 0xB8 &&  // mov rax, imm64
                               std::memcmp(code + 0x10, tail.data(), tail.size()) == 0;
            if (!match) {
                logger::error("ArmorSelect: site 1 holds an unknown patch, DAV path not installed");
                return false;
            }
            std::uint64_t dav = 0;
            std::memcpy(&dav, code + 8, sizeof(dav));
            if (!dav) {
                logger::error("ArmorSelect: DAV patch has no target");
                return false;
            }
            if (!REL::Module::IsAE()) {
                // The engine callee has no known SE ID (engine notes §1), so the call cannot be restored.
                logger::error("ArmorSelect: DAV coexistence is supported on AE only");
                return false;
            }

            // Engine sequence from engine notes §1: mov r9d,[rcx+38h]; and r9d,1; mov rdx,[rcx+158h];
            // mov rcx,rbp; call <AE 17792>.
            std::array<std::uint8_t, kLen> original{ 0x44, 0x8B, 0x49, 0x38, 0x41, 0x83, 0xE1, 0x01, 0x48, 0x8B, 0x91, 0x58,
                0x01, 0x00, 0x00, 0x48, 0x8B, 0xCD, 0xE8 };
            const auto callee = REL::ID(17792).address();
            const auto rel = static_cast<std::int64_t>(callee) - static_cast<std::int64_t>(base + kLen);
            if (rel < INT32_MIN || rel > INT32_MAX) {
                logger::error("ArmorSelect: engine callee out of rel32 range");
                return false;
            }
            const auto rel32 = static_cast<std::int32_t>(rel);
            std::memcpy(original.data() + 0x13, &rel32, sizeof(rel32));

            g_dav = reinterpret_cast<DavInitWornFn>(dav);
            REL::safe_write(base, original.data(), original.size());
            logger::info("ArmorSelect: engine call restored at site 1, DAV at {:X} called from our thunk", dav);
            if (!Write<AddArmorDAV>(base + 0x12, "InitWornArmor (DAV)")) {
                // Cannot happen after the write above; DAV is then bypassed, so say so loudly.
                logger::critical("ArmorSelect: hook after restore failed, DAV variants inactive");
                return false;
            }
            return true;
        }
    }  // namespace

    bool Install() {
        // Engine notes §1: four call sites of the same per-armor function.
        const bool worn = Write<AddArmor<0>>(RELOCATION_ID(24232, 24736).address() + 0x302, "InitWornArmor") || InstallForDAV();
        Write<AddArmor<1>>(RELOCATION_ID(24233, 24737).address() + 0x78, "AddArmor2");
        Write<AddArmor<2>>(RELOCATION_ID(24237, 24741).address() + 0xEE, "AddArmor3");
        const bool skin = Write<AddArmor<3>>(
            RELOCATION_ID(15499, 15676).address() + REL::VariantOffset(0x173, 0x359, 0x173).offset(), "Skin");
        g_installed = worn && skin;
        if (!g_installed) logger::error("ArmorSelect: required hooks missing, UBE toggle disabled");
        return g_installed;
    }

    bool Installed() { return g_installed; }

    void InvalidatePath(const std::string& normalized) {
        std::unique_lock lock(g_existsLock);
        g_exists.erase(normalized);
    }

    void SetConvertCallback(ConvertCallback cb) { g_convert = std::move(cb); }
}
