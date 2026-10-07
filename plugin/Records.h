#pragma once

namespace UBEComp::Records {
    bool Init();
    bool Enabled();
    RE::TESRace* UbeFor(RE::TESRace* vanilla);
    RE::TESObjectARMO* UbeSkin();
    // RaceMenu shows playable head parts only: UBE on, UBE-made ones (and all hair); UBE off, no UBE-made
    // ones. Touches only parts that were playable at data load; NPCs keep their parts either way.
    void FilterRaceMenu(bool ube);
    // The addon names a UBE race as `race` or in `additionalRaces`.
    bool IsUbeAddon(const RE::TESObjectARMA* addon);
}
