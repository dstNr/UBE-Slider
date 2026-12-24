#pragma once

#include <chrono>
#include <cstdint>
#include <span>
#include <vector>

namespace UBEComp::BodySwap {
    // Switches the player; false if unsupported race or plugin disabled. Called from the Papyrus VM
    // (like SKSE's own ActorBase natives) or the main thread; the 3D rebuild is queued to the main thread.
    bool Apply(bool on);
    // Race switch in UBE mode to a supported race (vampire, cure, back from a beast form, RaceMenu race
    // change): UBE skin, only head parts invalid for the new race, tint pointers remapped. Keeps morphs,
    // the other head parts and tint alpha; the full reset of Apply stays with the RaceMenu toggle.
    void ReapplyForRace();
    // After loading a save: put the UBE skin back if the flag is set (idempotent).
    void ReapplySkin();
    // kDataLoaded, after Eyes: puts eyes and face right inside Actor::DoReset3D, before the player's 3D is built.
    void Install();
    // STATUS.md item 39. Main thread, each HeadFit tick, at most one check per second: with the UBE head, a face texture
    // set someone else put on the player (RaceMenu's CharGen.LoadPreset writes the preset's set into the NPC's head
    // data) is replaced by its UBE counterpart, and the vanilla scar and mouth the same preset brings come off the UBE
    // head (run 17). True if it changed (the head needs a rebuild).
    bool PollFaceTexture();
    // Main thread: when PollFaceTexture last checked.
    std::chrono::steady_clock::time_point LastFaceCheck();
    void RegisterPapyrus();
    // Full body and head rebuild of the player, queued to the main thread. Also used by AutoConvert.
    void Rebuild3D();
    // Default head parts of `race` for the NPC's sex.
    void SwapHeadParts(RE::TESNPC* npc, RE::TESRace* race);
    // UBE mode with the UBE head: female players only. UBE's races list its female head for males too, so a male
    // player gets the UBE body and keeps the vanilla head, face data and RaceMenu lists.
    bool UbeHead();
    // Run 15: the head parts each head (vanilla, UBE) wore when the player last left it, for the co-save (State).
    // Encoded with Logic::EncodeHeadParts; LoadHeadParts takes FormIDs already resolved for this load order.
    std::vector<std::uint8_t> SaveHeadParts(bool ube);
    void LoadHeadParts(bool ube, RE::FormID race, std::span<const RE::FormID> parts);
    void ClearHeadParts();
}
