#pragma once

namespace UBEComp::Records {
    bool Init();
    bool Enabled();
    RE::TESRace* UbeFor(RE::TESRace* vanilla);
    RE::TESObjectARMO* UbeSkin();
    // RaceMenu shows playable head parts only: UBE on, UBE-made ones (and all hair); UBE off, no UBE-made
    // ones. Touches only parts that were playable at data load; NPCs keep their parts either way.
    void FilterRaceMenu(bool ube);
    // Spec C: playable eye head parts (at data load) that are not UBE-made and valid for a mapped vanilla race.
    std::vector<RE::BGSHeadPart*> ForeignEyes();
    // Spec C reference: model paths (relative to meshes\) of the default eyes of every mapped vanilla race, both
    // sexes, deduplicated. Read at data load, before any TintSwap redirect.
    std::vector<std::string> VanillaDefaultEyeMeshes();
    // The addon names a UBE race as `race` or in `additionalRaces`.
    bool IsUbeAddon(const RE::TESObjectARMA* addon);
}
