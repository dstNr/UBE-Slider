#pragma once

namespace UBEComp::TintSwap {
    // Face-data hooks (engine notes §4) and the RaceSexMenu sink; at kDataLoaded after ArmorSelect.
    void Install();
    // Points the player's tint masks at `target`'s tint assets (UBE race on, vanilla race off) and empties
    // every layer but the skin tone; then matches the RaceMenu swap to the new state.
    void RebuildPlayerLayers(RE::TESRace* target);
    // After loading in UBE mode: masks still on vanilla assets move to the UBE race, alpha unchanged.
    void RemapAfterLoad();
    // Game.UpdateTintMaskColors() through the VM: rebuilds face tint texture and skin colour.
    void RegenerateFace();
    // Marks the RaceMenu closed and gives the vanilla race its own face data back if the menu swap is
    // active (menu close, kPreLoadGame, kNewGame).
    void RestoreMenuSwap();
}
