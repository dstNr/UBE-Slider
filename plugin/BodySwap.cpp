#include "BodySwap.h"

#include "ArmorSelect.h"
#include "Eyes.h"
#include "Figure.h"
#include "Logic.h"
#include "Records.h"
#include "State.h"
#include "TintSwap.h"

#include <algorithm>
#include <vector>

namespace UBEComp::BodySwap {

    namespace {
        // Vanilla chargen morphs and presets; RaceMenu's sculpt data has no API and stays (README).
        void ResetFaceMorphs(RE::TESNPC* npc) {
            if (!npc->faceData) return;
            std::ranges::fill(npc->faceData->morphs, 0.0f);
            std::ranges::fill(npc->faceData->parts, 0);
        }

        // The RaceMenu slider callback: the full reset only on a real toggle (RaceMenu re-sends the value).
        bool SetUBE(RE::StaticFunctionTag*, bool on) { return on == State::IsUBE() || Apply(on); }
        bool IsUBE(RE::StaticFunctionTag*) { return State::IsUBE(); }
        bool IsSupported(RE::StaticFunctionTag*) {
            auto* player = RE::PlayerCharacter::GetSingleton();
            return Records::Enabled() && ArmorSelect::Installed() && player && Records::UbeFor(player->GetRace());
        }
    }  // namespace

    void SwapHeadParts(RE::TESNPC* npc, RE::TESRace* race) {
        const auto sex = npc->GetSex();
        auto* face = race && sex < RE::SEX::kTotal ? TintSwap::RealFaceData(race, sex) : nullptr;
        if (!face || !face->headParts) {
            logger::warn("BodySwap: race {} has no default head parts", race ? race->GetFormEditorID() : "?");
            return;
        }
        // ChangeHeadPart replaces the part of the same type. Extra parts (scars, beards) stay;
        // Records::PatchHeadParts made the UBE parts valid for the vanilla race.
        for (auto* part : *face->headParts) {
            if (part) npc->ChangeHeadPart(part);
        }
    }

    void Rebuild3D() {
        SKSE::GetTaskInterface()->AddTask([] {
            try {
                if (auto* player = RE::PlayerCharacter::GetSingleton()) player->DoReset3D(true);
            } catch (...) {
                logger::error("BodySwap: exception in 3D rebuild");
            }
        });
    }

    bool Apply(bool on) {
        try {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            if (!Records::Enabled() || !npc) return false;
            auto* race = player->GetRace();
            auto* ube = Records::UbeFor(race);
            if (on && !ube) {
                logger::info("BodySwap: race {} has no UBE counterpart", race ? race->GetFormEditorID() : "?");
                return false;
            }
            if (on && !ArmorSelect::Installed()) {
                logger::error("BodySwap: armor hooks missing, UBE refused");
                return false;
            }
            State::SetUBE(on);
            Records::FilterRaceMenu(on);
            // Off: the open menu's swap points the vanilla slot at the UBE face data; drop it before the
            // vanilla defaults are read, also when the race is unsupported (RebuildPlayerLayers returns early).
            if (!on) TintSwap::ReleaseMenuHold();
            npc->skin = on ? Records::UbeSkin() : nullptr;  // nullptr: race default skin
            // Off: the NPC's own race, so a save made in beast form gets the vanilla race defaults back.
            SwapHeadParts(npc, on ? ube : npc->race);
            TintSwap::RebuildPlayerLayers(on ? ube : npc->race);
            TintSwap::RegenerateFace();
            ResetFaceMorphs(npc);
            npc->AddChange(RE::TESNPC::ChangeFlags::kFace);  // RaceMenu: MarkChanged(0x800), saves head parts
            Eyes::Sync();
            Rebuild3D();
            on ? Figure::Refresh() : Figure::Clear();
            logger::info("BodySwap: UBE {}", on ? "on" : "off");
            return true;
        } catch (const std::exception& e) {
            logger::error("BodySwap: exception in Apply: {}", e.what());
        } catch (...) {
            logger::error("BodySwap: unknown exception in Apply");
        }
        return false;
    }

    void ReapplyForRace() {
        try {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* npc = player ? player->GetActorBase() : nullptr;
            auto* race = player ? player->GetRace() : nullptr;
            auto* ube = Records::UbeFor(race);
            if (!Records::Enabled() || !npc || !ube) return;
            npc->skin = Records::UbeSkin();

            // Only parts the new race cannot use (e.g. eyes on becoming a vampire) take the UBE race's
            // default; head mesh and eyes must list the UBE race, other parts the vanilla or the UBE race. UBE races are never
            // swapped by TintSwap, so their face data is read directly.
            auto* face = ube->faceRelatedData[npc->GetSex()];
            std::vector<RE::BGSHeadPart*> defaults;
            if (face && face->headParts) {
                for (auto* part : *face->headParts)
                    if (part) defaults.push_back(part);
            }
            std::vector<Logic::HeadPartRef> current;
            for (std::int8_t i = 0; npc->headParts && i < npc->numHeadParts; ++i) {
                auto* part = npc->headParts[i];
                if (!part) continue;
                const auto* valid = part->validRaces;
                // Head mesh and eyes must belong to the UBE race: Records adds the vanilla race to UBE lists,
                // so "lists the vanilla race" would accept the vanilla defaults RaceMenu installs on a race change.
                const auto type = part->type.get();
                const bool ubeOnly = type == RE::BGSHeadPart::HeadPartType::kFace || type == RE::BGSHeadPart::HeadPartType::kEyes;
                // Compatible foreign eyes (Spec C) stay too, but only if valid for the new (vanilla) race.
                const bool usable = !valid || valid->HasForm(ube) || (!ubeOnly && valid->HasForm(race)) ||
                                    (type == RE::BGSHeadPart::HeadPartType::kEyes && Eyes::UbeCompatible(part) &&
                                     valid && valid->HasForm(race));
                current.push_back({part->type.underlying(), usable});
            }
            std::vector<std::uint32_t> defaultTypes;
            for (auto* part : defaults) defaultTypes.push_back(part->type.underlying());
            const auto replace = Logic::HeadPartsToReplace(current, defaultTypes);
            for (const auto pos : replace) npc->ChangeHeadPart(defaults[pos]);  // replaces the part of its type
            if (!replace.empty()) npc->AddChange(RE::TESNPC::ChangeFlags::kFace);

            // Tints keep their alpha; masks the engine put on vanilla assets move to the UBE race.
            TintSwap::RemapAfterLoad();
            TintSwap::RegenerateFace();
            Eyes::Sync();
            Rebuild3D();
            logger::info("BodySwap: UBE reapplied for {}, {} head parts replaced", race->GetFormEditorID(), replace.size());
        } catch (const std::exception& e) {
            logger::error("BodySwap: exception in ReapplyForRace: {}", e.what());
        } catch (...) {
            logger::error("BodySwap: unknown exception in ReapplyForRace");
        }
    }

    void ReapplySkin() {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* npc = player ? player->GetActorBase() : nullptr;
        if (!npc) return;
        if (!Records::Enabled()) {
            // UBE_AllRace.esp missing: Figure never started, but a save made with UBE on still carries its morphs,
            // and the shared names (PregnancyBelly, ...) would act on the 3BA body. Clear needs no table.
            Figure::Clear();
            return;
        }
        Records::FilterRaceMenu(State::IsUBE());  // the loaded save or new game decides the lists
        if (Eyes::Sync()) Rebuild3D();  // the loaded save decides which eye mesh compatible parts use
        State::IsUBE() ? Figure::Refresh() : Figure::Clear();  // a save made in the other state carries the other morphs
        if (State::IsUBE() && !ArmorSelect::Installed()) {
            // Saved with UBE on, but the armor hooks are unavailable now (e.g. DDNG added): the slider
            // is hidden, so switch the body back instead of leaving the player half UBE.
            logger::error("BodySwap: armor hooks unavailable, switching UBE off");
            if (Apply(false)) {
                RE::SendHUDMessage::ShowHUDMessage("UBEComp: armor hooks unavailable - UBE body switched off");
            } else {
                logger::error("BodySwap: switching UBE off failed");
            }
            return;
        }
        if (!State::IsUBE()) {
            // npc->skin is not saved: clear a UBE skin left over from a previous save or game.
            if (npc->skin == Records::UbeSkin()) {
                npc->skin = nullptr;
                Rebuild3D();
            }
            return;
        }
        if (!Records::UbeFor(player->GetRace())) return;  // beast form: RaceEvents handles it
        if (npc->skin != Records::UbeSkin()) {
            npc->skin = Records::UbeSkin();
            Rebuild3D();
        }
    }

    void RegisterPapyrus() {
        const bool ok = SKSE::GetPapyrusInterface()->Register([](RE::BSScript::IVirtualMachine* vm) {
            vm->RegisterFunction("SetUBE"sv, "UBEComp"sv, SetUBE);
            vm->RegisterFunction("IsUBE"sv, "UBEComp"sv, IsUBE);
            vm->RegisterFunction("IsSupported"sv, "UBEComp"sv, IsSupported);
            return true;
        });
        if (!ok) logger::error("BodySwap: Papyrus registration failed");
    }
}
