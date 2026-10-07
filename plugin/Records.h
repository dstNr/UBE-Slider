#pragma once

namespace UBEComp::Records {
    bool Init();
    bool Enabled();
    RE::TESRace* UbeFor(RE::TESRace* vanilla);
    RE::TESObjectARMO* UbeSkin();
    // The addon names a UBE race as `race` or in `additionalRaces`.
    bool IsUbeAddon(const RE::TESObjectARMA* addon);
}
