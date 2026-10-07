#include "ArmorSelect.h"

#include "Hook.h"
#include "Logic.h"
#include "Records.h"
#include "State.h"

#include <cstring>
#include <fstream>
#include <memory>
#include <mutex>
#include <shared_mutex>
#include <span>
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
                if (*biped) Redirect(armor, *biped);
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
                    // The runtime race is what DAV reads; a beast form or race change maps to nothing.
                    ube = actor ? UbeRaceFor(armor, actor, actor->GetRace()) : nullptr;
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

        std::string HexDump(std::span<const std::uint8_t> bytes) {
            std::string s;
            for (const auto b : bytes) s += std::format("{:02X} ", b);
            return s;
        }

        // Step 4 (engine notes §1, "DAV coexistence"). DAV's Patches.cpp WriteInitWornPatch NOPs 0x17
        // bytes at InitWornForm+0x2F0 and writes `mov rdx,r13; mov rcx,rbp; mov rax,imm64; call rax`.
        // We read DAV's function from the imm64, restore the engine sequence and hook its call at +0x302
        // like site 1. `callee` is the engine function taken from a verified E8 at another site, so no
        // Address Library lookup is needed. Bytes are written only after the full pattern matched.
        bool InstallForDAV(std::uintptr_t callee) {
            if (!REL::Module::IsAE()) {
                // The restored engine bytes are known for AE (1.6/1.7) only; MatchDavPatch checks DAV's
                // patch, not the engine code under it, so SE/VR could get AE bytes over other code.
                logger::error("ArmorSelect: DAV coexistence is supported on AE only");
                return false;
            }
            const auto base = RELOCATION_ID(24232, 24736).address() + 0x2F0;
            const std::span<const std::uint8_t, 0x17> code(reinterpret_cast<const std::uint8_t*>(base), 0x17);
            logger::info("ArmorSelect: site 1 not a call, checking for DAV's patch: {}", HexDump(code));
            if (!callee) {
                logger::error("ArmorSelect: engine callee unknown (site 2 not hooked), DAV path not installed");
                return false;
            }
            const auto dav = Logic::MatchDavPatch(code);
            if (!dav) {
                logger::error("ArmorSelect: site 1 holds an unknown patch, DAV path not installed");
                return false;
            }
            const auto original = Logic::OriginalInitWornBytes(base, callee);
            if (!original) {
                logger::error("ArmorSelect: engine callee out of rel32 range, DAV path not installed");
                return false;
            }

            g_dav = reinterpret_cast<DavInitWornFn>(*dav);
            REL::safe_write(base, original->data(), original->size());
            logger::info("ArmorSelect: engine call restored at site 1, DAV at {:X} called from our thunk", *dav);
            if (!Write<AddArmorDAV>(base + 0x12, "InitWornArmor (DAV)")) {
                // Cannot happen after the write above; DAV is then bypassed, so say so loudly.
                logger::critical("ArmorSelect: hook after restore failed, DAV variants inactive");
                return false;
            }
            return true;
        }
    }  // namespace

    bool Install() {
        // Engine notes §1: four call sites of the same per-armor function. Sites 2 and 3 first: the DAV
        // path takes the engine callee from their verified E8 calls.
        Write<AddArmor<1>>(RELOCATION_ID(24233, 24737).address() + 0x78, "AddArmor2");
        Write<AddArmor<2>>(RELOCATION_ID(24237, 24741).address() + 0xEE, "AddArmor3");
        const auto callee = reinterpret_cast<std::uintptr_t>(AddArmor<1>::original);
        const auto check = reinterpret_cast<std::uintptr_t>(AddArmor<2>::original);
        bool worn = Write<AddArmor<0>>(RELOCATION_ID(24232, 24736).address() + 0x302, "InitWornArmor");
        if (!worn) {
            if (callee && check && callee != check) {
                logger::error("ArmorSelect: sites 2 and 3 call different functions, DAV path not installed");
            } else {
                worn = InstallForDAV(callee);
            }
        }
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
