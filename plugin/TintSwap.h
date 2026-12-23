#pragma once

#include <cstddef>
#include <functional>
#include <string>

namespace UBEComp::TintSwap {
    // Face-data hooks (engine notes §4) and the RaceSexMenu sink; at kDataLoaded after ArmorSelect.
    // Without face data site 1 (SE, VR) TintSwap stays off: no menu sink, and the three functions below
    // are no-ops.
    void Install();
    // Points the player's tint masks at `target`'s tint assets (UBE race on, vanilla race off) and empties
    // every layer but the skin tone, after remembering the visible layers of the state it leaves; the remembered
    // layers of the state it enters come back (user decision 2026-11-07, replaces spec tint rule 3). Then the
    // RaceMenu swap follows the new state. Both functions end with the
    // T4 privatize step (masks on private copies of the assets, shared assets back to their data-load paths), which
    // is skipped while RaceSexMenu is open.
    void RebuildPlayerLayers(RE::TESRace* target);
    // After loading, a race switch or RaceMenu closing in UBE mode: masks still on vanilla assets move to the UBE
    // race, alpha unchanged; then the RaceMenu swap follows the current race (no-op while the menu is closed).
    void RemapAfterLoad();
    // kSaveGame: private masks point at their race assets while the game writes the save; a task a frame later
    // puts them back on their private textures, paths unchanged.
    void BeforeSave();
    // kPreLoadGame, kNewGame: a pending after-save task leaves the new game's masks alone.
    void BeforeLoad();
    // Game.UpdateTintMaskColors() through the VM: rebuilds face tint texture and skin colour.
    void RegenerateFace();
    // Marks the RaceMenu closed and gives the vanilla race its own face data back if the menu swap is
    // active (menu close, kPreLoadGame, kNewGame).
    void RestoreMenuSwap();
    // Drops the open menu's hold on the swap, whatever the player's race now is; the menu stays marked open
    // so a later switch to UBE swaps again.
    void ReleaseMenuHold();
    // The race's own face data, also while it is swapped (a running site-2 call can keep the swap alive
    // briefly after ReleaseMenuHold).
    RE::TESRace::FaceRelatedData* RealFaceData(RE::TESRace* race, RE::SEX sex);
    // Co-save (State's callbacks): the remembered makeup of the vanilla (`ube` false) or the UBE head.
    std::vector<std::uint8_t> SaveMakeup(bool ube);
    void LoadMakeup(bool ube, std::span<const std::uint8_t> data);
    void ClearMakeup();
    // Paints, main thread: every visible layer of the player shows its converted UBE texture (`ube`, and `exists` knows
    // it) or its original (Logic::PaintRedirect). Returns how many changed; the caller rebuilds the face. 0 while a save,
    // another tint change or RaceMenu's own saving right after its menu closed is under way: call again later.
    std::size_t RedirectPaints(bool ube, const std::function<bool(const std::string&)>& exists);
}
