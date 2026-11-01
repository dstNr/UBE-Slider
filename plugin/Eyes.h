#pragma once

namespace UBEComp::Eyes {
    // kDataLoaded, after Records::Init: classifies foreign eye and brow meshes by UV layout.
    void Install();
    // A foreign eye or brow head part shown and worn on the UBE head: its mesh has the UV layout of the vanilla eyes
    // (eyes) or the UBE brows (brows, with a texture set), or it is the player's copy of such a part. False for
    // everything else, including UBE-made parts.
    bool UbeCompatible(const RE::BGSHeadPart* part);
    // One of the player's copies: a compatible part on the model and TRI paths of the UBE default part.
    bool OnUbeMesh(const RE::BGSHeadPart* part);

    // STATUS.md item 32: while the player has the UBE head, worn compatible foreign eyes and brows are replaced by
    // runtime copies on the model and TRI paths of the default eyes/brows of the player's UBE race and sex; else the
    // originals come back. The records of the load order stay untouched, so NPCs keep their own mesh and TRIs.
    // Call before a 3D rebuild of the player. True if the player's parts changed (the head needs a rebuild).
    bool Sync();
    // Main thread, each HeadFit tick: a part chosen in RaceMenu is the original record; true if it was replaced by
    // its copy (the head needs a rebuild).
    bool Poll();
    // SKSE kSaveGame: the save gets the originals; the copies come back on the next frame.
    void BeforeSave();

    // Before a save loads: the save holds originals, the next Sync decides again.
    void Reset();
}
