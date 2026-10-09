#include "Records.h"

#include "Eyes.h"
#include "HeadFit.h"
#include "Logic.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <string>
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

        // Playable head parts with their origin, recorded before PatchHeadParts widens the UBE lists.
        struct MenuPart {
            RE::BGSHeadPart* part;
            bool ubeMade;
        };
        std::vector<MenuPart> g_menuParts;

        void RecordMenuParts() {
            std::unordered_map<const RE::BGSListForm*, bool> ubeMadeByList;  // many parts share a list
            const auto ubeMade = [&](const RE::BGSListForm* list) {
                if (!list) return false;
                const auto [it, added] = ubeMadeByList.try_emplace(list, false);
                if (added) {
                    const bool anyUbe = std::ranges::any_of(g_ubeRaces, [&](const RE::TESRace* r) { return list->HasForm(r); });
                    const bool anyVanilla = std::ranges::any_of(g_map, [&](const auto& m) { return list->HasForm(m.first); });
                    it->second = anyUbe && !anyVanilla;
                }
                return it->second;
            };
            for (auto* hp : RE::TESDataHandler::GetSingleton()->GetFormArray<RE::BGSHeadPart>()) {
                // Never playable before: Headpart Whitelist and NPC-only parts stay hidden.
                if (hp && hp->flags.all(RE::BGSHeadPart::Flag::kPlayable)) g_menuParts.push_back({hp, ubeMade(hp->validRaces)});
            }
            const auto ube = std::ranges::count_if(g_menuParts, &MenuPart::ubeMade);
            logger::info("Records: {} playable head parts, {} of them UBE-made", g_menuParts.size(), ube);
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
        // The player keeps the vanilla race and switches with the "UBE Body" slider; RaceMenu lists playable races only.
        std::size_t hiddenRaces = 0;
        for (auto* race : dh->GetFormArray<RE::TESRace>()) {
            if (race && FromUbePlugin(race) && race->data.flags.all(RE::RACE_DATA::Flag::kPlayable)) {
                race->data.flags.reset(RE::RACE_DATA::Flag::kPlayable);
                ++hiddenRaces;
            }
        }
        logger::info("Records: {} UBE races hidden in RaceMenu", hiddenRaces);
        RecordMenuParts();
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

    void FilterRaceMenu(bool ube) {
        std::size_t hidden = 0;
        for (const auto& [part, ubeMade] : g_menuParts) {
            const bool hide = Logic::HideInRaceMenu(ube, part->type.underlying(), ubeMade, Eyes::UbeCompatible(part),
                                                    HeadFit::Active());
            if (hide) {
                part->flags.reset(RE::BGSHeadPart::Flag::kPlayable);
                ++hidden;
            } else {
                part->flags.set(RE::BGSHeadPart::Flag::kPlayable);
            }
        }
        logger::info("Records: RaceMenu lists for UBE {}, {} head parts hidden", ube ? "on" : "off", hidden);
    }

    bool UbeMade(const RE::BGSHeadPart* part) { return FromUbePlugin(part); }

    RE::BGSHeadPart* UbeDefaultEyes(RE::TESRace* ube, RE::SEX sex) {
        if (!ube || sex >= RE::SEX::kTotal) return nullptr;
        const auto eyesOf = [sex](const RE::TESRace* race) -> RE::BGSHeadPart* {
            const auto* face = race->faceRelatedData[sex];
            if (!face || !face->headParts) return nullptr;
            for (auto* part : *face->headParts) {
                if (part && part->type.get() == RE::BGSHeadPart::HeadPartType::kEyes) return part;
            }
            return nullptr;
        };
        if (auto* own = eyesOf(ube)) return own;
        // UBE ships default eyes only for some races (e.g. none for Dark Elf or the vampires); without UBE eyes the
        // vanilla eyes sit on the UBE head. Borrow another UBE race's default that is valid here; lowest form ID first.
        std::vector<const RE::TESRace*> others(g_ubeRaces.begin(), g_ubeRaces.end());
        std::ranges::sort(others, {}, &RE::TESRace::formID);
        for (const auto* other : others) {
            auto* eyes = eyesOf(other);
            if (eyes && (!eyes->validRaces || eyes->validRaces->HasForm(ube))) return eyes;
        }
        return nullptr;
    }

    bool IsUbeAddon(const RE::TESObjectARMA* addon) {
        if (!addon) return false;
        if (g_ubeRaces.contains(addon->race)) return true;
        return std::ranges::any_of(addon->additionalRaces, [](const RE::TESRace* r) { return g_ubeRaces.contains(r); });
    }

    std::vector<RE::BGSHeadPart*> ForeignEyes() {
        std::vector<RE::BGSHeadPart*> out;
        for (const auto& [part, ubeMade] : g_menuParts) {
            if (ubeMade || part->type.get() != RE::BGSHeadPart::HeadPartType::kEyes || !part->validRaces) continue;
            // Base-game eye parts are excluded: UBE has its own versions, and they would hit every NPC without FaceGen.
            const auto* file = part->GetFile(0);
            if (file) {
                static constexpr std::array baseGame{"Skyrim.esm", "Update.esm", "Dawnguard.esm", "HearthFires.esm", "Dragonborn.esm"};
                if (std::ranges::any_of(baseGame, [&](const char* f) { return _stricmp(file->fileName, f) == 0; })) continue;
            }
            const bool vanilla = std::ranges::any_of(g_map, [&](const auto& m) { return part->validRaces->HasForm(m.first); });
            if (vanilla) out.push_back(part);
        }
        return out;
    }

    std::vector<std::string> VanillaDefaultEyeMeshes() {
        std::vector<std::string> out;
        for (const auto& m : g_map) {
            const auto* vanilla = m.first;
            if (!vanilla) continue;
            for (const auto* face : vanilla->faceRelatedData) {
                if (!face || !face->headParts) continue;
                for (const auto* part : *face->headParts) {
                    if (!part || part->type.get() != RE::BGSHeadPart::HeadPartType::kEyes) continue;
                    const char* model = part->GetModel();
                    if (model && *model && std::ranges::find(out, std::string(model)) == out.end()) out.emplace_back(model);
                }
            }
        }
        return out;
    }

    std::vector<RE::TESRace*> VanillaRaces() {
        std::vector<RE::TESRace*> out;
        for (const auto& m : g_map) out.push_back(m.first);
        return out;
    }

    const char* DefaultFaceModel(const RE::TESRace* race, RE::SEX sex) {
        const auto* face = race && sex < RE::SEX::kTotal ? race->faceRelatedData[sex] : nullptr;
        if (!face || !face->headParts) return nullptr;
        for (const auto* part : *face->headParts) {
            if (part && part->type.get() == RE::BGSHeadPart::HeadPartType::kFace) {
                const char* model = part->GetModel();
                return model && *model ? model : nullptr;
            }
        }
        return nullptr;
    }
}
