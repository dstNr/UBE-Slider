#include "Records.h"

#include "Logic.h"

#include <unordered_map>
#include <unordered_set>

namespace UBEComp::Records {

    namespace {
        constexpr std::string_view kUbePlugin = "UBE_AllRace.esp";
        constexpr RE::FormID kUbeSkinLocal = 0x0144E7;  // 00UBE_SkinNaked

        bool g_enabled = false;
        RE::TESObjectARMO* g_skin = nullptr;
        std::unordered_map<RE::TESRace*, RE::TESRace*> g_map;  // vanilla -> UBE
        std::unordered_set<const RE::TESRace*> g_ubeRaces;     // values of g_map

        bool FromUbePlugin(const RE::TESForm* f) {
            const auto* file = f ? f->GetFile(0) : nullptr;
            return file && file->GetFilename() == kUbePlugin;
        }

        // UBE head parts list only UBE races as valid; add the mapped vanilla races.
        void PatchHeadParts() {
            std::size_t added = 0;
            for (auto* hp : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                if (!FromUbePlugin(hp) || !hp->validRaces) continue;
                for (const auto& [vanilla, ube] : g_map) {
                    if (hp->validRaces->HasForm(ube) && !hp->validRaces->HasForm(vanilla)) {
                        hp->validRaces->AddForm(vanilla);
                        ++added;
                    }
                }
            }
            logger::info("Records: {} head part race entries added", added);
        }

        // The UBE skin's addons are valid for UBE races only; allow the mapped vanilla races.
        void PatchSkinAddons() {
            for (auto* aa : g_skin->armorAddons) {
                if (!aa) continue;
                for (const auto& [vanilla, ube] : g_map) {
                    const bool hasUbe = aa->race == ube ||
                                        std::find(aa->additionalRaces.begin(), aa->additionalRaces.end(), ube) != aa->additionalRaces.end();
                    const bool hasVanilla = std::find(aa->additionalRaces.begin(), aa->additionalRaces.end(), vanilla) !=
                                            aa->additionalRaces.end();
                    if (hasUbe && !hasVanilla) aa->additionalRaces.push_back(vanilla);
                }
            }
        }
    }  // namespace

    bool Init() {
        auto* dh = RE::TESDataHandler::GetSingleton();
        if (!dh->LookupModByName(kUbePlugin)) {
            logger::error("Records: {} not loaded, UBEComp disabled", kUbePlugin);
            return false;
        }
        g_skin = dh->LookupForm<RE::TESObjectARMO>(kUbeSkinLocal, kUbePlugin);
        if (!g_skin) {
            logger::error("Records: 00UBE_SkinNaked not found, UBEComp disabled");
            return false;
        }
        std::unordered_map<std::string, RE::TESRace*> byEdid;
        for (auto* race : dh->GetFormArray<RE::TESRace>()) {
            if (const char* edid = race->GetFormEditorID(); edid && *edid) byEdid.emplace(edid, race);
        }
        for (const auto& [edid, race] : byEdid) {
            const auto ubeEdid = Logic::UbeRaceEditorId(edid);
            if (!ubeEdid) continue;
            if (const auto it = byEdid.find(*ubeEdid); it != byEdid.end()) g_map.emplace(race, it->second);
        }
        if (g_map.empty()) {
            logger::error("Records: no UBE races found, UBEComp disabled");
            g_skin = nullptr;
            return false;
        }
        logger::info("Records: {} vanilla races mapped to UBE", g_map.size());
        for (const auto& [vanilla, ube] : g_map) g_ubeRaces.insert(ube);
        PatchHeadParts();
        PatchSkinAddons();
        g_enabled = true;
        return true;
    }

    bool Enabled() { return g_enabled; }

    RE::TESRace* UbeFor(RE::TESRace* vanilla) {
        const auto it = g_map.find(vanilla);
        return it != g_map.end() ? it->second : nullptr;
    }

    RE::TESObjectARMO* UbeSkin() { return g_skin; }

    bool IsUbeAddon(const RE::TESObjectARMA* addon) {
        if (!addon) return false;
        if (g_ubeRaces.contains(addon->race)) return true;
        return std::ranges::any_of(addon->additionalRaces, [](const RE::TESRace* r) { return g_ubeRaces.contains(r); });
    }
}
