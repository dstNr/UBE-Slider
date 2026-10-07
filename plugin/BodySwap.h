#pragma once

namespace UBEComp::BodySwap {
    // Switches the player; false if unsupported race or plugin disabled. Called from the Papyrus VM
    // (like SKSE's own ActorBase natives) or the main thread; the 3D rebuild is queued to the main thread.
    bool Apply(bool on);
    // After loading a save: put the UBE skin back if the flag is set (idempotent).
    void ReapplySkin();
    void RegisterPapyrus();
    // Full body and head rebuild of the player, queued to the main thread. Also used by AutoConvert.
    void Rebuild3D();
    // Default head parts of `race` for the NPC's sex.
    void SwapHeadParts(RE::TESNPC* npc, RE::TESRace* race);
}
