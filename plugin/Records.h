#pragma once

namespace UBEComp::Records {
    bool Init();
    bool Enabled();
    RE::TESRace* UbeFor(RE::TESRace* vanilla);
    // The vanilla race whose UBE counterpart `ube` is by name ("00UBE_NordRace" -> NordRace); nullptr for other races.
    RE::TESRace* VanillaFor(const RE::TESRace* ube);
    RE::TESObjectARMO* UbeSkin();
    // RaceMenu shows playable head parts only: UBE on, UBE-made ones, all hair, and with head fit the other
    // foreign parts except faces and incompatible eyes; UBE off, no UBE-made ones. Touches only parts that were playable at data load; NPCs keep their parts either way.
    void FilterRaceMenu(bool ube);
    // Spec C: playable eye head parts (at data load) that are not UBE-made and valid for a mapped race.
    std::vector<RE::BGSHeadPart*> ForeignEyes();
    // Spec C reference: model paths (relative to meshes\) of the default eyes of every vanilla race (by name, not custom races), both
    // sexes, deduplicated. Read at data load, before any TintSwap redirect.
    std::vector<std::string> VanillaDefaultEyeMeshes();
    // Every mapped race, vanilla and custom (Spec F).
    std::vector<RE::TESRace*> MappedRaces();
    // Model path of the race's default face head part for `sex`; nullptr if none. Call at data load: TintSwap may
    // swap a race's face data later.
    const char* DefaultFaceModel(const RE::TESRace* race, RE::SEX sex);
    // Defined in UBE_AllRace.esp.
    bool UbeMade(const RE::BGSHeadPart* part);
    // The UBE race's default eyes for `sex`, else another UBE race's default eyes valid for it.
    RE::BGSHeadPart* UbeDefaultEyes(RE::TESRace* ube, RE::SEX sex);
    // The addon names a UBE race as `race` or in `additionalRaces`.
    bool IsUbeAddon(const RE::TESObjectARMA* addon);
}
